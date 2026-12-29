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
#include "behavior_combat.h"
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
	Actor &
	)

	{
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
	Event *
	)

	{
	anim_done = true;
	}


BehaviorReturnCode_t	PickupEntity::Evaluate
	(
	Actor &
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
	Event *
	)

	{
	anim_done = true;
	}


BehaviorReturnCode_t	ThrowEntity::Evaluate
	(
	Actor &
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
	Actor &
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
	Actor &
	)

	{
	if ( beam )
		{
		beam->ProcessEvent( EV_Remove );
		beam = NULL;
		}
	}

