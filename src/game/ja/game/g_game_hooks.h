/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3 (GPLv2-only).
===========================================================================
*/

// Per-game runtime hooks for Jedi Academy (ARC-03b).
// Outcast provides the matching header at src/game/jo/game/g_game_hooks.h so
// unified sources in src/game/common/game/ stay free of #ifdefs.

#ifndef __G_GAME_HOOKS_H__
#define __G_GAME_HOOKS_H__

#include "game/g_local.h"
#include "game/g_anims.h"
#include "game/Q3_Interface.h"
#include "game/objectives.h"
#include "game/g_nav.h"
#include "game/g_navigator.h"
#include "game/wp_saber.h"

static inline void Game_IcarusInitEnt( gentity_t *e )
{
	e->m_iIcarusID = IIcarusInterface::ICARUS_INVALID;
}

static inline void Game_NavClearWayEdges( gentity_t *ed )
{
	if ( ed->wayedge != 0 )
	{
		NAV::WayEdgesNowClear( ed );
	}
}

static inline void Game_NavOnSetOrigin( gentity_t *ent )
{
	if ( ent->client && ent->NPC )
	{
		ent->waypoint = WAYPOINT_NONE;
		ent->lastWaypoint = WAYPOINT_NONE;
		if ( NAV::HasPath( ent ) )
		{
			NAV::ClearPath( ent );
		}
	}
}

// Wave 2 hooks (g_breakable, g_weapon, g_items, g_spawn, g_cmds)
extern cvar_t *g_saber;
extern void G_SetSabersFromCVars( gentity_t *ent );
extern qboolean G_CheckPlayerDarkSide( void );
extern qboolean G_ClientCommandGame( gentity_t *ent, const char *cmd );

static inline void Game_BreakableGravityPrecache( void )
{
	G_EffectIndex( "melee/kick_impact" );
	G_EffectIndex( "melee/kick_impact_silent" );
	G_SoundIndex( "sound/movers/objects/objectHitHeavy.wav" );
}

static inline void Game_BreakableTieFighterNoSplash( gentity_t *ent )
{
	(void)ent;
}

static inline void Game_RegisterDefaultItems( void )
{
	RegisterItem( FindItemForInventory( INV_ELECTROBINOCULARS ) );
}

static inline void Game_SetSabersFromCVars( gentity_t *ent )
{
	G_SetSabersFromCVars( ent );
}

static inline const char *Game_SaberCvarString( void )
{
	return ( g_saber && g_saber->string ) ? g_saber->string : "";
}

static inline void Game_OnSetObjectiveChanged( void )
{
	G_CheckPlayerDarkSide();
}

// Wave 3 hooks (g_savegame, g_main, g_client)
extern void G_ReloadSaberData( gentity_t *ent );

static inline void Game_SaveGameSanitizeClient( gclient_t &client )
{
	for ( saberInfo_t &saber : client.ps.saber )
	{
		saber.fullName = NULL;
		saber.model = NULL;
		saber.skin = NULL;
		saber.brokenSaber1 = NULL;
		saber.brokenSaber2 = NULL;
	}
}

static inline void Game_SaveGamePostLoadNPCClient( gentity_t *pEnt )
{
	G_ReloadSaberData( pEnt );
}

static inline void Game_SaveGamePostLoadEntity( gentity_t *pEnt )
{
	// NPCs and other ents store waypoints that aren't valid after a load in JA.
	pEnt->waypoint = 0;
}

// ARC-03c Wave 1 hooks (NPC_utils, NPC_senses, NPC_reactions, NPC_goal, NPC_spawn, NPC_stats, NPC)
extern cvar_t *g_char_model;
extern stringID_table_t BSETTable[];
extern void NPC_BSSearchStart( int homeWp, bState_t bState );
extern void G_InitPlayerFromCvars( gentity_t *ent );
extern qboolean PM_LockedAnim( int anim );
extern void NPC_BSCivilian_Default( int bState );

