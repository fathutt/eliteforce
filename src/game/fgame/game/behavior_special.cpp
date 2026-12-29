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
	Actor &self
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
	Actor &self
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
	Actor &self
	)

	{

	}

qboolean	TeleportToPlayer::TestPosition
	(
	Actor &self,
	int test_pos,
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
	Actor &self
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
	Actor &self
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
	Actor &self
	)

	{
	}

/****************************************************************************

  GhostAttack Class Definition

****************************************************************************/

#define GHOST_ATTACK_START  0
#define GHOST_ATTACK_END    1

#define GHOST_ATTACK_SPEED  350.0f

CLASS_DECLARATION( Behavior, GhostAttack, NULL )
	{
		{ &EV_Behavior_Args,			&GhostAttack::SetArgs },
		{ NULL, NULL }
	};

void GhostAttack::SetArgs
	(
	Event *ev
	)

	{
	real_attack = ev->GetBoolean( 1 );
	}


void GhostAttack::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void GhostAttack::Begin
	(
	Actor &self
	)

	{
	mode = GHOST_ATTACK_START;

	fly.Begin( self );
	fly.SetTurnSpeed( 25.0f );
	fly.SetRandomAllowed( false );
	fly.SetSpeed( GHOST_ATTACK_SPEED );

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();

	if ( currentEnemy )
		attack_position = currentEnemy->centroid;	
	else
		attack_position = self.origin;

	if ( !real_attack )
		{
		attack_position[0] += G_CRandom( 300.0f );
		attack_position[1] += G_CRandom( 300.0f );
		attack_position[2] += G_Random( 100.0f );
		}

	fly.SetGoalPoint( attack_position );

	attack_dir = attack_position - self.origin;

	if ( attack_dir == vec_zero )
		attack_dir = Vector(1, 1, 0);

	attack_dir.normalize();

	self.Sound( "snd_fadein", CHAN_VOICE );
	}

BehaviorReturnCode_t	GhostAttack::Evaluate
	(
	Actor &self
	)

	{
	Vector dir;
	float dist;
	float zdist;
	Vector new_pos;
	float new_alpha;
	float light_radius;
	float r, g, b;
	qboolean success;
	Vector start;
	Vector end;
	Event *event;


	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( mode == GHOST_ATTACK_START )
		{
		// Move closer to the enemy

		fly.Evaluate( self );

		// Get the new distance info

		dir = attack_position - self.origin;

		dist = dir.length();

		zdist = dir.z;

		if ( zdist < 0.0f )
			zdist = -zdist;

		dir.z = 0.0f;

		// If we are close enough change to shootable_only

		if ( real_attack && ( dist < 200.0f ) )
			{
			// Attackable now

			self.setSolidType( SOLID_BBOX );
			self.setContents( CONTENTS_SHOOTABLE_ONLY );

			event = new Event( EV_Actor_SetTargetable );
			event->AddInteger( 1 );
			self.ProcessEvent( event );
			}

		// If we are close enough damage enemy and goto end mode

		start = self.origin;
		end   = self.origin + ( attack_dir * 1.0f );

		if ( real_attack )
			{
			success = MeleeAttack( start, end, 7.5f, &self, MOD_LIFEDRAIN, 32.0f, 0.0f, 64.0f, 0.0f );
			self.AddStateFlag( STATE_FLAG_MELEE_HIT );
			}
		else
			success = false;

		if ( success || ( dist <= GHOST_ATTACK_SPEED / 40.0f ) )
			{
			// Attack mode is done go to retreat mode

			if ( self.attack_blocked && ( self.attack_blocked_time == level.time ) )
				{
				Vector retreat_angles;

				dir = attack_dir * -1.0f;

				retreat_angles = dir.toAngles();
				retreat_angles[YAW] += G_CRandom( 45.0f );
				retreat_angles[PITCH] += G_CRandom( 30.0f );
				retreat_angles.AngleVectors( &dir );

				dir *= 500.0f;

				self.setAngles( retreat_angles );
				}
			else
				{
				dir = attack_dir;

				dir.z = 0.0f;
				dir.normalize();
				dir *= 1000.0f;
				dir.z = 300.0f;
				}

			retreat_position = self.origin + dir;

			fly.SetGoalPoint( retreat_position );

			mode = GHOST_ATTACK_END;
			}

		// Fade in depending on how close we are to attack position

		if ( dist > 400.0f )
			new_alpha = 0.0f;
		else
			new_alpha = ( 400.0f - dist ) / 400.0f;

		if ( new_alpha > 0.4f )
			new_alpha = 0.4f;

		r = new_alpha / 0.4f;
		g = new_alpha / 0.4f;
		b = new_alpha / 0.4f;

		light_radius = 0.0f;

		G_SetConstantLight( &self.edict->s.constantLight, &r, &g, &b, &light_radius );

		self.setAlpha( new_alpha );
		}
	else
		{
		// Move away from enemy

		fly.Evaluate( self );

		// Get the new distance info

		dir = attack_position - self.origin;
		dist = dir.length();

		if ( real_attack && ( dist > 200.0f ) )
			{
			// Not attackable again

			self.setSolidType( SOLID_NOT );
			self.setContents( 0 );

			event = new Event( EV_Actor_SetTargetable );
			event->AddInteger( 0 );
			self.ProcessEvent( event );
			}

		// Fade out depending on how far we are from the attack position

		if ( dist > 400.0f )
			new_alpha = 0.0f;
		else
			new_alpha = ( 400.0f - dist ) / 400.0f;

		if ( new_alpha > 0.4f )
			new_alpha = 0.4f;

		r = new_alpha / 0.4f;
		g = new_alpha / 0.4f;
		b = new_alpha / 0.4f;

		light_radius = 0.0f;

		G_SetConstantLight( &self.edict->s.constantLight, &r, &g, &b, &light_radius );

		self.setAlpha( new_alpha );

		// See if we are far enough to be done

		if ( new_alpha == 0.0f )
			return BEHAVIOR_SUCCESS;
		}
	return BEHAVIOR_EVALUATING;
	}

