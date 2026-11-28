#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <string>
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

namespace cykive {

class BinaryWriter {
public:
    explicit BinaryWriter(WriteOptions options = {}) : options_(options) {}

    [[nodiscard]] const WriteOptions& options() const noexcept {
        return options_;
    }

    [[nodiscard]] const Status& status() const noexcept {
        return status_;
    }

    [[nodiscard]] const std::vector<uint8_t>& buffer() const noexcept {
        return buf_;
    }

    [[nodiscard]] std::vector<uint8_t> takeBuffer() noexcept {
        return std::move(buf_);
    }

    void reset() {
        buf_.clear();
        status_ = Status::ok();
        path_.clear();
    }

    void writeRawBytes(const void* data, size_t size) {
        if (size == 0) {
            return;
        }
        const size_t oldSize = buf_.size();
        buf_.resize(oldSize + size);
        bulkCopyBytes(buf_.data() + oldSize, data, size);
    }

    void writeU8(uint8_t v) {
        buf_.push_back(v);
    }

    void writeLe16(uint16_t v) {
        uint8_t tmp[2];
        storeLe16(tmp, v);
        buf_.insert(buf_.end(), tmp, tmp + 2);
    }

    void writeLe32(uint32_t v) {
        uint8_t tmp[4];
        storeLe32(tmp, v);
        buf_.insert(buf_.end(), tmp, tmp + 4);
    }

    void writeLe64(uint64_t v) {
        uint8_t tmp[8];
        storeLe64(tmp, v);
        buf_.insert(buf_.end(), tmp, tmp + 8);
    }

    void writeVarUIntValue(uint64_t v) {
        writeVarUInt(buf_, v);
    }

    void writeVarSIntValue(int64_t v) {
        writeVarSInt(buf_, v);
    }

    void setError(Status st) {
        if (status_.isOk()) {
            status_ = std::move(st);
        }
    }

    // Write any supported value payload (without FieldId/WireType prefix).
    template <typename T>
    Status writeValue(const T& value) {
        if (!status_.isOk()) {
            return status_;
        }
        using U = std::remove_cvref_t<T>;

        if constexpr (std::is_same_v<U, bool>) {
            writeVarUIntValue(value ? 1ULL : 0ULL);
            return status_;
        } else if constexpr (std::is_same_v<U, uint8_t> || std::is_same_v<U, uint16_t> ||
                             std::is_same_v<U, uint32_t> || std::is_same_v<U, uint64_t>) {
            writeVarUIntValue(static_cast<uint64_t>(value));
            return status_;
        } else if constexpr (std::is_same_v<U, int8_t> || std::is_same_v<U, int16_t> ||
                             std::is_same_v<U, int32_t> || std::is_same_v<U, int64_t>) {
            writeVarSIntValue(static_cast<int64_t>(value));
            return status_;
        } else if constexpr (std::is_enum_v<U>) {
            using Under = std::underlying_type_t<U>;
            if constexpr (std::is_signed_v<Under>) {
                writeVarSIntValue(static_cast<int64_t>(value));
            } else {
                writeVarUIntValue(static_cast<uint64_t>(value));
            }
            return status_;
        } else if constexpr (std::is_same_v<U, float>) {
            writeLe32(floatToLeBits(value, options_.deterministic));
            return status_;
        } else if constexpr (std::is_same_v<U, double>) {
            writeLe64(doubleToLeBits(value, options_.deterministic));
            return status_;
        } else if constexpr (std::is_same_v<U, std::string>) {
            writeVarUIntValue(static_cast<uint64_t>(value.size()));
            writeRawBytes(value.data(), value.size());
            return status_;
        } else if constexpr (kIsByteVector<U>) {
            writeVarUIntValue(static_cast<uint64_t>(value.size()));
            writeRawBytes(value.data(), value.size());
            return status_;
        } else if constexpr (kIsStdVector<U> || kIsStdArray<U> || kIsStdSpan<U>) {
            using Elem = std::remove_cv_t<typename U::value_type>;
            if constexpr (kIsBulkPodElement<Elem>) {
                return writeBulkPodArray<Elem>(value.data(), value.size());
            } else {
                return writeSequence(value);
            }
        } else if constexpr (kIsMapLike<U>) {
            return writeMap(value);
        } else if constexpr (kIsStdOptional<U>) {
            if (!value.has_value()) {
                writeU8(0);
                return status_;
            }
            writeU8(1);
            using Inner = typename U::value_type;
            writeU8(static_cast<uint8_t>(wireTypeOf<Inner>()));
            return writeValue(*value);
        } else if constexpr (kIsStdVariant<U>) {
            return writeVariant(value);
        } else if constexpr (kIsSmartPtr<U>) {
            return writeSmartPtr(value);
        } else if constexpr (HasTypeSchema<U>) {
            return writeStruct(value);
        } else {
            static_assert(HasTypeSchema<U>, "Unsupported type in BinaryWriter::writeValue");
            return status_;
        }
    }

