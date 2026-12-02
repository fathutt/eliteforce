#============================================================================
# Deleting what the build no longer produces
#
# Every data target here copies file by file with copy_if_different and removes
# nothing, so a file renamed or deleted in the tree stays in base/ for ever.
# That is not untidiness, it is two red lanes:
#
#   THE MANIFEST IS A SNAPSHOT OF A DIRECTORY (tools/package/manifest.py walks
#   it). A stale file enters it as something this build ships, and the engine
#   then reports it missing in every honestly assembled installation.
#   smokemanifest went red on exactly that: "missing fonts/franklin-regular.jkxfont".
#
#   THE ENGINE READS EVERY .shader IN THE DIRECTORY. icons/shape ended up
#   defined twice, in the new df3_icons.shader and in a left-behind
#   jkx_icons.shader, and the stale one won. It used a keyword this engine does
#   not know, the material failed to parse, RE_RegisterShaderNoMip returned
#   zero, RmlUi drew white, and smokeicons saw the icon sheet drawn as a
#   picture. One stale file, two red lanes, and no defect in the commit under
#   test.
#
# WHY IT IS SAFE TO DELETE. Each target owns one directory under base/ and
# nothing else writes there: shaders.pak and df3_manifest.txt sit in base/
# itself, not in base/shaders/, and the bench builds its fixtures in its own
# run directory and copies FROM the build tree, never into it. So the rule is
# per directory and never base/ as a whole.
#
# AND THE OTHER HALF, which is why pruning alone would not have been enough.
# The globs that build these lists had no CONFIGURE_DEPENDS, so renaming an
# asset did not re-run configure at all: the new name was not copied either,
# and the build went on shipping only the old one. Pruning a list that is
# itself stale would have deleted the good file and kept nothing. Both halves
# or neither.
#============================================================================

# Watch a directory so that adding, renaming or deleting a file in it re-runs
# configure and rebuilds the expected list.
function(df3_watch_assets DIR)
    set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND
        PROPERTY CMAKE_CONFIGURE_DEPENDS "${DIR}")
endfunction()

# Delete everything under DIR that is not in EXPECTED.
#
# POST_BUILD on the copying target, so it runs after the copies and before the
# manifest, which depends on these targets. A custom target is always out of
# date, so this runs every build - it is one directory walk over a few dozen
# files.
function(df3_prune_stale TARGET_NAME DIR EXPECTED)
    set(LIST_FILE "${CMAKE_CURRENT_BINARY_DIR}/prune_${TARGET_NAME}_$<CONFIG>.txt")
    string(REPLACE ";" "\n" EXPECTED_LINES "${EXPECTED}")
    file(GENERATE OUTPUT "${LIST_FILE}" CONTENT "${EXPECTED_LINES}\n")

    add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
        COMMAND "${CMAKE_COMMAND}"
                -DDF3_PRUNE_DIR=${DIR}
                -DDF3_PRUNE_LIST=${LIST_FILE}
                -P "${CMAKE_SOURCE_DIR}/cmake/prune_run.cmake"
        COMMENT "pruning what ${TARGET_NAME} no longer produces"
        VERBATIM)
endfunction()
