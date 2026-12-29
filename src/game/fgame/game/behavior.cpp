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

Event EV_Behavior_Args
	(
	"args",
	EV_CODEONLY,
	"SSSSSS",
	"token1 token2 token3 token4 token5 token6",
	"Gives the current behavior arguments."
	);
Event EV_Behavior_AnimDone
	(
	"animdone",
	EV_CODEONLY,
	NULL,
	NULL,
	"Tells the behavior that the current animation is done, "
	"it is not meant to be called from script."
	);
Event EV_PostureChanged_Completed
	(
	"posturechangecompleted",
	EV_CODEONLY,
	NULL,
	NULL,
	"Tells the behavior that the requested posture is active"
	);

Vector ChooseRandomDirection( Actor &self, const Vector &previousdir, float *time, int disallowcontentsmask, qboolean usepitch );

/****************************************************************************

  Behavior Class Definition

****************************************************************************/

CLASS_DECLARATION( Listener, Behavior, NULL )
	{
		{ NULL, NULL }
	};

Behavior::Behavior()
:	_controller( 0 ) // NULL
	{
	_self = NULL;
	}

void Behavior::ShowInfo
	(
	Actor &self
	)

	{
   if ( movegoal )
      {
      gi.Printf( "movegoal: ( %f, %f, %f ) - '%s'\n",
         movegoal->origin.x, movegoal->origin.y, movegoal->origin.z, movegoal->targetname.c_str() );
      }
   else
      {
      gi.Printf( "movegoal: NULL\n" );
      }
	}

void Behavior::Begin
	(
	Actor &self
	)

	{
	}

BehaviorReturnCode_t	Behavior::Evaluate
	(
	Actor &self
	)

	{
	return BEHAVIOR_SUCCESS;
	}

void Behavior::End
	(
	Actor &self
	)

	{
	}



/****************************************************************************
*****************************************************************************

  General behaviors

*****************************************************************************
****************************************************************************/



/****************************************************************************

  Idle Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, Idle, NULL )
	{
		{ NULL, NULL }
	};

void Idle::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nnexttwitch : %f\n", nexttwitch );
	}

void Idle::Begin
	(
	Actor &self
	)

	{
	nexttwitch = level.time + 10.0f + G_Random( 30.0f );
	self.SetAnim( "idle", EV_Actor_NotifyBehavior );
	}

BehaviorReturnCode_t	Idle::Evaluate
	(
	Actor &self
	)

	{
	if ( self.enemyManager->GetCurrentEnemy() )
		{
		return BEHAVIOR_EVALUATING;
		}

	if ( nexttwitch < level.time )
		{
		self.chattime += 10.0f;
		self.AddStateFlag( STATE_FLAG_TWITCH );
		return BEHAVIOR_EVALUATING;
		}
	else
		{
		//self.Chatter( "snd_idle", 1 );		
		}

	return BEHAVIOR_EVALUATING;
	}

void Idle::End
	(
	Actor &self
	)

	{
	
	}

/****************************************************************************

  Pain Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, Pain, NULL )
	{
		{ &EV_Behavior_AnimDone,	&Pain::AnimDone },
		{ NULL, NULL }
	};

void Pain::SetPainAnim
	(
	Actor &self,
	int new_pain_type,
	int new_anim_number
	)

	{
	str anim_name;

	// Determine which pain type to play

	if ( new_pain_type == PAIN_SMALL )
		anim_name = "pain_small";
	else
		anim_name = "pain";

	// Try to find the correct anim to play

	anim_name += new_anim_number;

	if ( !self.animate->HasAnim( anim_name.c_str() ) )
		{
		if ( new_pain_type == PAIN_SMALL )
			anim_name = "pain_small1";
		else
			anim_name = "pain1";

		pain_anim_number = 1;
		}

	anim_done = false;

	// Play the animation if we can

	if ( !self.animate->HasAnim( anim_name.c_str() ) )
		anim_done = true;
	else
		self.SetAnim( anim_name.c_str(), EV_Actor_NotifyBehavior );
	}

int Pain::GetNumberOfPainAnims
	(
	Actor &self,
	int new_pain_type
	)

	{
	str anim_name;
	str real_anim_name;
	int i;


	// Determine base animation name

	if ( new_pain_type == PAIN_SMALL )
		anim_name = "pain_small";
	else
		anim_name = "pain";

	// Find how many pain animations we have

	for( i = 1 ; i < 10 ; i++ )
		{
		real_anim_name = anim_name + i;

		if ( !self.animate->HasAnim( real_anim_name.c_str() ) )
			return( i - 1 );
		}

	return 9;
	}

void Pain::Begin
	(
	Actor &self
	)

	{
	str anim_name;
	int num_pain_anims;

	num_pain_anims = GetNumberOfPainAnims( self, self.pain_type );

	pain_anim_number = (int)G_Random( num_pain_anims ) + 1;

	// Figure out which type of pain to do

	if ( self.pain_type == PAIN_SMALL )
		SetPainAnim( self, PAIN_SMALL, pain_anim_number );
	else
		SetPainAnim( self, PAIN_BIG, pain_anim_number );

	current_pain_type = self.pain_type;
	number_of_pains   = 1;

	// Make sure we don't have pain any more

	self.state_flags &= ~STATE_FLAG_SMALL_PAIN;
	self.state_flags &= ~STATE_FLAG_IN_PAIN;

	max_pains = (int)G_Random( 4 ) + 4;
	}

void Pain::AnimDone
	(
	Event *ev
	)
	{
	anim_done = true;
	}

BehaviorReturnCode_t	Pain::Evaluate
	(
	Actor &self
	)

	{
	str anim_name;

	if ( self.state_flags & STATE_FLAG_SMALL_PAIN )
		{
		// See if we should play another pain animation

		if ( ( self.means_of_death != MOD_FIRE ) && ( self.means_of_death != MOD_ON_FIRE ) && ( self.means_of_death != MOD_FIRE_BLOCKABLE ) )
			{
			if ( ( self.pain_type == PAIN_SMALL ) && ( current_pain_type == PAIN_SMALL ) && ( number_of_pains < max_pains ) )
				{
				pain_anim_number++;

				number_of_pains++;

				SetPainAnim( self, PAIN_SMALL, pain_anim_number );
				}
			else if ( self.pain_type == PAIN_BIG )
				{
				pain_anim_number++;

				current_pain_type = PAIN_BIG;

				SetPainAnim( self, PAIN_BIG, pain_anim_number );
				}
			}

		// Reset pain stuff

		self.state_flags &= ~STATE_FLAG_SMALL_PAIN;
		self.state_flags &= ~STATE_FLAG_IN_PAIN;
		}

	// If the pain animation has finished, then we are done

	if ( anim_done )
		return BEHAVIOR_SUCCESS;

	return BEHAVIOR_EVALUATING;
	}

void Pain::End
	(
	Actor &self
	)

	{
	self.bullet_hits = 0;
	}

/****************************************************************************

  Watch Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, Watch, NULL )
	{
		{ &EV_Behavior_Args,			&Watch::SetArgs },
		{ NULL, NULL }
	};

Watch::Watch()
	{
	turn_speed = 360.0f;
	old_turn_speed = 0.0f;
	}

void Watch::SetArgs
	(
	Event *ev
	)

	{
	turn_speed = ev->GetFloat( 1 );
	}

void Watch::Begin
	(
	Actor &self
	)

	{
	ent_to_watch = self.enemyManager->GetCurrentEnemy();

	old_turn_speed = self.movementSubsystem->getTurnSpeed();
	self.movementSubsystem->setTurnSpeed( turn_speed );

	Vector test;
	Vector testAng;

	test = self.movementSubsystem->getMoveDir();
	testAng = test.toAngles();
	}

BehaviorReturnCode_t	Watch::Evaluate
	(
	Actor &self
	)

	{
	Vector dir;

	Vector testAng;
	dir = self.movementSubsystem->getMoveDir();
	testAng = dir.toAngles();

	if ( !ent_to_watch )
		return BEHAVIOR_SUCCESS;

	if ( self.IsEntityAlive( ent_to_watch ) )
		{		
		dir = self.movementSubsystem->getMoveDir();

		testAng = dir.toAngles();

		self.movementSubsystem->Accelerate( 
			self.movementSubsystem->SteerTowardsPoint(ent_to_watch->centroid, vec_zero, dir, 1.0f)
			);
		}

	return BEHAVIOR_EVALUATING;
	}

void Watch::End
	(
	Actor &self
	)

	{
	self.movementSubsystem->setTurnSpeed( old_turn_speed );	
	}

/****************************************************************************

  Turn Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, Turn, NULL )
	{
		{ &EV_Behavior_Args,			&Turn::SetArgs },
		{ NULL, NULL }
	};

Turn::Turn()
	{
	turn_speed = 5;
	}

void Turn::SetArgs
	(
	Event *ev
	)

	{
	turn_speed = ev->GetFloat( 1 );
	}

void Turn::Begin
	(
	Actor &self
	)

	{
	}

BehaviorReturnCode_t	Turn::Evaluate
	(
	Actor &self
	)

	{
	self.angles[YAW] += turn_speed;

	self.setAngles( self.angles );

	return BEHAVIOR_EVALUATING;
	}

void Turn::End
	(
	Actor &self
	)

	{
	}

/****************************************************************************

  Aim Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, Aim, NULL )
	{
		{ NULL, NULL }
	};

void Aim::SetTarget
	(
	Entity *ent
	)

	{
	target = ent;
	}

void Aim::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nseek:\n" );
   if ( target )
      {
      gi.Printf( "\ntarget : #%d '%s'\n", target->entnum, target->targetname.c_str() );
      }
   else
      {
      gi.Printf( "\ntarget : NULL\n" );
      }
	}

void Aim::Begin
	(
	Actor &self
	)

	{
	}

BehaviorReturnCode_t	Aim::Evaluate
	(
	Actor &self
	)

	{
   Vector dir;
   Vector ang;
   Vector pos;

	if ( !target )
		{
		return BEHAVIOR_SUCCESS;
		}

   //
   // get my gun pos
   //

	// Fixme ?
   //pos = self.GunPosition();
   //ang = self.MyGunAngles( pos, false );
	pos = self.centroid;
	ang = self.angles;
   ang.AngleVectors( &dir, NULL, NULL );
	Vector newSteeringDirection=self.movementSubsystem->SteerTowardsPoint(target->centroid, target->velocity, dir, 1400 + ( skill->value * 600 ));
	self.movementSubsystem->Accelerate( newSteeringDirection	);
	//self.Accelerate( seek.steeringforce );
	if ( newSteeringDirection.y < 0.25f )
		{
		// dead on
		return BEHAVIOR_SUCCESS;
		}

	return BEHAVIOR_EVALUATING;
	}

void Aim::End
	(
	Actor &self
	)

	{
	}

/****************************************************************************

  TurnTo Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, TurnTo, NULL )
	{
		{ &EV_Behavior_AnimDone,	&TurnTo::AnimDone },
		{ NULL, NULL }
	};

TurnTo::TurnTo()
	{
	dir = Vector( 1.0f, 0.0f, 0.0f );
	mode = 0;
	ent = NULL;
   yaw = 0;
	anim_done = true;
	useTurnAnim = true;
	_useAnims = true;
	}

void TurnTo::SetDirection
	(
	float new_yaw
	)

	{
	Vector ang;

	ang = Vector( 0.0f, new_yaw, 0.0f );
	yaw = anglemod( new_yaw );
	ang.AngleVectors( &dir, NULL, NULL );
	dir *= 100.0f;
	mode = 1;
	}

void TurnTo::useAnims( bool useAnims )
{
	_useAnims = useAnims;
}

void TurnTo::SetTarget
	(
	Entity *target_ent
	)

	{
	ent = target_ent;
	mode = 2;
	}

void TurnTo::AnimDone
	(
	Event *ev
	)

	{
	anim_done = true;
	}

void TurnTo::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nseek:\n" );

   if ( ent )
      {
      gi.Printf( "\nent: #%d '%s'\n", ent->entnum, ent->targetname.c_str() );
      }
   else
      {
      gi.Printf( "\nent: NULL\n" );
      }

   gi.Printf( "dir: ( %f, %f, %f )\n", dir.x, dir.y, dir.z );
   gi.Printf( "yaw: %f\n", yaw );
   gi.Printf( "mode: %d\n", mode );
	}

void TurnTo::Begin( Actor &self )
{
	extraFrames = 0;
	
	if ( _useAnims )
	{
		self.SetAnim( "idle" );
	}
}

BehaviorReturnCode_t	TurnTo::Evaluate( Actor &self )
{
	Vector delta;
	float ang;
	str anim_name;
	
	Vector targetPosition;
	Vector targetVelocity;
	
	if ( anim_done )
	{
		if ( _useAnims )
		{
			self.SetAnim( "idle" );
		}
		anim_done = false;
	}
	
	switch( mode )
	{
	case 1 :
		ang = angledist( yaw - self.angles.yaw() );
		if ( fabs( ang ) < 1 )
		{
			self.movementSubsystem->Accelerate( Vector( 0.0f, ang, 0.0f ) );
			
			// If turned all the way wait for animation to finish
			
			if ( anim_done || ( self.animname == "idle" ) || !_useAnims )
				return BEHAVIOR_SUCCESS;
			else
				return BEHAVIOR_EVALUATING;
		}
		
		targetPosition = self.origin + dir ;
		targetVelocity = vec_zero ;
		break;
		
	case 2 :
		if ( !ent )
		{
			return BEHAVIOR_SUCCESS;
		}
		
		delta = ent->origin - self.origin;
		yaw = delta.toYaw();
		
		targetPosition =  ent->origin;
		targetVelocity = vec_zero;
		break;
		
	default :
		return BEHAVIOR_SUCCESS;
	}
	
	Vector newSteeringForce = 
		self.movementSubsystem->SteerTowardsPoint(
		targetPosition, 
		targetVelocity, 
		self.movementSubsystem->getMoveDir(), 
		self.movementSubsystem->getMoveSpeed()
		);
	
	if ( _useAnims )
	{
		if ( extraFrames < 1 )
		{				
			if ( useTurnAnim )
			{
				if ( newSteeringForce[YAW] > 1.0f )
				{
					anim_name = "turn_left";
					anim_done = false;
				}
				else if ( newSteeringForce[YAW] < -1.0f )
				{
					anim_name = "turn_right";
					anim_done = false;
				}
				else if ( anim_done )
				{
					anim_name = "idle";
				}
				else
				{
					anim_name = self.animname;
				}
			}
			else
			{
				anim_name = "idle";
			}
			
			if ( gi.Anim_NumForName( self.edict->s.modelindex, anim_name.c_str() ) != -1 )
			{
				if ( anim_name != self.animname )
					self.SetAnim( anim_name.c_str(), EV_Actor_NotifyBehavior );
			}
			else
			{
				anim_done = true;
			}
		}
	}
	
	extraFrames++;
	if ( extraFrames > 4 || anim_name == "idle" )
	{
		extraFrames = 5;
		self.movementSubsystem->Accelerate( newSteeringForce );	
	}
	
	return BEHAVIOR_EVALUATING;
}

void TurnTo::End( Actor &self )
{
	if ( _useAnims )
	{
		self.SetAnim( "idle" );
	}

	self.movementSubsystem->setMoveSpeed( 1.0 );
}

void TurnTo::SetUseTurnAnim( bool useAnim )
	{
	useTurnAnim = useAnim;
	}

/****************************************************************************

  RotateToEnemy Class Definition -- Primarily a convience wrapper for TurnTo

****************************************************************************/
CLASS_DECLARATION( Behavior, RotateToEnemy, NULL )
	{
		{ &EV_Behavior_Args,			&RotateToEnemy::SetArgs },
		{ NULL, NULL }
	};

