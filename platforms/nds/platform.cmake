# Nintendo DS / DS Lite platform module (devkitARM + calico + libnds + dswifi): see the core's cmake/wiistero_platform.cmake
# for the module contract. EXPERIMENTAL: not built, tested or released by CI (see docs/platforms/nds.md in the core
# repository). Toolchain: toolchains/NDSToolchain.cmake (sets NINTENDO_DS and ARM9); devkitPro's own NDS.cmake works as well.
include(${CMAKE_CURRENT_LIST_DIR}/../common/console.cmake)
set(WIISTERO_NDS_DIR "${CMAKE_CURRENT_LIST_DIR}")
# NDS executables are linked statically at a fixed address: position-independent code only costs size and speed.
set(WIISTERO_PLATFORM_PIC OFF)

set(WIISTERO_PLATFORM_SOURCES
    ${WIISTERO_NDS_DIR}/platform_nds.cpp
    ${WIISTERO_CONSOLE_DIR}/console_mbedtls.cpp)
# Headers dswifi lacks (inet_pton() & co.), found before the SDK's own for mbedTLS, libdatachannel and the core.
include_directories(BEFORE ${WIISTERO_NDS_DIR}/compat/include)
set(WIISTERO_PLATFORM_MBEDTLS_CONFIG ${WIISTERO_NDS_DIR}/mbedtls_config.h)
wiistero_console_patch_command(WIISTERO_PLATFORM_LIBDATACHANNEL_PATCH DETACH)
# calico's linker script gives thread_local storage 1 KiB; libdatachannel's per-thread mt19937 alone needs 2.5 KiB.
# The Wii U patch moves it into a pthread key (same problem there).
list(APPEND WIISTERO_PLATFORM_LIBDATACHANNEL_PATCH
     COMMAND ${CMAKE_COMMAND} -DDC_DIR=<SOURCE_DIR> -P ${WIISTERO_NDS_DIR}/../wiiu/patches/libdatachannel_tls.cmake
     COMMAND ${CMAKE_COMMAND} -DDC_DIR=<SOURCE_DIR> -P ${WIISTERO_NDS_DIR}/patches/libjuice_consent.cmake)

function(wiistero_platform_prepare_dependencies)
    foreach(lang IN ITEMS C CXX)
        set(CMAKE_${lang}_FLAGS
            "${CMAKE_${lang}_FLAGS} -D_DEFAULT_SOURCE -I${WIISTERO_NDS_DIR}/compat/include -I${WIISTERO_CONSOLE_DIR}/compat/include"
            PARENT_SCOPE)
    endforeach()
    # dswifi is IPv4 only.
    set(sctp_inet6 OFF CACHE BOOL "" FORCE)
endfunction()

function(wiistero_platform_configure_dependencies)
    wiistero_console_configure_libdatachannel(wiistero_nds_compat SOURCES ${WIISTERO_NDS_DIR}/compat/nds_posix.c)
    # Cryptography is what the ARM9 spends its time on (TLS to the relays, DTLS, Nostr signatures): optimize it for speed even
    # in a size-optimized build.
    foreach(crypto IN ITEMS mbedcrypto everest p256m)
        if(TARGET ${crypto})
            target_compile_options(${crypto} PRIVATE -O2)
        endif()
    endforeach()
    foreach(dep IN ITEMS datachannel datachannel-static juice juice-static usrsctp)
        if(TARGET ${dep})
            set_target_properties(${dep} PROPERTIES POSITION_INDEPENDENT_CODE OFF)
        endif()
    endforeach()
    # Socket constants, the cmsg API and byte-order functions that dswifi's headers lack.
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

function(wiistero_platform_configure target)
    # newlib provides pthreads on top of calico's thread, mutex and condition variable syscalls.
    set(CMAKE_THREAD_LIBS_INIT "" PARENT_SCOPE)
    target_compile_definitions(${target} PUBLIC WIISTERO_PLATFORM_NDS=1)
    # usrsctp's default 1 MiB send and receive windows do not fit in the DS's heap (see the core's libdatachannel_backend.cpp).
    target_compile_definitions(${target} PRIVATE WIISTERO_RTC_SCTP_BUFFER_BYTES=32768
        # a TLS handshake takes the 67 MHz ARM9 many seconds, and relays are handshaken one after the other
        WIISTERO_WS_HANDSHAKE_TIMEOUT_MS=120000
        WIISTERO_PEER_HANDSHAKE_TIMEOUT_MS=120000)
    # The module's sources include "common/console.h".
    target_include_directories(${target} PRIVATE ${WIISTERO_HOMEBREW_PLATFORMS_DIR})
    target_link_libraries(${target} PUBLIC dswifi9)
    # POSIX and atomic pieces that dswifi and the ARMv5TE CPU lack. A separate library, so that it comes after mbedTLS
    # (which calls inet_pton) on the link line.
    add_library(wiistero_nds_posix STATIC ${WIISTERO_NDS_DIR}/compat/nds_compat.c ${WIISTERO_NDS_DIR}/compat/nds_atomic.c ${WIISTERO_NDS_DIR}/compat/nds_threads.c)
    target_include_directories(wiistero_nds_posix PRIVATE ${WIISTERO_NDS_DIR}/compat/include)
    # The file defines libgcc's __atomic_*/__sync_* functions, which GCC knows as built-ins with other signatures.
    set_source_files_properties(${WIISTERO_NDS_DIR}/compat/nds_atomic.c PROPERTIES
        COMPILE_OPTIONS "-fno-builtin;-Wno-builtin-declaration-mismatch")
    target_link_libraries(${target} PUBLIC wiistero_nds_posix)
    target_compile_definitions(${target} PUBLIC WIISTERO_DETACH_BY_JOIN=1)
    target_link_options(${target} PUBLIC "LINKER:--wrap=pthread_create")
    if(TARGET wiistero_nds_compat)
        # The emulated pipe() needs poll/read/write/close/fcntl wrapped (platforms/common/compat/fake_pipe.c).
        target_link_libraries(${target} PUBLIC wiistero_nds_compat)
        target_link_options(${target} PUBLIC "LINKER:--wrap=poll,--wrap=read,--wrap=write,--wrap=close,--wrap=fcntl,--wrap=socket,--wrap=bind,--wrap=recvfrom,--wrap=getsockname")
    endif()
endfunction()
