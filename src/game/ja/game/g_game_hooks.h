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

extern int Pilot_ActivePilotCount( void );
extern void JET_FlyStart( gentity_t *actor );
extern void Vehicle_Remove( gentity_t *ent );
extern qboolean eweb_can_be_used( gentity_t *self, gentity_t *other, gentity_t *activator );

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

static inline void Game_VehicleRemove( gentity_t *ed )
{
	Vehicle_Remove( ed );
}

static inline qboolean Game_EwebCanBeUsed( gentity_t *target, gentity_t *ent )
{
	return eweb_can_be_used( target, ent, ent );
}

static inline int Game_PilotActiveCount( void )
{
	return Pilot_ActivePilotCount();
}

static inline void Game_JetFlyStart( gentity_t *actor )
{
	JET_FlyStart( actor );
}

// Wave 2 hooks (g_breakable, g_weapon, g_items, g_spawn, g_cmds)
extern cvar_t *g_debugMelee;
extern cvar_t *g_saber;
extern cvar_t *g_saberPickuppableDroppedSabers;
extern cvar_t *g_delayedShutdown;
extern void WP_FireTuskenRifle( gentity_t *ent );
extern void WP_Concussion( gentity_t *ent, qboolean alt_fire );
extern void WP_FireNoghriStick( gentity_t *ent );
extern void WP_SaberFallSound( gentity_t *owner, gentity_t *saber );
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

static inline qboolean Game_DebugMeleeEnabled( void )
{
	return (qboolean)( g_debugMelee && g_debugMelee->integer );
}

static inline void Game_FireTuskenRifle( gentity_t *ent )
{
	WP_FireTuskenRifle( ent );
}

static inline void Game_FireConcussion( gentity_t *ent, qboolean alt_fire )
{
	WP_Concussion( ent, alt_fire );
}

