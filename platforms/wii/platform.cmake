# Nintendo Wii platform module (devkitPPC + libogc): see the core's cmake/wiistero_platform.cmake for the module contract.
# Toolchain: toolchains/WiiToolchain.cmake (sets WII and WIISTERO_WII_LIBRARIES).
include(${CMAKE_CURRENT_LIST_DIR}/../common/console.cmake)
set(WIISTERO_WII_DIR "${CMAKE_CURRENT_LIST_DIR}")

set(WIISTERO_PLATFORM_SOURCES
    ${WIISTERO_WII_DIR}/platform_wii.cpp
    ${WIISTERO_WII_DIR}/compat/wii_posix.c
    ${WIISTERO_CONSOLE_DIR}/console_mbedtls.cpp)
set(WIISTERO_PLATFORM_MBEDTLS_CONFIG ${WIISTERO_WII_DIR}/mbedtls_config.h)
# Replaces libdatachannel's std::thread::detach() calls, which leak or throw on libogc, and gives libjuice a CSPRNG.
wiistero_console_patch_command(WIISTERO_PLATFORM_LIBDATACHANNEL_PATCH DETACH)

function(wiistero_platform_prepare_dependencies)
    # libogc's struct sockaddr has sa_len, so usrsctp would build with HAVE_SA_LEN and copy addr->sa_len bytes of
    # the AF_CONN address that libdatachannel passes. struct sockaddr_conn has no length byte on this platform
    # (its first byte is the high byte of the family, 0 on a big-endian CPU), so the copy would be empty and
    # usrsctp_bind() would fail with EADDRNOTAVAIL. Pre-seeding the probe result makes usrsctp use sizeof().
    set(have_sa_len FALSE CACHE INTERNAL "usrsctp: ignore sa_len on libogc")
endfunction()

function(wiistero_platform_configure_dependencies)
    # libogc lacks a few POSIX pieces that libjuice and usrsctp use (see compat/ and ../common/compat).
    wiistero_console_configure_libdatachannel(wiistero_wii_compat SOURCES ${WIISTERO_WII_DIR}/compat/wii_compat.c)
    foreach(dep IN ITEMS datachannel datachannel-static)
        if(TARGET ${dep})
            target_compile_definitions(${dep} PRIVATE WIISTERO_DETACH_BY_JOIN=1)
            # libogc declares htonl() & co. only in <arpa/inet.h>; the patched call sites need DetachedThread
            target_compile_options(${dep} PRIVATE
                "SHELL:$<$<COMPILE_LANGUAGE:CXX>:-include arpa/inet.h>"
                "SHELL:$<$<COMPILE_LANGUAGE:CXX>:-include ${WIISTERO_CORE_DIR}/include/wiistero/spi/detached_thread.hpp>")
        endif()
    endforeach()
endfunction()

function(wiistero_platform_configure target)
    # newlib/libogc provide pthreads in libc.
    set(CMAKE_THREAD_LIBS_INIT "" PARENT_SCOPE)
    target_compile_definitions(${target} PUBLIC WIISTERO_PLATFORM_WII=1 WIISTERO_DETACH_BY_JOIN=1)
    # The module's sources include "common/console.h".
    target_include_directories(${target} PRIVATE ${WIISTERO_HOMEBREW_PLATFORMS_DIR})
    # Default-attribute threads (std::thread) get a bigger stack than libogc's 64 KiB (compat/wii_posix.c).
    target_link_options(${target} PUBLIC "LINKER:--wrap=pthread_create")
    target_link_libraries(${target} PUBLIC ${WIISTERO_WII_LIBRARIES})
    if(TARGET wiistero_wii_compat)
        # POSIX shims for libjuice/usrsctp. The emulated pipe() needs poll/read/write/close wrapped, and libogc must
        # come after it on the link line.
        target_link_libraries(wiistero_wii_compat PUBLIC ${WIISTERO_WII_LIBRARIES})
        target_link_libraries(${target} PUBLIC wiistero_wii_compat)
        target_link_options(${target} PUBLIC "LINKER:--wrap=poll,--wrap=read,--wrap=write,--wrap=close")
    endif()
endfunction()

# What a pre-built pack of this module carries (the core's cmake/WiisteroPack.cmake reads these).
set(WIISTERO_PLATFORM_PACK_TARGETS wiistero_wii_compat)
set(WIISTERO_PLATFORM_PACK_LINK_LIBRARIES ${WIISTERO_WII_LIBRARIES})
set(WIISTERO_PLATFORM_PACK_LINK_OPTIONS
    "LINKER:--wrap=pthread_create" "LINKER:--wrap=poll,--wrap=read,--wrap=write,--wrap=close")
set(WIISTERO_PLATFORM_PACK_COMPILE_DEFINITIONS WIISTERO_PLATFORM_WII=1 WIISTERO_DETACH_BY_JOIN=1)
