#include "cykive/core/Cpu.h"

#include <cstring>
#include <immintrin.h>

namespace cykive {

void bulkCopyBytesAvx2(void* dst, const void* src, size_t bytes) noexcept {
    if (bytes == 0 || dst == nullptr || src == nullptr) {
        return;
    }
    auto* d = static_cast<uint8_t*>(dst);
    const auto* s = static_cast<const uint8_t*>(src);

    size_t i = 0;
    for (; i + 64 <= bytes; i += 64) {
        const __m256i v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(s + i));
        const __m256i v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(s + i + 32));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(d + i), v0);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(d + i + 32), v1);
    }
    for (; i + 32 <= bytes; i += 32) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(s + i));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(d + i), v);
    }
    if (i < bytes) {
        std::memcpy(d + i, s + i, bytes - i);
    }
}

} // namespace cykive
