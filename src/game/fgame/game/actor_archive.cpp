/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from actor.cpp/actor_ai.cpp/actor_dialog.cpp (Actor serialization, flags, modes and spawning)

#include "_pch_cpp.h"
#include "actor.h"
#include "behavior.h"
#include "behaviors_general.h"
#include "behaviors_specific.h"
#include "scriptmaster.h"
#include "doors.h"
#include "gibs.h"
#include "misc.h"
#include "specialfx.h"
#include "object.h"
#include "scriptslave.h"
#include "explosion.h"
#include "misc.h"
#include "PlayerStart.h"
#include "characterstate.h"
#include "weaputils.h"
#include "player.h"
#include "armor.h"
#include "groupcoordinator.hpp"
#include <qcommon/gameplaymanager.h>
#include "teammateroster.hpp"
#include "talk.hpp"
#include "equipment.h"

char actor_flag_strings[ ACTOR_FLAG_MAX ][ 32 ] =
   {
	"noiseheard",
	"investigating",
	"deathgib",
	"deathfade",
	"nochatter",
	"inactive",
	"animdone",
	"statedonetimevalid",
	"masterstatedonetimevalid",
	"AIon",
	"lastcanseeenemy",
	"lastcanseeenemynofov",
	"dialogplaying",
	"radiusdialogplaying",
	"allowtalk",
	"damageonceon",
	"damageoncedamaged",
	"bounceoff",
	"notifiyothersatdeath",
	"hasthing1",
	"hasthing2",
	"hasthing3",
	"hasthing4",
	"lastattackhit",
	"started",
	"allowhangback",
	"usegravity",
	"spawnfailed",
	"fadingout",
	"deathshrink",
	"deathsink",
	"staysolid",
	"stunned",
	"allowfall",
	"finished",
	"inlimbo",
	"canwalkonothers",
	"pushable",
	"lasttrytalk",	
	"targetable",
	"immortal",
	"turninghead",
	"movingeyes",
	"diecompletely",
	"bleedafterdeath",
	"ignorestuckwarning",
	"ignoreoffgroundwarning",
	"allowedtokill",
	"touchtriggers",
	"ignorewater",
	"neverignoresounds",
	"simplepathfinding",
	"havemoved",
	"nopainsounds",
	"updatebosshealth",
	"ignorepainfromactors",
	"damageallowed",
	"atcovernode",
	"waitfornewenemy",
	"takedamage",
	"usedamageskins",
	"captured",
	"turretmode",
	"incominghitscan",
	"respondingtohitscan",
	"meleehitworld",
	"torsoanimdone",
	"weaponready",
	"disabled",
	"inalcove",
   "inconeoffire",
   "inplayerconeoffire",
   "playerincallvolume",
   "incallvolume",
   "outoftorsorange",
   "ducked",
   "prone",
   "shouldblink",
   "crippled",
   "retreating",
   "hidden",
   "followinginformation",
   "displayingfailureFX",
   "groupmemberinjured",
   "canhealother",
   "strictlyfollowpath",
   "postureanimdone",
   "attackingenemy",
   "updatehatebasedonattackers",
   "lastcanseeplayer",
   "lastcanseeplayernofov",   
   "meleeallowed",
   "playingdialoganim",
   "usinghud",
   "forcelifebar",
   "updateactionlevel",
   "canchangeanim",
   "usefollowrangefornodes",
   "immediateactivate",
   "cannotdisintegrate",
   "cannotuse",
   "cannotfreeze"


   };

char actor_notify_strings[ ACTOR_FLAG_MAX ][ 32 ] =
   {
   "on_damage",
   "on_killed",
   "on_spottedenemy"
   };


//
// Name:        SetImmortal()
// Parameters:  Event *ev
// Description: Sets the ACTOR_FLAG_IMMORTAL
//
void Actor::SetImmortal ( Event *ev )
   {
	qboolean isImmortal = true;

	if ( ev->NumArgs() > 0 )
		isImmortal = ev->GetBoolean( 1 );
	
	SetActorFlag( ACTOR_FLAG_IMMORTAL, isImmortal );
	}


//
// Name:        SetTargetType()
// Parameters:  Event *ev
// Description: Sets targetType -- Needs to be removed
//
void Actor::SetTargetType ( Event *ev )
	{
	targetType = (targetType_t)ev->GetInteger( 1 );
	}


//
// Name:        SetTakeDamage()
// Parameters:  Event *ev
// Description: Sets the ACTOR_FLAG_TAKE_DAMAGE
//
void Actor::SetTakeDamage ( Event *ev )
	{
	qboolean damage = true;

	if ( ev->NumArgs() > 0 )
		damage = ev->GetBoolean( 1 );

	SetActorFlag( ACTOR_FLAG_TAKE_DAMAGE, damage );
	}


//
// Name:        SetValidTarget()
// Parameters:  Event *ev
// Description: Sets validTarget Boolean -- Needs to go away, I believe
//              We should find a better way to do this
//
void Actor::SetValidTarget ( Event *ev )
	{
   Event *flagEvent;
   qboolean valid;
   
   valid = ev->GetBoolean( 1 );

   flagEvent = new Event(EV_EntityFlags);

   if( valid )
      flagEvent->AddString( "-notarget" );
   else
      flagEvent->AddString( "+notarget" );

   ProcessEvent(flagEvent);
   
	}


//
// Name:        SetEnemyType()
// Parameters:  Event *ev
// Description: Sets our enemytype
//
void Actor::SetEnemyType (	Event *ev )
	{
	enemytype = ev->GetString( 1 );
	}


//
// Name:        SetWeaponReady()
// Parameters:  Event *ev
// Description: Sets the ACTOR_FLAG_WEAPON_READY
//
void Actor::SetWeaponReady ( Event *ev	)
	{
	SetActorFlag( ACTOR_FLAG_WEAPON_READY , ev->GetBoolean( 1 ) );
	}
//===================================================================================
// Archive Functions
//===================================================================================

