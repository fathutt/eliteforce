/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from player.cpp/player_systems.cpp (Player entity use, targeting, dialog, objectives and vehicles)

#include <vector>
#include "_pch_cpp.h"
#include "entity.h"
#include "player.h"
#include "worldspawn.h"
#include "weapon.h"
#include "trigger.h"
#include "scriptmaster.h"
#include "path.h"
#include "navigate.h"
#include "misc.h"
#include "gravpath.h"
#include "armor.h"
#include "inventoryitem.h"
#include "gibs.h"
#include "actor.h"
#include "object.h"
#include "characterstate.h"
#include "weaputils.h"
#include "body.h"
#include "equipment.h"
#include "powerups.h"
#include "gamecmds.h"
#include "teammateroster.h"
#include "gameplaymanager.h"
#include "squad_command.h"
#include "zerog_system.h"
#include "sim_utils.h"

void Player::DoUse( Event *ev )
{
	int		   i;
	int		   num;
	gentity_t   *hit;
	Event		   *event;
	Vector	   min;
	Vector	   max;
	Vector	   offset;
	trace_t	   trace;
	Vector	   start;
	Vector	   end;
	float		   t;
	Entity		*usingEntity;
	bool entityActuallyUsed;
	Entity *bestActor;
	

	if ( ev->NumArgs() > 0 )
		usingEntity = ev->GetEntity( 1 );
	else
		usingEntity = this;
	
	// if we are in a vehicle, we want to use the vehicle always
	if ( vehicle )
	{
		event = new Event( EV_Use );
		event->AddEntity( this );		
		vehicle->ProcessEvent( event );
		return;
	}

	// Downed squad revive priority: ensure nearby doors/terminals cannot swallow F.
	{
		auto& squad = hz_sim::SquadCommandManager::Get();
		if ( health <= 0.0f && squad.HasPriorityContextTarget() )
		{
			if ( squad.ExecuteContextAction() )
			{
				return;
			}
		}
	}

	ScopedAreaTouchScratch touchScratch;
	std::vector<int> &touch = touchScratch.buf;

	const auto& zg = hz_sim::ZeroGSystem::Get().GetPlayerState();
	Vector useForward = yaw_forward;
	if ( zg.magLocked && zg.magNormal[2] < 0.999f )
	{
		const float orgArr[3] = { origin.x, origin.y, origin.z };
		float eyeArr[3]{};
		hz_sim::ZeroGSystem::ComputeMagEyePos( orgArr, zg.magNormal, static_cast<float>( client->ps.viewheight ), eyeArr );
		start.setXYZ( eyeArr[0], eyeArr[1], eyeArr[2] );
		float fwdArr[3]{};
		hz_sim::ZeroGSystem::ComputeMagBasis( zg.magNormal, client->ps.viewangles, fwdArr, nullptr, nullptr );
		useForward.setXYZ( fwdArr[0], fwdArr[1], fwdArr[2] );
	}
	else
	{
		start = origin;
		start.z += client->ps.viewheight;
	}
	end = start + ( useForward * 64.0f );
	
	trace = G_Trace( start, vec_zero, vec_zero, end, this, MASK_USABLE, true, "Player::DoUse" );
	
	t = 64.0f * trace.fraction - maxs[ 0 ];
	if ( t < 0.0f )
	{
		t = 0.0f;
	}
	
	offset = useForward * t;
	
	min = start + offset + Vector( "-31 -31 -31" );
	max = start + offset + Vector( "31 31 31" );
	
	num = gi.AreaEntities( min, max, touch.data(), MAX_GENTITIES, qfalse );
	
	entityActuallyUsed = false;
	
	bestActor = getBestActorToUse( touch.data(), num );

	// be careful, it is possible to have an entity in this
	// list removed before we get to it (killtriggered)
	for( i = 0; i < num; i++ )
	{
		hit = &g_entities[ touch[ i ] ];
		if ( !hit->inuse )
		{
			continue;
		}
		
		if ( usingEntity == hit->entity )
			continue;

		if ( hit->entity->isSubclassOf( Actor ) && ( hit->entity != bestActor ) )
			continue;
		
		assert( hit->entity );
		
		event = new Event( EV_Use );
		event->AddEntity( usingEntity );
		hit->entity->ProcessEvent( event );
		
		if ( hit->entity->isSubclassOf( Weapon ) )
			continue;

		if ( hit->entity->isSubclassOf( Projectile ) )
			continue;

		if ( hit->entity->getSolidType() == SOLID_NOT )
			continue;

		entityActuallyUsed = true;
	}

	trace_t viewTrace{};
	GetViewTrace( viewTrace, MASK_USABLE, 96.0f );
	if ( !entityActuallyUsed && viewTrace.fraction < 1.0f && viewTrace.ent && viewTrace.ent->inuse &&
		 viewTrace.ent->entity && viewTrace.ent->entity != world && viewTrace.ent->entity != usingEntity )
	{
		Entity* targetEnt = viewTrace.ent->entity;
		if ( !targetEnt->isSubclassOf( Weapon ) && !targetEnt->isSubclassOf( Projectile ) &&
			 targetEnt->getSolidType() != SOLID_NOT )
		{
			event = new Event( EV_Use );
			event->AddEntity( usingEntity );
			targetEnt->ProcessEvent( event );
			entityActuallyUsed = true;
		}
	}

	if ( !entityActuallyUsed )
	{
		const Vector& repairVec = ( viewTrace.fraction < 1.0f ) ? Vector( viewTrace.endpos ) : end;
		const float repairPt[3] = { repairVec.x, repairVec.y, repairVec.z };
		if ( hz_sim::ZeroGSystem::Get().TryFieldRepairAt( repairPt, 35.0f, 96.0f ) )
		{
			entityActuallyUsed = true;
		}
	}

	if ( !entityActuallyUsed )
	{
		auto& squad = hz_sim::SquadCommandManager::Get();
		if ( squad.HasPriorityContextTarget() || health <= 0.0f )
		{
			if ( squad.ExecuteContextAction() )
			{
				entityActuallyUsed = true;
			}
		}
	}

	// If we didn't use any object in the world, use our holdable item (if any)
	
	if ( !entityActuallyUsed )
		useHoldableItem();
}

Actor *Player::getBestActorToUse( int *entityList, int count )
{
	int i;
	float bestYawDiff = 1000.0f;
	float yawDiff;
	Actor *bestActor = NULL;
	Actor *currentActor;
	gentity_t *edict;
	Vector dir;
	Vector angles;

	for ( i = 0 ; i < count ; i++ )
	{
		edict = &g_entities[ entityList[ i ] ];

		if ( !edict->inuse || !edict->entity || !edict->entity->isSubclassOf( Actor ) )
			continue;

		currentActor = (Actor *)edict->entity;

		dir = currentActor->centroid - centroid;
		dir.normalize();
		angles = dir.toAngles();

		yawDiff = AngleNormalize180( AngleNormalize180( v_angle[ YAW ] ) - AngleNormalize180( angles[ YAW ] ) );
		yawDiff = abs( (int)yawDiff );

		if ( yawDiff < bestYawDiff )
		{
			bestYawDiff = yawDiff;
			bestActor = currentActor;
		}
	}

	return bestActor;
}

void Player::TouchStuff( const pmove_t *pm )
{
	gentity_t  *other;
	Event		*event;
	int		i;
	int		j;
	
	//
	// clear out any conditionals that are controlled by touching
	//
	toucheduseanim = NULL;
	
	if ( GetMovePlayerMoveType() != PM_NOCLIP )
	{
		G_TouchTriggers( this );
	}
	
	// touch other objects
	for( i = 0; i < pm->numtouch; i++ )
	{
		other = &g_entities[ pm->touchents[ i ] ];
		
		for( j = 0; j < i ; j++ )
		{
			gentity_t *ge = &g_entities[ pm->touchents[ j ] ];
			
			if ( ge == other )
				break;
		}
		
		if ( j != i )
		{
			// duplicated
			continue;
		}
		
		// Don't bother touching the world
		if ( ( !other->entity ) || ( other->entity == world ) )
		{
			continue;
		}
		
		event = new Event( EV_Touch );
		event->AddEntity( this );
		other->entity->ProcessEvent( event );
		
		event = new Event( EV_Touch );
		event->AddEntity( other->entity );
		ProcessEvent( event );
	}
}

