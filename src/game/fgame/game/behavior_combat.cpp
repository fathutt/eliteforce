// GAME-03: Decomposed from behavior.cpp (ground combat, chase, shock and dodge behaviors)
//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/behavior.cpp                                  $
// $Revision:: 135                                                            $
//   $Author:: Steven                                                         $
//     $Date:: 10/13/03 9:11a                                                 $
//
// Copyright (C) 1998 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
// DESCRIPTION:
// Behaviors used by the AI.
//

#include "_pch_cpp.h"
//#include "g_local.h"
#include "behavior.h"
#include "actor.h"
#include "doors.h"
#include "object.h"
#include "explosion.h"
#include "weaputils.h"
#include "player.h"

CLASS_DECLARATION( Behavior, Wander, NULL )
	{
		{ &EV_Behavior_Args,	&Wander::SetArgs },
		{ NULL, NULL }
	};

void Wander::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );
	}

void Wander::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nseek:\n" );

	}

void Wander::Begin
	(
	Actor &self
	)

	{
   avoidtime = 0;
   avoidvec = vec_zero;

	if ( anim.length() )
		{
		self.SetAnim( anim );
		}
	}


BehaviorReturnCode_t	Wander::Evaluate
	(
	Actor &self
	)

	{
   if ( ( self.movementSubsystem->getLastMove() != STEPMOVE_OK ) || ( avoidtime <= level.time ) )
      {
      Vector dir;
      Vector ang;
      float time;

      time = 5.0f;
		//self.Chatter( "snd_idle", 4 );
      avoidvec = ChooseRandomDirection( self, avoidvec, &time, 0, false );
      self.movementSubsystem->setMovingBackwards( false );
      avoidtime = level.time + time;
      }

	float maxSpeed = 100.0f;
	if ( self.movementSubsystem->getMoveSpeed() != 1.0f )
		{	
		maxSpeed = self.movementSubsystem->getMoveSpeed();
		}

	self.movementSubsystem->Accelerate( 
			self.movementSubsystem->SteerTowardsPoint( avoidvec, vec_zero, self.movementSubsystem->getMoveDir(), maxSpeed)
		);

	return BEHAVIOR_EVALUATING;
	}

void Wander::End
	(
	Actor &self
	)

	{
	}

