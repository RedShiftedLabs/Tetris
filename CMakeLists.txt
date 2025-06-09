cmake_minimum_required(VERSION 3.16)
project(Tetris)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)

if(APPLE)
    add_compile_definitions(GL_SILENCE_DEPRECATION)
endif()

add_subdirectory(deps/glfw)

find_package(OpenGL REQUIRED)

set(IMGUI_SOURCES
    deps/imgui/imgui.cpp
    deps/imgui/imgui_draw.cpp
    deps/imgui/imgui_tables.cpp
    deps/imgui/imgui_widgets.cpp
    deps/imgui/backends/imgui_impl_glfw.cpp
    deps/imgui/backends/imgui_impl_opengl3.cpp
)

set(GLAD_SOURCES
    deps/glad/src/glad.c
)

set(APP_SOURCES
    src/main.cpp
    src/Application.cpp
)

add_executable(App
    ${APP_SOURCES}
    ${IMGUI_SOURCES}
    ${GLAD_SOURCES}
)

target_include_directories(App PRIVATE
    src
    deps/glfw/include
    deps/glm
    deps/imgui
    deps/imgui/backends
    deps/glad/include
    deps/nlohmann_json
)

target_link_libraries(App PRIVATE
    glfw
    OpenGL::GL
)

if(APPLE)
    target_link_libraries(App PRIVATE
        "-framework Cocoa"
        "-framework IOKit"
        "-framework CoreFoundation"
    )
endif()