#============================================================================
# games/{shared,ja,jo} -> <exe>/data/{shared,ja,jo} (FMT-10)
#
# Per-game and shared game-layer files authored by this project (game.dfscript,
# per-game RML documents, campaign/vehicle definitions, game sky/backdrop
# material overrides). No retail game bytes live here.
#
# Subdirectory `materials/*.shader` is staged to `shaders/*.shader` so the
# engine's Q3 material scanner finds them without confusing materials with
# GLSL shaders in the source tree.
#============================================================================

function(df3_add_game_data TARGET_NAME)
    set(GAME_SRC "${CMAKE_SOURCE_DIR}/games")
    set(GAME_DST "${DF3_DATA_DIR}")

    file(GLOB_RECURSE GAME_FILES RELATIVE "${GAME_SRC}"
        "${GAME_SRC}/*.dfscript"
        "${GAME_SRC}/*.def"
        "${GAME_SRC}/*.rml"
        "${GAME_SRC}/*.rcss"
        "${GAME_SRC}/*.txt"
        "${GAME_SRC}/*.veh"
        "${GAME_SRC}/*.vwp"
        "${GAME_SRC}/*.npc"
        "${GAME_SRC}/*.shader"
        "${GAME_SRC}/*.png")

    if(NOT GAME_FILES)
        message(STATUS "game_data: nothing in games/")
        return()
    endif()

    set(COPIED "")
    foreach(REL ${GAME_FILES})
        set(SRC "${GAME_SRC}/${REL}")
        # Map <game>/materials/<name>.shader -> <game>/shaders/<name>.shader
        string(REGEX REPLACE "^([^/]+)/materials/" "\\1/shaders/" DST_REL "${REL}")
        set(DST "${GAME_DST}/${DST_REL}")
        add_custom_command(
            OUTPUT "${DST}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SRC}" "${DST}"
            DEPENDS "${SRC}"
            COMMENT "game_data ${DST_REL}"
            VERBATIM)
        list(APPEND COPIED "${DST}")
    endforeach()

    add_custom_target(${TARGET_NAME} ALL DEPENDS ${COPIED})

    df3_watch_assets("${GAME_SRC}")
    df3_prune_stale(${TARGET_NAME} "${GAME_DST}" "${COPIED}")

    list(LENGTH GAME_FILES GAME_COUNT)
    message(STATUS "game_data: ${GAME_COUNT} file(s) from games/")
endfunction()
