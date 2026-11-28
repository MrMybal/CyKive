#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <variant>
#include <vector>

#include "cykive/core/Limits.h"
#include "cykive/core/Types.h"
#include "cykive/reflect/FieldMeta.h"
#include "cykive/reflect/Schema.h"

namespace cykive {

template <typename T>
struct IsStdVector : std::false_type {};
template <typename T, typename Alloc>
struct IsStdVector<std::vector<T, Alloc>> : std::true_type {};
template <typename T>
inline constexpr bool kIsStdVector = IsStdVector<std::remove_cvref_t<T>>::value;

template <typename T>
struct IsStdArray : std::false_type {};
template <typename T, size_t N>
struct IsStdArray<std::array<T, N>> : std::true_type {};
template <typename T>
inline constexpr bool kIsStdArray = IsStdArray<std::remove_cvref_t<T>>::value;

template <typename T>
struct IsStdSpan : std::false_type {};
template <typename T, size_t Extent>
struct IsStdSpan<std::span<T, Extent>> : std::true_type {};
template <typename T>
inline constexpr bool kIsStdSpan = IsStdSpan<std::remove_cvref_t<T>>::value;

template <typename T>
struct IsStdOptional : std::false_type {};
template <typename T>
struct IsStdOptional<std::optional<T>> : std::true_type {};
template <typename T>
inline constexpr bool kIsStdOptional = IsStdOptional<std::remove_cvref_t<T>>::value;

template <typename T>
struct IsStdVariant : std::false_type {};
template <typename... Ts>
struct IsStdVariant<std::variant<Ts...>> : std::true_type {};
template <typename T>
inline constexpr bool kIsStdVariant = IsStdVariant<std::remove_cvref_t<T>>::value;

template <typename T>
struct IsStdMap : std::false_type {};
template <typename K, typename V, typename Cmp, typename Alloc>
struct IsStdMap<std::map<K, V, Cmp, Alloc>> : std::true_type {};
template <typename T>
inline constexpr bool kIsStdMap = IsStdMap<std::remove_cvref_t<T>>::value;

template <typename T>
struct IsStdUnorderedMap : std::false_type {};
template <typename K, typename V, typename Hash, typename Eq, typename Alloc>
struct IsStdUnorderedMap<std::unordered_map<K, V, Hash, Eq, Alloc>> : std::true_type {};
template <typename T>
inline constexpr bool kIsStdUnorderedMap = IsStdUnorderedMap<std::remove_cvref_t<T>>::value;

template <typename T>
inline constexpr bool kIsMapLike = kIsStdMap<T> || kIsStdUnorderedMap<T>;

template <typename T>
struct IsStdUniquePtr : std::false_type {};
template <typename T, typename Deleter>
struct IsStdUniquePtr<std::unique_ptr<T, Deleter>> : std::true_type {};
template <typename T>
inline constexpr bool kIsStdUniquePtr = IsStdUniquePtr<std::remove_cvref_t<T>>::value;

template <typename T>
struct IsStdSharedPtr : std::false_type {};
template <typename T>
struct IsStdSharedPtr<std::shared_ptr<T>> : std::true_type {};
template <typename T>
inline constexpr bool kIsStdSharedPtr = IsStdSharedPtr<std::remove_cvref_t<T>>::value;

template <typename T>
inline constexpr bool kIsSmartPtr = kIsStdUniquePtr<T> || kIsStdSharedPtr<T>;

template <typename T>
inline constexpr bool kIsByteVector =
    std::is_same_v<std::remove_cvref_t<T>, std::vector<uint8_t>> ||
    std::is_same_v<std::remove_cvref_t<T>, std::vector<std::byte>>;

// Deterministic recursive TypeIdentity specializations for STL containers & unregistered enums.
// Ensures std::variant<int32_t, std::vector<int32_t>> etc. always have unique, non-zero TypeIds
// without ever relying on typeid(T).name().
template <typename T, typename Alloc>
struct TypeIdentity<std::vector<T, Alloc>> {
    [[nodiscard]] static constexpr TypeId id() noexcept {
        constexpr TypeId elemId = typeIdOf<T>();
        return elemId == kInvalidTypeId
                   ? kInvalidTypeId
                   : combineTypeId(typeIdFromName("cykive.vector"), elemId);
    }
    [[nodiscard]] static std::string name() {
        return "cykive.vector<" + canonicalTypeNameOf<T>() + ">";
    }
};

template <typename T, size_t N>
struct TypeIdentity<std::array<T, N>> {
    [[nodiscard]] static constexpr TypeId id() noexcept {
        constexpr TypeId elemId = typeIdOf<T>();
        return elemId == kInvalidTypeId
                   ? kInvalidTypeId
                   : combineTypeId(
                         combineTypeId(typeIdFromName("cykive.array"), elemId),
                         static_cast<TypeId>(N));
    }
    [[nodiscard]] static std::string name() {
        return "cykive.array<" + canonicalTypeNameOf<T>() + "," + std::to_string(N) + ">";
    }
};

template <typename T, size_t Extent>
struct TypeIdentity<std::span<T, Extent>> {
    [[nodiscard]] static constexpr TypeId id() noexcept {
        constexpr TypeId elemId = typeIdOf<std::remove_cv_t<T>>();
        return elemId == kInvalidTypeId
                   ? kInvalidTypeId
                   : combineTypeId(typeIdFromName("cykive.span"), elemId);
    }
    [[nodiscard]] static std::string name() {
        return "cykive.span<" + canonicalTypeNameOf<std::remove_cv_t<T>>() + ">";
    }
};

template <typename T>
struct TypeIdentity<std::optional<T>> {
    [[nodiscard]] static constexpr TypeId id() noexcept {
        constexpr TypeId elemId = typeIdOf<T>();
        return elemId == kInvalidTypeId
                   ? kInvalidTypeId
                   : combineTypeId(typeIdFromName("cykive.optional"), elemId);
    }
    [[nodiscard]] static std::string name() {
        return "cykive.optional<" + canonicalTypeNameOf<T>() + ">";
    }
};

template <typename K, typename V, typename Cmp, typename Alloc>
struct TypeIdentity<std::map<K, V, Cmp, Alloc>> {
    [[nodiscard]] static constexpr TypeId id() noexcept {
        constexpr TypeId kId = typeIdOf<K>();
        constexpr TypeId vId = typeIdOf<V>();
        return (kId == kInvalidTypeId || vId == kInvalidTypeId)
                   ? kInvalidTypeId
                   : combineTypeId(combineTypeId(typeIdFromName("cykive.map"), kId), vId);
    }
    [[nodiscard]] static std::string name() {
        return "cykive.map<" + canonicalTypeNameOf<K>() + "," + canonicalTypeNameOf<V>() + ">";
    }
};

template <typename K, typename V, typename Hash, typename Eq, typename Alloc>
struct TypeIdentity<std::unordered_map<K, V, Hash, Eq, Alloc>> {
    [[nodiscard]] static constexpr TypeId id() noexcept {
        constexpr TypeId kId = typeIdOf<K>();
        constexpr TypeId vId = typeIdOf<V>();
        return (kId == kInvalidTypeId || vId == kInvalidTypeId)
                   ? kInvalidTypeId
                   : combineTypeId(combineTypeId(typeIdFromName("cykive.map"), kId), vId);
    }
    [[nodiscard]] static std::string name() {
        return "cykive.map<" + canonicalTypeNameOf<K>() + "," + canonicalTypeNameOf<V>() + ">";
    }
};

template <typename T, typename Deleter>
struct TypeIdentity<std::unique_ptr<T, Deleter>> {
    [[nodiscard]] static constexpr TypeId id() noexcept {
        constexpr TypeId elemId = typeIdOf<T>();
        return elemId == kInvalidTypeId
                   ? kInvalidTypeId
                   : combineTypeId(typeIdFromName("cykive.ptr"), elemId);
    }
    [[nodiscard]] static std::string name() {
        return "cykive.ptr<" + canonicalTypeNameOf<T>() + ">";
    }
};

template <typename T>
struct TypeIdentity<std::shared_ptr<T>> {
    [[nodiscard]] static constexpr TypeId id() noexcept {
        constexpr TypeId elemId = typeIdOf<T>();
        return elemId == kInvalidTypeId
                   ? kInvalidTypeId
                   : combineTypeId(typeIdFromName("cykive.ptr"), elemId);
    }
    [[nodiscard]] static std::string name() {
        return "cykive.ptr<" + canonicalTypeNameOf<T>() + ">";
    }
};

template <typename... Ts>
struct TypeIdentity<std::variant<Ts...>> {
    [[nodiscard]] static constexpr TypeId id() noexcept {
        TypeId h = typeIdFromName("cykive.variant");
        bool ok = true;
        (([&]() {
            if constexpr (std::is_same_v<Ts, std::monostate>) {
                h = combineTypeId(h, typeIdFromName("cykive.monostate"));
            } else {
                constexpr TypeId cid = typeIdOf<Ts>();
                if constexpr (cid == kInvalidTypeId) {
                    ok = false;
                } else {
                    h = combineTypeId(h, cid);
                }
            }
        }()), ...);
        return ok ? h : kInvalidTypeId;
    }
    [[nodiscard]] static std::string name() {
        std::string out = "cykive.variant<";
        bool first = true;
        (([&]() {
            if (!first) out.push_back(',');
            first = false;
            if constexpr (std::is_same_v<Ts, std::monostate>) {
                out.append("cykive.monostate");
            } else {
                out.append(canonicalTypeNameOf<Ts>());
            }
        }()), ...);
        out.push_back('>');
        return out;
    }
};

// Primitive scalar types eligible for contiguous BulkPodArray fast path.
template <typename T>
struct BulkPodTraits {
    static constexpr bool kSupported = false;
};

template <> struct BulkPodTraits<uint8_t>  { static constexpr bool kSupported = true; static constexpr BulkPodKind kKind = BulkPodKind::U8;  };
template <> struct BulkPodTraits<int8_t>   { static constexpr bool kSupported = true; static constexpr BulkPodKind kKind = BulkPodKind::I8;  };
template <> struct BulkPodTraits<uint16_t> { static constexpr bool kSupported = true; static constexpr BulkPodKind kKind = BulkPodKind::U16; };
template <> struct BulkPodTraits<int16_t>  { static constexpr bool kSupported = true; static constexpr BulkPodKind kKind = BulkPodKind::I16; };
template <> struct BulkPodTraits<uint32_t> { static constexpr bool kSupported = true; static constexpr BulkPodKind kKind = BulkPodKind::U32; };
template <> struct BulkPodTraits<int32_t>  { static constexpr bool kSupported = true; static constexpr BulkPodKind kKind = BulkPodKind::I32; };
template <> struct BulkPodTraits<uint64_t> { static constexpr bool kSupported = true; static constexpr BulkPodKind kKind = BulkPodKind::U64; };
template <> struct BulkPodTraits<int64_t>  { static constexpr bool kSupported = true; static constexpr BulkPodKind kKind = BulkPodKind::I64; };
template <> struct BulkPodTraits<float>    { static constexpr bool kSupported = true; static constexpr BulkPodKind kKind = BulkPodKind::F32; };
template <> struct BulkPodTraits<double>   { static constexpr bool kSupported = true; static constexpr BulkPodKind kKind = BulkPodKind::F64; };

template <typename T>
inline constexpr bool kIsBulkPodElement = BulkPodTraits<std::remove_cvref_t<T>>::kSupported;

template <typename T>
[[nodiscard]] constexpr ValueKind valueKindOf() noexcept {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, bool>) {
        return ValueKind::Bool;
    } else if constexpr (std::is_same_v<U, int8_t>) {
        return ValueKind::Int8;
    } else if constexpr (std::is_same_v<U, int16_t>) {
        return ValueKind::Int16;
    } else if constexpr (std::is_same_v<U, int32_t>) {
        return ValueKind::Int32;
    } else if constexpr (std::is_same_v<U, int64_t>) {
        return ValueKind::Int64;
    } else if constexpr (std::is_same_v<U, uint8_t>) {
        return ValueKind::UInt8;
    } else if constexpr (std::is_same_v<U, uint16_t>) {
        return ValueKind::UInt16;
    } else if constexpr (std::is_same_v<U, uint32_t>) {
        return ValueKind::UInt32;
    } else if constexpr (std::is_same_v<U, uint64_t>) {
        return ValueKind::UInt64;
    } else if constexpr (std::is_same_v<U, float>) {
        return ValueKind::Float32;
    } else if constexpr (std::is_same_v<U, double>) {
        return ValueKind::Float64;
    } else if constexpr (std::is_same_v<U, std::string>) {
        return ValueKind::String;
    } else if constexpr (kIsByteVector<U>) {
        return ValueKind::Bytes;
    } else if constexpr (std::is_enum_v<U>) {
        return ValueKind::Enum;
    } else if constexpr (kIsStdVector<U> || kIsStdArray<U> || kIsStdSpan<U>) {
        return ValueKind::Sequence;
    } else if constexpr (kIsMapLike<U>) {
        return ValueKind::Map;
    } else if constexpr (kIsStdOptional<U>) {
        return ValueKind::Optional;
    } else if constexpr (kIsStdVariant<U>) {
        return ValueKind::Variant;
    } else if constexpr (kIsSmartPtr<U>) {
        return ValueKind::PolymorphicPtr;
    } else {
        return ValueKind::Struct;
    }
}

