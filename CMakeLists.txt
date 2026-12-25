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

# The <min>...<policy_max> syntax is needed to remain compatible with 3.1, but also newer versions that dropped 3.1 compatibility
# More info here: https://cmake.org/cmake/help/latest/command/cmake_minimum_required.html
cmake_minimum_required(VERSION 3.1...3.31)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.9" CACHE STRING "Minimum OS X deployment version")

set(InOpenJK ON)

set(ProjectName "DF3" CACHE STRING "Project Name")
project(${ProjectName})

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

# Install layout beside the executable (FMT-10, DF-Shared-Formats section 6):
#   <exe>/assets/   platform payload (shaders.pak, fonts, icons, shared rml/shaders/textures, df3_manifest.txt)
#   <exe>/data/     game trees (shared/, ja/, jo/, each game with game.dfscript)
#
# Visual Studio is a multi-config generator: binaries sit in <out>/<Config>/,
# so assets/ and data/ must sit inside <out>/$<CONFIG>/ beside the binary.
if(CMAKE_CONFIGURATION_TYPES)
    set(DF3_ASSETS_DIR "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>/assets")
    set(DF3_DATA_DIR   "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>/data")
else()
    set(DF3_ASSETS_DIR "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets")
    set(DF3_DATA_DIR   "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/data")
endif()

#=============================================================================
#
# DF3 build policy
#
#   Everything enforceable is enforced here or in tools/ci/, and each gate
#   there says in its own header what it refuses and why. Do not weaken one
#   without saying so in the commit that does it.
#
#=============================================================================

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(DF3_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(DF3_ENABLE_ASAN        "Build with AddressSanitizer" OFF)
option(DF3_ENABLE_UBSAN       "Build with UndefinedBehaviorSanitizer" OFF)
option(DF3_ENABLE_TSAN        "Build with ThreadSanitizer" OFF)

if(MSVC)
    add_compile_options(/utf-8 /permissive- /W4)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS _SCL_SECURE_NO_WARNINGS)
    # C4715: not all control paths return a value. See the note on the other
    # branch - this is the same rule for the other compiler.
    add_compile_options(/we4715)
    if(DF3_WARNINGS_AS_ERRORS)
        add_compile_options(/WX)
    endif()
else()
    add_compile_options(-finput-charset=UTF-8 -fexec-charset=UTF-8)
    add_compile_options(-Wall -Wextra)
    # One warning promoted to an error, and it earned it.
    #
    # NPC_UpdateFiringAngles had its whole body inside #if 0 - declared
    # qboolean, returning nothing, called six times per game from the NPC
    # combat code. Falling off the end of a function that has to return a value
    # is undefined behaviour, and the compiler had been saying so on every
    # build of that file since the block was disabled. The warning was in a log
    # nobody reads, among thousands of lines of the same.
    #
    # The value it returned was discarded at all twelve call sites, which is
    # the only reason this was quiet rather than a crash. That is luck, and a
    # warning nobody reads is not a check.
    add_compile_options(-Werror=return-type)
    # Legacy noise we accept for now; each entry is a debt item, not a policy.
    add_compile_options(
        -Wno-unused-parameter        # pervasive in Raven/id code
        -Wno-missing-field-initializers
        -Wno-invalid-offsetof
        -Wno-comment)
    # Not debt: MSVC makes this an error under /permissive- (/Zc:strictStrings),
    # so silencing it on GCC only meant Windows found it first, every time, on
    # CI. Same rule on both compilers or the two do not agree on what compiles.
    add_compile_options(-Werror=write-strings)
    # CI-24 / BLD-01: format-string mismatches and non-literal format strings are UB/security bugs.
    add_compile_options(-Werror=format -Wformat-security)

    # BENCH-02: Strip absolute source and build-root paths from __FILE__, debug info,
    # and ELF build RPATH so identical sources built in two roots match byte-for-byte.
    set(CMAKE_BUILD_RPATH_USE_ORIGIN ON)
    set(DF3_PREFIX_MAP_OPTIONS
        "-ffile-prefix-map=${CMAKE_SOURCE_DIR}=."
        "-ffile-prefix-map=${CMAKE_BINARY_DIR}=build"
    )
    add_compile_options(${DF3_PREFIX_MAP_OPTIONS})

    # BLD-01: ELF hardening flags on Linux (guarded off on MSVC/MinGW/Apple).
    # _FORTIFY_SOURCE requires compiler optimization (-O1+), so it is deliberately
    # enabled only in non-Debug, non-ASan builds and absent in Debug/san builds.
    set(DF3_HARDENING_COMPILE_OPTIONS "")
    set(DF3_HARDENING_LINK_OPTIONS "")
    if(UNIX AND NOT APPLE AND NOT MINGW)
        set(CMAKE_POSITION_INDEPENDENT_CODE ON)
        set(_df3_fortify_cond "$<AND:$<NOT:$<CONFIG:Debug>>,$<NOT:$<BOOL:${DF3_ENABLE_ASAN}>>,$<NOT:$<BOOL:${UseAddressSanitizer}>>>")
        set(DF3_HARDENING_COMPILE_OPTIONS
            -fstack-protector-strong
            "$<${_df3_fortify_cond}:-U_FORTIFY_SOURCE>"
            "$<${_df3_fortify_cond}:-D_FORTIFY_SOURCE=2>"
        )
        set(DF3_HARDENING_LINK_OPTIONS
            "LINKER:-z,relro,-z,now"
            "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:-pie>"
        )
        add_compile_options(${DF3_HARDENING_COMPILE_OPTIONS})
        add_link_options(${DF3_HARDENING_LINK_OPTIONS})
    endif()

    if(DF3_WARNINGS_AS_ERRORS)
        add_compile_options(-Werror)
    endif()
endif()

# ...except in the gamecode, which holds 1243 of the 1252 occurrences: every
# ent->classname = "func_door" in twenty years of Raven logic. Making those
# const means changing gEntity_t and everything that touches it - a refactor of
# game logic this project does not otherwise intend to touch.
#
# So the rule holds where the code is ours - engine, renderers, shared - and is
# suspended per target where it is not. A ratchet, like the layering baseline:
# call sites get fixed and targets leave this list, they never join it quietly.
function(df3_legacy_string_literals target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /Zc:strictStrings-)
    else()
        target_compile_options(${target} PRIVATE -Wno-write-strings)
    endif()
endfunction()

# Make a shared module link like a Windows DLL: refuse to produce one with
# symbols nothing defines.
#
# ELF is happy to link an .so full of undefined symbols and only fail when the
# process tries to call one. That is how a function whose body had been
# overwritten under a neighbour's name, and a definition left inside an #if 0,
# both survived every Linux build in this project and surfaced a week later as
# unresolved externals on the Windows packaging job - after the change they
# belonged to had already been merged. The link is the right place to find out.
#
# Not applied when a sanitizer is on: the runtime's symbols are resolved from
# the executable at load time, so a sanitized module is undefined by design.
function(df3_no_undefined_symbols target)
    if(MSVC)
        return() # already the default, and there is no equivalent flag
    endif()
    if(UseAddressSanitizer OR UseUndefinedSanitizer OR UseThreadSanitizer
       OR DF3_ENABLE_ASAN OR DF3_ENABLE_UBSAN OR DF3_ENABLE_TSAN)
        return()
    endif()
    if(APPLE)
        target_link_options(${target} PRIVATE "LINKER:-undefined,error")
    else()
        target_link_options(${target} PRIVATE "LINKER:--no-undefined")
    endif()
endfunction()

if(DF3_ENABLE_ASAN)
    add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address)
endif()
if(DF3_ENABLE_UBSAN)
    add_compile_options(-fsanitize=undefined -fno-sanitize-recover=all)
    add_link_options(-fsanitize=undefined)
endif()
if(DF3_ENABLE_TSAN)
    add_compile_options(-fsanitize=thread)
    add_link_options(-fsanitize=thread)
