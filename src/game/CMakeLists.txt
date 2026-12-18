#============================================================================
# Copyright (C) 2013 - 2018, OpenJK contributors
# Copyright (C) 2026 DF3 contributors
#
# This file is part of DF3 (GPLv2-only).
#============================================================================

if(NOT InOpenJK)
	message(FATAL_ERROR "Use the top-level cmake script!")
endif(NOT InOpenJK)

# Unified single game library for all DF3 games (ARC-83).
set(DF3GameDefines ${SharedDefines} "DF3_GAME_MODULE")

set(DF3GameIncludeDirectories
	${SrcDir}
	"${GameCommonDir}"
	"${CMAKE_BINARY_DIR}/src"
	)

set(DF3GameLibraries detour)
if(WIN32)
	list(APPEND DF3GameLibraries "winmm")
endif(WIN32)

set(DF3GameFiles
	${GameSharedCGameFiles}
	${GameSharedCGameHeaders}
	${GameSharedScriptFiles}
	${GameSharedGameHeaders}
	${GameSharedGameFiles}
	)

set(DF3GameCommonFiles
	"${SrcDir}/asset/dfw.cpp"
	"${SrcDir}/core/campaign.cpp"
	"${SrcDir}/core/campaign.h"
	"${SrcDir}/core/tri_coll_test.cpp"
	"${SrcDir}/core/sstring.h"
	"${SrcDir}/core/tags.h"
	"${SrcDir}/core/q_shared.cpp"
	"${SrcDir}/core/q_shared.h"
	"${SrcDir}/core/i_saved_game.h"
	"${SrcDir}/core/saved_game_class_archivers.h"
	"${SrcDir}/core/saved_game_helper.h"
	"${SrcDir}/core/saved_game_helper_fwd.h"
	"${SrcDir}/core/scope_guard.h"
	${SharedCommonFiles}
	)
source_group("common" FILES ${DF3GameCommonFiles})
set(DF3GameFiles ${DF3GameFiles} ${DF3GameCommonFiles})

set(DF3GameCommonSafeFiles
	${SharedCommonSafeFiles}
	"${SrcDir}/core/safe/files.h"
	"${SrcDir}/core/safe/files.cpp"
	)
source_group("common/safe" FILES ${DF3GameCommonSafeFiles})
set(DF3GameFiles ${DF3GameFiles} ${DF3GameCommonSafeFiles})

set(DF3GameRatlFiles
	"${SrcDir}/core/ratl/ratl.cpp"
	"${SrcDir}/core/ratl/array_vs.h"
	"${SrcDir}/core/ratl/bits_vs.h"
	"${SrcDir}/core/ratl/grid_vs.h"
	"${SrcDir}/core/ratl/handle_pool_vs.h"
	"${SrcDir}/core/ratl/hash_pool_vs.h"
	"${SrcDir}/core/ratl/map_vs.h"
	"${SrcDir}/core/ratl/pool_vs.h"
	"${SrcDir}/core/ratl/queue_vs.h"
	"${SrcDir}/core/ratl/ratl_common.h"
	"${SrcDir}/core/ratl/stack_vs.h"
	"${SrcDir}/core/ratl/string_vs.h"
	"${SrcDir}/core/ratl/vector_vs.h"
	)
source_group("ratl" FILES ${DF3GameRatlFiles})
set(DF3GameFiles ${DF3GameFiles} ${DF3GameRatlFiles})

set(DF3GameRavlFiles
	"${SrcDir}/core/ravl/CBounds.cpp"
	"${SrcDir}/core/ravl/CVec.cpp"
	"${SrcDir}/core/ravl/CBounds.h"
	"${SrcDir}/core/ravl/CMatrix.h"
	"${SrcDir}/core/ravl/CVec.h"
	)
source_group("ravl" FILES ${DF3GameRavlFiles})
set(DF3GameFiles ${DF3GameFiles} ${DF3GameRavlFiles})

