cmake_minimum_required(VERSION 3.21)

# Release version: <trystero-version><stage><N>[-p<K>] (see docs/reference/versioning.md in the core repository).
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" WIISTERO_HOMEBREW_VERSION_STRING LIMIT_COUNT 1)
string(STRIP "${WIISTERO_HOMEBREW_VERSION_STRING}" WIISTERO_HOMEBREW_VERSION_STRING)
if(NOT WIISTERO_HOMEBREW_VERSION_STRING MATCHES "^([0-9]+\\.[0-9]+\\.[0-9]+)(a|b|rc|r)[0-9]+(-p[0-9]+)?$")
    message(FATAL_ERROR "VERSION: '${WIISTERO_HOMEBREW_VERSION_STRING}' is not <trystero-version><stage><N>[-p<K>]")
endif()
project(wiistero_homebrew VERSION ${CMAKE_MATCH_1} LANGUAGES C CXX
        DESCRIPTION "Wiistero platform modules for devkitPro homebrew consoles (Nintendo Wii, 3DS and Wii U, Sony PlayStation Vita)")

set(WIISTERO_HOMEBREW_IS_TOP_LEVEL OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(WIISTERO_HOMEBREW_IS_TOP_LEVEL ON)
endif()

# Which console: from the toolchain file (toolchains/WiiToolchain.cmake sets WII, toolchains/3DSToolchain.cmake and
# devkitPro's own 3DS.cmake set NINTENDO_3DS, toolchains/WiiUToolchain.cmake and devkitPro's WiiU.cmake set WIIU,
# toolchains/VitaToolchain.cmake and VitaSDK's own vita.toolchain.cmake set VITA),
# or forced with -DWIISTERO_HOMEBREW_PLATFORM=wii|3ds|wiiu|vita.
set(WIISTERO_HOMEBREW_PLATFORM "" CACHE STRING "Platform module to build: wii, 3ds, wiiu or vita (default: from the toolchain)")
if(NOT WIISTERO_HOMEBREW_PLATFORM)
    if(WIIU OR NINTENDO_WIIU)
        set(WIISTERO_HOMEBREW_PLATFORM "wiiu")
    elseif(WII OR NINTENDO_WII)
        set(WIISTERO_HOMEBREW_PLATFORM "wii")
    elseif(NINTENDO_3DS)
        set(WIISTERO_HOMEBREW_PLATFORM "3ds")
    elseif(NINTENDO_DS)
        set(WIISTERO_HOMEBREW_PLATFORM "nds")
    elseif(VITA)
        set(WIISTERO_HOMEBREW_PLATFORM "vita")
    else()
        message(FATAL_ERROR "wiistero-homebrew builds for a console. Configure with "
                            "-DCMAKE_TOOLCHAIN_FILE=<wiistero-homebrew>/toolchains/WiiToolchain.cmake, "
                            "3DSToolchain.cmake, WiiUToolchain.cmake or VitaToolchain.cmake (docs/getting-started/installation.md in the core repository).")
    endif()
endif()
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/platforms/${WIISTERO_HOMEBREW_PLATFORM}/platform.cmake")
    message(FATAL_ERROR "Unknown platform '${WIISTERO_HOMEBREW_PLATFORM}': expected wii, 3ds, wiiu or vita")
endif()

# The core builds with one of our modules. WIISTERO_PLATFORM stays the name the core reports ("wii", "3ds").
set(WIISTERO_HOMEBREW_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(WIISTERO_HOMEBREW_PLATFORMS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/platforms")
set(WIISTERO_PLATFORM "${WIISTERO_HOMEBREW_PLATFORM}" CACHE STRING "" FORCE)
set(WIISTERO_PLATFORM_MODULE_DIR "${WIISTERO_HOMEBREW_PLATFORMS_DIR}/${WIISTERO_HOMEBREW_PLATFORM}" CACHE PATH "" FORCE)

# Console builds run on the console: no host tests, tools or rehearsal agent in the core part of the build.
set(WIISTERO_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(WIISTERO_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(WIISTERO_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(WIISTERO_BUILD_HARDWARE_TEST OFF CACHE BOOL "" FORCE)

include(cmake/WiisteroCore.cmake)
wiistero_homebrew_add_core()

option(WIISTERO_HOMEBREW_BUILD_EXAMPLES "Build the console examples" ${WIISTERO_HOMEBREW_IS_TOP_LEVEL})
option(WIISTERO_HOMEBREW_BUILD_HARDWARE_TEST "Build the console hardware test app" ${WIISTERO_HOMEBREW_IS_TOP_LEVEL})

if(WIISTERO_HOMEBREW_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
if(WIISTERO_HOMEBREW_BUILD_HARDWARE_TEST)
    add_subdirectory(tests/hardware)
endif()
