#pragma once

#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include "cykive/core/Status.h"
#include "cykive/core/Types.h"
#include "cykive/json/JsonValue.h"
#include "cykive/reflect/Schema.h"
#include "cykive/reflect/StlAdapters.h"
#include "cykive/reflect/TypeRegistry.h"

namespace cykive {

// JSON encoding of nested optionals.
//
// A single-level std::optional<T> is written as `null` (disengaged) or as T's JSON (engaged); this
// format is unchanged. For std::optional<X> where X itself can be written as `null` (X is a
// std::optional or a smart pointer), "engaged outer holding an empty X" would also be `null` and
// be lost on read. Only in that case the engaged outer value is wrapped as
// `{"__some": <X json>}`, e.g. optional<optional<int>>{std::nullopt} -> {"__some": null}. The
// wrapper is also used when X's JSON is itself a single-key "__some" object, which keeps the
// encoding unambiguous; any other engaged value is written unwrapped exactly as before, so
// previously written JSON reads back identically.
inline constexpr std::string_view kJsonOptionalWrapperKey = "__some";

namespace detail {
template <typename T>
inline constexpr bool kJsonNullable =
    kIsStdOptional<std::remove_cvref_t<T>> || kIsSmartPtr<std::remove_cvref_t<T>>;

[[nodiscard]] inline bool isJsonOptionalWrapper(const JsonValue& v) noexcept {
    const auto* obj = v.asObject();
    return obj != nullptr && obj->size() == 1 && obj->begin()->first == kJsonOptionalWrapperKey;
}
} // namespace detail

struct JsonWriteOptions {
    bool pretty = true;
    int indentSpaces = 2;
    bool includeTypeMetadata = true;
    bool deterministic = true;
    bool allowNonFiniteFloats = true; // Lossless {"__float":"NaN"|"Infinity"|"-Infinity"}; false -> error
    const TypeRegistry* typeRegistry = nullptr;
};

class JsonWriter {
public:
    explicit JsonWriter(JsonWriteOptions options = {}) : options_(options) {}

    [[nodiscard]] const JsonWriteOptions& options() const noexcept { return options_; }

    // Format a JsonValue tree into deterministic UTF-8 JSON text (keys sorted lexicographically).
    [[nodiscard]] static std::string formatJson(
        const JsonValue& value,
        const JsonWriteOptions& options = {});