//
// Name:        Archive()
// Parameters:  Archiver &arc
// Description: Archives the Actor Data
//
void Actor::Archive( Archiver &arc )
{
	str temp_state_name;
	str temp_global_state_name;
	str temp_last_state_name;
	str temp_master_state_name;
	str temp_last_master_state_name;
	qboolean behavior_bool;
	qboolean hBehavior_bool;
	qboolean eBehavior_bool;
	qboolean tBehavior_bool;
	int num;
	StateVar *stateVar;
	threadlist_t* threadListEntry;
	int i;


	Sentient::Archive( arc );

	arc.ArchiveSafePointer( &forcedEnemy );
	arc.ArchiveString( &newanim );
	arc.ArchiveInteger( &newanimnum );
	arc.ArchiveInteger( &animnum );
	arc.ArchiveString( &animname );
	arc.ArchiveEventPointer( &newanimevent );
	arc.ArchiveString( &last_anim_event_name );

	arc.ArchiveString( &newTorsoAnim );
	arc.ArchiveInteger( &newTorsoAnimNum );
	arc.ArchiveString( &TorsoAnimName );
	arc.ArchiveEventPointer( &newTorsoAnimEvent );
	arc.ArchiveString( &last_torso_anim_event_name );

	arc.ArchiveFloat( &absoluteMin );
	arc.ArchiveFloat( &absoluteMax );
	arc.ArchiveFloat( &preferredMin );
	arc.ArchiveFloat( &preferredMax );	
	arc.ArchiveFloat( &activationDelay );
	arc.ArchiveFloat( &activationStart );

	ArchiveEnum( actortype, actortype_t );
	ArchiveEnum( targetType, targetType_t );
	arc.ArchiveBoolean( &validTarget );
	arc.ArchiveBool( &_checkedChance );
	arc.ArchiveBool( &_levelAIOff );
	arc.ArchiveFloat( &bounce_off_velocity );

	
	if ( arc.Saving() )
	{
		if ( behavior )
		{
			behavior_bool = true;
			arc.ArchiveBoolean( &behavior_bool );
			arc.ArchiveObject( behavior );
		}
		else
		{
			behavior_bool = false;
			arc.ArchiveBoolean( &behavior_bool );
		}

		if ( headBehavior )
		{
			hBehavior_bool = true;
			arc.ArchiveBoolean( &hBehavior_bool );
			arc.ArchiveObject( headBehavior );			
		}
		else
		{
			hBehavior_bool = false;
			arc.ArchiveBoolean( &hBehavior_bool );			
		}		

		if ( eyeBehavior )
		{
			eBehavior_bool = true;
			arc.ArchiveBoolean( &eBehavior_bool );
			arc.ArchiveObject( eyeBehavior );
		}
		else
		{
			eBehavior_bool = false;
			arc.ArchiveBoolean( &eBehavior_bool );			
		}		

		if ( torsoBehavior )
		{
			tBehavior_bool = true;
			arc.ArchiveBoolean( &tBehavior_bool );
			arc.ArchiveObject( torsoBehavior );
		}
		else
		{
			tBehavior_bool = false;
			arc.ArchiveBoolean( &tBehavior_bool );			
		}		
	}
	else
	{
		arc.ArchiveBoolean( &behavior_bool );

		if ( behavior_bool )
		{
			behavior = ( Behavior * )arc.ReadObject();
			currentBehavior = behavior->getClassname();
			behaviorFailureReason = behavior->GetFailureReason();
		}
		else
		{
			behavior = NULL;
			currentBehavior = "";
			behaviorFailureReason = "";
		}

		arc.ArchiveBoolean( &hBehavior_bool );

		if ( hBehavior_bool )
		{
			headBehavior = ( Behavior * )arc.ReadObject();
			currentHeadBehavior = headBehavior->getClassname();
		}
		else
		{
			headBehavior = NULL;
			currentHeadBehavior = "";
		}

		arc.ArchiveBoolean( &eBehavior_bool );

		if ( eBehavior_bool )
		{
			eyeBehavior = ( Behavior * )arc.ReadObject();
			currentEyeBehavior = eyeBehavior->getClassname();
		}
		else
		{
			eyeBehavior = NULL;
			currentEyeBehavior = "";
		}

		arc.ArchiveBoolean( &tBehavior_bool );

		if ( tBehavior_bool )
		{
			torsoBehavior = ( Behavior * )arc.ReadObject();
			currentTorsoBehavior = torsoBehavior->getClassname();
		}
		else
		{
			torsoBehavior = NULL;
			currentTorsoBehavior = "";
		}
	}

	ArchiveEnum( behaviorCode, BehaviorReturnCode_t );
	ArchiveEnum( headBehaviorCode, BehaviorReturnCode_t );
	ArchiveEnum( eyeBehaviorCode, BehaviorReturnCode_t );
	ArchiveEnum( torsoBehaviorCode, BehaviorReturnCode_t );

	arc.ArchiveBoolean( &haveThrowObject );

	arc.ArchiveString( &animset );

	arc.ArchiveUnsigned( &actor_flags1 );
	arc.ArchiveUnsigned( &actor_flags2 );
	arc.ArchiveUnsigned( &actor_flags3 );
	arc.ArchiveUnsigned( &actor_flags4 );
	arc.ArchiveUnsigned( &notify_flags1 );
	arc.ArchiveUnsigned( &state_flags );

	arc.ArchiveFloat ( &chattime );
	arc.ArchiveFloat ( &nextsoundtime );
	arc.ArchiveFloat ( &_nextCheckForEnemyPath );
	arc.ArchiveBool  ( &_havePathToEnemy );
	arc.ArchiveFloat ( &_nextPathDistanceToFollowTargetCheck );

	arc.ArchiveFloat( &_nextPlayPainSoundTime );
	arc.ArchiveFloat( &_playPainSoundInterval );

	// Save dialog stuff

	ArchiveEnum( DialogMode, DialogMode_t );
	arc.ArchiveFloat ( &radiusDialogRange );

	if ( arc.Saving() )
	{
		DialogNode_t *dialog_node;
		byte more;
		str alias_name;
		str parm;
		int current_parm;

		dialog_node = dialog_list;

		while( dialog_node )
		{
			more = true;
			arc.ArchiveByte( &more );

			alias_name = dialog_node->alias_name;

			arc.ArchiveString( &alias_name );
			arc.ArchiveInteger( &dialog_node->random_flag );
			arc.ArchiveInteger( &dialog_node->number_of_parms );
			arc.ArchiveFloat( &dialog_node->random_percent );
			ArchiveEnum( dialog_node->dType , DialogType_t );

			for( current_parm = 0 ; current_parm < dialog_node->number_of_parms ; current_parm++ )
			{
				arc.ArchiveByte( &dialog_node->parms[ current_parm ].type );

				parm = dialog_node->parms[ current_parm ].parm;

				arc.ArchiveString( &parm );

				parm = dialog_node->parms[ current_parm ].parm2;

				arc.ArchiveString( &parm );
			}

			dialog_node = dialog_node->next;
		}

		more = false;
		arc.ArchiveByte( &more );
	}
	else
	{
		byte more;
		DialogNode_t *new_dialog_node;
		DialogNode_t *current_dialog_node = NULL;
		str alias_name;
		str parm;
		int current_parm;

		arc.ArchiveByte( &more );

		while( more )
		{
			new_dialog_node = NewDialogNode();

			if ( current_dialog_node )
				current_dialog_node->next = new_dialog_node;
			else
				dialog_list = new_dialog_node;

			current_dialog_node = new_dialog_node;
			new_dialog_node->next = NULL;

			arc.ArchiveString( &alias_name );
			Q_strncpyz( new_dialog_node->alias_name, alias_name.c_str(), sizeof( new_dialog_node->alias_name ) );

			arc.ArchiveInteger( &new_dialog_node->random_flag );
			arc.ArchiveInteger( &new_dialog_node->number_of_parms );
			arc.ArchiveFloat( &new_dialog_node->random_percent );
			ArchiveEnum( new_dialog_node->dType , DialogType_t );

			for( current_parm = 0 ; current_parm < new_dialog_node->number_of_parms ; current_parm++ )
			{
				arc.ArchiveByte( &new_dialog_node->parms[ current_parm ].type );

				arc.ArchiveString( &parm );
				Q_strncpyz( new_dialog_node->parms[ current_parm ].parm, parm.c_str(), sizeof( new_dialog_node->parms[ current_parm ].parm ) );

				arc.ArchiveString( &parm );
				Q_strncpyz( new_dialog_node->parms[ current_parm ].parm2, parm.c_str(), sizeof( new_dialog_node->parms[ current_parm ].parm2 ) );
			}

			arc.ArchiveByte( &more );
		}
	}


	arc.ArchiveString( &_branchDialogName );
	arc.ArchiveFloat( &dialog_done_time );
	arc.ArchiveString( &dialog_state_name );
	arc.ArchiveString( &dialog_old_state_name );
	arc.ArchiveBool( &_ignoreNextContext );
	arc.ArchiveString( &_nextContextToIgnore );
	arc.ArchiveFloat( &_nextContextTime );
	arc.ArchiveFloat(&_contextInterval);
	
	arc.ArchiveSafePointer( &scriptthread );

	arc.ArchiveString( &kill_thread );
	arc.ArchiveString( &escape_thread );
	arc.ArchiveString( &captured_thread );
	arc.ArchiveString( &activate_thread );
	arc.ArchiveString( &onuse_thread_name );
	arc.ArchiveString( &ondamage_thread );
	arc.ArchiveString( &alert_thread );
	arc.ArchiveString( &idle_thread );
	
	arc.ArchiveFloat( &pain_threshold );
	arc.ArchiveFloat( &next_drown_time );
	arc.ArchiveFloat( &air_finished );
	arc.ArchiveInteger( &pain_type );
	arc.ArchiveVector( &pain_angles );
	arc.ArchiveInteger( &bullet_hits );
	arc.ArchiveFloat( &next_pain_time );
	arc.ArchiveFloat( &min_pain_time );
	arc.ArchiveFloat( &next_forced_pain_time );
	arc.ArchiveFloat( &max_pain_time );
	arc.ArchiveString( &_deathEffect );

	if ( arc.Saving() )
	{
		arc.ArchiveString( &statemap_name );
		arc.ArchiveString( &masterstatemap_name );

		if ( currentState )
			temp_state_name = currentState->getName();

		if ( globalState )
			temp_global_state_name = globalState->getName();

		if ( lastState )
			temp_last_state_name = lastState->getName();

		if ( currentMasterState )
			temp_master_state_name = currentMasterState->getName();

		if ( lastMasterState )
			temp_last_master_state_name = lastMasterState->getName();

		arc.ArchiveString( &temp_state_name );
		arc.ArchiveString( &temp_global_state_name );
		arc.ArchiveString( &temp_last_state_name );
		arc.ArchiveString( &temp_master_state_name );
		arc.ArchiveString( &temp_last_master_state_name );
	}
	else
	{
		arc.ArchiveString( &statemap_name );		
		arc.ArchiveString( &masterstatemap_name );

		if ( statemap_name.length() )
		{
			Event *event;

			event = new Event( EV_Actor_Statemap );
			event->AddString( statemap_name.c_str() );
			event->AddString( "" );
			event->AddInteger( 1 );
			ProcessEvent( event );
		}

		arc.ArchiveString( &temp_state_name );
		arc.ArchiveString( &temp_global_state_name );
		arc.ArchiveString( &temp_last_state_name );

		if ( statemap )
		{
			currentState = statemap->FindState( temp_state_name.c_str() );
			globalState = statemap->FindGlobalState( temp_global_state_name.c_str() );
			lastState = statemap->FindState( temp_last_state_name.c_str() );
		}	
		

		if ( masterstatemap_name.length() )
		{
			Event *event;

			event = new Event( EV_Actor_MasterStateMap );
			event->AddString( masterstatemap_name.c_str() );
			event->AddString( "" );
			event->AddInteger( 1 );
			ProcessEvent ( event );
		}

		arc.ArchiveString( &temp_master_state_name );		
		arc.ArchiveString( &temp_last_master_state_name );

		if ( masterstatemap )
			{
			currentMasterState = masterstatemap->FindState( temp_master_state_name.c_str() );
			lastMasterState = masterstatemap->FindState( temp_last_master_state_name.c_str() );
			}
	}

	arc.ArchiveFloat( &state_time );
	arc.ArchiveFloat( &masterstate_time );
	arc.ArchiveInteger( &times_done );
	arc.ArchiveInteger( &masterstate_times_done );
	arc.ArchiveFloat( &state_done_time );
	arc.ArchiveFloat( &masterstate_done_time );

	arc.ArchiveFloat( &last_time_active );
	ArchiveEnum( showStates, stateDebugType_t );
	ArchiveEnum( talkMode, talkModeStates_t );
	arc.ArchiveBool( &useConvAnims );

	// Don't save these
	//static Condition<Actor>	Conditions[];
	//Container<Conditional *>	conditionals;	
	//Container<Conditional *>	master_conditionals;

	arc.ArchiveString( &fuzzyengine_name );
	arc.ArchiveBoolean( &fuzzyEngine_active );

	if ( arc.Loading() )
	{
		if ( fuzzyengine_name.length() )
		{
			Event *event;

			event = new Event ( EV_Actor_FuzzyEngine );
			event->AddString( fuzzyengine_name.c_str() );
			ProcessEvent ( event );
		}
	}

	// Don't save
	//Container<Conditional *>	 fuzzy_conditionals;

	arc.ArchiveFloat( &maxEyeYawAngle );
	arc.ArchiveFloat( &minEyeYawAngle );
	arc.ArchiveFloat( &maxEyePitchAngle );
	arc.ArchiveFloat( &minEyePitchAngle );

	arc.ArchiveInteger( &saved_mode );

	if ( arc.Saving() )
	{
		if ( saved_behavior )
		{
			behavior_bool = true;
			arc.ArchiveBoolean( &behavior_bool );
			arc.ArchiveObject( saved_behavior );
		}
		else
		{
			behavior_bool = false;
			arc.ArchiveBoolean( &behavior_bool );
		}

		if ( saved_headBehavior )
		{
			hBehavior_bool = true;
			arc.ArchiveBoolean( &hBehavior_bool );
			arc.ArchiveObject( saved_headBehavior );
		}
		else
		{
			hBehavior_bool = false;
			arc.ArchiveBoolean( &hBehavior_bool );
		}
		
		if ( saved_eyeBehavior )
		{
			eBehavior_bool = true;
			arc.ArchiveBoolean( &eBehavior_bool );
			arc.ArchiveObject( saved_eyeBehavior );
		}
		else
		{
			eBehavior_bool = false;
			arc.ArchiveBoolean( &eBehavior_bool );
		}

		if ( saved_torsoBehavior )
		{
			tBehavior_bool = true;
			arc.ArchiveBoolean( &tBehavior_bool );
			arc.ArchiveObject( saved_torsoBehavior );
		}
		else
		{
			tBehavior_bool = false;
			arc.ArchiveBoolean( &tBehavior_bool );
		}
	}
   else
	{
		arc.ArchiveBoolean( &behavior_bool );

		if ( behavior_bool )
			saved_behavior = ( Behavior * )arc.ReadObject();
		else
			saved_behavior = NULL;

		arc.ArchiveBoolean( &hBehavior_bool );

		if ( hBehavior_bool )
			saved_headBehavior = ( Behavior * )arc.ReadObject();
		else
			saved_headBehavior = NULL;

		arc.ArchiveBoolean( &eBehavior_bool );

		if ( eBehavior_bool )
			saved_eyeBehavior = ( Behavior * )arc.ReadObject();
		else
			saved_eyeBehavior = NULL;

		arc.ArchiveBoolean( &tBehavior_bool );

		if ( tBehavior_bool )
			saved_torsoBehavior = ( Behavior * )arc.ReadObject();
		else
			saved_torsoBehavior = NULL;
	}

	arc.ArchiveSafePointer( &saved_scriptthread );
	arc.ArchiveSafePointer( &saved_actorthread );
	arc.ArchiveString( &saved_anim_name );
	arc.ArchiveString( &saved_state_name );
	arc.ArchiveString( &saved_anim_event_name );

	arc.ArchiveString( &part_name );

	{
		part_t part;
		int current_part;
		int number_of_parts;
		part_t *part_ptr;

		if ( arc.Saving() )
		{
			number_of_parts = parts.NumObjects();
		}
		else
		{
			parts.ClearObjectList();
		}

		arc.ArchiveInteger( &number_of_parts );

		if ( arc.Loading() )
			parts.Resize( number_of_parts );

		for( current_part = 1; current_part <= number_of_parts ; current_part++ )
		{
			if ( arc.Saving() )
			{
				part = parts.ObjectAt( current_part );
				part_ptr = &part;
			}
			else
			{
				parts.AddObject( part );
				part_ptr = parts.AddressOfObjectAt( current_part );
			}

			arc.ArchiveSafePointer( &part_ptr->ent );
			arc.ArchiveUnsigned( &part_ptr->state_flags );
		}
	}

	arc.ArchiveSafePointer( &incoming_proj );
	arc.ArchiveFloat( &incoming_time );
	arc.ArchiveBoolean( &incoming_bullet );

	arc.ArchiveString( &name );
	arc.ArchiveFloat( &max_inactive_time );

	arc.ArchiveVector( &eyeoffset );
	arc.ArchiveFloat( &last_jump_time );

	arc.ArchiveString( &enemytype );

	arc.ArchiveFloat( &actorrange_time );
	arc.ArchiveFloat( &last_height );
	arc.ArchiveSafePointer( &last_ent );

	arc.ArchiveFloat( &canseeenemy_time );
	arc.ArchiveFloat( &canseeplayer_time );
	arc.ArchiveInteger( &stage );
	arc.ArchiveInteger( &num_of_spawns );
	arc.ArchiveSafePointer( &spawnparent );
	arc.ArchiveVector( &last_attack_pos );
	arc.ArchiveVector( &last_attack_enemy_pos );
	arc.ArchiveSafePointer( &last_attack_entity_hit );
	arc.ArchiveVector( &last_attack_entity_hit_pos );
	arc.ArchiveInteger( &mode );
	arc.ArchiveVector( &last_known_enemy_pos );
	arc.ArchiveVector( &last_known_player_pos );

	arc.ArchiveFloat( &feet_width );
	arc.ArchiveVector( &last_origin );

	arc.ArchiveFloat( &next_find_enemy_time );
	arc.ArchiveFloat( &minimum_melee_height );
	arc.ArchiveFloat( &damage_angles );

	arc.ArchiveFloat( &real_head_pitch );
	arc.ArchiveFloat( &next_pain_sound_time );
	arc.ArchiveFloat( &last_ground_z );

	arc.ArchiveString( &emotion );
	arc.ArchiveFloat( &next_blink_time );

	arc.ArchiveFloat( &actor_to_actor_damage_modifier );

	arc.ArchiveFloat( &last_used_time );

	arc.ArchiveFloat( &hitscan_response_chance );
	arc.ArchiveInteger( &shotsFired );
	arc.ArchiveInteger( &ondamage_threshold );
	arc.ArchiveFloat( &timeBetweenSleepChecks );

	arc.ArchiveInteger ( &saved_bone_hit );

	arc.ArchiveSafePointer( &_controller );
	ArchiveEnum( _controlType, Actor::ActorControlType );

	// Save out currentHelperNode

	arc.ArchiveSafePointer( &currentHelperNode.node );
	arc.ArchiveInteger( &currentHelperNode.mask );
	arc.ArchiveInteger( &currentHelperNode.nodeID );

	arc.ArchiveSafePointer( &ignoreHelperNode.node );
	arc.ArchiveInteger( &ignoreHelperNode.mask );
	arc.ArchiveInteger( &ignoreHelperNode.nodeID );

	// Save out followTarget

	arc.ArchiveSafePointer( &followTarget.currentFollowTarget );
	arc.ArchiveSafePointer( &followTarget.specifiedFollowTarget );
	arc.ArchiveFloat( &followTarget.maxRangeIdle );
	arc.ArchiveFloat( &followTarget.minRangeIdle );
	arc.ArchiveFloat( &followTarget.maxRangeCombat );
	arc.ArchiveFloat( &followTarget.minRangeCombat );

	arc.ArchiveInteger( &_steeringDirectionPreference );

	if ( arc.Saving() )
	{
		num = stateVarList.NumObjects();

		arc.ArchiveInteger( &num );

		for( i = 1 ; i <= num ; i++ )
		{
			stateVar = stateVarList.ObjectAt( i );

			arc.ArchiveString( &stateVar->varName );
			arc.ArchiveString( &stateVar->varValue );
			arc.ArchiveFloat( &stateVar->varTime );
		}
	}
	else
	{
		arc.ArchiveInteger( &num );

		for( i = 1 ; i <= num ; i++ )
		{
			stateVar = new StateVar;
			stateVarList.AddObject( stateVar );

			arc.ArchiveString( &stateVar->varName );
			arc.ArchiveString( &stateVar->varValue );
			arc.ArchiveFloat( &stateVar->varTime );
		}
	}

	
	if ( arc.Saving() )
	{
		num = threadList.NumObjects();

		arc.ArchiveInteger( &num );

		for( i = 1 ; i <= num ; i++ )
		{
			threadListEntry = threadList.ObjectAt( i );

			arc.ArchiveString( &threadListEntry->threadType );
			arc.ArchiveString( &threadListEntry->threadName );
		}
	}
	else
	{
		arc.ArchiveInteger( &num );

		for ( i = 1; i <= num; i++ )
		{
			threadListEntry = new threadlist_t;
			threadList.AddObject( threadListEntry );

			arc.ArchiveString( &threadListEntry->threadType );
			arc.ArchiveString( &threadListEntry->threadName );			
		}
	}

	arc.ArchiveSafePointer( &trigger );

	arc.ArchiveString( &command );

	arc.ArchiveString( &idle_state_name );
	arc.ArchiveString( &master_idle_state_name );
	arc.ArchiveString( &global_state_name );

	arc.ArchiveFloat( &next_player_near );

	arc.ArchiveSafePointer( &pickup_ent );

	arc.ArchiveFloat( &stunned_end_time );

	spawn_items.Archive( arc );
	arc.ArchiveFloat( &spawn_chance );

	arc.ArchiveString( &bounce_off_effect );

	can_be_finsihed_by_mods.Archive( arc );

	arc.ArchiveFloat( &max_boss_health );

	arc.ArchiveBoolean( &haveAttached );

	arc.ArchiveFloat( &currentSplineTime );
	arc.ArchiveFloat( &_dialogMorphMult );
	ArchiveEnum( _useWeaponDamage, weaponhand_t );
	arc.ArchiveFloat( &_nextCheckForWorkNodeTime );
	arc.ArchiveFloat( &_nextCheckForHibernateNodeTime );

	arc.ArchiveFloat( &minLeadFactor );
	arc.ArchiveFloat( &maxLeadFactor );

	//arc.ArchiveInteger( &groupnumber );

	// Handle the Archiving of our helper classes

	// Archiving thinkStrategy is a little more complex than normal because thinkStrategy can point to multiple types
	//   of child classes and when we read it in we need to make sure to have the correct one

	if ( arc.Saving() )
	{
		bool simplifiedThink;

		if ( thinkStrategy->isSimple() )
			simplifiedThink = true;
		else
			simplifiedThink = false;

		arc.ArchiveBool( &simplifiedThink );

		thinkStrategy->DoArchive     ( arc );
	}
	else
	{
		bool simplifiedThink;

		arc.ArchiveBool( &simplifiedThink );

		if ( simplifiedThink )
		{
			delete thinkStrategy;
			thinkStrategy = new SimplifiedThink( (Actor *)this );
		}

		thinkStrategy->DoArchive     ( arc );
	}

	gameComponent->DoArchive     ( arc , this );
	sensoryPerception->DoArchive ( arc , this );
	strategos->DoArchive         ( arc , this );
	enemyManager->DoArchive      ( arc , this );
	packageManager->DoArchive    ( arc , this );
	movementSubsystem->DoArchive ( arc , this );
	personality->DoArchive       ( arc , this );
	combatSubsystem->DoArchive   ( arc , this );
	headWatcher->DoArchive       ( arc , this );
	postureController->DoArchive ( arc , this );

	arc.ArchiveFloat( &lastPathCheck_Work );
	arc.ArchiveFloat( &lastPathCheck_Flee );
	arc.ArchiveFloat( &lastPathCheck_Patrol );
	arc.ArchiveBoolean( &testing );

	if ( isThinkOn() )
		Wakeup();
	else
		Sleep();
}




