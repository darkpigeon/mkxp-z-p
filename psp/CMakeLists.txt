cmake_minimum_required(VERSION 3.11)
project(mkxpz_psp C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(MKXP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(RUBY_PSP_PREFIX "$ENV{HOME}/psp-work/ruby-3.1-psp-install" CACHE PATH "Installed PSP Ruby prefix")
set(GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${GEN_DIR}")

# Generate git-hash.h
file(WRITE "${GEN_DIR}/git-hash.h" "#ifndef MKXPZ_GIT_HASH\n#define MKXPZ_GIT_HASH \"psp-dev\"\n#endif\n")

# Generate embedded asset headers (.xxd) using mkxp-z's own embedtool.py
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(EMBEDTOOL "${MKXP_ROOT}/subprojects/common/embedtool.py")

function(embed_asset ASSET_FILE VAR_NAME OUT_NAME)
    set(OUT_FILE "${GEN_DIR}/${OUT_NAME}")
    add_custom_command(
        OUTPUT "${OUT_FILE}"
        COMMAND "${Python3_EXECUTABLE}" "${EMBEDTOOL}" "${MKXP_ROOT}/assets/${ASSET_FILE}" "${OUT_FILE}" "${VAR_NAME}"
        DEPENDS "${MKXP_ROOT}/assets/${ASSET_FILE}" "${EMBEDTOOL}"
        COMMENT "Embedding ${ASSET_FILE} -> ${OUT_NAME}"
    )
    list(APPEND EMBEDDED_HEADERS "${OUT_FILE}")
    set(EMBEDDED_HEADERS "${EMBEDDED_HEADERS}" PARENT_SCOPE)
endfunction()

set(EMBEDDED_HEADERS "")
embed_asset("icon.png"             "mkxp_assets_icon_png"             "icon.png.xxd")
embed_asset("gamecontrollerdb.txt" "mkxp_assets_gamecontrollerdb_txt" "gamecontrollerdb.txt.xxd")
embed_asset("liberation.ttf"       "mkxp_assets_liberation_ttf"       "liberation.ttf.xxd")

set(MKXP_SOURCES
    ${EMBEDDED_HEADERS}

    "${MKXP_ROOT}/src/main.cpp"
    "${MKXP_ROOT}/src/config.cpp"
    "${MKXP_ROOT}/src/eventthread.cpp"
    "${MKXP_ROOT}/src/sharedstate.cpp"

    # Audio (PSP sceAudio mixer + Media Engine MP3 + Vorbis + WAV)
    "${MKXP_ROOT}/src/audio/alstream.cpp"
    "${MKXP_ROOT}/src/audio/audio.cpp"
    "${MKXP_ROOT}/src/audio/audiostream.cpp"
    "${MKXP_ROOT}/src/audio/soundemitter.cpp"
    "${MKXP_ROOT}/src/audio/vorbissource.cpp"
    "${MKXP_ROOT}/src/audio/psp/psp-audio-mixer.cpp"
    "${MKXP_ROOT}/src/audio/psp/mp3source.cpp"

    # Crypto
    "${MKXP_ROOT}/src/crypto/rgssad.cpp"

    # Display core
    "${MKXP_ROOT}/src/display/autotiles.cpp"
    "${MKXP_ROOT}/src/display/autotilesvx.cpp"
    "${MKXP_ROOT}/src/display/bitmap.cpp"
    "${MKXP_ROOT}/src/display/font.cpp"
    "${MKXP_ROOT}/src/display/graphics.cpp"
    "${MKXP_ROOT}/src/display/plane.cpp"
    "${MKXP_ROOT}/src/display/sprite.cpp"
    "${MKXP_ROOT}/src/display/tilemap.cpp"
    "${MKXP_ROOT}/src/display/tilemapvx.cpp"
    "${MKXP_ROOT}/src/display/viewport.cpp"
    "${MKXP_ROOT}/src/display/window.cpp"
    "${MKXP_ROOT}/src/display/windowvx.cpp"

    "${MKXP_ROOT}/src/display/libnsgif/libnsgif.c"
    "${MKXP_ROOT}/src/display/libnsgif/lzw.c"

    # PSP GE display backend + backend-agnostic scene/atlas helpers
    "${MKXP_ROOT}/src/display/psp/psp-ge-backend.cpp"
    "${MKXP_ROOT}/src/display/psp/glstate.cpp"
    "${MKXP_ROOT}/src/display/psp/shader.cpp"
    "${MKXP_ROOT}/src/display/gl/scene.cpp"
    "${MKXP_ROOT}/src/display/gl/texpool.cpp"
    "${MKXP_ROOT}/src/display/gl/tileatlas.cpp"
    "${MKXP_ROOT}/src/display/gl/tileatlasvx.cpp"
    "${MKXP_ROOT}/src/display/gl/tilequad.cpp"
    "${MKXP_ROOT}/src/display/gl/vertex.cpp"

    # Etc, filesystem, input, net (stubbed on PSP), system, util
    "${MKXP_ROOT}/src/etc/etc.cpp"
    "${MKXP_ROOT}/src/etc/table.cpp"
    "${MKXP_ROOT}/src/filesystem/filesystem.cpp"
    "${MKXP_ROOT}/src/filesystem/filesystemImpl.cpp"
    "${MKXP_ROOT}/src/input/input.cpp"
    "${MKXP_ROOT}/src/input/keybindings.cpp"
    "${MKXP_ROOT}/src/net/LUrlParser.cpp"
    "${MKXP_ROOT}/src/net/net.cpp"
    "${MKXP_ROOT}/src/system/systemImpl.cpp"
    "${MKXP_ROOT}/src/system/psp-memlog.cpp"
    "${MKXP_ROOT}/psp/ruby/psp_encinit.c"
    "${MKXP_ROOT}/src/util/iniconfig.cpp"

    # Ruby MRI bindings
    "${MKXP_ROOT}/binding/binding-mri.cpp"
    "${MKXP_ROOT}/binding/binding-util.cpp"
    "${MKXP_ROOT}/binding/table-binding.cpp"
    "${MKXP_ROOT}/binding/etc-binding.cpp"
    "${MKXP_ROOT}/binding/bitmap-binding.cpp"
    "${MKXP_ROOT}/binding/font-binding.cpp"
    "${MKXP_ROOT}/binding/graphics-binding.cpp"
    "${MKXP_ROOT}/binding/input-binding.cpp"
    "${MKXP_ROOT}/binding/sprite-binding.cpp"
    "${MKXP_ROOT}/binding/viewport-binding.cpp"
    "${MKXP_ROOT}/binding/plane-binding.cpp"
    "${MKXP_ROOT}/binding/window-binding.cpp"
    "${MKXP_ROOT}/binding/tilemap-binding.cpp"
    "${MKXP_ROOT}/binding/audio-binding.cpp"
    "${MKXP_ROOT}/binding/module_rpg.cpp"
    "${MKXP_ROOT}/binding/filesystem-binding.cpp"
    "${MKXP_ROOT}/binding/windowvx-binding.cpp"
    "${MKXP_ROOT}/binding/tilemapvx-binding.cpp"
    "${MKXP_ROOT}/binding/http-binding.cpp"
)

add_executable(${PROJECT_NAME} ${MKXP_SOURCES})

# PSP override directories MUST come before src/display/gl and src/audio
target_include_directories(${PROJECT_NAME} PRIVATE
    "${GEN_DIR}"
    "${MKXP_ROOT}/src/display/psp"
    "${MKXP_ROOT}/src/audio/psp"
    "${MKXP_ROOT}"
    "${MKXP_ROOT}/src"
    "${MKXP_ROOT}/src/audio"
    "${MKXP_ROOT}/src/crypto"
    "${MKXP_ROOT}/src/display"
    "${MKXP_ROOT}/src/display/gl"
    "${MKXP_ROOT}/src/display/libnsgif"
    "${MKXP_ROOT}/src/display/libnsgif/utils"
    "${MKXP_ROOT}/src/etc"
    "${MKXP_ROOT}/src/filesystem"
    "${MKXP_ROOT}/src/filesystem/ghc"
    "${MKXP_ROOT}/src/input"
    "${MKXP_ROOT}/src/net"
    "${MKXP_ROOT}/src/system"
    "${MKXP_ROOT}/src/util"
    "${MKXP_ROOT}/src/util/sigslot"
    "${MKXP_ROOT}/src/util/sigslot/adapter"
    "${MKXP_ROOT}/binding"
    "${RUBY_PSP_PREFIX}/include/ruby-3.1.0"
    "${RUBY_PSP_PREFIX}/include/ruby-3.1.0/mipsel-psp"
    "${RUBY_PSP_PREFIX}/include"
    "${PSPDEV}/psp/include/SDL2"
    "${PSPDEV}/psp/include/freetype2"
    "${PSPDEV}/psp/include/pixman-1"
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    MKXPZ_VERSION="2.4.2-psp"
    MKXPZ_PSP=1
    SDL_MAIN_HANDLED=1
    MKXPZ_NO_HTTP=1
    MKXPZ_NO_UCHARDET=1
    MKXPZ_NO_THEORA=1
    MKXPZ_NO_FLUIDSYNTH=1
    MKXPZ_INIT_GL_LATER=1
    WORKDIR_CURRENT=1
    HAVE_NANOSLEEP=1
    MKXPZ_ALCDEVICE=ALCdevice_struct
    MKXPZ_TTF_FONT=TTF_Font
)

target_compile_options(${PROJECT_NAME} PRIVATE
    -O2 -G0
    -Wno-non-virtual-dtor -Wno-reorder -Wno-uninitialized
    -Wno-unknown-pragmas -Wno-stringop-truncation -Wno-sign-compare
    -Wno-unused-variable -Wno-unused-function
)

file(GLOB RUBY_EXT_LIBS "${RUBY_PSP_PREFIX}/lib/ruby-psp-exts/*.a")

target_link_libraries(${PROJECT_NAME} PRIVATE
    -Wl,--whole-archive
    "${RUBY_PSP_PREFIX}/lib/extinit.a"
    -Wl,--no-whole-archive
    -Wl,--start-group
    "${RUBY_PSP_PREFIX}/lib/libruby-static.a"
    "${RUBY_PSP_PREFIX}/lib/libenc.a"
    "${RUBY_PSP_PREFIX}/lib/libtrans.a"
    "${RUBY_PSP_PREFIX}/lib/libpsp_ruby_compat.a"
    ${RUBY_EXT_LIBS}
    SDL2_image SDL2_ttf SDL2 GL
    freetype harfbuzz png16 jpeg turbojpeg
    physfs pixman-1
    vorbisfile vorbis ogg mpg123
    yaml xxhash bz2 z
    pthread pthreadglue atomic stdc++ m
    pspgu pspvram pspvfpu pspdebug
    -Wl,--end-group
    pspge pspdisplay pspctrl psphprm pspaudio pspmp3 pspaudiocodec
    psppower pspnet pspnet_inet pspnet_resolver psprtc psputility
)

create_pbp_file(
    TARGET ${PROJECT_NAME}
    ICON_PATH NULL
    BACKGROUND_PATH NULL
    PREVIEW_PATH NULL
    TITLE "mkxp-z PSP"
    VERSION 01.00
    MEMSIZE 1
    BUILD_PRX
)