endif()


#=============================================================================
#
# Customizable options
#
#=============================================================================
option(BuildPortableVersion "Build portable version (does not read or write files from your user/home directory" OFF)


# One engine for both games. Which one it is at runtime is com_game, set on the
# command line; the launcher sets it from the assets it found.
option(BuildEngine "Build the engine" ON)
option(BuildGame "Build the unified DF3 gamecode library" ON)
# The one renderer. rd-vanilla was kept through phase 2 as something to compare
# against; it is gone, and with it the module boundary that existed only so two
# renderers could be swapped at runtime.
option(BuildRdVulkan "Build the Vulkan renderer" ON)

option(BuildTests "Build C++ unit tests (CTest)" OFF)
option(UseAddressSanitizer "Whether to enable runtime address sanitizer" OFF)
option(UseUndefinedSanitizer "Whether to enable runtime Undefined Behavior sanitizer" OFF)

include(CMakeDependentOption)
cmake_dependent_option(BuildSymbolServer "Build WIP Windows Symbol Server (experimental and unused)" OFF "NOT WIN32 OR NOT MSVC" OFF)

# Configure the use of bundled libraries.  By default, we assume the user is on
# a platform that does not require any bundling.
#
# Note that we always use the bundled copy of minizip, since it is modified to
# use Z_Malloc.

set(UseInternalZlibDefault   OFF)
set(UseInternalPNGDefault    OFF)
set(UseInternalJPEGDefault   OFF)

if(UseInternalLibs OR WIN32)
  set(UseInternalZlibDefault   ON)
  set(UseInternalPNGDefault    ON)
  set(UseInternalJPEGDefault   ON)
endif()

if(APPLE)
  set(UseInternalJPEGDefault ON)
  set(UseInternalPNGDefault  ON)
endif()

# SDL is not on this list any more. It is fetched and built from source like
# RmlUi, so there is no bundled copy to prefer and nothing on the machine to
# find - see the fetch further down. UseInternalSDL2 was the last option here
# that could be answered three different ways on three platforms.

option(UseInternalZlib   "If set, use bundled zlib."    ${UseInternalZlibDefault})
option(UseInternalPNG    "If set, use bundled libpng."  ${UseInternalPNGDefault})
option(UseInternalJPEG   "If set, use bundled libjpeg." ${UseInternalJPEGDefault})

# This option won't appear on non-Apple platforms.
if(APPLE)
  option(MakeApplicationBundles "Whether to build .app application bundles for engines built" ON)
endif()

#=============================================================================
#
# Custom CMake Modules needed
#
#=============================================================================
list(INSERT CMAKE_MODULE_PATH 0 "${CMAKE_SOURCE_DIR}/cmake/modules")
list(INSERT CMAKE_MODULE_PATH 0 "${CMAKE_SOURCE_DIR}/cmake")

option(DF3_COPY_COMPILE_COMMANDS "Copy compile_commands.json to the source tree" OFF)
if(CMAKE_EXPORT_COMPILE_COMMANDS AND DF3_COPY_COMPILE_COMMANDS)
	add_custom_target(
		copy-compile-commands ALL
		${CMAKE_COMMAND} -E copy_if_different
		${CMAKE_BINARY_DIR}/compile_commands.json
		${CMAKE_CURRENT_LIST_DIR})
endif()

#=============================================================================
#
# Architecture/OS defines
#
#=============================================================================
# ${Architecture} must match ARCH_STRING in q_platform.h,
# and is used in DLL names (jagamex86.dll, jagamex86.dylib, jagamei386.so).
if(WIN32)
	set(X86 ON)
	if(CMAKE_SIZEOF_VOID_P MATCHES "8")
		set(Architecture "x86_64")
		set(WIN64 TRUE)
	else()
		set(Architecture "x86")
		set(WIN64 FALSE)
	endif()
else()
	set(X86 OFF)
	if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$")
		set(Architecture "arm64")
		add_definitions(-DPNG_ARM_NEON_OPT=0)
	elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^arm")
		set(Architecture "arm")
	elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^i.86$")
		set(X86 ON)
		if(APPLE)
			set(Architecture "x86")
		else()
			# e.g. Linux
			set(Architecture "i386")
		endif()
	elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^x86.64$")
		set(X86 ON)
		set(Architecture "x86_64")
	elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "powerpc")
		set(Architecture "ppc")
	elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "powerpc64")
		set(Architecture "ppc64")
	else()
		set(Architecture "${CMAKE_SYSTEM_PROCESSOR}")
	endif()
endif()

message(STATUS "Architecture is ${Architecture}")

if(WIN32 AND CMAKE_VERSION VERSION_LESS "3.4")
	message(WARNING "Building on Windows platform with CMake version less than 3.4 is deprecated. Manifest file will fail to be included.")
endif()

#=============================================================================
#
# Binary names
#
#=============================================================================
set(Engine "df3.${Architecture}")
set(DF3Game "df3game${Architecture}")
set(RDVulkanRenderer "rd-vulkan_${Architecture}")

#=============================================================================
#
# Paths
#
#=============================================================================
set(SrcDir "${CMAKE_SOURCE_DIR}/src")
set(GameDir "${CMAKE_SOURCE_DIR}/src/game")
set(GameCommonDir "${CMAKE_SOURCE_DIR}/src/game/common")
set(ThirdPartyDir "${CMAKE_SOURCE_DIR}/third_party")

# ARC-03: the gamecode both games compile, out of src/game/common rather than twice.
#
# The first of these were byte-identical in the two trees apart from one include
# line, so there was nothing to decide and nothing to lose - which is exactly why
# they go first: they prove the mechanics of sharing before the mechanics meet a
# file where the two versions actually disagree. The list is in the root
# CMakeLists so that the two games cannot drift apart in what they think is
# shared. See claude/DF3-ARC03-Rule.md.
set(GameSharedCGameFiles
	"${GameCommonDir}/cgame/FX_ATSTMain.cpp"
	"${GameCommonDir}/cgame/cg_consolecmds.cpp"
	"${GameCommonDir}/cgame/FxScheduler.cpp"
	"${GameCommonDir}/cgame/FxUtil.cpp"
	"${GameCommonDir}/cgame/FxPrimitives.cpp"
	"${GameCommonDir}/cgame/FxSystem.cpp"
	"${GameCommonDir}/cgame/animtable.cpp"
	"${GameCommonDir}/cgame/FxTemplate.cpp"
	"${GameCommonDir}/cgame/FX_Blaster.cpp"
	"${GameCommonDir}/cgame/FX_Bowcaster.cpp"
	"${GameCommonDir}/cgame/FX_BryarPistol.cpp"
	"${GameCommonDir}/cgame/FX_Concussion.cpp"
	"${GameCommonDir}/cgame/FX_DEMP2.cpp"
	"${GameCommonDir}/cgame/FX_Disruptor.cpp"
	"${GameCommonDir}/cgame/FX_Emplaced.cpp"
	"${GameCommonDir}/cgame/FX_Flechette.cpp"
	"${GameCommonDir}/cgame/FX_HeavyRepeater.cpp"
	"${GameCommonDir}/cgame/FX_NoghriShot.cpp"
	"${GameCommonDir}/cgame/FX_RocketLauncher.cpp"
	"${GameCommonDir}/cgame/FX_TuskenShot.cpp"
	"${GameCommonDir}/cgame/cam_spline.cpp"
	"${GameCommonDir}/cgame/cg_camera.cpp"
	"${GameCommonDir}/cgame/cg_draw.cpp"
	"${GameCommonDir}/cgame/cg_effects.cpp"
	"${GameCommonDir}/cgame/cg_ents.cpp"
	"${GameCommonDir}/cgame/cg_event.cpp"
	"${GameCommonDir}/cgame/cg_main.cpp"
	"${GameCommonDir}/cgame/cg_physics_debris.cpp"
	"${GameCommonDir}/cgame/cg_players.cpp"
	"${GameCommonDir}/cgame/cg_predict.cpp"
	"${GameCommonDir}/cgame/cg_scoreboard.cpp"
	"${GameCommonDir}/cgame/cg_servercmds.cpp"
	"${GameCommonDir}/cgame/cg_snapshot.cpp"
	"${GameCommonDir}/cgame/cg_view.cpp"
	"${GameCommonDir}/cgame/cg_weapons.cpp"
	"${GameCommonDir}/cgame/cg_credits.cpp"
	"${GameCommonDir}/cgame/cg_datapad.cpp"
	"${GameCommonDir}/cgame/cg_drawtools.cpp"
	"${GameCommonDir}/cgame/cg_hud.cpp"
	"${GameCommonDir}/cgame/cg_loadout.cpp"
	"${GameCommonDir}/cgame/cg_marks.cpp"
	"${GameCommonDir}/cgame/cg_syscalls.cpp"
	"${GameCommonDir}/cgame/cg_text.cpp"
	"${GameCommonDir}/cgame/cg_localents.cpp"
	"${GameCommonDir}/cgame/cg_lights.cpp"
	"${GameCommonDir}/cgame/cg_playerstate.cpp"
	"${GameCommonDir}/cgame/cg_random.cpp"
	)

