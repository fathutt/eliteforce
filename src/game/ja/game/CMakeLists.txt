#============================================================================
# Copyright (C) 2013 - 2018, OpenJK contributors
#
# This file is part of the OpenJK source code.
#
# OpenJK is free software; you can redistribute it and/or modify it
# under the terms of the GNU General Public License version 2 as
# published by the Free Software Foundation.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, see <http://www.gnu.org/licenses/>.
#============================================================================

# Make sure the user is not executing this script directly
if(NOT InOpenJK)
	message(FATAL_ERROR "Use the top-level cmake script!")
endif(NOT InOpenJK)

# Defined when a game library is being compiled, as opposed to the engine. It
# was called SP_GAME, which named the wrong thing: SP in this tree means three
# different things, and only one of them is single-player. The other two are
# spawn functions - SP_worldspawn, SP_trigger_push, two hundred of them - and
# the STRIP string package, SP_GetStringText and the .sp files on disk. This
# one was the odd one out, and the distinction it draws is engine or game
# module, which has nothing to do with either.
#
# Its counterpart is DF3_ENGINE; see the note in src/CMakeLists.txt.
set(JAGameDefines ${SharedDefines} "DF3_GAME_MODULE")
# ${JADir} sits ahead of ${SrcDir} here, the same way ${JODir} does in the
# other game's list. It is what makes "game/g_shared.h" and "cgame/cg_local.h"
# resolve into this tree: they used to resolve through ${SrcDir} because this
# gamecode was inside code/, and src/core/safe/files.cpp still writes the
# first of those - it is compiled into both game libraries and has to reach
# whichever gamecode it is being built into.
set(JAGameIncludeDirectories
	${SrcDir}
	"${JADir}"
	"${GameCommonDir}"
	${SrcDir}
	"${JADir}/game"
	"${GSLIncludeDirectory}"
	"${CMAKE_BINARY_DIR}/src"
	)

if(WIN32)
	set(JAGameLibraries "winmm")
endif(WIN32)

