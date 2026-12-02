/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3 (GPLv2-only).
===========================================================================
*/

// Per-game runtime hooks for Jedi Outcast (ARC-03b).
// Academy provides the matching header at src/game/ja/game/g_game_hooks.h so
// unified sources in src/game/common/game/ stay free of #ifdefs.

#ifndef __G_GAME_HOOKS_H__
#define __G_GAME_HOOKS_H__

#include "game/g_local.h"
#include "game/g_functions.h"
#include "game/g_icarus.h"
#include "game/g_nav.h"
#include "game/wp_saber.h"
#include "core/force_floor.h"

static inline void Game_IcarusInitEnt( gentity_t *e )
{
	ICARUS_FreeEnt( e );
}

static inline void Game_NavClearWayEdges( gentity_t *ed )
{
	(void)ed;
}

static inline void Game_NavOnSetOrigin( gentity_t *ent )
{
	(void)ent;
}

// Wave 2 hooks (g_breakable, g_weapon, g_items, g_spawn, g_cmds)
extern qboolean G_ClientCommandGame( gentity_t *ent, const char *cmd );

static inline void Game_BreakableGravityPrecache( void )
{
}

static inline void Game_BreakableTieFighterNoSplash( gentity_t *ent )
{
	G_SoundIndex( "sound/weapons/tie_fighter/tiepass2.wav" );
	G_SoundIndex( "sound/weapons/tie_fighter/tiepass3.wav" );
	G_SoundIndex( "sound/weapons/tie_fighter/tiepass4.wav" );
	G_SoundIndex( "sound/weapons/tie_fighter/tiepass5.wav" );
	ent->e_ThinkFunc = thinkF_TieFighterThink;
	ent->nextthink = level.time + FRAMETIME;
}

static inline void Game_RegisterDefaultItems( void )
{
	RegisterItem( FindItemForWeapon( WP_BLASTER_PISTOL ) );
	RegisterItem( FindItemForInventory( INV_ELECTROBINOCULARS ) );
	RegisterItem( FindItemForWeapon( WP_STUN_BATON ) );
}

static inline void Game_SetSabersFromCVars( gentity_t *ent )
{
	(void)ent;
}

static inline const char *Game_SaberCvarString( void )
{
	return "";
}

static inline void Game_OnSetObjectiveChanged( void )
{
}

// Wave 3 hooks (g_savegame, g_main, g_client)
static inline void Game_SaveGameSanitizeClient( gclient_t &client )
{
	// Outcast relies on savefields_gClient saving/restoring ps.saber[0].model
	// directly (no G_ReloadSaberData yet); clear all other raw pointers.
	for ( int i = 0; i < MAX_SABERS; i++ )
	{
		client.ps.saber[i].fullName = NULL;
		if ( i != 0 )
		{
			client.ps.saber[i].model = NULL;
		}
		client.ps.saber[i].skin = NULL;
		client.ps.saber[i].brokenSaber1 = NULL;
		client.ps.saber[i].brokenSaber2 = NULL;
	}
}

static inline void Game_SaveGamePostLoadNPCClient( gentity_t *pEnt )
{
	(void)pEnt;
}

static inline void Game_SaveGamePostLoadEntity( gentity_t *pEnt )
{
	// In Outcast WAYPOINT_NONE == -1 (0 is a valid waypoint) and waypoints
	// are preserved across loads (NAV-01).
	(void)pEnt;
}

// ARC-03c Wave 1 hooks (NPC_utils, NPC_senses, NPC_reactions, NPC_goal, NPC_spawn, NPC_stats, NPC)
extern cvar_t *d_patched;
extern void SP_NPC_spawner( gentity_t *self );
extern void WP_InitForcePowers( gentity_t *ent );
extern void Jedi_ClearTimers( gentity_t *ent );
extern void G_CreateG2AttachedWeaponModel( gentity_t *ent, const char *weaponModel, int boltNum, int weaponNum );
extern void CG_ParseAnimationSndFile( const char *as_filename, int animFileIndex );
extern void CG_ClearAnimSndCache( void );
extern void NPC_BehaviorSet_Default( int bState );