# And the first HEADER of the client game. The two copies differed by two lines,
# both of them Academy declaring a wrapper Outcast had never needed: a local
# sound and a trace that collides with ghoul2 surfaces. Neither is Academy-only
# in substance - Outcast exports both traps - so rather than fork the header the
# two wrappers were written for Outcast as well, and the declaration is one file.
#
# The include spelling changed for the same reason the game headers' did: an
# unqualified "FxSystem.h" from FxPrimitives.h beside it finds its own tree and
# nothing else; "cgame/FxSystem.h" misses both game directories and lands here.
set(GameSharedCGameHeaders
	"${GameCommonDir}/cgame/FxPrimitives.h"
	"${GameCommonDir}/cgame/FxUtil.h"
	"${GameCommonDir}/cgame/FxScheduler.h"
	"${GameCommonDir}/cgame/FxSystem.h"
	"${GameCommonDir}/cgame/cg_camera.h"
	"${GameCommonDir}/cgame/cg_commands.h"
	"${GameCommonDir}/cgame/cg_datapad_game.h"
	"${GameCommonDir}/cgame/cg_game_assets.h"
	"${GameCommonDir}/cgame/cg_game_tables.h"
	"${GameCommonDir}/cgame/cg_local.h"
	"${GameCommonDir}/cgame/cg_main_tables.h"
	"${GameCommonDir}/cgame/cg_media.h"
	"${GameCommonDir}/cgame/cg_nav_debug.h"
	"${GameCommonDir}/cgame/common_headers.h"
	)

