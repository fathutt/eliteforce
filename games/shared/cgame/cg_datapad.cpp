/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// The datapad, answered as data.
//
// Shared cgame: this file is compiled into BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// It was two until 14 September, and what kept it apart was not logic but
// DATA: the two games spell their string-table keys differently and address an
// objective's text differently. The owner's answer was to merge it, and the
// two differences live in cg_datapad_game.h, of which each game has its own -
// a prefix that is a string literal and one small function. There is no #ifdef
// on the game here; the include is spelled "cgame/..." and each game's
// directory is an include root, exactly as cg_local.h already works.
//
// One function, and what it replaces is five that each painted a page. See
// code/api/datapad.h for the shape of the answer and why it is a pull.
//
// EVERYTHING HERE IS A LOOKUP, and that is the point: no layout, no font, no
// colour, no icon handle. What comes out is what the player HAS, named the way
// the string table names it, and where the numbers live is the one thing only
// this side knows.

#include "cgame/cg_local.h"
#include "cgame/cg_media.h"
#include "api/datapad.h"
#include "cgame/cg_datapad_game.h"

// DECLARED THE WAY THEY ARE DEFINED, and the two disagreed.
//
// C++ puts the type into the symbol name, so "extern const char *x[13]" and
// "char *x[13]" are two different symbols and neither finds the other. The
// link did not complain: a shared object is allowed to have undefined symbols
// - they are meant to be resolved by whatever loads it - so the module built,
// shipped, loaded, and would have died the first time the datapad's weapons
// page was opened. MSVC has no such rule and said so at once, which is what
// found this.
//
// The guard is in the link now (-Wl,--no-undefined on the game modules), so
// the next one of these fails here rather than in somebody's hands.
//
// THEY ARE const IN BOTH GAMES NOW. Outcast spelled them without it, on both
// sides - definition and declaration - so nothing was lying and nothing was
// broken; the two trees simply disagreed. Academy's spelling wins because it
// is the correct one: every one of these arrays is initialised from string
// literals and not one of them is ever written through, so a non-const pointer
// to a literal is a promise the code does not keep. It is also what C++11
// stopped allowing, which matters here rather than in the abstract - ARC-19
// takes this tree to C++20.
extern const char *weaponDesc[13];
extern const char *inventoryDesc[15];
extern const char *forcepowerDesc[NUM_FORCE_POWERS];
extern const char *forcepowerLvl1Desc[NUM_FORCE_POWERS];
extern const char *forcepowerLvl2Desc[NUM_FORCE_POWERS];
extern const char *forcepowerLvl3Desc[NUM_FORCE_POWERS];
extern int	showDataPadPowers[MAX_DPSHOWPOWERS];
extern const char *CG_ForcePowerIcon( int power );
extern const char *CG_InventoryIcon( int slot );
extern int CG_WeaponCheck( int weaponIndex );

void CG_GetDatapadState( datapadState_t *out );

/*
=================
CG_DatapadEntry

One row of one grid. Written once rather than three times because the three
grids differ in where their numbers come from and in nothing else.
=================
*/
static void CG_DatapadEntry( datapadEntry_t *entry, int index, int level, int ammo,
	qboolean enabled, const char *icon, const char *key, const char *keyLevel )
{
	entry->index = index;
	entry->level = level;
	entry->ammo = ammo;
	entry->enabled = enabled;

	if ( icon ) {
		Q_strncpyz( entry->icon, icon, sizeof( entry->icon ) );
	}
	if ( key ) {
		Q_strncpyz( entry->key, key, sizeof( entry->key ) );
	}
	if ( keyLevel ) {
		Q_strncpyz( entry->keyLevel, keyLevel, sizeof( entry->keyLevel ) );
	}
}

