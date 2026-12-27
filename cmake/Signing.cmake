# Only public certificate/key fingerprints belong here. The native signing
# tool obtains its private key from the developer's local store.
function(tetris_sign_desktop)
    set(default_id "$ENV{TETRIS_SIGNING_IDENTITY}")
    set(pin "${PROJECT_SOURCE_DIR}/.tetris-${CMAKE_SYSTEM_NAME}-identity")
    if(default_id STREQUAL "" AND EXISTS "${pin}")
        file(READ "${pin}" default_id)
        string(STRIP "${default_id}" default_id)
        if(default_id STREQUAL "")
            message(FATAL_ERROR "Empty Tetris signing identity in ${pin}")
        endif()
    endif()
    set(TETRIS_SIGNING_IDENTITY "${default_id}" CACHE STRING
        "Certificate fingerprint (macOS or Windows) or OpenPGP fingerprint (Linux)")
    set(id "${TETRIS_SIGNING_IDENTITY}")
    if(NOT id STREQUAL "")
        string(LENGTH "${id}" length)
        if(NOT id MATCHES "^[0-9a-fA-F]+$" OR
           NOT (length EQUAL 40 OR (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND length EQUAL 64)))
            message(FATAL_ERROR "TETRIS_SIGNING_IDENTITY requires a full hexadecimal fingerprint")
        endif()
        message(STATUS "Tetris signing enabled for ${CMAKE_SYSTEM_NAME}")
    endif()

    # Changing the signing configuration must relink even on Makefile builds.
    set(stamp "${CMAKE_CURRENT_BINARY_DIR}/tetris-signing.txt")
    file(CONFIGURE OUTPUT "${stamp}" CONTENT "@id@\n" @ONLY)
    set_property(TARGET Tetris APPEND PROPERTY LINK_DEPENDS "${stamp}" "${CMAKE_CURRENT_FUNCTION_LIST_FILE}")

    if(APPLE)
        if(id STREQUAL "")
            message(STATUS "No Tetris signing identity configured. Using ad hoc macOS signatures.")
            set(id "-")
        endif()
        # The CLI and Finder app are two entry points for the same Keychain
        # service. Give both the same designated requirement across builds.
        get_target_property(identifier TetrisApp MACOSX_BUNDLE_GUI_IDENTIFIER)
        set_target_properties(Tetris TetrisApp PROPERTIES XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED NO)
        set_property(TARGET TetrisApp APPEND PROPERTY LINK_DEPENDS "${stamp}" "${CMAKE_CURRENT_FUNCTION_LIST_FILE}")
        foreach(target IN ITEMS Tetris TetrisApp)
            if(target STREQUAL "TetrisApp")
                set(product "$<TARGET_BUNDLE_DIR:TetrisApp>")
            else()
                set(product "$<TARGET_FILE:Tetris>")
            endif()
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND /usr/bin/codesign --force --sign "${id}" --identifier "${identifier}" "${product}"
                COMMAND /usr/bin/codesign --verify --strict "${product}"
                COMMENT "Signing and verifying ${target}"
                VERBATIM)
        endforeach()
    elseif(WIN32 AND NOT id STREQUAL "")
        find_program(TETRIS_SIGNTOOL NAMES signtool.exe signtool REQUIRED)
        set(TETRIS_TIMESTAMP_URL "" CACHE STRING "Optional Authenticode RFC 3161 timestamp server")
        set(timestamp_args "")
        if(TETRIS_TIMESTAMP_URL)
            set(timestamp_args /tr "${TETRIS_TIMESTAMP_URL}" /td SHA256)
        endif()
        add_custom_command(TARGET Tetris POST_BUILD
            COMMAND "${TETRIS_SIGNTOOL}" sign /sha1 "${id}" /fd SHA256 ${timestamp_args} "$<TARGET_FILE:Tetris>"
            COMMAND "${TETRIS_SIGNTOOL}" verify /pa "$<TARGET_FILE:Tetris>"
            COMMENT "Signing and verifying the Windows executable"
            VERBATIM)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT id STREQUAL "")
        find_program(TETRIS_GPG NAMES gpg gpg2 REQUIRED)
        # Keep install from rewriting the signed ELF's RPATH.
        set_property(TARGET Tetris PROPERTY BUILD_WITH_INSTALL_RPATH ON)
        set(exe "$<TARGET_FILE:Tetris>")
        add_custom_command(TARGET Tetris POST_BUILD
            COMMAND "${TETRIS_GPG}" --batch --yes --local-user "${id}" --detach-sign --output "${exe}.sig" "${exe}"
            COMMAND "${TETRIS_GPG}" --batch --verify "${exe}.sig" "${exe}"
            COMMENT "Signing and verifying the Linux executable"
            VERBATIM)
        install(FILES "${exe}.sig" DESTINATION bin)
    elseif(NOT id STREQUAL "")
        message(FATAL_ERROR "No signing support for ${CMAKE_SYSTEM_NAME}")
    endif()
endfunction()
