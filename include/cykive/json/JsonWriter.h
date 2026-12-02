#pragma once

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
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

namespace detail {
// Text primitives shared by the DOM formatter (JsonWriter::formatJson) and the streaming typed
// writer, so both produce byte-identical output. Implemented in JsonWriter.cpp.
void appendJsonEscapedString(std::string& out, std::string_view sv);
void appendJsonDouble(std::string& out, double v);
void appendJsonValue(std::string& out, const JsonValue& value, int depth, const JsonWriteOptions& options);
void appendBase64(std::string& out, const uint8_t* data, size_t size);

// Type-erased pointer-to-member storage for the per-type field tables that the streaming JSON
// writer / reader build once per struct type.
struct JsonMemberHolderBase {
    virtual ~JsonMemberHolderBase() = default;
};

template <typename Owner, typename MemberT>
struct JsonMemberHolder : JsonMemberHolderBase {
    explicit JsonMemberHolder(MemberT Owner::* p) : ptr(p) {}
    MemberT Owner::* ptr;
};

// Per struct type field table of the streaming writer, built once (JsonWriter.cpp holds the
// non-template parts so each struct type only instantiates its holders and write thunks).
// Fields are ordered exactly like the std::map-based JsonObject (std::string key ordering).
struct JsonWriteFieldTable {
    using WriteFn = bool (*)(JsonWriter&, const JsonMemberHolderBase*, const void* obj, int depth);
    struct Field {
        std::string name;
        std::string escapedKey;
        bool transient = false;
        WriteFn write = nullptr;
        const JsonMemberHolderBase* holder = nullptr;
    };
    static constexpr int32_t kTypeKey = -1;
    static constexpr int32_t kVersionKey = -2;

    std::vector<Field> fields;                 // declaration order
    std::vector<JsonMemberHolderBase*> holders; // owned
    std::vector<int32_t> orderNoMeta;          // indices into fields, sorted by key
    std::vector<int32_t> orderWithMeta;        // same plus kTypeKey / kVersionKey
    // False when two written fields share a key (or a field is named __type / __version while
    // metadata is on): the tree's last-write-wins semantics are then reproduced by formatting the
    // JsonValue tree of that struct.
    bool streamableNoMeta = true;
    bool streamableWithMeta = true;
    std::string escapedTypeName;
    std::string versionText;

    explicit JsonWriteFieldTable(void (*describe)(JsonWriteFieldTable&));
    ~JsonWriteFieldTable();
    JsonWriteFieldTable(const JsonWriteFieldTable&) = delete;
    JsonWriteFieldTable& operator=(const JsonWriteFieldTable&) = delete;

    void addField(std::string_view name, bool transient, WriteFn write, JsonMemberHolderBase* holder);
    void finalize(std::string_view typeName, uint64_t version);
};

// std::map<std::string, V> whose iteration order already is the std::string ordering of JSON
// object keys (JsonObject).
template <typename U>
struct IsLessOrderedStringMap : std::false_type {};
template <typename V, typename A>
struct IsLessOrderedStringMap<std::map<std::string, V, std::less<std::string>, A>> : std::true_type {};
template <typename V, typename A>
struct IsLessOrderedStringMap<std::map<std::string, V, std::less<>, A>> : std::true_type {};

[[nodiscard]] inline std::string escapedJsonString(std::string_view sv) {
    std::string out;
    appendJsonEscapedString(out, sv);
    return out;
}
} // namespace detail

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

    // Typed values are streamed straight into the output text (no intermediate JsonValue tree).
    // The text is byte-identical to formatJson(writeStruct(obj), opts) for every option
    // combination; on failure the tree path is re-run, so the returned Status is identical too.
    template <HasTypeSchema T>
    [[nodiscard]] static Result<std::string> writeToString(
        const T& obj,
        const JsonWriteOptions& opts = {}) {
        std::string out;
        Status st = writeToString(obj, out, opts);
        if (!st) return st;
        return out;
    }

    // Same as above into `out` (its previous content is replaced). Reusing one string across calls
    // makes the steady state allocation-free.
    template <HasTypeSchema T>
    [[nodiscard]] static Status writeToString(
        const T& obj,
        std::string& out,
        const JsonWriteOptions& opts = {}) {
        CYKIVE_TRACE_SCOPE("CyKive.JSON.Write");
        out.clear();
        {
            JsonWriter writer(opts);
            writer.sOut_ = &out;
            if (writer.streamStruct(obj, 0)) {
                if (opts.pretty) {
                    out.push_back('\n');
                }
                CYKIVE_TRACE_VALUE(jsonWriteBytes, out.size());
                return Status::ok();
            }
        }
        // Reference tree path: reports exactly the Status of the JsonValue builder.
        out.clear();
        JsonWriter reference(opts);
        auto valRes = reference.writeStruct(obj);
        if (!valRes) return valRes.status();
        out = formatJson(valRes.value(), opts);
        CYKIVE_TRACE_VALUE(jsonWriteBytes, out.size());
        return Status::ok();
    }

    // Diagnostics (regression tests, benchmarks): the streaming writer alone, without the tree
    // fallback used to report errors. Returns false when streaming fails.
    template <HasTypeSchema T>
    [[nodiscard]] static bool writeToStringStreamOnly(
        const T& obj,
        std::string& out,
        const JsonWriteOptions& opts = {}) {
        out.clear();
        JsonWriter writer(opts);
        writer.sOut_ = &out;
        if (!writer.streamStruct(obj, 0)) return false;
        if (opts.pretty) out.push_back('\n');
        return true;
    }

    // Used by polymorphic JSON bindings (registerPolymorphicJson): true while this writer streams
    // text for writeToString. Such a binding calls streamPolymorphicStruct() instead of
    // writeStruct(); bindings that only call writeStruct() keep working (their tree is formatted).
    [[nodiscard]] bool isStreaming() const noexcept { return sOut_ != nullptr; }

    template <HasTypeSchema T>
    [[nodiscard]] Status streamPolymorphicStruct(const T& obj) {
        if (sOut_ == nullptr) {
            auto res = writeStruct(obj);
            return res ? Status::ok() : res.status();
        }
        sStreamed_ = true;
        if (!streamStruct(obj, sDepth_)) {
            return Status::error(ErrorCode::InvalidArgument, "Streaming JSON write failed", path_);
        }
        return Status::ok();
    }

