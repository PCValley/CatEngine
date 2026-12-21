# CatEngine: the engine library. The game (the parent project) builds its executable against it, and
# another game can do the same by adding this folder with add_subdirectory().
#
# The engine reads these from its parent project, when they are set there:
#   PV_VERSION, PV_GAME_BUILD, PV_DEV_BUILD, PV_BUILD_DATE   (the game's version, build and date)
#   PV_GAME_NAME, PV_GAME_LOGO, PV_SAVE_FOLDER               (what the game is called and where it saves)
# Its own version and build number are set here.
cmake_minimum_required(VERSION 3.16)

set(CATENGINE_VERSION "0.1.0")

# The engine's build number: the number of commits that touched the engine folder.
execute_process(COMMAND git rev-list --count HEAD -- .
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} OUTPUT_VARIABLE PV_ENGINE_BUILD
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT PV_ENGINE_BUILD)
    set(PV_ENGINE_BUILD "0")
endif()

# The PS4 (experimental) is built with the OpenOrbis toolchain, through cmake/ps4-openorbis.cmake, which sets
# CATENGINE_PS4. It has its own screen, controller and sound, and none of the desktop libraries.
#
# macOS has its own window and the engine's own PNG reader. A library from Homebrew would have to be on every player's
# Mac too.
# Android is built with the NDK's own toolchain file. Its screen, controllers and sound are all in the NDK.
if(NOT APPLE AND NOT CATENGINE_PS4 AND NOT ANDROID)
    find_package(X11)
    find_package(PNG)
endif()

# Sound goes through PulseAudio when its client library is installed. Windows uses its own audio
# API, so it needs nothing extra.
if(NOT CATENGINE_PS4 AND NOT ANDROID)
    find_package(PkgConfig QUIET)
endif()
if(PKG_CONFIG_FOUND)
    pkg_check_modules(PULSE QUIET libpulse-simple)
endif()

# Wayland is optional. Without it the engine uses X11 only.
if(PKG_CONFIG_FOUND)
    pkg_check_modules(WAYLAND_CLIENT QUIET wayland-client)
    pkg_check_modules(XKBCOMMON QUIET xkbcommon)
endif()
if(NOT CATENGINE_PS4 AND NOT ANDROID)
    find_program(WAYLAND_SCANNER wayland-scanner)
endif()

add_library(catengine STATIC
    src/core/Achievements.cpp
    src/core/CrashTrace.cpp
    src/core/GameInfo.cpp
    src/core/Settings.cpp
    src/core/Engine.cpp
    src/render/Canvas.cpp
    src/render/Art.cpp
    src/render/EngineLogo.cpp
    src/render/Png.cpp
    src/render/PngDecode.cpp
    src/render/RegionMap.cpp
    src/platform/Headless.cpp
    src/platform/Platform.cpp
    src/platform/Wayland.cpp
    src/platform/Win32.cpp
    src/platform/Gamepad.cpp
    src/platform/Ps4.cpp
    src/platform/Android.cpp
    src/platform/Touch.cpp
    src/audio/Audio.cpp
    src/audio/AudioOutput.cpp
    src/script/VaLang.cpp
    src/script/Host.cpp
    src/net/Web.cpp
)
target_include_directories(catengine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(catengine PUBLIC PV_ENGINE_VERSION="${CATENGINE_VERSION}" PV_ENGINE_BUILD="${PV_ENGINE_BUILD}")
if(MSVC)
    target_compile_options(catengine PRIVATE /W4)
else()
    target_compile_options(catengine PRIVATE -Wall -Wextra)
endif()

# Windows builds have one window system, built in (gdi32).
if(WIN32)
    target_link_libraries(catengine PRIVATE gdi32 xinput1_4 winmm)
endif()

# Debug builds print a stack trace to the terminal when the program crashes. The trace is POSIX-only.
if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND NOT WIN32 AND NOT CATENGINE_PS4 AND NOT ANDROID)
    target_compile_definitions(catengine PRIVATE PV_DEBUG_TRACE=1)
endif()

if(PULSE_FOUND)
    target_link_libraries(catengine PRIVATE ${PULSE_LIBRARIES})
    target_include_directories(catengine PRIVATE ${PULSE_INCLUDE_DIRS})
    target_compile_definitions(catengine PRIVATE PV_HAVE_PULSE=1)
endif()

if(PNG_FOUND)
    target_link_libraries(catengine PRIVATE PNG::PNG)
    target_compile_definitions(catengine PRIVATE PV_HAVE_PNG=1)
else()
    message(STATUS "CatEngine: using the built-in PNG reader")
endif()