# The same destination again, for three headers of the game library. They were
# BYTE-identical in the two trees - not "identical apart from an include line",
# byte-identical, cmp says so - and there is nothing in them to decide. They are
# listed here for the same reason the sources are: so the two games cannot drift
# apart in what they believe is shared.
#
# The include spellings had to change, and that is the whole mechanism. Each was
# reached as an unqualified "bset.h" from a file sitting beside it, which finds
# the copy in its own tree and can find nothing else. Qualified as "game/bset.h"
# it misses ${JODir}/game (the copy is gone) and lands on ${GameCommonDir}. Six
# include lines, three in each game.
# And the first two SOURCES of the game library to be shared. What kept each of
# them in two copies was a single include line - Outcast's precompiled-header
# organiser g_headers.h, which Academy has no equivalent of. Set that one line
# aside and the two versions are identical, every line.
#
# That line was hiding more than these two: normalising it away across all 151
# same-path pairs moved eight more files out of "both sides diverge" and into
# "Outcast loses five lines or fewer", where the method that merged
# FX_Emplaced.cpp applies. A build artefact of the MSVC era was making code look
# like it had diverged when it had not.
set(GameSharedGameFiles
	"${GameCommonDir}/sim/AnimalNPC.cpp"
	"${GameCommonDir}/sim/bg_vehicleLoad.cpp"
	"${GameCommonDir}/sim/g_nav_detour.h"
	"${GameCommonDir}/sim/g_nav_detour.cpp"
	"${GameCommonDir}/sim/g_nav.h"
	"${GameCommonDir}/sim/g_nav.cpp"
	"${GameCommonDir}/sim/FighterNPC.cpp"
	"${GameCommonDir}/sim/g_vehicles.cpp"
	"${GameCommonDir}/sim/g_vehicle_weapons.cpp"
	"${GameCommonDir}/sim/SpeederNPC.cpp"
	"${GameCommonDir}/sim/WalkerNPC.cpp"
	"${GameCommonDir}/sim/AI_Atst.cpp"
	"${GameCommonDir}/sim/AI_Default.cpp"
	"${GameCommonDir}/sim/AI_Droid.cpp"
	"${GameCommonDir}/sim/AI_ImperialProbe.cpp"
	"${GameCommonDir}/sim/AI_Interrogator.cpp"
	"${GameCommonDir}/sim/AI_MineMonster.cpp"
	"${GameCommonDir}/sim/AI_Mark1.cpp"
	"${GameCommonDir}/sim/AI_Mark2.cpp"
	"${GameCommonDir}/sim/AI_Remote.cpp"
	"${GameCommonDir}/sim/AI_Sentry.cpp"
	"${GameCommonDir}/sim/NPC_misc.cpp"
	"${GameCommonDir}/sim/G_Timer.cpp"
	"${GameCommonDir}/sim/g_camera.cpp"
	"${GameCommonDir}/sim/g_object.cpp"
	"${GameCommonDir}/sim/g_physics_props.cpp"
	"${GameCommonDir}/sim/g_ref.cpp"
	"${GameCommonDir}/sim/g_rpg.h"
	"${GameCommonDir}/sim/g_rpg.cpp"
	"${GameCommonDir}/sim/g_sparring.h"
	"${GameCommonDir}/sim/g_sparring.cpp"
	"${GameCommonDir}/sim/g_session.cpp"
	"${GameCommonDir}/sim/g_usable.cpp"
	"${GameCommonDir}/sim/wp_flechette.cpp"
	"${GameCommonDir}/sim/wp_demp2.cpp"
	"${GameCommonDir}/sim/wp_disruptor.cpp"
	"${GameCommonDir}/sim/wp_det_pack.cpp"
	"${GameCommonDir}/sim/wp_atst.cpp"
	"${GameCommonDir}/sim/wp_bot_laser.cpp"
	"${GameCommonDir}/sim/wp_bowcaster.cpp"
	"${GameCommonDir}/sim/wp_blaster_rifle.cpp"
	"${GameCommonDir}/sim/wp_emplaced_gun.cpp"
	"${GameCommonDir}/sim/wp_rocket_launcher.cpp"
	"${GameCommonDir}/sim/g_roff.cpp"
	"${GameCommonDir}/sim/wp_saberLoad.cpp"
	"${GameCommonDir}/sim/nametables.cpp"
	"${GameCommonDir}/sim/g_svcmds.cpp"
	"${GameCommonDir}/sim/g_svcmds_extra.cpp"
	"${GameCommonDir}/sim/g_level_reset.cpp"
	"${GameCommonDir}/sim/g_level_reset.h"
	"${GameCommonDir}/sim/g_mover.cpp"
	"${GameCommonDir}/sim/g_target.cpp"
	"${GameCommonDir}/sim/g_target_game.cpp"
	"${GameCommonDir}/sim/g_misc_model.cpp"
	"${GameCommonDir}/sim/g_functions.cpp"
	"${GameCommonDir}/sim/bg_misc.cpp"
	"${GameCommonDir}/sim/bg_pangles.cpp"
	"${GameCommonDir}/sim/bg_thirdperson_orbit.cpp"
	"${GameCommonDir}/sim/bg_thirdperson_orbit.h"
	"${GameCommonDir}/sim/bg_panimate.cpp"
	"${GameCommonDir}/sim/bg_slidemove.cpp"
	"${GameCommonDir}/sim/g_utils.cpp"
	"${GameCommonDir}/sim/g_active.cpp"
	"${GameCommonDir}/sim/g_fx.cpp"
	"${GameCommonDir}/sim/g_trigger.cpp"
	"${GameCommonDir}/sim/g_turret.cpp"
	"${GameCommonDir}/sim/g_breakable.cpp"
	"${GameCommonDir}/sim/g_misc.cpp"
	"${GameCommonDir}/sim/g_weapon.cpp"
	"${GameCommonDir}/sim/g_items.cpp"
	"${GameCommonDir}/sim/g_spawn.cpp"
	"${GameCommonDir}/sim/g_cmds.cpp"
	"${GameCommonDir}/sim/g_cmds_game.cpp"
	"${GameCommonDir}/sim/g_combat.cpp"
	"${GameCommonDir}/sim/g_savegame.cpp"
	"${GameCommonDir}/sim/g_main.cpp"
	"${GameCommonDir}/sim/g_main_game.cpp"
	"${GameCommonDir}/sim/g_client.cpp"
	"${GameCommonDir}/sim/g_client_game.cpp"
	"${GameCommonDir}/sim/NPC.cpp"
	"${GameCommonDir}/sim/NPC_behavior.cpp"
	"${GameCommonDir}/sim/NPC_combat.cpp"
	"${GameCommonDir}/sim/NPC_goal.cpp"
	"${GameCommonDir}/sim/NPC_move.cpp"
	"${GameCommonDir}/sim/NPC_reactions.cpp"
	"${GameCommonDir}/sim/NPC_senses.cpp"
	"${GameCommonDir}/sim/NPC_spawn.cpp"
	"${GameCommonDir}/sim/NPC_stats.cpp"
	"${GameCommonDir}/sim/NPC_utils.cpp"
	"${GameCommonDir}/sim/AI_Grenadier.cpp"
	"${GameCommonDir}/sim/AI_Howler.cpp"
	"${GameCommonDir}/sim/AI_Jedi.cpp"
	"${GameCommonDir}/sim/ai_jedi_boss.cpp"
	"${GameCommonDir}/sim/AI_Seeker.cpp"
	"${GameCommonDir}/sim/AI_Sniper.cpp"
	"${GameCommonDir}/sim/AI_Stormtrooper.cpp"
	"${GameCommonDir}/sim/AI_Utils.cpp"
	"${GameCommonDir}/sim/g_svcmds.h"
	"${GameCommonDir}/sim/g_target.h"
	"${GameCommonDir}/sim/g_anims.h"
	"${GameCommonDir}/sim/anim_events.h"
	"${GameCommonDir}/sim/g_functions.h"
	"${GameCommonDir}/sim/g_campaign_state.h"
	"${GameCommonDir}/sim/g_save_codec.h"
	"${GameCommonDir}/sim/wp_repeater.cpp"
	"${GameCommonDir}/sim/NPC_sounds.cpp"
	"${GameCommonDir}/sim/g_inventory.cpp"
	"${GameCommonDir}/sim/g_itemLoad.cpp"
	"${GameCommonDir}/sim/g_mem.cpp"
	"${GameCommonDir}/sim/g_objectives.cpp"
	"${GameCommonDir}/sim/wp_stun_baton.cpp"
	"${GameCommonDir}/sim/wp_trip_mine.cpp"
	"${GameCommonDir}/sim/wp_thermal.cpp"
	"${GameCommonDir}/sim/g_missile.cpp"
	"${GameCommonDir}/sim/wp_melee.cpp"
	"${GameCommonDir}/sim/g_weaponLoad.cpp"
	"${GameCommonDir}/sim/df3_script_entity.cpp"
	"${GameCommonDir}/sim/df3_script_camera.cpp"
	"${GameCommonDir}/sim/df3_script_query.cpp"
	"${GameCommonDir}/sim/AI_Animal.cpp"
	"${GameCommonDir}/sim/AI_AssassinDroid.cpp"
	"${GameCommonDir}/sim/AI_BobaFett.cpp"
	"${GameCommonDir}/sim/AI_Civilian.cpp"
	"${GameCommonDir}/sim/AI_GalakMech.cpp"
	"${GameCommonDir}/sim/AI_HazardTrooper.cpp"
	"${GameCommonDir}/sim/AI_Rancor.cpp"
	"${GameCommonDir}/sim/AI_RocketTrooper.cpp"
	"${GameCommonDir}/sim/AI_SaberDroid.cpp"
	"${GameCommonDir}/sim/AI_SandCreature.cpp"
	"${GameCommonDir}/sim/AI_Tusken.cpp"
	"${GameCommonDir}/sim/AI_Wampa.cpp"
	"${GameCommonDir}/sim/ai_pilot.cpp"
	"${GameCommonDir}/sim/g_emplaced.cpp"
	"${GameCommonDir}/sim/g_rail.cpp"
	"${GameCommonDir}/sim/wp_blaster_pistol.cpp"
	"${GameCommonDir}/sim/wp_concussion.cpp"
	"${GameCommonDir}/sim/wp_noghri_stick.cpp"
	"${GameCommonDir}/sim/g_force.cpp"
	"${GameCommonDir}/sim/wp_saber.cpp"
	"${GameCommonDir}/sim/wp_tusken.cpp"
	"${GameCommonDir}/sim/bg_pmove.cpp"
	)

set(GameSharedGameHeaders
	"${GameCommonDir}/sim/df3_script_iface.h"
	"${GameCommonDir}/sim/df3_script_helpers.h"
	"${GameCommonDir}/sim/df3_script_internal.h"
	"${GameCommonDir}/sim/anims.h"
	"${GameCommonDir}/sim/g_vehicles.h"
	"${GameCommonDir}/sim/ai.h"
	"${GameCommonDir}/sim/ai_jedi_boss.h"
	"${GameCommonDir}/sim/npc_spawn_table.h"
	"${GameCommonDir}/sim/npc_parm_parser.h"
	"${GameCommonDir}/sim/b_local.h"
	"${GameCommonDir}/sim/b_public.h"
	"${GameCommonDir}/sim/bg_local.h"
	"${GameCommonDir}/sim/bg_public.h"
	"${GameCommonDir}/sim/bset.h"
	"${GameCommonDir}/sim/bstate.h"
	"${GameCommonDir}/sim/dmstates.h"
	"${GameCommonDir}/sim/events.h"
	"${GameCommonDir}/sim/g_items.h"
	"${GameCommonDir}/sim/g_game_hooks.h"
	"${GameCommonDir}/sim/g_local.h"
	"${GameCommonDir}/sim/g_roff.h"
	"${GameCommonDir}/sim/g_shared.h"
	"${GameCommonDir}/sim/g_svcmds_table.h"
	"${GameCommonDir}/sim/game_defs.h"
	"${GameCommonDir}/sim/hitlocs.h"
	"${GameCommonDir}/sim/objectives.h"
	"${GameCommonDir}/sim/teams.h"
	"${GameCommonDir}/sim/w_local.h"
	"${GameCommonDir}/sim/weapons.h"
	"${GameCommonDir}/sim/wp_saber.h"
	)

set(GameSharedScriptFiles
	"${GameCommonDir}/script/script_vm.h"
	"${GameCommonDir}/script/script_vm.cpp"
	"${GameCommonDir}/script/game_script.h"
	"${GameCommonDir}/script/game_script.cpp"
	)

include(install_config)

#=============================================================================
#
# Compiler definitions/flags
#
#=============================================================================

# Operating system settings
if(WIN64)
	set(SharedDefines ${SharedDefines} "WIN64")
endif()

if (APPLE)
	set(SharedDefines ${SharedDefines} "MACOS_X")
