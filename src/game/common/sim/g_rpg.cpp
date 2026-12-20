/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Shared gamecode: compiled into unified df3gamex86_64 for both JO and JA.
// Implements FRC-10 (XP, in_combat gate, Survival/Lightsaber skill nodes)
// and FRC-11 (3->4 combat perks, NG+ Pure Blade / Dark Reflection, Workbench unlock).

#include "sim/g_rpg.h"
#include "sim/g_sparring.h"
#include "sim/g_functions.h"
#include "sim/g_force_progression.h"
#include "sim/game_defs.h"
#include "sim/b_local.h"
#include "sim/wp_saber.h"
#include "core/force_side.h"
#include "core/game_desc.h"

cvar_t *g_campaignCleared = nullptr;

static int64_t  g_rpgLastCombatTime = 0;
static int64_t  g_rpgLastAttackTime = 0;
static int64_t  g_rpgLastShotTime = 0;
static int64_t  g_rpgLastBlockTime = 0;
static qboolean g_rpgLastStandUsed = qfalse;
static int64_t  g_rpgCachedCombatFrameTime = -1;
static qboolean g_rpgCachedInCombat = qfalse;
static qboolean g_rpgDarkReflectionApplied = qfalse;
static saber_colors_t g_rpgSavedSaberColors[MAX_SABERS][MAX_BLADES];

extern void G_RadiusDamage( vec3_t origin, gentity_t *attacker, float damage, float radius,
	gentity_t *ignore, int mod );

static inline qboolean G_RpgIsPlayerEnt( const gentity_t *ent )
{
	return ( ent && ent->s.number == 0 && ent->client ) ? qtrue : qfalse;
}

void G_RpgResetLevelTimers( void )
{
	g_rpgLastCombatTime = 0;
	g_rpgLastAttackTime = 0;
	g_rpgLastShotTime = 0;
	g_rpgLastBlockTime = 0;
	g_rpgLastStandUsed = qfalse;
	g_rpgCachedCombatFrameTime = -1;
	g_rpgCachedInCombat = qfalse;
	g_rpgDarkReflectionApplied = qfalse;
}

void G_RpgSyncPointsToCvar( const df3RpgState_t *rpg )
{
	if ( !rpg ) {
		return;
	}
	const int cur = gi.Cvar_VariableIntegerValue( "ui_force_points" );
	if ( cur != static_cast<int>( rpg->spAvail ) ) {
		gi.cvar_set( "ui_force_points", va( "%u", static_cast<unsigned>( rpg->spAvail ) ) );
	}
}

void G_RpgSyncPointsFromCvar( df3RpgState_t *rpg )
{
	if ( !rpg ) {
		return;
	}
	const int cur = gi.Cvar_VariableIntegerValue( "ui_force_points" );
	const uint16_t clamped = ( cur <= 0 ) ? 0u : ( cur > 65535 ? 65535u : static_cast<uint16_t>( cur ) );
	rpg->spAvail = clamped;
}

