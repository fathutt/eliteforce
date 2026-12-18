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
    set(MANIFEST "${DF3_ASSETS_DIR}/manifest.def")
    set(EMBEDDED_CPP "${CMAKE_BINARY_DIR}/generated/embedded_assets.cpp")
    set(DF3_EMBEDDED_ASSETS_CPP "${EMBEDDED_CPP}" CACHE INTERNAL "Generated embedded assets.zip C++ source")

    set(DATA_TARGETS "")
    foreach(DEP fonts rml materials textures icons text shaders)
        if(TARGET ${DEP})
            list(APPEND DATA_TARGETS ${DEP})
        endif()
    endforeach()

    add_custom_target(${TARGET_NAME} ALL
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/package/manifest.py"
                --require-all "${DF3_ASSETS_DIR}"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/package/pack_zip.py"
                embed-cpp "${DF3_ASSETS_DIR}" "${EMBEDDED_CPP}"
        BYPRODUCTS "${EMBEDDED_CPP}"
        COMMENT "manifest and embedded assets.zip under assets/"
        VERBATIM)

    if(DATA_TARGETS)
        add_dependencies(${TARGET_NAME} ${DATA_TARGETS})
    endif()

    message(STATUS "manifest: ${MANIFEST}")
endfunction()
