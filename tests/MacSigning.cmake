# Compare macOS's actual designated requirements, without accessing user secrets.
foreach(product IN ITEMS "${app}" "${cli}")
    execute_process(COMMAND /usr/bin/codesign --verify --strict "${product}"
                    COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND /usr/bin/codesign -d -r- "${product}"
                    OUTPUT_VARIABLE info ERROR_VARIABLE info
                    COMMAND_ERROR_IS_FATAL ANY)
    string(REGEX MATCH "designated => [^\r\n]+" requirement "${info}")
    if(NOT requirement MATCHES "identifier \"com[.]redshiftedlabs[.]Tetris\"" OR
       requirement MATCHES "cdhash")
        message(FATAL_ERROR "Expected a stable Tetris signing requirement for ${product}")
    endif()
    if(DEFINED previous AND NOT previous STREQUAL requirement)
        message(FATAL_ERROR "CLI and app signing requirements differ")
    endif()
    set(previous "${requirement}")
endforeach()