static void G_RpgUpdateUnlocks( df3RpgState_t *rpg, const gentity_t *playerEnt )
{
	if ( !rpg ) {
		return;
	}
	if ( rpg->perkSlotsMax < DF3_RPG_BASE_PERK_SLOTS ) {
		rpg->perkSlotsMax = DF3_RPG_BASE_PERK_SLOTS;
	}

	// Midpoint / Workbench unlock rules driven by game.dfscript (ARC-99):
	const df3GameDesc_t *desc = gi.GameDesc ? gi.GameDesc() : nullptr;
	if ( desc && desc->loaded ) {
		if ( desc->workbenchStartUnlocked ) {
			rpg->workbenchUnlocked = 1;
		}
		char acts[2048];
		acts[0] = '\0';
		if ( !rpg->workbenchUnlocked || !rpg->midpointReached ) {
			gi.Cvar_VariableStringBuffer( "ui_force_acts", acts, sizeof( acts ) );
		}
		if ( !rpg->workbenchUnlocked ) {
			const qboolean hasSaber = ( playerEnt && playerEnt->client
				&& ( playerEnt->client->ps.stats[STAT_WEAPONS] & ( 1 << WP_SABER ) ) ) ? qtrue : qfalse;
			if ( hasSaber ) {
				rpg->workbenchUnlocked = 1;
			} else {
				for ( int i = 0; i < desc->workbenchUnlockActCount; ++i ) {
					if ( DF3_ForceActAlreadyAwarded( acts, desc->workbenchUnlockActs[i] ) ) {
						rpg->workbenchUnlocked = 1;
						break;
					}
				}
			}
		}
		if ( !rpg->midpointReached ) {
			for ( int i = 0; i < desc->midpointActCount; ++i ) {
				if ( DF3_ForceActAlreadyAwarded( acts, desc->midpointActs[i] ) ) {
					rpg->midpointReached = 1;
					break;
				}
			}
			if ( !rpg->midpointReached && desc->campaign.tierCount > 0
				&& gi.Cvar_VariableIntegerValue( "tier_storyinfo" ) >= 2 ) {
				rpg->midpointReached = 1;
			}
		}
	}

	DF3_RpgRefreshSlotCap( rpg );
}

df3RpgState_t *G_RpgGetPlayerState( void )
{
	gentity_t *playerEnt = &g_entities[0];
	if ( !playerEnt->inuse || !playerEnt->client ) {
		return nullptr;
	}
	df3RpgState_t *rpg = &playerEnt->client->sess.rpg;
	G_RpgSyncPointsFromCvar( rpg );
	G_RpgUpdateUnlocks( rpg, playerEnt );
	return rpg;
}

static qboolean G_RpgHasActiveHostile( const gentity_t *playerEnt )
{
	if ( !playerEnt || !playerEnt->inuse || !playerEnt->client || playerEnt->health <= 0 ) {
		return qfalse;
	}

	gentity_t *entList[MAX_GENTITIES];
	vec3_t mins, maxs;
	const float radius = 1536.0f;
	for ( int i = 0; i < 3; i++ ) {
		mins[i] = playerEnt->currentOrigin[i] - radius;
		maxs[i] = playerEnt->currentOrigin[i] + radius;
	}

	const int count = gi.EntitiesInBox( mins, maxs, entList, MAX_GENTITIES );
	for ( int i = 0; i < count; i++ ) {
		const gentity_t *ent = entList[i];
		if ( !ent || !ent->inuse || ent == playerEnt || ent->health <= 0 ) {
			continue;
		}
		if ( ent->client ) {
			if ( ent->client->playerTeam == playerEnt->client->playerTeam
				|| ent->client->playerTeam == TEAM_NEUTRAL ) {
				continue;
			}
			if ( ent->NPC ) {
				if ( ent->NPC->behaviorState == BS_CINEMATIC
					|| ent->NPC->confusionTime > level.time ) {
					continue;
				}
			}
			if ( ent->enemy == playerEnt ) {
				const float distSq = DistanceSquared( ent->currentOrigin, playerEnt->currentOrigin );
				if ( distSq <= ( 1024.0f * 1024.0f )
					|| gi.inPVS( ent->currentOrigin, playerEnt->currentOrigin ) ) {
					return qtrue;
				}
			}
		} else if ( ent->enemy == playerEnt && ent->e_ThinkFunc != thinkF_NULL
			&& ent->attackDebounceTime > level.time ) {
			// Active hostile turret/emplacement targeting the player.
			if ( gi.inPVS( ent->currentOrigin, playerEnt->currentOrigin ) ) {
				return qtrue;
			}
		}
	}

	return qfalse;
}

