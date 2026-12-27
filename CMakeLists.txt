cmake_minimum_required(VERSION 3.26)
project(Tetris VERSION 1.0.0 LANGUAGES C CXX)

include(cmake/Dependencies.cmake)
include(cmake/GameAssets.cmake)
include(cmake/Signing.cmake)
find_package(Threads REQUIRED)

if(APPLE)
    set(TETRIS_CREDENTIAL_STORE_SRC src/platform/CredentialStore_mac.cpp)
elseif(WIN32)
    set(TETRIS_CREDENTIAL_STORE_SRC src/platform/CredentialStore_win.cpp)
else()
    set(TETRIS_CREDENTIAL_STORE_SRC src/platform/CredentialStore_linux.cpp)
endif()

add_library(tetris_core STATIC
    src/Core/Application.cpp
    src/Core/BinarySave.cpp
    src/Core/Controls.cpp
    src/Core/HighScoreManager.cpp
    src/Core/InputManager.cpp
    src/Core/Paths.cpp
    src/Core/Profile.cpp
    src/Core/RaceLink.cpp
    src/Core/Replay.cpp
    src/Core/RunStore.cpp
    src/platform/BrowserOpen.cpp
    src/platform/LoopbackHttpServer.cpp
    src/platform/PlatformCrypto.cpp
    ${TETRIS_CREDENTIAL_STORE_SRC}
    src/online/HttpClient.cpp
    src/online/AuthService.cpp
    src/online/SaveMerge.cpp
    src/online/SyncEngine.cpp
    src/online/LeaderboardService.cpp
    src/online/ReplayService.cpp
    src/online/WsClient.cpp
    src/online/MultiplayerService.cpp
    src/online/FriendsService.cpp
    src/online/OnlineClient.cpp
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
    src/States/PlayerSetupState.cpp
    src/States/SettingsState.cpp
    src/States/VersusState.cpp
    src/UI/Button.cpp
    src/UI/Avatar.cpp
    src/UI/SettingsWidgets.cpp
    src/UI/Theme.cpp
    src/UI/UI.cpp
    src/Seasonal/SeasonalClock.cpp
    src/Seasonal/SeasonalAudio.cpp
    src/Seasonal/EasterEggs.cpp
    src/Seasonal/SeasonalPerfGovernor.cpp
    src/Seasonal/SnowSimulation.cpp
    src/Seasonal/SnowballSystem.cpp
    src/Seasonal/SnowmanSystem.cpp
    src/Seasonal/SnowplowAgent.cpp
    src/Seasonal/WinterDecor.cpp
    src/Seasonal/WinterPixelArt.cpp
    src/Seasonal/WinterPixelChars.cpp
    src/Seasonal/WinterPixelProps.cpp
    src/Seasonal/WinterSave.cpp
    src/Seasonal/WinterWorld.cpp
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
    src src/Core src/Audio src/Graphics src/Logic src/States src/UI src/platform src/online
)
target_include_directories(tetris_core SYSTEM PUBLIC deps)

option(TETRIS_ALLOW_LOCALHOST_OAUTH
    "Allow http://127.0.0.1 and http://[::1] external OAuth URLs for local dev/test" OFF)
if(TETRIS_ALLOW_LOCALHOST_OAUTH)
    target_compile_definitions(tetris_core PUBLIC TETRIS_ALLOW_LOCALHOST_OAUTH=1)
endif()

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

add_library(tetris_strict_warnings INTERFACE)
if(MSVC)
    target_compile_options(tetris_strict_warnings INTERFACE
        /utf-8 "$<$<COMPILE_LANGUAGE:CXX>:/W4;/WX>")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(tetris_strict_warnings INTERFACE
        "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic;-Wimplicit-int-float-conversion;-Wfloat-conversion;-Wnarrowing;-Werror>")
else()
    target_compile_options(tetris_strict_warnings INTERFACE
        "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic;-Wfloat-conversion;-Wnarrowing;-Werror>")
endif()

# Native GPU rendering (Metal / Vulkan / D3D12) through SDL3's SDL_GPU API.
target_link_libraries(tetris_core PUBLIC
    SDL3::SDL3 Freetype::Freetype Threads::Threads ${CMAKE_DL_LIBS}
    CURL::libcurl nlohmann_json::nlohmann_json tetris_platform_deps
    tetris_strict_warnings
)