void RotateToEnemy::SetArgs
   (
	Event *ev
	)

	{
	if (ev->NumArgs() > 0 )
		anim = ev->GetString(1);
	else
		anim = "idle";

	if (ev->NumArgs() > 1 )
		turnSpeed = ev->GetFloat(2);
	else
		turnSpeed = 10;
	}

void RotateToEnemy::Begin
   (
	Actor &self
	)

	{

	}

BehaviorReturnCode_t RotateToEnemy::Evaluate
   (
	Actor &self
	)

	{
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	Vector dir = currentEnemy->origin - self.origin;
	float yaw_diff = AngleNormalize360( self.origin.toYaw() - dir.toYaw() );
	
	if (yaw_diff < 180.0f )
		self.angles[YAW]+=turnSpeed;

	if (yaw_diff > 180.0f )
		self.angles[YAW]-=turnSpeed;

	self.setAngles(self.angles);

	if (self.sensoryPerception->InFOV(currentEnemy) )
		return BEHAVIOR_SUCCESS;
	else
		return BEHAVIOR_EVALUATING;
	}

void RotateToEnemy::End
   (
	Actor &self
	)

	{

	}

/****************************************************************************

  HeadWatch Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, HeadWatch, NULL )
	{
		{ &EV_Behavior_Args,	&HeadWatch::SetArgs },
		{ NULL, NULL }
	};

HeadWatch::HeadWatch()
	{
	max_speed = 15;
	forever = true;
	usingEyes = false;
	}

void HeadWatch::SetArgs
	(
	Event *ev
	)

	{
	ent_to_watch = ev->GetEntity( 1 );

	if ( ev->NumArgs() > 1 )
		max_speed = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 2 )
		forever = ev->GetBoolean( 3 );
	}


void HeadWatch::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void HeadWatch::Begin
	(
	Actor &self
	)

	{
	self.SetControllerTag( ACTOR_HEAD_TAG, gi.Tag_NumForName( self.edict->s.modelindex, "Bip01 Head" ) );

	current_head_angles = self.GetControllerAngles( ACTOR_HEAD_TAG );

	self.SetActorFlag( ACTOR_FLAG_TURNING_HEAD, true );
	}

BehaviorReturnCode_t	HeadWatch::Evaluate
	(
	Actor &self
	)

	{
	Vector dir;
	Vector angles;
	int tag_num;	
	Vector tag_pos;
	Vector watch_tag_pos;
	Vector angles_diff;
	Vector watch_position;
	Actor *act = NULL;
	Vector change;
	

	if ( ent_to_watch )
		{
		tag_num = gi.Tag_NumForName( self.edict->s.modelindex, "Bip01 Head" );

		if ( tag_num < 0 )
			return BEHAVIOR_SUCCESS;

		self.GetTag( "Bip01 Head", &tag_pos );

		if ( ent_to_watch->isSubclassOf( Actor ) )
			act = (Actor *)(Entity *)ent_to_watch;

		if ( act && ( act->watch_offset != vec_zero ) )
			{
			MatrixTransformVector( act->watch_offset, ent_to_watch->orientation, watch_position );
			watch_position += ent_to_watch->origin;
			}
		else
			{			
			tag_num = gi.Tag_NumForName( ent_to_watch->edict->s.modelindex, "Bip01 Head" );
			
			if ( tag_num < 0 )
				watch_position = ent_to_watch->centroid;
			else
				{
				ent_to_watch->GetTag( "Bip01 Head", &watch_tag_pos );
				watch_position = watch_tag_pos;
				}
			}

		dir = watch_position - tag_pos;
		angles = dir.toAngles();

		angles_diff = angles - self.angles;
		}
	else
		{
		angles_diff = vec_zero;
		}

	angles_diff[YAW]   = AngleNormalize180( angles_diff[YAW] );
	angles_diff[PITCH] = AngleNormalize180( angles_diff[PITCH] );

	if (usingEyes)
		{
		if (angles_diff[YAW] > (self.minEyeYawAngle + (self.minEyeYawAngle * .5f )) && angles_diff[YAW] < (self.maxEyeYawAngle + (self.maxEyeYawAngle * .5f )))
			angles_diff[YAW] = 0.0f;
		if (angles_diff[PITCH] > self.minEyePitchAngle && angles_diff[PITCH] < self.maxEyePitchAngle )
		   angles_diff[PITCH] = 0.0f;
		}

	// Make sure we don't turn neck too far
	
	if ( angles_diff[YAW] < -80.0f )
		angles_diff[YAW] = -80.0f;
	else if ( angles_diff[YAW] > 80.0f )
		angles_diff[YAW] = 80.0f;

	if ( angles_diff[PITCH] < -45.0f )
		angles_diff[PITCH] = -45.0f;
	else if ( angles_diff[PITCH] > 45.0f )
		angles_diff[PITCH] = 45.0f;

	angles_diff[ROLL] = 0.0f;

	// Make sure we don't change our head angles too much at once

	change = angles_diff - current_head_angles;
	float absYaw = fabs( change[ YAW ] );
	float absPitch = fabs( change[ PITCH ] );

	if( ( absYaw < fEpsilon() ) && ( absPitch < fEpsilon() ) )
	{
		if( forever )
		{
			self.SetControllerAngles( ACTOR_HEAD_TAG, current_head_angles );
			return BEHAVIOR_EVALUATING;
		}
		else
			return BEHAVIOR_SUCCESS;
	}

	//change = vec_zero;

	bool isFinished = true;
	if( absYaw >= absPitch )
	{
		float ratioPitchToYaw = change[ PITCH ] / change[ YAW ];

		if( change[ YAW ] > max_speed )
		{
			change[ YAW ] = max_speed;
			isFinished = false;
		}
		else if( change[ YAW ] < -max_speed )
		{
			change[ YAW ] = -max_speed;
			isFinished = false;
		}
		change[ PITCH ] = change[ YAW ] * ratioPitchToYaw;
	}
	else if( absPitch > absYaw )
	{
		float ratioYawToPitch = change[ YAW ] / change[ PITCH ];

		if( change[ PITCH ] > max_speed )
		{
			change[ PITCH ] = max_speed;
			isFinished = false;
		}
		else if( change[ PITCH ] < -max_speed )
		{
			change[ PITCH ] = -max_speed;
			isFinished = false;
		}
		change[ YAW ] = change[ PITCH ] * ratioYawToPitch;
	}

	angles_diff = current_head_angles + change;
	angles_diff[ ROLL ] = 0.0f;

/*
	if ( change[YAW] > max_speed )
		angles_diff[YAW] = current_head_angles[YAW] + max_speed;
	else if ( change[YAW] < -max_speed )
		angles_diff[YAW] = current_head_angles[YAW] - max_speed;

	if ( change[PITCH] > max_speed )
		angles_diff[PITCH] = current_head_angles[PITCH] + max_speed;
	else if ( change[PITCH] < -max_speed )
		angles_diff[PITCH] = current_head_angles[PITCH] - max_speed;
*/
	self.SetControllerAngles( ACTOR_HEAD_TAG, angles_diff );
	self.real_head_pitch = angles_diff[PITCH];

	current_head_angles = angles_diff;	
	
	if ( !ent_to_watch && ( current_head_angles == vec_zero ) )
		return BEHAVIOR_SUCCESS;