void Actor::SetAggressiveness( Event *ev )
   {
   personality->SetAggressiveness( ev->GetFloat( 1 ) );
   }

void Actor::SetGroupNumber( Event *ev )
	{
	//This is here for legacy.  In the future we need to 
	//move all group set up to the group coordinator alone
	//however, currently, we have a large number of scripts
	//that are assigning actors groups in this manner
	AddToGroup( ev->GetInteger( 1 ) );
	}

void Actor::SetTalkiness( Event *ev )
   {
   personality->SetTalkiness( ev->GetFloat( 1 ) );
   }

void Actor::SetTendency( Event *ev )
   {
   personality->SetTendency( ev->GetString( 1 ) , ev->GetFloat( 2 ) );
   }

//--------------------------------------------------------------
// Name:		ActorTypeStringToInt()
// Class:		Actor
//
// Description:	Returns an Actor Type ID based on the string passed in
//
// Parameters:	const str &type
//
// Returns:		unsigned int
//--------------------------------------------------------------
unsigned int Actor::ActorTypeStringToInt( const str &type )
{
	unsigned int retValue = 99999;
	
	if ( type ==  "inanimate" ) 
		retValue = IS_INANIMATE;	
	else if ( type == "monster" ) 
		retValue = IS_MONSTER;
	else if ( type == "enemy" ) 		
		retValue = IS_ENEMY;
	else if ( type == "civilian" ) 
		retValue = IS_CIVILIAN;
	else if ( type == "friend" ) 
		retValue = IS_FRIEND;
	else if ( type == "animal" ) 
		retValue = IS_ANIMAL;
	else if ( type == "teammate" ) 
      retValue = IS_TEAMMATE;

	  
	assert ( retValue != 99999 );
	return retValue;
}

