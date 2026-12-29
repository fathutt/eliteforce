/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from actor.cpp/actor_ai.cpp (Actor movement, pathfinding, helper nodes and spatial queries)

#include "_pch_cpp.h"
#include "actor.h"
#include "behavior.h"
#include "behavior_core.h"
#include "behavior_combat.h"
#include "behavior_special.h"
#include "behaviors_movement.h"
#include "behaviors_follow.h"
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
#include "player_start.h"
#include "characterstate.h"
#include "weaputils.h"
#include "player.h"
#include "armor.h"
#include "groupcoordinator.h"
#include "gameplaymanager.h"
#include "teammateroster.h"
#include "talk.h"
#include "equipment.h"
#include "cloak_system.h"
#include "squad_command.h"
#include "zerog_system.h"
#include <algorithm>
#include <cctype>

//
// Name:        FallToDeathEvent()
// Parameters:  Event *ev
// Description: Allows the Actor to play a sequence of animations
//              So that it will fall from a position and die on
//              impact
//
void Actor::FallToDeathEvent(	Event *ev )
	{
	Event *e;
	
	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_FallToDeath );
		else if ( mode == ACTOR_MODE_AI )
		   SendMoveDone( ev->GetThread() );
		return;
		}
	
	StartMode( ACTOR_MODE_SCRIPT );

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}
	
	e->AddFloat( ev->GetFloat( 1 ) );
	e->AddFloat( ev->GetFloat( 2 ) );
	e->AddFloat( ev->GetFloat( 3 ) );
	e->AddString( ev->GetString( 4 ) );
	e->AddString( ev->GetString( 5 ) );
	e->AddString( ev->GetString( 6 ) );
	if (ev->NumArgs() > 6 )
		e->AddFloat( ev->GetFloat( 7 ) );

   SetBehavior( new FallToDeath, e, ev->GetThread() );
	
	}

//
// Name:        WalkTo()
// Parameters:  Event *ev
// Description: Makes an Actor WalkTo a location
//
void Actor::WalkTo (	Event *ev )
	{
	Event *e;
	//HelperNode *node;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_WalkTo );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}

	if ( ev->NumArgs() > 1 )
		e->AddString( ev->GetString( 2 ) );
	else
		e->AddString( "walk" );

	if ( ev->NumArgs() > 0 )
		{
		//If we have a helper node, let's use its origin
		//node = HelperNode::FindClosestHelperNode( *this , ev->GetString( 1 ) );	
		//if ( node )
		//	e->AddVector( node->origin );
		//else
			e->AddToken( ev->GetToken( 1 ) );
		}

	if ( ev->NumArgs() > 2 )
		{
		e->AddInteger( 0 );
		e->AddInteger( ev->GetInteger( 3 ) );
		}

	if ( ev->NumArgs() > 3 )
		{
		e->AddInteger( ev->GetInteger( 4 ) );
		}

	//SetBehavior( new GotoPathNode, e, ev->GetThread() );
	SetBehavior( new GotoSpecified, e, ev->GetThread() );
	}
//
// Name:        BlindlyFollowPath()
// Parameters:  Event *ev
// Description: Makes an Actor blindly follow a helper node path
//
void Actor::BlindlyFollowPath ( Event *ev )
{
	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
	{
		if ( mode == ACTOR_MODE_TALK )
		{
			RepostEvent( ev, EV_Actor_BlindlyFollowPath );
		}
		else if ( mode == ACTOR_MODE_AI )
		{
			SendMoveDone( ev->GetThread() );
		}
		return;
	}
	
	StartMode( ACTOR_MODE_SCRIPT );
	
	Event *e = new Event( EV_Behavior_Args );
	
	e->SetSource( ev->GetSource() );
	
	if ( ev->GetSource() == EV_FROM_SCRIPT )
	{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
	}
	
	if ( ev->NumArgs() > 0 )
	{
		e->AddString( ev->GetString( 1 ) );
	}
	else
	{
		e->AddString( "walk" );
	}
	
	if ( ev->NumArgs() > 1 )
	{
		e->AddFloat( ev->GetFloat( 2 ) );
	}
	
	if ( ev->NumArgs() > 2 )
	{
		e->AddString( ev->GetString( 3 ) );
	}
	
	SetBehavior( new FollowPathBlindly(), e, ev->GetThread() );
}

//
// Name:        FollowWayPoints()
// Parameters:  Event *ev
// Description: Makes an Actor Follow a Waypoint Chain
//
void Actor::FollowWayPoints (	Event *ev )
	{
	Event *e;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_WalkTo );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}
	
	//PathName
	e->AddString( ev->GetString( 1 ) );
	
	//Animation
	if ( ev->NumArgs() > 1 )
		e->AddString( ev->GetString( 2 ) );
	else
		e->AddString( "walk" );
	
	//StartPoint
	if ( ev->NumArgs() > 2 )
      e->AddString( ev->GetString( 3 ) );	

	SetBehavior( new GotoWayPoint, e, ev->GetThread() );
	}

//
// Name:        WalkWatch
// Parameters:  Event *ev
// Description: Makes an Actor walk to a specified location while
//              watching a Specified Entity
//
void Actor::WalkWatch (	Event *ev )
	{
	Event *e;

	if ( ev->NumArgs() < 2 )
		return;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_WalkWatch );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}

	// Get animation name

	if ( ev->NumArgs() > 2 )
		e->AddString( ev->GetString( 3 ) );
	else
		e->AddString( "walk" );

	// Get the node to walk to

	e->AddToken( ev->GetToken( 1 ) );

	// Get the entity to watch

	e->AddEntity( ev->GetEntity( 2 ) );

	SetBehavior( new GotoPathNode, e, ev->GetThread() );
	}

//
// Name:        WarpTo()
// Parameters:  Event *ev
// Description: Makes an actor warp to a specified location
//
void Actor::WarpTo ( Event *ev )
	{
	PathNode *goal_node;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_WarpTo );
		return;
		}

	if ( ev->NumArgs() > 0 )
		{
		goal_node = thePathManager.FindNode( ev->GetString( 1 ) );

		if ( goal_node )
			{
			origin = goal_node->origin;
			setOrigin( origin );

			angles = goal_node->angles;
			setAngles( angles );

			NoLerpThisFrame();
			}
		else
			{
			gi.WDPrintf( "Warpto failed : couldn't find goal node %s\n", ev->GetString( 1 ) );
			}
		}
	}

