#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

#include "cykive/core/Endian.h"
#include "cykive/core/Types.h"

namespace cykive {

namespace detail {

inline constexpr uint64_t kXxhPrime64_1 = 0x9E3779B185EBCA87ULL;
inline constexpr uint64_t kXxhPrime64_2 = 0xC2B2AE3D27D4EB4FULL;
inline constexpr uint64_t kXxhPrime64_3 = 0x165667B19E3779F9ULL;
inline constexpr uint64_t kXxhPrime64_4 = 0x85EBCA77C2B2AE63ULL;
inline constexpr uint64_t kXxhPrime64_5 = 0x27D4EB2F165667C5ULL;

[[nodiscard]] constexpr uint64_t xxhRotl64(uint64_t x, unsigned int r) noexcept {
    return (x << r) | (x >> (64U - r));
}

[[nodiscard]] constexpr uint64_t xxhRound64(uint64_t acc, uint64_t input) noexcept {
    acc += input * kXxhPrime64_2;
    acc = xxhRotl64(acc, 31U);
    acc *= kXxhPrime64_1;
    return acc;
}

[[nodiscard]] constexpr uint64_t xxhMergeRound64(uint64_t acc, uint64_t val) noexcept {
    val = xxhRound64(0ULL, val);
    acc ^= val;
    acc = acc * kXxhPrime64_1 + kXxhPrime64_4;
    return acc;
}

[[nodiscard]] constexpr uint64_t xxhAvalanche64(uint64_t h) noexcept {
    h ^= h >> 33U;
    h *= kXxhPrime64_2;
    h ^= h >> 29U;
    h *= kXxhPrime64_3;
    h ^= h >> 32U;
    return h;
}

[[nodiscard]] constexpr uint64_t readLe64Char(std::string_view sv, size_t offset) noexcept {
    return static_cast<uint64_t>(static_cast<uint8_t>(sv[offset + 0])) |
           (static_cast<uint64_t>(static_cast<uint8_t>(sv[offset + 1])) << 8U) |
           (static_cast<uint64_t>(static_cast<uint8_t>(sv[offset + 2])) << 16U) |
           (static_cast<uint64_t>(static_cast<uint8_t>(sv[offset + 3])) << 24U) |
           (static_cast<uint64_t>(static_cast<uint8_t>(sv[offset + 4])) << 32U) |
           (static_cast<uint64_t>(static_cast<uint8_t>(sv[offset + 5])) << 40U) |
           (static_cast<uint64_t>(static_cast<uint8_t>(sv[offset + 6])) << 48U) |
           (static_cast<uint64_t>(static_cast<uint8_t>(sv[offset + 7])) << 56U);
}

[[nodiscard]] constexpr uint32_t readLe32Char(std::string_view sv, size_t offset) noexcept {
    return static_cast<uint32_t>(static_cast<uint8_t>(sv[offset + 0])) |
           (static_cast<uint32_t>(static_cast<uint8_t>(sv[offset + 1])) << 8U) |
           (static_cast<uint32_t>(static_cast<uint8_t>(sv[offset + 2])) << 16U) |
           (static_cast<uint32_t>(static_cast<uint8_t>(sv[offset + 3])) << 24U);
}

} // namespace detail

[[nodiscard]] constexpr uint64_t xxh64(std::string_view text, uint64_t seed = 0) noexcept {
    const size_t len = text.size();
    size_t pos = 0;
    uint64_t h64 = 0;

    if (len >= 32) {
        const size_t limit = len - 32;
        uint64_t v1 = seed + detail::kXxhPrime64_1 + detail::kXxhPrime64_2;
        uint64_t v2 = seed + detail::kXxhPrime64_2;
        uint64_t v3 = seed;
        uint64_t v4 = seed - detail::kXxhPrime64_1;

        while (pos <= limit) {
            v1 = detail::xxhRound64(v1, detail::readLe64Char(text, pos));
            pos += 8;
            v2 = detail::xxhRound64(v2, detail::readLe64Char(text, pos));
            pos += 8;
            v3 = detail::xxhRound64(v3, detail::readLe64Char(text, pos));
            pos += 8;
            v4 = detail::xxhRound64(v4, detail::readLe64Char(text, pos));
            pos += 8;
        }

        h64 = detail::xxhRotl64(v1, 1U) + detail::xxhRotl64(v2, 7U) +
              detail::xxhRotl64(v3, 12U) + detail::xxhRotl64(v4, 18U);
        h64 = detail::xxhMergeRound64(h64, v1);
        h64 = detail::xxhMergeRound64(h64, v2);
        h64 = detail::xxhMergeRound64(h64, v3);
        h64 = detail::xxhMergeRound64(h64, v4);
    } else {
        h64 = seed + detail::kXxhPrime64_5;
    }

    h64 += static_cast<uint64_t>(len);

    while (pos + 8 <= len) {
        const uint64_t k1 = detail::xxhRound64(0ULL, detail::readLe64Char(text, pos));
        h64 ^= k1;
        h64 = detail::xxhRotl64(h64, 27U) * detail::kXxhPrime64_1 + detail::kXxhPrime64_4;
        pos += 8;
    }

    if (pos + 4 <= len) {
        h64 ^= static_cast<uint64_t>(detail::readLe32Char(text, pos)) * detail::kXxhPrime64_1;
        h64 = detail::xxhRotl64(h64, 23U) * detail::kXxhPrime64_2 + detail::kXxhPrime64_3;
        pos += 4;
    }

    while (pos < len) {
        h64 ^= static_cast<uint64_t>(static_cast<uint8_t>(text[pos])) * detail::kXxhPrime64_5;
        h64 = detail::xxhRotl64(h64, 11U) * detail::kXxhPrime64_1;
        ++pos;
    }

    return detail::xxhAvalanche64(h64);
}

[[nodiscard]] inline uint64_t xxh64(const void* data, size_t len, uint64_t seed = 0) noexcept {
    const auto* bytes = static_cast<const uint8_t*>(data);
    size_t pos = 0;
    uint64_t h64 = 0;

    if (len >= 32) {
        const size_t limit = len - 32;
        uint64_t v1 = seed + detail::kXxhPrime64_1 + detail::kXxhPrime64_2;
        uint64_t v2 = seed + detail::kXxhPrime64_2;
        uint64_t v3 = seed;
        uint64_t v4 = seed - detail::kXxhPrime64_1;

        while (pos <= limit) {
            v1 = detail::xxhRound64(v1, loadLe64(bytes + pos));
            pos += 8;
            v2 = detail::xxhRound64(v2, loadLe64(bytes + pos));
            pos += 8;
            v3 = detail::xxhRound64(v3, loadLe64(bytes + pos));
            pos += 8;
            v4 = detail::xxhRound64(v4, loadLe64(bytes + pos));
            pos += 8;
        }

        h64 = detail::xxhRotl64(v1, 1U) + detail::xxhRotl64(v2, 7U) +
              detail::xxhRotl64(v3, 12U) + detail::xxhRotl64(v4, 18U);
        h64 = detail::xxhMergeRound64(h64, v1);
        h64 = detail::xxhMergeRound64(h64, v2);
        h64 = detail::xxhMergeRound64(h64, v3);
        h64 = detail::xxhMergeRound64(h64, v4);
    } else {
        h64 = seed + detail::kXxhPrime64_5;
    }

    h64 += static_cast<uint64_t>(len);

    while (pos + 8 <= len) {
        const uint64_t k1 = detail::xxhRound64(0ULL, loadLe64(bytes + pos));
        h64 ^= k1;
        h64 = detail::xxhRotl64(h64, 27U) * detail::kXxhPrime64_1 + detail::kXxhPrime64_4;
        pos += 8;
    }

    if (pos + 4 <= len) {
        h64 ^= static_cast<uint64_t>(loadLe32(bytes + pos)) * detail::kXxhPrime64_1;
        h64 = detail::xxhRotl64(h64, 23U) * detail::kXxhPrime64_2 + detail::kXxhPrime64_3;
        pos += 4;
    }

    while (pos < len) {
        h64 ^= static_cast<uint64_t>(bytes[pos]) * detail::kXxhPrime64_5;
        h64 = detail::xxhRotl64(h64, 11U) * detail::kXxhPrime64_1;
        ++pos;
    }

    return detail::xxhAvalanche64(h64);
}

class Xxh64Stream {
public:
    explicit Xxh64Stream(uint64_t seed = 0) noexcept {
        reset(seed);
    }

