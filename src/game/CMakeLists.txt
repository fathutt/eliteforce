#============================================================================
# Copyright (C) 2026 Elite Force Engine contributors
#
# DF3 Engine / Elite Force Engine is free software; you can redistribute it
# and/or modify it under the terms of the GNU General Public License version 2
# as published by the Free Software Foundation -- version 2 only, not "or any
# later version".
#============================================================================

if(NOT HAZARD_BUILD_ACTIVE)
	message(FATAL_ERROR "Use the top-level cmake script!")
endif(NOT HAZARD_BUILD_ACTIVE)

# Native Hazard Engine client game module (Season 1 + Season 2).
add_library(${HazardCGame} STATIC
	"${GameDir}/cgame/cg_main.cpp"
	"${GameDir}/cgame/cg_fx_host.cpp"
	"${GameDir}/cgame/cg_ragdoll.cpp"
	"${GameDir}/cgame/cam_spline.cpp"
	"${GameDir}/cgame/cg_camera.cpp"
	"${GameDir}/cgame/cg_anim.cpp"
	"${GameDir}/cgame/cg_diegetic.cpp"
	"${GameDir}/cgame/cg_dmg_cascade.cpp"
	)
set_target_properties(${HazardCGame} PROPERTIES
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
	CXX_EXTENSIONS OFF
	COMPILE_DEFINITIONS "${SharedDefines}"
	PROJECT_LABEL "Hazard Client Game"
	)
target_include_directories(${HazardCGame} PRIVATE
	"${CMAKE_SOURCE_DIR}"
	"${SrcDir}"
	"${CMAKE_BINARY_DIR}/src"
	)
target_link_libraries(${HazardCGame} PRIVATE hazard_server_host dffx hz_physics)
