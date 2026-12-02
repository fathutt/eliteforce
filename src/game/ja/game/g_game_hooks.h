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

static inline void Game_IcarusFreeEnt( gentity_t *ed )
{
	Df3Game()->FreeEntity( ed );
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

static inline void Game_RunBehaviorScript( gentity_t *self, int bset, const char *bs_name )
{
	Df3Game()->DebugPrint( IGameInterface::WL_VERBOSE, "%s attempting to run bSet %s (%s)\n", self->targetname, GetStringForID( BSETTable, bset ), bs_name );
	Df3Game()->RunScript( self, bs_name );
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

static inline void Game_SaboteurCloak( gentity_t *ent ) { Saboteur_Cloak( ent ); }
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

static inline qboolean Game_IsLockedAnim( int anim )
{
	return PM_LockedAnim( anim );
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

#endif // __G_GAME_HOOKS_H__
