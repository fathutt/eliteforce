#============================================================================
# Copyright (C) 2013 - 2018, OpenJK contributors
# Copyright (C) 2026 DF3 contributors
#
# This file is part of DF3 (GPLv2-only).
#============================================================================

if(NOT InOpenJK)
	message(FATAL_ERROR "Use the top-level cmake script!")
endif(NOT InOpenJK)

# Unified single static game library linked directly into df3 (ARC-83, ARC-97).
set(DF3GameDefines ${SharedDefines})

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
# animtable.cpp is compiled directly into Engine (EngineCGameFiles) while kept in
# GameSharedCGameFiles for check_sources.py / check_game_shared.py symmetry.
list(REMOVE_ITEM DF3GameFiles "${GameCommonDir}/cgame/animtable.cpp")

set(DF3GameCommonFiles
	"${SrcDir}/core/campaign.h"
	"${SrcDir}/core/tri_coll_test.cpp"
	"${SrcDir}/core/sstring.h"
	"${SrcDir}/core/tags.h"
	"${SrcDir}/core/q_shared.h"
	"${SrcDir}/core/i_saved_game.h"
	"${SrcDir}/core/saved_game_class_archivers.h"
	"${SrcDir}/core/saved_game_helper.h"
	"${SrcDir}/core/saved_game_helper_fwd.h"
	"${SrcDir}/core/scope_guard.h"
	)
source_group("common" FILES ${DF3GameCommonFiles})
set(DF3GameFiles ${DF3GameFiles} ${DF3GameCommonFiles})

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

add_library(${DF3Game} STATIC ${DF3GameFiles})
# DET-04: client game uses its own PRNG stream so rendering/FX never perturb simulation.
set_property(SOURCE ${GameSharedCGameFiles}
	APPEND PROPERTY COMPILE_DEFINITIONS "Q_irand=CG_irand" "Q_flrand=CG_flrand")
df3_legacy_string_literals(${DF3Game})

set_property(TARGET ${DF3Game} APPEND PROPERTY COMPILE_OPTIONS ${OPENJK_VISIBILITY_FLAGS})

set_target_properties(${DF3Game} PROPERTIES COMPILE_DEFINITIONS "${DF3GameDefines}")
set_target_properties(${DF3Game} PROPERTIES INCLUDE_DIRECTORIES "${DF3GameIncludeDirectories}")
set_target_properties(${DF3Game} PROPERTIES PROJECT_LABEL "DF3 Unified Game Library")
target_link_libraries(${DF3Game} dffx df3physics)
if(DF3GameLibraries)
	target_link_libraries(${DF3Game} ${DF3GameLibraries})
endif(DF3GameLibraries)