private:
    // ---- Streaming typed writer ----------------------------------------------------------------
    // Builds the (non-template) field table of T once: one holder + write thunk per field.
    template <typename T>
    struct StreamTableBuilder : SchemaVisitorBase<StreamTableBuilder<T>> {
        static constexpr bool kLightweightFieldMeta = true;
        static constexpr bool kNeedsFieldDefaults = false;
        detail::JsonWriteFieldTable* table = nullptr;

        template <typename Owner, typename MemberT>
        void onField(const FieldInfo& info, MemberT Owner::* ptr, const MemberT* /*defaultVal*/) {
            table->addField(
                info.name,
                hasFlag(info.flags, FieldFlags::Transient),
                &JsonWriter::writeFieldThunk<T, Owner, MemberT>,
                new detail::JsonMemberHolder<Owner, MemberT>(ptr));
        }
    };

    template <typename T>
    static void describeStreamTable(detail::JsonWriteFieldTable& table) {
        StreamTableBuilder<T> builder;
        builder.table = &table;
        describeType<T>(builder);
        table.finalize(TypeSchema<T>::kTypeName, static_cast<uint64_t>(TypeSchema<T>::kVersion));
    }

    template <typename T>
    [[nodiscard]] static const detail::JsonWriteFieldTable& streamTable() {
        static const detail::JsonWriteFieldTable table(&JsonWriter::describeStreamTable<T>);
        return table;
    }

    template <typename T, typename Owner, typename MemberT>
    static bool writeFieldThunk(
        JsonWriter& w,
        const detail::JsonMemberHolderBase* holder,
        const void* obj,
        int depth) {
        const auto* h = static_cast<const detail::JsonMemberHolder<Owner, MemberT>*>(holder);
        return w.streamValue(static_cast<const T*>(obj)->*(h->ptr), depth);
    }

    void sIndent(int depth) {
        if (!options_.pretty) return;
        sOut_->append(static_cast<size_t>(depth * options_.indentSpaces), ' ');
    }

    // Separator, newline and indentation before the next member / element of a container printed
    // at `depth` (the item itself is printed at depth + 1).
    void sBeginItem(size_t& count, int depth) {
        if (count++ != 0) {
            sOut_->push_back(',');
        }
        if (options_.pretty) {
            sOut_->push_back('\n');
            sIndent(depth + 1);
        }
    }

    void sKey(std::string_view escapedKey) {
        sOut_->append(escapedKey);
        if (options_.pretty) {
            sOut_->append(": ", 2);
        } else {
            sOut_->push_back(':');
        }
    }

    void sEndContainer(size_t count, int depth, char closing) {
        if (count != 0 && options_.pretty) {
            sOut_->push_back('\n');
            sIndent(depth);
        }
        sOut_->push_back(closing);
    }

    template <typename IntT>
    void sInteger(IntT v) {
        char buf[32];
        auto res = std::to_chars(buf, buf + sizeof(buf), v);
        sOut_->append(buf, static_cast<size_t>(res.ptr - buf));
    }

    // Emits the JsonValue tree of a subtree written by the tree builder (rare shapes: nested
    // optionals, structs with duplicate keys, custom polymorphic bindings).
    void sAppendTree(const JsonValue& value, int depth) {
        detail::appendJsonValue(*sOut_, value, depth, options_);
    }

    template <typename MapT>
    [[nodiscard]] static std::vector<const typename MapT::value_type*> sSortedEntries(const MapT& map) {
        // Order of the tree builder: sortedMapEntries, then (string keys) std::string ordering.
        std::vector<const typename MapT::value_type*> entries;
        entries.reserve(map.size());
        for (const auto& kv : map) {
            entries.push_back(&kv);
        }
        if constexpr (kIsStdUnorderedMap<MapT> || std::is_same_v<typename MapT::key_type, std::string>) {
            std::sort(entries.begin(), entries.end(), [](const auto* a, const auto* b) {
                return a->first < b->first;
            });
        }
        return entries;
    }

    template <typename T>
    [[nodiscard]] bool streamValue(const T& value, int depth) {
        using U = std::remove_cvref_t<T>;
        std::string& out = *sOut_;

        if constexpr (std::is_same_v<U, bool>) {
            out.append(value ? "true" : "false");
            return true;
        } else if constexpr (std::is_same_v<U, int8_t> || std::is_same_v<U, int16_t> ||
                             std::is_same_v<U, int32_t> || std::is_same_v<U, int64_t>) {
            sInteger(static_cast<int64_t>(value));
            return true;
        } else if constexpr (std::is_same_v<U, uint8_t> || std::is_same_v<U, uint16_t> ||
                             std::is_same_v<U, uint32_t> || std::is_same_v<U, uint64_t>) {
            sInteger(static_cast<uint64_t>(value));
            return true;
        } else if constexpr (std::is_same_v<U, float> || std::is_same_v<U, double>) {
            const double d = static_cast<double>(value);
            if (!std::isfinite(d)) {
                if (!options_.allowNonFiniteFloats) {
                    return false;
                }
                out.push_back('{');
                size_t count = 0;
                sBeginItem(count, depth);
                sKey("\"__float\"");
                if (std::isnan(d)) {
                    out.append("\"NaN\"");
                } else {
                    out.append(d > 0.0 ? "\"Infinity\"" : "\"-Infinity\"");
                }
                sEndContainer(count, depth, '}');
                return true;
            }
            detail::appendJsonDouble(out, d);
            return true;
        } else if constexpr (std::is_same_v<U, std::string>) {
            if (!isValidUtf8(value)) {
                return false;
            }
            detail::appendJsonEscapedString(out, value);
            return true;
        } else if constexpr (std::is_enum_v<U>) {
            if constexpr (HasEnumSchema<U>) {
                // entries() is a pure description; it is evaluated once per enum type.
                static const auto kEntries = EnumSchema<U>::entries();
                const int64_t raw = static_cast<int64_t>(value);
                for (const auto& e : kEntries) {
                    if (e.value == raw) {
                        detail::appendJsonEscapedString(out, e.name);
                        return true;
                    }
                }
            }
            using Under = std::underlying_type_t<U>;
            if constexpr (std::is_signed_v<Under>) {
                sInteger(static_cast<int64_t>(value));
            } else {
                sInteger(static_cast<uint64_t>(value));
            }
            return true;
        } else if constexpr (kIsByteVector<U>) {
            out.push_back('"');
            detail::appendBase64(out, reinterpret_cast<const uint8_t*>(value.data()), value.size());
            out.push_back('"');
            return true;
        } else if constexpr (kIsStdVector<U> || kIsStdArray<U> || kIsStdSpan<U>) {
            const size_t n = value.size();
            if (n == 0) {
                out.append("[]");
                return true;
            }
            out.push_back('[');
            size_t count = 0;
            for (size_t i = 0; i < n; ++i) {
                sBeginItem(count, depth);
                if (!streamValue(value[i], depth + 1)) return false;
            }
            sEndContainer(count, depth, ']');
            return true;
        } else if constexpr (kIsMapLike<U>) {
            using KeyT = typename U::key_type;
            if (value.empty()) {
                out.append(std::is_same_v<KeyT, std::string> ? "{}" : "[]");
                return true;
            }
            if constexpr (std::is_same_v<KeyT, std::string>) {
                const auto writeEntry = [&](const typename U::value_type& kv, size_t& count) {
                    if (!isValidUtf8(kv.first)) return false;
                    sBeginItem(count, depth);
                    detail::appendJsonEscapedString(out, kv.first);
                    if (options_.pretty) {
                        out.append(": ", 2);
                    } else {
                        out.push_back(':');
                    }
                    return streamValue(kv.second, depth + 1);
                };
                out.push_back('{');
                size_t count = 0;
                if constexpr (detail::IsLessOrderedStringMap<U>::value) {
                    for (const auto& kv : value) {
                        if (!writeEntry(kv, count)) return false;
                    }
                } else {
                    for (const auto* kv : sSortedEntries(value)) {
                        if (!writeEntry(*kv, count)) return false;
                    }
                }
                sEndContainer(count, depth, '}');
                return true;
            } else {
                const auto writePair = [&](const typename U::value_type& kv, size_t& count) {
                    sBeginItem(count, depth);
                    out.push_back('[');
                    size_t inner = 0;
                    sBeginItem(inner, depth + 1);
                    if (!streamValue(kv.first, depth + 2)) return false;
                    sBeginItem(inner, depth + 1);
                    if (!streamValue(kv.second, depth + 2)) return false;
                    sEndContainer(inner, depth + 1, ']');
                    return true;
                };
                out.push_back('[');
                size_t count = 0;
                if constexpr (kIsStdMap<U>) {
                    for (const auto& kv : value) {
                        if (!writePair(kv, count)) return false;
                    }
                } else {
                    for (const auto* kv : sSortedEntries(value)) {
                        if (!writePair(*kv, count)) return false;
                    }
                }
                sEndContainer(count, depth, ']');
                return true;
            }
        } else if constexpr (kIsStdOptional<U>) {
            if (!value.has_value()) {
                out.append("null");
                return true;
            }
            if constexpr (detail::kJsonNullable<typename U::value_type>) {
                // Nested optional: whether the {"__some": ...} wrapper is needed depends on the
                // inner JSON (see kJsonOptionalWrapperKey), so this subtree uses the tree writer.
                auto res = writeValue(value);
                if (!res) return false;
                sAppendTree(res.value(), depth);
                return true;
            } else {
                return streamValue(*value, depth);
            }
        } else if constexpr (kIsStdVariant<U>) {
            bool ok = true;
            out.push_back('{');
            size_t count = 0;
            std::visit(
                [&](const auto& alt) {
                    using AltT = std::remove_cvref_t<decltype(alt)>;
                    if constexpr (std::is_same_v<AltT, std::monostate>) {
                        sBeginItem(count, depth);
                        sKey("\"__variantType\"");
                        out.append("null");
                    } else if constexpr (typeIdOf<AltT>() == kInvalidTypeId) {
                        ok = false;
                    } else {
                        static const std::string kName =
                            detail::escapedJsonString(canonicalTypeNameOf<AltT>());
                        sBeginItem(count, depth);
                        sKey("\"__variantType\"");
                        out.append(kName);
                        sBeginItem(count, depth);
                        sKey("\"value\"");
                        ok = streamValue(alt, depth + 1);
                    }
                },
                value);
            if (!ok) return false;
            sEndContainer(count, depth, '}');
            return true;
        } else if constexpr (kIsSmartPtr<U>) {
            using Elem = typename U::element_type;
            if (!value) {
                out.append("null");
                return true;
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
                    return false;
                }
                JsonWriter subWriter(options_);
                subWriter.sOut_ = sOut_;
                subWriter.sDepth_ = depth;
                Status st = binding->jsonWrite(subWriter, value.get());
                if (!st) return false;
                if (!subWriter.sStreamed_) {
                    // Binding that only builds a tree (custom setPolymorphicJsonCodec writer).
                    sAppendTree(subWriter.takeLastValue(), depth);
                }
                return true;
            } else {
                return streamValue(*value, depth);
            }
        } else if constexpr (HasTypeSchema<U>) {
            return streamStruct(value, depth);
        } else {
            static_assert(HasTypeSchema<U>, "Unsupported type in JsonWriter::writeValue");
            return false;
        }
    }

    template <HasTypeSchema T>
    [[nodiscard]] bool streamStruct(const T& obj, int depth) {
        const detail::JsonWriteFieldTable& table = streamTable<T>();
        if (!(options_.includeTypeMetadata ? table.streamableWithMeta : table.streamableNoMeta)) {
            auto res = writeStruct(obj);
            if (!res) return false;
            sAppendTree(res.value(), depth);
            return true;
        }
        return streamStructFields(&obj, table, depth);
    }

    // Object body of a streamable struct (JsonWriter.cpp).
    [[nodiscard]] bool streamStructFields(const void* obj, const detail::JsonWriteFieldTable& table, int depth);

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
    std::string* sOut_ = nullptr; // streaming output (writeToString); nullptr on the tree path
    int sDepth_ = 0;              // nesting depth handed to a streaming polymorphic binding
    bool sStreamed_ = false;      // a binding streamed its value (streamPolymorphicStruct)
};

} // namespace cykive
