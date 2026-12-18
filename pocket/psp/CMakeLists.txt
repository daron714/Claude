cmake_minimum_required(VERSION 3.11)
project(pocket C ASM)

add_executable(pocket src/main.c src/gfx.c src/net.c src/library.c src/launch.c src/music.c src/retrotune.c src/console_art.c src/ark_stubs.S)

include(FindPkgConfig)
pkg_search_module(SDL2 REQUIRED sdl2)
pkg_search_module(SDL2_TTF REQUIRED SDL2_ttf)
pkg_search_module(SDL2_GFX REQUIRED SDL2_gfx)
pkg_search_module(SDL2_IMAGE REQUIRED SDL2_image)
pkg_search_module(SDL2_MIXER REQUIRED SDL2_mixer)

target_compile_options(pocket PRIVATE -O2 -Wall -Wno-format-truncation)
target_include_directories(pocket PRIVATE ${SDL2_INCLUDE_DIRS} ${SDL2_TTF_STATIC_INCLUDE_DIRS} ${SDL2_GFX_INCLUDE_DIRS} ${SDL2_IMAGE_STATIC_INCLUDE_DIRS} ${SDL2_MIXER_STATIC_INCLUDE_DIRS})
target_link_libraries(pocket PRIVATE
    ${SDL2_MIXER_STATIC_LIBRARIES}
    ${SDL2_IMAGE_STATIC_LIBRARIES}
    ${SDL2_TTF_STATIC_LIBRARIES}
    ${SDL2_GFX_LIBRARIES}
    ${SDL2_LIBRARIES}
    z pspnet pspnet_inet pspnet_apctl pspnet_resolver psputility pspaudio psprtc psppower
)

if(PSP)
    create_pbp_file(
        TARGET pocket
        ICON_PATH ${CMAKE_SOURCE_DIR}/assets/ICON0.PNG
        BACKGROUND_PATH NULL
        PREVIEW_PATH NULL
        TITLE "Pocket"
        VERSION 01.00
        MEMSIZE 1               # use all of the PSP-2000/3000's 64 MB, not the 32 MB default
    )
endif()