set(JAGameGameFiles
	"${JADir}/game/AI_Animal.cpp"
	"${JADir}/game/AI_AssassinDroid.cpp"
	"${JADir}/game/AI_BobaFett.cpp"
	"${JADir}/game/AI_Civilian.cpp"
	"${JADir}/game/AI_GalakMech.cpp"
	"${JADir}/game/AI_Grenadier.cpp"
	"${JADir}/game/AI_HazardTrooper.cpp"
	"${JADir}/game/AI_Howler.cpp"
	"${JADir}/game/AI_Jedi.cpp"
	"${JADir}/game/AI_Rancor.cpp"
	"${JADir}/game/AI_RocketTrooper.cpp"
	"${JADir}/game/AI_SaberDroid.cpp"
	"${JADir}/game/AI_SandCreature.cpp"
	"${JADir}/game/AI_Seeker.cpp"
	"${JADir}/game/AI_Sniper.cpp"
	"${JADir}/game/AI_Stormtrooper.cpp"
	"${JADir}/game/AI_Tusken.cpp"
	"${JADir}/game/AI_Utils.cpp"
	"${JADir}/game/AI_Wampa.cpp"
	"${JADir}/game/g_active.cpp"
	"${JADir}/game/g_breakable.cpp"
	"${JADir}/game/g_client.cpp"
	"${JADir}/game/g_cmds.cpp"
	"${JADir}/game/g_combat.cpp"
	"${JADir}/game/g_emplaced.cpp"
	"${JADir}/game/g_fx.cpp"
	"${JADir}/game/g_items.cpp"
	"${JADir}/game/g_main.cpp"
	"${JADir}/game/g_misc.cpp"
	"${JADir}/game/g_nav.cpp"
	"${JADir}/game/g_navigator.cpp"
	"${JADir}/game/g_navnew.cpp"
	"${JADir}/game/g_rail.cpp"
	"${JADir}/game/g_savegame.cpp"
	"${JADir}/game/g_spawn.cpp"
	"${JADir}/game/g_svcmds_ja.cpp"
	"${JADir}/game/g_svcmds_table.h"
	"${JADir}/game/g_target_ja.cpp"
	"${JADir}/game/g_trigger.cpp"
	"${JADir}/game/g_turret.cpp"
	"${JADir}/game/g_utils.cpp"
	"${JADir}/game/g_weapon.cpp"
	"${JADir}/game/g_weaponLoad_table.h"
	"${SrcDir}/core/GenericParser2.cpp"
	"${JADir}/game/NPC.cpp"
	"${JADir}/game/NPC_behavior.cpp"
	"${JADir}/game/NPC_combat.cpp"
	"${JADir}/game/NPC_goal.cpp"
	"${JADir}/game/NPC_move.cpp"
	"${JADir}/game/NPC_reactions.cpp"
	"${JADir}/game/NPC_senses.cpp"
	"${JADir}/game/NPC_spawn.cpp"
	"${JADir}/game/NPC_stats.cpp"
	"${JADir}/game/NPC_utils.cpp"
	"${JADir}/game/Q3_Interface.h"
	"${JADir}/game/wp_blaster_pistol.cpp"
	"${JADir}/game/wp_concussion.cpp"
	"${JADir}/game/wp_noghri_stick.cpp"
	"${JADir}/game/wp_saber.cpp"
	"${JADir}/game/wp_tusken.cpp"
	"${JADir}/game/Q3_Interface.cpp"
	"${JADir}/game/bg_misc.cpp"
	"${JADir}/game/bg_pangles.cpp"
	"${JADir}/game/bg_panimate.cpp"
	"${JADir}/game/bg_pmove.cpp"
	"${JADir}/game/bg_slidemove.cpp"
	"${JADir}/game/AnimalNPC.cpp"
	"${JADir}/game/bg_vehicleLoad.cpp"
	"${JADir}/game/FighterNPC.cpp"
	"${JADir}/game/g_vehicles.cpp"
	"${JADir}/game/SpeederNPC.cpp"
	"${JADir}/game/WalkerNPC.cpp"
	"${JADir}/game/anims.h"
	"${JADir}/game/b_local.h"
	"${JADir}/game/b_public.h"
	"${JADir}/game/bg_public.h"
	"${JADir}/game/common_headers.h"
	"${JADir}/game/g_functions_table.h"
	"${JADir}/game/g_local.h"
	"${JADir}/game/g_nav.h"
	"${JADir}/game/g_navigator.h"
	"${JADir}/game/g_shared.h"
	"${SrcDir}/core/GenericParser2.h"
	"${JADir}/game/hitlocs.h"
	"${JADir}/game/objectives.h"
	"${JADir}/game/g_vehicles.h"
	)
source_group("game" FILES ${JAGameGameFiles})
set(JAGameFiles ${JAGameFiles} ${JAGameGameFiles})

set(JAGameCGameFiles
	"${JADir}/cgame/cg_camera.cpp"
	"${JADir}/cgame/cg_draw.cpp"
	"${JADir}/cgame/cg_ents.cpp"
	"${JADir}/cgame/cg_event.cpp"
	"${JADir}/cgame/cg_headers.cpp"
	"${JADir}/cgame/cg_info.cpp"
	"${JADir}/cgame/cg_main.cpp"
	"${JADir}/cgame/cg_players.cpp"
	"${JADir}/cgame/cg_predict.cpp"
	"${JADir}/cgame/cg_scoreboard.cpp"
	"${JADir}/cgame/cg_snapshot.cpp"
	"${JADir}/cgame/cg_view.cpp"
	"${JADir}/cgame/cg_weapons.cpp"
	"${JADir}/cgame/FX_Concussion.cpp"
	"${JADir}/cgame/FX_NoghriShot.cpp"
	"${JADir}/cgame/FX_TuskenShot.cpp"
	"${JADir}/cgame/FxSystem.cpp"
	"${JADir}/cgame/cg_headers.h"
	"${JADir}/cgame/cg_local.h"
	"${JADir}/cgame/cg_datapad_game.h"
	"${JADir}/cgame/cg_media.h"
	"${JADir}/cgame/common_headers.h"
	)
