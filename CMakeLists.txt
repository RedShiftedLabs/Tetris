cmake_minimum_required(VERSION 3.26)
project(Tetris LANGUAGES C CXX)

include(cmake/Dependencies.cmake)
find_package(Threads REQUIRED)

add_executable(Tetris WIN32
    src/Core/main.cpp
    src/Core/Application.cpp
    src/Core/HighScoreManager.cpp
    src/Core/InputManager.cpp
    src/Core/Paths.cpp
    src/Audio/AudioManager.cpp
    src/Audio/miniaudio.c
    src/Graphics/ParticleSystem.cpp
    src/Graphics/Renderer.cpp
    src/Graphics/RenderUtils.cpp
    src/Graphics/Shader.cpp
    src/Graphics/TextRenderer.cpp
    src/Logic/Grid.cpp
    src/Logic/PieceGenerator.cpp
    src/Logic/TetrisCell.cpp
    src/Logic/TetrisGame.cpp
    src/Logic/Tetromino.cpp
    src/States/GameStateManager.cpp
    src/States/GameplayState.cpp
    src/States/MainMenuState.cpp
    src/States/SettingsState.cpp
    src/UI/Button.cpp
    src/UI/Theme.cpp
    src/UI/UI.cpp
    deps/glad/src/glad.c
)
target_compile_features(Tetris PRIVATE cxx_std_20)
set_target_properties(Tetris PROPERTIES
    CXX_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
target_include_directories(Tetris PRIVATE
    src src/Core src/Audio src/Graphics src/Logic src/States src/UI
)
target_include_directories(Tetris SYSTEM PRIVATE deps deps/glad/include)

# OpenGL entry points are loaded at runtime by GLAD through SDL.
target_link_libraries(Tetris PRIVATE
    SDL3::SDL3 Freetype::Freetype Threads::Threads ${CMAKE_DL_LIBS}
)

if(APPLE)
    # Keep the linker's signature intact by avoiding install-time RPATH edits.
    set_target_properties(Tetris PROPERTIES
        BUILD_WITH_INSTALL_RPATH ON
        INSTALL_RPATH_USE_LINK_PATH ON
    )
elseif(WIN32)
    target_compile_definitions(Tetris PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

if(MINGW AND NOT TETRIS_USE_SYSTEM_LIBS)
    target_link_options(Tetris PRIVATE -static)
endif()
if(MSVC)
    target_compile_options(Tetris PRIVATE /utf-8 "$<$<COMPILE_LANGUAGE:CXX>:/W4>")
else()
    target_compile_options(Tetris PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic>")
endif()

# Run even on asset-only changes, including for multi-config generators.
add_custom_target(tetris_data
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/data" "$<TARGET_FILE_DIR:Tetris>/data"
    VERBATIM
)
add_dependencies(Tetris tetris_data)

install(TARGETS Tetris RUNTIME DESTINATION bin)
install(DIRECTORY data DESTINATION bin PATTERN ".DS_Store" EXCLUDE
    PATTERN "highscores.txt" EXCLUDE)

include(CTest)
if(BUILD_TESTING)
    add_executable(score_tests tests/HighScores.cpp src/Core/HighScoreManager.cpp)
    target_compile_features(score_tests PRIVATE cxx_std_20)
    target_include_directories(score_tests PRIVATE src/Core)
    add_test(NAME high_scores COMMAND score_tests)

    # Run outside bin/ so a working-directory dependency fails the test.
    add_test(NAME startup COMMAND Tetris --smoke-test)
    set_tests_properties(startup PROPERTIES LABELS display TIMEOUT 30
        FAIL_REGULAR_EXPRESSION "Failed to load Audios/")
endif()
