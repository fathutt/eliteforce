// GAME-03: Decomposed from actor.cpp (state-machine conditionals and part registration)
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

//***********************************************************************************************
//
// Actor checks
//
//***********************************************************************************************


// Temporary
qboolean Actor::checkInAIMode( Conditional &condition )
	{
	if ( mode == ACTOR_MODE_AI )
		return true;

	return false;
	}
	

void Actor::checkActorDead( Event *ev )
	{
	
	Actor* act = (Actor*)ev->GetEntity( 1 );

	if ( act )
		ev->ReturnInteger( act->checkActorDead() );
	else
		ev->ReturnInteger( false );
	}

qboolean Actor::checkActorDead( )
	{
	if ( deadflag || ( health <= 0 ) )
		return true;
   
	return false;
	}

qboolean Actor::checkanimname( Conditional &condition )
   {
	str anim_name_test;
	int use_length;
	int result;

	anim_name_test = condition.getParm( 1 );

	if ( ( animname.length() == 0 ) || ( anim_name_test.length() == 0 ) )
		return false;

	if ( condition.numParms() > 1 )
		use_length = atoi( condition.getParm( 2 ) );
	else
		use_length = false;

	if ( use_length )
		result = strncmp( animname.c_str(), anim_name_test.c_str(), anim_name_test.length() );
	else
		result = strcmp( animname.c_str(), anim_name_test.c_str() );

	return (result == 0);
   }

qboolean Actor::checkActorFlag( Conditional &condition )
   {  
   str flagName = condition.getParm( 1 );
   
   return GetActorFlag( flagName );
  
   }

qboolean Actor::checkinactive( Conditional &condition )
   {
	return GetActorFlag( ACTOR_FLAG_INACTIVE );
   }

qboolean Actor::checkanimdone( Conditional &condition )
   {
	return GetActorFlag( ACTOR_FLAG_ANIM_DONE );
   }

qboolean Actor::checktorsoanimdone( Conditional &condition )
   {
	return GetActorFlag( ACTOR_FLAG_TORSO_ANIM_DONE );
   }
   
qboolean Actor::checkdead( Conditional &condition )
   {
	return deadflag != 0;
   }

qboolean Actor::checkhaveenemy( Conditional &condition )
   {
	// Get our current enemy
	Entity *currentEnemy;	
	//enemyManager->FindHighestHateEnemy();
	//currentEnemy = enemyManager->GetCurrentEnemy();
	//if ( !currentEnemy )
	//	return false;
	
	currentEnemy = enemyManager->GetCurrentEnemy();

	if ( currentEnemy && IsEntityAlive( currentEnemy ) )
		return true;

	if ( enemyManager->getEnemyCount() )
		return true;
	
	return false;
   }

qboolean Actor::checkenemydead( Conditional &condition )
   {
	return checkenemydead();
   }

qboolean Actor::checkenemydead( void )
	{
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	if (  currentEnemy->deadflag || ( currentEnemy->health <= 0 ) ) 
		return true;

	return false;
	}

qboolean Actor::checkenemynoclip( Conditional &condition )
   {
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	if ( currentEnemy->movetype == MOVETYPE_NOCLIP )
		return true;

	return false;
   }

qboolean Actor::checkcanseeenemy( Conditional &condition )
   {
	qboolean use_fov = true;
	qboolean can_see;
	qboolean in_fov;
	qboolean real_can_see;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();

	if ( !currentEnemy )
		enemyManager->FindHighestHateEnemy();

	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	if ( condition.numParms() > 0 )
		use_fov = atoi( condition.getParm( 1 ) );

	// See if we should check again

   if ( canseeenemy_time > level.time )
      {
		if ( use_fov )
			return GetActorFlag( ACTOR_FLAG_LAST_CANSEEENEMY );
		else
			return GetActorFlag( ACTOR_FLAG_LAST_CANSEEENEMY_NOFOV );
      }

	can_see = true;
	in_fov  = true;

	// Check to see if we can see enemy

	if ( !IsEntityAlive( currentEnemy ) )
		{
		can_see = false;
		in_fov  = false;
		}
   
	if ( sensoryPerception )
		{
		if ( can_see && !sensoryPerception->CanSeeEntity( this , currentEnemy , true , true ) )
			can_see = false;
		}

	// Save can see info

	SetActorFlag( ACTOR_FLAG_LAST_CANSEEENEMY, can_see && in_fov );
	SetActorFlag( ACTOR_FLAG_LAST_CANSEEENEMY_NOFOV, can_see );

   canseeenemy_time = level.time + 0.2f + G_Random( 0.1f );

	if ( use_fov )
		real_can_see = GetActorFlag( ACTOR_FLAG_LAST_CANSEEENEMY );
	else
		real_can_see = GetActorFlag( ACTOR_FLAG_LAST_CANSEEENEMY_NOFOV );

	// Save the last known position of our enemy

	if ( real_can_see )
		last_known_enemy_pos = currentEnemy->centroid;

	return real_can_see;
   }

qboolean Actor::checkcanseeplayer( Conditional &condition )
   {
	qboolean use_fov = true;
	qboolean can_see;
	qboolean in_fov;
	qboolean real_can_see;

	// Get our current enemy
	Entity *player;
	player = GetPlayer ( 0 );

	if ( !player )
		return false;

	if ( condition.numParms() > 0 )
		use_fov = atoi( condition.getParm( 1 ) );

	// See if we should check again

   if ( canseeplayer_time > level.time )
      {
		if ( use_fov )
			return GetActorFlag( ACTOR_FLAG_LAST_CANSEEPLAYER );
		else
			return GetActorFlag( ACTOR_FLAG_LAST_CANSEEPLAYER_NOFOV );
      }

	can_see = true;
	in_fov  = sensoryPerception->InFOV( player );

	// Check to see if we can see enemy

	if ( !IsEntityAlive( player ) )
		{
		can_see = false;
		in_fov  = false;
		}
   
	if ( sensoryPerception )
		{
		if ( can_see && !sensoryPerception->CanSeeEntity( this , player , true , true ) )
			can_see = false;
		}

	// Save can see info

	SetActorFlag( ACTOR_FLAG_LAST_CANSEEPLAYER, can_see && in_fov );
	SetActorFlag( ACTOR_FLAG_LAST_CANSEEPLAYER_NOFOV, can_see );

   canseeplayer_time = level.time + 0.2f + G_Random( 0.1f );

	if ( use_fov )
		real_can_see = GetActorFlag( ACTOR_FLAG_LAST_CANSEEPLAYER );
	else
		real_can_see = GetActorFlag( ACTOR_FLAG_LAST_CANSEEPLAYER_NOFOV );

	// Save the last known position of our enemy

	if ( real_can_see )
		last_known_player_pos = player->origin;

	return real_can_see;
   }
qboolean Actor::checkcanshootenemy( Conditional &condition )
   {
	str tag_name;
	
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;
   
   /*
	if ( condition.numParms() > 1 )
		tag_name = condition.getParm( 2 );

	return ( checkcanseeenemy( condition ) && TestAttack( tag_name ) );
   */

   return combatSubsystem->CanAttackTarget( currentEnemy );
	}

qboolean Actor::checkCanAttackAnyEnemy ( Conditional &condition )
   {
   return enemyManager->CanAttackAnyEnemy();
   }

qboolean Actor::checkenemyinfov( Conditional &condition )
	{
	float check_fov;
	float check_fovdot;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;
	
	if ( !sensoryPerception )
		return false;

	if ( condition.numParms() > 0 )
		{
		check_fov = (float)atof( condition.getParm( 1 ) );
		check_fovdot = (float) cos( check_fov * 0.5 * M_PI / 180.0 );

		return sensoryPerception->InFOV( currentEnemy->centroid, check_fov, check_fovdot );
		}
	else
		{
		return sensoryPerception->InFOV( currentEnemy );
		}
	}

