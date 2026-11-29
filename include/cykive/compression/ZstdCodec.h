#pragma once

// Optional Zstandard compression codec (one zstd frame per document).
//
// This header requires libzstd (zstd.h, stable API of zstd >= 1.4.0). Link the CMake target
// CyKive::Zstd (configure CyKive with -DCYKIVE_WITH_ZSTD=ON), which adds the library and
// defines CYKIVE_HAS_ZSTD=1. The core CyKive libraries never depend on Zstd.

#if defined(__has_include)
#if !__has_include(<zstd.h>)
#error "cykive/compression/ZstdCodec.h requires libzstd headers; configure CyKive with CYKIVE_WITH_ZSTD=ON and link CyKive::Zstd"
#endif
#endif

#include <zstd.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "cykive/binary/Compression.h"
#include "cykive/core/Endian.h"
#include "cykive/core/Limits.h"
#include "cykive/core/Status.h"

namespace cykive {

// One zstd frame (ZSTD_compress2) that records its content size and a content checksum
// (ZSTD_c_checksumFlag = 1: the low 32 bits of the content's XXH64 at the end of the frame).
//
// Decompression checks, before producing any output: the declared size against
// ReadLimits::maxTotalAllocationBytes, the frame magic, a content size equal to the declared
// size, the presence of the content checksum, and that the frame ends exactly at the end of
// the input (no trailing bytes). The frame is then decoded with ZSTD_decompressStream into an
// output buffer that starts at min(declared size, max(input size, 64 KiB)) and doubles only
// when full, so a frame that turns out to be corrupt costs about the bytes it produced, not
// its declared size. zstd verifies the checksum at the end of the frame. A library error, a
// checksum mismatch or a decoded size that differs from the declaration returns
// CompressionError and leaves `output` empty. (zstd's own window buffer, at most
// min(window size, declared size), is allocated by the library.)
//
// The level is clamped to [ZSTD_minCLevel(), ZSTD_maxCLevel()]; 0 selects ZSTD_CLEVEL_DEFAULT
// (3). The reader does not need to know the level.
class ZstdCompressionCodec final : public ICompressionCodec {
public:
    static constexpr uint32_t kCodecId = 0x5A535432U; // "ZST2": frames always carry a checksum
    static constexpr int kDefaultLevel = ZSTD_CLEVEL_DEFAULT;
    static constexpr size_t kMinOutputChunk = 64U * 1024U;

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
        const std::unique_ptr<ZSTD_CCtx, CCtxDeleter> cctx(ZSTD_createCCtx());
        if (!cctx) {
            return Status::error(ErrorCode::CompressionError, "ZSTD_createCCtx failed");
        }
        size_t rc = ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_compressionLevel, level_);
        if (!ZSTD_isError(rc)) rc = ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_checksumFlag, 1);
        if (!ZSTD_isError(rc)) rc = ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_contentSizeFlag, 1);
        if (ZSTD_isError(rc)) {
            return Status::error(
                ErrorCode::CompressionError,
                std::string("Zstd parameter setup failed: ") + ZSTD_getErrorName(rc));
        }
        output.resize(bound);
        const size_t written = ZSTD_compress2(cctx.get(), output.data(), output.size(), input.data(), input.size());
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
        // A standard frame (not a skippable one) whose descriptor announces a content checksum
        // (RFC 8878: magic 0xFD2FB528, then Frame_Header_Descriptor bit 2).
        if (input.size() < 5 || loadLe32(input.data()) != kFrameMagic) {
            return Status::error(ErrorCode::CompressionError, "Invalid or truncated Zstd frame header");
        }
        if ((input[4] & kChecksumFlagBit) == 0) {
            return Status::error(ErrorCode::CompressionError, "Zstd frame has no content checksum");
        }
        // The frame header must announce exactly the declared size.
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

        const std::unique_ptr<ZSTD_DStream, DStreamDeleter> dstream(ZSTD_createDStream());
        if (!dstream) {
            return Status::error(ErrorCode::CompressionError, "ZSTD_createDStream failed");
        }
        const auto expected = static_cast<size_t>(expectedUncompressedSize);
        const size_t firstChunk = input.size() > kMinOutputChunk ? input.size() : kMinOutputChunk;
        output.resize(expected < firstChunk ? expected : firstChunk);

        ZSTD_inBuffer in{input.data(), input.size(), 0};
        size_t produced = 0;
        for (;;) {
            if (produced == output.size() && output.size() < expected) {
                output.resize(output.size() > expected / 2U ? expected : output.size() * 2U);
            }
            ZSTD_outBuffer out{output.data(), output.size(), produced};
            const size_t consumedBefore = in.pos;
            const size_t ret = ZSTD_decompressStream(dstream.get(), &out, &in);
            if (ZSTD_isError(ret)) {
                output.clear();
                return Status::error(
                    ErrorCode::CompressionError,
                    std::string("Zstd decompression failed: ") + ZSTD_getErrorName(ret));
            }
            const bool progressed = out.pos != produced || in.pos != consumedBefore;
            produced = out.pos;
            if (ret == 0) break; // frame complete, checksum verified
            if (!progressed) {   // input exhausted, or more output than declared
                output.clear();
                return Status::error(ErrorCode::CompressionError, "Truncated or oversized Zstd frame");
            }
        }
        if (produced != expected || in.pos != input.size()) {
            output.clear();
            return Status::error(ErrorCode::CompressionError, "Zstd decompressed size mismatch");
        }
        return Status::ok();
    }

private:
    static constexpr uint32_t kFrameMagic = 0xFD2FB528U;
    static constexpr uint8_t kChecksumFlagBit = 0x04U;

    struct CCtxDeleter {
        void operator()(ZSTD_CCtx* c) const noexcept { ZSTD_freeCCtx(c); }
    };
    struct DStreamDeleter {
        void operator()(ZSTD_DStream* d) const noexcept { ZSTD_freeDStream(d); }
    };

    [[nodiscard]] static int clampLevel(int level) noexcept {
        if (level == 0) return ZSTD_CLEVEL_DEFAULT;
        const int lo = ZSTD_minCLevel();
        const int hi = ZSTD_maxCLevel();
        return level < lo ? lo : (level > hi ? hi : level);
    }

    int level_ = kDefaultLevel;
};

} // namespace cykive
