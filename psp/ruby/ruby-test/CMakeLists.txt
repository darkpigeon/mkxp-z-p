cmake_minimum_required(VERSION 3.11)
project(mkxpz_ruby_test C)

set(RUBY_PSP_PREFIX "$ENV{HOME}/psp-work/ruby-3.1-psp-install" CACHE PATH "Installed PSP Ruby prefix")

add_executable(${PROJECT_NAME} main.c)
target_include_directories(${PROJECT_NAME} PRIVATE
    "${RUBY_PSP_PREFIX}/include/ruby-3.1.0"
    "${RUBY_PSP_PREFIX}/include/ruby-3.1.0/mipsel-psp"
    "${RUBY_PSP_PREFIX}/include"
)
target_compile_options(${PROJECT_NAME} PRIVATE -O2 -G0 -Wall)

file(GLOB RUBY_EXT_LIBS "${RUBY_PSP_PREFIX}/lib/ruby-psp-exts/*.a")

target_link_libraries(${PROJECT_NAME} PRIVATE
    -Wl,--start-group
    "${RUBY_PSP_PREFIX}/lib/libruby-static.a"
    "${RUBY_PSP_PREFIX}/lib/extinit.a"
    "${RUBY_PSP_PREFIX}/lib/encinit.a"
    "${RUBY_PSP_PREFIX}/lib/libenc.a"
    "${RUBY_PSP_PREFIX}/lib/libtrans.a"
    "${RUBY_PSP_PREFIX}/lib/libpsp_ruby_compat.a"
    ${RUBY_EXT_LIBS}
    z yaml pthread pthreadglue atomic m
    -Wl,--end-group
    pspdebug pspdisplay pspge psppower pspnet pspnet_inet pspnet_resolver psprtc psputility
)

create_pbp_file(
    TARGET ${PROJECT_NAME}
    ICON_PATH NULL
    BACKGROUND_PATH NULL
    PREVIEW_PATH NULL
    TITLE "mkxp-z Ruby 3.1 PSP Test"
    VERSION 01.00
    MEMSIZE 1
    BUILD_PRX
)
