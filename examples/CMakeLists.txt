if(WIISTERO_HOMEBREW_PLATFORM STREQUAL "wii")
    # Wii executables: link against libogc and convert the ELF to a .dol with devkitPro's elf2dol.
    add_executable(wii_basic basic-room/wii_main.cpp)
    target_link_libraries(wii_basic PRIVATE wiistero fat wiiuse bte ogc m)
    find_program(WIISTERO_ELF2DOL elf2dol HINTS $ENV{DEVKITPRO}/tools/bin)
    if(WIISTERO_ELF2DOL)
        add_custom_command(TARGET wii_basic POST_BUILD
            COMMAND ${WIISTERO_ELF2DOL} $<TARGET_FILE:wii_basic> ${CMAKE_CURRENT_BINARY_DIR}/boot.dol)
    endif()
elseif(WIISTERO_HOMEBREW_PLATFORM STREQUAL "wiiu")
    # Wii U executable: link against WUT, then elf2rpl / wuhbtool (wiistero_wiiu_package, platforms/wiiu/platform.cmake).
    add_executable(basic_room_wiiu basic-room/wiiu_main.cpp)
    target_link_libraries(basic_room_wiiu PRIVATE wiistero wut m)
    wiistero_wiiu_package(basic_room_wiiu NAME "Wiistero basic room" SHORTNAME "Wiistero room" AUTHOR "Wiistero")
elseif(WIISTERO_HOMEBREW_PLATFORM STREQUAL "vita")
    # Vita executable: link against the VitaSDK stubs (via wiistero), then make a SELF and a VPK (wiistero_vita_package, platforms/vita/platform.cmake).
    wiistero_vita_add_debug_screen()
    add_executable(basic_room_vita basic-room/vita_main.cpp)
    target_link_libraries(basic_room_vita PRIVATE wiistero wiistero_vita_debugscreen)
    wiistero_vita_package(basic_room_vita TITLE_ID WSTR00001 NAME "Wiistero basic room")
elseif(WIISTERO_HOMEBREW_PLATFORM STREQUAL "nds")
    # Experimental DS (BlocksDS): the Wiistero smoke test and the demo game (a .nds ROM each; also builds on
    # Windows, see arena/CMakeLists.txt). libfat is built into libnds9 in BlocksDS.
    add_executable(basic_room_nds basic-room/nds_main.cpp)
    target_link_libraries(basic_room_nds PRIVATE wiistero)
    nds_create_rom(basic_room_nds NAME "Wiistero DS" SUBTITLE1 "Experimental Wiistero client"
                   SUBTITLE2 "github.com/faqro/wiistero")
    add_subdirectory(arena)
else()
    # 3DS executables: link against libctru and convert the ELF to a .3dsx with devkitPro's 3dsxtool.
    add_executable(basic_room_3ds basic-room/3ds_main.cpp)
    target_link_libraries(basic_room_3ds PRIVATE wiistero ctru m)
    find_program(WIISTERO_3DSXTOOL 3dsxtool HINTS $ENV{DEVKITPRO}/tools/bin)
    if(WIISTERO_3DSXTOOL)
        add_custom_command(TARGET basic_room_3ds POST_BUILD
            COMMAND ${WIISTERO_3DSXTOOL} $<TARGET_FILE:basic_room_3ds> ${CMAKE_CURRENT_BINARY_DIR}/basic_room_3ds.3dsx
            COMMENT "Creating basic_room_3ds.3dsx")
    endif()
endif()