void Actor::SetGroupDeathThread( Event *ev )
{
	groupcoordinator->SetGroupDeathThread( ev->GetString( 1 ) , GetGroupID() );
}

void Actor::SetIgnoreWatchTarget( bool ignore )
{
	headWatcher->SetIgnoreWatchTarget( ignore );
}

//***********************************************************************************************
//
// Mode functions
//
//***********************************************************************************************


qboolean Actor::ModeAllowed( int new_mode )
	{
	if ( deadflag && ( actortype != IS_INANIMATE ) )
		return false;

	if ( ( new_mode == ACTOR_MODE_SCRIPT ) || ( new_mode == ACTOR_MODE_IDLE ) )
		{
		if ( ( mode == ACTOR_MODE_AI ) || ( mode == ACTOR_MODE_TALK ) )
			return false;
		}
	else if ( new_mode == ACTOR_MODE_TALK )
		{
		//Check if we're already speaking
		if ( GetActorFlag( ACTOR_FLAG_DIALOG_PLAYING ) )
			return false;

		if ( /*( mode == ACTOR_MODE_AI ) ||*/ ( mode == ACTOR_MODE_TALK ) || ( actortype == IS_ENEMY ) || !GetActorFlag( ACTOR_FLAG_ALLOW_TALK ) ||
			  !dialog_list || level.cinematic )
			return false;
		}

	return true;
	}

