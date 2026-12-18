# CMake toolchain file for the PS4 (experimental), with the OpenOrbis PS4 toolchain:
#   https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain
#
# Set OO_PS4_TOOLCHAIN to the toolchain's folder, then configure with
#   cmake -S . -B build-ps4 -DCMAKE_TOOLCHAIN_FILE=engine/cmake/ps4-openorbis.cmake
# The result is an ELF file. The toolchain's create-fself turns it into eboot.bin, and its PkgTool packs that into a
# .pkg. PCValley's tools/package-ps4.sh does all of this.
#
# Compiling needs clang and ld.lld from the system (any recent version). They are found on PATH, or set
# OO_PS4_CLANG, OO_PS4_CLANGXX and OO_PS4_LLD.

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
# The engine's build file reads this.
set(CATENGINE_PS4 ON)

if(NOT DEFINED ENV{OO_PS4_TOOLCHAIN})
    message(FATAL_ERROR "Set OO_PS4_TOOLCHAIN to the folder of the OpenOrbis PS4 toolchain.")
endif()
file(TO_CMAKE_PATH "$ENV{OO_PS4_TOOLCHAIN}" OO_PS4_TOOLCHAIN)

set(_oo_clang clang)
set(_oo_clangxx clang++)
set(_oo_lld ld.lld)
if(DEFINED ENV{OO_PS4_CLANG})
    set(_oo_clang "$ENV{OO_PS4_CLANG}")
endif()
if(DEFINED ENV{OO_PS4_CLANGXX})
    set(_oo_clangxx "$ENV{OO_PS4_CLANGXX}")
endif()
if(DEFINED ENV{OO_PS4_LLD})
    set(_oo_lld "$ENV{OO_PS4_LLD}")
endif()
find_program(OO_PS4_LLD_PATH ${_oo_lld} REQUIRED)

set(CMAKE_C_COMPILER ${_oo_clang})
set(CMAKE_CXX_COMPILER ${_oo_clangxx})
set(CMAKE_C_COMPILER_TARGET x86_64-pc-freebsd12-elf)
set(CMAKE_CXX_COMPILER_TARGET x86_64-pc-freebsd12-elf)

# The toolchain's own C and C++ libraries, never the system's. libc++ comes first: its headers wrap the C ones.
# _GNU_SOURCE: the C library (musl) hides its POSIX parts in strict C++17 mode, and libc++ needs them.
set(_oo_flags "-D_GNU_SOURCE -fPIC -funwind-tables -isysroot ${OO_PS4_TOOLCHAIN} -isystem ${OO_PS4_TOOLCHAIN}/include")
set(CMAKE_C_FLAGS_INIT "${_oo_flags}")
set(CMAKE_CXX_FLAGS_INIT "-nostdinc++ -isystem ${OO_PS4_TOOLCHAIN}/include/c++/v1 ${_oo_flags}")

# Linking is done by ld.lld directly, with the toolchain's linker script and start-up code. The system libraries come
# last: the C library, the kernel, and libc++.
set(CMAKE_CXX_LINK_EXECUTABLE
    "${OO_PS4_LLD_PATH} -m elf_x86_64 -pie --script ${OO_PS4_TOOLCHAIN}/link.x --eh-frame-hdr <OBJECTS> -o <TARGET> -L${OO_PS4_TOOLCHAIN}/lib <LINK_LIBRARIES> -lc -lkernel -lc++ ${OO_PS4_TOOLCHAIN}/lib/crt1.o")
set(CMAKE_C_LINK_EXECUTABLE "${CMAKE_CXX_LINK_EXECUTABLE}")

# CMake's compiler checks build a library, so they don't need the linker above.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

# Libraries and headers are looked for in the toolchain only, so nothing from this computer gets in.
set(CMAKE_FIND_ROOT_PATH ${OO_PS4_TOOLCHAIN})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
