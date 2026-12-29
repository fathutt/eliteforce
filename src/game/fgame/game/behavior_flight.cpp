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

  FlyCloseToEnemy Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, FlyCloseToEnemy, NULL )
	{
		{ &EV_Behavior_Args,		&FlyCloseToEnemy::SetArgs },
		{ NULL, NULL }
	};

FlyCloseToEnemy::FlyCloseToEnemy()
	{
	speed = 0;
	turn_speed = 10.0;
	anim = "fly";
	adjustPitch = true;
	next_goal_time = 0;
	}

void FlyCloseToEnemy::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		turn_speed = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 2 )
		speed = ev->GetFloat( 3 );

	if (ev->NumArgs() > 3 )
		fly.setAdjustYawAndRoll( ev->GetBoolean( 4 ) );	

	if (ev->NumArgs() > 4 )
		adjustPitch = ev->GetBoolean( 5 );
	}


void FlyCloseToEnemy::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyCloseToEnemy::Begin
	(
	Actor &self
	)

	{
	if ( anim.length() )
      {
		self.SetAnim( anim );
      }

	fly.Begin( self );
	fly.SetTurnSpeed( turn_speed );

	if ( speed )
		fly.SetSpeed( speed );
	}

BehaviorReturnCode_t	FlyCloseToEnemy::Evaluate
	(
	Actor &self
	)

	{
   Vector goal;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

   if ( !self.IsEntityAlive( currentEnemy ) )
      return BEHAVIOR_SUCCESS;

	if ( next_goal_time <= level.time )
		{
		goal = currentEnemy->centroid;

		if (!adjustPitch)
			{
			goal.z = self.origin.z;
			}

		//goal[0] += G_Random( 30 ) - 15.0;
		//goal[1] += G_Random( 30 ) - 15.0;
		//goal[2] += G_Random( 60 ) - 30.0;

		fly.SetGoalPoint( goal );

		next_goal_time = level.time + .5f;
		}

	fly.Evaluate( self );

	return BEHAVIOR_EVALUATING;
	}

void FlyCloseToEnemy::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}