void Actor::StartMode( int new_mode )
	{
	if ( new_mode == ACTOR_MODE_TALK )
		{
		SaveMode();
		CancelEventsOfType( EV_Actor_EndBehavior );
		CancelEventsOfType( EV_Actor_EndHeadBehavior );
		CancelEventsOfType( EV_Actor_EndEyeBehavior );
		CancelEventsOfType( EV_Actor_EndTorsoBehavior );
		RemoveAnimDoneEvent();
		}

	mode = new_mode;
	}

void Actor::EndMode( void )
	{
	str currentanim;

	if ( mode == ACTOR_MODE_AI )
		{
		if ( GetActorFlag( ACTOR_FLAG_UPDATE_BOSS_HEALTH ) && max_boss_health )
			{
			char bosshealth_string[20];
			snprintf( bosshealth_string, sizeof( bosshealth_string ), "%.5f", 0.0 );
			gi.cvar_set( "bosshealth", bosshealth_string );
			}

		mode = ACTOR_MODE_IDLE;
		ProcessEvent( EV_Actor_Idle );

		if ( currentState )
			{
			currentanim = currentState->getLegAnim( *this, &conditionals );

			if ( currentanim.length() && ( currentanim != animname ) )
				SetAnim( currentanim, EV_Anim_Done );							
			}

		enemyManager->ClearCurrentEnemy();
		}
	else if ( mode == ACTOR_MODE_TALK )
		{
		next_player_near = level.time + 5.0f;
		RestoreMode();
		}
	}

void Actor::SaveMode( void )
	{
	if ( mode == ACTOR_MODE_IDLE )
		{
		saved_mode       = ACTOR_MODE_IDLE;

		if ( currentState )
			saved_state_name = currentState->getName();
		else
			saved_state_name = "";
		}
	else if ( mode == ACTOR_MODE_AI )
		{
		saved_mode = ACTOR_MODE_AI;

		if ( currentState )
			saved_state_name = currentState->getName();
		else
			saved_state_name = "";
			
		}
	else if ( mode == ACTOR_MODE_SCRIPT )
		{
		saved_mode            = ACTOR_MODE_SCRIPT;
		saved_behavior        = behavior;
		saved_headBehavior    = headBehavior;
		saved_eyeBehavior     = eyeBehavior;
		saved_torsoBehavior   = torsoBehavior;
		saved_scriptthread    = scriptthread;		
		saved_anim_name       = animname;
		saved_anim_event_name = last_anim_event_name;

		//Reset Eyes and Head if they're f'd up.
		if(headBehavior)
			headBehavior->End(*this);
		
		if(eyeBehavior)
			eyeBehavior->End(*this);

		if(torsoBehavior)
			torsoBehavior->End(*this);

		behavior      = NULL;
		headBehavior  = NULL;
		eyeBehavior   = NULL;
		torsoBehavior = NULL;
		scriptthread  = NULL;		
		}
	else
		{
		gi.WDPrintf( "Can't saved specified mode: %d\n", mode );
		}
	}

