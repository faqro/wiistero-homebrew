# Nintendo Wii U platform module (devkitPPC + WUT): see the core's cmake/wiistero_platform.cmake for the module contract.
# Toolchain: toolchains/WiiUToolchain.cmake (sets WIIU and WIISTERO_WIIU_LIBRARIES); devkitPro's own WiiU.cmake works as well.
include(${CMAKE_CURRENT_LIST_DIR}/../common/console.cmake)
set(WIISTERO_WIIU_DIR "${CMAKE_CURRENT_LIST_DIR}")
# RPX executables are relocated by the loader from the ELF's relocations (wut.specs links with --emit-relocs):
# position-independent code only costs size and speed, and would switch thread_local to the dynamic TLS model.
set(WIISTERO_PLATFORM_PIC OFF)

set(WIISTERO_PLATFORM_SOURCES
    ${WIISTERO_WIIU_DIR}/platform_wiiu.cpp
    ${WIISTERO_WIIU_DIR}/compat/wiiu_threads.c
    ${WIISTERO_CONSOLE_DIR}/console_mbedtls.cpp)
set(WIISTERO_PLATFORM_MBEDTLS_CONFIG ${WIISTERO_WIIU_DIR}/mbedtls_config.h)
# WUT frees detached threads itself, so only libjuice's random source and libdatachannel's thread_local random
# engine (patches/libdatachannel_tls.cmake: elf2rpl cannot convert thread-local relocations) need patching.
wiistero_console_patch_command(WIISTERO_PLATFORM_LIBDATACHANNEL_PATCH)
list(APPEND WIISTERO_PLATFORM_LIBDATACHANNEL_PATCH
    COMMAND ${CMAKE_COMMAND} -DDC_DIR=<SOURCE_DIR> -P ${WIISTERO_WIIU_DIR}/patches/libdatachannel_tls.cmake)

# Build-time tuning (empty = built-in default; see compat/wiiu_threads.c).
set(WIISTERO_WIIU_THREAD_STACK_SIZE "" CACHE STRING "Wii U: default stack size in bytes of worker threads (default 524288)")

function(wiistero_platform_prepare_dependencies)
    # Headers WUT lacks for libjuice/usrsctp/libdatachannel: the shared POSIX ones (sys/uio.h, ifaddrs.h, ...) and the
    # IPv6 types (netinet/in.h and sys/socket.h wrappers, which must be found before WUT's own headers). Passed as -I
    # flags, which GCC searches before the SDK's -isystem directories and which reach CMake's try_compile checks too.
    foreach(lang IN ITEMS C CXX)
        set(flags "${CMAKE_${lang}_FLAGS} -I${WIISTERO_WIIU_DIR}/compat/include -I${WIISTERO_CONSOLE_DIR}/compat/include")
        # See toolchains/WiiUToolchain.cmake: no conditional trap instructions (Cemu hangs on them). Repeated here for
        # devkitPro's own WiiU.cmake toolchain.
        if(NOT flags MATCHES "-fno-if-conversion")
            string(APPEND flags " -fno-if-conversion")
        endif()
        set(CMAKE_${lang}_FLAGS "${flags}" PARENT_SCOPE)
    endforeach()
    # usrsctp builds its IPv6 paths by default; nsysnet is IPv4 only.
    set(sctp_inet6 OFF CACHE BOOL "" FORCE)
endfunction()

function(wiistero_platform_configure_dependencies)
    # WUT lacks a few POSIX pieces that libjuice and usrsctp use (see compat/ and ../common/compat).
    wiistero_console_configure_libdatachannel(wiistero_wiiu_compat SOURCES ${WIISTERO_WIIU_DIR}/compat/wiiu_compat.c)
    # libdatachannel forces position-independent code on, which makes its thread_local variables use the dynamic TLS model.
    foreach(dep IN ITEMS datachannel datachannel-static juice juice-static usrsctp)
        if(TARGET ${dep})
            set_target_properties(${dep} PROPERTIES POSITION_INDEPENDENT_CODE OFF)
        endif()
    endforeach()
    # Socket constants, the cmsg API and byte-order functions that WUT's headers lack.
    if(TARGET usrsctp)
        target_compile_options(usrsctp PRIVATE "SHELL:-include ${WIISTERO_WIIU_DIR}/compat/wiiu_extras.h")
    endif()
    foreach(dep IN ITEMS datachannel datachannel-static)
        if(TARGET ${dep})
            target_compile_options(${dep} PRIVATE
                "SHELL:$<$<COMPILE_LANGUAGE:CXX>:-include ${WIISTERO_WIIU_DIR}/compat/wiiu_extras.h>")
        endif()
    endforeach()
endfunction()

# Symbols the platform shims replace at link time (libjuice/usrsctp/libdatachannel then run on the shims).
set(WIISTERO_WIIU_WRAPPED poll read write close fcntl socket getaddrinfo freeaddrinfo getnameinfo)
string(REPLACE ";" ",--wrap=" WIISTERO_WIIU_WRAP_LIST "${WIISTERO_WIIU_WRAPPED}")