qboolean Actor::checkenemyonground( Conditional &condition )
	{
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	if ( currentEnemy->groundentity )
		return true;
	else
		return false;
	}

qboolean Actor::checkenemyrelativeyaw( Conditional &condition )
   {
	Vector dir;
	Vector dir_angles;
	float relative_yaw;
	float check_yaw_min;
	float check_yaw_max;
	Vector temp_angles;
	qboolean use_range;
	
	// Get our current enemy
	Entity *currentEnemy;
	//currentEnemy = enemyManager->GetCurrentEnemy();
	//if ( !currentEnemy )
	//	return false;

   currentEnemy = GetPlayer(0);
	
	check_yaw_min = (float)atof( condition.getParm( 1 ) );

	if ( condition.numParms() > 1 )
		{
		check_yaw_max = atof( condition.getParm( 2 ) );
		use_range = true;
		}
	else
		{
		check_yaw_max = 0;
		use_range = false;
		}

	dir = origin - currentEnemy->origin;

	dir_angles = dir.toAngles();

	temp_angles = currentEnemy->angles;

	relative_yaw = AngleNormalize180( currentEnemy->angles[YAW] - dir_angles[YAW] );

	if (use_range)
		{
		//Special Case Check
		if ( check_yaw_max < check_yaw_min )
			{
			if ( ( relative_yaw < check_yaw_max ) && ( relative_yaw >= -180 ) )
				return true;
			if ( ( relative_yaw > check_yaw_min ) && ( relative_yaw <= 180 ) )
				return true;
			
			return false;
			}
		
		if ( ( relative_yaw >= check_yaw_min ) && ( relative_yaw <= check_yaw_max ) )
			return true;
		else
			return false;
		}

	if ( relative_yaw < check_yaw_min )
		return true;
	else
		return false;
   }

qboolean Actor::checkenemyyawrange ( Conditional &condition )
	{
	//This function will return true if the the currentEnemy is within the
	//angles passed in.
	Vector dir;
	float check_yaw_min;
	float check_yaw_max;
	float dirYaw;
	float originYaw;
	float angleCheck;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;
	
	check_yaw_min = (float)atof( condition.getParm( 1 ) );
	check_yaw_max = (float)atof( condition.getParm( 2 ) );
	
	//Normalize the Angles
	check_yaw_min = AngleNormalize180(check_yaw_min);
	check_yaw_max = AngleNormalize180(check_yaw_max);

	dir = currentEnemy->origin - origin;
	dirYaw = dir.toYaw();

	originYaw = angles[YAW];
	
	angleCheck = AngleNormalize180(dirYaw - originYaw);

	//Special Case Check for the 180 Problem
	if ( check_yaw_min > check_yaw_max )
		{
		if ( ( angleCheck < 180.0f ) && ( angleCheck > check_yaw_min ) )
			return true;

		if ( ( angleCheck > -180.0f ) && ( angleCheck < check_yaw_max ) )
			return true;
		}

	if ( ( angleCheck >= check_yaw_min ) && ( angleCheck <= check_yaw_max ) )
		return true;
	else
		return false;
	
	}

qboolean Actor::checkcanjumptoenemy( Conditional &condition )
   {
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	return ( movementSubsystem->CanWalkTo( currentEnemy->origin, 0.0f, currentEnemy->entnum ) );
   }

qboolean Actor::checkcanflytoenemy( Conditional &condition )
   {
	trace_t trace;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	trace = G_Trace( origin, mins, maxs, currentEnemy->centroid, this, edict->clipmask, false, "Actor::checkcanflytoenemy" );

	if ( trace.startsolid || trace.allsolid )
		return false;

	if ( trace.entityNum == currentEnemy->entnum )
		return true;

	return false;
   }

qboolean Actor::checkinpain( Conditional &condition )
   {
	return ( state_flags & STATE_FLAG_IN_PAIN );
   }

qboolean Actor::checksmallpain( Conditional &condition )
   {
	return ( state_flags & STATE_FLAG_SMALL_PAIN );
   }

qboolean Actor::checkpainyaw( Conditional &condition )
   {
	float check_yaw;

	check_yaw = (float)atof( condition.getParm( 1 ) );

	if ( pain_angles[YAW] <= check_yaw )
		return true;
	else
		return false;
   }

qboolean Actor::checkpainpitch( Conditional &condition )
   {
	float check_pitch;

	check_pitch = (float)atof( condition.getParm( 1 ) );

	if ( pain_angles[PITCH] <= check_pitch )
		return true;
	else
		return false;
   }

qboolean Actor::checkstunned( Conditional &condition )
   {
	return GetActorFlag( ACTOR_FLAG_STUNNED );
   }

qboolean Actor::checkfinished( Conditional &condition )
   {
	return GetActorFlag( ACTOR_FLAG_FINISHED );
   }

qboolean Actor::checkmeleehit( Conditional &condition )
   {
	return ( state_flags & STATE_FLAG_MELEE_HIT );
   }

qboolean Actor::checkblockedhit( Conditional &condition )
   {
	return ( state_flags & STATE_FLAG_BLOCKED_HIT );
   }

qboolean Actor::checkblocked( Conditional &condition )
   {
	if ( attack_blocked && ( attack_blocked_time + .75 > level.time ) )
		{
		attack_blocked = false;
		return true;
		}
	else
		return false;
   }

qboolean Actor::checkonfire( Conditional &condition )
   {
	return on_fire;
   }

qboolean Actor::checkotherdied( Conditional &condition )
   {
	return ( state_flags & STATE_FLAG_OTHER_DIED );
   }

qboolean Actor::checkstuck( Conditional &condition )
   {
	return ( state_flags & STATE_FLAG_STUCK );
   }

qboolean Actor::checknopath( Conditional &condition )
   {
	return ( state_flags & STATE_FLAG_NO_PATH );
   }

qboolean Actor::checkbehaviordone( Conditional &condition )
   {
	return ( behavior == NULL );
   }

qboolean Actor::checkheadbehaviordone( Conditional &condition )	
	{
	return ( headBehavior == NULL );
	}

qboolean Actor::checkeyebehaviordone( Conditional &condition )
	{
	return ( eyeBehavior == NULL );
	}

qboolean Actor::checktorsobehaviordone( Conditional &condition )
	{
	return ( torsoBehavior == NULL );
	}

qboolean Actor::checktorsobehaviorfailed( Conditional &condition )
{
	return ( 
			(torsoBehaviorCode != BEHAVIOR_SUCCESS) 
		&&	(torsoBehaviorCode != BEHAVIOR_EVALUATING )
		);
}

qboolean Actor::checktorsobehaviorsuccess( Conditional &condition )
{
	return (torsoBehaviorCode == BEHAVIOR_SUCCESS);
}

qboolean Actor::checktimedone( Conditional &condition )
   {
	if ( GetActorFlag( ACTOR_FLAG_STATE_DONE_TIME_VALID ) )
      {
		return ( state_done_time < level.time );
      }

	return false;
   }

qboolean Actor::checkdone ( Conditional &condition )
   {
	return ( checkbehaviordone( condition ) || checktimedone( condition ) );
   }