/****************************************************************************

  GetCloseToEnemy Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, GetCloseToEnemy, NULL )
	{
		{ &EV_Behavior_Args,	&GetCloseToEnemy::SetArgs },
		{ NULL, NULL }
	};

void GetCloseToEnemy::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		forever = ev->GetBoolean( 2 );
	else
		forever = true;
	}

void GetCloseToEnemy::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nchase:\n" );
   chase.ShowInfo( self );
	}

void GetCloseToEnemy::Begin
	(
	Actor &self
	)

	{
   Vector dir;
	dir = self.movementSubsystem->getAnimDir();
	dir = dir.toAngles();
	self.setAngles( dir );

   if ( !anim.length() )
      {
		anim = "run";
      }

	if ( anim != self.animname || self.newanim.length() )
      {
		self.SetAnim( anim, EV_Actor_NotifyBehavior );
      }

	chase.Begin( self );
	wander.Begin( self );

	next_think_time = 0;
   
	}

BehaviorReturnCode_t	GetCloseToEnemy::Evaluate
	(
	Actor &self
	)

	{
	qboolean result;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( next_think_time <= level.time )
		{
		if ( self.groundentity && ( self.groundentity->s.number == currentEnemy->entnum ) )
			{
			wander.Evaluate( self );
			result = true;
			}
		else
			{
			float radius=96.0f;
			chase.SetGoal( currentEnemy, radius, self );			

			result = chase.Evaluate( self );
			}

		if ( self.GetActorFlag( ACTOR_FLAG_SIMPLE_PATHFINDING ) )
			next_think_time = level.time + ( 2.0f * FRAMETIME );
		else
			next_think_time = 0.0f;
		}
	else
		result = true;

	if ( !forever && !result )
		return BEHAVIOR_SUCCESS;

	return BEHAVIOR_EVALUATING;
	}

void GetCloseToEnemy::End
	(
	Actor &self
	)

	{
	chase.End( self );
	wander.End( self );
	}

/****************************************************************************

  GetCloseToPlayer Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, GetCloseToPlayer, NULL )
	{
		{ &EV_Behavior_Args,	&GetCloseToPlayer::SetArgs },
		{ NULL, NULL }
	};

void GetCloseToPlayer::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		forever = ev->GetBoolean( 2 );
	else
		forever = true;

	if ( ev->NumArgs() > 2 )
		speed = ev->GetFloat( 3 );
	else
		speed = 100;
	}

void GetCloseToPlayer::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nchase:\n" );
   chase.ShowInfo( self );
	}

void GetCloseToPlayer::Begin
	(
	Actor &self
	)

	{
	if ( !anim.length() )
      {
		anim = "run";
      }

	if ( anim != self.animname || self.newanim.length() )
      {
		self.SetAnim( anim, EV_Actor_NotifyBehavior );
      }

	chase.Begin( self );
	wander.Begin( self );
	
	self.movementSubsystem->setForwardSpeed( speed );

	next_think_time = 0;
	}

BehaviorReturnCode_t	GetCloseToPlayer::Evaluate
	(
	Actor &self
	)

	{
	qboolean result;
	
	Player *player = NULL;
	Player *temp_player = NULL;
	// Make sure the player is alive and well
	for(int i = 0; i < game.maxclients; i++)
		{
		temp_player = GetPlayer(i);		
		
		// don't target while player is not in the game or he's in notarget
		if( temp_player && !( temp_player->flags & FL_NOTARGET ) )
			{
			player = temp_player;
			break;
			}
		}

	if ( !player )
		return BEHAVIOR_SUCCESS;

	if ( next_think_time <= level.time )
		{
		if ( self.groundentity && ( self.groundentity->s.number == player->entnum ) )
			{
			wander.Evaluate( self );
			result = true;
			}
		else
			{
			float radius=96.0f;
			chase.SetGoal( player, radius, self );			

			result = chase.Evaluate( self );
			}

		if ( self.GetActorFlag( ACTOR_FLAG_SIMPLE_PATHFINDING ) )
			next_think_time = level.time + ( 2.0f * FRAMETIME );
		else
			next_think_time = 0.0f;
		}
	else
		result = true;

	if ( !forever && !result )
		return BEHAVIOR_SUCCESS;

	return BEHAVIOR_EVALUATING;
	}

void GetCloseToPlayer::End
	(
	Actor &self
	)

	{
	chase.End( self );
	wander.End( self );
	self.movementSubsystem->setForwardSpeed( 0 );
	}

/****************************************************************************

  RetreatFromEnemy Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, RetreatFromEnemy, NULL )
	{
		{ &EV_Behavior_Args, &RetreatFromEnemy::SetArgs },
		{ NULL, NULL }
	};

void RetreatFromEnemy::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		forever = ev->GetBoolean( 2 );
	else
		forever = true;
	}

void RetreatFromEnemy::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nchase:\n" );
   chase.ShowInfo( self );
	}

void RetreatFromEnemy::Begin
	(
	Actor &self
	)

	{
	if ( !anim.length() )
      {
		anim = "run";
      }

	if ( anim != self.animname || self.newanim.length() )
      {
		self.SetAnim( anim, EV_Actor_NotifyBehavior );
      }

	chase.Begin( self );
	wander.Begin( self );

	next_think_time = 0;
	}

BehaviorReturnCode_t	RetreatFromEnemy::Evaluate
	(
	Actor &self
	)

	{
	qboolean result;
	Entity *currentEnemy;

	currentEnemy = self.enemyManager->GetCurrentEnemy();

	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( next_think_time <= level.time )
		{
		if ( self.groundentity && ( self.groundentity->s.number == currentEnemy->entnum ) )
			{
			wander.Evaluate( self );
			result = true;
			}
		else
			{
			
			float currentZ = self.centroid.z; 
			Vector FleeVec = (self.centroid - currentEnemy->centroid) + self.centroid;
			FleeVec.z = currentZ;

			trace_t trace;
			trace = G_Trace( self.centroid, self.mins, self.maxs, FleeVec, NULL, MASK_SOLID, false, "RetreatFromEnemy" );
			
			float radius=96.0f;
			chase.SetGoal( trace.endpos, radius, self );

			result = chase.Evaluate( self );
			}

		if ( self.GetActorFlag( ACTOR_FLAG_SIMPLE_PATHFINDING ) )
			next_think_time = level.time + ( 2.0f * FRAMETIME );
		else
			next_think_time = 0.0f;
		}
	else
		result = true;

	if ( !forever && !result )
		return BEHAVIOR_SUCCESS;

	return BEHAVIOR_EVALUATING;
	}

void RetreatFromEnemy::End
	(
	Actor &self
	)

	{
	chase.End( self );
	wander.End( self );
	}

/****************************************************************************

  GotoDeadEnemy Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, GotoDeadEnemy, NULL )
	{
		{ &EV_Behavior_Args,	&GotoDeadEnemy::SetArgs },
		{ NULL, NULL }
	};

void GotoDeadEnemy::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );
	}

void GotoDeadEnemy::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nchase:\n" );
   chase.ShowInfo( self );
	}

void GotoDeadEnemy::Begin
	(
	Actor &self
	)

	{
	if ( !anim.length() )
      {
		anim = "run";
      }

	if ( anim != self.animname || self.newanim.length() )
      {
		self.SetAnim( anim, EV_Actor_NotifyBehavior );
      }

	chase.Begin( self );
	}

BehaviorReturnCode_t	GotoDeadEnemy::Evaluate
	(
	Actor &self
	)

	{
	qboolean result;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( !currentEnemy->deadflag )
		return BEHAVIOR_SUCCESS;

	float radius=96.0f;
	chase.SetGoal( currentEnemy->origin, radius, self );

	result = chase.Evaluate( self );

	if ( !result )
		return BEHAVIOR_SUCCESS;

	return BEHAVIOR_EVALUATING;
	}

void GotoDeadEnemy::End
	(
	Actor &self
	)

	{
	chase.End( self );
	}

/****************************************************************************

  Investigate Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, Investigate, NULL )
	{
		{ &EV_Behavior_Args,	&Investigate::SetArgs },
		{ NULL, NULL }
	};

#define INVESTIGATE_MODE_INVESTIGATE	0
#define INVESTIGATE_MODE_LOOKAROUND		1
#define INVESTIGATE_MODE_RETURN			2
#define INVESTIGATE_MODE_TURN2			3

Investigate::Investigate()
	{
	investigate_time = 10.0f;
	moveanim = "run";
	lookaroundanim = "idle";
	curioustime = 0.0f;
	lookaroundtime = 2.0f;
	mode = INVESTIGATE_MODE_INVESTIGATE;
	return_to_original_location = true;
	start_yaw = 0.0f;
	}

void Investigate::SetArgs
	(
	Event *ev
	)

	{
	moveanim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		investigate_time = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 2 )
		return_to_original_location = ev->GetBoolean( 3 );
	else
		return_to_original_location = true;

	if( ev->NumArgs() > 3 )
		lookaroundanim = ev->GetString( 4 );

	if( ev->NumArgs() > 4 )
		lookaroundtime = ev->GetFloat( 5 );
	}

void Investigate::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nchase:\n" );
   chase.ShowInfo( self );
   gi.Printf( "\nanim: %s\n", moveanim.c_str() );
   gi.Printf( "curioustime: %f\n", curioustime );
   gi.Printf( "goal: ( %f, %f, %f )\n", goal.x, goal.y, goal.z );
	}

void Investigate::Begin(
	Actor &self
	)
	
{
// Note: the state machine for this character needs to use "forgetenemies" or it will get
//  stuck in a loop.

	Vector trace_start_pos;
	Vector trace_end_pos;
	PathNode *goal_node;
	
	// Find the goal position
	if( self.sensoryPerception->GetLastSoundType() == SOUNDTYPE_NONE )
	{
		EntityPtr enemy = self.enemyManager->GetCurrentEnemy();
		if( enemy != NULL )
		{
			// Didn't hear a sound... must've seen someone
			goal = enemy->origin;
		}
		else
		{
			// Didn't hear or see anything?  wtf?!  Just hang out where you are, ai.
			goal = self.origin; 
		}
	}
	else
	{
		// Heard a sound
		goal = self.sensoryPerception->GetNoisePosition();
	}
	
	// Try to find a pathnode close to the goal position to ensure good pathfinding
	
	goal_node = self.NearestNodeInPVS( goal );
	if ( goal_node )
	{
		goal = goal_node->origin;
	}
	
	// Let anyone else who cares know that this guy is investigating
	
	self.SetActorFlag( ACTOR_FLAG_INVESTIGATING, true );
	
	// Only search for a set amount of time before returning to non-investigative state
	
	curioustime = level.time + investigate_time;

	// Make some sounds?
	
	self.Chatter( "snd_investigate" );
	
	// Setup movement code to move toward the goal position
	
	chase.Begin( self );
	chase.SetGoal( goal, 96.0f, self );

	// Turn toward ???

	turnto.Begin( self );
	
	// Don't start movement anim if it's so close there will be no actual movement
	
	if ( moveanim.length() && ( Vector::DistanceXY( goal, self.origin ) >= 100.0f ) )
	{
		self.SetAnim( moveanim );
	}
	
	start_pos = self.origin;
	start_yaw = self.angles[YAW];
}

BehaviorReturnCode_t Investigate::Evaluate(
	Actor &self
	)
{
	Vector dir;
	Vector angles;
	Steering::ReturnValue steeringResult;
	
	switch ( mode )
	{
	// Go to spot where the noise was heard
	case INVESTIGATE_MODE_INVESTIGATE:
		
		// Go to next mode if time elapsed or pathing failed
		
		steeringResult = chase.Evaluate( self );
		if ( (steeringResult != Steering::EVALUATING) || curioustime < level.time )
		{
			mode = INVESTIGATE_MODE_LOOKAROUND;
			self.SetAnim( lookaroundanim );
			lookaroundtime_end = level.time + lookaroundtime;
		}
		else
		{
			// Go to next mode if close enough to goal position
			
			float dist = Vector::DistanceXY( goal, self.origin );
			if( dist < 100.0f )
			{
				mode = INVESTIGATE_MODE_LOOKAROUND;
				self.SetAnim( lookaroundanim );
				lookaroundtime_end = level.time + lookaroundtime;
			}
		}
		
		break;
		
	// look around for stuff for a second
	case INVESTIGATE_MODE_LOOKAROUND:
		
		if( level.time > lookaroundtime_end )
		{
			curioustime = level.time + (investigate_time * 2.0f );
			mode = INVESTIGATE_MODE_RETURN;
			self.SetAnim( moveanim );
		}
		
		break;
		
	// go back from whence you came, foul beast
	case INVESTIGATE_MODE_RETURN :
		
		if ( !return_to_original_location )
			return BEHAVIOR_SUCCESS;
		
		// Return back to our original position
		chase.SetGoal( start_pos, 96.0f, self );
		
		if ( chase.Evaluate( self ) != Steering::EVALUATING )
			mode = INVESTIGATE_MODE_TURN2;
		
		if ( curioustime < level.time )
			return BEHAVIOR_SUCCESS;
		
		break;

	// got stuck going back to start position, just face original direction?
	case INVESTIGATE_MODE_TURN2 :
		
		self.SetAnim( "idle" );
		
		// Turn back to our original direction
		
		turnto.SetDirection( start_yaw );
		if ( !turnto.Evaluate( self ) )
			return BEHAVIOR_SUCCESS;
		
		break;
	}
	
	return BEHAVIOR_EVALUATING;
}

void Investigate::End
(
	Actor &self
	)
	
{
	self.SetActorFlag( ACTOR_FLAG_INVESTIGATING, false );
	self.SetActorFlag( ACTOR_FLAG_NOISE_HEARD, false );
	chase.End( self );
	turnto.End( self );
}

/****************************************************************************

  TurnInvestigate Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, TurnInvestigate, NULL )
	{
		{ &EV_Behavior_Args,	&TurnInvestigate::SetArgs },
		{ NULL, NULL }
	};

void TurnInvestigate::SetArgs
	(
	Event *ev
	)

	{
	left_anim  = ev->GetString( 1 );
	right_anim = ev->GetString( 2 );
	turn_speed = ev->GetFloat( 3 );
	}

void TurnInvestigate::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "goal: ( %f, %f, %f )\n", goal.x, goal.y, goal.z );
	}

void TurnInvestigate::Begin
	(
	Actor &self
	)

	{
	goal = self.sensoryPerception->GetNoisePosition();
	self.SetActorFlag( ACTOR_FLAG_INVESTIGATING, true );
	self.SetAnim( "idle" );
	}

BehaviorReturnCode_t	TurnInvestigate::Evaluate
	(
	Actor &self
	)

	{
	str turn_anim_name;

	Vector dir;
	self.angles.AngleVectors( &dir );

	Vector newSteeringForce = self.movementSubsystem->SteerTowardsPoint( goal, vec_zero, dir, 1.0f);

	// See if we have turned all of the way to the noise position

	if ( ( newSteeringForce[YAW] < .5f ) && ( newSteeringForce[YAW] > -.5f ) )
		return BEHAVIOR_SUCCESS;

	// Make sure we are not turning faster than out turn speed
	if ( newSteeringForce[YAW] > turn_speed )
		{
		newSteeringForce[YAW] = turn_speed;
		}

	if ( newSteeringForce[YAW] < -turn_speed )
		{
		newSteeringForce[YAW] = -turn_speed;
		}

	newSteeringForce[PITCH] = 0.0f;
	newSteeringForce[ROLL]  = 0.0f;

	// Set the correct animation (left or right)

	if ( newSteeringForce[YAW] > 0.0f )
		turn_anim_name = left_anim;
	else
		turn_anim_name = right_anim;

	if ( turn_anim_name != self.animname )
		self.SetAnim( turn_anim_name );

	// Actually turn here

	self.movementSubsystem->Accelerate( newSteeringForce );

	return BEHAVIOR_EVALUATING;
	}

void TurnInvestigate::End
	(
	Actor &self
	)

	{
	self.SetActorFlag( ACTOR_FLAG_INVESTIGATING, false );
	self.SetActorFlag( ACTOR_FLAG_NOISE_HEARD, false );
	}

/****************************************************************************

  TurnToEnemy Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, TurnToEnemy, NULL )
	{
		{ &EV_Behavior_Args,			&TurnToEnemy::SetArgs },
		{ &EV_Behavior_AnimDone,		&TurnToEnemy::AnimDone },
		{ NULL, NULL }
	};

void TurnToEnemy::SetArgs
	(
	Event *ev
	)

	{
	left_anim  = ev->GetString( 1 );
	right_anim = ev->GetString( 2 );
	turn_speed = ev->GetFloat( 3 );
	forever    = ev->GetBoolean( 4 );

	if ( ev->NumArgs() > 4 )
		use_last_known_position = ev->GetBoolean( 5 );
	else
		use_last_known_position = false;
	}

void TurnToEnemy::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void TurnToEnemy::Begin
	(
	Actor &self
	)

	{

	self.SetAnim( "idle" );
	}

void TurnToEnemy::AnimDone
	(
	Event *ev
	)

	{
	anim_done = true;
	}


BehaviorReturnCode_t	TurnToEnemy::Evaluate
	(
	Actor &self
	)

	{

	Entity *currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	Vector dir;
	self.angles.AngleVectors( &dir );

	Vector targetPosition=currentEnemy->origin;
	if ( use_last_known_position )
		{
		targetPosition = self.last_known_enemy_pos;
		}

	Vector newSteeringForce = self.movementSubsystem->SteerTowardsPoint( targetPosition, vec_zero, dir, 1.0f );

	// See if we have turned all of the way to the enemy position
	if ( ( newSteeringForce[YAW] < .5f ) && ( newSteeringForce[YAW] > -.5f ) )
		newSteeringForce[YAW] = 0.0f;

	// Make sure we are not turning faster than out turn speed

	if ( newSteeringForce[YAW] > turn_speed )
		{
		newSteeringForce[YAW] = turn_speed;
		}

	if ( newSteeringForce[YAW] < -turn_speed )
		{
		newSteeringForce[YAW] = -turn_speed;
		}

	newSteeringForce[PITCH] = 0.0f;
	newSteeringForce[ROLL]  = 0.0f;

	// Set the correct animation (left or right)
	str turn_anim_name;
	if ( newSteeringForce[YAW] > 0.0f )
		turn_anim_name = left_anim;
	else if ( newSteeringForce[YAW] < 0.0f )
		turn_anim_name = right_anim;
	else if ( anim_done )
		turn_anim_name = "idle";
	else
		turn_anim_name = self.animname.c_str();

	if ( turn_anim_name != self.animname )
		self.SetAnim( turn_anim_name, EV_Actor_NotifyBehavior );

	// Actually turn here

	self.movementSubsystem->Accelerate( newSteeringForce );

	// See if we have turned all of the way to the enemy position

	if ( ( newSteeringForce[YAW] < turn_speed ) && ( newSteeringForce[YAW] > -turn_speed ) && !forever )
		return BEHAVIOR_SUCCESS;

	anim_done = false;

	return BEHAVIOR_EVALUATING;
	}

void TurnToEnemy::End
	(
	Actor &self
	)

	{
	}

/****************************************************************************

  PickupEntity Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, PickupEntity, NULL )
	{
		{ &EV_Behavior_Args,		&PickupEntity::SetArgs },
		{ &EV_Behavior_AnimDone,	&PickupEntity::AnimDone },
		{ NULL, NULL }
	};

void PickupEntity::SetArgs
	(
	Event *ev
	)

	{
	ent_to_pickup    = ev->GetEntity( 1 );
	pickup_anim_name = ev->GetString( 2 );
	}

void PickupEntity::Begin
	(
	Actor &self
	)

	{
	anim_done = false;
	self.pickup_ent = ent_to_pickup;

	self.SetAnim( pickup_anim_name.c_str(), EV_Actor_NotifyBehavior );
	}

void PickupEntity::AnimDone
	(
	Event *ev
	)

	{
	anim_done = true;
	}


BehaviorReturnCode_t	PickupEntity::Evaluate
	(
	Actor &self
	)

	{
	if ( !ent_to_pickup )
		return BEHAVIOR_SUCCESS;

	if ( anim_done )
		return BEHAVIOR_SUCCESS;

	return BEHAVIOR_EVALUATING;
	}

void PickupEntity::End
	(
	Actor &self
	)

	{
	self.SetAnim( "idle" );
	self.pickup_ent = NULL;
	}

/****************************************************************************

  ThrowEntity Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, ThrowEntity, NULL )
	{
		{ &EV_Behavior_Args,		&ThrowEntity::SetArgs },
		{ &EV_Behavior_AnimDone,	&ThrowEntity::AnimDone },
		{ NULL, NULL }
	};

void ThrowEntity::SetArgs
	(
	Event *ev
	)

	{
	throw_anim_name = ev->GetString( 1 );
	}

void ThrowEntity::Begin
	(
	Actor &self
	)

	{
	anim_done = false;
	self.SetAnim( throw_anim_name, EV_Actor_NotifyBehavior );
	}

void ThrowEntity::AnimDone
	(
	Event *ev
	)

	{
	anim_done = true;
	}


BehaviorReturnCode_t	ThrowEntity::Evaluate
	(
	Actor &self
	)

	{
	if ( anim_done )
		return BEHAVIOR_SUCCESS;

	return BEHAVIOR_EVALUATING;
	}

void ThrowEntity::End
	(
	Actor &self
	)

	{
	self.SetAnim( "idle" );
	}



/****************************************************************************
*****************************************************************************

  Behaviors for specific creatures

*****************************************************************************
****************************************************************************/