static inline void Game_FireNoghriStick( gentity_t *ent )
{
	WP_FireNoghriStick( ent );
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

static inline qboolean Game_SaberPickuppableDroppedSabers( void )
{
	return (qboolean)( g_saberPickuppableDroppedSabers && g_saberPickuppableDroppedSabers->integer );
}

static inline void Game_SaberFallSound( gentity_t *owner, gentity_t *saber )
{
	WP_SaberFallSound( owner, saber );
}

static inline qboolean Game_DelayedShutdownEnabled( void )
{
	return (qboolean)( g_delayedShutdown && g_delayedShutdown->integer );
}

static inline void Game_OnSetObjectiveChanged( void )
{
	G_CheckPlayerDarkSide();
}

// Wave 3 hooks (g_savegame, g_main, g_client)
extern void G_ReloadSaberData( gentity_t *ent );
extern qboolean G_ReleaseEntity( gentity_t *grabber );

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

static inline void Game_ReleaseEntity( gentity_t *dragger )
{
	G_ReleaseEntity( dragger );
}

// ARC-03c Wave 1 hooks (NPC_utils, NPC_senses, NPC_reactions, NPC_goal, NPC_spawn, NPC_stats, NPC)
extern cvar_t *g_char_model;
extern stringID_table_t BSETTable[];
extern void NPC_BSSearchStart( int homeWp, bState_t bState );
extern qboolean Boba_Flying( gentity_t *self );
extern void Boba_FlyStart( gentity_t *self );
extern void Boba_FlyStop( gentity_t *self );
extern void Boba_Update( void );
extern bool Boba_Flee( void );
extern bool Boba_Tactics( void );
extern void Boba_Pain( gentity_t *self, gentity_t *inflictor, int damage, int mod );
extern void Boba_Precache( void );
extern qboolean RT_Flying( gentity_t *self );
extern void RT_FlyStart( gentity_t *self );
extern void RT_FlyStop( gentity_t *self );
extern void RT_Precache( void );
extern void Saboteur_Cloak( gentity_t *self );
extern void Howler_ClearTimers( gentity_t *self );
extern void Vehicle_Register( gentity_t *ent );
extern void SandCreature_ClearTimers( gentity_t *ent );
extern void SandCreature_Precache( void );
extern void NPC_Rancor_Precache( void );
extern void NPC_MutantRancor_Precache( void );
extern void NPC_Wampa_Precache( void );
extern void NPC_TavionScepter_Precache( void );
extern void NPC_TavionSithSword_Precache( void );
extern void NPC_Rosh_Dark_Precache( void );
extern void NPC_Tusken_Precache( void );
extern void NPC_Saboteur_Precache( void );
extern void NPC_CultistDestroyer_Precache( void );
extern void G_InitPlayerFromCvars( gentity_t *ent );
extern qboolean PM_LockedAnim( int anim );
extern qboolean NPC_JumpBackingUp( void );
extern bool Pilot_MasterUpdate( void );
extern qboolean Jedi_CultistDestroyer( gentity_t *self );
extern void NPC_BSSD_Default( void );
extern void NPC_BSRT_Default( void );
extern void NPC_BSRancor_Default( void );
extern void NPC_BSWampa_Default( void );
extern void NPC_BSSandCreature_Default( void );
extern void NPC_BSTusken_Default( void );
extern void NPC_BSAnimal_Default( void );
extern void NPC_BSCivilian_Default( int bState );
extern void NPC_BehaviorSet_Trooper( int bState );
extern bool NPC_IsTrooper( gentity_t *ent );
extern void BubbleShield_Update( void );
extern void NPC_BehaviorSet_Default( int bState );
extern void NPC_BehaviorSet_Jedi( int bState );
extern void NPC_BehaviorSet_Seeker( int bState );
extern void NPC_BehaviorSet_Sniper( int bState );
extern void NPC_BehaviorSet_Stormtrooper( int bState );
extern void NPC_BSJedi_Default( void );
extern void G_CheckCharmed( gentity_t *self );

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

static inline qboolean Game_BobaFlying( gentity_t *self ) { return Boba_Flying( self ); }
static inline void Game_BobaFlyStart( gentity_t *self ) { Boba_FlyStart( self ); }
static inline void Game_BobaFlyStop( gentity_t *self ) { Boba_FlyStop( self ); }
static inline qboolean Game_RTFlying( gentity_t *self ) { return RT_Flying( self ); }
static inline void Game_RTFlyStart( gentity_t *self ) { RT_FlyStart( self ); }
static inline void Game_RTFlyStop( gentity_t *self ) { RT_FlyStop( self ); }
static inline void Game_BobaPain( gentity_t *self, gentity_t *inflictor, int damage, int mod ) { Boba_Pain( self, inflictor, damage, mod ); }

static inline void Game_NavRegisterDangerSense( gentity_t *self, int alertIndex )
{
	NAV::RegisterDangerSense( self, alertIndex );
}

static inline qboolean Game_NavReachedGoal( gentity_t *self, gentity_t *goal, int radius, qboolean flying )
{
	return (qboolean)STEER::Reached( self, goal, radius, flying != qfalse );
}

static inline void Game_HowlerClearTimers( gentity_t *ent ) { Howler_ClearTimers( ent ); }
static inline void Game_VehicleRegister( gentity_t *ent ) { Vehicle_Register( ent ); }
static inline void Game_SandCreatureClearTimers( gentity_t *ent ) { SandCreature_ClearTimers( ent ); }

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

static inline void Game_NpcSpawnGalak( gentity_t *self )
{
	(void)self;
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

static inline void Game_PrecacheByClassNameExtra( const char *type )
{
	if ( !Q_stricmp( "rancor", type ) )
	{
		NPC_Rancor_Precache();
	}
	else if ( !Q_stricmp( "mutant_rancor", type ) )
	{
		NPC_Rancor_Precache();
		NPC_MutantRancor_Precache();
	}
	else if ( !Q_stricmp( "wampa", type ) )
	{
		NPC_Wampa_Precache();
	}
	else if ( !Q_stricmp( "sand_creature", type ) )
	{
		SandCreature_Precache();
	}
	else if ( !Q_stricmp( "boba_fett", type ) )
	{
		Boba_Precache();
	}
	else if ( !Q_stricmp( "rockettrooper2", type ) || !Q_stricmp( "rockettrooper2Officer", type ) )
	{
		RT_Precache();
	}
	else if ( !Q_stricmp( "tavion_scepter", type ) )
	{
		NPC_TavionScepter_Precache();
	}
	else if ( !Q_stricmp( "tavion_sith_sword", type ) )
	{
		NPC_TavionSithSword_Precache();
	}
	else if ( !Q_stricmp( "rosh_dark", type ) )
	{
		NPC_Rosh_Dark_Precache();
	}
	else if ( !Q_stricmpn( "tusken", type, 6 ) )
	{
		NPC_Tusken_Precache();
	}
	else if ( !Q_stricmpn( "saboteur", type, 8 ) )
	{
		NPC_Saboteur_Precache();
	}
	else if ( !Q_stricmp( "cultist_destroyer", type ) )
	{
		NPC_CultistDestroyer_Precache();
	}
}

static inline void Game_NpcCorpseDying( gentity_t *self )
{
	(void)self;
}

static inline void Game_NpcHandleNavFlags( gentity_t *self )
{
	(void)self;
}

static inline void Game_PreloadHumanoidAnims( void )
{
	G_ParseAnimFileSet( "_humanoid" );
}

static inline qboolean Game_NpcJumpBackingUp( void )
{
	return NPC_JumpBackingUp();
}

static inline bool Game_NpcPilotMasterUpdate( void )
{
	return Pilot_MasterUpdate();
}

static inline void Game_NpcBehaviorSetRancor( int bState )
{
	switch ( bState )
	{
	case BS_STAND_GUARD:
	case BS_PATROL:
	case BS_STAND_AND_SHOOT:
	case BS_HUNT_AND_KILL:
	case BS_DEFAULT:
		NPC_BSRancor_Default();
		break;
	default:
		NPC_BehaviorSet_Default( bState );
		break;
	}
}

static inline void Game_NpcBehaviorSetWampa( int bState )
{
	switch ( bState )
	{
	case BS_STAND_GUARD:
	case BS_PATROL:
	case BS_STAND_AND_SHOOT:
	case BS_HUNT_AND_KILL:
	case BS_DEFAULT:
		NPC_BSWampa_Default();
		break;
	default:
		NPC_BehaviorSet_Default( bState );
		break;
	}
}

static inline void Game_NpcBehaviorSetSandCreature( int bState )
{
	switch ( bState )
	{
	case BS_STAND_GUARD:
	case BS_PATROL:
	case BS_STAND_AND_SHOOT:
	case BS_HUNT_AND_KILL:
	case BS_DEFAULT:
		NPC_BSSandCreature_Default();
		break;
	default:
		NPC_BehaviorSet_Default( bState );
		break;
	}
}

static inline void Game_NpcBehaviorSetTusken( int bState )
{
	switch ( bState )
	{
	case BS_STAND_GUARD:
	case BS_PATROL:
	case BS_STAND_AND_SHOOT:
	case BS_HUNT_AND_KILL:
	case BS_DEFAULT:
		NPC_BSTusken_Default();
		break;
	default:
		NPC_BehaviorSet_Default( bState );
		break;
	}
}

static inline void Game_NpcBehaviorSetAnimal( int bState )
{
	switch ( bState )
	{
	case BS_DEFAULT:
	case BS_STAND_GUARD:
	case BS_PATROL:
		NPC_BSAnimal_Default();
		break;
	default:
		NPC_BehaviorSet_Default( bState );
		break;
	}
}

static inline qboolean Game_NpcRunGameClassBehavior( gentity_t *self, int bState )
{
	if ( Jedi_CultistDestroyer( self ) )
	{
		NPC_BSJedi_Default();
		return qtrue;
	}
	if ( self->client->NPC_class == CLASS_SABER_DROID )
	{
		NPC_BSSD_Default();
		return qtrue;
	}
	if ( self->client->NPC_class == CLASS_BOBAFETT )
	{
		Boba_Update();
		if ( self->NPC->surrenderTime )
		{
			Boba_Flee();
		}
		else if ( !Boba_Tactics() )
		{
			if ( Boba_Flying( self ) )
			{
				NPC_BehaviorSet_Seeker( bState );
			}
			else
			{
				NPC_BehaviorSet_Jedi( bState );
			}
		}
		return qtrue;
	}
	if ( self->client->NPC_class == CLASS_ROCKETTROOPER )
	{
		if ( RT_Flying( self ) || self->enemy != NULL )
		{
			NPC_BSRT_Default();
		}
		else
		{
			NPC_BehaviorSet_Stormtrooper( bState );
		}
		G_CheckCharmed( self );
		return qtrue;
	}
	if ( self->client->NPC_class == CLASS_RANCOR )
	{
		Game_NpcBehaviorSetRancor( bState );
		return qtrue;
	}
	if ( self->client->NPC_class == CLASS_SAND_CREATURE )
	{
		Game_NpcBehaviorSetSandCreature( bState );
		return qtrue;
	}
	if ( self->client->NPC_class == CLASS_WAMPA )
	{
		Game_NpcBehaviorSetWampa( bState );
		G_CheckCharmed( self );
		return qtrue;
	}
	if ( self->client->ps.weapon == WP_TUSKEN_RIFLE )
	{
		if ( ( self->NPC->scriptFlags & SCF_ALT_FIRE ) )
		{
			NPC_BehaviorSet_Sniper( bState );
		}
		else
		{
			Game_NpcBehaviorSetTusken( bState );
		}
		G_CheckCharmed( self );
		return qtrue;
	}
	if ( self->client->ps.weapon == WP_TUSKEN_STAFF )
	{
		Game_NpcBehaviorSetTusken( bState );
		G_CheckCharmed( self );
		return qtrue;
	}
	return qfalse;
}

static inline void Game_NpcUpdateAssassinShield( gentity_t *self )
{
	if ( self->client->NPC_class == CLASS_ASSASSIN_DROID )
	{
		BubbleShield_Update();
	}
}

static inline qboolean Game_NpcRunTrooperBehavior( gentity_t *self, int bState )
{
	if ( NPC_IsTrooper( self ) )
	{
		NPC_BehaviorSet_Trooper( bState );
		return qtrue;
	}
	return qfalse;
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
extern void Boba_FireDecide( void );
extern void NPC_Tusken_Taunt( void );
extern qboolean G_TuskenAttackAnimDamage( gentity_t *self );
extern void NPC_EvasionSaber( void );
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

static inline void Game_BobaFireDecide( void ) { Boba_FireDecide(); }
static inline void Game_TuskenTaunt( void ) { NPC_Tusken_Taunt(); }
static inline qboolean Game_TuskenAttackAnimDamage( gentity_t *self ) { return G_TuskenAttackAnimDamage( self ); }
static inline void Game_NpcEvasionSaber( void ) { NPC_EvasionSaber(); }
static inline qboolean Game_NavDirSafe( gentity_t *self, vec3_t dir, float dist ) { return NAV_DirSafe( self, dir, dist ); }

// ARC-03c Wave 3 hooks (AI_Jedi)
extern qboolean NAV_MoveDirSafe( gentity_t *self, usercmd_t *cmd, float distScale = 1.0f );
extern void RT_FireDecide( void );
extern void RT_JetPackEffect( int duration );

static inline qboolean Game_AllowJediKataAndKick( void ) { return qtrue; }
static inline qboolean Game_NavMoveDirSafe( gentity_t *self, usercmd_t *cmd, float distScale ) { return NAV_MoveDirSafe( self, cmd, distScale ); }
static inline void Game_RTFireDecide( void ) { RT_FireDecide(); }
static inline void Game_RTJetPackEffect( int duration ) { RT_JetPackEffect( duration ); }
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

// ARC-03d Wave 1 hooks (bg_pangles, bg_panimate)
// TODO(ARC-03f): revisit once jo/game/{bg_pmove,wp_saber}.cpp unify.
static inline qboolean Game_KnockdownAllowRollGetup( void ) { return qtrue; }
static inline void Game_SaberActivateTrail( gentity_t *ent, int duration )
{
	if ( ent && ent->client )
	{
		ent->client->ps.SaberActivateTrail( duration );
	}
}
static inline void Game_SaberDeactivateTrail( gentity_t *ent )
{
	if ( ent && ent->client )
	{
		ent->client->ps.SaberDeactivateTrail( 0 );
	}
}

// ARC-03d Wave 2 hooks (g_combat)
extern void NPC_LeaveTroop( gentity_t *actor );
extern void Rancor_DropVictim( gentity_t *self );
extern void Wampa_DropVictim( gentity_t *self );
extern qboolean Wampa_CheckDropVictim( gentity_t *self, qboolean excludeMe );
extern void WP_StopForceHealEffects( gentity_t *self );
extern qboolean Boba_StopKnockdown( gentity_t *self, gentity_t *pusher, const vec3_t pushDir, qboolean forceKnockdown = qfalse );
extern void Boba_DustFallNear( const vec3_t origin, int dustcount );
extern void G_StartRoll( gentity_t *ent, int anim );
extern void PM_CmdForRoll( playerState_t *ps, usercmd_t *pCmd );

static inline void Game_CombatNpcLeaveTroop( gentity_t *self ) { NPC_LeaveTroop( self ); }
static inline void Game_CombatRancorDropVictim( gentity_t *self ) { Rancor_DropVictim( self ); }
static inline void Game_CombatWampaDropVictim( gentity_t *self ) { Wampa_DropVictim( self ); }
static inline qboolean Game_CombatWampaCheckDropVictim( gentity_t *self, qboolean excludeMe ) { return Wampa_CheckDropVictim( self, excludeMe ); }
static inline void Game_CombatStopForceHealEffects( gentity_t *self ) { WP_StopForceHealEffects( self ); }
static inline qboolean Game_CombatBobaStopKnockdown( gentity_t *self, gentity_t *pusher, const vec3_t pushDir ) { return Boba_StopKnockdown( self, pusher, pushDir ); }
static inline void Game_CombatBobaDustFallNear( const vec3_t origin, int dustcount ) { Boba_DustFallNear( origin, dustcount ); }
// TODO(ARC-03f): retire once bg_pmove.cpp unifies.
static inline void Game_StartRoll( gentity_t *ent, int anim ) { G_StartRoll( ent, anim ); }

// ARC-03d Wave 3 hooks (g_active)
static inline qboolean Game_NavUsesNewNavSystem( void ) { return qtrue; }
// TODO(ARC-03f): retire once bg_pmove.cpp unifies.
static inline void Game_CmdForRoll( playerState_t *ps, usercmd_t *pCmd )
{
	PM_CmdForRoll( ps, pCmd );
}

// ARC-03e hooks (Q3_Interface)
extern cvar_t *g_char_skin_head;
extern cvar_t *g_char_skin_torso;
extern cvar_t *g_char_skin_legs;
extern void Rail_LockCenterOfTrack( const char *trackName );
extern void Rail_UnLockCenterOfTrack( const char *trackName );
extern void WP_SetSaberOrigin( gentity_t *self, vec3_t newOrg );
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

static inline void Game_RailLockCenterOfTrack( const char *trackName )
{
	Rail_LockCenterOfTrack( trackName );
}

static inline void Game_RailUnLockCenterOfTrack( const char *trackName )
{
	Rail_UnLockCenterOfTrack( trackName );
}

// TODO(ARC-03f): retire once wp_saber.cpp unifies.
static inline void Game_SetSaberOrigin( gentity_t *self, vec3_t newOrg )
{
	WP_SetSaberOrigin( self, newOrg );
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

#endif // __G_GAME_HOOKS_H__