//	if ( !forever && ( change[YAW] < max_speed ) && ( change[YAW] > -max_speed ) && ( change[PITCH] < max_speed ) && ( change[PITCH] > -max_speed ) )
	if( !forever && isFinished )
		return BEHAVIOR_SUCCESS;

	return BEHAVIOR_EVALUATING;
	}

void HeadWatch::useEyes 
   (
	qboolean moveEyes
	)

	{
	usingEyes = moveEyes;
	}

void HeadWatch::End
	(
	Actor &self
	)

	{
	// Snap head back into position if we have lost our target or we are doing a resethead

	self.SetControllerAngles( ACTOR_HEAD_TAG, vec_zero );
	self.real_head_pitch = 0;

	self.SetActorFlag( ACTOR_FLAG_TURNING_HEAD, false );
	}



/****************************************************************************

  HeadWatchEnemy Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, HeadWatchEnemy, NULL )
	{
		{ &EV_Behavior_Args,			&HeadWatchEnemy::SetArgs },
		{ NULL, NULL }
	};

HeadWatchEnemy::HeadWatchEnemy()
	{
	max_speed = 20;
	forever = true;
	usingEyes = false;
	threshold = 0;
	}

void HeadWatchEnemy::SetArgs
	(
	Event *ev
	)

	{
	max_speed = ev->GetFloat( 1 );

	if ( ev->NumArgs() > 1 )
		forever = ev->GetBoolean( 2 );

	if ( ev->NumArgs() > 2 )
		threshold = ev->GetFloat( 3 );
	}


void HeadWatchEnemy::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void HeadWatchEnemy::Begin
	(
	Actor &self
	)

	{
	self.SetControllerTag( ACTOR_HEAD_TAG, gi.Tag_NumForName( self.edict->s.modelindex, "Bip01 Head" ) );

	current_head_angles = self.GetControllerAngles( ACTOR_HEAD_TAG );

	self.SetActorFlag( ACTOR_FLAG_TURNING_HEAD, true );

	ent_to_watch = self.enemyManager->GetCurrentEnemy();
	}

BehaviorReturnCode_t	HeadWatchEnemy::Evaluate
	(
	Actor &self
	)

	{
	Vector dir;
	Vector angles;
	int tag_num;	
	Vector tag_pos;
	Vector watch_tag_pos;
	Vector angles_diff;
	Vector watch_position;
	Actor *act = NULL;
	Vector change;


   // Get our Torso Angles
   self.SetControllerTag( ACTOR_TORSO_TAG , gi.Tag_NumForName( self.edict->s.modelindex, "Bip01 Spine1" ) );
   current_torso_angles = self.GetControllerAngles( ACTOR_TORSO_TAG );

   //Reset our Controller Tag
   self.SetControllerTag( ACTOR_HEAD_TAG, gi.Tag_NumForName( self.edict->s.modelindex, "Bip01 Head" ) );


   if ( !ent_to_watch )
      {
      ent_to_watch = self.enemyManager->GetCurrentEnemy();
      }

	if ( ent_to_watch )
		{
		tag_num = gi.Tag_NumForName( self.edict->s.modelindex, "Bip01 Head" );

		if ( tag_num < 0 )
			return BEHAVIOR_SUCCESS;

		self.GetTag( "Bip01 Head", &tag_pos );

		if ( ent_to_watch->isSubclassOf( Actor ) )
			act = (Actor *)(Entity *)ent_to_watch;

		if ( act && ( act->watch_offset != vec_zero ) )
			{
			MatrixTransformVector( act->watch_offset, ent_to_watch->orientation, watch_position );
			watch_position += ent_to_watch->origin;
			}
		else
			{			
			tag_num = gi.Tag_NumForName( ent_to_watch->edict->s.modelindex, "Bip01 Head" );
			
			if ( tag_num < 0 )
				watch_position = ent_to_watch->centroid;
			else
				{
				ent_to_watch->GetTag( "Bip01 Head", &watch_tag_pos );
				watch_position = watch_tag_pos;
				}
			}

		dir = watch_position - tag_pos;
		angles = dir.toAngles();

		angles_diff = angles - self.angles;
		}
	else
		{
		angles_diff = vec_zero;
		}

	angles_diff[YAW]   = AngleNormalize180( angles_diff[YAW] );
	angles_diff[PITCH] = AngleNormalize180( angles_diff[PITCH] );

	float yaw_change = angles_diff[YAW];
	float pitch_change = angles_diff[PITCH];

	if ( threshold && ( yaw_change < threshold ) && ( yaw_change > -threshold ) && ( pitch_change < threshold ) && ( pitch_change > -threshold ) )
		{
		if ( forever )
			return BEHAVIOR_EVALUATING;
		else
			return BEHAVIOR_SUCCESS;
		}

	if (usingEyes)
		{
		if (angles_diff[YAW] > (self.minEyeYawAngle + (self.minEyeYawAngle * .5f )) && angles_diff[YAW] < (self.maxEyeYawAngle + (self.maxEyeYawAngle * .5f )))
			angles_diff[YAW] = 0.0f;
		if (angles_diff[PITCH] > self.minEyePitchAngle && angles_diff[PITCH] < self.maxEyePitchAngle )
		   angles_diff[PITCH] = 0.0f;
		}

	// Make sure we don't turn neck too far
	
	if ( angles_diff[YAW] < -80.0f )
		angles_diff[YAW] = -80.0f;
	else if ( angles_diff[YAW] > 80.0f )
		angles_diff[YAW] = 80.0f;

	if ( angles_diff[PITCH] < -45.0f )
		angles_diff[PITCH] = -45.0f;
	else if ( angles_diff[PITCH] > 45.0f )
		angles_diff[PITCH] = 45.0f;

	angles_diff[ROLL] = 0.0f;

	// Make sure we don't change our head angles too much at once

   //current_head_angles[YAW] = current_head_angles[YAW] - current_torso_angles[YAW];
	change = angles_diff - current_head_angles;

	if ( change[YAW] > max_speed )
		angles_diff[YAW] = current_head_angles[YAW] + max_speed;
	else if ( change[YAW] < -max_speed )
		angles_diff[YAW] = current_head_angles[YAW] - max_speed;

	if ( change[PITCH] > max_speed )
		angles_diff[PITCH] = current_head_angles[PITCH] + max_speed;
	else if ( change[PITCH] < -max_speed )
		angles_diff[PITCH] = current_head_angles[PITCH] - max_speed;

   Vector FinalAngles;
   FinalAngles = angles_diff;
   FinalAngles[YAW] = angles_diff[YAW] - current_torso_angles[YAW];
   
	//self.SetControllerAngles( ACTOR_HEAD_TAG, angles_diff );
   self.SetControllerAngles( ACTOR_HEAD_TAG, FinalAngles );
	self.real_head_pitch = angles_diff[PITCH];

	current_head_angles = angles_diff;
	
   /*
	if ( !ent_to_watch && ( current_head_angles == vec_zero ) )
		return false;
   */

  	if ( !ent_to_watch )
		return BEHAVIOR_EVALUATING;

	if ( !forever && ( change[YAW] < max_speed ) && ( change[YAW] > -max_speed ) && ( change[PITCH] < max_speed ) && ( change[PITCH] > -max_speed ) )
		return BEHAVIOR_SUCCESS;

	return BEHAVIOR_EVALUATING;
	}

void HeadWatchEnemy::useEyes 
   (
	qboolean moveEyes
	)

	{
	usingEyes = moveEyes;
	}

void HeadWatchEnemy::End
	(
	Actor &self
	)

	{
	// Snap head back into position if we have lost our target or we are doing a resethead

	self.SetControllerAngles( ACTOR_HEAD_TAG, vec_zero );
	self.real_head_pitch = 0;

	self.SetActorFlag( ACTOR_FLAG_TURNING_HEAD, false );
	}
	
	