source_group("cgame" FILES ${JAGameCGameFiles})
set(JAGameFiles ${JAGameFiles} ${JAGameCGameFiles})
set(JAGameFiles ${JAGameFiles} ${GameSharedCGameFiles} ${GameSharedCGameHeaders} ${GameSharedIcarusFiles} ${GameSharedGameHeaders} ${GameSharedGameFiles})

set(JAGameUIFiles
	)
source_group("ui" FILES ${JAGameUIFiles})
set(JAGameFiles ${JAGameFiles} ${JAGameUIFiles})

set(JAGameCommonFiles
	"${SrcDir}/core/tri_coll_test.cpp"
	"${SrcDir}/core/sstring.h"
	"${SrcDir}/core/tags.h"
	"${SrcDir}/core/timing.h"
	"${SrcDir}/core/q_shared.cpp"
	"${SrcDir}/core/q_shared.h"
	"${SrcDir}/core/i_saved_game.h"
	"${SrcDir}/core/saved_game_class_archivers.h"
	"${SrcDir}/core/saved_game_helper.h"
	"${SrcDir}/core/saved_game_helper_fwd.h"
	"${SrcDir}/core/scope_guard.h"
	${SharedCommonFiles}
	)
source_group("common" FILES ${JAGameCommonFiles})
set(JAGameFiles ${JAGameFiles} ${JAGameCommonFiles})

set(JAGameCommonSafeFiles
	${SharedCommonSafeFiles}
	"${SrcDir}/core/safe/files.h"
	"${SrcDir}/core/safe/files.cpp"
	"${SrcDir}/core/safe/memory.h"
	)
source_group("common/safe" FILES ${JAGameCommonSafeFiles})
set(JAGameFiles ${JAGameFiles} ${JAGameCommonSafeFiles})

set(JAGameIcarusFiles
	"${JADir}/icarus/IcarusImplementation.cpp"
	"${JADir}/icarus/IcarusImplementation.h"
	"${JADir}/icarus/StdAfx.h"
	)
source_group("icarus" FILES ${JAGameIcarusFiles})
set(JAGameFiles ${JAGameFiles} ${JAGameIcarusFiles})

