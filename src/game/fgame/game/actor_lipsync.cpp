/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from actor.cpp/actor_ai.cpp/actor_dialog.cpp (Actor facial expressions, lip-sync, head/eye watching and animations)

#include "_pch_cpp.h"
#include "actor.h"
#include "behavior.h"
#include "behavior_watch.h"
#include "PlayAnim.hpp"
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

//===================================================================================
// Event Handlers -- Actions
//   -- These Events are Primarily called from state machines, inside entry or 
//      exit commands.  The Events in this section are general, and not really
//      directly related to any kind of overriding concept, like Combat or Behavior
//      management.  
//===================================================================================

//
// Name:        TurnTowardsEnemy()
// Parameters:  Event *ev
// Description: Immediately turns the actor towards its enemy
//
void Actor::TurnTowardsEnemy(	Event *ev )
	{
	float  extraYaw;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy || (currentEnemy->flags & FL_NOTARGET ))
		return;
	
	//See if we want to add any additional yaw
	if (ev->NumArgs() > 0 )
		extraYaw = ev->GetInteger( 1 );
	else
		extraYaw = 0;

	turnTowardsEntity( currentEnemy, extraYaw );
		
	}


//
// Name:        TurnTowardsPlayer()
// Parameters:  Event *ev
// Description: Immediately turns the actor towards the player
//
void Actor::TurnTowardsPlayer( Event *ev )
	{
	float  extraYaw;

	Player* player;
	player = GetPlayer(0);

	// don't target while player is not in the game or he's in notarget
	if( !player || ( player->flags & FL_NOTARGET ) )
		return;

	//See if we want to add any additional yaw
	if (ev->NumArgs() > 0 )
		extraYaw = ev->GetInteger( 1 );
	else
		extraYaw = 0;

	turnTowardsEntity( player, extraYaw );
	}


void Actor::TurnTowardsEntity( Event *ev )
	{
	/*
	float  extraYaw;

	Entity *ent;
	ent = ev->GetEntity( 1 );

	if ( !ent )
		return;

	if (ev->NumArgs() > 1 )
		extraYaw = ev->GetInteger( 2 );
	else
		extraYaw = 0;


	turnTowardsEntity( ent, extraYaw );
	*/
	TurnTo *turnTo;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_TurnTo );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	turnTo = new TurnTo;
	turnTo->SetTarget ( ev->GetEntity( 1 ) );

	SetBehavior( turnTo, NULL, ev->GetThread() );
	

	}

//
// Name:        GoIdle()
// Parameters:  Event *ev
// Description: Forces the Actor into Idle State and Idle Mode
//
void Actor::GoIdle (	Event *ev )
	{
	const char *state_name;

	if ( !ModeAllowed( ACTOR_MODE_IDLE ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_Idle );
		return;
		}

	if ( ev->NumArgs() > 0 )
		state_name = ev->GetString( 1 );
	else
		state_name = idle_state_name;

	SetState( state_name );

	StartMode( ACTOR_MODE_IDLE );
	}



//===================================================================================
// Event Handlers -- Script Commands
//   -- These events are Primarily called from scripts, and are not often called
//      from within a statemachine
//===================================================================================

//
// Name:        LookAt
// Parameters:  Event *ev
// Description: Sets the behavior to TurnTo
//
void Actor::LookAt( Event *ev	)
	{
	Entity *ent;
	TurnTo *turnTo;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_LookAt );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	ent = ev->GetEntity( 1 );
	if ( ent && ( ent != world ) )
		{
		turnTo = new TurnTo;
		turnTo->SetTarget( ent );
		SetBehavior( turnTo, NULL, ev->GetThread() );
		}
	}


//
// Name:        TurnToEvent
// Parameters:  Event *ev
// Description: Turns the Actor in a specified direction
//
void Actor::TurnToEvent( Event *ev	)
	{
	TurnTo *turnTo;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_TurnTo );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	turnTo = new TurnTo;
	turnTo->SetDirection( ev->GetFloat( 1 ) );

	if ( ev->NumArgs() > 1 )
		turnTo->useAnims( ev->GetBoolean( 2 ) );

	SetBehavior( turnTo, NULL, ev->GetThread() );
	}


//
// Name:        HeadAndEyeWatchEvent()
// Parameters:  Event *ev
// Description: Sets the Actor to Head and Eye Watch the 
//              Specified Entity
//
void Actor::HeadAndEyeWatchEvent( Event *ev )
	{
	Event *event;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_HeadWatch );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );
	
	event = new Event( EV_Behavior_Args );
	event->AddEntity( ev->GetEntity( 1 ) );

	if ( ev->NumArgs() > 1 )
		event->AddFloat( ev->GetFloat( 2 ) );

	SetHeadBehavior( new HeadAndEyeWatch, event, ev->GetThread() );
	}


