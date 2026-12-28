#============================================================================
# Copyright (C) 2026 Elite Force Engine contributors
#
# DF3 Engine / Elite Force Engine is free software; you can redistribute it
# and/or modify it under the terms of the GNU General Public License version 2
# as published by the Free Software Foundation -- version 2 only, not "or any
# later version".
#============================================================================

if(NOT InOpenJK)
	message(FATAL_ERROR "Use the top-level cmake script!")
endif(NOT InOpenJK)

# Native Hazard Engine client game module (Season 1 + Season 2).
add_library(${DF3Game} STATIC
	"${CMAKE_CURRENT_SOURCE_DIR}/cgame/cg_main.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/cgame/cg_fx_host.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/cgame/cg_ragdoll.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/cgame/cam_spline.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/cgame/cg_camera.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/cgame/cg_anim.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/cgame/cg_diegetic.cpp"
	)
set_target_properties(${DF3Game} PROPERTIES
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
	CXX_EXTENSIONS OFF
	COMPILE_DEFINITIONS "${SharedDefines}"
	PROJECT_LABEL "Hazard Client Game"
	)
target_include_directories(${DF3Game} PRIVATE
	"${CMAKE_SOURCE_DIR}"
	"${SrcDir}"
	"${CMAKE_BINARY_DIR}/src"
	)
target_link_libraries(${DF3Game} PRIVATE hazard_server_host dffx df3physics)