    void reset(uint64_t seed = 0) noexcept {
        totalLen_ = 0;
        memSize_ = 0;
        v1_ = seed + detail::kXxhPrime64_1 + detail::kXxhPrime64_2;
        v2_ = seed + detail::kXxhPrime64_2;
        v3_ = seed;
        v4_ = seed - detail::kXxhPrime64_1;
    }

    void update(const void* data, size_t len) noexcept {
        if (len == 0 || data == nullptr) {
            return;
        }
        const auto* p = static_cast<const uint8_t*>(data);
        const uint8_t* const end = p + len;
        totalLen_ += len;

        if (memSize_ + len < 32) {
            std::memcpy(mem_.data() + memSize_, p, len);
            memSize_ += len;
            return;
        }

        if (memSize_ > 0) {
            const size_t fill = 32 - memSize_;
            std::memcpy(mem_.data() + memSize_, p, fill);
            v1_ = detail::xxhRound64(v1_, loadLe64(mem_.data() + 0));
            v2_ = detail::xxhRound64(v2_, loadLe64(mem_.data() + 8));
            v3_ = detail::xxhRound64(v3_, loadLe64(mem_.data() + 16));
            v4_ = detail::xxhRound64(v4_, loadLe64(mem_.data() + 24));
            p += fill;
            memSize_ = 0;
        }

        if (p + 32 <= end) {
            const uint8_t* const limit = end - 32;
            while (p <= limit) {
                v1_ = detail::xxhRound64(v1_, loadLe64(p + 0));
                v2_ = detail::xxhRound64(v2_, loadLe64(p + 8));
                v3_ = detail::xxhRound64(v3_, loadLe64(p + 16));
                v4_ = detail::xxhRound64(v4_, loadLe64(p + 24));
                p += 32;
            }
        }

        if (p < end) {
            memSize_ = static_cast<size_t>(end - p);
            std::memcpy(mem_.data(), p, memSize_);
        }
    }