function(wiistero_platform_configure target)
    target_compile_definitions(${target} PUBLIC WIISTERO_PLATFORM_WIIU=1)
    # The module's sources include "common/console.h".
    target_include_directories(${target} PRIVATE ${WIISTERO_HOMEBREW_PLATFORMS_DIR})
    if(NOT "${WIISTERO_WIIU_THREAD_STACK_SIZE}" STREQUAL "")
        set_property(SOURCE ${WIISTERO_WIIU_DIR}/compat/wiiu_threads.c
                     APPEND PROPERTY COMPILE_DEFINITIONS WIISTERO_WIIU_THREAD_STACK_SIZE=${WIISTERO_WIIU_THREAD_STACK_SIZE})
    endif()
    # Worker threads (std::thread) get a bigger stack than WUT's 128 KiB (compat/wiiu_threads.c). -u makes the hook part of
    # every link: newlib's reference to __syscall_thread_create is weak, so --wrap alone would turn it into a null
    # reference (pthread_create() then fails with ENOSYS) in a program that never calls into the platform layer.
    target_link_options(${target} PUBLIC "LINKER:--wrap=__syscall_thread_create" "LINKER:-u,__wrap___syscall_thread_create")
    target_link_libraries(${target} PUBLIC ${WIISTERO_WIIU_LIBRARIES})
    if(TARGET wiistero_wiiu_compat)
        # POSIX shims for libjuice/usrsctp. The emulated pipe() needs poll/read/write/close/fcntl wrapped, and WUT must
        # come after it on the link line.
        target_link_libraries(wiistero_wiiu_compat PUBLIC ${WIISTERO_WIIU_LIBRARIES})
        target_link_libraries(${target} PUBLIC wiistero_wiiu_compat)
        target_link_options(${target} PUBLIC "LINKER:--wrap=${WIISTERO_WIIU_WRAP_LIST}")
    endif()
endfunction()

# What a pre-built pack of this module carries (the core's cmake/WiisteroPack.cmake reads these).
set(WIISTERO_PLATFORM_PACK_TARGETS wiistero_wiiu_compat)
set(WIISTERO_PLATFORM_PACK_LINK_LIBRARIES ${WIISTERO_WIIU_LIBRARIES})
set(WIISTERO_PLATFORM_PACK_LINK_OPTIONS
    "LINKER:--wrap=__syscall_thread_create" "LINKER:-u,__wrap___syscall_thread_create"
    "LINKER:--wrap=${WIISTERO_WIIU_WRAP_LIST}")
set(WIISTERO_PLATFORM_PACK_COMPILE_DEFINITIONS WIISTERO_PLATFORM_WIIU=1)

# Wii U executables: devkitPro's elf2rpl turns the linked ELF into an .rpx, and wuhbtool wraps that into a .wuhb bundle
# (the format Aroma's launcher and Cemu load). Used by the examples and the hardware test app of this repository, and
# available to games that include this module.
#   wiistero_wiiu_package(<executable target> [NAME <title>] [SHORTNAME <short title>] [AUTHOR <author>]
#                         [CONTENT <dir>] [OUTPUT_NAME <base name>])
function(wiistero_wiiu_package target)
    cmake_parse_arguments(ARG "" "NAME;SHORTNAME;AUTHOR;CONTENT;OUTPUT_NAME" "" ${ARGN})
    find_program(WIISTERO_ELF2RPL elf2rpl HINTS $ENV{DEVKITPRO}/tools/bin)
    find_program(WIISTERO_WUHBTOOL wuhbtool HINTS $ENV{DEVKITPRO}/tools/bin)
    if(NOT ARG_OUTPUT_NAME)
        set(ARG_OUTPUT_NAME ${target})
    endif()
    if(NOT WIISTERO_ELF2RPL)
        message(WARNING "elf2rpl not found (devkitPro pacman: wut-tools): ${target} stays an ELF")
        return()
    endif()
    set(rpx ${CMAKE_CURRENT_BINARY_DIR}/${ARG_OUTPUT_NAME}.rpx)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${WIISTERO_ELF2RPL} $<TARGET_FILE:${target}> ${rpx}
        COMMENT "Creating ${ARG_OUTPUT_NAME}.rpx" VERBATIM)
    if(WIISTERO_WUHBTOOL)
        set(wuhb_args ${rpx} ${CMAKE_CURRENT_BINARY_DIR}/${ARG_OUTPUT_NAME}.wuhb)
        if(ARG_NAME)
            list(APPEND wuhb_args --name "${ARG_NAME}")
        endif()
        if(ARG_SHORTNAME)
            list(APPEND wuhb_args --short-name "${ARG_SHORTNAME}")
        endif()
        if(ARG_AUTHOR)
            list(APPEND wuhb_args --author "${ARG_AUTHOR}")
        endif()
        if(ARG_CONTENT)
            list(APPEND wuhb_args "--content=${ARG_CONTENT}")
        endif()
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${WIISTERO_WUHBTOOL} ${wuhb_args}
            COMMENT "Creating ${ARG_OUTPUT_NAME}.wuhb" VERBATIM)
    endif()
endfunction()