void Actor::RestoreMode( void )
	{
	Event *idle_event;

	if ( saved_mode == ACTOR_MODE_IDLE )
		{
		mode = ACTOR_MODE_IDLE;

		idle_event = new Event( EV_Actor_Idle );
		idle_event->AddString( saved_state_name );
		ProcessEvent( idle_event );		
		}
	if ( saved_mode == ACTOR_MODE_AI )
		{
		mode = ACTOR_MODE_AI;

		SetState( saved_state_name );
		}
	else if ( saved_mode == ACTOR_MODE_SCRIPT )
		{
		StartMode( ACTOR_MODE_SCRIPT );

		behavior     = saved_behavior;
		headBehavior = saved_headBehavior;
		eyeBehavior  = saved_eyeBehavior;
		torsoBehavior = saved_torsoBehavior;
		scriptthread = saved_scriptthread;
		
		if ( saved_behavior )
			currentBehavior = saved_behavior->getClassname();
		else
			currentBehavior = "";
/*
		if ( saved_headBehavior )
			currentHeadBehavior = saved_headBehavior->getClassname();
		else
			currentHeadBehavior = "";
		
		if ( saved_eyeBehavior )
			currentEyeBehavior = saved_eyeBehavior->getClassname();
		else
			currentEyeBehavior = "";
*/
		if ( saved_torsoBehavior )
			currentTorsoBehavior = saved_torsoBehavior->getClassname();
		else
			currentTorsoBehavior = "";

		if ( saved_anim_event_name.length() )
			{
			Event *event = new Event( saved_anim_event_name.c_str() );
			SetAnim( saved_anim_name, event );
			}
		else
			SetAnim( saved_anim_name );
		}
	else
		{
		gi.WDPrintf( "Can't restore specified mode: %d\n", saved_mode );
		}

	saved_mode = ACTOR_MODE_NONE;
	}

void Actor::SetTargetable( Event *ev )
	{
	qboolean targetable;

	targetable = ev->GetBoolean( 1 );

	SetActorFlag( ACTOR_FLAG_TARGETABLE, targetable );
	}

qboolean Actor::CanTarget( void ) const
	{
	return GetActorFlag( ACTOR_FLAG_TARGETABLE );
	}

void Actor::SetSpawnChance( Event *ev )
	{
	spawn_chance = ev->GetFloat( 1 );
	}

void Actor::AddSpawnItem( Event *ev )
	{
	str spawn_item_name;

	spawn_item_name = ev->GetString( 1 );

	spawn_items.AddObject( spawn_item_name );
	}

void Actor::ClearSpawnItems( Event * )
	{
	spawn_items.ClearObjectList();
	}

void Actor::SpawnItems( void )
	{
	int number_of_spawn_items;
	int i;
	qboolean spawn_random = false;
	str spawn_item_name;

	if ( spawn_chance == 0.0f ) return ;

	number_of_spawn_items = spawn_items.NumObjects();

	// Spawn in all of the items in the spawn_item list

	if ( (number_of_spawn_items) && (G_Random( 100.0f) < spawn_chance) )
		{
		for( i = 1 ; i <= number_of_spawn_items ; i++ )
			{
			spawn_item_name = spawn_items.ObjectAt( i );

			if ( spawn_item_name == "random" )
				spawn_random = true;
			else
				SpawnItem( spawn_item_name );
			}
		}
	else
		{
		spawn_random = true;
		}

	// See if we should spawn a random item

	if ( spawn_random )
		{
		(void)G_Random( 100.0f );
		}
	}

void Actor::SpawnItem( const str &spawn_item_name )
	{
	SpawnArgs      args;
	Entity *ent;
	Item *item;


	args.setArg( "model", spawn_item_name );
	ent = args.Spawn();

	if ( !ent || !ent->isSubclassOf( Item ) )
		return;

	item = (Item *)ent;

	item->setOrigin( centroid );

	item->ProcessPendingEvents();

	item->PlaceItem();
	item->setOrigin( centroid );
	item->velocity = Vector( G_CRandom( 100.0f ), G_CRandom( 100.0f ), 200.0f + G_Random( 200.0f ) );
	item->edict->clipmask = CONTENTS_SOLID | CONTENTS_PLAYERCLIP;

	// Give the new item a targetname

	item->targetname = targetname;
	item->targetname += "_item";

	item->SetTargetName( item->targetname );
	}

void Actor::SetUseGravity( Event *ev )
	{
	qboolean use_gravity = (qboolean) gravity ;

	if (ev->NumArgs() > 0 )
		{
		use_gravity = ev->GetBoolean( 1 );
		}
	else
		gi.WDPrintf( "SetUseGravity missing boolean argument.  Currently set to %d\n", gravity);

	SetActorFlag( ACTOR_FLAG_USE_GRAVITY, use_gravity );

	if ( use_gravity )
		gravity = 1;
	else
		gravity = 0;
	}

void Actor::SetAllowFall( Event *ev )
	{
	qboolean allow_fall;

	if ( ev->NumArgs() > 0 )
		allow_fall = ev->GetBoolean( 1 );
	else
		allow_fall = true;

	SetActorFlag( ACTOR_FLAG_ALLOW_FALL, allow_fall );
	}

void Actor::SetHaveThing( Event *ev )
	{
	int thing_number;
	qboolean thing_bool;

	thing_number = ev->GetInteger( 1 );
	thing_bool   = ev->GetBoolean( 2 );

	SetHaveThing ( thing_number , thing_bool );
	}

void Actor::SetHaveThing( int thing_number, qboolean thing_bool )
	{
	switch( thing_number )
		{
		case 1 :
			SetActorFlag( ACTOR_FLAG_HAS_THING1, thing_bool );
			break;
		case 2 :
			SetActorFlag( ACTOR_FLAG_HAS_THING2, thing_bool );
			break;
		case 3 :
			SetActorFlag( ACTOR_FLAG_HAS_THING3, thing_bool );
			break;
		case 4 :
			SetActorFlag( ACTOR_FLAG_HAS_THING4, thing_bool );
			break;
		default :
			gi.WDPrintf( "Has thing %d out of range\n", thing_number );
			return;
		}
   }

void Actor::SetStickToGround( const bool stick )
{
	movementSubsystem->SetStickToGround( stick );
}

void Actor::SetStickToGround( Event *ev )
{
	movementSubsystem->SetStickToGround( ev->GetBoolean( 1 ) );
}

bool Actor::GetStickToGround( void ) const
{
	return movementSubsystem->GetStickToGround();
}

void Actor::SetActorFlag( int flag, qboolean flag_value )
	{
	unsigned int *flags;
	int index;
	int bit = 0;

	if ( flag > ACTOR_FLAG_MAX )
		{
		gi.WDPrintf( "Actor flag %d out of range\n", flag );
		return;
		}

	index = flag / 32;

	switch( index )
		{
		case 0 :
			flags = &actor_flags1;
			bit = flag;
			break;
		case 1 :
			flags = &actor_flags2;
			bit = flag - 32;
			break;
		case 2 :
			flags = &actor_flags3;
			bit = flag - 64;
			break;
		case 3 :
			flags = &actor_flags4;
			bit = flag - 96;
			break;

		default :
			gi.WDPrintf( "Actor flag %d out of range\n", flag );
			return;
		}

	if ( flag_value )
		*flags |= 1 << bit;
	else
		*flags &= ~( 1 << bit );
	}

void Actor::SetActorFlag( const str &flag_name , qboolean flag_value )
	{
	int flag;
	flag = ActorFlag_string_to_int( flag_name );

	SetActorFlag( flag, flag_value );
	}

void Actor::SetActorFlag( Event *ev )
	{
	str flag_name;
	int flag;
	qboolean flag_bool;

	flag_name = ev->GetString(1);
	flag_bool = ev->GetBoolean(2);

	flag = ActorFlag_string_to_int( flag_name );
	
	SetActorFlag( flag, flag_bool );	

	}

