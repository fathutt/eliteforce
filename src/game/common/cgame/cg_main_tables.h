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

// Unified Force power tables and anim-file-set bridge for df3game (ARC-83).

#include "sim/game_defs.h"

extern int G_ParseAnimFileSet( const char *skeletonName, const char *modelName = nullptr );

static inline int CG_ParseAnimFileSet( const char *legsModelName )
{
	return G_IsOutcastGame()
		? G_ParseAnimFileSet( legsModelName, legsModelName )
		: G_ParseAnimFileSet( legsModelName );
}

static const char *force_icon_files_ja[NUM_FORCE_POWERS] =
{
	"gfx/mp/f_icon_lt_heal",		//FP_HEAL,
	"gfx/mp/f_icon_levitation",		//FP_LEVITATION,
	"gfx/mp/f_icon_speed",			//FP_SPEED,
	"gfx/mp/f_icon_push",			//FP_PUSH,
	"gfx/mp/f_icon_pull",			//FP_PULL,
	"gfx/mp/f_icon_lt_telepathy",	//FP_TELEPATHY,
	"gfx/mp/f_icon_dk_grip",		//FP_GRIP,
	"gfx/mp/f_icon_dk_l1",			//FP_LIGHTNING,
	"gfx/mp/f_icon_saber_throw",	//FP_SABERTHROW
	"gfx/mp/f_icon_saber_defend",	//FP_SABERDEFEND,
	"gfx/mp/f_icon_saber_attack",	//FP_SABERATTACK,
	"gfx/mp/f_icon_dk_rage",		//FP_RAGE,
	"gfx/mp/f_icon_lt_protect",		//FP_PROTECT,
	"gfx/mp/f_icon_lt_absorb",		//FP_ABSORB,
	"gfx/mp/f_icon_dk_drain",		//FP_DRAIN,
	"gfx/mp/f_icon_sight",			//FP_SEE,
};

static const char *force_icon_files_jo[NUM_FORCE_POWERS] =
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

static const int showPowers_ja[DF3_MAX_SHOWPOWERS_JA] =
{
	FP_ABSORB,
	FP_HEAL,
	FP_PROTECT,
	FP_TELEPATHY,

	FP_SPEED,
	FP_PUSH,
	FP_PULL,
	FP_SEE,

	FP_DRAIN,
	FP_LIGHTNING,
	FP_RAGE,
	FP_GRIP,
};

static const int showPowers_jo[DF3_MAX_SHOWPOWERS_JO] =
{
	FP_HEAL,
	FP_SPEED,
	FP_PUSH,
	FP_PULL,
	FP_TELEPATHY,
	FP_GRIP,
	FP_LIGHTNING
};

static const char *showPowersName_ja[DF3_MAX_SHOWPOWERS_JA] =
{
	"SP_INGAME_ABSORB2",
	"SP_INGAME_HEAL2",
	"SP_INGAME_PROTECT2",
	"SP_INGAME_MINDTRICK2",

	"SP_INGAME_SPEED2",
	"SP_INGAME_PUSH2",
	"SP_INGAME_PULL2",
	"SP_INGAME_SEEING2",

	"SP_INGAME_DRAIN2",
	"SP_INGAME_LIGHTNING2",
	"SP_INGAME_DARK_RAGE2",
	"SP_INGAME_GRIP2",
};

static const char *showPowersName_jo[DF3_MAX_SHOWPOWERS_JO] =
{
	"HEAL2",
	"SPEED2",
	"PUSH2",
	"PULL2",
	"MINDTRICK2",
	"GRIP2",
	"LIGHTNING2",
};

static const int showDataPadPowers_ja[DF3_MAX_DPSHOWPOWERS_JA] =
{
	// Light side
	FP_ABSORB,
	FP_HEAL,
	FP_PROTECT,
	FP_TELEPATHY,

	// Core Powers
	FP_LEVITATION,
	FP_SPEED,
	FP_PUSH,
	FP_PULL,
	FP_SABERTHROW,
	FP_SABER_DEFENSE,
	FP_SABER_OFFENSE,
	FP_SEE,

	// Dark Side
	FP_DRAIN,
	FP_LIGHTNING,
	FP_RAGE,
	FP_GRIP,
};

static const int showDataPadPowers_jo[DF3_MAX_DPSHOWPOWERS_JO] =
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

static const char *forcepowerDesc_ja[NUM_FORCE_POWERS] =
{
	"FORCE_ABSORB_DESC",
	"FORCE_HEAL_DESC",
	"FORCE_PROTECT_DESC",
	"FORCE_MIND_TRICK_DESC",

	"FORCE_JUMP_DESC",
	"FORCE_SPEED_DESC",
	"FORCE_PUSH_DESC",
	"FORCE_PULL_DESC",
	"FORCE_SABER_THROW_DESC",
	"FORCE_SABER_DEFENSE_DESC",
	"FORCE_SABER_OFFENSE_DESC",
	"FORCE_SENSE_DESC",

	"FORCE_DRAIN_DESC",
	"FORCE_LIGHTNING_DESC",
	"FORCE_RAGE_DESC",
	"FORCE_GRIP_DESC",
};

