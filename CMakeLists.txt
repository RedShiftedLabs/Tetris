cmake_minimum_required(VERSION 3.16)
project(Tetris)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)

if(APPLE)
    add_compile_definitions(GL_SILENCE_DEPRECATION)
endif()

add_subdirectory(deps/glfw)

find_package(OpenGL REQUIRED)

set(GLAD_SOURCES
    deps/glad/src/glad.c
)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS 
    src/*.cpp
    src/*.cxx
    src/*.cc
)

file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS 
    src/*.hpp 
    src/*.h
    src/*.hxx
)

add_executable(
    ${PROJECT_NAME} 
    ${SOURCES} 
    ${HEADERS} 
    ${GLAD_SOURCES}
)

target_include_directories(${PROJECT_NAME} PRIVATE 
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/deps
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/glad/include
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    glfw
    OpenGL::GL
)

if(APPLE)
    target_link_libraries(${PROJECT_NAME} PRIVATE
        "-framework Cocoa"
        "-framework IOKit"
        "-framework CoreFoundation"
    )
endif()