#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include "cykive/core/Limits.h"
#include "cykive/core/Status.h"
#include "cykive/core/Types.h"
#include "cykive/json/JsonValue.h"
#include "cykive/json/JsonWriter.h"
#include "cykive/reflect/Schema.h"
#include "cykive/reflect/StlAdapters.h"
#include "cykive/reflect/TypeRegistry.h"
#include "cykive/versioning/MigrationRegistry.h"

namespace cykive {

struct JsonReadOptions {
    ReadLimits limits{};
    bool allowComments = false;       // JSONC: // and /* ... */
    bool allowTrailingCommas = false; // JSONC: trailing commas before } or ]
    const TypeRegistry* typeRegistry = nullptr;
    const MigrationRegistry* migrations = nullptr;
};

class JsonReader {
public:
    explicit JsonReader(JsonReadOptions options = {})
        : options_(options), budget_(options.limits.maxTotalAllocationBytes) {}

    [[nodiscard]] static Result<JsonValue> parseJson(
        std::string_view text,
        const JsonReadOptions& options = {});

    [[nodiscard]] const JsonReadOptions& options() const noexcept { return options_; }
    [[nodiscard]] FieldPath& fieldPath() noexcept { return path_; }

    template <typename T>
    [[nodiscard]] Status readValue(const JsonValue& val, T& out) {
        using U = std::remove_cvref_t<T>;

        if constexpr (std::is_same_v<U, bool>) {
            if (const auto* b = std::get_if<bool>(&val.data)) {
                out = *b;
                return Status::ok();
            }
            if (val.isNumber()) {
                auto iRes = val.toInt64();
                if (!iRes) return iRes.status();
                out = (iRes.value() != 0);
                return Status::ok();
            }
            return Status::error(ErrorCode::TypeMismatch, "Expected JSON bool", path_);
        } else if constexpr (std::is_same_v<U, int8_t> || std::is_same_v<U, int16_t> ||
                             std::is_same_v<U, int32_t> || std::is_same_v<U, int64_t>) {
            auto r = val.toInt64();
            if (!r) return Status::error(r.status().code, r.status().message, path_);
            if (!checkedNarrowSigned<U>(r.value(), out)) {
                return Status::error(ErrorCode::TypeMismatch, "JSON signed integer out of range for target type", path_);
            }
            return Status::ok();
        } else if constexpr (std::is_same_v<U, uint8_t> || std::is_same_v<U, uint16_t> ||
                             std::is_same_v<U, uint32_t> || std::is_same_v<U, uint64_t>) {
            auto r = val.toUInt64();
            if (!r) return Status::error(r.status().code, r.status().message, path_);
            if (!checkedNarrowUnsigned<U>(r.value(), out)) {
                return Status::error(ErrorCode::TypeMismatch, "JSON unsigned integer out of range for target type", path_);
            }
            return Status::ok();
        } else if constexpr (std::is_same_v<U, float> || std::is_same_v<U, double>) {
            if (const auto* obj = val.asObject()) {
                auto fit = obj->find("__float");
                if (fit != obj->end() && fit->second.isString()) {
                    const std::string& tag = *fit->second.asString();
                    if (tag == "NaN") {
                        out = std::numeric_limits<U>::quiet_NaN();
                        return Status::ok();
                    }
                    if (tag == "Infinity") {
                        out = std::numeric_limits<U>::infinity();
                        return Status::ok();
                    }
                    if (tag == "-Infinity") {
                        out = -std::numeric_limits<U>::infinity();
                        return Status::ok();
                    }
                    return Status::error(ErrorCode::InvalidFormat, "Invalid __float tag in JSON", path_);
                }
            }
            auto r = val.toDouble();
            if (!r) return Status::error(r.status().code, r.status().message, path_);
            if constexpr (std::is_same_v<U, float>) {
                if (!checkedDoubleToFloat(r.value(), out)) {
                    return Status::error(ErrorCode::TypeMismatch, "JSON number overflows float32", path_);
                }
            } else {
                out = r.value();
            }
            return Status::ok();
        } else if constexpr (std::is_same_v<U, std::string>) {
            const auto* s = val.asString();
            if (s == nullptr) {
                return Status::error(ErrorCode::TypeMismatch, "Expected JSON string", path_);
            }
            if (s->size() > options_.limits.maxStringBytes) {
                return Status::error(ErrorCode::LimitExceeded, "JSON string exceeds maxStringBytes", path_);
            }
            Status st = budget_.tryReserve(s->size(), path_);
            if (!st) return st;
            out = *s;
            return Status::ok();
        } else if constexpr (std::is_enum_v<U>) {
            if constexpr (HasEnumSchema<U>) {
                if (const auto* s = val.asString()) {
                    for (const auto& e : EnumSchema<U>::entries()) {
                        if (e.name == *s) {
                            out = static_cast<U>(e.value);
                            return Status::ok();
                        }
                    }
                    return Status::error(ErrorCode::InvalidFormat, "Unknown enum name in JSON", path_);
                }
            }
            using Under = std::underlying_type_t<U>;
            if constexpr (std::is_signed_v<Under>) {
                auto r = val.toInt64();
                if (!r) return Status::error(r.status().code, r.status().message, path_);
                Under raw = 0;
                if (!checkedNarrowSigned<Under>(r.value(), raw)) {
                    return Status::error(ErrorCode::TypeMismatch, "JSON enum integer out of range", path_);
                }
                out = static_cast<U>(raw);
            } else {
                auto r = val.toUInt64();
                if (!r) return Status::error(r.status().code, r.status().message, path_);
                Under raw = 0;
                if (!checkedNarrowUnsigned<Under>(r.value(), raw)) {
                    return Status::error(ErrorCode::TypeMismatch, "JSON enum unsigned integer out of range", path_);
                }
                out = static_cast<U>(raw);
            }
            return Status::ok();
        } else if constexpr (kIsByteVector<U>) {
            if (const auto* s = val.asString()) {
                auto dec = decodeBase64(*s);
                if (!dec) return Status::error(dec.status().code, dec.status().message, path_);
                if (dec.value().size() > options_.limits.maxSequenceElements) {
                    return Status::error(ErrorCode::LimitExceeded, "Decoded bytes exceed maxSequenceElements", path_);
                }
                Status st = budget_.tryReserve(dec.value().size(), path_);
                if (!st) return st;
                out.resize(dec.value().size());
                if (!dec.value().empty()) {
                    std::memcpy(out.data(), dec.value().data(), dec.value().size());
                }
                return Status::ok();
            }
            if (const auto* arr = val.asArray()) {
                if (arr->size() > options_.limits.maxSequenceElements) {
                    return Status::error(ErrorCode::LimitExceeded, "Byte array exceeds maxSequenceElements", path_);
                }
                Status st = budget_.tryReserve(arr->size(), path_);
                if (!st) return st;
                out.resize(arr->size());
                for (size_t i = 0; i < arr->size(); ++i) {
                    auto b = (*arr)[i].toUInt64();
                    if (!b) return Status::error(b.status().code, b.status().message, path_);
                    uint8_t byteVal = 0;
                    if (!checkedNarrowUnsigned<uint8_t>(b.value(), byteVal)) {
                        return Status::error(ErrorCode::TypeMismatch, "Byte array element out of [0, 255] range", path_);
                    }
                    out[i] = static_cast<typename U::value_type>(byteVal);
                }
                return Status::ok();
            }
            return Status::error(ErrorCode::TypeMismatch, "Expected base64 string or array for bytes", path_);
        } else if constexpr (kIsStdVector<U>) {
            if (depth_ + 1 > options_.limits.maxDepth) {
                return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in JSON vector", path_);
            }
            const auto* arr = val.asArray();
            if (arr == nullptr) {
                return Status::error(ErrorCode::TypeMismatch, "Expected JSON array for vector", path_);
            }
            if (arr->size() > options_.limits.maxSequenceElements) {
                return Status::error(ErrorCode::LimitExceeded, "JSON array exceeds maxSequenceElements", path_);
            }
            using Elem = typename U::value_type;
            uint64_t bytes = 0;
            if (!AllocationBudget::multiplyChecked(arr->size(), sizeof(Elem), bytes)) {
                return Status::error(ErrorCode::LimitExceeded, "Vector allocation overflow", path_);
            }
            Status st = budget_.tryReserve(bytes, path_);
            if (!st) return st;
            ++depth_;
            out.clear();
            out.resize(arr->size());
            for (size_t i = 0; i < arr->size(); ++i) {
                FieldPathScope scope(path_, i);
                st = readValue((*arr)[i], out[i]);
                if (!st) {
                    --depth_;
                    return st;
                }
            }
            --depth_;
            return Status::ok();
        } else if constexpr (kIsStdArray<U>) {
            if (depth_ + 1 > options_.limits.maxDepth) {
                return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in JSON array", path_);
            }
            const auto* arr = val.asArray();
            if (arr == nullptr) {
                return Status::error(ErrorCode::TypeMismatch, "Expected JSON array for std::array", path_);
            }
            ++depth_;
            using Elem = typename U::value_type;
            for (auto& e : out) e = Elem{};
            const size_t n = arr->size() < out.size() ? arr->size() : out.size();
            for (size_t i = 0; i < n; ++i) {
                FieldPathScope scope(path_, i);
                Status st = readValue((*arr)[i], out[i]);
                if (!st) {
                    --depth_;
                    return st;
                }
            }
            --depth_;
            return Status::ok();
        } else if constexpr (kIsMapLike<U>) {
            if (depth_ + 1 > options_.limits.maxDepth) {
                return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in JSON map", path_);
            }
            using KeyT = typename U::key_type;
            using ValT = typename U::mapped_type;
            out.clear();
            ++depth_;
            if constexpr (std::is_same_v<KeyT, std::string>) {
                const auto* obj = val.asObject();
                if (obj == nullptr) {
                    --depth_;
                    return Status::error(ErrorCode::TypeMismatch, "Expected JSON object for string map", path_);
                }
                if (obj->size() > options_.limits.maxSequenceElements) {
                    --depth_;
                    return Status::error(ErrorCode::LimitExceeded, "JSON map exceeds maxSequenceElements", path_);
                }
                uint64_t mapBytes = 0;
                if (!AllocationBudget::multiplyChecked(obj->size(), sizeof(KeyT) + sizeof(ValT), mapBytes)) {
                    --depth_;
                    return Status::error(ErrorCode::LimitExceeded, "JSON map allocation overflow", path_);
                }
                Status st = budget_.tryReserve(mapBytes, path_);
                if (!st) {
                    --depth_;
                    return st;
                }
                for (const auto& [k, v] : *obj) {
                    st = budget_.tryReserve(k.size(), path_);
                    if (!st) {
                        --depth_;
                        return st;
                    }
                    FieldPathScope scope(path_, k);
                    ValT mv{};
                    st = readValue(v, mv);
                    if (!st) {
                        --depth_;
                        return st;
                    }
                    out.emplace(k, std::move(mv));
                }
                --depth_;
                return Status::ok();
            } else {
                const auto* arr = val.asArray();
                if (arr == nullptr) {
                    --depth_;
                    return Status::error(ErrorCode::TypeMismatch, "Expected JSON array of pairs for map", path_);
                }
                if (arr->size() > options_.limits.maxSequenceElements) {
                    --depth_;
                    return Status::error(ErrorCode::LimitExceeded, "JSON map exceeds maxSequenceElements", path_);
                }
                uint64_t mapBytes = 0;
                if (!AllocationBudget::multiplyChecked(arr->size(), sizeof(KeyT) + sizeof(ValT), mapBytes)) {
                    --depth_;
                    return Status::error(ErrorCode::LimitExceeded, "JSON map allocation overflow", path_);
                }
                Status st = budget_.tryReserve(mapBytes, path_);
                if (!st) {
                    --depth_;
                    return st;
                }
                for (size_t i = 0; i < arr->size(); ++i) {
                    const auto* pair = (*arr)[i].asArray();
                    if (pair == nullptr || pair->size() != 2) {
                        --depth_;
                        return Status::error(ErrorCode::InvalidFormat, "Map entry must be [key, value]", path_);
                    }
                    KeyT k{};
                    ValT mv{};
                    st = readValue((*pair)[0], k);
                    if (!st) {
                        --depth_;
                        return st;
                    }
                    st = readValue((*pair)[1], mv);
                    if (!st) {
                        --depth_;
                        return st;
                    }
                    out.emplace(std::move(k), std::move(mv));
                }
                --depth_;
                return Status::ok();
            }
        } else if constexpr (kIsStdOptional<U>) {
            if (depth_ + 1 > options_.limits.maxDepth) {
                return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in JSON optional", path_);
            }
            if (val.isNull()) {
                out.reset();
                return Status::ok();
            }
            // Nested optional wrapper {"__some": X} (see kJsonOptionalWrapperKey in JsonWriter.h).
            const JsonValue* innerVal = &val;
            if constexpr (detail::kJsonNullable<typename U::value_type>) {
                if (detail::isJsonOptionalWrapper(val)) {
                    innerVal = &val.asObject()->begin()->second;
                }
            }
            ++depth_;
            typename U::value_type inner{};
            Status st = readValue(*innerVal, inner);
            --depth_;
            if (!st) return st;
            out.emplace(std::move(inner));
            return Status::ok();
        } else if constexpr (kIsStdVariant<U>) {
            return readVariant(val, out);
        } else if constexpr (kIsSmartPtr<U>) {
            return readSmartPtr(val, out);
        } else if constexpr (HasTypeSchema<U>) {
            return readStruct(val, out);
        } else {
            static_assert(HasTypeSchema<U>, "Unsupported type in JsonReader::readValue");
            return Status::error(ErrorCode::InternalError, "Unsupported type");
        }
    }

