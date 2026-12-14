# CMake toolchain file for PlayStation Vita homebrew (VitaSDK).
#
#   export VITASDK=/usr/local/vitasdk      (Windows: set VITASDK=C:\vitasdk)
#   cmake -S . -B build-vita -DCMAKE_TOOLCHAIN_FILE=toolchains/VitaToolchain.cmake
#
# A thin wrapper around VitaSDK's own vita.toolchain.cmake (which sets VITA); from a game project that consumes Wiistero
# via FetchContent, pass either file for the whole project.

if(NOT DEFINED ENV{VITASDK})
    message(FATAL_ERROR "VITASDK is not set. Install VitaSDK (https://vitasdk.org) and export VITASDK.")
endif()
if(NOT EXISTS "$ENV{VITASDK}/share/vita.toolchain.cmake")
    message(FATAL_ERROR "$ENV{VITASDK}/share/vita.toolchain.cmake not found: VITASDK does not point at a VitaSDK install")
endif()
# VitaSDK's toolchain restricts find_package() to its sysroot; a Wiistero pack unpacked elsewhere (CMAKE_PREFIX_PATH) must stay findable.
if(NOT CMAKE_FIND_ROOT_PATH_MODE_PACKAGE)
    set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)
endif()
include("$ENV{VITASDK}/share/vita.toolchain.cmake")

# newlib hides the BSD types (u_int, u_long, ...) that usrsctp uses from strict -std=c99 builds unless this is defined.
string(APPEND CMAKE_C_FLAGS " -D_DEFAULT_SOURCE")
string(APPEND CMAKE_CXX_FLAGS " -D_DEFAULT_SOURCE")
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
