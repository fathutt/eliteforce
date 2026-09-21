#============================================================================
# Run at build time by df3_prune_stale. See cmake/prune.cmake for why.
#
# It prints what it removes. A prune that works in silence is a prune nobody
# can tell from a prune that is not running, and this one is being added
# precisely because something was happening in silence.
#============================================================================
# Script mode starts with no policies set, so both of these have to be asked
# for by name. Without CMP0057 the "IN_LIST" operator is not an operator at all
# and cmake reports "Unknown arguments specified"; without CMP0007 an empty
# element in the list is silently dropped, which would matter the day a path
# came through blank.
cmake_policy(SET CMP0007 NEW)
cmake_policy(SET CMP0057 NEW)

if(NOT EXISTS "${DF3_PRUNE_DIR}")
    return()
endif()

file(READ "${DF3_PRUNE_LIST}" RAW)
string(REPLACE "\n" ";" EXPECTED "${RAW}")
list(REMOVE_ITEM EXPECTED "")

file(GLOB_RECURSE PRESENT "${DF3_PRUNE_DIR}/*")

foreach(FOUND ${PRESENT})
    if(NOT FOUND IN_LIST EXPECTED)
        message(STATUS "prune: ${FOUND}")
        file(REMOVE "${FOUND}")
    endif()
endforeach()
