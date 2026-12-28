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

#define HUD_STATE_VERSION	2

// Special ammo values when the corner does not show a round count.
#define HUD_AMMO_NONE		(-1)
#define HUD_AMMO_SABER		(-2)

// Selection overlay kinds.
typedef enum {
	HUDSEL_NONE = 0,
	HUDSEL_WEAPON,
	HUDSEL_FORCE,
	HUDSEL_INVENTORY
} hudSelectKind_t;

// How long a selection overlay stays up after the last cursor move (ms).
#define HUD_SELECT_TIME		1400

#define HUD_BOSS_NAME_MAX	64
#define HUD_WEAPON_NAME_MAX	64
#define HUD_OBJECTIVE_MAX	128

typedef struct {
	int		version;

	// Core HUD state.
	int		mode;				// hudMode_t (NONE, FOOT, EMPLACED, ATST, TURRET, VEHICLE)
	int		health;
	int		maxHealth;
	int		armor;
	int		maxArmor;
	int		ammo;				// >= 0 rounds/shots, HUD_AMMO_NONE (-1), HUD_AMMO_SABER (-2)
	int		ammoMax;
	int		reserveAmmo;		// secondary energy/reserve pool (-1 when unused)
	int		reserveMax;
	int		altAmmo;			// alt-fire shots (-1 when unused)
	int		saberStyle;			// ps->saberAnimLevel
	int		forcePower;			// ps->forcePower
	int		forceMax;			// ps->forcePowerMax
	int		forceKnown;			// ps->forcePowersKnown bitmask

	// Mode-specific gauges (0..100, or -1 when not applicable).
	int		modeValue;			// emplaced/turret/vehicle hull or shield percent
	int		vehSpeed;
	int		vehTurbo;
	int		vehAmmo0;
	int		vehAmmo1;

	// Selection overlay (replaces STAT_HUD_SELECT / "selcursor").
	int		selectKind;			// hudSelectKind_t
	int		selectItem;
	int		weaponsMask;		// ps->stats[STAT_WEAPONS]

	// Extended HUD fields for UI-72 / UI-22 / UI-68 / UI-94 / UI-01 (EF2 LCARS).
	int		bactaCount;
	int		batteryCharge;
	int		batteryMax;
	int		zoomMode;
	int		zoomFov;			// current zoom FOV in degrees
	int		zoomCharge;			// disruptor alt-fire charge percent (0..100)
	int		viewYaw;			// normalized heading in degrees [0..359]
	int		useableHint;
	int		turretOverlay;
	int		forceSight;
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
} hudState_t;