/****************************************************************************

  EyeWatch Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, EyeWatch, NULL )
	{
		{ &EV_Behavior_Args,			&EyeWatch::SetArgs },
		{ NULL, NULL }
	};

EyeWatch::EyeWatch()
	{
	ent_to_watch = NULL;
	max_speed = 10;
	forever = true;
	threshold = 0;
	}

void EyeWatch::SetArgs
	(
	Event *ev
	)

	{
	
	ent_to_watch = ev->GetEntity( 1 );

	if ( ev->NumArgs() > 1 )
		max_speed = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 2 )
		forever = ev->GetBoolean( 3 );

	if ( ev->NumArgs() > 3 )
		threshold = ev->GetFloat( 4 );
	}


void EyeWatch::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void EyeWatch::Begin
	(
	Actor &self
	)

	{
	self.SetControllerTag( ACTOR_LEYE_TAG, gi.Tag_NumForName( self.edict->s.modelindex, "Face eyeballL" ) );
	self.SetControllerTag( ACTOR_REYE_TAG, gi.Tag_NumForName( self.edict->s.modelindex, "Face eyeballR" ) );
	

	current_left_eye_angles = self.GetControllerAngles( ACTOR_LEYE_TAG );
	current_right_eye_angles = self.GetControllerAngles( ACTOR_REYE_TAG );

	self.SetActorFlag( ACTOR_FLAG_MOVING_EYES, true );
	}

BehaviorReturnCode_t	EyeWatch::Evaluate
	(
	Actor &self
	)

	{
	Vector dir;
	Vector angles;
	int tag_num;		
	Vector tag_pos;
	Vector watch_tag_pos;
	Vector angles_diff;
	Vector watch_position;
	Actor *act = NULL;
	Vector change;

	if ( ent_to_watch )
		{
		tag_num = gi.Tag_NumForName( self.edict->s.modelindex, "Bip01 Head" );
		
		if ( tag_num < 0 )
			return BEHAVIOR_SUCCESS;

		self.GetTag( "Bip01 Head", &tag_pos );

		if ( ent_to_watch->isSubclassOf( Actor ) )
			act = (Actor *)(Entity *)ent_to_watch;

		if ( act && ( act->watch_offset != vec_zero ) )
			{
			MatrixTransformVector( act->watch_offset, ent_to_watch->orientation, watch_position );
			watch_position += ent_to_watch->origin;
			}
		else
			{			
			tag_num = gi.Tag_NumForName( ent_to_watch->edict->s.modelindex, "Bip01 Head" );
			
			if ( tag_num < 0 )
				watch_position = ent_to_watch->centroid;
			else
				{
				ent_to_watch->GetTag( "Bip01 Head", &watch_tag_pos );
				watch_position = watch_tag_pos;
				}
			}

		dir = watch_position - tag_pos;
		if ( dir.length() < 32.0f )
			{
			if ( !forever )
				return BEHAVIOR_SUCCESS;
			else 
			   return BEHAVIOR_EVALUATING;
			}

		angles = dir.toAngles();

		angles_diff = angles - self.angles;		
		}
	else
		{
		angles_diff = vec_zero;		
		}

	angles_diff[YAW]   = AngleNormalize180( angles_diff[YAW] );	
	
	// Make sure we don't turn eyes too far
	if ( angles_diff[YAW] < self.minEyeYawAngle )
		angles_diff[YAW] = self.minEyeYawAngle ;
	else if ( angles_diff[YAW] > self.maxEyeYawAngle  )
		angles_diff[YAW] = self.maxEyeYawAngle;

	if ( angles_diff[PITCH] < self.minEyePitchAngle  )
		angles_diff[PITCH] = self.minEyePitchAngle ;
	else if ( angles_diff[PITCH] > self.maxEyePitchAngle  )
		angles_diff[PITCH] = self.maxEyePitchAngle;

	angles_diff[ROLL] = 0;


	// Make sure we don't change our eye angles too much at once

	change = angles_diff - current_left_eye_angles;	

	
	// check left eye -- both eyes will be the same
	if ( change[YAW] > max_speed )
		angles_diff[YAW] = current_left_eye_angles[YAW] + max_speed;
	else if ( change[YAW] < -max_speed )
		angles_diff[YAW] = current_left_eye_angles[YAW] - max_speed;

	if ( change[PITCH] > max_speed )
		angles_diff[PITCH] = current_left_eye_angles[PITCH] + max_speed;
	else if ( change[PITCH] < -max_speed )
		angles_diff[PITCH] = current_left_eye_angles[PITCH] - max_speed;

	self.SetControllerAngles( ACTOR_LEYE_TAG, angles_diff );
	self.SetControllerAngles( ACTOR_REYE_TAG, angles_diff );

	current_left_eye_angles = angles_diff;
	current_right_eye_angles = angles_diff;

	
	if ( !ent_to_watch && ( current_left_eye_angles == vec_zero ) )
		return BEHAVIOR_SUCCESS;


	if ( !forever && ( change[YAW] < max_speed ) && ( change[YAW] > -max_speed ) &&
			( change[PITCH] < max_speed ) && ( change[PITCH] > -max_speed ) )
		return BEHAVIOR_SUCCESS;

	return BEHAVIOR_EVALUATING;
	}

void EyeWatch::End
	(
	Actor &self
	)

	{
	// Snap head back into position if we have lost our target or we are doing a resethead

	self.SetControllerAngles( ACTOR_LEYE_TAG, vec_zero );
	self.SetControllerAngles( ACTOR_REYE_TAG, vec_zero );

	self.SetActorFlag( ACTOR_FLAG_MOVING_EYES, false );
	}




/****************************************************************************

  EyeWatchEnemy Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, EyeWatchEnemy, NULL )
	{
		{ &EV_Behavior_Args,			&EyeWatchEnemy::SetArgs },
		{ NULL, NULL }
	};

EyeWatchEnemy::EyeWatchEnemy()
	{
	ent_to_watch = NULL;
	max_speed = 10;
	forever = true;
	threshold = 0;
	}

void EyeWatchEnemy::SetArgs
	(
	Event *ev
	)

	{
	
	max_speed = ev->GetFloat( 1 );

	if ( ev->NumArgs() > 1 )
		forever = ev->GetBoolean( 2 );

	if ( ev->NumArgs() > 2 )
		threshold = ev->GetFloat( 3 );
	}


void EyeWatchEnemy::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void EyeWatchEnemy::Begin
	(
	Actor &self
	)

	{
	self.SetControllerTag( ACTOR_LEYE_TAG, gi.Tag_NumForName( self.edict->s.modelindex, "Face eyeballL" ) );
	self.SetControllerTag( ACTOR_REYE_TAG, gi.Tag_NumForName( self.edict->s.modelindex, "Face eyeballR" ) );
	

	current_left_eye_angles = self.GetControllerAngles( ACTOR_LEYE_TAG );
	current_right_eye_angles = self.GetControllerAngles( ACTOR_REYE_TAG );

	self.SetActorFlag( ACTOR_FLAG_MOVING_EYES, true );
	}

BehaviorReturnCode_t	EyeWatchEnemy::Evaluate
	(
	Actor &self
	)

	{
	Vector dir;
	Vector angles;
	int tag_num;		
	Vector tag_pos;
	Vector watch_tag_pos;
	Vector angles_diff;
	Vector watch_position;
	Actor *act = NULL;
	Vector change;

	ent_to_watch = self.enemyManager->GetCurrentEnemy();

	if ( ent_to_watch )
		{
		tag_num = gi.Tag_NumForName( self.edict->s.modelindex, "Bip01 Head" );
		
		if ( tag_num < 0 )
			return BEHAVIOR_SUCCESS;

		self.GetTag( "Bip01 Head", &tag_pos );

		if ( ent_to_watch->isSubclassOf( Actor ) )
			act = (Actor *)(Entity *)ent_to_watch;

		if ( act && ( act->watch_offset != vec_zero ) )
			{
			MatrixTransformVector( act->watch_offset, ent_to_watch->orientation, watch_position );
			watch_position += ent_to_watch->origin;
			}
		else
			{			
			tag_num = gi.Tag_NumForName( ent_to_watch->edict->s.modelindex, "Bip01 Head" );
			
			if ( tag_num < 0 )
				watch_position = ent_to_watch->centroid;
			else
				{
				ent_to_watch->GetTag( "Bip01 Head", &watch_tag_pos );
				watch_position = watch_tag_pos;
				}
			}

		dir = watch_position - tag_pos;
		angles = dir.toAngles();

		angles_diff = angles - self.angles;		
		}
	else
		{
		angles_diff = vec_zero;		
		}

	angles_diff[YAW]   = AngleNormalize180( angles_diff[YAW] );	
	
	
	float yaw_change = angles_diff[YAW];
	float pitch_change = angles_diff[PITCH];
	if ( threshold && ( yaw_change < threshold ) && ( yaw_change > -threshold ) && 
			( pitch_change < threshold ) && ( pitch_change > -threshold ) )
		{
		if ( forever )
			return BEHAVIOR_EVALUATING;
		else
			return BEHAVIOR_SUCCESS;
		}

	
	// Make sure we don't turn eyes too far
	if ( angles_diff[YAW] < self.minEyeYawAngle )
		angles_diff[YAW] = self.minEyeYawAngle ;
	else if ( angles_diff[YAW] > self.maxEyeYawAngle  )
		angles_diff[YAW] = self.maxEyeYawAngle;

	if ( angles_diff[PITCH] < self.minEyePitchAngle  )
		angles_diff[PITCH] = self.minEyePitchAngle ;
	else if ( angles_diff[PITCH] > self.maxEyePitchAngle  )
		angles_diff[PITCH] = self.maxEyePitchAngle;

	angles_diff[ROLL] = 0;


	// Make sure we don't change our eye angles too much at once

	change = angles_diff - current_left_eye_angles;	

	
	// check left eye -- both eyes will be the same
	if ( change[YAW] > max_speed )
		angles_diff[YAW] = current_left_eye_angles[YAW] + max_speed;
	else if ( change[YAW] < -max_speed )
		angles_diff[YAW] = current_left_eye_angles[YAW] - max_speed;

	if ( change[PITCH] > max_speed )
		angles_diff[PITCH] = current_left_eye_angles[PITCH] + max_speed;
	else if ( change[PITCH] < -max_speed )
		angles_diff[PITCH] = current_left_eye_angles[PITCH] - max_speed;

	self.SetControllerAngles( ACTOR_LEYE_TAG, angles_diff );
	self.SetControllerAngles( ACTOR_REYE_TAG, angles_diff );
	//self.real_head_pitch = angles_diff[PITCH];

	current_left_eye_angles = angles_diff;
	current_right_eye_angles = angles_diff;
	//self.eyeposition = current_head_angles;
	
	if ( !ent_to_watch && ( current_left_eye_angles == vec_zero ) )
		return BEHAVIOR_SUCCESS;

	if ( !forever && ( change[YAW] < max_speed ) && ( change[YAW] > -max_speed ) &&
			( change[PITCH] < max_speed ) && ( change[PITCH] > -max_speed ) )
		return BEHAVIOR_SUCCESS;

	return BEHAVIOR_EVALUATING;
	}

void EyeWatchEnemy::End
	(
	Actor &self
	)

	{
	// Snap head back into position if we have lost our target or we are doing a resethead

	//if ( !ent_to_watch )
	//	{
		self.SetControllerAngles( ACTOR_LEYE_TAG, vec_zero );
		self.SetControllerAngles( ACTOR_REYE_TAG, vec_zero );

		//self.real_head_pitch = 0;
	//	}

	self.SetActorFlag( ACTOR_FLAG_MOVING_EYES, false );
	}

/****************************************************************************

  HeadAndEyeWatch Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, HeadAndEyeWatch, NULL )
	{
		{ &EV_Behavior_Args,			&HeadAndEyeWatch::SetArgs },
		{ NULL, NULL }
	};

HeadAndEyeWatch::HeadAndEyeWatch()
	{
	}

void HeadAndEyeWatch::SetArgs
	(
	Event *ev
	)

	{
	headWatch.SetArgs(ev);
	eyeWatch.SetArgs(ev);

	headWatch.useEyes(true);
	}


void HeadAndEyeWatch::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );	
	headWatch.ShowInfo(self);
	eyeWatch.ShowInfo(self);
	}

void HeadAndEyeWatch::Begin
	(
	Actor &self
	)

	{
	headWatch.Begin(self);
	eyeWatch.Begin(self);
	}

BehaviorReturnCode_t	HeadAndEyeWatch::Evaluate
	(
	Actor &self
	)

	{
   // if headWatch returns 0 and eyeWatch returns 0 -- returns 0
	// if headWatch returns 1 and eyeWatch returns 0 -- returns 0
	// if headWatch returns 0 and eyeWatch returns 1 -- returns 0
	// if headWatch returns 1 and eyeWatch returns 1 -- returns 1  
	return BEHAVIOR_SUCCESS;
	}

void HeadAndEyeWatch::End
	(
	Actor &self
	)

	{
	headWatch.End(self);
	eyeWatch.End(self);
	}


/****************************************************************************

  TorsoTurn Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, TorsoTurn, NULL )
	{
		{ &EV_Behavior_Args,			&TorsoTurn::SetArgs },
		{ NULL, NULL }
	};

void TorsoTurn::SetArgs
	(
	Event *ev
	)

	{
	turn_towards_enemy = ev->GetInteger( 1 );
	speed              = ev->GetFloat( 2 );
	forever            = ev->GetInteger( 3 );		

	if ( ev->NumArgs() > 3 )
		tag_name = ev->GetString( 4 );

	if ( ev->NumArgs() > 4 )
		tolerance = ev->GetFloat( 5 );
	else
		tolerance = 0;

	if ( ev->NumArgs() > 5 )
		offset = ev->GetFloat( 6 );
	else
		offset = 0;
	
	if ( ev->NumArgs() > 6 )
		use_pitch = ev->GetBoolean( 7 );
	else
		use_pitch = true;
	}

void TorsoTurn::SetRequiredParameters( int TurnTowardsEnemy , int Speed , int Forever )
	{
	turn_towards_enemy = TurnTowardsEnemy;
	speed = Speed;
	forever = Forever;
	}

void TorsoTurn::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void TorsoTurn::Begin
	(
	Actor &self
	)

	{
	Vector controller_angles;

	self.SetControllerTag( ACTOR_TORSO_TAG, gi.Tag_NumForName( self.edict->s.modelindex, "Bip01 Spine1" ) );

	controller_angles = self.GetControllerAngles( ACTOR_TORSO_TAG );

	current_yaw   = controller_angles[YAW];
	current_pitch = controller_angles[PITCH];
	}

BehaviorReturnCode_t	TorsoTurn::Evaluate
	(
	Actor &self
	)

	{
	Vector dir;
	Vector angles;
	int tag_num;
	float yaw_diff;
	float pitch_diff;
	Vector new_angles;
	float yaw_change;
	float pitch_change;
	Vector tag_pos;
	Vector tag_forward;
	Vector tag_angles;
   
	
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();

	tag_num = gi.Tag_NumForName( self.edict->s.modelindex, "Bip01 Spine1" );

	if ( tag_num < 0 )
		return BEHAVIOR_SUCCESS;

	// Determine the angle we want to go to

	if ( turn_towards_enemy )
		{
		if ( !currentEnemy )
			return BEHAVIOR_SUCCESS;
		

		if ( tag_name.length() )
			{
			self.GetTag( tag_name.c_str(), &tag_pos, &tag_forward );
			tag_angles = tag_forward.toAngles();
			dir = currentEnemy->centroid - tag_pos;
			}
		else
			{
			dir = currentEnemy->centroid - self.centroid;
			}
		
	
	

		angles = dir.toAngles();
		
	
		
		angles[YAW] += offset;

		yaw_diff   = AngleNormalize180( angles[YAW] - self.angles[YAW] );
		pitch_diff = AngleNormalize180( angles[PITCH] - self.angles[PITCH] );
		}
	else
		{
		yaw_diff   = 0.0f;
		pitch_diff = 0.0f;
		}

	// Determine the angle change

	yaw_change   = AngleNormalize180( yaw_diff - current_yaw );
	pitch_change = AngleNormalize180( pitch_diff - current_pitch );

	if ( tolerance && ( yaw_change < tolerance ) && ( yaw_change > -tolerance ) && 
			( pitch_change < tolerance ) && ( pitch_change > -tolerance ) )
		{
		if ( forever )
			return BEHAVIOR_EVALUATING;
		else
			return BEHAVIOR_SUCCESS;
		}

	// Make sure we don't change our torso angles too much at once

	if ( yaw_change > speed )
		yaw_diff = current_yaw + speed;
	else if ( yaw_change < -speed )
		yaw_diff = current_yaw - speed;

	if ( pitch_change > speed )
		pitch_diff = current_pitch + speed;
	else if ( yaw_change < -speed )
		pitch_diff = current_pitch - speed;

	// Determine our new angles

	new_angles[YAW]   = yaw_diff;
	
	if ( use_pitch )
		new_angles[PITCH] = pitch_diff;
	else
		new_angles[PITCH] = 0.0f;
	
	new_angles[ROLL]  = 0.0f;

	// Make sure we don't turn too far

	if ( ( new_angles[YAW] > 100.0f ) || ( new_angles[YAW] < -100.0f ) )
		{
		if (!forever ) 
			return BEHAVIOR_SUCCESS;
		else
			{
 	 	   self.angles[YAW] = new_angles[YAW];
		   self.angles[ROLL] = 0;
		   self.setAngles( self.angles );
			return BEHAVIOR_EVALUATING;
			}
		   
		}
		

	if ( new_angles[PITCH] > 45 || new_angles[PITCH] < -45 )
		{
		if (!forever ) 
			return BEHAVIOR_SUCCESS;
		else
			return BEHAVIOR_EVALUATING;
		}


	// Set our new angles

	self.SetControllerAngles( ACTOR_TORSO_TAG, new_angles );

	current_yaw = yaw_diff;
	current_pitch = pitch_diff;

	// See if we are turned the correct direction now

	if ( !forever && (yaw_change < speed) && (yaw_change > -speed) && (pitch_change < speed) && (pitch_change > -speed) )
		return BEHAVIOR_SUCCESS;

	return BEHAVIOR_EVALUATING;
	}

void TorsoTurn::End
	(
	Actor &self
	)

	{
	self.SetControllerAngles( ACTOR_TORSO_TAG, vec_zero );		
	}





/****************************************************************************

  TorsoWatchEnemy Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, TorsoWatchEnemy, NULL )
	{
		{ &EV_Behavior_Args,		&TorsoWatchEnemy::SetArgs },
		{ NULL, NULL }
	};

void TorsoWatchEnemy::SetArgs
	(
	Event *ev
	)

	{
	
	invert = false;   

	speed              = ev->GetFloat( 1 );
	forever            = ev->GetInteger( 2 );		
	threshold          = ev->GetFloat( 3 );

	if ( ev->NumArgs() > 3 )
		offset = ev->GetFloat( 4 );
	else
		offset = 0;
	
	if ( ev->NumArgs() > 4 )
		use_pitch = ev->GetBoolean( 5 );
	else
		use_pitch = true;
	
	if ( ev->NumArgs() > 5 )
		invert = ev->GetBoolean( 6 );

	if ( ev->NumArgs() > 6 )
		reset = ev->GetBoolean ( 7 );
	else
		reset = true;


	invertLegs = false;
	nextFlipTime = 0;

	}


void TorsoWatchEnemy::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void TorsoWatchEnemy::Begin
	(
	Actor &self
	)

	{
	Vector controller_angles;

	self.SetControllerTag( ACTOR_TORSO_TAG, gi.Tag_NumForName( self.edict->s.modelindex, "Bip01 Spine1" ) );

	controller_angles = self.GetControllerAngles( ACTOR_TORSO_TAG );

	current_yaw   = controller_angles[YAW];
	current_pitch = controller_angles[PITCH];

   self.SetActorFlag( ACTOR_FLAG_OUT_OF_TORSO_RANGE , false );
	}

BehaviorReturnCode_t	TorsoWatchEnemy::Evaluate
	(
	Actor &self
	)

	{
	Vector dir;
	Vector angles;
	int tag_num;
	float yaw_diff;
	float pitch_diff;
	Vector new_angles;
	float yaw_change;
	float pitch_change;
	Vector tag_pos;
	Vector tag_forward;
	Vector tag_angles;
   


	tag_num = gi.Tag_NumForName( self.edict->s.modelindex, "Bip01 Spine1" );

	if ( tag_num < 0 )
		return BEHAVIOR_SUCCESS;

	// Determine the angle we want to go to

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		{
		reset = true;
		return BEHAVIOR_EVALUATING;
		}
	
   /*
	if ( invertLegs && self.GetActorFlag( ACTOR_FLAG_ANIM_DONE ) )
      {
      self.SetAnim( "idle" );
      invertLegs = false;
      }
	*/	

	dir = currentEnemy->centroid - self.centroid;	
	
	if (invert)
		dir *= -1.0f;

	angles = dir.toAngles();
			
	angles[YAW] += offset;

   /*
	Vector controller_angles;
	controller_angles = self.GetControllerAngles( ACTOR_TORSO_TAG );

	current_yaw   = controller_angles[YAW];
	current_pitch = controller_angles[PITCH];
   */


	yaw_diff   = AngleNormalize180( angles[YAW] - self.angles[YAW] );
	pitch_diff = AngleNormalize180( angles[PITCH] - self.angles[PITCH] );
	
	//yaw_diff   = AngleNormalize180( angles[YAW] - test[YAW] );
	//pitch_diff = AngleNormalize180( angles[PITCH] - test[PITCH] );

	// Determine the angle change

	yaw_change   = AngleNormalize180( yaw_diff - current_yaw );
	pitch_change = AngleNormalize180( pitch_diff - current_pitch );

	/*
	if ( threshold && yaw_change < threshold && yaw_change > -threshold && pitch_change < threshold && pitch_change > -threshold )
		{
		if ( forever )
			return true;
		else
			return false;
		
		}
   */
	// Make sure we don't change our torso angles too much at once

	if ( yaw_change > speed )
		yaw_diff = current_yaw + speed;
	else if ( yaw_change < -speed )
		yaw_diff = current_yaw - speed;

	if ( pitch_change > speed )
		pitch_diff = current_pitch + speed;
	else if ( pitch_change < -speed )
		pitch_diff = current_pitch - speed;

	// Determine our new angles

	new_angles[YAW] = yaw_diff;
	
	if ( use_pitch )
		{
		new_angles[PITCH] = pitch_diff;
		}
	else
		new_angles[PITCH] = 0.0f;
	
	new_angles[ROLL] = 0.0f;

	// Make sure we don't turn too far

	if ( ( new_angles[YAW] > 100.0f ) || ( new_angles[YAW] < -100.0f ) )
		{
		if ( !forever ) 
			return BEHAVIOR_SUCCESS;
      else
			{
			if ( new_angles[YAW] < -100.0f || new_angles[YAW] > 100.0f )
				{            
            if ( nextFlipTime <= level.time )
               {               
               self.movementSubsystem->flipLegs();	
 	         	invertLegs = true;       
               nextFlipTime = level.time + .75;
               }
            
			   return BEHAVIOR_EVALUATING;
				}

			}	

		}

	if ( ( new_angles[PITCH] > 60.0f ) || ( new_angles[PITCH] < -60 ) )
		{
		if ( !forever ) 
			return BEHAVIOR_SUCCESS;
		else
			return BEHAVIOR_EVALUATING;
		}

	// Set our new angles

	self.SetControllerAngles( ACTOR_TORSO_TAG, new_angles );

	current_yaw   = yaw_diff;
	current_pitch = pitch_diff;

	// See if we are turned the correct direction now

	if ( !forever && (yaw_change < speed) && (yaw_change > -speed) && (pitch_change < speed) && (pitch_change > -speed) )
		return BEHAVIOR_SUCCESS;

	return BEHAVIOR_EVALUATING;
	}