template <typename T>
[[nodiscard]] constexpr WireType wireTypeOf() noexcept {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, bool> ||
                  std::is_same_v<U, uint8_t> ||
                  std::is_same_v<U, uint16_t> ||
                  std::is_same_v<U, uint32_t> ||
                  std::is_same_v<U, uint64_t>) {
        return WireType::VarIntUnsigned;
    } else if constexpr (std::is_same_v<U, int8_t> ||
                         std::is_same_v<U, int16_t> ||
                         std::is_same_v<U, int32_t> ||
                         std::is_same_v<U, int64_t>) {
        return WireType::VarIntSigned;
    } else if constexpr (std::is_enum_v<U>) {
        using Under = std::underlying_type_t<U>;
        return std::is_signed_v<Under> ? WireType::VarIntSigned : WireType::VarIntUnsigned;
    } else if constexpr (std::is_same_v<U, float>) {
        return WireType::Fixed32;
    } else if constexpr (std::is_same_v<U, double>) {
        return WireType::Fixed64;
    } else if constexpr (std::is_same_v<U, std::string> || std::is_same_v<U, std::string_view> ||
                         kIsByteVector<U>) {
        return WireType::Bytes;
    } else if constexpr (kIsStdVector<U> || kIsStdArray<U> || kIsStdSpan<U>) {
        using Elem = typename U::value_type;
        if constexpr (kIsBulkPodElement<Elem>) {
            return WireType::BulkPodArray;
        } else {
            return WireType::Sequence;
        }
    } else if constexpr (kIsMapLike<U>) {
        return WireType::Map;
    } else if constexpr (kIsStdOptional<U>) {
        return WireType::Optional;
    } else if constexpr (kIsStdVariant<U> || kIsSmartPtr<U>) {
        return WireType::Variant;
    } else {
        return WireType::Struct;
    }
}