    template <HasTypeSchema T>
    [[nodiscard]] Status readStruct(const JsonValue& val, T& out) {
        const auto* obj = val.asObject();
        if (obj == nullptr) {
            return Status::error(ErrorCode::TypeMismatch, "Expected JSON object for struct", path_);
        }
        if (depth_ + 1 > options_.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Max nesting depth exceeded in JSON", path_);
        }

        if (options_.limits.verifyRootTypeId) {
            if (auto typeIt = obj->find("__type"); typeIt != obj->end()) {
                const auto* typeStr = typeIt->second.asString();
                if (typeStr == nullptr || typeIdFromName(*typeStr) != typeIdOf<T>()) {
                    return Status::error(
                        ErrorCode::TypeMismatch,
                        "JSON __type does not match target type " + std::string(TypeSchema<T>::kTypeName),
                        path_);
                }
            }
        }

        // Check for __version migration trigger.
        SchemaVersion fileVersion = TypeSchema<T>::kVersion;
        if (auto it = obj->find("__version"); it != obj->end()) {
            auto verRes = it->second.toUInt64();
            if (!verRes || !checkedNarrowUnsigned<SchemaVersion>(verRes.value(), fileVersion)) {
                return Status::error(ErrorCode::InvalidFormat, "Invalid __version in JSON", path_);
            }
        }

        if (options_.migrations != nullptr && fileVersion != TypeSchema<T>::kVersion) {
            Status migSt = options_.migrations->executeJsonMigration(
                typeIdOf<T>(), fileVersion, TypeSchema<T>::kVersion, *this, &val, &out);
            if (migSt.code != ErrorCode::MigrationNotFound) {
                return migSt;
            }
            // Fall back to automatic field-name / alias evolution if no explicit migration exists.
        }

        return readStructDirect(val, out);
    }