/****************************************************************************

  BurrowAttack Class Definition

****************************************************************************/

#define BURROW_MODE_MOVING  0
#define BURROW_MODE_ATTACK  1

CLASS_DECLARATION( Behavior, BurrowAttack, NULL )
	{
		{ NULL, NULL }
	};

void BurrowAttack::SetArgs
	(
	Event *ev
	)

	{
	use_last_known_position = ev->GetBoolean( 1 );
	}

void BurrowAttack::Begin
	(
	Actor &self
	)

	{
	Vector attack_dir;
	Vector start_pos;
	Vector end_pos;
	trace_t trace;

	if ( self.animname != "idle_down" )
		self.SetAnim( "idle_down" );

	// Setup our goal point
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();

	if ( currentEnemy )
		{
		if ( use_last_known_position )
			goal = self.last_known_enemy_pos;
		else
			goal = currentEnemy->origin;

		start_pos = goal + Vector( "0 0 10" );
		end_pos = start_pos + Vector( "0 0 -250" );

		trace = G_Trace( start_pos, vec_zero, vec_zero, end_pos, NULL, MASK_DEADSOLID, false, "BurrowAttack::Begin" );

		goal = trace.endpos;
		}

	// Setup our starting point, a little ways in front of our origin

	attack_dir = goal - self.origin;

	too_close = false;

	if ( attack_dir.length() < 300.0f )
		too_close = true;

	attack_dir.normalize();

	attack_origin = self.origin + ( attack_dir * 100.0f );

	burrow_mode = BURROW_MODE_MOVING;

	stage = self.stage;

	burrow_speed = 80.0f;

	if ( stage == 3 )
		{
		attacks_left = 2;
		}
	else if ( stage == 4 )
		{
		attacks_left = 3 + (int)G_Random( 3.0f );
		burrow_speed = 120.0f;
		}
	}