qboolean G_RpgIsPlayerInCombat( void )
{
	if ( g_rpgCachedCombatFrameTime == level.time ) {
		return g_rpgCachedInCombat;
	}

	const gentity_t *playerEnt = &g_entities[0];
	if ( !playerEnt->inuse || !playerEnt->client ) {
		g_rpgCachedCombatFrameTime = level.time;
		g_rpgCachedInCombat = qfalse;
		return qfalse;
	}

	const bool hostile = G_RpgHasActiveHostile( playerEnt ) != qfalse;
	const bool inLock = ( playerEnt->client->ps.saberLockTime > level.time );
	const bool combat = DF3_RpgIsInCombat( hostile, inLock, level.time, g_rpgLastCombatTime );

	if ( !combat ) {
		// Leaving combat recharges Last Stand for the next encounter.
		g_rpgLastStandUsed = qfalse;
	}

	g_rpgCachedCombatFrameTime = level.time;
	g_rpgCachedInCombat = combat ? qtrue : qfalse;
	return g_rpgCachedInCombat;
}

void G_RpgNoteCombatEvent( gentity_t *targ, gentity_t *attacker )
{
	if ( G_RpgIsPlayerEnt( targ ) ) {
		if ( attacker && attacker != targ ) {
			g_rpgLastCombatTime = level.time;
			g_rpgCachedCombatFrameTime = -1;
		}
	} else if ( G_RpgIsPlayerEnt( attacker ) && targ && targ->client
		&& targ->client->playerTeam != TEAM_PLAYER && targ->client->playerTeam != TEAM_NEUTRAL ) {
		g_rpgLastCombatTime = level.time;
		g_rpgLastAttackTime = level.time;
		g_rpgCachedCombatFrameTime = -1;
	}
}

void G_RpgNotePlayerAttack( void )
{
	g_rpgLastAttackTime = level.time;
}

void G_RpgNotePlayerBlock( const gentity_t *ent )
{
	if ( G_RpgIsPlayerEnt( ent ) ) {
		g_rpgLastBlockTime = level.time;
	}
}

qboolean G_RpgIsCounterWindow( const gentity_t *ent )
{
	if ( !G_RpgIsPlayerEnt( ent ) ) {
		return qfalse;
	}
	if ( ent->client->ps.saberBlocked != BLOCKED_NONE ) {
		return qtrue;
	}
	if ( g_rpgLastBlockTime <= 0 ) {
		return qfalse;
	}
	const int64_t windowUs = G_RpgHasNode( ent, DF3_NODE_PERFECT_PARRY )
		? DF3_MsToUs( 500 ) : DF3_MsToUs( 220 );
	return ( ( level.time - g_rpgLastBlockTime ) <= windowUs ) ? qtrue : qfalse;
}

void G_RpgOnSaberSwing( gentity_t *ent )
{
	if ( !G_RpgIsPlayerEnt( ent ) ) {
		return;
	}
	g_rpgLastAttackTime = level.time;
	if ( G_RpgHasPerk( ent, DF3_PERK_ATARU_WHIRLWIND ) && ent->client->ps.forcePower >= 2 ) {
		ent->client->ps.forcePower -= 2;
	}
}

void G_RpgAwardXp( uint32_t xpDelta, const char *reason )
{
	if ( xpDelta == 0 ) {
		return;
	}
	df3RpgState_t *rpg = G_RpgGetPlayerState();
	if ( !rpg ) {
		return;
	}

	const int gainedSp = DF3_RpgAwardXp( rpg, xpDelta );
	G_RpgSyncPointsToCvar( rpg );

	if ( gainedSp > 0 ) {
		gi.Printf( "rpg: +%u XP (%s) -> +%i Skill Point%s (%u SP available, %u XP total)\n",
			xpDelta, reason ? reason : "event", gainedSp, gainedSp == 1 ? "" : "s",
			static_cast<unsigned>( rpg->spAvail ), rpg->xpTotal );
	} else {
		gi.Printf( "rpg: +%u XP (%s, %u XP total)\n",
			xpDelta, reason ? reason : "event", rpg->xpTotal );
	}
}

