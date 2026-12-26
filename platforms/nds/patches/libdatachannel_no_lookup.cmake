# Patches libdatachannel for the Nintendo DS. Run by FetchContent as part of PATCH_COMMAND:
#   cmake -DDC_DIR=<libdatachannel source dir> -P libdatachannel_no_lookup.cmake
# Idempotent: re-running on an already patched tree changes nothing.
#
# libdatachannel looks up remote candidates that are not numeric addresses on a detached thread (one 96 KiB cothread stack
# each). Browsers hide their local IPs behind mDNS ".local" names, and the DS needs none of them: the browser connects to
# the DS's own address, from which the DS learns the browser's (a peer-reflexive candidate), and STUN/TURN candidates are
# numeric.
if(NOT DC_DIR)
    message(FATAL_ERROR "DC_DIR (libdatachannel source directory) is required")
endif()

set(peerconnection_cpp "${DC_DIR}/src/impl/peerconnection.cpp")
file(READ "${peerconnection_cpp}" content)
if(NOT content MATCHES "NDS: no candidate name lookups")
    string(REPLACE "} else {\n\t\t// We might need a lookup, do it asynchronously"
        "} else if (false) { // NDS: no candidate name lookups\n\t\t// We might need a lookup, do it asynchronously"
        patched "${content}")
    if(patched STREQUAL content)
        message(FATAL_ERROR "libdatachannel changed: peerconnection.cpp candidate lookup patch no longer applies")
    endif()
    file(WRITE "${peerconnection_cpp}" "${patched}")
    message(STATUS "Patched peerconnection.cpp: no candidate name lookups (NDS)")
endif()
