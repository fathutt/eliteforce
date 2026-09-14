#============================================================================
# assets/rml -> base/rml
#
# The interface documents, copied the same way the font atlases are and for the
# same reason: loose files in base/ are what the engine reads anyway, and a
# document you can open in a text editor while it is on screen is worth more
# than the few kilobytes a pak would save.
#
# They are assets rather than strings in the source on purpose. An interface
# that has to be recompiled to move a box is an interface nobody adjusts. The
# one document that IS a string in the source is the bench's test page, and that
# is because what it proves is the path rather than the content - an asset would
# also be the thing somebody deleted.
#============================================================================

function(df3_add_rml TARGET_NAME)
    set(RML_SRC "${CMAKE_SOURCE_DIR}/assets/rml")
    set(RML_DST "${DF3_GAME_DATA_DIR}/rml")

    # RECURSIVE, and the relative path is kept.
    #
    # A document can be per-game - rml/outcast/main.rml is Outcast's main menu
    # and rml/main.rml is what both games use where they agree - so the tree
    # under assets/rml has a shape now, and flattening it here would collapse
    # two menus onto one name.
    file(GLOB_RECURSE RML_FILES
        RELATIVE "${RML_SRC}"
        "${RML_SRC}/*.rml" "${RML_SRC}/*.rcss")

    if(NOT RML_FILES)
        message(STATUS "RmlUi: no documents in assets/rml")
        return()
    endif()

    set(COPIED "")
    foreach(NAME ${RML_FILES})
        set(SRC "${RML_SRC}/${NAME}")
        set(DST "${RML_DST}/${NAME}")
        add_custom_command(
            OUTPUT "${DST}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SRC}" "${DST}"
            DEPENDS "${SRC}"
            COMMENT "rml ${NAME}"
            VERBATIM)
        list(APPEND COPIED "${DST}")
    endforeach()

    add_custom_target(${TARGET_NAME} ALL DEPENDS ${COPIED})

    # A file renamed or deleted in the tree used to stay here for ever.
    # See cmake/Prune.cmake - both halves, the watch and the prune.
    df3_watch_assets("${RML_SRC}")
    df3_prune_stale(${TARGET_NAME} "${RML_DST}" "${COPIED}")

    list(LENGTH RML_FILES RML_COUNT)
    message(STATUS "RmlUi: ${RML_COUNT} document(s) from assets/rml")
endfunction()