BehaviorReturnCode_t	BurrowAttack::Evaluate
	(
	Actor &self
	)

	{
	Vector attack_dir;
	Vector new_origin;
	float total_dist;
	Vector start_pos;
	Vector end_pos;
	Entity *dirt;
	trace_t trace;
	Vector temp_angles;
	int cont;
	Vector temp_endpos;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( too_close )
		return BEHAVIOR_SUCCESS;

	switch ( burrow_mode )
		{
		case BURROW_MODE_MOVING :

			attack_dir = goal - attack_origin;
			total_dist = attack_dir.length();
			attack_dir.normalize();

			if ( total_dist < burrow_speed )
				{
				new_origin = goal;
				}
			else
				{
				new_origin = attack_origin + ( attack_dir * burrow_speed );
				total_dist = burrow_speed;
				}

			// Spawn in dirt or water

			start_pos = attack_origin + attack_dir + Vector( "0 0 10" );
			end_pos = start_pos + Vector( "0 0 -250" );

			trace = G_Trace( start_pos, vec_zero, vec_zero, end_pos, NULL, MASK_DEADSOLID | MASK_WATER, false, "BurrowAttack" );

			temp_endpos = trace.endpos;
			temp_endpos -=  Vector( "0 0 5" );
			cont = gi.pointcontents( temp_endpos, 0 );

			dirt = new Entity( ENTITY_CREATE_FLAG_ANIMATE );

			dirt->setOrigin( trace.endpos );

			temp_angles = vec_zero;

			if (cont & MASK_WATER)
				dirt->setModel( "fx_splashsmall.tik" );
			else
				dirt->setModel( "fx_dirtcloud.tik" );

			dirt->setAngles( temp_angles );

			dirt->animate->RandomAnimate( "idle" );

			dirt->PostEvent( EV_Remove, 5.0f );

			attack_origin = new_origin;

			if ( attack_origin == goal )
				{
				// Got to our goal position, do attack

				if ( stage == 1 )
					{
					SpawnArm( self, leg1, attack_origin + Vector( " 25  25 0" ), "attack1", 0.0f );
					SpawnArm( self, leg2, attack_origin + Vector( " 25 -25 0" ), "attack1", 0.0f );
					SpawnArm( self, leg3, attack_origin + Vector( "-25  25 0" ), "attack1", 0.0f );
					SpawnArm( self, leg4, attack_origin + Vector( "-25 -25 0" ), "attack1", 0.0f );
					}
				else if ( stage == 2 )
					{
					SpawnArm( self, leg1, attack_origin + Vector( " 25   0 0" ), "attack2",   0.0f );
					SpawnArm( self, leg2, attack_origin + Vector( "-25  25 0" ), "attack2", 120.0f );
					SpawnArm( self, leg3, attack_origin + Vector( "-25 -25 0" ), "attack2", 240.0f );
					}
				else
					{
					SpawnArm( self, leg1, attack_origin, "attack1", 0.0f );
					}

				burrow_mode = BURROW_MODE_ATTACK;
				}

			break;
		case BURROW_MODE_ATTACK :

			// Wait until all of the legs are done

			if ( !leg1 && !leg2 && !leg3 && !leg4 )
				{
				if ( self.animname != "idle_down" )
					self.SetAnim( "idle_down" );

				if ( ( stage == 1 ) || ( stage == 2 ) )
					{
					return BEHAVIOR_SUCCESS;
					}
				else
					{
					attacks_left--;

					if ( attacks_left > 0 )
						{
						if ( use_last_known_position )
							if ( self.sensoryPerception->CanSeeEntity( &self , currentEnemy , true , true ) )
								goal = currentEnemy->origin;
							else
								return BEHAVIOR_SUCCESS;
						else
							goal = currentEnemy->origin;

						burrow_mode = BURROW_MODE_MOVING;
						}
					else
						{
						return BEHAVIOR_SUCCESS;
						}
					}
				}

			break;
		}

	return BEHAVIOR_EVALUATING;
	}

void BurrowAttack::SpawnArm
	(
	Actor &self,
	EntityPtr &leg,
	const Vector &original_arm_origin,
	const char *anim_name,
	float angle
	)

	{
	Vector angles;
	trace_t trace;
	Vector start_pos;
	Vector end_pos;
	str anim_to_play;
	Entity *leg_animate_ptr;
	Vector dir;
	Entity *dirt;
	Vector arm_origin;


	// Find correct spot to spawn

	arm_origin = original_arm_origin;

	arm_origin[2] = -575.0f;

	start_pos = arm_origin + Vector( "0 0 64" );
	end_pos = arm_origin - Vector( "0 0 100" );

	//trace = G_Trace( start_pos, Vector(-5, -5, 0), Vector(5, 5, 0), end_pos, NULL, MASK_DEADSOLID, false, "BurrowAttack" );
	trace = G_Trace( start_pos, Vector(-10.0f, -10.0f, 0.0f), Vector(10.0f, 10.0f, 0.0f), end_pos, NULL, MASK_DEADSOLID, false, "BurrowAttack" );

	arm_origin = trace.endpos;

	// Make sure can spawn here

	end_pos = arm_origin + Vector( "0 0 50" );

	trace = G_Trace( arm_origin, Vector(-10.0f, -10.0f, 0.0f), Vector(10.0f, 10.0f, 0.0f), end_pos, NULL, MASK_DEADSOLID, false, "BurrowAttack" );

	if ( ( trace.fraction < 1.0f ) || trace.startsolid || trace.allsolid )
		{
		if ( trace.entityNum == ENTITYNUM_WORLD || !( trace.ent && trace.ent->entity && trace.ent->entity->takedamage ) )
			return;
		}

	// Spawn some dirt

	dirt = new Entity( ENTITY_CREATE_FLAG_ANIMATE );

	dirt->setOrigin( arm_origin );
	dirt->setModel( "fx_dirtcloud.tik" );
	dirt->setAngles( vec_zero );
	dirt->animate->RandomAnimate( "idle" );
	dirt->PostEvent( EV_Remove, 5.0f );

	// Spawn leg

	leg = new Entity( ENTITY_CREATE_FLAG_ANIMATE );

	leg->setModel( "vmama_arm.tik" );
	leg->setOrigin( arm_origin );

	leg->ProcessPendingEvents();

	//leg->edict->clipmask	= MASK_MONSTERSOLID;
	leg->setContents( 0 );
	leg->setSolidType( SOLID_NOT );

	leg->PostEvent( EV_BecomeNonSolid, 0.0f );

	angles = vec_zero;
	angles[YAW] = angle;

	leg->setAngles( angles );

	anim_to_play = anim_name;

	// See if we should get stuck or not

	if ( strcmp( anim_name, "attack1" ) == 0 )
		{
		end_pos = arm_origin + Vector( "0 0 250" );

		leg_animate_ptr = leg;

		trace = G_Trace( arm_origin, Vector(-5.0f, -5.0f, 0.0f), Vector(5.0f, 5.0f, 0.0f), end_pos, leg_animate_ptr, MASK_DEADSOLID, false, "BurrowAttack" );

		if ( trace.fraction != 1.0f )
			{
			if ( self.animname != "struggle" )
				self.SetAnim( "struggle" );

			anim_to_play = "getstuck";
			}
		}

	// Damage entities in way

	if ( strcmp( anim_name, "attack1" ) == 0 )
		{
		start_pos = arm_origin;
		end_pos = arm_origin + Vector( "0 0 250" );

		dir = Vector ( G_CRandom( 5.0f ), G_CRandom( 5.0f ), 10.0f );
		}
	else
		{
		start_pos = arm_origin + Vector( "0 0 10" );

		angles.AngleVectors( &dir );

		end_pos = start_pos + ( dir * 250.0f );
		}

	leg_animate_ptr = leg;

	MeleeAttack( start_pos, end_pos, 50.0f, &self, MOD_IMPALE, 10.0f, 0.0f, 0.0f, 100.0f );

	leg->animate->RandomAnimate( anim_to_play.c_str(), EV_Remove );
	}

void BurrowAttack::End
	(
	Actor &self
	)

	{
	}

