#pragma once

// The game version and build kind. CMake sets PV_VERSION and PV_DEV_BUILD
// (see PCVALLEY_VERSION and PCVALLEY_DEV_BUILD in CMakeLists.txt).

#ifndef PV_VERSION
#define PV_VERSION "0.0.0"
#endif
#ifndef PV_GAME_BUILD
#define PV_GAME_BUILD "0"
#endif
#ifndef PV_ENGINE_VERSION
#define PV_ENGINE_VERSION "0.0.0"
#endif
#ifndef PV_ENGINE_BUILD
#define PV_ENGINE_BUILD "0"
#endif
#ifndef PV_BUILD_DATE
#define PV_BUILD_DATE "unknown"
#endif

#ifdef PV_DEV_BUILD
#define PV_IS_DEV 1
#else
#define PV_IS_DEV 0
#endif

namespace pv {

inline constexpr const char* kVersion = PV_VERSION;
inline constexpr bool kDevBuild = PV_IS_DEV;

// The engine's own version and build, shown in Settings > About.
inline constexpr const char* kEngineVersion = PV_ENGINE_VERSION;
inline constexpr const char* kGameBuild = PV_GAME_BUILD;
inline constexpr const char* kEngineBuild = PV_ENGINE_BUILD;
inline constexpr const char* kBuildDate = PV_BUILD_DATE;

}  // namespace pv