// Deterministic sorted key traversal helper for std::map and std::unordered_map.
template <typename MapT>
[[nodiscard]] std::vector<const typename MapT::value_type*> sortedMapEntries(const MapT& map) {
    std::vector<const typename MapT::value_type*> entries;
    entries.reserve(map.size());
    for (const auto& kv : map) {
        entries.push_back(&kv);
    }
    if constexpr (kIsStdUnorderedMap<MapT>) {
        std::sort(entries.begin(), entries.end(), [](const auto* a, const auto* b) {
            return a->first < b->first;
        });
    }
    return entries;
}

// DynamicValue conversion helpers for scalar / enum / string / bytes fields.
template <typename T>
[[nodiscard]] Result<DynamicValue> toDynamicValue(const T& value) {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, bool>) {
        return DynamicValue(value);
    } else if constexpr (std::is_same_v<U, int8_t> || std::is_same_v<U, int16_t> ||
                         std::is_same_v<U, int32_t> || std::is_same_v<U, int64_t>) {
        return DynamicValue(static_cast<int64_t>(value));
    } else if constexpr (std::is_same_v<U, uint8_t> || std::is_same_v<U, uint16_t> ||
                         std::is_same_v<U, uint32_t> || std::is_same_v<U, uint64_t>) {
        return DynamicValue(static_cast<uint64_t>(value));
    } else if constexpr (std::is_same_v<U, float> || std::is_same_v<U, double>) {
        return DynamicValue(static_cast<double>(value));
    } else if constexpr (std::is_same_v<U, std::string>) {
        return DynamicValue(value);
    } else if constexpr (std::is_same_v<U, std::vector<uint8_t>>) {
        return DynamicValue(value);
    } else if constexpr (std::is_enum_v<U>) {
        using Under = std::underlying_type_t<U>;
        if constexpr (std::is_same_v<Under, bool>) {
            return DynamicValue(static_cast<int64_t>(static_cast<Under>(value) ? 1 : 0));
        } else if constexpr (std::is_unsigned_v<Under>) {
            // Enums are exposed as int64 unless the raw value does not fit (huge uint64 enums).
            const uint64_t raw = static_cast<uint64_t>(value);
            int64_t asSigned = 0;
            if (checkedUInt64ToInt64(raw, asSigned)) {
                return DynamicValue(asSigned);
            }
            return DynamicValue(raw);
        } else {
            return DynamicValue(static_cast<int64_t>(value));
        }
    } else {
        return Status::error(
            ErrorCode::TypeMismatch,
            "DynamicValue conversion not directly supported for composite field");
    }
}

