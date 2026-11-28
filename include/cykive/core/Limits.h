#pragma once

#include <cstdint>
#include <limits>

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
    bool allowUnknownFields = true;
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

} // namespace cykive
