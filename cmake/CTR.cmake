enable_language(C)
set(N3DS ON)
set(SDL_STATIC ON)
set(SDL_SHARED OFF)
set(SDL_TEST_LIBRARY OFF)
set(SDL_EXAMPLES OFF)
set(SDLTTF_PLUTOSVG OFF)
set(SDLTTF_SAMPLES OFF)
set(SDLIMAGE_SAMPLES OFF)
set(SDLIMAGE_TESTS OFF)
set(BUILD_SHARED_LIBS OFF)
set(SDLIMAGE_BACKEND_STB ON)
set(SDLIMAGE_BACKEND_IMAGEIO OFF)

set(SDLIMAGE_ANI OFF)
set(SDLIMAGE_AVIF OFF)
set(SDLIMAGE_BMP ON)
set(SDLIMAGE_GIF OFF)
set(SDLIMAGE_JPG ON) # really, we only need jpg
set(SDLIMAGE_JXL OFF)
set(SDLIMAGE_LBM OFF)
set(SDLIMAGE_PCX OFF)
set(SDLIMAGE_PNG OFF)
set(SDLIMAGE_PNM OFF)
set(SDLIMAGE_QOI OFF)
set(SDLIMAGE_SVG OFF)
set(SDLIMAGE_TGA OFF)
set(SDLIMAGE_TIF OFF)
set(SDLIMAGE_WEBP OFF)
set(SDLIMAGE_XCF OFF)
set(SDLIMAGE_XPM OFF)
set(SDLIMAGE_XV OFF)

set(SDLTTF_VENDORED OFF)
set(SDLTTF_HARFBUZZ OFF)

add_subdirectory(vendored/SDL EXCLUDE_FROM_ALL)
add_subdirectory(vendored/SDL_image EXCLUDE_FROM_ALL)
add_subdirectory(vendored/SDL_ttf EXCLUDE_FROM_ALL)
set(TH07_PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../Local Files/th7-3ds" CACHE PATH "Local TH07 data")
list(APPEND SOURCES
    src/ctr/Renderer.cpp
    src/ctr/Textures.cpp
    src/ctr/Display.cpp
    src/ctr/Menu.cpp
    src/ctr/Selection.cpp
    src/ctr/Training.cpp
    src/ctr/TrainingMenu.cpp
    src/ctr/PracticeArt.cpp
    src/ctr/FocusEffect.cpp
    src/ctr/GameplayHud.cpp
    src/ctr/BossBar.cpp
    src/ctr/SpellHud.cpp
    src/ctr/Pause.cpp
    src/ctr/Audio.cpp
    src/ctr/SfxMixer.cpp
    src/ctr/SfxVoices.cpp
    src/ctr/MusicScreen.cpp
    src/ctr/Records.cpp
    src/ctr/Diagnostics.cpp
)
add_executable(th07 ${SOURCES})

target_include_directories(th07 PRIVATE src src/pbg4 "$ENV{DEVKITPRO}/portlibs/3ds/include")
target_compile_options(th07 PRIVATE -O3 -ffunction-sections -fdata-sections -fno-strict-aliasing)
target_link_options(th07 PRIVATE -Wl,--gc-sections -Wl,-Map,th07.map)
target_link_libraries(th07 PRIVATE SDL3_image::SDL3_image
    SDL3_ttf::SDL3_ttf SDL3::SDL3 citro3d freetype jpeg png bz2 z touhou_opendsp ctru m)
# Prismriver
set(PRISMRIVER_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/Prismriver" CACHE PATH
    "Prismriver source tree (may be shared across ports)")
add_subdirectory("${PRISMRIVER_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/external/Prismriver")
include("${PRISMRIVER_SOURCE_DIR}/cmake/OpenDSP.cmake")
include("${PRISMRIVER_SOURCE_DIR}/cmake/AssetConversion.cmake")
touhou_ctr_converter(th07 7)
option(TH07_EMBED_ASSETS "Embed prepared assets in an internal testing 3DSX" OFF)
set(BUNBUNMARU_EMBEDDED "${TH07_EMBED_ASSETS}")
add_subdirectory(external/Bunbunmaru)
target_link_libraries(th07 PRIVATE bunbunmaru)
# Vertex colors keep the D3D ARGB layout, and the shader swaps red and blue.
touhou_ctr_add_sprite_shader(th07 COLOR bgra VERTEX_LINEAR_EYE_FOG)
ctr_generate_smdh(OUTPUT th07.smdh NAME "Touhou 7" DESCRIPTION "Perfect Cherry Blossom" AUTHOR "ItsPoofy" ICON "${CMAKE_CURRENT_SOURCE_DIR}/tools/icon/icon.png")
set(TH07_ASSET_DIR "${TH07_PRIVATE}/assets" CACHE PATH "Converter-generated TH07 assets")
if(TH07_EMBED_ASSETS)
    get_filename_component(TH07_ASSET_DIR "${TH07_ASSET_DIR}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    if(NOT EXISTS "${TH07_ASSET_DIR}/asset-version.txt")
        message(FATAL_ERROR "TH07_ASSET_DIR must point to a complete converter-generated assets folder")
    endif()
    target_compile_definitions(th07 PRIVATE TH07_EMBED_ASSETS=1)
    file(GLOB_RECURSE TH07_EMBEDDED_FILES CONFIGURE_DEPENDS LIST_DIRECTORIES false "${TH07_ASSET_DIR}/*")
    dkp_add_asset_target(th07_romfs "${TH07_ASSET_DIR}")
    set_property(TARGET th07_romfs PROPERTY DKP_ASSET_FILES "${TH07_EMBEDDED_FILES}")
    ctr_create_3dsx(th07 SMDH th07.smdh ROMFS th07_romfs OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/th07-integrated.3dsx")
else()
    ctr_create_3dsx(th07 SMDH th07.smdh)
endif()