/****************************************************************************

  CircleEnemy Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, CircleEnemy, NULL )
	{
		{ &EV_Behavior_Args,			&CircleEnemy::SetArgs },
		{ NULL, NULL }
	};

void CircleEnemy::SetArgs
	(
	Event *ev
	)

	{
	center_part_name = ev->GetString( 1 );
	}

void CircleEnemy::Begin
	(
	Actor &self
	)

	{
	ent_to_circle = self.enemyManager->GetCurrentEnemy();
	last_angle_change = 0;
	}

float CircleEnemy::GetAngleDiff
	(
	const Actor &self,
	const Actor *center_actor,
	const Vector &origin
	)

	{
	Vector dir;
	Vector enemy_angles;
	Vector actor_angles;
	float angle_diff;

	if ( !ent_to_circle )
		return 0.0f;

	dir = ent_to_circle->origin - center_actor->origin;
	enemy_angles = dir.toAngles();

	dir = origin - center_actor->origin;
	actor_angles = dir.toAngles();

	angle_diff = AngleDelta( actor_angles[YAW], enemy_angles[YAW] );

	return angle_diff;
	}

#define MAX_CIRCLE_ACCELERATION  .125
#define MAX_CIRCLE_VELOCITY  10

BehaviorReturnCode_t	CircleEnemy::Evaluate
	(
	Actor &self
	)

	{
	Vector dir;
	Actor *center_actor;
	Vector actor_angles;
	float angle_diff;
	float other_angle_diff;
	float abs_angle_diff;
	float other_abs_angle_diff = 180.0f;
	float angle_change = MAX_CIRCLE_VELOCITY;
	float length;
	float real_angle_change;
	Actor *other;


	if ( !ent_to_circle )
		return BEHAVIOR_SUCCESS;

	center_actor = self.FindPartActor( center_part_name.c_str() );

	if ( !center_actor )
		return BEHAVIOR_SUCCESS;

	angle_diff = GetAngleDiff( self, center_actor, self.origin );

	if ( angle_diff < 0.0f )
		abs_angle_diff = -angle_diff;
	else
		abs_angle_diff = angle_diff;

	other = self.FindPartActor( self.part_name );

	if ( other )
		{
		other_angle_diff = GetAngleDiff( self, center_actor, other->origin );

		if ( other_angle_diff < 0.0f )
			other_abs_angle_diff = -other_angle_diff;
		else
			other_abs_angle_diff = other_angle_diff;
		}

	if ( abs_angle_diff < other_abs_angle_diff )
		{
		// Turn towards enemy

		if ( abs_angle_diff < angle_change )
			angle_change = abs_angle_diff;

		if ( angle_diff < 0.0f )
			real_angle_change = angle_change;
		else
			real_angle_change = -angle_change;
		}
	else
		{
		// Turn away from enemy

		if ( 180.0f - abs_angle_diff < angle_change )
			angle_change = 180.0f - abs_angle_diff;

		if ( angle_diff < 0.0f )
			real_angle_change = -angle_change;
		else
			real_angle_change = angle_change;
		}

	if ( ( real_angle_change < 1.0f ) && ( real_angle_change > -1.0f ) )
		real_angle_change = 0.0f;

	if ( real_angle_change > 0.0f )
		{
		if ( real_angle_change > ( last_angle_change + MAX_CIRCLE_ACCELERATION ) )
			real_angle_change = last_angle_change + MAX_CIRCLE_ACCELERATION;
		}
	else if ( real_angle_change < 0.0f )
		{
		if ( real_angle_change < ( last_angle_change - MAX_CIRCLE_ACCELERATION ) )
			real_angle_change = last_angle_change - MAX_CIRCLE_ACCELERATION;
		}

	last_angle_change = real_angle_change;

	dir = self.origin - center_actor->origin;
	length = dir.length();

	actor_angles = dir.toAngles();
	actor_angles[YAW] += real_angle_change;

	// Find new position

	actor_angles.AngleVectors( &dir, NULL, NULL );

	dir *= length;
	dir.z = 0.0f;

	self.setOrigin( center_actor->origin + dir );

	// Set the actors angle to look at the center

	dir[0] = -dir[0];
	dir[1] = -dir[1];
	dir[2] = -dir[2];

	self.angles[YAW] = dir.toYaw();
	self.setAngles( self.angles );

	return BEHAVIOR_EVALUATING;
	}

void CircleEnemy::End
	(
	Actor &self
	)

	{
	}
/****************************************************************************

  CircleCurrentEnemy Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, CircleCurrentEnemy, NULL )
	{
		{ &EV_Behavior_Args,			&CircleCurrentEnemy::SetArgs },
		{ NULL, NULL }
	};

void CircleCurrentEnemy::SetArgs
	(
	Event *ev
	)

	{
	anim = "walk";
	
	radius = 0;
	maintainDistance = true;
	clockwise = true;
	
	if (ev->NumArgs() > 0 )
		anim = ev->GetString( 1 );

	if (ev->NumArgs() > 1 )
		radius = ev->GetFloat( 2 );

	if (ev->NumArgs() > 2 )
		maintainDistance = ev->GetBoolean( 3 );

	if (ev->NumArgs() > 3 )
		clockwise = ev->GetBoolean( 4 );
	
	}

void CircleCurrentEnemy::Begin
	(
	Actor &self
	)

	{
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;
	
	self.SetAnim(anim);
	dirToEnemy = self.origin - currentEnemy->origin;

	if(!radius)
		radius = dirToEnemy.length();
	
	stuck = 0;
	stuckCheck = 0;

	if (clockwise)
		{
		turnAngle = 90;
		}
	else
		turnAngle = -90;

	oldAngle = 0;
	angleAdjusted = false;
	}


BehaviorReturnCode_t	CircleCurrentEnemy::Evaluate
	(
	Actor &self
	)

	{
	Vector dir;
	Vector dirAngles;
	Vector Angles;

	float dirYaw;
	
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	dirToEnemy = currentEnemy->origin - self.origin;
	dirYaw = dirToEnemy.toYaw();
	
	if(!stuck)
		{
		float len = dirToEnemy.length();
		if(len > radius && maintainDistance && !angleAdjusted)
			{
			oldAngle = turnAngle;
			turnAngle*=.5f;
			angleAdjusted = true;
			}

		if(len <= radius && angleAdjusted)
			{
			turnAngle = oldAngle;
			angleAdjusted = false;
			}
		}

	dirYaw+=turnAngle;

	self.angles[YAW] = dirYaw;

	if ( self.movementSubsystem->getLastMove() != STEPMOVE_OK ) 
      {
		if(stuck >= 2)
			{
			if(stuck < 3 )
				{
				turnAngle = -turnAngle;
				}
			else
				{
				self.angles[YAW] = dirYaw + angleStep;
				angleStep += 45.0f;
				}
			}

		stuck++;
      }
	
	stuckCheck++;
	if(stuckCheck > stuck)
		{
		stuckCheck = 0;
		stuck = 0;
		angleStep = 45.0f;
		}

	self.setAngles(self.angles);
		
	return BEHAVIOR_EVALUATING;
	}

void CircleCurrentEnemy::End
	(
	Actor &self
	)

	{
	
	}

/****************************************************************************

  ChaoticDodge Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, ChaoticDodge, NULL )
	{
		{ &EV_Behavior_Args,			&ChaoticDodge::SetArgs },
		{ NULL, NULL }
	};

void ChaoticDodge::SetArgs
	(
	Event *ev
	)

	{
	anim = "walk";
	stuck = 0;
	time = .5;
	changeTime = 0;
	turnspeed = 45;
	adjusting = false;
	turnAngle = 0;
	
	if (ev->NumArgs() > 0 )
		anim = ev->GetString( 1 );

	if (ev->NumArgs() > 1 )
		time = ev->GetFloat( 2 );

	if (ev->NumArgs() > 2 )
		turnspeed = ev->GetFloat( 3 );
	
	}

void ChaoticDodge::Begin
	(
	Actor &self
	)

	{
	self.SetAnim(anim);

	}


BehaviorReturnCode_t	ChaoticDodge::Evaluate
	(
	Actor &self
	)

	{

	float dirYaw = GetNewYaw();

	float CurrentYaw = self.origin.toYaw();
		
	if ( self.movementSubsystem->getLastMove() != STEPMOVE_OK ) 
      {
		stuck++;
		turnAngle += 30.0f;
		if (stuck > 3 )
			{
			self.angles[YAW]+=turnAngle;
			self.setAngles(self.angles);
			time=1;
			changeTime = level.time + time;
			stuck = 0;
			turnAngle = 0.0f;
			}
		}

	if ( level.time <= changeTime )
		return BEHAVIOR_EVALUATING;
	
	dirYaw+=CurrentYaw;

	self.angles[YAW] = dirYaw;
	self.setAngles(self.angles);	
	time = G_Random ( .15f ) +.15f;
	changeTime = level.time + time;
		
	return BEHAVIOR_EVALUATING;
	}

float ChaoticDodge::GetNewYaw
   (
	void
	)

	{
	float dirYaw = G_Random( 20.0f ) + turnspeed;
	float randomSide = G_Random();
		if (randomSide < .5f )
			randomSide = 1.0f;
		else
			randomSide = -1.0f;
	
	dirYaw*=randomSide;
	
	return dirYaw;
	}

void ChaoticDodge::End
	(
	Actor &self
	)

	{
	
	}
/****************************************************************************

  ShockWater Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, ShockWater, NULL )
	{
		{ NULL, NULL }
	};

ShockWater::ShockWater()
	{
	left_beam   = NULL;
	right_beam  = NULL;
	center_beam = NULL;
	already_started = false;
	}

void ShockWater::Begin
	(
	Actor &self
	)

	{
	}

BehaviorReturnCode_t	ShockWater::Evaluate
	(
	Actor &self
	)

	{
	Vector left_tag_orig;
	Vector right_tag_orig;
	Vector end_pos;
	Vector center_point;
	Actor *center_actor;
	trace_t  trace;
	Entity *hit_entity;
	Vector diff_vect;
	float diff;
	Vector dir;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	center_actor = self.FindPartActor( "body" );

	if ( !center_actor )
		return BEHAVIOR_SUCCESS;

	if ( ( self.newanimnum == -1 ) && !already_started )
		{
		// Get tag positions
		self.GetTag( "tag_left",  &left_tag_orig );
		self.GetTag( "tag_right", &right_tag_orig );

		// Get end position
		end_pos = left_tag_orig + right_tag_orig;
		end_pos *= .5f;
		end_pos[2] -= 120.0f;

		dir = end_pos - self.origin;
		dir.z = 0.0f;
		dir *= 0.5f;

		end_pos += dir;

		// Add the left and right beams
      left_beam   = CreateBeam( NULL, "emap1", left_tag_orig, end_pos, 10, 1.5f, 0.2f );
		right_beam  = CreateBeam( NULL, "emap1", right_tag_orig, end_pos, 10, 1.5f, 0.2f );

		center_point = center_actor->origin;

		trace = G_Trace( center_point, vec_zero, vec_zero, end_pos, &self, MASK_SHOT, false, "ShockAttack" );

		if ( ( trace.fraction < 1.0f ) && ( trace.entityNum != center_actor->entnum ) )
			{
			hit_entity = G_GetEntity( trace.entityNum );
			if ( hit_entity )
            {
				center_point = hit_entity->origin;
            }
			}
		else
			{
			// Shock head
			center_actor->AddStateFlag( STATE_FLAG_IN_PAIN );

			center_actor->SpawnEffect( "fx_elecstrike.tik", center_actor->origin, vec_zero, 2.0f );
			center_actor->Sound( "sound/weapons/sword/electric/hitmix2.wav", 0, 1.0f, 500.0f );
			}

      // create the center beam
      center_beam = CreateBeam( NULL, "emap1", end_pos, center_point, 20, 3.0f, 0.2f );

		// Damage player if in water
	
		diff_vect = currentEnemy->origin - center_actor->origin;
		diff_vect[2] = 0.0f;

		diff = diff_vect.length();
		//if ( diff < 240 && self.currentEnemy->groundentity )
		if ( ( diff < 350.0f ) && currentEnemy->groundentity )
			{
			currentEnemy->Damage( &self, &self, 10, Vector (0.0f, 0.0f, 0.0f), Vector (0.0f, 0.0f, 0.0f), Vector (0.0f, 0.0f, 0.0f), 0, 0, MOD_ELECTRICWATER );
			}

		already_started = true;
		}

	return BEHAVIOR_EVALUATING;
	}

void ShockWater::End
	(
	Actor &self
	)

	{
   delete left_beam;
	delete right_beam;
	delete center_beam;
	}

/****************************************************************************

  Shock Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, Shock, NULL )
	{
		{ &EV_Behavior_Args,			&Shock::SetArgs },
		{ NULL, NULL }
	};

Shock::Shock()
	{
	beam = NULL;
	damage = 10;
	already_started = false;
	random_angle = 0;
	beamShader = "emap1";
	z_offset = 100;
	}

void Shock::SetArgs
	(
	Event *ev
	)

	{
	tag_name = ev->GetString( 1 );
	beamShader = ev->GetString( 2 );

	if ( ev->NumArgs() > 3 )
      {
		damage = ev->GetInteger( 3 );
      }

	if ( ev->NumArgs() > 3 )
      {
		random_angle = ev->GetFloat( 4 );
      }
	
	if ( ev->NumArgs() > 4 )
		z_offset = ev->GetFloat( 5 );
	}

void Shock::Begin
	(
	Actor &self
	)

	{
	}

BehaviorReturnCode_t	Shock::Evaluate
	(
	Actor &self
	)

	{
	Vector tag_orig;
	Vector angles;
	Vector end_pos;
	trace_t  trace;
	Vector dir;
	float yaw_diff;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( ( self.newanimnum == -1 ) && !already_started )
		{
		// Get tag position
		if ( tag_name.length() == 0 )
         {
			return BEHAVIOR_SUCCESS;
         }

		self.GetTag( tag_name.c_str(), &tag_orig );

		// See if the enemy is in front of us

		dir = currentEnemy->centroid - self.centroid;
		angles = dir.toAngles();

		yaw_diff = AngleNormalize180( angles[YAW] - self.angles[YAW] );

		//if ( ( yaw_diff < 60.0f ) && ( yaw_diff > -60.0f ) )
		//	{
			// The enemy is in front of us

			angles[YAW] += G_CRandom( random_angle );

			angles.AngleVectors( &end_pos, NULL, NULL );
			end_pos *= 500.0f;
			end_pos += tag_orig;
			end_pos.z -= z_offset;
		//	}
      /*
		else
			{
			// Get end position
			angles = self.angles;

			angles[YAW] += G_Random( random_angle ) - ( random_angle / 2.0f );
			angles[PITCH] = 0.0f;
			angles[ROLL] = 0.0f;

			angles.AngleVectors( &end_pos, NULL, NULL );
			end_pos *= 500.0f;
			end_pos += tag_orig;
			end_pos.z -= z_offset;
			}
      */
		trace = G_Trace( tag_orig, Vector (-15.0f, -15.0f, -15.0f), Vector (15.0f, 15.0f, 15.0f), end_pos, &self, MASK_SHOT, false, "ShockAttack" );

		if ( ( trace.fraction < 1.0f ) && ( trace.entityNum == currentEnemy->entnum ) )
			{
			end_pos = currentEnemy->centroid;
			dir = end_pos - tag_orig;
			dir.normalize();
			currentEnemy->Damage( &self, &self, damage, vec_zero, dir, vec_zero, 0, 0, MOD_ELECTRIC );
			}

		// Add the beam
		beam = CreateBeam( NULL, beamShader.c_str(), tag_orig, end_pos, 2, 1.5f, 0.25f );

      already_started = true;
		}
	else if ( already_started )
		{
		self.GetTag( tag_name.c_str(), &tag_orig );
      if ( beam )
         beam->setOrigin( tag_orig );         
		}

	return BEHAVIOR_EVALUATING;
	}