void TorsoWatchEnemy::End
	(
	Actor &self
	)

	{
   /*
   if ( invertLegs )
      self.movementSubsystem->flipLegs();
   */

   self.movementSubsystem->setMovingBackwards( false );   
   if ( reset )
		self.SetControllerAngles( ACTOR_TORSO_TAG, vec_zero );		
	}
/****************************************************************************

  GotoPathNode Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, GotoPathNode, NULL )
	{
		{ &EV_Behavior_AnimDone,	&GotoPathNode::AnimDone },
		{ &EV_Behavior_Args,		&GotoPathNode::SetArgs },
		{ NULL, NULL }
	};

GotoPathNode::GotoPathNode()
	{
	chase = NULL;
	usevec = false;
	movegoal = NULL;
	goal = vec_zero;
	goalent = NULL;
	state = 0;
	_followingEntity = false;
	}

void GotoPathNode::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->IsVectorAt( 2 ) )
		{
		goal = ev->GetVector( 2 );
		usevec = true;
		}
	else
		{
      usevec = false;
		movegoal = thePathManager.FindNode( ev->GetString( 2 ) );
		if ( !movegoal )
			{
			goalent = ev->GetEntity( 2 );
			}
		}

	if ( ev->NumArgs() > 2 )
		entity_to_watch = ev->GetEntity( 3 );
	}

void GotoPathNode::AnimDone
	(
	Event *ev
	)

	{
	turnto.ProcessEvent( EV_Behavior_AnimDone );
	}

void GotoPathNode::SetGoal
	(
	PathNode *node
	)

	{
	usevec = false;
	movegoal = node;
	}

void GotoPathNode::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nturnto:\n" );
   turnto.ShowInfo( self );

   gi.Printf( "\nchase:\n" );
   chase->ShowInfo( self );

   gi.Printf( "\nstate: %d\n", state );
   gi.Printf( "usevec: %d\n", usevec );
   //gi.Printf( "time: %f\n", time );
   gi.Printf( "anim: %s\n", anim.c_str() );

   if ( goalent )
      {
      gi.Printf( "\ngoalent: #%d '%s'\n", goalent->entnum, goalent->targetname.c_str() );
      }
   else
      {
      gi.Printf( "\ngoalent: NULL\n" );
      }

   gi.Printf( "goal: ( %f, %f, %f )\n", goal.x, goal.y, goal.z );
	}

void GotoPathNode::Begin
	(
	Actor &self
	)

	{
	Event *ev;

   Vector dir;
	dir = self.movementSubsystem->getAnimDir();
	dir = dir.toAngles();
	self.setAngles( dir );

	turnto.Begin( self );
	float radius=12.0f;
	if ( goalent )
		{
		FollowPathToEntity *newFollowPath = new FollowPathToEntity();
		newFollowPath->SetGoal( goalent, radius, self );
		chase = newFollowPath;
		_followingEntity = true;
		}
	else if ( movegoal )
      {
		FollowPathToPoint *newFollowPath = new FollowPathToPoint();
		newFollowPath->SetGoal( movegoal->origin, radius, self );
		chase = newFollowPath;
      }
   else
		{
		FollowPathToPoint *newFollowPath = new FollowPathToPoint();
		newFollowPath->SetGoal( goal, radius, self );
		chase = newFollowPath;
		}

   chase->Begin( self );

   chase->Begin( self );

	if ( anim.length() )
		{
		self.SetAnim( anim );
		}

	// Setup head watch stuff

	head_watch.Begin( self );

	ev = new Event( EV_Behavior_Args );
	ev->AddEntity( entity_to_watch );
	head_watch.ProcessEvent( ev );
	}

BehaviorReturnCode_t	GotoPathNode::Evaluate
	(
	Actor &self
	)

	{
	float yaw;

	if ( !usevec && !goalent && !movegoal )
		{
		gi.DPrintf( "GotoPathNode::No goal\n" );
		return BEHAVIOR_SUCCESS;
		}

	if ( entity_to_watch )
		head_watch.Evaluate( self );

	switch( state )
		{
		case 0 :
			if ( chase->Evaluate( self ) == Steering::EVALUATING )
				{
				break;
				}

			state = 1;
			self.SetAnim( "idle" );

			// cascade down to case 1
			// lint -fallthrough
		case 1 :
			if ( !movegoal )
				{
				return BEHAVIOR_SUCCESS;
				}

			if ( movegoal->setangles )
				{
            yaw = movegoal->angles.yaw();
				turnto.SetDirection( yaw );
				if ( turnto.Evaluate( self ) )
					{
					break;
					}
				}

			if ( movegoal->animname == "" )
				{
            self.SetAnim( "idle" );
				return BEHAVIOR_SUCCESS;
				}

			self.SetAnim( movegoal->animname, EV_Actor_EndBehavior );
			state = 2;
			break;

		case 2 :
			break;
		}

	return BEHAVIOR_EVALUATING;
	}

void GotoPathNode::End
	(
	Actor &self
	)

	{
	chase->End( self );
	head_watch.End( self );
	}

/****************************************************************************

  Flee Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, Flee, NULL )
	{
		{ &EV_Behavior_Args,			&Flee::SetArgs },
		{ NULL, NULL }
	};

void Flee::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );
	}

void Flee::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nchase:\n" );
   chase.ShowInfo( self );
	}

void Flee::Begin
	(
	Actor &self
	)

	{
	if ( anim.length() )
		{
		self.SetAnim( anim );
		}

	chase.Begin( self );
	FindFleeNode( self );
	}

void Flee::FindFleeNode
	(
	Actor &self
	)
	{
	int i;
	PathNode *start_node;
	PathNodeConnection *path;
	PathNode *current_node;
	int max_nodes_to_look_at;
	int nodes_looked_at;
	qboolean found;


	// Get closest node

	start_node = thePathManager.NearestNode( self.origin, &self );

	// Find a random node that is connected to this node

	found = false;

	if ( start_node )
		{
		max_nodes_to_look_at = (int)G_Random( 5.0f ) + 10;
		nodes_looked_at = 0;
		current_node = start_node;

		while( !found )
			{
			nodes_looked_at++;

			if ( ( nodes_looked_at >= max_nodes_to_look_at ) && ( current_node != start_node ) )
				{
				found = true;
				flee_node = current_node;
				}

			if ( current_node->NumberOfConnections() == 0 )
				break;

			path = &current_node->GetConnection( (int)G_Random( (float)current_node->NumberOfConnections() ) );
			current_node = thePathManager.GetNode( path->targetNodeIndex );
			}
		}

	if ( !found )
		{
		// If still not found, use old method

		for( i = 0; i < 5; i++ )
			{
			flee_node = thePathManager.GetNode( ( int )G_Random( (float)thePathManager.NumNodes() + 1.0f ) );
			if ( flee_node )
				break;
			}
		}
	}


BehaviorReturnCode_t	Flee::Evaluate
	(
	Actor &self
	)

	{
	// Make sure we have somewhere to flee to

	if ( !flee_node )
		return BEHAVIOR_SUCCESS;

	float radius=96.0f;
	chase.SetGoal( flee_node->origin, radius,  self );

	// Make a racket

	self.Chatter( "snd_panic", 3.0f );

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	// Try to get to flee node

	if ( chase.Evaluate( self ) != Steering::EVALUATING )
		{
		// See if we are done fleeing
		
		if ( !self.sensoryPerception->CanSeeEntity(&self, currentEnemy , true, true ))	
			return BEHAVIOR_SUCCESS;

		// Find a new spot to flee to

		FindFleeNode( self );
		}

	return BEHAVIOR_EVALUATING;
	}

void Flee::End
	(
	Actor &self
	)

	{
	chase.End( self );
	}

/****************************************************************************

  PlayAnim Class Definition

****************************************************************************/
/*
CLASS_DECLARATION( Behavior, PlayAnim, NULL )
	{
		{ &EV_Behavior_Args,			SetArgs },
		{ NULL, NULL }
	};

void PlayAnim::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );
	}

void PlayAnim::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nanim: %s\n", anim.c_str() );
	}

void PlayAnim::Begin
	(
	Actor &self
	)

	{
	if ( anim.length() )
		{
		if ( !self.SetAnim( anim, EV_Actor_EndBehavior ) )
         {
         self.PostEvent( EV_Actor_EndBehavior, 0.0f );
         }
		}
	}

BehaviorReturnCode_t	PlayAnim::Evaluate
	(
	Actor &self
	)

	{
	return BEHAVIOR_EVALUATING;
	}

void PlayAnim::End
	(
	Actor &self
	)

	{
	self.RemoveAnimDoneEvent();
	}
*/