//--------------------------------------------------------------
//
// Name:			showObjectInfo
// Class:			Player
//
// Description:		This build the string to be displayed when
//					the sv_showinfo cvar is set.
//
// Parameters:		None
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::showObjectInfo()
{
	str desc;
	char addstr[512];
	
	Entity *ent = (Entity*)atobject;
	desc = "tiki  : " + ent->model + "\n";
	snprintf(addstr, sizeof(addstr),"entnum: %d\n",ent->entnum);
	desc += addstr;
	snprintf(addstr, sizeof(addstr),"origin: (%.2f, %.2f, %.2f)\n",ent->origin.x, ent->origin.y, ent->origin.z);
	desc += addstr;
	snprintf(addstr, sizeof(addstr),"angles: (%.2f, %.2f, %.2f)\n",ent->angles.x, ent->angles.y, ent->angles.z);
	desc += addstr;
	snprintf(addstr, sizeof(addstr),"bounds Mins: ( %.2f, %.2f, %.2f )\n", ent->mins.x, ent->mins.y, ent->mins.z);
	desc += addstr;
	snprintf(addstr, sizeof(addstr),"bounds Maxs: ( %.2f, %.2f, %.2f )\n", ent->maxs.x, ent->maxs.y, ent->maxs.z );
	desc += addstr;
	snprintf(addstr, sizeof(addstr),"size: ( %.2f, %.2f, %.2f )\n", ent->size.x, ent->size.y, ent->size.z );
	desc += addstr;
	snprintf(addstr, sizeof(addstr),"velocity: ( %.2f, %.2f, %.2f )\n\n", ent->velocity.x, ent->velocity.y, ent->velocity.z );
	desc += addstr;
	
	if ( ent->isSubclassOf(Actor) )
	{
		Actor *act = (Actor *)ent;
		desc += "--------- SUBCLASS OF ACTOR ------------\n";
		snprintf(addstr, sizeof(addstr), "Class ID: %s\n", act->getClassID() );
		desc += addstr;
		snprintf(addstr, sizeof(addstr), "Classname: %s\n", act->getClassname() );
		desc += addstr;
		snprintf(addstr, sizeof(addstr), "Name: %s\n", act->name.c_str() );
		desc += addstr;
		if ( act->part_name.length() > 0 )
		{
			snprintf(addstr, sizeof(addstr), "Part name: %s\n", act->part_name.c_str() );
			desc += addstr;
		}
		snprintf(addstr, sizeof(addstr), "Targetname: %s\n", act->TargetName() );
		desc += addstr;
		
		if ( act->behavior )
			snprintf(addstr, sizeof(addstr), "Behavior: %s\n", act->behavior->getClassname() );
		else
			snprintf(addstr, sizeof(addstr), "Behavior: NULL -- was '%s'\n", act->currentBehavior.c_str() );
		desc += addstr;
		
		if ( act->headBehavior )
			snprintf(addstr, sizeof(addstr), "Head Behavior: %s\n", act->headBehavior->getClassname() );
		else
			snprintf(addstr, sizeof(addstr), "Head Behavior: NULL -- was %s\n", act->currentHeadBehavior.c_str() );
		desc += addstr;
		
		if ( act->eyeBehavior )
			snprintf(addstr, sizeof(addstr), "Eye Behavior: %s\n", act->eyeBehavior->getClassname() );
		else
			snprintf(addstr, sizeof(addstr), "Eye Behavior: NULL -- was %s\n", act->currentEyeBehavior.c_str() );
		desc += addstr;
		
		if ( act->torsoBehavior )
			snprintf(addstr, sizeof(addstr), "Torso Behavior: %s\n", act->torsoBehavior->getClassname() );
		else
			snprintf(addstr, sizeof(addstr), "Torso Behavior: NULL -- was %s\n", act->currentTorsoBehavior.c_str() );
		desc += addstr;
		
		if ( act->currentState )
			snprintf(addstr, sizeof(addstr), "State: %s\n", act->currentState->getName() );
		else
			snprintf(addstr, sizeof(addstr), "State: NONE\n" );
		desc += addstr;
		
		if ( act->GetActorFlag( ACTOR_FLAG_AI_ON ) )
			snprintf(addstr, sizeof(addstr), "AI is ON\n" );
		else
			snprintf(addstr, sizeof(addstr), "AI is OFF\n" );
		desc += addstr;
		
		if ( act->isThinkOn() )
			snprintf(addstr, sizeof(addstr), "Think is ON\n" );
		else
			snprintf(addstr, sizeof(addstr), "Think is OFF\n" );
		desc += addstr;
		
		if ( act->mode == ACTOR_MODE_IDLE )
			snprintf(addstr, sizeof(addstr), "Mode: IDLE\n" );
		else if ( act->mode == ACTOR_MODE_AI )
			snprintf(addstr, sizeof(addstr), "Mode: AI\n" );
		else if ( act->mode == ACTOR_MODE_SCRIPT )
			snprintf(addstr, sizeof(addstr), "Mode: SCRIPT\n" );
		else if ( act->mode == ACTOR_MODE_TALK )
			snprintf(addstr, sizeof(addstr), "Mode: TALK\n" );
		desc += addstr;
		
		snprintf(addstr, sizeof(addstr), "Actortype: %d\n", act->actortype );
		desc += addstr;
		snprintf(addstr, sizeof(addstr), "Anim: %s\n", act->animname.c_str() );
		desc += addstr;
		snprintf(addstr, sizeof(addstr), "Health: %f\n", act->health );
		desc += addstr;
		
		snprintf(addstr, sizeof(addstr), "CurrentEnemy: " );
		desc += addstr;
		
		// Get our current enemy
		Entity *currentEnemy;
		currentEnemy = act->enemyManager->GetCurrentEnemy();
		if ( currentEnemy )
			snprintf(addstr, sizeof(addstr), "%d : '%s'\n", currentEnemy->entnum, currentEnemy->targetname.c_str() );
		else
			snprintf(addstr, sizeof(addstr), "None\n" );
		desc += addstr;
		
		switch( act->deadflag )
		{
		case DEAD_NO :
			snprintf(addstr, sizeof(addstr), "deadflag: NO\n" );
			break;
		case DEAD_DYING :
			snprintf(addstr, sizeof(addstr), "deadflag: DYING\n" );
			break;
		case DEAD_DEAD :
			snprintf(addstr, sizeof(addstr), "deadflag: DEAD\n" );
			break;
		case DEAD_RESPAWNABLE :
			snprintf(addstr, sizeof(addstr), "deadflag: RESPAWNABLE\n" );
			break;
		}
		desc += addstr;
		
	}
		
	G_SendCommandToPlayer( edict, "ui_addhud showinfo");
	G_EnableWidgetOfPlayer( edict, "InfoHUD", true );
	G_SetWidgetTextOfPlayer( edict, "InfoHUD", desc);		
}

//--------------------------------------------------------------
//
// Name:			clearActionType
// Class:			Player
//
// Description:		Clears the action icon on the hud and NULL's
//					out use entity.
//
// Parameters:		None
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::clearActionType()
{
	if ( lastActionType.length() )
	{
		G_EnableWidgetOfPlayer( edict, lastActionType.c_str(), false );
		//G_EnableWidgetOfPlayer( edict, "ActionTextArea", false );
		lastActionType = "";
	}
	
	atobject = NULL;
}

