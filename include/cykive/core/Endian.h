#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace cykive {

inline constexpr bool kIsLittleEndian = (std::endian::native == std::endian::little);

// Raw memcpy fast paths for little-endian hosts. Building with CYKIVE_FORCE_PORTABLE_ENDIAN=1
// (CMake option of the same name) disables them so that the byte-by-byte code used on big-endian
// CPUs is executed and tested on ordinary little-endian machines.
#if defined(CYKIVE_FORCE_PORTABLE_ENDIAN) && CYKIVE_FORCE_PORTABLE_ENDIAN
inline constexpr bool kNativeLittleEndianFastPath = false;
#else
inline constexpr bool kNativeLittleEndianFastPath = kIsLittleEndian;
#endif
inline constexpr uint32_t kCanonicalNaN32Bits = 0x7FC00000U;
inline constexpr uint64_t kCanonicalNaN64Bits = 0x7FF8000000000000ULL;

[[nodiscard]] constexpr uint16_t loadLe16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(
        static_cast<uint16_t>(p[0]) |
        (static_cast<uint16_t>(p[1]) << 8U));
}

[[nodiscard]] constexpr uint32_t loadLe32(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8U) |
           (static_cast<uint32_t>(p[2]) << 16U) |
           (static_cast<uint32_t>(p[3]) << 24U);
}

[[nodiscard]] constexpr uint64_t loadLe64(const uint8_t* p) noexcept {
    return static_cast<uint64_t>(p[0]) |
           (static_cast<uint64_t>(p[1]) << 8U) |
           (static_cast<uint64_t>(p[2]) << 16U) |
           (static_cast<uint64_t>(p[3]) << 24U) |
           (static_cast<uint64_t>(p[4]) << 32U) |
           (static_cast<uint64_t>(p[5]) << 40U) |
           (static_cast<uint64_t>(p[6]) << 48U) |
           (static_cast<uint64_t>(p[7]) << 56U);
}

constexpr void storeLe16(uint8_t* p, uint16_t v) noexcept {
    p[0] = static_cast<uint8_t>(v & 0xFFU);
    p[1] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
}

constexpr void storeLe32(uint8_t* p, uint32_t v) noexcept {
    p[0] = static_cast<uint8_t>(v & 0xFFU);
    p[1] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
    p[2] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
    p[3] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
}

constexpr void storeLe64(uint8_t* p, uint64_t v) noexcept {
    p[0] = static_cast<uint8_t>(v & 0xFFU);
    p[1] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
    p[2] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
    p[3] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
    p[4] = static_cast<uint8_t>((v >> 32U) & 0xFFU);
    p[5] = static_cast<uint8_t>((v >> 40U) & 0xFFU);
    p[6] = static_cast<uint8_t>((v >> 48U) & 0xFFU);
    p[7] = static_cast<uint8_t>((v >> 56U) & 0xFFU);
}

[[nodiscard]] inline uint32_t floatToLeBits(float v, bool canonicalizeNaN = true) noexcept {
    uint32_t bits = std::bit_cast<uint32_t>(v);
    if (canonicalizeNaN && std::isnan(v)) {
        return kCanonicalNaN32Bits;
    }
    return bits;
}

[[nodiscard]] inline float leBitsToFloat(uint32_t bits) noexcept {
    return std::bit_cast<float>(bits);
}

[[nodiscard]] inline uint64_t doubleToLeBits(double v, bool canonicalizeNaN = true) noexcept {
    uint64_t bits = std::bit_cast<uint64_t>(v);
    if (canonicalizeNaN && std::isnan(v)) {
        return kCanonicalNaN64Bits;
    }
    return bits;
}

[[nodiscard]] inline double leBitsToDouble(uint64_t bits) noexcept {
    return std::bit_cast<double>(bits);
}

[[nodiscard]] constexpr uint64_t zigzagEncode(int64_t value) noexcept {
    const uint64_t u = static_cast<uint64_t>(value);
    return (u << 1U) ^ static_cast<uint64_t>(value >> 63);
}

[[nodiscard]] constexpr int64_t zigzagDecode(uint64_t encoded) noexcept {
    return static_cast<int64_t>((encoded >> 1U) ^ (~(encoded & 1ULL) + 1ULL));
}

} // namespace cykive
