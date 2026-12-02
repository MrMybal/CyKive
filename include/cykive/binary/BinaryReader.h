#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <variant>
#include <vector>

#include "cykive/binary/BinaryWriter.h"
#include "cykive/binary/Compression.h"
#include "cykive/binary/WireFormat.h"
#include "cykive/core/Arena.h"
#include "cykive/core/Cpu.h"
#include "cykive/core/Endian.h"
#include "cykive/core/Hash.h"
#include "cykive/core/Limits.h"
#include "cykive/core/Status.h"
#include "cykive/core/Types.h"
#include "cykive/reflect/Schema.h"
#include "cykive/reflect/StlAdapters.h"
#include "cykive/reflect/TypeRegistry.h"
#include "cykive/versioning/MigrationRegistry.h"
#include "cykive/versioning/UnknownFields.h"

namespace cykive {

// std::span<const uint8_t> / std::span<const int8_t> members (written as U8/I8 BulkPodArray) are
// read zero-copy: they point into the source buffer.
template <typename T>
inline constexpr bool kIsByteView = false;
template <>
inline constexpr bool kIsByteView<std::span<const uint8_t>> = true;
template <>
inline constexpr bool kIsByteView<std::span<const int8_t>> = true;

class BinaryReader {
public:
    BinaryReader(std::span<const uint8_t> data, ReadOptions options = {})
        : data_(data.data()),
          size_(data.size()),
          options_(options),
          budget_(options.limits.maxTotalAllocationBytes) {}

    [[nodiscard]] size_t position() const noexcept { return pos_; }
    [[nodiscard]] size_t size() const noexcept { return size_; }
    [[nodiscard]] size_t remaining() const noexcept { return size_ - pos_; }
    [[nodiscard]] const ReadOptions& options() const noexcept { return options_; }
    [[nodiscard]] const ReadLimits& limits() const noexcept { return options_.limits; }
    // Sub-readers share the FieldPath and AllocationBudget of the reader they were created from
    // (no copy), so these accessors always return the root's objects.
    [[nodiscard]] FieldPath& fieldPath() noexcept { return P(); }
    [[nodiscard]] const FieldPath& fieldPath() const noexcept { return P(); }
    [[nodiscard]] AllocationBudget& budget() noexcept { return B(); }
    void setBudget(const AllocationBudget& budget) noexcept { B() = budget; }
    void setDepth(uint32_t depth) noexcept { depth_ = depth; }
    // Zero-copy string_view / span fields are only valid while the source buffer lives. Disable
    // them (they then fail with InvalidArgument) when decoding from a temporary buffer.
    void setAllowViews(bool allow) noexcept { viewsAllowed_ = allow; }
    [[nodiscard]] uint32_t depth() const noexcept { return depth_; }

    class DepthScope {
    public:
        explicit DepthScope(BinaryReader& reader) noexcept : reader_(&reader) {
            ++reader_->depth_;
        }
        ~DepthScope() {
            if (reader_ != nullptr) {
                --reader_->depth_;
            }
        }
        DepthScope(const DepthScope&) = delete;
        DepthScope& operator=(const DepthScope&) = delete;

    private:
        BinaryReader* reader_ = nullptr;
    };

    // Create a bounded sub-reader sharing limits, depth, path, and allocation budget.
    // The sub-reader references this reader's path and budget, so it must not outlive it.
    [[nodiscard]] BinaryReader makeSubReader(std::span<const uint8_t> slice, uint32_t nextDepth) const {
        BinaryReader sub(slice, options_);
        sub.depth_ = nextDepth;
        auto* self = const_cast<BinaryReader*>(this);
        sub.sharedPath_ = &self->P();
        sub.sharedBudget_ = &self->B();
        sub.viewsAllowed_ = viewsAllowed_;
        return sub;
    }

    // Kept for source compatibility: budgets are shared, so this only matters for readers that
    // were not created with makeSubReader.
    void mergeSubBudget(const BinaryReader& sub) noexcept {
        if (sub.sharedBudget_ != &B()) {
            B() = sub.B();
        }
    }

    [[nodiscard]] Status readU8(uint8_t& out) {
        if (remaining() < 1) {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF reading u8", P());
        }
        out = data_[pos_++];
        return Status::ok();
    }

    [[nodiscard]] Status readLe16(uint16_t& out) {
        if (remaining() < 2) {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF reading u16", P());
        }
        out = loadLe16(data_ + pos_);
        pos_ += 2;
        return Status::ok();
    }

    [[nodiscard]] Status readLe32(uint32_t& out) {
        if (remaining() < 4) {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF reading u32", P());
        }
        out = loadLe32(data_ + pos_);
        pos_ += 4;
        return Status::ok();
    }

    [[nodiscard]] Status readLe64(uint64_t& out) {
        if (remaining() < 8) {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF reading u64", P());
        }
        out = loadLe64(data_ + pos_);
        pos_ += 8;
        return Status::ok();
    }

    [[nodiscard]] Status readVarUIntValue(uint64_t& out) {
        return readVarUInt(data_, size_, pos_, out, P());
    }

    [[nodiscard]] Status readVarSIntValue(int64_t& out) {
        return readVarSInt(data_, size_, pos_, out, P());
    }

    [[nodiscard]] Status readSlice(uint64_t byteLen, std::span<const uint8_t>& out) {
        if (byteLen > remaining()) {
            return Status::error(ErrorCode::UnexpectedEof, "Slice length exceeds remaining buffer", P());
        }
        out = std::span<const uint8_t>(data_ + pos_, static_cast<size_t>(byteLen));
        pos_ += static_cast<size_t>(byteLen);
        return Status::ok();
    }

    // Skips a single wire payload of type `wt` in O(1) for length-prefixed/fixed wire types,
    // and optionally returns the exact raw payload slice for UnknownFieldsBag preservation.
    [[nodiscard]] Status skipWireValue(
        WireType wt,
        std::span<const uint8_t>* outRawSlice = nullptr) {
        const size_t startPos = pos_;
        if (!skipFast(wt)) {
            return takePendingError();
        }
        if (outRawSlice != nullptr) {
            *outRawSlice = std::span<const uint8_t>(data_ + startPos, pos_ - startPos);
        }
        return Status::ok();
    }

    // Zero-alloc Arena helper for reading a BulkPodArray directly into Arena memory.
    template <typename Elem>
    [[nodiscard]] Status readBulkPodIntoArena(Arena& arena, std::span<Elem>& outSpan) {
        static_assert(kIsBulkPodElement<Elem>, "readBulkPodIntoArena requires BulkPod element type");
        uint8_t rawKind = 0;
        Status st = readU8(rawKind);
        if (!st) return st;
        if (!isValidBulkPodKind(rawKind)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid BulkPodKind", P());
        }
        uint64_t count = 0;
        st = readVarUIntValue(count);
        if (!st) return st;
        if (count > options_.limits.maxSequenceElements) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray count exceeds maxSequenceElements", P());
        }
        const BulkPodKind srcKind = static_cast<BulkPodKind>(rawKind);
        const size_t srcElemSize = bulkPodElementSize(srcKind);
        uint64_t srcBytes = 0;
        if (!AllocationBudget::multiplyChecked(count, srcElemSize, srcBytes)) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray byte size overflow", P());
        }
        std::span<const uint8_t> raw;
        st = readSlice(srcBytes, raw);
        if (!st) return st;