void GhostAttack::End
	(
	Actor &self
	)

	{
	// Make sure we can't be shot any more

	self.setSolidType( SOLID_NOT );
	self.setContents( 0 );

	fly.End( self );
	}

/****************************************************************************

  Levitate Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, Levitate, NULL )
	{
		{ &EV_Behavior_Args,			&Levitate::SetArgs },
		{ NULL, NULL }
	};

void Levitate::SetArgs
	(
	Event *ev
	)

	{
	distance = ev->GetFloat( 1 );
	speed = ev->GetFloat( 2 );
	}


void Levitate::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void Levitate::Begin
	(
	Actor &self
	)

	{
	final_z = self.origin.z + distance;
	}

BehaviorReturnCode_t	Levitate::Evaluate
	(
	Actor &self
	)

	{
	trace_t trace;
	Vector start;
	Vector end;


	start = self.origin;
	end   = self.origin;

	if ( final_z < self.origin.z )
		{
		end.z -= speed;

		if ( end.z < final_z )
			end.z = final_z;
		}
	else
		{
		end.z += speed;

		if ( end.z > final_z )
			end.z = final_z;
		}

	trace = G_Trace( start, self.mins, self.maxs, end, &self, self.edict->clipmask, false, "Levitate" );

	if ( trace.fraction != 1.0 )
		return BEHAVIOR_SUCCESS;

	if ( end.z == final_z )
		return BEHAVIOR_SUCCESS;

	self.setOrigin( trace.endpos );

	return BEHAVIOR_EVALUATING;
	}

void Levitate::End
	(
	Actor &self
	)

	{
	}

/****************************************************************************
*****************************************************************************

  Utility functions

*****************************************************************************
****************************************************************************/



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