/*
=================
CG_GetDatapadState
=================
*/
void CG_GetDatapadState( datapadState_t *out )
{
	int				i;
	const centity_t	*cent;
	const gentity_t	*player;

	if ( !out ) {
		return;
	}

	memset( out, 0, sizeof( *out ) );
	out->version = DATAPAD_VERSION;

	if ( !cg.snap ) {
		return;
	}

	cent = &cg_entities[cg.snap->ps.clientNum];

	out->health = cg.snap->ps.stats[STAT_HEALTH];
	out->maxHealth = cg.snap->ps.stats[STAT_MAX_HEALTH];
	out->armor = cg.snap->ps.stats[STAT_ARMOR];

	// THE FORCE POOL COMES OUT OF THE GAME MODULE, not out of the snapshot, and
	// that is a defect being worked around rather than a design.
	//
	// forcePowersKnown, forcePowerLevel[], forcePower and forcePowerMax are all
	// declared in playerState_t and none of them is in playerStateFields[], so
	// they are never delta-encoded and cg.snap->ps carries zeros. Every piece of
	// code in this game that needs them reads g_entities[0] instead, which works
	// only because single player keeps the two modules in one process. It is
	// written down as FIX-21; until it is fixed, this function has to do the
	// same thing, because doing the right thing here would report no Force.
	player = &g_entities[0];

	if ( player->client ) {
		out->force = player->client->ps.forcePower;
		out->maxForce = player->client->ps.forcePowerMax;
	}

	// The objectives, as words. See the note in datapad.h about why these are
	// not keys: this game addresses an objective by the name of its enum entry
	// and the other one by a number, and neither is something the engine could
	// look up without carrying this table.
	if ( cent->gent && cent->gent->client ) {
		for ( i = 0; i < MAX_OBJECTIVES; i++ ) {
			if ( !cent->gent->client->sess.mission_objectives[i].display ) {
				continue;
			}

			if ( out->objectiveCount >= DATAPAD_MAX_OBJECTIVES ) {
				out->objectivesDropped++;
				continue;
			}

			datapadObjective_t *obj = &out->objectives[out->objectiveCount++];

			switch ( cent->gent->client->sess.mission_objectives[i].status ) {
			case OBJECTIVE_STAT_SUCCEEDED:
				obj->status = DATAPAD_OBJ_SUCCEEDED;
				break;
			case OBJECTIVE_STAT_FAILED:
				obj->status = DATAPAD_OBJ_FAILED;
				break;
			default:
				obj->status = DATAPAD_OBJ_PENDING;
				break;
			}

			// One of the two game-specific pieces: Outcast addresses this text
			// by a package and an index, Academy by the name of the enum entry.
			CG_DatapadObjectiveText( i, obj->text, sizeof( obj->text ) );
		}
	}

	// The weapons the player is carrying, in the order the bitfield has them.
	//
	// Bit zero is WP_NONE and bit sixteen does not exist, so the loop is 1 to
	// 15 - the same range the page that drew this used.
	//
	// A WEAPON WITH NO ICON IS STILL A WEAPON. The page that drew this skipped
	// one, and that was a fact about drawing rather than about the player: an
	// icon is decoration and the question this screen answers is what is being
	// carried. Found on the bench, whose weapons.dat has no icons at all - the
	// old rule reported an empty datapad for a player holding everything.
	for ( i = 1; i < 16 && i < MAX_PLAYER_WEAPONS + 1; i++ ) {
		if ( !( cg.snap->ps.stats[STAT_WEAPONS] & ( 1 << i ) ) ) {
			continue;
		}
		if ( out->weaponCount >= DATAPAD_MAX_WEAPONS ) {
			break;
		}

		CG_DatapadEntry( &out->weapons[out->weaponCount++], i, 1,
			cg.snap->ps.ammo[weaponData[i].ammoIndex],
			// The definition returns int and this wants a qboolean, which
			// is the mismatch that hid the symbol in the first place. Made
			// explicit rather than papered over: the function answers "can
			// this weapon be used", and anything other than nought is yes.
			CG_WeaponCheck( i ) ? qtrue : qfalse,
			weaponData[i].weaponIcon,
			( i - 1 < 13 ) ? va( DF3_DATAPAD_SP_PREFIX "%s", weaponDesc[i - 1] ) : NULL,
			NULL );
	}

	// The Force powers, in the order the datapad groups them - light side, core,
	// dark side - which is not the order the enum has them in.
	if ( player->client ) {
		for ( i = 0; i < MAX_DPSHOWPOWERS; i++ ) {
			const int power = showDataPadPowers[i];

			if ( power < 0 || power >= NUM_FORCE_POWERS ) {
				continue;
			}
			if ( !( player->client->ps.forcePowersKnown & ( 1 << power ) ) ) {
				continue;
			}

			const int level = player->client->ps.forcePowerLevel[power];

			if ( level < 1 ) {
				continue;
			}
			if ( out->forceCount >= DATAPAD_MAX_FORCE ) {
				break;
			}

			const char *lvl = ( level >= 3 ) ? forcepowerLvl3Desc[power]
				: ( ( level == 2 ) ? forcepowerLvl2Desc[power] : forcepowerLvl1Desc[power] );

			CG_DatapadEntry( &out->force_powers[out->forceCount++], power, level, -1,
				qtrue, CG_ForcePowerIcon( power ),
				va( DF3_DATAPAD_SP_PREFIX "%s", forcepowerDesc[power] ),
				va( DF3_DATAPAD_SP_PREFIX "%s", lvl ) );
		}
	}

	// And what is in the pockets. A slot with nothing in it is not a row: the
	// old page counted only what the player is carrying and so does this.
	for ( i = 0; i < INV_MAX && i < DATAPAD_MAX_INVENTORY; i++ ) {
		if ( !cg.snap->ps.inventory[i] ) {
			continue;
		}
		if ( out->inventoryCount >= DATAPAD_MAX_INVENTORY ) {
			break;
		}

		CG_DatapadEntry( &out->inventory[out->inventoryCount++], i,
			cg.snap->ps.inventory[i], -1, qtrue,
			CG_InventoryIcon( i ),
			( i < 15 ) ? va( DF3_DATAPAD_SP_PREFIX "%s", inventoryDesc[i] ) : NULL,
			NULL );
	}
}