void Shock::End
	(
	Actor &self
	)

	{
	if ( beam )
		{
		beam->ProcessEvent( EV_Remove );
		beam = NULL;
		}
	}

/****************************************************************************

  MultiShock Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, MultiShock, NULL )
	{
		{ &EV_Behavior_Args,			&MultiShock::SetArgs },
		{ NULL, NULL }
	};

MultiShock::MultiShock()
	{
	beam1 = NULL;
	beam2 = NULL;
	damage = 10;
	already_started = false;
	random_angle = 0;
	beamShader = "emap1";
	z_offset = 100;
	}

void MultiShock::SetArgs
	(
	Event *ev
	)

	{
	tag_name1 = ev->GetString( 1 );
	tag_name2 = ev->GetString( 2 );
	beamShader = ev->GetString( 3 );
	damage = ev->GetFloat( 4 );
	random_angle = ev->GetFloat( 5 );
	z_offset = ev->GetFloat( 6 );
	}
	

void MultiShock::Begin
	(
	Actor &self
	)

	{
	}

BehaviorReturnCode_t	MultiShock::Evaluate
	(
	Actor &self
	)

	{
	Vector tag1_orig;
	Vector tag2_orig;

	Vector angles;
	Vector end_pos1;
	Vector end_pos2;

	trace_t  trace;
	Vector dir;
	float yaw_diff;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;
	
	//if ( self.newanimnum == -1 && !already_started )
	if ( !already_started )
		{
		// Get tag position
		if ( tag_name1.length() == 0 )
			return BEHAVIOR_SUCCESS;
         
		if ( tag_name2.length() == 0 )
			return BEHAVIOR_SUCCESS;

		self.GetTag( tag_name1.c_str(), &tag1_orig );
		self.GetTag( tag_name2.c_str(), &tag2_orig );

		// See if the enemy is in front of us

		dir = currentEnemy->origin - self.origin;
		angles = dir.toAngles();

		yaw_diff = AngleNormalize180( angles[YAW] - self.angles[YAW] );

		if ( ( yaw_diff < 60.0f ) && ( yaw_diff > -60.0f ) )
			{
			// The enemy is in front of us

			angles[YAW] += G_CRandom( random_angle );

			angles.AngleVectors( &end_pos1, NULL, NULL );
			end_pos1 *= 500.0f;
			end_pos1 += tag1_orig;
			end_pos1.z -= z_offset;

			angles.AngleVectors( &end_pos2, NULL, NULL );
			end_pos2 *= 500.0f;
			end_pos2 += tag1_orig;
			end_pos2.z -= z_offset;
			}
		else
			{
			// Get end position
			angles = self.angles;

			angles[YAW] += G_Random( random_angle ) - ( random_angle / 2.0f );
			angles[PITCH] = 0.0f;
			angles[ROLL] = 0.0f;

			angles.AngleVectors( &end_pos1, NULL, NULL );
			end_pos1 *= 500.0f;
			end_pos1 += tag1_orig;
			end_pos1.z -= z_offset;
			
			angles.AngleVectors( &end_pos2, NULL, NULL );
			end_pos2 *= 500.0f;
			end_pos2 += tag1_orig;
			end_pos2.z -= z_offset;
			}

		trace = G_Trace( tag1_orig, Vector (-15.0f, -15.0f, -15.0f), Vector (15.0f, 15.0f, 15.0f), end_pos1, &self, MASK_SHOT, false, "ShockAttack" );

		if ( ( trace.fraction < 1.0f ) && ( trace.entityNum == currentEnemy->entnum ) )
			{
			end_pos1 = currentEnemy->centroid;
			dir = end_pos1 - tag1_orig;
			dir.normalize();
			currentEnemy->Damage( &self, &self, damage, vec_zero, dir, vec_zero, 0, 0, MOD_ELECTRIC );
			}

		// Add the beam
		beam1 = CreateBeam( NULL, beamShader.c_str(), tag1_orig, end_pos1, 20, 1.5f, 0.2f );

		trace = G_Trace( tag2_orig, Vector (-15.0f, -15.0f, -15.0f), Vector (15.0f, 15.0f, 15.0f), end_pos2, &self, MASK_SHOT, false, "ShockAttack" );

		if ( ( trace.fraction < 1.0f ) && ( trace.entityNum == currentEnemy->entnum ) )
			{
			end_pos2 = currentEnemy->centroid;
			dir = end_pos2 - tag2_orig;
			dir.normalize();
			currentEnemy->Damage( &self, &self, damage, vec_zero, dir, vec_zero, 0, 0, MOD_ELECTRIC );
			}

		// Add the beam
		beam2 = CreateBeam( NULL, beamShader.c_str(), tag2_orig, end_pos2, 20, 1.5f, 0.2f );

      already_started = true;
		}
	else
		{
		self.GetTag( tag_name1.c_str(), &tag1_orig );
		self.GetTag( tag_name2.c_str(), &tag2_orig );

		if ( beam1 )
			beam1->setOrigin( tag1_orig );

		if ( beam2 )
			beam2->setOrigin( tag2_orig );
		}

	return BEHAVIOR_EVALUATING;
	}

void MultiShock::End
	(
	Actor &self
	)

	{
	if ( beam1 )
		{
		beam1->ProcessEvent( EV_Remove );
		beam1 = NULL;
		}
	
	if ( beam2 )
		{
		beam2->ProcessEvent( EV_Remove );
		beam2 = NULL;
		}
	}

/****************************************************************************

  ShockDown Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, ShockDown, NULL )
	{
		{ &EV_Behavior_Args,			&ShockDown::SetArgs },
		{ NULL, NULL }
	};

ShockDown::ShockDown()
	{
	beam = NULL;
	damage = 10;
	already_started = false;	
	beamShader = "emap1";	
	}

void ShockDown::SetArgs
	(
	Event *ev
	)

	{
	tag_name = ev->GetString( 1 );
	beamShader = ev->GetString( 2 );

	if ( ev->NumArgs() > 3 )
      {
		damage = ev->GetInteger( 3 );
      }

	}

void ShockDown::Begin
	(
	Actor &self
	)

	{
	}

BehaviorReturnCode_t	ShockDown::Evaluate
	(
	Actor &self
	)

	{
	Vector tag_orig;
	Vector angles;
	Vector end_pos;
	trace_t  trace;
	Vector dir;
	

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( ( self.newanimnum == -1 ) && !already_started )
		{
		// Get tag position
		if ( tag_name.length() == 0 )
         {
			return BEHAVIOR_SUCCESS;
         }

		self.GetTag( tag_name.c_str(), &tag_orig );

		end_pos = self.origin;
		end_pos.z -= 10000.0f;
		
		trace = G_Trace( tag_orig, Vector (-15.0f, -15.0f, -15.0f), Vector (15.0f, 15.0f, 15.0f), end_pos, &self, MASK_SHOT, false, "ShockAttack" );
		end_pos = trace.endpos;

		dir = end_pos - tag_orig;
		angles = dir.toAngles();

		if ( ( trace.fraction < 1.0f ) && ( trace.entityNum == currentEnemy->entnum ) )
			{
			end_pos = currentEnemy->centroid;
			dir = end_pos - tag_orig;
			dir.normalize();
			currentEnemy->Damage( &self, &self, damage, vec_zero, dir, vec_zero, 0, 0, MOD_ELECTRIC );
			}

		// Add the beam
		beam = CreateBeam( NULL, beamShader.c_str(), tag_orig, end_pos, 20, 1.5f, 0.2f );

      already_started = true;
		}
	else if ( already_started )
		{
		self.GetTag( tag_name.c_str(), &tag_orig );

		if ( beam )
			beam->setOrigin( tag_orig );
		}

	return BEHAVIOR_EVALUATING;
	}

void ShockDown::End
	(
	Actor &self
	)

	{
	if ( beam )
		{
		beam->ProcessEvent( EV_Remove );
		beam = NULL;
		}
	}
/****************************************************************************

  CircleAttack Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, CircleAttack, NULL )
	{
		{ &EV_Behavior_Args,			&CircleAttack::SetArgs },
		{ NULL, NULL }
	};

CircleAttack::CircleAttack()
	{
	next_time = 0.0f;
	current_direction = 1;
	number_of_attacks = 1;
	}

void CircleAttack::SetArgs
	(
	Event *ev
	)

	{
	command   = ev->GetString( 1 );
	direction = ev->GetString( 2 );
	}

Actor *CircleAttack::FindClosestPart
	(
	const Actor &self,
	float angle
	)
	{
	float closest_diff = 360.0f;
	int i;
	part_t *part;
	Entity *partent;
	Actor *partact;
	Vector dir;
	Vector angles;
	float angle_diff;
	Actor *closest_part = NULL;

	for( i = 1 ; i <= self.parts.NumObjects(); i++ )
		{
		part = &self.parts.ObjectAt( i );

		partent = part->ent;
		partact = ( Actor * )partent;

		if ( partact && ( partact->part_name == "smallarm" ) )
			{
			dir = partact->origin - self.origin;
			angles = dir.toAngles();

			angle_diff = AngleDelta( angles[ YAW ], angle );

			if ( angle_diff < 0.0f )
            {
				angle_diff = -angle_diff;
            }

			if ( angle_diff < closest_diff )
				{
				closest_part = partact;
				closest_diff = angle_diff;
				}
			}
		}

	return closest_part;
	}

void CircleAttack::Begin
	(
	Actor &self
	)

	{
	float random_direction;
	Actor *closest_part;

	// Pick which arm to start with
	random_direction = G_Random( 360.0f );

	closest_part = FindClosestPart( self, random_direction );
	if ( closest_part != NULL )
		{
		first_part   = closest_part;
		current_part = closest_part;

		closest_part->command = command;
		next_time = level.time + 0.2f;
		}

	current_direction = 1;

	if ( direction == "counterclockwise" )
      {
		current_direction = 0;
      }
	}

BehaviorReturnCode_t	CircleAttack::Evaluate
	(
	Actor &self
	)

	{
	Entity *current_part_entity;
	Actor *current_part_actor;
	Vector dir;
	Vector angles;
	Actor *closest_part;

	if ( level.time >= next_time )
		{
		current_part_entity = current_part;
		current_part_actor = ( Actor * )current_part_entity;

		// Find the next part

		dir = current_part_actor->origin - self.origin;
		angles = dir.toAngles();

		if ( direction == "changing" )
			{
			if ( number_of_attacks >= 20 )
            {
				return BEHAVIOR_SUCCESS;
            }

			if ( G_Random( 1.0f ) < .3f )
            {
				current_direction = !current_direction;
            }
			}

		if ( current_direction == 1 )
         {
			angles[YAW] -= 360.0f / 8.0f;
         }
		else
         {
			angles[YAW] += 360.0f / 8.0f;
         }

		closest_part = FindClosestPart( self, angles[YAW] );

		if ( ( closest_part == first_part ) && ( direction != "changing" ) )
         {
			return BEHAVIOR_SUCCESS;
         }

		current_part = closest_part;

		closest_part->command = command;
		next_time = level.time + 0.2f;

		number_of_attacks++;
		}

	return BEHAVIOR_EVALUATING;
	}

void CircleAttack::End
	(
	Actor &self
	)

	{
	}

/****************************************************************************

  DragEnemy Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, DragEnemy, NULL )
	{
		{ &EV_Behavior_Args,			&DragEnemy::SetArgs },
		{ NULL, NULL }
	};

void DragEnemy::SetArgs
	(
	Event *ev
	)

	{
	tag_name = ev->GetString( 1 );
	damage   = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 2 )
		drop = ev->GetBoolean( 3 );
	else
		drop = false;
	}

void DragEnemy::Begin
	(
	Actor &self
	)

	{
	Actor *body;
	Vector dir;
	Vector angles;

	ent_to_drag = self.enemyManager->GetCurrentEnemy();

	if ( !ent_to_drag )
		return;

	attached = false;

	if ( damage > 0.0f && !drop )
      {
		ent_to_drag->Damage( &self, &self, damage, vec_zero, vec_zero, vec_zero, 0, 0, MOD_EAT );
      }

	body = self.FindPartActor( "body" );

	if ( body )
		{
		dir = body->origin - self.origin;
		angles = dir.toAngles();

		target_yaw = angles[ YAW ];
		last_turn_time = level.time;
		}
	else
		{
		target_yaw = self.angles[ YAW ];
		}
	}

BehaviorReturnCode_t	DragEnemy::Evaluate
	(
	Actor &self
	)

	{
	Vector orig;
	str anim_name;

	if ( !ent_to_drag )
		return BEHAVIOR_SUCCESS;

	if ( drop && ( damage > 0.0f ) )
		{
		if ( self.GetTag( tag_name.c_str(), &orig ) )
			{
			if ( ent_to_drag->isClient() )
            {
				orig[ 2 ] -= 85.0f;
            }
			else
				{
				offset[ 2 ] = ( ent_to_drag->absmin[ 2 ] - ent_to_drag->absmax[ 2 ] ) * 0.5f;

				if ( offset[ 2 ] < -40.0f )
               {
					offset[ 2 ] -= 25.0f;
               }
				orig += offset;
				}

			ent_to_drag->setOrigin( orig );
			}

		ent_to_drag->Damage( &self, &self, damage, vec_zero, vec_zero, vec_zero, 0, 0, MOD_EAT );
		}

	if ( ent_to_drag->deadflag )
		return BEHAVIOR_SUCCESS;

	anim_name = self.animate->AnimName();

	if ( ( anim_name == "raise" ) && ( self.newanim == "" ) )
		{
		if ( !attached )
			{
			Event *ev;

			if ( damage > 0.0f )
				{
				if ( ent_to_drag->isClient() )
               {
					offset[ 2 ] -= 85.0f;
               }
				else
					{
					offset[ 2 ] = ( ent_to_drag->absmin[ 2 ] - ent_to_drag->absmax[ 2 ] ) * 0.5f;

					if ( offset[ 2 ] < -40.0f )
                  {
						offset[ 2 ] -= 25.0f;
                  }
					}

				ev = new Event( EV_Attach );
				ev->AddEntity( &self );
				ev->AddString( tag_name.c_str() );
				ev->AddInteger( false );
				ev->AddVector( offset );
				ent_to_drag->ProcessEvent( ev );

				ent_to_drag->flags |= FL_PARTIAL_IMMOBILE;
				}

			attached = true;
			}

		if ( target_yaw != self.angles[ YAW ] )
			{
			float yaw_diff = target_yaw - self.angles[ YAW ];

			if ( yaw_diff > 180.0f )
				{
				target_yaw -= 360.0f;
				yaw_diff -= 360.0f;
				}

			if ( yaw_diff < -180.0f )
				{
				target_yaw += 360.0f;
				yaw_diff += 360.0f;
				}

			if ( yaw_diff < 0.0f )
				{
				self.angles[ YAW ] -= 90.0f * (level.time - last_turn_time);

				if ( self.angles[ YAW ] < 0.0f )
               {
					self.angles[ YAW ] += 360.0f;
               }

				if ( self.angles[ YAW ] < target_yaw )
               {
					self.angles[ YAW ] = target_yaw;
               }

				self.setAngles( self.angles );
				}
			else if ( yaw_diff > 0.0f )
				{
				self.angles[ YAW ] += 90.0f * (level.time - last_turn_time);

				if ( self.angles[ YAW ] > 360.0f )
               {
					self.angles[ YAW ] -= 360.0f;
               }

				if ( self.angles[ YAW ] > target_yaw )
               {
					self.angles[ YAW ] = target_yaw;
               }

				self.setAngles( self.angles );
				}

			last_turn_time = level.time;
			}
		}

	return BEHAVIOR_EVALUATING;
	}

void DragEnemy::End
	(
	Actor &self
	)

	{
	Vector orig;
	Event *ev;
	trace_t trace;


	if ( !ent_to_drag )
		return;

	if ( drop || ( strcmp( self.currentState->getName(), "SUICIDE" ) == 0 ) )
		{
		ent_to_drag->flags &= ~FL_PARTIAL_IMMOBILE;

		ev = new Event( EV_Detach );
		ent_to_drag->ProcessEvent( ev );

		ent_to_drag->setSolidType( SOLID_BBOX );

		if ( self.GetTag( tag_name.c_str(), &orig ) )
			{
			trace = G_Trace( orig - Vector( "0 0 100" ), ent_to_drag->mins, ent_to_drag->maxs, orig, ent_to_drag, ent_to_drag->edict->clipmask, false, "DragEnemy" );

			if ( trace.allsolid )
				gi.WDPrintf( "Dropping entity into a solid!\n" );

			ent_to_drag->setOrigin( trace.endpos );

			/* if ( ent_to_drag->isClient() )
            {
				offset[2] = -85;
            }
			else
				{
				offset[2] = ( ent_to_drag->absmin[2] - ent_to_drag->absmax[2] ) * 0.5;

				if ( offset[2] < -40 )
               {
					offset[2] -= 25;
               }
				}

			ent_to_drag->setOrigin( orig + offset ); */
			}
		}

	ent_to_drag->velocity = Vector(0, 0, -20);
	}