/****************************************************************************

  FlyCloseToPlayer Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, FlyCloseToPlayer, NULL )
	{
		{ &EV_Behavior_Args,		&FlyCloseToPlayer::SetArgs },
		{ NULL, NULL }
	};

FlyCloseToPlayer::FlyCloseToPlayer()
	{
	speed = 0;
	turn_speed = 10.0;
	anim = "fly";
	next_goal_time = 0;
	}

void FlyCloseToPlayer::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		turn_speed = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 2 )
		speed = ev->GetFloat( 3 );
	}

void FlyCloseToPlayer::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyCloseToPlayer::Begin
	(
	Actor &self
	)

	{
	if ( anim.length() )
      {
		self.SetAnim( anim );
      }

	fly.Begin( self );
	fly.SetTurnSpeed( turn_speed );
		
	if ( speed )
		fly.SetSpeed( speed );
	}

BehaviorReturnCode_t	FlyCloseToPlayer::Evaluate
	(
	Actor &self
	)

	{
   Vector goal;
	Entity *player;


	player = g_entities[ 0 ].entity;


   if ( !self.IsEntityAlive( player ) )
      return BEHAVIOR_SUCCESS;

	if ( next_goal_time <= level.time )
		{
		goal = player->centroid;

		//goal[0] += G_Random( 30 ) - 15.0;
		//goal[1] += G_Random( 30 ) - 15.0;
		//goal[2] += G_Random( 60 ) - 30.0;

		fly.SetGoalPoint( goal );

		next_goal_time = level.time + .5f;
		}

	fly.Evaluate( self );

	return BEHAVIOR_EVALUATING;
	}

void FlyCloseToPlayer::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}


/****************************************************************************

  FlyCloseToParent Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, FlyCloseToParent, NULL )
	{
		{ &EV_Behavior_Args,		&FlyCloseToParent::SetArgs },
		{ NULL, NULL }
	};

FlyCloseToParent::FlyCloseToParent()
	{
	speed = 0.0f;
	turn_speed = 10.0f;
	anim = "fly";
	next_goal_time = 0.0f;
	}

void FlyCloseToParent::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		turn_speed = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 2 )
		speed = ev->GetFloat( 3 );
	}

void FlyCloseToParent::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyCloseToParent::Begin
	(
	Actor &self
	)

	{
	if ( anim.length() )
      {
		self.SetAnim( anim );
      }

	fly.Begin( self );
	fly.SetTurnSpeed( turn_speed );
		
	if ( speed )
		fly.SetSpeed( speed );
	}

BehaviorReturnCode_t	FlyCloseToParent::Evaluate
	(
	Actor &self
	)

	{
   Vector goal;


   if ( !self.spawnparent || !self.spawnparent->isSubclassOf( Actor ) )
		return BEHAVIOR_SUCCESS;
   
	if ( next_goal_time <= level.time )
		{
		Actor* act;

		act = (Actor*)self.spawnparent;
		goal = act->centroid;
		
		fly.SetGoalPoint( goal );

		next_goal_time = level.time + .5f;
		}

	fly.Evaluate( self );

	return BEHAVIOR_EVALUATING;
	}

void FlyCloseToParent::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}


/****************************************************************************

  FlyDescend Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, FlyDescend, NULL )
	{
		{ &EV_Behavior_Args,	&FlyDescend::SetArgs },
		{ NULL, NULL }
	};

FlyDescend::FlyDescend()
	{
	anim = "fly";
	height = 500;
	speed = 0;
	next_height_check = level.time + 2.0f;
	last_check_height = 0.0f;
	}

void FlyDescend::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		height = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 2 )
		speed = ev->GetFloat( 3 );
	}

void FlyDescend::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyDescend::Begin
	(
	Actor &self
	)

	{
	if ( anim.length() )
      {
		self.SetAnim( anim );
      }

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	fly.Begin( self );

	height = currentEnemy->origin.z;

	goal = self.origin;
	goal.z = height;

	fly.SetTurnSpeed( 1.0f );

	fly.SetGoalPoint( goal );
	
	last_check_height = self.origin.z;

	if ( speed )
		fly.SetSpeed( speed );
	}

BehaviorReturnCode_t	FlyDescend::Evaluate
	(
	Actor &self
	)

	{
	if ( self.origin.z <= height || !self.enemyManager->GetCurrentEnemy())
      {
		return BEHAVIOR_SUCCESS;
      }

	if ( next_height_check < level.time )
		{
		if ( self.origin.z < ( last_check_height + 25.0f ) )
			return BEHAVIOR_SUCCESS;

		next_height_check = level.time + 2.0f;
		last_check_height = self.origin.z;
		}

	if ( self.movementSubsystem->getLastMove() == STEPMOVE_OK )
		fly.SetGoalPoint( goal );

	fly.Evaluate( self );

	return BEHAVIOR_EVALUATING;
	}

void FlyDescend::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}



/****************************************************************************

  FlyWander Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, FlyWander, NULL )
	{
		{ &EV_Behavior_Args,	&FlyWander::SetArgs },
		{ NULL, NULL }
	};

FlyWander::FlyWander()
	{
	turn_speed = 10.0;
	anim = "fly";
	change_course_time = 5.0;
	speed = 200;
	try_to_go_up = false;
	next_change_course_time = 0;
	original_z = 0;
	}

void FlyWander::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		speed = ev->GetFloat( 2 );
      
	if ( ev->NumArgs() > 2 )
      turn_speed = ev->GetFloat( 3 );
      
	if ( ev->NumArgs() > 3 )
      change_course_time = ev->GetFloat( 4 );
      
	if ( ev->NumArgs() > 4 )
      try_to_go_up = ev->GetBoolean( 5 );
      
	if (ev->NumArgs() > 5 )
		fly.setAdjustYawAndRoll( ev->GetBoolean( 6 ) );	

	if (ev->NumArgs() > 6 )
		fly.setOffsetOrigin( ev->GetBoolean ( 7 ) );

	}

void FlyWander::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyWander::Begin
	(
	Actor &self
	)

	{
	original_z = self.origin.z;

	if ( anim.length() )
		self.SetAnim( anim );

	fly.Begin( self );
	fly.SetTurnSpeed( turn_speed );
	fly.SetSpeed( speed );
	}

BehaviorReturnCode_t	FlyWander::Evaluate
	(
	Actor &self
	)

	{
	trace_t trace;
	Vector dir;
	float length;
	int goal_try;
	Vector temp_goal;
	float max_dist = 0.0f;


	dir = goal - self.origin;
	length = dir.length();

	if ( ( next_change_course_time <= level.time ) || ( length < 100.0f ) ) //self.lastmove != STEPMOVE_OK )
		{
		for( goal_try = 0 ; goal_try < 5 ; goal_try++ )
			{
			temp_goal = self.origin;

			temp_goal[0] += G_Random( 10000.0f ) - 5000.0f;
			temp_goal[1] += G_Random( 10000.0f ) - 5000.0f;

			if ( try_to_go_up )
				temp_goal[2] += G_Random( 1000.0f ) - 250.0f;
			else
				temp_goal[2] += G_Random( 100.0f ) - 50.0f;

			trace = G_Trace( self.origin, self.mins, self.maxs, temp_goal, &self, self.edict->clipmask, false, "FlyWander" );

			temp_goal = trace.endpos;

			dir = temp_goal - self.origin;
			length = dir.length();

			if ( length > max_dist )
				{
				max_dist = length;
				goal = temp_goal;

				if ( length > 1000.0f )
					break;
				}
			}

		fly.SetGoalPoint( goal );

		next_change_course_time = level.time + change_course_time;
		}

	fly.Evaluate( self );

	return BEHAVIOR_EVALUATING;
	}

void FlyWander::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}

/****************************************************************************

  FlyToNode Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, FlyToNode, NULL )
	{
		{ &EV_Behavior_Args,	&FlyToNode::SetArgs },
		{ NULL, NULL }
	};

FlyToNode::FlyToNode()
	{
	turn_speed = 10.0;
	anim = "fly";
	speed = 200;
	NumberOfNodes = 0;
	}

void FlyToNode::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
      {
		speed = ev->GetFloat( 2 );
      }

	if ( ev->NumArgs() > 2 )
      {
		turn_speed = ev->GetFloat( 3 );
      }

	if ( ev->NumArgs() > 3 )
      {
		NodeType = ev->GetString( 4 );
      }

	if ( ev->NumArgs() > 4 )
		{
		NumberOfNodes = ev->GetInteger( 5 );
		}
	}

void FlyToNode::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyToNode::Begin
	(
	Actor &self
	)

	{
	
	if ( anim.length() )
		self.SetAnim( anim );

	fly.Begin( self );
	fly.SetTurnSpeed( turn_speed );
	fly.SetSpeed( speed );
	}

BehaviorReturnCode_t	FlyToNode::Evaluate
	(
	Actor &self
	)

	{
	Vector dir;
	Vector angles;
	str pathnode_name;
	PathNode *goal;
	Vector teleport_position;
	Vector attack_position;

	int bestNode = 0;
	float bestDistance = -1;
	
	for(int i = 0; i <= NumberOfNodes; i++)
		{
		pathnode_name = NodeType + i;

		goal = thePathManager.FindNode( pathnode_name );

		if( goal )
			{
			float distanceTest = self.origin.length()  - goal->origin.length();

			if ( bestDistance < 0.0f )
				{
				bestDistance = distanceTest;
				bestNode = i;
				}
			else if (distanceTest < bestDistance )
				{
				bestDistance = distanceTest;
				bestNode = i;
				}
			}
		}
	
	pathnode_name = NodeType + bestNode;
	goal = thePathManager.FindNode( pathnode_name );
	
	if ( !goal )
		{
		gi.WDPrintf( "Can't find position %s\n", pathnode_name.c_str() );
		return BEHAVIOR_SUCCESS;
		}

	fly.SetGoalPoint( goal->origin );
	fly.Evaluate( self );

	return BEHAVIOR_EVALUATING;
	}

void FlyToNode::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}

/****************************************************************************

  FlyToRandomNode Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, FlyToRandomNode, NULL )
	{
		{ &EV_Behavior_Args,	&FlyToRandomNode::SetArgs },
		{ NULL, NULL }
	};

FlyToRandomNode::FlyToRandomNode()
	{
	turn_speed = 10.0;
	anim = "fly";
	speed = 200;
	CurrentNode = -1;
	NeedNextNode = true;
	NumberOfNodes = 0;
	goal = NULL;
	}

void FlyToRandomNode::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
      {
		speed = ev->GetFloat( 2 );
      }

	if ( ev->NumArgs() > 2 )
      {
		turn_speed = ev->GetFloat( 3 );
      }

	if ( ev->NumArgs() > 3 )
      {
		NodeType = ev->GetString( 4 );
      }

	if ( ev->NumArgs() > 4 )
		{
		NumberOfNodes = ev->GetInteger( 5 );		
		}	
	}

void FlyToRandomNode::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyToRandomNode::Begin
	(
	Actor &self
	)

	{
	
	if ( anim.length() )
		self.SetAnim( anim );

	fly.Begin( self );
	fly.SetTurnSpeed( turn_speed );
	fly.SetSpeed( speed );
	}

BehaviorReturnCode_t	FlyToRandomNode::Evaluate
	(
	Actor &self
	)

	{
	str pathnode_name;
	Vector dir;
	
	if(NeedNextNode)
		{
		int x = (int)G_Random( (float)NumberOfNodes );
	   if (x == CurrentNode)
			x++;
	
	   CurrentNode = x;

		pathnode_name = NodeType + CurrentNode;
		
	   goal = thePathManager.FindNode( pathnode_name );

		NeedNextNode = false;
		}
   
	if ( !goal )
		{
		gi.WDPrintf( "Can't find position %s\n", pathnode_name.c_str() );
		return BEHAVIOR_SUCCESS;
		}

	fly.SetGoalPoint( goal->origin );
	fly.Evaluate( self );
   
	dir = self.origin - goal->origin;
	
	if ( dir.length() < 100.0f )
		{
		NeedNextNode = true;
		}

	return BEHAVIOR_EVALUATING;
	}

void FlyToRandomNode::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}

/****************************************************************************

  FlyToNodeNearestPlayer Class Definition

****************************************************************************/
CLASS_DECLARATION( Behavior, FlyToNodeNearestPlayer, NULL )
	{
		{ &EV_Behavior_Args,	&FlyToNodeNearestPlayer::SetArgs },
		{ NULL, NULL }
	};

