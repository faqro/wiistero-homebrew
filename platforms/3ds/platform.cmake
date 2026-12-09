# Nintendo 3DS platform module (devkitARM + libctru): see the core's cmake/wiistero_platform.cmake for the module contract.
# Toolchain: toolchains/3DSToolchain.cmake (sets NINTENDO_3DS); devkitPro's own 3DS.cmake works as well.
include(${CMAKE_CURRENT_LIST_DIR}/../common/console.cmake)
set(WIISTERO_3DS_DIR "${CMAKE_CURRENT_LIST_DIR}")
# 3dsx executables are linked statically at a fixed address: position-independent code only costs size and speed.
set(WIISTERO_PLATFORM_PIC OFF)

set(WIISTERO_PLATFORM_SOURCES
    ${WIISTERO_3DS_DIR}/platform_3ds.cpp
    ${WIISTERO_3DS_DIR}/compat/ctru_threads.c
    ${WIISTERO_CONSOLE_DIR}/console_mbedtls.cpp)
set(WIISTERO_PLATFORM_MBEDTLS_CONFIG ${WIISTERO_3DS_DIR}/mbedtls_config.h)
# libctru frees detached threads itself, so only libjuice's random source needs patching.
wiistero_console_patch_command(WIISTERO_PLATFORM_LIBDATACHANNEL_PATCH)

# Build-time tuning (empty = built-in default; see compat/ctru_threads.c and platform_3ds.cpp).
set(WIISTERO_3DS_THREAD_STACK_SIZE "" CACHE STRING "3DS: stack size in bytes of worker threads (default 262144)")
set(WIISTERO_3DS_THREAD_PRIORITY_OFFSET "" CACHE STRING "3DS: worker thread priority relative to the creating thread (default 0)")
set(WIISTERO_3DS_THREAD_CORE "" CACHE STRING "3DS: core id for worker threads (default 0)")
set(WIISTERO_3DS_SOC_BUFFER_SIZE "" CACHE STRING "3DS: size of the socket service buffer, multiple of 0x1000 (default 0x100000)")

function(wiistero_platform_prepare_dependencies)
    # Headers libctru lacks for libjuice/usrsctp/libdatachannel: the shared POSIX ones (sys/uio.h, ifaddrs.h, ...) and
    # the IPv6 types (netinet/in.h wrapper, which must be found before libctru's own header). Passed as -I flags,
    # which GCC searches before the SDK's -isystem directories and which reach CMake's try_compile checks too.
    foreach(lang IN ITEMS C CXX)
        set(CMAKE_${lang}_FLAGS
            "${CMAKE_${lang}_FLAGS} -I${WIISTERO_3DS_DIR}/compat/include -I${WIISTERO_CONSOLE_DIR}/compat/include"
            PARENT_SCOPE)
    endforeach()
    # usrsctp builds its IPv6 paths by default; the 3DS network stack is IPv4 only.
    set(sctp_inet6 OFF CACHE BOOL "" FORCE)
endfunction()

function(wiistero_platform_configure_dependencies)
    # libctru lacks a few POSIX pieces that libjuice and usrsctp use (see compat/ and ../common/compat).
    wiistero_console_configure_libdatachannel(wiistero_3ds_compat SOURCES ${WIISTERO_3DS_DIR}/compat/ctru_compat.c)
    # libdatachannel forces position-independent code on, which makes its thread_local variables use the dynamic TLS model
    # (__tls_get_addr); libctru only implements the static (-mtp=soft) one.
    foreach(dep IN ITEMS datachannel datachannel-static juice juice-static usrsctp)
        if(TARGET ${dep})
            set_target_properties(${dep} PROPERTIES POSITION_INDEPENDENT_CODE OFF)
        endif()
    endforeach()
    # Socket constants, the cmsg API and byte-order functions that libctru's headers lack.
    if(TARGET usrsctp)
        target_compile_options(usrsctp PRIVATE "SHELL:-include ${WIISTERO_3DS_DIR}/compat/ctru_extras.h")
    endif()
    foreach(dep IN ITEMS datachannel datachannel-static)
        if(TARGET ${dep})
            target_compile_options(${dep} PRIVATE
                "SHELL:$<$<COMPILE_LANGUAGE:CXX>:-include ${WIISTERO_3DS_DIR}/compat/ctru_extras.h>")
        endif()
    endforeach()
endfunction()

# Symbols the platform shims replace at link time (libjuice/usrsctp/libdatachannel then run on the shims).
set(WIISTERO_3DS_WRAPPED poll read write close fcntl getaddrinfo)
string(REPLACE ";" ",--wrap=" WIISTERO_3DS_WRAP_LIST "${WIISTERO_3DS_WRAPPED}")

