# Builds Recast Navigation v1.6.0 (zlib) from third_party/recastnavigation
# as two static libraries: `detour` (runtime + tools) and `recast` (offline
# navmesh generation in df3convert and unit tests). (NAV-02)

set(RECAST_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

set(DETOUR_SOURCES
	"${RECAST_DIR}/Detour/Source/DetourAlloc.cpp"
	"${RECAST_DIR}/Detour/Source/DetourAssert.cpp"
	"${RECAST_DIR}/Detour/Source/DetourCommon.cpp"
	"${RECAST_DIR}/Detour/Source/DetourNavMesh.cpp"
	"${RECAST_DIR}/Detour/Source/DetourNavMeshBuilder.cpp"
	"${RECAST_DIR}/Detour/Source/DetourNavMeshQuery.cpp"
	"${RECAST_DIR}/Detour/Source/DetourNode.cpp"
)

add_library(detour STATIC ${DETOUR_SOURCES})
set_target_properties(detour PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(detour SYSTEM PUBLIC "${RECAST_DIR}/Detour/Include")
if(MSVC)
	target_compile_options(detour PRIVATE /W0)
else()
	target_compile_options(detour PRIVATE -w)
endif()

set(RECAST_SOURCES
	"${RECAST_DIR}/Recast/Source/Recast.cpp"
	"${RECAST_DIR}/Recast/Source/RecastAlloc.cpp"
	"${RECAST_DIR}/Recast/Source/RecastArea.cpp"
	"${RECAST_DIR}/Recast/Source/RecastAssert.cpp"
	"${RECAST_DIR}/Recast/Source/RecastContour.cpp"
	"${RECAST_DIR}/Recast/Source/RecastFilter.cpp"
	"${RECAST_DIR}/Recast/Source/RecastLayers.cpp"
	"${RECAST_DIR}/Recast/Source/RecastMesh.cpp"
	"${RECAST_DIR}/Recast/Source/RecastMeshDetail.cpp"
	"${RECAST_DIR}/Recast/Source/RecastRasterization.cpp"
	"${RECAST_DIR}/Recast/Source/RecastRegion.cpp"
)

add_library(recast STATIC ${RECAST_SOURCES})
set_target_properties(recast PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(recast SYSTEM PUBLIC "${RECAST_DIR}/Recast/Include")
if(MSVC)
	target_compile_options(recast PRIVATE /W0)
else()
	target_compile_options(recast PRIVATE -w)
endif()
