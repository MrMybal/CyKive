#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "cykive/bitstream/BitWriter.h"
#include "cykive/core/Limits.h"
#include "cykive/core/Status.h"

namespace cykive {

class BitReader {
public:
    BitReader(std::span<const uint8_t> data, ReadLimits limits = {})
        : data_(data.data()),
          byteSize_(data.size()),
          totalBits_(data.size() * 8U),
          limits_(limits),
          budget_(limits.maxTotalAllocationBytes) {}

    [[nodiscard]] size_t bitPosition() const noexcept { return bitPos_; }
    [[nodiscard]] size_t bitsRemaining() const noexcept {
        return bitPos_ <= totalBits_ ? (totalBits_ - bitPos_) : 0;
    }
    [[nodiscard]] const ReadLimits& limits() const noexcept { return limits_; }
    [[nodiscard]] AllocationBudget& budget() noexcept { return budget_; }

    [[nodiscard]] Status readBit(bool& out);
    [[nodiscard]] Status readBits(uint32_t bitCount, uint64_t& out);
    [[nodiscard]] Status readBool(bool& out) { return readBit(out); }
    [[nodiscard]] Status alignToByte();

    [[nodiscard]] Status readBytesAligned(size_t count, std::span<const uint8_t>& outSlice);
    [[nodiscard]] Status readVarUIntAligned(uint64_t& out);

    [[nodiscard]] Status readRangedInt(int64_t minVal, int64_t maxVal, int64_t& out);
    [[nodiscard]] Status readQuantizedFloat(
        float minVal,
        float maxVal,
        uint32_t bitCount,
        float& out);

    [[nodiscard]] Status readUnitQuatSmallestThree(
        float& x,
        float& y,
        float& z,
        float& w,
        uint32_t bitsPerComponent = 10);

private:
    const uint8_t* data_ = nullptr;
    size_t byteSize_ = 0;
    size_t totalBits_ = 0;
    size_t bitPos_ = 0;
    ReadLimits limits_{};
    AllocationBudget budget_;
};

} // namespace cykive
