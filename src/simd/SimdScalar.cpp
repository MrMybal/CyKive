#include "cykive/core/Cpu.h"

#include <cstring>

namespace cykive {

void bulkCopyBytesScalar(void* dst, const void* src, size_t bytes) noexcept {
    if (bytes == 0 || dst == nullptr || src == nullptr) {
        return;
    }
    std::memcpy(dst, src, bytes);
}

} // namespace cykive