    [[nodiscard]] uint64_t digest() const noexcept {
        uint64_t h64 = 0;
        if (totalLen_ >= 32) {
            h64 = detail::xxhRotl64(v1_, 1U) + detail::xxhRotl64(v2_, 7U) +
                  detail::xxhRotl64(v3_, 12U) + detail::xxhRotl64(v4_, 18U);
            h64 = detail::xxhMergeRound64(h64, v1_);
            h64 = detail::xxhMergeRound64(h64, v2_);
            h64 = detail::xxhMergeRound64(h64, v3_);
            h64 = detail::xxhMergeRound64(h64, v4_);
        } else {
            h64 = v3_ + detail::kXxhPrime64_5;
        }

        h64 += totalLen_;

        size_t pos = 0;
        while (pos + 8 <= memSize_) {
            const uint64_t k1 = detail::xxhRound64(0ULL, loadLe64(mem_.data() + pos));
            h64 ^= k1;
            h64 = detail::xxhRotl64(h64, 27U) * detail::kXxhPrime64_1 + detail::kXxhPrime64_4;
            pos += 8;
        }

        if (pos + 4 <= memSize_) {
            h64 ^= static_cast<uint64_t>(loadLe32(mem_.data() + pos)) * detail::kXxhPrime64_1;
            h64 = detail::xxhRotl64(h64, 23U) * detail::kXxhPrime64_2 + detail::kXxhPrime64_3;
            pos += 4;
        }

        while (pos < memSize_) {
            h64 ^= static_cast<uint64_t>(mem_[pos]) * detail::kXxhPrime64_5;
            h64 = detail::xxhRotl64(h64, 11U) * detail::kXxhPrime64_1;
            ++pos;
        }

        return detail::xxhAvalanche64(h64);
    }

private:
    uint64_t totalLen_ = 0;
    uint64_t v1_ = 0;
    uint64_t v2_ = 0;
    uint64_t v3_ = 0;
    uint64_t v4_ = 0;
    std::array<uint8_t, 32> mem_{};
    size_t memSize_ = 0;
};

[[nodiscard]] constexpr TypeId typeIdFromName(std::string_view typeName) noexcept {
    constexpr uint64_t kTypeIdSeed = 0x43594B4956455459ULL; // "CYKIVETY"
    const uint64_t h = xxh64(typeName, kTypeIdSeed);
    return h == kInvalidTypeId ? 1ULL : h;
}

} // namespace cykive