if(APPLE)
    # Keep the command-line executable and give Finder its own app bundle.
    add_executable(TetrisApp MACOSX_BUNDLE
        src/Core/main.cpp packaging/Tetris.icns packaging/TetrisSave.icns)
    target_link_libraries(TetrisApp PRIVATE tetris_core)
    set_target_properties(TetrisApp PROPERTIES
        OUTPUT_NAME Tetris
        CXX_EXTENSIONS OFF
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bundle.noindex"
        MACOSX_BUNDLE_BUNDLE_NAME Tetris
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_GUI_IDENTIFIER com.redshiftedlabs.Tetris
        MACOSX_BUNDLE_ICON_FILE Tetris.icns
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in"
    )
    set_source_files_properties(packaging/Tetris.icns packaging/TetrisSave.icns
        PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    # SDL_GetBasePath() points to Contents/Resources in a macOS bundle.
    add_dependencies(TetrisApp tetris_audio_assets)
    target_sources(TetrisApp PRIVATE ${game_assets})
    if(NOT CMAKE_GENERATOR STREQUAL "Xcode")
        # The linker's ad hoc signature covers only the executable. Sync clean
        # assets and sign the complete bundle whenever its icon or data changes.
        set_property(TARGET TetrisApp APPEND PROPERTY LINK_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/packaging/Tetris.icns"
            "${CMAKE_CURRENT_SOURCE_DIR}/packaging/TetrisSave.icns"
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in"
            "${asset_manifest}" ${game_assets})
        add_custom_command(TARGET TetrisApp POST_BUILD
            COMMAND "${CMAKE_COMMAND}" "-Ddestination=$<TARGET_BUNDLE_DIR:TetrisApp>/Contents/Resources"
                    "-Dmanifest=${asset_manifest}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GameAssets.cmake"
            VERBATIM)
    endif()
    install(TARGETS TetrisApp BUNDLE DESTINATION .)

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
        OBJECT_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/packaging/Tetris.ico;${CMAKE_CURRENT_SOURCE_DIR}/packaging/TetrisSave.ico")
    target_link_libraries(tetris_core PUBLIC ws2_32)
    # The client and test fixtures use the standard read-only std::getenv API.
    target_compile_definitions(tetris_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    install(FILES packaging/com.redshiftedlabs.Tetris.desktop DESTINATION share/applications)
    install(FILES packaging/com.redshiftedlabs.Tetris.xml DESTINATION share/mime/packages)
    install(FILES packaging/Tetris.png DESTINATION share/icons/hicolor/512x512/apps
        RENAME com.redshiftedlabs.Tetris.png)
    install(FILES packaging/TetrisSave.png DESTINATION share/icons/hicolor/512x512/mimetypes
        RENAME application-x-tetris-save.png)
endif()

if(MINGW AND NOT TETRIS_USE_SYSTEM_LIBS)
    target_link_options(Tetris PRIVATE -static)
endif()

if(TETRIS_COMPACT_AUDIO)
    target_compile_definitions(tetris_core PRIVATE TETRIS_COMPACT_AUDIO=1)
endif()

option(TETRIS_OPTIMIZE_SIZE "Optimize release game binaries for size" ON)
if(TETRIS_OPTIMIZE_SIZE)
    set(release "$<CONFIG:Release,MinSizeRel>")
    if(MSVC)
        target_compile_options(tetris_core PRIVATE "$<${release}:/O1;/Gy;/Gw>")
        target_link_options(Tetris PRIVATE "$<${release}:/OPT:REF;/OPT:ICF>")
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(tetris_core PRIVATE
            "$<${release}:-Os;-ffunction-sections;-fdata-sections>")
        if(APPLE)
            foreach(game IN ITEMS Tetris TetrisApp)
                target_link_options(${game} PRIVATE "$<${release}:-Wl,-dead_strip,-x>")
            endforeach()
        else()
            target_link_options(Tetris PRIVATE "$<${release}:-Wl,--gc-sections;-s>")
        endif()
    endif()
endif()

# Run even on asset-only changes, including for multi-config generators.
add_custom_target(tetris_data
    COMMAND "${CMAKE_COMMAND}" "-Ddestination=$<TARGET_FILE_DIR:Tetris>"
            "-Dmanifest=${asset_manifest}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GameAssets.cmake"
    VERBATIM
)
add_dependencies(tetris_data tetris_audio_assets)
add_dependencies(Tetris tetris_data)
if(TARGET tetris_shaders)
    add_dependencies(tetris_data tetris_shaders)
    if(TARGET TetrisApp)
        add_dependencies(TetrisApp tetris_shaders)
    endif()
endif()

# Sign after asset staging and before replacing any installed copy.
tetris_sign_desktop()
if(APPLE)
    option(TETRIS_INSTALL_MACOS_APP "Install Tetris.app in /Applications after each build" ON)
    if(TETRIS_INSTALL_MACOS_APP)
        add_dependencies(Tetris TetrisApp)
        add_custom_command(TARGET TetrisApp POST_BUILD
            COMMAND /bin/sh "${CMAKE_CURRENT_SOURCE_DIR}/cmake/InstallMacApp.sh"
                    "$<TARGET_BUNDLE_DIR:TetrisApp>" "/Applications" "$ENV{HOME}/Applications"
                    "${CMAKE_CURRENT_SOURCE_DIR}/dist"
            COMMENT "Removing older builds and installing Tetris.app in /Applications"
            VERBATIM)
    endif()
endif()

install(TARGETS Tetris RUNTIME DESTINATION bin)

include(CTest)
if(BUILD_TESTING)
    if(APPLE AND TETRIS_SIGNING_IDENTITY)
        add_test(NAME mac_signing COMMAND "${CMAKE_COMMAND}"
            "-Dapp=$<TARGET_BUNDLE_DIR:TetrisApp>" "-Dcli=$<TARGET_FILE:Tetris>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/MacSigning.cmake")
    endif()
    add_executable(score_tests tests/HighScores.cpp src/Core/HighScoreManager.cpp src/Core/BinarySave.cpp)
    target_compile_features(score_tests PRIVATE cxx_std_20)
    target_include_directories(score_tests PRIVATE src/Core)
    target_link_libraries(score_tests PRIVATE tetris_strict_warnings)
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

    add_executable(seasonal_foundation_tests tests/SeasonalFoundation.cpp)
    target_link_libraries(seasonal_foundation_tests PRIVATE tetris_core)
    add_test(NAME seasonal_foundation COMMAND seasonal_foundation_tests)

    add_executable(winter_world_tests tests/WinterWorld.cpp)
    target_link_libraries(winter_world_tests PRIVATE tetris_core)
    add_test(NAME winter_world COMMAND winter_world_tests)

    add_executable(winter_plow_tests tests/WinterPlow.cpp)
    target_link_libraries(winter_plow_tests PRIVATE tetris_core)
    add_test(NAME winter_plow COMMAND winter_plow_tests)

    add_executable(easter_egg_tests tests/EasterEggs.cpp)
    target_link_libraries(easter_egg_tests PRIVATE tetris_core)
    add_test(NAME easter_eggs COMMAND easter_egg_tests)

    add_executable(seasonal_qa_tests tests/SeasonalQA.cpp)
    target_link_libraries(seasonal_qa_tests PRIVATE tetris_core)
    add_test(NAME seasonal_qa COMMAND seasonal_qa_tests)

    add_executable(online_crypto_tests tests/OnlineCrypto.cpp)
    target_link_libraries(online_crypto_tests PRIVATE tetris_core)
    add_test(NAME online_crypto COMMAND online_crypto_tests)
    set_tests_properties(online_crypto PROPERTIES TIMEOUT 15)

    add_executable(credential_store_tests tests/CredentialStore.cpp)
    target_link_libraries(credential_store_tests PRIVATE tetris_core)
    add_test(NAME credential_store COMMAND credential_store_tests)
    set_tests_properties(credential_store PROPERTIES TIMEOUT 15)

    add_executable(online_auth_tests tests/OnlineAuth.cpp)
    target_link_libraries(online_auth_tests PRIVATE tetris_core)
    add_test(NAME online_auth COMMAND online_auth_tests)
    set_tests_properties(online_auth PROPERTIES TIMEOUT 30)

    add_executable(online_sync_tests tests/OnlineSync.cpp)
    target_link_libraries(online_sync_tests PRIVATE tetris_core)
    add_test(NAME online_sync COMMAND online_sync_tests)
    set_tests_properties(online_sync PROPERTIES TIMEOUT 45)

    add_executable(online_leaderboards_tests tests/OnlineLeaderboards.cpp)
    target_link_libraries(online_leaderboards_tests PRIVATE tetris_core)
    add_test(NAME online_leaderboards COMMAND online_leaderboards_tests)
    set_tests_properties(online_leaderboards PROPERTIES TIMEOUT 45)

    add_executable(online_multiplayer_tests tests/OnlineMultiplayer.cpp)
    target_link_libraries(online_multiplayer_tests PRIVATE tetris_core)
    add_test(NAME online_multiplayer COMMAND online_multiplayer_tests)
    set_tests_properties(online_multiplayer PROPERTIES TIMEOUT 45)

    add_executable(online_social_tests tests/OnlineSocial.cpp)
    target_link_libraries(online_social_tests PRIVATE tetris_core)
    add_test(NAME online_social COMMAND online_social_tests)
    set_tests_properties(online_social PROPERTIES TIMEOUT 30)

    # Run outside bin/ so a working-directory dependency fails the test.
    add_test(NAME startup COMMAND Tetris --smoke-test)
    set(startup_tests startup)
    if(APPLE)
        add_test(NAME bundle_startup COMMAND TetrisApp --smoke-test)
        list(APPEND startup_tests bundle_startup)
    endif()
    set_tests_properties(${startup_tests} PROPERTIES LABELS display TIMEOUT 30
        ENVIRONMENT "TETRIS_ONLINE_URL="
        FAIL_REGULAR_EXPRESSION "Failed to load Audios/;Failed to load window icon;SDL_CreateGPUShader failed;SDL_CreateGPUDevice failed")
endif()

# Optional art tooling. The normal game build uses checked-in icon files.
add_executable(render_icon EXCLUDE_FROM_ALL tools/RenderIcon.cpp)
target_link_libraries(render_icon PRIVATE tetris_core)