qboolean Actor::checkenemyrange ( Conditional &condition )
	{
	float range;
	float min_height;
	float max_height;
	int XYOnly;
	bool onlyXY;
	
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

	range = (float)atof( condition.getParm( 1 ) );

	if ( condition.numParms() > 1 )
		max_height = (float)atof( condition.getParm( 2 ) );
   else
		max_height = 0;

	if ( condition.numParms() > 2 )
		min_height = (float)atof( condition.getParm( 3 ) );
   else
		min_height = -max_height;

   if ( condition.numParms() > 3 )
	   XYOnly = atoi( condition.getParm( 4 ) );
   else
	   XYOnly = 0;

    // Stupid compiler warning complaints about forcing an int to bool
	// So that's why this BS is here
	if ( XYOnly )
		onlyXY = true;
	else
		onlyXY = false;

	
	/*
	Vector temp;
	temp = currentEnemy->origin - origin;
	float templen = temp.length();
	*/
	

	return EntityInRange( currentEnemy, range, min_height, max_height , onlyXY );
	
	}

qboolean Actor::checkEnemyAttached( Conditional &condition )
	{
   return haveAttached;
	}

qboolean Actor::checkparentrange( Conditional &condition )
	{
	float range;
	float height;
	Actor *act;

	if ( !spawnparent ) return false;


	range = (float)atof( condition.getParm( 1 ) );

	if ( condition.numParms() == 2 )
		height = (float)atof( condition.getParm( 2 ) );
   else
		height = 0.0f;

	act = (Actor*)(Entity*)spawnparent;

		if( EntityInRange( act, range, -height, height ) )
			{
			return true;
			}
	
	
	return false;
	}



qboolean Actor::checkplayerrange( Conditional &condition )
	{
	float range;
	float height;
	bool XYOnly;

	Player *player;

	range = (float)atof( condition.getParm( 1 ) );

	if ( condition.numParms() == 2 )
		height = (float)atof( condition.getParm( 2 ) );
   else
		height = 0.0f;

   XYOnly = false;
   if ( condition.numParms() == 3 )
   {
		int XYCheck = atoi(condition.getParm( 3 ) );
		if ( XYCheck )
			XYOnly = true;
   }

	for(int i = 0; i < game.maxclients; i++)
		{
		player = GetPlayer(i);

		if( EntityInRange( player, range, -height, height, XYOnly ) )
			{
			return true;
			}
		}
	
	return false;
	}

qboolean Actor::checkplayerrange( float range, float height )
	{
	Player *player;

	for(int i = 0; i < game.maxclients; i++)
		{
		player = GetPlayer(i);

		if( EntityInRange( player, range, -height, height ) )
			{
			return true;
			}
		}
	
	return false;
	}

qboolean Actor::checkmovingactorrange( Conditional &condition )
   {
	float       range;
	float       height = 0;
	float       height_diff;
	Entity      *ent_in_range;
   int         i;
	Vector      delta;
   float       r2;
	gentity_t   *ed;
	float			smallest_dist2;
	float			dist2;


	// Get distances
	range = (float)atof( condition.getParm( 1 ) );

	if ( condition.numParms() == 2 )
      {
		height = (float)atof( condition.getParm( 2 ) );
      }

	r2 = range * range;

	if ( ( actorrange_time > level.time ) && ( height == last_height ) )
      {
		ent_in_range = last_ent;

		if ( IsEntityAlive( ent_in_range ) )
			{
			delta = origin - ent_in_range->centroid;

			if ( height )
				{
				height_diff = delta[ 2 ];
				delta[ 2 ] = 0;

				if ( ( height_diff < -height ) || ( height_diff > height ) )
					return false;
				}

			if ( sensoryPerception )
				{
				// dot product returns length squared
				if ( ( ( delta * delta ) <= r2 ) && sensoryPerception->CanSeeEntity( this, ent_in_range, true, true ))
					return true;

				}
			}

		return false;
      }

   actorrange_time = level.time + 0.2f + G_Random( 0.1f );

	last_height = height;
	last_ent    = NULL;

	smallest_dist2 = 99999999;

	// See if any clients are in range
	for( i = 0 ; i < game.maxclients; i++ )
      {
      ed = &g_entities[ i ];

		if ( !ed->inuse || !ed->entity )
         {
			continue;
         }

		ent_in_range = ed->entity;

		if ( IsEntityAlive( ent_in_range ) )
         {
         delta = origin - ent_in_range->centroid;

			if ( height > 0.0f )
				{
				height_diff = delta[ 2 ];

				if ( ( height_diff < -height ) || ( height_diff > height ) )
               {
					continue;
               }

				delta[ 2 ] = 0;
				}

		   // dot product returns length squared

			dist2 = delta * delta;

			if ( sensoryPerception )
				{
				if ( ( dist2 <= r2 ) && sensoryPerception->CanSeeEntity( this , ent_in_range, true, true ) )
					{
					if ( dist2 < smallest_dist2 )
						{
						smallest_dist2 = dist2;
						last_ent = ent_in_range;
						}
					}

				}
         }
		}

	// See if any actors are in range
   for( i = 1; i <= ActiveList.NumObjects(); i++ )
      {
      ent_in_range = ActiveList.ObjectAt( i );

		if (
            ( ent_in_range->movetype != MOVETYPE_NONE ) &&
            ( ent_in_range->movetype != MOVETYPE_STATIONARY ) &&
            ( this != ent_in_range ) &&
            ( ent_in_range->health > 0 ) &&
            !( ent_in_range->flags & FL_NOTARGET )
         )
         {
         delta = origin - ent_in_range->centroid;

			if ( height > 0.0f )
				{
				height_diff = delta[ 2 ];

				if ( ( height_diff < -height ) || ( height_diff > height ) )
               {
					continue;
               }

				delta[ 2 ] = 0.0f;
				}

		   // dot product returns length squared

			dist2 = delta * delta;

			if ( sensoryPerception )
				{
				if ( ( dist2 <= r2 ) && sensoryPerception->CanSeeEntity( this, ent_in_range , true , true ) )
					{
					if ( dist2 < smallest_dist2 )
						{
						smallest_dist2 = dist2;
						last_ent = ent_in_range;
						}
					}

				}
         }
      }

	if ( last_ent )
		return true;

	return false;
	}

qboolean Actor::checkchance( Conditional &condition )
	{
	float percent_chance;
	bool checkedChance = false;

	percent_chance = (float)atof( condition.getParm( 1 ) );

	//Stupid crazy conversion here, not because I am stupid, but becaus"e the 
	//compiler is...
	if ( condition.numParms() > 1 )
		{
		int value = atoi( condition.getParm( 2 ) );
		if ( value > 0 )
			checkedChance = true;
		}
		

	if ( checkedChance && _checkedChance )
		return false;


	if ( checkedChance && !_checkedChance )
		_checkedChance = true;			


	return ( G_Random() < percent_chance );
	}

qboolean Actor::checkstatetime( Conditional &condition )
	{
	float time_to_wait;

	time_to_wait = (float)atof( condition.getParm( 1 ) );

	return ( state_time + time_to_wait < level.time );
	}

qboolean Actor::checktimesdone( Conditional &condition )
	{
	return ( times_done == atoi( condition.getParm( 1 ) ) );
	}

qboolean Actor::checkmeansofdeath( Conditional &condition )
	{
	int mod;

	mod = MOD_NameToNum( condition.getParm( 1 ) );

	return ( mod == means_of_death );
	}

qboolean Actor::checknoiseheard( Conditional &condition )
	{
	
	str soundTypeStr;
	int soundTypeIdx;

	if ( !sensoryPerception )
		return false;

	if (condition.numParms() > 0 )
		{
		soundTypeStr = condition.getParm( 1 );
		soundTypeIdx = Soundtype_string_to_int( soundTypeStr );
		if ( soundTypeIdx == sensoryPerception->GetLastSoundType())
			{
			//Clear our soundtype
			sensoryPerception->SetLastSoundType( SOUNDTYPE_NONE );

			return true;
			}
		else
			{
			return false;
			}
		}
		
	return GetActorFlag( ACTOR_FLAG_NOISE_HEARD );
	}

