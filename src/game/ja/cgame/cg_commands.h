/*
===========================================================================
Copyright (C) 2026 the DF3 Engine contributors

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published by
the Free Software Foundation.

This program is distributed in the hope that it will be useful, but WITHOUT
ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
more details.

You should have received a copy of the GNU General Public License along
with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// The console commands this game offers, as DATA (ARC-85).
//
// cg_consolecmds.cpp is one file for both games now. What it does - look a
// name up, call the function, tell the client which names exist for tab
// completion - is the same in both. WHICH names exist is not, and the reason
// is not a lock: Academy simply has commands Outcast never had (taunts, saber
// styles, the second sabre) and Outcast has one Academy never had (testgun,
// whose CG_TestGun_f exists only in src/game/jo). That is per-game DATA, so by
// this project's own rule it lives in a per-game header rather than behind an
// ifdef. The owner's decision of 15 September, the same one he made for
// cg_servercmds: shared mechanism, per-game tables.
//
// This header is included only by shared cg_consolecmds.cpp, and it is
// included AFTER cg_local.h because every function named below is declared
// there. Outcast's cg_media.h does not include cg_local.h - that is what made
// lane a50 red - so the tables are here rather than there.

#ifndef __CG_COMMANDS_H__
#define __CG_COMMANDS_H__

typedef struct {
	const char	*cmd;
	void		(*func)(void);
} consoleCommand_t;

// Every function the table names, declared here. Some are in cg_local.h and
// some were forward-declared at the top of the old cg_consolecmds.cpp, which
// no longer exists as a per-game file - and the first build of this header
// found the difference at once. A duplicate declaration is harmless.
void	CMD_CGCam_Disable( void );
void	CGCam_Enable( void );
void	CG_DPNextForcePower_f( void );
void	CG_DPPrevForcePower_f( void );
void	CG_DPNextInventory_f( void );
void	CG_DPPrevInventory_f( void );
void	CG_DPNextWeapon_f( void );
void	CG_DPPrevWeapon_f( void );
void	CG_NextForcePower_f( void );
void	CG_PrevForcePower_f( void );
void	CG_NextInventory_f( void );
void	CG_PrevInventory_f( void );
void	CG_ToggleLAGoggles( void );
void	Lock_Disable( void );
void	CG_TestModelNextFrame_f( void );
void	CG_TestModelNextSkin_f( void );
void	CG_TestModelPrevFrame_f( void );
void	CG_TestModelPrevSkin_f( void );
void	CG_TargetCommand_f( void );
void	CG_TestG2Model_f( void );
void	CG_TestModelSetAnglespost_f( void );
void	CG_TestModelSetAnglespre_f( void );
void	CG_TestModelAnimate_f( void );
void	CG_ListModelBones_f( void );
void	CG_ListModelSurfaces_f( void );
void	CG_TestModel_f( void );
void	CG_TestModelSurfaceOnOff_f( void );
// static, because its definition in shared cg_consolecmds.cpp is - the build
// refused the mismatch rather than quietly giving it external linkage.
static void	CG_Viewpos_f( void );
void	CG_NextWeapon_f( void );
void	CG_Weapon_f( void );
void	CG_PrevWeapon_f( void );
void	CG_WriteCam_f( void );
void	CG_ToggleBinoculars( void );
void	FX_Census_f( void );	// cg_consolecmds.cpp, RG-26

// Academy. Its extra game commands are its own gameplay - taunts, the second
// sabre, saber styles and the four force powers Outcast never had.
/* This array MUST be sorted correctly by alphabetical name field */
static const consoleCommand_t DF3_CG_COMMANDS[] = {
	{ "cam_disable",		CMD_CGCam_Disable },	//gets out of camera mode for debuggin
	{ "cam_enable",			CGCam_Enable },	//gets into camera mode for precise camera placement
	{ "dpforcenext",		CG_DPNextForcePower_f },
	{ "dpforceprev",		CG_DPPrevForcePower_f },
	{ "dpinvnext",			CG_DPNextInventory_f },
	{ "dpinvprev",			CG_DPPrevInventory_f },
	{ "dpweapnext",			CG_DPNextWeapon_f },
	{ "dpweapprev",			CG_DPPrevWeapon_f },
	{ "forcenext",			CG_NextForcePower_f },
	{ "forceprev",			CG_PrevForcePower_f },
	{ "fx_census",			FX_Census_f },
	{ "invnext",			CG_NextInventory_f },
	{ "invprev",			CG_PrevInventory_f },
	{ "la_zoom",			CG_ToggleLAGoggles },
	{ "lock_disable",		Lock_Disable },	//player can move now
	{ "nextframe",			CG_TestModelNextFrame_f },
	{ "nextskin",			CG_TestModelNextSkin_f },
	{ "prevframe",			CG_TestModelPrevFrame_f },
	{ "prevskin",			CG_TestModelPrevSkin_f },
	{ "tcmd",				CG_TargetCommand_f },
	{ "testG2Model",		CG_TestG2Model_f},
	{ "testanglespost",		CG_TestModelSetAnglespost_f},
	{ "testanglespre",		CG_TestModelSetAnglespre_f},
	{ "testanimate",		CG_TestModelAnimate_f},
	{ "testlistbones",		CG_ListModelBones_f},
	{ "testlistsurfaces",	CG_ListModelSurfaces_f},
	{ "testmodel",			CG_TestModel_f },
	{ "testsurface",		CG_TestModelSurfaceOnOff_f },
	{ "viewpos",			CG_Viewpos_f },
	{ "weapnext",			CG_NextWeapon_f },
	{ "weapon",				CG_Weapon_f },
	{ "weapprev",			CG_PrevWeapon_f },
	{ "writecam",			CG_WriteCam_f },
	{ "zoom",				CG_ToggleBinoculars },
};
// Forwarded to the game: the client does not recognise these, so they go to
// the server, which does.
static const char *DF3_GAME_COMMANDS[] = {
	"bow",
	"entitylist",
	"difficulty",
	"flourish",
	"force_absorb",
	"force_distract",
	"force_grip",
	"force_heal",
	"force_protect",
	"force_pull",
	"force_rage",
	"force_sight",
	"force_speed",
	"force_throw",
	"give",
	"gloat",
	"god",
	"invuse",
	"kill",
	"meditate",
	"nav",
	"noclip",
	"notarget",
	"npc",
	"playermodel",
	"playerteam",
	"playertint",
	"runscript",
	"saber",
	"saberAttackCycle",
	"saberColor",
	"saberblade",
	"secrets",
	"setForceAll",
	"setSaberAll",
	"setobjective",
	"setviewpos",
	"taunt",
	"undying",
	"use_bacta",
	"use_electrobinoculars",
	"use_lightamp_goggles",
	"use_seeker",
	"use_sentry",
	"viewobjective"
};
#endif	// __CG_COMMANDS_H__