//--------------------------------------------------------------
//
// Name:			handleUseEntity
// Class:			Player
//
// Description:		Called from CheckMoveFlags to handle the 
//					case that our trace hit an entity.
//					We test to see if this is a usable entity
//
// Parameters:		Entity *ent -- Entity to test
//					float real_dist -- The real distance away from this entity,
//										ignoring pitch.
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::handleUseEntity(Entity *ent, float real_dist)
{
	if ( ent->hasUseData() )
	{
		// See if this entity is within distance to use.
		if ( real_dist > ent->useData->getUseMaxDist() )
		{
			clearActionType();
			return;
		}
		
		// Check to see if this entity is usable (due to count)
		if ( ent->useData->getUseCount() == 0)
		{
			// Our count is 0, we can't use this entity anymore,
			// so delete the useData for him.
			ent->useData.reset();
			clearActionType();
			return;
		}
		
		// If he has a usetype show the HUD icon
		if ( ent->useData->getUseType().length() > 0 && !lastActionType.length() )
		{
			G_EnableWidgetOfPlayer( edict, ent->useData->getUseType().c_str(), true );
			//G_EnableWidgetOfPlayer( edict, "ActionTextArea", true );
			//G_SetWidgetTextOfPlayer( edict, "ActionTextArea", ent->getArchetype().c_str());
			lastActionType = ent->useData->getUseType();
		}
	}
	else
		clearActionType();
}

//--------------------------------------------------------------
//
// Name:			handleUseObject
// Class:			Player
//
// Description:		Called from CheckMoveFlags to handle the 
//					case that our trace hit a useobject
//
// Parameters:		UseObject *uo
//
// Returns:			None		
//
//--------------------------------------------------------------
void Player::handleUseObject(UseObject *uo)
{
	if ( uo->canBeUsed( origin, yaw_forward ) )
	{
		if ( uo->action_type.length() > 0 && !lastActionType.length() )
		{
			G_EnableWidgetOfPlayer( edict, uo->action_type.c_str(), true );
			lastActionType = uo->action_type;
		}
	}
	else // Not usable, clear HUD icon and data
		clearActionType();
}

