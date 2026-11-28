#include "cykive/core/Cpu.h"

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#elif (defined(__GNUC__) || defined(__clang__)) && (defined(__x86_64__) || defined(__i386__))
#include <cpuid.h>
#endif

namespace cykive {

CpuFeatures detectCpuFeatures() noexcept {
    static const CpuFeatures cached = []() noexcept {
        CpuFeatures f{};
#if defined(_M_X64) || defined(__x86_64__) || defined(_M_IX86) || defined(__i386__)
        int regs[4] = {0, 0, 0, 0};
#if defined(_MSC_VER)
        __cpuid(regs, 0);
        const int maxLeaf = regs[0];
        if (maxLeaf >= 1) {
            __cpuid(regs, 1);
            f.sse2 = (regs[3] & (1 << 26)) != 0;
            const bool osXSAVE = (regs[2] & (1 << 27)) != 0;
            const bool avx = (regs[2] & (1 << 28)) != 0;
            if (osXSAVE && avx && maxLeaf >= 7) {
                const unsigned long long xcr0 = _xgetbv(0);
                const bool ymmEnabled = (xcr0 & 0x6ULL) == 0x6ULL;
                if (ymmEnabled) {
                    __cpuidex(regs, 7, 0);
                    f.avx2 = (regs[1] & (1 << 5)) != 0;
                }
            }
        }
#elif defined(__GNUC__) || defined(__clang__)
        unsigned int eax = 0, ebx = 0, ecx = 0, edx = 0;
        if (__get_cpuid(0, &eax, &ebx, &ecx, &edx)) {
            const unsigned int maxLeaf = eax;
            if (maxLeaf >= 1 && __get_cpuid(1, &eax, &ebx, &ecx, &edx)) {
                f.sse2 = (edx & (1u << 26)) != 0;
                const bool osXSAVE = (ecx & (1u << 27)) != 0;
                const bool avx = (ecx & (1u << 28)) != 0;
                if (osXSAVE && avx && maxLeaf >= 7) {
                    unsigned int xcr0Lo = 0, xcr0Hi = 0;
                    __asm__ volatile("xgetbv" : "=a"(xcr0Lo), "=d"(xcr0Hi) : "c"(0));
                    if ((xcr0Lo & 0x6u) == 0x6u) {
                        __get_cpuid_count(7, 0, &eax, &ebx, &ecx, &edx);
                        f.avx2 = (ebx & (1u << 5)) != 0;
                    }
                }
            }
        }
#endif
#elif defined(__aarch64__) || defined(_M_ARM64)
        f.neon = true;
#endif
        return f;
    }();
    return cached;
}

SimdBackend activeSimdBackend() noexcept {
    const CpuFeatures f = detectCpuFeatures();
#if defined(CYKIVE_HAS_AVX2_TU)
    if (f.avx2) {
        return SimdBackend::Avx2;
    }
#endif
#if defined(CYKIVE_HAS_NEON_TU)
    if (f.neon) {
        return SimdBackend::Neon;
    }
#endif
    (void)f;
    return SimdBackend::Scalar;
}

void bulkCopyBytes(void* dst, const void* src, size_t bytes) noexcept {
    if (bytes == 0 || dst == nullptr || src == nullptr) {
        return;
    }
#if defined(CYKIVE_HAS_AVX2_TU)
    if (bytes >= 64 && activeSimdBackend() == SimdBackend::Avx2) {
        bulkCopyBytesAvx2(dst, src, bytes);
        return;
    }
#endif
#if defined(CYKIVE_HAS_NEON_TU)
    if (bytes >= 32 && activeSimdBackend() == SimdBackend::Neon) {
        bulkCopyBytesNeon(dst, src, bytes);
        return;
    }
#endif
    bulkCopyBytesScalar(dst, src, bytes);
}

} // namespace cykive
