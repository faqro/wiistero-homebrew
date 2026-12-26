# Patches libjuice (bundled in libdatachannel) for the console ports. Run by FetchContent as part of PATCH_COMMAND:
#   cmake -DDC_DIR=<libdatachannel source dir> -P libjuice_random.cmake
# Idempotent: re-running on an already patched tree changes nothing.
#
# libjuice has no random source for unknown platforms and falls back on rand() for ICE credentials and STUN transaction IDs. This
# adds a branch that uses wiistero_console_random_buf() (platforms/common/compat/console_random.c), which forwards to Wiistero's
# CSPRNG. On the DS the fallback broke connections outright: picolibc's rand() state is per thread while the seeding is once per
# process, so threads drew identical transaction IDs and ICE took a peer's reply for a STUN server's.
# A candidate for upstreaming to libjuice as a generic "random source hook".
if(NOT DC_DIR)
    message(FATAL_ERROR "DC_DIR (libdatachannel source directory) is required")
endif()

set(juice_random "${DC_DIR}/deps/libjuice/src/random.c")
file(READ "${juice_random}" content)
if(NOT content MATCHES "__NDS__")
    if(content MATCHES "wiistero_console_random_buf") # patched before the DS was added
        string(REPLACE "|| defined(__vita__)\n\nextern void wiistero_console_random_buf"
            "|| defined(__vita__) || defined(__NDS__)\n\nextern void wiistero_console_random_buf"
            patched "${content}")
    else()
        string(REPLACE "#else\nstatic int random_bytes(void *buf, size_t size) {"
            "#elif defined(GEKKO) || defined(__3DS__) || defined(__WIIU__) || defined(__vita__) || defined(__NDS__)\n\nextern void wiistero_console_random_buf(void *buf, size_t size);\nstatic int random_bytes(void *buf, size_t size) {\n\twiistero_console_random_buf(buf, size);\n\treturn 0;\n}\n\n#else\nstatic int random_bytes(void *buf, size_t size) {"
            patched "${content}")
    endif()
    if(patched STREQUAL content)
        message(FATAL_ERROR "libdatachannel/libjuice changed: random.c patch no longer applies")
    endif()
    file(WRITE "${juice_random}" "${patched}")
    message(STATUS "Patched libjuice random.c for the console ports")
endif()