//
// Name:        PickupEnt()
// Parameters:  Event *ev
// Description: Makes the Actor Pickup the specified entity
//
void Actor::PickupEnt( Event *ev	)
	{
	Event *e;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_PickupEnt );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}

	e->AddEntity( ev->GetEntity( 1 ) );
	e->AddString( ev->GetString( 2 ) );

	SetBehavior( new PickupEntity, e, ev->GetThread() );
	}

//
// Name:        ThrowEnt()
// Parameters:  Event *ev
// Description: Makes the actor throw the specified entity
//
void Actor::ThrowEnt( Event *ev )
	{
	Event *e;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			RepostEvent( ev, EV_Actor_ThrowEnt );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}

	e->AddString( ev->GetString( 1 ) );

	SetBehavior( new ThrowEntity, e, ev->GetThread() );
	}

//
// Name:        JumpToEvent()
// Parameters:  Event *ev
// Description: Makes the Actor Jump to a specified location
//
void Actor::JumpToEvent( Event *ev )
	{
	Event *e;
	int i;
	int n;

	if ( !ModeAllowed( ACTOR_MODE_SCRIPT ) )
		{
		if ( mode == ACTOR_MODE_TALK )
			PostEvent( *ev, FRAMETIME );
		else if ( mode == ACTOR_MODE_AI )
			SendMoveDone( ev->GetThread() );
		return;
		}

	StartMode( ACTOR_MODE_SCRIPT );

	e = new Event( EV_Behavior_Args );

	e->SetSource( ev->GetSource() );

	if ( ev->GetSource() == EV_FROM_SCRIPT )
		{
		e->SetThread( ev->GetThread() );
		e->SetLineNumber( ev->GetLineNumber() );
		}

	n = ev->NumArgs();

	for( i = 1; i <= n; i++ )
		{
		e->AddToken( ev->GetToken( i ) );
		}

	SetBehavior( new JumpToPathNode, e, ev->GetThread() );
	}

//===================================================================================
// Behavior Management Functions
//   -- These Functions deal with managing the Actor's Behaviors
//===================================================================================

//
// Name:        SendMoveDone()
// Parameters:  CThread *script_thread
// Description: Notifies the script that the behavior is finished
//
void Actor::SendMoveDone( CThread *script_thread )
	{
	Event *event;

	if ( script_thread )
		{
		event = new Event( EV_MoveDone );
		event->AddEntity( this );
		script_thread->PostEvent( event, FRAMETIME );
      }
	}

//***********************************************************************************************
//
// Targeting functions
//
//***********************************************************************************************

qboolean Actor::CloseToEnemy ( const Vector &, float howclose	)
	{
		// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	if ( !IsEntityAlive( currentEnemy ) )
		{
		return false;
		}

	if ( WithinDistance( currentEnemy, howclose ) )
		{
		return true;
		}

	return false;
	}

qboolean Actor::EntityInRange ( Entity *ent,	float range, float min_height, float max_height , bool XYOnly )
	{
	float    r;
   Vector   delta , cent , enemyCent;
	float    height_diff;

	// Make sure the entity is alive

	if ( !IsEntityAlive( ent ) )
      {
		return false;
      }

	cent = centroid;
	enemyCent = ent->centroid;

	// See if the entity is in range
	if ( XYOnly )
		{
		cent.z = 0.0f;
		enemyCent.z = 0.0f;
		}

   delta = enemyCent - cent;

	if ( ( max_height != 0 ) || ( min_height != 0 ) )
		{
		height_diff = delta[ 2 ];

		if ( ( height_diff < min_height ) || ( height_diff > max_height ) )
         {
			return false;
         }

		delta[ 2 ] = 0;
		}

	r = delta * delta;

	return ( r < ( range * range ) );
	}

//***********************************************************************************************
//
// Path and node management
//
//***********************************************************************************************

PathNode *Actor::NearestNodeInPVS (	const Vector &pos	)
	{
	Vector	delta;
	PathNode	*node;
	PathNode	*bestnode = NULL;
	float		bestdist = 999999999.0f;
	float		dist;
	const int total = thePathManager.NumNodes();
	for ( int i = 0; i < total; i++ )
		{
		node = thePathManager.GetNode( i );
		if ( !node )
			continue;
		delta = node->origin - pos;
		dist = delta * delta;
		if ( dist < bestdist && gi.inPVS( node->origin, (Vector)pos ) )
			{
			bestnode = node;
			bestdist = dist;
			if ( dist < 16.0f )
				break;
			}
		}
	return bestnode;
	}

void Actor::SetPath( Path *newpath )
	{
	movementSubsystem->setPath( newpath );
	}

void Actor::ReserveNodeEvent(	Event *ev )
	{
	PathNode *node;
	Vector pos;

	pos = ev->GetVector( 1 );
	node = thePathManager.NearestNode( pos, this );

	if ( node && ( !node->entnum || ( node->entnum == entnum ) || ( node->occupiedTime < level.time ) ) )
		{
		// Mark node as occupied for a short time
		node->occupiedTime = level.time + ev->GetFloat( 2 );
		node->entnum = entnum;
		}
	}

void Actor::ReleaseNodeEvent( Event *ev )
	{
	PathNode *node;
	Vector pos;

	pos = ev->GetVector( 1 );
	node = thePathManager.NearestNode( pos, this );

	if ( node && ( node->entnum == entnum ) )
		{
		node->occupiedTime = 0;
		node->entnum = 0;
		}
	}

trace_t Actor::Trace( const Vector &end, const char *reason ) const
	{
	return Trace( origin, end, reason );
	}

trace_t Actor::Trace( const float distance, const char *reason ) const
	{
	Vector endPoint(orientation[0][0], orientation[0][1], orientation[0][2]);
	endPoint.normalize();
	endPoint *= distance;
	endPoint += origin;
	return Trace(endPoint, reason );
	}

