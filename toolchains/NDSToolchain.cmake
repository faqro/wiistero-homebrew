# CMake toolchain file for Nintendo DS / DS Lite homebrew (BlocksDS + libnds + dswifi). EXPERIMENTAL.
#
#   export WONDERFUL_TOOLCHAIN=/opt/wonderful   (and optionally BLOCKSDS=/opt/wonderful/thirdparty/blocksds/core)
#   cmake -S . -B build-nds -DCMAKE_TOOLCHAIN_FILE=toolchains/NDSToolchain.cmake
#
# Wraps BlocksDS's own BlocksDS.cmake (ARM9 build, sets NINTENDO_DS and ARM9, and provides nds_create_rom()), so a game
# can use either file. DS code defaults to Thumb mode for a much smaller ROM/RAM footprint (~30% smaller .text); pass
# -DNDS_ARCH_THUMB=OFF to build ARM code instead (platform.cmake keeps crypto libraries in -marm -O2 for speed).

if(NOT DEFINED NDS_ARCH_THUMB)
    set(NDS_ARCH_THUMB ON CACHE BOOL "Build Thumb code on ARM9 to minimize ROM and RAM footprint")
endif()

if(NOT DEFINED ENV{WONDERFUL_TOOLCHAIN})
    if(EXISTS "/opt/wonderful")
        set(ENV{WONDERFUL_TOOLCHAIN} "/opt/wonderful")
    else()
        message(FATAL_ERROR "WONDERFUL_TOOLCHAIN is not set. Install BlocksDS / Wonderful Toolchain and export WONDERFUL_TOOLCHAIN.")
    endif()
endif()
if(DEFINED ENV{BLOCKSDS} AND EXISTS "$ENV{BLOCKSDS}/cmake/BlocksDS.cmake")
    set(BLOCKSDS "$ENV{BLOCKSDS}")
elseif(EXISTS "/opt/blocksds/core/cmake/BlocksDS.cmake")
    set(BLOCKSDS "/opt/blocksds/core")
elseif(EXISTS "$ENV{WONDERFUL_TOOLCHAIN}/thirdparty/blocksds/core/cmake/BlocksDS.cmake")
    set(BLOCKSDS "$ENV{WONDERFUL_TOOLCHAIN}/thirdparty/blocksds/core")
else()
    message(FATAL_ERROR "BlocksDS.cmake not found: set BLOCKSDS or install BlocksDS under WONDERFUL_TOOLCHAIN.")
endif()
set(WIISTERO_NDS TRUE)
include(${BLOCKSDS}/cmake/BlocksDS.cmake)
