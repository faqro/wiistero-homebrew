# Helpers shared by the console modules (wii, 3ds): the libogc and libctru toolchains lack the same handful of POSIX
# pieces that libjuice, usrsctp and libdatachannel use. Included by each module's platform.cmake.

set(WIISTERO_CONSOLE_DIR "${CMAKE_CURRENT_LIST_DIR}")

# What libdatachannel's FetchContent runs to patch its tree: the core's platform-neutral fixes (WIISTERO_PORTABLE_PATCH_SCRIPT;
# with DETACH, also the join-on-detach thread rewrite) followed by the libjuice random-source patch from this repository.
#   wiistero_console_patch_command(<out var> [DETACH])
function(wiistero_console_patch_command out)
    cmake_parse_arguments(ARG "DETACH" "" "" ${ARGN})
    set(portable ${CMAKE_COMMAND} -DDC_DIR=<SOURCE_DIR>)
    if(ARG_DETACH)
        list(APPEND portable -DWIISTERO_PATCH_DETACH=ON)
    endif()
    list(APPEND portable -P ${WIISTERO_PORTABLE_PATCH_SCRIPT})
    set(${out} PATCH_COMMAND ${portable}
        COMMAND ${CMAKE_COMMAND} -DDC_DIR=<SOURCE_DIR> -P ${WIISTERO_CONSOLE_DIR}/patches/libjuice_random.cmake
        PARENT_SCOPE)
endfunction()

# Adds the target `compat_target`: pipe() emulation + the CSPRNG hook (platforms/common/compat) plus the
# module's own POSIX shims, and wires the WebRTC dependencies to it. Call from
# wiistero_platform_configure_dependencies().
#   wiistero_console_configure_libdatachannel(<compat_target> [SOURCES <module .c files>])
function(wiistero_console_configure_libdatachannel compat_target)
    cmake_parse_arguments(ARG "" "" "SOURCES" ${ARGN})
    add_library(${compat_target} STATIC
        ${WIISTERO_CONSOLE_DIR}/compat/fake_pipe.c
        ${WIISTERO_CONSOLE_DIR}/compat/console_random.c
        ${ARG_SOURCES})
    foreach(dep IN ITEMS juice juice-static usrsctp)
        if(TARGET ${dep})
            target_link_libraries(${dep} PRIVATE $<BUILD_INTERFACE:${compat_target}>)
        endif()
    endforeach()
    if(TARGET usrsctp)
        target_compile_options(usrsctp PRIVATE "SHELL:-include ${WIISTERO_CONSOLE_DIR}/compat/usrsctp_console.h")
        # usrsctp has no RNG for an unknown platform. Reuse its arc4random_buf() branch for this one file only,
        # redirected to Wiistero's CSPRNG (compat/console_random.c); the macros change nothing else here.
        set_source_files_properties(${libdatachannel_SOURCE_DIR}/deps/usrsctp/usrsctplib/user_environment.c
            TARGET_DIRECTORY usrsctp
            PROPERTIES COMPILE_DEFINITIONS "__Bitrig__;arc4random_buf=wiistero_console_random_buf")
    endif()
endfunction()
