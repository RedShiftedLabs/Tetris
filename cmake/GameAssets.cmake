# Only ship game resources, even if the audio folder contains other downloads.
set(game_asset_pattern "[.](wav|mp3|ttf|bmp|frag|vert)$")
if(CMAKE_SCRIPT_MODE_FILE)
    file(REMOVE_RECURSE "${destination}/data")
    file(COPY "${CMAKE_CURRENT_LIST_DIR}/../data" DESTINATION "${destination}"
         FILES_MATCHING REGEX "${game_asset_pattern}")
endif()