qboolean Actor::checkpartstate( Conditional &condition )
	{
	str part_name;
	str state_name;
	Actor *part;

	part_name  = condition.getParm( 1 );
	state_name = condition.getParm( 2 );

	part = FindPartActor( part_name );

	return ( part && part->currentState && ( strnicmp( part->currentState->getName(), state_name.c_str(), strlen( state_name.c_str() ) ) == 0 ) );
	}

qboolean Actor::checkpartflag( Conditional &condition )
	{
	str part_name;
	str flag_name;
	unsigned int flag;
	int current_part;
	part_t *part;
	Entity *partent;
	Actor *partact;

	part_name  = condition.getParm( 1 );
	flag_name  = condition.getParm( 2 );

	if ( stricmp( flag_name, "pain" ) == 0 )
      {
		flag = STATE_FLAG_IN_PAIN;
      }
	else if ( stricmp( flag_name, "small_pain" ) == 0 )
      {
		flag = STATE_FLAG_SMALL_PAIN;
      }
	else if ( stricmp( flag_name, "melee_hit" ) == 0 )
      {
		flag = STATE_FLAG_MELEE_HIT;
      }
	else if ( stricmp( flag_name, "touched" ) == 0 )
      {
		flag = STATE_FLAG_TOUCHED;
      }
	else if ( stricmp( flag_name, "activated" ) == 0 )
      {
		flag = STATE_FLAG_ACTIVATED;
      }
	else if ( stricmp( flag_name, "used" ) == 0 )
      {
		flag = STATE_FLAG_USED;
      }
	else if ( stricmp( flag_name, "twitch" ) == 0 )
      {
		flag = STATE_FLAG_TWITCH;
      }
	else
		{
		gi.WDPrintf( "Unknown flag name (%s) in checkpartflag.", flag_name.c_str() );
		flag = 0;
		}

	for( current_part = 1; current_part <= parts.NumObjects(); current_part++ )
		{
		part = &parts.ObjectAt( current_part );

		partent = part->ent;
		partact = (Actor *)partent;

		if ( partact && ( partact->part_name == part_name ) )
			{
			if ( part->state_flags & flag )
            {
				return true;
            }
			}
		}

	return false;
	}

qboolean Actor::checkpartdead( Conditional &condition )
	{
	str part_name;
	str state_name;
	Actor *part;

	part_name = condition.getParm( 1 );

	part = FindPartActor( part_name );

	if ( !part )
		return false;

	return ( part->deadflag || ( part->health <= 0 ) );
	}

qboolean Actor::checknumspawns( Conditional &condition )
	{
	int check_num;

	check_num = atoi( condition.getParm( 1 ) );

	return ( num_of_spawns < check_num );
	}

qboolean Actor::checkcommand( Conditional &condition )
	{
	return ( command == condition.getParm( 1 ) );
	}

qboolean Actor::checktouched( Conditional &condition )
	{
	return state_flags & STATE_FLAG_TOUCHED;
	}

qboolean Actor::checktouchedbyplayer ( Conditional &condition )
   {
	return checktouchedbyplayer();
   }

qboolean Actor::checktouchedbyplayer()
	{
	return state_flags & STATE_FLAG_TOUCHED_BY_PLAYER;	
	}

qboolean Actor::checkInTheWay( Conditional &condition )
{
	return checkInTheWay();
}

qboolean Actor::checkInTheWay()
{
	if ( state_flags & STATE_FLAG_IN_THE_WAY )
		return true;

	if ( state_flags & STATE_FLAG_TOUCHED_BY_PLAYER )
		return true;

	return false;
	
}

qboolean Actor::checkactivated( Conditional &condition )
	{
	return state_flags & STATE_FLAG_ACTIVATED;
	}

qboolean Actor::checkused( Conditional &condition )
	{
	return ( state_flags & STATE_FLAG_USED );
	}

qboolean Actor::checktwitch( Conditional &condition )
	{
	return ( state_flags & STATE_FLAG_TWITCH );
	}

qboolean Actor::checkhealth( Conditional &condition )
	{
	return ( health < (float)atof( condition.getParm( 1 ) ) );
	}

qboolean Actor::checkonground( Conditional &condition )
	{
	CheckGround();
	return groundentity != NULL;
	}

qboolean Actor::checkinwater( Conditional &condition )
	{
	return (waterlevel > 0 );
	}

qboolean Actor::checkincomingmeleeattack( Conditional &condition )
	{
	return checkincomingmeleeattack();
	}

qboolean Actor::checkincomingmeleeattack()
   {
	//Entity *enemy_ent;
	Sentient *enemy;
	trace_t trace;
	Vector forward;
	Vector end_pos;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	if ( IsEntityAlive( currentEnemy ) )
		{
		if ( currentEnemy->isSubclassOf( Sentient ) )
			{
			//enemy_ent = ( Entity * )currentEnemy;
			enemy = ( Sentient * )( Entity * )currentEnemy;

			if ( enemy->in_melee_attack )
				{
				enemy->angles.AngleVectors( &forward );
				end_pos = ( forward * 160.0f ) + enemy->centroid;
				trace = G_Trace( enemy->centroid, vec_zero, vec_zero, end_pos, enemy, MASK_SHOT, false, "Actor::checkincomingmeleeattack" );

				if ( trace.entityNum == entnum )
               {
					return true;
               }
				}
			}
		}

	return false;   
   }

qboolean Actor::checkincomingrangedattack( Conditional &condition )
   {  
	//Entity *enemy_ent;
	Sentient *enemy;
	trace_t trace;
	Vector forward;
	Vector end_pos;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	if ( IsEntityAlive( currentEnemy ) )
		{
		if ( currentEnemy->isSubclassOf( Sentient ) )
			{
			//enemy_ent = ( Entity * )currentEnemy;
			enemy = ( Sentient * )( Entity * )currentEnemy;

			if ( enemy->in_ranged_attack )
				{
				enemy->angles.AngleVectors( &forward );
				end_pos = ( forward * 125.0f ) + enemy->centroid;
				trace = G_Trace( enemy->centroid, vec_zero, vec_zero, origin, enemy, MASK_SHOT, false, "Actor::checkincomingrangedattack" );

				if ( trace.entityNum == entnum )
               {
					return true;
               }
				}
			}
		}

	return false;   
   }

qboolean Actor::checkincomingprojectile( Conditional &condition )
	{
	trace_t trace;
	Vector forward;
	Vector end_pos;
	float time = 0;
	float time_left;
	Vector dir;
	float dist;

	if ( condition.numParms() == 1 )
      {
		time = (float)atof( condition.getParm( 1 ) );
      }

	if ( incoming_proj && ( incoming_time <= level.time ) )
		{
		incoming_proj->angles.AngleVectors( &forward );
		end_pos = ( forward * 1000.0f ) + incoming_proj->centroid;
		trace = G_Trace( incoming_proj->centroid, vec_zero, vec_zero, end_pos, incoming_proj, MASK_SHOT, false, "Actor::checkincomingprojectile" );

		if ( trace.entityNum == entnum )
         {
			if ( time )
				{
				dir = trace.endpos - incoming_proj->centroid;
				dist = dir.length();
				time_left = dist / incoming_proj->velocity.length();

				return ( time_left <= time );
				}

			return true;
         }
		}

	return false;
	}

qboolean Actor::checkenemystunned( Conditional &condition )
	{
	Sentient *enemy;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	if ( IsEntityAlive( currentEnemy ) )
		{
		if ( currentEnemy->isSubclassOf( Sentient ) )
			{
			enemy = (Sentient *)(Entity *)currentEnemy;

			if ( enemy->in_stun )
				return true;
			}
		}

	return false;
	}

