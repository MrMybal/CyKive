#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include "cykive/core/Limits.h"
#include "cykive/core/Status.h"

namespace cykive {

class ICompressionCodec {
public:
    virtual ~ICompressionCodec() = default;

    [[nodiscard]] virtual uint32_t codecId() const noexcept = 0;

    [[nodiscard]] virtual Status compress(
        std::span<const uint8_t> input,
        std::vector<uint8_t>& output) const = 0;

    [[nodiscard]] virtual Status decompress(
        std::span<const uint8_t> input,
        uint64_t expectedUncompressedSize,
        std::vector<uint8_t>& output,
        const ReadLimits& limits) const = 0;
};

// Built-in zero-dependency PackBits-style RLE codec (useful for tests & sparse data).
// External projects can plug LZ4 / Zstd via ICompressionCodec without adding dependencies to CyKive.
class RleCompressionCodec final : public ICompressionCodec {
public:
    static constexpr uint32_t kCodecId = 0x524C4531U; // "RLE1"

    [[nodiscard]] uint32_t codecId() const noexcept override {
        return kCodecId;
    }

    [[nodiscard]] Status compress(
        std::span<const uint8_t> input,
        std::vector<uint8_t>& output) const override {
        output.clear();
        size_t i = 0;
        const size_t n = input.size();
        while (i < n) {
            // Check for run of >= 3 identical bytes.
            size_t runLen = 1;
            while (i + runLen < n && runLen < 128 && input[i + runLen] == input[i]) {
                ++runLen;
            }
            if (runLen >= 3) {
                output.push_back(static_cast<uint8_t>(0x80U | (runLen - 1)));
                output.push_back(input[i]);
                i += runLen;
            } else {
                const size_t litStart = i;
                size_t litLen = 0;
                while (i < n && litLen < 128) {
                    size_t nextRun = 1;
                    while (i + nextRun < n && nextRun < 3 && input[i + nextRun] == input[i]) {
                        ++nextRun;
                    }
                    if (nextRun >= 3) {
                        break;
                    }
                    ++i;
                    ++litLen;
                }
                output.push_back(static_cast<uint8_t>(litLen - 1));
                output.insert(
                    output.end(),
                    input.begin() + static_cast<std::ptrdiff_t>(litStart),
                    input.begin() + static_cast<std::ptrdiff_t>(litStart + litLen));
            }
        }
        return Status::ok();
    }

    [[nodiscard]] Status decompress(
        std::span<const uint8_t> input,
        uint64_t expectedUncompressedSize,
        std::vector<uint8_t>& output,
        const ReadLimits& limits) const override {
        // The declared size is untrusted: validate it before reserving anything.
        if (expectedUncompressedSize > limits.maxTotalAllocationBytes ||
            expectedUncompressedSize > static_cast<uint64_t>((std::numeric_limits<size_t>::max)())) {
            return Status::error(
                ErrorCode::AllocationLimitExceeded,
                "Decompressed payload exceeds ReadLimits::maxTotalAllocationBytes");
        }
        // Best case for this codec is a 2-byte run token expanding to 128 bytes, so a valid stream
        // can never decode to more than 64x its own size. Reject impossible declarations up front
        // (a few input bytes must not be able to make us reserve maxTotalAllocationBytes).
        uint64_t maxPossible = 0;
        if (!AllocationBudget::multiplyChecked(static_cast<uint64_t>(input.size()), 64ULL, maxPossible) ||
            expectedUncompressedSize > maxPossible) {
            return Status::error(
                ErrorCode::CompressionError,
                "Declared RLE uncompressed size is impossible for the compressed input size");
        }
        output.clear();
        output.reserve(static_cast<size_t>(expectedUncompressedSize));

        size_t i = 0;
        while (i < input.size()) {
            const uint8_t ctrl = input[i++];
            if ((ctrl & 0x80U) != 0) {
                const size_t count = static_cast<size_t>(ctrl & 0x7FU) + 1;
                if (i >= input.size()) {
                    return Status::error(ErrorCode::CompressionError, "Truncated RLE run");
                }
                if (output.size() + count > expectedUncompressedSize) {
                    return Status::error(
                        ErrorCode::CompressionError,
                        "RLE output exceeds declared uncompressed size");
                }
                const uint8_t val = input[i++];
                output.insert(output.end(), count, val);
            } else {
                const size_t count = static_cast<size_t>(ctrl & 0x7FU) + 1;
                if (i + count > input.size()) {
                    return Status::error(ErrorCode::CompressionError, "Truncated RLE literal");
                }
                if (output.size() + count > expectedUncompressedSize) {
                    return Status::error(
                        ErrorCode::CompressionError,
                        "RLE output exceeds declared uncompressed size");
                }
                output.insert(
                    output.end(),
                    input.begin() + static_cast<std::ptrdiff_t>(i),
                    input.begin() + static_cast<std::ptrdiff_t>(i + count));
                i += count;
            }
        }

        // Every input byte has been consumed by the loop above (a token that would overrun the
        // declared size, i.e. trailing garbage, is rejected inside it); sizes must match exactly.
        if (i != input.size() || output.size() != expectedUncompressedSize) {
            return Status::error(
                ErrorCode::CompressionError,
                "RLE decompressed size mismatch");
        }
        return Status::ok();
    }
};

} // namespace cykive