// This function returns the endpoint of where the crosshair is located on the
// screen.  Regardless of whether we're in camera, first or 3rd person view.
void Player::GetViewTrace( trace_t& trace,  int contents, float maxDistance )
{
//	trace_t trace;
	Vector f,r,u,p,s;
	Vector pos, forward, endpoint, vorg, dir;
    vec3_t viewAngles;
	

	const auto& zg = hz_sim::ZeroGSystem::Get().GetPlayerState();
	const bool useMagFrame = !( client->ps.pm_flags & PMF_CAMERA_VIEW ) && zg.magLocked && zg.magNormal[2] < 0.999f;

	if (client->ps.pm_flags & PMF_CAMERA_VIEW ) // 3rd person automatic camera
	{
		vorg = client->ps.camera_origin;
		VectorCopy(client->ps.camera_angles, viewAngles);
	}
	else if ( useMagFrame )
	{
		const float orgArr[3] = { origin.x, origin.y, origin.z };
		float eyeArr[3]{};
		hz_sim::ZeroGSystem::ComputeMagEyePos( orgArr, zg.magNormal, static_cast<float>( client->ps.viewheight ), eyeArr );
		vorg.setXYZ( eyeArr[0], eyeArr[1], eyeArr[2] );
		VectorCopy( GetVAngles(), viewAngles );
	}
	else // First or third person standard frame
	{
		vorg = origin;
		vorg.z += client->ps.viewheight;
		VectorCopy( GetVAngles(), viewAngles );
	}
	
	float magQ[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
	if ( useMagFrame )
	{
		hz_sim::ZeroGSystem::BuildUpAlignmentQuat( zg.magNormal, magQ );
	}

	vec3_t left;
	//Adjust the view end point if we are leaning.
	if( client->ps.leanDelta != 0)
	{
		viewAngles[2] -= client->ps.leanDelta / 2.0f;

		AngleVectorsLeft( viewAngles, NULL, left, NULL );
		if ( useMagFrame )
		{
			float rotLeft[3]{};
			hz_sim::ZeroGSystem::RotateVecByQuat( magQ, left, rotLeft );
			VectorCopy( rotLeft, left );
		}
		VectorMA( vorg, client->ps.leanDelta, left, vorg );
	}

	// Add the damage angles
	VectorSubtract( viewAngles, client->ps.damage_angles, viewAngles );
	
	AngleVectorsLeft(viewAngles, f,r,u);
	if ( useMagFrame )
	{
		const float fIn[3] = { f.x, f.y, f.z };
		const float rIn[3] = { r.x, r.y, r.z };
		const float uIn[3] = { u.x, u.y, u.z };
		float fOut[3]{}, rOut[3]{}, uOut[3]{};
		hz_sim::ZeroGSystem::RotateVecByQuat( magQ, fIn, fOut );
		hz_sim::ZeroGSystem::RotateVecByQuat( magQ, rIn, rOut );
		hz_sim::ZeroGSystem::RotateVecByQuat( magQ, uIn, uOut );
		f.setXYZ( fOut[0], fOut[1], fOut[2] );
		r.setXYZ( rOut[0], rOut[1], rOut[2] );
		u.setXYZ( uOut[0], uOut[1], uOut[2] );
	}
	
	float xmax,ymax, fov_x, fov_y, x;
	
    fov_x = client->ps.fov;
	x = 640.0f / (float)tan( fov_x / 360.0 * M_PI );
	fov_y = (float)atan2( 480.0f, x );
	fov_y *= 360.0f / M_PI;
	
	ymax = 4.0f * (float)tan( fov_y * M_PI / 360.0 );
	xmax = 4.0f * (float)tan( fov_x * M_PI / 360.0 );
	
	p.x = (float) _crossHairXOffset * (-xmax / 320.0f);
	p.y = (float) _crossHairYOffset * (-ymax / 240.0f);
	s = ( 4.0f * f ) + ( p.x * r ) + ( p.y * u );
	s.normalize();
	endpoint = vorg + (s * maxDistance );
	
	trace = G_FullTrace( vorg, vec_zero, vec_zero, endpoint, this, contents, true, "Player::GetViewEndPoint" );
	
	//endpoint = trace.endpos;
	
	//G_DebugLine( vorg, endpoint, 1,0,1,1 );
	
	//return endpoint;
}
//-----------------------------------------------------
//
// Name:		CheckForTargetedEntity
// Class:		Player
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::CheckForTargetedEntity( void )
{
	trace_t viewTrace;
		
	memset(&viewTrace,0,sizeof(trace_t));
	GetViewTrace(viewTrace, MASK_SHOT | CONTENTS_TARGETABLE);
	
	if ( viewTrace.ent && ( viewTrace.entityNum != ENTITYNUM_WORLD ))
	{
		if(viewTrace.ent->entity->isSubclassOf(Actor) && viewTrace.ent->entity->getHealth() <= 0)
		{
			SetTargetedEntity(0);
		}
		else
		{
			SetTargetedEntity(viewTrace.ent->entity);
		}
		
		return;
	}
	
	SetTargetedEntity(0);
}

//-----------------------------------------------------
//
// Name:		SetTargetedEntity
// Class:		Player
//
// Description:	Sets the targeted entity.
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::SetTargetedEntity(EntityPtr entity)
{
	//remove the EF_DISPLAY_INFO from the previous entity.
	if(_targetedEntity != 0)
		_targetedEntity ->edict->s.eFlags &= ~(EF_DISPLAY_INFO|EF_DISPLAY_DESC1 | EF_DISPLAY_DESC2 | EF_DISPLAY_DESC3);
	

	_targetedEntity  = entity;
	if(_targetedEntity  != 0)
		_targetedEntity->edict->s.eFlags |= EF_DISPLAY_INFO;
}

//-----------------------------------------------------
//
// Name:		ProcessTargetedEntity
// Class:		Player
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::ProcessTargetedEntity( void )
{
	if(_targetedEntity == 0)
		return;	
	
	_targetedEntity->edict->s.eFlags |= EF_DISPLAY_DESC1;
}

void Player::StartPush( void )
{
	trace_t trace;
	Vector  end( origin + ( yaw_forward * 64.0f ) );
	
	trace = G_Trace( origin, mins, maxs, end, this, MASK_SOLID, true, "StartPush" );
	if ( trace.fraction == 1.0f )
	{
		return;
	}
	v_angle.y = vectoyaw( trace.plane.normal ) - 180.0f;
	SetViewAngles( v_angle );
	
	setOrigin( trace.endpos - ( yaw_forward * 0.4f ) );
}

void Player::StartUseAnim( void )
{
	UseAnim  *ua;
	Vector   neworg;
	Vector   newangles;
	str      newanim;
	str      state;
	str      camera;
	trace_t  trace;
	
	if ( toucheduseanim )
	{
		ua = ( UseAnim * )( Entity * )toucheduseanim;
	}
	else if ( atobject )
	{
		ua = ( UseAnim * )( Entity * )atobject;
	}
	else
	{
		return;
	}
	
	useitem_in_use = ua;
	toucheduseanim = NULL;
	atobject = NULL;
	
	if ( ua->GetInformation( this, &neworg, &newangles, &newanim, &useanim_numloops, &state, &camera ) )
	{
		trace = G_Trace( origin, mins, maxs, neworg, this, edict->clipmask, true, "StartUseAnim" );
		if ( trace.startsolid || ( trace.fraction < 1.0f ) )
		{
			gi.WDPrintf( "Move to UseAnim was blocked.\n" );
		}
		
		if ( !trace.startsolid )
		{
			setOrigin( trace.endpos );
		}
		
		setAngles( newangles );
		v_angle.y = newangles.y;
		SetViewAngles( v_angle );
		
		movecontrol = MOVECONTROL_ABSOLUTE;
		
		if ( state.length() )
		{
			State * newState;
			
			newState = statemap_Torso->FindState( state );
			if ( newState )
            {
				EvaluateState( newState );
            }
			else
            {
				gi.WDPrintf( "Could not find state %s on UseAnim\n", state.c_str() );
            }
		}
		else
		{
			if ( currentState_Torso )
            {
				if ( camera.length() )
				{
					currentState_Torso->setCameraType( camera );
				}
				else
				{
					currentState_Torso->setCameraType( "behind" );
				}
            }
			SetAnim( newanim, legs );
		}
	}
}

void Player::StartLoopUseAnim( void )
{
	useanim_numloops--;
}

void Player::FinishUseAnim( Event * )
{
	UseAnim  *ua;
	
	if ( !useitem_in_use )
		return;
	
	ua = ( UseAnim * )( Entity * )useitem_in_use;
	ua->TriggerTargets( this );
	useitem_in_use = NULL;
}

void Player::SetupUseObject()
{
	UseObject  *uo;
	Vector   neworg;
	Vector   newangles;
	str      state;
	trace_t  trace;
	
	if ( atobject )
		uo = ( UseObject * )( Entity * )atobject;
	else
		return;
	
	useitem_in_use = uo;
	
	uo->Setup( this, &neworg, &newangles, &state );
	if ( uo->movetheplayer )
	{
		trace = G_Trace( neworg, mins, maxs, neworg, this, edict->clipmask, true, "SetupUseObject - 1" );
		if ( trace.startsolid || trace.allsolid )
		{
			trace = G_Trace( origin, mins, maxs, neworg, this, edict->clipmask, true, "SetupUseObject - 2" );
			if ( trace.startsolid || ( trace.fraction < 1.0f ) )
			{
				gi.WDPrintf( "Move to UseObject was blocked.\n" );
			}
		}
		
		if ( !trace.startsolid )
		{
			setOrigin( trace.endpos );
		}
		
		setAngles( newangles );
		v_angle.y = newangles.y;
		SetViewAngles( v_angle );
	}
	
	movecontrol = MOVECONTROL_ABSOLUTE;
	if ( state.length() )
	{
		State * newState;
		
		newState = statemap_Torso->FindState( state );
		if ( newState )
			EvaluateState( newState );
		else
			gi.WDPrintf( "Could not find state %s on UseObject\n", state.c_str() );
	}
	else
	{
		uo->Start();
	}
}

void Player::StartUseObject( Event * )
{
	UseObject  *uo;
	
	if ( !useitem_in_use )
		return;
	
	uo = ( UseObject * )( Entity * )useitem_in_use;
	uo->Start();
}

void Player::FinishUseObject( Event * )
{
	UseObject  *uo;
	
	if ( !useitem_in_use )
		return;
	
	uo = ( UseObject * )( Entity * )useitem_in_use;
	uo->Stop( this );
	useitem_in_use = NULL;
}

void Player::SetHeadTarget
   (
   Event *ev
   )

   {
   str ht = ev->GetString( 1 );

   head_target = G_FindTarget( 0, ht );
   }

//-----------------------------------------------------
//
// Name:		UpdateObjectiveStatus	
// Class:		Player	
//
// Description:	Updates the player state of the mission objectives.
//
// Parameters:	None
//
// Returns:		None
//-----------------------------------------------------
void Player::UpdateObjectiveStatus( void )
{
	client->ps.objectiveStates = _objectiveStates;
	client->ps.informationStates = _informationStates;
	client->ps.objectiveNameIndex = _objectiveNameIndex;
}

void Player::GiveOxygen( float time )
{
	air_finished = level.time + time;
}

void Player::TouchedUseAnim( Entity * ent )
{
	toucheduseanim = ent;
}

void Player::ClearTarget( Event * )
{
	targetEnemy = NULL;
}

void Player::SetMouthAngle( Event *ev )
{
	int tag_num;
	float angle_percent;
	Vector mouth_angles;
	
	
	angle_percent = ev->GetFloat( 1 );
	
	if ( angle_percent < 0.0f )
		angle_percent = 0.0f;
	
	if ( angle_percent > 1.0f )
		angle_percent = 1.0f;
	
	tag_num = gi.Tag_NumForName( edict->s.modelindex, "tag_mouth" );
	
	if ( tag_num != -1 )
	{
		SetControllerTag( MOUTH_TAG, tag_num );
		
		mouth_angles = vec_zero;
		mouth_angles[PITCH] = max_mouth_angle * angle_percent;
		
		SetControllerAngles( MOUTH_TAG, mouth_angles );
	}
}

void Player::EnterVehicle( Event *ev )
{
	Entity *ent;
	
	ent = ev->GetEntity( 1 );
	if ( ent && ent->isSubclassOf( Vehicle ) )
	{
		flags |= FL_PARTIAL_IMMOBILE;
		viewheight = STAND_EYE_HEIGHT;
		velocity = vec_zero;
		vehicle = ( Vehicle * )ent;
		if ( vehicle->IsDrivable() )
			setMoveType( MOVETYPE_VEHICLE );
		else
			setMoveType( MOVETYPE_NOCLIP );
	}
}

void Player::ExitVehicle( Event * )
{
	flags &= ~FL_PARTIAL_IMMOBILE;
	setMoveType( MOVETYPE_WALK );
	vehicle = NULL;
}

void Player::setTargeted( bool targeted )
{
	if ( targeted )
		{
		gi.SendServerCommand( entnum, "stufftext \"ui_addhud targetedhud\"\n");
		}
	else
		{
		gi.SendServerCommand( entnum, "stufftext \"ui_removehud targetedhud\"\n");
		}
}

void Player::UseSpecifiedEntity( Event *ev )
{
	Event  *event = NULL;
	Entity *ent = NULL;
	
	// Event with a param is old functionality
	if ( ev->NumArgs() > 0 )
	{
		ent = ev->GetEntity( 1 );
		if ( ent == 0 )
		{
			Com_Error ( ERR_DROP , "UseSpecifiedEntity(): NULL entity referenced\n" );
			return;
		}

		event = new Event( EV_Use );
		event->AddEntity( this );
		ent->ProcessEvent( event );
		return;
	}
	else // No params, new functionality
	{
		if ( !atobject )
			return;
		ent = (Entity *)atobject;
		if ( !ent->hasUseData() )
			return;
		
		ent->useData->useMe();
		
		if ( ent->useData->getUseAnim().length() > 0 && animate->HasAnim(ent->useData->getUseAnim()) )
		{
			// We are assuming we have a valid anim that
			// will manually trigger the use on a specific frame
			// using the "douseentity" call	
			
			SetAnim( ent->useData->getUseAnim(), legs );
			movecontrol = MOVECONTROL_ABSOLUTE;
			_usingEntity = true;
			_useEntityStartTimer = level.time + 2.5f;
		}
		else
		{
			// No animation, just call the thread and notify the entity
			// he's been used.
			if ( ent->useData->getUseThread().length() > 0 )
				ExecuteThread(ent->useData->getUseThread().c_str(), true, ent);
			
			_usingEntity = false; // No anim, so we can just leave the state immediately.
			
			// If it's an item, we're going to pick it up, so no need to call
			// it's use event.  Check the gameplay manager to make sure this item
			// cannot be auto-picked up.
			GameplayManager *gpm = GameplayManager::getTheGameplayManager();
			if ( ent->isSubclassOf(Item) && gpm->hasProperty(ent->getArchetype(), "noautopickup"))
			{
				Item *item = (Item *)ent;
				handlePickupItem(item);
				return;
			}
			
			event = new Event( EV_Use );
			event->AddEntity( this );
			ent->ProcessEvent( event );
		}
	}
}

//--------------------------------------------------------------
//
// Name:			handlePickupItem
// Class:			Player
//
// Description:		Called when the user has clicked on a useentity that
//					happens to be an item. The default behavior of this
//					action is to put the item in the inventory and remove
//					it from the world.
//
// Parameters:		Item *item -- The item to pick up
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::handlePickupItem( Item *item )
{
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	str type = item->getArchetype();
	str invslot = gpm->getStringValue(type, "invslot");
	if ( invslot.length() )
	{
		float quantity = gpm->getFloatValue(invslot, "quantity");
		quantity += 1.0f;
		gpm->setFloatValue(invslot, "quantity", quantity);
		gpm->setStringValue(invslot, "name", type);
	}
	else
	{
		str slotName = getFreeInventorySlot();
		if ( !slotName.length() )
			return;
		
		gpm->setStringValue(slotName, "name", type);
	}
	
	str snd = gpm->getStringValue(type + ".Pickup", "wav");
	if ( snd.length() )
	{
		int channel = CHAN_BODY;
		float volume = -1.0f;
		float mindist = -1.0f;
		if ( gpm->hasProperty(type + ".Pickup","channel") )
			channel = (int)gpm->getFloatValue(type + ".Pickup", "channel");
		if ( gpm->hasProperty(getArchetype() + ".Pickup","volume") )
			volume = (int)gpm->getFloatValue(getArchetype() + ".Pickup", "volume");
		if ( gpm->hasProperty(getArchetype() + ".Pickup","mindist") )
			mindist = (int)gpm->getFloatValue(getArchetype() + ".Pickup", "mindist");
		item->Sound(snd, channel, volume, mindist);
	}
	
	// Remove the item from the world
	item->ProcessEvent(EV_Remove);
}

//--------------------------------------------------------------
//
// Name:			doUseEntity
// Class:			Player
//
// Description:		Called from the tiki to do the actual useentity
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::doUseEntity( Event * )
{
	Entity *ent = NULL;
	Event *event = NULL;
	
	if ( !atobject )
		return;
	
	ent = (Entity *)atobject;
	if ( !ent->hasUseData() )
		return;
	
	if ( ent->useData->getUseThread().length() > 0 )
		ExecuteThread(ent->useData->getUseThread().c_str(), true, ent);
	
	// If it's an item, we're going to pick it up, so no need to call
	// it's use event.  Check the gameplay manager to make sure this item
	// cannot be auto-picked up.
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	if ( ent->isSubclassOf(Item) && gpm->hasProperty(ent->getArchetype(), "noautopickup"))
	{
		Item *item = (Item *)ent;
		handlePickupItem(item);
		return;
	}
	
	event = new Event( EV_Use );
	event->AddEntity( this );
	ent->ProcessEvent( event );
}

//--------------------------------------------------------------
//
// Name:			doneUseEntity
// Class:			Player
//
// Description:		Called when the useentity animation is done
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::doneUseEntity( Event * )
{
	_usingEntity = false;
	level.playerfrozen = false;
	_useEntityStartTimer = 0.0f;
	SetState("STAND", "STAND");
}

void Player::SetupDialog( Event *ev )
{
	Entity *entity;
	str soundName;
	
	entity = ev->GetEntity( 1 );
	soundName = ev->GetString( 2 );
	
	SetupDialog( entity, soundName );
}

//-----------------------------------------------------
//
// Name:		
// Class:		
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::SetupDialog( Entity *entity, const str &soundName )
{
	if( gi.SoundLength( soundName.c_str() ) <= 0 )
		return;
	
	//If we have an entity, then we are dealing with Dialog events.
	if ( entity )
	{
		handleDialogSetup(entity, soundName);
	}
	else
	{
		handleTextDialogSetup( soundName );
	}
}

//-----------------------------------------------------
//
// Name:		
// Class:		
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::handleDialogSetup( Entity* entity, const str& soundName )
{
	// Set the correct info and post the clear event when done
	// Make sure all current clears are canceled
	CancelEventsOfType( EV_Player_ClearDialog );
	
	// Make sure current stuff is cleared properly
	
	ClearDialog();

	if ( gi.SoundLength( soundName.c_str() ) >= 0 )
	{
		_dialogEntnum = entity->entnum;
		_dialogSoundIndex = gi.soundindex( soundName.c_str() );

		PostEvent( EV_Player_ClearDialog, gi.SoundLength( soundName.c_str() ) );
	}
	else
	{
		ProcessEvent( EV_Player_ClearDialog );
	}
}

//-----------------------------------------------------
//
// Name:		
// Class:		
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::handleTextDialogSetup( const str& soundName )
{
	// Set the correct info and post the clear event when done
	// Make sure all current clears are canceled
	CancelEventsOfType( EV_Player_ClearTextDialog );
	
	// Make sure current stuff is cleared properly
	ClearTextDialog();
	
	if ( gi.SoundLength( soundName.c_str() ) >= 0 )
	{
		_dialogTextSoundIndex = gi.soundindex( soundName.c_str() );
		PostEvent( EV_Player_ClearTextDialog, gi.SoundLength( soundName.c_str() ) );
	}
	else
	{
		ProcessEvent( EV_Player_ClearTextDialog );
	}
}

void Player::ClearDialog( Event * )
{
	ClearDialog();
}

void Player::ClearDialog( void )
{
	// Clear the dialog info
	_dialogEntnum = ENTITYNUM_NONE;
	_dialogSoundIndex = -1;
}

//-----------------------------------------------------
//
// Name:		
// Class:		
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::ClearTextDialog( Event* )
{
	ClearTextDialog();
}

//-----------------------------------------------------
//
// Name:		
// Class:		
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::ClearTextDialog( void )
{
	_dialogTextSoundIndex = -1;
}

//
// Objective Functions
//
void Player::SetObjectiveComplete( Event* ev )
{
	int ObjIndex;
	str ObjName;
	qboolean Complete;
	
	ObjName = ev->GetString( 1 );
	Complete = ev->GetBoolean( 2 );
	
	ObjIndex = gi.MObjective_GetIndexFromName( ObjName.c_str() );   
	if ( ObjIndex == 0 )
		return;
	
	switch ( ObjIndex )
	{
	case OBJECTIVE1:
		if ( Complete )
            _objectiveStates |= OBJECTIVE1_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE1_COMPLETE);
		break;
		
	case OBJECTIVE2:
		if ( Complete )
            _objectiveStates |= OBJECTIVE2_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE2_COMPLETE);
		break;
		
	case OBJECTIVE3:
		if ( Complete )
            _objectiveStates |= OBJECTIVE3_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE3_COMPLETE);
		
		break;
		
	case OBJECTIVE4:
		if ( Complete )
            _objectiveStates |= OBJECTIVE4_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE4_COMPLETE);
		
		break;
		
	case OBJECTIVE5:
		if ( Complete )
            _objectiveStates |= OBJECTIVE5_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE5_COMPLETE);
		
		break;
		
	case OBJECTIVE6:
		if ( Complete )
            _objectiveStates |= OBJECTIVE6_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE6_COMPLETE);
		
		break;
		
	case OBJECTIVE7:
		if ( Complete )
            _objectiveStates |= OBJECTIVE7_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE7_COMPLETE);
		
		break;
		
	case OBJECTIVE8:
		if ( Complete )
            _objectiveStates |= OBJECTIVE8_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE8_COMPLETE);
		
		break;
		
	default:
		break;
	}
	
	
	//   gi.MObjective_SetObjectiveComplete( ObjName.c_str() , Complete );         
}

