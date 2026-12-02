#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include "cykive/binary/Compression.h"
#include "cykive/binary/WireFormat.h"
#include "cykive/core/Cpu.h"
#include "cykive/core/Endian.h"
#include "cykive/core/Hash.h"
#include "cykive/core/Status.h"
#include "cykive/core/Types.h"
#include "cykive/reflect/Schema.h"
#include "cykive/reflect/StlAdapters.h"
#include "cykive/reflect/TypeRegistry.h"
#include "cykive/versioning/SchemaTable.h"
#include "cykive/versioning/UnknownFields.h"

#if defined(_MSC_VER)
#define CYKIVE_WRITER_INLINE __forceinline
#elif defined(__GNUC__) || defined(__clang__)
#define CYKIVE_WRITER_INLINE inline __attribute__((always_inline))
#else
#define CYKIVE_WRITER_INLINE inline
#endif

namespace cykive {

// Concrete TypeId written in front of a non-polymorphic smart-pointer payload whose pointee has
// no stable TypeId (e.g. an enum without EnumSchema). kInvalidTypeId (0) is reserved for "null",
// so writing 0 here would make a non-null pointer read back as null.
inline constexpr TypeId kAnonymousPointeeTypeId = typeIdFromName("cykive.anonymous");

// Single-pass binary encoder.
//
// Everything is written straight into one growing buffer: length-prefixed blocks (struct bodies,
// sequences, maps, variants, pointers) reserve a 1-byte length that is patched in place when the
// block closes (and widened with a single memmove only for blocks of 128 bytes or more). Field
// bookkeeping lives in reusable member vectors, so a writer that is reused (see
// writeDocumentTo) performs no heap allocation once its buffers have grown.
//
// Error paths are built lazily: on failure each enclosing field/index prepends its segment to
// Status::path while unwinding, so the success path never touches strings.
class BinaryWriter {
public:
    explicit BinaryWriter(WriteOptions options = {}) : options_(options) {}

    // Copies/moves re-derive the cached storage pointer from their own buffer.
    BinaryWriter(const BinaryWriter& other)
        : options_(other.options_),
          buf_(other.buf_),
          len_(other.len_),
          status_(other.status_),
          fieldStack_(other.fieldStack_),
          scratch_(other.scratch_),
          depth_(other.depth_) {
        syncStorage();
    }

    BinaryWriter(BinaryWriter&& other) noexcept
        : options_(other.options_),
          buf_(std::move(other.buf_)),
          len_(other.len_),
          status_(std::move(other.status_)),
          fieldStack_(std::move(other.fieldStack_)),
          scratch_(std::move(other.scratch_)),
          depth_(other.depth_) {
        syncStorage();
        other.buf_.clear();
        other.len_ = 0;
        other.syncStorage();
    }

    BinaryWriter& operator=(const BinaryWriter& other) {
        if (this != &other) {
            BinaryWriter copy(other);
            *this = std::move(copy);
        }
        return *this;
    }

    BinaryWriter& operator=(BinaryWriter&& other) noexcept {
        if (this != &other) {
            options_ = other.options_;
            buf_ = std::move(other.buf_);
            len_ = other.len_;
            status_ = std::move(other.status_);
            fieldStack_ = std::move(other.fieldStack_);
            scratch_ = std::move(other.scratch_);
            depth_ = other.depth_;
            syncStorage();
            other.buf_.clear();
            other.len_ = 0;
            other.syncStorage();
        }
        return *this;
    }

    ~BinaryWriter() = default;

    [[nodiscard]] const WriteOptions& options() const noexcept {
        return options_;
    }

    // Changes the options of a writer that is being reused (keeps its buffers).
    void setOptions(const WriteOptions& options) noexcept {
        options_ = options;
    }

    [[nodiscard]] const Status& status() const noexcept {
        return status_;
    }

    [[nodiscard]] const std::vector<uint8_t>& buffer() const {
        buf_.resize(len_);
        syncStorage();
        return buf_;
    }

    [[nodiscard]] std::vector<uint8_t> takeBuffer() {
        buf_.resize(len_);
        len_ = 0;
        std::vector<uint8_t> out = std::move(buf_);
        buf_.clear();
        syncStorage();
        return out;
    }