set(DF3GameRuflFiles
	"${SrcDir}/core/rufl/hstring.cpp"
	"${SrcDir}/core/rufl/hstring.h"
	)
source_group("rufl" FILES ${DF3GameRuflFiles})
set(DF3GameFiles ${DF3GameFiles} ${DF3GameRuflFiles})

set(DF3GameRaglFiles
	"${SrcDir}/core/ragl/graph_region.h"
	"${SrcDir}/core/ragl/graph_vs.h"
	"${SrcDir}/core/ragl/kdtree_vs.h"
	"${SrcDir}/core/ragl/ragl_common.h"
	)
source_group("ragl" FILES ${DF3GameRaglFiles})
set(DF3GameFiles ${DF3GameFiles} ${DF3GameRaglFiles})

set(DF3GameRendererFiles
	"${SrcDir}/core/dfo_g2_types.h"
	"${SrcDir}/render/common/tr_types.h"
	)
source_group("renderer" FILES ${DF3GameRendererFiles})
set(DF3GameFiles ${DF3GameFiles} ${DF3GameRendererFiles})

set(DF3GameClientFiles
	"${SrcDir}/client/vmachine.h"
	)
source_group("client" FILES ${DF3GameClientFiles})
set(DF3GameFiles ${DF3GameFiles} ${DF3GameClientFiles})

if(WIN32)
	set(DF3GameWin32Files
		"${CMAKE_SOURCE_DIR}/packaging/windows/game.rc")
	source_group("win32" FILES ${DF3GameWin32Files})
	set(DF3GameFiles ${DF3GameFiles} ${DF3GameWin32Files})
endif(WIN32)

add_library(${DF3Game} SHARED ${DF3GameFiles})
# DET-04: client game uses its own PRNG stream so rendering/FX never perturb simulation.
set_property(SOURCE ${GameSharedCGameFiles}
	APPEND PROPERTY COMPILE_DEFINITIONS "Q_irand=CG_irand" "Q_flrand=CG_flrand")
df3_legacy_string_literals(${DF3Game})
df3_no_undefined_symbols(${DF3Game})

set_property(TARGET ${DF3Game} APPEND PROPERTY COMPILE_OPTIONS ${OPENJK_VISIBILITY_FLAGS})

if(NOT MSVC)
	set_target_properties(${DF3Game} PROPERTIES PREFIX "")
endif()

if(WIN32)
	install(TARGETS ${DF3Game}
		RUNTIME
		DESTINATION "${JAInstallDir}"
		COMPONENT ${JAClientComponent})
else(WIN32)
	if(MakeApplicationBundles AND BuildEngine)
		install(TARGETS ${DF3Game}
			LIBRARY
			DESTINATION "${JAInstallDir}/${Engine}.app/Contents/MacOS"
			COMPONENT ${JAClientComponent})
	else()
		install(TARGETS ${DF3Game}
			LIBRARY
			DESTINATION "${JAInstallDir}"
			COMPONENT ${JAClientComponent})
	endif()
endif()

set_target_properties(${DF3Game} PROPERTIES COMPILE_DEFINITIONS "${DF3GameDefines}")
set_target_properties(${DF3Game} PROPERTIES INCLUDE_DIRECTORIES "${DF3GameIncludeDirectories}")
set_target_properties(${DF3Game} PROPERTIES PROJECT_LABEL "DF3 Unified Game Library")
target_link_libraries(${DF3Game} dffx df3physics)
if(DF3GameLibraries)
	target_link_libraries(${DF3Game} ${DF3GameLibraries})
endif(DF3GameLibraries)

if(NOT MSVC)
	if(APPLE)
		target_link_options(${DF3Game} PRIVATE "-Wl,-undefined,error")
	else()
		target_link_options(${DF3Game} PRIVATE "-Wl,--no-undefined")
	endif()
endif()
