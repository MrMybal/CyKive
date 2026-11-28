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
    [[nodiscard]] FieldPath& fieldPath() noexcept { return path_; }
    [[nodiscard]] const FieldPath& fieldPath() const noexcept { return path_; }
    [[nodiscard]] AllocationBudget& budget() noexcept { return budget_; }
    void setBudget(const AllocationBudget& budget) noexcept { budget_ = budget; }
    void setDepth(uint32_t depth) noexcept { depth_ = depth; }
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
    [[nodiscard]] BinaryReader makeSubReader(std::span<const uint8_t> slice, uint32_t nextDepth) const {
        BinaryReader sub(slice, options_);
        sub.depth_ = nextDepth;
        sub.budget_ = budget_;
        sub.path_ = path_;
        return sub;
    }

    void mergeSubBudget(const BinaryReader& sub) noexcept {
        budget_ = sub.budget_;
    }

    [[nodiscard]] Status readU8(uint8_t& out) {
        if (remaining() < 1) {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF reading u8", path_);
        }
        out = data_[pos_++];
        return Status::ok();
    }

    [[nodiscard]] Status readLe16(uint16_t& out) {
        if (remaining() < 2) {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF reading u16", path_);
        }
        out = loadLe16(data_ + pos_);
        pos_ += 2;
        return Status::ok();
    }

    [[nodiscard]] Status readLe32(uint32_t& out) {
        if (remaining() < 4) {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF reading u32", path_);
        }
        out = loadLe32(data_ + pos_);
        pos_ += 4;
        return Status::ok();
    }

    [[nodiscard]] Status readLe64(uint64_t& out) {
        if (remaining() < 8) {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF reading u64", path_);
        }
        out = loadLe64(data_ + pos_);
        pos_ += 8;
        return Status::ok();
    }

    [[nodiscard]] Status readVarUIntValue(uint64_t& out) {
        return readVarUInt(data_, size_, pos_, out, path_);
    }

    [[nodiscard]] Status readVarSIntValue(int64_t& out) {
        return readVarSInt(data_, size_, pos_, out, path_);
    }

    [[nodiscard]] Status readSlice(uint64_t byteLen, std::span<const uint8_t>& out) {
        if (byteLen > remaining()) {
            return Status::error(ErrorCode::UnexpectedEof, "Slice length exceeds remaining buffer", path_);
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
        Status st = Status::ok();
        switch (wt) {
            case WireType::VarIntUnsigned:
            case WireType::VarIntSigned: {
                uint64_t dummy = 0;
                st = readVarUIntValue(dummy);
                break;
            }
            case WireType::Fixed32: {
                uint32_t dummy = 0;
                st = readLe32(dummy);
                break;
            }
            case WireType::Fixed64: {
                uint64_t dummy = 0;
                st = readLe64(dummy);
                break;
            }
            case WireType::Bytes:
            case WireType::Struct:
            case WireType::Sequence:
            case WireType::Map:
            case WireType::Variant: {
                uint64_t len = 0;
                st = readVarUIntValue(len);
                if (st) {
                    std::span<const uint8_t> dummy;
                    st = readSlice(len, dummy);
                }
                break;
            }
            case WireType::BulkPodArray: {
                uint8_t rawKind = 0;
                st = readU8(rawKind);
                if (!st) break;
                if (!isValidBulkPodKind(rawKind)) {
                    st = Status::error(ErrorCode::InvalidFormat, "Invalid BulkPodKind", path_);
                    break;
                }
                uint64_t count = 0;
                st = readVarUIntValue(count);
                if (!st) break;
                const size_t elemSize = bulkPodElementSize(static_cast<BulkPodKind>(rawKind));
                uint64_t totalBytes = 0;
                if (!AllocationBudget::multiplyChecked(count, elemSize, totalBytes)) {
                    st = Status::error(ErrorCode::LimitExceeded, "BulkPodArray byte size overflow", path_);
                    break;
                }
                std::span<const uint8_t> dummy;
                st = readSlice(totalBytes, dummy);
                break;
            }
            case WireType::Optional: {
                if (depth_ + 1 > options_.limits.maxDepth) {
                    return Status::error(ErrorCode::DepthLimitExceeded, "Max depth exceeded skipping Optional", path_);
                }
                uint8_t hasVal = 0;
                st = readU8(hasVal);
                if (!st) break;
                if (hasVal > 1) {
                    st = Status::error(ErrorCode::InvalidFormat, "Invalid Optional tag", path_);
                    break;
                }
                if (hasVal == 1) {
                    uint8_t innerRaw = 0;
                    st = readU8(innerRaw);
                    if (!st) break;
                    if (!isValidWireType(innerRaw)) {
                        st = Status::error(ErrorCode::InvalidFormat, "Invalid inner WireType", path_);
                        break;
                    }
                    ++depth_;
                    st = skipWireValue(static_cast<WireType>(innerRaw));
                    --depth_;
                }
                break;
            }
            case WireType::Null:
                break;
        }
        if (st && outRawSlice != nullptr) {
            *outRawSlice = std::span<const uint8_t>(data_ + startPos, pos_ - startPos);
        }
        return st;
    }

    // Zero-alloc Arena helper for reading a BulkPodArray directly into Arena memory.
    template <typename Elem>
    [[nodiscard]] Status readBulkPodIntoArena(Arena& arena, std::span<Elem>& outSpan) {
        static_assert(kIsBulkPodElement<Elem>, "readBulkPodIntoArena requires BulkPod element type");
        uint8_t rawKind = 0;
        Status st = readU8(rawKind);
        if (!st) return st;
        if (!isValidBulkPodKind(rawKind)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid BulkPodKind", path_);
        }
        uint64_t count = 0;
        st = readVarUIntValue(count);
        if (!st) return st;
        if (count > options_.limits.maxSequenceElements) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray count exceeds maxSequenceElements", path_);
        }
        const BulkPodKind srcKind = static_cast<BulkPodKind>(rawKind);
        const size_t srcElemSize = bulkPodElementSize(srcKind);
        uint64_t srcBytes = 0;
        if (!AllocationBudget::multiplyChecked(count, srcElemSize, srcBytes)) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray byte size overflow", path_);
        }
        std::span<const uint8_t> raw;
        st = readSlice(srcBytes, raw);
        if (!st) return st;

        uint64_t dstBytes = 0;
        if (!AllocationBudget::multiplyChecked(count, sizeof(Elem), dstBytes)) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray destination overflow", path_);
        }
        st = budget_.tryReserve(dstBytes, path_);
        if (!st) return st;

        if (count == 0) {
            outSpan = {};
            return Status::ok();
        }
        outSpan = arena.allocateArray<Elem>(static_cast<size_t>(count));
        if (outSpan.empty()) {
            return Status::error(ErrorCode::AllocationLimitExceeded, "Arena capacity exceeded", path_);
        }
        return decodeBulkPodElements<Elem>(srcKind, raw, outSpan.data(), static_cast<size_t>(count));
    }

    // Read a value payload whose wire type is `wireType` into `out` (with automatic type promotion).
    template <typename T>
    [[nodiscard]] Status readValue(WireType wireType, T& out) {
        using U = std::remove_cvref_t<T>;

        if constexpr (std::is_same_v<U, bool>) {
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
        } else if constexpr (std::is_same_v<U, std::string>) {
            if (wireType != WireType::Bytes) {
                return Status::error(ErrorCode::TypeMismatch, "Expected Bytes for string", path_);
            }
            uint64_t len = 0;
            Status st = readVarUIntValue(len);
            if (!st) return st;
            if (len > options_.limits.maxStringBytes) {
                return Status::error(ErrorCode::LimitExceeded, "String length exceeds maxStringBytes", path_);
            }
            std::span<const uint8_t> slice;
            st = readSlice(len, slice);
            if (!st) return st;
            st = budget_.tryReserve(len, path_);
            if (!st) return st;
            out.assign(reinterpret_cast<const char*>(slice.data()), slice.size());
            return Status::ok();
        } else if constexpr (kIsByteVector<U>) {
            if (wireType == WireType::Bytes) {
                uint64_t len = 0;
                Status st = readVarUIntValue(len);
                if (!st) return st;
                if (len > options_.limits.maxSequenceElements) {
                    return Status::error(ErrorCode::LimitExceeded, "Byte buffer exceeds maxSequenceElements", path_);
                }
                std::span<const uint8_t> slice;
                st = readSlice(len, slice);
                if (!st) return st;
                st = budget_.tryReserve(len, path_);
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
            return Status::error(ErrorCode::TypeMismatch, "Expected Bytes for byte vector", path_);
        } else if constexpr (kIsStdVector<U>) {
            using Elem = typename U::value_type;
            if constexpr (kIsBulkPodElement<Elem>) {
                if (wireType == WireType::BulkPodArray) {
                    return readBulkPodVector(out);
                }
                if (wireType == WireType::Sequence) {
                    return readSequenceVector(out);
                }
                return Status::error(ErrorCode::TypeMismatch, "Expected BulkPodArray or Sequence", path_);
            } else {
                if (wireType != WireType::Sequence) {
                    return Status::error(ErrorCode::TypeMismatch, "Expected Sequence for vector", path_);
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
                return Status::error(ErrorCode::TypeMismatch, "Expected BulkPodArray or Sequence for array", path_);
            } else {
                if (wireType != WireType::Sequence) {
                    return Status::error(ErrorCode::TypeMismatch, "Expected Sequence for array", path_);
                }
                return readSequenceArrayFixed(out);
            }
        } else if constexpr (kIsMapLike<U>) {
            if (wireType != WireType::Map) {
                return Status::error(ErrorCode::TypeMismatch, "Expected Map", path_);
            }
            return readMap(out);
        } else if constexpr (kIsStdOptional<U>) {
            if (wireType != WireType::Optional) {
                return Status::error(ErrorCode::TypeMismatch, "Expected Optional", path_);
            }
            return readOptional(out);
        } else if constexpr (kIsStdVariant<U>) {
            if (wireType != WireType::Variant) {
                return Status::error(ErrorCode::TypeMismatch, "Expected Variant", path_);
            }
            return readVariant(out);
        } else if constexpr (kIsSmartPtr<U>) {
            if (wireType != WireType::Variant) {
                return Status::error(ErrorCode::TypeMismatch, "Expected Variant for smart pointer", path_);
            }
            return readSmartPtr(out);
        } else if constexpr (HasTypeSchema<U>) {
            if (wireType != WireType::Struct) {
                return Status::error(ErrorCode::TypeMismatch, "Expected Struct", path_);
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
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded", path_);
        }
        uint64_t byteSize = 0;
        Status st = readVarUIntValue(byteSize);
        if (!st) return st;
        std::span<const uint8_t> bodySlice;
        st = readSlice(byteSize, bodySlice);
        if (!st) return st;

        // Peek schema version to check if a migration chain is needed (Jalon 3 hook).
        size_t peekPos = 0;
        uint64_t fileVersionU64 = 0;
        st = readVarUInt(bodySlice.data(), bodySlice.size(), peekPos, fileVersionU64, path_);
        if (!st) return st;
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
        Status st = body.readVarUIntValue(schemaVersion);
        if (!st) return st;
        (void)schemaVersion;

        uint64_t fieldCount = 0;
        st = body.readVarUIntValue(fieldCount);
        if (!st) return st;
        if (fieldCount > options_.limits.maxStructFields) {
            return Status::error(ErrorCode::LimitExceeded, "Struct field count exceeds maxStructFields", path_);
        }
        // Each field requires at least 3 bytes (FieldId u16 + WireType u8).
        if (fieldCount > body.remaining() / 3) {
            return Status::error(ErrorCode::UnexpectedEof, "Declared struct fieldCount exceeds buffer size", path_);
        }

        // Index incoming fields by FieldId in O(N) without copying payload bytes.
        std::vector<IncomingField> incoming;
        incoming.reserve(static_cast<size_t>(fieldCount));
        for (uint64_t i = 0; i < fieldCount; ++i) {
            uint16_t fid = 0;
            uint8_t rawWt = 0;
            st = body.readLe16(fid);
            if (!st) return st;
            st = body.readU8(rawWt);
            if (!st) return st;
            if (!isValidWireType(rawWt)) {
                return Status::error(ErrorCode::InvalidFormat, "Invalid WireType in struct field", body.path_);
            }
            const WireType wt = static_cast<WireType>(rawWt);
            std::span<const uint8_t> rawSlice;
            st = body.skipWireValue(wt, &rawSlice);
            if (!st) return st;
            incoming.push_back(IncomingField{fid, wt, rawSlice, false});
        }

        UnknownFieldsBag* unknownBag = nullptr;
        Status visitError = Status::ok();

        StructReadVisitor<T> visitor(body, out, incoming, unknownBag, visitError);
        describeType<T>(visitor);
        mergeSubBudget(body);
        if (!visitError) {
            return visitError;
        }

        if (unknownBag != nullptr) {
            unknownBag->clear();
        }
        for (const auto& f : incoming) {
            if (!f.consumed) {
                if (!options_.limits.allowUnknownFields) {
                    return Status::error(
                        ErrorCode::InvalidFormat,
                        "Unknown FieldId encountered with allowUnknownFields=false",
                        path_);
                }
                if (unknownBag != nullptr) {
                    st = budget_.tryReserve(f.payload.size(), path_);
                    if (!st) return st;
                    UnknownField uf;
                    uf.id = f.id;
                    uf.wireType = f.wireType;
                    uf.rawPayload.assign(f.payload.begin(), f.payload.end());
                    unknownBag->addOrReplace(std::move(uf));
                }
            }
        }
        if (body.remaining() != 0) {
            return Status::error(ErrorCode::InvalidFormat, "Trailing unconsumed bytes in Struct body", path_);
        }
        return Status::ok();
    }

    // Read a complete framed .cykive document (header + checksum + optional decompression + optional schema skip + root struct).
    template <HasTypeSchema T>
    [[nodiscard]] static Status readDocument(
        std::span<const uint8_t> fileBytes,
        T& out,
        const ReadOptions& opts = {}) {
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

        if (hasFlag(header.flags, HeaderFlags::HasChecksum) && opts.limits.verifyChecksum) {
            const uint64_t actual = xxh64(rawPayload.data(), rawPayload.size(), 0ULL);
            if (actual != header.checksumXxh64) {
                return Status::error(ErrorCode::ChecksumMismatch, "XXH64 payload checksum mismatch");
            }
        }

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

private:
    struct IncomingField {
        FieldId id = kInvalidFieldId;
        WireType wireType = WireType::Null;
        std::span<const uint8_t> payload;
        bool consumed = false;
    };

    template <typename T>
    struct StructReadVisitor : SchemaVisitorBase<StructReadVisitor<T>> {
        BinaryReader& body;
        T& out;
        std::vector<IncomingField>& incoming;
        UnknownFieldsBag*& unknownBag;
        Status& visitError;

        StructReadVisitor(
            BinaryReader& b,
            T& o,
            std::vector<IncomingField>& inc,
            UnknownFieldsBag*& bag,
            Status& err)
            : body(b), out(o), incoming(inc), unknownBag(bag), visitError(err) {}

        template <typename Owner, typename MemberT>
        void onField(FieldMeta& meta, MemberT Owner::* ptr, const MemberT* defaultVal) {
            if (!visitError.isOk()) {
                return;
            }
            if (hasFlag(meta.flags, FieldFlags::Transient)) {
                if constexpr (std::is_copy_assignable_v<MemberT>) {
                    if (defaultVal != nullptr) {
                        out.*ptr = *defaultVal;
                    }
                }
                return;
            }
            for (auto& f : incoming) {
                if (f.id == meta.id) {
                    f.consumed = true;
                    FieldPathScope scope(body.path_, meta.name);
                    BinaryReader fieldReader = body.makeSubReader(f.payload, body.depth_);
                    Status rst = fieldReader.readValue(f.wireType, out.*ptr);
                    body.mergeSubBudget(fieldReader);
                    if (!rst) {
                        visitError = std::move(rst);
                    }
                    return;
                }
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
        return Status::error(ErrorCode::TypeMismatch, "Incompatible WireType for bool", path_);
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
                return Status::error(ErrorCode::TypeMismatch, "Unsigned integer overflows signed int64", path_);
            }
        } else if (wt == WireType::Fixed32) {
            uint32_t bits = 0;
            Status st = readLe32(bits);
            if (!st) return st;
            if (!checkedDoubleToInt64(static_cast<double>(leBitsToFloat(bits)), wide, false)) {
                return Status::error(ErrorCode::TypeMismatch, "Float out of range for signed integer", path_);
            }
        } else if (wt == WireType::Fixed64) {
            uint64_t bits = 0;
            Status st = readLe64(bits);
            if (!st) return st;
            if (!checkedDoubleToInt64(leBitsToDouble(bits), wide, false)) {
                return Status::error(ErrorCode::TypeMismatch, "Double out of range for signed integer", path_);
            }
        } else {
            return Status::error(ErrorCode::TypeMismatch, "Incompatible WireType for signed int", path_);
        }
        if (!checkedNarrowSigned<IntT>(wide, out)) {
            return Status::error(ErrorCode::TypeMismatch, "Signed integer out of range for target type", path_);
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
                return Status::error(ErrorCode::TypeMismatch, "Negative value cannot promote to unsigned int", path_);
            }
            wide = static_cast<uint64_t>(v);
        } else if (wt == WireType::Fixed32) {
            uint32_t bits = 0;
            Status st = readLe32(bits);
            if (!st) return st;
            if (!checkedDoubleToUInt64(static_cast<double>(leBitsToFloat(bits)), wide, false)) {
                return Status::error(ErrorCode::TypeMismatch, "Float out of range for unsigned integer", path_);
            }
        } else if (wt == WireType::Fixed64) {
            uint64_t bits = 0;
            Status st = readLe64(bits);
            if (!st) return st;
            if (!checkedDoubleToUInt64(leBitsToDouble(bits), wide, false)) {
                return Status::error(ErrorCode::TypeMismatch, "Double out of range for unsigned integer", path_);
            }
        } else {
            return Status::error(ErrorCode::TypeMismatch, "Incompatible WireType for unsigned int", path_);
        }
        if (!checkedNarrowUnsigned<UIntT>(wide, out)) {
            return Status::error(ErrorCode::TypeMismatch, "Unsigned integer out of range for target type", path_);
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
                    return Status::error(ErrorCode::TypeMismatch, "Double overflows float32", path_);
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
        return Status::error(ErrorCode::TypeMismatch, "Incompatible WireType for floating-point", path_);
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
        if constexpr (kIsLittleEndian) {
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
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod U8 conversion out of range", path_);
                return Status::ok();
            case BulkPodKind::I8:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(static_cast<int8_t>(src[i]), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod I8 conversion out of range", path_);
                return Status::ok();
            case BulkPodKind::U16:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(loadLe16(src + i * 2), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod U16 conversion out of range", path_);
                return Status::ok();
            case BulkPodKind::I16:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(static_cast<int16_t>(loadLe16(src + i * 2)), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod I16 conversion out of range", path_);
                return Status::ok();
            case BulkPodKind::U32:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(loadLe32(src + i * 4), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod U32 conversion out of range", path_);
                return Status::ok();
            case BulkPodKind::I32:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(static_cast<int32_t>(loadLe32(src + i * 4)), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod I32 conversion out of range", path_);
                return Status::ok();
            case BulkPodKind::U64:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(loadLe64(src + i * 8), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod U64 conversion out of range", path_);
                return Status::ok();
            case BulkPodKind::I64:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(static_cast<int64_t>(loadLe64(src + i * 8)), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod I64 conversion out of range", path_);
                return Status::ok();
            case BulkPodKind::F32:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(leBitsToFloat(loadLe32(src + i * 4)), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod F32 conversion out of range", path_);
                return Status::ok();
            case BulkPodKind::F64:
                for (size_t i = 0; i < count; ++i)
                    if (!checkedBulkConvert(leBitsToDouble(loadLe64(src + i * 8)), dst[i]))
                        return Status::error(ErrorCode::TypeMismatch, "BulkPod F64 conversion out of range", path_);
                return Status::ok();
        }
        return Status::error(ErrorCode::InvalidFormat, "Unknown BulkPodKind", path_);
    }

    template <typename Elem>
    [[nodiscard]] Status readBulkPodVector(std::vector<Elem>& out) {
        uint8_t rawKind = 0;
        Status st = readU8(rawKind);
        if (!st) return st;
        if (!isValidBulkPodKind(rawKind)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid BulkPodKind", path_);
        }
        uint64_t count = 0;
        st = readVarUIntValue(count);
        if (!st) return st;
        if (count > options_.limits.maxSequenceElements) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray count exceeds maxSequenceElements", path_);
        }
        const BulkPodKind srcKind = static_cast<BulkPodKind>(rawKind);
        const size_t srcElemSize = bulkPodElementSize(srcKind);
        uint64_t srcBytes = 0;
        if (!AllocationBudget::multiplyChecked(count, srcElemSize, srcBytes)) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray byte size overflow", path_);
        }
        std::span<const uint8_t> raw;
        st = readSlice(srcBytes, raw);
        if (!st) return st;

        uint64_t dstBytes = 0;
        if (!AllocationBudget::multiplyChecked(count, sizeof(Elem), dstBytes)) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray allocation overflow", path_);
        }
        st = budget_.tryReserve(dstBytes, path_);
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
            return Status::error(ErrorCode::InvalidFormat, "Invalid BulkPodKind", path_);
        }
        uint64_t count = 0;
        st = readVarUIntValue(count);
        if (!st) return st;
        if (count > options_.limits.maxSequenceElements) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray count exceeds limit", path_);
        }
        const BulkPodKind srcKind = static_cast<BulkPodKind>(rawKind);
        const size_t srcElemSize = bulkPodElementSize(srcKind);
        uint64_t srcBytes = 0;
        if (!AllocationBudget::multiplyChecked(count, srcElemSize, srcBytes)) {
            return Status::error(ErrorCode::LimitExceeded, "BulkPodArray byte size overflow", path_);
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
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in Sequence", path_);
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
            return Status::error(ErrorCode::LimitExceeded, "Sequence count exceeds maxSequenceElements", path_);
        }
        uint8_t rawElemWt = 0;
        st = sub.readU8(rawElemWt);
        if (!st) return st;
        if (!isValidWireType(rawElemWt)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid element WireType in Sequence", path_);
        }
        const WireType elemWt = static_cast<WireType>(rawElemWt);
        if (elemWt != WireType::Null && count > sub.remaining()) {
            return Status::error(ErrorCode::UnexpectedEof, "Sequence element count exceeds remaining bytes", path_);
        }
        uint64_t reserveBytes = 0;
        if (!AllocationBudget::multiplyChecked(count, sizeof(Elem), reserveBytes)) {
            return Status::error(ErrorCode::LimitExceeded, "Sequence allocation overflow", path_);
        }
        st = sub.budget_.tryReserve(reserveBytes, path_);
        if (!st) return st;

        out.clear();
        out.resize(static_cast<size_t>(count));
        for (size_t i = 0; i < static_cast<size_t>(count); ++i) {
            FieldPathScope scope(sub.path_, i);
            st = sub.readValue(elemWt, out[i]);
            if (!st) return st;
        }
        mergeSubBudget(sub);
        return Status::ok();
    }

    template <typename Elem, size_t N>
    [[nodiscard]] Status readSequenceArrayFixed(std::array<Elem, N>& out) {
        if (depth_ + 1 > options_.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in Array", path_);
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
            return Status::error(ErrorCode::LimitExceeded, "Array sequence count exceeds limit", path_);
        }
        uint8_t rawElemWt = 0;
        st = sub.readU8(rawElemWt);
        if (!st) return st;
        if (!isValidWireType(rawElemWt)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid element WireType in Array", path_);
        }
        const WireType elemWt = static_cast<WireType>(rawElemWt);
        if (elemWt == WireType::Null && count > 0) {
            return Status::error(ErrorCode::TypeMismatch, "Null element WireType in fixed array Sequence", path_);
        }
        if (count > sub.remaining()) {
            return Status::error(ErrorCode::UnexpectedEof, "Array sequence element count exceeds remaining bytes", path_);
        }
        for (size_t i = 0; i < N; ++i) {
            out[i] = Elem{};
        }
        for (uint64_t i = 0; i < count; ++i) {
            if (i < N) {
                FieldPathScope scope(sub.path_, static_cast<size_t>(i));
                st = sub.readValue(elemWt, out[static_cast<size_t>(i)]);
            } else {
                st = sub.skipWireValue(elemWt);
            }
            if (!st) return st;
        }
        mergeSubBudget(sub);
        return Status::ok();
    }

    template <typename MapT>
    [[nodiscard]] Status readMap(MapT& out) {
        if (depth_ + 1 > options_.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in Map", path_);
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
            return Status::error(ErrorCode::LimitExceeded, "Map entry count exceeds limit", path_);
        }
        uint8_t rawKeyWt = 0, rawValWt = 0;
        st = sub.readU8(rawKeyWt);
        if (!st) return st;
        st = sub.readU8(rawValWt);
        if (!st) return st;
        if (!isValidWireType(rawKeyWt) || !isValidWireType(rawValWt)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid WireType in Map", path_);
        }
        if (count > sub.remaining() / 2) {
            return Status::error(ErrorCode::UnexpectedEof, "Map entry count exceeds remaining bytes", path_);
        }
        using KeyT = typename MapT::key_type;
        using ValT = typename MapT::mapped_type;
        uint64_t reserveBytes = 0;
        if (!AllocationBudget::multiplyChecked(count, sizeof(KeyT) + sizeof(ValT), reserveBytes)) {
            return Status::error(ErrorCode::LimitExceeded, "Map allocation overflow", path_);
        }
        st = sub.budget_.tryReserve(reserveBytes, path_);
        if (!st) return st;

        out.clear();
        for (uint64_t i = 0; i < count; ++i) {
            FieldPathScope scope(sub.path_, static_cast<size_t>(i));
            KeyT k{};
            ValT v{};
            st = sub.readValue(static_cast<WireType>(rawKeyWt), k);
            if (!st) return st;
            st = sub.readValue(static_cast<WireType>(rawValWt), v);
            if (!st) return st;
            out.emplace(std::move(k), std::move(v));
        }
        mergeSubBudget(sub);
        return Status::ok();
    }

    template <typename Inner>
    [[nodiscard]] Status readOptional(std::optional<Inner>& out) {
        if (depth_ + 1 > options_.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in Optional", path_);
        }
        uint8_t hasValue = 0;
        Status st = readU8(hasValue);
        if (!st) return st;
        if (hasValue == 0) {
            out.reset();
            return Status::ok();
        }
        if (hasValue != 1) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid Optional presence byte", path_);
        }
        uint8_t rawWt = 0;
        st = readU8(rawWt);
        if (!st) return st;
        if (!isValidWireType(rawWt)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid WireType inside Optional", path_);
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
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in Variant", path_);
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
                out = std::monostate{};
                return Status::ok();
            } else {
                return Status::error(ErrorCode::InvalidFormat, "Null Variant with non-monostate variant", path_);
            }
        }

        uint8_t rawWt = 0;
        st = sub.readU8(rawWt);
        if (!st) return st;
        if (!isValidWireType(rawWt)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid WireType in Variant", path_);
        }

        bool matched = false;
        st = readVariantAlternative<0>(altId, static_cast<WireType>(rawWt), sub, out, matched);
        mergeSubBudget(sub);
        if (!st) return st;
        if (!matched) {
            return Status::error(ErrorCode::UnknownType, "Unknown Variant alternative TypeId", path_);
        }
        return Status::ok();
    }

    template <typename PtrT>
    [[nodiscard]] Status readSmartPtr(PtrT& out) {
        using Elem = typename PtrT::element_type;
        if (depth_ + 1 > options_.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in pointer", path_);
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
            out.reset();
            return Status::ok();
        }

        uint8_t rawWt = 0;
        st = sub.readU8(rawWt);
        if (!st) return st;
        if (!isValidWireType(rawWt)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid WireType in pointer", path_);
        }

        if constexpr (std::is_polymorphic_v<Elem>) {
            const TypeRegistry& reg =
                options_.typeRegistry != nullptr ? *options_.typeRegistry : TypeRegistry::global();
            const PolymorphicBinding* binding = reg.findBinding(typeIdOf<Elem>(), concreteId);
            if (binding == nullptr || !binding->binaryRead) {
                return Status::error(
                    ErrorCode::UnknownType,
                    "Polymorphic derived type missing binary reader binding",
                    path_);
            }
            if constexpr (kIsStdUniquePtr<PtrT>) {
                auto obj = reg.createUniqueDerived<Elem>(concreteId, typeIdOf<Elem>());
                if (!obj) {
                    return Status::error(ErrorCode::UnknownType, "Failed to instantiate polymorphic type", path_);
                }
                st = binding->binaryRead(sub, obj.get());
                mergeSubBudget(sub);
                if (!st) return st;
                out = std::move(obj);
                return Status::ok();
            } else {
                auto obj = reg.createSharedDerived<Elem>(concreteId, typeIdOf<Elem>());
                if (!obj) {
                    return Status::error(ErrorCode::UnknownType, "Failed to instantiate polymorphic type", path_);
                }
                st = binding->binaryRead(sub, obj.get());
                mergeSubBudget(sub);
                if (!st) return st;
                out = std::move(obj);
                return Status::ok();
            }
        } else {
            if constexpr (kIsStdUniquePtr<PtrT>) {
                auto obj = std::make_unique<Elem>();
                st = sub.readValue(static_cast<WireType>(rawWt), *obj);
                mergeSubBudget(sub);
                if (!st) return st;
                out = std::move(obj);
                return Status::ok();
            } else {
                auto obj = std::make_shared<Elem>();
                st = sub.readValue(static_cast<WireType>(rawWt), *obj);
                mergeSubBudget(sub);
                if (!st) return st;
                out = std::move(obj);
                return Status::ok();
            }
        }
    }

    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    size_t pos_ = 0;
    ReadOptions options_;
    AllocationBudget budget_;
    FieldPath path_;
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