qboolean Actor::checkenemyinpath( Conditional &condition )
	{
	trace_t  trace;
	Vector   end_pos;
	int mask;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	if ( IsEntityAlive( currentEnemy ) )
		{
	   Vector forward( orientation[ 0 ] );

		forward *= 1000.0f;
		end_pos = origin + forward;

		// Pick a reasonable mask (most actors will just use their normal mask, actors that can walk though
		//   actors use MASK_SHOT)

		if ( edict->clipmask & CONTENTS_BODY )
			mask = edict->clipmask;
		else
			mask = MASK_SHOT;

		trace = G_Trace( centroid, vec_zero, vec_zero, end_pos, this, mask, false, "Actor::checkenemyinpath" );

		if ( trace.entityNum == currentEnemy->entnum )
         {
			return true;
         }
		}

	return false;
	}

qboolean Actor::checkstage( Conditional &condition )
	{
	return ( stage == (float)atoi( condition.getParm( 1 ) ) );
	}

qboolean Actor::checkheld( Conditional &condition )
	{
	return ( edict->s.parent != ENTITYNUM_NONE );
	}

qboolean Actor::checkenemymelee( Conditional &condition )
	{
		// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	return ( EntityHasFireType( currentEnemy, FT_MELEE ) );
	}

qboolean Actor::checkenemyranged( Conditional &condition )
	{
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	return ( EntityHasFireType( currentEnemy, FT_BULLET ) || EntityHasFireType( currentEnemy, FT_PROJECTILE ) );
	}

qboolean Actor::checkplayerranged( Conditional &condition )
   {
	return checkplayerranged();
   }

qboolean Actor::checkplayerranged()
	{
	Player *player;
	player = NULL;
	player = GetPlayer( 0 );

	if ( !player ) return false;

	return ( EntityHasFireType( player, FT_BULLET ) || EntityHasFireType( player, FT_PROJECTILE ) );
	}

qboolean Actor::checkhasthing( Conditional &condition )
   {
	int thing_number;
	int i;


	for( i = 1 ; i <= condition.numParms() ; i++ )
		{
		thing_number = atoi( condition.getParm( i ) );

		switch( thing_number )
			{
			case 1 :
				if ( GetActorFlag( ACTOR_FLAG_HAS_THING1 ) )
					return true;
				break;
			case 2 :
				if ( GetActorFlag( ACTOR_FLAG_HAS_THING2 ) )
					return true;
				break;
			case 3 :
				if ( GetActorFlag( ACTOR_FLAG_HAS_THING3 ) )
					return true;
				break;
			case 4 :
				if ( GetActorFlag( ACTOR_FLAG_HAS_THING4 ) )
					return true;
				break;
			}
		}

	return false;
   }

qboolean Actor::checkatcovernode( Conditional &condtion )
	{
	return GetActorFlag( ACTOR_FLAG_AT_COVER_NODE );
	}

qboolean Actor::checkallowhangback( Conditional &condition )
   {
	return GetActorFlag( ACTOR_FLAG_ALLOW_HANGBACK );
   }

qboolean Actor::checkname( Conditional &condition )
	{
	return ( name == condition.getParm( 1 ) );
	}

qboolean Actor::checkVar( Conditional &condition )
	{
	StateVar	*checkVar = 0;
	str varName			 = condition.getParm( 1 );
	str varValue		 = condition.getParm( 2 );
	
	for (int i = 1; i <= stateVarList.NumObjects() ; i++ )
		{
		checkVar = stateVarList.ObjectAt( i );
		if( !stricmp ( checkVar->varName, varName ) )
			{
			if (checkVar->varValue == varValue ) 
				return true;
			else
				return false;			
			}
		}
	
	//Need to throw and exception here, the var in question is not in the list
	//gi.WDPrintf( "Var %s is not in stateVarList\n", varName.c_str() );
	return false;
	}


//--------------------------------------------------------------
// Name:		checkVarTimeDifference
// Class:		Actor
//
// Description:	Checks if the difference between the statevar's time
//				and the current level time is greater than or equal to
//				the time specified in the conditional
//
// Parameters:	Conditional &condition
//
// Returns:		None
//--------------------------------------------------------------
qboolean Actor::checkVarTimeDifference( Conditional &condition )
{
	StateVar	*checkVar = NULL;
	str varName			 = condition.getParm( 1 );
	float varTime		 = atof(condition.getParm( 2 ));
	
	for (int i = 1; i <= stateVarList.NumObjects() ; i++ )
		{
		checkVar = stateVarList.ObjectAt( i );
		if( !stricmp ( checkVar->varName, varName ) )
			{
			if ( level.time - checkVar->varTime >= varTime )
				return true;
			else
				return false;
			}
		}
	
	//Need to throw and exception here, the var in question is not in the list
	//gi.WDPrintf( "Var %s is not in stateVarList\n", varName.c_str() );
	return false;
}

qboolean Actor::checkNodeExists(	Conditional &condition )
	{
	str nodeName        = condition.getParm( 1 );
	PathNode *testNode  = 0;
	
	
	nodeName += "0";
   
	testNode = thePathManager.FindNode( nodeName );

	if( testNode )
		{
		return true;
		}

	return false;
	
	}

qboolean Actor::checkCoverNodes( Conditional &condition )
	{
	for ( int i = 1 ; i <= thePathManager.NumberOfSpecialNodes(); i++ )   
	{   
		PathNode *node = thePathManager.GetSpecialNode( i );		
		
		if ( node && ( node->nodeflags & ( AI_DUCK | AI_COVER ) ) &&
			( ( node->occupiedTime <= level.time ) || ( node->entnum == entnum ) ) )
		{
			return true;
		}
	}
	
	return false;
	}

qboolean Actor::checkSurfaceDamaged( Conditional &condition )
	{
	int surface_number;
	str surface_name = condition.getParm( 1 );

	if ( last_surface_hit == -1 )
		return false;

	surface_number = gi.Surface_NameToNum( edict->s.modelindex, surface_name.c_str() );

	if ( surface_number == last_surface_hit )
		return true;
	else
		return false;
	}

qboolean Actor::checkBoneDamaged( Conditional &condition	)
	{
	int bone_number;
	str bone_name = condition.getParm( 1 );

	if ( saved_bone_hit == -9999 )
		return false;

	bone_number = gi.Tag_NumForName( edict->s.modelindex, bone_name.c_str() );

	if ( bone_number == saved_bone_hit )
		return true;
	else
		return false;
	}

qboolean Actor::checkRegionDamaged( Conditional &condition )
	{
	int region_bit;
	str region_name;

	// See if any region has been hit

	if ( last_region_hit == 0 )
		return false;

	// Get the region to test

	region_name = condition.getParm( 1 );

	// Figure out which bit to check

	region_bit = 0;

	if ( region_name == "back" )
		region_bit = REGIONAL_DAMAGE_BACK;
	else if ( region_name == "front" )
		region_bit = REGIONAL_DAMAGE_FRONT;

	// Return whether or not this region has been hit
	
	return ( last_region_hit & region_bit );
	}

qboolean Actor::checkCaptured( Conditional &condition	)
	{
   return ( GetActorFlag(ACTOR_FLAG_CAPTURED) );
	}

qboolean Actor::checkCanWalkForward( Conditional &condition )
	{
   trace_t trace;
	Vector endpos;
	Vector startpos;
	str rangestr;
	float range;
	
	angles.AngleVectors(&endpos); //Get Forward direction

	endpos += origin;
	endpos.z += 50.0f; // Pull it off the ground a little

   rangestr = condition.getParm( 1 );
   range = (float)atof( rangestr.c_str() );

	endpos *= range;
	
	startpos = origin;
	startpos.z += 50.0f;

	trace = G_Trace( startpos, mins, maxs, endpos, this, edict->clipmask, false, "Actor::start" );

	if (trace.fraction == 1.0f )
		return true;
	else
		return false;
	}

