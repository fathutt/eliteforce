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

set(JOGameDefines ${SharedDefines} "DF3_GAME_OUTCAST" "DF3_GAME_MODULE")

# ${SrcDir} is on this list so that this tree can name what it includes from the
# engine instead of counting directory levels back to it. Thirty-seven includes
# here reached across as "../../src/core/q_shared.h" or, worse,
# "../src/core/..." - which resolved only because src/game/jo itself is an
# include directory, so the path went src/game/jo/../code. Two spellings of the same
# thing, both of them depending on how deeply this tree happens to sit, and they
# would have broken differently the moment it moved.
set(JOGameIncludeDirectories
	"${JODir}"
	"${GameCommonDir}"
	"${JODir}/game"
	"${SrcDir}"
	"${SrcDir}"
	"${GSLIncludeDirectory}"
	"${CMAKE_BINARY_DIR}/src"
	)
if(WIN32)
	set(JOGameLibraries "winmm")
endif(WIN32)

set(JOGameGameFiles
	"${JODir}/game/AI_GalakMech.cpp"
	"${JODir}/game/AI_Grenadier.cpp"
	"${JODir}/game/AI_Howler.cpp"
	"${JODir}/game/AI_Jedi.cpp"
	"${JODir}/game/AI_Seeker.cpp"
	"${JODir}/game/AI_Sniper.cpp"
	"${JODir}/game/AI_Stormtrooper.cpp"
	"${JODir}/game/AI_Utils.cpp"
	"${JODir}/game/NPC.cpp"
	"${JODir}/game/NPC_behavior.cpp"
	"${JODir}/game/NPC_combat.cpp"
	"${JODir}/game/NPC_goal.cpp"
	"${JODir}/game/NPC_move.cpp"
	"${JODir}/game/NPC_reactions.cpp"
	"${JODir}/game/NPC_senses.cpp"
	"${JODir}/game/NPC_spawn.cpp"
	"${JODir}/game/NPC_stats.cpp"
	"${JODir}/game/NPC_utils.cpp"
	"${JODir}/game/Q3_Interface.cpp"
	"${JODir}/game/Q3_Registers.cpp"
	"${JODir}/game/bg_misc.cpp"
	"${JODir}/game/bg_pangles.cpp"
	"${JODir}/game/bg_panimate.cpp"
	"${JODir}/game/bg_pmove.cpp"
	"${JODir}/game/bg_slidemove.cpp"
	"${JODir}/game/g_ICARUS.cpp"
	"${JODir}/game/g_active.cpp"
	"${JODir}/game/g_breakable.cpp"
	"${JODir}/game/g_client.cpp"
	"${JODir}/game/g_cmds.cpp"
	"${JODir}/game/g_combat.cpp"
	"${JODir}/game/g_fx.cpp"
	"${JODir}/game/g_items.cpp"
	"${JODir}/game/g_main.cpp"
	"${JODir}/game/g_misc.cpp"
	"${JODir}/game/g_nav.cpp"
	"${JODir}/game/g_navnew.cpp"
	"${JODir}/game/g_navigator.cpp"
	"${JODir}/game/g_savegame.cpp"
	"${JODir}/game/g_spawn.cpp"
	"${JODir}/game/g_svcmds_jo.cpp"
	"${JODir}/game/g_svcmds_table.h"
	"${JODir}/game/g_target_jo.cpp"
	"${JODir}/game/g_trigger.cpp"
	"${JODir}/game/g_turret.cpp"
	"${JODir}/game/g_utils.cpp"
	"${JODir}/game/g_weapon.cpp"
	"${JODir}/game/g_weaponLoad_table.h"
	"${SrcDir}/core/GenericParser2.cpp"
	"${JODir}/game/wp_bryar_pistol.cpp"
	"${JODir}/game/wp_saber.cpp"
	"${JODir}/game/Q3_Interface.h"
	"${JODir}/game/Q3_Registers.h"
	"${JODir}/game/anims.h"
	"${JODir}/game/b_local.h"
	"${JODir}/game/b_public.h"
	"${JODir}/game/bg_public.h"
	"${JODir}/game/g_functions_table.h"
	"${JODir}/game/g_headers.h"
	"${JODir}/game/g_icarus.h"
	"${JODir}/game/g_local.h"
	"${JODir}/game/g_nav.h"
	"${JODir}/game/g_navigator.h"
	"${JODir}/game/g_shared.h"
	"${SrcDir}/core/GenericParser2.h"
	"${JODir}/game/objectives.h"
	)
source_group("game" FILES ${JOGameGameFiles})
set(JOGameFiles ${JOGameFiles} ${JOGameGameFiles})

set(JOGameCGameFiles
	"${JODir}/cgame/FxSystem.cpp"
	"${JODir}/cgame/cg_camera.cpp"
	"${JODir}/cgame/cg_draw.cpp"
	"${JODir}/cgame/cg_ents.cpp"
	"${JODir}/cgame/cg_event.cpp"
	"${JODir}/cgame/cg_info.cpp"
	"${JODir}/cgame/cg_local.h"
	"${JODir}/cgame/cg_main.cpp"
	"${JODir}/cgame/cg_datapad_game.h"
	"${JODir}/cgame/common_headers.h"
	"${JODir}/cgame/cg_media.h"
	"${JODir}/cgame/cg_players.cpp"
	"${JODir}/cgame/cg_predict.cpp"
	"${JODir}/cgame/cg_scoreboard.cpp"
	"${JODir}/cgame/cg_snapshot.cpp"
	"${JODir}/cgame/cg_view.cpp"
	"${JODir}/cgame/cg_weapons.cpp"
	"${JODir}/cgame/strip_objectives.h"
	)