    // Number of bytes written so far.
    [[nodiscard]] size_t size() const noexcept {
        return len_;
    }

    void reset() {
        len_ = 0;
        status_ = Status::ok();
        fieldStack_.clear();
        depth_ = 0;
    }

    void reserve(size_t bytes) {
        if (buf_.size() < bytes) {
            buf_.resize(bytes);
            syncStorage();
        }
    }

    void writeRawBytes(const void* data, size_t size) {
        if (size == 0) {
            return;
        }
        if (size >= kBulkThreshold) {
            // Leave headroom so closing the enclosing blocks does not force another full copy.
            const size_t needed = len_ + size;
            if (buf_.size() < needed) {
                buf_.resize(needed + needed / 8 + 64);
                syncStorage();
            }
        }
        std::memcpy(appendUninit(size), data, size);
    }

    CYKIVE_WRITER_INLINE void writeU8(uint8_t v) {
        putByte(v);
    }

    CYKIVE_WRITER_INLINE void writeLe16(uint16_t v) {
        storeLe16(appendUninit(2), v);
    }

    CYKIVE_WRITER_INLINE void writeLe32(uint32_t v) {
        storeLe32(appendUninit(4), v);
    }

    CYKIVE_WRITER_INLINE void writeLe64(uint64_t v) {
        storeLe64(appendUninit(8), v);
    }

    CYKIVE_WRITER_INLINE void writeVarUIntValue(uint64_t v) {
        if (v < 0x80ULL) {
            putByte(static_cast<uint8_t>(v));
            return;
        }
        uint8_t tmp[10];
        const size_t n = encodeVarUInt(tmp, v);
        std::memcpy(appendUninit(n), tmp, n);
    }

    CYKIVE_WRITER_INLINE void writeVarSIntValue(int64_t v) {
        writeVarUIntValue(zigzagEncode(v));
    }

    void setError(Status st) {
        if (status_.isOk()) {
            status_ = std::move(st);
        }
    }

    // Write any supported value payload (without FieldId/WireType prefix).
    template <typename T>
    Status writeValue(const T& value) {
        if (status_.isOk()) {
            put(value);
        }
        return status_;
    }

    template <HasTypeSchema T>
    Status writeStruct(const T& obj) {
        if (status_.isOk()) {
            putStruct(obj);
        }
        return status_;
    }

    // Encode a complete framed .cykive document into `out` (its previous content is discarded,
    // its capacity is reused). Uses this writer's options and scratch buffers, so calling it
    // repeatedly on the same writer and the same `out` vector does not allocate in steady state.
    template <HasTypeSchema T>
    Status writeDocumentTo(
        std::vector<uint8_t>& out,
        const T& root,
        std::span<const uint8_t> prebuiltSchemaTable = {}) {
        CYKIVE_TRACE_SCOPE("CyKive.Binary.Write");
        reset();
        buf_.swap(out);
        if (buf_.size() < buf_.capacity()) {
            buf_.resize(buf_.capacity()); // use the whole recycled allocation as scratch space
        }
        if (buf_.size() < 256) {
            buf_.resize(256);
        }
        syncStorage();
        if (fieldStack_.capacity() < 32) {
            fieldStack_.reserve(32);
        }

        const bool compress = options_.compression != nullptr;
        // Uncompressed documents are encoded in place right after the header slot.
        const size_t bodyStart = compress ? 0 : kFileHeaderSize;
        len_ = 0;
        (void)appendUninit(bodyStart);

        if (options_.embedSchema) {
            std::vector<uint8_t> autoSchemaBytes;
            std::span<const uint8_t> schemaSpan = prebuiltSchemaTable;
            if (schemaSpan.empty()) {
                SchemaTable table = SchemaTable::buildFromType<T>(options_.typeRegistry);
                autoSchemaBytes = table.encode();
                schemaSpan = autoSchemaBytes;
            }
            writeVarUIntValue(static_cast<uint64_t>(schemaSpan.size()));
            writeRawBytes(schemaSpan.data(), schemaSpan.size());
        }
        putStruct(root);
        if (!status_.isOk()) {
            len_ = 0;
            buf_.clear();
            buf_.swap(out);
            syncStorage();
            return status_;
        }

        HeaderFlags flags = HeaderFlags::None;
        if (options_.deterministic) {
            flags |= HeaderFlags::Deterministic;
        }
        if (options_.embedSchema) {
            flags |= HeaderFlags::EmbeddedSchema;
        }
        if (options_.computeChecksum) {
            flags |= HeaderFlags::HasChecksum;
        }

        if (compress) {
            std::vector<uint8_t> compressed;
            Status cst = options_.compression->compress(std::span<const uint8_t>(buf_.data(), len_), compressed);
            if (!cst) {
                len_ = 0;
                buf_.clear();
                buf_.swap(out);
                syncStorage();
                return cst;
            }
            flags |= HeaderFlags::CompressedBlocks;
            const uint64_t rawSize = static_cast<uint64_t>(len_);
            len_ = 0;
            (void)appendUninit(kFileHeaderSize);
            writeLe32(options_.compression->codecId());
            writeVarUIntValue(rawSize);
            writeRawBytes(compressed.data(), compressed.size());
        }

        const size_t payloadSize = len_ - kFileHeaderSize;
        FileHeader header;
        header.flags = flags;
        header.rootSchemaVersion = TypeSchema<T>::kVersion;
        header.rootTypeId = typeIdOf<T>();
        header.payloadSize = static_cast<uint64_t>(payloadSize);
        header.checksumXxh64 =
            options_.computeChecksum ? xxh64(buf_.data() + kFileHeaderSize, payloadSize, 0ULL) : 0ULL;
        encodeFileHeader(header, buf_.data());
        buf_.resize(len_);
        len_ = 0;
        buf_.swap(out);
        syncStorage();
        CYKIVE_TRACE_VALUE(binaryWriteBytes, out.size());
        return Status::ok();
    }