//
// Name:        HeadWatchEvent()
// Parameters:  Event *ev
// Description: Sets the Actor to Head Watch the 
//              Specified Entity
//
void Actor::HeadWatchEvent ( Event *ev	)
	{
	//Event *event;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_HeadWatch );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );
	
	/*event = new Event( EV_Behavior_Args );
	event->AddEntity( ev->GetEntity( 1 ) );

	if ( ev->NumArgs() > 1 )
		event->AddFloat( ev->GetFloat( 2 ) );
	*/

	Entity* entToWatch;
	entToWatch = ev->GetEntity( 1 );

	if ( !entToWatch ) return;

	headWatcher->SetWatchTarget( entToWatch );
	if ( ev->NumArgs() > 1 )
		headWatcher->SetWatchSpeed( ev->GetFloat(2) );

	//SetHeadBehavior( new HeadWatch, event, ev->GetThread() );
	}


//
// Name:        ResetHeadEvent
// Parameters:  Event *ev
// Description: Resets the head
//
void Actor::ResetHeadEvent ( Event *ev	)
	{
	//Event *event;
	
	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_ResetHead );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );
	
	/*
	event = new Event( EV_Behavior_Args );
	event->AddEntity( NULL );

	if ( ev->NumArgs() > 0 )
		event->AddFloat( ev->GetFloat( 1 ) );
	*/

	headWatcher->SetWatchTarget( NULL );
	//SetHeadBehavior( new HeadWatch, event, ev->GetThread() );
	}


//
// Name:        EyeWatchEvent()
// Parameters:  Event *ev
// Description: Sets the actor to Eye Watch
//              The Specified Entity
//
void Actor::EyeWatchEvent ( Event *ev )
	{
	Event *event;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_EyeWatch );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );
	
	event = new Event( EV_Behavior_Args );
	event->AddEntity( ev->GetEntity( 1 ) );

	if ( ev->NumArgs() > 1 )
		event->AddFloat( ev->GetFloat( 2 ) );

	SetEyeBehavior( new EyeWatch, event, ev->GetThread() );
	}


//
// Name:        ResetEyeEvent()
// Parameters:  Event *ev
// Description: Resets the eyes
//
void Actor::ResetEyeEvent(	Event *ev )
	{
	Event *event;
	
	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_ResetEye );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );
	
	event = new Event( EV_Behavior_Args );
	event->AddEntity( NULL );

	if ( ev->NumArgs() > 0 )
		event->AddFloat( ev->GetFloat( 1 ) );

	SetEyeBehavior( new EyeWatch, event, ev->GetThread() );
	}


//
// Name:        ResetTorsoEvent()
// Parameters:  Event *ev
// Description: Resets the torso
//
void Actor::ResetTorsoEvent( Event *	)
	{
	/*
   Event *event;
	
	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_ResetTorso );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	event = new Event( EV_Behavior_Args );
	event->AddEntity( NULL );

	event->AddInteger( 0 );
	event->AddInteger( 30 );
	event->AddInteger( 0 );

	SetEyeBehavior( new TorsoTurn, event, ev->GetThread() );	
   */

   SetControllerTag( ACTOR_TORSO_TAG, gi.Tag_NumForName( edict->s.modelindex, "Bip01 Spine1" ) );
   SetControllerAngles( ACTOR_TORSO_TAG, vec_zero );
	}


//
// Name:        SetEyeAngles()
// Parameters:  Event *ev
// Description: Sets the eyeangles;
//
void Actor::SetEyeAngles (	Event *ev )

	{
	minEyeYawAngle = ev->GetFloat( 1 );
	maxEyeYawAngle = ev->GetFloat( 2 );
	minEyePitchAngle = ev->GetFloat( 3 );
	maxEyePitchAngle = ev->GetFloat( 4 );

	if ( minEyeYawAngle < -180.0f ) minEyeYawAngle = -180.0f;
	if ( maxEyeYawAngle >  180.0f ) maxEyeYawAngle = 180.0f;
	if ( minEyePitchAngle < -180.0f ) minEyePitchAngle = -180.0f;
	if ( maxEyePitchAngle >  180.0f ) maxEyePitchAngle = 180.0f;
	}