static const char *forcepowerDesc_jo[NUM_FORCE_POWERS] =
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

static const char *forcepowerLvl1Desc_ja[NUM_FORCE_POWERS] =
{
	"FORCE_ABSORB_LVL1_DESC",
	"FORCE_HEAL_LVL1_DESC",
	"FORCE_PROTECT_LVL1_DESC",
	"FORCE_MIND_TRICK_LVL1_DESC",

	"FORCE_JUMP_LVL1_DESC",
	"FORCE_SPEED_LVL1_DESC",
	"FORCE_PUSH_LVL1_DESC",
	"FORCE_PULL_LVL1_DESC",
	"FORCE_SABER_THROW_LVL1_DESC",
	"FORCE_SABER_DEFENSE_LVL1_DESC",
	"FORCE_SABER_OFFENSE_LVL1_DESC",
	"FORCE_SENSE_LVL1_DESC",

	"FORCE_DRAIN_LVL1_DESC",
	"FORCE_LIGHTNING_LVL1_DESC",
	"FORCE_RAGE_LVL1_DESC",
	"FORCE_GRIP_LVL1_DESC",
};

static const char *forcepowerLvl1Desc_jo[NUM_FORCE_POWERS] =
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

static const char *forcepowerLvl2Desc_ja[NUM_FORCE_POWERS] =
{
	"FORCE_ABSORB_LVL2_DESC",
	"FORCE_HEAL_LVL2_DESC",
	"FORCE_PROTECT_LVL2_DESC",
	"FORCE_MIND_TRICK_LVL2_DESC",

	"FORCE_JUMP_LVL2_DESC",
	"FORCE_SPEED_LVL2_DESC",
	"FORCE_PUSH_LVL2_DESC",
	"FORCE_PULL_LVL2_DESC",
	"FORCE_SABER_THROW_LVL2_DESC",
	"FORCE_SABER_DEFENSE_LVL2_DESC",
	"FORCE_SABER_OFFENSE_LVL2_DESC",
	"FORCE_SENSE_LVL2_DESC",

	"FORCE_DRAIN_LVL2_DESC",
	"FORCE_LIGHTNING_LVL2_DESC",
	"FORCE_RAGE_LVL2_DESC",
	"FORCE_GRIP_LVL2_DESC",
};

static const char *forcepowerLvl2Desc_jo[NUM_FORCE_POWERS] =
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

static const char *forcepowerLvl3Desc_ja[NUM_FORCE_POWERS] =
{
	"FORCE_ABSORB_LVL3_DESC",
	"FORCE_HEAL_LVL3_DESC",
	"FORCE_PROTECT_LVL3_DESC",
	"FORCE_MIND_TRICK_LVL3_DESC",

	"FORCE_JUMP_LVL3_DESC",
	"FORCE_SPEED_LVL3_DESC",
	"FORCE_PUSH_LVL3_DESC",
	"FORCE_PULL_LVL3_DESC",
	"FORCE_SABER_THROW_LVL3_DESC",
	"FORCE_SABER_DEFENSE_LVL3_DESC",
	"FORCE_SABER_OFFENSE_LVL3_DESC",
	"FORCE_SENSE_LVL3_DESC",

	"FORCE_DRAIN_LVL3_DESC",
	"FORCE_LIGHTNING_LVL3_DESC",
	"FORCE_RAGE_LVL3_DESC",
	"FORCE_GRIP_LVL3_DESC",
};

static const char *forcepowerLvl3Desc_jo[NUM_FORCE_POWERS] =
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

const char **force_icon_files = force_icon_files_ja;
const int *showPowers = showPowers_ja;
const char **showPowersName = showPowersName_ja;
const int *showDataPadPowers = showDataPadPowers_ja;
const char **forcepowerDesc = forcepowerDesc_ja;
const char **forcepowerLvl1Desc = forcepowerLvl1Desc_ja;
const char **forcepowerLvl2Desc = forcepowerLvl2Desc_ja;
const char **forcepowerLvl3Desc = forcepowerLvl3Desc_ja;

static inline void CG_SyncForceTables( void )
{
	if ( G_IsOutcastGame() )
	{
		force_icon_files   = force_icon_files_jo;
		showPowers         = showPowers_jo;
		showPowersName     = showPowersName_jo;
		showDataPadPowers  = showDataPadPowers_jo;
		forcepowerDesc     = forcepowerDesc_jo;
		forcepowerLvl1Desc = forcepowerLvl1Desc_jo;
		forcepowerLvl2Desc = forcepowerLvl2Desc_jo;
		forcepowerLvl3Desc = forcepowerLvl3Desc_jo;
	}
	else
	{
		force_icon_files   = force_icon_files_ja;
		showPowers         = showPowers_ja;
		showPowersName     = showPowersName_ja;
		showDataPadPowers  = showDataPadPowers_ja;
		forcepowerDesc     = forcepowerDesc_ja;
		forcepowerLvl1Desc = forcepowerLvl1Desc_ja;
		forcepowerLvl2Desc = forcepowerLvl2Desc_ja;
		forcepowerLvl3Desc = forcepowerLvl3Desc_ja;
	}
}