void G_RpgOnSecretFound( void )
{
	df3RpgState_t *rpg = G_RpgGetPlayerState();
	if ( !rpg ) {
		return;
	}
	const uint8_t prevSlots = rpg->perkSlotsMax;
	if ( rpg->secretsAwarded < 65535u ) {
		rpg->secretsAwarded++;
	}
	DF3_RpgRefreshSlotCap( rpg );
	G_RpgAwardXp( DF3_RPG_XP_SECRET, "secret" );
	if ( rpg->perkSlotsMax > prevSlots ) {
		gi.Printf( "rpg: 4th perk slot unlocked (%u secrets found)\n",
			static_cast<unsigned>( rpg->secretsAwarded ) );
	}
}

void G_RpgOnObjectiveSucceeded( void )
{
	G_RpgAwardXp( DF3_RPG_XP_OBJECTIVE, "objective" );
}

static uint32_t G_RpgXpForVictim( const gentity_t *victim )
{
	if ( !victim || !victim->client ) {
		return 0;
	}
	if ( victim->client->playerTeam == TEAM_PLAYER || victim->client->playerTeam == TEAM_NEUTRAL ) {
		return 0;
	}
	if ( victim->NPC && ( victim->NPC->aiFlags & NPCAI_BOSS_CHARACTER ) ) {
		return DF3_RPG_XP_BOSS;
	}
	switch ( victim->client->NPC_class ) {
	case CLASS_DESANN:
	case CLASS_TAVION:
	case CLASS_ALORA:
	case CLASS_GALAK:
	case CLASS_GALAKMECH:
	case CLASS_BOBAFETT:
	case CLASS_REELO:
		return DF3_RPG_XP_BOSS;
	case CLASS_RANCOR:
	case CLASS_WAMPA:
	case CLASS_ATST:
	case CLASS_SHADOWTROOPER:
	case CLASS_REBORN:
	case CLASS_JEDI:
	case CLASS_SABER_DROID:
	case CLASS_ASSASSIN_DROID:
	case CLASS_HAZARD_TROOPER:
	case CLASS_ROCKETTROOPER:
	case CLASS_SWAMPTROOPER:
	case CLASS_NOGHRI:
	case CLASS_MARK1:
	case CLASS_MARK2:
		return DF3_RPG_XP_MINIBOSS;
	default:
		break;
	}
	if ( victim->NPC && ( victim->NPC->aiFlags & NPCAI_SUBBOSS_CHARACTER ) ) {
		return DF3_RPG_XP_MINIBOSS;
	}
	return 0;
}

void G_RpgOnEnemyKilled( gentity_t *victim )
{
	if ( G_Sparring_IsOpponent( victim ) ) {
		return;
	}
	const uint32_t xp = G_RpgXpForVictim( victim );
	if ( xp == 0 ) {
		return;
	}
	G_RpgAwardXp( xp, ( xp >= DF3_RPG_XP_BOSS ) ? "boss" : "elite" );
}

void G_RpgOnActCompleted( const char *actId )
{
	df3RpgState_t *rpg = G_RpgGetPlayerState();
	if ( !rpg || !actId ) {
		return;
	}
	const df3GameDesc_t *desc = gi.GameDesc ? gi.GameDesc() : nullptr;
	if ( DF3_GameDescIsWorkbenchUnlockAct( desc, actId ) ) {
		rpg->workbenchUnlocked = 1;
	}
	if ( DF3_GameDescIsMidpointAct( desc, actId ) ) {
		rpg->midpointReached = 1;
	}
	DF3_RpgRefreshSlotCap( rpg );
}

void G_RpgOnCampaignCleared( void )
{
	if ( g_campaignCleared ) {
		gi.cvar_set( "g_campaignCleared", "1" );
	}
}