static inline void Game_NavStartSearchBehavior( gentity_t *self, bState_t bSID )
{
	(void)self;
	(void)bSID;
}

static inline void Game_NavRegisterDangerSense( gentity_t *self, int alertIndex )
{
	(void)self;
	(void)alertIndex;
}

static inline qboolean Game_NavReachedGoal( gentity_t *self, gentity_t *goal, int radius, qboolean flying )
{
	return NAV_HitNavGoal( self->currentOrigin, self->mins, self->maxs, goal->currentOrigin, radius, flying );
}

static inline const char *Game_CharModelString( void )
{
	return "";
}

// TODO(MIG-*/ARC-12): unify JO/JA pistol weapon enum mapping when data migrates.
static inline int Game_NpcPistolWeapon( void )
{
	return WP_BRYAR_PISTOL;
}

static inline qboolean Game_NpcIsCutscenePlayerClass( class_t cls )
{
	return (qboolean)( cls == CLASS_KYLE );
}

static inline qboolean Game_NpcIsCutscenePlayerName( const char *name )
{
	return (qboolean)( name && Q_stricmp( "kyle", name ) == 0 );
}

// TODO(MIG-*/AMG-03): JO retail NPCs.cfg names it "remote" rather than "remote_sp".
static inline const char *Game_NpcRemoteType( void )
{
	return "remote";
}

// Owner decision 2026-12-02 (#5): keep JO ImpWorker2/3 and Rebel2 skin variety.
static inline const char *Game_NpcPickImpWorkerType( void )
{
	if ( !Q_irand( 0, 2 ) )
	{
		return "ImpWorker";
	}
	return Q_irand( 0, 1 ) ? "ImpWorker2" : "ImpWorker3";
}

static inline const char *Game_NpcPickRebelType( void )
{
	return Q_irand( 0, 1 ) ? "Rebel" : "Rebel2";
}

// TODO(MIG-*/AMG-03): JO retail NPCs.cfg has no .sab keys, so precache class saber models here.
static inline void Game_NpcPrecacheSaberModel( class_t npcClass )
{
	WP_SetSaberModel( NULL, npcClass );
}

