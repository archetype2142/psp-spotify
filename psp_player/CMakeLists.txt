cmake_minimum_required(VERSION 3.11)
project(psp_player C)
set(CMAKE_TOOLCHAIN_FILE $ENV{PSPDEV}/share/psp-cmake/psp.cmake)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)
set(SRC_FILES
    src/main.c
    src/main_screen.c
    src/sync_screen.c
    src/network.c
    src/ui.c
    src/ui_play.c
    src/player.c
)
add_executable(${PROJECT_NAME} ${SRC_FILES})
target_link_libraries(${PROJECT_NAME} PRIVATE
    pspdebug
    pspdisplay
    pspctrl
    pspge
    pspgu
    pspgum
    intrafont
    pspaudio
    pspmp3
    pspjpeg
    psputility
    pspwlan
    pspnet
    pspnet_inet
    pspnet_apctl
)
# Generate EBOOT.PBP
create_pbp_file(
    TARGET ${PROJECT_NAME}
    ICON_PATH NULL
    BACKGROUND_PATH NULL
    PREVIEW_PATH NULL
    TITLE ${PROJECT_NAME}
    VERSION 01.00
)