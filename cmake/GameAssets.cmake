# Use one asset list for the CLI, Finder bundle and install tree. Replacing the
# data directory removes stale WAVs when switching an existing build to compact.
if(CMAKE_SCRIPT_MODE_FILE)
    if(NOT destination OR NOT EXISTS "${manifest}")
        message(FATAL_ERROR "Asset staging requires a destination and a generated manifest")
    endif()
    file(STRINGS "${manifest}" assets)
    file(REMOVE_RECURSE "${destination}/data")
    foreach(asset IN LISTS assets)
        string(REGEX REPLACE "^.*/data/" "" relative "${asset}")
        get_filename_component(dir "${relative}" DIRECTORY)
        file(COPY "${asset}" DESTINATION "${destination}/data/${dir}")
    endforeach()
    return()
endif()

find_program(TETRIS_FFMPEG ffmpeg)
set(compact_default OFF)
if(TETRIS_FFMPEG)
    execute_process(COMMAND "${TETRIS_FFMPEG}" -hide_banner -encoders
        OUTPUT_VARIABLE encoders ERROR_QUIET)
    if(encoders MATCHES "libmp3lame" AND encoders MATCHES " flac ")
        set(compact_default ON)
    endif()
endif()
option(TETRIS_COMPACT_AUDIO "Stream MP3 music and decode lossless FLAC effects" ${compact_default})
if(TETRIS_COMPACT_AUDIO AND NOT compact_default)
    message(FATAL_ERROR "Compact audio needs FFmpeg with libmp3lame and FLAC. Install it or set -DTETRIS_COMPACT_AUDIO=OFF.")
endif()
message(STATUS "Compact game audio: ${TETRIS_COMPACT_AUDIO}")

file(GLOB_RECURSE game_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/*")
list(FILTER game_sources INCLUDE REGEX "[.](wav|mp3|bmp|png|spv|msl|dxil|dxbc)$")
# Only ship the typefaces loaded by Application::LoadFonts.
list(APPEND game_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/data/fonts/Bungee-Regular.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/data/fonts/RussoOne-Regular.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/data/fonts/fontawesome/fa-solid-900.ttf")
set(game_assets "")
set(encoded_audio "")
foreach(source IN LISTS game_sources)
    file(RELATIVE_PATH relative "${CMAKE_CURRENT_SOURCE_DIR}" "${source}")
    get_filename_component(dir "${relative}" DIRECTORY)
    set(asset "${source}")
    if(TETRIS_COMPACT_AUDIO AND relative MATCHES "[.]wav$")
        if(relative MATCHES "^data/Audios/BGM/")
            set(codec libmp3lame -q:a 3)
            set(ext mp3)
        else()
            set(codec flac -compression_level 8)
            set(ext flac)
        endif()
        string(REGEX REPLACE "[.]wav$" ".${ext}" output "${relative}")
        set(asset "${CMAKE_CURRENT_BINARY_DIR}/encoded/${output}")
        add_custom_command(OUTPUT "${asset}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/encoded/${dir}"
            COMMAND "${TETRIS_FFMPEG}" -nostdin -loglevel error -y -i "${source}"
                -map 0:a:0 -map_metadata -1 -c:a ${codec} "${asset}"
            DEPENDS "${source}" "${CMAKE_CURRENT_LIST_FILE}"
            VERBATIM)
        list(APPEND encoded_audio "${asset}")
    endif()
    list(APPEND game_assets "${asset}")
    set_source_files_properties("${asset}" PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/${dir}")
    install(FILES "${asset}" DESTINATION "bin/${dir}")
endforeach()
add_custom_target(tetris_audio_assets DEPENDS ${encoded_audio})
set(asset_manifest "${CMAKE_CURRENT_BINARY_DIR}/game-assets.txt")
list(JOIN game_assets "\n" asset_paths)
file(CONFIGURE OUTPUT "${asset_manifest}" CONTENT "@asset_paths@\n" @ONLY)