namespace detail {

// Range-checked extraction of a DynamicValue integer into a signed integral type.
template <typename IntT>
[[nodiscard]] Status dynamicToSigned(const DynamicValue& dv, IntT& out) {
    int64_t wide = 0;
    if (const auto* i = std::get_if<int64_t>(&dv.data)) {
        wide = *i;
    } else if (const auto* u = std::get_if<uint64_t>(&dv.data)) {
        if (!checkedUInt64ToInt64(*u, wide)) {
            return Status::error(ErrorCode::TypeMismatch, "DynamicValue integer out of range for target type");
        }
    } else {
        return Status::error(ErrorCode::TypeMismatch, "DynamicValue is not signed integer");
    }
    if (!checkedNarrowSigned<IntT>(wide, out)) {
        return Status::error(ErrorCode::TypeMismatch, "DynamicValue integer out of range for target type");
    }
    return Status::ok();
}

// Range-checked extraction of a DynamicValue integer into an unsigned integral type.
template <typename UIntT>
[[nodiscard]] Status dynamicToUnsigned(const DynamicValue& dv, UIntT& out) {
    uint64_t wide = 0;
    if (const auto* u = std::get_if<uint64_t>(&dv.data)) {
        wide = *u;
    } else if (const auto* i = std::get_if<int64_t>(&dv.data)) {
        if (*i < 0) {
            return Status::error(ErrorCode::TypeMismatch, "Negative DynamicValue for unsigned target type");
        }
        wide = static_cast<uint64_t>(*i);
    } else {
        return Status::error(ErrorCode::TypeMismatch, "DynamicValue is not unsigned integer");
    }
    if (!checkedNarrowUnsigned<UIntT>(wide, out)) {
        return Status::error(ErrorCode::TypeMismatch, "DynamicValue integer out of range for target type");
    }
    return Status::ok();
}

} // namespace detail