qboolean G_RpgIsSaberBranchUnlocked( void )
{
	df3RpgState_t *rpg = G_RpgGetPlayerState();
	if ( !rpg ) {
		const df3GameDesc_t *desc = gi.GameDesc ? gi.GameDesc() : nullptr;
		return ( desc && desc->loaded && desc->workbenchStartUnlocked ) ? qtrue : qfalse;
	}
	return rpg->workbenchUnlocked ? qtrue : qfalse;
}

qboolean G_RpgIsWorkbenchUnlocked( void )
{
	return G_RpgIsSaberBranchUnlocked();
}

qboolean G_RpgIsNgPlusUnlocked( void )
{
	if ( g_campaignCleared && g_campaignCleared->integer != 0 ) {
		return qtrue;
	}
	if ( gi.Cvar_VariableIntegerValue( "devMode" ) != 0 ) {
		return qtrue;
	}
	return qfalse;
}

qboolean G_RpgHasNode( const gentity_t *ent, int nodeId )
{
	if ( !G_RpgIsPlayerEnt( ent ) ) {
		return qfalse;
	}
	return DF3_RpgHasNode( &ent->client->sess.rpg, nodeId ) ? qtrue : qfalse;
}

qboolean G_RpgHasPerk( const gentity_t *ent, int perkId )
{
	if ( !G_RpgIsPlayerEnt( ent ) ) {
		return qfalse;
	}
	return DF3_RpgHasPerk( &ent->client->sess.rpg, perkId ) ? qtrue : qfalse;
}

qboolean G_RpgPureBladeActive( void )
{
	const gentity_t *playerEnt = &g_entities[0];
	if ( !playerEnt->inuse || !playerEnt->client ) {
		return qfalse;
	}
	return ( ( playerEnt->client->sess.rpg.ngFlags & DF3_NG_PURE_BLADE ) != 0 ) ? qtrue : qfalse;
}

qboolean G_RpgDarkReflectionActive( void )
{
	const gentity_t *playerEnt = &g_entities[0];
	if ( !playerEnt->inuse || !playerEnt->client ) {
		return qfalse;
	}
	return ( ( playerEnt->client->sess.rpg.ngFlags & DF3_NG_DARK_REFLECTION ) != 0 ) ? qtrue : qfalse;
}