/****************************************************************************

  FlyCircleAroundWaypoint Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, FlyCircleAroundWaypoint, NULL )
	{
		{ &EV_Behavior_Args,			&FlyCircleAroundWaypoint::SetArgs },
		{ NULL, NULL }
	};

FlyCircleAroundWaypoint::FlyCircleAroundWaypoint()
	{
	anim = "fly";	
	nearestPlayer = false;
	fly_clockwise = true;
	}

void FlyCircleAroundWaypoint::SetArgs
	(
	Event *ev
	)

	{
   anim = ev->GetString( 1 );
	fly_clockwise = ev->GetBoolean( 2 );
	waypointname = ev->GetString( 3 );
	
   if (ev->NumArgs() > 3 )
		fly.SetSpeed( ev->GetFloat( 4 ) );

   if (ev->NumArgs() > 4 )
		fly.setAdjustYawAndRoll( ev->GetBoolean( 5 ) );
	
	if ( !Q_stricmp(waypointname.c_str() , "player" ) )
		nearestPlayer = true;
	
	}

void FlyCircleAroundWaypoint::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void FlyCircleAroundWaypoint::Begin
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
	}

BehaviorReturnCode_t	FlyCircleAroundWaypoint::Evaluate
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
	WayPointNode *goalNode;
	
	
	goalNode = NULL;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( !self.IsEntityAlive( currentEnemy ) )
      {
      return BEHAVIOR_SUCCESS;
      }

	//if ( self.lastmove == STEPMOVE_OK )
	if ( self.movementSubsystem->getLastMove() == STEPMOVE_OK )
		{
		fly.SetTurnSpeed( 5.0f );
		
		if ( nearestPlayer )
			goalNode = GetWayPointNearestPlayer( self );
		else
			goalNode = GetWayPoint( self );

		if ( !goalNode )
			return BEHAVIOR_SUCCESS;
		
		dir = goalNode->origin - self.origin;
		dir.z = 0;

   	if ( dir.length() > 200.0f ) //radius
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

		goal = self.origin + ( new_dir * 200.0f );

		trace = G_Trace( self.origin, self.mins, self.maxs, goal, &self, self.edict->clipmask, false, "FlyCircle" );

		if ( trace.fraction < 1.0f )
			{
			if ( too_far )
				trace.fraction /= 2.0f;

			new_dir = ( fly_dir * trace.fraction ) + ( dir * ( 1.0f - trace.fraction ) );
			new_dir.normalize();
   		goal = self.origin + ( new_dir * 200.0f );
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

WayPointNode *FlyCircleAroundWaypoint::GetWayPoint( Actor &self )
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
			if (!Q_stricmp(ent_in_range->targetname.c_str() , waypointname.c_str() ))
				{
				return (WayPointNode*)ent_in_range;
				}
			}
		}
	
	return NULL;
	}

WayPointNode *FlyCircleAroundWaypoint::GetWayPointNearestPlayer( Actor &self)
	{
	Vector DistanceFromPlayer;
	float distance;
	Entity* ent_in_range;
	Entity* best_ent;

	gentity_t *ed;
	
	ent_in_range = NULL;
	best_ent = NULL;
	distance = 100000000;
	
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return NULL;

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
			DistanceFromPlayer = ent_in_range->origin - currentEnemy->origin;
			if (DistanceFromPlayer.length() < distance )
				{
				best_ent = ent_in_range;
				distance = DistanceFromPlayer.length();
				}
			}
		}
	
	return (WayPointNode*)best_ent;
	}

void FlyCircleAroundWaypoint::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}

/****************************************************************************

  HelicopterFlyToPoint Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, HelicopterFlyToPoint, NULL )
	{
		{ NULL, NULL }
	};

HelicopterFlyToPoint::HelicopterFlyToPoint()
	{
	turn_speed = 10.0;
	old_turn_speed = turn_speed;
	speed = 480.0;
	random_allowed = true;
	force_goal = false;
	adjustYawAndRoll = true;
	offsetOrigin = false;
	avoidtime = 0;
	old_forward_speed = 0;
	stuck = 0;
	use_temp_goal = false;
	}

void HelicopterFlyToPoint::SetTurnSpeed( float new_turn_speed )
	{
	turn_speed = new_turn_speed;
	}

void HelicopterFlyToPoint::SetGoalPoint( const Vector &goal_point )
	{
	if ( goal_point != goal )
		avoidtime = 0;

	goal = goal_point;
	}

void HelicopterFlyToPoint::SetRandomAllowed( qboolean allowed )
	{
	random_allowed = allowed;
	}

void HelicopterFlyToPoint::SetSpeed( float speed_value )
	{
	speed = speed_value;
	}

void HelicopterFlyToPoint::ForceGoal( void )
	{
	force_goal = true;
	}

void HelicopterFlyToPoint::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void HelicopterFlyToPoint::Begin
	(
	Actor &self
	)

	{
   avoidtime = 0;
	//old_forward_speed = self.forwardspeed;
	old_forward_speed = self.movementSubsystem->getForwardSpeed();
	stuck = 0;
	use_temp_goal = false;
	}

BehaviorReturnCode_t	HelicopterFlyToPoint::Evaluate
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
	
	float x_offset = 0.0f;
	float y_offset = 0.0f;
	//float z_offset = 0.0f;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();


   if (offsetOrigin)
		{
   	x_offset = self.centroid.x - self.origin.x;
   	y_offset = self.centroid.y - self.origin.y;
	   //z_offset = self.centroid.z - self.origin.z;
		
		self.origin.x+=x_offset;
	   self.origin.y+=y_offset;
	   //self.origin.z+=z_offset;
		}

	//if ( self.lastmove != STEPMOVE_OK )
	if ( self.movementSubsystem->getLastMove() != STEPMOVE_OK )
		stuck++;
	else
		stuck = 0;
	
	if ( ( stuck > 1 ) || ( avoidtime <= level.time ) )
      {
		time = G_Random( .3f ) + .3f;

		use_temp_goal = false;

		if ( !force_goal )
			{
			trace = G_Trace( self.origin, self.mins, self.maxs, goal, &self, self.edict->clipmask, false, "FlyToPoint" );
						
			if ( ( trace.fraction < 0.5f ) || ( stuck > 2 ) )
				{
				old_turn_speed = self.movementSubsystem->getTurnSpeed();
			   self.movementSubsystem->setTurnSpeed( 60.0f );
				//self.turnspeed = 60;
				temp_goal = ChooseRandomDirection( self, goal, &time, MASK_WATER, false );
				self.movementSubsystem->setTurnSpeed( old_turn_speed );
				//self.turnspeed = old_turn_speed;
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
		
		//new stuff
		//self.FlightDir = dir;


      ang = dir.toAngles();
		
		if ( ( length > 150.0f ) && random_allowed && !use_temp_goal )
			{
			//ang[YAW]   += G_Random( 20 ) - 5.0;
			//ang[PITCH] += G_Random( 20 ) - 5.0;
			}

		target_angle = ang;

		target_angle[YAW]   = AngleNormalize180( target_angle[YAW] );
		target_angle[PITCH] = AngleNormalize180( target_angle[PITCH] );

		if ( currentEnemy )
			{
			Vector enemyDir;
			enemyDir = currentEnemy->origin - self.origin;
			enemyDir.normalize();
			target_angle[PITCH] = AngleNormalize180(-enemyDir.toPitch());
			if ( target_angle[PITCH] < -40.0f )
				target_angle[PITCH] = -40.0f;

			if ( target_angle[PITCH] > 40.0f )
				target_angle[PITCH] = 40.0f;

			target_angle[YAW] = enemyDir.toYaw();
			target_angle[ROLL] = 0.0f;
			}
      }

	target_angle[YAW]   = AngleNormalize360( target_angle[YAW] );
	target_angle[PITCH] = AngleNormalize360( target_angle[PITCH] );

	if ( (self.angles[YAW] != target_angle[YAW]) || (self.angles[PITCH] != target_angle[PITCH]) )
      {
		self.movementSubsystem->setForwardSpeed( speed * 0.8f );
		//self.forwardspeed = speed * 0.8f;
      }
	else
      {
		self.movementSubsystem->setForwardSpeed( speed );
		//self.forwardspeed = speed;
      }

	old_yaw   = self.angles[YAW];
	old_pitch = self.angles[PITCH];
	
	ang[YAW]   = LerpAngle( self.angles[YAW],   target_angle[YAW],   turn_speed );
	ang[PITCH] = LerpAngle( self.angles[PITCH], target_angle[PITCH], turn_speed );
	ang[ROLL]  = self.angles[ROLL];
	
	/*
	if( adjustYawAndRoll )
		{
	   
		if ( (AngleDelta( ang[YAW], old_yaw ) > 0) && (ang[ROLL] > 315 || ang[ROLL] <= 45) )
			{
			ang[ROLL] += 5;
			}
		else if ( (AngleDelta( ang[YAW], old_yaw ) < 0) && (ang[ROLL] < 45 || ang[ROLL] >= 315) )
			{
			ang[ROLL] -= 5;
			}
		else if ( (AngleDelta( ang[YAW], old_yaw ) == 0 ) )
			{
			if ( ang[ROLL] != 0 )
				{
				
				if ( ang[ROLL] < 5 || ang[ROLL] > 355 )
					{
					ang[ROLL] = 0;
					}
				else
					{
					if ( ang[ROLL] < 180 )
						ang[ROLL] += 5;
					else
						ang[ROLL] -= 5;
					}

				}
			}
		}
   */
	
	if ( adjustYawAndRoll )
		{
		//Vector travelAngleDelta = dir.toAngles();
		float yawDelta = dir[YAW] - self.angles[YAW];

		yawDelta = AngleNormalize360(yawDelta);

		if ( ( yawDelta > 0.0f ) && ( yawDelta <= 180.0f ) )
			{
			ang[ROLL] = self.angles[ROLL] + 2.0f;
			if ( AngleNormalize180(ang[ROLL]) > 30.0f )
				ang[ROLL] = 30.0f;
			}
	
		if ( ( yawDelta >= 180.0f ) && ( yawDelta <= 359.0f ) )
			{
			ang[ROLL] = self.angles[ROLL] - 2.0f;
			if ( AngleNormalize180(ang[ROLL]) < -30.0f )
				ang[ROLL] = -30.0f;
			}

		}
   
	ang[YAW]   = AngleNormalize360( ang[YAW] );
	ang[PITCH] = AngleNormalize360( ang[PITCH] );
	ang[ROLL]  = AngleNormalize360( ang[ROLL] );

	// Don't get stuck if still turning

	if ( ( AngleDelta( ang[YAW], old_yaw ) > .5f ) || ( AngleDelta( ang[YAW], old_yaw ) < -.5f ) ||
		  ( AngleDelta( ang[PITCH], old_pitch ) > .5f ) || ( AngleDelta( ang[PITCH], old_pitch ) < -.5f ) )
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