static inline void Game_NavStartSearchBehavior( gentity_t *self, bState_t bSID )
{
	if ( self->waypoint != WAYPOINT_NONE )
	{
		NPC_BSSearchStart( self->waypoint, bSID );
	}
	else
	{
		self->waypoint = NAV::GetNearestNode( self );
		if ( self->waypoint != WAYPOINT_NONE )
		{
			NPC_BSSearchStart( self->waypoint, bSID );
		}
	}
}

static inline void Game_NavRegisterDangerSense( gentity_t *self, int alertIndex )
{
	NAV::RegisterDangerSense( self, alertIndex );
}

static inline qboolean Game_NavReachedGoal( gentity_t *self, gentity_t *goal, int radius, qboolean flying )
{
	return (qboolean)STEER::Reached( self, goal, radius, flying != qfalse );
}

static inline const char *Game_CharModelString( void )
{
	return ( g_char_model && g_char_model->string ) ? g_char_model->string : "";
}

static inline int Game_NpcPistolWeapon( void )
{
	return WP_BLASTER_PISTOL;
}

static inline qboolean Game_NpcIsCutscenePlayerClass( class_t cls )
{
	return (qboolean)( cls == CLASS_PLAYER );
}

static inline qboolean Game_NpcIsCutscenePlayerName( const char *name )
{
	return (qboolean)( name && Q_stricmp( "player", name ) == 0 );
}

static inline const char *Game_NpcRemoteType( void )
{
	return "remote_sp";
}

static inline const char *Game_NpcPickImpWorkerType( void )
{
	return "ImpWorker";
}

static inline const char *Game_NpcPickRebelType( void )
{
	return "Rebel";
}

static inline void Game_NpcPrecacheSaberModel( class_t npcClass )
{
	(void)npcClass;
}

static inline void Game_NpcInitRetailDefaults( gentity_t *ent )
{
	(void)ent;
}

static inline qboolean Game_AnimSetKeyByModel( void )
{
	return qfalse;
}

static inline void Game_LoadAnimSounds( const char *modelDir, int animFileIndex )
{
	(void)modelDir;
	(void)animFileIndex;
}

static inline void Game_ResetAnimSoundsCache( void )
{
}

static inline void Game_InitPlayerFromCvars( gentity_t *ent )
{
	G_InitPlayerFromCvars( ent );
}

static inline void Game_NpcHandleNavFlags( gentity_t *self )
{
	(void)self;
}

static inline void Game_PreloadHumanoidAnims( void )
{
	G_ParseAnimFileSet( "_humanoid" );
}

static inline void Game_NpcRunCivilianBehavior( int bState )
{
	NPC_BSCivilian_Default( bState );
}

// ARC-03c Wave 2 hooks (NPC_move, NPC_combat, NPC_behavior, AI_Utils/Seeker/Howler/Grenadier/Sniper/Stormtrooper)
extern gentity_t *NPC;
extern gNPC_t *NPCInfo;
extern usercmd_t ucmd;
extern int delayedShutDown;
extern qboolean NAV_DirSafe( gentity_t *self, vec3_t dir, float dist );
extern void NPC_SetAnim( gentity_t *ent, int setAnimParts, int anim, int setAnimFlags, int iBlend );
extern qboolean NPC_UpdateAngles( qboolean doPitch, qboolean doYaw );

static inline int Game_NpcCanonicalWeapon( int weapon )
{
	return weapon;
}

static inline void Game_NavJumpBackUpFlee( gentity_t *self, vec3_t jumpDest, usercmd_t *cmd )
{
	STEER::Activate( self );
	STEER::Flee( self, jumpDest );
	STEER::DeActivate( self, cmd );
}

static inline qboolean Game_NavMoveToGoal( qboolean tryStraight )
{
	(void)tryStraight;
	bool moveSuccess = true;
	STEER::Activate( NPC );
	{
		moveSuccess = STEER::GoTo( NPC, NPCInfo->goalEntity, NPCInfo->goalRadius );
		if ( !moveSuccess )
		{
			moveSuccess = NAV::GoTo( NPC, NPCInfo->goalEntity );
			if ( !moveSuccess )
			{
				STEER::Stop( NPC );
			}
		}
	}
	STEER::DeActivate( NPC, &ucmd );
	return (qboolean)moveSuccess;
}