# The Wayland protocol code is generated from the xdg-shell description in protocols/.
if(WAYLAND_CLIENT_FOUND AND XKBCOMMON_FOUND AND WAYLAND_SCANNER)
    set(CATENGINE_WL_DIR "${CMAKE_CURRENT_BINARY_DIR}/wayland")
    set(CATENGINE_XDG_XML "${CMAKE_CURRENT_SOURCE_DIR}/protocols/xdg-shell.xml")
    file(MAKE_DIRECTORY "${CATENGINE_WL_DIR}")
    add_custom_command(
        OUTPUT "${CATENGINE_WL_DIR}/xdg-shell-client-protocol.h" "${CATENGINE_WL_DIR}/xdg-shell-protocol.c"
        COMMAND ${WAYLAND_SCANNER} client-header "${CATENGINE_XDG_XML}" "${CATENGINE_WL_DIR}/xdg-shell-client-protocol.h"
        COMMAND ${WAYLAND_SCANNER} private-code "${CATENGINE_XDG_XML}" "${CATENGINE_WL_DIR}/xdg-shell-protocol.c"
        DEPENDS "${CATENGINE_XDG_XML}"
        COMMENT "Generating Wayland xdg-shell protocol code")
    target_sources(catengine PRIVATE "${CATENGINE_WL_DIR}/xdg-shell-protocol.c")
    target_include_directories(catengine PRIVATE "${CATENGINE_WL_DIR}" ${WAYLAND_CLIENT_INCLUDE_DIRS} ${XKBCOMMON_INCLUDE_DIRS})
    target_link_libraries(catengine PRIVATE ${WAYLAND_CLIENT_LIBRARIES} ${XKBCOMMON_LIBRARIES})
    target_compile_definitions(catengine PRIVATE PV_HAVE_WAYLAND=1)
    message(STATUS "CatEngine: Wayland support on")
else()
    message(STATUS "CatEngine: Wayland support off (needs wayland-client, xkbcommon and wayland-scanner)")
endif()

# macOS has its own window (Cocoa) and sound (Core Audio), so the X11 files are left out there.
if(CATENGINE_PS4)
    target_sources(catengine PRIVATE src/platform/NoX11.cpp)
    target_compile_definitions(catengine PUBLIC PV_PS4=1)
    target_link_libraries(catengine PUBLIC SceVideoOut SceAudioOut ScePad SceUserService SceSysmodule SceNet SceSsl SceHttp)
    message(STATUS "CatEngine: PS4 screen, controller and sound (OpenOrbis)")
elseif(ANDROID)
    # The NDK's glue runs the game on a thread of its own, with a 1 MB stack. Scripts that call each other deeply need
    # more, so a copy of the glue asks for 16 MB.
    set(CATENGINE_GLUE "${ANDROID_NDK}/sources/android/native_app_glue")
    file(READ "${CATENGINE_GLUE}/android_native_app_glue.c" CATENGINE_GLUE_CODE)
    string(REPLACE "pthread_attr_init(&attr);" "pthread_attr_init(&attr); pthread_attr_setstacksize(&attr, 16 << 20);"
        CATENGINE_GLUE_BIG "${CATENGINE_GLUE_CODE}")
    if(CATENGINE_GLUE_BIG STREQUAL CATENGINE_GLUE_CODE)
        message(FATAL_ERROR "CatEngine: this NDK's native_app_glue has changed, so its stack can't be made bigger")
    endif()
    file(CONFIGURE OUTPUT android_native_app_glue.c CONTENT "${CATENGINE_GLUE_BIG}" @ONLY)
    target_sources(catengine PRIVATE src/platform/NoX11.cpp "${CMAKE_CURRENT_BINARY_DIR}/android_native_app_glue.c")
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/android_native_app_glue.c" PROPERTIES
        COMPILE_FLAGS -Wno-unused-parameter)
    target_include_directories(catengine PUBLIC "${CATENGINE_GLUE}")
    # Android looks for this function by name, and nothing else calls it.
    target_link_options(catengine PUBLIC -u ANativeActivity_onCreate)
    target_link_libraries(catengine PUBLIC android log aaudio)
    message(STATUS "CatEngine: Android screen, controllers and sound")
elseif(APPLE)
    target_sources(catengine PRIVATE src/platform/Cocoa.mm src/platform/GamepadMac.mm src/platform/NoX11.cpp)
    set_source_files_properties(src/platform/Cocoa.mm src/platform/GamepadMac.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_link_libraries(catengine PRIVATE "-framework Cocoa" "-framework QuartzCore" "-framework AudioToolbox"
        "-framework GameController")
    message(STATUS "CatEngine: macOS window, Core Audio and Game Controller")
elseif(X11_FOUND)
    target_sources(catengine PRIVATE src/platform/X11.cpp)
    target_include_directories(catengine PRIVATE ${X11_INCLUDE_DIR})
    target_link_libraries(catengine PRIVATE ${X11_LIBRARIES})
    target_compile_definitions(catengine PRIVATE PV_HAVE_X11=1)
else()
    message(WARNING "X11 not found: only --headless mode will work")
    target_sources(catengine PRIVATE src/platform/NoX11.cpp)
endif()

message(STATUS "CatEngine ${CATENGINE_VERSION}, build ${PV_ENGINE_BUILD}")
