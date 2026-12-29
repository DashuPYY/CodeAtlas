function(codelabe_configure_deploy target_name)
    if(WIN32)
        find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${QT6_DIR}/bin" "$ENV{QT6_DIR}/bin")
        if(WINDEPLOYQT_EXECUTABLE)
            add_custom_command(TARGET ${target_name} POST_BUILD
                COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                        --no-translations
                        --no-opengl-sw
                        "$<TARGET_FILE:${target_name}>"
                COMMENT "Deploying Qt6 runtime libraries via windeployqt"
            )
        endif()
    elseif(APPLE)
        find_program(MACDEPLOYQT_EXECUTABLE macdeployqt HINTS "${QT6_DIR}/bin" "$ENV{QT6_DIR}/bin")
        if(MACDEPLOYQT_EXECUTABLE)
            add_custom_command(TARGET ${target_name} POST_BUILD
                COMMAND "${MACDEPLOYQT_EXECUTABLE}"
                        "$<TARGET_BUNDLE_DIR:${target_name}>"
                COMMENT "Deploying Qt6 frameworks via macdeployqt"
            )
        endif()
    endif()
endfunction()
