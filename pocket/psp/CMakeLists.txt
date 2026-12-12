cmake_minimum_required(VERSION 3.11)
project(pocket C)

add_executable(pocket src/main.c src/gfx.c src/net.c)

include(FindPkgConfig)
pkg_search_module(SDL2 REQUIRED sdl2)
pkg_search_module(SDL2_TTF REQUIRED SDL2_ttf)
pkg_search_module(SDL2_GFX REQUIRED SDL2_gfx)

target_compile_options(pocket PRIVATE -O2 -Wall)
target_include_directories(pocket PRIVATE ${SDL2_INCLUDE_DIRS} ${SDL2_TTF_STATIC_INCLUDE_DIRS} ${SDL2_GFX_INCLUDE_DIRS})
target_link_libraries(pocket PRIVATE
    ${SDL2_TTF_STATIC_LIBRARIES}
    ${SDL2_GFX_LIBRARIES}
    ${SDL2_LIBRARIES}
    pspnet pspnet_inet pspnet_apctl pspnet_resolver psputility pspaudio psprtc psppower
)

if(PSP)
    create_pbp_file(
        TARGET pocket
        ICON_PATH ${CMAKE_SOURCE_DIR}/assets/ICON0.PNG
        BACKGROUND_PATH NULL
        PREVIEW_PATH NULL
        TITLE "Pocket"
        VERSION 01.00
    )
endif()