trace_t Actor::Trace( const float angle, const float distance, const char *reason ) const
	{
	vec3_t end;
	RotatePointAroundVector( end, orientation[2], orientation[0], angle );
	Vector endPoint(end);
	endPoint.normalize();
	endPoint *= distance;
	endPoint += origin;
	return Trace(endPoint, reason );
	}

trace_t Actor::Trace( const Vector &begin, const Vector &end, const char *reason ) const
	{
	return Trace(begin, end, edict->clipmask, reason );
	}

trace_t Actor::Trace( const Vector &begin, const Vector &end, const int contentMask, const char *reason ) const
{
	Vector beginPoint;
	Vector endPoint;
	trace_t fullStepUpTrace;
	trace_t halfStepUpTrace;
	trace_t straightTrace;
	trace_t *bestTrace;
	float bestFraction;
	bool betterTrace;

	// Try the normal trace first

	beginPoint = begin + movementSubsystem->getStep();
	endPoint   = end   + movementSubsystem->getStep();

	fullStepUpTrace = G_Trace( beginPoint, mins , maxs , endPoint, this, contentMask, false, reason );

	bestTrace = &fullStepUpTrace;
	bestFraction = fullStepUpTrace.fraction;

	// If the first trace didn't work very well try it again but only step up half way

	if ( bestFraction < 1.0f || bestTrace->startsolid )
	{
		beginPoint = begin + ( movementSubsystem->getStep() / 2.0f );
		endPoint   = end   + ( movementSubsystem->getStep() / 2.0f );

		halfStepUpTrace = G_Trace( beginPoint, mins , maxs , endPoint, this, contentMask, false, reason );

		// See if this trace is the best one 

		if ( halfStepUpTrace.fraction > bestFraction && ( !halfStepUpTrace.startsolid || bestTrace->startsolid ) )
			betterTrace = true;
		else if ( !halfStepUpTrace.startsolid && bestTrace->startsolid )
			betterTrace = true;
		else
			betterTrace = false;

		if ( betterTrace )
		{
			bestTrace = &halfStepUpTrace;
			bestFraction = halfStepUpTrace.fraction;
		}
	}

	// If the second trace didn't work very well try it again but don't step up at all

	if ( bestFraction < 1.0f || bestTrace->startsolid )
	{
		beginPoint = begin;
		endPoint   = end;

		straightTrace = G_Trace( beginPoint, mins , maxs , endPoint, this, contentMask, false, reason );

		// See if this trace is the best one 

		if ( straightTrace.fraction > bestFraction && ( !straightTrace.startsolid || bestTrace->startsolid ) )
			betterTrace = true;
		else if ( !straightTrace.startsolid && bestTrace->startsolid )
			betterTrace = true;
		else
			betterTrace = false;

		if ( betterTrace )
		{
			bestTrace = &straightTrace;
			bestFraction = straightTrace.fraction;
		}
	}

	if ( g_showactortrace->integer )
	{
		G_DebugLine( bestTrace->endpos, endPoint,    1.0f, 0.0f, 0.0f, 1.0f );
		G_DebugLine( beginPoint, bestTrace->endpos , 0.0f, 0.0f, 1.0f, 1.0f );
		G_DebugLine( beginPoint, endPoint,    0.0f, 1.0f, 0.0f, 1.0f );
	}

	return *bestTrace;
}

//***********************************************************************************************
//
// Script conditionals
//
//***********************************************************************************************

void Actor::IfEnemyVisibleEvent( Event *ev )
	{
   	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();

	if ( currentEnemy )
		ev->ReturnInteger( sensoryPerception->CanSeeEntity( this , currentEnemy, true, true ) );	
	else
		ev->ReturnInteger( false );

	
	}

void Actor::IfNearEvent( Event *ev )
	{
	CThread        *thread;
	Entity			*ent;
	Entity			*bestent;
	float				bestdist;
	float				dist;
	str				name;
   Vector         delta;
	float				distance;
	TargetList		*tlist;
	int				n;
	int				i;

	thread = ev->GetThread();
	assert( thread );
	if ( !thread )
		{
		return;
		}

	name = ev->GetString( 1 );
	distance = ev->GetFloat( 2 );

	if ( name[ 0 ] == '*' )
		{
		ent = ev->GetEntity( 1 );
      ev->ReturnInteger( WithinDistance( ent, distance ) );
		}
	else if ( name[ 0 ] == '$' )
		{
		bestent = NULL;
		bestdist = distance * distance;

		tlist = world->GetTargetList( str( &name[ 1 ] ) );
		n = tlist->list.NumObjects();
		for( i = 1; i <= n; i++ )
			{
			ent = tlist->list.ObjectAt( i );
         delta = centroid - ent->centroid;
			dist = delta * delta;
			if ( dist <= bestdist )
				{
				bestent = ent;
				bestdist = dist;
				}
			}

      ev->ReturnInteger( ( bestent != NULL ) );
		}
	else
		{
		bestent = NULL;
		bestdist = distance * distance;

		ent = NULL;

		for( ent = findradius( ent, origin, distance ) ; ent ; ent = findradius( ent, origin, distance ) )
			{
			if ( ent->inheritsFrom( name.c_str() ) )
				{
            delta = centroid - ent->centroid;
			   dist = delta * delta;
				if ( dist <= bestdist )
					{
					bestent = ent;
					bestdist = dist;
					}
				}
			}

      ev->ReturnInteger( bestent != NULL );
		}
	}

void Actor::IfCanHideAtEvent( Event *ev )
	{
	PathNode *node;
	Vector pos;
	CThread *thread;
   bool result;

	thread = ev->GetThread();
	assert( thread );
	if ( !thread )
		{
		return;
		}

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	pos = ev->GetVector( 1 );
	node = thePathManager.NearestNode( pos, this );

   result = false;
	if ( sensoryPerception )
		{
		if ( node && ( node->nodeflags & ( AI_DUCK | AI_COVER ) ) && 
			!sensoryPerception->CanSeeEntity( pos , currentEnemy , true , true ) )
			{
			if ( !node->entnum || ( node->entnum == entnum ) || ( node->occupiedTime < level.time ) )
				{
				result = true;
				}
			}
		}

   ev->ReturnInteger( result );
	}

