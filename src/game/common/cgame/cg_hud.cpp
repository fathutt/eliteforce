/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Dedicated HUD state pull from the single SP game module (UI-97).
// Computes HUD mode, gauges, ammo, and selection cursor directly from
// authoritative game + cgame state without writing into playerState_t::stats[].

#include "cgame/cg_local.h"
#include "engine/api/hud.h"
#include "sim/g_local.h"

extern Vehicle_t *G_IsRidingVehicle( gentity_t *ent );
extern qboolean cg_usingInFrontOf;

// Tracks the first selection timestamp seen after map start so initial spawn
// setup does not flash the selection overlay on frame 0.
static int		s_hudSelInitKind = -1;
static int		s_hudSelInitItem = -1;
static int64_t	s_hudSelInitTime = -1;
static qboolean	s_hudSelUserMoved = qfalse;

void CG_ResetHudState( void )
{
	s_hudSelInitKind = -1;
	s_hudSelInitItem = -1;
	s_hudSelInitTime = -1;
	s_hudSelUserMoved = qfalse;
}

static int CG_HudPercent( int value, int max )
{
	if ( max <= 0 ) {
		return -1;
	}
	if ( value <= 0 ) {
		return 0;
	}
	if ( value >= max ) {
		return 100;
	}
	return ( value * 100 ) / max;
}

static void CG_FillHudMode( const gentity_t *ent, const playerState_t *ps, hudState_t *out )
{
	out->modeValue = -1;
	out->vehSpeed = -1;
	out->vehTurbo = -1;
	out->vehAmmo0 = -1;
	out->vehAmmo1 = -1;

	if ( ent->health <= 0 || in_camera ) {
		out->mode = HUDMODE_NONE;
		return;
	}

	if ( ps->eFlags & EF_LOCKED_TO_WEAPON ) {
		out->mode = HUDMODE_EMPLACED;
		if ( ent->owner ) {
			if ( ent->owner->flags & FL_GODMODE ) {
				out->modeValue = CG_HudPercent( ent->health, ent->max_health );
			} else {
				out->modeValue = CG_HudPercent( ent->owner->health, ent->owner->max_health );
			}
		}
		return;
	}

	Vehicle_t *pVeh = G_IsRidingVehicle( const_cast<gentity_t *>( ent ) );
	if ( pVeh ) {
		out->mode = HUDMODE_VEHICLE;
		if ( pVeh->m_pVehicleInfo ) {
			const vehicleInfo_t *info = pVeh->m_pVehicleInfo;
			if ( info->type == VH_ANIMAL || info->type == VH_FLIER ) {
				if ( pVeh->m_pParentEntity ) {
					out->modeValue = CG_HudPercent( pVeh->m_pParentEntity->health, 100 );
				}
			} else {
				out->modeValue = CG_HudPercent( pVeh->m_iArmor, info->armor );
			}

			if ( pVeh->m_pParentEntity && pVeh->m_pParentEntity->client ) {
				out->vehSpeed = CG_HudPercent(
					(int)pVeh->m_pParentEntity->client->ps.speed,
					(int)info->speedMax );
			}

			if ( info->turboRecharge > 0 ) {
				out->vehTurbo = CG_HudPercent(
					DF3_UsToMs( level.time - pVeh->m_iTurboTime ),
					info->turboRecharge );
			}

			if ( info->weapon[0].ammoMax > 0 ) {
				out->vehAmmo0 = CG_HudPercent( pVeh->weaponStatus[0].ammo,
					info->weapon[0].ammoMax );
			}
			if ( info->weapon[1].ammoMax > 0 ) {
				out->vehAmmo1 = CG_HudPercent( pVeh->weaponStatus[1].ammo,
					info->weapon[1].ammoMax );
			}
		}
		return;
	}

	if ( ps->viewEntity > 0 && ps->viewEntity < ENTITYNUM_WORLD ) {
		const gentity_t *view = &g_entities[ps->viewEntity];

		if ( view->dflags & DAMAGE_CUSTOM_HUD ) {
			out->mode = HUDMODE_TURRET;
			out->modeValue = CG_HudPercent( view->health, view->max_health );
			return;
		}

		if ( view->classname && !Q_stricmp( "misc_camera", view->classname ) ) {
			out->mode = HUDMODE_NONE;
			return;
		}
	}

	out->mode = HUDMODE_FOOT;
}