void Actor::EyeOffset (	Event *ev )
	{
   eyeposition -= eyeoffset;
   eyeoffset = ev->GetVector( 1 );
   eyeposition += eyeoffset;
   }



//***********************************************************************************************
//
// Animation control functions
//
//***********************************************************************************************

void Actor::RemoveAnimDoneEvent( void )
	{
	animate->SetAnimDoneEvent( NULL );

	if ( newanimevent )
		{
		delete newanimevent;
		newanimevent = NULL;
		}

	last_anim_event_name = "";
	}

void Actor::ChangeAnim( void )
	{
	//float time;
	Vector totalmove;

	if ( ( newanimnum == -1 ) && ( newTorsoAnimNum == -1 ) )
		{
		return;
		}

	if ( newTorsoAnimNum != -1 )
		{
		// If we're changing to the same anim, don't restart the animation
		if ( ( newTorsoAnimNum == CurrentAnim(torso) ) && ( TorsoAnimName == newTorsoAnim ) && !( edict->s.torso_frame & FRAME_EXPLICIT ) )
			{
			animate->SetAnimDoneEvent( newTorsoAnimEvent , torso );
			}
		else
			{
			TorsoAnimName = newTorsoAnim;
			animate->NewAnim( newTorsoAnimNum, newTorsoAnimEvent, torso );			
			}

		// clear the new anim variables
		newTorsoAnimNum = -1;
		newTorsoAnim = "";
		newTorsoAnimEvent = NULL;
		}

	if ( newanimnum != -1 )
		{
		// If we're changing to the same anim, don't restart the animation
		if ( ( newanimnum == CurrentAnim(legs) ) && ( animname == newanim ) && !( edict->s.frame & FRAME_EXPLICIT ) )
			{
			animate->SetAnimDoneEvent( newanimevent );
			}
		else
			{
			animname = newanim;
			animate->NewAnim( newanimnum, newanimevent, legs );			
			//time = gi.Anim_Time( edict->s.modelindex, newanimnum );
			}

		// clear the new anim variables
		newanimnum = -1;
		newanim = "";
		newanimevent = NULL;

		}
	
	}

void Actor::AnimDone( Event * )
	{
	SetActorFlag( ACTOR_FLAG_ANIM_DONE, true );
	}

void Actor::TorsoAnimDone(	Event * )	
	{
	SetActorFlag( ACTOR_FLAG_TORSO_ANIM_DONE, true );
	}

qboolean Actor::SetAnim( const str &anim,	Event *ev, bodypart_t part, const float animationRate )
   {
   int num;
   if ( !anim.length() )
	   return false;

   if ( !GetActorFlag( ACTOR_FLAG_CAN_CHANGE_ANIM ) ) return false;

	num = gi.Anim_Random( edict->s.modelindex, anim.c_str() );
	
	if ( num != -1 )
		{
		if ( part == legs )
			{				
		   newanim = anim;
			newanimnum = num;
			animnum = newanimnum;

			if ( newanimevent )
				delete newanimevent;

			newanimevent = ev;

			if ( newanimevent )
				last_anim_event_name = newanimevent->getName();
			else
				last_anim_event_name = "";
			
			}
		
		if ( part == torso )
			{
			newTorsoAnim = anim;
			newTorsoAnimNum = num;

			if ( newTorsoAnimEvent )
				delete newTorsoAnimEvent;

			newTorsoAnimEvent = ev;

			if ( newTorsoAnimEvent )
				last_torso_anim_event_name = newTorsoAnimEvent->getName();
			else
				last_torso_anim_event_name = "";			
			}

		if ( actortype == IS_INANIMATE )
			{
			// inanimate objects change anims immediately
			ChangeAnim();
			}

		edict->s.animationRate = animationRate;
		return true;
		
		}

	warning( "Actor::SetAnim", "Actor \"%s\" has no anim named \"%s\"\n", model.c_str(), anim.c_str() );
	
	// kill the event
	if ( ev )
		{
		delete ev;
		}

	return false;
	}

void Actor::AnimateOnce( Event *ev )
{
	animate->RandomAnimate( ev->GetString( 1 ), EV_StopAnimating );
}

qboolean Actor::SetAnim( const str &anim, Event &ev, bodypart_t part, const float animationRate )
	{
   Event * event;

   event = new Event( ev );
   assert(event);

   return SetAnim( anim, event, part, animationRate );
	}

void Actor::SetAnim( Event *ev	)
{
	
	if ( ev->NumArgs() > 1 )
	{
		SetAnim( ev->GetString( 1 ), NULL, legs, ev->GetFloat(2) );
	}
	else
	{
		SetAnim( ev->GetString( 1 ) );
	}
	ChangeAnim();
}

