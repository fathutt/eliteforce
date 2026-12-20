/*
===========================================================================
Copyright (C) 2026 the DF3 Engine contributors

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published by
the Free Software Foundation.
===========================================================================
*/

// Unified cgame console command table for df3game (ARC-83, DEC-01 superset).

#ifndef __CG_COMMANDS_H__
#define __CG_COMMANDS_H__

typedef struct {
	const char	*cmd;
	void		(*func)(void);
} consoleCommand_t;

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
void	CG_ToggleThermalVisor( void );
void	Lock_Disable( void );
void	CG_TestModelNextFrame_f( void );
void	CG_TestModelNextSkin_f( void );
void	CG_TestModelPrevFrame_f( void );
void	CG_TestModelPrevSkin_f( void );
void	CG_TestG2Model_f( void );
void	CG_TestModelSetAnglespost_f( void );
void	CG_TestModelSetAnglespre_f( void );
void	CG_TestModelAnimate_f( void );
void	CG_TestGun_f( void );
void	CG_ListModelBones_f( void );
void	CG_ListModelSurfaces_f( void );
void	CG_TestModel_f( void );
void	CG_TestModelSurfaceOnOff_f( void );
static void	CG_Viewpos_f( void );
void	CG_NextWeapon_f( void );
void	CG_Weapon_f( void );
void	CG_PrevWeapon_f( void );
void	CG_WriteCam_f( void );
void	CG_ToggleBinoculars( void );
void	CG_DevDumpFrame_f( void );
void	FX_Census_f( void );

/* This array MUST be sorted correctly by alphabetical name field */
static const consoleCommand_t DF3_CG_COMMANDS[] = {
	{ "cam_disable",		CMD_CGCam_Disable },
	{ "cam_enable",			CGCam_Enable },
	{ "dev_dump_frame",		CG_DevDumpFrame_f },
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
	{ "lock_disable",		Lock_Disable },
	{ "nextframe",			CG_TestModelNextFrame_f },
	{ "nextskin",			CG_TestModelNextSkin_f },
	{ "prevframe",			CG_TestModelPrevFrame_f },
	{ "prevskin",			CG_TestModelPrevSkin_f },
	{ "testG2Model",		CG_TestG2Model_f },
	{ "testanglespost",		CG_TestModelSetAnglespost_f },
	{ "testanglespre",		CG_TestModelSetAnglespre_f },
	{ "testanimate",		CG_TestModelAnimate_f },
	{ "testgun",			CG_TestGun_f },
	{ "testlistbones",		CG_ListModelBones_f },
	{ "testlistsurfaces",	CG_ListModelSurfaces_f },
	{ "testmodel",			CG_TestModel_f },
	{ "testsurface",		CG_TestModelSurfaceOnOff_f },
	{ "thermal_zoom",		CG_ToggleThermalVisor },
	{ "viewpos",			CG_Viewpos_f },
	{ "weapnext",			CG_NextWeapon_f },
	{ "weapon",				CG_Weapon_f },
	{ "weapprev",			CG_PrevWeapon_f },
	{ "writecam",			CG_WriteCam_f },
	{ "zoom",				CG_ToggleBinoculars },
};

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
	"victory",
	"viewobjective"
};

#endif	// __CG_COMMANDS_H__
