include(FetchContent)

# Use static builds on Windows by default so the game doesn't need extra DLLs.
if(WIN32)
    set(system_default OFF)
else()
    set(system_default ON)
endif()
option(TETRIS_USE_SYSTEM_LIBS "Look for installed SDL3 and FreeType before downloading" ${system_default})

if(MSVC AND NOT TETRIS_USE_SYSTEM_LIBS AND NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(TETRIS_USE_SYSTEM_LIBS)
    find_package(SDL3 3.2 CONFIG QUIET)
    find_package(Freetype QUIET)
endif()

if(NOT TARGET SDL3::SDL3)
    set(SDL_SHARED OFF)
    set(SDL_STATIC ON)
    set(SDL_TEST_LIBRARY OFF)
    FetchContent_Declare(SDL3
        URL https://codeload.github.com/libsdl-org/SDL/tar.gz/refs/tags/release-3.4.16
        URL_HASH SHA256=c2ee715e42ec520c4d11fd8d249ef1d2b2baf4ad31148b72b3b000276c0b3633
    )
    FetchContent_MakeAvailable(SDL3)
endif()

if(NOT TARGET Freetype::Freetype)
    set(BUILD_SHARED_LIBS OFF)
    set(SKIP_INSTALL_ALL ON)
    foreach(dep IN ITEMS ZLIB BZIP2 PNG HARFBUZZ BROTLI)
        set(FT_DISABLE_${dep} ON)
    endforeach()
    FetchContent_Declare(freetype
        URL https://codeload.github.com/freetype/freetype/tar.gz/refs/tags/VER-2-14-3
        URL_HASH SHA256=dc49de6b01a266eef4876a4dd34d9842c475d3e28ff2eff63bd2fb760ab56261
    )
    FetchContent_MakeAvailable(freetype)
    add_library(Freetype::Freetype ALIAS freetype)
endif()