static inline void Game_NavSpawnedCombatPoint( gentity_t *self )
{
	NAV::SpawnedPoint( self, NAV::PT_COMBATNODE );
}

static inline void Game_NavFindCombatPointWaypoints( void )
{
	for ( int i = 0; i < level.numCombatPoints; i++ )
	{
		level.combatPoints[i].waypoint = NAV::GetNearestNode( level.combatPoints[i].origin );
		if ( level.combatPoints[i].waypoint == WAYPOINT_NONE )
		{
			assert( 0 );
			level.combatPoints[i].waypoint = NAV::GetNearestNode( level.combatPoints[i].origin );
			gi.Printf( S_COLOR_RED "ERROR: Combat Point at %s has no waypoint!\n", vtos( level.combatPoints[i].origin ) );
			delayedShutDown = level.time + 100;
		}
	}
}

static inline qboolean Game_NavInSameRegionPoint( gentity_t *self, const vec3_t point )
{
	vec3_t pt;
	VectorCopy( point, pt );
	return (qboolean)NAV::InSameRegion( self, pt );
}

static inline qboolean Game_NavSafePathExists( const vec3_t start, const vec3_t stop, const vec3_t danger, float dangerDist )
{
	vec3_t s, e, d;
	VectorCopy( start, s );
	VectorCopy( stop, e );
	VectorCopy( danger, d );
	return (qboolean)NAV::SafePathExists( s, e, d, dangerDist );
}

static inline qboolean Game_NavCanReachEnt( gentity_t *self, gentity_t *target )
{
	return (qboolean)NAV::InSameRegion( self, target );
}

static inline int Game_NavNearestWaypoint( gentity_t *ent )
{
	return NAV::GetNearestNode( ent );
}

static inline int Game_NavEstimatePathCost( int wp1, int wp2 )
{
	return NAV::EstimateCostToGoal( wp1, wp2 );
}

static inline int Game_NavChooseRandomNeighbor( int wp )
{
	return NAV::ChooseRandomNeighbor( wp );
}

static inline void Game_NavGetNodePosition( int wp, vec3_t out )
{
	vec3_t pos;
	NAV::GetNodePosition( wp, pos );
	VectorCopy( pos, out );
}

static inline void Game_NavFollowLeaderMove( void )
{
	float followDist = NPCInfo->followDist ? NPCInfo->followDist : 110.0f;
	bool moveSuccess;
	STEER::Activate( NPC );
	{
		if ( NPC->client->leader->client && NPC->client->leader->client->ps.groundEntityNum != ENTITYNUM_NONE )
		{
			if ( STEER::Reached( NPC, NPC->client->leader, 65.0f ) )
			{
				STEER::Evade( NPC, NPC->client->leader );
			}
			else
			{
				moveSuccess = STEER::GoTo( NPC, NPC->client->leader, followDist );
				if ( !moveSuccess )
				{
					moveSuccess = NAV::GoTo( NPC, NPC->client->leader );
					if ( !moveSuccess )
					{
						STEER::Stop( NPC );
					}
				}
			}
		}
		else
		{
			STEER::Stop( NPC );
		}
	}
	STEER::DeActivate( NPC, &ucmd );
}

static inline qboolean Game_NavUseLegacyBSFlee( void )
{
	return qfalse;
}

static inline qboolean Game_NavLegacyBSFlee( void )
{
	return qfalse;
}

static inline void Game_NavClearPath( gentity_t *self )
{
	NAV::ClearPath( self );
}

