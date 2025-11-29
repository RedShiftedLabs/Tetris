cmake_minimum_required(VERSION 3.16)
set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "Minimum OS X deployment version")
project(Tetris)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED True)

# Platform detection
if(WIN32)
    set(PLATFORM_WINDOWS TRUE)
elseif(APPLE)
    set(PLATFORM_MACOS TRUE)
elseif(UNIX)
    set(PLATFORM_LINUX TRUE)
endif()

# Platform-specific compile definitions
if(PLATFORM_MACOS)
    add_compile_definitions(GL_SILENCE_DEPRECATION)
endif()

if(PLATFORM_WINDOWS)
    # Enable Unicode support on Windows
    add_compile_definitions(UNICODE _UNICODE)

    # Fix Windows-specific issues
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# Custom function to copy data assets
function(copy_data_to_target TARGET_NAME SOURCE_DIR)
    add_custom_command(
        TARGET ${TARGET_NAME}
        POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
        "${SOURCE_DIR}"
        "$<TARGET_FILE_DIR:${TARGET_NAME}>/data"
        COMMENT "Copying data assets for ${TARGET_NAME}"
    )
endfunction()

# Add SDL2 subdirectory
add_subdirectory(deps/sdl2)

# Find required packages
find_package(OpenGL REQUIRED)

# Build FreeType as part of the project
set(FT_DISABLE_ZLIB ON CACHE BOOL "Disable zlib support in FreeType")
set(FT_DISABLE_BZIP2 ON CACHE BOOL "Disable bzip2 support in FreeType")
set(FT_DISABLE_PNG ON CACHE BOOL "Disable PNG support in FreeType")
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "Disable HarfBuzz support in FreeType")
set(FT_DISABLE_BROTLI ON CACHE BOOL "Disable Brotli support in FreeType")

add_subdirectory(deps/freetype)

# GLAD sources
set(GLAD_SOURCES
    deps/glad/src/glad.c
)

# Collect all source files
file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "src/*.cpp")

# Create executable
add_executable(
    ${PROJECT_NAME}
    ${SOURCES}
    ${GLAD_SOURCES}
)

# Copy data assets
copy_data_to_target(${PROJECT_NAME} "${CMAKE_CURRENT_SOURCE_DIR}/data")

# Include directories
target_include_directories(${PROJECT_NAME} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Core"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Graphics"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Audio"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Logic"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/States"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/UI"
    "${CMAKE_CURRENT_SOURCE_DIR}/deps"
    "${CMAKE_CURRENT_SOURCE_DIR}/deps/glad/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/deps/freetype/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/deps/miniaudio"
)

# Base libraries (common to all platforms)
target_link_libraries(${PROJECT_NAME} PRIVATE
    SDL3::SDL3
    OpenGL::GL
    freetype
)

# Platform-specific linking
if(PLATFORM_WINDOWS)
# Windows-specific libraries (if needed)
elseif(PLATFORM_MACOS)
    # Check if we are using Homebrew LLVM
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_CXX_COMPILER MATCHES "/opt/homebrew/opt/llvm")
        link_directories("/opt/homebrew/opt/llvm/lib/c++")
        target_link_libraries(${PROJECT_NAME} PRIVATE
            "-framework Cocoa"
            "-framework IOKit"
            "-framework CoreFoundation"
            "/opt/homebrew/opt/llvm/lib/c++/libc++.dylib"
        )
        # Add rpath to ensure the dylib is found at runtime
        set_target_properties(${PROJECT_NAME} PROPERTIES
            BUILD_RPATH "/opt/homebrew/opt/llvm/lib/c++"
            INSTALL_RPATH "/opt/homebrew/opt/llvm/lib/c++"
        )
    else()
        target_link_libraries(${PROJECT_NAME} PRIVATE
            "-framework Cocoa"
            "-framework IOKit"
            "-framework CoreFoundation"
        )
    endif()
elseif(PLATFORM_LINUX)
    target_link_libraries(${PROJECT_NAME} PRIVATE
        ${CMAKE_DL_LIBS} # For dynamic linking
    )

    # Link additional Linux system libraries if needed
    find_package(Threads REQUIRED)
    target_link_libraries(${PROJECT_NAME} PRIVATE Threads::Threads)

    # X11 libraries for Linux (if using X11)
    find_package(X11)

    if(X11_FOUND)
        target_link_libraries(${PROJECT_NAME} PRIVATE ${X11_LIBRARIES})
    endif()
endif()

# Compiler-specific settings
if(MSVC)
    # MSVC-specific settings
    target_compile_options(${PROJECT_NAME} PRIVATE /W4)

    # Set subsystem to console for proper console output
    set_target_properties(${PROJECT_NAME} PROPERTIES
        LINK_FLAGS "/SUBSYSTEM:CONSOLE"
    )
else()
    # GCC/Clang settings
    target_compile_options(${PROJECT_NAME} PRIVATE -Wall -Wextra -pedantic)

    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        target_compile_options(${PROJECT_NAME} PRIVATE -g -O0)
    else()
        target_compile_options(${PROJECT_NAME} PRIVATE -O3)
    endif()
endif()

# Set output directories for better organization
set_target_properties(${PROJECT_NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

# Platform-specific post-build steps
if(PLATFORM_WINDOWS)
    # On Windows, copy any required DLLs if using dynamic linking
    # This would depend on your specific Freetype installation
endif()

# Print configuration information
message(STATUS "Building for platform: ${CMAKE_SYSTEM_NAME}")
message(STATUS "C++ Standard: ${CMAKE_CXX_STANDARD}")
message(STATUS "Build Type: ${CMAKE_BUILD_TYPE}")

if(PLATFORM_WINDOWS)
    message(STATUS "Windows-specific configuration applied")
elseif(PLATFORM_MACOS)
    message(STATUS "macOS-specific configuration applied")
elseif(PLATFORM_LINUX)
    message(STATUS "Linux-specific configuration applied")
endif()