        uint64_t dstBytes = 0;
        if (!AllocationBudget::multiplyChecked(count, sizeof(Elem), dstBytes)) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray destination overflow", P());
        }
        st = B().tryReserve(dstBytes, P());
        if (!st) return st;

        if (count == 0) {
            outSpan = {};
            return Status::ok();
        }
        outSpan = arena.allocateArray<Elem>(static_cast<size_t>(count));
        if (outSpan.empty()) {
            return Status::error(ErrorCode::AllocationLimitExceeded, "Arena capacity exceeded", P());
        }
        return decodeBulkPodElements<Elem>(srcKind, raw, outSpan.data(), static_cast<size_t>(count));
    }

    // Read a value payload whose wire type is `wireType` into `out` (with automatic type promotion).
    template <typename T>
    [[nodiscard]] Status readValue(WireType wireType, T& out) {
        using U = std::remove_cvref_t<T>;

        if constexpr (kIsFastScalar<U>) {
            if (!readScalarFast(wireType, out)) {
                return takePendingError();
            }
            return Status::ok();
        } else if constexpr (std::is_same_v<U, bool>) {
            return readBoolCompatible(wireType, out);
        } else if constexpr (std::is_same_v<U, int8_t> || std::is_same_v<U, int16_t> ||
                             std::is_same_v<U, int32_t> || std::is_same_v<U, int64_t>) {
            return readSignedIntCompatible<U>(wireType, out);
        } else if constexpr (std::is_same_v<U, uint8_t> || std::is_same_v<U, uint16_t> ||
                             std::is_same_v<U, uint32_t> || std::is_same_v<U, uint64_t>) {
            return readUnsignedIntCompatible<U>(wireType, out);
        } else if constexpr (std::is_enum_v<U>) {
            using Under = std::underlying_type_t<U>;
            Under raw = 0;
            Status st = Status::ok();
            if constexpr (std::is_signed_v<Under>) {
                st = readSignedIntCompatible<Under>(wireType, raw);
            } else {
                st = readUnsignedIntCompatible<Under>(wireType, raw);
            }
            if (st) {
                out = static_cast<U>(raw);
            }
            return st;
        } else if constexpr (std::is_same_v<U, float> || std::is_same_v<U, double>) {
            return readFloatCompatible<U>(wireType, out);
        } else if constexpr (std::is_same_v<U, std::string_view>) {
            // Zero-copy: the view points into the source buffer, which must outlive `out`.
            if (wireType != WireType::Bytes) {
                return Status::error(ErrorCode::TypeMismatch, "Expected Bytes for string_view", P());
            }
            if (!viewsAllowed_) {
                return Status::error(
                    ErrorCode::InvalidArgument,
                    "Zero-copy string_view fields require an uncompressed document",
                    P());
            }
            uint64_t len = 0;
            Status st = readVarUIntValue(len);
            if (!st) return st;
            if (len > options_.limits.maxStringBytes) {
                return Status::error(ErrorCode::LimitExceeded, "String length exceeds maxStringBytes", P());
            }
            std::span<const uint8_t> slice;
            st = readSlice(len, slice);
            if (!st) return st;
            out = std::string_view(reinterpret_cast<const char*>(slice.data()), slice.size());
            return Status::ok();
        } else if constexpr (kIsByteView<U>) {
            // Zero-copy byte span (U8/I8 BulkPodArray or Bytes); the source buffer must outlive `out`.
            if (!viewsAllowed_) {
                return Status::error(
                    ErrorCode::InvalidArgument,
                    "Zero-copy span fields require an uncompressed document",
                    P());
            }
            uint64_t count = 0;
            if (wireType == WireType::BulkPodArray) {
                uint8_t rawKind = 0;
                Status st = readU8(rawKind);
                if (!st) return st;
                if (rawKind != static_cast<uint8_t>(BulkPodKind::U8) && rawKind != static_cast<uint8_t>(BulkPodKind::I8)) {
                    return Status::error(ErrorCode::TypeMismatch, "Zero-copy byte span needs a U8/I8 BulkPodArray", P());
                }
                st = readVarUIntValue(count);
                if (!st) return st;
            } else if (wireType == WireType::Bytes) {
                Status st = readVarUIntValue(count);
                if (!st) return st;
            } else {
                return Status::error(ErrorCode::TypeMismatch, "Expected BulkPodArray or Bytes for byte span", P());
            }
            if (count > options_.limits.maxSequenceElements) {
                return Status::error(ErrorCode::LimitExceeded, "Byte span exceeds maxSequenceElements", P());
            }
            std::span<const uint8_t> slice;
            Status st = readSlice(count, slice);
            if (!st) return st;
            using Elem = typename U::element_type;
            out = U(reinterpret_cast<Elem*>(slice.data()), slice.size());
            return Status::ok();
        } else if constexpr (std::is_same_v<U, std::string>) {
            if (wireType != WireType::Bytes) {
                return Status::error(ErrorCode::TypeMismatch, "Expected Bytes for string", P());
            }
            uint64_t len = 0;
            Status st = readVarUIntValue(len);
            if (!st) return st;
            if (len > options_.limits.maxStringBytes) {
                return Status::error(ErrorCode::LimitExceeded, "String length exceeds maxStringBytes", P());
            }
            std::span<const uint8_t> slice;
            st = readSlice(len, slice);
            if (!st) return st;
            st = B().tryReserve(len, P());
            if (!st) return st;
            out.assign(reinterpret_cast<const char*>(slice.data()), slice.size());
            return Status::ok();
        } else if constexpr (kIsByteVector<U>) {
            if (wireType == WireType::Bytes) {
                uint64_t len = 0;
                Status st = readVarUIntValue(len);
                if (!st) return st;
                if (len > options_.limits.maxSequenceElements) {
                    return Status::error(ErrorCode::LimitExceeded, "Byte buffer exceeds maxSequenceElements", P());
                }
                std::span<const uint8_t> slice;
                st = readSlice(len, slice);
                if (!st) return st;
                st = B().tryReserve(len, P());
                if (!st) return st;
                out.resize(slice.size());
                if (!slice.empty()) {
                    bulkCopyBytes(out.data(), slice.data(), slice.size());
                }
                return Status::ok();
            }
            if constexpr (std::is_same_v<U, std::vector<uint8_t>>) {
                if (wireType == WireType::BulkPodArray) {
                    return readBulkPodVector(out);
                }
            }
            return Status::error(ErrorCode::TypeMismatch, "Expected Bytes for byte vector", P());
        } else if constexpr (kIsStdVector<U>) {
            using Elem = typename U::value_type;
            if constexpr (kIsBulkPodElement<Elem>) {
                if (wireType == WireType::BulkPodArray) {
                    return readBulkPodVector(out);
                }
                if (wireType == WireType::Sequence) {
                    return readSequenceVector(out);
                }
                return Status::error(ErrorCode::TypeMismatch, "Expected BulkPodArray or Sequence", P());
            } else {
                if (wireType != WireType::Sequence) {
                    return Status::error(ErrorCode::TypeMismatch, "Expected Sequence for vector", P());
                }
                return readSequenceVector(out);
            }
        } else if constexpr (kIsStdArray<U>) {
            using Elem = typename U::value_type;
            if constexpr (kIsBulkPodElement<Elem>) {
                if (wireType == WireType::BulkPodArray) {
                    return readBulkPodArrayFixed(out);
                }
                if (wireType == WireType::Sequence) {
                    return readSequenceArrayFixed(out);
                }
                return Status::error(ErrorCode::TypeMismatch, "Expected BulkPodArray or Sequence for array", P());
            } else {
                if (wireType != WireType::Sequence) {
                    return Status::error(ErrorCode::TypeMismatch, "Expected Sequence for array", P());
                }
                return readSequenceArrayFixed(out);
            }
        } else if constexpr (kIsMapLike<U>) {
            if (wireType != WireType::Map) {
                return Status::error(ErrorCode::TypeMismatch, "Expected Map", P());
            }
            return readMap(out);
        } else if constexpr (kIsStdOptional<U>) {
            if (wireType != WireType::Optional) {
                return Status::error(ErrorCode::TypeMismatch, "Expected Optional", P());
            }
            return readOptional(out);
        } else if constexpr (kIsStdVariant<U>) {
            if (wireType != WireType::Variant) {
                return Status::error(ErrorCode::TypeMismatch, "Expected Variant", P());
            }
            return readVariant(out);
        } else if constexpr (kIsSmartPtr<U>) {
            if (wireType != WireType::Variant) {
                return Status::error(ErrorCode::TypeMismatch, "Expected Variant for smart pointer", P());
            }
            return readSmartPtr(out);
        } else if constexpr (HasTypeSchema<U>) {
            if (wireType != WireType::Struct) {
                return Status::error(ErrorCode::TypeMismatch, "Expected Struct", P());
            }
            return readStruct(out);
        } else {
            static_assert(HasTypeSchema<U>, "Unsupported type in BinaryReader::readValue");
            return Status::error(ErrorCode::InternalError, "Unsupported type");
        }
    }

    template <HasTypeSchema T>
    [[nodiscard]] Status readStruct(T& out) {
        if (depth_ + 1 > options_.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded", P());
        }
        uint64_t byteSize = 0;
        if (!fastVarU(byteSize)) return takePendingError();
        if (byteSize > remaining()) {
            return Status::error(ErrorCode::UnexpectedEof, "Slice length exceeds remaining buffer", P());
        }
        const std::span<const uint8_t> bodySlice(data_ + pos_, static_cast<size_t>(byteSize));
        pos_ += static_cast<size_t>(byteSize);

        if (options_.migrations == nullptr) {
            return readStructBodyDirect(bodySlice, out);
        }

        // Peek schema version to check if a migration chain is needed (Jalon 3 hook).
        size_t peekPos = 0;
        uint64_t fileVersionU64 = 0;
        Status st = readVarUInt(bodySlice.data(), bodySlice.size(), peekPos, fileVersionU64, P());
        if (!st) return st;
        if (fileVersionU64 > static_cast<uint64_t>((std::numeric_limits<SchemaVersion>::max)())) {
            return Status::error(ErrorCode::InvalidFormat, "Struct schema version exceeds 32 bits", P());
        }
        const SchemaVersion fileVersion = static_cast<SchemaVersion>(fileVersionU64);

        if (options_.migrations != nullptr && fileVersion != TypeSchema<T>::kVersion) {
            Status migStatus = tryMigrateStruct(bodySlice, fileVersion, out);
            if (migStatus.code != ErrorCode::MigrationNotFound) {
                return migStatus;
            }
            // If no explicit migration was registered for this version, fall through to
            // automatic field-ID schema evolution!
        }

        return readStructBodyDirect(bodySlice, out);
    }

    template <HasTypeSchema T>
    [[nodiscard]] Status readStructBodyDirect(std::span<const uint8_t> bodySlice, T& out) {
        BinaryReader body = makeSubReader(bodySlice, depth_ + 1);
        uint64_t schemaVersion = 0;
        if (!body.fastVarU(schemaVersion)) return body.takePendingError();
        if (schemaVersion > static_cast<uint64_t>((std::numeric_limits<SchemaVersion>::max)())) {
            return Status::error(ErrorCode::InvalidFormat, "Struct schema version exceeds 32 bits", P());
        }

        uint64_t fieldCount = 0;
        if (!body.fastVarU(fieldCount)) return body.takePendingError();
        if (fieldCount > options_.limits.maxStructFields) {
            return Status::error(ErrorCode::LimitExceeded, "Struct field count exceeds maxStructFields", P());
        }
        // Each field requires at least 3 bytes (FieldId u16 + WireType u8).
        if (fieldCount > body.remaining() / 3) {
            return Status::error(ErrorCode::UnexpectedEof, "Declared struct fieldCount exceeds buffer size", P());
        }

        // Fields are decoded in place while they arrive in schema order (the common case: one
        // pass, no skip). On the first mismatch the remaining fields are indexed by FieldId
        // (skip only, no payload copy) and matched from that index. Small structs keep the index
        // on the stack; larger ones fall back to a heap vector.
        if (fieldCount > IncomingFields::kInline) {
            Status budgetSt = B().tryReserve(fieldCount * sizeof(IncomingField), P());
            if (!budgetSt) return budgetSt;
        }
        IncomingFields incoming(static_cast<size_t>(fieldCount));
        UnknownFieldsBag* unknownBag = nullptr;
        Status visitError = Status::ok();

        StructReadVisitor<T> visitor(body, out, incoming, unknownBag, visitError);
        describeType<T>(visitor);
        if (!visitError) {
            return visitError;
        }
        if (!body.indexRemainingFields(incoming)) {
            return body.takePendingError();
        }
        if (body.remaining() != 0) {
            return Status::error(ErrorCode::InvalidFormat, "Trailing unconsumed bytes in Struct body", P());
        }
        if (!incoming.ascending && hasDuplicateFieldIds(incoming)) {
            return Status::error(ErrorCode::InvalidFormat, "Duplicate FieldId in struct", P());
        }

        if (unknownBag != nullptr) {
            unknownBag->clear();
        }
        for (size_t i = 0; i < incoming.count; ++i) {
            const IncomingField& f = incoming.data[i];
            if (!f.consumed) {
                if (!options_.limits.allowUnknownFields) {
                    return Status::error(
                        ErrorCode::InvalidFormat,
                        "Unknown FieldId encountered with allowUnknownFields=false",
                        P());
                }
                if (unknownBag != nullptr) {
                    Status st = B().tryReserve(f.size, P());
                    if (!st) return st;
                    UnknownField uf;
                    uf.id = f.id;
                    uf.wireType = f.wireType;
                    const uint8_t* raw = body.data_ + f.offset;
                    uf.rawPayload.assign(raw, raw + f.size);
                    unknownBag->addOrReplace(std::move(uf));
                }
            }
        }
        return Status::ok();
    }

    // Read a complete framed .cykive document (header + checksum + optional decompression + optional schema skip + root struct).
    template <HasTypeSchema T>
    [[nodiscard]] static Status readDocument(
        std::span<const uint8_t> fileBytes,
        T& out,
        const ReadOptions& opts = {}) {
        CYKIVE_TRACE_SCOPE("CyKive.Binary.Read");
        CYKIVE_TRACE_VALUE(binaryReadBytes, fileBytes.size());
        FileHeader header;
        Status st = decodeFileHeader(fileBytes, header);
        if (!st) return st;

        if (opts.limits.verifyRootTypeId && header.rootTypeId != typeIdOf<T>()) {
            return Status::error(
                ErrorCode::TypeMismatch,
                "Document rootTypeId does not match requested type " +
                    std::string(TypeSchema<T>::kTypeName));
        }

        if (header.payloadSize != fileBytes.size() - kFileHeaderSize) {
            return Status::error(ErrorCode::UnexpectedEof, "Header payloadSize does not match buffer size");
        }

        const std::span<const uint8_t> rawPayload(
            fileBytes.data() + kFileHeaderSize,
            static_cast<size_t>(header.payloadSize));

        st = verifyPayloadChecksum(header, rawPayload, opts.limits);
        if (!st) return st;

        std::vector<uint8_t> decompressedStorage;
        std::span<const uint8_t> bodySpan = rawPayload;

        if (hasFlag(header.flags, HeaderFlags::CompressedBlocks)) {
            if (opts.compression == nullptr) {
                return Status::error(
                    ErrorCode::CompressionError,
                    "Document is compressed but no ICompressionCodec was provided in ReadOptions");
            }
            if (rawPayload.size() < 4) {
                return Status::error(ErrorCode::UnexpectedEof, "Truncated compressed payload header");
            }
            const uint32_t codecId = loadLe32(rawPayload.data());
            if (codecId != opts.compression->codecId()) {
                return Status::error(ErrorCode::CompressionError, "Compression codec ID mismatch");
            }
            size_t pos = 4;
            uint64_t uncompressedSize = 0;
            st = readVarUInt(rawPayload.data(), rawPayload.size(), pos, uncompressedSize);
            if (!st) return st;

            st = opts.compression->decompress(
                rawPayload.subspan(pos),
                uncompressedSize,
                decompressedStorage,
                opts.limits);
            if (!st) return st;
            bodySpan = decompressedStorage;
        }

        BinaryReader reader(bodySpan, opts);
        reader.viewsAllowed_ = decompressedStorage.empty();
        if (hasFlag(header.flags, HeaderFlags::EmbeddedSchema)) {
            uint64_t schemaBytes = 0;
            st = reader.readVarUIntValue(schemaBytes);
            if (!st) return st;
            std::span<const uint8_t> skippedSchema;
            st = reader.readSlice(schemaBytes, skippedSchema);
            if (!st) return st;
        }

        st = reader.readStruct(out);
        if (!st) return st;
        if (reader.remaining() != 0) {
            return Status::error(ErrorCode::InvalidFormat, "Trailing unconsumed bytes after root Struct");
        }
        return Status::ok();
    }

    template <HasTypeSchema T>
    [[nodiscard]] static Result<T> readDocument(
        std::span<const uint8_t> fileBytes,
        const ReadOptions& opts = {}) {
        T obj{};
        Status st = readDocument(fileBytes, obj, opts);
        if (!st) {
            return st;
        }
        return obj;
    }

    // Validates the XXH64 payload checksum. A document whose HasChecksum flag is cleared must
    // carry a zero checksum slot, so flipping that single header bit cannot silently disable
    // verification; ReadLimits::requireChecksum additionally rejects unchecked documents.
    [[nodiscard]] static Status verifyPayloadChecksum(
        const FileHeader& header,
        std::span<const uint8_t> rawPayload,
        const ReadLimits& limits) {
        if (!hasFlag(header.flags, HeaderFlags::HasChecksum)) {
            if (header.checksumXxh64 != 0) {
                return Status::error(
                    ErrorCode::ChecksumMismatch,
                    "Header carries a checksum but its HasChecksum flag is cleared");
            }
            if (limits.requireChecksum) {
                return Status::error(ErrorCode::ChecksumMismatch, "Document has no checksum (requireChecksum)");
            }
            return Status::ok();
        }
        if (limits.verifyChecksum) {
            const uint64_t actual = xxh64(rawPayload.data(), rawPayload.size(), 0ULL);
            if (actual != header.checksumXxh64) {
                return Status::error(ErrorCode::ChecksumMismatch, "XXH64 payload checksum mismatch");
            }
        }
        return Status::ok();
    }

