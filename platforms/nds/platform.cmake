# Nintendo DS / DS Lite platform module (BlocksDS + libnds + dswifi): see the core's cmake/wiistero_platform.cmake
# for the module contract. EXPERIMENTAL: not built, tested or released by CI (see docs/platforms/nds.md in the core
# repository). Toolchain: toolchains/NDSToolchain.cmake (sets NINTENDO_DS and ARM9); BlocksDS's own BlocksDS.cmake works as well.
include(${CMAKE_CURRENT_LIST_DIR}/../common/console.cmake)
set(WIISTERO_NDS_DIR "${CMAKE_CURRENT_LIST_DIR}")
# NDS executables are linked statically at a fixed address: position-independent code only costs size and speed.
set(WIISTERO_PLATFORM_PIC OFF)

set(WIISTERO_PLATFORM_SOURCES
    ${WIISTERO_NDS_DIR}/platform_nds.cpp
    ${WIISTERO_CONSOLE_DIR}/console_mbedtls.cpp)
# Headers BlocksDS/dswifi/libstdc++ lack (pthread.h, cothread-backed C++ thread/mutex/cv, ifaddrs.h, net/if.h,
# getnameinfo, IPv6 helper macros), found before the SDK's own for mbedTLS, libdatachannel and the core.
include_directories(BEFORE ${WIISTERO_NDS_DIR}/compat/include)
set(WIISTERO_PLATFORM_MBEDTLS_CONFIG ${WIISTERO_NDS_DIR}/mbedtls_config.h)
wiistero_console_patch_command(WIISTERO_PLATFORM_LIBDATACHANNEL_PATCH DETACH)
# Keep libdatachannel's per-thread mt19937 (2.5 KiB) in a pthread key on the heap rather than in every cothread's TLS block.
list(APPEND WIISTERO_PLATFORM_LIBDATACHANNEL_PATCH
     COMMAND ${CMAKE_COMMAND} -DDC_DIR=<SOURCE_DIR> -P ${WIISTERO_NDS_DIR}/../wiiu/patches/libdatachannel_tls.cmake
     COMMAND ${CMAKE_COMMAND} -DDC_DIR=<SOURCE_DIR> -P ${WIISTERO_NDS_DIR}/patches/libjuice_consent.cmake
     COMMAND ${CMAKE_COMMAND} -DDC_DIR=<SOURCE_DIR> -P ${WIISTERO_NDS_DIR}/patches/usrsctp_sconn_len.cmake
     COMMAND ${CMAKE_COMMAND} -DDC_DIR=<SOURCE_DIR> -P ${WIISTERO_NDS_DIR}/patches/libdatachannel_no_lookup.cmake)

function(wiistero_platform_prepare_dependencies)
    foreach(lang IN ITEMS C CXX)
        set(CMAKE_${lang}_FLAGS
            "${CMAKE_${lang}_FLAGS} -D_DEFAULT_SOURCE -I${WIISTERO_NDS_DIR}/compat/include -I${WIISTERO_CONSOLE_DIR}/compat/include"
            PARENT_SCOPE)
    endforeach()
    # Keep usrsctp IPv4-only and without debug logging to save RAM/ROM on the DS.
    set(sctp_inet6 OFF CACHE BOOL "" FORCE)
    set(sctp_debug OFF CACHE BOOL "" FORCE)
    set(sctp_invariants OFF CACHE BOOL "" FORCE)
    # pthreads are provided by compat/nds_threads.c + compat/include/pthread.h (no -lpthread needed).
    set(CMAKE_HAVE_LIBC_PTHREAD 1 CACHE INTERNAL "" FORCE)
    set(CMAKE_USE_PTHREADS_INIT 1 CACHE INTERNAL "" FORCE)
    set(THREADS_HAVE_PTHREAD_ARG OFF CACHE INTERNAL "" FORCE)
    set(CMAKE_THREAD_LIBS_INIT "" CACHE INTERNAL "" FORCE)
    set(Threads_FOUND TRUE CACHE INTERNAL "" FORCE)
    if(NOT TARGET Threads::Threads)
        add_library(Threads::Threads INTERFACE IMPORTED GLOBAL)
    endif()
endfunction()

