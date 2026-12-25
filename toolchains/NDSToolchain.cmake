# CMake toolchain file for Nintendo DS / DS Lite homebrew (devkitPro / devkitARM + calico + libnds + dswifi). EXPERIMENTAL.
#
#   export DEVKITPRO=/opt/devkitpro   (devkitPro pacman: nds-dev)
#   cmake -S . -B build-nds -DCMAKE_TOOLCHAIN_FILE=toolchains/NDSToolchain.cmake
#
# Wraps devkitPro's own NDS.cmake (ARM9 build, sets NINTENDO_DS and ARM9, and provides nds_create_rom()), so a game can
# use either file. DS code is ARM-mode by default; define NDS_ARCH_THUMB before the toolchain to build Thumb code.

if(NOT DEFINED ENV{DEVKITPRO})
    message(FATAL_ERROR "DEVKITPRO is not set. Install devkitPro (nds-dev) and export DEVKITPRO.")
endif()
set(DEVKITPRO $ENV{DEVKITPRO})
if(NOT EXISTS ${DEVKITPRO}/cmake/NDS.cmake)
    message(FATAL_ERROR "${DEVKITPRO}/cmake/NDS.cmake not found: install the devkitPro nds-dev group.")
endif()
set(WIISTERO_NDS TRUE)
include(${DEVKITPRO}/cmake/NDS.cmake)