private:
    // Deliberately without member initializers: the inline array is filled before use and
    // must not be zeroed for every struct read.
    struct IncomingField {
        FieldId id;
        WireType wireType;
        bool consumed;
        size_t offset; // payload offset in the struct body reader
        size_t size;
    };

    struct IncomingFields {
        static constexpr size_t kInline = 16;
        std::array<IncomingField, kInline> inlineStorage;
        std::vector<IncomingField> heap;
        IncomingField* data = nullptr;
        size_t count = 0;
        size_t indexed = 0;      // fields [0, indexed) have been parsed from the stream
        bool streaming = true;   // still decoding in stream order
        bool ascending = true;   // stream ids strictly ascending so far

        explicit IncomingFields(size_t n) : count(n) {
            if (n <= kInline) {
                data = inlineStorage.data();
            } else {
                heap.resize(n);
                data = heap.data();
            }
        }
        IncomingFields(const IncomingFields&) = delete;
        IncomingFields& operator=(const IncomingFields&) = delete;
    };

    // Parses the next field header (le16 id + wire type) into incoming.data[incoming.indexed].
    bool parseFieldHeader(IncomingFields& incoming) {
        if (remaining() < 3) {
            return failFast(ErrorCode::UnexpectedEof, "Unexpected EOF reading struct field header");
        }
        const uint16_t fid = loadLe16(data_ + pos_);
        const uint8_t rawWt = data_[pos_ + 2];
        if (fid == kInvalidFieldId) {
            return failFast(ErrorCode::InvalidFormat, "FieldId 0 is reserved");
        }
        if (!isValidWireType(rawWt)) {
            return failFast(ErrorCode::InvalidFormat, "Invalid WireType in struct field");
        }
        pos_ += 3;
        const size_t i = incoming.indexed;
        if (i > 0 && fid <= incoming.data[i - 1].id) {
            incoming.ascending = false;
        }
        IncomingField& f = incoming.data[i];
        f.id = fid;
        f.wireType = static_cast<WireType>(rawWt);
        f.consumed = false;
        f.offset = pos_;
        f.size = 0;
        return true;
    }

    // Indexes every field not yet parsed (skip only) and leaves streaming mode.
    bool indexRemainingFields(IncomingFields& incoming) {
        incoming.streaming = false;
        while (incoming.indexed < incoming.count) {
            if (!parseFieldHeader(incoming)) return false;
            IncomingField& f = incoming.data[incoming.indexed];
            if (!skipFast(f.wireType)) return false;
            f.size = pos_ - f.offset;
            ++incoming.indexed;
        }
        return true;
    }

    // Decodes `dst` from the current position (no upper bound other than the struct body).
    template <typename MemberT>
    bool readFieldInPlace(WireType wt, MemberT& dst) {
        if constexpr (kIsFastScalar<MemberT>) {
            return readScalarFast(wt, dst);
        } else {
            Status st = readValue(wt, dst);
            if (!st) {
                pendingError_ = std::move(st);
                return false;
            }
            return true;
        }
    }

    [[nodiscard]] static bool hasDuplicateFieldIds(const IncomingFields& incoming) {
        if (incoming.count <= 32) {
            for (size_t i = 1; i < incoming.count; ++i) {
                for (size_t j = 0; j < i; ++j) {
                    if (incoming.data[i].id == incoming.data[j].id) {
                        return true;
                    }
                }
            }
            return false;
        }
        std::vector<FieldId> ids(incoming.count);
        for (size_t i = 0; i < incoming.count; ++i) {
            ids[i] = incoming.data[i].id;
        }
        std::sort(ids.begin(), ids.end());
        return std::adjacent_find(ids.begin(), ids.end()) != ids.end();
    }

    // Reads `wt` from exactly the bytes [offset, offset + size) of this reader (already
    // validated by skipFast) in place, without creating a sub-reader. Errors go to
    // pendingError_.
    template <typename MemberT>
    [[nodiscard]] bool readFieldPayload(WireType wt, size_t offset, size_t size, MemberT& dst) {
        const size_t savedPos = pos_;
        const size_t savedSize = size_;
        const size_t end = offset + size;
        pos_ = offset;
        size_ = end;
        bool ok = false;
        if constexpr (kIsFastScalar<MemberT>) {
            ok = readScalarFast(wt, dst);
        } else {
            Status st = readValue(wt, dst);
            ok = st.isOk();
            if (!ok) {
                pendingError_ = std::move(st);
            }
        }
        if (ok && pos_ != end) {
            ok = failFast(ErrorCode::InvalidFormat, "Field payload not fully consumed");
        }
        size_ = savedSize;
        pos_ = savedPos;
        return ok;
    }

    template <typename T>
    struct StructReadVisitor : SchemaVisitorBase<StructReadVisitor<T>> {
        static constexpr bool kLightweightFieldMeta = true;

        BinaryReader& body;
        T& out;
        IncomingFields& incoming;
        UnknownFieldsBag*& unknownBag;
        Status& visitError;
        size_t cursor = 0;

        StructReadVisitor(
            BinaryReader& b,
            T& o,
            IncomingFields& inc,
            UnknownFieldsBag*& bag,
            Status& err)
            : body(b), out(o), incoming(inc), unknownBag(bag), visitError(err) {}

        template <typename Owner, typename MemberT>
        void onField(const FieldInfo& info, MemberT Owner::* ptr, const MemberT* defaultVal) {
            if (!visitError.isOk()) {
                return;
            }
            if (hasFlag(info.flags, FieldFlags::Transient)) {
                if constexpr (std::is_copy_assignable_v<MemberT>) {
                    if (defaultVal != nullptr) {
                        out.*ptr = *defaultVal;
                    }
                }
                return;
            }
            if (incoming.streaming) {
                if (incoming.indexed < incoming.count && body.remaining() >= 3 &&
                    loadLe16(body.data_ + body.pos_) == info.id) {
                    if (!body.parseFieldHeader(incoming)) {
                        visitError = body.takePendingError();
                        return;
                    }
                    IncomingField& f = incoming.data[incoming.indexed];
                    f.consumed = true;
                    if (!body.readFieldInPlace(f.wireType, out.*ptr)) {
                        Status rst = body.takePendingError();
                        prependStatusPathField(rst, info.name);
                        visitError = std::move(rst);
                        return;
                    }
                    f.size = body.pos_ - f.offset;
                    ++incoming.indexed;
                    cursor = incoming.indexed;
                    return;
                }
                // Out of order, absent (older stream) or unknown field ahead: index the rest.
                if (!body.indexRemainingFields(incoming)) {
                    visitError = body.takePendingError();
                    return;
                }
            }
            IncomingField* match = nullptr;
            // Fields are normally stored in ascending id order and declared in the same order,
            // so the next field is almost always the one we are looking for.
            if (cursor < incoming.count && incoming.data[cursor].id == info.id) {
                match = &incoming.data[cursor++];
            } else {
                for (size_t i = 0; i < incoming.count; ++i) {
                    if (incoming.data[i].id == info.id) {
                        match = &incoming.data[i];
                        cursor = i + 1;
                        break;
                    }
                }
            }
            if (match != nullptr) {
                match->consumed = true;
                if (!body.readFieldPayload(match->wireType, match->offset, match->size, out.*ptr)) {
                    Status rst = body.takePendingError();
                    prependStatusPathField(rst, info.name);
                    visitError = std::move(rst);
                }
                return;
            }
            // Field absent in older stream -> apply schema default value if provided.
            if constexpr (std::is_copy_assignable_v<MemberT>) {
                if (defaultVal != nullptr) {
                    out.*ptr = *defaultVal;
                }
            }
        }

        template <typename Owner, typename BagT>
        void onUnknownFields(BagT Owner::* bagPtr) {
            unknownBag = &(out.*bagPtr);
        }
    };

    template <HasTypeSchema T>
    [[nodiscard]] Status tryMigrateStruct(
        std::span<const uint8_t> bodySlice,
        SchemaVersion fileVersion,
        T& out) {
        if (options_.migrations == nullptr) {
            return Status::error(ErrorCode::MigrationNotFound, "No migration registry attached");
        }
        return options_.migrations->executeBinaryMigration(
            typeIdOf<T>(), fileVersion, TypeSchema<T>::kVersion, *this, bodySlice, &out);
    }

    [[nodiscard]] Status readBoolCompatible(WireType wt, bool& out) {
        if (wt == WireType::VarIntUnsigned) {
            uint64_t v = 0;
            Status st = readVarUIntValue(v);
            if (!st) return st;
            out = (v != 0);
            return Status::ok();
        }
        if (wt == WireType::VarIntSigned) {
            int64_t v = 0;
            Status st = readVarSIntValue(v);
            if (!st) return st;
            out = (v != 0);
            return Status::ok();
        }
        return Status::error(ErrorCode::TypeMismatch, "Incompatible WireType for bool", P());
    }

    template <typename IntT>
    [[nodiscard]] Status readSignedIntCompatible(WireType wt, IntT& out) {
        int64_t wide = 0;
        if (wt == WireType::VarIntSigned) {
            Status st = readVarSIntValue(wide);
            if (!st) return st;
        } else if (wt == WireType::VarIntUnsigned) {
            uint64_t u = 0;
            Status st = readVarUIntValue(u);
            if (!st) return st;
            if (!checkedUInt64ToInt64(u, wide)) {
                return Status::error(ErrorCode::TypeMismatch, "Unsigned integer overflows signed int64", P());
            }
        } else if (wt == WireType::Fixed32) {
            uint32_t bits = 0;
            Status st = readLe32(bits);
            if (!st) return st;
            if (!checkedDoubleToInt64(static_cast<double>(leBitsToFloat(bits)), wide, false)) {
                return Status::error(ErrorCode::TypeMismatch, "Float out of range for signed integer", P());
            }
        } else if (wt == WireType::Fixed64) {
            uint64_t bits = 0;
            Status st = readLe64(bits);
            if (!st) return st;
            if (!checkedDoubleToInt64(leBitsToDouble(bits), wide, false)) {
                return Status::error(ErrorCode::TypeMismatch, "Double out of range for signed integer", P());
            }
        } else {
            return Status::error(ErrorCode::TypeMismatch, "Incompatible WireType for signed int", P());
        }
        if (!checkedNarrowSigned<IntT>(wide, out)) {
            return Status::error(ErrorCode::TypeMismatch, "Signed integer out of range for target type", P());
        }
        return Status::ok();
    }

    template <typename UIntT>
    [[nodiscard]] Status readUnsignedIntCompatible(WireType wt, UIntT& out) {
        uint64_t wide = 0;
        if (wt == WireType::VarIntUnsigned) {
            Status st = readVarUIntValue(wide);
            if (!st) return st;
        } else if (wt == WireType::VarIntSigned) {
            int64_t v = 0;
            Status st = readVarSIntValue(v);
            if (!st) return st;
            if (v < 0) {
                return Status::error(ErrorCode::TypeMismatch, "Negative value cannot promote to unsigned int", P());
            }
            wide = static_cast<uint64_t>(v);
        } else if (wt == WireType::Fixed32) {
            uint32_t bits = 0;
            Status st = readLe32(bits);
            if (!st) return st;
            if (!checkedDoubleToUInt64(static_cast<double>(leBitsToFloat(bits)), wide, false)) {
                return Status::error(ErrorCode::TypeMismatch, "Float out of range for unsigned integer", P());
            }
        } else if (wt == WireType::Fixed64) {
            uint64_t bits = 0;
            Status st = readLe64(bits);
            if (!st) return st;
            if (!checkedDoubleToUInt64(leBitsToDouble(bits), wide, false)) {
                return Status::error(ErrorCode::TypeMismatch, "Double out of range for unsigned integer", P());
            }
        } else {
            return Status::error(ErrorCode::TypeMismatch, "Incompatible WireType for unsigned int", P());
        }
        if (!checkedNarrowUnsigned<UIntT>(wide, out)) {
            return Status::error(ErrorCode::TypeMismatch, "Unsigned integer out of range for target type", P());
        }
        return Status::ok();
    }

    template <typename FloatT>
    [[nodiscard]] Status readFloatCompatible(WireType wt, FloatT& out) {
        if (wt == WireType::Fixed32) {
            uint32_t bits = 0;
            Status st = readLe32(bits);
            if (!st) return st;
            out = static_cast<FloatT>(leBitsToFloat(bits));
            return Status::ok();
        }
        if (wt == WireType::Fixed64) {
            uint64_t bits = 0;
            Status st = readLe64(bits);
            if (!st) return st;
            const double d = leBitsToDouble(bits);
            if constexpr (std::is_same_v<FloatT, float>) {
                if (!checkedDoubleToFloat(d, out)) {
                    return Status::error(ErrorCode::TypeMismatch, "Double overflows float32", P());
                }
            } else {
                out = d;
            }
            return Status::ok();
        }
        if (wt == WireType::VarIntSigned) {
            int64_t v = 0;
            Status st = readVarSIntValue(v);
            if (!st) return st;
            out = static_cast<FloatT>(v);
            return Status::ok();
        }
        if (wt == WireType::VarIntUnsigned) {
            uint64_t v = 0;
            Status st = readVarUIntValue(v);
            if (!st) return st;
            out = static_cast<FloatT>(v);
            return Status::ok();
        }
        return Status::error(ErrorCode::TypeMismatch, "Incompatible WireType for floating-point", P());
    }

    template <typename SrcVal, typename DstElem>
    [[nodiscard]] static bool checkedBulkConvert(SrcVal v, DstElem& out) noexcept {
        if constexpr (std::is_same_v<SrcVal, DstElem>) {
            out = v;
            return true;
        } else if constexpr (std::is_floating_point_v<DstElem>) {
            if constexpr (std::is_same_v<SrcVal, double> && std::is_same_v<DstElem, float>) {
                return checkedDoubleToFloat(v, out);
            } else {
                out = static_cast<DstElem>(v);
                return true;
            }
        } else if constexpr (std::is_signed_v<DstElem>) {
            int64_t wide = 0;
            if constexpr (std::is_floating_point_v<SrcVal>) {
                if (!checkedDoubleToInt64(static_cast<double>(v), wide, false)) return false;
            } else if constexpr (std::is_unsigned_v<SrcVal>) {
                if (!checkedUInt64ToInt64(static_cast<uint64_t>(v), wide)) return false;
            } else {
                wide = static_cast<int64_t>(v);
            }
            return checkedNarrowSigned<DstElem>(wide, out);
        } else {
            uint64_t wide = 0;
            if constexpr (std::is_floating_point_v<SrcVal>) {
                if (!checkedDoubleToUInt64(static_cast<double>(v), wide, false)) return false;
            } else if constexpr (std::is_signed_v<SrcVal>) {
                if (v < 0) return false;
                wide = static_cast<uint64_t>(v);
            } else {
                wide = static_cast<uint64_t>(v);
            }
            return checkedNarrowUnsigned<DstElem>(wide, out);
        }
    }

    template <typename DstElem>
    [[nodiscard]] Status decodeBulkPodElements(
        BulkPodKind srcKind,
        std::span<const uint8_t> raw,
        DstElem* dst,
        size_t count) const {
        if constexpr (kNativeLittleEndianFastPath) {
            if (srcKind == BulkPodTraits<DstElem>::kKind) {
                bulkCopyBytes(dst, raw.data(), raw.size());
                return Status::ok();
            }
        }
        const uint8_t* src = raw.data();
        switch (srcKind) {
            case BulkPodKind::U8:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(src[i], dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod U8 conversion out of range", P());
                return Status::ok();
            case BulkPodKind::I8:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(static_cast<int8_t>(src[i]), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod I8 conversion out of range", P());
                return Status::ok();
            case BulkPodKind::U16:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(loadLe16(src + i * 2), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod U16 conversion out of range", P());
                return Status::ok();
            case BulkPodKind::I16:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(static_cast<int16_t>(loadLe16(src + i * 2)), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod I16 conversion out of range", P());
                return Status::ok();
            case BulkPodKind::U32:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(loadLe32(src + i * 4), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod U32 conversion out of range", P());
                return Status::ok();
            case BulkPodKind::I32:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(static_cast<int32_t>(loadLe32(src + i * 4)), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod I32 conversion out of range", P());
                return Status::ok();
            case BulkPodKind::U64:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(loadLe64(src + i * 8), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod U64 conversion out of range", P());
                return Status::ok();
            case BulkPodKind::I64:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(static_cast<int64_t>(loadLe64(src + i * 8)), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod I64 conversion out of range", P());
                return Status::ok();
            case BulkPodKind::F32:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(leBitsToFloat(loadLe32(src + i * 4)), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod F32 conversion out of range", P());
                return Status::ok();
            case BulkPodKind::F64:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(leBitsToDouble(loadLe64(src + i * 8)), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod F64 conversion out of range", P());
                return Status::ok();
        }
        return Status::error(ErrorCode::InvalidFormat, "Unknown BulkPodKind", P());
    }

    template <typename Elem>
    [[nodiscard]] Status readBulkPodVector(std::vector<Elem>& out) {
        uint8_t rawKind = 0;
        Status st = readU8(rawKind);
        if (!st) return st;
        if (!isValidBulkPodKind(rawKind)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid BulkPodKind", P());
        }
        uint64_t count = 0;
        st = readVarUIntValue(count);
        if (!st) return st;
        if (count > options_.limits.maxSequenceElements) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray count exceeds maxSequenceElements", P());
        }
        const BulkPodKind srcKind = static_cast<BulkPodKind>(rawKind);
        const size_t srcElemSize = bulkPodElementSize(srcKind);
        uint64_t srcBytes = 0;
        if (!AllocationBudget::multiplyChecked(count, srcElemSize, srcBytes)) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray byte size overflow", P());
        }
        std::span<const uint8_t> raw;
        st = readSlice(srcBytes, raw);
        if (!st) return st;

        uint64_t dstBytes = 0;
        if (!AllocationBudget::multiplyChecked(count, sizeof(Elem), dstBytes)) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray allocation overflow", P());
        }
        st = B().tryReserve(dstBytes, P());
        if (!st) return st;

        out.resize(static_cast<size_t>(count));
        if (count == 0) {
            return Status::ok();
        }
        return decodeBulkPodElements<Elem>(srcKind, raw, out.data(), static_cast<size_t>(count));
    }

    template <typename Elem, size_t N>
    [[nodiscard]] Status readBulkPodArrayFixed(std::array<Elem, N>& out) {
        uint8_t rawKind = 0;
        Status st = readU8(rawKind);
        if (!st) return st;
        if (!isValidBulkPodKind(rawKind)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid BulkPodKind", P());
        }
        uint64_t count = 0;
        st = readVarUIntValue(count);
        if (!st) return st;
        if (count > options_.limits.maxSequenceElements) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray count exceeds limit", P());
        }
        const BulkPodKind srcKind = static_cast<BulkPodKind>(rawKind);
        const size_t srcElemSize = bulkPodElementSize(srcKind);
        uint64_t srcBytes = 0;
        if (!AllocationBudget::multiplyChecked(count, srcElemSize, srcBytes)) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray byte size overflow", P());
        }
        std::span<const uint8_t> raw;
        st = readSlice(srcBytes, raw);
        if (!st) return st;

        out.fill(Elem{});
        const size_t toRead = static_cast<size_t>(count < N ? count : N);
        if (toRead == 0) {
            return Status::ok();
        }
        return decodeBulkPodElements<Elem>(srcKind, raw.subspan(0, toRead * srcElemSize), out.data(), toRead);
    }

    template <typename Elem>
    [[nodiscard]] Status readSequenceVector(std::vector<Elem>& out) {
        if (depth_ + 1 > options_.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in Sequence", P());
        }
        uint64_t byteSize = 0;
        Status st = readVarUIntValue(byteSize);
        if (!st) return st;
        std::span<const uint8_t> slice;
        st = readSlice(byteSize, slice);
        if (!st) return st;

        BinaryReader sub = makeSubReader(slice, depth_ + 1);
        uint64_t count = 0;
        st = sub.readVarUIntValue(count);
        if (!st) return st;
        if (count > options_.limits.maxSequenceElements) {
            return Status::error(ErrorCode::LimitExceeded, "Sequence count exceeds maxSequenceElements", P());
        }
        uint8_t rawElemWt = 0;
        st = sub.readU8(rawElemWt);
        if (!st) return st;
        if (!isValidWireType(rawElemWt)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid element WireType in Sequence", P());
        }
        const WireType elemWt = static_cast<WireType>(rawElemWt);
        if (elemWt == WireType::Null && count > 0) {
            // No supported element type decodes from Null; rejecting here also prevents a
            // ~10-byte input from forcing a huge zero-filled allocation.
            return Status::error(ErrorCode::TypeMismatch, "Null element WireType in Sequence", P());
        }
        if (count > sub.remaining()) {
            return Status::error(ErrorCode::UnexpectedEof, "Sequence element count exceeds remaining bytes", P());
        }
        uint64_t reserveBytes = 0;
        if (!AllocationBudget::multiplyChecked(count, sizeof(Elem), reserveBytes)) {
            return Status::error(ErrorCode::LimitExceeded, "Sequence allocation overflow", P());
        }
        st = sub.B().tryReserve(reserveBytes, P());
        if (!st) return st;

        out.clear();
        out.resize(static_cast<size_t>(count));
        for (size_t i = 0; i < static_cast<size_t>(count); ++i) {
            st = sub.readValue(elemWt, out[i]);
            if (!st) {
                prependStatusPathIndex(st, i);
                return st;
            }
        }
        if (sub.remaining() != 0) {
            return trailingBytesError("Trailing unconsumed bytes in Sequence");
        }
        return Status::ok();
    }

    template <typename Elem, size_t N>
    [[nodiscard]] Status readSequenceArrayFixed(std::array<Elem, N>& out) {
        if (depth_ + 1 > options_.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in Array", P());
        }
        uint64_t byteSize = 0;
        Status st = readVarUIntValue(byteSize);
        if (!st) return st;
        std::span<const uint8_t> slice;
        st = readSlice(byteSize, slice);
        if (!st) return st;

        BinaryReader sub = makeSubReader(slice, depth_ + 1);
        uint64_t count = 0;
        st = sub.readVarUIntValue(count);
        if (!st) return st;
        if (count > options_.limits.maxSequenceElements) {
            return Status::error(ErrorCode::LimitExceeded, "Array sequence count exceeds limit", P());
        }
        uint8_t rawElemWt = 0;
        st = sub.readU8(rawElemWt);
        if (!st) return st;
        if (!isValidWireType(rawElemWt)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid element WireType in Array", P());
        }
        const WireType elemWt = static_cast<WireType>(rawElemWt);
        if (elemWt == WireType::Null && count > 0) {
            return Status::error(ErrorCode::TypeMismatch, "Null element WireType in fixed array Sequence", P());
        }
        if (count > sub.remaining()) {
            return Status::error(ErrorCode::UnexpectedEof, "Array sequence element count exceeds remaining bytes", P());
        }
        for (size_t i = 0; i < N; ++i) {
            out[i] = Elem{};
        }
        for (uint64_t i = 0; i < count; ++i) {
            if (i < N) {
                st = sub.readValue(elemWt, out[static_cast<size_t>(i)]);
            } else {
                st = sub.skipWireValue(elemWt);
            }
            if (!st) {
                prependStatusPathIndex(st, static_cast<size_t>(i));
                return st;
            }
        }
        if (sub.remaining() != 0) {
            return trailingBytesError("Trailing unconsumed bytes in Array");
        }
        return Status::ok();
    }

    template <typename MapT>
    [[nodiscard]] Status readMap(MapT& out) {
        if (depth_ + 1 > options_.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in Map", P());
        }
        uint64_t byteSize = 0;
        Status st = readVarUIntValue(byteSize);
        if (!st) return st;
        std::span<const uint8_t> slice;
        st = readSlice(byteSize, slice);
        if (!st) return st;

        BinaryReader sub = makeSubReader(slice, depth_ + 1);
        uint64_t count = 0;
        st = sub.readVarUIntValue(count);
        if (!st) return st;
        if (count > options_.limits.maxSequenceElements) {
            return Status::error(ErrorCode::LimitExceeded, "Map entry count exceeds limit", P());
        }
        uint8_t rawKeyWt = 0, rawValWt = 0;
        st = sub.readU8(rawKeyWt);
        if (!st) return st;
        st = sub.readU8(rawValWt);
        if (!st) return st;
        if (!isValidWireType(rawKeyWt) || !isValidWireType(rawValWt)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid WireType in Map", P());
        }
        if (count > sub.remaining() / 2) {
            return Status::error(ErrorCode::UnexpectedEof, "Map entry count exceeds remaining bytes", P());
        }
        using KeyT = typename MapT::key_type;
        using ValT = typename MapT::mapped_type;
        uint64_t reserveBytes = 0;
        if (!AllocationBudget::multiplyChecked(count, sizeof(KeyT) + sizeof(ValT), reserveBytes)) {
            return Status::error(ErrorCode::LimitExceeded, "Map allocation overflow", P());
        }
        st = sub.B().tryReserve(reserveBytes, P());
        if (!st) return st;

        out.clear();
        for (uint64_t i = 0; i < count; ++i) {
            KeyT k{};
            ValT v{};
            st = sub.readValue(static_cast<WireType>(rawKeyWt), k);
            if (st) {
                st = sub.readValue(static_cast<WireType>(rawValWt), v);
            }
            if (!st) {
                prependStatusPathIndex(st, static_cast<size_t>(i));
                return st;
            }
            if (!out.emplace(std::move(k), std::move(v)).second) {
                return Status::error(ErrorCode::InvalidFormat, "Duplicate key in Map", P());
            }
        }
        if (sub.remaining() != 0) {
            return trailingBytesError("Trailing unconsumed bytes in Map");
        }
        return Status::ok();
    }

    template <typename Inner>
    [[nodiscard]] Status readOptional(std::optional<Inner>& out) {
        if (depth_ + 1 > options_.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in Optional", P());
        }
        uint8_t hasValue = 0;
        Status st = readU8(hasValue);
        if (!st) return st;
        if (hasValue == 0) {
            out.reset();
            return Status::ok();
        }
        if (hasValue != 1) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid Optional presence byte", P());
        }
        uint8_t rawWt = 0;
        st = readU8(rawWt);
        if (!st) return st;
        if (!isValidWireType(rawWt)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid WireType inside Optional", P());
        }
        ++depth_;
        Inner val{};
        st = readValue(static_cast<WireType>(rawWt), val);
        --depth_;
        if (!st) return st;
        out.emplace(std::move(val));
        return Status::ok();
    }

    template <size_t Index, typename... Ts>
    [[nodiscard]] Status readVariantAlternative(
        TypeId targetTypeId,
        WireType innerWt,
        BinaryReader& sub,
        std::variant<Ts...>& out,
        bool& matched) {
        if constexpr (Index < sizeof...(Ts)) {
            using AltT = std::variant_alternative_t<Index, std::variant<Ts...>>;
            if constexpr (!std::is_same_v<AltT, std::monostate>) {
                if (typeIdOf<AltT>() == targetTypeId) {
                    matched = true;
                    AltT val{};
                    Status st = sub.readValue(innerWt, val);
                    if (!st) return st;
                    out.template emplace<Index>(std::move(val));
                    return Status::ok();
                }
            }
            return readVariantAlternative<Index + 1>(targetTypeId, innerWt, sub, out, matched);
        } else {
            return Status::ok();
        }
    }

    template <typename... Ts>
    [[nodiscard]] Status readVariant(std::variant<Ts...>& out) {
        if (depth_ + 1 > options_.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in Variant", P());
        }
        uint64_t byteSize = 0;
        Status st = readVarUIntValue(byteSize);
        if (!st) return st;
        std::span<const uint8_t> slice;
        st = readSlice(byteSize, slice);
        if (!st) return st;

        BinaryReader sub = makeSubReader(slice, depth_ + 1);
        TypeId altId = kInvalidTypeId;
        st = sub.readLe64(altId);
        if (!st) return st;

        if (altId == kInvalidTypeId) {
            constexpr bool kHasMonostate = (std::is_same_v<Ts, std::monostate> || ...);
            if constexpr (kHasMonostate) {
                if (sub.remaining() != 0) {
                    return trailingBytesError("Trailing unconsumed bytes in Variant");
                }
                out = std::monostate{};
                return Status::ok();
            } else {
                return Status::error(ErrorCode::InvalidFormat, "Null Variant with non-monostate variant", P());
            }
        }

        uint8_t rawWt = 0;
        st = sub.readU8(rawWt);
        if (!st) return st;
        if (!isValidWireType(rawWt)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid WireType in Variant", P());
        }

        bool matched = false;
        st = readVariantAlternative<0>(altId, static_cast<WireType>(rawWt), sub, out, matched);
        if (!st) return st;
        if (!matched) {
            return Status::error(ErrorCode::UnknownType, "Unknown Variant alternative TypeId", P());
        }
        if (sub.remaining() != 0) {
            return trailingBytesError("Trailing unconsumed bytes in Variant");
        }
        return Status::ok();
    }

    template <typename PtrT>
    [[nodiscard]] Status readSmartPtr(PtrT& out) {
        using Elem = typename PtrT::element_type;
        if (depth_ + 1 > options_.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in pointer", P());
        }
        uint64_t byteSize = 0;
        Status st = readVarUIntValue(byteSize);
        if (!st) return st;
        std::span<const uint8_t> slice;
        st = readSlice(byteSize, slice);
        if (!st) return st;

        BinaryReader sub = makeSubReader(slice, depth_ + 1);
        TypeId concreteId = kInvalidTypeId;
        st = sub.readLe64(concreteId);
        if (!st) return st;

        if (concreteId == kInvalidTypeId) {
            if (sub.remaining() != 0) {
                return trailingBytesError("Trailing unconsumed bytes in pointer");
            }
            out.reset();
            return Status::ok();
        }

        uint8_t rawWt = 0;
        st = sub.readU8(rawWt);
        if (!st) return st;
        if (!isValidWireType(rawWt)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid WireType in pointer", P());
        }

        if constexpr (std::is_polymorphic_v<Elem>) {
            const TypeRegistry& reg =
                options_.typeRegistry != nullptr ? *options_.typeRegistry : TypeRegistry::global();
            const PolymorphicBinding* binding = reg.findBinding(typeIdOf<Elem>(), concreteId);
            if (binding == nullptr || !binding->binaryRead) {
                return Status::error(
                    ErrorCode::UnknownType,
                    "Polymorphic derived type missing binary reader binding",
                    P());
            }
            if constexpr (kIsStdUniquePtr<PtrT>) {
                auto obj = reg.createUniqueDerived<Elem>(concreteId, typeIdOf<Elem>());
                if (!obj) {
                    return Status::error(ErrorCode::UnknownType, "Failed to instantiate polymorphic type", P());
                }
                st = binding->binaryRead(sub, obj.get());
                if (!st) return st;
                if (sub.remaining() != 0) {
                    return trailingBytesError("Trailing unconsumed bytes in pointer");
                }
                out = std::move(obj);
                return Status::ok();
            } else {
                auto obj = reg.createSharedDerived<Elem>(concreteId, typeIdOf<Elem>());
                if (!obj) {
                    return Status::error(ErrorCode::UnknownType, "Failed to instantiate polymorphic type", P());
                }
                st = binding->binaryRead(sub, obj.get());
                if (!st) return st;
                if (sub.remaining() != 0) {
                    return trailingBytesError("Trailing unconsumed bytes in pointer");
                }
                out = std::move(obj);
                return Status::ok();
            }
        } else {
            if constexpr (kIsStdUniquePtr<PtrT>) {
                auto obj = std::make_unique<Elem>();
                st = sub.readValue(static_cast<WireType>(rawWt), *obj);
                if (!st) return st;
                if (sub.remaining() != 0) {
                    return trailingBytesError("Trailing unconsumed bytes in pointer");
                }
                out = std::move(obj);
                return Status::ok();
            } else {
                auto obj = std::make_shared<Elem>();
                st = sub.readValue(static_cast<WireType>(rawWt), *obj);
                if (!st) return st;
                if (sub.remaining() != 0) {
                    return trailingBytesError("Trailing unconsumed bytes in pointer");
                }
                out = std::move(obj);
                return Status::ok();
            }
        }
    }

    // ---- allocation-free fast primitives --------------------------------------------------
    // They return false on failure and park the error in pendingError_, so the success path
    // never constructs a Status.
    template <typename U>
    static constexpr bool kIsFastScalar =
        std::is_same_v<U, bool> || std::is_same_v<U, int8_t> || std::is_same_v<U, int16_t> ||
        std::is_same_v<U, int32_t> || std::is_same_v<U, int64_t> || std::is_same_v<U, uint8_t> ||
        std::is_same_v<U, uint16_t> || std::is_same_v<U, uint32_t> || std::is_same_v<U, uint64_t> ||
        std::is_same_v<U, float> || std::is_same_v<U, double> || std::is_enum_v<U>;

    bool failFast(ErrorCode code, const char* message) {
        pendingError_ = Status::error(code, message, P());
        return false;
    }

    [[nodiscard]] Status takePendingError() {
        Status st = std::move(pendingError_);
        if (st.isOk()) {
            st = Status::error(ErrorCode::InternalError, "Missing reader error detail", P());
        }
        pendingError_ = Status::ok();
        return st;
    }

    bool fastVarU(uint64_t& out) {
        if (pos_ < size_ && data_[pos_] < 0x80U) {
            out = data_[pos_++];
            return true;
        }
        uint64_t result = 0;
        unsigned int shift = 0;
        for (unsigned int i = 0; i < 10; ++i) {
            if (pos_ >= size_) {
                return failFast(ErrorCode::UnexpectedEof, "Unexpected EOF reading VarUInt");
            }
            const uint8_t byte = data_[pos_++];
            if (i == 9 && (byte & 0xFEU) != 0) {
                return failFast(ErrorCode::InvalidFormat, "VarUInt overflow (>64 bits)");
            }
            result |= static_cast<uint64_t>(byte & 0x7FU) << shift;
            if ((byte & 0x80U) == 0) {
                out = result;
                return true;
            }
            shift += 7U;
        }
        return failFast(ErrorCode::InvalidFormat, "Unterminated VarUInt");
    }

    bool fastVarS(int64_t& out) {
        uint64_t encoded = 0;
        if (!fastVarU(encoded)) {
            return false;
        }
        out = zigzagDecode(encoded);
        return true;
    }

    bool fastU8(uint8_t& out) {
        if (pos_ >= size_) {
            return failFast(ErrorCode::UnexpectedEof, "Unexpected EOF reading u8");
        }
        out = data_[pos_++];
        return true;
    }

    bool fastLe32(uint32_t& out) {
        if (size_ - pos_ < 4) {
            return failFast(ErrorCode::UnexpectedEof, "Unexpected EOF reading u32");
        }
        out = loadLe32(data_ + pos_);
        pos_ += 4;
        return true;
    }

    bool fastLe64(uint64_t& out) {
        if (size_ - pos_ < 8) {
            return failFast(ErrorCode::UnexpectedEof, "Unexpected EOF reading u64");
        }
        out = loadLe64(data_ + pos_);
        pos_ += 8;
        return true;
    }

    bool fastSkipBytes(uint64_t len) {
        if (len > size_ - pos_) {
            return failFast(ErrorCode::UnexpectedEof, "Slice length exceeds remaining buffer");
        }
        pos_ += static_cast<size_t>(len);
        return true;
    }

    bool skipFast(WireType wt) {
        switch (wt) {
            case WireType::VarIntUnsigned:
            case WireType::VarIntSigned: {
                uint64_t dummy = 0;
                return fastVarU(dummy);
            }
            case WireType::Fixed32:
                return fastSkipBytes(4);
            case WireType::Fixed64:
                return fastSkipBytes(8);
            case WireType::Bytes:
            case WireType::Struct:
            case WireType::Sequence:
            case WireType::Map:
            case WireType::Variant: {
                uint64_t len = 0;
                return fastVarU(len) && fastSkipBytes(len);
            }
            case WireType::BulkPodArray: {
                uint8_t rawKind = 0;
                if (!fastU8(rawKind)) return false;
                if (!isValidBulkPodKind(rawKind)) {
                    return failFast(ErrorCode::InvalidFormat, "Invalid BulkPodKind");
                }
                uint64_t count = 0;
                if (!fastVarU(count)) return false;
                const size_t elemSize = bulkPodElementSize(static_cast<BulkPodKind>(rawKind));
                uint64_t totalBytes = 0;
                if (!AllocationBudget::multiplyChecked(count, elemSize, totalBytes)) {
                    return failFast(ErrorCode::LimitExceeded, "BulkPodArray byte size overflow");
                }
                return fastSkipBytes(totalBytes);
            }
            case WireType::Optional: {
                if (depth_ + 1 > options_.limits.maxDepth) {
                    return failFast(ErrorCode::DepthLimitExceeded, "Max depth exceeded skipping Optional");
                }
                uint8_t hasVal = 0;
                if (!fastU8(hasVal)) return false;
                if (hasVal > 1) {
                    return failFast(ErrorCode::InvalidFormat, "Invalid Optional tag");
                }
                if (hasVal == 0) {
                    return true;
                }
                uint8_t innerRaw = 0;
                if (!fastU8(innerRaw)) return false;
                if (!isValidWireType(innerRaw)) {
                    return failFast(ErrorCode::InvalidFormat, "Invalid inner WireType");
                }
                ++depth_;
                const bool ok = skipFast(static_cast<WireType>(innerRaw));
                --depth_;
                return ok;
            }
            case WireType::Null:
                return true;
        }
        return failFast(ErrorCode::InvalidFormat, "Invalid WireType");
    }

    // Scalar decode with the same promotion rules as readValue (bool <- varint, int <- any
    // varint/float with range checks, float <- float/double/varint).
    template <typename U>
    bool readScalarFast(WireType wt, U& out) {
        if constexpr (std::is_same_v<U, bool>) {
            uint64_t v = 0;
            if (wt == WireType::VarIntUnsigned || wt == WireType::VarIntSigned) {
                if (!fastVarU(v)) return false;
                out = (v != 0);
                return true;
            }
            return failFast(ErrorCode::TypeMismatch, "Incompatible WireType for bool");
        } else if constexpr (std::is_enum_v<U>) {
            using Under = std::underlying_type_t<U>;
            Under raw{};
            if (!readScalarFast(wt, raw)) return false;
            out = static_cast<U>(raw);
            return true;
        } else if constexpr (std::is_floating_point_v<U>) {
            if (wt == WireType::Fixed32) {
                uint32_t bits = 0;
                if (!fastLe32(bits)) return false;
                out = static_cast<U>(leBitsToFloat(bits));
                return true;
            }
            if (wt == WireType::Fixed64) {
                uint64_t bits = 0;
                if (!fastLe64(bits)) return false;
                const double d = leBitsToDouble(bits);
                if constexpr (std::is_same_v<U, float>) {
                    if (!checkedDoubleToFloat(d, out)) {
                        return failFast(ErrorCode::TypeMismatch, "Double overflows float32");
                    }
                } else {
                    out = d;
                }
                return true;
            }
            if (wt == WireType::VarIntSigned) {
                int64_t v = 0;
                if (!fastVarS(v)) return false;
                out = static_cast<U>(v);
                return true;
            }
            if (wt == WireType::VarIntUnsigned) {
                uint64_t v = 0;
                if (!fastVarU(v)) return false;
                out = static_cast<U>(v);
                return true;
            }
            return failFast(ErrorCode::TypeMismatch, "Incompatible WireType for floating-point");
        } else if constexpr (std::is_signed_v<U>) {
            int64_t wide = 0;
            if (wt == WireType::VarIntSigned) {
                if (!fastVarS(wide)) return false;
            } else if (wt == WireType::VarIntUnsigned) {
                uint64_t u = 0;
                if (!fastVarU(u)) return false;
                if (!checkedUInt64ToInt64(u, wide)) {
                    return failFast(ErrorCode::TypeMismatch, "Unsigned integer overflows signed int64");
                }
            } else if (wt == WireType::Fixed32) {
                uint32_t bits = 0;
                if (!fastLe32(bits)) return false;
                if (!checkedDoubleToInt64(static_cast<double>(leBitsToFloat(bits)), wide, false)) {
                    return failFast(ErrorCode::TypeMismatch, "Float out of range for signed integer");
                }
            } else if (wt == WireType::Fixed64) {
                uint64_t bits = 0;
                if (!fastLe64(bits)) return false;
                if (!checkedDoubleToInt64(leBitsToDouble(bits), wide, false)) {
                    return failFast(ErrorCode::TypeMismatch, "Double out of range for signed integer");
                }
            } else {
                return failFast(ErrorCode::TypeMismatch, "Incompatible WireType for signed int");
            }
            if (!checkedNarrowSigned<U>(wide, out)) {
                return failFast(ErrorCode::TypeMismatch, "Signed integer out of range for target type");
            }
            return true;
        } else {
            uint64_t wide = 0;
            if (wt == WireType::VarIntUnsigned) {
                if (!fastVarU(wide)) return false;
            } else if (wt == WireType::VarIntSigned) {
                int64_t v = 0;
                if (!fastVarS(v)) return false;
                if (v < 0) {
                    return failFast(ErrorCode::TypeMismatch, "Negative value cannot promote to unsigned int");
                }
                wide = static_cast<uint64_t>(v);
            } else if (wt == WireType::Fixed32) {
                uint32_t bits = 0;
                if (!fastLe32(bits)) return false;
                if (!checkedDoubleToUInt64(static_cast<double>(leBitsToFloat(bits)), wide, false)) {
                    return failFast(ErrorCode::TypeMismatch, "Float out of range for unsigned integer");
                }
            } else if (wt == WireType::Fixed64) {
                uint64_t bits = 0;
                if (!fastLe64(bits)) return false;
                if (!checkedDoubleToUInt64(leBitsToDouble(bits), wide, false)) {
                    return failFast(ErrorCode::TypeMismatch, "Double out of range for unsigned integer");
                }
            } else {
                return failFast(ErrorCode::TypeMismatch, "Incompatible WireType for unsigned int");
            }
            if (!checkedNarrowUnsigned<U>(wide, out)) {
                return failFast(ErrorCode::TypeMismatch, "Unsigned integer out of range for target type");
            }
            return true;
        }
    }

    [[nodiscard]] FieldPath& P() noexcept { return sharedPath_ != nullptr ? *sharedPath_ : path_; }
    [[nodiscard]] const FieldPath& P() const noexcept { return sharedPath_ != nullptr ? *sharedPath_ : path_; }
    [[nodiscard]] AllocationBudget& B() noexcept { return sharedBudget_ != nullptr ? *sharedBudget_ : budget_; }
    [[nodiscard]] const AllocationBudget& B() const noexcept {
        return sharedBudget_ != nullptr ? *sharedBudget_ : budget_;
    }

    [[nodiscard]] Status trailingBytesError(const char* what) const {
        return Status::error(ErrorCode::InvalidFormat, what, P());
    }

    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    size_t pos_ = 0;
    ReadOptions options_;
    AllocationBudget budget_;
    FieldPath path_;
    FieldPath* sharedPath_ = nullptr;
    AllocationBudget* sharedBudget_ = nullptr;
    Status pendingError_;
    bool viewsAllowed_ = true; // false while decoding a temporary decompressed buffer
    uint32_t depth_ = 0;
};

namespace detail {
template <HasTypeSchema T>
inline Status readStructBodyForBinaryMigration(
    BinaryReader& reader,
    std::span<const uint8_t> bodySlice,
    T& out) {
    return reader.readStructBodyDirect(bodySlice, out);
}
} // namespace detail

// Convenience helper to register a polymorphic Derived class with binary serialization callbacks.
template <typename Base, HasTypeSchema Derived>
inline const TypeInfo& registerPolymorphicBinary(
    TypeRegistry& registry = TypeRegistry::global(),
    std::string_view baseTypeName = {}) {
    const TypeInfo& info = registry.registerDerived<Base, Derived>(baseTypeName);
    const TypeId baseId = HasTypeSchema<Base> ? typeIdOf<Base>() : typeIdFromName(baseTypeName);
    registry.setPolymorphicBinaryCodec(
        baseId,
        info.typeId,
        [](BinaryWriter& writer, const void* basePtr) -> Status {
            const auto* b = static_cast<const Base*>(basePtr);
            const auto* d = dynamic_cast<const Derived*>(b);
            if (d == nullptr) {
                return Status::error(ErrorCode::TypeMismatch, "Polymorphic downcast failed on write");
            }
            return writer.writeStruct(*d);
        },
        [](BinaryReader& reader, void* basePtr) -> Status {
            auto* b = static_cast<Base*>(basePtr);
            auto* d = dynamic_cast<Derived*>(b);
            if (d == nullptr) {
                return Status::error(ErrorCode::TypeMismatch, "Polymorphic downcast failed on read");
            }
            return reader.readStruct(*d);
        });
    return info;
}

} // namespace cykive