function(wiistero_platform_configure_dependencies)
    wiistero_console_configure_libdatachannel(wiistero_nds_compat SOURCES ${WIISTERO_NDS_DIR}/compat/nds_posix.c)
    # Cryptography is what the ARM9 spends its time on (TLS to the relays, DTLS, Nostr signatures): optimize it for speed
    # in 32-bit ARM mode even when the rest of the binary is Thumb + size-optimized.
    foreach(crypto IN ITEMS mbedcrypto everest p256m)
        if(TARGET ${crypto})
            target_compile_options(${crypto} PRIVATE -O2 -marm)
        endif()
    endforeach()
    foreach(dep IN ITEMS datachannel datachannel-static juice juice-static usrsctp)
        if(TARGET ${dep})
            set_target_properties(${dep} PROPERTIES POSITION_INDEPENDENT_CODE OFF)
        endif()
    endforeach()
    # BlocksDS dswifi9 (lwIP) exports a global udp_sendto() symbol that collides with libjuice's udp_sendto().
    foreach(j IN ITEMS juice juice-static)
        if(TARGET ${j})
            target_compile_definitions(${j} PRIVATE udp_sendto=juice_udp_sendto)
        endif()
    endforeach()
    # dswifi's sockaddr has a length byte, so usrsctp's sockaddr_conn needs one too (patches/usrsctp_sconn_len.cmake).
    foreach(dep IN ITEMS datachannel datachannel-static usrsctp)
        if(TARGET ${dep})
            target_compile_definitions(${dep} PRIVATE HAVE_SCONN_LEN)
        endif()
    endforeach()
    # The network stack's own threads get smaller stacks than the game's (compat/nds_threads.c): libjuice and usrsctp call
    # pthread_create() themselves, and Wiistero's std::thread calls it from compat/include/bits/std_thread.h.
    # libdatachannel's keep the default: its pool workers run the DTLS handshake.
    foreach(dep IN ITEMS juice juice-static usrsctp)
        if(TARGET ${dep})
            target_compile_definitions(${dep} PRIVATE pthread_create=wiistero_nds_pthread_create_small)
        endif()
    endforeach()
    # Socket constants and the cmsg API that BlocksDS dswifi's headers lack.
    if(TARGET usrsctp)
        target_compile_options(usrsctp PRIVATE "SHELL:-include ${WIISTERO_NDS_DIR}/compat/nds_extras.h")
    endif()
    foreach(dep IN ITEMS datachannel datachannel-static)
        if(TARGET ${dep})
            target_compile_definitions(${dep} PRIVATE WIISTERO_DETACH_BY_JOIN=1)
            target_compile_options(${dep} PRIVATE
                "SHELL:$<$<COMPILE_LANGUAGE:CXX>:-include ${WIISTERO_NDS_DIR}/compat/nds_extras.h>"
                "SHELL:$<$<COMPILE_LANGUAGE:CXX>:-include ${WIISTERO_CORE_DIR}/include/wiistero/spi/detached_thread.hpp>")
        endif()
    endforeach()
endfunction()

set(WIISTERO_NDS_IO_WRAPPED poll read write close fcntl clock_gettime usleep _ZNSt6chrono3_V212steady_clock3nowEv)
string(REPLACE ";" ",--wrap=" WIISTERO_NDS_IO_WRAP_LIST "${WIISTERO_NDS_IO_WRAPPED}")

