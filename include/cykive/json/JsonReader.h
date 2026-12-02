#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <deque>
#include <limits>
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

namespace detail {
// Default value of a field, stored once in the pull reader's field table. An over-aligned
// member (alignas(16) vectors and quaternions, e.g. CySkalyr's Vec4 / Quat) pads the holder
// after its vtable pointer: MSVC's C4324 about that padding is expected and silenced here, so
// that consumers built with /W4 /WX can read such fields.
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push)
#pragma warning(disable : 4324)
#endif
template <typename MemberT>
struct JsonDefaultHolder : JsonMemberHolderBase {
    explicit JsonDefaultHolder(const MemberT& v) : value(v) {}
    MemberT value;
};
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif

// Per struct type field table of the pull reader, built once (non-template parts live in
// JsonReader.cpp so each struct type only instantiates its holders and thunks).
struct JsonReadFieldTable {
    using ReadFn = bool (*)(JsonReader&, const JsonMemberHolderBase*, void* obj);
    using DefaultFn = void (*)(const JsonMemberHolderBase* member, const JsonMemberHolderBase* defaultValue, void* obj);
    struct Field {
        std::string name;
        std::vector<std::string> aliases;
        bool transient = false;
        ReadFn read = nullptr;
        DefaultFn assignDefault = nullptr; // set when the field has a (copyable) default
        const JsonMemberHolderBase* holder = nullptr;
        const JsonMemberHolderBase* defaultValue = nullptr;
    };

    std::vector<Field> fields;                                 // declaration order
    std::vector<JsonMemberHolderBase*> holders;                 // owned
    std::vector<std::pair<std::string_view, uint32_t>> sorted; // name -> field index
    // Members can be dispatched in document order (one pass, no member index) when every JSON
    // key maps to at most one field: no aliases, unique names, no field named __type /
    // __version, no member bound twice. Otherwise the declaration-order lookup is used.
    bool dispatchable = true;

    explicit JsonReadFieldTable(void (*describe)(JsonReadFieldTable&));
    ~JsonReadFieldTable();
    JsonReadFieldTable(const JsonReadFieldTable&) = delete;
    JsonReadFieldTable& operator=(const JsonReadFieldTable&) = delete;

    void addField(
        std::string name,
        std::vector<std::string> aliases,
        bool transient,
        ReadFn read,
        DefaultFn assignDefault,
        JsonMemberHolderBase* holder,
        JsonMemberHolderBase* defaultValue,
        bool memberBoundTwice);
    void finalize();