    template <HasTypeSchema T>
    [[nodiscard]] Status readStructDirect(const JsonValue& val, T& out) {
        const auto* obj = val.asObject();
        if (obj == nullptr) {
            return Status::error(ErrorCode::TypeMismatch, "Expected JSON object for struct", path_);
        }
        // maxStructFields applies to struct objects only (not to string-keyed maps).
        // The reserved metadata keys written by JsonWriter do not count as fields.
        size_t memberCount = obj->size();
        if (obj->find("__type") != obj->end()) --memberCount;
        if (obj->find("__version") != obj->end()) --memberCount;
        if (memberCount > options_.limits.maxStructFields) {
            return Status::error(ErrorCode::LimitExceeded, "JSON struct object exceeds maxStructFields", path_);
        }
        ++depth_;
        Status visitErr = Status::ok();
        StructJsonReadVisitor<T> visitor(*this, *obj, out, visitErr);
        describeType<T>(visitor);
        --depth_;
        return visitErr;
    }

    template <HasTypeSchema T>
    [[nodiscard]] static Status readFromString(
        std::string_view text,
        T& out,
        const JsonReadOptions& opts = {}) {
        auto parsed = parseJson(text, opts);
        if (!parsed) return parsed.status();
        JsonReader reader(opts);
        return reader.readStruct(parsed.value(), out);
    }