// TODO(MIG-*/AMG-03): JO retail NPCs.cfg has no saber/FP_*/altFire keys; apply
// JO class-based saber, Force, saberStylesKnown, altFire, and Galak Mech defaults.
static inline void Game_NpcInitRetailDefaults( gentity_t *ent )
{
	const class_t cls = ent->client->NPC_class;
	const qboolean isGoodJedi = (qboolean)( ent->client->playerTeam == TEAM_PLAYER && ( cls == CLASS_JEDI || cls == CLASS_LUKE ) );
	const qboolean isBadJedi = (qboolean)( ent->client->playerTeam == TEAM_ENEMY &&
		( cls == CLASS_TAVION || cls == CLASS_REBORN || cls == CLASS_DESANN || cls == CLASS_SHADOWTROOPER ) );

	if ( ( isGoodJedi || isBadJedi ) && ent->client->ps.saber[0].type == SABER_NONE )
	{
		ent->client->ps.SaberDeactivate();
		ent->client->ps.SetSaberLength( 0 );
		WP_SaberInitBladeData( ent );
		if ( ent->client->ps.weapon == WP_SABER && !ent->weaponModel[0] )
		{
			G_CreateG2AttachedWeaponModel( ent, ent->client->ps.saber[0].model, ent->handRBolt, 0 );
		}
		WP_InitForcePowers( ent );
		Jedi_ClearTimers( ent );
		if ( ent->client->ps.forcePowerLevel[FP_LEVITATION] > FORCE_LEVEL_0 )
		{
			ent->NPC->scriptFlags |= SCF_NAV_CAN_JUMP;
		}
		if ( ent->client->ps.saberStylesKnown == 0 )
		{
			if ( cls == CLASS_DESANN )
			{
				ent->client->ps.saberStylesKnown |= ( 1 << SS_DESANN );
				ent->client->ps.saberAnimLevel = SS_DESANN;
			}
			else if ( cls == CLASS_TAVION )
			{
				ent->client->ps.saberStylesKnown |= ( 1 << SS_TAVION );
				ent->client->ps.saberAnimLevel = SS_TAVION;
			}
			else
			{
				int maxLvl = ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE];
				if ( maxLvl > SS_STRONG )
				{
					maxLvl = SS_STRONG;
				}
				for ( int lvl = SS_FAST; lvl <= maxLvl; lvl++ )
				{
					ent->client->ps.saberStylesKnown |= ( 1 << lvl );
				}
				if ( ent->client->ps.saberStylesKnown == 0 )
				{
					ent->client->ps.saberStylesKnown |= ( 1 << SS_MEDIUM );
				}
			}
		}
	}

	if ( ent->client->playerTeam == TEAM_PLAYER )
	{
		if ( ( ent->client->ps.weapon == WP_THERMAL || ent->client->ps.weapon == WP_BLASTER )
			&& ( ent->NPC->rank >= RANK_LT || ent->client->ps.weapon == WP_THERMAL ) )
		{
			ent->NPC->scriptFlags |= SCF_ALT_FIRE;
		}
	}
	else if ( ent->client->playerTeam == TEAM_ENEMY )
	{
		if ( ent->client->ps.weapon == WP_DISRUPTOR )
		{
			ent->NPC->scriptFlags |= SCF_ALT_FIRE;
		}
		else if ( ent->client->ps.weapon == WP_FLECHETTE && !Q_stricmp( "stofficeralt", ent->NPC_type ) )
		{
			ent->NPC->scriptFlags |= SCF_ALT_FIRE;
		}
		else if ( ent->client->ps.weapon == WP_BLASTER )
		{
			if ( ent->NPC->rank >= RANK_COMMANDER || !Q_stricmp( "rodian2", ent->NPC_type ) )
			{
				ent->NPC->scriptFlags |= SCF_ALT_FIRE;
			}
		}
		if ( !Q_stricmp( "galak_mech", ent->NPC_type ) )
		{
			NPC_GalakMech_Init( ent );
		}
	}
}

// TODO(MIG-*/AMG-03): JO retail ships per-model animsounds.cfg (1506 total events
// across 37 humanoid models, which would overflow MAX_ANIM_EVENTS=300 / uchar on
// _humanoid). Keep per-model keying until migrated to unified DF3 data format.
static inline qboolean Game_AnimSetKeyByModel( void )
{
	return qtrue;
}

static inline void Game_LoadAnimSounds( const char *modelDir, int animFileIndex )
{
	CG_ParseAnimationSndFile( modelDir, animFileIndex );
}

static inline void Game_ResetAnimSoundsCache( void )
{
	CG_ClearAnimSndCache();
}

static inline void Game_InitPlayerFromCvars( gentity_t *ent )
{
	(void)ent;
}

static inline void Game_NpcHandleNavFlags( gentity_t *self )
{
	if ( d_patched && d_patched->integer )
	{
		if ( self->NPC->consecutiveBlockedMoves > 20 )
		{
			self->NPC->consecutiveBlockedMoves = 0;
		}
	}
}

static inline void Game_PreloadHumanoidAnims( void )
{
}

static inline void Game_NpcRunCivilianBehavior( int bState )
{
	NPC_BehaviorSet_Default( bState );
}

