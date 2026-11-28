#pragma once

#include <cstddef>
#include <cstdint>

namespace cykive {

using TypeId = uint64_t;
using FieldId = uint16_t;
using SchemaVersion = uint32_t;

inline constexpr TypeId kInvalidTypeId = 0;
inline constexpr FieldId kInvalidFieldId = 0;

enum class WireType : uint8_t {
    VarIntUnsigned = 0, // LEB128 unsigned integer / bool
    VarIntSigned = 1,   // ZigZag + LEB128 signed integer
    Fixed32 = 2,        // 4 bytes little-endian (float / fixed32)
    Fixed64 = 3,        // 8 bytes little-endian (double / fixed64)
    Bytes = 4,          // varint byteLen + raw bytes (string / blob)
    Struct = 5,         // varint byteSize + varint schemaVersion + varint fieldCount + fields
    Sequence = 6,       // varint byteSize + varint count + elemWireType + elements
    BulkPodArray = 7,   // BulkPodKind (u8) + varint count + count * elemSize LE bytes
    Map = 8,            // varint byteSize + varint count + keyWireType + valWireType + sorted pairs
    Optional = 9,       // hasValue (u8) + [innerWireType + inner payload]
    Variant = 10,       // varint byteSize + typeId (u64 LE) + [innerWireType + inner payload]
    Null = 11           // 0 bytes
};

enum class BulkPodKind : uint8_t {
    U8 = 0,
    I8 = 1,
    U16 = 2,
    I16 = 3,
    U32 = 4,
    I32 = 5,
    U64 = 6,
    I64 = 7,
    F32 = 8,
    F64 = 9
};

[[nodiscard]] constexpr size_t bulkPodElementSize(BulkPodKind kind) noexcept {
    switch (kind) {
        case BulkPodKind::U8:
        case BulkPodKind::I8:
            return 1;
        case BulkPodKind::U16:
        case BulkPodKind::I16:
            return 2;
        case BulkPodKind::U32:
        case BulkPodKind::I32:
        case BulkPodKind::F32:
            return 4;
        case BulkPodKind::U64:
        case BulkPodKind::I64:
        case BulkPodKind::F64:
            return 8;
    }
    return 0;
}

[[nodiscard]] constexpr bool isValidWireType(uint8_t raw) noexcept {
    return raw <= static_cast<uint8_t>(WireType::Null);
}

[[nodiscard]] constexpr bool isValidBulkPodKind(uint8_t raw) noexcept {
    return raw <= static_cast<uint8_t>(BulkPodKind::F64);
}

enum class FieldFlags : uint32_t {
    None = 0,
    Hidden = 1u << 0,
    ReadOnly = 1u << 1,
    Transient = 1u << 2,
    Deprecated = 1u << 3,
    Color = 1u << 4,
    AngleDegrees = 1u << 5,
    AssetRef = 1u << 6,
    DeltaTrack = 1u << 7,
    Normalized = 1u << 8
};

[[nodiscard]] constexpr FieldFlags operator|(FieldFlags a, FieldFlags b) noexcept {
    return static_cast<FieldFlags>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
}

[[nodiscard]] constexpr FieldFlags operator&(FieldFlags a, FieldFlags b) noexcept {
    return static_cast<FieldFlags>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b));
}

constexpr FieldFlags& operator|=(FieldFlags& a, FieldFlags b) noexcept {
    a = a | b;
    return a;
}

[[nodiscard]] constexpr bool hasFlag(FieldFlags flags, FieldFlags test) noexcept {
    return (static_cast<uint32_t>(flags) & static_cast<uint32_t>(test)) != 0;
}

enum class HeaderFlags : uint32_t {
    None = 0,
    EmbeddedSchema = 1u << 0,
    CompressedBlocks = 1u << 1,
    Deterministic = 1u << 2,
    HasChecksum = 1u << 3
};

[[nodiscard]] constexpr HeaderFlags operator|(HeaderFlags a, HeaderFlags b) noexcept {
    return static_cast<HeaderFlags>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
}

[[nodiscard]] constexpr HeaderFlags operator&(HeaderFlags a, HeaderFlags b) noexcept {
    return static_cast<HeaderFlags>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b));
}

constexpr HeaderFlags& operator|=(HeaderFlags& a, HeaderFlags b) noexcept {
    a = a | b;
    return a;
}

[[nodiscard]] constexpr bool hasFlag(HeaderFlags flags, HeaderFlags test) noexcept {
    return (static_cast<uint32_t>(flags) & static_cast<uint32_t>(test)) != 0;
}

} // namespace cykive
