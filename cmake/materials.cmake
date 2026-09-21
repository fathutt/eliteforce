#============================================================================
# assets/materials -> base/shaders
#
# Our own materials, in a directory named for what they ARE rather than for
# where the engine expects to find them. The engine's name for a material is
# "shader", which it shares with the SPIR-V modules in base/shaders.pak and
# with the GLSL those are built from, and three different things under one word
# is how a file ends up in the wrong place.
#
# Loose files rather than a pak, for the same reason the fonts are loose: the
# engine reads base/ either way, and a material you can open in a text editor
# while looking at the thing it draws is worth more than the bytes.
#
# What belongs here: materials WE wrote, for effects that used to need retail
# art. Nothing converted out of a retail .shader - that is a derivative of the
# game's data and cannot live in this repository.
#============================================================================

function(df3_add_materials TARGET_NAME)
    set(MAT_SRC "${CMAKE_SOURCE_DIR}/assets/materials")
    set(MAT_DST "${DF3_GAME_DATA_DIR}/shaders")

    file(GLOB MAT_FILES "${MAT_SRC}/*.shader")

    if(NOT MAT_FILES)
        message(STATUS "materials: nothing in assets/materials")
        return()
    endif()

    set(COPIED "")
    foreach(SRC ${MAT_FILES})
        get_filename_component(NAME "${SRC}" NAME)
        set(DST "${MAT_DST}/${NAME}")
        add_custom_command(
            OUTPUT "${DST}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SRC}" "${DST}"
            DEPENDS "${SRC}"
            COMMENT "material ${NAME}"
            VERBATIM)
        list(APPEND COPIED "${DST}")
    endforeach()

    add_custom_target(${TARGET_NAME} ALL DEPENDS ${COPIED})

    # A file renamed or deleted in the tree used to stay here for ever.
    # See cmake/prune.cmake - both halves, the watch and the prune.
    df3_watch_assets("${MAT_SRC}")
    df3_prune_stale(${TARGET_NAME} "${MAT_DST}" "${COPIED}")
endfunction()
