# Dependency Inventory

This document records all third-party libraries, system frameworks, and pinned `FetchContent` fallbacks used by the Tetris C++20 client (updated at Milestone M1.1).

## 1. Native C++ Client Dependencies

| Dependency | Resolved Version (macOS Local) | Pinned Fallback (`FetchContent`) & SHA-256 | License | Header / Linkage Policy | Security & Protocol Notes |
|---|---|---|---|---|---|
| **SDL3** | System `3.4.16` (`/opt/homebrew/lib/cmake/SDL3`) | `release-3.4.16` (`https://codeload.github.com/libsdl-org/SDL/tar.gz/refs/tags/release-3.4.16`, `SHA256=c2ee715e42ec520c4d11fd8d249ef1d2b2baf4ad31148b72b3b000276c0b3633`) | zlib | `find_package(SDL3 3.2 CONFIG QUIET)` else static `FetchContent` (`SDL_SHARED=OFF`, `SDL_STATIC=ON`, `SDL_TEST_LIBRARY=OFF`) | Provides windowing, `SDL_GPU` (Metal/Vulkan/D3D12), audio, gamepad, and `SDL_OpenURL()` wrapped by `src/platform/BrowserOpen.*` (`https://` enforced unless `TETRIS_ALLOW_LOCALHOST_OAUTH` is enabled). |
| **FreeType** | System `2.14.x` (`libfreetype.6.dylib`) | `VER-2-14-3` (`https://codeload.github.com/freetype/freetype/tar.gz/refs/tags/VER-2-14-3`, `SHA256=dc49de6b01a266eef4876a4dd34d9842c475d3e28ff2eff63bd2fb760ab56261`) | FTL / GPLv2 | `find_package(Freetype QUIET)` else static `FetchContent` (`ZLIB/BZIP2/PNG/HARFBUZZ/BROTLI` disabled) | Rasterizes UI fonts (`TextRenderer`). |
| **glm** | Vendored (`deps/glm`) | Vendored in `deps/glm` | Happy Bunny / MIT | `target_include_directories(tetris_core SYSTEM PUBLIC deps)` | Header-only math library; attached as `SYSTEM` include. |
| **miniaudio** | Vendored (`src/Audio/miniaudio.h`) | Vendored in `src/Audio/miniaudio.h` | MIT-0 / Public Domain | Compiled into `tetris_core` (`src/Audio/miniaudio.c`) | Audio mixing backend (`AudioManager`). |
| **libcurl** | System Apple SDK `8.14.1` (`LIBCURL_VERSION_NUM=0x080e01`, `/usr/lib/libcurl.4.dylib`) | `curl-8.13.0.tar.xz` (`https://curl.se/download/curl-8.13.0.tar.xz`, `SHA256=4a093979a3c2d02de2fbc00549a32771007f2e78032c6faa5ecd2f7a9e152025`) | curl (MIT-like) | `find_package(CURL 8.11.0 QUIET)` + `try_compile` verifying `<curl/websockets.h>` (`CURLWS_BINARY`) and `LIBCURL_VERSION_NUM >= 0x080b00` (plus runtime `curl_version_info` check for `ws`/`wss`/`https`); fallback static `FetchContent` marked `SYSTEM ON` | Ubuntu 24.04 ships `8.5.0` without WebSockets, so Linux CI builds pinned `curl-8.13.0` statically against OpenSSL (`libssl-dev`). Windows builds `curl-8.13.0` statically with `CURL_USE_SCHANNEL=ON`. Fallback sets `HTTP_ONLY=ON`, `ENABLE_WEBSOCKETS=ON`, `BUILD_CURL_EXE=OFF`, `CURL_DISABLE_INSTALL=ON`, and disables `FTP/LDAP/LDAPS/TFTP/RTSP/DICT/TELNET/POP3/IMAP/SMTP/GOPHER/MQTT/SMB/FILE`, `LIBPSL`, `LIBIDN2`, `BROTLI`, `ZSTD`. Client enforces `CURLOPT_SSL_VERIFYPEER=1`, `CURLOPT_SSL_VERIFYHOST=2`, TLS >= 1.2. |
| **nlohmann/json** | System `3.11.2` (`/opt/anaconda3/share/cmake/nlohmann_json`) | `v3.12.0` (`https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz`, `SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa`) | MIT | `find_package(nlohmann_json 3.11 CONFIG QUIET)` else `FetchContent` (`JSON_BuildTests=OFF`, `JSON_Install=OFF`, `JSON_SystemInclude=ON`, `SYSTEM ON`) | Header-only JSON parser/serializer. Inputs are size-bounded and parsed with exceptions disabled (`json::parse(..., nullptr, false)`). |
| **OS Crypto & Credential Store** | macOS SDK (`Security.framework`, `CoreFoundation.framework`, `CommonCrypto`) | Native platform SDKs (Linux `OpenSSL::Crypto` + optional `pkg-config` `libsecret-1`; Windows `bcrypt` + `advapi32` + `ws2_32`) | OS / OpenSSL 3.0 / LGPL-2.1 (`libsecret-1` dynamic) | Linked via `tetris_platform_deps` interface target | SHA-256 (`CC_SHA256` / `BCrypt` / `OpenSSL EVP`), CSPRNG (`SecRandomCopyBytes` / `BCryptGenRandom` / `RAND_bytes`), and OS credential storage (`SecItem*` / `CredWriteW` / `libsecret`). Linux fallback to `0600` XDG credential files when D-Bus Secret Service is unavailable sets `IsReducedSecurityFallback() == true` so UI can warn the user. |

