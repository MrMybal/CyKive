#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <type_traits>

#include "cykive/core/Status.h"

namespace cykive {

struct ReadLimits {
    uint32_t maxDepth = 64;
    uint64_t maxSequenceElements = 10'000'000ULL;
    uint64_t maxStringBytes = 64ULL * 1024ULL * 1024ULL;
    uint64_t maxTotalAllocationBytes = 256ULL * 1024ULL * 1024ULL;
    uint32_t maxStructFields = 65535;
    uint32_t maxSchemaTypes = 65536;
    bool verifyChecksum = true;
    bool verifyRootTypeId = true;
    bool allowUnknownFields = true;
    // Reject documents written without an XXH64 checksum (WriteOptions::computeChecksum=false).
    bool requireChecksum = false;
};

class AllocationBudget {
public:
    explicit AllocationBudget(uint64_t maxBytes) noexcept : maxBytes_(maxBytes) {}

    [[nodiscard]] Status tryReserve(uint64_t bytes, const FieldPath& path = {}) noexcept {
        if (bytes > maxBytes_ || allocatedBytes_ > maxBytes_ - bytes) {
            return Status::error(
                ErrorCode::AllocationLimitExceeded,
                "Requested allocation exceeds ReadLimits::maxTotalAllocationBytes",
                path);
        }
        allocatedBytes_ += bytes;
        return Status::ok();
    }

    [[nodiscard]] static bool multiplyChecked(uint64_t a, uint64_t b, uint64_t& out) noexcept {
        if (a != 0 && b > (std::numeric_limits<uint64_t>::max)() / a) {
            return false;
        }
        out = a * b;
        return true;
    }

    [[nodiscard]] uint64_t allocatedBytes() const noexcept {
        return allocatedBytes_;
    }

    [[nodiscard]] uint64_t maxBytes() const noexcept {
        return maxBytes_;
    }

    void reset() noexcept {
        allocatedBytes_ = 0;
    }

private:
    uint64_t maxBytes_ = 0;
    uint64_t allocatedBytes_ = 0;
};

// UB-free checked numeric conversion helpers (prevents float->int UB and silent integer truncation).
[[nodiscard]] inline bool checkedUInt64ToInt64(uint64_t v, int64_t& out) noexcept {
    if (v > static_cast<uint64_t>((std::numeric_limits<int64_t>::max)())) {
        return false;
    }
    out = static_cast<int64_t>(v);
    return true;
}

[[nodiscard]] inline bool checkedDoubleToInt64(double d, int64_t& out, bool requireExactInteger = false) noexcept {
    if (!std::isfinite(d)) {
        return false;
    }
    // 2^63 == 9223372036854775808.0 is exactly representable in IEEE-754 double.
    // Valid int64_t range is [-2^63, 2^63 - 1], so d must be >= -2^63 and strictly < 2^63.
    constexpr double kMinI64 = -9223372036854775808.0;
    constexpr double kMaxI64Exclusive = 9223372036854775808.0;
    if (d < kMinI64 || d >= kMaxI64Exclusive) {
        return false;
    }
    if (requireExactInteger && std::trunc(d) != d) {
        return false;
    }
    out = static_cast<int64_t>(d);
    return true;
}

[[nodiscard]] inline bool checkedDoubleToUInt64(double d, uint64_t& out, bool requireExactInteger = false) noexcept {
    if (!std::isfinite(d)) {
        return false;
    }
    // 2^64 == 18446744073709551616.0 is exactly representable in IEEE-754 double.
    constexpr double kMaxU64Exclusive = 18446744073709551616.0;
    if (d < 0.0 || d >= kMaxU64Exclusive) {
        return false;
    }
    if (requireExactInteger && std::trunc(d) != d) {
        return false;
    }
    out = static_cast<uint64_t>(d);
    return true;
}

template <typename IntT>
[[nodiscard]] constexpr bool checkedNarrowSigned(int64_t v, IntT& out) noexcept {
    static_assert(std::is_signed_v<IntT> && std::is_integral_v<IntT>);
    if (v < static_cast<int64_t>((std::numeric_limits<IntT>::min)()) ||
        v > static_cast<int64_t>((std::numeric_limits<IntT>::max)())) {
        return false;
    }
    out = static_cast<IntT>(v);
    return true;
}

template <typename UIntT>
[[nodiscard]] constexpr bool checkedNarrowUnsigned(uint64_t v, UIntT& out) noexcept {
    static_assert(std::is_unsigned_v<UIntT> && std::is_integral_v<UIntT>);
    if (v > static_cast<uint64_t>((std::numeric_limits<UIntT>::max)())) {
        return false;
    }
    out = static_cast<UIntT>(v);
    return true;
}

[[nodiscard]] inline bool checkedDoubleToFloat(double d, float& out) noexcept {
    if (std::isnan(d)) {
        out = std::numeric_limits<float>::quiet_NaN();
        return true;
    }
    if (std::isinf(d)) {
        out = d > 0.0 ? std::numeric_limits<float>::infinity()
                      : -std::numeric_limits<float>::infinity();
        return true;
    }
    const double maxF = static_cast<double>((std::numeric_limits<float>::max)());
    if (d < -maxF || d > maxF) {
        return false;
    }
    out = static_cast<float>(d);
    return true;
}

} // namespace cykive