float HelicopterFlyToPoint::LerpAngle( float old_angle, float new_angle, float lerp_amount )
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

void HelicopterFlyToPoint::End
	(
	Actor &self
	)

	{
	self.movementSubsystem->setForwardSpeed( old_forward_speed );
	//self.FlightDir = vec_zero;
	}

/****************************************************************************

  FlyCircle Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, HelicopterFlyCircle, NULL )
	{
		{ &EV_Behavior_Args,			&HelicopterFlyCircle::SetArgs },
		{ NULL, NULL }
	};

HelicopterFlyCircle::HelicopterFlyCircle()
	{
	anim = "fly";	
	fly_clockwise = true;
	circle_player = false;
	}

void HelicopterFlyCircle::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );

	fly_clockwise = ev->GetBoolean( 2 );

	if (ev->NumArgs() > 2 )
		fly.setAdjustYawAndRoll( false );
		//fly.setAdjustYawAndRoll( ev->GetBoolean( 3 ) );
	
	if (ev->NumArgs() > 3 )
		circle_player = ev->GetBoolean ( 4 );
	else
		circle_player = false;	
	
	if (ev->NumArgs() > 4 )
		fly.SetSpeed( ev->GetFloat( 5 ) );
	}

void HelicopterFlyCircle::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void HelicopterFlyCircle::Begin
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
	}

BehaviorReturnCode_t	HelicopterFlyCircle::Evaluate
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
	
	//Vector or;

	//or = self.currentEnemy->centroid - self.origin;
	//or = or.toAngles();

	//self.angles = or;
	//self.setAngles( or );
	
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( !self.IsEntityAlive( currentEnemy ) && !circle_player )
      {
      return BEHAVIOR_SUCCESS;
      }

	//if ( self.lastmove == STEPMOVE_OK )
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
			dir.z = 0;

			//if ( dir.length() > (self.origin.z - player->centroid.z) / .5 )
			if ( dir.length() > 600.0f )
				{
				too_far = true;
				}

			}
		else
			{
			dir = currentEnemy->centroid - self.origin;
			dir.z = 0;

			if ( dir.length() > ( ( self.origin.z - currentEnemy->centroid.z) / 2.0f ) )
				{
				too_far = true;
				}

			}

		angle = dir.toAngles();

		angle.AngleVectors( NULL, &left, NULL );
		
		Vector newAngles = self.angles;
		if ( fly_clockwise )
			{
			fly_dir = left;

			newAngles[ROLL] -= 5.0f;
			if ( AngleNormalize180(newAngles[ROLL]) < -30.0f )
				newAngles[ROLL] = -30.0f;
			
			}			
		else
			{
			fly_dir = left * -1.0f;
			newAngles[ROLL] += 5.0f;
			if ( AngleNormalize180(newAngles[ROLL]) > 30.0f )
				newAngles[ROLL] = 30.0f;

			}
			
		self.setAngles(newAngles);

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

		goal = self.origin + ( new_dir * 200.0f );

		trace = G_Trace( self.origin, self.mins, self.maxs, goal, &self, self.edict->clipmask, false, "FlyCircle" );

		if ( trace.fraction < 1.0f )
			{
			if ( too_far )
				trace.fraction /= 2.0f;

			new_dir = ( fly_dir * trace.fraction ) + ( dir * ( 1.0f - trace.fraction ) );
			new_dir.normalize();

			goal = self.origin + ( new_dir * 200.0f );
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

void HelicopterFlyCircle::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}


/****************************************************************************

  HelicopterStrafeAttack Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, HelicopterStrafeAttack, NULL )
	{
		{ &EV_Behavior_Args,			&HelicopterStrafeAttack::SetArgs },
		{ NULL, NULL }
	};

HelicopterStrafeAttack::HelicopterStrafeAttack()
	{
	anim = "fly";
	turnTime = 5;
	setUpLerp = false;
	completedLerp = false;

	lerpStart = 0.0f;
	lerpEnd = 0.0f;

	startYaw = 0.0f;
	endYaw = 0.0f;
	}

void HelicopterStrafeAttack::SetArgs
	(
	Event *ev
	)

	{
	anim = ev->GetString( 1 );
	}

void HelicopterStrafeAttack::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void HelicopterStrafeAttack::Begin
	(
	Actor &self
	)

	{
   self.SetAnim(anim);

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	//First we find the waypoint closest to the player
	//These waypoints should be pointed along the axis
	//that we want the helicopter to strafe
	WayPointNode *wp = GetWayPointNearestPlayer(self);
	
	str tName = wp->Target();
	WayPointNode *target = GetWayPoint(self , tName );

	//Set up goal location
	//goal = target->origin;
	goal = wp->origin;
	goal.z = self.origin.z;
	
	//We need the cross product
	Vector wpForward;
	Vector wpUp;
	Vector cross;

   wpForward = target->origin - wp->origin;
	wpForward.normalize();
	

	wpUp.x = 0;
	wpUp.y = 0;
	wpUp.z = 1;
	
	CrossProduct(wpForward, wpUp, cross );

	
	
	//wpOrigin.AngleVectors(NULL,&left,NULL);

	//Get the vector from the player to the actor
	Vector playerToActor;
	playerToActor = self.origin - currentEnemy->origin;


	//Normalize the vectors
	playerToActor.normalize();
	cross.normalize();

	//Now we get the Dot product to see if towardPlayer
	float dot;
	dot = DotProduct(cross,playerToActor);
	

	//Now we get our actual direction Vector;	
	if ( dot > 0.0f )
		dir = cross * -1.0f;
	else
		dir = cross;

	
	//Now set our angles appropriately
	targetAngles = self.angles;
	targetAngles[YAW] = dir.toYaw();
	
	startYaw = AngleNormalize360(self.angles[YAW]);
	endYaw = AngleNormalize360(targetAngles[YAW]);
	
	if ( ( endYaw == 0.0f ) && ( startYaw > 180.0f ) )
		endYaw = 360.0f;

	}

BehaviorReturnCode_t	HelicopterStrafeAttack::Evaluate
	(
	Actor &self
	)

	{
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;
	
	if ( !setUpLerp )
		{
		lerpStart = level.time;
		lerpEnd = lerpStart + turnTime;
		setUpLerp = true;
		}
	
	if ( !completedLerp )
		LerpToNewAngle( self );


	//Get our travel destination
	Vector travelDir;
	travelDir = goal - self.origin;

	//Check if we are at our destination
	float length = travelDir.length();
	
	if ( length < 25.0f ) //We're close enough
		return BEHAVIOR_SUCCESS;
	
	travelDir.normalize();
	//self.FlightDir = travelDir;
	self.movementSubsystem->setForwardSpeed( 300.0f );
		

	return BEHAVIOR_EVALUATING;
	}

WayPointNode *HelicopterStrafeAttack::GetWayPointNearestPlayer( Actor &self)
	{
	Vector DistanceFromPlayer;
	float distance;
	Entity* ent_in_range;
	Entity* best_ent;

	gentity_t *ed;
	
	ent_in_range = NULL;
	best_ent = NULL;
	distance = 100000000;
	
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return NULL;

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
			DistanceFromPlayer = ent_in_range->origin - currentEnemy->origin;
			if (DistanceFromPlayer.length() < distance )
				{
				best_ent = ent_in_range;
				distance = DistanceFromPlayer.length();
				}
			}
		}
	
	return (WayPointNode*)best_ent;
	}

WayPointNode *HelicopterStrafeAttack::GetWayPoint( Actor &self , const str &name )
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
			if (!Q_stricmp(ent_in_range->targetname.c_str() , name.c_str() ))
				{
				return (WayPointNode*)ent_in_range;
				}
			}
		}
	
	return NULL;
	}

void HelicopterStrafeAttack::LerpToNewAngle( Actor &self )
	{
	Vector ang;
	float newYaw;

	ang = self.angles;
	
	newYaw = ( endYaw - startYaw ) / ( lerpEnd - lerpStart );
	newYaw = newYaw * (level.time - lerpStart );
	newYaw = newYaw + startYaw;
		
	ang[YAW] = newYaw;
	// Clamp it down in the end
	if ( level.time >= lerpEnd )
		{
		ang[YAW] = endYaw;
		completedLerp = true;
		}

	self.setAngles(ang);

	}

void HelicopterStrafeAttack::End
	(
	Actor &self
	)

	{
	//self.FlightDir = vec_zero;
	}


/****************************************************************************

  HelicopterFlyToWaypoint Class Definition

****************************************************************************/


