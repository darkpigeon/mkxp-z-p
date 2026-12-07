cmake_minimum_required(VERSION 3.11)
project(mkxpz_hello C)

add_executable(${PROJECT_NAME} main.c)
target_compile_options(${PROJECT_NAME} PRIVATE -O2 -G0 -Wall -std=gnu99)
target_link_libraries(${PROJECT_NAME} PRIVATE
    pspgu pspge pspdisplay pspctrl psppower
)

create_pbp_file(
    TARGET ${PROJECT_NAME}
    ICON_PATH NULL
    BACKGROUND_PATH NULL
    PREVIEW_PATH NULL
    TITLE "mkxp-z PSP hello"
    VERSION 01.00
    MEMSIZE 1
    BUILD_PRX
)
