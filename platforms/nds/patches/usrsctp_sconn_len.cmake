# Patches libdatachannel's bundled usrsctp for the Nintendo DS. Run by FetchContent as part of PATCH_COMMAND:
#   cmake -DDC_DIR=<libdatachannel source dir> -P usrsctp_sconn_len.cmake
# Idempotent: re-running on an already patched tree changes nothing.
#
# usrsctp's public struct sockaddr_conn (the "address" of libdatachannel's usrsctp-over-DTLS transport) has a leading length
# byte only on the BSD family. dswifi's struct sockaddr is BSD style (sa_len, then a one-byte sa_family): without the length
# byte usrsctp reads the family of every sockaddr_conn as 0 and bind() fails with EAFNOSUPPORT. The platform module also
# defines HAVE_SCONN_LEN for usrsctp and libdatachannel so that both fill in the length.
if(NOT DC_DIR)
    message(FATAL_ERROR "DC_DIR (libdatachannel source directory) is required")
endif()

set(usrsctp_h "${DC_DIR}/deps/usrsctp/usrsctplib/usrsctp.h")
file(READ "${usrsctp_h}" content)
if(NOT content MATCHES "__NDS__")
    string(REPLACE "#if defined(__APPLE__) || defined(__Bitrig__) || defined(__DragonFly__) || \\"
        "#if defined(__NDS__) || defined(__APPLE__) || defined(__Bitrig__) || defined(__DragonFly__) || \\"
        patched "${content}")
    if(patched STREQUAL content)
        message(FATAL_ERROR "libdatachannel/usrsctp changed: usrsctp.h sockaddr_conn patch no longer applies")
    endif()
    file(WRITE "${usrsctp_h}" "${patched}")
    message(STATUS "Patched usrsctp.h: struct sockaddr_conn has a length byte (NDS)")
endif()