// Assigns a DynamicValue to a scalar / enum / string / bytes field. Integer and float targets are
// range-checked: a value that does not fit the target type is rejected with TypeMismatch and the
// target is left unchanged (no silent truncation, no float-cast UB).
template <typename T>
[[nodiscard]] Status fromDynamicValue(const DynamicValue& dv, T& out) {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, bool>) {
        auto r = dv.asBool();
        if (!r) return r.status();
        out = r.value();
        return Status::ok();
    } else if constexpr (std::is_same_v<U, int8_t> || std::is_same_v<U, int16_t> ||
                         std::is_same_v<U, int32_t> || std::is_same_v<U, int64_t>) {
        U tmp{};
        Status st = detail::dynamicToSigned<U>(dv, tmp);
        if (!st) return st;
        out = tmp;
        return Status::ok();
    } else if constexpr (std::is_same_v<U, uint8_t> || std::is_same_v<U, uint16_t> ||
                         std::is_same_v<U, uint32_t> || std::is_same_v<U, uint64_t>) {
        U tmp{};
        Status st = detail::dynamicToUnsigned<U>(dv, tmp);
        if (!st) return st;
        out = tmp;
        return Status::ok();
    } else if constexpr (std::is_same_v<U, float>) {
        auto r = dv.asDouble();
        if (!r) return r.status();
        float f = 0.0f;
        if (!checkedDoubleToFloat(r.value(), f)) {
            return Status::error(ErrorCode::TypeMismatch, "DynamicValue overflows float32");
        }
        out = f;
        return Status::ok();
    } else if constexpr (std::is_same_v<U, double>) {
        auto r = dv.asDouble();
        if (!r) return r.status();
        out = r.value();
        return Status::ok();
    } else if constexpr (std::is_same_v<U, std::string>) {
        auto r = dv.asString();
        if (!r) return r.status();
        out = r.value();
        return Status::ok();
    } else if constexpr (std::is_same_v<U, std::vector<uint8_t>>) {
        if (const auto* p = std::get_if<std::vector<uint8_t>>(&dv.data)) {
            out = *p;
            return Status::ok();
        }
        return Status::error(ErrorCode::TypeMismatch, "DynamicValue is not bytes");
    } else if constexpr (std::is_enum_v<U>) {
        using Under = std::underlying_type_t<U>;
        Under raw{};
        if constexpr (std::is_same_v<Under, bool>) {
            if (const auto* b = std::get_if<bool>(&dv.data)) {
                raw = *b;
            } else {
                uint8_t bit = 0;
                Status st = detail::dynamicToUnsigned<uint8_t>(dv, bit);
                if (!st) return st;
                if (bit > 1) {
                    return Status::error(ErrorCode::TypeMismatch, "DynamicValue out of range for bool enum");
                }
                raw = (bit == 1);
            }
        } else if constexpr (std::is_signed_v<Under>) {
            Status st = detail::dynamicToSigned<Under>(dv, raw);
            if (!st) return st;
        } else {
            Status st = detail::dynamicToUnsigned<Under>(dv, raw);
            if (!st) return st;
        }
        out = static_cast<U>(raw);
        return Status::ok();
    } else {
        return Status::error(
            ErrorCode::TypeMismatch,
            "DynamicValue assignment not directly supported for composite field");
    }
}

} // namespace cykive