    // Write complete framed .cykive file (40-byte header + optional embedded schema + optional compression + XXH64).
    template <HasTypeSchema T>
    static Status writeDocumentInto(
        std::vector<uint8_t>& out,
        const T& root,
        const WriteOptions& opts = {},
        std::span<const uint8_t> prebuiltSchemaTable = {}) {
        BinaryWriter writer(opts);
        return writer.writeDocumentTo(out, root, prebuiltSchemaTable);
    }

    template <HasTypeSchema T>
    static Result<std::vector<uint8_t>> writeDocument(
        const T& root,
        const WriteOptions& opts = {},
        std::span<const uint8_t> prebuiltSchemaTable = {}) {
        std::vector<uint8_t> file;
        Status st = writeDocumentInto(file, root, opts, prebuiltSchemaTable);
        if (!st) {
            return st;
        }
        return file;
    }

private:
    static constexpr size_t kBulkThreshold = 4096;

    // buf_ is used as raw storage: its size() is the physical capacity in use and len_ the
    // logical length, so appending never value-initializes byte by byte. buffer()/takeBuffer()
    // trim buf_ to len_.
    // base_/cap_ cache buf_.data()/buf_.size() so the hot append path is a compare + store.
    void syncStorage() const noexcept {
        base_ = buf_.data();
        cap_ = buf_.size();
    }

#if defined(_MSC_VER)
    __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
    __attribute__((noinline))
#endif
    void grow(size_t needed) {
        size_t grown = buf_.size() * 2;
        if (grown < 256) grown = 256;
        buf_.resize(grown > needed ? grown : needed);
        syncStorage();
    }

    CYKIVE_WRITER_INLINE void ensureCapacity(size_t needed) {
        if (needed > cap_) {
            grow(needed);
        }
    }

    // Grows the logical length by `n` bytes and returns a pointer to the new tail.
    CYKIVE_WRITER_INLINE uint8_t* appendUninit(size_t n) {
        ensureCapacity(len_ + n);
        uint8_t* p = base_ + len_;
        len_ += n;
        return p;
    }

    CYKIVE_WRITER_INLINE void putByte(uint8_t v) {
        if (len_ == cap_) {
            grow(len_ + 1);
        }
        base_[len_++] = v;
    }

    struct FieldRecord {
        FieldId id = kInvalidFieldId;
        size_t start = 0; // absolute offset of the le16 FieldId in buf_
        size_t end = 0;   // one past the field payload
    };