endif()

if (NOT WIN32 AND NOT APPLE)
	set(SharedDefines ${SharedDefines} "ARCH_STRING=\"${Architecture}\"")
endif()

if(CMAKE_SYSTEM_NAME MATCHES "BSD")
  add_definitions(-DIOAPI_NO_64)
endif()

# Compiler settings
if(MSVC)
	set(SharedDefines ${SharedDefines} "NOMINMAX")
	set(SharedDefines ${SharedDefines} "_CRT_SECURE_NO_WARNINGS")
	set(SharedDefines ${SharedDefines} "_SCL_SECURE_NO_WARNINGS")
	set(SharedDefines ${SharedDefines} "_CRT_NONSTDC_NO_DEPRECATE")

	set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} /arch:SSE2")
	set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} /MP")

	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /arch:SSE2")
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /MP")

	# Release keeps its symbols. Without this there is no .pdb, and the crash
	# handler in rd-vulkan/vk_crash.cpp - which already asks dbghelp for a
	# function and a line - can only find the nearest exported symbol. The
	# renderer is linked into the engine now and exports exactly one thing, so
	# every frame in every report came out as "GetRefAPI+0x...", which is a
	# number, not an answer:
	#
	#     0  0x00007ff6bbe0f699  df3.x86_64+0x9f699  GetRefAPI+0x4fc9
	#
	# Two halves. The compiler has to emit the information, and the linker has
	# to write the file.
	#
	# The compiler half is not a flag any more. CMP0141 - NEW here, because
	# cmake_minimum_required names a policy max above 3.25 - moves the choice
	# out of CMAKE_<LANG>_FLAGS_<CONFIG> and into this variable, and its
	# default is debug information for Debug and RelWithDebInfo only. Adding
	# /Zi by hand alongside it is how you get /Z7 and /Zi on one command line,
	# which is warning D9025 and whichever the compiler saw last. Embedded is
	# /Z7: the information goes into the object files, which is also what lets
	# sccache cache them at all - a .pdb is written by the compiler out of band
	# and a cache has nothing to replay.
	#
	# /DEBUG then makes the linker collect that into one .pdb per binary. It
	# also flips the /OPT defaults to NOREF and NOICF, which would change the
	# code, so both are asked for back explicitly: same binary, plus a file
	# beside it that turns an address into a line.
	if(POLICY CMP0141)
		cmake_policy(SET CMP0141 NEW)
	endif()
	set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "Embedded")
	foreach(kind EXE SHARED MODULE)
		set(CMAKE_${kind}_LINKER_FLAGS_RELEASE
			"${CMAKE_${kind}_LINKER_FLAGS_RELEASE} /DEBUG /OPT:REF /OPT:ICF")
	endforeach()

	# We don't try to control symbol visibility under MSVC.
	set(OPENJK_VISIBILITY_FLAGS "")
elseif (("${CMAKE_C_COMPILER_ID}" STREQUAL "GNU") OR ("${CMAKE_C_COMPILER_ID}" MATCHES "Clang"))
	# I hope this doesn't come back to bite me in the butt later on.
	# Realistically though, can the C and CXX compilers be different?

	# Visibility can't be set project-wide -- it needs to be specified on a
	# per-target basis.  This is primarily due to the bundled copy of ZLib.
	# ZLib explicitly declares symbols hidden, rather than defaulting to hidden.
	#
	# Note that -fvisibility=hidden is stronger than -fvisibility-inlines-hidden.
	set(OPENJK_VISIBILITY_FLAGS "-fvisibility=hidden")

	# removes the -rdynamic flag at linking (which causes crashes for some reason)
	set(CMAKE_SHARED_LIBRARY_LINK_C_FLAGS "")
	set(CMAKE_SHARED_LIBRARY_LINK_CXX_FLAGS "")

	if(UseAddressSanitizer)
		# also raise stack size drastically (to 64MiB), since the sanitizer adds overhead to stack frames
		add_compile_options(-fsanitize=address)
		add_link_options(-fsanitize=address -z stack-size=4000000)
	endif()
	if(UseUndefinedSanitizer)
		add_compile_options(-fsanitize=undefined)
		add_link_options(-fsanitize=undefined)
	endif()

	# additional flags for debug configuration
	set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -ggdb")
	set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -ggdb")

	if (X86)
		set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -msse2")
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -msse2")
	endif()

	set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE} -O3")
	set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -O3")


	if("${CMAKE_C_COMPILER_ID}" STREQUAL "GNU")
		set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall")
		set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wno-comment")
		set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fsigned-char")
		if (X86)
			# "x86 vm will crash without -mstackrealign since MMX
			# instructions will be used no matter what and they
			# corrupt the frame pointer in VM calls"
			# -ioquake3 Makefile
			set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -mstackrealign")
			set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -mfpmath=sse")
		endif()

		if(WIN32)
			# Link libgcc and libstdc++ statically
			set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -static-libgcc")
			set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -static-libgcc")
			set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -static-libstdc++")
		endif()
	elseif("${CMAKE_C_COMPILER_ID}" MATCHES "Clang")
		set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall")
		set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wno-comment")
		set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fsigned-char")
	endif()

	if("${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU")
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall")
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-invalid-offsetof")
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-write-strings")
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-comment")
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsigned-char")
		if (X86)
			set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -mstackrealign")
			set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -mfpmath=sse")
		endif()
	elseif("${CMAKE_CXX_COMPILER_ID}" MATCHES "Clang")
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall")
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-write-strings")
		#set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-deprecated-writable-strings")
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-comment")
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-invalid-offsetof")
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsigned-char")
	endif()
else()
	message(ERROR "Unsupported compiler")
endif()

set(SharedDefines ${SharedDefines} "$<$<CONFIG:Debug>:_DEBUG>")
set(SharedDefines ${SharedDefines} "$<$<NOT:$<CONFIG:Debug>>:FINAL_BUILD>")

if(BuildPortableVersion)
	set(BUILD_PORTABLE ON)
endif()

#=============================================================================
#
# Generate version file
#
#=============================================================================

# Reproducible builds
# https://reproducible-builds.org/specs/source-date-epoch/
#
# When SOURCE_DATE_EPOCH is set, the date compiled into the binary is that
# instant and not the moment of the build - which is the whole point, and which
# is why a CI build says "gamedate: Jan 1 2026" forever. That is correct and it
# is deliberate; .github/workflows pins the epoch so that two builds of one
# commit come out identical. It reads like a broken clock, so: the date is not
# what identifies a build here. GIT_TAG below is.
if ("$ENV{SOURCE_DATE_EPOCH}" STREQUAL "")
	message(STATUS "SOURCE_DATE_EPOCH is not set: SOURCE_DATE will be set to the compile-time date")
else()
	execute_process(
		COMMAND "date" "--date=@$ENV{SOURCE_DATE_EPOCH}" "+%b %_d %Y"
		OUTPUT_VARIABLE SOURCE_DATE
		ERROR_QUIET
		OUTPUT_STRIP_TRAILING_WHITESPACE)
	message(STATUS "SOURCE_DATE_EPOCH is set ($ENV{SOURCE_DATE_EPOCH}): SOURCE_DATE set to \"${SOURCE_DATE}\"")
endif()

# Which build this is.
#
# The string ends up in JK_VERSION, which is what the console prints on the
# first line, what the menu draws in the corner, and what a bug report quotes.
# It said vUNKNOWN in every build this project has ever produced.
#
# The reason was "git describe --tag" with no fallback: describe answers with
# the nearest TAG, and this repository has never had one. There is no remote to
# push tags to - delivery is a git bundle - so there was never going to be one,
# and the failure branch below turned that into vUNKNOWN and a warning nobody
# reads at configure time. A build that cannot say which commit it is, is a
# build whose bug reports cannot be trusted, and this one has been shipping
# screenshots and console logs for weeks.
#
# --always is the fix: with no tag to describe, describe answers with the
# abbreviated commit, which always exists. --dirty appends to that when the
# working tree differs from it, so "this is not any commit" is also sayable.
#
# vUNKNOWN still exists and now means one thing only: this is not a git checkout
# at all - an exported tarball, or a machine without git. It is no longer what
# a perfectly ordinary checkout says about itself.
execute_process(
	COMMAND "git" "describe" "--tags" "--always" "--dirty"
	WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
	OUTPUT_VARIABLE GIT_TAG
	RESULT_VARIABLE GIT_TAG_ERROR
	OUTPUT_STRIP_TRAILING_WHITESPACE)