/****************************************************************************

  FindCover Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, FindCover, NULL )
	{
		{ &EV_Behavior_Args,			&FindCover::SetArgs },
		{ NULL, NULL }
	};

void FindCover::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		crouch_anim = ev->GetString( 2 );
	}

PathNode *FindCover::FindCoverNode
(
	Actor &self
	)
	
{
	PathNode	*bestnode;
	float		bestdist;
	PathNode	*desperatebestnode;
	float		desperatebestdist;
	FindCoverPath find;
	Path		*path;
	Vector	delta;
	float		dist;
	Vector	pos;
	
	pos = self.origin;
	
	// greater than ( 8192 * sqr(2) ) ^ 2 -- maximum squared distance
	bestdist = 999999999.0f;
	bestnode = NULL;
	
	// greater than ( 8192 * sqr(2) ) ^ 2 -- maximum squared distance
	desperatebestdist = 999999999.0f;
	desperatebestnode = NULL;
	
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return NULL;
	
	PathNode *node = NULL;
	for ( int i = 1 ; i <= thePathManager.NumberOfSpecialNodes(); i++ )   
	{   
		node = thePathManager.GetSpecialNode( i );		
		
		if ( node && ( node->nodeflags & ( AI_DUCK | AI_COVER ) ) &&
			( ( node->occupiedTime <= level.time ) || ( node->entnum == self.entnum ) ) )
		{
			// get the distance squared (faster than getting real distance)
			delta = node->origin - pos;
			dist = delta * delta;
			
			if ( ( dist < bestdist ) && ( !self.sensoryPerception->CanSeeEntity ( node->origin , currentEnemy , true, true ) ||//) )//||
				( ( node->nodeflags & AI_DUCK ) && !self.sensoryPerception->CanSeeEntity( node->origin - Vector( 0.0f, 0.0f, 32.0f ) , currentEnemy , true , true ) ) ) )
			{
				bestnode = node;
				bestdist = dist;
			}
			else if ( ( dist < desperatebestdist ) && ( desperatebestdist > ( 64.0f * 64.0f ) ) )
			{
				desperatebestnode = node;
				desperatebestdist = dist; 
			}		
		}
	}
	
	if ( !bestnode )
	{
		bestnode = desperatebestnode;
	}
	
	if ( bestnode )
	{
		if ( gi.Nav_FindPath )
		{
			if ( Nav_PathLength( self.origin, bestnode->origin ) >= 0.0f )
			{
				bestnode->occupiedTime = level.time + 1.5f;
				bestnode->entnum = self.entnum;
				chase.SetGoal( bestnode->origin, 96.0f, self );
				return bestnode;
			}
			return NULL;
		}
		find.heuristic.self = &self;
		find.heuristic.setSize( self.size );
		find.heuristic.entnum = self.entnum;
		
		path = find.FindPath( self.origin, bestnode->origin );
		if ( path )
		{
			node = path->End();
			
			// Mark node as occupied for a short time
			node->occupiedTime = level.time + 1.5f;
			node->entnum = self.entnum;
			
			float radius=96.0f;
			chase.SetGoal( node->origin, radius, self );
			
			delete path;
			path = NULL;
			
			return node;
		}
	}
	
	return NULL;
}

void FindCover::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nchase:\n" );
   chase.ShowInfo( self );

   gi.Printf( "\nstate: %d\n", state );
   gi.Printf( "anim: %s\n", anim.c_str() );
   gi.Printf( "nextsearch: %f\n", nextsearch );
	}

void FindCover::Begin
	(
	Actor &self
	)

	{
	if ( !anim.length() )
		{
		anim = "run";
		}

	if ( !crouch_anim.length() )
		{
		crouch_anim = "crouch_down";
		}

	movegoal = NULL;
	state = 0;
	}

BehaviorReturnCode_t	FindCover::Evaluate
	(
	Actor &self
	)

	{
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;	

	if ( !movegoal )
		{
		state = 0;
		}

	switch( state )
		{
		case 0 :
			// Checking for cover
			chase.Begin( self );
			movegoal = FindCoverNode( self );
			if ( !movegoal )
				{
            // Couldn't find any!
				return BEHAVIOR_SUCCESS;
				}

			// Found cover, going to it
			if ( anim.length() && ( ( anim != self.animname ) || self.newanim.length() ) )
				{
				self.SetAnim( anim );
				}

			state = 1;
			nextsearch = level.time + 1.0f;

			// lint -fallthrough
		case 1 :
			if ( chase.Evaluate( self ) == Steering::EVALUATING )
				{
				if ( nextsearch < level.time )
					{
					state = 0;
					}
				return BEHAVIOR_EVALUATING;
				}
			
			// Reached cover
		   if ( self.sensoryPerception->CanSeeEntity ( &self , currentEnemy , true , true ) )
				{
				state = 0;
				}

			if ( movegoal->nodeflags & AI_DUCK )
				{
            // ducking
				self.SetAnim( crouch_anim.c_str() );
				}
			else
				{
            // standing
				self.SetAnim( "idle" );
				}

			chase.End( self );
			return BEHAVIOR_SUCCESS;
			break;
		}

	return BEHAVIOR_EVALUATING;
	}

void FindCover::End
	(
	Actor &self
	)

	{
	chase.End( self );
	}

/****************************************************************************

  FindFlee Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, FindFlee, NULL )
	{
		{ &EV_Behavior_Args,			&FindFlee::SetArgs },
		{ NULL, NULL }
	};

void FindFlee::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );
	}

PathNode *FindFlee::FindFleeNode
	(
	Actor &self
	)

	{
	PathNode	*bestnode;
	float		bestdist;
	PathNode	*desperatebestnode;
	float		desperatebestdist;
	FindFleePath find;
	Path		*path;
	Vector	delta;
	float		dist;
	Vector	pos;

   pos = self.origin;

   // greater than ( 8192 * sqr(2) ) ^ 2 -- maximum squared distance
	bestdist = 999999999.0f;
	bestnode = NULL;

   // greater than ( 8192 * sqr(2) ) ^ 2 -- maximum squared distance
	desperatebestdist = 999999999.0f;
   desperatebestnode = NULL;


	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return NULL;

	PathNode *node = NULL;
	for ( int i = 1 ; i <= thePathManager.NumberOfSpecialNodes(); i++ )   
	{   
		node = thePathManager.GetSpecialNode( i );		

		if ( node && ( node->nodeflags & AI_FLEE ) &&
			( ( node->occupiedTime <= level.time ) || ( node->entnum == self.entnum ) ) )
			{
			// get the distance squared (faster than getting real distance)
         delta = node->origin - pos;
			dist = delta * delta;
         
				if ( ( dist < bestdist ) && !self.sensoryPerception->CanSeeEntity( node->origin , currentEnemy , true, true  ) )
					{
					bestnode = node;
					bestdist = dist;
					}
				else if ( ( dist < desperatebestdist ) && ( desperatebestdist > ( 64.0f * 64.0f ) ) )
					{
					desperatebestnode = node;
					desperatebestdist = dist;
					}

			
			}
		}

	if ( !bestnode )
		{
		bestnode = desperatebestnode;
		}

	if ( bestnode )
		{
		if ( gi.Nav_FindPath )
			{
			if ( Nav_PathLength( self.origin, bestnode->origin ) >= 0.0f )
				{
				bestnode->occupiedTime = level.time + 1.5f;
				bestnode->entnum = self.entnum;
				chase.SetGoal( bestnode->origin, 96.0f, self );
				return bestnode;
				}
			return NULL;
			}
		find.heuristic.self = &self;
		find.heuristic.setSize( self.size );
		find.heuristic.entnum = self.entnum;

      path = find.FindPath( self.origin, bestnode->origin );
		if ( path )
			{
			node = path->End();

			// Mark node as occupied for a short time
			node->occupiedTime = level.time + 1.5f;
			node->entnum = self.entnum;

			float radius=96.0f;
			chase.SetGoal( node->origin, radius, self );

			delete path;
			path = NULL;

			return node;
			}
		}

	return NULL;
	}

void FindFlee::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nchase:\n" );
   chase.ShowInfo( self );

   gi.Printf( "\nstate: %d\n", state );
   gi.Printf( "anim: %s\n", anim.c_str() );
   gi.Printf( "nextsearch: %f\n", nextsearch );
	}

void FindFlee::Begin
	(
	Actor &self
	)

	{
	if ( !anim.length() )
		{
		anim = "run";
		}

	movegoal = NULL;
	state = 0;
	}

BehaviorReturnCode_t	FindFlee::Evaluate
	(
	Actor &self
	)

	{
	if ( !movegoal )
		{
		state = 0;
		}

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	switch( state )
		{
		case 0 :
         // Checking for flee node
			chase.Begin( self );
			movegoal = FindFleeNode( self );
			if ( !movegoal )
				{
            // Couldn't find any!
				return BEHAVIOR_SUCCESS;
				}

         // Found flee node, going to it
			if ( anim.length() && ( anim != self.animname || self.newanim.length() ) )
				{
				self.SetAnim( anim );
				}

			state = 1;
			nextsearch = level.time + 1.0f;

			// lint -fallthrough
		case 1 :
			if ( chase.Evaluate( self ) == Steering::EVALUATING )
				{
				if ( nextsearch < level.time )
					{
					state = 0;
					}
				return BEHAVIOR_EVALUATING;
				}

		if ( self.sensoryPerception )
			{
		   // Reached cover
			if ( self.sensoryPerception->CanSeeEntity( &self , currentEnemy , true , true ) )
				{
				state = 0;
				}
			else
				{
				// standing
   			self.SetAnim( "idle" );
	   		chase.End( self );
				return BEHAVIOR_SUCCESS;
				}
			}

		break;
		}

	return BEHAVIOR_EVALUATING;
	}

void FindFlee::End
	(
	Actor &self
	)

	{
	chase.End( self );
	}

/****************************************************************************

  FindEnemy Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, FindEnemy, NULL )
	{
		{ &EV_Behavior_Args,			&FindEnemy::SetArgs },
		{ NULL, NULL }
	};

void FindEnemy::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );
	}

void FindEnemy::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nchase:\n" );
   chase.ShowInfo( self );

   gi.Printf( "\nstate: %d\n", state );
   gi.Printf( "nextsearch: %f\n", nextsearch );
   gi.Printf( "anim: %s\n", anim.c_str() );
	}

void FindEnemy::Begin
	(
	Actor &self
	)

	{
	if ( !anim.length() )
		{
		anim = "run";
		}

	movegoal = NULL;
   lastSearchNode = NULL;
	state = 0;
	}

PathNode *FindEnemy::FindClosestSightNode
	(
	Actor &self
	)

	{
	PathNode	*bestnode;
	float		bestdist;
	Vector	delta;
	float		dist;
	Vector	pos;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();

   if ( currentEnemy )
      {
      pos = currentEnemy->origin;
      }
   else
      {
      pos = self.origin;
      }

   // greater than ( 8192 * sqr(2) ) ^ 2 -- maximum squared distance
	bestdist = 999999999;
	bestnode = NULL;

	for ( int i = 1 ; i <= thePathManager.NumberOfSpecialNodes(); i++ )   
	{   
		PathNode *node = thePathManager.GetSpecialNode( i );		

		if ( node && ( ( node->occupiedTime <= level.time ) || ( node->entnum != self.entnum ) ) )
			{
			// get the distance squared (faster than getting real distance)
         delta = node->origin - pos;
			dist = delta * delta;
			   if ( ( dist < bestdist ) && self.sensoryPerception->CanSeeEntity( node->origin, currentEnemy , true , true ) )
					{
					bestnode = node;
					bestdist = dist;
					}
			
			}
		}

	return bestnode;
	}

BehaviorReturnCode_t	FindEnemy::Evaluate
	(
	Actor &self
	)

	{
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( nextsearch < level.time )
		{
      // check if we should search for the first time
      if ( !lastSearchNode )
         {
         state = 0;
         }
      else
         {
         // search less often if we're far away
			nextsearch = self.DistanceTo( currentEnemy ) * ( 1.0f / 512.0f );
         if ( nextsearch < 1.0f )
            {
            nextsearch = 1.0f;
            }
         nextsearch += level.time;

         // don't search again if our enemy hasn't moved very far
         if ( currentEnemy->WithinDistance( lastSearchPos, 256.0f ) )
            {
            state = 0;
            }
         }
		}

	switch( state )
		{
		case 0 :
			// Searching for enemy
			chase.Begin( self );
         lastSearchPos = currentEnemy->origin;
         movegoal = thePathManager.NearestNode( lastSearchPos, &self );
         if ( !movegoal )
            {
            movegoal = thePathManager.NearestNode( lastSearchPos, &self, false );
            }

         lastSearchNode = movegoal;
			if ( movegoal )
				{
				Path *path;
				FindEnemyPath find;
            PathNode *from;

				find.heuristic.self = &self;
				find.heuristic.setSize( self.size );
				find.heuristic.entnum = self.entnum;

            from = thePathManager.NearestNode( self.origin, &self );
            if ( ( from == movegoal ) && ( self.DistanceTo( from->origin ) < 8.0f ) )
               {
               movegoal = NULL;
               from = NULL;
               }

            if ( gi.Nav_FindPath )
               {
               if ( Nav_PathLength( self.origin, movegoal->origin ) >= 0.0f )
                  {
                  chase.SetGoal( movegoal->origin, 96.0f, self );
                  }
               else
                  {
                  movegoal = NULL;
                  }
               }
            else if ( from )
               {
               path = find.FindPath( from, movegoal );
				   if ( path )
					   {
						float radius=96.0f;
					   chase.SetGoal( movegoal->origin, radius,  self );

					   delete path;
					   path = NULL;
					   }
               else
                  {
                  movegoal = NULL;
                  }
               }
				}

			if ( !movegoal )
				{
				if ( self.sensoryPerception->CanSeeEntity( &self , currentEnemy , true , true  ) || ( !currentEnemy->groundentity && !self.waterlevel ) )
					{
					float radius=96.0f;
					chase.SetGoal( currentEnemy->origin, radius, self );
					}
				else
					{
					// Couldn't find enemy
					// since we can't reach em
					// clear out enemy state
					self.enemyManager->ClearCurrentEnemy();
					return BEHAVIOR_SUCCESS;
					}
				}

         // Found enemy, going to it
			if ( anim.length() && ( anim != self.animname || self.newanim.length() ) )
				{
				self.SetAnim( anim );
				}

			state = 1;

			// lint -fallthrough
		case 1 :
			if ( self.CanAttack( currentEnemy, false ) )
				{
				// Reached enemy
				chase.End( self );
				return BEHAVIOR_SUCCESS;
				}

			if ( chase.Evaluate( self ) != Steering::EVALUATING )
				{
            state = 0;
				nextsearch = 0;
				}
			break;
		}

	return BEHAVIOR_EVALUATING;
	}

void FindEnemy::End
	(
	Actor &self
	)

	{
	chase.End( self );
	}

/****************************************************************************

  AimAndShoot Class Definition

****************************************************************************/
#define START_AIM 0
#define AIM       1
#define FIRE      2

