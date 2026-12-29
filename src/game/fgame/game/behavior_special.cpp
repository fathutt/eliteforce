// GAME-03: Decomposed from behavior.cpp (teleport, ghost, levitate and helicopter behaviors)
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
#include "behavior_special.h"
#include "actor.h"
#include "doors.h"
#include "object.h"
#include "explosion.h"
#include "weaputils.h"
#include "player.h"

#define TELEPORT_BEHIND   0
#define TELEPORT_TOLEFT   1
#define TELEPORT_TORIGHT  2
#define TELEPORT_INFRONT  3
#define TELEPORT_NUMBER_OF_POSITIONS  4

CLASS_DECLARATION( Behavior, Teleport, NULL )
	{
		{ NULL, NULL }
	};


void Teleport::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void Teleport::Begin
	(
	Actor &
	)

	{

	}

qboolean	Teleport::TestPosition
	(
	Actor &self,
	int test_pos,
	Vector &good_position,
	qboolean	use_enemy_dir
	)
	{
	Vector test_position;
	Vector enemy_angles;
	Vector enemy_forward;
	Vector enemy_left;
	trace_t trace;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	// Get the position to test

	if ( use_enemy_dir )
		{
		// Get the enemy direction info

		enemy_angles = currentEnemy->angles;
		enemy_angles.AngleVectors( &enemy_forward, &enemy_left );

		test_position = currentEnemy->origin;

		if ( test_pos == TELEPORT_BEHIND )
			test_position -= enemy_forward * 135.0f;
		else if ( test_pos == TELEPORT_INFRONT )
			test_position += enemy_forward * 135.0f;
		else if ( test_pos == TELEPORT_TOLEFT )
			test_position += enemy_left * 135.0f;
		else
			test_position -= enemy_left * 135.0f;
		}
	else
		{
		test_position = currentEnemy->origin;

		if ( test_pos == TELEPORT_BEHIND )
			test_position += Vector(-110, 0, 0);
		else if ( test_pos == TELEPORT_INFRONT )
			test_position += Vector(110, 0, 0);
		else if ( test_pos == TELEPORT_TOLEFT )
			test_position += Vector(0, -110, 0);
		else
			test_position += Vector(0, 110, 0);
		}

	test_position += Vector(0, 0, 64);

	// Test to see if we can fit at the new position

	trace = G_Trace( test_position, self.mins, self.maxs, test_position - Vector( "0 0 1000" ), &self, self.edict->clipmask, false, "Teleport::TestPosition" );

	if ( trace.allsolid || trace.startsolid )
	//if ( trace.allsolid )
		return false;

	// Make sure we can see the enemy from this position

	if ( !self.IsEntityAlive( currentEnemy ) || !self.sensoryPerception->CanSeeEntity( Vector( trace.endpos ), currentEnemy , true , true ) )			
			return false;
	
	
	// This is a good position

	good_position = trace.endpos;
	return true;
	}

BehaviorReturnCode_t	Teleport::Evaluate
	(
	Actor &self
	)

	{
	int current_position;
	float random_number;
	Vector teleport_position;
	qboolean teleport_position_found;
	Vector new_position;
	int i;
	Vector dir;
	Vector angles;


	// Make sure we stll have an enemy to teleport near

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	// Default the teleport position to where we are now

	teleport_position = self.origin;
	teleport_position_found = false;

	// Determine which position to try first

	random_number = G_Random();

	if ( random_number < .5f )
		current_position = TELEPORT_BEHIND;
	else if ( random_number < .7f )
		current_position = TELEPORT_TOLEFT;
	else if ( random_number < .9f )
		current_position = TELEPORT_TORIGHT;
	else
		current_position = TELEPORT_INFRONT;

	// Try positions

	for( i = 0 ; i < TELEPORT_NUMBER_OF_POSITIONS ; i++ )
		{
		// Test this position

		if ( TestPosition( self, current_position, new_position, true ) )
			{
			teleport_position = new_position;
			teleport_position_found = true;
			break;
			}

		// Try the next position

		current_position++;

		if ( current_position >= TELEPORT_NUMBER_OF_POSITIONS )
			current_position = 0;
		}

	if ( !teleport_position_found )
		{
		// Try again with not using the enemies angles

		if ( current_position >= TELEPORT_NUMBER_OF_POSITIONS )
			current_position = 0;

		for( i = 0 ; i < TELEPORT_NUMBER_OF_POSITIONS ; i++ )
			{
			// Test this position

			if ( TestPosition( self, current_position, new_position, false ) )
				{
				teleport_position = new_position;
				teleport_position_found = true;
				break;
				}

			// Try the next position

			current_position++;

			if ( current_position >= TELEPORT_NUMBER_OF_POSITIONS )
				current_position = 0;
			}
		}

	// Do teleport stuff

	if ( teleport_position_found )
		{
		self.setOrigin( teleport_position );
		self.NoLerpThisFrame();

		dir = currentEnemy->origin - teleport_position;
		angles = dir.toAngles();

		angles[ROLL] = 0;
		angles[PITCH] = 0;

		self.setAngles( angles );
		}

	return BEHAVIOR_SUCCESS;
	}

