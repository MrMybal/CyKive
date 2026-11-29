#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "cykive/core/Status.h"

namespace cykive {

[[nodiscard]] constexpr uint32_t bitsRequiredForRange(uint64_t range) noexcept {
    if (range == 0) {
        return 0;
    }
    uint32_t bits = 0;
    while (range > 0) {
        range >>= 1U;
        ++bits;
    }
    return bits;
}

class BitWriter {
public:
    BitWriter() = default;

    void reset() noexcept {
        bytes_.clear();
        bitPos_ = 0;
    }

    void reserveBytes(size_t bytes) { bytes_.reserve(bytes); }

    void writeBit(bool bit) {
        const size_t byteIdx = bitPos_ >> 3U;
        if (byteIdx >= bytes_.size()) {
            bytes_.push_back(0);
        }
        if (bit) {
            bytes_[byteIdx] |= static_cast<uint8_t>(1U << static_cast<unsigned int>(bitPos_ & 7U));
        }
        ++bitPos_;
    }

    // Appends the low `bitCount` bits of `value` (LSB first). bitCount must be <= 64; higher
    // bits of `value` are ignored. No Status is constructed on this hot path.
    void writeBitsFast(uint64_t value, uint32_t bitCount) {
        if (bitCount == 0) {
            return;
        }
        if (bitCount < 64) {
            value &= (1ULL << bitCount) - 1ULL;
        }
        const size_t needBytes = (bitPos_ + bitCount + 7U) >> 3U;
        if (bytes_.size() < needBytes) {
            bytes_.resize(needBytes, 0);
        }
        const size_t first = bitPos_ >> 3U;
        const uint32_t off = static_cast<uint32_t>(bitPos_ & 7U);
        bytes_[first] = static_cast<uint8_t>(bytes_[first] | static_cast<uint8_t>(value << off));
        // Byte k (> first) receives bits starting at (8 * (k - first) - off); k < needBytes.
        uint32_t shift = 8U - off;
        for (size_t k = first + 1; k < needBytes; ++k, shift += 8U) {
            bytes_[k] = static_cast<uint8_t>(value >> shift);
        }
        bitPos_ += bitCount;
    }

    Status writeBits(uint64_t value, uint32_t bitCount) {
        if (bitCount > 64) {
            return Status::error(ErrorCode::InvalidArgument, "writeBits bitCount exceeds 64");
        }
        writeBitsFast(value, bitCount);
        return Status::ok();
    }

    // Discards everything written after bit position `bitPos` (used for speculative writes).
    void truncateBits(size_t bitPos) {
        if (bitPos >= bitPos_) {
            return;
        }
        bitPos_ = bitPos;
        bytes_.resize((bitPos + 7U) >> 3U);
        const uint32_t rem = static_cast<uint32_t>(bitPos & 7U);
        if (rem != 0) {
            bytes_.back() = static_cast<uint8_t>(bytes_.back() & ((1U << rem) - 1U));
        }
    }
    void writeBool(bool v) { writeBit(v); }
    void alignToByte();

    Status writeBytesAligned(std::span<const uint8_t> data);
    Status writeVarUIntAligned(uint64_t value);

    Status writeRangedInt(int64_t value, int64_t minVal, int64_t maxVal);
    Status writeQuantizedFloat(float value, float minVal, float maxVal, uint32_t bitCount);

    // Smallest-Three unit quaternion compression:
    // 2 bits for dropped largest-magnitude index + 3 * bitsPerComponent bits.
    Status writeUnitQuatSmallestThree(
        float x,
        float y,
        float z,
        float w,
        uint32_t bitsPerComponent = 10);

    [[nodiscard]] size_t bitLength() const noexcept { return bitPos_; }
    [[nodiscard]] size_t byteLength() const noexcept { return bytes_.size(); }
    [[nodiscard]] const std::vector<uint8_t>& buffer() const noexcept { return bytes_; }
    [[nodiscard]] std::vector<uint8_t> takeBuffer() noexcept { return std::move(bytes_); }

private:
    std::vector<uint8_t> bytes_;
    size_t bitPos_ = 0;
};

} // namespace cykive