function(wiistero_platform_configure target)
    target_compile_definitions(${target} PUBLIC WIISTERO_PLATFORM_3DS=1)
    # The module's sources include "common/console.h".
    target_include_directories(${target} PRIVATE ${WIISTERO_HOMEBREW_PLATFORMS_DIR})
    foreach(opt IN ITEMS THREAD_STACK_SIZE THREAD_PRIORITY_OFFSET THREAD_CORE SOC_BUFFER_SIZE)
        if(NOT "${WIISTERO_3DS_${opt}}" STREQUAL "")
            set_property(SOURCE ${WIISTERO_3DS_DIR}/platform_3ds.cpp ${WIISTERO_3DS_DIR}/compat/ctru_threads.c
                         APPEND PROPERTY COMPILE_DEFINITIONS WIISTERO_3DS_${opt}=${WIISTERO_3DS_${opt}})
        endif()
    endforeach()
    # Worker threads (std::thread) get a bigger stack than libctru's 32 KiB (compat/ctru_threads.c).
    target_link_options(${target} PUBLIC "LINKER:--wrap=__syscall_thread_create")
    target_link_libraries(${target} PUBLIC ctru m)
    if(TARGET mbedx509)
        # mbedTLS calls inet_pton() from libctru. Static libraries are scanned once, in order: tying libctru to mbedx509
        # puts it after mbedTLS on the link line however the game lists its own libraries.
        target_link_libraries(mbedx509 PUBLIC ctru)
    endif()
    if(TARGET wiistero_3ds_compat)
        # POSIX shims for libjuice/usrsctp. The emulated pipe() needs poll/read/write/close/fcntl wrapped, and libctru
        # must come after it on the link line.
        target_link_libraries(wiistero_3ds_compat PUBLIC ctru m)
        target_link_libraries(${target} PUBLIC wiistero_3ds_compat)
        target_link_options(${target} PUBLIC "LINKER:--wrap=${WIISTERO_3DS_WRAP_LIST}")
    endif()
    wiistero_3ds_write_makefile_fragment(${target})
endfunction()

# For games built with a plain devkitARM Makefile instead of CMake: the build also collects every static library the
# game has to link into <build>/wiistero-3ds/lib and writes <build>/wiistero-3ds/wiistero.mk next to them with the
# exact link order and the --wrap options (see docs/platforms/3ds.md in the core repository). Target: wiistero_makefile (part of `all`).
# The pre-built pack carries the same file at its root (wiistero_platform_configure_pack below).
function(wiistero_3ds_write_makefile_fragment target)
    set(out_dir "${CMAKE_CURRENT_BINARY_DIR}/wiistero-3ds")
    set(libs "")
    foreach(t IN ITEMS ${target} wiistero_3ds_compat datachannel-static juice-static usrsctp
                       mbedtls mbedx509 mbedcrypto everest p256m)
        if(TARGET ${t})
            get_target_property(type ${t} TYPE)
            if(type STREQUAL "STATIC_LIBRARY")
                list(APPEND libs ${t})
            endif()
        endif()
    endforeach()
    set(copy_commands "")
    foreach(t IN LISTS libs)
        list(APPEND copy_commands COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:${t}> ${out_dir}/lib)
    endforeach()
    file(MAKE_DIRECTORY ${out_dir}/lib)
    wiistero_3ds_generate_makefile("${out_dir}/wiistero.mk" "${libs}"
        "-I${WIISTERO_CORE_DIR}/include -I${WIISTERO_GENERATED_INCLUDE_DIR}" "\$(WIISTERO_DIR)/lib")
    add_custom_target(wiistero_makefile ALL ${copy_commands}
        COMMENT "Collecting Wiistero static libraries and wiistero.mk in ${out_dir}")
    add_dependencies(wiistero_makefile ${libs})
endfunction()

# wiistero_3ds_generate_makefile(<output> <static library targets> <include flags> <library dir expression>)
function(wiistero_3ds_generate_makefile output libs include_flags lib_dir)
    set(link_names "")
    foreach(t IN LISTS libs)
        string(APPEND link_names " -l$<TARGET_FILE_BASE_NAME:${t}>")
    endforeach()
    file(GENERATE OUTPUT ${output} CONTENT
"# Generated by Wiistero's CMake build: link flags for a plain devkitARM Makefile (docs/platforms/3ds.md in the Wiistero core repository).
#   include path/to/wiistero.mk
#   CXXFLAGS += $(WIISTERO_CXXFLAGS)
#   LDFLAGS  += $(WIISTERO_LDFLAGS)
#   LIBS     += $(WIISTERO_LIBS)       # already ends with -lctru -lm
WIISTERO_DIR := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
WIISTERO_CXXFLAGS := ${include_flags}
# Without these the link still succeeds, but libjuice/usrsctp/libdatachannel then run on the unwrapped libctru calls.
WIISTERO_LDFLAGS := -L${lib_dir} -Wl,--wrap=__syscall_thread_create,--wrap=${WIISTERO_3DS_WRAP_LIST}
WIISTERO_LIBS := -Wl,--start-group${link_names} -Wl,--end-group -lctru -lm
")
endfunction()

# What a pre-built pack of this module carries (the core's cmake/WiisteroPack.cmake reads these).
set(WIISTERO_PLATFORM_PACK_TARGETS wiistero_3ds_compat)
set(WIISTERO_PLATFORM_PACK_LINK_LIBRARIES ctru m)
set(WIISTERO_PLATFORM_PACK_LINK_OPTIONS
    "LINKER:--wrap=__syscall_thread_create" "LINKER:--wrap=${WIISTERO_3DS_WRAP_LIST}")
set(WIISTERO_PLATFORM_PACK_COMPILE_DEFINITIONS WIISTERO_PLATFORM_3DS=1)

# The pack's relocatable wiistero.mk: <pack>/wiistero.mk next to <pack>/include and <pack>/lib.
function(wiistero_platform_configure_pack pack_target stage_dir)
    wiistero_3ds_generate_makefile("${stage_dir}/wiistero.mk" "${WIISTERO_PACK_LIBRARY_TARGETS}"
        "-I\$(WIISTERO_DIR)/include" "\$(WIISTERO_DIR)/lib")
endfunction()
