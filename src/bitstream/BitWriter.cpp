#include "cykive/bitstream/BitWriter.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "cykive/binary/WireFormat.h"

namespace cykive {

void BitWriter::alignToByte() {
    const size_t rem = bitPos_ & 7U;
    if (rem != 0) {
        bitPos_ += (8U - rem);
    }
}

Status BitWriter::writeBytesAligned(std::span<const uint8_t> data) {
    alignToByte();
    if (!data.empty()) {
        const size_t oldSize = bytes_.size();
        bytes_.resize(oldSize + data.size());
        std::memcpy(bytes_.data() + oldSize, data.data(), data.size());
        bitPos_ = bytes_.size() * 8U;
    }
    return Status::ok();
}

Status BitWriter::writeVarUIntAligned(uint64_t value) {
    alignToByte();
    writeVarUInt(bytes_, value);
    bitPos_ = bytes_.size() * 8U;
    return Status::ok();
}

Status BitWriter::writeRangedInt(int64_t value, int64_t minVal, int64_t maxVal) {
    if (minVal > maxVal) {
        return Status::error(ErrorCode::InvalidArgument, "writeRangedInt: minVal > maxVal");
    }
    if (value < minVal) value = minVal;
    if (value > maxVal) value = maxVal;
    // Unsigned subtraction avoids signed int64_t overflow UB across [INT64_MIN, INT64_MAX].
    const uint64_t range = static_cast<uint64_t>(maxVal) - static_cast<uint64_t>(minVal);
    const uint32_t bits = bitsRequiredForRange(range);
    const uint64_t offset = static_cast<uint64_t>(value) - static_cast<uint64_t>(minVal);
    return writeBits(offset, bits);
}

Status BitWriter::writeQuantizedFloat(
    float value,
    float minVal,
    float maxVal,
    uint32_t bitCount) {
    if (bitCount == 0 || bitCount > 31 || !std::isfinite(minVal) || !std::isfinite(maxVal) ||
        !(maxVal > minVal)) {
        return Status::error(ErrorCode::InvalidArgument, "Invalid writeQuantizedFloat parameters");
    }
    if (!std::isfinite(value)) {
        value = minVal;
    }
    const double clamped = std::clamp(
        static_cast<double>(value),
        static_cast<double>(minVal),
        static_cast<double>(maxVal));
    const double normalized =
        (clamped - static_cast<double>(minVal)) /
        (static_cast<double>(maxVal) - static_cast<double>(minVal));
    const uint64_t maxQuant = (1ULL << bitCount) - 1ULL;
    const uint64_t quant = static_cast<uint64_t>(std::llround(normalized * static_cast<double>(maxQuant)));
    return writeBits(quant > maxQuant ? maxQuant : quant, bitCount);
}

Status BitWriter::writeUnitQuatSmallestThree(
    float x,
    float y,
    float z,
    float w,
    uint32_t bitsPerComponent) {
    if (bitsPerComponent < 4 || bitsPerComponent > 20) {
        return Status::error(ErrorCode::InvalidArgument, "bitsPerComponent must be in [4, 20]");
    }
    const double lenSq = static_cast<double>(x) * x + static_cast<double>(y) * y +
                         static_cast<double>(z) * z + static_cast<double>(w) * w;
    double c[4] = {0.0, 0.0, 0.0, 1.0};
    if (lenSq > 1e-24 && std::isfinite(lenSq)) {
        const double invLen = 1.0 / std::sqrt(lenSq);
        c[0] = x * invLen;
        c[1] = y * invLen;
        c[2] = z * invLen;
        c[3] = w * invLen;
    }

    uint32_t largestIdx = 0;
    double largestAbs = std::abs(c[0]);
    for (uint32_t i = 1; i < 4; ++i) {
        const double a = std::abs(c[i]);
        if (a > largestAbs) {
            largestAbs = a;
            largestIdx = i;
        }
    }

    // Ensure dropped largest component is non-negative so decoder unambiguously takes +sqrt(...).
    if (c[largestIdx] < 0.0) {
        for (double& v : c) {
            v = -v;
        }
    }

    Status st = writeBits(largestIdx, 2);
    if (!st) return st;

    constexpr float kInvSqrt2 = 0.7071067811865475244f;
    for (uint32_t i = 0; i < 4; ++i) {
        if (i == largestIdx) continue;
        st = writeQuantizedFloat(static_cast<float>(c[i]), -kInvSqrt2, kInvSqrt2, bitsPerComponent);
        if (!st) return st;
    }
    return Status::ok();
}

} // namespace cykive