    template <HasTypeSchema T>
    [[nodiscard]] static Result<T> readFromString(
        std::string_view text,
        const JsonReadOptions& opts = {}) {
        T obj{};
        Status st = readFromString(text, obj, opts);
        if (!st) return st;
        return obj;
    }

private:
    template <typename T>
    struct StructJsonReadVisitor : SchemaVisitorBase<StructJsonReadVisitor<T>> {
        JsonReader& reader;
        const JsonObject& jsonObj;
        T& out;
        Status& err;

        StructJsonReadVisitor(JsonReader& r, const JsonObject& j, T& o, Status& e)
            : reader(r), jsonObj(j), out(o), err(e) {}

        template <typename Owner, typename MemberT>
        void onField(FieldMeta& meta, MemberT Owner::* ptr, const MemberT* defaultVal) {
            if (!err.isOk()) return;
            if (hasFlag(meta.flags, FieldFlags::Transient)) {
                if constexpr (std::is_copy_assignable_v<MemberT>) {
                    if (defaultVal != nullptr) out.*ptr = *defaultVal;
                }
                return;
            }

            const JsonValue* found = nullptr;
            if (auto it = jsonObj.find(meta.name); it != jsonObj.end()) {
                found = &it->second;
            } else {
                for (const auto& alias : meta.aliases) {
                    if (auto ait = jsonObj.find(alias); ait != jsonObj.end()) {
                        found = &ait->second;
                        break;
                    }
                }
            }

            if (found != nullptr) {
                FieldPathScope scope(reader.path_, meta.name);
                Status st = reader.readValue(*found, out.*ptr);
                if (!st) err = std::move(st);
            } else if constexpr (std::is_copy_assignable_v<MemberT>) {
                if (defaultVal != nullptr) {
                    out.*ptr = *defaultVal;
                }
            }
        }
    };