void Actor::IfEnemyWithinEvent( Event *ev	)
	{
		// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		{
      ev->ReturnInteger( false );
		return;
		}

   ev->ReturnInteger( WithinDistance( currentEnemy, ev->GetFloat( 1 ) ) );
	}

//***********************************************************************************************
//
// Movement functions
//
//***********************************************************************************************

void Actor::SimplePathfinding( Event * )
	{
	SetActorFlag( ACTOR_FLAG_SIMPLE_PATHFINDING, true );
	}

void Actor::SetCanWalkOnOthers( Event * )
   {
   SetActorFlag( ACTOR_FLAG_CAN_WALK_ON_OTHERS, true );
   }

void Actor::SetFeetWidth( Event *ev )
   {
   feet_width = ev->GetFloat( 1 );
   }

void Actor::ForwardSpeedEvent( Event *ev )
   {
   movementSubsystem->setForwardSpeed( ev->GetFloat( 1 ) );
   }

void Actor::SwimEvent( Event * )
   {
   flags &= ~FL_FLY;
   flags |= FL_SWIM;
   }

void Actor::FlyEvent( Event *ev )
   {
	if ( ev->NumArgs() == 0 )
		{
		// Turn flying on
		flags &= ~FL_SWIM;
		flags |= FL_FLY;		
		}
	else
		{
		if ( ev->GetBoolean( 1 ) )
			{
			// Turn flying on
			flags &= ~FL_SWIM;
			flags |= FL_FLY;			
			}
		else
			{
			// Turn flying off
			flags &= ~FL_FLY;
			}
		}
   }

void Actor::NotLandEvent( Event * )
   {
   flags &= FL_SWIM | FL_FLY;
   }

//===================================================================================
// Private Functions
//===================================================================================

//
// Name:        _dropActorToGround()
// Parameters:  None
// Description: Tries to drop the actor to the ground
//
void Actor::_dropActorToGround()
	{
	trace_t	trace;
	Vector	end;
   Vector   start;
	qboolean stuck;
	str      actor_name;
	
	stuck = false;

   start = origin + Vector( "0 0 1" );
   end = origin;
	end[ 2 ] -= 16;

	
	//trace = G_Trace( start, mins, maxs, end, this, MASK_SOLID, false, "Actor::start" );
	trace = G_Trace( start, mins, maxs, end, this, edict->clipmask, false, "Actor::start" );

	if ( trace.startsolid || trace.allsolid )
		stuck = true;
	else if ( !( flags & FL_FLY ) )
		{
		setOrigin( trace.endpos );
		groundentity = trace.ent;
		}

	if ( name.length() )
		actor_name = name;
	else
		actor_name = getClassID();

	if ( trace.fraction == 1 && movetype == MOVETYPE_STATIONARY && !GetActorFlag( ACTOR_FLAG_IGNORE_OFF_GROUND_WARNING ) )
		gi.WDPrintf( "%s (%d) off of ground at '%5.1f %5.1f %5.1f'\n", actor_name.c_str(), entnum, origin.x, origin.y, origin.z );
	
	if ( stuck && !GetActorFlag( ACTOR_FLAG_IGNORE_STUCK_WARNING ) )
		{
		groundentity = world->edict;
		gi.WDPrintf( "%s (%d) stuck in world at '%5.1f %5.1f %5.1f'\n", actor_name.c_str(), entnum, origin.x, origin.y, origin.z );
		}

	SetActorFlag( ACTOR_FLAG_HAVE_MOVED, false );

	last_origin = origin;
	last_ground_z = origin.z;
	}

qboolean Actor::_isWorkNodeValid( PathNode *node )
   {
   WorkTrigger *target = NULL;

	if ( node->targetEntity )
		{
		Entity *entity = node->targetEntity;

		if( entity->isSubclassOf( WorkTrigger ) )
		   {
			target = (WorkTrigger*)entity;
         
         //If it's not reserved, but still marked as occupied -- Don't go
         if ( node->occupiedTime > level.time && !target->isReserved() )
            return false;

         if ( target->isAllowedToWork( targetname , entnum ) )
            return true;
		   }
		}

   /* if ( node->target )
		{
		str targetName;
		targetName = node->target;

		if ( targetName.length() > 0 )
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

	         if( ent_in_range->isSubclassOf( WorkTrigger ) )
		         {
		         if (!Q_stricmp(ent_in_range->targetname.c_str() , targetName.c_str() ))
			         {
			         target = (WorkTrigger*)ent_in_range;
                  
                  //If it's not reserved, but still marked as occupied -- Don't go
                  if ( node->occupiedTime > level.time && !target->isReserved() )
                     return false;

                  if ( target->isAllowedToWork( targetname , entnum ) )
                     return true;

			         }
		         }
	         }

			}
	} */
   
   if ( !target )
      return true;

   return false;
   }

qboolean Actor::_FleeNodeInDistance( float dist )
   {
   int wtf;
   wtf = (int)(lastPathCheck_Flee + HACK_PATH_CHECK);
   
   if ( wtf >= level.time )
      return false;
   
   lastPathCheck_Flee = level.time + HACK_PATH_CHECK + G_Random();
   
  
   Vector delta;
   Vector pos;
   Vector nodeOrigin;
   
	for ( int i = 1 ; i <= thePathManager.NumberOfSpecialNodes(); i++ )   
	{   
		PathNode *node = thePathManager.GetSpecialNode( i );		
         
         pos = origin;
         pos.z += 80;

         nodeOrigin = node->origin;

         if (!sensoryPerception->CanSeePosition( pos , nodeOrigin , true , true ) )
            continue;

 	         if ( node && ( node->nodeflags & ( AI_FLEE ) ) &&
			      ( ( node->occupiedTime <= level.time ) ) && ( node->entnum == 0 || node->entnum == entnum ) )
			      {
               delta = node->origin - origin;

               if ( delta.length() <= dist )
                  return true;
	      
			      }
      
		}

   return false;
   }

