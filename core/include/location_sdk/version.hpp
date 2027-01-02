#pragma once

namespace location_sdk {

inline constexpr int kVersionMajor = 0;
inline constexpr int kVersionMinor = 3;
inline constexpr int kVersionPatch = 0;

const char* version_string() noexcept;

}  // namespace location_sdk