if(GIT_TAG_ERROR AND NOT GIT_TAG_ERROR EQUAL 0)
	message(WARNING "No git here, so this build cannot say which commit it is")
	set(GIT_TAG vUNKNOWN)
endif()
message(STATUS "Git tag is ${GIT_TAG}")

# The version is read at configure time, so a commit made after configuring
# leaves the built binary claiming the commit before it. These make CMake
# reconfigure when the commit changes: HEAD moves on checkout, the branch file
# moves on commit, and packed-refs covers a repository whose refs have been
# packed. Cheap - CMake stats them, it does not read them.
#
# What this deliberately does not cover is --dirty. Editing a file without
# staging it touches nothing under .git, so a tree that becomes dirty after
# configuring is not noticed until something else reconfigures. Watching the
# whole tree to keep one suffix honest costs more than the suffix is worth; the
# suffix is a hint that the commit is not the whole story, not a guarantee.
foreach(gitFile "HEAD" "packed-refs")
	if(EXISTS "${CMAKE_SOURCE_DIR}/.git/${gitFile}")
		set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
			"${CMAKE_SOURCE_DIR}/.git/${gitFile}")
	endif()
endforeach()
if(EXISTS "${CMAKE_SOURCE_DIR}/.git/HEAD")
	file(READ "${CMAKE_SOURCE_DIR}/.git/HEAD" gitHead)
	string(STRIP "${gitHead}" gitHead)
	if(gitHead MATCHES "^ref: (.+)$" AND EXISTS "${CMAKE_SOURCE_DIR}/.git/${CMAKE_MATCH_1}")
		set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
			"${CMAKE_SOURCE_DIR}/.git/${CMAKE_MATCH_1}")
	endif()
endif()

configure_file(src/core/q_version.h.in src/core/q_version.h @ONLY)

#=============================================================================

# Files shared across all projects
#
#=============================================================================
set(SharedCommonFiles
	"${SrcDir}/core/q_color.h"
	"${SrcDir}/core/q_color.cpp"
	"${SrcDir}/core/q_math.h"
	"${SrcDir}/core/q_math.cpp"
	"${SrcDir}/core/q_string.h"
	"${SrcDir}/core/q_string.cpp"
	"${SrcDir}/core/q_platform.h"
	"${SrcDir}/core/channels.h"
	"${SrcDir}/core/statindex.h"
	"${SrcDir}/core/surfaceflags.h"
	"${SrcDir}/core/persindex.h"
	"${SrcDir}/core/invindex.h"
	"${CMAKE_BINARY_DIR}/src/core/q_version.h"
	)
set(SharedCommonSafeFiles
	"${SrcDir}/core/safe/string.cpp"
	"${SrcDir}/core/safe/string.h"
	"${SrcDir}/core/safe/sscanf.h"
	"${SrcDir}/core/safe/limited_vector.h"
	)

#=============================================================================
#
# Adding all of the projects
#
#=============================================================================
if(UseInternalJPEG)
  add_subdirectory(third_party/libjpeg-turbo)
else()
  find_package(JPEG REQUIRED)
endif()

if(UseInternalZlib)
  add_subdirectory(third_party/zlib)
else()
  find_package(ZLIB REQUIRED)
endif()

if(UseInternalPNG)
  add_subdirectory(third_party/libpng)
else()
  find_package(PNG REQUIRED)
endif()

# Optional Zstd for KTX2 supercompression (AST-14). Builds cleanly without it
# (e.g. standalone MSVC without vcpkg zstd), enabling Zstd automatically when present.
find_path(DF3_ZSTD_INCLUDE_DIR NAMES zstd.h)
find_library(DF3_ZSTD_LIBRARY NAMES zstd libzstd)
if(DF3_ZSTD_INCLUDE_DIR AND DF3_ZSTD_LIBRARY)
  set(DF3_HAVE_ZSTD ON)
else()
  set(DF3_HAVE_ZSTD OFF)
endif()

# Shader toolchain: GLSL -> SPIR-V -> shaders.pak. Runs regardless of whether
# the Vulkan renderer target itself is enabled, so shader edits are validated
# even while the renderer is being ported (phase 2).
#
# Defaults to whether glslc is actually installed. It is not a build dependency
# of the engine - the renderer that consumes the pak is not built here yet - so
# a missing shader compiler must not stop someone building the game, and did:
# every Linux CI job failed at configure time on a machine without it. Asking
# for shaders explicitly on a machine without glslc is still an error.
find_program(GLSLC_EXECUTABLE
    NAMES glslc
    HINTS "$ENV{VULKAN_SDK}/bin" "$ENV{VULKAN_SDK}/Bin"
    DOC "glslc from shaderc (ships with the Vulkan SDK)")

# DF3_BUILD_VULKAN_RENDERER used to be the second half of this condition. It was
# declared three hundred lines above with the help string "Build the Vulkan
# renderer (needs shader toolchain)", which stopped being true when the renderer
# became the only one and BuildRdVulkan became the option that decides. All it
# did by the end was force the shaders on, and DF3_BUILD_SHADERS says that
# without the misdirection.
if(GLSLC_EXECUTABLE)
    set(DF3_SHADERS_DEFAULT ON)
else()
    set(DF3_SHADERS_DEFAULT OFF)
endif()

option(DF3_BUILD_SHADERS "Compile GLSL to shaders.pak" ${DF3_SHADERS_DEFAULT})
if(DF3_BUILD_SHADERS)
    include(shaders)
    df3_add_shaders(shaders)
else()
    message(STATUS
        "Shaders: skipped, glslc not found. The engine builds without it; install "
        "the shaderc package (or the Vulkan SDK) to build assets/shaders.pak.")
endif()

# Deleting what the build no longer produces, and noticing that it no longer
# produces it. Included before the asset/data targets because each of them calls
# into it. See cmake/prune.cmake.
include(prune)

# Platform assets -> <exe>/assets/
include(fonts)
df3_add_fonts(fonts)

include(rml)
df3_add_rml(rml)

include(icons)
df3_add_icons(icons)

include(materials)
df3_add_materials(materials)

include(textures)
df3_add_textures(textures)

include(text)
df3_add_text(text)

# Authored per-game and shared game-layer files -> <exe>/data/{shared,ja,jo}/
include(game_data)
df3_add_game_data(game_data)

# Manifest of platform payload under <exe>/assets/
include(manifest)
df3_add_manifest(manifest)