qboolean Actor::_WorkNodeInDistance( float dist )
   {  
    int wtf;
   wtf = (int)(lastPathCheck_Work + HACK_PATH_CHECK);
   
   if ( wtf >= level.time )
      return false;
   
   lastPathCheck_Work = level.time + G_Random();

   Vector delta;
   Vector pos;
   Vector nodeOrigin;

	for ( int i = 1 ; i <= thePathManager.NumberOfSpecialNodes(); i++ )   
	{   
		PathNode *node = thePathManager.GetSpecialNode( i );		

         pos = origin;
         pos.z += 80;
     
         nodeOrigin = node->origin;

         if (!sensoryPerception->CanSeePosition( pos , nodeOrigin , true , true ) )
            continue;
         
 	         if ( node && ( node->nodeflags & ( AI_WORK ) ) &&
			      ( ( node->occupiedTime <= level.time ) ) && ( node->entnum == 0 || node->entnum == entnum ) )
			      {
               if ( !_isWorkNodeValid( node ) )
                  continue;
         
               delta = node->origin - origin;

               if ( delta.length() <= dist )
                  return true;
	      
			      }

      
		}

   return false;
   }

void Actor::SetMovementMode( Event *ev )
   {
   str modeType;
   modeType = ev->GetString( 1 );

   if ( !Q_stricmp( "normal" , modeType.c_str()  ) )
      movementSubsystem->setMovementType( MOVEMENT_TYPE_NORMAL );
   else if ( !Q_stricmp( "anim" , modeType.c_str() ) )
      movementSubsystem->setMovementType( MOVEMENT_TYPE_ANIM );   
   }

void Actor::SetNodeID( Event *ev )
   {
   currentHelperNode.nodeID = ev->GetInteger( 1 );
   }

void Actor::SetFollowTarget( Event *ev )
   {
   Entity *ent;
   ent = NULL;

   ent = ev->GetEntity( 1 );

   if ( ent )
      followTarget.specifiedFollowTarget = ent;
   }

void Actor::SetSteeringDirectionPreference( Event *ev )
   {
	str preference = ev->GetString( 1 );
	if ( preference == "steer_left_always" )
		{
		_steeringDirectionPreference = STEER_LEFT_ALWAYS;
		}
	else if ( preference == "steer_randomly" )
		{
		_steeringDirectionPreference = STEER_RANDOMLY;
		}
	else if ( preference == "steer_best" )
		{
		_steeringDirectionPreference = STEER_RANDOMLY;
		}
	else 
		{
		_steeringDirectionPreference = STEER_RIGHT_ALWAYS;
		}
   }

void Actor::SetFollowRange( Event *ev )
   {
   followTarget.maxRangeIdle = ev->GetFloat( 1 );
   }

void Actor::SetFollowRangeMin( Event *ev )
	{
	followTarget.minRangeIdle = ev->GetFloat( 1 );
	}

void Actor::SetFollowCombatRange( Event *ev )
{
	followTarget.maxRangeCombat = ev->GetFloat( 1 );
}

void Actor::SetFollowCombatRangeMin( Event *ev )
{
	followTarget.minRangeCombat = ev->GetFloat( 1 );
}

//--------------------------------------------------------------
// Name:		StrictlyFollowPath()
// Class:		Actor
//
// Description:	Appropriately sets the ACTOR_FLAG_STRICTLY_FOLLOW_PATHS flag
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::StrictlyFollowPath( Event *ev )
{
	SetActorFlag( ACTOR_FLAG_STRICTLY_FOLLOW_PATHS , ev->GetBoolean( 1 ) );
}

//--------------------------------------------------------------
// Name:		HelperNodeCommand()
// Class:		Actor
//
// Description:	Takes the event from the helper node
//				and passes it on to the behavior for
//				it to deal with
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::HelperNodeCommand( Event * )
{
}

void Actor::UnreserveCurrentHelperNode( Event * )
{
	UnreserveCurrentHelperNode();
}

void Actor::UnreserveCurrentHelperNode()
{
	if ( currentHelperNode.node )
		currentHelperNode.node->UnreserveNode();
}

void Actor::SetBounceOffVelocity( Event *ev )
{
	bounce_off_velocity = ev->GetFloat( 1 );
}

void Actor::TouchTriggers( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_TOUCH_TRIGGERS, ev->GetBoolean( 1 ) );
	}

void Actor::IgnoreWater( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_IGNORE_WATER, ev->GetBoolean( 1 ) );
	}

void Actor::SetNotAllowedToKill( Event * )
	{
	SetActorFlag( ACTOR_FLAG_ALLOWED_TO_KILL, false );
	}

void Actor::IgnorePlacementWarning( Event *ev )
	{
	str warning;

	warning = ev->GetString( 1 );

	if ( warning == "stuck" )
		SetActorFlag( ACTOR_FLAG_IGNORE_STUCK_WARNING, true );
	else if ( warning == "off_ground" )
		SetActorFlag( ACTOR_FLAG_IGNORE_OFF_GROUND_WARNING, true );
	}

void Actor::SetBounceOff( Event * )
	{
	SetActorFlag( ACTOR_FLAG_BOUNCE_OFF, true );
	}

void Actor::BounceOffEvent( Event *ev )
	{
	Vector object_origin;
	Vector object_angles;

	if ( bounce_off_effect.length() )
		{
		object_origin = ev->GetVector( 1 );

		//Calculate Angles as being a Vector from the centroid to point of impact;
		object_angles = object_origin - centroid;
		object_angles.toAngles();

		SpawnEffect( bounce_off_effect , object_origin, object_angles , 5.0f );		
		}
	}

void Actor::SetBounceOffEffect( Event *ev )
	{
	bounce_off_effect = ev->GetString( 1 );
	}

void Actor::Pickup( Event *ev )
   {
	str tag_name;
	int tag_num;
	Vector new_angles;

	tag_name = ev->GetString( 1 );
	tag_num  = gi.Tag_NumForName( edict->s.modelindex, tag_name.c_str() );

	new_angles = Vector(0, 0, 0);

	if ( pickup_ent )
		{
		pickup_ent->setAngles( new_angles );
		pickup_ent->attach( entnum, tag_num );
		}
	}