void G_RpgApplyPassiveBonuses( gentity_t *playerEnt )
{
	if ( !G_RpgIsPlayerEnt( playerEnt ) ) {
		return;
	}
	df3RpgState_t *rpg = G_RpgGetPlayerState();
	if ( !rpg ) {
		return;
	}

	// Conditioning I/II: raise max health cleanly without shrinking scripted high-HP overrides.
	const int wantMaxHp = 100 + DF3_RpgBonusMaxHealth( rpg );
	if ( playerEnt->client->ps.stats[STAT_MAX_HEALTH] < wantMaxHp ) {
		const int delta = wantMaxHp - playerEnt->client->ps.stats[STAT_MAX_HEALTH];
		playerEnt->client->ps.stats[STAT_MAX_HEALTH] = wantMaxHp;
		playerEnt->client->pers.maxHealth = wantMaxHp;
		playerEnt->max_health = wantMaxHp;
		if ( playerEnt->health > 0 ) {
			playerEnt->health = ( playerEnt->health + delta > wantMaxHp ) ? wantMaxHp : ( playerEnt->health + delta );
			playerEnt->client->ps.stats[STAT_HEALTH] = playerEnt->health;
		}
	} else if ( playerEnt->client->ps.stats[STAT_MAX_HEALTH] > wantMaxHp
		&& playerEnt->client->ps.stats[STAT_MAX_HEALTH] <= 130 ) {
		// Node reset lowered max health back toward 100.
		playerEnt->client->ps.stats[STAT_MAX_HEALTH] = wantMaxHp;
		playerEnt->client->pers.maxHealth = wantMaxHp;
		playerEnt->max_health = wantMaxHp;
		if ( playerEnt->health > wantMaxHp ) {
			playerEnt->health = wantMaxHp;
			playerEnt->client->ps.stats[STAT_HEALTH] = wantMaxHp;
		}
	}

	// Force Flow: 20% faster Force regen outside casting (base rate is 100ms = 100000us).
	const int64_t baseRegen = DF3_MsToUs( 100 );
	const int64_t wantRegen = DF3_RpgHasNode( rpg, DF3_NODE_FORCE_FLOW )
		? DF3_MsToUs( 80 ) : baseRegen;
	if ( playerEnt->client->ps.forcePowerRegenRate == baseRegen
		|| playerEnt->client->ps.forcePowerRegenRate == DF3_MsToUs( 80 ) ) {
		playerEnt->client->ps.forcePowerRegenRate = wantRegen;
	}

	// Dark Reflection (NG+, JA only since JO blocks dark powers via FRC-09):
	// shift all player saber blades crimson when leaning dark, and restore saved
	// colors cleanly when toggled off or leaning back to light.
	const qboolean canTint = ( !G_IsOutcastGame() && G_RpgDarkReflectionActive()
		&& ( playerEnt->client->ps.stats[STAT_WEAPONS] & ( 1 << WP_SABER ) ) ) ? qtrue : qfalse;
	bool shouldBeRed = false;
	if ( canTint ) {
		int lightSum = 0, darkSum = 0;
		for ( int i = 0; i < NUM_FORCE_POWERS; i++ ) {
			const int lvl = playerEnt->client->ps.forcePowerLevel[i];
			if ( lvl <= 0 ) {
				continue;
			}
			const int side = DF3_ForceSideOf( static_cast<forcePowers_t>( i ) );
			if ( side == DF3_FORCE_LIGHT ) {
				lightSum += lvl;
			} else if ( side == DF3_FORCE_DARK ) {
				darkSum += lvl;
			}
		}
		shouldBeRed = ( darkSum > lightSum );
	}
	if ( shouldBeRed ) {
		if ( !g_rpgDarkReflectionApplied ) {
			for ( int s = 0; s < MAX_SABERS; s++ ) {
				for ( int b = 0; b < MAX_BLADES; b++ ) {
					g_rpgSavedSaberColors[s][b] = playerEnt->client->ps.saber[s].blade[b].color;
				}
			}
			g_rpgDarkReflectionApplied = qtrue;
		}
		for ( int s = 0; s < MAX_SABERS; s++ ) {
			if ( s > 0 && !playerEnt->client->ps.dualSabers ) {
				break;
			}
			for ( int b = 0; b < playerEnt->client->ps.saber[s].numBlades && b < MAX_BLADES; b++ ) {
				playerEnt->client->ps.saber[s].blade[b].color = SABER_RED;
			}
		}
	} else if ( g_rpgDarkReflectionApplied ) {
		for ( int s = 0; s < MAX_SABERS; s++ ) {
			for ( int b = 0; b < MAX_BLADES; b++ ) {
				playerEnt->client->ps.saber[s].blade[b].color = g_rpgSavedSaberColors[s][b];
			}
		}
		g_rpgDarkReflectionApplied = qfalse;
	}
}

int G_RpgPlayerMaxArmor( const gentity_t *ent )
{
	if ( !G_RpgIsPlayerEnt( ent ) ) {
		return 100;
	}
	return 100 + DF3_RpgBonusMaxArmor( &ent->client->sess.rpg );
}

int G_RpgFieldMedicHeal( const gentity_t *ent, int baseHeal )
{
	if ( baseHeal <= 0 || !G_RpgHasNode( ent, DF3_NODE_FIELD_MEDIC ) ) {
		return baseHeal;
	}
	return ( baseHeal * 135 + 50 ) / 100;
}