CLASS_DECLARATION( Behavior, AimAndShoot, NULL )
	{
		{ &EV_Behavior_Args,		&AimAndShoot::SetArgs },
		{ &EV_Behavior_AnimDone,	&AimAndShoot::AnimDone },
		{ NULL, NULL }
	};

AimAndShoot::AimAndShoot()
	{
	maxshots = 1;
	numshots = 0;
	aim_time = 0.0f;
	enemy_health = 0;
	animdone = false;
	}

void AimAndShoot::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\naim:\n" );
   aim.ShowInfo( self );

   gi.Printf( "\nmode: %d\n", mode );
   gi.Printf( "maxshots: %d\n", maxshots );
   gi.Printf( "numshots: %d\n", numshots );
   gi.Printf( "animdone: %d\n", animdone );
	}

void AimAndShoot::Begin
	(
	Actor &self
	)

	{
	if ( aimanim.length() )
		{
		self.SetAnim( aimanim.c_str() );
		mode = START_AIM;
		}
	else
		{
		self.SetAnim( "idle" );
		mode = AIM;
		}
   }

void AimAndShoot::SetMaxShots
	(
	int num
	)

	{
	maxshots = ( num / 2 ) + (int)G_Random( (float)num );
	}

void AimAndShoot::SetArgs
	(
	Event *ev
	)

	{
   fireanim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
      {
		maxshots = ev->GetInteger ( 2 );
      }

	if ( ev->NumArgs() > 2 )
      {
		aimanim = ev->GetString ( 3 );
      }
	
	int turnTowardsEnemy = ev->GetInteger( 3 );
	int speed = ev->GetInteger( 4 );
	
	torsoTurn.SetRequiredParameters( turnTowardsEnemy, speed, 0 );
	}