function(wiistero_platform_configure target)
    # Every message is parsed and serialized as JSON: that code is worth its size at -O2 (the rest is -Oz).
    set_source_files_properties(${WIISTERO_CORE_DIR}/src/utils/json.cpp TARGET_DIRECTORY ${target}
        PROPERTIES COMPILE_OPTIONS "-O2")
    # pthreads and C++ threading primitives are provided by compat/nds_threads.c on top of BlocksDS cothread.
    set(CMAKE_THREAD_LIBS_INIT "" PARENT_SCOPE)
    target_compile_definitions(${target} PUBLIC WIISTERO_PLATFORM_NDS=1)
    target_compile_definitions(${target} PRIVATE pthread_create=wiistero_nds_pthread_create_small)
    # usrsctp's default 1 MiB send and receive windows do not fit in the DS's heap (see the core's libdatachannel_backend.cpp).
    target_compile_definitions(${target} PRIVATE WIISTERO_RTC_SCTP_BUFFER_BYTES=32768
        # a TLS handshake takes the 67 MHz ARM9 many seconds, and relays are handshaken one after the other
        WIISTERO_WS_HANDSHAKE_TIMEOUT_MS=120000
        WIISTERO_PEER_HANDSHAKE_TIMEOUT_MS=120000)
    # The module's sources include "common/console.h".
    target_include_directories(${target} PRIVATE ${WIISTERO_HOMEBREW_PLATFORMS_DIR})
    # Downstream targets (examples, games) need compat/include before libstdc++ for the cothread-backed C++ threading shims.
    target_include_directories(${target} BEFORE PUBLIC ${WIISTERO_NDS_DIR}/compat/include)
    target_link_libraries(${target} PUBLIC dswifi9)
    # POSIX, clock, cothread-backed pthread and atomic pieces that BlocksDS/picolibc and the ARMv5TE CPU lack.
    # A separate library so that it comes after mbedTLS on the link line.
    add_library(wiistero_nds_posix STATIC
        ${WIISTERO_NDS_DIR}/compat/nds_compat.c
        ${WIISTERO_NDS_DIR}/compat/nds_atomic.c
        ${WIISTERO_NDS_DIR}/compat/nds_threads.c)
    target_include_directories(wiistero_nds_posix PRIVATE ${WIISTERO_NDS_DIR}/compat/include)
    # The file defines libgcc's __atomic_*/__sync_* functions, which GCC knows as built-ins with other signatures.
    set_source_files_properties(${WIISTERO_NDS_DIR}/compat/nds_atomic.c PROPERTIES
        COMPILE_OPTIONS "-fno-builtin;-Wno-builtin-declaration-mismatch")
    target_link_libraries(${target} PUBLIC wiistero_nds_posix)
    target_compile_definitions(${target} PUBLIC WIISTERO_DETACH_BY_JOIN=1)
    if(TARGET wiistero_nds_compat)
        # The emulated pipe() needs poll/read/write/close/fcntl wrapped (platforms/common/compat/fake_pipe.c).
        target_link_libraries(${target} PUBLIC wiistero_nds_compat)
        target_link_options(${target} PUBLIC "LINKER:--wrap=${WIISTERO_NDS_IO_WRAP_LIST}")
    endif()
endfunction()

# What a pre-built pack of this module carries (the core's cmake/WiisteroPack.cmake reads these).
set(WIISTERO_PLATFORM_PACK_TARGETS wiistero_nds_posix wiistero_nds_compat)
set(WIISTERO_PLATFORM_PACK_LINK_LIBRARIES dswifi9)
set(WIISTERO_PLATFORM_PACK_LINK_OPTIONS "LINKER:--wrap=${WIISTERO_NDS_IO_WRAP_LIST}")
set(WIISTERO_PLATFORM_PACK_COMPILE_DEFINITIONS WIISTERO_PLATFORM_NDS=1 WIISTERO_DETACH_BY_JOIN=1)

# Relocatable wiistero.mk and compat headers for games built with a plain BlocksDS Makefile or CMake pre-built pack.
function(wiistero_platform_configure_pack pack_target stage_dir)
    set(link_names "")
    foreach(t IN LISTS WIISTERO_PACK_LIBRARY_TARGETS)
        string(APPEND link_names " -l$<TARGET_FILE_BASE_NAME:${t}>")
    endforeach()
    # Ship compat/include alongside include/ so consumers get the cothread-backed pthread + C++ concurrency headers.
    add_custom_command(TARGET ${pack_target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${WIISTERO_NDS_DIR}/compat/include ${stage_dir}/include-compat
        COMMAND ${CMAKE_COMMAND}
            -DCFG=${stage_dir}/cmake/wiistero-config.cmake
            -P ${WIISTERO_NDS_DIR}/patches/pack_config_compat.cmake
        COMMENT "Adding BlocksDS compat/include headers to the DS pack")
    file(GENERATE OUTPUT "${stage_dir}/wiistero.mk" CONTENT
"# Generated by Wiistero's wiistero_pack target (experimental Nintendo DS pack, BlocksDS).
#   include path/to/wiistero.mk
#   CXXFLAGS += $(WIISTERO_CXXFLAGS)
#   LDFLAGS  += $(WIISTERO_LDFLAGS)
#   LIBS     += $(WIISTERO_LIBS)       # ends with -ldswifi9
WIISTERO_DIR := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
WIISTERO_CXXFLAGS := -I$(WIISTERO_DIR)/include-compat -I$(WIISTERO_DIR)/include -DWIISTERO_PLATFORM_NDS=1 -DWIISTERO_DETACH_BY_JOIN=1
# Without these the link still succeeds, but libjuice/usrsctp/libdatachannel use unwrapped SDK calls instead of fake_pipe.
WIISTERO_LDFLAGS := -L$(WIISTERO_DIR)/lib -Wl,--wrap=${WIISTERO_NDS_IO_WRAP_LIST}
WIISTERO_LIBS := -Wl,--start-group${link_names} -Wl,--end-group -ldswifi9
")
endfunction()