qboolean Actor::checkHasThrowObject( Conditional &condition	)
	{
	return haveThrowObject;
	}

qboolean Actor::checkEnemyIsThrowObject( Conditional &condition )
	{
	Entity* ent = 0;
	
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;


	ent = (Entity*)currentEnemy;
	if ( ent->isSubclassOf(ThrowObject) )
		return true;
	else
		return false;
		
	}

qboolean Actor::checkTurretMode(	Conditional &condition )
	{
	return GetActorFlag( ACTOR_FLAG_TURRET_MODE );
	}

qboolean Actor::checkGameSpecific( Conditional &condition )
	{
	if (!gameComponent)
		return false;
	
	return gameComponent->DoCheck( condition );
	
	}

qboolean Actor::checkWeaponReady( Conditional &condition	)
	{
	return GetActorFlag( ACTOR_FLAG_WEAPON_READY );
	}

qboolean Actor::checkMeleeHitWorld(	Conditional &condition )
	{
	qboolean hit;
	if ( GetActorFlag( ACTOR_FLAG_MELEE_HIT_WORLD ) )
		{
		hit = true;
		SetActorFlag( ACTOR_FLAG_MELEE_HIT_WORLD, false );
		}
	else
		hit = false;

	return hit;
	}

qboolean Actor::checkPlayerValid( Conditional &condition )
	{
 	Player *player = GetPlayer(0);

	if ( !player ) 
		return false;

	if ( EntityIsValidTarget( player ) )
		return true;

	return false;
	}

qboolean Actor::checkInAbsoluteRange( Conditional &condition )
	{
   
	if ( !Q_stricmp( condition.getParm( 1 ) , "player" ) )
		{
      Player *player;
      Entity *enemy;

		Vector dist;
		float length;
			
		player = GetPlayer( 0 );
		if ( !player )
			return false;

		dist = origin - player->origin;
		length = dist.length();
      
      enemy = NULL;
      enemy = enemyManager->GetCurrentEnemy();

      if ( enemy )
         {
   		if ( ( length < (absoluteMax * 2 ) ) && ( length > absoluteMin ) )
	   		return true;
         }

		if ( ( length < absoluteMax ) && ( length > absoluteMin ) )
			return true;
		}

	return false;

	}

qboolean Actor::checkInPreferredRange( Conditional &condition )
	{
	if ( !Q_stricmp( condition.getParm( 1 ) , "player" ) )
		{
      Player *player;
		Vector dist;
		float length;

		player = GetPlayer( 0 );
		if ( !player )
			return false;

		dist = origin - player->origin;
		length = dist.length();

		if ( ( length < preferredMax ) && ( length > preferredMin ) )
			return true;
		}

	return false;
	}

qboolean Actor::checkCrippled( Conditional &condition )
   {
   return GetActorFlag( ACTOR_FLAG_CRIPPLED );
   }

qboolean Actor::checkDisabled( Conditional &condition )
	{
	return GetActorFlag( ACTOR_FLAG_DISABLED );
	}

qboolean Actor::checkInAlcove( Conditional &condition )
	{
	return GetActorFlag( ACTOR_FLAG_IN_ALCOVE );
	}

qboolean Actor::checkPlayerInCallVolume( Conditional &condition )
   {
   return GetActorFlag(ACTOR_FLAG_PLAYER_IN_CALL_VOLUME);
   }

qboolean Actor::checkInCallVolume( Conditional &condition )
   {
   return GetActorFlag(ACTOR_FLAG_IN_CALL_VOLUME);
   }

qboolean Actor::checkUsingWeaponNamed( Conditional &condition )
   {
   str weaponName = condition.getParm( 1 );
   return checkUsingWeaponNamed ( weaponName );

   }

qboolean Actor::checkUsingWeaponNamed ( const str &name )
   {
   return combatSubsystem->UsingWeaponNamed( name );
   }

qboolean Actor::checkOutOfTorsoRange( Conditional &condition )
   {
   return GetActorFlag( ACTOR_FLAG_OUT_OF_TORSO_RANGE );
   }

qboolean Actor::returntrue( Conditional &condition )
   {
   return true;
   }


//--------------------------------------------------------------
//
// Name:			checkPropChance
// Class:			Actor
//
// Description:		Check the chance based on the property passed.
//					This property should be located in the Actor's
//					StateData object in the gameplay database.
//
// Parameters:		Conditional &conditional
//						- objname -- Name of the object to check
//						- propname -- Name of the property to get the chance for.
//
// Returns:			qboolean
//
//--------------------------------------------------------------
qboolean Actor::checkPropChance( Conditional &condition )
	{
	str propname;
	str objname = condition.getParm( 1 );
	str scopestr;

	if ( condition.numParms() > 1 )
		propname = condition.getParm( 2 );

	GameplayManager *gpm = GameplayManager::getTheGameplayManager();

	if ( !objname.length() )		
		scopestr = getArchetype();		
	else
		scopestr = getArchetype() + "." + objname;

	if ( !gpm->hasObject(scopestr) )
		return false;

	float chance;
	if ( propname.length() )
		chance = gpm->getFloatValue(scopestr, propname);
	else
		chance = gpm->getFloatValue(scopestr, "value");

	return ( G_Random() <= chance );
	}

//--------------------------------------------------------------
//
// Name:			checkPropExists
// Class:			Actor
//
// Description:		Check to see if the property exists
//					The Actor's StateData object will be asked
//					if it has the property.
//
// Parameters:		Conditional &conditional
//						- objname -- Name of the object to check
//						- propname -- Name of the property to check for
//
// Returns:			qboolean
//
//--------------------------------------------------------------
qboolean Actor::checkPropExists( Conditional &condition )
	{
	str objname = condition.getParm( 1 );
	str propname = condition.getParm( 2 );
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	str scopestr = getArchetype() + "." + objname;
	if ( !gpm->hasProperty(scopestr, propname) )
		return false;

	return true;
	}