static int CG_FillHudAmmo( const playerState_t *ps )
{
	if ( ps->weapon == WP_SABER ) {
		return HUD_AMMO_SABER;
	}
	if ( !ps->weapon || ps->weapon == WP_STUN_BATON ) {
		return HUD_AMMO_NONE;
	}
	const int ammo = ps->ammo[weaponData[ps->weapon].ammoIndex];
	return ( ammo < 0 ) ? HUD_AMMO_NONE : ammo;
}

static void CG_FillHudSelect( hudState_t *out )
{
	int		kind = HUDSEL_NONE;
	int		item = 0;
	int64_t	when = 0;

	if ( cg.weaponSelectTime >= when ) {
		when = cg.weaponSelectTime;
		kind = HUDSEL_WEAPON;
		item = cg.weaponSelect;
	}
	if ( cg.forcepowerSelectTime >= when && cg.forcepowerSelectTime ) {
		when = cg.forcepowerSelectTime;
		kind = HUDSEL_FORCE;
		item = cg.forcepowerSelect;
	}
	if ( cg.inventorySelectTime >= when && cg.inventorySelectTime ) {
		when = cg.inventorySelectTime;
		kind = HUDSEL_INVENTORY;
		item = cg.inventorySelect;
	}

	if ( !when ) {
		return;
	}

	// Suppress the initial spawn selection until the player actively moves it.
	if ( s_hudSelInitTime < 0 || when < s_hudSelInitTime ) {
		s_hudSelInitKind = kind;
		s_hudSelInitItem = item;
		s_hudSelInitTime = when;
		s_hudSelUserMoved = qfalse;
		return;
	}

	if ( !s_hudSelUserMoved ) {
		if ( kind == s_hudSelInitKind && item == s_hudSelInitItem && when == s_hudSelInitTime ) {
			return;
		}
		s_hudSelUserMoved = qtrue;
	}

	if ( item < 0 || item > 255 ) {
		return;
	}

	if ( cg.time - when >= DF3_MsToUs( HUD_SELECT_TIME ) ) {
		return;
	}

	out->selectKind = kind;
	out->selectItem = item;
}

void CG_GetHudState( hudState_t *out )
{
	if ( !out ) {
		return;
	}

	memset( out, 0, sizeof( *out ) );
	out->version = HUD_STATE_VERSION;
	out->mode = HUDMODE_NONE;
	out->ammo = HUD_AMMO_NONE;
	out->modeValue = -1;
	out->vehSpeed = -1;
	out->vehTurbo = -1;
	out->vehAmmo0 = -1;
	out->vehAmmo1 = -1;

	const gentity_t *player = &g_entities[0];
	if ( !player->client ) {
		return;
	}

	const playerState_t *ps = &player->client->ps;

	CG_FillHudMode( player, ps, out );
	out->health = player->health;
	out->maxHealth = ps->stats[STAT_MAX_HEALTH];
	out->armor = ps->stats[STAT_ARMOR];
	out->ammo = CG_FillHudAmmo( ps );
	out->saberStyle = ps->saberAnimLevel;
	out->forcePower = ps->forcePower;
	out->forceMax = ps->forcePowerMax;
	out->forceKnown = ps->forcePowersKnown;
	out->weaponsMask = ps->stats[STAT_WEAPONS];

	out->bactaCount = ps->inventory[INV_BACTA_CANISTER];
	out->batteryCharge = ps->batteryCharge;
	out->batteryMax = MAX_BATTERIES;
	out->zoomMode = cg.zoomMode;
	out->useableHint = cg_usingInFrontOf ? 1 : 0;

	CG_FillHudSelect( out );
}
