/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 contributors

This file is part of DF3 (GPLv2-only).
===========================================================================
*/

#pragma once

// Per-game Force power tables and anim-file-set bridge for Jedi Outcast (ARC-03).

extern qboolean G_ParseAnimFileSet( const char *filename, const char *animCFG, int *animFileIndex );

static inline int CG_ParseAnimFileSet( const char *legsModelName )
{
	int animFileIndex = -1;
	if ( !G_ParseAnimFileSet( legsModelName, legsModelName, &animFileIndex ) )
	{
		return -1;
	}
	return animFileIndex;
}

const char		*force_icon_files[NUM_FORCE_POWERS] =
{
	"gfx/hud/f_icon_heal",
	"gfx/hud/f_icon_levitation",
	"gfx/hud/f_icon_speed",
	"gfx/hud/f_icon_push",
	"gfx/hud/f_icon_pull",
	"gfx/hud/f_icon_telepathy",
	"gfx/hud/f_icon_grip",
	"gfx/hud/f_icon_l1",
	"gfx/hud/f_icon_saber_throw",
	"gfx/hud/f_icon_saber_defend",
	"gfx/hud/f_icon_saber_attack",
};

int showPowers[MAX_SHOWPOWERS] =
{
	FP_HEAL,
	FP_SPEED,
	FP_PUSH,
	FP_PULL,
	FP_TELEPATHY,
	FP_GRIP,
	FP_LIGHTNING
};
const char *showPowersName[MAX_SHOWPOWERS] =
{
	"HEAL2",
	"SPEED2",
	"PUSH2",
	"PULL2",
	"MINDTRICK2",
	"GRIP2",
	"LIGHTNING2",
};

int showDataPadPowers[MAX_DPSHOWPOWERS] =
{
	FP_HEAL,
	FP_LEVITATION,
	FP_SPEED,
	FP_PUSH,
	FP_PULL,
	FP_TELEPATHY,
	FP_GRIP,
	FP_LIGHTNING,
	FP_SABERTHROW,
	FP_SABER_DEFENSE,
	FP_SABER_OFFENSE,
};

const char *forcepowerDesc[NUM_FORCE_POWERS] =
{
"FORCE_HEAL_DESC",
"FORCE_JUMP_DESC",
"FORCE_SPEED_DESC",
"FORCE_PUSH_DESC",
"FORCE_PULL_DESC",
"FORCE_MIND_TRICK_DESC",
"FORCE_GRIP_DESC",
"FORCE_LIGHTNING_DESC",
"FORCE_SABER_THROW_DESC",
"FORCE_SABER_DEFENSE_DESC",
"FORCE_SABER_OFFENSE_DESC",
};

const char *forcepowerLvl1Desc[NUM_FORCE_POWERS] =
{
"FORCE_HEAL_LVL1_DESC",
"FORCE_JUMP_LVL1_DESC",
"FORCE_SPEED_LVL1_DESC",
"FORCE_PUSH_LVL1_DESC",
"FORCE_PULL_LVL1_DESC",
"FORCE_MIND_TRICK_LVL1_DESC",
"FORCE_GRIP_LVL1_DESC",
"FORCE_LIGHTNING_LVL1_DESC",
"FORCE_SABER_THROW_LVL1_DESC",
"FORCE_SABER_DEFENSE_LVL1_DESC",
"FORCE_SABER_OFFENSE_LVL1_DESC",
};

const char *forcepowerLvl2Desc[NUM_FORCE_POWERS] =
{
"FORCE_HEAL_LVL2_DESC",
"FORCE_JUMP_LVL2_DESC",
"FORCE_SPEED_LVL2_DESC",
"FORCE_PUSH_LVL2_DESC",
"FORCE_PULL_LVL2_DESC",
"FORCE_MIND_TRICK_LVL2_DESC",
"FORCE_GRIP_LVL2_DESC",
"FORCE_LIGHTNING_LVL2_DESC",
"FORCE_SABER_THROW_LVL2_DESC",
"FORCE_SABER_DEFENSE_LVL2_DESC",
"FORCE_SABER_OFFENSE_LVL2_DESC",
};

const char *forcepowerLvl3Desc[NUM_FORCE_POWERS] =
{
"FORCE_HEAL_LVL3_DESC",
"FORCE_JUMP_LVL3_DESC",
"FORCE_SPEED_LVL3_DESC",
"FORCE_PUSH_LVL3_DESC",
"FORCE_PULL_LVL3_DESC",
"FORCE_MIND_TRICK_LVL3_DESC",
"FORCE_GRIP_LVL3_DESC",
"FORCE_LIGHTNING_LVL3_DESC",
"FORCE_SABER_THROW_LVL3_DESC",
"FORCE_SABER_DEFENSE_LVL3_DESC",
"FORCE_SABER_OFFENSE_LVL3_DESC",
};
