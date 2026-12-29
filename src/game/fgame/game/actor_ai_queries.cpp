/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from actor_ai.cpp (Actor state-machine conditional queries)

#include "_pch_cpp.h"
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

qboolean Actor::checkInConeOfFire( Conditional & )
   {
   return GetActorFlag( ACTOR_FLAG_IN_CONE_OF_FIRE );
   }

qboolean Actor::checkInPlayerConeOfFire( Conditional & )
{
	return GetActorFlag( ACTOR_FLAG_IN_PLAYER_CONE_OF_FIRE );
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

qboolean Actor::checkbehaviorsuccess( Conditional & )
   {
   if ( behaviorCode == BEHAVIOR_SUCCESS )
      return true;

   return false;
   }

qboolean Actor::checkbehaviorfailed( Conditional & )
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


qboolean Actor::checkLastState( Conditional &condition )
   {
   str lastStateName;
   lastStateName = condition.getParm( 1 );

   if ( !Q_stricmp( lastStateName.c_str() , lastState->getName() ) )
      return true;
   else
      return false;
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

qboolean Actor::checkIsTeammate( Conditional & )
{
	if ( actortype == IS_TEAMMATE )
		return true;
	else
		return false;
}

qboolean Actor::checkHaveActiveWeapon( Conditional & )
{
	return combatSubsystem->HaveWeapon();
}

qboolean Actor::checkWeaponIsMelee( Conditional & )
{
	return combatSubsystem->WeaponIsFireType( FT_MELEE );
}

qboolean Actor::checkWeaponChanged( Conditional & )
{
	return ( state_flags & STATE_FLAG_CHANGED_WEAPON );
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

qboolean Actor::checkCanAttackEnemy(Conditional &)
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
qboolean Actor::checkPostureAnimDone( Conditional & )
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
qboolean Actor::checkDamageThresholdExceeded( Conditional & )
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

qboolean Actor::checkAttacked( Conditional & )
{
	return checkAttacked();
}

qboolean Actor::checkAttacked()
{
	return state_flags & STATE_FLAG_ATTACKED;	
}

qboolean Actor::checkAttackedByPlayer( Conditional & )
{
	return checkAttackedByPlayer();
}

qboolean Actor::checkAttackedByPlayer()
{
	return state_flags & STATE_FLAG_ATTACKED_BY_PLAYER;
}

qboolean Actor::checkShowPain( Conditional & )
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

qboolean Actor::checkHaveBestWeapon( Conditional & )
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

qboolean Actor::checkEnemyCanSeeCurrentNode( Conditional & )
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

qboolean Actor::checkSpecifiedFollowTargetOutOfRange( Conditional & )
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


qboolean Actor::checkHaveArmor( Conditional & )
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

qboolean Actor::checkWithinFollowRangeMin( Conditional & )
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

qboolean Actor::checkAllowedToMeleeEnemy( Conditional & )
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

qboolean Actor::checkSteeringFailed( Conditional & )
{
	return ( state_flags & STATE_FLAG_STEERING_FAILED );
}

qboolean Actor::checkHavePathToEnemy( Conditional & )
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

qboolean Actor::checkBlockedByEnemy( Conditional & )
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

qboolean Actor::checkEnemyProjectileClose( Conditional & )
{
	return checkEnemyProjectileClose();
}

qboolean Actor::checkEnemyProjectileClose()
{
	return ( state_flags & STATE_FLAG_ENEMY_PROJECTILE_CLOSE );
}

qboolean Actor::checkActivationDelayTime( Conditional & )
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

qboolean Actor::checkTalking( Conditional & )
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