## 2. Decoupling & Compiler Policy Verification

- **Strict Warnings (`tetris_strict_warnings`)**: All first-party C++ targets compile cleanly with `-Wall -Wextra -Wpedantic -Wimplicit-int-float-conversion -Wfloat-conversion -Wnarrowing -Werror` (Clang) / `/W4 /WX` (MSVC). All third-party headers are attached as `SYSTEM` includes so external headers do not trigger `-Werror`.
- **`score_tests` Decoupling**: `score_tests` (`tests/HighScores.cpp`) links only `libc++.1.dylib` and `libSystem.B.dylib` on macOS (verified via `otool -L`), with zero dependencies on `SDL3`, `libcurl`, `nlohmann_json`, or `src/platform/`.
- **Zero Custom Primitives**: No custom TLS, cryptography, HTTP client, WebSocket framing, or JSON parsers are implemented.
- **No Embedded Secrets**: `TETRIS_ALLOW_LOCALHOST_OAUTH` defaults to `OFF`; no OAuth client secrets or API keys exist in source or binaries.

## 3. macOS Binary-Size Impact (`Tetris` Debug Build, arm64)

Measured on macOS (`CMAKE_BUILD_TYPE=Debug`) before and after Milestone M1.1 (`src/platform/` + `libcurl` + `nlohmann_json` + `Security.framework` + `CoreFoundation.framework`):

| Binary Artifact | Baseline (Before M1.1) | After M1.1 | Delta |
|---|---:|---:|---:|
| `build/bin/Tetris` | `8,780,040` bytes (8.37 MiB) | `8,796,584` bytes (8.39 MiB) | `+16,544` bytes (`+16.16 KiB`, `+0.19%`) |
| `build/bundle.noindex/Tetris.app/Contents/MacOS/Tetris` | `8,729,168` bytes (8.32 MiB) | `8,745,616` bytes (8.34 MiB) | `+16,448` bytes (`+16.06 KiB`, `+0.19%`) |

`otool -L build/bin/Tetris` dynamic linkage after M1.1:
- `/opt/homebrew/opt/sdl3/lib/libSDL3.0.dylib`
- `/opt/homebrew/opt/freetype/lib/libfreetype.6.dylib`
- `/usr/lib/libcurl.4.dylib`
- `/System/Library/Frameworks/Security.framework/Versions/A/Security`
- `/System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation`
- `/opt/homebrew/opt/llvm/lib/c++/libc++.1.dylib`
- `/usr/lib/libSystem.B.dylib`

*(Estimated static fallback size on Windows/Linux where `curl-8.13.0` is compiled statically with `HTTP_ONLY=ON` and `ENABLE_WEBSOCKETS=ON`: ~450–600 KiB.)*

## 4. Backend Runtime Dependencies (`backend/`, Planned M1.2)

- **Runtime**: **0 KB** external runtime dependencies (uses Cloudflare Workers built-in `crypto.subtle`, `Response.json`, D1, R2, and SQLite Durable Objects WebSocket Hibernation API).
- **DevDependencies**: To be pinned and documented in M1.2 (`wrangler`, `typescript`, `@cloudflare/workers-types`, `vitest`, `@cloudflare/vitest-pool-workers`).