static inline void Game_NavWander( void )
{
	STEER::Activate( NPC );
	bool HasPath = NAV::HasPath( NPC );
	if ( HasPath )
	{
		HasPath = NAV::UpdatePath( NPC );
		if ( HasPath )
		{
			STEER::Path( NPC );
			STEER::AvoidCollisions( NPC );
			if ( ( NPCInfo->aiFlags & NPCAI_BLOCKED ) && ( level.time - NPCInfo->blockedDebounceTime ) > 1000 )
			{
				HasPath = false;
			}
		}
	}
	if ( !HasPath )
	{
		if ( NPCInfo->investigateDebounceTime < level.time ||
			( ( NPCInfo->aiFlags & NPCAI_BLOCKED ) && ( level.time - NPCInfo->blockedDebounceTime ) > 1000 ) )
		{
			NPCInfo->aiFlags &= ~NPCAI_OFF_PATH;
			NPCInfo->aiFlags &= ~NPCAI_WALKING;
			int NEXTSUBSTATE = Q_irand( 0, 10 );
			if ( NEXTSUBSTATE < 9 )
			{
				if ( Q_irand( 0, 1 ) == 0 )
				{
					NPCInfo->aiFlags |= NPCAI_WALKING;
				}
				NPCInfo->investigateDebounceTime = level.time + Q_irand( 3000, 10000 );
				NAV::FindPath( NPC, NAV::ChooseRandomNeighbor( NAV::GetNearestNode( NPC ) ) );
			}
			else
			{
				NPCInfo->investigateDebounceTime = level.time + Q_irand( 2000, 10000 );
				NPC_SetAnim( NPC, SETANIM_BOTH, ( Q_irand( 0, 1 ) == 0 ) ? BOTH_GUARD_LOOKAROUND1 : BOTH_GUARD_IDLE1, SETANIM_FLAG_NORMAL, SETANIM_BLEND_DEFAULT );
			}
		}
		else
		{
			if ( NPCInfo->aiFlags & NPCAI_OFF_PATH )
			{
				STEER::Wander( NPC );
				STEER::AvoidCollisions( NPC );
			}
			else
			{
				STEER::Stop( NPC );
			}
		}
	}
	STEER::DeActivate( NPC, &ucmd );
	NPC_UpdateAngles( qtrue, qtrue );
}

static inline void Game_NavFleeSteer( bool hasEscapePoint, bool &reachedEscapePoint, bool enemyRecentlySeen, float enemyTooCloseDist, bool inSurrender )
{
	bool moveSuccess = false;
	STEER::Activate( NPC );
	{
		if ( hasEscapePoint && STEER::Reached( NPC, NPCInfo->goalEntity, NPCInfo->goalRadius, false ) )
		{
			if ( Q3_TaskIDPending( NPC, TID_MOVE_NAV ) )
			{
				Q3_TaskIDComplete( NPC, TID_MOVE_NAV );
			}
			reachedEscapePoint = true;
		}
		if ( enemyRecentlySeen && Distance( NPC->enemy->currentOrigin, NPC->currentOrigin ) < enemyTooCloseDist )
		{
			STEER::Evade( NPC, NPC->enemy );
			STEER::AvoidCollisions( NPC );
		}
		else if ( reachedEscapePoint || inSurrender )
		{
			STEER::Stop( NPC );
		}
		else
		{
			if ( hasEscapePoint )
			{
				moveSuccess = STEER::GoTo( NPC, NPCInfo->goalEntity, true );
				if ( !moveSuccess )
				{
					moveSuccess = NAV::GoTo( NPC, NPCInfo->goalEntity, 0.3f );
				}
			}
			if ( !moveSuccess && enemyRecentlySeen )
			{
				NAV::TNodeHandle Nbr = NAV::ChooseFarthestNeighbor( NPC, NPC->enemy->currentOrigin, 0.25f );
				if ( Nbr > 0 )
				{
					moveSuccess = STEER::GoTo( NPC, NAV::GetNodePosition( Nbr ), true );
					if ( !moveSuccess )
					{
						moveSuccess = NAV::GoTo( NPC, Nbr, 0.3f );
					}
				}
			}
			if ( !moveSuccess )
			{
				STEER::Stop( NPC );
			}
		}
	}
	STEER::DeActivate( NPC, &ucmd );
}

static inline qboolean Game_NavDirSafe( gentity_t *self, vec3_t dir, float dist ) { return NAV_DirSafe( self, dir, dist ); }

// ARC-03c Wave 3 hooks (AI_Jedi)
extern qboolean NAV_MoveDirSafe( gentity_t *self, usercmd_t *cmd, float distScale = 1.0f );