    template <size_t Index, typename... Ts>
    Status readVariantAlt(
        std::string_view altName,
        const JsonValue& valNode,
        std::variant<Ts...>& out,
        bool& matched) {
        if constexpr (Index < sizeof...(Ts)) {
            using AltT = std::variant_alternative_t<Index, std::variant<Ts...>>;
            if constexpr (!std::is_same_v<AltT, std::monostate>) {
                if (canonicalTypeNameOf<AltT>() == altName) {
                    matched = true;
                    AltT tmp{};
                    Status st = readValue(valNode, tmp);
                    if (!st) return st;
                    out.template emplace<Index>(std::move(tmp));
                    return Status::ok();
                }
            }
            return readVariantAlt<Index + 1>(altName, valNode, out, matched);
        } else {
            return Status::ok();
        }
    }

    template <typename... Ts>
    Status readVariant(const JsonValue& val, std::variant<Ts...>& out) {
        const auto* obj = val.asObject();
        if (obj == nullptr) {
            return Status::error(ErrorCode::TypeMismatch, "Expected JSON object for variant", path_);
        }
        auto typeIt = obj->find("__variantType");
        if (typeIt == obj->end()) {
            return Status::error(ErrorCode::InvalidFormat, "Missing __variantType in JSON variant", path_);
        }
        if (typeIt->second.isNull()) {
            constexpr bool kHasMonostate = (std::is_same_v<Ts, std::monostate> || ...);
            if constexpr (kHasMonostate) {
                out = std::monostate{};
                return Status::ok();
            } else {
                return Status::error(ErrorCode::InvalidFormat, "Null variant for non-monostate variant", path_);
            }
        }
        const auto* altName = typeIt->second.asString();
        auto valIt = obj->find("value");
        if (altName == nullptr || valIt == obj->end()) {
            return Status::error(ErrorCode::InvalidFormat, "Malformed JSON variant", path_);
        }
        bool matched = false;
        Status st = readVariantAlt<0>(*altName, valIt->second, out, matched);
        if (!st) return st;
        if (!matched) {
            return Status::error(ErrorCode::UnknownType, "Unknown JSON variant type: " + *altName, path_);
        }
        return Status::ok();
    }

