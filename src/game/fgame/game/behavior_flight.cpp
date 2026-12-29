// GAME-03: Decomposed from behavior.cpp (flying, hovering and landing behaviors)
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
#include "behavior_flight.h"
#include "actor.h"
#include "doors.h"
#include "object.h"
#include "explosion.h"
#include "weaputils.h"
#include "player.h"

CLASS_DECLARATION( Behavior, FlyToPoint, NULL )
	{
		{ NULL, NULL }
	};

FlyToPoint::FlyToPoint()
	{
	turn_speed = 10.0;
	old_turn_speed = turn_speed;
	speed = 480.0;
	random_allowed = true;
	force_goal = false;
	adjustYawAndRoll = true;
	offsetOrigin = false;

	avoidtime = 0;
	stuck = 0;
	use_temp_goal = false;

	old_forward_speed = 0;
	}

void FlyToPoint::SetTurnSpeed( float new_turn_speed )
	{
	turn_speed = new_turn_speed;
	}

void FlyToPoint::SetGoalPoint( const Vector &goal_point )
	{
	if ( goal_point != goal )
		avoidtime = 0;

	goal = goal_point;
	}

void FlyToPoint::SetRandomAllowed( qboolean allowed )
	{
	random_allowed = allowed;
	}

void FlyToPoint::SetSpeed( float speed_value )
	{
	speed = speed_value;
	}

void FlyToPoint::ForceGoal( void )
	{
	force_goal = true;
	}

void FlyToPoint::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyToPoint::Begin
	(
	Actor &self
	)

	{
   avoidtime = 0;
	old_forward_speed = self.movementSubsystem->getForwardSpeed();	
	stuck = 0;
	use_temp_goal = false;
	}

BehaviorReturnCode_t	FlyToPoint::Evaluate
	(
	Actor &self
	)

	{
   trace_t trace;
   Vector dir;
   Vector ang;
	float time;
	float length;
	float old_yaw;
	float old_pitch;
	
	float x_offset = 0;
	float y_offset = 0;
	//float z_offset = 0;


   if (offsetOrigin)
		{
   	x_offset = self.centroid.x - self.origin.x;
   	y_offset = self.centroid.y - self.origin.y;
	   //z_offset = self.centroid.z - self.origin.z;
		
		self.origin.x+=x_offset;
	   self.origin.y+=y_offset;
	   //self.origin.z+=z_offset;
		}

	if ( self.movementSubsystem->getLastMove() != STEPMOVE_OK )
		stuck++;
	else
		stuck = 0;


	if ( stuck > 1 || ( avoidtime <= level.time ) )
      {
		time = G_Random( .3f ) + .3f;

		use_temp_goal = false;

		if ( !force_goal )
			{
			trace = G_Trace( self.origin, self.mins, self.maxs, goal, &self, self.edict->clipmask, false, "FlyToPoint" );
						
			if ( ( trace.fraction < 0.5f ) || ( stuck > 2 ) )
				{
				old_turn_speed = self.movementSubsystem->getTurnSpeed();
				self.movementSubsystem->setTurnSpeed( 60 );
				temp_goal = ChooseRandomDirection( self, goal, &time, MASK_WATER, false );
				
				self.movementSubsystem->setTurnSpeed( old_turn_speed );
				use_temp_goal = true;
				avoidtime = level.time + time;

				stuck = 0;
				}
			else
				{
				goal = trace.endpos;
				avoidtime = level.time + time;
				}
			}
		else
			{
			avoidtime = level.time + time;
			}
		
		if ( use_temp_goal )
			dir = temp_goal - self.origin;						
		else
			dir = goal - self.origin;			

		length = dir.length();
      dir.normalize();
		
      ang = dir.toAngles();
		
		if ( ( length > 150.0f ) && random_allowed && !use_temp_goal )
			{
			//ang[YAW]   += G_Random( 20 ) - 5.0;
			//ang[PITCH] += G_Random( 20 ) - 5.0;
			}

		target_angle = ang;

		target_angle[YAW]   = AngleNormalize360( target_angle[YAW] );
		target_angle[PITCH] = AngleNormalize360( target_angle[PITCH] );
      }

	if ( (self.angles[YAW] != target_angle[YAW]) || (self.angles[PITCH] != target_angle[PITCH]) )
      {
		self.movementSubsystem->setForwardSpeed( speed * 0.8f );
      }
	else
      {
		self.movementSubsystem->setForwardSpeed( speed );
      }

	old_yaw   = self.angles[YAW];
	old_pitch = self.angles[PITCH];
	
	ang[YAW]   = LerpAngle( self.angles[YAW],   target_angle[YAW],   turn_speed );
	ang[PITCH] = LerpAngle( self.angles[PITCH], target_angle[PITCH], turn_speed );
	ang[ROLL]  = 0;
	
	if( adjustYawAndRoll )
		{
	   
		if ( ( AngleDelta( ang[YAW], old_yaw ) > 0.0f ) && ( ( ang[ROLL] > 315.0f ) || ( ang[ROLL] <= 45.0f ) ) )
			{
			ang[ROLL] += 5.0f;
			}
		else if ( ( AngleDelta( ang[YAW], old_yaw ) < 0.0f ) && ( ( ang[ROLL] < 45.0f ) || ( ang[ROLL] >= 315.0f ) ) )
			{
			ang[ROLL] -= 5.0f;
			}
		else
			{
			if ( ang[ROLL] != 0.0f )
				{
				
				if ( ang[ROLL] < 5.0f || ang[ROLL] > 355.0f )
					{
					ang[ROLL] = 0.0f;
					}
				else
					{
					if ( ang[ROLL] < 180.0f )
						ang[ROLL] += 5.0f;
					else
						ang[ROLL] -= 5.0f;
					}
				}
			}
		}

	ang[YAW]   = AngleNormalize360( ang[YAW] );
	ang[PITCH] = AngleNormalize360( ang[PITCH] );
	ang[ROLL]  = AngleNormalize360( ang[ROLL] );

	// Don't get stuck if still turning

	if ( ( AngleDelta( ang[YAW], old_yaw ) > .5 ) || ( AngleDelta( ang[YAW], old_yaw ) < -.5 ) ||
		  ( AngleDelta( ang[PITCH], old_pitch ) > .5 ) || ( AngleDelta( ang[PITCH], old_pitch ) < -.5 ) )
		{
		stuck = 0;
		}

	self.setAngles( ang );

	if (offsetOrigin)
		{
   	self.origin.x-=x_offset;
	   self.origin.y-=y_offset;
	   //self.origin.z-=z_offset;
		}

	return BEHAVIOR_EVALUATING;
	}

