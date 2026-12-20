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

#include "cgame/cg_local.h"
#include "cgame/cg_media.h"
#include "engine/api/datapad.h"
#include "cgame/cg_datapad_game.h"
#include "sim/g_rpg.h"

// DECLARED THE WAY THEY ARE DEFINED, and the two disagreed.
extern const char *CG_WeaponDesc( int index );
extern const char *inventoryDesc[15];
extern const char **forcepowerDesc;
extern const char **forcepowerLvl1Desc;
extern const char **forcepowerLvl2Desc;
extern const char **forcepowerLvl3Desc;
extern const int	*showDataPadPowers;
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
static void CG_DatapadEntry( datapadEntry_t *entry, int index, int entryLevel, int ammo,
	qboolean enabled, const char *icon, const char *key, const char *keyLevel )
{
	entry->index = index;
	entry->level = entryLevel;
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
	const gentity_t	*playerEnt;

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
	playerEnt = &g_entities[0];

	if ( playerEnt->client ) {
		out->force = playerEnt->client->ps.forcePower;
		out->maxForce = playerEnt->client->ps.forcePowerMax;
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
			( i - 1 < 13 ) ? va( "%s%s", DF3_SP_PREFIX, CG_WeaponDesc( i - 1 ) ) : nullptr,
			nullptr );
	}

	// The Force powers, in the order the datapad groups them - light side, core,
	// dark side - which is not the order the enum has them in.
	if ( playerEnt->client ) {
		for ( i = 0; i < MAX_DPSHOWPOWERS; i++ ) {
			const int power = showDataPadPowers[i];

			if ( power < 0 || power >= NUM_FORCE_POWERS ) {
				continue;
			}
			if ( !( playerEnt->client->ps.forcePowersKnown & ( 1 << power ) ) ) {
				continue;
			}

			const int powerLevel = playerEnt->client->ps.forcePowerLevel[power];

			if ( powerLevel < 1 ) {
				continue;
			}
			if ( out->forceCount >= DATAPAD_MAX_FORCE ) {
				break;
			}

			const char *desc = forcepowerDesc[power];
			const char *lvl = ( powerLevel >= 3 ) ? forcepowerLvl3Desc[power]
				: ( ( powerLevel == 2 ) ? forcepowerLvl2Desc[power] : forcepowerLvl1Desc[power] );
			const char *descKey = !desc ? nullptr
				: ( strncmp( desc, "UI_", 3 ) == 0 ? desc : va( "%s%s", DF3_SP_PREFIX, desc ) );
			const char *lvlKey = !lvl ? nullptr
				: ( strncmp( lvl, "UI_", 3 ) == 0 ? lvl : va( "%s%s", DF3_SP_PREFIX, lvl ) );

			CG_DatapadEntry( &out->force_powers[out->forceCount++], power, powerLevel, -1,
				qtrue, CG_ForcePowerIcon( power ), descKey, lvlKey );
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
			( i < 15 ) ? va( "%s%s", DF3_SP_PREFIX, inventoryDesc[i] ) : nullptr,
			nullptr );
	}

	// FRC-10 / FRC-11: RPG layer state for Skills, Perks, and Workbench tabs.
	const df3RpgState_t *rpg = G_RpgGetPlayerState();
	if ( rpg ) {
		out->rpg = *rpg;
	} else {
		DF3_RpgInit( &out->rpg );
	}
	uint32_t xpCur = 0, xpNeed = DF3_RPG_XP_BASE_STEP;
	DF3_RpgXpToSpCount( out->rpg.xpTotal, &xpCur, &xpNeed );
	out->xpCurLevel = static_cast<int>( xpCur );
	out->xpNextLevel = static_cast<int>( xpNeed );
	out->inCombat = G_RpgIsPlayerInCombat();
	out->saberBranchUnlocked = G_RpgIsSaberBranchUnlocked();
	out->workbenchUnlocked = G_RpgIsWorkbenchUnlocked();
	out->ngPlusUnlocked = G_RpgIsNgPlusUnlocked();
	if ( player->client ) {
		out->secretsFound = player->client->sess.missionStats.secretsFound;
		out->totalSecrets = player->client->sess.missionStats.totalSecrets;
	}
}