qboolean G_RpgTryLastStand( gentity_t *playerEnt )
{
	if ( !G_RpgHasPerk( playerEnt, DF3_PERK_LAST_STAND ) || g_rpgLastStandUsed ) {
		return qfalse;
	}
	g_rpgLastStandUsed = qtrue;
	playerEnt->health = 1;
	playerEnt->client->ps.stats[STAT_HEALTH] = 1;

	// Short shockwave knockback around the player so they have room to recover.
	gentity_t *entList[MAX_GENTITIES];
	vec3_t mins, maxs;
	const float radius = 220.0f;
	for ( int i = 0; i < 3; i++ ) {
		mins[i] = playerEnt->currentOrigin[i] - radius;
		maxs[i] = playerEnt->currentOrigin[i] + radius;
	}
	const int count = gi.EntitiesInBox( mins, maxs, entList, MAX_GENTITIES );
	for ( int i = 0; i < count; i++ ) {
		gentity_t *other = entList[i];
		if ( !other || !other->inuse || other == playerEnt || !other->client || other->health <= 0 ) {
			continue;
		}
		if ( other->client->playerTeam == TEAM_PLAYER || other->client->playerTeam == TEAM_NEUTRAL ) {
			continue;
		}
		vec3_t dir;
		VectorSubtract( other->currentOrigin, playerEnt->currentOrigin, dir );
		dir[2] = 0.35f;
		VectorNormalize( dir );
		VectorMA( other->client->ps.velocity, 360.0f, dir, other->client->ps.velocity );
		other->client->ps.velocity[2] = 180.0f;
	}
	gi.Printf( "rpg: Last Stand triggered (1 HP, resets after leaving combat)\n" );
	return qtrue;
}

float G_RpgBlasterDamageScale( gentity_t *attacker )
{
	if ( !G_RpgIsPlayerEnt( attacker ) ) {
		return 1.0f;
	}
	const int64_t prevShot = g_rpgLastShotTime;
	g_rpgLastShotTime = level.time;
	g_rpgLastAttackTime = level.time;
	if ( G_RpgHasPerk( attacker, DF3_PERK_SNIPER_BOLT ) ) {
		if ( prevShot == 0 || ( level.time - prevShot ) >= DF3_MsToUs( 1500 ) ) {
			return 1.50f;
		}
	}
	return 1.0f;
}

float G_RpgBlasterSpreadScale( const gentity_t *ent )
{
	if ( G_RpgHasNode( ent, DF3_NODE_MERC_FOCUS ) ) {
		return 0.75f;
	}
	return 1.0f;
}

float G_RpgBlasterFireTimeScale( const gentity_t *ent )
{
	if ( G_RpgHasNode( ent, DF3_NODE_MERC_FOCUS ) ) {
		return 0.85f;
	}
	return 1.0f;
}

float G_RpgSoresuIncomingDamageScale( gentity_t *targ )
{
	if ( !G_RpgIsPlayerEnt( targ ) || !G_RpgHasPerk( targ, DF3_PERK_SORESU_WALL ) ) {
		return 1.0f;
	}
	if ( targ->client->ps.weapon != WP_SABER || !targ->client->ps.SaberActive() ) {
		return 1.0f;
	}
	if ( targ->client->ps.forcePower < 3 ) {
		return 1.0f;
	}
	targ->client->ps.forcePower -= 3;
	return 0.65f;
}

float G_RpgSaberDamageScale( const gentity_t *attacker, qboolean isCounter )
{
	if ( !G_RpgIsPlayerEnt( attacker ) ) {
		return 1.0f;
	}
	float scale = 1.0f;
	if ( G_RpgHasPerk( attacker, DF3_PERK_SORESU_WALL ) ) {
		scale *= 0.85f;
	}
	if ( G_RpgHasPerk( attacker, DF3_PERK_PURE_DUELIST ) ) {
		scale *= 1.25f;
	}
	if ( isCounter && G_RpgHasNode( attacker, DF3_NODE_PERFECT_PARRY ) ) {
		scale *= 1.20f;
	}
	return scale;
}