    template <typename T>
    [[nodiscard]] Result<JsonValue> writeValue(const T& value) {
        using U = std::remove_cvref_t<T>;

        if constexpr (std::is_same_v<U, bool>) {
            return JsonValue(value);
        } else if constexpr (std::is_same_v<U, int8_t> || std::is_same_v<U, int16_t> ||
                             std::is_same_v<U, int32_t> || std::is_same_v<U, int64_t>) {
            return JsonValue(static_cast<int64_t>(value));
        } else if constexpr (std::is_same_v<U, uint8_t> || std::is_same_v<U, uint16_t> ||
                             std::is_same_v<U, uint32_t> || std::is_same_v<U, uint64_t>) {
            return JsonValue(static_cast<uint64_t>(value));
        } else if constexpr (std::is_same_v<U, float> || std::is_same_v<U, double>) {
            const double d = static_cast<double>(value);
            if (!std::isfinite(d)) {
                if (!options_.allowNonFiniteFloats) {
                    return Status::error(
                        ErrorCode::InvalidArgument,
                        "Non-finite floating-point value cannot be represented in strict JSON",
                        path_);
                }
                JsonObject tagged;
                if (std::isnan(d)) {
                    tagged["__float"] = JsonValue("NaN");
                } else {
                    tagged["__float"] = JsonValue(d > 0.0 ? "Infinity" : "-Infinity");
                }
                return JsonValue(std::move(tagged));
            }
            return JsonValue(d);
        } else if constexpr (std::is_same_v<U, std::string>) {
            if (!isValidUtf8(value)) {
                return Status::error(
                    ErrorCode::InvalidArgument,
                    "std::string is not valid UTF-8 and cannot be written as JSON text",
                    path_);
            }
            return JsonValue(value);
        } else if constexpr (std::is_enum_v<U>) {
            if constexpr (HasEnumSchema<U>) {
                const int64_t raw = static_cast<int64_t>(value);
                for (const auto& e : EnumSchema<U>::entries()) {
                    if (e.value == raw) {
                        return JsonValue(e.name);
                    }
                }
            }
            using Under = std::underlying_type_t<U>;
            if constexpr (std::is_signed_v<Under>) {
                return JsonValue(static_cast<int64_t>(value));
            } else {
                return JsonValue(static_cast<uint64_t>(value));
            }
        } else if constexpr (kIsByteVector<U>) {
            return JsonValue(encodeBase64(
                reinterpret_cast<const uint8_t*>(value.data()), value.size()));
        } else if constexpr (kIsStdVector<U> || kIsStdArray<U> || kIsStdSpan<U>) {
            JsonArray arr;
            arr.reserve(value.size());
            for (size_t i = 0; i < value.size(); ++i) {
                FieldPathScope scope(path_, i);
                auto elemRes = writeValue(value[i]);
                if (!elemRes) return elemRes.status();
                arr.push_back(std::move(elemRes.value()));
            }
            return JsonValue(std::move(arr));
        } else if constexpr (kIsMapLike<U>) {
            using KeyT = typename U::key_type;
            const auto entries = sortedMapEntries(value);
            if constexpr (std::is_same_v<KeyT, std::string>) {
                JsonObject obj;
                for (const auto* kv : entries) {
                    FieldPathScope scope(path_, kv->first);
                    if (!isValidUtf8(kv->first)) {
                        return Status::error(
                            ErrorCode::InvalidArgument,
                            "Map key is not valid UTF-8 and cannot be written as JSON text",
                            path_);
                    }
                    auto valRes = writeValue(kv->second);
                    if (!valRes) return valRes.status();
                    obj.emplace(kv->first, std::move(valRes.value()));
                }
                return JsonValue(std::move(obj));
            } else {
                JsonArray pairs;
                pairs.reserve(entries.size());
                for (const auto* kv : entries) {
                    auto kRes = writeValue(kv->first);
                    if (!kRes) return kRes.status();
                    auto vRes = writeValue(kv->second);
                    if (!vRes) return vRes.status();
                    JsonArray pair;
                    pair.push_back(std::move(kRes.value()));
                    pair.push_back(std::move(vRes.value()));
                    pairs.push_back(JsonValue(std::move(pair)));
                }
                return JsonValue(std::move(pairs));
            }
        } else if constexpr (kIsStdOptional<U>) {
            if (!value.has_value()) {
                return JsonValue(nullptr);
            }
            auto innerRes = writeValue(*value);
            if (!innerRes) return innerRes.status();
            if constexpr (detail::kJsonNullable<typename U::value_type>) {
                // Nested optional (or optional smart pointer): see kJsonOptionalWrapperKey.
                if (innerRes.value().isNull() || detail::isJsonOptionalWrapper(innerRes.value())) {
                    JsonObject wrapper;
                    wrapper.emplace(std::string(kJsonOptionalWrapperKey), std::move(innerRes.value()));
                    return JsonValue(std::move(wrapper));
                }
            }
            return innerRes;
        } else if constexpr (kIsStdVariant<U>) {
            JsonObject obj;
            Status err = Status::ok();
            std::visit(
                [&](const auto& alt) {
                    using AltT = std::remove_cvref_t<decltype(alt)>;
                    if constexpr (std::is_same_v<AltT, std::monostate>) {
                        obj["__variantType"] = JsonValue(nullptr);
                    } else if constexpr (typeIdOf<AltT>() == kInvalidTypeId) {
                        err = Status::error(
                            ErrorCode::UnknownType,
                            "JSON variant alternative has no stable TypeId",
                            path_);
                    } else {
                        obj["__variantType"] = JsonValue(canonicalTypeNameOf<AltT>());
                        auto vRes = writeValue(alt);
                        if (!vRes) {
                            err = vRes.status();
                            return;
                        }
                        obj["value"] = std::move(vRes.value());
                    }
                },
                value);
            if (!err) return err;
            return JsonValue(std::move(obj));
        } else if constexpr (kIsSmartPtr<U>) {
            using Elem = typename U::element_type;
            if (!value) {
                return JsonValue(nullptr);
            }
            if constexpr (std::is_polymorphic_v<Elem>) {
                const TypeRegistry& reg =
                    options_.typeRegistry != nullptr ? *options_.typeRegistry : TypeRegistry::global();
                const TypeId baseId = typeIdOf<Elem>();
                const PolymorphicBinding* binding = nullptr;
                if constexpr (HasVirtualTypeId<Elem>) {
                    binding = reg.findBinding(baseId, value->cykiveTypeId());
                }
                if (binding == nullptr) {
                    binding = reg.detectDerivedBinding(baseId, value.get());
                }
                if (binding == nullptr || !binding->jsonWrite) {
                    return Status::error(
                        ErrorCode::UnknownType,
                        "Polymorphic derived type missing JSON writer binding",
                        path_);
                }
                JsonWriter subWriter(options_);
                Status st = binding->jsonWrite(subWriter, value.get());
                if (!st) return st;
                return subWriter.takeLastValue();
            } else {
                return writeValue(*value);
            }
        } else if constexpr (HasTypeSchema<U>) {
            return writeStruct(value);
        } else {
            static_assert(HasTypeSchema<U>, "Unsupported type in JsonWriter::writeValue");
            return JsonValue(nullptr);
        }
    }

