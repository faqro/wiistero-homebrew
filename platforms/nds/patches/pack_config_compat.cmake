# Appends BlocksDS compat/include (pthread + cothread-backed C++ concurrency shims) to the staged wiistero-config.cmake.
if(NOT CFG)
    message(FATAL_ERROR "CFG (path to staged wiistero-config.cmake) is required")
endif()
file(READ "${CFG}" content)
set(line "target_include_directories(wiistero::wiistero BEFORE INTERFACE \"\${CMAKE_CURRENT_LIST_DIR}/../include-compat\")")
if(NOT content MATCHES "include-compat")
    file(APPEND "${CFG}" "\n# BlocksDS compat headers must precede libstdc++ for cothread-backed C++ threading shims.\n${line}\n")
endif()