void Actor::Throw( Event *ev )
   {
	int i;
	int num;
	Entity *child;
	Vector pos;
	Vector forward;
	str tag_name;
	int tag_num;

	tag_name = ev->GetString( 1 );
	tag_num  = gi.Tag_NumForName( edict->s.modelindex, tag_name.c_str() );

	if ( bind_info )
		{
		for ( i=0,num = bind_info->numchildren; i < MAX_MODEL_CHILDREN; i++ )
			{
			if ( bind_info->children[i] == ENTITYNUM_NONE )
				{
				continue;
				}

			child = ( Entity * )G_GetEntity( bind_info->children[i] );

			if ( child->edict->s.tag_num == tag_num )
				{
				child->detach();

				child->setSolidType( SOLID_BBOX );

				child->setAngles( angles );

				child->groundentity = NULL;

				tag_num = gi.Tag_NumForName( edict->s.modelindex, tag_name.c_str() );
				GetTag( tag_num, &pos, &forward );

				child->velocity = orientation[0];
				child->velocity *= 500.0f;

				child->velocity.z = 400.0f;
				}

			num--;

			if ( !num )
				break;
			}
		}
	}

void Actor::SolidMask( Event * )
	{
	edict->clipmask = MASK_MONSTERSOLID;
	}

void Actor::IgnoreMonsterClip( Event * )
	{
	edict->clipmask &= ~CONTENTS_MONSTERCLIP;
	}

void Actor::NotSolidMask( Event * )
	{
	edict->clipmask = MASK_SOLID;
	}

void Actor::NoMask( Event * )
	{
	edict->clipmask = 0;
	}

void Actor::ResetMoveDir( Event * )
   {
   Vector newForward;
   angles.AngleVectors( &newForward );

   movementSubsystem->setMoveDir( newForward );
   }

void Actor::SetMask( Event *ev )
	{
	str mask_name;

	mask_name = ev->GetString( 1 );

	if ( mask_name == "monstersolid" )
		edict->clipmask = MASK_MONSTERSOLID;
	else if ( mask_name == "deadsolid" )
		edict->clipmask = MASK_DEADSOLID;
	else if ( mask_name == "none" )
		edict->clipmask = 0;
	else if ( mask_name == "pathsolid" )
		edict->clipmask = MASK_PATHSOLID;
	else
		gi.WDPrintf( "Unknown mask name - %s\n", mask_name.c_str() );
	}

void Actor::setSize( Vector min, Vector max )
	{
   Sentient::setSize( min * edict->s.scale, max * edict->s.scale );
   }

qboolean Actor::GetClosestTag( const str &tag_name, int number_of_tags, const Vector &target, Vector *orig )
	{
	str temp_tag_name;
	Vector temp_orig;
	Vector diff;
	float dist;
	float best_dist = -1;
	qboolean found = false;
	int i;
	char number[5];

	if ( number_of_tags == 1 )
      {
		return GetTag( tag_name.c_str(), orig );
      }

	for( i = 1 ; i <= number_of_tags ; i++ )
		{
		snprintf( number, sizeof( number ), "%d", i );

		temp_tag_name = tag_name + str( number );

		if ( GetTag( temp_tag_name.c_str(), &temp_orig ) )
			{
			diff = target - temp_orig;
			dist = diff * diff;

			if ( ( dist < best_dist ) || ( best_dist < 0 ) )
				{
				best_dist = dist;
				found = true;
				*orig = temp_orig;
				}
			}
		}

	return found;
	}

qboolean Actor::CheckBottom( void )
	{
	//Vector	test_mins, test_maxs;
	Vector	start, stop;
	trace_t	trace;
	int		x, y;
	int		corners_ok;
	int		middle_ok;
	float		width;
	int			mask;

	width = maxs[0];

	// First see if the origin is on a solid (this is the really simple test)

	start = origin - Vector( 0.0f, 0.0f, 1.0f );

	if ( gi.pointcontents( start, 0 ) == CONTENTS_SOLID )
		return true;

	// Next see if at least 3 corners are on a solid (this is the simple test)

	corners_ok = 0;

	start[ 2 ] = absmin[ 2 ] - 1.0f;

	for( x = 0; x <= 1; x++ )
		{
		for( y = 0; y <= 1; y++ )
			{
			start[ 0 ] = x ? absmax[ 0 ] : absmin[ 0 ];
			start[ 1 ] = y ? absmax[ 1 ] : absmin[ 1 ];

			if ( gi.pointcontents( start, 0 ) == CONTENTS_SOLID )
				corners_ok++;
			}
		}

	if ( corners_ok >= 3 )
		return true;

	// Next do the hard test

	corners_ok = 0;
	middle_ok = 0;

	// Test the origin (if it is close to ground is a plus)

	start = origin;
	stop = start - Vector( 0.0f, 0.0f, width ); // Test down as far as the actor is wide

	// Build the correct mask (the actor's normal mask without body)

	mask = edict->clipmask & ~CONTENTS_BODY;

	trace = G_Trace( start, vec_zero, vec_zero, stop, this, mask, false, "CheckBottom 1" );

	if ( trace.fraction < 1.0f && trace.plane.normal[2] > .7f )
		middle_ok = 1;

	// Test all of the corners

	for( x = 0; x <= 1; x++ )
		{
		for( y = 0; y <= 1; y++ )
			{
			start[ 0 ] = x ? absmax[ 0 ] : absmin[ 0 ];
			start[ 1 ] = y ? absmax[ 1 ] : absmin[ 1 ];
			start[ 2 ] = origin[ 2 ];

			stop = start - Vector( 0.0f, 0.0f, 2.0f * width );

			trace = G_Trace( start, vec_zero, vec_zero, stop, this, mask, false, "CheckBottom 2" );

			if ( ( trace.fraction < 1.0f ) && ( trace.plane.normal[2] > .7f ) )
				corners_ok++;

			if ( ( middle_ok && corners_ok >= 1 ) || ( corners_ok >= 3 ) )
				return true;
			}
		}

	return false;
	}