static inline qboolean Game_AllowJediKataAndKick( void ) { return qtrue; }
static inline qboolean Game_NavMoveDirSafe( gentity_t *self, usercmd_t *cmd, float distScale ) { return NAV_MoveDirSafe( self, cmd, distScale ); }
static inline qboolean Game_NavHasBeenBlockedFor( gentity_t *self, int duration ) { return (qboolean)STEER::HasBeenBlockedFor( self, duration ); }
static inline qboolean Game_NavJediTryJumpToEnemy( void ) { return qfalse; }
static inline qboolean Game_NavJediTryJumpBlocked( void ) { return qfalse; }
static inline qboolean Game_NavJediFollowLeaderJump( void ) { return qfalse; }

static inline void Game_NavSteerEvadeWithLeader( gentity_t *self, gentity_t *enemy, gentity_t *leader, usercmd_t *cmd )
{
	STEER::Activate( self );
	STEER::Evade( self, enemy );
	STEER::AvoidCollisions( self, leader );
	STEER::DeActivate( self, cmd );
}

static inline void Game_NavSteerStop( gentity_t *self, usercmd_t *cmd )
{
	STEER::Activate( self );
	STEER::Stop( self );
	STEER::DeActivate( self, cmd );
}

// ARC-03d/e/f hooks (g_active, Q3_Interface, bg_pmove, wp_saber)
static inline qboolean Game_NavUsesNewNavSystem( void ) { return qtrue; }

extern cvar_t *g_char_skin_head;
extern cvar_t *g_char_skin_torso;
extern cvar_t *g_char_skin_legs;
extern void G_ChangePlayerModel( gentity_t *ent, const char *newModel );

static inline void Game_OnSetObjective( int objectiveID, qboolean isFailed )
{
	if ( objectiveID == LIGHTSIDE_OBJ && isFailed )
	{
		G_CheckPlayerDarkSide();
	}
}

static inline int Game_ClampScriptForceLevel( int entID, int forceLevel, int currentLevel )
{
	(void)entID;
	(void)currentLevel;
	return forceLevel;
}

static inline qboolean Game_ScriptForcePowerUpdatesDatapad( void )
{
	return qfalse;
}

static inline void Game_ChangePlayerModel( gentity_t *ent, const char *newModel )
{
	G_ChangePlayerModel( ent, newModel );
}

static inline void Game_SetWinterGear( gentity_t *ent, int entID, qboolean enable )
{
	if ( entID == 0 || ( ent->NPC_type && Q_stricmp( ent->NPC_type, "player" ) == 0 ) )
	{
		char strSkin[MAX_QPATH];
		if ( enable )
		{
			Com_sprintf( strSkin, sizeof( strSkin ), "models/players/%s/|%s|%s|%s", g_char_model->string, g_char_skin_head->string, "torso_g1", "lower_e1" );
		}
		else if ( Q_stricmp( g_char_skin_head->string, "model_default" ) == 0
			&& Q_stricmp( g_char_skin_torso->string, "model_default" ) == 0
			&& Q_stricmp( g_char_skin_legs->string, "model_default" ) == 0 )
		{
			Com_sprintf( strSkin, sizeof( strSkin ), "models/players/%s/model_default.skin", g_char_model->string );
		}
		else
		{
			Com_sprintf( strSkin, sizeof( strSkin ), "models/players/%s/|%s|%s|%s", g_char_model->string, g_char_skin_head->string, g_char_skin_torso->string, g_char_skin_legs->string );
		}
		int iSkinID = gi.RE_RegisterSkin( strSkin );
		if ( iSkinID )
		{
			gi.G2API_SetSkin( &ent->ghoul2[ent->playerModel], G_SkinIndex( strSkin ), iSkinID );
		}
	}
}

static inline qboolean Game_GetObjectiveLightside( float *value )
{
	*value = level.clients[0].sess.mission_objectives[LIGHTSIDE_OBJ].status;
	return qtrue;
}

