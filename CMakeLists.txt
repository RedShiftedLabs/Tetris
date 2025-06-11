cmake_minimum_required(VERSION 3.16)
project(Tetris)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)

if(APPLE)
    add_compile_definitions(GL_SILENCE_DEPRECATION)
endif()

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


add_subdirectory(deps/glfw)
find_package(OpenGL REQUIRED)
find_package(Freetype REQUIRED)


set(GLAD_SOURCES
    deps/glad/src/glad.c
)
file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "src/*.cpp")


add_executable(
    ${PROJECT_NAME} 
    ${SOURCES}
    ${GLAD_SOURCES}
)


copy_data_to_target(${PROJECT_NAME} "${CMAKE_CURRENT_SOURCE_DIR}/data")


target_include_directories(${PROJECT_NAME} PRIVATE 
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/deps"
    "${CMAKE_CURRENT_SOURCE_DIR}/deps/glad/include"
    ${FREETYPE_INCLUDE_DIRS}
)


target_link_libraries(${PROJECT_NAME} PRIVATE
    glfw
    OpenGL::GL
    ${FREETYPE_LIBRARIES}
)

if(APPLE)
    target_link_libraries(${PROJECT_NAME} PRIVATE
        "-framework Cocoa"
        "-framework IOKit"
        "-framework CoreFoundation"
    )
endif()