void Actor::Anim( Event *ev )
	{
	Event *e;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			PostEvent( *ev, FRAMETIME );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	if ( ( deadflag ) && ( actortype != IS_INANIMATE ) )
		{
		return;
		}

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		StartMode( ACTOR_MODE_SCRIPT );

		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}

	e->AddToken( ev->GetToken( 1 ) );

	SetBehavior( new PlayAnim, e, ev->GetThread() );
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

void Actor::SetAnimSet( Event *ev )
{
	SetAnimSet(ev->GetString( 1 ) );
}

void Actor::SetAnimSet( const str& animSet )
{
	animset = animSet;
}


const str& Actor::GetAnimSet()
{
	return animset;
}

void Actor::ClearTorsoAnim( Event * )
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

void Actor::SaveOffLastHitBone( Event * )
{
	saved_bone_hit = last_bone_hit;
}

void Actor::SetHeadWatchMaxDistance( Event *ev )
{
	headWatcher->SetMaxDistance( ev->GetFloat( 1 ) );
}


void Actor::SetEmotion(	Event *ev )
	{
	Event *new_event;

	// Unmorph the old emotion

	if ( emotion != "none" )
		{
		new_event = new Event( EV_Unmorph );
		new_event->AddString( emotion );
		ProcessEvent( new_event );
		}

	if ( ev->NumArgs() > 0 )
		emotion = ev->GetString( 1 );

	// Morph the new emotion

	if ( emotion != "none" )
		{
		new_event = new Event( EV_Morph );
		new_event->AddString( emotion );
		ProcessEvent( new_event );
		}
	}

void Actor::SetBlink( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_SHOULD_BLINK, ev->GetBoolean( 1 ) );
	}

void Actor::TryBlink( void	)
	{
	float average_blink_time;
	Event *new_event;

	if ( next_blink_time <= level.time )
		{
		if ( emotion == "angry" )
			average_blink_time = 6.0f;
		else if ( emotion == "nervous" )
			average_blink_time = 2.0f;
		else
			average_blink_time = 4.0f;

		new_event = new Event( EV_Morph );
		new_event->AddString( "morph_lid-lshut" );
		new_event->AddFloat( 100.0f );
		new_event->AddFloat( .15f );
		new_event->AddInteger( true );
		ProcessEvent( new_event );

		new_event = new Event( EV_Morph );
		new_event->AddString( "morph_lid-rshut" );
		new_event->AddFloat( 100.0f );
		new_event->AddFloat( .15f );
		new_event->AddInteger( true );
		ProcessEvent( new_event );

		next_blink_time = level.time + average_blink_time + G_CRandom( average_blink_time / 4.0f );
		}
	}



void Actor::SetMouthAngle( Event *ev )
	{
	int tag_num;
	float angle_percent;
	Vector mouth_angles;


	angle_percent = ev->GetFloat( 1 );

	if ( angle_percent < 0.0f )
		angle_percent = 0.0f;

	if ( angle_percent > 1.0f )
		angle_percent = 1.0f;

	tag_num = gi.Tag_NumForName( edict->s.modelindex, "tag_mouth" );

	if ( tag_num != -1 )
		{
		SetControllerTag( ACTOR_MOUTH_TAG, tag_num );

		mouth_angles = vec_zero;
		mouth_angles[PITCH] = max_mouth_angle * angle_percent;

		SetControllerAngles( ACTOR_MOUTH_TAG, mouth_angles );
		}
	}

void Actor::DialogAnimDone( Event * )
	{
	SetAnim( "idle" );
	}

void Actor::SetHealth( Event *ev	)
	{
	health = ev->GetFloat( 1 ); //* edict->s.scale

   if (max_health < health )
		{
		max_health = health;
		}
	
	}

void Actor::SetMaxHealth( Event *ev	)
	{
	max_health = ev->GetFloat( 1 ); // * edict->s.scale;
	}

void Actor::SetTurnSpeed( Event *ev	)
	{
   movementSubsystem->setTurnSpeed(ev->GetFloat( 1 ) );	
	}

void Actor::SetMaxInactiveTime( Event *ev	)
	{
	max_inactive_time = ev->GetFloat( 1 );
	}

bool Actor::IsEntityAlive( const Entity *ent )
	{
	return ( ent && !ent->deadflag && ( ent->health > 0.0f ) && !(ent->flags & FL_NOTARGET) && level.ai_on );
	}