    template <HasTypeSchema T>
    [[nodiscard]] Result<JsonValue> writeStruct(const T& obj) {
        JsonObject jsonObj;
        if (options_.includeTypeMetadata) {
            jsonObj["__type"] = JsonValue(std::string(TypeSchema<T>::kTypeName));
            jsonObj["__version"] = JsonValue(static_cast<uint64_t>(TypeSchema<T>::kVersion));
        }

        Status err = Status::ok();
        StructJsonWriteVisitor<T> visitor(*this, obj, jsonObj, err);
        describeType<T>(visitor);
        if (!err) {
            return err;
        }
        lastValue_ = JsonValue(std::move(jsonObj));
        return lastValue_;
    }

    [[nodiscard]] JsonValue takeLastValue() {
        return std::move(lastValue_);
    }

    template <HasTypeSchema T>
    [[nodiscard]] static Result<std::string> writeToString(
        const T& obj,
        const JsonWriteOptions& opts = {}) {
        JsonWriter writer(opts);
        auto valRes = writer.writeStruct(obj);
        if (!valRes) return valRes.status();
        return formatJson(valRes.value(), opts);
    }

private:
    template <typename T>
    struct StructJsonWriteVisitor : SchemaVisitorBase<StructJsonWriteVisitor<T>> {
        JsonWriter& writer;
        const T& obj;
        JsonObject& target;
        Status& err;

        StructJsonWriteVisitor(JsonWriter& w, const T& o, JsonObject& t, Status& e)
            : writer(w), obj(o), target(t), err(e) {}

        template <typename Owner, typename MemberT>
        void onField(FieldMeta& meta, MemberT Owner::* ptr, const MemberT* /*defaultVal*/) {
            if (!err.isOk()) return;
            if (hasFlag(meta.flags, FieldFlags::Transient)) return;
            FieldPathScope scope(writer.path_, meta.name);
            auto res = writer.writeValue(obj.*ptr);
            if (!res) {
                err = res.status();
                return;
            }
            target[meta.name] = std::move(res.value());
        }
    };

    JsonWriteOptions options_;
    FieldPath path_;
    JsonValue lastValue_;
};

} // namespace cykive