FlyToNodeNearestPlayer::FlyToNodeNearestPlayer()
	{
	turn_speed = 10.0;
	anim = "fly";
	speed = 200;
	CurrentNode = -1;
	NeedNextNode = true;
	NumberOfNodes = 0;
	goal = NULL;
	}

void FlyToNodeNearestPlayer::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
      {
		speed = ev->GetFloat( 2 );
      }

	if ( ev->NumArgs() > 2 )
      {
		turn_speed = ev->GetFloat( 3 );
      }

	if ( ev->NumArgs() > 3 )
      {
		NodeType = ev->GetString( 4 );
      }

	if ( ev->NumArgs() > 4 )
		{
		NumberOfNodes = ev->GetInteger( 5 );		
		}	
	}

void FlyToNodeNearestPlayer::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyToNodeNearestPlayer::Begin
	(
	Actor &self
	)

	{
	
	if ( anim.length() )
		self.SetAnim( anim );

	fly.Begin( self );
	fly.SetTurnSpeed( turn_speed );
	fly.SetSpeed( speed );
	}

BehaviorReturnCode_t	FlyToNodeNearestPlayer::Evaluate
	(
	Actor &self
	)

	{
	str pathnode_name;
	Vector dir;
	
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	
	if(NeedNextNode)
		{
		int ClosestNode = 0;
		float CheckLen = -1;
		PathNode* Pnode = 0;

		for ( int i = 1; i <= NumberOfNodes; i++ )
			{
			pathnode_name = NodeType + i;
			Pnode = thePathManager.FindNode(pathnode_name);
	
			if ( !Pnode )
				{
				gi.WDPrintf( "Can't find Pathnode %s\n", pathnode_name.c_str() );
				return BEHAVIOR_SUCCESS;
				}
			
			if( currentEnemy)
				{
				dir = Pnode->origin - currentEnemy->centroid;
				}
			else
				{
				Entity* player = g_entities[0].entity;
				dir = Pnode->origin - player->centroid;
				}

			if ( CheckLen < 0.0f )
				{
				CheckLen = dir.length();
				}
			else
				{
				if(dir.length() < CheckLen)
					{
					CheckLen = dir.length();
					ClosestNode = i;
					}
				}
			}
		
		pathnode_name = NodeType + ClosestNode;
		
	   goal = thePathManager.FindNode( pathnode_name );

		NeedNextNode = false;
		}

	fly.SetGoalPoint( goal->origin );
	fly.Evaluate( self );
   
	dir = self.origin - goal->origin;
	
	if ( dir.length() < 100.0f )
		{
		NeedNextNode = true;
		}

	return BEHAVIOR_EVALUATING;
	}

