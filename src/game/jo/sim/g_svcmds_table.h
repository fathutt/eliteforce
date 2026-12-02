/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#ifndef G_SVCMDS_TABLE_H
#define G_SVCMDS_TABLE_H

// The server commands THIS game offers, as DATA (ARC-89).
//
// src/game/common/game/g_svcmds.cpp is one file for both games now. What it does -
// look a name up, refuse it when it needs cheats and cheats are off, call it -
// is the same in both. WHICH names exist is not, and that is per-game data, so
// by this project's own rule it lives in a per-game header and not behind an
// ifdef. Same decision as cg_commands.h at ARC-85.
//
// Included ONLY by the shared g_svcmds.cpp, and included AFTER the functions it
// owns are defined - so the static ones need no declaration here. What does need
// one is every command defined in ANOTHER translation unit, with the linkage it
// really has: a static function named by a table across a TU boundary does not
// link, and that is what made lane a68 red at ARC-85.

// OUTCAST'S TABLE IS THE SHORTER ONE, and by exactly the commands Academy has
// and it does not: grab, knockdown, iknowkungfu, ICARUS, saber, saberBlade,
// playerModel, playerTint, nexttestaxes. Those wait on UI-92 - see
// src/game/ja/game/g_svcmds_ja.cpp for what it would take to bring them.

// Defined elsewhere in this game, so the table needs them by name.
void Svcmd_GameMem_f( void );
void Svcmd_Nav_f( void );
void Svcmd_Use_f( void );
// This one is Outcast's OWN - src/game/jo/game/g_ICARUS.cpp - and it used to reach
// the shared file through g_icarus.h, which the shared file cannot include
// because Academy has no such header. Both games have a command called ICARUS
// and neither implementation is the other's; the name is shared and the function
// is not, which is what a per-game table is for.
void Svcmd_ICARUS_f( void );

// FIXME some of these should be made CMD_ALIVE too!
static const svcmd_t DF3_SVCMDS[] = {
	{ "entitylist",					Svcmd_EntityList_f,							CMD_NONE },
	{ "game_memory",				Svcmd_GameMem_f,							CMD_NONE },

	{ "nav",						Svcmd_Nav_f,								CMD_CHEAT },
	{ "npc",						Svcmd_NPC_f,								CMD_CHEAT },
	{ "use",						Svcmd_Use_f,								CMD_CHEAT },
	{ "ICARUS",						Svcmd_ICARUS_f,								CMD_CHEAT },

	{ "saberColor",					Svcmd_SaberColor_f,							CMD_CHEAT },

	{ "setForceJump",				Svcmd_ForceSetLevel_f<FP_LEVITATION>,		CMD_CHEAT },
	{ "setSaberThrow",				Svcmd_ForceSetLevel_f<FP_SABERTHROW>,		CMD_CHEAT },
	{ "setForceHeal",				Svcmd_ForceSetLevel_f<FP_HEAL>,				CMD_CHEAT },
	{ "setForcePush",				Svcmd_ForceSetLevel_f<FP_PUSH>,				CMD_CHEAT },
	{ "setForcePull",				Svcmd_ForceSetLevel_f<FP_PULL>,				CMD_CHEAT },
	{ "setForceSpeed",				Svcmd_ForceSetLevel_f<FP_SPEED>,			CMD_CHEAT },
	{ "setForceGrip",				Svcmd_ForceSetLevel_f<FP_GRIP>,				CMD_CHEAT },
	{ "setForceLightning",			Svcmd_ForceSetLevel_f<FP_LIGHTNING>,		CMD_CHEAT },
	{ "setMindTrick",				Svcmd_ForceSetLevel_f<FP_TELEPATHY>,		CMD_CHEAT },
	{ "setSaberDefense",			Svcmd_ForceSetLevel_f<FP_SABER_DEFENSE>,	CMD_CHEAT },
	{ "setSaberOffense",			Svcmd_ForceSetLevel_f<FP_SABER_OFFENSE>,	CMD_CHEAT },
	{ "setForceAll",				Svcmd_SetForceAll_f,						CMD_CHEAT },
	{ "setSaberAll",				Svcmd_SetSaberAll_f,						CMD_CHEAT },

	{ "saberAttackCycle",			Svcmd_SaberAttackCycle_f,					CMD_NONE },

	{ "runscript",					Svcmd_RunScript_f,							CMD_CHEAT },

	{ "playerTeam",					Svcmd_PlayerTeam_f,							CMD_CHEAT },

	{ "control",					Svcmd_Control_f,							CMD_CHEAT },

	{ "exitview",					Svcmd_ExitView_f,							CMD_NONE },

	{ "secrets",					Svcmd_Secrets_f,							CMD_NONE },
	{ "difficulty",					Svcmd_Difficulty_f,							CMD_NONE },

	//{ "say",						Svcmd_Say_f,						qtrue },
	//{ "toggleallowvote",			Svcmd_ToggleAllowVote_f,			qfalse },
	//{ "toggleuserinfovalidation",	Svcmd_ToggleUserinfoValidation_f,	qfalse },
};

#endif	// #ifndef G_SVCMDS_TABLE_H