// ARC-03c Wave 2 hooks (NAV-01 Outcast adapters in jo/game/g_navnew.cpp)
extern void G_UcmdMoveForDir( gentity_t *self, usercmd_t *cmd, vec3_t dir );
extern qboolean JO_NavMoveToGoal( qboolean tryStraight );
extern void JO_NavFindCombatPointWaypoints( void );
extern qboolean JO_NavInSameRegionPoint( gentity_t *self, const vec3_t point );
extern qboolean JO_NavCanReachEnt( gentity_t *self, gentity_t *target );
extern int JO_NavChooseRandomNeighbor( int wp );
extern void JO_NavGetNodePosition( int wp, vec3_t out );
extern int JO_NavEstimatePathCost( int wp1, int wp2 );
extern void JO_NavFollowLeaderMove( void );
extern void JO_NavWander( void );
extern qboolean JO_NavBSFlee( void );

// TODO(MIG-*/ARC-12): swap JO pistol enum semantics so shared NPC_combat.cpp
// applies enemy-pistol timing/holster logic to JO's Imperial pistol (WP_BRYAR_PISTOL).
static inline int Game_NpcCanonicalWeapon( int weapon )
{
	if ( weapon == WP_BRYAR_PISTOL )
	{
		return WP_BLASTER_PISTOL;
	}
	if ( weapon == WP_BLASTER_PISTOL )
	{
		return WP_BRYAR_PISTOL;
	}
	return weapon;
}

static inline void Game_NavJumpBackUpFlee( gentity_t *self, vec3_t jumpDest, usercmd_t *cmd )
{
	vec3_t fleeDir;
	VectorSubtract( self->currentOrigin, jumpDest, fleeDir );
	G_UcmdMoveForDir( self, cmd, fleeDir );
}

static inline qboolean Game_NavMoveToGoal( qboolean tryStraight )
{
	return JO_NavMoveToGoal( tryStraight );
}

static inline void Game_NavSpawnedCombatPoint( gentity_t *self )
{
	(void)self;
}

static inline void Game_NavFindCombatPointWaypoints( void )
{
	JO_NavFindCombatPointWaypoints();
}

static inline qboolean Game_NavInSameRegionPoint( gentity_t *self, const vec3_t point )
{
	return JO_NavInSameRegionPoint( self, point );
}

static inline qboolean Game_NavSafePathExists( const vec3_t start, const vec3_t stop, const vec3_t danger, float dangerDist )
{
	(void)start;
	(void)stop;
	(void)danger;
	(void)dangerDist;
	return qtrue;
}

static inline qboolean Game_NavCanReachEnt( gentity_t *self, gentity_t *target )
{
	return JO_NavCanReachEnt( self, target );
}

static inline int Game_NavNearestWaypoint( gentity_t *ent )
{
	return NAV_FindClosestWaypointForEnt( ent, WAYPOINT_NONE );
}

static inline int Game_NavEstimatePathCost( int wp1, int wp2 )
{
	return JO_NavEstimatePathCost( wp1, wp2 );
}

static inline int Game_NavChooseRandomNeighbor( int wp )
{
	return JO_NavChooseRandomNeighbor( wp );
}

static inline void Game_NavGetNodePosition( int wp, vec3_t out )
{
	JO_NavGetNodePosition( wp, out );
}

static inline void Game_NavFollowLeaderMove( void )
{
	JO_NavFollowLeaderMove();
}

static inline qboolean Game_NavUseLegacyBSFlee( void )
{
	return qtrue;
}

static inline qboolean Game_NavLegacyBSFlee( void )
{
	return JO_NavBSFlee();
}

static inline void Game_NavClearPath( gentity_t *self )
{
	(void)self;
}

static inline void Game_NavWander( void )
{
	JO_NavWander();
}

static inline void Game_NavFleeSteer( bool hasEscapePoint, bool &reachedEscapePoint, bool enemyRecentlySeen, float enemyTooCloseDist, bool inSurrender )
{
	(void)hasEscapePoint;
	(void)reachedEscapePoint;
	(void)enemyRecentlySeen;
	(void)enemyTooCloseDist;
	(void)inSurrender;
}