# RmlUi, the interface library the menus are moving to.
#
# Fetched rather than vendored, and that is a deliberate exception to the rule
# in third_party/README.md. RmlUi is twenty-seven megabytes of checkout against
# a repository whose whole history is delivered as a git bundle over a bridge
# and size-checked on the other side; Vulkan-Headers set the precedent for a
# pinned FetchContent tag in this tree and this follows it.
#
# MIT, which is compatible with GPLv2-without-"or later" - see the licence note
# in third_party/README.md for why Apache-2.0 would not have been.
#
# RMLUI_FONT_ENGINE "none" is the important line. The default engine is
# FreeType, and it is the library's only mandatory dependency; with our own
# MSDF atlas behind Rml::FontEngineInterface there is nothing left to link.
option(BuildRmlUi "Build with RmlUi, the interface library" ON)
if(BuildRmlUi)
    include(FetchContent)

    # ONE DOWNLOAD FOR EVERY BUILD TREE.
    #
    # FetchContent's base directory defaults to ${CMAKE_BINARY_DIR}/_deps, which
    # means a clone per build tree - and a full CI run here has five of them, so
    # it clones five times and any one of them can fail on its own. It did: a
    # 502 from the proxy took out the sanitizer build, and with it the lane that
    # runs against the sanitizer binary. Two stages lost to one transient
    # network error, in a stage that had nothing to do with the network.
    #
    # DF3_DEPS_DIR points every tree at one place. Not defaulted to anything
    # inside the source tree: a build must not write there, and a shared
    # directory nobody asked for is a surprise the first time two builds run at
    # once. tools/ci/local.sh sets it.
    if(DEFINED ENV{DF3_DEPS_DIR})
        set(FETCHCONTENT_BASE_DIR "$ENV{DF3_DEPS_DIR}" CACHE PATH
            "Where fetched dependencies are unpacked, shared between build trees" FORCE)
        message(STATUS "Fetched dependencies: $ENV{DF3_DEPS_DIR}")
    endif()

    # THE SOURCES ARE SHARED, THE BUILD IS NOT - BEN-104, 24.09.
    #
    # FETCHCONTENT_BASE_DIR moves all three of a dependency's directories: the
    # source, the populate sub-build and the BUILD. Sharing the first two is the
    # point of the note above. Sharing the third meant every tree compiled RmlUi
    # and SDL into the same object directory - the Linux release and the MinGW
    # cross-build included, both Release, so both wrote the same
    # include-config-release/SDL_build_config.h at configure time. Ninja noticed
    # the objects change under it and rebuilt about 500 targets in whichever
    # tree came next; what it could not notice was a configuration header
    # written by the other compiler.
    #
    # So the build directory is the tree's own. The populate sub-build stays
    # shared with its stamps, which is what keeps a new tree from cloning again:
    # measured, three configures of two fresh trees against one copy of the
    # shared directory cloned nothing.
    set(DF3_FETCH_BUILD_DIR "${CMAKE_BINARY_DIR}/_deps")

    set(RMLUI_SAMPLES OFF CACHE BOOL "" FORCE)
    set(RMLUI_LUA_BINDINGS OFF CACHE BOOL "" FORCE)
    set(RMLUI_FONT_ENGINE "none" CACHE STRING "" FORCE)
    set(RMLUI_TRACY_PROFILING OFF CACHE BOOL "" FORCE)

    # SVG IS AN AUTHORING FORMAT HERE, NOT A RUNTIME ONE, and that was decided
    # after wiring the runtime one up and looking at the numbers.
    #
    # RmlUi ships an SVG plugin. It builds - lunasvg and its plutovg are both
    # MIT, both compile from a shallow clone with no system packages, and RmlUi
    # is satisfied by the target rather than by find_package, so fetching
    # lunasvg before it is fifteen lines. That was tried and it works.
    #
    # It is still the wrong tool for this interface. The plugin rasterises each
    # document into its OWN texture at the element's CURRENT size, so one weapon
    # icon in the head-up display, in an item list and on the datapad is three
    # textures; the redesign has icons for weapons, items and force powers, so
    # that is hundreds.
    #
    # The right shape is the one already written for fonts: an MSDF atlas. An
    # icon is a glyph. tools/fontgen/msdf.py already builds those, the shader
    # already exists, MSDF already scales like vector, it is ONE texture, the
    # colour comes from the style rather than from the file - which is what makes
    # an active, inactive and unavailable force power one icon rather than three -
    # and nothing is rasterised at runtime at all. RmlUi's @spritesheet at-rule
    # is the other half: named sprites inside one image, with a resolution the
    # library scales from.
    #
    # So SVG is what an icon is drawn in and never what the game loads.
    #
    # OFF explicitly, not merely absent. The option is a cache entry, and a tree
    # that was ever configured with it on keeps it on - removing the line that
    # set it leaves RmlUi looking for a lunasvg that nothing fetches any more,
    # and the error names a library the source no longer mentions. Measured on
    # this tree, one configure after taking the fetch out. Same hazard the note
    # about RMLUI_BACKEND in the migration document describes.
    set(RMLUI_SVG_PLUGIN OFF CACHE BOOL "" FORCE)


    # Static, and put back afterwards. BUILD_SHARED_LIBS is a global that every
    # add_library() without an explicit type reads, so leaving it changed would
    # quietly change what the rest of this file builds.
    set(DF3_SAVED_BUILD_SHARED_LIBS ${BUILD_SHARED_LIBS})
    set(BUILD_SHARED_LIBS OFF)

    FetchContent_Declare(RmlUi
        GIT_REPOSITORY https://github.com/mikke89/RmlUi.git
        # 6.3, and the plan said 6.2 - the two releases past our pin were tried
        # together because the cost of finding out is one configure and eight
        # interface lanes, and the cost of a wrong guess is the same. Nothing in
        # the render or system interface we implement changed under us.
        #
        # RMLUI_FONT_ENGINE none stays: that is what keeps FreeType out of the
        # dependency list, because the font engine here is our own.
        GIT_TAG 6.3
        GIT_SHALLOW TRUE
        BINARY_DIR "${DF3_FETCH_BUILD_DIR}/rmlui-build")
    FetchContent_MakeAvailable(RmlUi)

    set(BUILD_SHARED_LIBS ${DF3_SAVED_BUILD_SHARED_LIBS})
endif()

#=============================================================================
# SDL 3, fetched and built from source.
#
# WHY FETCHED RATHER THAN FOUND. SDL was the last dependency whose answer
# depended on the machine: a distribution package on Linux, a toolchain prefix
# on Windows, a DLL to remember to install beside the executable, and a
# checked-in SDK that had already been deleted and whose branch could therefore
# only fail. Fetching gives one answer everywhere, pinned to a version this tree
# names, and the same shape RmlUi already has - including sharing
# DF3_DEPS_DIR, so a full sweep with five build trees clones it once.
#
# 3.4.14, and the 2 in SDL2 was not a version number to bump past. The event
# names changed wholesale, the window is created without a position, the flags
# became properties, the ticks became 64 bits, and the audio device became a
# stream - which is why src/platform/sdl/sdl_sound.cpp is a rewrite rather than a
# rename. The measurement that made this a plan rather than a hope is in
# Upgrades.md: 268 SDL_ call sites, 178 distinct symbols, seven files, two of
# which are 86% of the work.
#
# THE LICENCE IS ZLIB, which is compatible with GPLv2 without "or later" the
# same way MIT is: it adds no condition our licence cannot carry.
#
# Static, and BUILD_SHARED_LIBS put back afterwards for the same reason it is
# around the RmlUi fetch: it is a global that every add_library() without an
# explicit type reads.
#
# The subsystems we do not use are turned off rather than left at their
# defaults. Not for build time - though it is most of a minute - but because a
# subsystem that is compiled in is one that can be initialised by accident, and
# SDL_Init(SDL_INIT_EVERYTHING) is exactly the kind of line that gets written.
include(FetchContent)

if(DEFINED ENV{DF3_DEPS_DIR})
    set(FETCHCONTENT_BASE_DIR "$ENV{DF3_DEPS_DIR}" CACHE PATH
        "Where fetched dependencies are unpacked, shared between build trees" FORCE)
endif()

set(DF3_SAVED_BUILD_SHARED_LIBS ${BUILD_SHARED_LIBS})
set(BUILD_SHARED_LIBS OFF)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)

# What this engine asks SDL for: a window, a Vulkan surface, keyboard, mouse,
# audio and the loader. Everything else is off (UI-100: no joystick/gamepad).
set(SDL_JOYSTICK OFF CACHE BOOL "" FORCE)
set(SDL_HAPTIC OFF CACHE BOOL "" FORCE)
set(SDL_HIDAPI OFF CACHE BOOL "" FORCE)
set(SDL_POWER OFF CACHE BOOL "" FORCE)
set(SDL_SENSOR OFF CACHE BOOL "" FORCE)
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)