void Teleport::End
	(
	Actor &
	)

	{
	}

/****************************************************************************

  TeleportToPlayer Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, TeleportToPlayer, NULL )
	{
		{ NULL, NULL }
	};


void TeleportToPlayer::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void TeleportToPlayer::Begin
	(
	Actor &
	)

	{

	}

qboolean	TeleportToPlayer::TestPosition
	(
	Actor &self,
	int,
	Vector &good_position,
	Entity* player,
	qboolean	use_player_dir
	)
	{
	Vector test_position;
	Vector player_angles;
	Vector player_forward;
	Vector player_left;
	trace_t trace;


	// Get the position to test
	test_position = player->origin;
	
	if ( use_player_dir )
		{
		// Get the player direction info

		player_angles = player->angles;
		player_angles.AngleVectors( &player_forward, &player_left );
		
		// Check Behind the Player
		test_position -= player_forward * 75.0f;
		}
	else
		{
		
		// Check Behind the Player
		test_position += Vector(-60, 0, 0);
		}

	// Final Tweaking
	test_position += Vector(0, 0, 64);

	// Test to see if we can fit at the new position

	trace = G_Trace( test_position, self.mins, self.maxs, test_position - Vector( "0 0 250" ), &self, self.edict->clipmask, false, "Teleport::TestPosition" );

	if ( trace.allsolid || trace.startsolid )
		return false;

   if ( trace.fraction == 1.0 )
      return false;

	// Make sure we can see the Player from this position
   
	if ( !self.IsEntityAlive( player ) || !self.sensoryPerception->CanSeeEntity( Vector( trace.endpos ), player , true , true ) )
			return false;


	// This is a good position

	good_position = trace.endpos;
	return true;
	}

BehaviorReturnCode_t	TeleportToPlayer::Evaluate
	(
	Actor &self
	)

	{
	int current_position;
	Vector teleport_position;
	qboolean teleport_position_found;
	Vector new_position;
	int i;
	Vector dir;
	Vector angles;
	
	Player *player = NULL;
	Player *temp_player = NULL;
	// Make sure the player is alive and well
	for(i = 0; i < game.maxclients; i++)
		{
		player = GetPlayer(i);		
		
		// don't target while player is not in the game or he's in notarget
		if ( temp_player && !( temp_player->flags & FL_NOTARGET ) )
			{
			player = temp_player;
			break;
			}
		}

	if ( !player )
		return BEHAVIOR_SUCCESS;
	
	// Default the teleport position to where we are now

	teleport_position = self.origin;
	teleport_position_found = false;

	// Always teleport BEHIND the player - - we don't want him to see us pop in.
	current_position = TELEPORT_BEHIND;

	// Test this position
	if ( TestPosition( self, current_position, new_position, player, true ) )
		{
		teleport_position = new_position;
		teleport_position_found = true;
		}
	else
		{
			if ( TestPosition( self, current_position, new_position, player, false ) )
				{
				teleport_position = new_position;
				teleport_position_found = true;
				}
		}

	// Do teleport stuff
	if ( teleport_position_found )
		{
		self.setOrigin( teleport_position );
		self.NoLerpThisFrame();

		dir = player->origin - teleport_position;
		angles = dir.toAngles();

		angles[ROLL] = 0.0f;
		angles[PITCH] = 0.0f;

		self.setAngles( angles );
		}

	return BEHAVIOR_SUCCESS;
	}

void TeleportToPlayer::End
	(
	Actor &
	)

	{
	}

/****************************************************************************

  TeleportToPosition Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, TeleportToPosition, NULL )
	{
		{ &EV_Behavior_Args,			&TeleportToPosition::SetArgs },
		{ NULL, NULL }
	};

void TeleportToPosition::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void TeleportToPosition::SetArgs
	(
	Event *ev
	)

	{
	teleport_position_name = ev->GetString( 1 );
	number_of_teleport_positions = ev->GetInteger( 2 );
	}

void TeleportToPosition::Begin
	(
	Actor &
	)

	{
	}

BehaviorReturnCode_t	TeleportToPosition::Evaluate
	(
	Actor &self
	)

	{
	Vector dir;
	Vector angles;
	trace_t trace;
	str pathnode_name;
	PathNode *goal;
	Vector teleport_position;
	Vector attack_position;
	float half_height;
	//Entity *effect;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();


	// Get the pathnode name to teleport to

	pathnode_name = teleport_position_name;
	pathnode_name += (int)G_Random( (float)number_of_teleport_positions ) + 1 ;

	// Find the path node

	goal = thePathManager.FindNode( pathnode_name );

	if ( !goal )
		{
		gi.WDPrintf( "Can't find position %s\n", pathnode_name.c_str() );
		return BEHAVIOR_SUCCESS;
		}

	// Set the teleport position

	teleport_position = goal->origin;

	// Kill anything at this position

	half_height = self.maxs.z / 2.0f;
	attack_position = teleport_position;
	attack_position.z += half_height;

	MeleeAttack( attack_position, attack_position, 10000.0f, &self, MOD_TELEFRAG, self.maxs.x, -half_height, half_height, 0 );

	// Test to see if we can fit at the new position

	trace = G_Trace( teleport_position + Vector( "0 0 64" ), self.mins, self.maxs, teleport_position - Vector( "0 0 128" ), &self, MASK_PATHSOLID, false, "TeleportToPosition" );
	//trace = G_Trace( teleport_position, self.mins, self.maxs, teleport_position, &self, MASK_PATHSOLID, false, "TeleportToPosition" );

	if ( trace.allsolid )
		{
		gi.WDPrintf( "Failed to teleport to %s\n", goal->targetname.c_str() );
		return BEHAVIOR_SUCCESS;
		}

	teleport_position = trace.endpos;

	// Do teleport stuff

   /*
	// Spawn in teleport effect at old positiond

	effect = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
	effect->setModel( "fx_teleport3.tik" );
	effect->setOrigin( self.origin );
	effect->setScale( 2.0f );
	effect->setSolidType( SOLID_NOT );
	effect->animate->RandomAnimate( "idle", EV_Remove );
	//effect->Sound( "snd_teleport" );
   */

	// Set new position

	self.setOrigin( teleport_position );

	// Spawn in teleport effect at new position
   /*
	effect = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
	effect->setModel( "fx_teleport3.tik" );
	effect->setOrigin( self.origin );
	effect->setScale( 2.0f );
	effect->setSolidType( SOLID_NOT );
	effect->animate->RandomAnimate( "idle", EV_Remove );
	//effect->Sound( "snd_teleport" );
   */

	self.NoLerpThisFrame();

	if ( currentEnemy )
		{
		dir = currentEnemy->origin - teleport_position;
		angles = dir.toAngles();

		angles[ROLL] = 0.0f;
		angles[PITCH] = 0.0f;

		self.setAngles( angles );
		}

	return BEHAVIOR_SUCCESS;
	}

