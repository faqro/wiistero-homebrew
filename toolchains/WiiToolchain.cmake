# Toolchain entry point for Nintendo Wii builds:
#   cmake -S . -B build-wii -DCMAKE_TOOLCHAIN_FILE=toolchains/WiiToolchain.cmake
include(${CMAKE_CURRENT_LIST_DIR}/devkitPPC.cmake)
