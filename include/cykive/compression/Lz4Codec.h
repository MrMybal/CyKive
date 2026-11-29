#pragma once

// Optional LZ4 compression codec (block format, no LZ4 frame).
//
// This header requires liblz4 (lz4.h / lz4hc.h). Link the CMake target CyKive::Lz4 (configure
// CyKive with -DCYKIVE_WITH_LZ4=ON), which adds the library and defines CYKIVE_HAS_LZ4=1.
// The core CyKive libraries never depend on LZ4.

#if defined(__has_include)
#if !__has_include(<lz4.h>) || !__has_include(<lz4hc.h>)
#error "cykive/compression/Lz4Codec.h requires liblz4 headers; configure CyKive with CYKIVE_WITH_LZ4=ON and link CyKive::Lz4"
#endif
#endif

#include <lz4.h>
#include <lz4hc.h>

#include <climits>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include "cykive/binary/Compression.h"
#include "cykive/core/Endian.h"
#include "cykive/core/Hash.h"
#include "cykive/core/Limits.h"
#include "cykive/core/Status.h"

namespace cykive {

// Codec payload: [contentXxh64:8, little-endian] [raw LZ4 block (LZ4_compress_* output)].
//
// The hash is cykive::xxh64 (seed 0) of the uncompressed bytes. LZ4 blocks have no integrity
// check of their own: a corrupted literal still decodes to a buffer of the right size, so
// decompress() recomputes the hash and returns CompressionError on mismatch, independently of
// the document checksum (ReadLimits::verifyChecksum). The uncompressed size is not stored in
// the payload: CyKive documents already carry it next to the codec ID, and decompress()
// requires the decoded size to match it exactly.
//
// Compression level:
//   0 (default)  LZ4_compress_default
//   1..12        LZ4 HC (LZ4_compress_HC) at that level; values above 12 behave like 12
//   < 0          LZ4_compress_fast with acceleration = -level (faster, larger output)
// Every level produces the same block format, so the reader does not need to know the level.
// Inputs and outputs are limited to LZ4_MAX_INPUT_SIZE (~2 GiB, below INT_MAX).
class Lz4CompressionCodec final : public ICompressionCodec {
public:
    static constexpr uint32_t kCodecId = 0x4C5A3432U; // "LZ42": XXH64 + LZ4 block
    static constexpr int kDefaultLevel = 0;
    static constexpr size_t kHashSize = 8;
    // A valid LZ4 block cannot expand by more than 255x (a 255 match-length extension byte is the
    // densest token). Declarations above this bound are rejected before allocating anything.
    static constexpr uint64_t kMaxExpansionRatio = 255;
    static constexpr uint64_t kExpansionSlack = 64;

    explicit Lz4CompressionCodec(int level = kDefaultLevel) noexcept : level_(level) {}

    [[nodiscard]] int level() const noexcept { return level_; }

    [[nodiscard]] uint32_t codecId() const noexcept override {
        return kCodecId;
    }

    [[nodiscard]] Status compress(
        std::span<const uint8_t> input,
        std::vector<uint8_t>& output) const override {
        output.clear();
        if (input.size() > static_cast<size_t>(LZ4_MAX_INPUT_SIZE)) {
            return Status::error(ErrorCode::CompressionError, "LZ4 input exceeds LZ4_MAX_INPUT_SIZE");
        }
        const int srcSize = static_cast<int>(input.size());
        const int bound = LZ4_compressBound(srcSize);
        if (bound <= 0) {
            return Status::error(ErrorCode::CompressionError, "LZ4_compressBound failed");
        }
        output.resize(kHashSize + static_cast<size_t>(bound));
        storeLe64(output.data(), xxh64(input.data(), input.size(), 0ULL));
        const char* src = input.empty() ? &kEmpty : reinterpret_cast<const char*>(input.data());
        char* dst = reinterpret_cast<char*>(output.data() + kHashSize);

        int written = 0;
        if (level_ > 0) {
            written = LZ4_compress_HC(src, dst, srcSize, bound, level_);
        } else if (level_ < 0) {
            const int acceleration = level_ == INT_MIN ? INT_MAX : -level_;
            written = LZ4_compress_fast(src, dst, srcSize, bound, acceleration);
        } else {
            written = LZ4_compress_default(src, dst, srcSize, bound);
        }
        if (written <= 0) {
            output.clear();
            return Status::error(ErrorCode::CompressionError, "LZ4 compression failed");
        }
        output.resize(kHashSize + static_cast<size_t>(written));
        return Status::ok();
    }

    [[nodiscard]] Status decompress(
        std::span<const uint8_t> input,
        uint64_t expectedUncompressedSize,
        std::vector<uint8_t>& output,
        const ReadLimits& limits) const override {
        output.clear();
        // The declared size is untrusted: validate it before reserving anything.
        if (expectedUncompressedSize > limits.maxTotalAllocationBytes ||
            expectedUncompressedSize > static_cast<uint64_t>((std::numeric_limits<size_t>::max)())) {
            return Status::error(
                ErrorCode::AllocationLimitExceeded,
                "Decompressed payload exceeds ReadLimits::maxTotalAllocationBytes");
        }
        if (input.size() <= kHashSize) {
            return Status::error(ErrorCode::CompressionError, "Truncated LZ4 codec payload");
        }
        const uint64_t expectedHash = loadLe64(input.data());
        const std::span<const uint8_t> block = input.subspan(kHashSize);
        if (block.size() > static_cast<size_t>(LZ4_MAX_INPUT_SIZE) ||
            expectedUncompressedSize > static_cast<uint64_t>(LZ4_MAX_INPUT_SIZE)) {
            return Status::error(ErrorCode::CompressionError, "LZ4 block exceeds LZ4_MAX_INPUT_SIZE");
        }
        uint64_t maxPossible = 0;
        if (!AllocationBudget::multiplyChecked(static_cast<uint64_t>(block.size()), kMaxExpansionRatio, maxPossible) ||
            expectedUncompressedSize > maxPossible + kExpansionSlack) {
            return Status::error(
                ErrorCode::CompressionError,
                "Declared LZ4 uncompressed size is impossible for the compressed input size");
        }

        output.resize(static_cast<size_t>(expectedUncompressedSize));
        char dummy = 0;
        char* dst = output.empty() ? &dummy : reinterpret_cast<char*>(output.data());
        const int decoded = LZ4_decompress_safe(
            reinterpret_cast<const char*>(block.data()),
            dst,
            static_cast<int>(block.size()),
            static_cast<int>(expectedUncompressedSize));
        if (decoded < 0) {
            output.clear();
            return Status::error(ErrorCode::CompressionError, "Corrupted or truncated LZ4 block");
        }
        if (static_cast<uint64_t>(decoded) != expectedUncompressedSize) {
            output.clear();
            return Status::error(ErrorCode::CompressionError, "LZ4 decompressed size mismatch");
        }
        if (xxh64(output.data(), output.size(), 0ULL) != expectedHash) {
            output.clear();
            return Status::error(ErrorCode::CompressionError, "LZ4 content checksum (XXH64) mismatch");
        }
        return Status::ok();
    }

private:
    static constexpr char kEmpty = 0;
    int level_ = kDefaultLevel;
};

} // namespace cykive
