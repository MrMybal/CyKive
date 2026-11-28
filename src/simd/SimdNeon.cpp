#include "cykive/core/Cpu.h"

#include <arm_neon.h>
#include <cstring>

namespace cykive {

void bulkCopyBytesNeon(void* dst, const void* src, size_t bytes) noexcept {
    if (bytes == 0 || dst == nullptr || src == nullptr) {
        return;
    }
    auto* d = static_cast<uint8_t*>(dst);
    const auto* s = static_cast<const uint8_t*>(src);

    size_t i = 0;
    for (; i + 32 <= bytes; i += 32) {
        const uint8x16_t v0 = vld1q_u8(s + i);
        const uint8x16_t v1 = vld1q_u8(s + i + 16);
        vst1q_u8(d + i, v0);
        vst1q_u8(d + i + 16, v1);
    }
    if (i < bytes) {
        std::memcpy(d + i, s + i, bytes - i);
    }
}

} // namespace cykive