void FlyToNodeNearestPlayer::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}

/****************************************************************************

  FlyNodePath Class Definition

****************************************************************************/
CLASS_DECLARATION( Behavior, FlyNodePath, NULL )
	{
		{ &EV_Behavior_Args,		&FlyNodePath::SetArgs },
		{ NULL, NULL }
	};

FlyNodePath::FlyNodePath()
	{
	turn_speed = 10.0f;
	anim = "fly";
	speed = 200.0f;
	CurrentNode = -1;
	NeedNextNode = true;
	NumberOfNodes = 0;
	goal = NULL;
	}

void FlyNodePath::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
      {
		speed = ev->GetFloat( 2 );
      }

	if ( ev->NumArgs() > 2 )
      {
		turn_speed = ev->GetFloat( 3 );
      }

	if ( ev->NumArgs() > 3 )
      {
		NodeType = ev->GetString( 4 );
      }

	if ( ev->NumArgs() > 4 )
		{
		NumberOfNodes = ev->GetInteger( 5 );		
		}	
	}

void FlyNodePath::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyNodePath::Begin
	(
	Actor &self
	)

	{
	
	if ( anim.length() )
		self.SetAnim( anim );

	fly.Begin( self );
	fly.SetTurnSpeed( turn_speed );
	fly.SetSpeed( speed );
	}

BehaviorReturnCode_t	FlyNodePath::Evaluate
	(
	Actor &self
	)

	{
	str pathnode_name;
	Vector dir;
	
	if(NeedNextNode)
		{
	   CurrentNode++;

		if(CurrentNode > NumberOfNodes)
			CurrentNode = 0;

		pathnode_name = NodeType + CurrentNode;
		
	   goal = thePathManager.FindNode( pathnode_name );

		NeedNextNode = false;
		}
   
	if ( !goal )
		{
		gi.WDPrintf( "Can't find position %s\n", pathnode_name.c_str() );
		return BEHAVIOR_SUCCESS;
		}

	fly.SetGoalPoint( goal->origin );
	fly.Evaluate( self );
   
	dir = self.origin - goal->origin;
	
	if ( dir.length() < 100.0f )
		{
		NeedNextNode = true;
		}
	
	if ( (CurrentNode == NumberOfNodes) && NeedNextNode )
		return BEHAVIOR_SUCCESS;
	
	return BEHAVIOR_EVALUATING;
	}

void FlyNodePath::End
	(
	Actor &self
	)

	{
	fly.End( self );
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

  FlyStrafe Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, FlyStrafe, NULL )
	{
		{ &EV_Behavior_Args,	&FlyStrafe::SetArgs },
		{ NULL, NULL }
	};

FlyStrafe::FlyStrafe()
	{
	anim = "fly";	
	}

