#============================================================================
# assets/text -> <exe>/assets/text
#
# Platform localisation packs (text/<lang>/<pack>.def, FMT-11).
# Copied loose into assets/text/ so translators and modders can inspect and
# override individual keys per layer without rebuilding.
#============================================================================

function(df3_add_text TARGET_NAME)
    set(TEXT_SRC "${CMAKE_SOURCE_DIR}/assets/text")
    set(TEXT_DST "${DF3_ASSETS_DIR}/text")

    file(GLOB_RECURSE TEXT_FILES
        RELATIVE "${TEXT_SRC}"
        "${TEXT_SRC}/*.def")

    if(NOT TEXT_FILES)
        message(STATUS "Text: no .def files in assets/text")
        return()
    endif()

    set(COPIED "")
    foreach(NAME ${TEXT_FILES})
        set(SRC "${TEXT_SRC}/${NAME}")
        set(DST "${TEXT_DST}/${NAME}")
        add_custom_command(
            OUTPUT "${DST}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SRC}" "${DST}"
            DEPENDS "${SRC}"
            COMMENT "text ${NAME}"
            VERBATIM)
        list(APPEND COPIED "${DST}")
    endforeach()

    add_custom_target(${TARGET_NAME} ALL DEPENDS ${COPIED})

    df3_watch_assets("${TEXT_SRC}")
    df3_prune_stale(${TARGET_NAME} "${TEXT_DST}" "${COPIED}")

    list(LENGTH TEXT_FILES TEXT_COUNT)
    message(STATUS "Text: ${TEXT_COUNT} pack(s) from assets/text")
endfunction()