void Player::SetObjectiveFailed( Event *ev )
{
	int ObjIndex;
	str ObjName;
	qboolean Failed;
	
	ObjName = ev->GetString( 1 );
	Failed = ev->GetBoolean( 2 );
	
	ObjIndex = gi.MObjective_GetIndexFromName( ObjName.c_str() );   
	if ( ObjIndex == 0 )
		return;
	
	switch ( ObjIndex )
	{
	case OBJECTIVE1:
		if ( Failed )
            _objectiveStates |= OBJECTIVE1_FAILED;
		else
            _objectiveStates &= ~(OBJECTIVE1_FAILED);
		break;
		
	case OBJECTIVE2:
		if ( Failed )
            _objectiveStates |= OBJECTIVE2_FAILED;
		else
            _objectiveStates &= ~(OBJECTIVE2_FAILED);
		
		break;
		
	case OBJECTIVE3:
		if ( Failed )
            _objectiveStates |= OBJECTIVE3_FAILED;
		else
			_objectiveStates &= ~(OBJECTIVE3_FAILED);
		
		break;
		
	case OBJECTIVE4:
		if ( Failed )
            _objectiveStates |= OBJECTIVE4_FAILED;
		else
            _objectiveStates &= ~(OBJECTIVE4_FAILED);
		
		break;
		
	case OBJECTIVE5:
		if ( Failed )
            _objectiveStates |= OBJECTIVE5_FAILED;
		else
            _objectiveStates &= ~(OBJECTIVE5_FAILED);
		
		break;
		
	case OBJECTIVE6:
		if ( Failed )
            _objectiveStates |= OBJECTIVE6_FAILED;
		else
            _objectiveStates &= ~(OBJECTIVE6_FAILED);
		
		break;
		
	case OBJECTIVE7:
		if ( Failed )
            _objectiveStates |= OBJECTIVE7_FAILED;
		else
            _objectiveStates &= ~(OBJECTIVE7_FAILED);
		
		
	case OBJECTIVE8:
		if ( Failed )
            _objectiveStates |= OBJECTIVE8_FAILED;
		else
            _objectiveStates &= ~(OBJECTIVE8_FAILED);
		
		break;
		
	default:
		break;
	}
	
	// gi.MObjective_SetObjectiveFailed( ObjName.c_str() , Failed );   
}