    // ---- lazy error paths -------------------------------------------------------------------
    void prependPathField(std::string_view name) {
        prependStatusPathField(status_, name);
    }

    void prependPathIndex(size_t index) {
        prependStatusPathIndex(status_, index);
    }

    void failDepth() {
        setError(Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded while writing"));
    }

    // ---- length-prefixed blocks --------------------------------------------------------------
    // Reserves a 1-byte length slot and returns the body start offset.
    size_t beginBlock() {
        putByte(0);
        return len_;
    }

    // Patches the varuint byte length of the block opened at `bodyStart`.
    void endBlock(size_t bodyStart) {
        patchVarUInt(bodyStart - 1, static_cast<uint64_t>(len_ - bodyStart));
    }

    // Overwrites the 1-byte placeholder at `slot` with varuint(value), widening it if needed.
    void patchVarUInt(size_t slot, uint64_t value) {
        if (value < 0x80ULL) {
            base_[slot] = static_cast<uint8_t>(value);
            return;
        }
        uint8_t tmp[10];
        const size_t n = encodeVarUInt(tmp, value);
        base_[slot] = tmp[0];
        const size_t extra = n - 1;
        ensureCapacity(len_ + extra);
        uint8_t* base = base_;
        std::memmove(base + slot + 1 + extra, base + slot + 1, len_ - (slot + 1));
        std::memcpy(base + slot + 1, tmp + 1, extra);
        len_ += extra;
    }

    struct DepthGuard {
        BinaryWriter& w;
        bool ok;
        explicit DepthGuard(BinaryWriter& writer) : w(writer), ok(++writer.depth_ <= writer.options_.maxDepth) {
            if (!ok) {
                w.failDepth();
            }
        }
        ~DepthGuard() {
            --w.depth_;
        }
        DepthGuard(const DepthGuard&) = delete;
        DepthGuard& operator=(const DepthGuard&) = delete;
    };

    // ---- values ------------------------------------------------------------------------------
    template <typename T>
    void put(const T& value) {
        using U = std::remove_cvref_t<T>;

        if constexpr (std::is_same_v<U, bool>) {
            putByte(value ? uint8_t{1} : uint8_t{0});
        } else if constexpr (std::is_same_v<U, uint8_t> || std::is_same_v<U, uint16_t> ||
                             std::is_same_v<U, uint32_t> || std::is_same_v<U, uint64_t>) {
            writeVarUIntValue(static_cast<uint64_t>(value));
        } else if constexpr (std::is_same_v<U, int8_t> || std::is_same_v<U, int16_t> ||
                             std::is_same_v<U, int32_t> || std::is_same_v<U, int64_t>) {
            writeVarSIntValue(static_cast<int64_t>(value));
        } else if constexpr (std::is_enum_v<U>) {
            using Under = std::underlying_type_t<U>;
            if constexpr (std::is_signed_v<Under>) {
                writeVarSIntValue(static_cast<int64_t>(value));
            } else {
                writeVarUIntValue(static_cast<uint64_t>(value));
            }
        } else if constexpr (std::is_same_v<U, float>) {
            writeLe32(floatToLeBits(value, options_.deterministic));
        } else if constexpr (std::is_same_v<U, double>) {
            writeLe64(doubleToLeBits(value, options_.deterministic));
        } else if constexpr (std::is_same_v<U, std::string> || std::is_same_v<U, std::string_view>) {
            writeVarUIntValue(static_cast<uint64_t>(value.size()));
            writeRawBytes(value.data(), value.size());
        } else if constexpr (kIsByteVector<U>) {
            writeVarUIntValue(static_cast<uint64_t>(value.size()));
            writeRawBytes(value.data(), value.size());
        } else if constexpr (kIsStdVector<U> || kIsStdArray<U> || kIsStdSpan<U>) {
            using Elem = std::remove_cv_t<typename U::value_type>;
            if constexpr (kIsBulkPodElement<Elem>) {
                putBulkPodArray<Elem>(value.data(), value.size());
            } else {
                putSequence(value);
            }
        } else if constexpr (kIsMapLike<U>) {
            putMap(value);
        } else if constexpr (kIsStdOptional<U>) {
            if (!value.has_value()) {
                putByte(0);
                return;
            }
            DepthGuard guard(*this);
            if (!guard.ok) {
                return;
            }
            putByte(1);
            using Inner = typename U::value_type;
            putByte(static_cast<uint8_t>(wireTypeOf<Inner>()));
            put(*value);
        } else if constexpr (kIsStdVariant<U>) {
            putVariant(value);
        } else if constexpr (kIsSmartPtr<U>) {
            putSmartPtr(value);
        } else if constexpr (HasTypeSchema<U>) {
            putStruct(value);
        } else {
            static_assert(HasTypeSchema<U>, "Unsupported type in BinaryWriter::writeValue");
        }
    }

    template <typename T>
    struct StructWriteVisitor : SchemaVisitorBase<StructWriteVisitor<T>> {
        static constexpr bool kLightweightFieldMeta = true;
        static constexpr bool kNeedsFieldDefaults = false;

        BinaryWriter& w;
        const T& obj;
        const UnknownFieldsBag* unknownBag = nullptr;

        StructWriteVisitor(BinaryWriter& writer, const T& o) : w(writer), obj(o) {}

        template <typename Owner, typename MemberT>
        void onField(const FieldInfo& info, MemberT Owner::* ptr, const MemberT* /*defaultVal*/) {
            if (!w.status_.isOk() || hasFlag(info.flags, FieldFlags::Transient)) {
                return;
            }
            const size_t start = w.len_;
            uint8_t* hdr = w.appendUninit(3);
            storeLe16(hdr, info.id);
            hdr[2] = static_cast<uint8_t>(wireTypeOf<MemberT>());
            w.put(obj.*ptr);
            if (!w.status_.isOk()) {
                w.prependPathField(info.name);
                return;
            }
            w.fieldStack_.push_back(FieldRecord{info.id, start, w.len_});
        }

        template <typename Owner, typename BagT>
        void onUnknownFields(BagT Owner::* bagPtr) {
            unknownBag = &(obj.*bagPtr);
        }
    };

    template <HasTypeSchema T>
    void putStruct(const T& obj) {
        DepthGuard guard(*this);
        if (!guard.ok) {
            return;
        }
        const size_t bodyStart = beginBlock();
        writeVarUIntValue(static_cast<uint64_t>(TypeSchema<T>::kVersion));
        const size_t countSlot = len_;
        putByte(0);
        const size_t fieldsStart = len_;
        const size_t recBase = fieldStack_.size();

        StructWriteVisitor<T> visitor(*this, obj);
        describeType<T>(visitor);
        if (!status_.isOk()) {
            fieldStack_.resize(recBase);
            return;
        }

        if (visitor.unknownBag != nullptr && !visitor.unknownBag->empty()) {
            const size_t knownEnd = fieldStack_.size();
            for (const auto& uf : visitor.unknownBag->fields) {
                bool duplicate = false;
                for (size_t i = recBase; i < knownEnd; ++i) {
                    if (fieldStack_[i].id == uf.id) {
                        duplicate = true;
                        break;
                    }
                }
                if (duplicate) {
                    continue;
                }
                const size_t start = len_;
                uint8_t* hdr = appendUninit(3);
                storeLe16(hdr, uf.id);
                hdr[2] = static_cast<uint8_t>(uf.wireType);
                writeRawBytes(uf.rawPayload.data(), uf.rawPayload.size());
                fieldStack_.push_back(FieldRecord{uf.id, start, len_});
            }
        }

        const size_t recEnd = fieldStack_.size();
        if (options_.deterministic) {
            sortFieldsInPlace(recBase, recEnd, fieldsStart);
        }
        const uint64_t fieldCount = static_cast<uint64_t>(recEnd - recBase);
        fieldStack_.resize(recBase);
        patchVarUInt(countSlot, fieldCount);
        endBlock(bodyStart);
    }

    // Reorders the encoded fields [fieldsStart, end) by FieldId when they were not already
    // emitted in ascending order (schemas usually declare ids in order, so this is rare).
    void sortFieldsInPlace(size_t recBase, size_t recEnd, size_t fieldsStart) {
        bool sorted = true;
        for (size_t i = recBase + 1; i < recEnd; ++i) {
            if (fieldStack_[i].id < fieldStack_[i - 1].id) {
                sorted = false;
                break;
            }
        }
        if (sorted) {
            return;
        }
        scratch_.assign(buf_.begin() + static_cast<std::ptrdiff_t>(fieldsStart),
                        buf_.begin() + static_cast<std::ptrdiff_t>(len_));
        const auto first = fieldStack_.begin() + static_cast<std::ptrdiff_t>(recBase);
        const auto last = fieldStack_.begin() + static_cast<std::ptrdiff_t>(recEnd);
        std::stable_sort(first, last, [](const FieldRecord& a, const FieldRecord& b) { return a.id < b.id; });
        size_t dst = fieldsStart;
        for (auto it = first; it != last; ++it) {
            const size_t len = it->end - it->start;
            std::memcpy(base_ + dst, scratch_.data() + (it->start - fieldsStart), len);
            dst += len;
        }
    }

    template <typename Elem>
    void putBulkPodArray(const Elem* data, size_t count) {
        constexpr BulkPodKind kind = BulkPodTraits<Elem>::kKind;
        putByte(static_cast<uint8_t>(kind));
        writeVarUIntValue(static_cast<uint64_t>(count));
        if (count == 0) {
            return;
        }

        const size_t totalBytes = count * sizeof(Elem);
        if constexpr (kNativeLittleEndianFastPath && !std::is_floating_point_v<Elem>) {
            writeRawBytes(data, totalBytes);
        } else if constexpr (kNativeLittleEndianFastPath && std::is_floating_point_v<Elem>) {
            const size_t oldSize = len_;
            writeRawBytes(data, totalBytes);
            if (options_.deterministic) {
                // Canonicalize NaN payloads in place (single pass over the copied bytes).
                uint8_t* dst = base_ + oldSize;
                for (size_t i = 0; i < count; ++i) {
                    if (std::isnan(data[i])) {
                        if constexpr (std::is_same_v<Elem, float>) {
                            storeLe32(dst + i * 4, kCanonicalNaN32Bits);
                        } else {
                            storeLe64(dst + i * 8, kCanonicalNaN64Bits);
                        }
                    }
                }
            }
        } else {
            // Big-endian portable fallback.
            uint8_t* dst = appendUninit(totalBytes);
            for (size_t i = 0; i < count; ++i) {
                if constexpr (sizeof(Elem) == 1) {
                    dst[i] = static_cast<uint8_t>(data[i]);
                } else if constexpr (sizeof(Elem) == 2) {
                    storeLe16(dst + i * 2, static_cast<uint16_t>(data[i]));
                } else if constexpr (std::is_same_v<Elem, float>) {
                    storeLe32(dst + i * 4, floatToLeBits(data[i], options_.deterministic));
                } else if constexpr (sizeof(Elem) == 4) {
                    storeLe32(dst + i * 4, static_cast<uint32_t>(data[i]));
                } else if constexpr (std::is_same_v<Elem, double>) {
                    storeLe64(dst + i * 8, doubleToLeBits(data[i], options_.deterministic));
                } else {
                    storeLe64(dst + i * 8, static_cast<uint64_t>(data[i]));
                }
            }
        }
    }

    template <typename Seq>
    void putSequence(const Seq& seq) {
        using Elem = std::remove_cv_t<typename Seq::value_type>;
        DepthGuard guard(*this);
        if (!guard.ok) {
            return;
        }
        const size_t bodyStart = beginBlock();
        writeVarUIntValue(static_cast<uint64_t>(seq.size()));
        putByte(static_cast<uint8_t>(wireTypeOf<Elem>()));
        for (size_t i = 0; i < seq.size(); ++i) {
            put(seq[i]);
            if (!status_.isOk()) {
                prependPathIndex(i);
                return;
            }
        }
        endBlock(bodyStart);
    }

    template <typename MapT>
    void putMapEntry(const typename MapT::value_type& kv, size_t index) {
        put(kv.first);
        if (status_.isOk()) {
            put(kv.second);
        }
        if (!status_.isOk()) {
            prependPathIndex(index);
        }
    }

    template <typename MapT>
    void putMap(const MapT& map) {
        using KeyT = typename MapT::key_type;
        using ValT = typename MapT::mapped_type;
        DepthGuard guard(*this);
        if (!guard.ok) {
            return;
        }
        const size_t bodyStart = beginBlock();
        writeVarUIntValue(static_cast<uint64_t>(map.size()));
        putByte(static_cast<uint8_t>(wireTypeOf<KeyT>()));
        putByte(static_cast<uint8_t>(wireTypeOf<ValT>()));
        size_t index = 0;
        if constexpr (kIsStdUnorderedMap<MapT>) {
            for (const auto* kv : sortedMapEntries(map)) {
                putMapEntry<MapT>(*kv, index++);
                if (!status_.isOk()) {
                    return;
                }
            }
        } else {
            for (const auto& kv : map) {
                putMapEntry<MapT>(kv, index++);
                if (!status_.isOk()) {
                    return;
                }
            }
        }
        endBlock(bodyStart);
    }

    template <typename... Ts>
    void putVariant(const std::variant<Ts...>& var) {
        DepthGuard guard(*this);
        if (!guard.ok) {
            return;
        }
        const size_t bodyStart = beginBlock();
        std::visit(
            [&](const auto& alt) {
                using AltT = std::remove_cvref_t<decltype(alt)>;
                if constexpr (std::is_same_v<AltT, std::monostate>) {
                    writeLe64(kInvalidTypeId);
                } else {
                    constexpr TypeId altId = typeIdOf<AltT>();
                    if constexpr (altId == kInvalidTypeId) {
                        setError(Status::error(
                            ErrorCode::UnknownType,
                            "Variant alternative has no stable TypeId (specialize TypeSchema<T> or EnumSchema<E>)"));
                    } else {
                        writeLe64(altId);
                        putByte(static_cast<uint8_t>(wireTypeOf<AltT>()));
                        put(alt);
                    }
                }
            },
            var);
        if (status_.isOk()) {
            endBlock(bodyStart);
        }
    }

    template <typename PtrT>
    void putSmartPtr(const PtrT& ptr) {
        using Elem = typename PtrT::element_type;
        DepthGuard guard(*this);
        if (!guard.ok) {
            return;
        }
        const size_t bodyStart = beginBlock();
        if (!ptr) {
            writeLe64(kInvalidTypeId);
        } else if constexpr (std::is_polymorphic_v<Elem>) {
            const TypeRegistry& reg =
                options_.typeRegistry != nullptr ? *options_.typeRegistry : TypeRegistry::global();
            constexpr TypeId baseId = typeIdOf<Elem>();
            const PolymorphicBinding* binding = nullptr;
            if constexpr (HasVirtualTypeId<Elem> && baseId != kInvalidTypeId) {
                binding = reg.findBinding(baseId, ptr->cykiveTypeId());
            }
            if (binding == nullptr) {
                binding = reg.detectDerivedBinding(baseId, ptr.get());
            }
            if (binding == nullptr || !binding->binaryWrite) {
                setError(Status::error(
                    ErrorCode::UnknownType,
                    "Polymorphic derived type not registered for binary serialization"));
                return;
            }
            writeLe64(binding->derivedTypeId);
            putByte(static_cast<uint8_t>(WireType::Struct));
            Status st = binding->binaryWrite(*this, ptr.get());
            if (!st) {
                setError(std::move(st));
                return;
            }
        } else {
            if constexpr (typeIdOf<Elem>() != kInvalidTypeId) {
                writeLe64(typeIdOf<Elem>());
            } else {
                writeLe64(kAnonymousPointeeTypeId);
            }
            putByte(static_cast<uint8_t>(wireTypeOf<Elem>()));
            put(*ptr);
        }
        if (status_.isOk()) {
            endBlock(bodyStart);
        }
    }

    WriteOptions options_;
    mutable std::vector<uint8_t> buf_;
    mutable uint8_t* base_ = nullptr;
    mutable size_t cap_ = 0;
    size_t len_ = 0;
    Status status_ = Status::ok();
    std::vector<FieldRecord> fieldStack_;
    std::vector<uint8_t> scratch_;
    uint32_t depth_ = 0;
};

} // namespace cykive
