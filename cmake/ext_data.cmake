#============================================================================
# assets/ext_data -> base/ext_data
#
# Data files the ENGINE reads and no artist edits: the campaign the tier hub
# is built out of, and the drivable walker both games share since ARC-10 (its
# vehicle, its two weapons and its NPC entry, under vehicles/ and npcs/ where
# the loaders look for them). The name is the game's own - the
# shipped install keeps its item, weapon and NPC tables under base/ext_data -
# and using it means a mod that replaces our file puts it exactly where it
# would put theirs.
#
# WHAT BELONGS HERE AND WHAT DOES NOT. A file here may NAME things out of the
# retail data - a map, a string-table key - and may not contain any of it. That
# is the same line the materials directory holds: naming their picture is a
# reference, copying it is a derivative.
#
# Loose rather than a pak, like everything else we ship: a person diagnosing a
# hub that lists the wrong missions should be able to open the list.
#============================================================================

function(df3_add_ext_data TARGET_NAME)
    set(EXT_SRC "${CMAKE_SOURCE_DIR}/assets/ext_data")
    set(EXT_DST "${DF3_GAME_DATA_DIR}/ext_data")

    file(GLOB_RECURSE EXT_FILES RELATIVE "${EXT_SRC}"
        "${EXT_SRC}/*.txt" "${EXT_SRC}/*.veh" "${EXT_SRC}/*.vwp" "${EXT_SRC}/*.npc")

    if(NOT EXT_FILES)
        message(STATUS "ext_data: nothing in assets/ext_data")
        return()
    endif()

    set(COPIED "")
    foreach(NAME ${EXT_FILES})
        set(SRC "${EXT_SRC}/${NAME}")
        set(DST "${EXT_DST}/${NAME}")
        add_custom_command(
            OUTPUT "${DST}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SRC}" "${DST}"
            DEPENDS "${SRC}"
            COMMENT "ext_data ${NAME}"
            VERBATIM)
        list(APPEND COPIED "${DST}")
    endforeach()

    add_custom_target(${TARGET_NAME} ALL DEPENDS ${COPIED})

    # A file renamed or deleted in the tree used to stay here for ever.
    # See cmake/prune.cmake - both halves, the watch and the prune.
    df3_watch_assets("${EXT_SRC}")
    df3_prune_stale(${TARGET_NAME} "${EXT_DST}" "${COPIED}")

    list(LENGTH EXT_FILES EXT_COUNT)
    message(STATUS "ext_data: ${EXT_COUNT} file(s) from assets/ext_data")
endfunction()