//-----------------------------------------------------
//
// Name:		LoadObjectives
// Class:		Player
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::LoadObjectives(Event* ev)
{
	loadObjectives(ev->GetString(1));
}

//-----------------------------------------------------
//
// Name:		loadObjectives
// Class:		Player
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::loadObjectives( const str& objectiveName )
{
	_objectiveStates   = 0;
	_informationStates = 0;
	gi.MObjective_Update(objectiveName);

	_objectiveNameIndex = gi.objectivenameindex(objectiveName);
}

//-----------------------------------------------------
//
// Name:		SetObjectiveShow
// Class:		Player
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::SetObjectiveShow( Event* ev )
{
	int ObjIndex;
	str ObjName;
	qboolean Show;
	bool playSound;

	playSound = false;
	
	ObjName = ev->GetString( 1 );
	Show = ev->GetBoolean( 2 );
	
	
	ObjIndex = gi.MObjective_GetIndexFromName( ObjName.c_str() );
	if ( ObjIndex == 0 )
		return;

	//Update the objective show flag.
	gi.MObjective_SetShowObjective(ObjName.c_str(), Show);

	//Set the appropriate bit on the flag passed to the client.
	unsigned int bitToChange;

	switch ( ObjIndex )
	{
	case OBJECTIVE1:
		bitToChange = OBJECTIVE1_SHOW;
		break;
	case OBJECTIVE2:
		bitToChange = OBJECTIVE2_SHOW;
		break;
	case OBJECTIVE3:
		bitToChange = OBJECTIVE3_SHOW;
		break;
	case OBJECTIVE4:
		bitToChange = OBJECTIVE4_SHOW;
		break;
	case OBJECTIVE5:
		bitToChange = OBJECTIVE5_SHOW;
		break;
	case OBJECTIVE6:
		bitToChange = OBJECTIVE6_SHOW;
		break;
	case OBJECTIVE7:
		bitToChange = OBJECTIVE7_SHOW;
		break;
	case OBJECTIVE8:
		bitToChange = OBJECTIVE8_SHOW;
		break;
	default:
		bitToChange = 0;
		break;
	}

	if ( Show && !(_objectiveStates & bitToChange) )
	{			
		_objectiveStates |= bitToChange;		
		playSound = true;
	}

	// Else is removed because if we call setobjectiveshow on the same objective twice, we will
	// actually hide it
	//else
	//{
    //    _objectiveStates &= ~bitToChange;
	//}

	if ( playSound )
		Sound( "snd_objectivechanged", CHAN_LOCAL );
}

void Player::SpecialMoveChargeStart( Event* )
{
	specialMoveCharge = level.time;
	specialMoveEndTime = level.time + specialMoveChargeTime;
}

void Player::SpecialMoveChargeEnd( Event* )
{
	specialMoveCharge = 0.0f;
	specialMoveChargeTime = 0.0f;
	specialMoveEndTime = 0.0f;
}

void Player::SpecialMoveChargeTime( Event* ev )
{
	if ( ev->NumArgs() > 0 )
		specialMoveChargeTime = ev->GetFloat( 1 );
}

void Player::SetInformationShow( Event* ev )
{
	int InfoIndex;
	str InfoName;
	qboolean Show;
	
	InfoName = ev->GetString( 1 );
	Show = ev->GetBoolean( 2 );
	
	InfoIndex = gi.MI_GetIndexFromName( InfoName.c_str() );
	if ( InfoIndex == 0 )
		return;
	
	
	switch ( InfoIndex )
	{
	case INFORMATION1:
		if ( Show )
            _informationStates |= INFORMATION1_SHOW;
		else
            _informationStates &= ~(INFORMATION1_SHOW);
		break;
		
	case INFORMATION2:
		if ( Show )
            _informationStates |= INFORMATION2_SHOW;
		else
            _informationStates &= ~(INFORMATION2_SHOW);
		
		break;
		
	case INFORMATION3:
		if ( Show )
            _informationStates |= INFORMATION3_SHOW;
		else
            _informationStates &= ~(INFORMATION3_SHOW);
		
		break;
		
	case INFORMATION4:
		if ( Show )
            _informationStates |= INFORMATION4_SHOW;
		else
            _informationStates &= ~(INFORMATION4_SHOW);
		
		break;
		
	case INFORMATION5:
		if ( Show )
            _informationStates |= INFORMATION5_SHOW;
		else
            _informationStates &= ~(INFORMATION5_SHOW);
		
		break;
		
	case INFORMATION6:
		if ( Show )
            _informationStates |= INFORMATION6_SHOW;
		else
            _informationStates &= ~(INFORMATION6_SHOW);
		
		break;
		
	case INFORMATION7:
		if ( Show )
            _informationStates |= INFORMATION7_SHOW;
		else
            _informationStates &= ~(INFORMATION7_SHOW);
		
		
	case INFORMATION8:
		if ( Show )
            _informationStates |= INFORMATION8_SHOW;
		else
            _informationStates &= ~(INFORMATION8_SHOW);
		
		break;
		
	default:
		break;
	}
}

