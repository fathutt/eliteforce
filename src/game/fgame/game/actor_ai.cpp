// GAME-03: Decomposed from actor.cpp (strategos, enemy manager, steering and group AI)
//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/actor.cpp                        $
// $Revision:: 557                                                            $
//   $Author:: Steven                                                         $
//     $Date:: 10/13/03 9:43a                                                 $
//
// Copyright (C) 1998 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
// DESCRIPTION:
// Base class for character AI.
//

#include "_pch_cpp.h"
//#include "g_local.h"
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

// Description: Initalizes the actor's ThinkStrategy
//
void Actor::InitThinkStrategy()
	{
	thinkStrategy = NULL;
	thinkStrategy = new DefaultThink();

	if ( !thinkStrategy )
		gi.Error( ERR_FATAL, "Actor Could not create thinkStrategy" );

	}


//
// Name:        InitStrategos()
// Parameters:  None
// Description: Initalizes the actor's Strategos
//
void Actor::InitStrategos()
	{
	strategos = NULL;
	strategos = new DefaultStrategos ( this );

	if ( !strategos )
		gi.Error( ERR_FATAL, "Actor Could not create strategos" );
	}


//
// Name:        InitEnemyManager()
// Parameters:  None
// Description: Initalizes the actor's EnemyManager
//
void Actor::InitEnemyManager()
	{
	enemyManager = NULL;
	enemyManager = new EnemyManager( this );

	if ( !enemyManager )
		gi.Error( ERR_FATAL, "Actor Could not create enemyManager" );
	}


//
// Name:        InitPackageManager()
// Parameters:  None
// Description: Initalizes the actor's PackageManager
//
void Actor::InitPackageManager()
	{
	packageManager = NULL;
	packageManager = new PackageManager( this );
		
	if ( !packageManager )
		gi.Error( ERR_FATAL, "Actor Could not create packageManager" );
	}


//
// Name:        InitMovementSubsystem()
// Parameters:  None
// Description: Initalizes the actor's MovementSubsystem
//
void Actor::InitMovementSubsystem()
	{
	movementSubsystem = NULL;
	movementSubsystem = new MovementSubsystem( this );

	if ( !movementSubsystem )
		gi.Error( ERR_FATAL, "Actor Could not create movementSubsystem" );

	}


//
// Name:        InitPersonality()
// Parameters:  None
// Description: Initialize the actor's Personality
//
void Actor::InitPersonality()
	{
	personality = NULL;
	personality = new Personality( this );

	if ( !personality )
		gi.Error( ERR_FATAL, "Actor Could not create personality" );
	}


//
// Name:        InitCombatSubsystem()
// Parameters:  None
// Description: Initialize the actor's CombatSubsystem
//
void Actor::InitCombatSubsystem()
	{
	combatSubsystem = NULL;
	combatSubsystem = new CombatSubsystem( this );

	if ( !combatSubsystem )
		gi.Error( ERR_FATAL, "Actor Could not create personality" );

	}

void Actor::InitHeadWatcher()
   {
   headWatcher = NULL;
   headWatcher = new HeadWatcher( this );

  	if ( !headWatcher )
		gi.Error( ERR_FATAL, "Actor Could not create personality" );

   }

void Actor::InitPostureController()
{
	postureController = NULL;
	postureController = new PostureController( this );

	if ( !postureController )
		gi.Error( ERR_FATAL, "Actor Could not create postureController" );
}

//===================================================================================
// Private Functions
//===================================================================================


//
// Name:        _dropActorToGround()
// Parameters:  None
// Description: Tries to drop the actor to the ground
//
void Actor::_dropActorToGround()
	{
	trace_t	trace;
	Vector	end;
   Vector   start;
	qboolean stuck;
	str      actor_name;
	
	stuck = false;

   start = origin + Vector( "0 0 1" );
   end = origin;
	end[ 2 ] -= 16;

	
	//trace = G_Trace( start, mins, maxs, end, this, MASK_SOLID, false, "Actor::start" );
	trace = G_Trace( start, mins, maxs, end, this, edict->clipmask, false, "Actor::start" );

	if ( trace.startsolid || trace.allsolid )
		stuck = true;
	else if ( !( flags & FL_FLY ) )
		{
		setOrigin( trace.endpos );
		groundentity = trace.ent;
		}

	if ( name.length() )
		actor_name = name;
	else
		actor_name = getClassID();

	if ( trace.fraction == 1 && movetype == MOVETYPE_STATIONARY && !GetActorFlag( ACTOR_FLAG_IGNORE_OFF_GROUND_WARNING ) )
		gi.WDPrintf( "%s (%d) off of ground at '%5.1f %5.1f %5.1f'\n", actor_name.c_str(), entnum, origin.x, origin.y, origin.z );
	
	if ( stuck && !GetActorFlag( ACTOR_FLAG_IGNORE_STUCK_WARNING ) )
		{
		groundentity = world->edict;
		gi.WDPrintf( "%s (%d) stuck in world at '%5.1f %5.1f %5.1f'\n", actor_name.c_str(), entnum, origin.x, origin.y, origin.z );
		}

	SetActorFlag( ACTOR_FLAG_HAVE_MOVED, false );

	last_origin = origin;
	last_ground_z = origin.z;
	}


//--------------------------------------------------------------
// Name:		turnTowardsEntity()
// Class:		Actor
//
// Description:	Sets our Angles, AnimDir and MoveDir so that
//				we are facing the specified entity
//
// Parameters:	Entity *ent
//				float extraYaw
//
// Returns:		None
//--------------------------------------------------------------
void Actor::turnTowardsEntity( Entity *ent , float extraYaw )
{

	Vector dir;
	Vector new_angles;

	//First, get the vector from myself to the entity.
	//Then convert it to angles, and add any additional
	//requested YAW
	dir = ent->centroid - origin;
	new_angles = dir.toAngles();
	new_angles[YAW] += extraYaw;

	//Now, Set my angles to these newly calculated Angles
	angles[YAW] = new_angles[YAW];
	angles[ROLL] = 0;
	angles[PITCH] = 0;

	//Now, before we can set my Anim and Movement Dir Vectors, we
	//must convert my current angles back into a direction vector
	//this is very very important.  If we don't do this, then
	//then my angles and my movement dir get out of sync resulting
	//in some pretty bad wonk-i-ness.
	angles.AngleVectors( &dir );

	//Okay, now let's actually SET everything
	setAngles( angles );
	movementSubsystem->setAnimDir( dir );
	movementSubsystem->setMoveDir( dir );

}