void TeleportToPosition::End
	(
	Actor &
	)

	{
	}

Vector ChooseRandomDirection
   (
   Actor &self,
   const Vector &previousdir,
   float *time,
   int disallowcontentsmask,
   qboolean usepitch
   )
   {
   //static float x[ 9 ] = { 0, 22, -22, 45, -45, 0, 22, -22, 45 };
	static float x[ 5 ] = { 0, 22, -22, 0, 22 };
   Vector dir;
   Vector ang;
   Vector bestdir;
   Vector newdir;
   Vector step;
	Vector endpos;
	Vector groundend;
   float bestfraction;
   trace_t trace;
	trace_t groundtrace;
   int i;
   int k;
   int t;
   int u;
   int contents;
   Vector centroid;
	float random_yaw;
	float movespeed;

	//if ( self.movespeed != 1 )
	if ( self.movementSubsystem->getMoveSpeed() != 1.0f )
		movespeed = self.movementSubsystem->getMoveSpeed();
	else
		movespeed = 100.0f;

   centroid = self.centroid - self.origin;

	step = Vector( 0.0f, 0.0f, STEPSIZE );
   bestfraction = -1.0f;
   bestdir = self.origin;

	random_yaw = G_Random( 360.0f );

   for( i = 0; i <= 8; i++ )
      {
      t = (int)random_yaw + ( i * 45 );

      ang.y = self.angles.y + (float)t;

      if ( usepitch )
         {
         u = ( int )G_Random( 5.0f );

         //for( k = 0; k < 5; k++ )
			for( k = 0; k < 3; k++ )
            {
            ang.x = x[ k + u ];
            ang.AngleVectors( &dir, NULL, NULL );

            dir *= movespeed * (*time);
            dir += self.origin;
            trace = G_Trace( self.origin, self.mins, self.maxs, dir, &self, self.edict->clipmask, false, "ChooseRandomDirection 1" );

            if ( !trace.startsolid && !trace.allsolid )
               {
               newdir = Vector( trace.endpos );

					if ( disallowcontentsmask )
						{
						contents = gi.pointcontents( ( newdir + centroid ), 0 );

						if ( contents & disallowcontentsmask )
							continue;
						}

               if (
                     ( trace.fraction > bestfraction ) &&
                     ( newdir != bestdir ) &&
                     ( newdir != previousdir )
                  )
                  {
                  bestdir = newdir;
                  bestfraction = trace.fraction;

						if ( bestfraction > .9f )
							{
							*time *= bestfraction;

							return bestdir;
							}
                  }
               }
            }
         }
      else
         {
         ang.x = 0.0f;
         ang.AngleVectors( &dir, NULL, NULL );

			endpos = self.origin + ( dir * movespeed * (*time) ) + step;

         trace = G_Trace( self.origin + step, self.mins, self.maxs, endpos, &self, self.edict->clipmask, false, "ChooseRandomDirection 2" );

         if ( !trace.startsolid && !trace.allsolid )
            {
            newdir = Vector( trace.endpos );

            if ( disallowcontentsmask )
               {
               contents = gi.pointcontents( ( newdir + centroid ), 0 );

					if ( contents & disallowcontentsmask )
						continue;
					}

            if (
                  ( trace.fraction > bestfraction ) &&
                  ( newdir != bestdir ) &&
                  ( newdir != previousdir )
               )
               {
					groundend = endpos - ( step * 2.0f );

					groundtrace = G_Trace( endpos, self.mins, self.maxs, groundend, &self, self.edict->clipmask, false, "Chase::ChooseRandomDirection 3" );

					if ( groundtrace.fraction == 1.0f )
						trace.fraction /= 2.0f;

					if ( trace.fraction > bestfraction )
						{
						bestdir = newdir;
						bestfraction = trace.fraction;

						if ( bestfraction > .9f )
							{
							*time *= bestfraction;

							return bestdir;
							}
						}
               }
            }
         }
      }

   if ( bestfraction > 0.0f )
      {
      *time *= bestfraction;
      }
   else
      {
      *time = 0.0f;
      }

   return bestdir;
   }