# AND SDL'S OWN 2D RENDERER, which is a whole graphics stack this engine has no
# use for: it draws with its own OpenGL, GLES2, D3D and Metal back ends, and
# nothing here ever makes an SDL_Renderer - the frame is drawn by rd-vulkan
# through a surface SDL only hands over.
#
# Off for the reason at the top of this block and then for a second one. Its
# GLES2 back end does not compile under MSVC in C11: SDL_render_gles2.c builds
# its vertex arrays out of compound literals in the middle of a block, and cl
# answers "expected an expression instead of a type" six times and stops. GCC
# and Clang take it, so a tree that is green on Linux has a Windows build that
# cannot start - which is what happened here, on the first MSVC build after the
# SDL3 migration.
#
# Turning it off is not a workaround for that compiler. It is the subsystem
# list being honest: this was the one entry that was left on without anybody
# asking for it.
set(SDL_RENDER OFF CACHE BOOL "" FORCE)

# AND ONE X11 EXTENSION, off because it is a BUILD dependency and not a runtime
# one. SDL's CMake refuses to configure without libXtst present unless this says
# otherwise, so leaving it on adds a package that has to be installed on every
# machine that builds this - the sandbox, the CI image and a contributor's -
# for a feature nothing here asks for: XTEST is how SDL warps the pointer
# outside its own window. This engine warps inside it.
set(SDL_X11_XTEST OFF CACHE BOOL "" FORCE)

FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.4.14
    GIT_SHALLOW TRUE
    # The tree's own build directory, not the shared one - see the note beside
    # the RmlUi fetch (BEN-104).
    BINARY_DIR "${CMAKE_BINARY_DIR}/_deps/sdl3-build")
FetchContent_MakeAvailable(SDL3)

set(BUILD_SHARED_LIBS ${DF3_SAVED_BUILD_SHARED_LIBS})

#=============================================================================
# OpenAL Soft, the sound device - SND-01, first step, 24.09.
#
# The mixer is still ours; what OpenAL takes over is the last hop, from the
# ring the mixer paints to the speakers (src/platform/openal/al_sound.cpp).
# The same library and the same tag DF1 has had since 23.09.
#
# THE LICENCE IS LGPL-2.0-OR-LATER, and that is why this one is SHARED where
# SDL and RmlUi beside it are static: the LGPL lets a GPL program link it, and
# a separate library the user can replace is the form it asks for. OpenAL32.dll
# on Windows, libopenal.so.1 elsewhere, installed beside the executable.
#
# ITS DEFAULT HRTF DATASET IS APACHE-2.0 (DF-Shared-Licensing.md), which does
# not sit under GPLv2: it is neither embedded in the library nor installed, and
# the device is opened with HRTF off. The utilities, examples and tests are not
# built; nothing here runs them.
#
# THE ENGINE'S WARNING FLAGS ARE NOT ITS WARNING FLAGS. add_compile_options above
# is a directory property, and a fetched project added from this directory
# inherits it - -Wall -Wextra and, where it is asked for, -Werror or /WX, on
# forty thousand lines of somebody else's C++ that are not ours to keep clean.
# The property is emptied around the fetch and put back after it.
set(DF3_OPENAL_TAG "1.24.3" CACHE STRING "OpenAL Soft release tag to build against")
set(ALSOFT_UTILS OFF CACHE BOOL "" FORCE)
set(ALSOFT_NO_CONFIG_UTIL ON CACHE BOOL "" FORCE)
set(ALSOFT_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ALSOFT_TESTS OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL_CONFIG OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL_HRTF_DATA OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL_AMBDEC_PRESETS OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL_UTILS OFF CACHE BOOL "" FORCE)
set(ALSOFT_EMBED_HRTF_DATA OFF CACHE BOOL "" FORCE)
set(LIBTYPE SHARED)

get_directory_property(DF3_SAVED_COMPILE_OPTIONS COMPILE_OPTIONS)
set_directory_properties(PROPERTIES COMPILE_OPTIONS "")

FetchContent_Declare(OpenAL
    GIT_REPOSITORY https://github.com/kcat/openal-soft.git
    GIT_TAG ${DF3_OPENAL_TAG}
    GIT_SHALLOW TRUE
    # The tree's own build directory, not the shared one - see the note beside
    # the RmlUi fetch (BEN-104).
    BINARY_DIR "${CMAKE_BINARY_DIR}/_deps/openal-build")
FetchContent_MakeAvailable(OpenAL)

set_directory_properties(PROPERTIES COMPILE_OPTIONS "${DF3_SAVED_COMPILE_OPTIONS}")

# CIN-07: WebM + VP9 (libvpx v1.14.1, BSD-3) + nestegg (ISC) video stack.
include(cmake/libvpx.cmake)

# Always use bundled minizip (sets MINIZIP_{LIBRARIES,INCLUDE_DIR})
add_subdirectory(third_party/minizip)

# Always use bundled efsw (static target `efsw`, MIT, ENG-14)
add_subdirectory(third_party/efsw)

# Always use bundled Recast/Detour v1.6.0 (static targets `detour`, `recast`, zlib, NAV-02)
add_subdirectory(third_party/recastnavigation)

# Always use bundled JoltPhysics v5.7.0 (static target `jolt`, MIT, PHY-11)
add_subdirectory(third_party/jolt)

# PHY-11 / PHY-07 / PHY-12: Engine-agnostic rigid-body physics wrapper (DF3 units, Z-up, Pimpl over Jolt).
add_library(df3physics STATIC
	"${SrcDir}/physics/physics_world.cpp"
	"${SrcDir}/physics/physics_colmesh.cpp"
	"${SrcDir}/physics/debris_pool.cpp"
	"${SrcDir}/physics/prop_world.cpp"
	"${SrcDir}/physics/ragdoll_system.cpp"
)
target_include_directories(df3physics PUBLIC "${SrcDir}")
target_compile_features(df3physics PUBLIC cxx_std_20)
set_target_properties(df3physics PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(df3physics PRIVATE jolt)

# FX-18 / FX-15 / FX-16: Shared, engine-agnostic effects core (DF1/DF2/DF3; zero cgame/Q3/Ghoul2).
add_library(dffx STATIC
	"${SrcDir}/dffx/dffx_registry.cpp"
	"${SrcDir}/dffx/dffx_parser.cpp"
	"${SrcDir}/dffx/dffx_pool.cpp"
	"${SrcDir}/core/dfscript.cpp"
)
target_include_directories(dffx PUBLIC "${SrcDir}")
target_compile_features(dffx PUBLIC cxx_std_20)
set_target_properties(dffx PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Add projects (ARC-97: BuildGame is a static library linked into Engine)
if(BuildGame)
	add_subdirectory("${GameDir}")
endif()
add_subdirectory("src/game/ef2")
add_subdirectory(${SrcDir})


if(BuildSymbolServer)
	add_subdirectory("tools/winsymbol")
endif()

# df3convert, the permanent source -> runtime asset compiler (FMT-03/04/06).
option(BuildConvert "Build df3convert, the permanent level/asset compiler" ON)
if(BuildConvert)
	add_subdirectory("tools/convert")
endif()

# df3bake, the standalone multithreaded HDR light baker (PBR-57/45/48).
option(BuildBake "Build df3bake, the standalone HDR light baker" ON)
if(BuildBake)
	add_subdirectory("tools/bake")
endif()

# df3migrate, the one-time retail migration (AMG-01). Linux only: it runs once,
# on the machine that holds both installs, and never ships.
option(BuildMigrate "Build df3migrate, the one-time migration of retail data into data/" ON)
if(BuildMigrate AND NOT WIN32)
	add_subdirectory("tools/migrate")
endif()

if(BuildTests)
	enable_testing()
	add_subdirectory("tests")
endif()