CLASS_DECLARATION( Behavior, HelicopterFlyToWaypoint, NULL )
	{
		{ &EV_Behavior_Args,			&HelicopterFlyToWaypoint::SetArgs },
		{ NULL, NULL }
	};

HelicopterFlyToWaypoint::HelicopterFlyToWaypoint()
	{
	anim = "fly";	
	nearestPlayer = false;
	nearestPlayerTarget = false;

	}

void HelicopterFlyToWaypoint::SetArgs
	(
	Event *ev
	)

	{
   anim = ev->GetString( 1 );
	waypointname = ev->GetString( 2 );
	
   if (ev->NumArgs() > 2 )
		fly.SetSpeed( ev->GetFloat( 3 ) );

   if (ev->NumArgs() > 3 )
		fly.setAdjustYawAndRoll( ev->GetBoolean( 4 ) );
	
	if ( !Q_stricmp(waypointname.c_str() , "player" ) )
		nearestPlayer = true;

	if ( !Q_stricmp(waypointname.c_str() , "target" ) )
		nearestPlayerTarget = true;
	
	}

void HelicopterFlyToWaypoint::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );
	}

void HelicopterFlyToWaypoint::Begin
	(
	Actor &self
	)

	{
	if ( anim.length() )
      {
		self.SetAnim( anim );
      }

	fly.Begin( self );
	fly.SetTurnSpeed( 5.0f );
	}

