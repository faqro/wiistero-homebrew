# The console hardware-test apps. The scripted scenarios (agent.hpp), the orchestrator (run-hardware.mjs) and the Trystero
# interop harness live in the core repository (tests/hardware, tests/interop); this directory only holds the per-console
# entry points and the SD card layout. See docs/platform-development/testing.md in the core repository.
set(WIISTERO_CORE_TESTS "${WIISTERO_CORE_DIR}/tests")
include_directories(${WIISTERO_CORE_DIR}/src ${WIISTERO_CORE_TESTS}/hardware ${WIISTERO_CORE_TESTS}/interop)

if(WIISTERO_HOMEBREW_PLATFORM STREQUAL "wii")
    # Wii app: link order puts wiistero (and its WebRTC stack) before libogc's own dependencies.
    add_executable(wiistero_hwtest wii_main.cpp)
    target_link_libraries(wiistero_hwtest PRIVATE wiistero fat wiiuse bte ogc m)
    find_program(WIISTERO_ELF2DOL elf2dol HINTS $ENV{DEVKITPRO}/tools/bin)
    if(WIISTERO_ELF2DOL)
        add_custom_command(TARGET wiistero_hwtest POST_BUILD
            COMMAND ${WIISTERO_ELF2DOL} $<TARGET_FILE:wiistero_hwtest> ${CMAKE_CURRENT_BINARY_DIR}/boot.dol
            COMMENT "Creating boot.dol")
    endif()
elseif(WIISTERO_HOMEBREW_PLATFORM STREQUAL "wiiu")
    # Wii U app: converted to an .rpx and a .wuhb (wiistero_wiiu_package, platforms/wiiu/platform.cmake).
    add_executable(wiistero_hwtest_wiiu wiiu_main.cpp)
    target_link_libraries(wiistero_hwtest_wiiu PRIVATE wiistero wut m)
    wiistero_wiiu_package(wiistero_hwtest_wiiu NAME "Wiistero hardware test" SHORTNAME "Wiistero test" AUTHOR "Wiistero")
elseif(WIISTERO_HOMEBREW_PLATFORM STREQUAL "vita")
    # Vita app: converted to a SELF and a VPK (wiistero_vita_package, platforms/vita/platform.cmake).
    wiistero_vita_add_debug_screen()
    add_executable(wiistero_hwtest_vita vita_main.cpp)
    target_link_libraries(wiistero_hwtest_vita PRIVATE wiistero wiistero_vita_debugscreen)
    wiistero_vita_package(wiistero_hwtest_vita TITLE_ID WSTR00002 NAME "Wiistero hardware test")
elseif(WIISTERO_HOMEBREW_PLATFORM STREQUAL "nds")
    message(STATUS "No hardware test app for the Nintendo DS yet")
else()
    # 3DS app: converted to a .3dsx with devkitPro's 3dsxtool.
    add_executable(wiistero_hwtest_3ds 3ds_main.cpp)
    target_link_libraries(wiistero_hwtest_3ds PRIVATE wiistero ctru m)
    find_program(WIISTERO_3DSXTOOL 3dsxtool HINTS $ENV{DEVKITPRO}/tools/bin)
    if(WIISTERO_3DSXTOOL)
        add_custom_command(TARGET wiistero_hwtest_3ds POST_BUILD
            COMMAND ${WIISTERO_3DSXTOOL} $<TARGET_FILE:wiistero_hwtest_3ds> ${CMAKE_CURRENT_BINARY_DIR}/wiistero_hwtest_3ds.3dsx
            COMMENT "Creating wiistero_hwtest_3ds.3dsx")
    endif()
endif()
