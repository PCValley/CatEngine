#pragma once

// The game version and build kind. CMake sets PV_VERSION and PV_DEV_BUILD
// (see PCVALLEY_VERSION and PCVALLEY_DEV_BUILD in CMakeLists.txt).

#ifndef PV_VERSION
#define PV_VERSION "0.0.0"
#endif

#ifdef PV_DEV_BUILD
#define PV_IS_DEV 1
#else
#define PV_IS_DEV 0
#endif

namespace pv {

inline constexpr const char* kVersion = PV_VERSION;
inline constexpr bool kDevBuild = PV_IS_DEV;

}  // namespace pv