BehaviorReturnCode_t	HelicopterFlyToWaypoint::Evaluate
	(
	Actor &self
	)

	{
   Vector goal;
	WayPointNode *goalNode;
	goalNode = NULL;

	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return BEHAVIOR_SUCCESS;

	if ( !self.IsEntityAlive( currentEnemy ) )
      {
      return BEHAVIOR_SUCCESS;
      }

	//if ( self.lastmove == STEPMOVE_OK )
	if ( self.movementSubsystem->getLastMove() == STEPMOVE_OK )
		{
		fly.SetTurnSpeed( 5.0f );
		
		if ( nearestPlayer )
			goalNode = GetWayPointNearestPlayer( self );
		else if ( nearestPlayerTarget )
			{
			goalNode = GetWayPointNearestPlayer( self );
			waypointname = goalNode->TargetName();			
			}
		
		if ( !nearestPlayer )
			goalNode = GetWayPoint( self );

		}
	

	if ( !goalNode )
		return BEHAVIOR_SUCCESS;

	goal = goalNode->origin;
	goal.z = self.origin.z;

	//Check if we have arrived
	Vector dir;
	dir = self.origin - goal;
	
	if ( dir.length() <= 25.0f )
		return BEHAVIOR_SUCCESS;
	
	fly.SetGoalPoint( goal );
	fly.Evaluate( self );

	return BEHAVIOR_EVALUATING;
	}

