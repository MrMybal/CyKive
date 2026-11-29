#pragma once

// Optional Zstandard compression codec (one zstd frame per document).
//
// This header requires libzstd (zstd.h). Link the CMake target CyKive::Zstd (configure CyKive
// with -DCYKIVE_WITH_ZSTD=ON), which adds the library and defines CYKIVE_HAS_ZSTD=1.
// The core CyKive libraries never depend on Zstd.

#if defined(__has_include)
#if !__has_include(<zstd.h>)
#error "cykive/compression/ZstdCodec.h requires libzstd headers; configure CyKive with CYKIVE_WITH_ZSTD=ON and link CyKive::Zstd"
#endif
#endif

#include <zstd.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include "cykive/binary/Compression.h"
#include "cykive/core/Limits.h"
#include "cykive/core/Status.h"

namespace cykive {

// Single-shot ZSTD_compress / ZSTD_decompress. The frame stores its content size, which must
// equal the size declared by the CyKive document; anything after the first frame is rejected.
// The level is clamped to [ZSTD_minCLevel(), ZSTD_maxCLevel()]; 0 selects ZSTD_CLEVEL_DEFAULT (3).
// The reader does not need to know the level.
class ZstdCompressionCodec final : public ICompressionCodec {
public:
    static constexpr uint32_t kCodecId = 0x5A535431U; // "ZST1"
    static constexpr int kDefaultLevel = ZSTD_CLEVEL_DEFAULT;

    explicit ZstdCompressionCodec(int level = kDefaultLevel) noexcept : level_(clampLevel(level)) {}

    [[nodiscard]] int level() const noexcept { return level_; }

    [[nodiscard]] uint32_t codecId() const noexcept override {
        return kCodecId;
    }

    [[nodiscard]] Status compress(
        std::span<const uint8_t> input,
        std::vector<uint8_t>& output) const override {
        output.clear();
        const size_t bound = ZSTD_compressBound(input.size());
        if (ZSTD_isError(bound) || bound == 0) {
            return Status::error(ErrorCode::CompressionError, "Zstd input too large (ZSTD_compressBound failed)");
        }
        output.resize(bound);
        const size_t written = ZSTD_compress(output.data(), output.size(), input.data(), input.size(), level_);
        if (ZSTD_isError(written)) {
            output.clear();
            return Status::error(
                ErrorCode::CompressionError,
                std::string("Zstd compression failed: ") + ZSTD_getErrorName(written));
        }
        output.resize(written);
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
        // The frame header must announce exactly the declared size, still before allocating.
        const unsigned long long frameContent = ZSTD_getFrameContentSize(input.data(), input.size());
        if (frameContent == ZSTD_CONTENTSIZE_ERROR) {
            return Status::error(ErrorCode::CompressionError, "Invalid or truncated Zstd frame header");
        }
        if (frameContent == ZSTD_CONTENTSIZE_UNKNOWN) {
            return Status::error(ErrorCode::CompressionError, "Zstd frame does not declare its content size");
        }
        if (static_cast<uint64_t>(frameContent) != expectedUncompressedSize) {
            return Status::error(
                ErrorCode::CompressionError,
                "Zstd frame content size does not match the declared uncompressed size");
        }
        const size_t frameSize = ZSTD_findFrameCompressedSize(input.data(), input.size());
        if (ZSTD_isError(frameSize)) {
            return Status::error(ErrorCode::CompressionError, "Corrupted or truncated Zstd frame");
        }
        if (frameSize != input.size()) {
            return Status::error(ErrorCode::CompressionError, "Trailing bytes after Zstd frame");
        }

        output.resize(static_cast<size_t>(expectedUncompressedSize));
        const size_t decoded = ZSTD_decompress(output.data(), output.size(), input.data(), input.size());
        if (ZSTD_isError(decoded)) {
            output.clear();
            return Status::error(
                ErrorCode::CompressionError,
                std::string("Zstd decompression failed: ") + ZSTD_getErrorName(decoded));
        }
        if (static_cast<uint64_t>(decoded) != expectedUncompressedSize) {
            output.clear();
            return Status::error(ErrorCode::CompressionError, "Zstd decompressed size mismatch");
        }
        return Status::ok();
    }

private:
    [[nodiscard]] static int clampLevel(int level) noexcept {
        if (level == 0) return ZSTD_CLEVEL_DEFAULT;
        const int lo = ZSTD_minCLevel();
        const int hi = ZSTD_maxCLevel();
        return level < lo ? lo : (level > hi ? hi : level);
    }

    int level_ = kDefaultLevel;
};

} // namespace cykive