// ARC-03f Wave 1 hooks (ARC-12 pistol swap + NAV-01 steering for moved AI files)
static inline int Game_BryarDamageWeapon( const gentity_t *ent )
{
	(void)ent;
	return WP_BRYAR_PISTOL;
}

static inline int Game_BryarMissileWeapon( const gentity_t *ent )
{
	if ( ent->s.weapon == WP_BLASTER_PISTOL || ent->s.weapon == WP_JAWA )
	{
		return ent->s.weapon;
	}
	return WP_BRYAR_PISTOL;
}

static inline void Game_NavSteerSeek( gentity_t *ent, const vec3_t &dest, usercmd_t *cmd )
{
	STEER::Activate( ent );
	STEER::Seek( ent, dest );
	STEER::AvoidCollisions( ent );
	STEER::DeActivate( ent, cmd );
}

static inline qboolean Game_NavPilotGotoVehicle( gentity_t *ent, gentity_t *vehicle, usercmd_t *cmd )
{
	qboolean reached = qfalse;
	STEER::Activate( ent );
	if ( STEER::Reached( ent, vehicle, 80.0f ) )
	{
		reached = qtrue;
	}
	else if ( NAV::OnNeighboringPoints( ent, vehicle ) )
	{
		STEER::Persue( ent, vehicle, 50.0f, 0.0f, 30.0f, 0.0f, true );
	}
	else if ( !NAV::GoTo( ent, vehicle ) )
	{
		STEER::Stop( ent );
	}
	STEER::AvoidCollisions( ent );
	STEER::DeActivate( ent, cmd );
	return reached;
}

static inline void Game_NavNextPosition( gentity_t *ent, const vec3_t fallback, vec3_t out )
{
	if ( NAV::HasPath( ent ) )
	{
		VectorCopy( NAV::NextPosition( ent ), out );
	}
	else
	{
		VectorCopy( fallback, out );
	}
}

static inline qboolean Game_NavReachedPoint( gentity_t *actor, const vec3_t &pt, float radius )
{
	return STEER::Reached( actor, pt, radius ) ? qtrue : qfalse;
}

static inline void Game_NavTrooperSteer( gentity_t *actor, gentity_t *npc, gentity_t *fleeFrom, qboolean *atPos, usercmd_t *cmd )
{
	STEER::Activate( actor );
	if ( fleeFrom )
	{
		STEER::Flee( actor, fleeFrom->currentOrigin, 1.0f );
		*atPos = qfalse;
	}
	if ( *atPos )
	{
		NAV::ClearPath( actor );
		STEER::Stop( actor );
	}
	else
	{
		bool moveSuccess = STEER::GoTo( npc, actor->pos1, 10.0f, false );
		if ( !moveSuccess )
		{
			moveSuccess = NAV::GoTo( npc, actor->pos1 );
		}
		if ( !moveSuccess || ( level.time - actor->lastMoveTime ) > 4000 )
		{
			*atPos = qtrue;
		}
	}
	STEER::DeActivate( actor, cmd );
}

