include(FetchContent)

# Use static builds on Windows by default so the game doesn't need extra DLLs.
if(WIN32)
    set(system_default OFF)
else()
    set(system_default ON)
endif()
option(TETRIS_USE_SYSTEM_LIBS "Look for installed SDL3, FreeType, libcurl, and nlohmann_json before downloading" ${system_default})

if(MSVC AND NOT TETRIS_USE_SYSTEM_LIBS AND NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(TETRIS_USE_SYSTEM_LIBS)
    find_package(SDL3 3.2 CONFIG QUIET)
    find_package(Freetype QUIET)
    # Require >= 8.11.0 here so older distro curl (e.g., Ubuntu 24.04 8.5.0) does not
    # register CURL::libcurl before the pinned FetchContent fallback.
    find_package(CURL 8.11.0 QUIET)
    find_package(nlohmann_json 3.11 CONFIG QUIET)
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

set(_tetris_system_curl_ok FALSE)
if(TARGET CURL::libcurl)
    try_compile(TETRIS_SYSTEM_CURL_OK
        SOURCE_FROM_CONTENT tetris_curl_ws_check.c
"#include <curl/curl.h>
#include <curl/websockets.h>
#if !defined(LIBCURL_VERSION_NUM) || LIBCURL_VERSION_NUM < 0x080b00
#error \"libcurl >= 8.11.0 is required for WebSocket support\"
#endif
int main(void) {
    return (int)CURLWS_BINARY;
}
"
        LINK_LIBRARIES CURL::libcurl
    )
    if(TETRIS_SYSTEM_CURL_OK)
        set(_tetris_system_curl_ok TRUE)
    endif()
endif()

if(NOT _tetris_system_curl_ok)
    if(TARGET CURL::libcurl)
        message(FATAL_ERROR "System CURL::libcurl is >= 8.11.0 but failed WebSocket header check (<curl/websockets.h> / CURLWS_BINARY); pass -DTETRIS_USE_SYSTEM_LIBS=OFF to build pinned static curl 8.13.0.")
    endif()

    set(_tetris_had_build_testing OFF)
    if(DEFINED BUILD_TESTING)
        set(_tetris_had_build_testing ON)
        set(_tetris_prev_build_testing "${BUILD_TESTING}")
    endif()
    set(BUILD_TESTING OFF)

    set(BUILD_SHARED_LIBS OFF)
    set(BUILD_STATIC_LIBS ON)
    set(BUILD_CURL_EXE OFF)
    set(CURL_DISABLE_INSTALL ON)
    set(HTTP_ONLY ON)
    set(ENABLE_WEBSOCKETS ON)
    set(CURL_DISABLE_WEBSOCKETS OFF)
    foreach(proto IN ITEMS FTP LDAP LDAPS TFTP RTSP DICT TELNET POP3 IMAP SMTP GOPHER MQTT SMB FILE)
        set(CURL_DISABLE_${proto} ON)
    endforeach()
    set(CURL_USE_LIBPSL OFF)
    set(USE_LIBIDN2 OFF)
    # curl's three-state dependency options read the cache. Avoid picking up
    # optional Homebrew libraries on the machine building a portable app.
    set(CURL_BROTLI OFF CACHE STRING "Use Brotli in bundled curl")
    set(CURL_ZSTD OFF CACHE STRING "Use Zstd in bundled curl")
    set(CURL_ZLIB OFF CACHE STRING "Use zlib in bundled curl")
    set(CURL_USE_LIBSSH2 OFF)
    set(USE_NGHTTP2 OFF)
    set(BUILD_LIBCURL_DOCS OFF)
    set(BUILD_MISC_DOCS OFF)
    set(ENABLE_CURL_MANUAL OFF)

    if(WIN32)
        set(CURL_USE_SCHANNEL ON)
        set(CURL_USE_OPENSSL OFF)
    elseif(APPLE)
        set(CURL_USE_SECTRANSP ON)
        set(CURL_USE_OPENSSL OFF)
    else()
        set(CURL_USE_OPENSSL ON)
    endif()

    FetchContent_Declare(curl
        URL https://curl.se/download/curl-8.13.0.tar.xz
        URL_HASH SHA256=4a093979a3c2d02de2fbc00549a32771007f2e78032c6faa5ecd2f7a9e152025
    )
    FetchContent_MakeAvailable(curl)

    if(TARGET libcurl_static)
        set_property(TARGET libcurl_static PROPERTY SYSTEM ON)
    elseif(TARGET libcurl)
        set_property(TARGET libcurl PROPERTY SYSTEM ON)
    endif()

    if(_tetris_had_build_testing)
        set(BUILD_TESTING "${_tetris_prev_build_testing}")
    else()
        unset(BUILD_TESTING)
    endif()
endif()

if(NOT TARGET nlohmann_json::nlohmann_json)
    set(JSON_BuildTests OFF)
    set(JSON_Install OFF)
    set(JSON_SystemInclude ON)
    FetchContent_Declare(nlohmann_json
        URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
        URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
    )
    FetchContent_MakeAvailable(nlohmann_json)
    if(TARGET nlohmann_json)
        set_property(TARGET nlohmann_json PROPERTY SYSTEM ON)
    endif()
endif()

# Platform cryptography & native OS credential-store dependencies.
add_library(tetris_platform_deps INTERFACE)
if(APPLE)
    find_library(APPLE_SECURITY_FRAMEWORK Security REQUIRED)
    find_library(APPLE_COREFOUNDATION_FRAMEWORK CoreFoundation REQUIRED)
    target_link_libraries(tetris_platform_deps INTERFACE
        "${APPLE_SECURITY_FRAMEWORK}"
        "${APPLE_COREFOUNDATION_FRAMEWORK}"
    )
elseif(WIN32)
    target_link_libraries(tetris_platform_deps INTERFACE bcrypt advapi32 ws2_32)
else()
    find_package(OpenSSL REQUIRED)
    target_link_libraries(tetris_platform_deps INTERFACE OpenSSL::Crypto)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(LIBSECRET QUIET IMPORTED_TARGET libsecret-1)
        if(TARGET PkgConfig::LIBSECRET)
            target_link_libraries(tetris_platform_deps INTERFACE PkgConfig::LIBSECRET)
            target_compile_definitions(tetris_platform_deps INTERFACE TETRIS_HAVE_LIBSECRET=1)
        endif()
    endif()
endif()
