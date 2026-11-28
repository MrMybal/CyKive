#pragma once

#include <cstdint>

namespace cykive {

inline constexpr uint32_t kVersionMajor = 0;
inline constexpr uint32_t kVersionMinor = 1;
inline constexpr uint32_t kVersionPatch = 0;
inline constexpr uint8_t kWireFormatVersion = 1;

struct LibraryVersion {
    uint32_t major = kVersionMajor;
    uint32_t minor = kVersionMinor;
    uint32_t patch = kVersionPatch;
};

[[nodiscard]] constexpr LibraryVersion libraryVersion() noexcept {
    return LibraryVersion{kVersionMajor, kVersionMinor, kVersionPatch};
}

} // namespace cykive