    template <HasTypeSchema T>
    Status writeStruct(const T& obj) {
        if (!status_.isOk()) {
            return status_;
        }

        std::vector<EncodedField> encodedFields;
        const UnknownFieldsBag* unknownBag = nullptr;

        StructWriteVisitor<T> visitor(*this, obj, encodedFields, unknownBag);
        describeType<T>(visitor);
        if (!status_.isOk()) {
            return status_;
        }

        if (unknownBag != nullptr && !unknownBag->empty()) {
            for (const auto& uf : unknownBag->fields) {
                bool duplicate = false;
                for (const auto& existing : encodedFields) {
                    if (existing.id == uf.id) {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate) {
                    encodedFields.push_back(EncodedField{uf.id, uf.wireType, uf.rawPayload});
                }
            }
        }

        if (options_.deterministic) {
            std::sort(
                encodedFields.begin(),
                encodedFields.end(),
                [](const EncodedField& a, const EncodedField& b) { return a.id < b.id; });
        }

        std::vector<uint8_t> body;
        writeVarUInt(body, static_cast<uint64_t>(TypeSchema<T>::kVersion));
        writeVarUInt(body, static_cast<uint64_t>(encodedFields.size()));
        for (const auto& f : encodedFields) {
            uint8_t idBytes[2];
            storeLe16(idBytes, f.id);
            body.insert(body.end(), idBytes, idBytes + 2);
            body.push_back(static_cast<uint8_t>(f.wireType));
            body.insert(body.end(), f.payload.begin(), f.payload.end());
        }

        writeVarUIntValue(static_cast<uint64_t>(body.size()));
        writeRawBytes(body.data(), body.size());
        return status_;
    }

    // Write complete framed .cykive file (40-byte header + optional embedded schema + optional compression + XXH64).
    template <HasTypeSchema T>
    static Result<std::vector<uint8_t>> writeDocument(
        const T& root,
        const WriteOptions& opts = {},
        std::span<const uint8_t> prebuiltSchemaTable = {}) {
        BinaryWriter bodyWriter(opts);
        if (opts.embedSchema) {
            std::vector<uint8_t> autoSchemaBytes;
            std::span<const uint8_t> schemaSpan = prebuiltSchemaTable;
            if (schemaSpan.empty()) {
                SchemaTable table = SchemaTable::buildFromType<T>(opts.typeRegistry);
                autoSchemaBytes = table.encode();
                schemaSpan = autoSchemaBytes;
            }
            bodyWriter.writeVarUIntValue(static_cast<uint64_t>(schemaSpan.size()));
            if (!schemaSpan.empty()) {
                bodyWriter.writeRawBytes(schemaSpan.data(), schemaSpan.size());
            }
        }
        Status st = bodyWriter.writeStruct(root);
        if (!st) {
            return st;
        }

        std::vector<uint8_t> rawBody = bodyWriter.takeBuffer();
        std::vector<uint8_t> payload;
        HeaderFlags flags = HeaderFlags::None;
        if (opts.deterministic) {
            flags |= HeaderFlags::Deterministic;
        }
        if (opts.embedSchema) {
            flags |= HeaderFlags::EmbeddedSchema;
        }
        if (opts.computeChecksum) {
            flags |= HeaderFlags::HasChecksum;
        }

        if (opts.compression != nullptr) {
            std::vector<uint8_t> compressed;
            Status cst = opts.compression->compress(rawBody, compressed);
            if (!cst) {
                return cst;
            }
            flags |= HeaderFlags::CompressedBlocks;
            uint8_t codecBytes[4];
            storeLe32(codecBytes, opts.compression->codecId());
            payload.insert(payload.end(), codecBytes, codecBytes + 4);
            writeVarUInt(payload, static_cast<uint64_t>(rawBody.size()));
            payload.insert(payload.end(), compressed.begin(), compressed.end());
        } else {
            payload = std::move(rawBody);
        }

        FileHeader header;
        header.flags = flags;
        header.rootSchemaVersion = TypeSchema<T>::kVersion;
        header.rootTypeId = typeIdOf<T>();
        header.payloadSize = static_cast<uint64_t>(payload.size());
        header.checksumXxh64 = opts.computeChecksum ? xxh64(payload.data(), payload.size(), 0ULL) : 0ULL;

        std::vector<uint8_t> file;
        file.resize(kFileHeaderSize + payload.size());
        encodeFileHeader(header, file.data());
        if (!payload.empty()) {
            bulkCopyBytes(file.data() + kFileHeaderSize, payload.data(), payload.size());
        }
        return file;
    }

private:
    struct EncodedField {
        FieldId id = kInvalidFieldId;
        WireType wireType = WireType::Null;
        std::vector<uint8_t> payload;
    };

    template <typename T>
    struct StructWriteVisitor : SchemaVisitorBase<StructWriteVisitor<T>> {
        BinaryWriter& parent;
        const T& obj;
        std::vector<EncodedField>& fields;
        const UnknownFieldsBag*& unknownBag;

        StructWriteVisitor(
            BinaryWriter& p,
            const T& o,
            std::vector<EncodedField>& f,
            const UnknownFieldsBag*& u)
            : parent(p), obj(o), fields(f), unknownBag(u) {}

        template <typename Owner, typename MemberT>
        void onField(FieldMeta& meta, MemberT Owner::* ptr, const MemberT* /*defaultVal*/) {
            if (!parent.status_.isOk()) {
                return;
            }
            if (hasFlag(meta.flags, FieldFlags::Transient)) {
                return;
            }
            FieldPathScope scope(parent.path_, meta.name);
            BinaryWriter fieldWriter(parent.options_);
            Status st = fieldWriter.writeValue(obj.*ptr);
            if (!st) {
                parent.setError(std::move(st));
                return;
            }
            fields.push_back(EncodedField{
                meta.id,
                wireTypeOf<MemberT>(),
                fieldWriter.takeBuffer()
            });
        }

        template <typename Owner, typename BagT>
        void onUnknownFields(BagT Owner::* bagPtr) {
            unknownBag = &(obj.*bagPtr);
        }
    };

    template <typename Elem>
    Status writeBulkPodArray(const Elem* data, size_t count) {
        constexpr BulkPodKind kind = BulkPodTraits<Elem>::kKind;
        writeU8(static_cast<uint8_t>(kind));
        writeVarUIntValue(static_cast<uint64_t>(count));
        if (count == 0) {
            return status_;
        }

        const size_t totalBytes = count * sizeof(Elem);
        if constexpr (kIsLittleEndian && !std::is_floating_point_v<Elem>) {
            // Direct bulk copy at RAM bandwidth (AVX2 / NEON / memcpy).
            writeRawBytes(data, totalBytes);
        } else if constexpr (kIsLittleEndian && std::is_floating_point_v<Elem>) {
            if (!options_.deterministic) {
                writeRawBytes(data, totalBytes);
            } else {
                // Fast check: scan for any NaN; if none, single bulkCopyBytes!
                bool hasNaN = false;
                for (size_t i = 0; i < count; ++i) {
                    if (std::isnan(data[i])) {
                        hasNaN = true;
                        break;
                    }
                }
                if (!hasNaN) {
                    writeRawBytes(data, totalBytes);
                } else {
                    const size_t oldSize = buf_.size();
                    buf_.resize(oldSize + totalBytes);
                    uint8_t* dst = buf_.data() + oldSize;
                    for (size_t i = 0; i < count; ++i) {
                        if constexpr (std::is_same_v<Elem, float>) {
                            storeLe32(dst + i * 4, floatToLeBits(data[i], true));
                        } else {
                            storeLe64(dst + i * 8, doubleToLeBits(data[i], true));
                        }
                    }
                }
            }
        } else {
            // Big-endian portable fallback.
            const size_t oldSize = buf_.size();
            buf_.resize(oldSize + totalBytes);
            uint8_t* dst = buf_.data() + oldSize;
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
        return status_;
    }

    template <typename Seq>
    Status writeSequence(const Seq& seq) {
        using Elem = std::remove_cv_t<typename Seq::value_type>;
        BinaryWriter sub(options_);
        sub.writeVarUIntValue(static_cast<uint64_t>(seq.size()));
        sub.writeU8(static_cast<uint8_t>(wireTypeOf<Elem>()));
        for (size_t i = 0; i < seq.size(); ++i) {
            FieldPathScope scope(path_, i);
            Status st = sub.writeValue(seq[i]);
            if (!st) {
                setError(std::move(st));
                return status_;
            }
        }
        const auto& bytes = sub.buffer();
        writeVarUIntValue(static_cast<uint64_t>(bytes.size()));
        writeRawBytes(bytes.data(), bytes.size());
        return status_;
    }

    template <typename MapT>
    Status writeMap(const MapT& map) {
        using KeyT = typename MapT::key_type;
        using ValT = typename MapT::mapped_type;
        const auto entries = sortedMapEntries(map);

        BinaryWriter sub(options_);
        sub.writeVarUIntValue(static_cast<uint64_t>(entries.size()));
        sub.writeU8(static_cast<uint8_t>(wireTypeOf<KeyT>()));
        sub.writeU8(static_cast<uint8_t>(wireTypeOf<ValT>()));
        for (const auto* kv : entries) {
            Status stK = sub.writeValue(kv->first);
            if (!stK) {
                setError(std::move(stK));
                return status_;
            }
            Status stV = sub.writeValue(kv->second);
            if (!stV) {
                setError(std::move(stV));
                return status_;
            }
        }
        const auto& bytes = sub.buffer();
        writeVarUIntValue(static_cast<uint64_t>(bytes.size()));
        writeRawBytes(bytes.data(), bytes.size());
        return status_;
    }

    template <typename... Ts>
    Status writeVariant(const std::variant<Ts...>& var) {
        BinaryWriter sub(options_);
        Status visitStatus = Status::ok();
        std::visit(
            [&](const auto& alt) {
                using AltT = std::remove_cvref_t<decltype(alt)>;
                if constexpr (std::is_same_v<AltT, std::monostate>) {
                    sub.writeLe64(kInvalidTypeId);
                } else {
                    constexpr TypeId altId = typeIdOf<AltT>();
                    if constexpr (altId == kInvalidTypeId) {
                        visitStatus = Status::error(
                            ErrorCode::UnknownType,
                            "Variant alternative has no stable TypeId (specialize TypeSchema<T> or EnumSchema<E>)",
                            path_);
                    } else {
                        sub.writeLe64(altId);
                        sub.writeU8(static_cast<uint8_t>(wireTypeOf<AltT>()));
                        visitStatus = sub.writeValue(alt);
                    }
                }
            },
            var);
        if (!visitStatus) {
            setError(std::move(visitStatus));
            return status_;
        }
        const auto& bytes = sub.buffer();
        writeVarUIntValue(static_cast<uint64_t>(bytes.size()));
        writeRawBytes(bytes.data(), bytes.size());
        return status_;
    }

    template <typename PtrT>
    Status writeSmartPtr(const PtrT& ptr) {
        using Elem = typename PtrT::element_type;
        BinaryWriter sub(options_);
        if (!ptr) {
            sub.writeLe64(kInvalidTypeId);
        } else if constexpr (std::is_polymorphic_v<Elem>) {
            const TypeRegistry& reg =
                options_.typeRegistry != nullptr ? *options_.typeRegistry : TypeRegistry::global();
            TypeId baseId = typeIdOf<Elem>();
            if constexpr (HasVirtualTypeId<Elem>) {
                const TypeId derivedId = ptr->cykiveTypeId();
                const PolymorphicBinding* binding = nullptr;
                if (baseId != kInvalidTypeId) {
                    binding = reg.findBinding(baseId, derivedId);
                }
                if (binding == nullptr) {
                    binding = reg.detectDerivedBinding(baseId, ptr.get());
                }
                if (binding == nullptr || !binding->binaryWrite) {
                    setError(Status::error(
                        ErrorCode::UnknownType,
                        "Polymorphic derived type missing binary codec binding",
                        path_));
                    return status_;
                }
                sub.writeLe64(binding->derivedTypeId);
                sub.writeU8(static_cast<uint8_t>(WireType::Struct));
                Status st = binding->binaryWrite(sub, ptr.get());
                if (!st) {
                    setError(std::move(st));
                    return status_;
                }
            } else {
                const PolymorphicBinding* binding = reg.detectDerivedBinding(baseId, ptr.get());
                if (binding == nullptr || !binding->binaryWrite) {
                    setError(Status::error(
                        ErrorCode::UnknownType,
                        "Polymorphic derived type not registered for binary serialization",
                        path_));
                    return status_;
                }
                sub.writeLe64(binding->derivedTypeId);
                sub.writeU8(static_cast<uint8_t>(WireType::Struct));
                Status st = binding->binaryWrite(sub, ptr.get());
                if (!st) {
                    setError(std::move(st));
                    return status_;
                }
            }
        } else {
            sub.writeLe64(typeIdOf<Elem>());
            sub.writeU8(static_cast<uint8_t>(wireTypeOf<Elem>()));
            Status st = sub.writeValue(*ptr);
            if (!st) {
                setError(std::move(st));
                return status_;
            }
        }
        const auto& bytes = sub.buffer();
        writeVarUIntValue(static_cast<uint64_t>(bytes.size()));
        writeRawBytes(bytes.data(), bytes.size());
        return status_;
    }

    WriteOptions options_;
    std::vector<uint8_t> buf_;
    Status status_ = Status::ok();
    FieldPath path_;
};

} // namespace cykive
