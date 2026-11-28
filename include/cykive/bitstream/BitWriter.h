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

    void writeBit(bool bit);
    Status writeBits(uint64_t value, uint32_t bitCount);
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