set(JAGameRatlFiles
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
source_group("ratl" FILES ${JAGameRatlFiles})
set(JAGameFiles ${JAGameFiles} ${JAGameRatlFiles})

set(JAGameRavlFiles
	"${SrcDir}/core/ravl/CBounds.cpp"
	"${SrcDir}/core/ravl/CVec.cpp"
	"${SrcDir}/core/ravl/CBounds.h"
	"${SrcDir}/core/ravl/CMatrix.h"
	"${SrcDir}/core/ravl/CVec.h"
	)
source_group("ravl" FILES ${JAGameRavlFiles})
set(JAGameFiles ${JAGameFiles} ${JAGameRavlFiles})

set(JAGameRuflFiles
	"${SrcDir}/core/rufl/hfile.cpp"
	"${SrcDir}/core/rufl/hstring.cpp"
	"${SrcDir}/core/rufl/hfile.h"
	"${SrcDir}/core/rufl/hstring.h"
	)
source_group("rufl" FILES ${JAGameRuflFiles})
set(JAGameFiles ${JAGameFiles} ${JAGameRuflFiles})

set(JAGameRaglFiles
	"${SrcDir}/core/ragl/graph_region.h"
	"${SrcDir}/core/ragl/graph_vs.h"
	"${SrcDir}/core/ragl/kdtree_vs.h"
	"${SrcDir}/core/ragl/ragl_common.h"
	)
source_group("ragl" FILES ${JAGameRaglFiles})
set(JAGameFiles ${JAGameFiles} ${JAGameRaglFiles})

set(JAGameG2Files
	"${SrcDir}/render/ghoul2/G2.h"
	"${SrcDir}/render/ghoul2/ghoul2_gore.h"
	)
source_group("ghoul2" FILES ${JAGameG2Files})
set(JAGameFiles ${JAGameFiles} ${JAGameG2Files})

set(JAGameRendererFiles
	"${SrcDir}/render/common/mdx_format.h"
	"${SrcDir}/render/common/tr_types.h"
	)
source_group("renderer" FILES ${JAGameRendererFiles})
set(JAGameFiles ${JAGameFiles} ${JAGameRendererFiles})

set(JAGameClientFiles
	"${SrcDir}/client/vmachine.h"
	)
source_group("client" FILES ${JAGameClientFiles})
set(JAGameFiles ${JAGameFiles} ${JAGameClientFiles})

if(WIN32)
	set(JAGameWin32Files
		"${CMAKE_SOURCE_DIR}/packaging/windows/game.rc")
	source_group("win32" FILES ${JAGameWin32Files})
	set(JAGameFiles ${JAGameFiles} ${JAGameWin32Files})
endif(WIN32)

add_library(${JAGame} SHARED ${JAGameFiles})
# THE CLIENT GAME DRAWS FROM ITS OWN DICE - DET-04, and cg_random.cpp says why.
# Every client game source has Q_irand and Q_flrand renamed to CG_irand and
# CG_flrand, so nothing it draws for a picture moves what the game draws next.
set_property(SOURCE ${JAGameCGameFiles} ${GameSharedCGameFiles}
	APPEND PROPERTY COMPILE_DEFINITIONS "Q_irand=CG_irand" "Q_flrand=CG_flrand")
# cgame and icarus are compiled into this library, so the whole of the legacy
# gamecode is covered here. See df3_legacy_string_literals in the root
# CMakeLists for why, and for what it would take to drop this line.
df3_legacy_string_literals(${JAGame})
df3_no_undefined_symbols(${JAGame})

# Hide symbols not explicitly marked public.
set_property(TARGET ${JAGame} APPEND PROPERTY COMPILE_OPTIONS ${OPENJK_VISIBILITY_FLAGS})

if(NOT MSVC)
	# remove "lib" prefix for .so/.dylib files
	set_target_properties(${JAGame} PROPERTIES PREFIX "")
endif()

if(WIN32)
	install(TARGETS ${JAGame}
		RUNTIME
		DESTINATION "${JAInstallDir}"
		COMPONENT ${JAClientComponent})
else(WIN32)
	if(MakeApplicationBundles AND BuildEngine)
		install(TARGETS ${JAGame}
			LIBRARY
			DESTINATION "${JAInstallDir}/${Engine}.app/Contents/MacOS"
			COMPONENT ${JAClientComponent})
	else()
		install(TARGETS ${JAGame}
			LIBRARY
			DESTINATION "${JAInstallDir}"
			COMPONENT ${JAClientComponent})
	endif()
endif()

set_target_properties(${JAGame} PROPERTIES COMPILE_DEFINITIONS "${JAGameDefines}")
set_target_properties(${JAGame} PROPERTIES INCLUDE_DIRECTORIES "${JAGameIncludeDirectories}")
set_target_properties(${JAGame} PROPERTIES PROJECT_LABEL "Jedi Academy Game Library")
# no libraries used
if(JAGameLibraries)
	target_link_libraries(${JAGame} ${JAGameLibraries})
endif(JAGameLibraries)

# NOTHING UNDEFINED, and it is the linker that has to say so.
#
# A shared object may have undefined symbols by design - they are meant to be
# resolved by whatever loads it - so a declaration that disagrees with its
# definition links cleanly here and dies the first time the code runs. That is
# what happened to the datapad: "extern const char *weaponDesc[13]" against a
# definition of "char *weaponDesc[13]" is two symbols in C++, and the module
# built, shipped and would have died on the weapons page. MSVC has no such rule
# and found it in one link.
#
# The game modules take everything they need through a struct handed to them at
# startup, so they genuinely have nothing to resolve later. Saying that out loud
# turns a whole class of mistake into a build failure.
if(NOT MSVC)
	if(APPLE)
		target_link_options(${JAGame} PRIVATE "-Wl,-undefined,error")
	else()
		target_link_options(${JAGame} PRIVATE "-Wl,--no-undefined")
	endif()
endif()