WayPointNode *HelicopterFlyToWaypoint::GetWayPoint( Actor &self )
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
			if (!Q_stricmp(ent_in_range->targetname.c_str() , waypointname.c_str() ))
				{
				return (WayPointNode*)ent_in_range;
				}
			}
		}
	
	return NULL;
	}

WayPointNode *HelicopterFlyToWaypoint::GetWayPointNearestPlayer( Actor &self)
	{
	Vector DistanceFromPlayer;
	float distance;
	Entity* ent_in_range;
	Entity* best_ent;

	gentity_t *ed;
	
	ent_in_range = NULL;
	best_ent = NULL;
	distance = 100000000;
	
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return NULL;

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
			DistanceFromPlayer = ent_in_range->origin - currentEnemy->origin;
			if (DistanceFromPlayer.length() < distance )
				{
				best_ent = ent_in_range;
				distance = DistanceFromPlayer.length();
				}
			}
		}
	
	return (WayPointNode*)best_ent;
	}

void HelicopterFlyToWaypoint::End
	(
	Actor &self
	)

	{
	fly.End( self );
	}


/****************************************************************************

  GetWithinRangeOfPlayer Class Definition

****************************************************************************/

CLASS_DECLARATION( Behavior, GetWithinRangeOfPlayer, NULL )
	{
		{ &EV_Behavior_Args,			&GetWithinRangeOfPlayer::SetArgs },
		{ NULL, NULL }
	};

