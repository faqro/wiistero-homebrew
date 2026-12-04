# CMake toolchain file for Nintendo 3DS homebrew (devkitPro / devkitARM + libctru).
#
#   export DEVKITPRO=/opt/devkitpro   (devkitPro pacman: 3ds-dev)
#   cmake -S . -B build-3ds -DCMAKE_TOOLCHAIN_FILE=toolchains/3DSToolchain.cmake
#
# From a game project that consumes Wiistero via FetchContent, pass the same toolchain file for the whole
# project; this file does not need to be edited. devkitPro's own 3DS.cmake toolchain (which also sets
# NINTENDO_3DS) works too.

if(NOT DEFINED ENV{DEVKITPRO})
    message(FATAL_ERROR "DEVKITPRO is not set. Install devkitPro (3ds-dev) and export DEVKITPRO.")
endif()
set(DEVKITPRO $ENV{DEVKITPRO})
set(DEVKITARM ${DEVKITPRO}/devkitARM)
set(CTRULIB ${DEVKITPRO}/libctru)
# CMAKE_EXECUTABLE_SUFFIX is not set yet while a toolchain file is read: derive the suffix from the host.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
    set(WIISTERO_HOST_EXE_SUFFIX ".exe")
else()
    set(WIISTERO_HOST_EXE_SUFFIX "")
endif()
if(NOT EXISTS ${DEVKITARM}/bin/arm-none-eabi-gcc${WIISTERO_HOST_EXE_SUFFIX})
    message(FATAL_ERROR "arm-none-eabi-gcc not found in ${DEVKITARM}/bin")
endif()

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR armv6k)
set(NINTENDO_3DS TRUE)

set(CMAKE_C_COMPILER   ${DEVKITARM}/bin/arm-none-eabi-gcc${WIISTERO_HOST_EXE_SUFFIX})
set(CMAKE_CXX_COMPILER ${DEVKITARM}/bin/arm-none-eabi-g++${WIISTERO_HOST_EXE_SUFFIX})
set(CMAKE_AR           ${DEVKITARM}/bin/arm-none-eabi-gcc-ar${WIISTERO_HOST_EXE_SUFFIX} CACHE FILEPATH "")
set(CMAKE_RANLIB       ${DEVKITARM}/bin/arm-none-eabi-gcc-ranlib${WIISTERO_HOST_EXE_SUFFIX} CACHE FILEPATH "")

set(CTR_ARCH_FLAGS "-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft")
set(CTR_COMMON_FLAGS "-mword-relocations -ffunction-sections -fdata-sections -D__3DS__")
set(CMAKE_C_FLAGS_INIT   "${CTR_ARCH_FLAGS} ${CTR_COMMON_FLAGS} -D_DEFAULT_SOURCE")
set(CMAKE_CXX_FLAGS_INIT "${CTR_ARCH_FLAGS} ${CTR_COMMON_FLAGS} -D_DEFAULT_SOURCE")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${CTR_ARCH_FLAGS} -specs=3dsx.specs -Wl,--gc-sections")

set(CMAKE_FIND_ROOT_PATH ${DEVKITARM} ${CTRULIB} ${DEVKITPRO}/portlibs/3ds)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

include_directories(SYSTEM ${CTRULIB}/include ${DEVKITPRO}/portlibs/3ds/include)
link_directories(${CTRULIB}/lib ${DEVKITPRO}/portlibs/3ds/lib)
