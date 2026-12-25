cmake_minimum_required(VERSION 3.26)
project(Tetris LANGUAGES C CXX)

include(cmake/Dependencies.cmake)
include(cmake/GameAssets.cmake)
find_package(Threads REQUIRED)

add_library(tetris_core STATIC
    src/Core/Application.cpp
    src/Core/Controls.cpp
    src/Core/HighScoreManager.cpp
    src/Core/InputManager.cpp
    src/Core/Paths.cpp
    src/Core/Profile.cpp
    src/Core/RaceLink.cpp
    src/Core/Replay.cpp
    src/Core/RunStore.cpp
    src/Audio/AudioManager.cpp
    src/Audio/miniaudio.c
    src/Graphics/ParticleSystem.cpp
    src/Graphics/Renderer.cpp
    src/Graphics/RenderUtils.cpp
    src/Graphics/Shader.cpp
    src/Graphics/TextRenderer.cpp
    src/Logic/BotPlayer.cpp
    src/Logic/Grid.cpp
    src/Logic/PieceGenerator.cpp
    src/Logic/Race.cpp
    src/Logic/TetrisCell.cpp
    src/Logic/TetrisGame.cpp
    src/Logic/Tetromino.cpp
    src/States/GameStateManager.cpp
    src/States/GameplayState.cpp
    src/States/GuideState.cpp
    src/States/MainMenuState.cpp
    src/States/SettingsState.cpp
    src/States/VersusState.cpp
    src/UI/Button.cpp
    src/UI/Theme.cpp
    src/UI/UI.cpp
)
target_compile_features(tetris_core PUBLIC cxx_std_20)
set_target_properties(tetris_core PROPERTIES CXX_EXTENSIONS OFF)
add_executable(Tetris WIN32 src/Core/main.cpp)
target_link_libraries(Tetris PRIVATE tetris_core)
set_target_properties(Tetris PROPERTIES
    CXX_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
target_include_directories(tetris_core PUBLIC
    src src/Core src/Audio src/Graphics src/Logic src/States src/UI
)
target_include_directories(tetris_core SYSTEM PUBLIC deps)

# Recompile GPU shaders automatically when shader sources change and tools exist.
find_package(Python3 COMPONENTS Interpreter QUIET)
file(GLOB gpu_shader_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.vert"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.frag"
)
if(Python3_FOUND AND gpu_shader_sources)
    add_custom_target(tetris_shaders
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/CompileShaders.py"
                --src "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                --out "${CMAKE_CURRENT_SOURCE_DIR}/data/shaders"
        DEPENDS ${gpu_shader_sources} "${CMAKE_CURRENT_SOURCE_DIR}/scripts/CompileShaders.py"
        COMMENT "Updating compiled SDL_GPU shaders"
        VERBATIM
    )
endif()

# Native GPU rendering (Metal / Vulkan / D3D12) through SDL3's SDL_GPU API.
target_link_libraries(tetris_core PUBLIC
    SDL3::SDL3 Freetype::Freetype Threads::Threads ${CMAKE_DL_LIBS}
)

if(APPLE)
    # Keep the command-line executable and give Finder its own app bundle.
    add_executable(TetrisApp MACOSX_BUNDLE src/Core/main.cpp packaging/Tetris.icns)
    target_link_libraries(TetrisApp PRIVATE tetris_core)
    set_target_properties(TetrisApp PROPERTIES
        OUTPUT_NAME Tetris
        CXX_EXTENSIONS OFF
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bundle.noindex"
        MACOSX_BUNDLE_BUNDLE_NAME Tetris
        MACOSX_BUNDLE_GUI_IDENTIFIER com.redshiftedlabs.Tetris
        MACOSX_BUNDLE_ICON_FILE Tetris.icns
    )
    set_source_files_properties(packaging/Tetris.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    # SDL_GetBasePath() points to Contents/Resources in a macOS bundle.
    file(GLOB_RECURSE bundle_assets CONFIGURE_DEPENDS "data/*")
    list(FILTER bundle_assets INCLUDE REGEX "${game_asset_pattern}")
    foreach(asset IN LISTS bundle_assets)
        file(RELATIVE_PATH relative "${CMAKE_CURRENT_SOURCE_DIR}" "${asset}")
        get_filename_component(dir "${relative}" DIRECTORY)
        set_source_files_properties("${asset}" PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/${dir}")
    endforeach()
    target_sources(TetrisApp PRIVATE ${bundle_assets})
    if(NOT CMAKE_GENERATOR STREQUAL "Xcode")
        # The linker's ad hoc signature covers only the executable. Sync clean
        # assets and sign the complete bundle whenever its icon or data changes.
        set_property(TARGET TetrisApp APPEND PROPERTY LINK_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/packaging/Tetris.icns" ${bundle_assets})
        add_custom_command(TARGET TetrisApp POST_BUILD
            COMMAND "${CMAKE_COMMAND}" "-Ddestination=$<TARGET_BUNDLE_DIR:TetrisApp>/Contents/Resources"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GameAssets.cmake"
            COMMAND /usr/bin/codesign --force --sign - "$<TARGET_BUNDLE_DIR:TetrisApp>"
            VERBATIM)
    endif()
    install(TARGETS TetrisApp BUNDLE DESTINATION .)

    option(TETRIS_INSTALL_MACOS_APP "Install Tetris.app in /Applications after each build" ON)
    if(TETRIS_INSTALL_MACOS_APP)
        add_dependencies(Tetris TetrisApp)
        add_custom_command(TARGET TetrisApp POST_BUILD
            COMMAND /bin/sh "${CMAKE_CURRENT_SOURCE_DIR}/cmake/InstallMacApp.sh"
                    "$<TARGET_BUNDLE_DIR:TetrisApp>" "/Applications" "$ENV{HOME}/Applications"
            COMMENT "Removing older builds and installing Tetris.app in /Applications"
            VERBATIM)
    endif()

    # Keep the linker's signature intact by avoiding install-time RPATH edits.
    set_target_properties(Tetris TetrisApp PROPERTIES
        BUILD_WITH_INSTALL_RPATH ON
        INSTALL_RPATH_USE_LINK_PATH ON
    )
elseif(WIN32)
    enable_language(RC)
    target_sources(Tetris PRIVATE packaging/Tetris.rc)
    target_include_directories(Tetris PRIVATE packaging)
    set_source_files_properties(packaging/Tetris.rc PROPERTIES
        OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/Tetris.ico")
    target_link_libraries(tetris_core PUBLIC ws2_32)
    target_compile_definitions(tetris_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    install(FILES packaging/com.redshiftedlabs.Tetris.desktop DESTINATION share/applications)
    install(FILES packaging/Tetris.png DESTINATION share/icons/hicolor/512x512/apps
        RENAME com.redshiftedlabs.Tetris.png)
endif()

if(MINGW AND NOT TETRIS_USE_SYSTEM_LIBS)
    target_link_options(Tetris PRIVATE -static)
endif()
if(MSVC)
    target_compile_options(tetris_core PRIVATE /utf-8 "$<$<COMPILE_LANGUAGE:CXX>:/W4>")
else()
    target_compile_options(tetris_core PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic>")
endif()

# Run even on asset-only changes, including for multi-config generators.
add_custom_target(tetris_data
    COMMAND "${CMAKE_COMMAND}" "-Ddestination=$<TARGET_FILE_DIR:Tetris>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GameAssets.cmake"
    VERBATIM
)
add_dependencies(Tetris tetris_data)
if(TARGET tetris_shaders)
    add_dependencies(tetris_data tetris_shaders)
    if(TARGET TetrisApp)
        add_dependencies(TetrisApp tetris_shaders)
    endif()
endif()

install(TARGETS Tetris RUNTIME DESTINATION bin)
install(DIRECTORY data DESTINATION bin FILES_MATCHING REGEX "${game_asset_pattern}")

include(CTest)
if(BUILD_TESTING)
    add_executable(score_tests tests/HighScores.cpp src/Core/HighScoreManager.cpp)
    target_compile_features(score_tests PRIVATE cxx_std_20)
    target_include_directories(score_tests PRIVATE src/Core)
    add_test(NAME high_scores COMMAND score_tests)

    add_executable(gameplay_tests tests/Gameplay.cpp)
    target_link_libraries(gameplay_tests PRIVATE tetris_core)
    add_test(NAME gameplay COMMAND gameplay_tests)
    add_executable(audio_tests tests/Audio.cpp)
    target_link_libraries(audio_tests PRIVATE tetris_core)
    set_target_properties(audio_tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    add_dependencies(audio_tests tetris_data)
    add_test(NAME audio_mix COMMAND audio_tests)
    add_executable(run_store_tests tests/RunStore.cpp)
    target_link_libraries(run_store_tests PRIVATE tetris_core)
    add_test(NAME saved_runs COMMAND run_store_tests)
    add_executable(gamepad_tests tests/Gamepads.cpp)
    target_link_libraries(gamepad_tests PRIVATE tetris_core)
    add_test(NAME gamepads COMMAND gamepad_tests)
    add_executable(network_tests tests/Network.cpp)
    target_link_libraries(network_tests PRIVATE tetris_core)
    add_test(NAME versus_loopback COMMAND network_tests)
    set_tests_properties(versus_loopback PROPERTIES TIMEOUT 15)

    # Run outside bin/ so a working-directory dependency fails the test.
    add_test(NAME startup COMMAND Tetris --smoke-test)
    set(startup_tests startup)
    if(APPLE)
        add_test(NAME bundle_startup COMMAND TetrisApp --smoke-test)
        list(APPEND startup_tests bundle_startup)
    endif()
    set_tests_properties(${startup_tests} PROPERTIES LABELS display TIMEOUT 30
        FAIL_REGULAR_EXPRESSION "Failed to load Audios/;Failed to load window icon;SDL_CreateGPUShader failed;SDL_CreateGPUDevice failed")
endif()

# Optional art tooling. The normal game build uses checked-in icon files.
add_executable(render_icon EXCLUDE_FROM_ALL tools/RenderIcon.cpp)
target_link_libraries(render_icon PRIVATE tetris_core)