source_group("cgame" FILES ${JOGameCGameFiles})
set(JOGameFiles ${JOGameFiles} ${JOGameCGameFiles})
set(JOGameFiles ${JOGameFiles} ${GameSharedCGameFiles} ${GameSharedCGameHeaders} ${GameSharedIcarusFiles} ${GameSharedGameHeaders} ${GameSharedGameFiles})

set(JOGameUIFiles
	)
source_group("ui" FILES ${JOGameUIFiles})
set(JOGameFiles ${JOGameFiles} ${JOGameUIFiles})

set(JOGameCommonFiles
	#We only have JKA qcommon files now.
	"${SrcDir}/core/tri_coll_test.cpp"
	"${SrcDir}/core/q_shared.cpp"
	"${SrcDir}/core/q_shared.h"
	"${SrcDir}/core/i_saved_game.h"
	"${SrcDir}/core/saved_game_class_archivers.h"
	"${SrcDir}/core/saved_game_helper.h"
	"${SrcDir}/core/saved_game_helper_fwd.h"
	"${SrcDir}/core/scope_guard.h"
	${SharedCommonFiles}
	)
source_group("common" FILES ${JOGameCommonFiles})
set(JOGameFiles ${JOGameFiles} ${JOGameCommonFiles})

set(JOGameCommonSafeFiles
	${SharedCommonSafeFiles}
	"${SrcDir}/core/safe/files.h"
	"${SrcDir}/core/safe/files.cpp"
	)
source_group("common/safe" FILES ${JOGameCommonSafeFiles})
set(JOGameFiles ${JOGameFiles} ${JOGameCommonSafeFiles})

set(JOGameIcarusFiles
	"${JODir}/icarus/IcarusImplementation.cpp"
	"${JODir}/icarus/icarus.h"
	"${JODir}/icarus/interface.h"
	"${JODir}/icarus/IcarusImplementation.h"
	)
source_group("icarus" FILES ${JOGameIcarusFiles})
set(JOGameFiles ${JOGameFiles} ${JOGameIcarusFiles})

set(JOGameRuflFiles
	"${SrcDir}/core/rufl/hstring.cpp"
	"${SrcDir}/core/rufl/hstring.h"
	)
source_group("rufl" FILES ${JOGameRuflFiles})
set(JOGameFiles ${JOGameFiles} ${JOGameRuflFiles})

if(WIN32)
	set(JOGameWin32Files
		"${CMAKE_SOURCE_DIR}/packaging/windows/game.rc")
	source_group("win32" FILES ${JOGameWin32Files})
	set(JOGameFiles ${JOGameFiles} ${JOGameWin32Files})
endif(WIN32)

add_library(${JOGame} SHARED ${JOGameFiles})
# THE CLIENT GAME DRAWS FROM ITS OWN DICE - DET-04, and cg_random.cpp says why.
# Every client game source has Q_irand and Q_flrand renamed to CG_irand and
# CG_flrand, so nothing it draws for a picture moves what the game draws next.
set_property(SOURCE ${JOGameCGameFiles} ${GameSharedCGameFiles}
	APPEND PROPERTY COMPILE_DEFINITIONS "Q_irand=CG_irand" "Q_flrand=CG_flrand")
# cgame and icarus are compiled into this library, so the whole of the legacy
# gamecode is covered here. See df3_legacy_string_literals in the root
# CMakeLists for why, and for what it would take to drop this line.
df3_legacy_string_literals(${JOGame})
df3_no_undefined_symbols(${JOGame})

if(NOT MSVC)
	# remove "lib" prefix for .so/.dylib files
	set_target_properties(${JOGame} PROPERTIES PREFIX "")
endif()

if(WIN32)
	install(TARGETS ${JOGame} RUNTIME DESTINATION "${JOInstallDir}")
else(WIN32)
	if(MakeApplicationBundles AND BuildEngine)
		install(TARGETS ${JOGame} LIBRARY DESTINATION "${JOInstallDir}/${Engine}.app/Contents/MacOS")
	else(MakeApplicationBundles AND BuildEngine)
		install(TARGETS ${JOGame} LIBRARY DESTINATION "${JOInstallDir}")
	endif(MakeApplicationBundles AND BuildEngine)
endif(WIN32)

set_target_properties(${JOGame} PROPERTIES COMPILE_DEFINITIONS "${JOGameDefines}")

# Hide symbols not explicitly marked public.
set_property(TARGET ${JOGame} APPEND PROPERTY COMPILE_OPTIONS ${OPENJK_VISIBILITY_FLAGS})

set_target_properties(${JOGame} PROPERTIES INCLUDE_DIRECTORIES "${JOGameIncludeDirectories}")
set_target_properties(${JOGame} PROPERTIES PROJECT_LABEL "Jedi Outcast Game Library")
# no libraries used
if(JOGameLibraries)
	target_link_libraries(${JOGame} ${JOGameLibraries})
endif(JOGameLibraries)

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
		target_link_options(${JOGame} PRIVATE "-Wl,-undefined,error")
	else()
		target_link_options(${JOGame} PRIVATE "-Wl,--no-undefined")
	endif()
endif()