void Player::MissionFailed( Event* ev )
{
	str reason = "DefaultFailure";
	if ( ev->NumArgs() > 0 )
		reason = ev->GetString( 1 );

	G_MissionFailed(reason);
}

void Player::setMissionFailed( void )
{
	client->ps.missionStatus |= MISSION_FAILED;
}

//----------------------------------------------------------------
// Name:			ChangeChar
// Class:			Player
//
// Description:		Starts the screen fading out.  When it fades to black
//					we switch characters.
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::ChangeChar( Event *ev )
{
	if ( changingChar ) // In the process of changing don't allow this event AGAIN until we're done.
		return;
	
	// Don't switch characters if we're already that character.
	str curChar = gi.cvar("g_playermodel","",0)->string;
	str curStateFile = gi.cvar("g_statefile","",0)->string;
	if ((ev->GetString( 1 ) == curStateFile) && (ev->GetString( 2 ) == curChar))
		return;
	
	Actor *act = Actor::FindActorByName(ev->GetString( 3 ));
	if ( act )
	{
		changingChar = true;
		G_FadeOut(1.0f);
		Event *ev2 = new Event(EV_Player_ChangeCharFadeIn);
		ev2->AddString(ev->GetString( 1 ));
		ev2->AddString(ev->GetString( 2 ));
		ev2->AddString(ev->GetString( 3 ));
		ev2->AddString(ev->GetString( 4 ));
		ev2->AddEntity(act);
		PostEvent(ev2, 1.0f);
	}
}

//----------------------------------------------------------------
// Name:			ChangeCharFadeIn
// Class:			Player
//
// Description:		Changes to the specified state machine and model
//					as the screen fades in.
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::ChangeCharFadeIn( Event *ev )
{
	str statemachine = ev->GetString( 1 );
	str newmodel = ev->GetString( 2 );
	str replacemodel = ev->GetString( 3 );
	str spawnNPC = ev->GetString( 4 );
	Actor *act = (Actor*)ev->GetEntity( 5 );

	ProcessEvent(EV_DetachAllChildren);

	gi.cvar_set( "g_statefile", statemachine.c_str() );
	gi.cvar_set( "g_playermodel", newmodel.c_str() );
	InitModel();
	LoadStateTable();

	Event *e = new Event( EV_Player_SpawnActor );
	e->AddString( spawnNPC.c_str() );
	e->AddString( "origin" );
	e->AddVector(origin);
	e->AddString( "angles" );
	e->AddVector(angles);
	// Spawn the actor where the player is currently positioned
	SpawnActor(e);

	// Set the player angles and origin to the new location
	origin = act->origin;
	SetViewAngles(act->angles);
	act->ProcessEvent(  EV_Remove );

	G_AutoFadeIn();
	changingChar = false;
}

//----------------------------------------------------------------
// Name:			SetPlayerChar
// Class:			Player
//
// Description:		Sets the player character
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::SetPlayerChar( Event *ev )
{
	str statemachine = ev->GetString( 1 );
	str newmodel = ev->GetString( 2 );
	
	// Don't switch characters if we're already that character.
	str curChar = gi.cvar("g_playermodel","",0)->string;
	str curStateFile = gi.cvar("g_statefile","",0)->string;
	if ((statemachine == curStateFile) && (newmodel == curChar))
		return;
	
	gi.cvar_set( "g_statefile", statemachine.c_str() );
	gi.cvar_set( "g_playermodel", newmodel.c_str() );
	ProcessEvent(EV_DetachAllChildren);
	InitModel();
	LoadStateTable();
}

//----------------------------------------------------------------
// Name:			HeadWatchAllowed
// Class:			Player
//
// Description:		Sets whether to headwatch or not, defaults to true
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::HeadWatchAllowed(Event *ev)
{
	Sentient::HeadWatchAllowed( ev );
}

void Player::SetCurrentCallVolume( const str &volumeName )	
{
    currentCallVolume = volumeName;
}
	
str	Player::GetCurrentCallVolume()
{
	return currentCallVolume;
}

//--------------------------------------------------------------
// Name:			pointOfView
// Class:			Player
//
// Description:		Forces the player into a different point of view
//
// Parameters:		Event *ev - 1 = 1st person, 0 = 3rd person
//
// Returns:			None
//--------------------------------------------------------------

void Player::pointOfView( Event *ev )
{
	if ( ev->NumArgs() > 0 )
	{
		// More than one argument, we are attempting to SET
		// the point of view specifically.
		bool pov = ev->GetBoolean( 1 );
		if ( pov == _isThirdPerson )
			return;
	}
	
	// Toggle the point of view
	if ( _isThirdPerson )
	{
		G_SendCommandToPlayer(edict, "cg_3rd_person 0");
		_isThirdPerson = false;
	}
	else
	{
		G_SendCommandToPlayer(edict, "cg_3rd_person 1");
		_isThirdPerson = true;
	}
}

void Player::HandleFinishableList()
{
	int i;
	for ( i=1; i<=finishableList.NumObjects(); i++ )
	{
		Actor *act = finishableList.ObjectAt(i);
		for ( const auto &fm : finishingMoveList )
		{
			float fovdot = cos( DEG2RAD( fm->coneangle * 0.5f) );
			Vector delta = ( act->origin ) - origin;
			if ( delta.length() > fm->distance )
				continue; 
			
			// Enemy Angles not yet used...
			// Chance not yet used...
			
			delta.z = 0.0f;
			delta.normalize();
			float dot = 0.0f;
			switch ( fm->direction )
			{
			case 0 : dot = DotProduct( yaw_forward, delta ); break;
			case 1 : dot = DotProduct( yaw_forward*-1.0f, delta ); break;
			case 2 : dot = DotProduct( yaw_left, delta ); break;
			case 3 : dot = DotProduct( yaw_left*-1.0f, delta ); break;
			}
			
			if ( dot > fovdot )
			{
				//				G_EnableWidgetOfPlayer( edict, "ActionIcon_Kick", true );
				_finishActor = act;
				_finishState = fm->statename;
				return;
			}
		}
	}
	
	//	G_EnableWidgetOfPlayer( edict, "ActionIcon_Kick", false );
	_finishActor = NULL;
	_finishState = "";
}

//--------------------------------------------------------------
//
// Name:			addFinishingMove
// Class:			Player
//
// Description:		Add a finishing move to the list
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::addFinishingMove( Event *ev )
{
	str state, dirstr;
	float coneangle = 45.0f;
	float dist = 64.0f;
	float eyaw = 0.0f;
	float chance = 1.0f;
	
	state = ev->GetString( 1 );
	dirstr = ev->GetString( 2 );
	
	if ( ev->NumArgs() > 2 )
		coneangle = ev->GetFloat( 3 );
	if ( ev->NumArgs() > 3 )
		dist = ev->GetFloat( 4 );
	if ( ev->NumArgs() > 4 )
		eyaw = ev->GetFloat( 5 );
	if ( ev->NumArgs() > 5 )
		chance = ev->GetFloat( 6 );

	auto fm = std::make_unique<FinishingMove>();
	fm->statename = state;
	if ( dirstr == "front" )
		fm->direction = 0;
	else if ( dirstr == "behind" )
		fm->direction = 1;
	else if ( dirstr == "left" )
		fm->direction = 2;
	else if ( dirstr == "right" )
		fm->direction = 3;
	else 
		fm->direction = 0; // Front default
	fm->coneangle = coneangle;
	fm->distance = dist;
	fm->enemyyaw = eyaw;
	fm->chance = chance;

	finishingMoveList.push_back( std::move( fm ) );
}

void Player::clearFinishingMove( Event * )
{
	finishingMoveList.clear();
}