void AimAndShoot::AnimDone
	(
	Event *ev
	)

	{
	animdone = true;
	}

BehaviorReturnCode_t	AimAndShoot::Evaluate
	(
	Actor &self
	)

	{
	Vector dir;
	Vector angles;
	
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();

	switch( mode )
		{
		case START_AIM :     
         
			if ( !currentEnemy || !self.CanAttack( currentEnemy, false ))
            return BEHAVIOR_SUCCESS;
  			
			animdone = false;
         if ( aimanim.length() )
            self.SetAnim( aimanim.c_str() );
         
         // save off time, in case we aim for too long
         aim_time = level.time + 1.0f;
			mode = AIM;

			// lint -fallthrough
		case AIM :
			
			if ( aimanim.length() )
				{
				if ( !currentEnemy || ( aim_time < level.time ) )
					return BEHAVIOR_SUCCESS;

				aim.SetTarget( currentEnemy );

				if ( aim.Evaluate( self ) )
					{
					break;
					}
				}
			else
				{
				if ( self.IsEntityAlive( currentEnemy ) )
					{
					dir = currentEnemy->centroid - self.origin;
					angles = dir.toAngles();

					self.angles[YAW] = angles[YAW];
					self.setAngles( self.angles );
					}
				}

			// don't go into our firing animation until our weapon is ready, and we are on target
			if ( currentEnemy && self.CanAttack( currentEnemy, true ) )
				{
				animdone = false;
				self.Chatter( "snd_inmysights", 5.0f );
				self.SetAnim( fireanim.c_str(), EV_Actor_NotifyBehavior );
            enemy_health = currentEnemy->health;
				mode = 2;
				}
			else if ( !currentEnemy || currentEnemy->deadflag ||
				( currentEnemy->health <= 0.0f ) || !self.CanAttack( currentEnemy, false ) )
				{
				// either our enemy is dead, or we can't shoot the enemy from here
				return BEHAVIOR_SUCCESS;
				}
			break;

		case FIRE :
			// Fire
			if ( animdone )
				{
				aim.SetTarget( currentEnemy );
				aim.Evaluate( self );

				self.times_done++;

            if ( !currentEnemy || ( currentEnemy->health < enemy_health ) )
               {
					self.Chatter( "snd_attacktaunt", 4.0f );
               }
            else
               {
					self.Chatter( "snd_missed", 7.0f );
               }

				animdone = false;
				numshots++;

				if ( ( numshots >= maxshots ) || !currentEnemy || currentEnemy->deadflag ||
					( currentEnemy->health <= 0.0f ) || !self.CanAttack( currentEnemy, false ) )
					{
					// either we're out of shots, our enemy is dead, or we can't shoot the enemy from here

					return BEHAVIOR_SUCCESS;
					}
				else if ( !self.CanAttack( currentEnemy, false ) )
					{
					// weapon not ready or not aimed at enemy, so just keep trying to get enemy in our sights
               if ( aimanim.length() )
                  {
		   			self.SetAnim( aimanim.c_str() );
                  }
               //
               // save off time, in case we aim for too long
               //
               aim_time = level.time + 1.0f;
					mode = 1;
					}
				else
					{
					// keep firing
					self.SetAnim( fireanim.c_str(), EV_Actor_NotifyBehavior );
               enemy_health = currentEnemy->health;
					}
				}
			break;
		}

	return BEHAVIOR_EVALUATING;
	}

void AimAndShoot::End
	(
	Actor &self
	)

	{
	aim.End( self );
	//self.SetAnim( "idle" );
	}

/****************************************************************************

  AimAndMelee Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, AimAndMelee, NULL )
	{
		{ &EV_Behavior_Args,		&AimAndMelee::SetArgs },
		{ &EV_Behavior_AnimDone,	&AimAndMelee::AnimDone },
		{ NULL, NULL }
	};

AimAndMelee::AimAndMelee()
	{
	maxshots = 1;
	anim_name = "melee";
	mode = 0;
   numshots = 0;
	animdone = false;
	}

void AimAndMelee::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\naim:\n" );
   aim.ShowInfo( self );

   gi.Printf( "\nmode: %d\n", mode );
   gi.Printf( "maxshots: %d\n", maxshots );
   gi.Printf( "numshots: %d\n", numshots );
   gi.Printf( "animdone: %d\n", animdone );
	}

void AimAndMelee::Begin
	(
	Actor &self
	)

	{
	self.SetAnim( "idle" );
	}

void AimAndMelee::SetArgs
	(
	Event *ev
	)

	{
	anim_name = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
      {
		maxshots = ev->GetInteger( 2 );
      }
	}

void AimAndMelee::AnimDone
	(
	Event *ev
	)

	{
	animdone = true;
	}

BehaviorReturnCode_t	AimAndMelee::Evaluate
	(
	Actor &self
	)

	{
	Vector dir;
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();

	switch( mode )
		{
		case 0 :
			if ( !currentEnemy )
            {
            return BEHAVIOR_SUCCESS;
            }

			if ( self.IsEntityAlive( currentEnemy ) )
				{
				dir = currentEnemy->centroid - self.origin;
				self.angles[YAW] = dir.toYaw();
				self.setAngles( self.angles );
				}

         numshots++;
         animdone = false;

			// melee
			self.SetAnim( anim_name.c_str() , EV_Actor_NotifyBehavior );
			self.Chatter( "snd_attacktaunt", 4.0f );
         mode = 1;

			// lint -fallthrough
		case 1 :
			// finish up the attack
			if ( animdone )
				{
				self.times_done++;
            if ( numshots >= maxshots )
               {
				   return BEHAVIOR_SUCCESS;
               }

            mode = 0;
            }
			break;
		}

	return BEHAVIOR_EVALUATING;
	}

void AimAndMelee::End
	(
	Actor &self
	)

	{
	aim.End( self );
	}

/****************************************************************************

  FallToDeath Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, FallToDeath, NULL )
	{
		{ &EV_Behavior_Args,	&FallToDeath::SetArgs },
		{ NULL, NULL }
	};

FallToDeath::FallToDeath()
   {

	}

void FallToDeath::SetArgs
	(
	Event *ev
	)
	{
   // Get the Parameters
	forwardmove = ev->GetFloat( 1 );
   sidemove    = ev->GetFloat( 2 );
   speed       = ev->GetFloat( 3 );
	startAnim   = ev->GetString( 4 );
	fallAnim    = ev->GetString( 5 );
	deathAnim   = ev->GetString( 6 );
	
	if ( ev->NumArgs() > 6 )
		impulse_time = ( ev->GetFloat( 7 ) ) + level.time;
	else
		impulse_time = 0;

	animdone = false;
	state    = 0;
	did_impulse = false;
	}

void FallToDeath::Begin
	(
	Actor &self
	)

	{
	//Initialize our stuff


	self.SetAnim( startAnim.c_str() , EV_Anim_Done );
	self.ChangeAnim();
	}

BehaviorReturnCode_t	FallToDeath::Evaluate
	(
	Actor &self
	)

	{
   if ( !did_impulse && ( level.time >= impulse_time ) )
		{
		Vector( 0.0f, self.angles.y, 0.0f ).AngleVectors( &yaw_forward, &yaw_left );
		self.velocity = ( yaw_forward * forwardmove ) - ( yaw_left * sidemove );
	   distance = self.velocity.length();
	   self.velocity *= speed / distance;
	   time = distance / speed;
	   self.velocity[ 2 ] = sv_currentGravity->integer * time * 0.5f;
		did_impulse = true;
		}
	

	animdone = self.GetActorFlag( ACTOR_FLAG_ANIM_DONE );
	self.SetActorFlag( ACTOR_FLAG_ANIM_DONE, false );

   switch( state )
      {
      case 0:
         if ( did_impulse )
				state = 1;
         // this is here so that we at least hit this function at least once
         // this gaves the character the chance to leave the ground, nulling out
         // self.groundentity
         break;
		case 1:
			if ( animdone )
            {
            animdone = false;
         	self.SetAnim( fallAnim.c_str(), EV_Anim_Done );
            state = 2;
            }
			if ( self.groundentity )
				state = 2;
			break;
      case 2:
         //
         // wait for the character to hit the ground
         //
	      if ( self.groundentity )
            {
            //
            // if we have an anim, we go to state 3
            //
            animdone = false;
         	self.SetAnim( deathAnim.c_str(), EV_Actor_Dead );
            state = 3;            
            }
         break;
      case 3:
         //
         // we are on the ground and waiting for our landing animation to finish
         //
         
			if ( animdone )
            {
				return BEHAVIOR_SUCCESS;
            }			
         break;
      }

	return BEHAVIOR_EVALUATING;
	}

void FallToDeath::End
	(
	Actor &self
	)

	{
	Event *ev;
	ev = new Event( EV_Killed );

	ev->AddEntity( NULL );
	ev->AddFloat( 250.0f );
	ev->AddEntity( NULL );
	ev->AddInteger( MOD_FALLING );
	ev->AddInteger( 1 );

	self.PostEvent( ev , 0.0f );
	}

/****************************************************************************

  JumpToPathNode Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, JumpToPathNode, NULL )
	{
		{ &EV_Behavior_Args,		&JumpToPathNode::SetArgs },
		{ NULL, NULL }
	};

void JumpToPathNode::SetArgs( Event *ev )
{
	movegoal = thePathManager.FindNode( ev->GetString( 1 ) );
	
	if ( movegoal )
		jump.SetGoal( movegoal->origin );
	else
	{
		Entity *entity = ev->GetEntity( 1 );
		
		if ( entity )
			jump.SetEntity( entity );
	}
	
	if ( ev->NumArgs() > 1 )
		jump.SetLaunchAngle( ev->GetFloat( 2 ) );	
	
	
}

void JumpToPathNode::Begin( Actor &self )
{
	jump.Begin( self );
}

BehaviorReturnCode_t JumpToPathNode::Evaluate( Actor &self )
{
	if ( jump.Evaluate( self ) !=  Steering::SUCCESS )
		return BEHAVIOR_EVALUATING;
	
	return BEHAVIOR_SUCCESS;
}

void JumpToPathNode::End( Actor &self )
{
	jump.End( self );
}

/****************************************************************************

  LeapToEnemy Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, LeapToEnemy, NULL )
	{
		{ &EV_Behavior_Args,		&LeapToEnemy::SetArgs },
		{ NULL, NULL }
	};

void LeapToEnemy::SetArgs
	(
	Event *ev
	)

	{
	jump.SetLaunchAngle( ev->GetFloat( 1 ) );	
	}

void LeapToEnemy::Begin
	(
	Actor &self
	)

	{
	Entity* ent = self.enemyManager->GetCurrentEnemy();	
	jump.SetEntity(ent);
	jump.Begin(self);
	}

BehaviorReturnCode_t	LeapToEnemy::Evaluate
	(
	Actor &self
	)

	{
	if ( jump.Evaluate( self ) == Steering::EVALUATING )
      return BEHAVIOR_EVALUATING;

   return BEHAVIOR_SUCCESS;
	}

void LeapToEnemy::End
	(
	Actor &self
	)

	{
	jump.End(self);
	}

/****************************************************************************

  FlyToPoint Class Definition

****************************************************************************/