qboolean Actor::GetActorFlag( const str &flag_name ) const
   {
   int flag;
   flag = ActorFlag_string_to_int( flag_name );

   return GetActorFlag( flag );
   }

qboolean Actor::GetActorFlag( int flag ) const
	{
	const unsigned int *flags;
	int index;
	int bit = 0;

	if ( flag > ACTOR_FLAG_MAX )
		{
		gi.WDPrintf( "Actor flag %d out of range\n", flag );
		return false;
		}

	index = flag / 32;

	switch( index )
		{
		case 0 :
			flags = &actor_flags1;
			bit = flag;
			break;
		case 1 :
			flags = &actor_flags2;
			bit = flag - 32;
			break;
		case 2 :
			flags = &actor_flags3;
			bit = flag - 64;
			break;
		case 3:
			flags = &actor_flags4;
			bit = flag - 96;
			break;

		default :
			gi.WDPrintf( "Actor flag %d out of range\n", flag );
			return false;
		}

	if ( *flags & ( 1 << bit ) )
		return true;
	else
		return false;
	}


void Actor::SetNotifyFlag( int flag, qboolean flag_value )
	{
	unsigned int *flags;
	int index;

	if ( flag > NOTIFY_FLAG_MAX )
		{
		gi.WDPrintf( "Actor flag %d out of range\n", flag );
		return;
		}

	index = flag / 32;

	switch( index )
		{
		case 0 :
			flags = &notify_flags1;
			break;

		default :
			gi.WDPrintf( "Notify flag %d out of range\n", flag );
			return;
		}

	if ( flag_value )
		*flags |= 1 << flag;
	else
		*flags &= ~( 1 << flag );
	}

void Actor::SetNotifyFlag( const str &flag_name , qboolean flag_value )
	{
	int flag;
	flag = NotifyFlag_string_to_int( flag_name );

	SetNotifyFlag( flag, flag_value );
	}

void Actor::SetNotifyFlag( Event *ev )
	{
	str flag_name;
	int flag;
	qboolean flag_bool;

	flag_name = ev->GetString(1);
	flag_bool = ev->GetBoolean(2);

	flag = NotifyFlag_string_to_int( flag_name );
	
	SetNotifyFlag( flag, flag_bool );	

	}

void Actor::SetVar( Event *ev	)
	{
	StateVar *checkVar = 0;
	str varName			 = ev->GetString(1);
	str varValue		 = ev->GetString(2);
	
	//First Check if we already have the Var and it just needs
	//to have its value updated
	for (int i = 1; i <= stateVarList.NumObjects(); i++ )
		{
		checkVar = stateVarList.ObjectAt(i);
		if( !stricmp( checkVar->varName, varName ) )
			{
			checkVar->varValue = varValue;
			return;
			}
		}
	
	//Didn't find one, so we have to create a new one.
	checkVar = new StateVar;
	checkVar->varName = varName;
	checkVar->varValue = varValue;
	
	stateVarList.AddObject( checkVar );

	}

//--------------------------------------------------------------
// Name:		SetVarTime
// Class:		Actor
//
// Description:	Sets the level time into a state var
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SetVarTime( Event *ev )
{
	StateVar *checkVar = 0;
	str varName			 = ev->GetString(1);	
	
	//First Check if we already have the Var and it just needs
	//to have its value updated
	for (int i = 1; i <= stateVarList.NumObjects(); i++ )
		{
		checkVar = stateVarList.ObjectAt(i);
		if( !stricmp( checkVar->varName, varName ) )
			{
			checkVar->varTime = level.time;
			return;
			}
		}
	
	//Didn't find one, so we have to create a new one.
	checkVar = new StateVar;
	checkVar->varName = varName;
	checkVar->varTime = level.time;
	
	stateVarList.AddObject( checkVar );	
}

void Actor::SpawnActorAboveEnemy( Event *ev )
	{
	str model_name;
	int how_many;
	qboolean attack;
	float width;
	float height;
	float how_far;
	trace_t trace;
	
	Vector spawn_mins;
	Vector spawn_maxs;
	Vector new_orig;
	Vector new_dir;
	Vector Enemy_orig;
	Vector Enemy_dir;
	
	model_name = ev->GetString( 1 );
	how_many   = ev->GetInteger( 2 );
	attack     = ev->GetBoolean( 3 );
	width	     = ev->GetFloat( 4 );
	height	  = ev->GetFloat( 5 );
	how_far    = ev->GetFloat( 6 );

	//Set Spawn Thing Origin and Angles to make it above the player
	
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( currentEnemy->isSubclassOf (Player ) )
		{
		Player* player;
		player = (Player*)(Entity*)currentEnemy;
		Enemy_orig = player->origin;
		Enemy_dir = player->angles;
		}
	else
		{
		Actor* act;
		act = (Actor*)(Entity*)currentEnemy;
		Enemy_orig = act->origin;
		Enemy_dir = act->angles;
		}
	
	new_orig = Enemy_orig;
	new_orig.z += how_far;	
	
	new_dir = Enemy_dir;

	spawn_mins.x = -width;
	spawn_mins.y = -width;
	spawn_mins.z = 0;

	spawn_maxs.x = width;
	spawn_maxs.y = width;
	spawn_maxs.z = height;
	
   trace = G_Trace( Enemy_orig, spawn_mins, spawn_maxs, new_orig, NULL, MASK_MONSTERSOLID, false, "SpawnActorAbovePlayer" );
   
	SpawnActor( model_name, trace.endpos, new_dir, how_many, attack, width, height, true);
	}

void Actor::SpawnActorAtLocation( Event *ev )
	{
	str model_name;
	str pathnode_name;
	qboolean attack;
	Vector orig;
	Vector ang;
	float width;
	float height;
	PathNode *goal;
	int number_of_pathnodes;
	Entity *effect;
	trace_t trace;
	Vector spawn_mins;
	Vector spawn_maxs;


	model_name          = ev->GetString( 1 );
	pathnode_name       = ev->GetString( 2 );
	number_of_pathnodes = ev->GetInteger( 3 );
	attack              = ev->GetBoolean( 4 );
	width	              = ev->GetFloat( 5 );
	height	           = ev->GetFloat( 6 );

	// Get the pathnode name to spawn in to

	pathnode_name += (int)G_Random( (float)number_of_pathnodes ) + 1;

	// Find the path node

	goal = thePathManager.FindNode( pathnode_name );

	if ( !goal )
		{
		gi.WPrintf( "Can't find position %s\n", pathnode_name.c_str() );
		return;
		}

	// Set the spawn in position/direction

	orig = goal->origin;
	ang = goal->angles;

	spawn_mins.x = -width;
	spawn_mins.y = -width;
	spawn_mins.z = 0;

	spawn_maxs.x = width;
	spawn_maxs.y = width;
	spawn_maxs.z = height;

	trace = G_Trace( orig + Vector( "0 0 64" ), spawn_mins, spawn_maxs, orig - Vector( "0 0 128" ), NULL, MASK_MONSTERSOLID, false, "SpawnActorAtLocation" );

	if ( trace.allsolid )
		return;

	orig = trace.endpos;

	SpawnActor( model_name, orig, ang, 1, attack, width, height );

	// Spawn in teleport effect

	effect = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
	effect->setModel( "fx_teleport3.tik" );
	effect->setOrigin( orig );
	effect->setSolidType( SOLID_NOT );
	effect->animate->RandomAnimate( "idle", EV_Remove );
	effect->Sound( "snd_teleport" );
	}