//--------------------------------------------------------------
//
// Name:			doFinishingMove
// Class:			Player
//
// Description:		Fires off the finishing move that's currently prepared
//
// Parameters:		Event *ev -- no params
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::doFinishingMove( Event * )
{
	movecontrol = MOVECONTROL_ABSOLUTE;
	
	if ( _finishState.length() )
	{
		State* newState = statemap_Torso->FindState( _finishState );
		if ( newState )
		{
			EvaluateState( newState );
			_doingFinishingMove = true;
			_finishActor->SetState("FINISH_ME");
		}
		else
			gi.WDPrintf( "Could not find state %s on doFinishingMove\n", _finishState.c_str() );
	}
}

//--------------------------------------------------------------
//
// Name:			forceTimeScale
// Class:			Player
//
// Description:		Forces timescale for the game
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::forceTimeScale( Event *ev )
{
	float timescale = 1.0f;
	if ( ev->NumArgs() > 0 )
		timescale = ev->GetFloat( 1 );

	char tmp[64];
	Com_sprintf( tmp, sizeof( tmp ), "timescale %f", timescale );

	G_SendCommandToPlayer(edict, tmp);
}

//--------------------------------------------------------------
//
// Name:			freezePlayer
// Class:			Player
//
// Description:		Freezes the player
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::freezePlayer( Event *ev )
{
	bool freeze = true;
	if ( ev->NumArgs() > 0 )
		freeze = ev->GetBoolean( 1 );

	level.playerfrozen = freeze;
}

//--------------------------------------------------------------
//
// Name:			immobilizePlayer
// Class:			Player
//
// Description:		Immobilizes the player (can only look around)
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::immobilizePlayer( Event *ev )
{
	bool freeze = true;

	if ( ev->NumArgs() > 0 )
		freeze = ev->GetBoolean( 1 );

	if ( freeze )
		flags |= FL_IMMOBILE;
	else
		flags &= ~FL_IMMOBILE;

}

//--------------------------------------------------------------
//
// Name:			setAttackType
// Class:			Player
//
// Description:		Sets the attack type of the attack
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::setAttackType( Event *ev )
{
	_attackType = ev->GetString( 1 );
}

//--------------------------------------------------------------
//
// Name:			getGameplayAnim
// Class:			Player
//
// Description:		Gets the anim name from the gameplay database
//					based on the current gameplayAnimIdx
//
// Parameters:		const str& objname -- The object
//
// Returns:			const str
//
//--------------------------------------------------------------
const str Player::getGameplayAnim(const str& objname)
{
	if ( !objname.length() || !getArchetype().length() )
		return "";

	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	str scopestr = getArchetype() + "." + objname;
	if ( !gpm->hasObject(scopestr) )
		return "";

	char tmpstr[6];
	snprintf(tmpstr, sizeof(tmpstr), "%d", _gameplayAnimIdx);
	return gpm->getStringValue(scopestr, tmpstr);
}

//--------------------------------------------------------------
//
// Name:			nextGameplayAnim
// Class:			Player
//
// Description:		Increment the the gameplay animation up to 
//					the maxchain value in the database.  Wrap
//					around afterwards.
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::nextGameplayAnim( Event *ev )
{
	if ( ev->NumArgs() < 1 )
		return;

	str objname = ev->GetString( 1 );
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	str scopestr = "CurrentPlayer.ChainedMoves";
	if ( !gpm->hasObject(scopestr) )
		return;

	int max = (int)gpm->getFloatValue(scopestr, "value");
	max++; // Increment to compensate for 0 based skill system, we always have to play the first anim
	if ( _gameplayAnimIdx < max )
		_gameplayAnimIdx++;
	else
		_gameplayAnimIdx = 1;

	// Max of 4 chains deep.
	if ( _gameplayAnimIdx > 4 )
		_gameplayAnimIdx = 1;
}

//--------------------------------------------------------------
//
// Name:			setGameplayAnim
// Class:			Player
//
// Description:		Sets the gameplayAnimIdx to the number specified
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::setGameplayAnim( Event *ev )
{
	int val = 1;
	if ( ev->NumArgs() > 0)
		val = ev->GetInteger( 1 );

	_gameplayAnimIdx = val;
}

//--------------------------------------------------------------
//
// Name:			skillChanged
// Class:			Player
//
// Description:		Handles skills when they change
//
// Parameters:		const str& objname -- Object in the database that has changed
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::skillChanged(const str& objname)
{
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	if ( !gpm->hasObject(objname) )
		return;

	float value = gpm->getFloatValue(objname, "value");
	if ( objname == "CurrentPlayer.BonusHP" && value > 0.0f )
	{
		if ( gpm->hasFormula("BonusHP") )
		{
			GameplayFormulaData fd(this);
			float hp = gpm->calculate("BonusHP", fd);
			float maxhp = max_health + ( max_health * hp );
			setMaxHealth(maxhp);
		}
	}
}

void Player::usePlayer( Event * )
{
}

//-----------------------------------------------------
//
// Name:		addRosterTeammate1
// Class:		Player
//
// Description:	Sets the third teammate in the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::addRosterTeammate1( Event* )
{
}

//-----------------------------------------------------
//
// Name:		addRosterTeammate2
// Class:		Player
//
// Description:	Adds the second teammate from the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::addRosterTeammate2( Event* )
{
}

//-----------------------------------------------------
//
// Name:		addRosterTeammate3
// Class:		Player
//
// Description:	Adds the third teammate from the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::addRosterTeammate3( Event* )
{

}

//-----------------------------------------------------
//
// Name:		addRosterTeammate4
// Class:		Player
//
// Description:	Adds the fourth teammate from the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::addRosterTeammate4( Event* )
{

}

//-----------------------------------------------------
//
// Name:		removeRosterTeammate1
// Class:		Player
//
// Description:	Removes the first teammate from the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::removeRosterTeammate1( Event* )
{
}

//-----------------------------------------------------
//
// Name:		removeRosterTeammate2
// Class:		Player
//
// Description:	Removes the second teammate from the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::removeRosterTeammate2( Event* )
{
}

//-----------------------------------------------------
//
// Name:		removeRosterTeammate3
// Class:		Player
//
// Description:	Removes the third teammate from the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::removeRosterTeammate3( Event* )
{
}

//-----------------------------------------------------
//
// Name:		removeRosterTeammate4
// Class:		Player
//
// Description:	Removes the fourth teammate from the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::removeRosterTeammate4( Event* )
{
}

void Player::incrementSecretsFound( void )
{
	_secretsFound++;

	// Update the cvar if we are greater

	if ( _secretsFound > g_secretCount->integer )
	{
		gi.cvar_set( "g_secretCount", va( "%d", _secretsFound ) );
	}
}

void Player::killAllDialog( Event * )
{
	killAllDialog();
}

void Player::killAllDialog()
{
	Actor *theActor;
	int i;

	for ( i = 1; i <= SleepList.NumObjects(); i++ )
		{
		theActor = (Actor*)SleepList.ObjectAt( i );
		theActor->StopDialog();
		}		

	for ( i = 1; i <= ActiveList.NumObjects(); i++ )
		{
		theActor = (Actor*)ActiveList.ObjectAt( i );
		theActor->StopDialog();
		}
}

void Player::setSkill( int skill )
{
	_skillLevel = skill;

	if ( _skillLevel < 0 )
		_skillLevel = 0;
	else if ( _skillLevel > 3 )
		_skillLevel = 3;

}

int Player::getSkill( void )
{
	return _skillLevel;
}

//-----------------------------------------------------
//
// Name:		
// Class:		
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::setBranchDialogActor( const Actor* actor)
{
	if( _branchDialogActor != 0)
		_branchDialogActor->clearBranchDialog();

	_branchDialogActor = (Actor*)actor;
}

//-----------------------------------------------------
//
// Name:		
// Class:		
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::clearBranchDialogActor( void )
{
	if( _branchDialogActor != 0)
		_branchDialogActor->clearBranchDialog( );

	_branchDialogActor = 0;
}