extern qboolean JO_NavJediTryJumpToEnemy( void );
extern qboolean JO_NavJediTryJumpBlocked( void );
extern qboolean JO_NavJediFollowLeaderJump( void );

static inline qboolean Game_NavDirSafe( gentity_t *self, vec3_t dir, float dist )
{
	(void)self;
	(void)dir;
	(void)dist;
	return qtrue;
}

// ARC-03c Wave 3 hooks (AI_Jedi)
// Owner decision 2026-12-02 (#3): keep Outcast Jedi without JA kata or kicks.
static inline qboolean Game_AllowJediKataAndKick( void ) { return qfalse; }
static inline qboolean Game_NavMoveDirSafe( gentity_t *self, usercmd_t *cmd, float distScale )
{
	(void)self;
	(void)cmd;
	(void)distScale;
	return qtrue;
}
static inline qboolean Game_NavHasBeenBlockedFor( gentity_t *self, int duration )
{
	(void)self;
	(void)duration;
	return qfalse;
}
static inline qboolean Game_NavJediTryJumpToEnemy( void )
{
	return JO_NavJediTryJumpToEnemy();
}
static inline qboolean Game_NavJediTryJumpBlocked( void )
{
	return JO_NavJediTryJumpBlocked();
}
static inline qboolean Game_NavJediFollowLeaderJump( void )
{
	return JO_NavJediFollowLeaderJump();
}
static inline void Game_NavSteerEvadeWithLeader( gentity_t *self, gentity_t *enemy, gentity_t *leader, usercmd_t *cmd )
{
	(void)self;
	(void)enemy;
	(void)leader;
	(void)cmd;
}
static inline void Game_NavSteerStop( gentity_t *self, usercmd_t *cmd )
{
	(void)self;
	(void)cmd;
}

// ARC-03d/e/f hooks (g_active, Q3_Interface, bg_pmove, wp_saber)
static inline qboolean Game_NavUsesNewNavSystem( void ) { return qfalse; }

extern cvar_t *g_forceManual;

static inline void Game_OnSetObjective( int objectiveID, qboolean isFailed )
{
	(void)objectiveID;
	(void)isFailed;
}

static inline int Game_ClampScriptForceLevel( int entID, int forceLevel, int currentLevel )
{
	return DF3_ForceFloorLevel( forceLevel,
		currentLevel,
		( g_forceManual != NULL ) ? g_forceManual->integer : 0,
		( entID == 0 ) ? 1 : 0 );
}

static inline qboolean Game_ScriptForcePowerUpdatesDatapad( void )
{
	return qtrue;
}

static inline void Game_ChangePlayerModel( gentity_t *ent, const char *newModel ) { (void)ent; (void)newModel; }
static inline void Game_SetWinterGear( gentity_t *ent, int entID, qboolean enable ) { (void)ent; (void)entID; (void)enable; }
static inline qboolean Game_GetObjectiveLightside( float *value ) { (void)value; return qfalse; }

// ARC-03f Wave 1 hooks (TODO(MIG-*/ARC-12) pistol swap + NAV-01 stubs for JA AI files)
static inline int Game_BryarDamageWeapon( const gentity_t *ent )
{
	return ent->s.weapon;
}

static inline int Game_BryarMissileWeapon( const gentity_t *ent )
{
	(void)ent;
	return WP_BLASTER_PISTOL;
}

static inline void Game_NavSteerSeek( gentity_t *ent, const vec3_t &dest, usercmd_t *cmd )
{
	(void)ent;
	(void)dest;
	(void)cmd;
}

static inline qboolean Game_NavPilotGotoVehicle( gentity_t *ent, gentity_t *vehicle, usercmd_t *cmd )
{
	(void)ent;
	(void)vehicle;
	(void)cmd;
	return qfalse;
}

static inline void Game_NavNextPosition( gentity_t *ent, const vec3_t fallback, vec3_t out )
{
	(void)ent;
	VectorCopy( fallback, out );
}

