#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace cykive {

struct CpuFeatures {
    bool sse2 = false;
    bool avx2 = false;
    bool neon = false;
};

enum class SimdBackend : uint8_t {
    Scalar = 0,
    Avx2 = 1,
    Neon = 2
};

[[nodiscard]] constexpr std::string_view simdBackendName(SimdBackend backend) noexcept {
    switch (backend) {
        case SimdBackend::Scalar: return "Scalar";
        case SimdBackend::Avx2: return "AVX2";
        case SimdBackend::Neon: return "NEON";
    }
    return "Unknown";
}

[[nodiscard]] CpuFeatures detectCpuFeatures() noexcept;
[[nodiscard]] SimdBackend activeSimdBackend() noexcept;

// Dispatched bulk byte copy (identical semantics to memcpy for non-overlapping buffers).
void bulkCopyBytes(void* dst, const void* src, size_t bytes) noexcept;

// Explicit backend entrypoints (useful for parity verification in tests/verify_simd.py).
void bulkCopyBytesScalar(void* dst, const void* src, size_t bytes) noexcept;
#if defined(CYKIVE_HAS_AVX2_TU)
void bulkCopyBytesAvx2(void* dst, const void* src, size_t bytes) noexcept;
#endif
#if defined(CYKIVE_HAS_NEON_TU)
void bulkCopyBytesNeon(void* dst, const void* src, size_t bytes) noexcept;
#endif

} // namespace cykive