/****************************************************************************

  PickupEnemy Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, PickupEnemy, NULL )
	{
		{ &EV_Behavior_Args,			&PickupEnemy::SetArgs },
		{ NULL, NULL }
	};

void PickupEnemy::SetArgs
	(
	Event *ev
	)

	{
	tag_name = ev->GetString( 1 );
	damage   = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 2 )
		drop = ev->GetBoolean( 3 );
	else
		drop = false;
	}

void PickupEnemy::Begin
	(
	Actor &self
	)

	{
	Actor *body;
	Vector dir;
	Vector angles;

	ent_to_drag = self.enemyManager->GetCurrentEnemy();

	if ( !ent_to_drag )
		return;

	attached = false;

	if ( ( damage > 0.0f ) && !drop )
      {
		ent_to_drag->Damage( &self, &self, damage, vec_zero, vec_zero, vec_zero, 0, 0, MOD_EAT );
      }

	body = self.FindPartActor( "body" );

	if ( body )
		{
		dir = body->origin - self.origin;
		angles = dir.toAngles();

		target_yaw = angles[ YAW ];
		last_turn_time = level.time;
		}
	else
		{
		target_yaw = self.angles[ YAW ];
		}
	}

BehaviorReturnCode_t	PickupEnemy::Evaluate
	(
	Actor &self
	)

	{
	Vector orig;
	str anim_name;

	if ( !ent_to_drag )
		return BEHAVIOR_SUCCESS;

	if ( drop && ( damage > 0.0f ) )
		{
		if ( self.GetTag( tag_name.c_str(), &orig ) )
			{
			if ( ent_to_drag->isClient() )
            {
				orig[ 2 ] -= 85.0f;
            }
			else
				{
				offset[ 2 ] = ( ent_to_drag->absmin[ 2 ] - ent_to_drag->absmax[ 2 ] ) * 0.5f;

				if ( offset[ 2 ] < -40.0f )
               {
					offset[ 2 ] -= 25.0f;
               }
				orig += offset;
				}

			ent_to_drag->setOrigin( orig );
			}

		ent_to_drag->Damage( &self, &self, damage, vec_zero, vec_zero, vec_zero, 0, 0, MOD_EAT );
		}

	if ( ent_to_drag->deadflag )
		return BEHAVIOR_SUCCESS;

	anim_name = self.animate->AnimName();

	if ( !attached )
		{
		Event *ev;

		if ( damage > 0.0f )
			{
			if ( ent_to_drag->isClient() )
            {
				offset[ 2 ] -= 85.0f;
            }
			else
				{
				offset[ 2 ] = ( ent_to_drag->absmin[ 2 ] - ent_to_drag->absmax[ 2 ] ) * 0.5f;

				if ( offset[ 2 ] < -40.0f )
               {
			      offset[ 2 ] -= 25.0f;
               }
				}

			ev = new Event( EV_Attach );
			ev->AddEntity( &self );
			ev->AddString( tag_name.c_str() );
			ev->AddInteger( false );
			ev->AddVector( offset );
			ent_to_drag->ProcessEvent( ev );

			ent_to_drag->flags |= FL_PARTIAL_IMMOBILE;
			}

		attached = true;
		}

	if ( target_yaw != self.angles[ YAW ] )
		{
		float yaw_diff = target_yaw - self.angles[ YAW ];

		if ( yaw_diff > 180.0f )
			{
			target_yaw -= 360.0f;
			yaw_diff -= 360.0f;
			}

		if ( yaw_diff < -180.0f )
			{
			target_yaw += 360.0f;
			yaw_diff += 360.0f;
			}

		if ( yaw_diff < 0.0f )
			{
			self.angles[ YAW ] -= 90.0f * (level.time - last_turn_time);

			if ( self.angles[ YAW ] < 0.0f )
            {
				self.angles[ YAW ] += 360.0f;
            }

			if ( self.angles[ YAW ] < target_yaw )
            {
				self.angles[ YAW ] = target_yaw;
            }

			self.setAngles( self.angles );
			}
		else if ( yaw_diff > 0.0f )
			{
			self.angles[ YAW ] += 90.0f * (level.time - last_turn_time);

			if ( self.angles[ YAW ] > 360.0f )
            {
				self.angles[ YAW ] -= 360.0f;
            }

			if ( self.angles[ YAW ] > target_yaw )
            {
				self.angles[ YAW ] = target_yaw;
            }

			self.setAngles( self.angles );
			}

		last_turn_time = level.time;
		}

	return BEHAVIOR_EVALUATING;
	}

void PickupEnemy::End
	(
	Actor &self
	)

	{
	Vector orig;
	Event *ev;
	trace_t trace;


	if ( !ent_to_drag )
		return;

	if ( drop || ( strcmp( self.currentState->getName(), "SUICIDE" ) == 0 ) )
		{
		ent_to_drag->flags &= ~FL_PARTIAL_IMMOBILE;

		ev = new Event( EV_Detach );
		ent_to_drag->ProcessEvent( ev );

		ent_to_drag->setSolidType( SOLID_BBOX );

		if ( self.GetTag( tag_name.c_str(), &orig ) )
			{
			trace = G_Trace( orig - Vector( "0 0 100" ), ent_to_drag->mins, ent_to_drag->maxs, orig, ent_to_drag, ent_to_drag->edict->clipmask, false, "DragEnemy" );

			if ( trace.allsolid )
				gi.WDPrintf( "Dropping entity into a solid!\n" );

			ent_to_drag->setOrigin( trace.endpos );

			/* if ( ent_to_drag->isClient() )
            {
				offset[2] = -85;
            }
			else
				{
				offset[2] = ( ent_to_drag->absmin[2] - ent_to_drag->absmax[2] ) * 0.5;

				if ( offset[2] < -40 )
               {
					offset[2] -= 25;
               }
				}

			ent_to_drag->setOrigin( orig + offset ); */
			}
		}

	ent_to_drag->velocity = Vector(0, 0, -20);
	}

