# CMake toolchain file for Nintendo Wii homebrew (devkitPro / devkitPPC + libogc).
#
#   export DEVKITPRO=/opt/devkitpro   (devkitPro pacman: wii-dev)
#   cmake -S . -B build-wii -DCMAKE_TOOLCHAIN_FILE=toolchains/WiiToolchain.cmake
#
# From a game project that consumes Wiistero via FetchContent, pass the same toolchain file for the whole
# project; this file does not need to be edited.

if(NOT DEFINED ENV{DEVKITPRO})
    message(FATAL_ERROR "DEVKITPRO is not set. Install devkitPro (wii-dev) and export DEVKITPRO.")
endif()
set(DEVKITPRO $ENV{DEVKITPRO})
set(DEVKITPPC ${DEVKITPRO}/devkitPPC)
# CMAKE_EXECUTABLE_SUFFIX is not set yet while a toolchain file is read: derive the suffix from the host.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
    set(WIISTERO_HOST_EXE_SUFFIX ".exe")
else()
    set(WIISTERO_HOST_EXE_SUFFIX "")
endif()
if(NOT EXISTS ${DEVKITPPC}/bin/powerpc-eabi-gcc${WIISTERO_HOST_EXE_SUFFIX})
    message(FATAL_ERROR "powerpc-eabi-gcc not found in ${DEVKITPPC}/bin")
endif()

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR powerpc)
set(WII TRUE)

set(CMAKE_C_COMPILER   ${DEVKITPPC}/bin/powerpc-eabi-gcc${WIISTERO_HOST_EXE_SUFFIX})
set(CMAKE_CXX_COMPILER ${DEVKITPPC}/bin/powerpc-eabi-g++${WIISTERO_HOST_EXE_SUFFIX})
set(CMAKE_AR           ${DEVKITPPC}/bin/powerpc-eabi-gcc-ar${WIISTERO_HOST_EXE_SUFFIX} CACHE FILEPATH "")
set(CMAKE_RANLIB       ${DEVKITPPC}/bin/powerpc-eabi-gcc-ranlib${WIISTERO_HOST_EXE_SUFFIX} CACHE FILEPATH "")

set(WII_ARCH_FLAGS "-DGEKKO -mrvl -mcpu=750 -meabi -mhard-float")
# platforms/common/compat adds the few POSIX headers libogc lacks (sys/uio.h, ifaddrs.h) for libjuice/usrsctp.
set(WII_COMPAT_DIR ${CMAKE_CURRENT_LIST_DIR}/../platforms/common/compat/include)
set(WII_COMPAT_FLAGS "-isystem ${WII_COMPAT_DIR} -D_DEFAULT_SOURCE")
set(CMAKE_C_FLAGS_INIT   "${WII_ARCH_FLAGS} ${WII_COMPAT_FLAGS} -ffunction-sections -fdata-sections")
set(CMAKE_CXX_FLAGS_INIT "${WII_ARCH_FLAGS} ${WII_COMPAT_FLAGS} -ffunction-sections -fdata-sections")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-mrvl -mcpu=750 -meabi -mhard-float -Wl,--gc-sections")

set(CMAKE_FIND_ROOT_PATH ${DEVKITPPC} ${DEVKITPRO}/libogc ${DEVKITPRO}/portlibs/ppc ${DEVKITPRO}/portlibs/wii)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

include_directories(SYSTEM ${DEVKITPRO}/libogc/include ${DEVKITPRO}/portlibs/ppc/include)
link_directories(${DEVKITPRO}/libogc/lib/wii ${DEVKITPRO}/portlibs/ppc/lib)

# libogc networking needs the IOS stack plus pthreads from newlib/libogc.
set(WIISTERO_WII_LIBRARIES ogc m CACHE STRING "Wii system libraries")