//
// WayPoint Stuff
//
/****************************************************************************

  GotoWayPoint Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, GotoWayPoint, NULL )
	{
		{ &EV_Behavior_Args,			       &GotoWayPoint::SetArgs          },
		{ NULL, NULL }
	};

void GotoWayPoint::SetArgs
	(
	Event *ev
	)

	{
	path_name = ev->GetString( 1 );
	anim = ev->GetString( 2 );
	current_waypoint_name = path_name;
	current_waypoint = NULL;
	}

void GotoWayPoint::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nchase:\n" );
   chase.ShowInfo( self );
	}

void GotoWayPoint::Begin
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
		self.SetAnim( anim );
      }

	chase.Begin( self );	

	next_think_time = 0.0f;
	}

BehaviorReturnCode_t	GotoWayPoint::Evaluate
	(
	Actor &self
	)

	{
	//First Check if we are at a way point;
	Vector dest;
	Vector check;
	
	if (!current_waypoint)
		{
		current_waypoint = GetWayPoint( current_waypoint_name );
		if (!current_waypoint)
			return BEHAVIOR_SUCCESS;
		}
	
	dest = current_waypoint->origin;
	check = dest - self.origin;

	// Check if we're close enough
	if ( check.length() < 10.0f )
		{
		// Run Our Thread
		str waypointThread;
		waypointThread = current_waypoint->GetThread();

		if (waypointThread.length() )
			self.RunThread( waypointThread );

      // See if we have another point to go to
		if ( current_waypoint->target.length() == 0 )
			{
			return BEHAVIOR_SUCCESS;
			}

		// Check for new anim
		anim = "";
		anim = current_waypoint->GetActorAnim();
		
		if ( anim.length() )
			self.SetAnim( anim );			
		
		// Go To the Next Point
		current_waypoint_name = current_waypoint->target;
		current_waypoint = GetWayPoint( current_waypoint_name );		

		if (!current_waypoint)
			return BEHAVIOR_SUCCESS;

		dest = current_waypoint->origin;

		//Clear out anim strings
		anim = "";		
	
			
		}

	float radius=96.0f;
	chase.SetGoal( current_waypoint->origin, radius, self );
	chase.Evaluate(self);
   return BEHAVIOR_EVALUATING;
	}

void GotoWayPoint::End
	(
	Actor &self
	)

	{
	chase.End( self );		
	}

WayPointNode* GotoWayPoint::GetWayPoint
   (
	const str &waypoint_name
	)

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

		if( ent_in_range->isSubclassOf( WayPointNode ) )
			{
			if (!Q_stricmp(ent_in_range->targetname.c_str() , waypoint_name.c_str() ))
				{
				return (WayPointNode*)ent_in_range;
				}
			}
		}
	
	return NULL;
	}