static inline void Game_NavAnimalSteer( gentity_t *ent, gentity_t *leader,
	qboolean charmedApproach, qboolean charmedDocile, qboolean evadeThreat, usercmd_t *cmd )
{
	STEER::Activate( ent );
	if ( charmedApproach )
	{
		NAV::GoTo( ent, ent->NPC->investigateGoal );
	}
	else if ( charmedDocile )
	{
		NAV::ClearPath( ent );
		STEER::Stop( ent );
	}
	else if ( evadeThreat )
	{
		NAV::ClearPath( ent );
		STEER::Flee( ent, ent->NPC->investigateGoal );
	}
	else if ( leader && leader != ent )
	{
		float followDist = 100.0f;
		float curDist = Distance( ent->currentOrigin, leader->followPos );
		STEER::FollowLeader( ent, leader, followDist );
		bool inSeekRange = ( curDist < followDist * 10.0f );
		bool onNbrPoints = NAV::OnNeighboringPoints( NAV::GetNearestNode( ent ), leader->followPosWaypoint );
		bool leaderStop = ( ( level.time - leader->lastMoveTime ) > 500 );
		if ( inSeekRange || onNbrPoints )
		{
			NAV::ClearPath( ent );
			if ( leaderStop )
			{
				STEER::Stop( ent );
			}
			else
			{
				STEER::Seek( ent, leader->followPos, fabsf( followDist ) / 2.0f, 1.0f, leader->resultspeed );
			}
		}
		else
		{
			NAV::GoTo( ent, leader->followPosWaypoint );
		}
		STEER::Separation( ent, 4.0f );
		STEER::AvoidCollisions( ent, leader );
	}
	else
	{
		bool hasPath = NAV::HasPath( ent );
		if ( hasPath )
		{
			hasPath = NAV::UpdatePath( ent );
			if ( hasPath )
			{
				STEER::Path( ent );
				STEER::AvoidCollisions( ent );
			}
		}
		if ( !hasPath )
		{
			if ( ent->NPC->investigateDebounceTime < level.time )
			{
				ent->NPC->aiFlags &= ~NPCAI_OFF_PATH;
				ent->NPC->aiFlags &= ~NPCAI_WALKING;
				int nextSubstate = Q_irand( 0, 10 );
				bool randomPathNode = ( nextSubstate < 8 );
				bool pathlessWander = ( nextSubstate < 9 );
				if ( randomPathNode )
				{
					if ( Q_irand( 0, 1 ) == 0 )
					{
						ent->NPC->aiFlags |= NPCAI_WALKING;
					}
					ent->NPC->investigateDebounceTime = level.time + Q_irand( 3000, 10000 );
					NAV::FindPath( ent, NAV::ChooseRandomNeighbor( NAV::GetNearestNode( ent ) ) );
				}
				else if ( pathlessWander )
				{
					if ( Q_irand( 0, 1 ) == 0 )
					{
						ent->NPC->aiFlags |= NPCAI_WALKING;
					}
					ent->NPC->investigateDebounceTime = level.time + Q_irand( 3000, 10000 );
					ent->NPC->aiFlags |= NPCAI_OFF_PATH;
				}
				else
				{
					ent->NPC->investigateDebounceTime = level.time + Q_irand( 2000, 6000 );
				}
			}
			else
			{
				if ( ent->NPC->aiFlags & NPCAI_OFF_PATH )
				{
					STEER::Wander( ent );
					STEER::AvoidCollisions( ent );
				}
				else
				{
					STEER::Stop( ent );
				}
			}
		}
	}
	STEER::DeActivate( ent, cmd );
}

// ARC-03f Wave 2 hooks (bg_pmove + wp_saber)
static inline qboolean Game_UsePmoveFootsteps( void )
{
	return qfalse;
}

static inline qboolean Game_HasForceHeal2Effect( void )
{
	return qtrue;
}

static inline void Game_InitDefaultSaber( gentity_t *ent )
{
	(void)ent;
}

static inline void Game_InitForcePowersDefaults( gentity_t *ent )
{
	if ( ent->s.number < MAX_CLIENTS )
	{
		if ( !g_cheats->integer )
		{
			ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_1;
		}
		else
		{
			ent->client->ps.forcePowersKnown = ( 1 << FP_HEAL )|( 1 << FP_LEVITATION )|( 1 << FP_SPEED )|( 1 << FP_PUSH )|( 1 << FP_PULL )|( 1 << FP_TELEPATHY )|( 1 << FP_GRIP )|( 1 << FP_LIGHTNING)|( 1 << FP_SABERTHROW)|( 1 << FP_SABER_DEFENSE )|( 1 << FP_SABER_OFFENSE )|( 1<< FP_RAGE )|( 1<< FP_DRAIN )|( 1<< FP_PROTECT )|( 1<< FP_ABSORB )|( 1<< FP_SEE );
			ent->client->ps.forcePowerLevel[FP_HEAL] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_LEVITATION] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_PUSH] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_PULL] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SABERTHROW] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_LIGHTNING] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_TELEPATHY] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_RAGE] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_PROTECT] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_ABSORB] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_DRAIN] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SEE] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_GRIP] = FORCE_LEVEL_2;
		}
	}
}

#endif // __G_GAME_HOOKS_H__