void Actor::_printDebugInfo(const str &laststate , const str &currentState , const str &legAnim , const str &torsoAnim )
	{
	// Print Debug Stuff
   gi.Printf( "\n");
	gi.Printf( "Name         : %s\n", name.c_str()            );
	gi.Printf( "TargetName   : %s\n", targetname.c_str()      );
	gi.Printf( "EntNum       : %d\n", entnum                  );
	gi.Printf( "\n" );
	
	switch( showStates )
		{
		case DEBUG_STATES_ONLY:
         gi.Printf( "StateMap or Package: %s\n", statemap_name.c_str()       );
         gi.Printf( "LastState     : %s\n", laststate.c_str()                );
			gi.Printf( "CurrentState  : %s\n", currentState.c_str()             );
			break;

		case DEBUG_STATES_BEHAVIORS:
         gi.Printf( "StateMap or Package: %s\n", statemap_name.c_str()       );
         gi.Printf( "LastState     : %s\n", laststate.c_str()                );
			gi.Printf( "CurrentState  : %s\n", currentState.c_str()             );
			gi.Printf( "\n" );
			if ( behavior )
				{
				gi.Printf( "Behavior      : %s\n", behavior->getClassname()      );
				if ( behavior->GetInternalStateName().length() )
					gi.Printf( "Internal Behavior State: %s\n" , behavior->GetInternalStateName().c_str() );
				else
					gi.Printf( "Internal Behavior State: Unspecified\n" );
				}

			if ( headBehavior )
				gi.Printf( "HeadBehavior  : %s\n", headBehavior->getClassname()  );
			
			if ( eyeBehavior )
				gi.Printf( "EyeBehavior   : %s\n", eyeBehavior->getClassname()   );

			if ( torsoBehavior )
				gi.Printf( "TorsoBehavior : %s\n", torsoBehavior->getClassname() );
			break;

		case	DEBUG_ALL:
         gi.Printf( "StateMap or Package: %s\n", statemap_name.c_str()       );
         gi.Printf( "LastState     : %s\n", laststate.c_str()                );
			gi.Printf( "CurrentState  : %s\n", currentState.c_str()             );
			gi.Printf( "\n" );
			if ( behavior )
				{
				gi.Printf( "Behavior      : %s\n", behavior->getClassname()      );
				if ( behavior->GetInternalStateName().length() )
					gi.Printf( "Internal Behavior State: %s\n" , behavior->GetInternalStateName().c_str() );
				else
					gi.Printf( "Internal Behavior State: Unspecified\n" );
				}

			if ( headBehavior )
				gi.Printf( "HeadBehavior  : %s\n", headBehavior->getClassname()  );
			
			if ( eyeBehavior )
				gi.Printf( "EyeBehavior   : %s\n", eyeBehavior->getClassname()   );

			if ( torsoBehavior )
				gi.Printf( "TorsoBehavior : %s\n", torsoBehavior->getClassname() );
			gi.Printf( "\n" );
			gi.Printf( "LegAnim       : %s\n", legAnim.c_str()                  );
			gi.Printf( "TorsoAnim     : %s\n", torsoAnim.c_str()                );
			
			break;

		default:
			return;
		}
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



qboolean Actor::checkWantsToExecutePackage( Conditional &condition )
   {
   float interval;

   if ( condition.numParms() > 0 )
      interval = Q_atof( condition.getParm( 1 ) );
   else
      interval = 0.0f;

   return personality->WantsToExecuteCurrentPackage( interval );
   }

qboolean Actor::checkExecutedPackageInLastTimeFrame( Conditional &condition )
   {
   float interval;

   if ( condition.numParms() > 0 )
      interval = Q_atof( condition.getParm( 1 ) );
   else
      interval = 0.0f;

   return personality->ExecutedPackageInLastTimeFrame( interval );
   }


qboolean Actor::checkIsAggressive( Conditional &condition )
   {  
   float baseLine;

   baseLine = Q_atof(condition.getParm( 1 ));

   return ( baseLine <= personality->GetAggressiveness() );
      
   }

qboolean Actor::checkInConeOfFire( Conditional &condition )
   {
   return GetActorFlag( ACTOR_FLAG_IN_CONE_OF_FIRE );
   }

qboolean Actor::checkInPlayerConeOfFire( Conditional &condition )
{
	return GetActorFlag( ACTOR_FLAG_IN_PLAYER_CONE_OF_FIRE );
}

void Actor::SetGroupNumber( Event *ev )
	{
	//This is here for legacy.  In the future we need to 
	//move all group set up to the group coordinator alone
	//however, currently, we have a large number of scripts
	//that are assigning actors groups in this manner
	AddToGroup( ev->GetInteger( 1 ) );
	}

void Actor::_notifyGroupOfDamage()
   {
	_notifyGroupOfEnemy();
   }

void Actor::_notifyGroupOfKilled()
   {
	_notifyGroupOfEnemy();
   }

void Actor::_notifyGroupSpottedEnemy()
	{
	_notifyGroupOfEnemy();
	}

void Actor::_notifyGroupOfEnemy()
{
   Actor *act;
   Entity *currentEnemy;
   int i;

   enemyManager->FindHighestHateEnemy();
   currentEnemy = enemyManager->GetCurrentEnemy();

   if ( !currentEnemy )
      return;

   for( i = 1; i <= ActiveList.NumObjects(); i++ )
      {
      act = ActiveList.ObjectAt( i );
		
		if ( act->GetGroupID() == GetGroupID() )
         {
         act->sensoryPerception->Stimuli(STIMULI_ALL);
         act->enemyManager->TryToAddToHateList( currentEnemy );
         act->enemyManager->SetCurrentEnemy( currentEnemy );
         act->personality->SetAggressiveness( 1.0f);
         }
		}
   
   for ( i = 1; i <= SleepList.NumObjects(); i++ )
      {
      act = SleepList.ObjectAt( i );
		
		if ( act->GetGroupID() == GetGroupID() )
         {
			act->sensoryPerception->Stimuli(STIMULI_ALL);
         act->enemyManager->TryToAddToHateList( currentEnemy );
         act->enemyManager->SetCurrentEnemy( currentEnemy );
         act->personality->SetAggressiveness( 1.0f);
         }      
      }   
}

qboolean Actor::checkPatrolWaypointNodeInDistance( Conditional &condition )
   {
   float distance = Q_atof(condition.getParm( 1 ) );

   Entity* ent_in_range;
   Vector NodeToSelf;
	gentity_t *ed;

   Vector pos;
   Vector nodeOrigin;

   /*
   int wtf;
   wtf = lastPathCheck_Flee + HACK_PATH_CHECK;
   
   if ( wtf >= level.time )
      return false;
   
   lastPathCheck_Patrol = level.time + HACK_PATH_CHECK + G_Random();
   */

	for ( int i = 0; i < MAX_GENTITIES; i++ )
		{
		ed = &g_entities[i];

		if ( !ed->inuse || !ed->entity )
			{
			continue;
			}

		ent_in_range = g_entities[i].entity;

      pos = origin;
      pos.z += 80;

      nodeOrigin = ent_in_range->origin;

      /*
      if (!sensoryPerception->CanSeePosition( pos , nodeOrigin , true , true ) )
         continue;
      */

		if( ent_in_range->isSubclassOf( PatrolWayPointNode ) )
			{
         NodeToSelf = ent_in_range->origin - origin;
         if ( NodeToSelf.length() <= distance )
            return true;
         }
		}
	
	return false;
   }

qboolean Actor::checkPathNodeTypeInDistance( Conditional &condition )
   {  
   str nodeType = condition.getParm( 1 );
   float distance = Q_atof(condition.getParm( 2 ));

   if ( !Q_stricmp( "work" , nodeType.c_str() ) )
      return _WorkNodeInDistance( distance );

   if ( !Q_stricmp( "flee" , nodeType.c_str() ) )
      return _FleeNodeInDistance( distance );

   return false;
   }

void Actor::SetHeadWatchTarget( Event *ev )
   {
   str watchTarget;
   float speed;

   watchTarget = ev->GetString( 1 );
   if ( ev->NumArgs() > 1 )
      {
      speed = ev->GetFloat( 2 );
      headWatcher->SetWatchSpeed( speed );
      }

   
   if ( !Q_stricmp( "enemy" , watchTarget.c_str() ) )
      {
      headWatcher->SetWatchTarget( enemyManager->GetCurrentEnemy() );
      return;
      }

   if ( !Q_stricmp( "none" , watchTarget.c_str() ) )
      {
      headWatcher->SetWatchTarget( NULL );
      return;
      }
   
   if ( !Q_stricmp( "player" , watchTarget.c_str() ) )
		{
		Player *player = GetPlayer(0);
		headWatcher->SetWatchTarget( player );
		}

   if ( !Q_stricmp( "teammate" , watchTarget.c_str() ) )
		{
		float bestDist = 99999;
		Vector selfToTeammate;
		Sentient *teammate = GetPlayer(0);
		Sentient *closestTeammate = NULL;

		for ( int i = 1 ; i <= TeamMateList.NumObjects() ; i++ )
			{
			teammate = TeamMateList.ObjectAt( i );
			if ( teammate->entnum == entnum)
				continue;

			selfToTeammate = teammate->origin - origin;
			if ( selfToTeammate.length() <= bestDist )
				{
				closestTeammate = teammate;
				bestDist = selfToTeammate.length();
				}
		
			}

		if ( !closestTeammate )
			closestTeammate = teammate;

		headWatcher->SetWatchTarget( closestTeammate );
		return;
		}
		

   headWatcher->SetWatchTarget( watchTarget );
   
   }

void Actor::SetHeadWatchTarget( Entity *ent )
   {
   if ( !ent )
      ent = NULL;

   headWatcher->SetWatchTarget( ent );   
   }

void Actor::SetHeadWatchSpeed( Event *ev )
   {
   float speed = ev->GetFloat( 1 );
   headWatcher->SetWatchSpeed( speed );
   }

void Actor::SetHeadWatchSpeed( float speed )
   {
   headWatcher->SetWatchSpeed( speed );
   }

void Actor::setHeadTwitch( Event *ev )
{
	headWatcher->setHeadTwitch( ev->GetBoolean( 1 ) );
}

void Actor::SetFuzzyEngineActive( Event *ev )
   {
   qboolean active = ev->GetBoolean( 1 );
   fuzzyEngine_active = active;
   }

qboolean Actor::_isWorkNodeValid( PathNode *node )
   {
   WorkTrigger *target = NULL;

	if ( node->targetEntity )
		{
		Entity *entity = node->targetEntity;

		if( entity->isSubclassOf( WorkTrigger ) )
		   {
			target = (WorkTrigger*)entity;
         
         //If it's not reserved, but still marked as occupied -- Don't go
         if ( node->occupiedTime > level.time && !target->isReserved() )
            return false;

         if ( target->isAllowedToWork( targetname , entnum ) )
            return true;
		   }
		}

   /* if ( node->target )
		{
		str targetName;
		targetName = node->target;

		if ( targetName.length() > 0 )
			{
         Entity* ent_in_range;
         gentity_t *ed;
         
         for ( int i = 0; i < MAX_GENTITIES; i++ )
	         {
	         ed = &g_entities[i];

	         if ( !ed->inuse || !ed->entity )
		         {
		         continue;
		         }
			         
		         
	         ent_in_range = g_entities[i].entity;

	         if( ent_in_range->isSubclassOf( WorkTrigger ) )
		         {
		         if (!Q_stricmp(ent_in_range->targetname.c_str() , targetName.c_str() ))
			         {
			         target = (WorkTrigger*)ent_in_range;
                  
                  //If it's not reserved, but still marked as occupied -- Don't go
                  if ( node->occupiedTime > level.time && !target->isReserved() )
                     return false;

                  if ( target->isAllowedToWork( targetname , entnum ) )
                     return true;

			         }
		         }
	         }

			}
	} */
   
   if ( !target )
      return true;


   return false;
   }

qboolean Actor::_FleeNodeInDistance( float dist )
   {
   int wtf;
   wtf = (int)(lastPathCheck_Flee + HACK_PATH_CHECK);
   
   if ( wtf >= level.time )
      return false;
   
   lastPathCheck_Flee = level.time + HACK_PATH_CHECK + G_Random();
   
  
   Vector delta;
   Vector pos;
   Vector nodeOrigin;
   
	for ( int i = 1 ; i <= thePathManager.NumberOfSpecialNodes(); i++ )   
	{   
		PathNode *node = thePathManager.GetSpecialNode( i );		
         
         pos = origin;
         pos.z += 80;

         nodeOrigin = node->origin;

         if (!sensoryPerception->CanSeePosition( pos , nodeOrigin , true , true ) )
            continue;

 	         if ( node && ( node->nodeflags & ( AI_FLEE ) ) &&
			      ( ( node->occupiedTime <= level.time ) ) && ( node->entnum == 0 || node->entnum == entnum ) )
			      {
               delta = node->origin - origin;

               if ( delta.length() <= dist )
                  return true;
	      
			      }
      
		}

   return false;
   }

qboolean Actor::_WorkNodeInDistance( float dist )
   {  
    int wtf;
   wtf = (int)(lastPathCheck_Work + HACK_PATH_CHECK);
   
   if ( wtf >= level.time )
      return false;
   
   lastPathCheck_Work = level.time + G_Random();

   Vector delta;
   Vector pos;
   Vector nodeOrigin;

	for ( int i = 1 ; i <= thePathManager.NumberOfSpecialNodes(); i++ )   
	{   
		PathNode *node = thePathManager.GetSpecialNode( i );		

         pos = origin;
         pos.z += 80;
     
         nodeOrigin = node->origin;

         if (!sensoryPerception->CanSeePosition( pos , nodeOrigin , true , true ) )
            continue;
         
 	         if ( node && ( node->nodeflags & ( AI_WORK ) ) &&
			      ( ( node->occupiedTime <= level.time ) ) && ( node->entnum == 0 || node->entnum == entnum ) )
			      {
               if ( !_isWorkNodeValid( node ) )
                  continue;
         
               delta = node->origin - origin;

               if ( delta.length() <= dist )
                  return true;
	      
			      }

      
		}

   return false;
   }

void Actor::ClearArmorAdaptions( Event *ev )
   {
   AdaptiveArmor::ClearAdaptionList();
   }

void Actor::SetMovementMode( Event *ev )
   {
   str modeType;
   modeType = ev->GetString( 1 );

   if ( !Q_stricmp( "normal" , modeType.c_str()  ) )
      movementSubsystem->setMovementType( MOVEMENT_TYPE_NORMAL );
   else if ( !Q_stricmp( "anim" , modeType.c_str() ) )
      movementSubsystem->setMovementType( MOVEMENT_TYPE_ANIM );   
   }



void Actor::SetCinematicAnim( const str &animName )
	{
	Entity::SetCinematicAnim( animName);						// Ensure entity level cinematic stuff is enabled
	movementSubsystem->setMovementType( MOVEMENT_TYPE_ANIM );
	}


void Actor::CinematicAnimDone( void )
	{
	Entity::CinematicAnimDone();								// Ensures entity level cinematic stuff is disabled
	movementSubsystem->setMovementType( MOVEMENT_TYPE_NORMAL );
	}



qboolean Actor::checkForwardDirectionClear( Conditional &condition )
   {
   return checkForwardDirectionClear(Q_atof(condition.getParm( 1 ) ));
   }

qboolean Actor::checkForwardDirectionClear(float dist)
   {
   trace_t trace;   

   Vector endPos;
   Vector startPos;
   Vector forward;
   Vector angles;

   startPos = origin;
   startPos.z += 32;
   
   angles = movementSubsystem->getAnimDir(); 
   angles = angles.toAngles();
   angles.AngleVectors( &forward );

   endPos = ( forward * dist) + startPos;

   trace = G_Trace(startPos, mins, maxs, endPos, NULL, edict->clipmask, false, "checkForwardDirectionClear" );

   if (trace.fraction == 1.0 )
		{
	   return ( movementSubsystem->CanWalkTo( trace.endpos, 0.0f, entnum ) );		
		}
   
   return false;     
   }

qboolean Actor::checkRearDirectionClear( Conditional &condition )
   {
   return checkRearDirectionClear(Q_atof(condition.getParm( 1 ) ));
   }

qboolean Actor::checkRearDirectionClear(float dist)
   {
   trace_t trace;   

   Vector endPos;
   Vector startPos;
   Vector forward;
   Vector angles;

   startPos = origin;
   startPos.z += 32;
   
   angles = movementSubsystem->getAnimDir(); 
   angles = angles.toAngles();
   angles[YAW] = AngleNormalize180(angles[YAW] + 180);
   angles.AngleVectors( &forward );
   
   endPos = ( forward * dist) + startPos;

   trace = G_Trace(startPos, mins, maxs, endPos, NULL, edict->clipmask, false, "checkForwardDirectionClear" );

   if (trace.fraction == 1.0 )
		{
	   return ( movementSubsystem->CanWalkTo( trace.endpos, 0.0f, entnum ) );		
		}
   
   return false;     
   
   }

qboolean Actor::checkLeftDirectionClear( Conditional &condition )
   {
   return checkLeftDirectionClear(Q_atof(condition.getParm( 1 ) ));
   }

qboolean Actor::checkLeftDirectionClear(float dist)
   {
   trace_t trace;   

   Vector endPos;
   Vector startPos;
   Vector left;
   Vector angles;

   startPos = origin;
   //startPos.z += 32;
   
   angles = movementSubsystem->getAnimDir(); 
   angles = angles.toAngles();
   angles.AngleVectors( NULL, &left, NULL );

   endPos = ( left * dist) + startPos;
   
   //trace = G_Trace(startPos, mins, maxs, endPos, NULL, edict->clipmask, false, "checkForwardDirectionClear" );
   trace = Trace( endPos , "CheckMyLeft" );
   //G_DebugLine( startPos, endPos, 1.0f, 1.0f, 1.0f, 1.0f );

   if (trace.fraction == 1.0 )
		 {
	   return ( movementSubsystem->CanWalkTo( trace.endpos, 0.0f, entnum ) );		
		 }
      
   
   return false;     
   
   }

qboolean Actor::checkRightDirectionClear( Conditional &condition )
   {
   return checkRightDirectionClear(Q_atof(condition.getParm( 1 ) ));
   }

qboolean Actor::checkRightDirectionClear(float dist)
   {
   trace_t trace;   

   Vector endPos;
   Vector startPos;
   Vector left;
   Vector angles;

   startPos = origin;
   //startPos.z += 16;
   
   angles = movementSubsystem->getAnimDir();  
   angles = angles.toAngles();

   angles[YAW] = AngleNormalize180(angles[YAW] + 180);
   angles.AngleVectors( NULL, &left, NULL );

   endPos = ( left * dist) + startPos;

   //trace = G_Trace(startPos, mins, maxs, endPos, NULL, edict->clipmask, false, "checkForwardDirectionClear" );
   trace = Trace( endPos , "CheckMyRight" );
   //G_DebugLine( startPos, endPos, 1.0f, 1.0f, 1.0f, 1.0f );

   if (trace.fraction == 1.0 )
		{
	   return ( movementSubsystem->CanWalkTo( trace.endpos, 0.0f, entnum ) );		
		 }
   
   return false;     
   
   }

qboolean Actor::checkbehaviorsuccess( Conditional &condition )
   {
   if ( behaviorCode == BEHAVIOR_SUCCESS )
      return true;

   return false;
   }

qboolean Actor::checkbehaviorfailed( Conditional &condition )
   {
   if ( behaviorCode == BEHAVIOR_FAILED                              ||
        behaviorCode == BEHAVIOR_FAILED_STEERING_BLOCKED_BY_ENEMY    ||
        behaviorCode == BEHAVIOR_FAILED_STEERING_BLOCKED_BY_CIVILIAN ||
        behaviorCode == BEHAVIOR_FAILED_STEERING_BLOCKED_BY_FRIEND   ||
        behaviorCode == BEHAVIOR_FAILED_STEERING_BLOCKED_BY_TEAMMATE ||
        behaviorCode == BEHAVIOR_FAILED_STEERING_BLOCKED_BY_WORLD    ||
        behaviorCode == BEHAVIOR_FAILED_STEERING_BLOCKED_BY_DOOR     ||
        behaviorCode == BEHAVIOR_FAILED_STEERING_CANNOT_GET_TO_PATH  ||
        behaviorCode == BEHAVIOR_FAILED_STEERING_NO_PATH             
        
      )
      return true;

   return false;
   }

void Actor::SetNodeID( Event *ev )
   {
   currentHelperNode.nodeID = ev->GetInteger( 1 );
   }

void Actor::SetFollowTarget( Event *ev )
   {
   Entity *ent;
   ent = NULL;

   ent = ev->GetEntity( 1 );

   if ( ent )
      followTarget.specifiedFollowTarget = ent;
   }

void Actor::SetSteeringDirectionPreference( Event *ev )
   {
	str preference = ev->GetString( 1 );
	if ( preference == "steer_left_always" )
		{
		_steeringDirectionPreference = STEER_LEFT_ALWAYS;
		}
	else if ( preference == "steer_randomly" )
		{
		_steeringDirectionPreference = STEER_RANDOMLY;
		}
	else if ( preference == "steer_best" )
		{
		_steeringDirectionPreference = STEER_RANDOMLY;
		}
	else 
		{
		_steeringDirectionPreference = STEER_RIGHT_ALWAYS;
		}
   }

void Actor::SetFollowRange( Event *ev )
   {
   followTarget.maxRangeIdle = ev->GetFloat( 1 );
   }

void Actor::SetFollowRangeMin( Event *ev )
	{
	followTarget.minRangeIdle = ev->GetFloat( 1 );
	}

void Actor::SetFollowCombatRange( Event *ev )
{
	followTarget.maxRangeCombat = ev->GetFloat( 1 );
}

void Actor::SetFollowCombatRangeMin( Event *ev )
{
	followTarget.minRangeCombat = ev->GetFloat( 1 );
}


qboolean Actor::checkLastState( Conditional &condition )
   {
   str lastStateName;
   lastStateName = condition.getParm( 1 );

   if ( !Q_stricmp( lastStateName.c_str() , lastState->getName() ) )
      return true;
   else
      return false;
   }

void Actor::SetTalkiness( Event *ev )
   {
   personality->SetTalkiness( ev->GetFloat( 1 ) );
   }

void Actor::SetTendency( Event *ev )
   {
   personality->SetTendency( ev->GetString( 1 ) , ev->GetFloat( 2 ) );
   }









void AI_DisplayInfo( void )
   {
   if ( ai_numactive->integer )
		{
		gi.Printf( "Active actors - %d\n", ActiveList.NumObjects() );
		}
   }




//
//=================================================================================================
//                               Context Dialog Functionality
//=================================================================================================
//



//
// Name:        InContext()
// Class:       Actor
//
// Description: Generates the proper event based on the context provided in the event
//
// Parameters:  Event *ev -- Event containing the context
//
// Returns:     None
//
void Actor::InContext( Event *ev )
{  
  str theContext = ev->GetString( 1 );
  bool useDefaultMinDist = false;

  if ( ev->NumArgs() > 1 )
	  useDefaultMinDist = ev->GetBoolean( 2 );
  
  InContext( theContext , useDefaultMinDist );
} 

void Actor::InContext( const str &theContext , bool useDefaultMinDist )
{
   Event *ignoreEvent;   
   Event *broadcastEvent;   
   str realDialog;
   float dialogLength;

   if ( !WantsToTalk() ) return;

   if ( GetActorFlag( ACTOR_FLAG_DIALOG_PLAYING ) ) return;
   
   if ( _nextContextTime > level.time ) return;

   if ( _ignoreNextContext )
	{
	   if ( !stricmp( theContext.c_str() , _nextContextToIgnore.c_str() ) )
		{
		_ignoreNextContext = false;		
		_nextContextToIgnore = "";
		return;
	   }
	}

	realDialog = FindDialog( this, DIALOG_TYPE_CONTEXT_INITIATOR, theContext );

	if ( !realDialog.length() )
		return;

	ignoreEvent = new Event ( EV_ContextDialog_IgnoreNextContext );
	ignoreEvent->AddInteger( 1 );
	ignoreEvent->AddString( theContext );
	groupcoordinator->SendEventToGroup( ignoreEvent , GetGroupID() );

	char localizedDialogName[MAX_QPATH];
	gi.LocalizeFilePath( realDialog, localizedDialogName );

	_nextContextTime = level.time + G_Random() + _contextInterval;

	dialogLength = gi.SoundLength( localizedDialogName );
	broadcastEvent = new Event ( EV_Actor_BroadcastDialog );
	broadcastEvent->AddString( theContext );
	PostEvent( broadcastEvent, dialogLength );


	if ( useDefaultMinDist )
		PlayDialog( this, DEFAULT_VOL, DEFAULT_MIN_DIST, realDialog.c_str() , NULL );
	else
		PlayDialog( this, DEFAULT_VOL, CONTEXT_WIDE_MIN_DIST, realDialog.c_str() , NULL );
	
}

//
// Name:        BroadcastDialog()
// Class:       Actor
//
// Description: Broadcasts the dialog to nearby actors so that they can "hear" it
//
// Parameters:  dialogContexts_t context -- The context
//              ContextDialogType_t contextType -- the context type
//
// Returns:     None
//
void Actor::BroadcastDialog(Event *ev)
	{
	Entity *ent;
	Actor *act;
	Actor *bestAct = NULL;
	Vector delta;
	float dist;
	float bestDist;
	str context = ev->GetString( 1 );
	str responseDialog;
	str bestResponseDialog;
	
	bestDist = SOUND_RADIUS;
	for( int i = 1; i <= SentientList.NumObjects(); i++ )
		{
		ent = SentientList.ObjectAt( i );
		if ( ( ent == this ) || ent->deadflag )
			{
			continue;
			}

		if ( ent->isSubclassOf( Actor ) )
			{
			act = (Actor*)ent;
			delta = origin - act->centroid;
			dist = delta.length();

			if ( dist <= SOUND_RADIUS && dist < bestDist )
				{
				if ( edict->areanum == ent->edict->areanum || gi.AreasConnected( edict->areanum, ent->edict->areanum ) )
					{
					responseDialog = act->FindDialog( act, DIALOG_TYPE_CONTEXT_RESPONSE, context );
					if ( responseDialog.length() )
						{
						bestAct = act;
						bestDist = dist;
						bestResponseDialog = responseDialog;
						}
					}
				}
		
			}
		}

	if ( bestAct )
		{
		//
		// Play the Response
		//
		bestAct->PlayDialog( bestAct, DEFAULT_VOL, -1.0f, bestResponseDialog.c_str() , NULL );
		}

	}



//
// Name:        WantsToTalk()
// Class:       Actor
//
// Description: Checks if the actor "wants" to talk -- based on his personality
//
// Parameters:  None
//
// Returns:     true or false
//
qboolean Actor::WantsToTalk()
   {
   return ( G_Random() <= personality->GetTalkiness() );
   }


qboolean Actor::checkGroupMememberRange( Conditional &condition )
   {
   Actor *act;   
   float  dist;   
   float  reqDist;
   Vector actToSelf;

   
   reqDist = Q_atof(condition.getParm( 1 ));

   for( int i = 1; i <= ActiveList.NumObjects(); i++ )   
      {
      act = ActiveList.ObjectAt( i );
      if ( act && act != this && act->GetGroupID() == GetGroupID() )
         {
         actToSelf = origin - act->origin;
         dist = actToSelf.length();

         if ( dist <= reqDist )
            {
            return true;
            }
         }

      }

   return false;
   }

qboolean Actor::checkActorType( Conditional &condition )
{
	str aType = condition.getParm( 1 );
	
	if ( !stricmp( aType.c_str() , "inanimate" ) )
		{
		if ( actortype == IS_INANIMATE )
			return true;
		else
			return false;
		}
	else if ( !Q_stricmp( aType.c_str() , "monster" ) )
		{
		if ( actortype == IS_MONSTER )
			return true;
		else
			return false;
		}
	else if ( !Q_stricmp( aType.c_str() , "enemy" ) )
		{
		if ( actortype == IS_ENEMY )
			return true;
		else
			return false;		
		}
	else if ( !Q_stricmp( aType.c_str() , "civilian" ) )
		{
		if ( actortype == IS_CIVILIAN )
			return true;
		else
			return false;		
		}
	else if ( !Q_stricmp( aType.c_str() , "friend" ) )
		{
		if ( actortype == IS_FRIEND )
			return true;
		else
			return false;		
		}
	else if ( !Q_stricmp( aType.c_str() , "animal" ) )
		{
		if ( actortype == IS_ANIMAL )
			return true;
		else
			return false;	
		}
	else if ( !Q_stricmp( aType.c_str() , "teammate" ) )
	{
		if ( actortype == IS_TEAMMATE )
			return true;
		else
			return false;
	}
	
	return false;
}

qboolean Actor::checkIsTeammate( Conditional &condition )
{
	if ( actortype == IS_TEAMMATE )
		return true;
	else
		return false;
}

qboolean Actor::checkHaveActiveWeapon( Conditional &condition )
{
	return combatSubsystem->HaveWeapon();
}

qboolean Actor::checkWeaponIsMelee( Conditional &condition )
{
	return combatSubsystem->WeaponIsFireType( FT_MELEE );
}

qboolean Actor::checkWeaponChanged( Conditional &condition )
{
	return ( state_flags & STATE_FLAG_CHANGED_WEAPON );
}

//----------------------------------------------------------------
// Name:			FindActorByName
// Class:			Actor
//
// Description:		Goes through the ActiveList and finds an actor with
//					the matching name.
//
// Parameters:		const str &name -- The name
//
// Returns:			Actor pointer, or NULL if it's not found
//----------------------------------------------------------------
Actor* Actor::FindActorByName(const str &charName)
{
	int i;
	Actor *act;
	for ( i=1; i<=ActiveList.NumObjects(); i++ )
		{
		act = ActiveList.ObjectAt(i);
		if ( !act )
			continue;

		if ( act->targetname == charName )
			return act;
		}

	return NULL;
}

//----------------------------------------------------------------
// Name:			setDialogMorphMult
// Class:			Actor
//
// Description:		Sets the multiplier for all dialog morphs for this actor
//
// Parameters:		Event *ev				- contains, float dialogMorphMultiplier
//
// Returns:			none
//----------------------------------------------------------------
void Actor::setDialogMorphMult( Event *ev )
{
	_dialogMorphMult = ev->GetFloat( 1 );
}

//--------------------------------------------------------------
// Name:		canBeDamageBy()
// Class:		Actor
//
// Description:	Checks if we can be damaged by the specified
//              MeansOfDeath
//
// Parameters:	meansOfDeath_t MeansOfDeath
//
// Returns:		
//--------------------------------------------------------------
bool Actor::canBeDamagedBy(meansOfDeath_t MeansOfDeath)
{
	float resistance;
	resistance = GetResistanceModifier( MeansOfDeath );

	if ( resistance >= 100.0 )
		return false;

	if ( currentBaseArmor )
		{
		return currentBaseArmor->CanBeDamagedBy( MeansOfDeath );
		}

	return true;
}

//--------------------------------------------------------------
// Name:		ForceSetClip
// Class:		Actor
//
// Description:	Forces the actor's mask and contents to be 
//				"Set" type.  This will need to change to be
//				a group type mask when more group stuff is 
//				implemented
//
// Parameters:	Event *ev
//	
// Returns:		None
//--------------------------------------------------------------
void Actor::ForceSetClip( Event *ev )
{
	edict->contents = CONTENTS_SETCLIP ;
	edict->clipmask = MASK_SETCLIP ;
}


//--------------------------------------------------------------
// Name:		checkCountOfIdenticalNamesInGroup()
// Class:		Actor
//
// Description:	Converts the checkvalue imbeded in the conditional
//				into an integer then passes it on to another
//				checkCountOfIdenticalNamesInGroup()
//
// Parameters:	Conditional &condition
//
// Returns:		true or false;
//--------------------------------------------------------------
qboolean Actor::checkCountOfIdenticalNamesInGroup( Conditional &condition )
{
	int checkValue;
	str checkName;

	checkName = condition.getParm( 1 );
	checkValue = atoi(condition.getParm( 2 ));

	return checkCountOfIdenticalNamesInGroup( checkName , checkValue );
}


//--------------------------------------------------------------
// Name:		checkCountOfIdentcialNamesInGroup()
// Class:		Actor
//
// Description:	Checks if the number of group members with the same
//				name as this actor is LESS than the number
//				passed into the conditional
//
// Parameters:	Conditional &condition
//
// Returns:		true or false;
//--------------------------------------------------------------
qboolean Actor::checkCountOfIdenticalNamesInGroup( const str &checkName , int checkValue )
{
	ActorGroup* group;	
	int count;

	group = (ActorGroup*)groupcoordinator->GetGroup( GetGroupID() );
	
	if ( !group )
		return true;

	count = group->CountMembersWithThisName( checkName );

	if ( count < checkValue )
		return true;

	return false;
}

qboolean Actor::checkCanAttackEnemy(Conditional &condition)
{
	return checkCanAttackEnemy();
}

qboolean Actor::checkCanAttackEnemy()
{
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

   return combatSubsystem->CanAttackTarget( currentEnemy );
}


//--------------------------------------------------------------
// Name:		checkGroupAttackerCount
// Class:		Actor
//
// Description:	Returns true if the number attacking is less than the number
//				passed in.  False otherwise.
//
// Parameters:	Conditional &condition
//
// Returns:		true or false;
//--------------------------------------------------------------
qboolean Actor::checkGroupAttackerCount( Conditional &condition )
{
	return checkGroupAttackerCountForEntity( condition, NULL );
}


//--------------------------------------------------------------
// Name:		SetBehaviorPackage()
// Class:		Actor
//
// Description:	Calls SetBehaviorPackage()
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SetBehaviorPackage( Event *ev )
{
	SetBehaviorPackage(ev->GetString( 1 ) );	
}

//--------------------------------------------------------------
// Name:		SetBehaviorPackage()
// Class:		Actor
//
// Description:	Attempts to set the requested behavior package
//
// Parameters:	const str &packageName
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SetBehaviorPackage( const str &packageName )
{
	if ( !masterstatemap )
	{
	assert ( masterstatemap );
	gi.WDPrintf( "You cannot set a behavior package on actor %s because it does not have a masterstatemap, please report this to the AI Programmer\n" , targetname.c_str() );
	return;
	}

	if ( !stricmp( packageName.c_str() , "auto" ) )
		{
		SetMasterState( "START" );
		}
	else
		{
		SetMasterState( "SCRIPTED" );
		strategos->SetBehaviorPackage( packageName );
		}
	
}

//--------------------------------------------------------------
// Name:		UseBehaviorPackage()
// Class:		Actor
//
// Description:	Calls UseBehaviorPackage()
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::UseBehaviorPackage( Event *ev )
{
	UseBehaviorPackage(ev->GetString( 1 ) );
}

//--------------------------------------------------------------
// Name:		UseBehaviorPackage()
// Class:		Actor
//
// Description:	Tells the Strategos to set the requested
//				behavior packaged
//
// Parameters:	const str &packageName
//
// Returns:		None
//--------------------------------------------------------------
void Actor::UseBehaviorPackage( const str &packageName )
{
	strategos->SetBehaviorPackage( packageName );
}

//--------------------------------------------------------------
// Name:		ChildUseBehaviorPackage()
// Class:		Actor
//
// Description:	Calls UseBehaviorPackage()
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::ChildUseBehaviorPackage( Event *ev )
{
	ChildUseBehaviorPackage(ev->GetString( 1 ) , ev->GetString( 2 ) );
}


//--------------------------------------------------------------
//
// Name:			GetAttachedChildActor
// Class:			Actor
//
// Description:		Gets an attached child actor by name
//
// Parameters:		const str& childName -- Child actor to find
//
// Returns:			Actor* -- The child or NULL if not found.
//
//--------------------------------------------------------------
Actor* Actor::GetAttachedChildActor( const str& childName )
{
	int num;
	Entity *child = 0;
	Actor *childActor = 0;

	if ( !bind_info )
		return NULL;

	num			= bind_info->numchildren;	
	child		= NULL;
	childActor	= NULL;

	for ( int i=0; i < MAX_MODEL_CHILDREN; i++ )
		{
		if ( bind_info->children[i] == ENTITYNUM_NONE )
			continue;

		child = ( Entity * )G_GetEntity( bind_info->children[i] );

		if ( !stricmp(child->TargetName() , childName.c_str() ) )
			{
			if ( child->isSubclassOf(Actor) )
				childActor = (Actor*)child;

			if ( childActor )
				return childActor;
			}
		}

	return NULL;
}

//--------------------------------------------------------------
// Name:		ChildUseBehaviorPackage()
// Class:		Actor
//
// Description:	Tells the Strategos to set the requested
//				behavior packaged
//
// Parameters:	const str &packageName
//
// Returns:		None
//--------------------------------------------------------------
void Actor::ChildUseBehaviorPackage( const str &childName , const str &packageName )
{
	Actor *childActor = 0;
	
	childActor = GetAttachedChildActor(childName);
	if ( childActor )
		childActor->SetBehaviorPackage( packageName );
}


//--------------------------------------------------------------
// Name:		ChildSetAnim()
// Class:		Actor
//
// Description:	Calls ChildSetAnim()
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::ChildSetAnim( Event *ev )
{
	ChildSetAnim(ev->GetString( 1 ) , ev->GetString( 2 ) );
}


//--------------------------------------------------------------
// Name:		ChildSuicide()
// Class:		Actor
//
// Description:	Calls ChildSetAnim()
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::ChildSuicide( Event *ev )
{
	Actor *childActor = 0;
	str childName = ev->GetString( 1 );
	
	childActor = GetAttachedChildActor(childName);
	if ( childActor )
		childActor->ProcessEvent(EV_Actor_Suicide);

}

//--------------------------------------------------------------
// Name:		ChildSetAnim()
// Class:		Actor
//
// Description:	Tells the Strategos to set the requested
//				anim
//
// Parameters:	const str &childName -- Child to find
//				const str &animName -- Name of anim to set
//
// Returns:		None
//--------------------------------------------------------------
void Actor::ChildSetAnim( const str &childName , const str &animName )
{
	Actor *childActor = 0;
	
	childActor = GetAttachedChildActor(childName);
	if ( childActor )
		childActor->SetAnim(animName);
}


//--------------------------------------------------------------
// Name:		WhatsWrong()
// Class:		Actor
//
// Description:	Reports the failure condition for the current behavior
//				to the console
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::WhatsWrong( Event *ev )
{
	gi.Printf( "\n------------------------------------------" );

	
	if ( !behaviorFailureReason.length() )
		gi.Printf( "\nNo Failure Reason given for behavior %s\n", currentBehavior.c_str() );			
	else
		gi.Printf( "\nReason: %s" , behaviorFailureReason.c_str() );		


	
	gi.Printf( "\n------------------------------------------" );

}

//--------------------------------------------------------------
// Name:		WhatAreYouDoing()
// Class:		Actor
//
// Description:	Debug Function that can be called from the console
//				to give us state information on this actor
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::WhatAreYouDoing( Event *ev )
{
	str tName;
	tName = targetname;
	if ( !tName.length() )
		tName = "None";

	gi.Printf( "\n-----------------------------------------------" );
	gi.Printf( "\nTargetName : %s\n" , tName.c_str()               );
	gi.Printf( "\n-----------------------------------------------" );
	
	if ( masterstatemap )
		{
		PrintMasterStateInfo();
		PrintBehaviorPackageInfo();
		}
	else
		{
		gi.Printf( "\nNo Master State" );
		gi.Printf( "\n" );
		
		if ( statemap )
			PrintStateMapInfo();
		else
			gi.Printf( "\nNo State Map\n" );
		}

	gi.Printf( "\n-----------------------------------------------" );
}

//--------------------------------------------------------------
// Name:		PrintMasterStateInfo()
// Class:		Actor
//	
// Description:	Prints information about the MasterState in the console
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
void Actor::PrintMasterStateInfo()
{
	gi.Printf( "\nMasterState Information:"                                      );
	gi.Printf( "\nMasterState File: %s"          , masterstatemap->Filename()    );
	gi.Printf( "\nMasterState Current State: %s" , currentMasterState->getName() );
	gi.Printf( "\nMasterState Last State: %s"    , lastMasterState->getName()    );
	gi.Printf( " \n" );	
	gi.Printf( " \n" );	

}

//--------------------------------------------------------------
// Name:		PrintBehaviorPackageInfo()
// Class:		Actor
//
// Description:	Prints information about the BehaviorPackage in the console
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
void Actor::PrintBehaviorPackageInfo()
{
	gi.Printf( "\nBehaviorPackage Information:"                                                 );
	gi.Printf( "\nCurrent Behavior Package Name: %s"  , packageManager->GetCurrentPackageName().c_str() );

	if ( currentState )
		gi.Printf( "\nCurrent Behavior Package State: %s" , currentState->getName()                 );
	else
		gi.Printf( "\nCurrent Behavior Package State: !!!!!NULL!!!!!");

	gi.Printf( "\nLast Behavior Package State: %s"    , lastState->getName()                    );
	gi.Printf( " \n" );	
	gi.Printf( " \n" );	
}

//--------------------------------------------------------------
// Name:		PrintStateMapInfo()
// Class:		Actor
//
// Description:	Prints information about the state map in the console
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
void Actor::PrintStateMapInfo()
{
	gi.Printf( "\nState Map Information: "                      );
	gi.Printf( "\nState Map File: %s" , statemap->Filename()    );
	gi.Printf( "\nCurrent State: %s"  , currentState->getName() );
	gi.Printf( "\nLast State: %s"     , lastState->getName()    );
	gi.Printf( " \n" );	
	gi.Printf( " \n" );	
}

//--------------------------------------------------------------
// Name:		SetCombatTraceInterval()
// Class:		Actor
//
// Description:	Sets how often the actor will re-trace when doing 
//				a can_attack type of check
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SetCombatTraceInterval( Event *ev )
{
	combatSubsystem->SetTraceInterval( ev->GetFloat( 1 ) );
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

//--------------------------------------------------------------
// Name:		GroupMemberInjured()
// Class:		Actor
//
// Description:	Appropriately sets the ACTOR_FLAG_GROUPMEMBER_INJURED flag
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::GroupMemberInjured( Event *ev )
{
	bool injured = ev->GetBoolean( 1 );

	if ( injured )
		SetActorFlag( ACTOR_FLAG_GROUPMEMBER_INJURED , true );
	else
		SetActorFlag( ACTOR_FLAG_GROUPMEMBER_INJURED , false );
}



//--------------------------------------------------------------
// Name:		StrictlyFollowPath()
// Class:		Actor
//
// Description:	Appropriately sets the ACTOR_FLAG_STRICTLY_FOLLOW_PATHS flag
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::StrictlyFollowPath( Event *ev )
{
	SetActorFlag( ACTOR_FLAG_STRICTLY_FOLLOW_PATHS , ev->GetBoolean( 1 ) );
}



//--------------------------------------------------------------
//
// Name:			IsFinishable
// Class:			Actor
//
// Description:		Checks to see if this is a 'finishable' actor
//
// Parameters:		None
//
// Returns:			True if so, false otherwise.
//
//--------------------------------------------------------------
bool Actor::IsFinishable()
{
	// More conditions?  Non-hardcoded min health?
	if ( health > 0 && health < 30 )
		return true;
	return false;
}

//--------------------------------------------------------------
//
// Name:			UseWeaponDamage
// Class:			Actor
//
// Description:		Causes the MeleeEvent to use the damage from the
//					weapon in the specified hand
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Actor::UseWeaponDamage( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		_useWeaponDamage = WeaponHandNameToNum(ev->GetString( 1 ));
	else
		_useWeaponDamage = WEAPON_RIGHT;

	if ( ev->NumArgs() > 1 )
	{
		if ( !ev->GetBoolean( 2 ) )
			_useWeaponDamage = WEAPON_ERROR;
	}
}

//--------------------------------------------------------------
// Name:		HelperNodeCommand()
// Class:		Actor
//
// Description:	Takes the event from the helper node
//				and passes it on to the behavior for
//				it to deal with
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::HelperNodeCommand( Event *ev )
{
}

//--------------------------------------------------------------
// Name:		SetIgnoreNextContext()
// Class:		Actor
//
// Description:	Sets the _ignoreNextContext flag
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SetIgnoreNextContext( Event *ev )
{
	_ignoreNextContext = ev->GetBoolean( 1 );
	_nextContextToIgnore = ev->GetString( 2 );
}

void Actor::EvaluateEnemies( Event *ev )
{
	if ( !enemyManager->IsLockedOnCurrentEnemy() )		
		enemyManager->FindHighestHateEnemy();		
}

void Actor::ForgetEnemies( Event* ev )
{
	if( enemyManager )
	{
		enemyManager->ClearCurrentEnemy();
		enemyManager->ClearHateList();
	}
}


//==============================================================
// Controller functions
//==============================================================


//===============================================================
// Name:		RequestControl
// Class:		Actor
//
// Description:	Requests control of the actor from a listener.  If
//				the actor is not under control, the request is granted.
//				If the actor is under control, but the previous 
//				request was not exclusive, then the previous controller
//				loses control, is notified of this, and the new
//				controller takes over.
//
//				If the previous controller did take exclusive control,
//				this request is denied.
//
//				I considered adding ACTOR_CONTROL_SHARED, but decided
//				I'll wait on that until its needed.
// 
// Parameters:	Listener*			-- the controller
//				ActorControlType	-- one of:
//								Actor::ACTOR_CONTROL_AUTO_RELEASE
//								Actor::ACTOR_CONTROL_LOCKED
//
// Returns:		bool		-- true if the request was granted.
// 
//===============================================================
bool Actor::RequestControl
(
	Listener			*controller,
	ActorControlType	 controlType
)
{
	if ( !_controller )
	{
		_controller		= controller ;
		_controlType	= controlType ;
		return true ;
	}

	if ( _controlType != ACTOR_CONTROL_LOCKED )
	{
		Event *ev = new Event( EV_Actor_ControlLost );
		_controller->ProcessEvent( ev );
		_controller = controller ;
		return true ;
	}

	return false ;
}


//===============================================================
// Name:		ReleaseControl
// Class:		Actor
//
// Description: Releases control of an actor by a controller.  This
//				request is only denied if the requester is not the
//				controller.
// 
// Parameters:	Listener*	-- the controller releasing control.
//
// Returns:		bool		-- true unless requester is not controller,
//							   or actor isn't under control. 
// 
//===============================================================
bool Actor::ReleaseControl
(
	Listener	*controller
)
{
	if ( !_controller )					return false ;
	if ( _controller != controller )	return false ;

	_controller		= 0 ;
	_controlType	= ACTOR_CONTROL_NONE ;
	return true ;
}

//--------------------------------------------------------------
// Name:		SetMaxHeadYaw()
// Class:		Actor
//
// Description:	Sets the max head yaw for the headwatcher class
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SetMaxHeadYaw( Event *ev )
{
	headWatcher->SetMaxHeadYaw( ev->GetFloat( 1 ) );
}

//--------------------------------------------------------------
// Name:		SetMaxHeadPitch()
// Class:		Actor
//
// Description:	Sets the max head pitch for the headwatcher class
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SetMaxHeadPitch( Event *ev )
{
	headWatcher->SetMaxHeadPitch( ev->GetFloat( 1 ) );
}


//--------------------------------------------------------------
// Name:		LoadPostureStateMachine()
// Class:		Actor
//
// Description:	Creates a new Posture State Machine
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::LoadPostureStateMachine( Event *ev )
{
	bool loading;
	if ( ev->NumArgs() > 1 )
		loading = ev->GetBoolean( 2 );
	else
		loading = false;

	postureController->setPostureStateMap( ev->GetString( 1 ) , loading );
}

//--------------------------------------------------------------
// Name:		PostureAnimDone()
// Class:		Actor
//
// Description:	Event Handler for the completion of a posture animation
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::PostureAnimDone( Event *ev )
{
	SetActorFlag(ACTOR_FLAG_POSTURE_ANIM_DONE , true );
}

//--------------------------------------------------------------
// Name:		checkRequestedPosture()
// Class:		Actor
//
// Description:	Queries the posture controller to compare the current
//				posture state name with the requested posture state
//				name
//
// Parameters:	Conditional &condition
//
// Returns:		true or false
//--------------------------------------------------------------
qboolean Actor::checkRequestedPosture( Conditional &condition )
{
	str postureName = condition.getParm( 1 );
	str requestedPostureName = postureController->getRequestedPostureName();

	if ( postureName == requestedPostureName )
		return true;

	return false;		
}

//--------------------------------------------------------------
// Name:		checkPostureAnimDone()
// Class:		Actor
//
// Description:	Checks the Posture Anim Done Flag
//
// Parameters:	Conditional &condition
//
// Returns:		true or false
//--------------------------------------------------------------
qboolean Actor::checkPostureAnimDone( Conditional &condition )
{
	return GetActorFlag(ACTOR_FLAG_POSTURE_ANIM_DONE );
}

//--------------------------------------------------------------
// Name:		checkDamageThresholdExceeded()
// Class:		Actor
//
// Description:	Calls checkDamageThresholdExceeded()
//
// Parameters:	Conditional &condition
//
// Returns:		true or false
//--------------------------------------------------------------
qboolean Actor::checkDamageThresholdExceeded( Conditional &condition )
{
	return checkDamageThresholdExceeded();
}

//--------------------------------------------------------------
// Name:		checkDamageThresholdExceeded()
// Class:		Actor
//
// Description:	Checks if the amount of damage taken exceeds
//				the amount of damage allowed in a specified
//				amount of time
//
// Parameters:	None
//
// Returns:		true or false
//--------------------------------------------------------------
qboolean Actor::checkDamageThresholdExceeded()
{
	return state_flags & STATE_FLAG_DAMAGE_THRESHOLD_EXCEEDED;	
}

//--------------------------------------------------------------
// Name:		checkhealthpercent()
// Class:		Actor
//
// Description:	Checks if the health is at or below the
//				given percent ( in whole numbers )
//				example:  50 is 50% 
//
// Parameters:	Conditional &condition
//
// Returns:		true or false
//--------------------------------------------------------------
qboolean Actor::checkhealthpercent( Conditional &condition )
{
	float percent = (.01 ) * Q_atof( condition.getParm( 1 ) );
	
	return ( health <= ( percent * max_health ) );
}

//--------------------------------------------------------------
// Name:		checkHelperNodeWithFlagInRange()
// Class:		Actor
//
// Description:	Calls checkHelperNodeWithFlagInRange()
//
// Parameters:	Conditional &condition
//
// Returns:		true or false
//--------------------------------------------------------------
qboolean Actor::checkHelperNodeWithFlagInRange( Conditional &condition )
{
	str flagName = condition.getParm( 1 );
	float range = Q_atof(condition.getParm( 2 ) );

	return checkHelperNodeWithFlagInRange( flagName , range );
}

//--------------------------------------------------------------
// Name:		checkHelperNodeWithFlagInRange()
// Class:		Actor
//
// Description:	Checks if a helper node with a specified flag 
//				is within a specified range of the actor
//
// Parameters:	const str &flag
//				float range
//
// Returns:		true or false
//--------------------------------------------------------------
qboolean Actor::checkHelperNodeWithFlagInRange( const str &flag, float range )
{
	int mask;
	mask = HelperNode::GetHelperNodeMask( flag );

	return HelperNode::isHelperNodeInRange( *this , mask , range );
}

//--------------------------------------------------------------
// Name:		SendEventToGroup()
// Class:		Actor
//
// Description:	Sends an event to the Actor's group
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SendEventToGroup( Event *ev )
{
	int parmCount = ev->NumArgs();
	str eventToSend = ev->GetString( 1 );

	Event *event = new Event( eventToSend.c_str() );

	for ( int i = 2 ; i <= parmCount ; i++ )
		{
		event->AddToken( ev->GetToken( i ) );
		}

	groupcoordinator->SendEventToGroup( event , GetGroupID() );
}

//--------------------------------------------------------------
// Name:		checkEnemyWeaponNamed()
// Class:		Actor
//
// Description:	Calls checkEnemyWeaponNamed
//
// Parameters:	Conditional &condition
//
// Returns:		true or false
//--------------------------------------------------------------
qboolean Actor::checkEnemyWeaponNamed( Conditional &condition )
{
	str weaponName = condition.getParm( 1 );
	return checkEnemyWeaponNamed( weaponName );
	
}

//--------------------------------------------------------------
// Name:		checkEnemyWeaponNamed()
// Class:		Actor	
//
// Description:	Checks if the Actor's current enemy is using
//				a weapon with the specified name
//
// Parameters:	const str &anme
//
// Returns:		true or false
//--------------------------------------------------------------
qboolean Actor::checkEnemyWeaponNamed( const str& name )
{
	Entity *enemy;
	enemyManager->FindHighestHateEnemy();
	enemy = enemyManager->GetCurrentEnemy();

	if ( enemy )
	{
		if ( enemy->isSubclassOf( Actor ) )
		{
		Actor *act;
		act = (Actor*)enemy;
		return act->combatSubsystem->UsingWeaponNamed( name );
		}

		if ( enemy->isSubclassOf( Player ) )
		{
		Player *player;
		Weapon *pWeapon;
		player = (Player*)enemy;

		pWeapon = player->GetActiveWeapon(WEAPON_DUAL);
		if ( pWeapon && pWeapon->getName() == name )
			return true;

		pWeapon = player->GetActiveWeapon(WEAPON_LEFT);		
		if ( pWeapon && pWeapon->getName() == name )
			return true;

		pWeapon = player->GetActiveWeapon(WEAPON_RIGHT);
		if ( pWeapon && pWeapon->getName() == name )
			return true;

		}
	}

	return false;

}


//--------------------------------------------------------------
// Name:		checkPlayerWeaponNamed()
// Class:		Actor
//
// Description:	Calls checkEnemyWeaponNamed
//
// Parameters:	Conditional &condition
//
// Returns:		true or false
//--------------------------------------------------------------
qboolean Actor::checkPlayerWeaponNamed( Conditional &condition )
{
	str weaponName = condition.getParm( 1 );
	return checkPlayerWeaponNamed( weaponName );
	
}

//--------------------------------------------------------------
// Name:		checkPlayerWeaponNamed()
// Class:		Actor	
//
// Description:	Checks if the Actor's current enemy is using
//				a weapon with the specified name
//
// Parameters:	const str &anme
//
// Returns:		true or false
//--------------------------------------------------------------
qboolean Actor::checkPlayerWeaponNamed( const str& name )
{
	Player *player;
	player = GetPlayer ( 0 );

	if ( player )
	{
		Weapon *pWeapon;

		pWeapon = player->GetActiveWeapon(WEAPON_DUAL);
		if ( pWeapon && pWeapon->getName() == name )
			return true;

		pWeapon = player->GetActiveWeapon(WEAPON_LEFT);		
		if ( pWeapon && pWeapon->getName() == name )
			return true;

		pWeapon = player->GetActiveWeapon(WEAPON_RIGHT);
		if ( pWeapon && pWeapon->getName() == name )
			return true;
	}

	return false;

}

//--------------------------------------------------------------
// Name:		GroupAttack()
// Class:		Actor
//
// Description: Sends an attack event to the Actor's group
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::GroupAttack( Event *ev )
{
	Event *attackEvent;
	Entity *enemy;
	bool force = false;

	enemy = enemyManager->GetCurrentEnemy();
	if ( !enemy )
		return;

	if ( ev->NumArgs() > 0 )
		force = ev->GetBoolean( 1 );

	attackEvent = new Event(EV_Actor_Attack);
	attackEvent->AddEntity( enemy );
	attackEvent->AddInteger( force );

	groupcoordinator->SendEventToGroup( attackEvent, GetGroupID() ); 

}

//--------------------------------------------------------------
// Name:		GroupAttack()
// Class:		Actor
//
// Description: Sends an attack event to the Actor's group
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::GroupActorType( Event *ev )
{
	Event *typeEvent;
	str type;

	typeEvent = new Event(EV_Actor_SetActorType);
	typeEvent->AddString( ev->GetString( 1 ) );
	
	groupcoordinator->SendEventToGroup( typeEvent, GetGroupID() ); 

}

//--------------------------------------------------------------
// Name:		checkEnemyWithinRange()
// Class:		Actor
//
// Description:	Calls checkEnemyWithinRange()
//	
// Parameters:	Conditional &condition
//
// Returns:		true or false
//--------------------------------------------------------------
qboolean Actor::checkEnemyWithinRange( Conditional &condition )
{
	return checkEnemyWithinRange( Q_atof(condition.getParm( 1 ) ) , Q_atof(condition.getParm(2) ) );		
}

//--------------------------------------------------------------
// Name:		checkEnemyWithinRange()
// Class:		Actor
//
// Description:	Checks if the linear distance to the actors enemy is 
//				greater than or equal to the min AND less than or equal 
//				to the max
//
// Parameters:	float min
//				float max
//
// Returns:		true or false
//--------------------------------------------------------------
qboolean Actor::checkEnemyWithinRange( float min , float max )
{
	float dist = enemyManager->GetDistanceFromEnemy();

	return ( dist <= max && dist >= min );
}

qboolean Actor::checkhealthpercentinrange( Conditional &condition )
{
	float minpercent = (.01 ) * Q_atof( condition.getParm( 1 ) );
	float maxpercent = (.01 ) * Q_atof( condition.getParm( 2 ) );
	
	return ( (health >= ( minpercent * max_health ) && (health <= ( maxpercent * max_health ) ) ) );
}

void Actor::PrintDebugMessage( Event *ev )
{
	str msg = ev->GetString( 1 );
	gi.WDPrintf( "\n--------------------------------------------------------------\n" );
	gi.WDPrintf( msg + "\n" );
	gi.WDPrintf( "--------------------------------------------------------------\n" );
		
}

qboolean Actor::checkAttacked( Conditional &condition )
{
	return checkAttacked();
}

qboolean Actor::checkAttacked()
{
	return state_flags & STATE_FLAG_ATTACKED;	
}

qboolean Actor::checkAttackedByPlayer( Conditional &condition )
{
	return checkAttackedByPlayer();
}

qboolean Actor::checkAttackedByPlayer()
{
	return state_flags & STATE_FLAG_ATTACKED_BY_PLAYER;
}

qboolean Actor::checkShowPain( Conditional &condition )
{
	return checkShowPain();
}

qboolean Actor::checkShowPain()
{
	return state_flags & STATE_FLAG_SHOW_PAIN;
}

qboolean Actor::checkPropEnemyRange( Conditional &condition )
{
	str propname;
	str objname = condition.getParm( 1 );
	if ( condition.numParms() > 1 )
		propname = condition.getParm( 2 );

	return checkPropEnemyRange( objname , propname );
}

qboolean Actor::checkPropEnemyRange( const str& objname , const str& propname )
{
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	str scopestr = getArchetype() + "." + objname;
	if ( !gpm->hasObject(scopestr) )
		return false;

	float range;
	if ( propname.length() )
		range = gpm->getFloatValue(scopestr, propname);
	else
		range = gpm->getFloatValue(scopestr, "value");

		// Get our current enemy
	Entity *currentEnemy;

	currentEnemy = enemyManager->GetCurrentEnemy();

	if ( !currentEnemy )
		enemyManager->FindHighestHateEnemy();
	
	currentEnemy = enemyManager->GetCurrentEnemy();

	if ( !currentEnemy )
		enemyManager->FindHighestHateEnemy();

	if ( !currentEnemy )
		return false;

	return EntityInRange( currentEnemy, range, 0, 0 , false );	
}

void Actor::processGameplayData( Event *ev )
{

	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	if ( !gpm->hasObject(getArchetype()) )
		return;

	str objname = getArchetype();
	
	// Grab our FOV From the GPD	
	if ( gpm->hasProperty(objname, "fov") )
		sensoryPerception->SetFOV( gpm->getFloatValue( objname , "fov" ));

	// Grab our PlayerHateModifier
	
	// Grab our VisionDistance
	if ( gpm->hasProperty(objname, "visiondistance" ) )
		sensoryPerception->SetVisionDistance( gpm->getFloatValue( objname , "visiondistance" ) );
}

void Actor::SelectNextEnemy( Event* ev )
{
	enemyManager->FindNextEnemy();
}

void Actor::SelectClosestEnemy( Event *ev )
{
	enemyManager->FindClosestEnemy();
}


//--------------------------------------------------------------
// Name:		checkCurrentEnemyGroupAttackerCount
// Class:		Actor
//
// Description:	Returns true if the number of actors in this actor's group that 
//	are attacking current enemy is less than the number passed in.  False otherwise.
//
// Parameters:	Conditional &condition
//
// Returns:		true or false;
// 
//--------------------------------------------------------------
qboolean Actor::checkCurrentEnemyGroupAttackerCount( Conditional &condition )
{
	Entity* e = enemyManager->GetCurrentEnemy();
	return checkGroupAttackerCountForEntity( condition, e );
}


//--------------------------------------------------------------
// Name:		checkGroupAttackerCountForEntity
// Class:		Actor
//
// Note:		This is a helper function for checkEnemyAttackerCount and checkEnemyGroupCount
//
// Description:	Returns true if the number of actors in this actor's group that 
//	are attacking passed enemy is less than the number passed in.  False otherwise.
//
// Parameters:	Conditional& condition
//				Entity* attackTarget - pass NULL to signify any attack target is OK; 
//										i.e., count how many of my groupmates are attacking at all.
//
// Returns:		true or false;
// 
//--------------------------------------------------------------
qboolean Actor::checkGroupAttackerCountForEntity( Conditional& condition, Entity* attackTarget )
{
	int checkValue = atoi(condition.getParm( 1 ));
	
	return checkGroupAttackerCountForEntity( checkValue , attackTarget );
}

qboolean Actor::checkGroupAttackerCountForEntity( int checkValue, Entity* attackTarget )
{
	int count;
	ActorGroup* group;	
	
	group = (ActorGroup*)groupcoordinator->GetGroup( GetGroupID() );
	
	if ( !group )
		return true;

	count = group->CountMembersAttackingEnemy( attackTarget );

	if ( count < checkValue )
		return true;

	return false;
}

void Actor::SetGroupDeathThread( Event *ev )
{
	groupcoordinator->SetGroupDeathThread( ev->GetString( 1 ) , GetGroupID() );
}

qboolean Actor::checkHaveBestWeapon( Conditional &condition )
{
	return checkHaveBestWeapon();
}

qboolean Actor::checkHaveBestWeapon()
{
	str bestWeaponName;
	float powerRating;
	str currentPostureState;
	Entity *currentEnemy;
	Weapon *bestWeapon;

	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return true;

	//First Check if our current weapon is useless
	powerRating = combatSubsystem->GetActiveWeaponPowerRating( currentEnemy );
	if ( powerRating < .05 )
		{
		//Put WeaponUseless Context Here		
		}

	bestWeapon = combatSubsystem->GetBestAvailableWeapon( currentEnemy );
	if( !bestWeapon )
		return false;

	if ( combatSubsystem->GetActiveWeaponName() == bestWeapon->getName() )
		return true;

	return false;

}

qboolean Actor::checkPosture( Conditional &condition )
{
	return checkPosture( condition.getParm( 1 ) );
}

qboolean Actor::checkPosture( const str &postureName )
{
	if ( postureController->getCurrentPostureName() == postureName )
		return true;

	return false;
}

qboolean Actor::checkAnyEnemyInRange( Conditional &condition )
{
	float range = Q_atof( condition.getParm( 1 ) );
	return checkAnyEnemyInRange( range );
}

qboolean Actor::checkAnyEnemyInRange( float range )
{
	return enemyManager->IsAnyEnemyInRange( range );
}

void Actor::SetAnimSet( Event *ev )
{
	SetAnimSet(ev->GetString( 1 ) );
}

void Actor::SetAnimSet( const str& animSet )
{
	animset = animSet;
}

void Actor::SetSelfDetonateModel ( Event * ev )
{
	explosionModel = ev->GetString ( 1 );
}


const str& Actor::GetAnimSet()
{
	return animset;
}

const str Actor::GetStateVar( const str& varName )
{
	StateVar			*checkVar = 0;
		
	for (int i = 1; i <= stateVarList.NumObjects() ; i++ )
		{
		checkVar = stateVarList.ObjectAt( i );
		if( checkVar->varName == varName )
			{
				return checkVar->varValue;
			}
		}
	
	return "";
}

void Actor::ClearTorsoAnim( Event *ev )
{
	ClearTorsoAnim();
}

void Actor::ClearTorsoAnim()
{
	newTorsoAnimNum = -1;
	newTorsoAnim = "";
	newTorsoAnimEvent = NULL;
	TorsoAnimName = "";
	animate->ClearTorsoAnim();
}

void Actor::ClearLegAnim()
{
	
	newanimnum = -1;
	newanim = "";
	newanimevent = NULL;
	animate->ClearLegsAnim();
}

qboolean Actor::checkValidCoverNodeInRange( Conditional &condition )
{
	float minDistanceFromPlayer = 96.0f;

	float maxDistanceFromSelf = Q_atof(condition.getParm( 1 ));

	if ( GetActorFlag(ACTOR_FLAG_USE_FOLLOWRANGE_FOR_NODES) )
		{
		if ( enemyManager->HasEnemy() )
			{
			maxDistanceFromSelf = followTarget.maxRangeCombat;
			}
		else
			maxDistanceFromSelf = followTarget.minRangeCombat;

		//Fudge the value a little bit to allow for some "spring"
		maxDistanceFromSelf = maxDistanceFromSelf * .85;
		}


	float minDistanceFromCurrentEnemy = Q_atof(condition.getParm( 2 ));

	if ( condition.numParms() > 2 )
		minDistanceFromPlayer = Q_atof(condition.getParm(3) );

	return checkValidCoverNodeInRange( maxDistanceFromSelf , minDistanceFromCurrentEnemy, minDistanceFromPlayer );
}

qboolean Actor::checkValidCoverNodeInRange( float maxDistanceFromSelf, float minDistanceFromCurrentEnemy, float minDistanceFromPlayer )
{
	HelperNode* coverNode = NULL;
	Entity* currentEnemy = enemyManager->GetCurrentEnemy();

	//If we don't have a current enemy, give it one more evaluation chance
	if ( !currentEnemy )
		{
		enemyManager->FindHighestHateEnemy();
		currentEnemy = enemyManager->GetCurrentEnemy();

		if ( !currentEnemy )
			return false;
		}

	//
	//See if we have a cover node that meets or requirements.
	//If we do, the FindClosestHelperNodeThatCannotSeeEntity will set our currentHelperNode information for us
	//
	coverNode = HelperNode::FindClosestHelperNodeThatCannotSeeEntity(*this , NODETYPE_COVER , edict->clipmask, maxDistanceFromSelf, minDistanceFromCurrentEnemy, currentEnemy , minDistanceFromPlayer );

	if ( coverNode )
		return true;

	return false;
}


qboolean Actor::checkValidCombatNodeInRange( Conditional &condition )
{
	float minDistanceFromPlayer = 96.0f;
	float maxDistanceFromSelf = Q_atof(condition.getParm( 1 ));

	if ( GetActorFlag(ACTOR_FLAG_USE_FOLLOWRANGE_FOR_NODES) )
		{
		if ( enemyManager->HasEnemy() )
			{
			maxDistanceFromSelf = followTarget.maxRangeCombat;
			}
		else
			maxDistanceFromSelf = followTarget.minRangeCombat;
		}

	int unreserveCurrentNode = true; // this is int to avoid compiler warning C4800 :(
	if ( condition.numParms() > 1 )
		minDistanceFromPlayer = Q_atof(condition.getParm( 2 ) );
	if( condition.numParms() > 2 )
		unreserveCurrentNode = atoi( condition.getParm( 3 ) );

	return checkValidCombatNodeInRange( maxDistanceFromSelf , minDistanceFromPlayer, (unreserveCurrentNode != 0) );
}

qboolean Actor::checkValidCombatNodeInRange( float maxDistanceFromSelf , float minDistanceFromPlayer, bool unreserveCurrentNode )
{
	HelperNode* coverNode = NULL;
	
	//
	//First, see if the level designer gave us a specific node
	//
	if ( currentHelperNode.node && (currentHelperNode.node->target.length()))
		{
		coverNode = currentHelperNode.node->GetTargetedHelperNode(currentHelperNode.node->target);
		if ( coverNode )
			{
			if ( coverNode->isOfType( NODETYPE_COMBAT ) )
				{
				currentHelperNode.node->UnreserveNode();
				currentHelperNode.node = coverNode;
				currentHelperNode.mask = NODETYPE_COMBAT;
				currentHelperNode.node->ReserveNode();
				return true;
				}
			}
		}

	//
	//See if we have a cover node that meets our requirements.	
	//	
	coverNode = HelperNode::FindClosestHelperNode(*this , NODETYPE_COMBAT , maxDistanceFromSelf, minDistanceFromPlayer, unreserveCurrentNode);
	//if ( actortype == IS_ENEMY )
	//	coverNode = HelperNode::FindClosestHelperNode(*this , NODETYPE_COMBAT , maxDistanceFromSelf);
	//else
	//	coverNode = HelperNode::FindHelperNodeClosestTo(*this, GetPlayer(0) , NODETYPE_COMBAT , maxDistanceFromSelf );

	if ( coverNode )
		return true;

	return false;
}

qboolean Actor::checkEnemyCanSeeCurrentNode( Conditional &condition )
{
	return checkEnemyCanSeeCurrentNode();
}

qboolean Actor::checkEnemyCanSeeCurrentNode()
{
	trace_t trace;
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();

	if ( !currentHelperNode.node )
		return false;

	if ( !currentEnemy )
		{
		enemyManager->FindClosestEnemy();
		currentEnemy = enemyManager->GetCurrentEnemy();
		}

	if ( !currentEnemy )
		return false;

	if ( currentEnemy->isSubclassOf(Sentient) )
		{
		Sentient* theEnemy;
		theEnemy = (Sentient*)currentEnemy;
		trace = G_Trace( currentHelperNode.node->origin , vec_zero , vec_zero , theEnemy->EyePosition() , NULL , MASK_OPAQUE, false, "CoverCombatWithRangedWeapon::think");
		//G_DebugLine( currentHelperNode.node->origin, theEnemy->EyePosition(),    1.0f, 0.0f, 0.0f, 1.0f );
		}
	else
		{
		trace = G_Trace( currentHelperNode.node->origin , vec_zero , vec_zero , currentEnemy->centroid , NULL , MASK_OPAQUE, false, "CoverCombatWithRangedWeapon::think");
		//G_DebugLine( currentHelperNode.node->origin, currentEnemy->centroid,    1.0f, 0.0f, 0.0f, 1.0f );
		}
	

	if ( trace.fraction >= .95 )
		return true;

	return false;
}

qboolean Actor::checkShouldDoAction( Conditional &condition )
{
	str tendencyName = condition.getParm( 1 );
	return checkShouldDoAction( tendencyName );
}

qboolean Actor::checkShouldDoAction( const str &tendencyName )
{
	float tendency = personality->GetTendency( tendencyName );

	return ( G_Random() < tendency );
}

qboolean Actor::checkValidWorkNodeInRange( Conditional &condition )
{
	int unreserveCurrentNode = true; // this is int to avoid compiler warning C4800 :(
	float maxDistanceFromSelf = Q_atof(condition.getParm( 1 ));
	if( condition.numParms() > 1 )
		unreserveCurrentNode = atoi( condition.getParm( 2 ) );
	return checkValidWorkNodeInRange( maxDistanceFromSelf, (unreserveCurrentNode != 0) );
}

qboolean Actor::checkValidWorkNodeInRange( float maxDistanceFromSelf, bool unreserveCurrentNode )
{
	HelperNode* coverNode = NULL;

	if ( level.time < _nextCheckForWorkNodeTime )
		return false;

	//
	//See if we have a work node that meets our requirements.	
	//
	coverNode = HelperNode::FindClosestHelperNode(*this , NODETYPE_WORK , maxDistanceFromSelf , 0.0f, unreserveCurrentNode );
	_nextCheckForWorkNodeTime = ( G_Random() + level.time + 0.50f );

	if ( coverNode )
		return true;

	return false;
}

qboolean Actor::checkValidHibernateNodeInRange( Conditional &condition )
{
	float maxDistanceFromSelf = Q_atof( condition.getParm( 1 ) );
	return checkValidHibernateNodeInRange( maxDistanceFromSelf );
}

qboolean Actor::checkValidHibernateNodeInRange( float maxDistanceFromSelf )
{
	HelperNode* hibernateNode = NULL;

	if ( level.time < _nextCheckForHibernateNodeTime )
		return false;

	//
	//See if we have a work node that meets our requirements.	
	//
	hibernateNode = HelperNode::FindClosestHelperNode(*this , "hibernate" , maxDistanceFromSelf );
	_nextCheckForHibernateNodeTime = ( G_Random() + level.time + 0.50f );

	if ( hibernateNode )
		return true;

	return false;
}

qboolean Actor::checkValidPatrolNodeInRange( Conditional &condition )
{
	float maxDistanceFromSelf = Q_atof(condition.getParm( 1 ));
	return checkValidPatrolNodeInRange( maxDistanceFromSelf );
}

qboolean Actor::checkValidPatrolNodeInRange( float maxDistanceFromSelf )
{
	HelperNode* patrolNode = NULL;
	
	//
	//See if we have a cover node that meets or requirements.	
	//
	patrolNode = HelperNode::FindClosestHelperNode(*this , NODETYPE_PATROL , maxDistanceFromSelf, 0);

	if ( patrolNode )
		return true;

	return false;
}

qboolean Actor::checkValidSniperNodeInRange( Conditional &condition )
{
	float maxDistanceFromSelf = Q_atof(condition.getParm( 1 ));
	return checkValidSniperNodeInRange( maxDistanceFromSelf );
}

qboolean Actor::checkValidSniperNodeInRange( float maxDistanceFromSelf )
{
	HelperNode* sniperNode = NULL;
	
	//
	//See if we have a cover node that meets or requirements.	
	//
	sniperNode = HelperNode::FindClosestHelperNode(*this , NODETYPE_SNIPER , maxDistanceFromSelf);

	if ( sniperNode )
		return true;

	return false;
}

qboolean Actor::checkValidCustomNodeInRange( Conditional &condition )
{
	str customType = condition.getParm( 1 );
	float maxDistanceFromSelf = Q_atof( condition.getParm( 2 ) );

	return checkValidCustomNodeInRange( customType , maxDistanceFromSelf );
}

qboolean Actor::checkValidCustomNodeInRange( const str &customType , float maxDistanceFromSelf )
{
	HelperNode* customNode = NULL;
	
	//
	//See if we have a cover node that meets or requirements.	
	//
	customNode = HelperNode::FindClosestHelperNode(*this , customType , maxDistanceFromSelf);

	if ( customNode )
		return true;

	return false;
}

qboolean Actor::checkSpecifiedFollowTargetOutOfRange( Conditional &condition )
{
	return checkSpecifiedFollowTargetOutOfRange();
}

qboolean Actor::checkSpecifiedFollowTargetOutOfRange()
{
	if ( !followTarget.specifiedFollowTarget )
		followTarget.specifiedFollowTarget = GetPlayer( 0 );

	if ( followTarget.specifiedFollowTarget )
		{
		float range = followTarget.maxRangeIdle;
		Entity *enemy;

		enemy = enemyManager->GetCurrentEnemy();
		if ( !enemy )
			{
			enemyManager->FindHighestHateEnemy();
			enemy = enemyManager->GetCurrentEnemy();
			}

		if ( enemy )
			range = followTarget.maxRangeCombat;
		
		if ( EntityInRange( followTarget.specifiedFollowTarget, range, 0, 0 , false ) )
			return false;
		else
			return true;			
		}

	return false;	
}

void Actor::SetPostureState( Event *ev )
{
	postureController->setPostureState( ev->GetString( 1 ) , ev->GetString( 2 ) );
}




//--------------------------------------------------------------
// Name:		FindDialog
// Class:		Actor
//
// Description:	Finds an appropriate dialog alias based on the dialogType
//
// Parameters:	DialogType_t -- The type of dialog to find
//
// Returns:		const str
//--------------------------------------------------------------
const str Actor::FindDialog( Sentient *user, DialogType_t dialogType , const str& context )
{
	DialogNode_t *dialog_node;
	int good_dialog;
	ScriptVariable *script_var;
	const char* the_dialog;
	str dialog_name;
	bool usingContext = false;

	dialog_node = dialog_list;

	while(dialog_node != NULL)
		{
		// See if we should play the current dialog
		good_dialog = true;

		if ( dialogType == DIALOG_TYPE_NORMAL )
			{
			//If we're looking for normal dialog, 
			//We don't play radius dialog.
			if ( dialog_node->dType != DIALOG_TYPE_NORMAL )
				{
				dialog_node = dialog_node->next;
				continue;
				}
			}
		
		if ( dialogType == DIALOG_TYPE_RADIUS )
			{
			//If we're looking for radius dialog
			//It's got to be radius dialog
			if ( dialog_node->dType != DIALOG_TYPE_RADIUS )
				{
				dialog_node = dialog_node->next;
				continue;
				}
			}

		if ( dialogType == DIALOG_TYPE_GREETING )
			{
			//If we're looking for greeting dialog
			//It's got to be greeting dialog
			if ( dialog_node->dType != DIALOG_TYPE_GREETING )
				{
				dialog_node = dialog_node->next;
				continue;
				}
			}

		if ( dialogType == DIALOG_TYPE_COMBAT )
			{
			//If we're looking for combat dialog
			//It's got to be combat dialog
			if ( dialog_node->dType != DIALOG_TYPE_COMBAT )
				{
				dialog_node = dialog_node->next;
				continue;
				}
			}

		if ( dialogType == DIALOG_TYPE_CONTEXT_INITIATOR || dialogType == DIALOG_TYPE_CONTEXT_RESPONSE )
			{
			//
			// If we're context dialog we HAVE to have at least 1 parameter
			//
			if ( dialog_node->number_of_parms < 1 )
				{
				dialog_node = dialog_node->next;
				continue;
				}
			}

		for(int i = 0 ; i < dialog_node->number_of_parms ; i++)
			{
			// Test to see if this parm passes
			switch(dialog_node->parms[ i ].type)
   				{
				case DIALOG_PARM_TYPE_PLAYERHAS :
					if (!user || !user->HasItem(dialog_node->parms[ i ].parm))
						good_dialog = false;
					break;
				case DIALOG_PARM_TYPE_PLAYERHASNOT :
					if (!user || user->HasItem(dialog_node->parms[ i ].parm))
						good_dialog = false;
					break;
				case DIALOG_PARM_TYPE_HAS :
					if (!HasItem(dialog_node->parms[ i ].parm))
						good_dialog = false;
					break;
				case DIALOG_PARM_TYPE_HASNOT :
					if (HasItem(dialog_node->parms[ i ].parm))
						good_dialog = false;
					break;
				case DIALOG_PARM_TYPE_DEPENDS :
					script_var = NULL;

					if ( strnicmp( dialog_node->parms[ i ].parm, "game.", 5 ) == 0 )
						script_var = gameVars.GetVariable( dialog_node->parms[ i ].parm + 5 );
					else if ( strnicmp( dialog_node->parms[ i ].parm, "level.", 6 ) == 0 )
						script_var = levelVars.GetVariable( dialog_node->parms[ i ].parm + 6 );
					
					if ( !script_var || !script_var->intValue() )
						good_dialog = false;

					break;
				case DIALOG_PARM_TYPE_DEPENDSNOT :
					script_var = NULL;

					if ( strnicmp( dialog_node->parms[ i ].parm, "game.", 5 ) == 0 )
						script_var = gameVars.GetVariable( dialog_node->parms[ i ].parm + 5 );
					else if ( strnicmp( dialog_node->parms[ i ].parm, "level.", 6 ) == 0 )
						script_var = levelVars.GetVariable( dialog_node->parms[ i ].parm + 6 );
					
					if ( script_var && script_var->intValue() )
						good_dialog = false;

					break;
				case DIALOG_PARM_TYPE_DEPENDSINT :
					script_var = NULL;

					if ( strnicmp( dialog_node->parms[ i ].parm, "game.", 5 ) == 0 )
						script_var = gameVars.GetVariable( dialog_node->parms[ i ].parm + 5 );
					else if ( strnicmp( dialog_node->parms[ i ].parm, "level.", 6 ) == 0 )
						script_var = levelVars.GetVariable( dialog_node->parms[ i ].parm + 6 );
					
					if ( !script_var || ( script_var->intValue() != atoi( dialog_node->parms[ i ].parm2 ) ) )
						good_dialog = false;

					break;

					case DIALOG_PARM_TYPE_CONTEXT_INITIATOR:
						if ( dialogType != DIALOG_TYPE_CONTEXT_INITIATOR )
							good_dialog = false;

						if ( stricmp( dialog_node->parms[i].parm , context.c_str() ) )
							good_dialog = false;

						usingContext = true;
					break;

					case DIALOG_PARM_TYPE_CONTEXT_RESPONSE:
						if ( dialogType != DIALOG_TYPE_CONTEXT_RESPONSE )
							good_dialog = false;

						if ( stricmp( dialog_node->parms[i].parm , context.c_str() ) )
							good_dialog = false;

						usingContext = true;
					break;
	   				}


				// If dialog is already not good go to next dialog
				if (!good_dialog)
					break;
			}


			if ( ( dialog_node->random_percent < 1.0f ) && ( G_Random() > dialog_node->random_percent ) )
				good_dialog = false;
			
			if ( dialogType == DIALOG_TYPE_CONTEXT_INITIATOR || dialogType == DIALOG_TYPE_CONTEXT_RESPONSE )
			{
				if ( !usingContext )
					good_dialog = false;
			}

			if (good_dialog)
				{
				// Found a good dialog now get the real sound name from the alias
				the_dialog = NULL;
				the_dialog = gi.Alias_FindDialog( edict->s.modelindex, dialog_node->alias_name, dialog_node->random_flag, entnum);
			
				if ( the_dialog )
					{
					dialog_name = the_dialog;
					break;
					}
				}

			// Try the next dialog in the list
			dialog_node = dialog_node->next;
		}

	return dialog_name;
}


qboolean Actor::checkHaveArmor( Conditional &condition )
{
	return checkHaveArmor();
}

qboolean Actor::checkHaveArmor()
{
	if ( !currentBaseArmor )
		return false;

	if ( currentBaseArmor->getAmount() <= 0 )
		return false;

	return true;
}

qboolean Actor::checkWithinFollowRangeMin( Conditional &condition )
{
	return checkWithinFollowRangeMin();
}

qboolean Actor::checkWithinFollowRangeMin()
{
	if ( !followTarget.specifiedFollowTarget )
		followTarget.specifiedFollowTarget = GetPlayer( 0 );

	if ( followTarget.specifiedFollowTarget )
		{
		float range = followTarget.minRangeIdle;
		Entity *enemy;

		enemy = enemyManager->GetCurrentEnemy();
		if ( !enemy )
			{
			enemyManager->FindHighestHateEnemy();
			enemy = enemyManager->GetCurrentEnemy();
			}

		if ( enemy )
			range = followTarget.minRangeCombat;
		
		if ( EntityInRange( followTarget.specifiedFollowTarget, range, 0, 0 , false ) )
			{
			if ( level.time > _nextPathDistanceToFollowTargetCheck )
				{
				FindMovementPath find;
				Path *path;
				float pathLen;

				_nextPathDistanceToFollowTargetCheck = G_Random(.33 ) + DEFAULT_PATH_TO_ENEMY_INTERVAL + level.time;

				if ( gi.Nav_FindPath )
					{
					pathLen = Nav_PathLength( origin, followTarget.specifiedFollowTarget->origin );
					if ( pathLen < 0.0f )
						return true;
					if ( pathLen > range )
						return false;
					return true;
					}

				// Set up our pathing heuristics
				find.heuristic.self = this;
				find.heuristic.setSize( size );
				find.heuristic.entnum = entnum;

				path = find.FindPath( origin, followTarget.specifiedFollowTarget->origin );		
				
				if ( !path )
					{
					return true;
					}

				pathLen = path->Length();

				delete path;
				path = NULL;
				

				if ( pathLen > range )
					return false;
				else
					return true;

				}
			}			
		else
			return false;			
		}

	return false;
}

void Actor::SetTalkWatchMode( Event *ev )
{
	str mode = ev->GetString( 1 );

	if ( mode == "ignore" )
		talkMode = TALK_IGNORE;

	if ( mode == "headwatchonly" )
		talkMode = TALK_HEADWATCH;

	if ( mode == "turnto" )
		talkMode = TALK_TURNTO;

	if ( ev->NumArgs() > 1 )
		useConvAnims = ev->GetBoolean(2);
}

qboolean Actor::checkAllowedToMeleeEnemy( Conditional &condition )
{
	return checkAllowedToMeleeEnemy();
}

qboolean Actor::checkAllowedToMeleeEnemy()
{
	Entity *enemy = enemyManager->GetCurrentEnemy();

	if ( !enemy  ) return false;

	if ( enemy->isSubclassOf(Player) ) return true;

	if ( !enemy->isSubclassOf(Actor) ) return false;


	Actor *actor = (Actor*)enemy;
	if ( actor->GetActorFlag(ACTOR_FLAG_MELEE_ALLOWED) )
		return true;

	return false;
	
}

qboolean Actor::checkCurrentNodeHasThisCoverType( Conditional &condition )
{
	str coverType = condition.getParm( 1 );
	return checkCurrentNodeHasThisCoverType( coverType );
}

qboolean Actor::checkCurrentNodeHasThisCoverType( const str &coverType )
{
	if ( !currentHelperNode.node )
		return false;

	if ( coverType == "none" )
		{
		if ( currentHelperNode.node->GetCoverType() == COVER_TYPE_NONE )
			return true;
		}

	if ( coverType == "crate" )
		{
		if ( currentHelperNode.node->GetCoverType() == COVER_TYPE_CRATE )
			return true;		
		}

	if ( coverType == "wall" )
		{
		if ( currentHelperNode.node->GetCoverType() == COVER_TYPE_WALL )
			return true;
		}
		
	return false;
}

void Actor::PrepareToFailMission( Event *ev )
{
	float time; 
	str reason;

	time = ev->GetFloat( 1 );
	reason = "DefaultFailure";
	if ( ev->NumArgs() > 1 )
		reason = ev->GetString( 2 );

	Event *failureEvent;
	failureEvent = new Event(EV_Actor_FailMission);
	failureEvent->AddString( reason );

	PostEvent( failureEvent, time );
}

void Actor::FailMission( Event *ev )
{
	str reason = "DefaultFailure";
	if ( ev->NumArgs() > 0 )
		reason = ev->GetString( 1 );

	G_MissionFailed(reason);
}

void Actor::DebugEvent( Event *ev )
{
	//Here to catch when a state hits a debug event
	int x;
	x = 0;
}

qboolean Actor::checkSteeringFailed( Conditional &condition )
{
	return ( state_flags & STATE_FLAG_STEERING_FAILED );
}

qboolean Actor::checkHavePathToEnemy( Conditional &condition )
{
	return checkHavePathToEnemy();
}

qboolean Actor::checkHavePathToEnemy()
{
	if ( !enemyManager->HasEnemy() )
		{
		_nextCheckForEnemyPath = 0;
		return false;
		}

	if ( level.time >= _nextCheckForEnemyPath )
		{
		Entity *currentEnemy = enemyManager->GetCurrentEnemy();
		if ( !currentEnemy ) return false;

		FindMovementPath find;
		Path *path;

		_nextCheckForEnemyPath = level.time + G_Random() + DEFAULT_PATH_TO_ENEMY_INTERVAL;

		// Prefer native Recast/Detour .dfnav corridor when available (AI-01).
		if ( !GetActorFlag( ACTOR_FLAG_STRICTLY_FOLLOW_PATHS ) && gi.Nav_FindPath )
		{
			vec3_t navPts[ 64 ];
			if ( gi.Nav_FindPath( origin, currentEnemy->origin, navPts, 64 ) >= 2 )
			{
				_havePathToEnemy = true;
				return true;
			}
		}

		// Set up our pathing heuristics
		find.heuristic.self = this;
		find.heuristic.setSize( size );
		find.heuristic.entnum = entnum;

		path = find.FindPath( origin, currentEnemy->origin );		
		
		if ( !path )
			{
			_havePathToEnemy = false;
			return false;
			}

		delete path;
		path = NULL;

		
		_havePathToEnemy = true;
		}

	return _havePathToEnemy;
}

void Actor::UnreserveCurrentHelperNode( Event *ev )
{
	UnreserveCurrentHelperNode();
}

void Actor::UnreserveCurrentHelperNode()
{
	if ( currentHelperNode.node )
		currentHelperNode.node->UnreserveNode();
}

qboolean Actor::checkBlockedByEnemy( Conditional &condition )
{
	if ( !(state_flags & STATE_FLAG_BLOCKED_BY_ENTITY) )
		return false;

	Entity *blockingEntity = movementSubsystem->getBlockingEntity();

	if ( !blockingEntity )
		return false;	

	sensoryPerception->Stimuli( STIMULI_SIGHT, blockingEntity );
				

	if ( enemyManager->Hates( blockingEntity ) )
		return true;

	return false;
	
}

void Actor::ProjectileClose( Event *ev )
{
	Entity *owner;
	owner = ev->GetEntity( 1 );
	if ( !owner ) return;

	if ( enemyManager->Hates( owner ) )
		{
		AddStateFlag(STATE_FLAG_ENEMY_PROJECTILE_CLOSE);
		}
}

qboolean Actor::checkEnemyProjectileClose( Conditional &condition )
{
	return checkEnemyProjectileClose();
}

qboolean Actor::checkEnemyProjectileClose()
{
	return ( state_flags & STATE_FLAG_ENEMY_PROJECTILE_CLOSE );
}

void Actor::SaveOffLastHitBone( Event *ev )
{
	saved_bone_hit = last_bone_hit;
}

void Actor::SetPlayPainSoundInterval( Event *ev )
{
	_playPainSoundInterval	= ev->GetFloat( 1 );
}

void Actor::SetContextInterval( Event *ev )
{
	SetContextInterval(ev->GetFloat(1));
}

void Actor::SetContextInterval( float interval )
{
	_contextInterval = interval;
}

void Actor::SetMinPainTime( Event *ev )
{
	SetMinPainTime( ev->GetFloat( 1 ) );
}

void Actor::SetMinPainTime( float time )
{
	min_pain_time = time;
}

void Actor::SetEnemyTargeted( Event *ev )
{
	SetEnemyTargeted(ev->GetBoolean(1) );
}

void Actor::SetEnemyTargeted( bool targeted )
{
	Entity* enemy;
	enemy = enemyManager->GetCurrentEnemy();

	if ( !enemy ) return;

	if ( enemy->isSubclassOf(Player) )
		{
		Player* player;
		player = (Player*)enemy;
		player->setTargeted(targeted);
		}
}

void Actor::SetActivationDelay( Event *ev )
{
	SetActivationDelay(ev->GetFloat(1) );
}

void Actor::SetActivationDelay( float delay )
{
	activationDelay = delay;
}

void Actor::SetActivationStart( Event *ev )
{
	SetActivationStart();
}

void Actor::SetActivationStart()
{
	activationStart = level.time;
}

qboolean Actor::checkActivationDelayTime( Conditional &condition )
{
	return checkActivationDelayTime();
}

qboolean Actor::checkActivationDelayTime()
{
	//Yes, I could do this all 1337-like in one line, but debugging that sucks.
	if ( level.time >= activationStart + activationDelay )
		return true;

	return false;
}

void Actor::SetCheckConeOfFireDistance( Event* ev )
{
	SetCheckConeOfFireDistance( ev->GetFloat( 1 ) );
}

void Actor::SetCheckConeOfFireDistance( float distance )
{
	assert( strategos );
	assert( distance > 0 );
	this->strategos->SetCheckInConeDistMax( distance );
}


//-----------------------------------------------------------------
// Note:  This Needs to be its own class
//-----------------------------------------------------------------
void Actor::AddCustomThread( Event *ev )
{
	AddCustomThread( ev->GetString( 1 ) , ev->GetString( 2 ) );
}

void Actor::AddCustomThread( const str& threadType , const str& threadName )
{
	threadlist_t* threadListEntry;

	//First Search the container to see if we already have a custom thread with 
	//the specified type.  If we don't great, we'll just add this thing. If we do
	//then we are going to replace the threadName with the one passed in
	if ( threadList.NumObjects() )
		{
		for ( int i = 1; i <= threadList.NumObjects() ; i++ )
			{
			threadListEntry = threadList.ObjectAt( i );
			if ( !stricmp(threadListEntry->threadType.c_str() , threadType.c_str() ) )
				{
				threadListEntry->threadName = threadName;
				return;
				}
			}
		}

	//Since we didn't find a matching threadType, we'll just add what we need.
	threadListEntry = new threadlist_t;

	threadListEntry->threadType = threadType;
	threadListEntry->threadName = threadName;

	threadList.AddObject( threadListEntry );	

}

bool Actor::HaveCustomThread( const str& threadType )
{
	threadlist_t* threadListEntry;

	// Search the container to see if we have a threadType entry matching the
	// threadType we're looking for.
	if ( threadList.NumObjects() )
		{
		for ( int i = 1; i <= threadList.NumObjects() ; i++ )
			{
			threadListEntry = threadList.ObjectAt( i );
			if ( !stricmp(threadListEntry->threadType.c_str() , threadType.c_str() ) )
				{
				return true;
				}
			}
		}

	return false;
}

void Actor::RunCustomThread( const str& threadType )
{

	threadlist_t* threadListEntry;
	str	threadName;

	// Search the container to see if we have a threadType entry matching the
	// threadType we're looking for.
	if ( threadList.NumObjects() )
		{
		for ( int i = 1; i <= threadList.NumObjects() ; i++ )
			{
			threadListEntry = threadList.ObjectAt( i );
			if ( !stricmp(threadListEntry->threadType.c_str() , threadType.c_str() ) )
				{
				threadName = threadListEntry->threadName;
				if ( threadName.length() )
					{
					ExecuteThread(threadName,true,this);
					}				
				}
			}
		}
}

const str Actor::GetCustomThread( const str& threadType )
{
	threadlist_t* threadListEntry;
	str threadName;

	// Search the container to see if we have a threadType entry matching the
	// threadType we're looking for.
	if ( threadList.NumObjects() )
		{
		for ( int i = 1; i <= threadList.NumObjects() ; i++ )
			{
			threadListEntry = threadList.ObjectAt( i );
			if ( !stricmp(threadListEntry->threadType.c_str() , threadType.c_str() ) )
				{
				return threadListEntry->threadName;
				}
			}
		}

	return threadName;
}

void Actor::LevelAIOff()
{
	//Okay, since we don't want to turn on every single AI in the game
	//when we get a level.ai_on event -- Only the AI that were on before
	//we need to only turn off the AI that is on
	if ( GetActorFlag( ACTOR_FLAG_AI_ON ) )
		{
		_levelAIOff = true;
		TurnAIOff();
		}
}

void Actor::LevelAIOn()
{
	if ( GetActorFlag( ACTOR_FLAG_AI_ON ) ) return;

	if ( _levelAIOff )
		{
		_levelAIOff = false;
		TurnAIOn();
		}
}

void Actor::SetHeadWatchMaxDistance( Event *ev )
{
	headWatcher->SetMaxDistance( ev->GetFloat( 1 ) );
}

void Actor::SetBounceOffVelocity( Event *ev )
{
	bounce_off_velocity = ev->GetFloat( 1 );
}

qboolean Actor::checkTalking( Conditional &condition )
{
	return checkTalking();
}

qboolean Actor::checkTalking()
{
	if ( mode == ACTOR_MODE_TALK )
		return true;

	return false;
}

qboolean Actor::checkEnemiesNearby(Conditional &condition )
{
	float dist = Q_atof(condition.getParm(1) );
	return checkEnemiesNearby(dist);
}

qboolean Actor::checkEnemiesNearby(float distance)
{
	Entity *ent;
	for ( int i = 1 ; i <= ActiveList.NumObjects() ; i++ )
		{
		ent = ActiveList.ObjectAt( i );
		if ( (enemyManager->Hates( ent )) && WithinDistance(ent, distance ) )
			return true;
		}

	return false;
}

void Actor::SetDeathKnockbackValues(Event *ev)
{
	deathKnockbackVerticalValue = ev->GetFloat( 1 );
	deathKnockbackHorizontalValue = ev->GetFloat( 2 );
}

void Actor::SetIgnoreWatchTarget( bool ignore )
{
	headWatcher->SetIgnoreWatchTarget( ignore );
}