float FlyToPoint::LerpAngle( float old_angle, float new_angle, float lerp_amount )
	{
	float diff;
	float abs_diff;
	float lerp_angle;

	new_angle = AngleNormalize360( new_angle );
	old_angle = AngleNormalize360( old_angle );

	diff = new_angle - old_angle;

	if ( diff > 180.0f )
      {
		diff -= 360.0f;
      }

	if ( diff < -180.0f )
      {
		diff += 360.0f;
      }

	lerp_angle = old_angle;
	
	abs_diff = diff;

	if ( abs_diff < 0.0f )
      {
		abs_diff = -abs_diff;
      }

	if ( abs_diff < lerp_amount )
      {
		lerp_amount = abs_diff;
      }

	if ( diff < 0.0f )
      {
		lerp_angle -= lerp_amount;
      }
	else if ( diff > 0.0f )
      {
		lerp_angle += lerp_amount;
      }
	
	lerp_angle = AngleNormalize360( lerp_angle );

	return lerp_angle;
	}

void FlyToPoint::End
	(
	Actor &self
	)

	{
	self.movementSubsystem->setForwardSpeed( old_forward_speed );	
	}

/****************************************************************************

  FlyCircle Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, FlyCircle, NULL )
	{
		{ &EV_Behavior_Args,	&FlyCircle::SetArgs },
		{ NULL, NULL }
	};

FlyCircle::FlyCircle()
	{
	anim = "fly";	
	fly_clockwise = true;
	circle_player = false;
	original_z = 0.0f;
	}

void FlyCircle::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	fly_clockwise = ev->GetBoolean( 2 );

	if (ev->NumArgs() > 2 )
		fly.setAdjustYawAndRoll( ev->GetBoolean( 3 ) );
	
	if (ev->NumArgs() > 3 )
		circle_player = ev->GetBoolean ( 4 );
	else
		circle_player = false;	
	
	if (ev->NumArgs() > 4 )
		fly.SetSpeed( ev->GetFloat( 5 ) );
	}

void FlyCircle::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyCircle::Begin
	(
	Actor &self
	)

	{
	original_z = self.origin.z;

	if ( anim.length() )
      {
		self.SetAnim( anim );
      }

	fly.Begin( self );
	fly.SetTurnSpeed( 5.0f );
	}

BehaviorReturnCode_t	FlyCircle::Evaluate
	(
	Actor &self
	)

	{
   Vector goal;
	trace_t trace;
	Vector dir;
	Vector angle;
	Vector left;
	qboolean too_far = false;
	Vector new_dir;
	Vector fly_dir;
	
	
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( !self.IsEntityAlive( currentEnemy ) && !circle_player )
      {
      return BEHAVIOR_SUCCESS;
      }


	if ( self.movementSubsystem->getLastMove() == STEPMOVE_OK )
		{
		fly.SetTurnSpeed( 5.0f );

		if (circle_player)
			{
			Player *player = NULL;
			Player *temp_player = NULL;

			// Make sure the player is alive and well
			for(int i = 0; i < game.maxclients; i++)
				{
				temp_player = GetPlayer(i);		
			
				// don't target while player is not in the game or he's in notarget
				if ( temp_player && !( temp_player->flags & FL_NOTARGET ) )
					{
					player = temp_player;
					break;
					}
				}

			if ( !player )
				return BEHAVIOR_SUCCESS;
						
			dir = player->centroid - self.origin;
			dir.z = 0.0f;

			if ( dir.length() > ( ( self.origin.z - player->centroid.z ) / .5f ) )
				{
				too_far = true;
				}

			}
		else
			{
			dir = currentEnemy->centroid - self.origin;
			dir.z = 0.0f;

			if ( dir.length() > ( ( self.origin.z - currentEnemy->centroid.z ) / 2.0f ) )
				{
				too_far = true;
				}

			}

		angle = dir.toAngles();

		angle.AngleVectors( NULL, &left, NULL );

		if ( fly_clockwise )
			fly_dir = left;
		else
			fly_dir = left * -1.0f;

		dir.normalize();

		if ( too_far )
			{
			new_dir = ( fly_dir * 0.5f ) + ( dir * 0.5f );
			new_dir.normalize();
			}
		else
			{
			new_dir = fly_dir;
			}

		//goal = self.origin + new_dir * 200;
		goal = self.origin + ( new_dir * 700.0f );

		trace = G_Trace( self.origin, self.mins, self.maxs, goal, &self, self.edict->clipmask, false, "FlyCircle" );

		if ( trace.fraction < 1.0f )
			{
			if ( too_far )
				trace.fraction /= 2.0f;

			new_dir = ( fly_dir * trace.fraction ) + ( dir * ( 1.0f - trace.fraction ) );
			new_dir.normalize();

			//goal = self.origin + new_dir * 200;
			goal = self.origin + ( new_dir * 700.0f );
			}
		else
			{
			goal = trace.endpos;
			}

		fly.SetGoalPoint( goal );
		}
	else
		{
		fly.SetTurnSpeed( 20.0f );
		}

	fly.Evaluate( self );

	return BEHAVIOR_EVALUATING;
	}

void FlyCircle::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}

/****************************************************************************

  Land Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, Land, NULL )
	{
		{ &EV_Behavior_Args,	&Land::SetArgs },
		{ NULL, NULL }
	};

Land::Land()
	{
	anim = "fly";
	}

void Land::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );
	}

void Land::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void Land::Begin
	(
	Actor &self
	)

	{
	if ( anim.length() )
      {
		self.SetAnim( anim );
      }

	self.velocity = Vector(0, 0, -40);
	}

BehaviorReturnCode_t	Land::Evaluate
	(
	Actor &self
	)

	{
	self.angles[PITCH] = 0.0f;
	self.angles[ROLL]  = 0.0f;

	self.setAngles( self.angles );

	self.velocity.z -= 400.0f * level.frametime;

	if ( self.velocity.z < -200.0f )
      {
		self.velocity.z = -200.0f;
      }

   if ( !self.groundentity )
      return BEHAVIOR_EVALUATING;

	return BEHAVIOR_SUCCESS;
	}

void Land::End
	(
	Actor &
	)

	{
	}


/****************************************************************************

  Hover Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, Hover, NULL )
	{
		{ &EV_Behavior_Args, &Hover::SetArgs },
		{ NULL, NULL }
	};

Hover::Hover()
	{
	anim = "fly";
	}

void Hover::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );
	}

void Hover::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void Hover::Begin
	(
	Actor &self
	)

	{
	if ( anim.length() )
      {
		self.SetAnim( anim );
      }
   
	fly.Begin( self );	
	}

BehaviorReturnCode_t	Hover::Evaluate
	(
	Actor &self
	)

	{
	//self.angles[PITCH] = 0;
	self.angles[ROLL]  = 0;

	self.setAngles( self.angles );
	self.movementSubsystem->setForwardSpeed( 0 );

	return BEHAVIOR_EVALUATING;
	}

void Hover::End
	(
	Actor &self
	)

	{
	fly.End(self);
	}
