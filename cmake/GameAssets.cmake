# Only ship game resources and compiled GPU shaders, keeping raw sources clean.
set(game_asset_pattern "[.](wav|mp3|ttf|bmp|png|spv|msl|dxil|dxbc)$")
if(CMAKE_SCRIPT_MODE_FILE)
    file(REMOVE_RECURSE "${destination}/data")
    file(COPY "${CMAKE_CURRENT_LIST_DIR}/../data" DESTINATION "${destination}"
         FILES_MATCHING REGEX "${game_asset_pattern}")
endif()
