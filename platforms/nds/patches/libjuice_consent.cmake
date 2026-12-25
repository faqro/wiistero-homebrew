# Patches libjuice for the Nintendo DS. Run by FetchContent as part of PATCH_COMMAND:
#   cmake -DDC_DIR=<libdatachannel source dir> -P libjuice_consent.cmake
# Idempotent: re-running on an already patched tree changes nothing.
#
# libjuice declares a connection lost when the peer's answers to its STUN consent checks stop for 30 s (RFC 7675). On the DS a
# DTLS handshake keeps the 67 MHz ARM9 busy for 30 seconds and more, during which libjuice's own thread cannot read the answers,
# so a healthy connection was dropped right after it had been established. The timeout is raised to two minutes.
if(NOT DC_DIR)
    message(FATAL_ERROR "DC_DIR (libdatachannel source directory) is required")
endif()

set(agent_h "${DC_DIR}/deps/libjuice/src/agent.h")
file(READ "${agent_h}" content)
if(content MATCHES "define CONSENT_TIMEOUT 120000")
    return()
endif()
string(REGEX REPLACE "#define CONSENT_TIMEOUT [0-9]+" "#define CONSENT_TIMEOUT 120000" patched "${content}")
if(patched STREQUAL content)
    message(FATAL_ERROR "libjuice changed: agent.h CONSENT_TIMEOUT patch no longer applies")
endif()
file(WRITE "${agent_h}" "${patched}")
message(STATUS "Patched libjuice agent.h: CONSENT_TIMEOUT -> 120000 (Nintendo DS)")
