#============================================================================
# base/df3_manifest.txt - what this build produced, written down
#
# The build puts seven separate things under base/: shaders.pak, fonts/, rml/,
# shaders/, textures/, icons/ and ext_data/. A person assembling a playable
# folder copies the ones he remembers, and the ones he remembers are the ones
# the instructions listed - which for a long time was two of them. The rest
# never reached the install, nothing said so, and a sky we had shipped simply
# did not appear.
#
# An engine cannot miss what it was never told to expect. So the build writes
# the list down and the engine checks it at startup. See Com_ReportShippedData.
#
# The manifest is part of the payload like everything else in it, which is what
# makes the check self-detecting: if the manifest itself did not arrive, then
# none of our data did, and that is exactly what the engine reports.
#
# Depending on the data targets is not decoration. The manifest is a
# snapshot of a directory, so it has to be taken after everything that writes
# into that directory has finished - otherwise it lists whatever happened to be
# there when the parallel build got round to it.
#============================================================================

# shaders.cmake also asks for this, and is not always included - the shader
# toolchain is optional and the manifest is not.
find_package(Python3 REQUIRED COMPONENTS Interpreter)

function(df3_add_manifest TARGET_NAME)
    set(MANIFEST "${DF3_GAME_DATA_DIR}/df3_manifest.txt")

    set(DATA_TARGETS "")
    foreach(DEP fonts rml materials textures icons ext_data shaders)
        if(TARGET ${DEP})
            list(APPEND DATA_TARGETS ${DEP})
        endif()
    endforeach()

    # ALL, and always out of date on purpose. This target does not produce a
    # file cmake tracks - it takes a picture of a directory - so there is no
    # honest dependency that would make it rebuild when a file is deleted from
    # base/ rather than added to it. The script itself refuses to rewrite an
    # unchanged manifest, so the cost of running every time is one directory
    # walk over twenty files.
    add_custom_target(${TARGET_NAME} ALL
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/package/manifest.py"
                --require-all "${DF3_GAME_DATA_DIR}"
        COMMENT "manifest of what this build ships under base/"
        VERBATIM)

    if(DATA_TARGETS)
        add_dependencies(${TARGET_NAME} ${DATA_TARGETS})
    endif()

    message(STATUS "manifest: ${MANIFEST}")
endfunction()