void Actor::PickupThrowObject( Event *ev )
	{
	
	Entity *ent;
	str bone;

	ent = (Entity*)enemyManager->GetAlternateTarget();
	if (!ent->isSubclassOf(ThrowObject) )
		return;
	
	ThrowObject* tobj = 0;
	tobj = (ThrowObject*)ent;

	if (!tobj) return;
	
	bone = ev->GetString( 1 );
	tobj->Pickup(this , bone );
	haveThrowObject = true;
	
	}

void Actor::TossThrowObject( Event *ev	)
	{
	// Due to the changes with enemy management, throw object stuff no longer works!!!
	ThrowObject* tobj = 0;
	float speed = 0;
	float gravity = 1;
	float damage = 25;
	
	Entity* currentEnt;
	currentEnt = enemyManager->GetCurrentEnemy();
	if ( !currentEnt )
		return;

	tobj = (ThrowObject*)(Entity*)enemyManager->GetAlternateTarget();
	if(!tobj || !currentEnt->isSubclassOf(Sentient)) return;
	
	speed = ev->GetFloat( 1 );
	gravity = ev->GetFloat( 2 );
	if (ev->NumArgs() > 2 )
		damage = ev->GetFloat( 3 );
	
	//Throw requires a Sentient Pointer, so we need to cast.  However, we should
	//probably look into changing Throw to take an entity instead
	tobj->Throw(this, speed , (Sentient*)currentEnt , gravity, damage );
		
	}

void Actor::AttachCurrentEnemy( Event *ev	)
	{
	Actor *act = 0;
	Vector offset;
	str bone;
	int tagnum;

	bone = ev->GetString( 1 );
	offset = ev->GetVector( 2 );
	tagnum = gi.Tag_NumForName( this->edict->s.modelindex, bone );
	
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( !currentEnemy->isSubclassOf( Actor ) )
		return;

	act = (Actor*)(Entity*)currentEnemy;

	if ( act )
		{
		act->attach(this->entnum , tagnum , false , offset );
	   haveAttached = true;
		}
	}

void Actor::AttachActor( Event *ev )	
	{
	Actor* new_actor = 0;
	new_actor = new Actor;

	if ( !new_actor )
		return;
	
	str modelName = ev->GetString( 1 );
	str targetName = ev->GetString( 2 );
	str bone = ev->GetString( 3 );
	Vector offset;

	new_actor->setModel( modelName );
	new_actor->SetTargetName( targetName.c_str() );

	if ( ev->NumArgs() > 3 )
		offset = ev->GetVector( 4 );

	int tagnum = gi.Tag_NumForName( this->edict->s.modelindex, bone );

	new_actor->attach(this->entnum , tagnum , false , offset );	

	}

void Actor::SetEnemyAttached( Event *ev )
	{
   haveAttached = ev->GetBoolean( 1 );
	}

void Actor::AttachModelToTag( const str &modelName , const str &tagName )
	{
	Event *attach_event;
	attach_event = new Event( EV_AttachModel );

	attach_event->AddString( modelName );
	attach_event->AddString( tagName );
	PostEvent( attach_event, 0.0f );
	}

void Actor::DetachModelFromTag( const str &tagName )
	{
	Event *detach_event;
	detach_event = new Event( EV_RemoveAttachedModel );
	
	detach_event->AddString( tagName );
	PostEvent ( detach_event, 0.0f );
	}

//==============================================
// Sensory Perception Initilization 
//==============================================

void Actor::SetFOV( Event *ev )
	{
	sensoryPerception->SetFOV( ev->GetFloat( 1 ) );	
	}

void Actor::SetVisionDistance( Event *ev )
   {
   sensoryPerception->SetVisionDistance( ev->GetFloat( 1 ) );
	}

//
// Name:        SetAbsoluteMax()
// Parameters:  Event *ev
// Description: Sets an absoluteMax variable that can be used to "leash" 
//              an actor to an entity
//
void Actor::SetAbsoluteMax( Event *ev )
	{
	absoluteMax = ev->GetFloat( 1 );
	}

//
// Name:        SetAbsoluteMin()
// Parameters:  Event *ev
// Description: Sets an absoluteMin variable that can be used to "leash" 
//              an actor to an entity
//
void Actor::SetAbsoluteMin( Event *ev )
	{
	absoluteMin = ev->GetFloat( 1 );
	}

//
// Name:        SetPreferredMax()
// Parameters:  Event *ev
// Description: Sets a preferredMax variable that can be used to "leash" 
//              an actor to an entity
//
void Actor::SetPreferredMax( Event *ev )
	{
	preferredMax = ev->GetFloat( 1 );
	}

//
// Name:        SetPreferredMin()
// Parameters:  Event *ev
// Description: Sets a preferredMin variable that can be used to "leash" 
//              an actor to an entity
//
void Actor::SetPreferredMin( Event *ev )
	{
   preferredMin = ev->GetFloat( 1 );
	}

void Actor::SetAimLeadFactors( Event *ev )
	{
	minLeadFactor = ev->GetFloat( 1 );
	maxLeadFactor = ev->GetFloat( 2 );
	}

namespace
{
bool StrContainsNoCase( const char* haystack, const char* needle )
{
	if ( !haystack || !needle || !*needle )
	{
		return false;
	}
	for ( const char* p = haystack; *p; ++p )
	{
		size_t i = 0;
		while ( needle[i] != '\0' && p[i] != '\0' &&
				std::tolower( static_cast<unsigned char>( p[i] ) ) ==
				std::tolower( static_cast<unsigned char>( needle[i] ) ) )
		{
			++i;
		}
		if ( needle[i] == '\0' )
		{
			return true;
		}
	}
	return false;
}
} // namespace

bool Actor::IsScriptedPriorityLocked() const
{
	if ( mode == ACTOR_MODE_SCRIPT || GetActorFlag( ACTOR_FLAG_DIALOG_PLAYING ) )
	{
		return true;
	}
	if ( currentMasterState && !Q_stricmp( currentMasterState->getName(), "SCRIPTED" ) )
	{
		return true;
	}
	return false;
}

