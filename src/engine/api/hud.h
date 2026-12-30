/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Dedicated HUD data contract pulled by the client from the game module (UI-97).
// Replaces the six STAT_HUD_* slots in playerState_t::stats[] and the cgame ->
// server "selcursor" round-trip. Pure POD, no functions, no game includes.

#pragma once

#define HUD_STATE_VERSION	3

// Special ammo value when the corner does not show a round count.
#define HUD_AMMO_NONE		(-1)

#define HUD_BOSS_NAME_MAX	64
#define HUD_WEAPON_NAME_MAX	64
#define HUD_OBJECTIVE_MAX	128
#define HUD_USE_PROMPT_MAX	64
#define HUD_SQUAD_NAME_MAX	16
#define HUD_SQUAD_MAX		3

typedef struct {
	char	name[HUD_SQUAD_NAME_MAX];
	int		role;
	int		healthPct;
	int		shieldPct;
	int		status;
} hudSquadMember_t;

typedef struct {
	int		version;

	// Core HUD state.
	int		mode;				// hudMode_t (NONE, FOOT, ...)
	int		health;
	int		maxHealth;
	int		armor;
	int		maxArmor;
	int		ammo;				// >= 0 rounds/shots, HUD_AMMO_NONE (-1)
	int		ammoMax;
	int		reserveAmmo;		// secondary energy/reserve pool (-1 when unused)
	int		reserveMax;
	int		altAmmo;			// alt-fire shots (-1 when unused)
	int		weaponsMask;		// ps->stats[STAT_WEAPONS]

	// Extended HUD fields for UI-72 / UI-22 / UI-68 / UI-94 / UI-01 (EF2 LCARS).
	int		batteryCharge;
	int		batteryMax;
	int		zoomMode;
	int		zoomFov;			// current zoom FOV in degrees
	int		zoomCharge;			// sniper/disruptor alt-fire charge percent (0..100)
	int		viewYaw;			// normalized heading in degrees [0..359]
	int		useableHint;
	unsigned int viewModeMask;	// EF2 tricorder active viewMode bitmask (bits >= 1)
	int		bossActive;
	int		bossHealth;
	int		bossMaxHealth;
	int		bossInvulnerable;
	char	bossName[HUD_BOSS_NAME_MAX];
	char	weaponName[HUD_WEAPON_NAME_MAX];
	char	objectiveHint[HUD_OBJECTIVE_MAX];

	// Right-eye monocle visor telemetry (UI-04): head-turn/landing parallax and hit pulse.
	float	visorLagX;			// degrees of horizontal lag (negative/positive)
	float	visorLagY;			// degrees of vertical lag + landing heave
	float	visorHitIntensity;	// 0..1 shield/health impact ripple intensity

	// Energy weapon thermal and active-cooling telemetry (R1).
	int		weaponHeatPct;
	int		weaponOverheatState;
	int		weaponVentPct;
	int		coolWinStartPct;
	int		coolWinEndPct;

	// Zero-G / vacuum telemetry (ZEROG-01).
	int		zeroGMode;			// 0=grav, 1=maglock, 2=eva
	int		inVacuum;
	int		o2Pct;

	// Weapon mode & adaptation telemetry (PHASER-01 / BORG-01).
	int		weaponMode;
	int		weaponFreqBand;
	int		shieldAdaptedWarn;

	// Squad & contextual marker telemetry (SQUAD-01).
	hudSquadMember_t squad[HUD_SQUAD_MAX];
	int		squadStance;
	int		downedBleedoutPct;
	int		ctxMarkerValid;
	int		ctxMarkerKind;
	float	ctxMarkerX;
	float	ctxMarkerY;

	// Tachyon scan, transporter enhancers & tactical telemetry (CLOAK-01 / TRANS-01 / UX-01).
	int		tachyonTargetsVisible;
	int		enhancersPlaced;
	char	usePrompt[HUD_USE_PROMPT_MAX];
	int		deckAlertLevel;		// 0=Normal, 1=Yellow, 2=Red, 3=Blackout, 4=BlueAlert
	float	thermalCoreCooldownSec;
	float	holoDecoyRemainingSec;
	int		tacticalFlags;		// bit0=repBuff, bit1=tactTurret, bit2=supplyCrate, bit3=coreReady
} hudState_t;