    // Field index for `key`, or -1. `hint` makes the usual case (keys in sorted order, as written
    // by JsonWriter) O(1).
    [[nodiscard]] int64_t find(std::string_view key, size_t& hint) const noexcept;
};
} // namespace detail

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

    // Typed read straight from the text: an allocation-free validation pass applies exactly the
    // parseJson rules (syntax, JSONC options, UTF-8, depth, element / string / allocation limits),
    // then a pull pass decodes values directly into `out` without building a JsonValue tree.
    // Documents the pull pass does not handle (duplicate object keys, objects at the element
    // limit) and every rejected document go through the reference path below, so accept/reject
    // decisions, error codes, messages and paths are those of parseJson + readStruct. As before,
    // `out` is untouched when the text is not valid JSON; after a typed error it is partially
    // assigned (unspecified, as before).
    template <HasTypeSchema T>
    [[nodiscard]] static Status readFromString(
        std::string_view text,
        T& out,
        const JsonReadOptions& opts = {}) {
        CYKIVE_TRACE_SCOPE("CyKive.JSON.Read");
        CYKIVE_TRACE_VALUE(jsonReadBytes, text.size());
        {
            JsonReader reader(opts);
            if (reader.sPrepare(text) == StreamPrepare::Ready && reader.sReadRoot(out)) {
                return Status::ok();
            }
        }
        auto parsed = parseJson(text, opts);
        if (!parsed) return parsed.status();
        JsonReader reader(opts);
        return reader.readStruct(parsed.value(), out);
    }

    // Diagnostics (regression tests, benchmarks): runs only the pull reader, without the tree
    // fallback. Delegated means readFromString hands the document to the tree path as a whole
    // (duplicate keys, object at the element limit) before touching `out`.
    enum class PullOutcome : uint8_t { Accepted, Rejected, Delegated };

    template <HasTypeSchema T>
    [[nodiscard]] static PullOutcome readFromStringPullOnly(
        std::string_view text,
        T& out,
        const JsonReadOptions& opts = {}) {
        JsonReader reader(opts);
        switch (reader.sPrepare(text)) {
            case StreamPrepare::Ready:
                return reader.sReadRoot(out) ? PullOutcome::Accepted : PullOutcome::Rejected;
            case StreamPrepare::Fallback:
                return PullOutcome::Delegated;
            case StreamPrepare::Invalid:
                break;
        }
        return PullOutcome::Rejected;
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
            const SPoly prevStreamPoly = sPoly_;
            currentPolyValue_ = &val;
            sPoly_.active = false;
            if constexpr (kIsStdUniquePtr<PtrT>) {
                auto ptr = reg.createUniqueDerived<Elem>(derivedId, typeIdOf<Elem>());
                if (!ptr) {
                    currentPolyValue_ = prevPoly;
                    sPoly_ = prevStreamPoly;
                    return Status::error(ErrorCode::UnknownType, "Failed to instantiate polymorphic type", path_);
                }
                Status st = binding->jsonRead(*this, ptr.get());
                currentPolyValue_ = prevPoly;
                sPoly_ = prevStreamPoly;
                if (!st) return st;
                out = std::move(ptr);
                return Status::ok();
            } else {
                auto ptr = reg.createSharedDerived<Elem>(derivedId, typeIdOf<Elem>());
                if (!ptr) {
                    currentPolyValue_ = prevPoly;
                    sPoly_ = prevStreamPoly;
                    return Status::error(ErrorCode::UnknownType, "Failed to instantiate polymorphic type", path_);
                }
                Status st = binding->jsonRead(*this, ptr.get());
                currentPolyValue_ = prevPoly;
                sPoly_ = prevStreamPoly;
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
    // JSON object of the polymorphic value whose binding->jsonRead is running. While the pull
    // reader is active this tree is built lazily, only for bindings that ask for it (bindings
    // registered with registerPolymorphicJson use readPolymorphicStreaming instead).
    [[nodiscard]] const JsonValue* currentPolymorphicJsonValue() const noexcept {
        if (currentPolyValue_ == nullptr && sPoly_.active) {
            currentPolyValue_ = sMaterialize(sPoly_.begin, sPoly_.end);
            sPoly_.active = false;
        }
        return currentPolyValue_;
    }

    // Used by polymorphic bindings: true when the polymorphic value must be read from the pull
    // reader (readPolymorphicStreaming) rather than from currentPolymorphicJsonValue().
    [[nodiscard]] bool streamingPolymorphicPending() const noexcept {
        return sPoly_.active && currentPolyValue_ == nullptr;
    }

    template <HasTypeSchema T>
    [[nodiscard]] Status readPolymorphicStreaming(T& out) {
        if (!streamingPolymorphicPending()) {
            const JsonValue* val = currentPolymorphicJsonValue();
            if (val == nullptr) {
                return Status::error(ErrorCode::TypeMismatch, "Polymorphic JSON downcast failed on read");
            }
            return readStruct(*val, out);
        }
        sPoly_.active = false;
        sPos_ = sPoly_.begin;
        if (!sReadStruct(out)) {
            return Status::error(ErrorCode::InvalidFormat, "Streaming JSON read failed", path_);
        }
        return Status::ok();
    }

private:
    // ---- Pull (streaming) typed reader -------------------------------------------------------
    // Runs on text already accepted by the validation pass (sPrepare), so the cursor helpers do
    // not re-check syntax. Every function returns false on a typed error; readFromString then
    // re-runs the reference tree path to report the exact Status.
    enum class StreamPrepare : uint8_t { Ready, Invalid, Fallback };

    struct SPoly {
        bool active = false;
        size_t begin = 0;
        size_t end = 0;
    };

    struct SMember {
        size_t keyOffset = 0;
        size_t keyLength = 0;
        size_t valuePos = 0;
        bool keyInScratch = false;
    };

    struct SLevel {
        std::vector<SMember> members;
        std::string keys; // decoded keys that contained escapes
    };

    class SLevelScope {
    public:
        explicit SLevelScope(JsonReader& r) : reader_(r) {
            if (reader_.sLevelDepth_ == reader_.sLevels_.size()) {
                reader_.sLevels_.emplace_back();
            }
            level_ = &reader_.sLevels_[reader_.sLevelDepth_++];
            level_->members.clear();
            level_->keys.clear();
        }
        ~SLevelScope() { --reader_.sLevelDepth_; }
        SLevelScope(const SLevelScope&) = delete;
        SLevelScope& operator=(const SLevelScope&) = delete;
        [[nodiscard]] SLevel& level() noexcept { return *level_; }

    private:
        JsonReader& reader_;
        SLevel* level_ = nullptr;
    };

    // Builds the (non-template) field table of T once: names, aliases, defaults, read thunks.
    // Member holders are the writer's (detail::JsonMemberHolder), so both tables share them.
    template <typename T>
    struct ReadTableBuilder : SchemaVisitorBase<ReadTableBuilder<T>> {
        detail::JsonReadFieldTable* table = nullptr;

        template <typename Owner, typename MemberT>
        void onField(FieldMeta& meta, MemberT Owner::* ptr, const MemberT* defaultVal) {
            using Holder = detail::JsonMemberHolder<Owner, MemberT>;
            detail::JsonReadFieldTable::DefaultFn assignDefault = nullptr;
            detail::JsonMemberHolderBase* defaultHolder = nullptr;
            if constexpr (std::is_copy_assignable_v<MemberT> && std::is_copy_constructible_v<MemberT>) {
                if (defaultVal != nullptr) {
                    defaultHolder = new detail::JsonDefaultHolder<MemberT>(*defaultVal);
                    assignDefault = &JsonReader::assignDefaultThunk<T, Owner, MemberT>;
                }
            }
            bool memberBoundTwice = false;
            for (const detail::JsonMemberHolderBase* existing : table->holders) {
                const auto* same = dynamic_cast<const Holder*>(existing);
                if (same != nullptr && same->ptr == ptr) {
                    memberBoundTwice = true;
                }
            }
            table->addField(
                std::move(meta.name),
                std::move(meta.aliases),
                hasFlag(meta.flags, FieldFlags::Transient),
                &JsonReader::readFieldThunk<T, Owner, MemberT>,
                assignDefault,
                new Holder(ptr),
                defaultHolder,
                memberBoundTwice);
        }
    };

    template <typename T>
    static void describeReadTable(detail::JsonReadFieldTable& table) {
        ReadTableBuilder<T> builder;
        builder.table = &table;
        describeType<T>(builder);
        table.finalize();
    }

    template <typename T>
    [[nodiscard]] static const detail::JsonReadFieldTable& readTable() {
        static const detail::JsonReadFieldTable table(&JsonReader::describeReadTable<T>);
        return table;
    }

    template <typename T, typename Owner, typename MemberT>
    static bool readFieldThunk(JsonReader& r, const detail::JsonMemberHolderBase* holder, void* obj) {
        const auto* h = static_cast<const detail::JsonMemberHolder<Owner, MemberT>*>(holder);
        return r.sRead(static_cast<T*>(obj)->*(h->ptr));
    }

    template <typename T, typename Owner, typename MemberT>
    static void assignDefaultThunk(
        const detail::JsonMemberHolderBase* holder,
        const detail::JsonMemberHolderBase* defaultHolder,
        void* obj) {
        const auto* h = static_cast<const detail::JsonMemberHolder<Owner, MemberT>*>(holder);
        const auto* d = static_cast<const detail::JsonDefaultHolder<MemberT>*>(defaultHolder);
        static_cast<T*>(obj)->*(h->ptr) = d->value;
    }

    // Non-template cursor helpers (JsonReader.cpp).
    [[nodiscard]] StreamPrepare sPrepare(std::string_view text);
    void sSkipComment() noexcept;
    void sSkipValue() noexcept;
    // At '"': consumes the string and returns its decoded content (a view into the text, or into
    // `scratch` when it contains escapes; *escaped tells which).
    [[nodiscard]] std::string_view sString(std::string& scratch, bool* escaped = nullptr);
    void sNumber(JsonValue& out);
    [[nodiscard]] size_t sArrayCount() noexcept;
    void sCollectMembers(SLevel& level);
    // At '{' of a floating-point value: the lossless non-finite encoding
    // {"__float": "NaN" | "Infinity" | "-Infinity"}; None when absent or invalid.
    enum class FloatTag : uint8_t { None, NaN, Infinity, NegativeInfinity };
    [[nodiscard]] FloatTag sFloatTag();
    [[nodiscard]] const JsonValue* sMaterialize(size_t begin, size_t end) const noexcept;

    void sSkipWs() noexcept {
        while (sPos_ < sSize_) {
            const char c = sData_[sPos_];
            if (c == ' ' || c == '\n' || c == '\r' || c == '\t') {
                ++sPos_;
            } else if (c == '/' && options_.allowComments) {
                sSkipComment();
            } else {
                break;
            }
        }
    }

    [[nodiscard]] char sPeek() const noexcept { return sData_[sPos_]; }

    // At '{' or '[': consumes it; false when the container is empty (closer consumed).
    [[nodiscard]] bool sEnterContainer() noexcept {
        ++sPos_;
        sSkipWs();
        const char c = sData_[sPos_];
        if (c == '}' || c == ']') {
            ++sPos_;
            return false;
        }
        return true;
    }

    // After an item: true when another item follows (cursor on it), false once the closer
    // (possibly after a JSONC trailing comma) is consumed.
    [[nodiscard]] bool sNextItem() noexcept {
        sSkipWs();
        if (sData_[sPos_] == ',') {
            ++sPos_;
            sSkipWs();
            const char c = sData_[sPos_];
            if (c == '}' || c == ']') {
                ++sPos_;
                return false;
            }
            return true;
        }
        ++sPos_;
        return false;
    }

    // At a member key: returns the decoded key and leaves the cursor on the member value.
    [[nodiscard]] std::string_view sMemberKey() {
        const std::string_view key = sString(sKeyScratch_);
        sSkipWs();
        ++sPos_; // ':'
        sSkipWs();
        return key;
    }

    // null / true / false / number at the cursor -> JsonValue (no allocation); false otherwise.
    [[nodiscard]] bool sScalarToken(JsonValue& v) {
        const char c = sData_[sPos_];
        if (c == 't') {
            v = JsonValue(true);
            sPos_ += 4;
        } else if (c == 'f') {
            v = JsonValue(false);
            sPos_ += 5;
        } else if (c == 'n') {
            v = JsonValue(nullptr);
            sPos_ += 4;
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            sNumber(v);
        } else {
            return false;
        }
        return true;
    }

    // AllocationBudget::tryReserve without building an error Status (the reference path reports it).
    [[nodiscard]] bool sReserve(uint64_t bytes) {
        if (bytes > budget_.maxBytes() || budget_.allocatedBytes() > budget_.maxBytes() - bytes) {
            return false;
        }
        return budget_.tryReserve(bytes).isOk();
    }

    template <HasTypeSchema T>
    [[nodiscard]] bool sReadRoot(T& out) {
        sPos_ = 0;
        sSkipWs();
        return sReadStruct(out);
    }

    template <typename U>
    [[nodiscard]] bool sReadScalar(U& out) {
        const char c = sPeek();
        if (c == '"') {
            if constexpr (std::is_enum_v<U>) {
                if constexpr (HasEnumSchema<U>) {
                    static const auto kEntries = EnumSchema<U>::entries();
                    const std::string_view name = sString(sValScratch_);
                    for (const auto& e : kEntries) {
                        if (e.name == name) {
                            out = static_cast<U>(e.value);
                            return true;
                        }
                    }
                }
            }
            return false;
        }
        if (c == '{') {
            if constexpr (std::is_floating_point_v<U>) {
                switch (sFloatTag()) {
                    case FloatTag::NaN: out = std::numeric_limits<U>::quiet_NaN(); return true;
                    case FloatTag::Infinity: out = std::numeric_limits<U>::infinity(); return true;
                    case FloatTag::NegativeInfinity: out = -std::numeric_limits<U>::infinity(); return true;
                    case FloatTag::None: break;
                }
            }
            return false;
        }
        JsonValue v;
        if (!sScalarToken(v)) {
            return false;
        }
        return readValue(v, out).isOk();
    }

    template <typename T>
    [[nodiscard]] bool sRead(T& out) {
        using U = std::remove_cvref_t<T>;
        sSkipWs();

        if constexpr (std::is_same_v<U, bool> || std::is_same_v<U, int8_t> || std::is_same_v<U, int16_t> ||
                      std::is_same_v<U, int32_t> || std::is_same_v<U, int64_t> ||
                      std::is_same_v<U, uint8_t> || std::is_same_v<U, uint16_t> ||
                      std::is_same_v<U, uint32_t> || std::is_same_v<U, uint64_t> ||
                      std::is_same_v<U, float> || std::is_same_v<U, double> || std::is_enum_v<U>) {
            return sReadScalar(out);
        } else if constexpr (std::is_same_v<U, std::string>) {
            if (sPeek() != '"') return false;
            const std::string_view sv = sString(sValScratch_);
            if (sv.size() > options_.limits.maxStringBytes || !sReserve(sv.size())) return false;
            out.assign(sv.data(), sv.size());
            return true;
        } else if constexpr (kIsByteVector<U>) {
            const char c = sPeek();
            if (c == '"') {
                const std::string_view sv = sString(sValScratch_);
                if (detail::decodeBase64Into(sv, sBytes_) != detail::Base64DecodeResult::Ok) return false;
                if (sBytes_.size() > options_.limits.maxSequenceElements || !sReserve(sBytes_.size())) {
                    return false;
                }
                out.resize(sBytes_.size());
                if (!sBytes_.empty()) {
                    std::memcpy(out.data(), sBytes_.data(), sBytes_.size());
                }
                return true;
            }
            if (c == '[') {
                const size_t n = sArrayCount();
                if (n > options_.limits.maxSequenceElements || !sReserve(n)) return false;
                out.resize(n);
                size_t i = 0;
                if (sEnterContainer()) {
                    do {
                        JsonValue v;
                        if (i >= n || !sScalarToken(v)) return false;
                        auto b = v.toUInt64();
                        uint8_t byteVal = 0;
                        if (!b || !checkedNarrowUnsigned<uint8_t>(b.value(), byteVal)) return false;
                        out[i++] = static_cast<typename U::value_type>(byteVal);
                    } while (sNextItem());
                }
                return true;
            }
            return false;
        } else if constexpr (kIsStdVector<U>) {
            if (depth_ + 1 > options_.limits.maxDepth || sPeek() != '[') return false;
            const size_t n = sArrayCount();
            if (n > options_.limits.maxSequenceElements) return false;
            using Elem = typename U::value_type;
            uint64_t bytes = 0;
            if (!AllocationBudget::multiplyChecked(n, sizeof(Elem), bytes) || !sReserve(bytes)) return false;
            ++depth_;
            out.clear();
            out.resize(n);
            bool ok = true;
            if (sEnterContainer()) {
                size_t i = 0;
                do {
                    if (i >= n || !sRead(out[i])) {
                        ok = false;
                        break;
                    }
                    ++i;
                } while (sNextItem());
            }
            --depth_;
            return ok;
        } else if constexpr (kIsStdArray<U>) {
            if (depth_ + 1 > options_.limits.maxDepth || sPeek() != '[') return false;
            ++depth_;
            using Elem = typename U::value_type;
            for (auto& e : out) e = Elem{};
            bool ok = true;
            if (sEnterContainer()) {
                size_t i = 0;
                do {
                    if (i < out.size()) {
                        if (!sRead(out[i])) {
                            ok = false;
                            break;
                        }
                    } else {
                        sSkipValue();
                    }
                    ++i;
                } while (sNextItem());
            }
            --depth_;
            return ok;
        } else if constexpr (kIsMapLike<U>) {
            if (depth_ + 1 > options_.limits.maxDepth) return false;
            using KeyT = typename U::key_type;
            using ValT = typename U::mapped_type;
            out.clear();
            ++depth_;
            bool ok = true;
            if constexpr (std::is_same_v<KeyT, std::string>) {
                if (sPeek() != '{') {
                    ok = false;
                } else if (sEnterContainer()) {
                    do {
                        const std::string_view key = sMemberKey();
                        if (!sReserve(sizeof(KeyT) + sizeof(ValT)) || !sReserve(key.size())) {
                            ok = false;
                            break;
                        }
                        std::string k(key);
                        ValT mv{};
                        if (!sRead(mv)) {
                            ok = false;
                            break;
                        }
                        out.emplace(std::move(k), std::move(mv));
                    } while (sNextItem());
                }
            } else {
                if (sPeek() != '[') {
                    ok = false;
                } else if (sEnterContainer()) {
                    do {
                        if (!sReserve(sizeof(KeyT) + sizeof(ValT)) || sPeek() != '[' || !sEnterContainer()) {
                            ok = false; // not a [key, value] pair
                            break;
                        }
                        KeyT k{};
                        ValT mv{};
                        if (!sRead(k) || !sNextItem() || !sRead(mv) || sNextItem()) {
                            ok = false;
                            break;
                        }
                        out.emplace(std::move(k), std::move(mv));
                    } while (sNextItem());
                }
            }
            --depth_;
            return ok;
        } else if constexpr (kIsStdOptional<U>) {
            if (depth_ + 1 > options_.limits.maxDepth) return false;
            if (sPeek() == 'n') {
                sPos_ += 4;
                out.reset();
                return true;
            }
            size_t afterWrapper = 0;
            if constexpr (detail::kJsonNullable<typename U::value_type>) {
                // Nested optional wrapper {"__some": X} (see kJsonOptionalWrapperKey).
                if (sPeek() == '{') {
                    const size_t objStart = sPos_;
                    bool wrapper = false;
                    size_t innerPos = 0;
                    if (sEnterContainer() && sMemberKey() == kJsonOptionalWrapperKey) {
                        innerPos = sPos_;
                        sSkipValue();
                        wrapper = !sNextItem();
                    }
                    if (wrapper) {
                        afterWrapper = sPos_;
                        sPos_ = innerPos;
                    } else {
                        sPos_ = objStart;
                    }
                }
            }
            ++depth_;
            typename U::value_type inner{};
            const bool ok = sRead(inner);
            --depth_;
            if (!ok) return false;
            if (afterWrapper != 0) sPos_ = afterWrapper;
            out.emplace(std::move(inner));
            return true;
        } else if constexpr (kIsStdVariant<U>) {
            return sReadVariant(out);
        } else if constexpr (kIsSmartPtr<U>) {
            return sReadSmartPtr(out);
        } else if constexpr (HasTypeSchema<U>) {
            return sReadStruct(out);
        } else {
            static_assert(HasTypeSchema<U>, "Unsupported type in JsonReader::readValue");
            return false;
        }
    }

    template <size_t Index, typename... Ts>
    [[nodiscard]] bool sReadVariantAlt(std::string_view altName, std::variant<Ts...>& out, bool& matched) {
        if constexpr (Index < sizeof...(Ts)) {
            using AltT = std::variant_alternative_t<Index, std::variant<Ts...>>;
            if constexpr (!std::is_same_v<AltT, std::monostate>) {
                static const std::string kName = canonicalTypeNameOf<AltT>();
                if (kName == altName) {
                    matched = true;
                    AltT tmp{};
                    if (!sRead(tmp)) return false;
                    out.template emplace<Index>(std::move(tmp));
                    return true;
                }
            }
            return sReadVariantAlt<Index + 1>(altName, out, matched);
        } else {
            return true;
        }
    }

    template <typename... Ts>
    [[nodiscard]] bool sReadVariant(std::variant<Ts...>& out) {
        if (sPeek() != '{') return false;
        size_t typePos = 0;
        size_t valuePos = 0;
        if (sEnterContainer()) {
            do {
                const std::string_view key = sMemberKey();
                if (key == "__variantType") {
                    typePos = sPos_;
                } else if (key == "value") {
                    valuePos = sPos_;
                }
                sSkipValue();
            } while (sNextItem());
        }
        const size_t end = sPos_;
        if (typePos == 0) return false;
        sPos_ = typePos;
        if (sPeek() == 'n') {
            constexpr bool kHasMonostate = (std::is_same_v<Ts, std::monostate> || ...);
            if constexpr (kHasMonostate) {
                out = std::monostate{};
                sPos_ = end;
                return true;
            } else {
                return false;
            }
        }
        if (sPeek() != '"' || valuePos == 0) return false;
        const std::string_view altName = sString(sValScratch_);
        bool matched = false;
        sPos_ = valuePos;
        if (!sReadVariantAlt<0>(altName, out, matched) || !matched) return false;
        sPos_ = end;
        return true;
    }

    template <typename PtrT>
    [[nodiscard]] bool sReadSmartPtr(PtrT& out) {
        using Elem = typename PtrT::element_type;
        if (sPeek() == 'n') {
            sPos_ += 4;
            out.reset();
            return true;
        }
        if constexpr (std::is_polymorphic_v<Elem>) {
            if (sPeek() != '{') return false;
            const size_t begin = sPos_;
            size_t typePos = 0;
            if (sEnterContainer()) {
                do {
                    if (sMemberKey() == "__type") {
                        typePos = sPos_;
                    }
                    sSkipValue();
                } while (sNextItem());
            }
            const size_t end = sPos_;
            if (typePos == 0) return false;
            sPos_ = typePos;
            if (sPeek() != '"') return false;
            const TypeId derivedId = typeIdFromName(sString(sValScratch_));
            const TypeRegistry& reg =
                options_.typeRegistry != nullptr ? *options_.typeRegistry : TypeRegistry::global();
            const PolymorphicBinding* binding = reg.findBinding(typeIdOf<Elem>(), derivedId);
            if (binding == nullptr || !binding->jsonRead) return false;
            PtrT ptr;
            if constexpr (kIsStdUniquePtr<PtrT>) {
                ptr = reg.createUniqueDerived<Elem>(derivedId, typeIdOf<Elem>());
            } else {
                ptr = reg.createSharedDerived<Elem>(derivedId, typeIdOf<Elem>());
            }
            if (!ptr) return false;
            const SPoly prevStreamPoly = sPoly_;
            const JsonValue* prevPoly = currentPolyValue_;
            sPoly_ = SPoly{true, begin, end};
            currentPolyValue_ = nullptr;
            Status st = binding->jsonRead(*this, ptr.get());
            sPoly_ = prevStreamPoly;
            currentPolyValue_ = prevPoly;
            sPos_ = end;
            if (!st) return false;
            out = std::move(ptr);
            return true;
        } else {
            PtrT ptr;
            if constexpr (kIsStdUniquePtr<PtrT>) {
                ptr = std::make_unique<Elem>();
            } else {
                ptr = std::make_shared<Elem>();
            }
            if (!sRead(*ptr)) return false;
            out = std::move(ptr);
            return true;
        }
    }

    // __version member value -> fileVersion (same rules as readStruct).
    [[nodiscard]] bool sReadVersion(SchemaVersion& fileVersion) {
        JsonValue v;
        if (!sScalarToken(v)) return false;
        auto verRes = v.toUInt64();
        return verRes && checkedNarrowUnsigned<SchemaVersion>(verRes.value(), fileVersion);
    }

    template <HasTypeSchema T>
    [[nodiscard]] bool sReadStruct(T& out) {
        if (sPeek() != '{' || depth_ + 1 > options_.limits.maxDepth) return false;
        const detail::JsonReadFieldTable& table = readTable<T>();
        if (options_.migrations != nullptr || !table.dispatchable) {
            return sReadStructByLookup(&out, table, typeIdOf<T>(), TypeSchema<T>::kVersion);
        }
        return sReadStructInOrder(&out, table, typeIdOf<T>(), TypeSchema<T>::kVersion);
    }

    // Struct bodies (JsonReader.cpp). In order: members are read in document order (__type /
    // __version only validate since no migrations are configured; no JSON key feeds more than
    // one field). By lookup: declaration-order lookup over an index of the object's members
    // (aliases, duplicate field names, migrations), the exact readStruct / readStructDirect
    // algorithm.
    [[nodiscard]] bool sReadStructInOrder(
        void* out,
        const detail::JsonReadFieldTable& table,
        TypeId typeId,
        SchemaVersion currentVersion);
    [[nodiscard]] bool sReadStructByLookup(
        void* out,
        const detail::JsonReadFieldTable& table,
        TypeId typeId,
        SchemaVersion currentVersion);

    JsonReadOptions options_;
    AllocationBudget budget_;
    FieldPath path_;
    uint32_t depth_ = 0;
    mutable const JsonValue* currentPolyValue_ = nullptr;

    // Pull reader state.
    const char* sData_ = nullptr;
    size_t sSize_ = 0;
    size_t sPos_ = 0;
    std::vector<std::pair<size_t, size_t>> sCounts_; // (offset of '[', element count), sorted
    std::string sKeyScratch_;
    std::string sValScratch_;
    std::vector<uint8_t> sBytes_;
    std::deque<SLevel> sLevels_;
    size_t sLevelDepth_ = 0;
    mutable SPoly sPoly_;
    mutable std::deque<JsonValue> sTrees_; // trees built for migrations / custom bindings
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
            if (writer.isStreaming()) {
                return writer.streamPolymorphicStruct(*d);
            }
            auto res = writer.writeStruct(*d);
            return res ? Status::ok() : res.status();
        },
        [](JsonReader& reader, void* basePtr) -> Status {
            auto* b = static_cast<Base*>(basePtr);
            auto* d = dynamic_cast<Derived*>(b);
            if (d != nullptr && reader.streamingPolymorphicPending()) {
                return reader.readPolymorphicStreaming(*d);
            }
            if (d == nullptr || reader.currentPolymorphicJsonValue() == nullptr) {
                return Status::error(ErrorCode::TypeMismatch, "Polymorphic JSON downcast failed on read");
            }
            return reader.readStruct(*reader.currentPolymorphicJsonValue(), *d);
        });
    return info;
}

} // namespace cykive