bool Actor::IsBorgActor() const
{
	return StrContainsNoCase( getArchetype().c_str(), "borg" ) ||
		   StrContainsNoCase( model.c_str(), "borg" ) ||
		   StrContainsNoCase( targetname.c_str(), "borg" );
}

void Actor::EnterUnconsciousStun( float durationSec )
{
	if ( deadflag )
	{
		return;
	}
	_stunnedUnconscious = true;
	health = std::max( health, 1.0f );
	SetActorFlag( ACTOR_FLAG_STUNNED, true );
	stunned_end_time = level.time + durationSec;
	takedamage = DAMAGE_NO;
	enemyManager->ClearCurrentEnemy();
	EndAllBehaviors();
	TurnAIOff();
	startStasis();
	PostEvent( EV_StopStasis, durationSec );
}

void Actor::EnterActorDowned()
{
	_downedState = true;
	deadflag = DEAD_NO;
	health = 1.0f;
	takedamage = DAMAGE_NO;
	velocity = vec_zero;
	edict->s.eFlags |= hz_sim::kEfActorDowned;
	enemyManager->ClearCurrentEnemy();
	EndAllBehaviors();
	TurnAIOff();
	const int slot = hz_sim::SquadCommandManager::Get().FindSlotByEntNum( entnum );
	if ( slot >= 0 )
	{
		hz_sim::SquadCommandManager::Get().SetMemberDowned( slot, true );
	}
}

void Actor::ReviveActorFromDowned()
{
	if ( !_downedState )
	{
		return;
	}
	_downedState = false;
	deadflag = DEAD_NO;
	health = std::max( 45.0f, max_health * 0.45f );
	takedamage = DAMAGE_AIM;
	edict->s.eFlags &= ~hz_sim::kEfActorDowned;
	TurnAIOn();
	const int slot = hz_sim::SquadCommandManager::Get().FindSlotByEntNum( entnum );
	if ( slot >= 0 )
	{
		hz_sim::SquadCommandManager::Get().SetMemberDowned( slot, false );
	}
}

void Actor::UpdateHazardCloakAndZeroG( float dt )
{
	auto& cloak = hz_sim::CloakSystemManager::Get();
	cloak.SyncEntityFlags( entnum, edict->s.eFlags, edict->s.renderfx, edict->s.alpha );

	const bool isMoving = ( velocity.lengthSquared() > 25.0f ) || GetActorFlag( ACTOR_FLAG_HAVE_MOVED );
	if ( cloak.StepAcousticTrail( entnum, dt, isMoving ) )
	{
		vec3_t soundPos = { origin.x, origin.y, origin.z };
		gi.Sound( &soundPos, entnum, CHAN_BODY, "snd_step", 0.22f, 220.0f, 1.0f, qfalse );
	}

	const float pos[3] = { origin.x, origin.y, origin.z };
	const auto& zg = hz_sim::ZeroGSystem::Get();
	const bool inZeroG = zg.IsPointInZeroG( pos );
	const bool inVacuum = zg.IsPointInVacuum( pos );

	const bool hasMagBoots = IsBorgActor() || ( actortype == IS_TEAMMATE || actortype == IS_FRIEND );
	if ( zg.ShouldEntityFloat( pos, hasMagBoots ) )
	{
		float pullVel[3]{};
		if ( zg.ComputeBreachPull( pos, pullVel ) )
		{
			velocity.x += pullVel[0] * std::max( dt, 0.01f );
			velocity.y += pullVel[1] * std::max( dt, 0.01f );
			velocity.z += pullVel[2] * std::max( dt, 0.01f );
		}
		// Counteract gravity for unbooted actors floating in Zero-G zones.
		if ( !deadflag )
		{
			groundentity = nullptr;
			velocity.z = std::clamp( velocity.z + ( sv_gravity->value * 0.90f * std::max( dt, 0.01f ) ), -80.0f, 36.0f );
		}
	}

	if ( IsBorgActor() )
	{
		if ( inZeroG || inVacuum )
		{
			edict->s.eFlags |= hz_sim::kEfMagBootsActive;
		}
		else
		{
			edict->s.eFlags &= ~hz_sim::kEfMagBootsActive;
		}
	}
	else if ( actortype == IS_TEAMMATE || actortype == IS_FRIEND )
	{
		if ( inZeroG || inVacuum )
		{
			edict->s.eFlags |= ( hz_sim::kEfMagBootsActive | hz_sim::kEfSuitShieldActive );
			if ( level.time >= _nextZeroGWarnTime )
			{
				_nextZeroGWarnTime = level.time + 12.0f;
				Chatter( "snd_suit_warning", 100.0f, 0.8f );
			}
			std::vector<hz_sim::BreachHazardSphere> hazards;
			zg.GetActiveBreachHazards( hazards );
			for ( const hz_sim::BreachHazardSphere& h : hazards )
			{
				const Vector delta = origin - Vector( h.origin[0], h.origin[1], h.origin[2] );
				const float safeDist = h.radius + 96.0f;
				const float distSq = delta.lengthSquared();
				if ( distSq < safeDist * safeDist && distSq > 1.0f )
				{
					Vector away = delta;
					away.z = 0.0f;
					away.normalize();
					velocity += away * ( 180.0f * std::max( dt, 0.01f ) );
				}
			}
		}
		else
		{
			edict->s.eFlags &= ~( hz_sim::kEfMagBootsActive | hz_sim::kEfSuitShieldActive );
		}
	}

	if ( actortype == IS_TEAMMATE )
	{
		auto& sq = hz_sim::SquadCommandManager::Get();
		const int slot = sq.FindSlotByEntNum( entnum );
		if ( slot >= 0 )
		{
			sq.SetMemberScripted( slot, IsScriptedPriorityLocked() );
		}
		if ( _downedState )
		{
			edict->s.eFlags |= hz_sim::kEfActorDowned;
		}
		else
		{
			edict->s.eFlags &= ~hz_sim::kEfActorDowned;
		}
	}
}