Condition<Actor> Actor::Conditions[] =
   {
		{ "default",							&Actor::returntrue						},
		{ "INACTIVE",							&Actor::checkinactive					},
		{ "ANIM_DONE",							&Actor::checkanimdone							},
		{ "TORSO_ANIM_DONE",					&Actor::checktorsoanimdone   					},
		{ "DEAD",								&Actor::checkdead								},
		{ "ACTOR_FLAG",							&Actor::checkActorFlag							},
		{ "HAVE_ENEMY",							&Actor::checkhaveenemy							},
		{ "ENEMY_DEAD",							&Actor::checkenemydead							},
		{ "ENEMY_NOCLIP",						&Actor::checkenemynoclip						},
		{ "CAN_ATTACK_ENEMY",					&Actor::checkCanAttackEnemy						},
		{ "CAN_SEE_ENEMY",						&Actor::checkcanseeenemy						},		
		{ "CAN_SEE_PLAYER",						&Actor::checkcanseeplayer						},		
		{ "ENEMY_IN_FOV",						&Actor::checkenemyinfov							},
		{ "ENEMY_RELATIVE_YAW",					&Actor::checkenemyrelativeyaw					},
		{ "CHECK_ENEMY_YAW_RANGE",				&Actor::checkenemyyawrange						},
		{ "CAN_SHOOT_ANY_ENEMY",				&Actor::checkCanAttackAnyEnemy					},
		{ "ENEMY_ON_GROUND",					&Actor::checkenemyonground						},
		{ "CAN_JUMP_TO_ENEMY",					&Actor::checkcanjumptoenemy						},
		{ "CAN_FLY_TO_ENEMY",					&Actor::checkcanflytoenemy						},
		{ "PAIN",								&Actor::checkinpain								},
		{ "SMALL_PAIN",							&Actor::checksmallpain							},		
		{ "PAIN_YAW",							&Actor::checkpainyaw							},
		{ "PAIN_PITCH",							&Actor::checkpainpitch							},
		{ "SHOW_PAIN",							&Actor::checkShowPain							},
		{ "STUNNED",							&Actor::checkstunned							},
		{ "FINISHED",							&Actor::checkfinished							},
		{ "MELEE_HIT",							&Actor::checkmeleehit							},
		{ "HIT_WORLD",							&Actor::checkMeleeHitWorld						},
		{ "BLOCKED_HIT",						&Actor::checkblockedhit							},
		{ "BLOCKED",							&Actor::checkblocked							},
		{ "OTHER_DIED",							&Actor::checkotherdied							},
		{ "STUCK",								&Actor::checkstuck								},
		{ "NO_PATH",							&Actor::checknopath								},
		{ "STEERING_FAILED",					&Actor::checkSteeringFailed						},
		{ "HAVE_PATH_TO_ENEMY",					&Actor::checkHavePathToEnemy					},
		{ "ON_FIRE",							&Actor::checkonfire								},
		{ "BEHAVIOR_DONE",						&Actor::checkbehaviordone						},
		{ "BEHAVIOR_SUCCESS",					&Actor::checkbehaviorsuccess					},
		{ "BEHAVIOR_FAILED",					&Actor::checkbehaviorfailed						},
		{ "HEAD_BEHAVIOR_DONE",					&Actor::checkheadbehaviordone					},
		{ "EYE_BEHAVIOR_DONE",					&Actor::checkeyebehaviordone					},
		{ "TORSO_BEHAVIOR_DONE",				&Actor::checktorsobehaviordone					},
		{ "TORSO_BEHAVIOR_FAILED",				&Actor::checktorsobehaviorfailed				},
		{ "TORSO_BEHAVIOR_SUCCESS",				&Actor::checktorsobehaviorsuccess				},
		{ "TIME_DONE",							&Actor::checktimedone							},
		{ "DONE",								&Actor::checkdone								},
		{ "RANGE",								&Actor::checkenemyrange							},
		{ "ENEMY_WITHIN_RANGE",					&Actor::checkEnemyWithinRange					},
		{ "ENEMY_ATTACHED",						&Actor::checkEnemyAttached						},
		{ "PLAYER_RANGE",						&Actor::checkplayerrange						},
		{ "PARENT_RANGE",						&Actor::checkparentrange						},
		{ "CHANCE",								&Actor::checkchance								},
		{ "MOVING_ACTOR_RANGE",					&Actor::checkmovingactorrange					},
		{ "STATE_TIME",							&Actor::checkstatetime							},
		{ "TIMES_DONE",							&Actor::checktimesdone							},
		{ "MOD",								&Actor::checkmeansofdeath						},
		{ "NOISE_HEARD",						&Actor::checknoiseheard							},
		{ "PART_STATE",							&Actor::checkpartstate							},
		{ "PART_DEAD",							&Actor::checkpartdead							},
		{ "PART_FLAG",							&Actor::checkpartflag							},
		{ "NUM_SPAWNS",							&Actor::checknumspawns							},
		{ "COMMAND",							&Actor::checkcommand							},
		{ "TOUCHED",							&Actor::checktouched							},
		{ "TOUCHED_BY_PLAYER",					&Actor::checktouchedbyplayer					},
		{ "ACTIVATED",							&Actor::checkactivated							},
		{ "USED",								&Actor::checkused								},
		{ "TWITCH",								&Actor::checktwitch								},
		{ "HEALTH",								&Actor::checkhealth								},
		{ "HEALTH_PERCENT_LESS_THAN",			&Actor::checkhealthpercent						},
		{ "HEALTH_PERCENT_IN_RANGE",			&Actor::checkhealthpercentinrange				},
		{ "ON_GROUND",							&Actor::checkonground							},
		{ "IN_WATER",							&Actor::checkinwater							},
		{ "INCOMING_MELEE_ATTACK",				&Actor::checkincomingmeleeattack				},
		{ "INCOMING_RANGED_ATTACK",				&Actor::checkincomingrangedattack				},
		{ "INCOMING_PROJECTILE",				&Actor::checkincomingprojectile					},
		{ "ENEMY_STUNNED",						&Actor::checkenemystunned						},
		{ "ENEMY_IN_PATH",						&Actor::checkenemyinpath						},
		{ "STAGE",								&Actor::checkstage								},
		{ "HELD",								&Actor::checkheld								},
		{ "ENEMY_HAS_MELEE",					&Actor::checkenemymelee							},
		{ "ENEMY_HAS_RANGED",					&Actor::checkenemyranged						},
		{ "PLAYER_HAS_WEAPON",					&Actor::checkplayerranged						},
		{ "HAS_THING",							&Actor::checkhasthing							},
		{ "AT_COVER_NODE",						&Actor::checkatcovernode						},
		{ "ALLOW_HANGBACK",						&Actor::checkallowhangback						},
		{ "NAME",								&Actor::checkname								},
		{ "ANIM_NAME",							&Actor::checkanimname							},
		{ "CHECK_VAR",							&Actor::checkVar								},
		{ "CHECK_VAR_TIME_DIFFERENCE",			&Actor::checkVarTimeDifference					},
		{ "NODE_EXISTS",						&Actor::checkNodeExists							},
		{ "COVER_NODES",						&Actor::checkCoverNodes							},
		{ "SURFACE_DAMAGED",					&Actor::checkSurfaceDamaged						},
		{ "BONE_DAMAGED",						&Actor::checkBoneDamaged						},
		{ "REGION_DAMAGED",						&Actor::checkRegionDamaged						},
		{ "CAPTURED",							&Actor::checkCaptured							},
		{ "CAN_WALK_FORWARD",					&Actor::checkCanWalkForward						},
		{ "HAS_THROWOBJECT",					&Actor::checkHasThrowObject						},
		{ "ENEMY_IS_THROWOBJECT",				&Actor::checkEnemyIsThrowObject					},
		{ "TURRET_MODE",						&Actor::checkTurretMode							},
		{ "WEAPON_READY",						&Actor::checkWeaponReady						},
		{ "PLAYER_VALID",						&Actor::checkPlayerValid						},
		{ "IN_PREFERRED_RANGE",					&Actor::checkInPreferredRange 					},
		{ "IN_ABSOLUTE_RANGE",					&Actor::checkInAbsoluteRange					},
		{ "IN_AI_MODE",							&Actor::checkInAIMode							},
		{ "DISABLED",							&Actor::checkDisabled							},
		{ "CRIPPLED",							&Actor::checkCrippled							},
		{ "IN_ALCOVE",							&Actor::checkInAlcove							},
		{ "PLAYER_IN_CALL_VOLUME",				&Actor::checkPlayerInCallVolume					},
		{ "IN_CALL_VOLUME",						&Actor::checkInCallVolume						},
		{ "IS_AGGRESSIVE",						&Actor::checkIsAggressive						},
		{ "IN_CONE_OF_FIRE",					&Actor::checkInConeOfFire						},
		{ "IN_PLAYER_CONE_OF_FIRE",				&Actor::checkInPlayerConeOfFire					},
		{ "PATROL_NODE_IN_DISTANCE",			&Actor::checkPatrolWaypointNodeInDistance		},
		{ "PATH_NODE_IN_DISTANCE",				&Actor::checkPathNodeTypeInDistance				},
		{ "WEAPON_NAMED",						&Actor::checkUsingWeaponNamed					},
		{ "OUT_OF_TORSO_RANGE",					&Actor::checkOutOfTorsoRange					},
		{ "WANTS_TO_EXECUTE_PACKAGE",			&Actor::checkWantsToExecutePackage				},
		{ "EXECUTED_IN_LAST",					&Actor::checkExecutedPackageInLastTimeFrame		},
		{ "FORWARD_CLEAR",						&Actor::checkForwardDirectionClear				},
		{ "REAR_CLEAR",							&Actor::checkRearDirectionClear					},
		{ "LEFT_CLEAR",							&Actor::checkLeftDirectionClear					},
		{ "RIGHT_CLEAR",						&Actor::checkRightDirectionClear				},
		{ "LAST_STATE",							&Actor::checkLastState							},
		{ "GROUP_MEMBER_IN_RANGE",				&Actor::checkGroupMememberRange					},
		{ "ACTORTYPE",							&Actor::checkActorType							},
		{ "IS_TEAMMATE",						&Actor::checkIsTeammate							},
		{ "HAVE_ACTIVE_WEAPON",					&Actor::checkHaveActiveWeapon					},
		{ "WEAPON_IS_MELEE",					&Actor::checkWeaponIsMelee						},
		{ "WEAPON_CHANGED",						&Actor::checkWeaponChanged						},
		{ "GROUP_HAS_THIS_NAME_LESS_THAN",		&Actor::checkCountOfIdenticalNamesInGroup		},
		{ "REQUESTED_POSTURE",					&Actor::checkRequestedPosture					},
		{ "POSTURE_ANIM_DONE",					&Actor::checkPostureAnimDone					},
		{ "DAMAGE_THRESHOLD_EXCEEDED",			&Actor::checkDamageThresholdExceeded			},
		{ "ATTACKED",							&Actor::checkAttacked							},
		{ "ATTACKED_BY_PLAYER",					&Actor::checkAttackedByPlayer					},
		{ "HELPERNODE_FLAGGED_IN_RANGED" ,		&Actor::checkHelperNodeWithFlagInRange			},
		{ "ENEMY_USING_WEAPON_NAMED",			&Actor::checkEnemyWeaponNamed					},
		{ "PLAYER_USING_WEAPON_NAMED",			&Actor::checkPlayerWeaponNamed					},
		{ "GROUP_HAS_NUMATTACKERS_LESS_THAN",	&Actor::checkGroupAttackerCount					},
		{ "CURRENT_ENEMY_HAS_NUMATTACKERS_LESS_THAN",	&Actor::checkCurrentEnemyGroupAttackerCount		},
		{ "HAVE_BEST_WEAPON" ,					&Actor::checkHaveBestWeapon						},
		{ "POSTURE",							&Actor::checkPosture							},
		{ "ANY_ENEMY_IN_RANGE",					&Actor::checkAnyEnemyInRange					},
		{ "VALID_COVER_NODE_IN_RANGE",			&Actor::checkValidCoverNodeInRange				},
		{ "VALID_COMBAT_NODE_IN_RANGE",			&Actor::checkValidCombatNodeInRange				},
		{ "VALID_WORK_NODE_IN_RANGE",			&Actor::checkValidWorkNodeInRange				},
		{ "VALID_HIBERNATE_NODE_IN_RANGE",		&Actor::checkValidHibernateNodeInRange			},
		{ "VALID_PATROL_NODE_IN_RANGE",			&Actor::checkValidPatrolNodeInRange				},
		{ "VALID_CUSTOM_NODE_IN_RANGE",			&Actor::checkValidCustomNodeInRange				},
		{ "VALID_SNIPER_NODE_IN_RANGE",			&Actor::checkValidSniperNodeInRange				},
		{ "ENEMY_CAN_SEE_CURRENT_NODE",			&Actor::checkEnemyCanSeeCurrentNode				},
		{ "FOLLOW_TARGET_OUT_OF_RANGE",			&Actor::checkSpecifiedFollowTargetOutOfRange	},
		{ "WITHIN_FOLLOW_TARGET_MIN_RANGE",		&Actor::checkWithinFollowRangeMin				},
		{ "IN_THE_WAY",							&Actor::checkInTheWay							},
		{ "SHOULD_DO_ACTION",					&Actor::checkShouldDoAction						},
		{ "HAVE_ARMOR",							&Actor::checkHaveArmor							},
		{ "ALLOWED_TO_MELEE_ENEMY",				&Actor::checkAllowedToMeleeEnemy				},
		{ "CURRENT_NODE_COVERTYPE",				&Actor::checkCurrentNodeHasThisCoverType		},
		{ "BLOCKED_BY_ENEMY",					&Actor::checkBlockedByEnemy						},
		{ "ENEMY_PROJECTILE_CLOSE",				&Actor::checkEnemyProjectileClose				},
		{ "ACTIVATION_DELAY_DONE",				&Actor::checkActivationDelayTime				},
		{ "TALKING",							&Actor::checkTalking							},
		{ "ANY_ENEMIES_NEARBY",					&Actor::checkEnemiesNearby						},



		//
		// Property Conditionals for snagging data from the GPD
		//
		{ "PROP_EXISTS",						&Actor::checkPropExists							},
		{ "PROP_CHANCE",						&Actor::checkPropChance							},		
		{ "PROP_ENEMY_RANGE",					&Actor::checkPropEnemyRange						},


		// Depreciated Conditionals -- Need to be removed as soon as possible
		{ "CAN_SHOOT_ENEMY",					&Actor::checkcanshootenemy						},

		{ NULL,	NULL }
   };