static inline qboolean Game_NavReachedPoint( gentity_t *actor, const vec3_t &pt, float radius )
{
	return ( DistanceSquared( actor->currentOrigin, pt ) <= radius * radius ) ? qtrue : qfalse;
}

static inline void Game_NavTrooperSteer( gentity_t *actor, gentity_t *npc, gentity_t *fleeFrom, qboolean *atPos, usercmd_t *cmd )
{
	(void)actor;
	(void)npc;
	(void)fleeFrom;
	(void)cmd;
	*atPos = qtrue;
}

static inline void Game_NavAnimalSteer( gentity_t *ent, gentity_t *leader,
	qboolean charmedApproach, qboolean charmedDocile, qboolean evadeThreat, usercmd_t *cmd )
{
	(void)ent;
	(void)leader;
	(void)charmedApproach;
	(void)charmedDocile;
	(void)evadeThreat;
	(void)cmd;
}

// ARC-03f Wave 2 hooks (bg_pmove + wp_saber)
// TODO(MIG-*/AMG-03): JO retail kyle/animsounds.cfg lacks surface-material footsteps.
static inline qboolean Game_UsePmoveFootsteps( void )
{
	return qtrue;
}

// TODO(MIG-*/AMG-03): JO retail ships effects/force/heal.efx, not force/heal2.efx.
static inline qboolean Game_HasForceHeal2Effect( void )
{
	return qfalse;
}

// TODO(MIG-*/AMG-03): JO retail ships zero .sab files; populate authentic JO
// saber defaults, model, sounds, and blade lengths (preserving pre-parsed color).
static inline void Game_InitDefaultSaber( gentity_t *ent )
{
	if ( ent->client->ps.saber[0].type == SABER_NONE || !ent->client->ps.saber[0].soundOn )
	{
		if ( ent->client->ps.saber[0].type == SABER_NONE )
		{
			WP_SaberSetDefaults( &ent->client->ps.saber[0], qfalse );
		}
		ent->client->ps.dualSabers = qfalse;
		if ( !ent->s.number || ent->client->playerTeam == TEAM_PLAYER )
		{
			ent->client->ps.saber[0].soundOn  = G_SoundIndex( "sound/weapons/saber/saberon.wav" );
			ent->client->ps.saber[0].soundOff = G_SoundIndex( "sound/weapons/saber/saberoff.wav" );
		}
		else
		{
			ent->client->ps.saber[0].soundOn  = G_SoundIndex( "sound/weapons/saber/enemy_saber_on.wav" );
			ent->client->ps.saber[0].soundOff = G_SoundIndex( "sound/weapons/saber/enemy_saber_off.wav" );
		}
		if ( ent->client->NPC_class == CLASS_DESANN )
		{
			ent->client->ps.saber[0].soundLoop = G_SoundIndex( "sound/weapons/saber/saberhum2.wav" );
			ent->client->ps.saber[0].blade[0].lengthMax = 48;
		}
		else if ( ent->client->NPC_class == CLASS_LUKE )
		{
			ent->client->ps.saber[0].soundLoop = G_SoundIndex( "sound/weapons/saber/saberhum5.wav" );
			ent->client->ps.saber[0].blade[0].lengthMax = 40;
		}
		else if ( !ent->s.number || ent->client->NPC_class == CLASS_KYLE )
		{
			ent->client->ps.saber[0].soundLoop = G_SoundIndex( "sound/weapons/saber/saberhum4.wav" );
			ent->client->ps.saber[0].blade[0].lengthMax = 40;
		}
		else if ( ent->client->playerTeam == TEAM_ENEMY )
		{
			ent->client->ps.saber[0].soundLoop = G_SoundIndex( "sound/weapons/saber/saberhum3.wav" );
			ent->client->ps.saber[0].blade[0].lengthMax = ( ent->client->NPC_class == CLASS_REBORN ) ? 32 : 40;
		}
		else
		{
			ent->client->ps.saber[0].soundLoop = G_SoundIndex( "sound/weapons/saber/saberhum1.wav" );
			ent->client->ps.saber[0].blade[0].lengthMax = 40;
		}
		WP_SetSaberModel( ent->client, ent->client->NPC_class );
	}
}