void Actor::SpawnActorAtTag( Event *ev	)
	{
	str model_name;
	str tag_name;
	int how_many;
	qboolean attack;
	float spawn_offset = 0;
	Vector tag_orig;
	Vector tag_dir;
	Vector new_orig;
	Vector new_dir;
	float width;
	float height;
   qboolean force;
	float addHeight;

	model_name = ev->GetString( 1 );
	tag_name   = ev->GetString( 2 );
	how_many   = ev->GetInteger( 3 );
	attack     = ev->GetBoolean( 4 );
	width	     = ev->GetFloat( 5 );
	height	  = ev->GetFloat( 6 );

	if ( ev->NumArgs() > 6 )
		spawn_offset = ev->GetFloat( 7 );
	else
		spawn_offset = 0.0f;
	
	if ( spawn_offset < 0.0f ) spawn_offset = 0.0f;

	if ( ev->NumArgs() > 7 )
		force = ev->GetBoolean( 8 );
	else
	   force = false;

	if ( ev->NumArgs() > 8 )
		addHeight = ev->GetFloat( 9 );
	else
		addHeight = 0;


	// Calculate a good origin/angles


	GetTag( tag_name.c_str(), &tag_orig, &tag_dir );
	
	if(spawn_offset)
		{
		new_orig = tag_orig + tag_dir * spawn_offset;		
		new_orig[2] = new_orig[2] + addHeight;

		new_dir  = tag_dir * -1.0f;
		
		SpawnActor( model_name, new_orig, new_dir, how_many, attack, width, height, force );
		return;
		}
	
	float offset = 250.0f;
	for ( int i = 0; i < how_many; i++)
		{
		Vector side;
		origin.AngleVectors(NULL,&side,NULL);
		side.normalize();

		new_orig = side*offset+origin;

		if ( i%2 == 0 )
			new_orig*=-1.0f;
		else
			offset*=2.25f;

		new_dir  = tag_dir * -1.0f;
		SpawnActor( model_name, new_orig, new_dir, how_many, attack, width, height, force );
		}
	}

void Actor::SpawnActor(	const str &model_name, const Vector	&orig, const Vector &ang, int	how_many,
	                     qboolean attack, float width, float height, qboolean force )
	{
	Actor *new_actor;
	int current_actor;
	trace_t trace;
	Vector spawn_mins;
	Vector spawn_maxs;


	// Make sure this origin is reasonable
	spawn_mins[0] = -width;
	spawn_mins[1] = -width;
	spawn_mins[2] = 0;

	spawn_maxs[0] = width;
	spawn_maxs[1] = width;
	spawn_maxs[2] = height;

	trace = G_Trace( orig, spawn_mins, spawn_maxs, orig, NULL, MASK_MONSTERSOLID, false, "Actor::SpawnActor" );
	
	
	if ( (trace.fraction != 1.0f || trace.allsolid) && !force )
		return;
	

	// Spawn in all new actors

	for( current_actor = 0 ; current_actor < how_many ; current_actor++ )
		{
		new_actor = new Actor;
		new_actor->setModel( model_name );

		new_actor->setOrigin( orig );
		new_actor->setAngles( ang );

		// Make new actor attack player if requested

		if ( attack )
			new_actor->PostEvent( EV_Actor_AttackPlayer, 0.0f );

		// Update number of spawns

		num_of_spawns++;

		// Save our parent

		new_actor->spawnparent = this;

		// Give the new actor a targetname

		new_actor->targetname = targetname;
		new_actor->targetname += "_spawned";

		new_actor->SetTargetName( new_actor->targetname );
		}
	}

int Actor::ActorFlag_string_to_int(	const str &actorflagstr ) const
	{
	str test;

	for (int i = 0; i < ACTOR_FLAG_MAX; i++)
		{
		test = actor_flag_strings[i];
		if ( !actorflagstr.icmp( actor_flag_strings[ i ] ) )
			return i;
		}
	
	gi.WDPrintf( "Unknown actor flag - %s\n", actorflagstr.c_str() );
	return -1;
	}


int Actor::NotifyFlag_string_to_int( const str &notifyflagstr )
   {
	str test;

	for (int i = 0; i < NOTIFY_FLAG_MAX; i++)
		{
		test = actor_notify_strings[i];
		if ( !notifyflagstr.icmp( actor_notify_strings[ i ] ) )
			return i;
		}
	
	gi.WDPrintf( "Unknown Notify Flag - %s\n", notifyflagstr.c_str() );
	return -1;   
   }


void Actor::SetDisabled( Event *ev )
	{
	qboolean disabled = ev->GetBoolean( 1 );
	
	SetActorFlag(ACTOR_FLAG_DISABLED , disabled );
	}

void Actor::SetCrippled( Event *ev )
   {
   qboolean crippled = ev->GetBoolean( 1 );

   SetActorFlag(ACTOR_FLAG_CRIPPLED , crippled );
   }

void Actor::SetInAlcove( Event *ev )
	{
	qboolean inalcove = ev->GetBoolean( 1 );

	SetActorFlag( ACTOR_FLAG_IN_ALCOVE , inalcove );
	}
										
void Actor::SetActorType( Event *ev )
	{
	str aType;
	aType = ev->GetString( 1 );

	if ( !Q_stricmp( aType.c_str() , "inanimate" ) )
		{
		// Inanimates are special... be sure to clear the 
		// monster flag, don't let them move, bleed, or 
		// gib.
		actortype = IS_INANIMATE;	
		edict->svflags	&= ~SVF_MONSTER;
      setMoveType( MOVETYPE_STATIONARY );
      flags &= ~FL_BLOOD;
		flags &= ~FL_DIE_GIBS;
		return;
		}
	else if ( !Q_stricmp( aType.c_str() , "monster" ) )
		{
		actortype = IS_MONSTER;
		edict->s.eFlags |= EF_ENEMY;

		level.enemySpawned( this );
		}
	else if ( !Q_stricmp( aType.c_str() , "enemy" ) )
		{
		actortype = IS_ENEMY;
		edict->s.eFlags |= EF_ENEMY;

		level.enemySpawned( this );
		}
	else if ( !Q_stricmp( aType.c_str() , "civilian" ) )
		{
		actortype = IS_CIVILIAN;
		edict->s.eFlags |= EF_FRIEND;
		}
	else if ( !Q_stricmp( aType.c_str() , "friend" ) )
		{
		actortype = IS_FRIEND;
		edict->s.eFlags |= EF_FRIEND;
		}
	else if ( !Q_stricmp( aType.c_str() , "animal" ) )
		{
		actortype = IS_ANIMAL;
		edict->s.eFlags |= EF_FRIEND;
		}
	else if ( !Q_stricmp( aType.c_str() , "teammate" ) )
		{
      TeamMateList.AddUniqueObject(this);
      actortype = IS_TEAMMATE;

      // Teammates Never Go To Sleep
      max_inactive_time = -1.0f;

		edict->s.eFlags |= EF_FRIEND;
      edict->clipmask = MASK_MONSTERSOLID | MASK_PLAYERSOLID;
		}

	}

qboolean Actor::IsImmortal ( void )
   {
	return GetActorFlag( ACTOR_FLAG_IMMORTAL );
	}


qboolean Actor::TakeDamage ( void )
	{
	return GetActorFlag( ACTOR_FLAG_TAKE_DAMAGE );
	}
