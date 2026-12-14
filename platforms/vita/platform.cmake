# Sony PlayStation Vita platform module (VitaSDK): see the core's cmake/wiistero_platform.cmake for the module contract.
# Toolchain: toolchains/VitaToolchain.cmake (wraps VitaSDK's vita.toolchain.cmake, which sets VITA).
include(${CMAKE_CURRENT_LIST_DIR}/../common/console.cmake)
set(WIISTERO_VITA_DIR "${CMAKE_CURRENT_LIST_DIR}")
# Vita executables are linked at a fixed base and relocated by the loader: position-independent code only costs size and speed.
set(WIISTERO_PLATFORM_PIC OFF)

set(WIISTERO_PLATFORM_SOURCES
    ${WIISTERO_VITA_DIR}/platform_vita.cpp
    ${WIISTERO_CONSOLE_DIR}/console_mbedtls.cpp)
set(WIISTERO_PLATFORM_MBEDTLS_CONFIG ${WIISTERO_VITA_DIR}/mbedtls_config.h)
wiistero_console_patch_command(WIISTERO_PLATFORM_LIBDATACHANNEL_PATCH)
list(APPEND WIISTERO_PLATFORM_LIBDATACHANNEL_PATCH
    COMMAND ${CMAKE_COMMAND} -DDC_DIR=<SOURCE_DIR> -P ${WIISTERO_VITA_DIR}/patches/usrsctp_sconn_len.cmake)

# Build-time tuning (empty = built-in default; see compat/vita_compat.c and platform_vita.cpp).
set(WIISTERO_VITA_THREAD_STACK_SIZE "" CACHE STRING "Vita: stack size in bytes of worker threads (default 262144)")
set(WIISTERO_VITA_NET_BUFFER_SIZE "" CACHE STRING "Vita: size of the memory given to SceNet in bytes (default 1048576)")

# Stub libraries the platform layer and the POSIX layer of VitaSDK's newlib import their system calls from. libpthread is
# linked whole: libstdc++ reaches pthread_once(), pthread_cancel() and the like through weak references, which stay null
# (std::thread reports "Enable multithreading", function-local statics crash) unless something else pulled them in.
set(WIISTERO_VITA_SYSTEM_LIBRARIES -Wl,--whole-archive pthread -Wl,--no-whole-archive SceNetCtl_stub SceNet_stub
    SceSysmodule_stub SceKernelThreadMgr_stub SceLibKernel_stub m)

function(wiistero_platform_prepare_dependencies)
    # Headers VitaSDK's newlib lacks for libjuice/usrsctp/libdatachannel: <sys/uio.h> and <net/if.h> from this module,
    # <netinet/ip.h> and <ifaddrs.h> from the shared console ones. Passed as -I flags, which reach CMake's try_compile
    # checks too.
    foreach(lang IN ITEMS C CXX)
        set(CMAKE_${lang}_FLAGS
            "${CMAKE_${lang}_FLAGS} -I${WIISTERO_VITA_DIR}/compat/include -I${WIISTERO_CONSOLE_DIR}/compat/include"
            PARENT_SCOPE)
    endforeach()
    # The Vita network stack is IPv4 only.
    set(sctp_inet6 OFF CACHE BOOL "" FORCE)
endfunction()

function(wiistero_platform_configure_dependencies)
    wiistero_console_configure_libdatachannel(wiistero_vita_compat SOURCES ${WIISTERO_VITA_DIR}/compat/vita_compat.c)
    foreach(dep IN ITEMS datachannel datachannel-static juice juice-static usrsctp)
        if(TARGET ${dep})
            set_target_properties(${dep} PROPERTIES POSITION_INDEPENDENT_CODE OFF)
        endif()
    endforeach()
    # The sockaddr_conn of usrsctp has a length byte, like VitaSDK's other socket addresses (patches/usrsctp_sconn_len.cmake).
    foreach(dep IN ITEMS datachannel datachannel-static usrsctp)
        if(TARGET ${dep})
            target_compile_definitions(${dep} PRIVATE HAVE_SCONN_LEN)
        endif()
    endforeach()
    # The cmsg API and socket constants that VitaSDK's headers lack.
    foreach(dep IN ITEMS juice juice-static usrsctp)
        if(TARGET ${dep})
            target_compile_options(${dep} PRIVATE "SHELL:-include ${WIISTERO_VITA_DIR}/compat/vita_extras.h")
        endif()
    endforeach()
    foreach(dep IN ITEMS datachannel datachannel-static)
        if(TARGET ${dep})
            target_compile_options(${dep} PRIVATE
                "SHELL:$<$<COMPILE_LANGUAGE:CXX>:-include ${WIISTERO_VITA_DIR}/compat/vita_extras.h>")
        endif()
    endforeach()
endfunction()

# Symbols the platform shims replace at link time (libjuice/usrsctp/libdatachannel then run on the shims).
set(WIISTERO_VITA_WRAPPED poll read write close fcntl getaddrinfo pthread_create)
string(REPLACE ";" ",--wrap=" WIISTERO_VITA_WRAP_LIST "${WIISTERO_VITA_WRAPPED}")