// TODO(MIG-*/AMG-03): JO retail NPCs.cfg has no FP_* keys; apply JO class/rank Force defaults.
static inline void Game_InitForcePowersDefaults( gentity_t *ent )
{
	if ( ent->client->NPC_class == CLASS_TAVION ||
		ent->client->NPC_class == CLASS_REBORN ||
		ent->client->NPC_class == CLASS_DESANN ||
		ent->client->NPC_class == CLASS_SHADOWTROOPER ||
		ent->client->NPC_class == CLASS_JEDI ||
		ent->client->NPC_class == CLASS_LUKE )
	{
		if ( ent->client->NPC_class == CLASS_DESANN )
		{
			ent->client->ps.forcePowersKnown = ( 1 << FP_LEVITATION )|( 1 << FP_PUSH )|( 1 << FP_PULL )|( 1 << FP_GRIP )|( 1 << FP_LIGHTNING)|( 1 << FP_SABERTHROW)|( 1 << FP_SPEED)|( 1 << FP_SABER_DEFENSE )|( 1 << FP_SABER_OFFENSE );
			ent->client->ps.forcePowerLevel[FP_LEVITATION] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_PUSH] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_PULL] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SABERTHROW] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_GRIP] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_LIGHTNING] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_3;
		}
		else if ( ent->client->NPC_class == CLASS_LUKE )
		{
			ent->client->ps.forcePowersKnown = ( 1 << FP_LEVITATION )|( 1 << FP_PUSH )|( 1 << FP_PULL )|( 1 << FP_SABERTHROW)|( 1 << FP_SPEED)|( 1 << FP_SABER_DEFENSE )|( 1 << FP_SABER_OFFENSE );
			ent->client->ps.forcePowerLevel[FP_LEVITATION] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_PUSH] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_PULL] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SABERTHROW] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_3;
		}
		else if ( ent->client->NPC_class == CLASS_TAVION || ( ent->client->NPC_class == CLASS_JEDI && ent->NPC && ent->NPC->rank == RANK_COMMANDER ) )
		{
			ent->client->ps.forcePowersKnown = ( 1 << FP_LEVITATION )|( 1 << FP_PUSH )|( 1 << FP_PULL )|( 1 << FP_SABERTHROW)|( 1 << FP_SPEED)|( 1 << FP_SABER_DEFENSE )|( 1 << FP_SABER_OFFENSE );
			ent->client->ps.forcePowerLevel[FP_LEVITATION] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_PUSH] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_PULL] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_SABERTHROW] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_3;
			if ( ent->client->NPC_class == CLASS_TAVION )
			{
				ent->client->ps.forcePowersKnown |= ( 1 << FP_LIGHTNING)|( 1 << FP_GRIP );
				ent->client->ps.forcePowerLevel[FP_LIGHTNING] = FORCE_LEVEL_2;
				ent->client->ps.forcePowerLevel[FP_GRIP] = FORCE_LEVEL_2;
			}
		}
		else if ( ent->client->NPC_class == CLASS_SHADOWTROOPER )
		{
			ent->client->ps.forcePowersKnown = ( 1 << FP_LEVITATION )|( 1 << FP_PUSH )|( 1 << FP_PULL )|( 1 << FP_SABERTHROW)|( 1 << FP_GRIP )|( 1 << FP_LIGHTNING)|( 1 << FP_SPEED)|( 1 << FP_SABER_DEFENSE )|( 1 << FP_SABER_OFFENSE );
			ent->client->ps.forcePowerLevel[FP_SABERTHROW] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_LEVITATION] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_PUSH] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_PULL] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_GRIP] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_LIGHTNING] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_3;
		}
		else if ( ( ent->NPC && ent->NPC->rank == RANK_LT ) || ent->client->NPC_class == CLASS_JEDI )
		{
			ent->client->ps.forcePowersKnown = ( 1 << FP_LEVITATION )|( 1 << FP_PUSH )|( 1 << FP_PULL )|( 1 << FP_SABERTHROW)|( 1 << FP_GRIP )|( 1 << FP_SPEED)|( 1 << FP_SABER_DEFENSE )|( 1 << FP_SABER_OFFENSE );
			ent->client->ps.forcePowerLevel[FP_SABERTHROW] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_LEVITATION] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_PUSH] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_PULL] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_3;
			if ( ent->client->NPC_class != CLASS_JEDI )
			{
				ent->client->ps.forcePowersKnown |= ( 1 << FP_GRIP );
				ent->client->ps.forcePowerLevel[FP_GRIP] = FORCE_LEVEL_2;
			}
		}
		else if ( ent->NPC && ent->NPC->rank == RANK_LT_JG )
		{
			ent->client->ps.forcePowersKnown = ( 1 << FP_PUSH )|( 1 << FP_SABERTHROW )|( 1 << FP_SPEED)|( 1 << FP_SABER_DEFENSE )|( 1 << FP_SABER_OFFENSE );
			ent->client->ps.forcePowerLevel[FP_PUSH] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_SABERTHROW] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_2;
		}
		else if ( ent->NPC && ent->NPC->rank == RANK_ENSIGN )
		{
			ent->client->ps.forcePowersKnown = ( 1 << FP_LEVITATION )|( 1 << FP_PUSH )|( 1 << FP_PULL )|( 1 << FP_SPEED)|( 1 << FP_SABER_DEFENSE )|( 1 << FP_SABER_OFFENSE );
			ent->client->ps.forcePowerLevel[FP_PUSH] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_PULL] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_LEVITATION] = FORCE_LEVEL_1;
		}
		else if ( ent->NPC && ent->NPC->rank == RANK_CREWMAN )
		{
			ent->client->ps.forcePowersKnown = ( 1 << FP_LEVITATION )|( 1 << FP_SPEED)|( 1 << FP_SABER_DEFENSE )|( 1 << FP_SABER_OFFENSE );
			ent->client->ps.forcePowerLevel[FP_LEVITATION] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_1;
		}
		else if ( ent->NPC && ent->NPC->rank == RANK_CIVILIAN )
		{
			ent->client->ps.forcePowersKnown = ( 1 << FP_SPEED)|( 1 << FP_SABER_DEFENSE )|( 1 << FP_SABER_OFFENSE );
			ent->client->ps.forcePowerLevel[FP_LEVITATION] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_1;
		}
	}
	else
	{
		ent->client->ps.forcePowersKnown = ( 1 << FP_HEAL )|( 1 << FP_LEVITATION )|( 1 << FP_SPEED )|( 1 << FP_PUSH )|( 1 << FP_PULL )|( 1 << FP_TELEPATHY )|( 1 << FP_GRIP )|( 1 << FP_LIGHTNING)|( 1 << FP_SABERTHROW)|( 1 << FP_SABER_DEFENSE )|( 1 << FP_SABER_OFFENSE );
		ent->client->ps.forcePowerLevel[FP_HEAL] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_LEVITATION] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_PUSH] = FORCE_LEVEL_1;
		ent->client->ps.forcePowerLevel[FP_PULL] = FORCE_LEVEL_1;
		ent->client->ps.forcePowerLevel[FP_SABERTHROW] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_LIGHTNING] = FORCE_LEVEL_1;
		ent->client->ps.forcePowerLevel[FP_TELEPATHY] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
		ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_3;
		ent->client->ps.forcePowerLevel[FP_GRIP] = ent->NPC ? FORCE_LEVEL_3 : FORCE_LEVEL_2;
	}
}

#endif // __G_GAME_HOOKS_H__