//***********************************************************************************************
//
// Code for seperate parts
//
//***********************************************************************************************

void Actor::RegisterParts( Event *ev )
	{
	Entity *targetent;
	qboolean forward;
	int current_part;
	part_t *forward_part;
	part_t new_part;
	Event *event;

	targetent = ev->GetEntity( 1 );
	forward   = ev->GetInteger( 2 );

	if ( !targetent )
		return;

	// See if we should tell other parts about each other
	
	if ( forward )
		{
		// Tell all old parts about this new part and tell the new part about all of the old ones

		for ( current_part = 1 ; current_part <= parts.NumObjects() ; current_part++ )
			{
			forward_part = &parts.ObjectAt( current_part );

			if ( forward_part )
				{
				// Tell old part about new part

				event = new Event( EV_ActorRegisterParts );
				event->AddEntity( targetent );
				event->AddInteger( false );
				forward_part->ent->PostEvent( event, 0.0f );

				// Tell new part about old part

				event = new Event( EV_ActorRegisterParts );
				event->AddEntity( forward_part->ent );
				event->AddInteger( false );
				targetent->PostEvent( event, 0.0f );
				}
			}
		}

	// Add this part to our part list

	new_part.ent         = targetent;
	new_part.state_flags = 0;

	parts.AddObject( new_part );
	}

void Actor::PartName( Event *ev )
	{
	part_name = ev->GetString( 1 );
	}

void Actor::RegisterSelf( Event *ev	)
	{
	Entity *targetent;
	Actor *targetact;
	Event *event;
	part_t new_part;

	if ( target.length() > 0 )
		{
		// Get the target entity

		targetent = G_FindTarget( this, target.c_str() );

		if ( !targetent )
			return;

		// See if this target entity is a another part of ourselves

		if ( targetent->isSubclassOf( Actor ) )
			{
			targetact = (Actor *)targetent;

			if ( ( name.length() > 0 ) && ( targetact->name == name ) )
				{
				// Tell other part about ourselves

				event = new Event( EV_ActorRegisterParts );
				event->AddEntity( this );
				event->AddInteger( true );
				targetent->PostEvent( event, 0.0f );

				// Add this part to our part list

				new_part.ent         = targetent;
				new_part.state_flags = 0;
				parts.AddObject( new_part );
				}
			}
      }
	}