void GetWithinRangeOfPlayer::SetArgs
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

   if ( ev->NumArgs() > 3 )
      chase.SetRadius( ev->GetFloat( 4 ) );

	}

void GetWithinRangeOfPlayer::ShowInfo
	(
	Actor &self
	)

	{
   Behavior::ShowInfo( self );

   gi.Printf( "\nchase:\n" );
   chase.ShowInfo( self );
	}

void GetWithinRangeOfPlayer::Begin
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

   startRangeMin = self.preferredMax;
   startRangeMax = startRangeMin * 1.25;
	}

BehaviorReturnCode_t	GetWithinRangeOfPlayer::Evaluate
	(
	Actor &self
	)

	{
	Steering::ReturnValue result=Steering::EVALUATING;
	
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
			result = Steering::SUCCESS;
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
		result = Steering::SUCCESS;

	if ( !forever && ( result == Steering::SUCCESS) )
		return BEHAVIOR_SUCCESS;

	if ( !forever)
		{
		switch (result)
			{
			case Steering::EVALUATING:
				return BEHAVIOR_EVALUATING;
				break;
			
			case Steering::SUCCESS:
				return BEHAVIOR_SUCCESS;
				break;
			
			case Steering::FAILED_BLOCKED_BY_ENEMY:
			// lint -fallthrough
			case Steering::FAILED_BLOCKED_BY_CIVILIAN:
			// lint -fallthrough
			case Steering::FAILED_BLOCKED_BY_FRIEND:
			// lint -fallthrough
			case Steering::FAILED_BLOCKED_BY_TEAMMATE:
			// lint -fallthrough
			case Steering::FAILED_BLOCKED_BY_WORLD:
			// lint -fallthrough
			case Steering::FAILED_BLOCKED_BY_DOOR:
			// lint -fallthrough
			case Steering::FAILED_NO_PATH:
			// lint -fallthrough
			case Steering::FAILED:
			// lint -fallthrough
				return BEHAVIOR_FAILED;
				break;
			}
		}
	
	return BEHAVIOR_EVALUATING;
	}

void GetWithinRangeOfPlayer::End
	(
	Actor &self
	)

	{
	chase.End( self );
	wander.End( self );
	self.movementSubsystem->setForwardSpeed( 0 );
	}
