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

    // Hot-path variants: return false at end of stream (or bitCount > 64) without building a
    // Status.
    [[nodiscard]] bool tryReadBit(bool& out) noexcept {
        if (bitPos_ >= totalBits_) {
            return false;
        }
        out = ((static_cast<unsigned int>(data_[bitPos_ >> 3U]) >> static_cast<unsigned int>(bitPos_ & 7U)) & 1U) != 0;
        ++bitPos_;
        return true;
    }

    [[nodiscard]] bool tryReadBits(uint32_t bitCount, uint64_t& out) noexcept {
        if (bitCount > 64 || bitCount > bitsRemaining()) {
            return false;
        }
        if (bitCount == 0) {
            out = 0;
            return true;
        }
        const uint8_t* p = data_ + (bitPos_ >> 3U);
        const uint32_t off = static_cast<uint32_t>(bitPos_ & 7U);
        uint64_t result = static_cast<uint64_t>(p[0]) >> off;
        for (uint32_t got = 8U - off; got < bitCount; got += 8U) {
            ++p;
            result |= static_cast<uint64_t>(*p) << got;
        }
        if (bitCount < 64) {
            result &= (1ULL << bitCount) - 1ULL;
        }
        out = result;
        bitPos_ += bitCount;
        return true;
    }

    [[nodiscard]] Status readBit(bool& out) {
        if (!tryReadBit(out)) {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF reading bit");
        }
        return Status::ok();
    }

    [[nodiscard]] Status readBits(uint32_t bitCount, uint64_t& out) {
        if (bitCount > 64) {
            return Status::error(ErrorCode::InvalidArgument, "readBits bitCount exceeds 64");
        }
        if (!tryReadBits(bitCount, out)) {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF reading bits");
        }
        return Status::ok();
    }

    // True when only zero padding bits (fewer than 8) remain: the stream was fully consumed.
    [[nodiscard]] bool atPaddedEnd() const noexcept {
        const size_t rem = bitsRemaining();
        if (rem >= 8) {
            return false;
        }
        if (rem == 0) {
            return true;
        }
        const uint8_t last = data_[byteSize_ - 1];
        return (last >> static_cast<unsigned int>(8U - rem)) == 0;
    }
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
