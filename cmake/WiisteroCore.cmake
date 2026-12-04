# Brings in the Wiistero core that this repository builds against.
#
#   core.lock pins it by git URL + tag (the only place the core version is written down).
#   -DWIISTERO_CORE_DIR=<checkout>   builds against a local checkout instead (developing core and a platform together).
#   -DFETCHCONTENT_SOURCE_DIR_WIISTERO_CORE=<checkout>   works as well.

set(WIISTERO_CORE_DIR "" CACHE PATH "Use this core checkout instead of fetching the tag pinned in core.lock")

function(wiistero_homebrew_read_core_lock out_git out_tag)
    file(STRINGS "${WIISTERO_HOMEBREW_DIR}/core.lock" lines)
    foreach(line IN LISTS lines)
        if(line MATCHES "^[ \t]*git[ \t]*=[ \t]*\"([^\"]+)\"")
            set(git "${CMAKE_MATCH_1}")
        elseif(line MATCHES "^[ \t]*tag[ \t]*=[ \t]*\"([^\"]+)\"")
            set(tag "${CMAKE_MATCH_1}")
        endif()
    endforeach()
    if(NOT git OR NOT tag)
        message(FATAL_ERROR "core.lock must contain git = \"<url>\" and tag = \"<tag>\"")
    endif()
    set(${out_git} "${git}" PARENT_SCOPE)
    set(${out_tag} "${tag}" PARENT_SCOPE)
endfunction()

macro(wiistero_homebrew_add_core)
    if(WIISTERO_CORE_DIR)
        get_filename_component(_core_dir "${WIISTERO_CORE_DIR}" ABSOLUTE)
        if(NOT EXISTS "${_core_dir}/CMakeLists.txt")
            message(FATAL_ERROR "WIISTERO_CORE_DIR=${WIISTERO_CORE_DIR}: no CMakeLists.txt there")
        endif()
        message(STATUS "Wiistero core: ${_core_dir} (local checkout)")
        set(WIISTERO_CORE_DIR "${_core_dir}")
        set(WIISTERO_CORE_SOURCE_DIR "${_core_dir}" CACHE INTERNAL "Core source directory in use")
        add_subdirectory("${_core_dir}" "${CMAKE_BINARY_DIR}/wiistero-core")
    else()
        include(FetchContent)
        wiistero_homebrew_read_core_lock(_core_git _core_tag)
        message(STATUS "Wiistero core: ${_core_git} ${_core_tag} (core.lock)")
        FetchContent_Declare(wiistero_core GIT_REPOSITORY ${_core_git} GIT_TAG ${_core_tag} GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(wiistero_core)
        set(WIISTERO_CORE_DIR "${wiistero_core_SOURCE_DIR}")
        set(WIISTERO_CORE_SOURCE_DIR "${wiistero_core_SOURCE_DIR}" CACHE INTERNAL "Core source directory in use")
    endif()
endmacro()