    template <typename PtrT>
    Status readSmartPtr(const JsonValue& val, PtrT& out) {
        using Elem = typename PtrT::element_type;
        if (val.isNull()) {
            out.reset();
            return Status::ok();
        }
        if constexpr (std::is_polymorphic_v<Elem>) {
            const auto* obj = val.asObject();
            if (obj == nullptr) {
                return Status::error(ErrorCode::TypeMismatch, "Expected JSON object for polymorphic pointer", path_);
            }
            auto it = obj->find("__type");
            if (it == obj->end() || !it->second.isString()) {
                return Status::error(ErrorCode::InvalidFormat, "Missing __type in polymorphic JSON object", path_);
            }
            const TypeRegistry& reg =
                options_.typeRegistry != nullptr ? *options_.typeRegistry : TypeRegistry::global();
            const TypeId derivedId = typeIdFromName(*it->second.asString());
            const PolymorphicBinding* binding = reg.findBinding(typeIdOf<Elem>(), derivedId);
            if (binding == nullptr || !binding->jsonRead) {
                return Status::error(ErrorCode::UnknownType, "Polymorphic derived type missing JSON reader binding", path_);
            }
            const JsonValue* prevPoly = currentPolyValue_;
            currentPolyValue_ = &val;
            if constexpr (kIsStdUniquePtr<PtrT>) {
                auto ptr = reg.createUniqueDerived<Elem>(derivedId, typeIdOf<Elem>());
                if (!ptr) {
                    currentPolyValue_ = prevPoly;
                    return Status::error(ErrorCode::UnknownType, "Failed to instantiate polymorphic type", path_);
                }
                Status st = binding->jsonRead(*this, ptr.get());
                currentPolyValue_ = prevPoly;
                if (!st) return st;
                out = std::move(ptr);
                return Status::ok();
            } else {
                auto ptr = reg.createSharedDerived<Elem>(derivedId, typeIdOf<Elem>());
                if (!ptr) {
                    currentPolyValue_ = prevPoly;
                    return Status::error(ErrorCode::UnknownType, "Failed to instantiate polymorphic type", path_);
                }
                Status st = binding->jsonRead(*this, ptr.get());
                currentPolyValue_ = prevPoly;
                if (!st) return st;
                out = std::move(ptr);
                return Status::ok();
            }
        } else {
            if constexpr (kIsStdUniquePtr<PtrT>) {
                auto ptr = std::make_unique<Elem>();
                Status st = readValue(val, *ptr);
                if (!st) return st;
                out = std::move(ptr);
                return Status::ok();
            } else {
                auto ptr = std::make_shared<Elem>();
                Status st = readValue(val, *ptr);
                if (!st) return st;
                out = std::move(ptr);
                return Status::ok();
            }
        }
    }

public:
    [[nodiscard]] const JsonValue* currentPolymorphicJsonValue() const noexcept {
        return currentPolyValue_;
    }

private:
    JsonReadOptions options_;
    AllocationBudget budget_;
    FieldPath path_;
    uint32_t depth_ = 0;
    const JsonValue* currentPolyValue_ = nullptr;
};

namespace detail {
template <HasTypeSchema T>
inline Status readStructForJsonMigration(
    JsonReader& reader,
    const void* jsonValuePtr,
    T& out) {
    const auto* val = static_cast<const JsonValue*>(jsonValuePtr);
    return reader.readStructDirect(*val, out);
}
} // namespace detail

template <typename Base, HasTypeSchema Derived>
inline const TypeInfo& registerPolymorphicJson(
    TypeRegistry& registry = TypeRegistry::global(),
    std::string_view baseTypeName = {}) {
    const TypeInfo& info = registry.registerDerived<Base, Derived>(baseTypeName);
    const TypeId baseId = HasTypeSchema<Base> ? typeIdOf<Base>() : typeIdFromName(baseTypeName);
    registry.setPolymorphicJsonCodec(
        baseId,
        info.typeId,
        [](JsonWriter& writer, const void* basePtr) -> Status {
            const auto* b = static_cast<const Base*>(basePtr);
            const auto* d = dynamic_cast<const Derived*>(b);
            if (d == nullptr) {
                return Status::error(ErrorCode::TypeMismatch, "Polymorphic JSON downcast failed on write");
            }
            auto res = writer.writeStruct(*d);
            return res ? Status::ok() : res.status();
        },
        [](JsonReader& reader, void* basePtr) -> Status {
            auto* b = static_cast<Base*>(basePtr);
            auto* d = dynamic_cast<Derived*>(b);
            if (d == nullptr || reader.currentPolymorphicJsonValue() == nullptr) {
                return Status::error(ErrorCode::TypeMismatch, "Polymorphic JSON downcast failed on read");
            }
            return reader.readStruct(*reader.currentPolymorphicJsonValue(), *d);
        });
    return info;
}

} // namespace cykive
