# Wiistero Arena: a small multiplayer game that runs on the Nintendo DS / DS Lite (a .nds ROM) and on Windows, and plays
# across the two over WebRTC (Wiistero).
#
#   DS:       built with the rest of wiistero-homebrew (examples/CMakeLists.txt): configure the repository with
#             toolchains/NDSToolchain.cmake, build, and find wiistero_arena.nds in <build>/examples/arena/
#   Windows:  cmake -S examples/arena -B build-arena -G Ninja -DWIISTERO_CORE_DIR=<path to the wiistero core checkout>
#             cmake --build build-arena            (produces arena.exe; builds Wiistero and its dependencies first)
#
# See docs/platforms/nds.md in the core repository.
cmake_minimum_required(VERSION 3.21)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(wiistero_arena LANGUAGES C CXX)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT TARGET wiistero)
    set(WIISTERO_CORE_DIR "" CACHE PATH "Wiistero core checkout (for a standalone Windows build)")
    if(NOT WIISTERO_CORE_DIR)
        message(FATAL_ERROR "Pass -DWIISTERO_CORE_DIR=<wiistero core checkout> (or build through the wiistero-homebrew top level for the DS)")
    endif()
    add_subdirectory(${WIISTERO_CORE_DIR} ${CMAKE_BINARY_DIR}/wiistero-core)
endif()

set(WIISTERO_ARENA_TURN_URL "$ENV{WIISTERO_ARENA_TURN_URL}" CACHE STRING
    "Optional HTTP/HTTPS endpoint returning WebRTC iceServers JSON for TURN credentials (empty = disabled)")

if(NINTENDO_DS)
    add_executable(wiistero_arena main_nds.cpp)
    target_link_libraries(wiistero_arena PRIVATE wiistero fat dswifi9)
    target_compile_options(wiistero_arena PRIVATE -Wall -Wextra -O2)
    if(WIISTERO_ARENA_TURN_URL)
        target_compile_definitions(wiistero_arena PRIVATE "ARENA_TURN_URL=\"${WIISTERO_ARENA_TURN_URL}\"")
    endif()
    nds_create_rom(wiistero_arena NAME "Wiistero Arena" SUBTITLE1 "Experimental DS multiplayer demo"
                   SUBTITLE2 "github.com/faqro/wiistero")
    # The same game for testing in melonDS: connects straight to melonDS' emulated access point (melonAP).
    add_executable(wiistero_arena_emu main_nds.cpp)
    target_link_libraries(wiistero_arena_emu PRIVATE wiistero fat dswifi9)
    target_compile_options(wiistero_arena_emu PRIVATE -Wall -Wextra -O2)
    target_compile_definitions(wiistero_arena_emu PRIVATE WIISTERO_EMULATOR_AP=1)
    if(WIISTERO_ARENA_TURN_URL)
        target_compile_definitions(wiistero_arena_emu PRIVATE "ARENA_TURN_URL=\"${WIISTERO_ARENA_TURN_URL}\"")
    endif()
    nds_create_rom(wiistero_arena_emu NAME "Arena (melonDS)" SUBTITLE1 "Emulator test build"
                   SUBTITLE2 "github.com/faqro/wiistero")
elseif(WIN32)
    add_executable(arena main_desktop.cpp)
    target_link_libraries(arena PRIVATE wiistero psapi)
    if(WIISTERO_ARENA_TURN_URL)
        target_compile_definitions(arena PRIVATE "ARENA_TURN_URL=\"${WIISTERO_ARENA_TURN_URL}\"")
    endif()
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(arena PRIVATE -Wall -Wextra)
    endif()
else()
    message(STATUS "Wiistero Arena builds for the Nintendo DS or Windows only")
endif()
