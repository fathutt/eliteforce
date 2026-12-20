/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// What the player knows and carries, read and written.
//
// See src/engine/api/loadout.h for what this replaces and why. The whole of this file
// is copying numbers between one structure and another; what makes it worth
// having is WHERE the numbers are - g_entities[0].client->ps, which nothing on
// the engine's side has any business knowing about.

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies.
#include "cgame/cg_local.h"
#include "sim/g_game_hooks.h"
#include "sim/g_rpg.h"
#include "engine/api/loadout.h"

void CG_GetLoadout( loadout_t *out );
void CG_SetLoadout( const loadout_t *in );

void CG_GetLoadout( loadout_t *out )
{
	if ( !out ) {
		return;
	}

	memset( out, 0, sizeof( *out ) );
	out->version = LOADOUT_VERSION;

	// NOT cg.snap->ps, and that is the whole reason this is a call rather than
	// a read. The Force fields are not delta-encoded - playerStateFields[] does
	// not carry them - so a snapshot's copy is whatever it was when the client
	// last built one from nothing. The game's own player is the only place the
	// numbers are true. FIX-21.
	const gentity_t *playerEnt = &g_entities[0];

	if ( !playerEnt->client ) {
		return;
	}

	const playerState_t *ps = &playerEnt->client->ps;

	out->powersKnown = ps->forcePowersKnown;
	out->powersAllowed = 0;
	for ( int i = 0; i < NUM_FORCE_POWERS; i++ ) {
		if ( Game_IsPlayerForcePowerAllowed( i ) ) {
			out->powersAllowed |= ( 1 << i );
		}
	}
	out->powerMax = ps->forcePowerMax;

	for ( int i = 0; i < NUM_FORCE_POWERS; i++ ) {
		out->powerLevel[i] = ps->forcePowerLevel[i];
	}

	out->weapons = ps->stats[STAT_WEAPONS];
	out->weapon = ps->weapon;

	for ( int i = 0; i < MAX_AMMO; i++ ) {
		out->ammo[i] = ps->ammo[i];
	}

	for ( int i = 0; i < MAX_INVENTORY; i++ ) {
		out->inventory[i] = ps->inventory[i];
	}

	const df3RpgState_t *rpg = G_RpgGetPlayerState();
	if ( rpg ) {
		out->rpg = *rpg;
	} else {
		DF3_RpgInit( &out->rpg );
	}
	out->inCombat = G_RpgIsPlayerInCombat();
	out->saberBranchUnlocked = G_RpgIsSaberBranchUnlocked();
	out->ngPlusUnlocked = G_RpgIsNgPlusUnlocked();
}

/*
=================
CG_SetLoadout

The whole structure, applied at once.

ALL OF IT, rather than a field at a time. A screen that hands over what it has
cannot leave the player in a state no screen ever showed - which is what a
sequence of small writes does the moment one of them is skipped, and the old
interface's Force screen is exactly that: ten places that each change one thing
and a spare array for when there is no player yet.
=================
*/
void CG_SetLoadout( const loadout_t *in )
{
	if ( !in || in->version != LOADOUT_VERSION ) {
		return;
	}

	gentity_t *playerEnt = &g_entities[0];

	if ( !playerEnt->client ) {
		return;
	}

	// FRC-10: refuse Force/RPG rebuilds while player is in active combat.
	if ( G_RpgIsPlayerInCombat() ) {
		return;
	}

	playerState_t *ps = &playerEnt->client->ps;

	ps->forcePowersKnown = in->powersKnown;
	ps->forcePowerMax = in->powerMax;

	for ( int i = 0; i < NUM_FORCE_POWERS; i++ ) {
		ps->forcePowerLevel[i] = in->powerLevel[i];
	}

	ps->stats[STAT_WEAPONS] = in->weapons;
	ps->weapon = in->weapon;

	for ( int i = 0; i < MAX_AMMO; i++ ) {
		ps->ammo[i] = in->ammo[i];
	}

	for ( int i = 0; i < MAX_INVENTORY; i++ ) {
		ps->inventory[i] = in->inventory[i];
	}

	player->client->sess.rpg = in->rpg;
	DF3_RpgRefreshSlotCap( &player->client->sess.rpg );
	G_RpgSyncPointsToCvar( &player->client->sess.rpg );
	G_RpgApplyPassiveBonuses( player );
	Game_SanitizePlayerForcePowers( ps );
}
