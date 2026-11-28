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
    } else if constexpr (std::is_same_v<U, std::string> || kIsByteVector<U>) {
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
        return DynamicValue(static_cast<int64_t>(value));
    } else {
        return Status::error(
            ErrorCode::TypeMismatch,
            "DynamicValue conversion not directly supported for composite field");
    }
}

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
        auto r = dv.asInt64();
        if (!r) return r.status();
        out = static_cast<U>(r.value());
        return Status::ok();
    } else if constexpr (std::is_same_v<U, uint8_t> || std::is_same_v<U, uint16_t> ||
                         std::is_same_v<U, uint32_t> || std::is_same_v<U, uint64_t>) {
        auto r = dv.asUInt64();
        if (!r) return r.status();
        out = static_cast<U>(r.value());
        return Status::ok();
    } else if constexpr (std::is_same_v<U, float> || std::is_same_v<U, double>) {
        auto r = dv.asDouble();
        if (!r) return r.status();
        out = static_cast<U>(r.value());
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
        auto r = dv.asInt64();
        if (!r) return r.status();
        out = static_cast<U>(r.value());
        return Status::ok();
    } else {
        return Status::error(
            ErrorCode::TypeMismatch,
            "DynamicValue assignment not directly supported for composite field");
    }
}

} // namespace cykive