function(wiistero_platform_configure target)
    target_compile_definitions(${target} PUBLIC WIISTERO_PLATFORM_VITA=1)
    # The module's sources include "common/console.h".
    target_include_directories(${target} PRIVATE ${WIISTERO_HOMEBREW_PLATFORMS_DIR})
    foreach(opt IN ITEMS NET_BUFFER_SIZE)
        if(NOT "${WIISTERO_VITA_${opt}}" STREQUAL "")
            set_property(SOURCE ${WIISTERO_VITA_DIR}/platform_vita.cpp
                         APPEND PROPERTY COMPILE_DEFINITIONS WIISTERO_VITA_${opt}=${WIISTERO_VITA_${opt}})
        endif()
    endforeach()
    target_link_libraries(${target} PUBLIC ${WIISTERO_VITA_SYSTEM_LIBRARIES})
    if(TARGET wiistero_vita_compat)
        if(NOT "${WIISTERO_VITA_THREAD_STACK_SIZE}" STREQUAL "")
            target_compile_definitions(wiistero_vita_compat PRIVATE
                WIISTERO_VITA_THREAD_STACK_SIZE=${WIISTERO_VITA_THREAD_STACK_SIZE})
        endif()
        # POSIX shims for libjuice/usrsctp. The emulated pipe() needs poll/read/write/close/fcntl wrapped.
        target_link_libraries(wiistero_vita_compat PUBLIC ${WIISTERO_VITA_SYSTEM_LIBRARIES})
        target_link_libraries(${target} PUBLIC wiistero_vita_compat)
        target_link_options(${target} PUBLIC "LINKER:--wrap=${WIISTERO_VITA_WRAP_LIST}")
    endif()
endfunction()

# What a pre-built pack of this module carries (the core's cmake/WiisteroPack.cmake reads these).
set(WIISTERO_PLATFORM_PACK_TARGETS wiistero_vita_compat)
set(WIISTERO_PLATFORM_PACK_LINK_LIBRARIES ${WIISTERO_VITA_SYSTEM_LIBRARIES})
set(WIISTERO_PLATFORM_PACK_LINK_OPTIONS "LINKER:--wrap=${WIISTERO_VITA_WRAP_LIST}")
set(WIISTERO_PLATFORM_PACK_COMPILE_DEFINITIONS WIISTERO_PLATFORM_VITA=1)

# Converts an executable target into a SELF and a VPK that installs on a Vita (or in Vita3K):
#   wiistero_vita_package(<target> TITLE_ID <4 letters + 5 digits, e.g. ABCD12345> NAME <title> [VERSION 01.00] [CONTENT <dir>] [OUTPUT_NAME <name>])
# CONTENT: a directory copied into the VPK next to eboot.bin (its sce_sys/ holds the LiveArea assets).
function(wiistero_vita_package target)
    cmake_parse_arguments(ARG "" "TITLE_ID;NAME;VERSION;CONTENT;OUTPUT_NAME" "" ${ARGN})
    if(NOT ARG_TITLE_ID OR NOT ARG_TITLE_ID MATCHES "^[A-Z][A-Z][A-Z][A-Z][0-9][0-9][0-9][0-9][0-9]$")
        message(FATAL_ERROR "wiistero_vita_package(${target}): TITLE_ID must be 4 upper-case letters followed by 5 digits")
    endif()
    if(NOT ARG_NAME)
        set(ARG_NAME ${target})
    endif()
    if(NOT ARG_VERSION)
        set(ARG_VERSION "01.00")
    endif()
    if(NOT ARG_OUTPUT_NAME)
        set(ARG_OUTPUT_NAME ${target})
    endif()
    include("$ENV{VITASDK}/share/vita.cmake")
    vita_create_self(${ARG_OUTPUT_NAME}.self ${target})
    set(vpk_args VERSION ${ARG_VERSION} NAME ${ARG_NAME})
    if(ARG_CONTENT)
        file(GLOB_RECURSE content_files RELATIVE ${ARG_CONTENT} ${ARG_CONTENT}/*)
        foreach(f IN LISTS content_files)
            list(APPEND vpk_args FILE ${ARG_CONTENT}/${f} ${f})
        endforeach()
    endif()
    vita_create_vpk(${ARG_OUTPUT_NAME}.vpk ${ARG_TITLE_ID} ${ARG_OUTPUT_NAME}.self ${vpk_args})
endfunction()

# A static library with VitaSDK's debug screen (text console on the framebuffer), built from the SDK's own samples/common
# sources; the example and the hardware test app print through it. Target: wiistero_vita_debugscreen.
function(wiistero_vita_add_debug_screen)
    if(TARGET wiistero_vita_debugscreen)
        return()
    endif()
    file(TO_CMAKE_PATH "$ENV{VITASDK}" vitasdk)
    set(dir "${vitasdk}/share/gcc-arm-vita-eabi/samples/common")
    if(NOT EXISTS "${dir}/debugScreen.c")
        message(FATAL_ERROR "VitaSDK's samples/common/debugScreen.c not found in ${dir}")
    endif()
    add_library(wiistero_vita_debugscreen STATIC ${dir}/debugScreen.c) # includes debugScreenFont.c
    target_include_directories(wiistero_vita_debugscreen PUBLIC ${dir})
    target_link_libraries(wiistero_vita_debugscreen PUBLIC SceDisplay_stub SceCtrl_stub)
endfunction()