void FlyStrafe::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );
	speed = ev->GetFloat( 2 );
	right = ev->GetBoolean( 3 );
	roll  = ev->GetFloat( 4 );	
	}

void FlyStrafe::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyStrafe::Begin
	(
	Actor &self
	)

	{
	self.SetAnim( anim );
	self.movementSubsystem->setForwardSpeed( speed );

   /*
	if ( right )
		self.FlightDirection = FLY_RIGHT;
	else
		self.FlightDirection = FLY_LEFT;
   */
	}

BehaviorReturnCode_t	FlyStrafe::Evaluate
	(
	Actor &self
	)

	{
 	Vector dir;
	Vector delta;
	
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	dir = currentEnemy->centroid - self.origin;
	dir = dir.toAngles();

	if ( right )
		dir[ROLL] -= roll;
	else
		dir[ROLL] += roll;

	self.setAngles( dir );
	
   


	return BEHAVIOR_EVALUATING;
	}	
	

void FlyStrafe::End
	(
	Actor &
	)

	{
	//self.FlightDirection = FLY_FORWARD;
	}

/****************************************************************************

  FlyCircleRandomPoint Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, FlyCircleRandomPoint, NULL )
	{
		{ &EV_Behavior_Args,	&FlyCircleRandomPoint::SetArgs },
		{ NULL, NULL }
	};

FlyCircleRandomPoint::FlyCircleRandomPoint()
	{
	anim = "fly";
	//original_z = 0.0f;
	fly_clockwise = true;
	change_course_time = 5;
	try_to_go_up = false;
	next_change_course_time = 0;
	}

void FlyCircleRandomPoint::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	fly_clockwise = ev->GetBoolean( 2 );

	if ( ev->NumArgs() > 2 )
      change_course_time = ev->GetFloat( 3 );
      
	if ( ev->NumArgs() > 3 )
      try_to_go_up = ev->GetBoolean( 4 );
      
	if (ev->NumArgs() > 4 )
		fly.setAdjustYawAndRoll( ev->GetBoolean( 5 ) );	

	if (ev->NumArgs() > 5 )
		fly.SetSpeed( ev->GetFloat( 6 ) );

	}

void FlyCircleRandomPoint::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyCircleRandomPoint::Begin
	(
	Actor &self
	)

	{
	//original_z = self.origin.z;

	if ( anim.length() )
      {
		self.SetAnim( anim );
      }

	fly.Begin( self );
	fly.SetTurnSpeed( 5.0f );
	fly.ForceGoal();
	}

BehaviorReturnCode_t	FlyCircleRandomPoint::Evaluate
	(
	Actor &self
	)

	{
   trace_t trace;
	Vector dir;
	Vector angle;
	Vector left;
	qboolean too_far = false;
	Vector new_dir;
	Vector fly_dir;
   float length;
	int goal_try;
	Vector temp_goal;
	float max_dist = 0;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( !self.IsEntityAlive( currentEnemy ) )
      {
      return BEHAVIOR_SUCCESS;
      }
	

	if ( self.movementSubsystem->getLastMove() == STEPMOVE_OK )
		{
		fly.SetTurnSpeed( 5.0f );
		
		if ( next_change_course_time <= level.time ) //self.lastmove != STEPMOVE_OK )
			{
			
			dir = goal - self.origin;
			dir.z = 0;
			length = dir.length();
			
			fly_clockwise = !fly_clockwise;

			for( goal_try = 0 ; goal_try < 5 ; goal_try++ )
				{
							
				temp_goal = self.origin;
				
				//temp_goal[0] += G_Random( 10000 ) - 2500.0;
				//temp_goal[1] += G_Random( 10000 ) - 2500.0;
								
				temp_goal[0] += G_Random( 10000.0f ) + 10000.0f;
				temp_goal[1] += G_Random( 10000.0f ) + 10000.0f;
				if ( try_to_go_up )
					temp_goal[2] += G_Random( 1000.0f ) - 250.0f;
				else
					temp_goal[2] += G_Random( 100.0f ) - 50.0f;

				trace = G_Trace( self.origin, self.mins, self.maxs, temp_goal, &self, self.edict->clipmask, false, "FlyCircleRandomPoint" );

				temp_goal = trace.endpos;

				dir = temp_goal - self.origin;
				length = dir.length();

				if ( length > max_dist )
					{
					max_dist = length;
					goal = temp_goal;

					if ( length > 1000.0f )
					   break;
					}

				}

			next_change_course_time = (level.time + change_course_time);
			}
		
		if ( dir.length() > ( (self.origin.z - goal.z ) / 2.0f ) )
			{
			too_far = true;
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

		goal = self.origin + ( new_dir * 30.0f );
		//goal = self.origin + new_dir * 100;

		
		trace = G_Trace( self.origin, self.mins, self.maxs, goal, &self, self.edict->clipmask, false, "FlyCircleRandomPoint" );

		if ( trace.fraction < 1.0f )
			{
			if ( too_far )
				trace.fraction /= 2.0f;

			new_dir = ( fly_dir * trace.fraction ) + ( dir * ( 1.0f - trace.fraction ) );
			new_dir.normalize();

			//goal = self.origin + new_dir * 200;
			goal = self.origin + ( new_dir * 100.0f );
			}
		else
			{
			goal = trace.endpos;
			}

		fly.SetGoalPoint( goal );
		}
	else
		{
		fly.SetTurnSpeed( 30.0f );
		}
	
	
	fly.Evaluate( self );

	return BEHAVIOR_EVALUATING;

	}

void FlyCircleRandomPoint::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}

/****************************************************************************

  FlyDive Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, FlyDive, NULL )
	{
		{ &EV_Behavior_Args, &FlyDive::SetArgs },
		{ NULL, NULL }
	};

FlyDive::FlyDive()
	{
	anim = "fly";
	speed = 2000;
	damage = 0;
	}

void FlyDive::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
      {
		speed = ev->GetFloat( 2 );
      }

	if ( ev->NumArgs() > 2 )
      {
		damage = ev->GetFloat( 3 );
      }
	}

void FlyDive::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyDive::Begin
	(
	Actor &self
	)

	{
	if ( anim.length() )
		self.SetAnim( anim );

	fly.Begin( self );

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( !self.IsEntityAlive( currentEnemy ) )
      {
		return;
      }

	goal = currentEnemy->centroid - self.origin;
	goal.normalize();
	goal *= 10000.0f;
	goal += self.origin;	
	
	self.movementSubsystem->setDiveDir( self.origin );

   fly.SetGoalPoint( goal );

	fly.SetTurnSpeed( 100.0f );
	fly.SetSpeed( speed );
	fly.SetRandomAllowed( false );
	fly.ForceGoal();
	}

BehaviorReturnCode_t	FlyDive::Evaluate
	(
	Actor &self
	)

	{
	trace_t trace;
	Vector dir;
	Entity *hit_entity;
	qboolean stuck;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( !self.IsEntityAlive( currentEnemy ) )
      return BEHAVIOR_SUCCESS;

	if ( self.origin.z < ( currentEnemy->origin.z + 50.0f ) )
		return BEHAVIOR_SUCCESS;

	if ( (self.movementSubsystem->getLastMove() == STEPMOVE_STUCK ) || ( self.movementSubsystem->getLastMove() == STEPMOVE_BLOCKED_BY_WATER ) )
		{
		stuck = true;

		dir = self.movementSubsystem->getMoveDir() * 100.0f;

		trace = G_Trace( self.origin, self.mins, self.maxs, self.origin + dir, &self, self.edict->clipmask, false, "FlyDive" );

		if ( trace.entityNum != ENTITYNUM_NONE )
			{
			hit_entity = G_GetEntity( trace.entityNum );

			// Damage entity hit
			//if ( hit_entity->isSubclassOf( Sentient ) )
			if ( hit_entity->takedamage )
				{
				//hit_entity->Damage( &self, &self, damage, Vector (0, 0, 0), Vector (0, 0, 0), Vector (0, 0, 0), 0, 0, MOD_CRUSH );
				dir.normalize();
				hit_entity->Damage( &self, &self, damage, self.centroid, dir, vec_zero, 0, 0, MOD_CRUSH );
				self.AddStateFlag( STATE_FLAG_MELEE_HIT );
				stuck = false;
				}
			}

		// Make sure we really are still stuck

		if ( trace.fraction > 0.05f )
			stuck = false;

		self.angles[PITCH] = 0.0f;
		self.setAngles( self.angles );

		if ( stuck )
			self.AddStateFlag( STATE_FLAG_STUCK );

		return BEHAVIOR_SUCCESS;
		}

	fly.Evaluate( self );

	return BEHAVIOR_EVALUATING;
	}

void FlyDive::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}


/****************************************************************************

  FlyCharge Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, FlyCharge, NULL )
	{
		{ &EV_Behavior_Args,	&FlyCharge::SetArgs },
		{ NULL, NULL }
	};

FlyCharge::FlyCharge()
	{
	anim = "fly";
	speed = 2000;
	damage = 0;
	}

void FlyCharge::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
      {
		speed = ev->GetFloat( 2 );
      }

	if ( ev->NumArgs() > 2 )
      {
		damage = ev->GetFloat( 3 );
      }
	}

void FlyCharge::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyCharge::Begin
	(
	Actor &self
	)

	{
	if ( anim.length() )
		self.SetAnim( anim );

	fly.Begin( self );

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( !self.IsEntityAlive( currentEnemy ) )
      {
		return;
      }

	goal = currentEnemy->centroid - self.origin;
	goal.normalize();
	goal *= 10000.0f;
	goal += self.origin;
	goal.z = self.origin.z;
	
	self.movementSubsystem->setDiveDir( self.origin );

   fly.SetGoalPoint( goal );

	fly.SetTurnSpeed( 100.0f );
	fly.SetSpeed( speed );
	fly.SetRandomAllowed( false );
	fly.ForceGoal();
	}

BehaviorReturnCode_t	FlyCharge::Evaluate
	(
	Actor &self
	)

	{
	trace_t trace;
	Vector dir;
	Entity *hit_entity;
	qboolean stuck;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( !self.IsEntityAlive( currentEnemy ) )
      return BEHAVIOR_SUCCESS;

	if ( ( self.movementSubsystem->getLastMove() == STEPMOVE_STUCK ) || ( self.movementSubsystem->getLastMove() == STEPMOVE_BLOCKED_BY_WATER ) )
		{
		stuck = true;
				
		dir = self.movementSubsystem->getMoveDir() * 100.0f;

		trace = G_Trace( self.origin, self.mins, self.maxs, self.origin + dir, &self, self.edict->clipmask, false, "FlyDive" );

		if ( trace.entityNum != ENTITYNUM_NONE )
			{
			hit_entity = G_GetEntity( trace.entityNum );

			// Damage entity hit
			//if ( hit_entity->isSubclassOf( Sentient ) )
			if ( hit_entity->takedamage )
				{
				//hit_entity->Damage( &self, &self, damage, Vector (0, 0, 0), Vector (0, 0, 0), Vector (0, 0, 0), 0, 0, MOD_CRUSH );
				dir.normalize();
				hit_entity->Damage( &self, &self, damage, self.centroid, dir, vec_zero, 0, 0, MOD_CRUSH );
				self.AddStateFlag( STATE_FLAG_MELEE_HIT );
				stuck = false;
				}
			}

		// Make sure we really are still stuck

		if ( trace.fraction > 0.05f )
			stuck = false;

		self.angles[PITCH] = 0.0f;
		self.setAngles( self.angles );

		if ( stuck )
			self.AddStateFlag( STATE_FLAG_STUCK );

		return BEHAVIOR_SUCCESS;
		}

	fly.Evaluate( self );

	return BEHAVIOR_EVALUATING;
	}

void FlyCharge::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}


/****************************************************************************

  FlyClimb Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, FlyClimb, NULL )
	{
		{ &EV_Behavior_Args,	&FlyClimb::SetArgs },
		{ NULL, NULL }
	};

FlyClimb::FlyClimb()
	{
	anim = "fly";
	height = 500;
	speed = 0;
	collision_buffer = 0;
	next_height_check = level.time + 2.0;
	last_check_height = 0.0f;
	}

void FlyClimb::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		height = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 2 )
		speed = ev->GetFloat( 3 );

	if ( ev->NumArgs() > 3 )
		collision_buffer = ev->GetFloat( 1 );	
	}

void FlyClimb::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyClimb::Begin
	(
	Actor &self
	)

	{
	
	Vector forward;
	trace_t trace;

	if ( anim.length() )
      {
		self.SetAnim( anim );
      }

	fly.Begin( self );

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();


	if ( currentEnemy )
		height = currentEnemy->origin.z + height;	   
	else
		height = self.origin.z + height;

	self.angles.AngleVectors( &forward );
	
	//Okay, here's what we are attempting.  We are first going to get our initial point, 
	//this will be our forward vector * height, then add the the height to the the Z.
	//Next we will trace out, to see how far along that vector we got.  We will use our 
	//trace.endpos as a goal position

	//Now, we don't want to use this goal position as a final vector, because if we ran into
	//something, then we will smack it when we get there... this would be bad, so, we run a 
	//a vector from our origin to our goal position and get the length, we then shave some off of
	//this length and multiply it by another vector and add it to the origin, this will get us
	//our final position

	goal = forward * height;
	goal.z = height;
	goal += self.origin;

	trace = G_Trace( self.centroid, self.mins, self.maxs, goal, NULL, MASK_SOLID, false, "flyclimb" );
	goal = trace.endpos;

	Vector dir;
	dir = self.origin - goal;

	float length;	

	length = dir.length();
	
	if ( collision_buffer )
		length -= collision_buffer;
	else
		length -= (length / 10.0f);

	if ( length > 0.0f )
		{
      goal = forward * length;
		goal.z = length;
		goal += self.origin;
		}
		

	//if ( !self.divedir.x && !self.divedir.y && !self.divedir.z )
	//	{
   //   goal = forward * height;
	//   goal.z = height;
	//   goal += self.origin;
	//	trace = G_Trace( self.centroid, self.mins, self.maxs, goal, NULL, MASK_SOLID, false, "flyclimb" );
		
		


	//	}
   //else
	//	{
   //   goal = self.divedir;
	//	goal.z = height;
	//	}
		
	   


	fly.SetTurnSpeed( 10.0f );

	fly.SetGoalPoint( goal );
	
	last_check_height = self.origin.z;

	if ( speed )
		fly.SetSpeed( speed );
	}

BehaviorReturnCode_t	FlyClimb::Evaluate
	(
	Actor &self
	)

	{

	if ( self.origin.z >= height )
      {
		return BEHAVIOR_SUCCESS;
      }

	if ( next_height_check < level.time )
		{
		if ( self.origin.z < ( last_check_height + 25.0f ) )
			return BEHAVIOR_SUCCESS;

		next_height_check = level.time + 2.0f;
		last_check_height = self.origin.z;
		}

	if ( self.movementSubsystem->getLastMove() == STEPMOVE_OK )
		fly.SetGoalPoint( goal );

	fly.Evaluate( self );

	return BEHAVIOR_EVALUATING;
	}

void FlyClimb::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}

/****************************************************************************

  FlySplinePath Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, FlySplinePath, NULL )
	{
		{ &EV_Behavior_Args,	&FlySplinePath::SetArgs },
		{ NULL, NULL }
	};

FlySplinePath::FlySplinePath()
	{
	ent = NULL;
	clamp = true;
	ignoreAngles = false;
	splineAngles = true;	
	havePath = false;
	startTime = 0.0f;
	}

void FlySplinePath::SetArgs
	(
	Event *ev
	)

	{
   ent          = ev->GetEntity( 1 );
   ignoreAngles = ev->GetBoolean( 2 );
	splineAngles = ev->GetBoolean( 3 );
	clamp        = ev->GetBoolean( 4 );	
	}

void FlySplinePath::CreatePath
	(
	SplinePath *path,
	splinetype_t type
	)

	{
	
	SplinePath	*node;
   
	splinePath.Clear();
	splinePath.SetType( type );

	node = path;
	while( node != NULL )
		{
      splinePath.AppendControlPoint( node->origin, node->angles, node->speed );
		node = node->GetNext();

		if ( node == path )
			{
			break;
			}
		}
	
	}
void FlySplinePath::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlySplinePath::Begin
	(
	Actor &self
	)

	{
	
	if ( ent )
		havePath = true;
	else
		return;

	if ( ent->isSubclassOf( SplinePath ) )
		{

		SplinePath* path;
      
		path = (SplinePath*)(Entity*)ent;
		
		if ( clamp )			
			CreatePath( path, SPLINE_CLAMP );
		else
			CreatePath( path, SPLINE_LOOP );
		
		currentNode = path;
      
		if (currentNode->thread != "" )
			{
			if ( !ExecuteThread( currentNode->thread ) )
				{
				gi.Error( ERR_DROP, "FlySplinePath could not run thread '%s' from info_splinepath '%s'\n", 
					currentNode->thread.c_str(), currentNode->targetname.c_str() );
				}
			}
		
		if ( currentNode->triggertarget != "" )
			{
			Entity	*ent;
			Event		*event;

			ent = NULL;
			do
				{
				ent = G_FindTarget( ent, currentNode->triggertarget.c_str() );
				if ( !ent )
					{
					break;
					}
		   	event = new Event( EV_Activate );
				
				Actor* actorPtr = &self;
				Entity* entPtr = (Entity*)actorPtr;
				event->AddEntity( entPtr );
				ent->PostEvent( event, 0.0f );
				}
			while ( 1 );
			}
		
		}
   
	startTime = level.time + self.currentSplineTime;
	
	
	}

BehaviorReturnCode_t	FlySplinePath::Evaluate
	(
	Actor &self
	)

	{
   
	Vector goal;
	Vector dir;
	Vector angles;
	
	if(!havePath)
		return BEHAVIOR_SUCCESS;

	
	goal = splinePath.Eval( (level.time - startTime) );		

	if ( goal == oldGoal )
		{
		self.currentSplineTime = 0;
		return BEHAVIOR_SUCCESS;
		}
		

	oldGoal = goal;
	
	dir = goal - self.origin;
   angles = dir.toAngles();

	self.setOrigin(goal);
	self.setAngles(angles);

	
	return BEHAVIOR_EVALUATING;

	
	}

void FlySplinePath::End
	(
	Actor &self
	)

	{
   self.currentSplineTime = level.time - startTime;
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

  Vertical Takeoff Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, VerticalTakeOff, NULL )
	{
		{ &EV_Behavior_Args, &VerticalTakeOff::SetArgs },
		{ NULL, NULL }
	};

VerticalTakeOff::VerticalTakeOff()
	{
	anim = "fly";
	speed = 0;
	height = 0;
	}

void VerticalTakeOff::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );
	speed = ev->GetFloat( 2 );
	height = ev->GetFloat( 3 );
	}

void VerticalTakeOff::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void VerticalTakeOff::Begin
	(
	Actor &self
	)

	{
	if ( anim.length() )
      {
		self.SetAnim( anim );
      }
	
	self.velocity.x = 0;
	self.velocity.y = 0;
	self.velocity.z = speed;
	
	}

BehaviorReturnCode_t	VerticalTakeOff::Evaluate
	(
	Actor &self
	)

	{
	self.angles[PITCH] = 0.0f;
	self.angles[ROLL]  = 0.0f;

	self.setAngles( self.angles );

	self.velocity.z += 400.0f * level.frametime;

	if ( self.velocity.z > 200.0f )
      {
		self.velocity.z = 200.0f;
      }

	if( self.origin.z >= height )
		return BEHAVIOR_SUCCESS;
	else
		return BEHAVIOR_EVALUATING;
	}

void VerticalTakeOff::End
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
/****************************************************************************

  Wander Class Definition

****************************************************************************/


