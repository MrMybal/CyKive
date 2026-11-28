#include "cykive/bitstream/BitReader.h"

#include <algorithm>
#include <cmath>

#include "cykive/binary/WireFormat.h"

namespace cykive {

Status BitReader::readBit(bool& out) {
    if (bitPos_ >= totalBits_) {
        return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF reading bit");
    }
    const size_t byteIdx = bitPos_ >> 3U;
    const unsigned int bitOffset = static_cast<unsigned int>(bitPos_ & 7U);
    out = ((data_[byteIdx] >> bitOffset) & 1U) != 0;
    ++bitPos_;
    return Status::ok();
}

Status BitReader::readBits(uint32_t bitCount, uint64_t& out) {
    if (bitCount > 64) {
        return Status::error(ErrorCode::InvalidArgument, "readBits bitCount exceeds 64");
    }
    if (bitCount > bitsRemaining()) {
        return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF reading bits");
    }
    uint64_t result = 0;
    uint32_t written = 0;
    uint32_t remaining = bitCount;
    while (remaining > 0) {
        const size_t byteIdx = bitPos_ >> 3U;
        const uint32_t bitOffset = static_cast<uint32_t>(bitPos_ & 7U);
        const uint32_t avail = 8U - bitOffset;
        const uint32_t chunk = remaining < avail ? remaining : avail;
        const uint8_t mask = static_cast<uint8_t>((1U << chunk) - 1U);
        const uint64_t bits = static_cast<uint64_t>((data_[byteIdx] >> bitOffset) & mask);
        result |= (bits << written);
        written += chunk;
        bitPos_ += chunk;
        remaining -= chunk;
    }
    out = result;
    return Status::ok();
}

Status BitReader::alignToByte() {
    const size_t rem = bitPos_ & 7U;
    if (rem != 0) {
        const size_t pad = 8U - rem;
        if (pad > bitsRemaining()) {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF aligning BitReader");
        }
        bitPos_ += pad;
    }
    return Status::ok();
}

Status BitReader::readBytesAligned(size_t count, std::span<const uint8_t>& outSlice) {
    Status st = alignToByte();
    if (!st) return st;
    if (count > limits_.maxSequenceElements) {
        return Status::error(ErrorCode::LimitExceeded, "BitReader byte slice exceeds maxSequenceElements");
    }
    const size_t bytePos = bitPos_ >> 3U;
    if (count > byteSize_ - bytePos) {
        return Status::error(ErrorCode::UnexpectedEof, "BitReader byte slice exceeds buffer size");
    }
    outSlice = std::span<const uint8_t>(data_ + bytePos, count);
    bitPos_ += count * 8U;
    return Status::ok();
}

Status BitReader::readVarUIntAligned(uint64_t& out) {
    Status st = alignToByte();
    if (!st) return st;
    size_t bytePos = bitPos_ >> 3U;
    st = readVarUInt(data_, byteSize_, bytePos, out);
    if (!st) return st;
    bitPos_ = bytePos * 8U;
    return Status::ok();
}

Status BitReader::readRangedInt(int64_t minVal, int64_t maxVal, int64_t& out) {
    if (minVal > maxVal) {
        return Status::error(ErrorCode::InvalidArgument, "readRangedInt: minVal > maxVal");
    }
    const uint64_t range = static_cast<uint64_t>(maxVal) - static_cast<uint64_t>(minVal);
    const uint32_t bits = bitsRequiredForRange(range);
    uint64_t offset = 0;
    Status st = readBits(bits, offset);
    if (!st) return st;
    if (offset > range) {
        return Status::error(ErrorCode::InvalidFormat, "Decoded ranged int exceeds maxVal");
    }
    out = static_cast<int64_t>(static_cast<uint64_t>(minVal) + offset);
    return Status::ok();
}

Status BitReader::readQuantizedFloat(
    float minVal,
    float maxVal,
    uint32_t bitCount,
    float& out) {
    if (bitCount == 0 || bitCount > 31 || !std::isfinite(minVal) || !std::isfinite(maxVal) ||
        !(maxVal > minVal)) {
        return Status::error(ErrorCode::InvalidArgument, "Invalid readQuantizedFloat parameters");
    }
    uint64_t quant = 0;
    Status st = readBits(bitCount, quant);
    if (!st) return st;
    const uint64_t maxQuant = (1ULL << bitCount) - 1ULL;
    const double normalized = static_cast<double>(quant) / static_cast<double>(maxQuant);
    out = static_cast<float>(
        static_cast<double>(minVal) +
        normalized * (static_cast<double>(maxVal) - static_cast<double>(minVal)));
    return Status::ok();
}

Status BitReader::readUnitQuatSmallestThree(
    float& x,
    float& y,
    float& z,
    float& w,
    uint32_t bitsPerComponent) {
    if (bitsPerComponent < 4 || bitsPerComponent > 20) {
        return Status::error(ErrorCode::InvalidArgument, "bitsPerComponent must be in [4, 20]");
    }
    uint64_t largestIdx = 0;
    Status st = readBits(2, largestIdx);
    if (!st) return st;

    constexpr float kInvSqrt2 = 0.7071067811865475244f;
    double c[4] = {0.0, 0.0, 0.0, 0.0};
    double sumSq = 0.0;
    for (uint32_t i = 0; i < 4; ++i) {
        if (i == largestIdx) continue;
        float comp = 0.0f;
        st = readQuantizedFloat(-kInvSqrt2, kInvSqrt2, bitsPerComponent, comp);
        if (!st) return st;
        c[i] = static_cast<double>(comp);
        sumSq += c[i] * c[i];
    }
    const double rem = sumSq < 1.0 ? (1.0 - sumSq) : 0.0;
    c[largestIdx] = std::sqrt(rem);

    // Normalize to guarantee unit length.
    const double len = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2] + c[3] * c[3]);
    if (len > 1e-12) {
        const double inv = 1.0 / len;
        x = static_cast<float>(c[0] * inv);
        y = static_cast<float>(c[1] * inv);
        z = static_cast<float>(c[2] * inv);
        w = static_cast<float>(c[3] * inv);
    } else {
        x = 0.0f;
        y = 0.0f;
        z = 0.0f;
        w = 1.0f;
    }
    return Status::ok();
}

} // namespace cykive