float G_RpgKnockbackScale( const gentity_t *targ, const gentity_t *attacker )
{
	float scale = 1.0f;
	if ( G_RpgHasPerk( attacker, DF3_PERK_HEAVY_IMPULSE ) ) {
		scale *= 1.40f;
	}
	if ( ( G_RpgHasNode( attacker, DF3_NODE_GUARD_BREAK ) || G_RpgHasPerk( attacker, DF3_PERK_PURE_DUELIST ) )
		&& targ && targ->client && ( targ->client->ps.saberBlocked != BLOCKED_NONE ) ) {
		scale *= 1.25f;
	}
	if ( G_RpgHasPerk( targ, DF3_PERK_HEAVY_IMPULSE ) ) {
		scale *= 1.15f;
	}
	return scale;
}

float G_RpgSpeedScale( const gentity_t *ent, qboolean swingingSaber )
{
	if ( !G_RpgIsPlayerEnt( ent ) ) {
		return 1.0f;
	}
	float scale = 1.0f;
	if ( G_RpgHasPerk( ent, DF3_PERK_LIGHT_STEP ) ) {
		scale *= 1.12f;
	}
	if ( swingingSaber && G_RpgHasPerk( ent, DF3_PERK_ATARU_WHIRLWIND ) ) {
		scale *= 1.15f;
	}
	return scale;
}

float G_RpgSaberAnimSpeedScale( const gentity_t *ent )
{
	if ( G_RpgHasPerk( ent, DF3_PERK_ATARU_WHIRLWIND ) ) {
		return 1.15f;
	}
	return 1.0f;
}

float G_RpgGravityScale( const gentity_t *ent )
{
	if ( G_RpgHasPerk( ent, DF3_PERK_LIGHT_STEP )
		&& ( ent->client->ps.forcePowersActive & ( 1 << FP_LEVITATION ) ) ) {
		return 0.90f;
	}
	return 1.0f;
}

float G_RpgStealthDetectScale( const gentity_t *ent )
{
	if ( !G_RpgHasPerk( ent, DF3_PERK_SABOTEUR_SHADOW ) ) {
		return 1.0f;
	}
	if ( !( ent->client->ps.pm_flags & PMF_DUCKED ) ) {
		return 1.0f;
	}
	if ( g_rpgLastAttackTime > 0 && ( level.time - g_rpgLastAttackTime ) < DF3_MsToUs( 3000 ) ) {
		return 1.0f;
	}
	return 0.60f;
}

qboolean G_RpgIsForcePowerBlockedByPerk( const gentity_t *ent, int power )
{
	if ( !G_RpgHasPerk( ent, DF3_PERK_PURE_DUELIST ) ) {
		return qfalse;
	}
	switch ( power ) {
	case FP_PUSH:
	case FP_PULL:
	case FP_GRIP:
	case FP_LIGHTNING:
	case FP_DRAIN:
		return qtrue;
	default:
		return qfalse;
	}
}

qboolean G_RpgAutoBlockEnabled( const gentity_t *ent )
{
	if ( !G_RpgIsPlayerEnt( ent ) ) {
		return qfalse;
	}
	if ( G_RpgHasPerk( ent, DF3_PERK_SORESU_WALL ) && ent->client->ps.forcePower >= 10 ) {
		return qtrue;
	}
	return qfalse;
}

qboolean G_RpgPickuppableSabersEnabled( void )
{
	return G_RpgHasPerk( &g_entities[0], DF3_PERK_TROPHY_BLADE );
}

int G_RpgSaberLockRandomness( int baseVal )
{
	if ( G_RpgHasPerk( &g_entities[0], DF3_PERK_LOCK_MASTER ) ) {
		return ( baseVal > 1 ) ? ( baseVal / 2 ) : 0;
	}
	return baseVal;
}
