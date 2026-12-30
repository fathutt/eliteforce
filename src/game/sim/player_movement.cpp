/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
All rights reserved. Derived from the Star Trek: Elite Force II 1.10 SDK.
Modifications Copyright (C) 2026 Hazard Engine contributors.
===========================================================================
*/

// GAME-10: Decomposed from player.cpp/player_systems.cpp (Player movement, pmove, ladder, angles and stance)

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
#include "hull_breach.h"
#include "progression_system.h"
#include "zerog_system.h"
#include <algorithm>
#include <cmath>

usercmd_t Player::GetLastUcmd(void) 
{
	return last_ucmd;
}

void Player::GetMoveInfo( pmove_t *pm )
{
	moveresult = pm->moveresult;
	
	if ( !deadflag )
	{
		v_angle[ 0 ] = pm->ps->viewangles[ 0 ];
		v_angle[ 1 ] = pm->ps->viewangles[ 1 ];
		v_angle[ 2 ] = pm->ps->viewangles[ 2 ];
		
		if ( moveresult == MOVERESULT_TURNED )
		{
			angles.y = v_angle[ 1 ];
			setAngles( angles );
			SetViewAngles( angles );
		}
	}
	
	setOrigin( Vector( pm->ps->origin[ 0 ], pm->ps->origin[ 1 ], pm->ps->origin[ 2 ] ) );
	velocity = Vector( pm->ps->velocity[ 0 ], pm->ps->velocity[ 1 ], pm->ps->velocity[ 2 ] );
	if ( pm->ps->pm_flags & PMF_ZEROG_SYMMETRIC_HULL )
	{
		viewheight = pm->ps->viewheight;
	}
	
	if ( ( client->ps.pm_flags & PMF_FROZEN ) || ( client->ps.pm_flags & PMF_NO_MOVE ) )
	{
		velocity = vec_zero;
	}
	else
	{
		if ( !vehicle )
			setSize( pm->mins, pm->maxs );
		else
			setSize( vehicle->_DriverBBoxMins , vehicle->_DriverBBoxMaxs );
	}
	
	// water type and level is set in the predicted code
	waterlevel = pm->waterlevel;
	watertype = pm->watertype;
	
	// Set the ground entity
	groundentity = NULL;
	if ( pm->ps->groundEntityNum != ENTITYNUM_NONE )
	{
		groundentity = &g_entities[ pm->ps->groundEntityNum ];
		airspeed = 350;
	}
}

void Player::SetMoveInfo( pmove_t *pm, const usercmd_t *ucmd )
{
	Vector move;
	
	//float test;
	//test = velocity[0];
	//test = velocity[1];
	//test = velocity[2];
	// set up for pmove
	memset( pm, 0, sizeof( pmove_t ) );
	
	velocity.copyTo( client->ps.velocity );
	
	pm->ps             = &client->ps;
	
	if ( ucmd )
	{
		pm->cmd            = *ucmd;
	}
	
	//pm->tracemask      = MASK_PLAYERSOLID;
	pm->tracemask      = edict->clipmask;
	pm->trace          = gi.trace;
	pm->pointcontents  = gi.pointcontents;
	pm->trypush        = TryPush;
	
	pm->ps->origin[ 0 ] = origin.x;
	pm->ps->origin[ 1 ] = origin.y;
	pm->ps->origin[ 2 ] = origin.z;
	
	pm->ps->velocity[ 0 ] = velocity.x;
	pm->ps->velocity[ 1 ] = velocity.y;
	pm->ps->velocity[ 2 ] = velocity.z;
	
	// save off pm_runtime
	if ( pm->ps->pm_runtime )
		pm_lastruntime = pm->ps->pm_runtime;
}

pmtype_t Player::GetMovePlayerMoveType( void )
{
	if ( getMoveType() == MOVETYPE_NOCLIP )
	{
		return PM_NOCLIP;
	}
	else if ( deadflag )
	{
		return PM_DEAD;
	}
	else if ( _forcedMoveType != PM_NONE )
	{
		return _forcedMoveType;
	}
	else
	{
		return PM_NORMAL;
	}
}

void Player::CheckGround( void )
{
	pmove_t pm;
	
	SetMoveInfo( &pm, current_ucmd );
	Pmove_GroundTrace( &pm );
	GetMoveInfo( &pm );
}

qboolean Player::AnimMove( const Vector &move, Vector *endpos )
{
	trace_t trace;
	int     mask;
	Vector  start( origin );
	Vector  end( origin + move );
	
	mask = MASK_PLAYERSOLID;
	
	// test the player position if they were a stepheight higher
	trace = G_Trace( start, mins, maxs, end, this, mask, true, "AnimMove" );
	if ( trace.fraction < 1 )
	{
		return TestMove( move, endpos );
	}
	else
	{
		if ( endpos )
		{
			*endpos = trace.endpos;
		}
		
		return true;
	}
}

qboolean Player::TestMove( const Vector &move, Vector *endpos )
{
	trace_t trace;
	Vector pos( origin + move );
	
	trace = G_Trace( origin, mins, maxs, pos, this, edict->clipmask, true, "TestMove" );
	if ( trace.allsolid )
	{
		// player is completely trapped in another solid
		if ( endpos )
		{
			*endpos = origin;
		}
		return false;
	}
	
	if ( trace.fraction < 1.0f )
	{
		Vector up( origin );
		up.z += STEPSIZE;
		
		trace = G_Trace( origin, mins, maxs, up, this, edict->clipmask, true, "TestMove" );
		if ( trace.fraction == 0.0f )
		{
			if ( endpos )
            {
				*endpos = origin;
            }
			return false;
		}
		
		Vector temp( trace.endpos );
		Vector end( temp + move );
		
		trace = G_Trace( temp, mins, maxs, end, this, edict->clipmask, true, "TestMove" );
		if ( trace.fraction == 0.0f )
		{
			if ( endpos )
            {
				*endpos = origin;
            }
			return false;
		}
		
		temp = trace.endpos;
		
		Vector down( trace.endpos );
		down.z = origin.z;
		
		trace = G_Trace( temp, mins, maxs, down, this, edict->clipmask, true, "TestMove" );
	}
	
	if ( endpos )
	{
		*endpos = trace.endpos;
	}
	
	return true;
}

void Player::CheckMoveFlags()
{
	trace_t trace;
	Vector start, end, fwd, yfwd;
	float oldsp, tracelen, real_dist;
	int content;
	Vector olddir( oldvelocity.x, oldvelocity.y, 0.0f );
	
	//MatrixTransformVector( base_righthand_pos, orientation, righthand_pos );
	//MatrixTransformVector( base_lefthand_pos, orientation, lefthand_pos );
	MatrixTransformVector( base_rightfoot_pos, orientation, rightfoot_pos );
	MatrixTransformVector( base_leftfoot_pos, orientation, leftfoot_pos );
	//righthand_pos += origin;
	//lefthand_pos += origin;
	rightfoot_pos += origin;
	leftfoot_pos += origin;
	
	//
	// Check if moving forward will cause the player to fall
	//
	start = origin + ( yaw_forward * 52.0f );
	end	= start;
	end.z -= STEPSIZE * 2.0f;
	
	trace = G_Trace( start, mins, maxs, end, this, edict->clipmask, true, "CheckMoveFlags" );
	canfall = !( trace.fraction < 1.0f );
	
	CheckGround();
	if ( !groundentity && ( velocity.z < -250.0f ) )
	{
		falling = true;
		hardimpact = false;
	}
	else
	{
		hardimpact = ( oldvelocity.z < -1000.0f );
		falling = false;
	}
	
	// check for running into walls
	oldsp = VectorNormalize( olddir );
	if ( ( oldsp > 250.0f ) && ( velocity * olddir < 5.0f ) )
		moveresult = MOVERESULT_HITWALL;
	
	//
	// Check if the useobject or useentity
	//
	start = origin;
	start[ 2 ] += viewheight;	
	GetVAngles().AngleVectors(&fwd);
	yfwd = yaw_forward;
	yfwd.normalize();
	
	// Normal test trace
	tracelen = 96.0f;
	content = MASK_USABLE;
	
	// If we have sv_showinfo on, use a better, longer trace.
	if ( sv_showinfo->integer )
	{
		_infoHudOn = true;
		tracelen = sv_showinfodist->value;
		
		if ( sv_showinfo->integer == 1 )
			content = MASK_ALL;
		else
			content = CONTENTS_BODY | CONTENTS_CORPSE;
	}
	
	// See if the cvar has been turned off, if so, clear the hud.
	if ( !sv_showinfo->integer && _infoHudOn )
	{
		G_EnableWidgetOfPlayer( edict, "InfoHUD", false );
		_infoHudOn = false;
	}
	
	float tracedist = tracelen / (Vector::Dot(fwd, yfwd)); // lengthen the trace to compensate for pitch
	end	= start + ( fwd * tracedist );
	trace = G_Trace( start, Vector(-5,-5,5), Vector(-5,-5,5), end, this, content, true, "CheckMoveFlags -- Checking for UseEntities" );
	if ( trace.ent && trace.ent->entity && ( trace.ent->entity != world ) )
	{
		atobject = trace.ent->entity;
		if ( trace.startsolid )
			trace.fraction = 0.0;
		atobject_dist = trace.fraction * tracedist;
		real_dist = (atobject_dist / tracedist) * tracelen; // real distance ignoring pitch
		atobject_dir.setXYZ( -trace.plane.normal[ 0 ], -trace.plane.normal[ 1 ], -trace.plane.normal[ 2 ] );
		
		if ( sv_showinfo->integer )
			showObjectInfo();
		
		if ( atobject->isSubclassOf( UseObject ) )
		{
			UseObject *uo = (UseObject *)(Entity *)atobject;
			handleUseObject(uo);
		}
		else 
		{
			Entity *ent = (Entity *)atobject;
			handleUseEntity(ent, real_dist); // see if this entity is usable
		}
	}
	else // Didn't hit anything
	{
		if ( sv_showinfo->integer )
		{
			G_EnableWidgetOfPlayer( edict, "InfoHUD", false );
		}
		
		clearActionType();
	}
	
	/*
	//
	// get the distances the player can move left, right, forward, and back
	//
	if ( ( movecontrol == MOVECONTROL_USER ) || ( movecontrol == MOVECONTROL_LEGS ) )
	{
		move_left_dist     = TestMoveDist( yaw_left * 128.0f );
		move_right_dist    = TestMoveDist( yaw_left * -128.0f );
		move_backward_dist = TestMoveDist( yaw_forward * -128.0f );
		move_forward_dist  = TestMoveDist( yaw_forward * 128.0f );
	}
	else
	{
		move_left_dist     = CheckMoveDist( yaw_left * 2.0f );
		move_right_dist    = CheckMoveDist( yaw_left * -2.0f );
		move_backward_dist = CheckMoveDist( yaw_forward * -2.0f );
		move_forward_dist  = CheckMoveDist( yaw_forward * 2.0f );
	}
	*/
}

qboolean Player::CheckMove( const Vector &move, Vector *endpos )
{
	return AnimMove( move, endpos );
}

void Player::ApplyPowerupEffects(int &moveSpeed)
{
	if ( _powerup )
		moveSpeed *= (int)_powerup->getMoveMultiplier();

	if ( _rune )
		moveSpeed *= (int)_rune->getMoveMultiplier();

	/* if ( poweruptype == POWERUP_SPEED )
		moveSpeed *= 2;
		
	if ( poweruptype == POWERUP_STEALTH )
	{
		if ( !(flags & FL_NOTARGET) )
			flags ^= FL_NOTARGET;
	}
		
	if ( poweruptype == POWERUP_PROTECTION )
	{
		if ( !(flags & FL_GODMODE) )
			flags ^= FL_GODMODE;
	}

	if ( poweruptype == POWERUP_FLIGHT )
	{
		client->ps.pm_flags |= PMF_FLIGHT;
	}	
	
	if ( poweruptype == POWERUP_ACCURACY )
	{
		// Tell the weapon we have the accuracy powerup
		Weapon *weap;
		weap = GetActiveWeapon( WEAPON_DUAL );
		if ( weap )
			weap->SetAccuracyPowerup( true );
	} */
}

//----------------------------------------------------------------
// Name:			applyWeaponSpeedModifiers
// Class:			Player
//
// Description:		Applies any weapon speed modifiers
//
// Parameters:		int *moveSpeed					- the move speed to modify
//
// Returns:			none
//----------------------------------------------------------------

void Player::applyWeaponSpeedModifiers( int *moveSpeed )
{
	Weapon *weap;

	weap = GetActiveWeapon( WEAPON_DUAL );

	if ( weap )
	{
		*moveSpeed *= (int) weap->getMoveSpeedModifier();
	}

}

void Player::ClientMoveLadder( usercmd_t *ucmd )
{	
	if ( _onLadder )
	{		
		// Get off the ladder if the player jumps, the player touches the ground while moving down, or the player
		//   is no longer on the ladder physically

		if ( ucmd->upmove > 0 )
		{
			velocity = _ladderNormal * sv_jumpvelocity->value;
			_nextLadderTime = level.time + 0.20;
		}
		else
		{
			Vector climbDir;
			Vector climbAngles;
			Vector playerForward;
			Vector playerLeft;
			Vector forward;
			Vector left;
			Vector climbForward;
			Vector climbLeft;
			Vector climbUp;
			bool goingUp;
			float upAmount;
			float rightAmount;
			float forwardAmount;
			trace_t trace;
			bool pushForward;
			
			// Change the forward velocity to directly up or down depending on how the player is facing and whether
			//   he is trying to go forwards or backwards

			v_angle.AngleVectors( &playerForward, &playerLeft );
			
			if ( playerForward.z > 0.0f )
				goingUp = true;
			else
				goingUp = false;

			if ( ucmd->forwardmove < 0 )
				goingUp = !goingUp;

			// Get the ladder climbing angles

			climbDir = -_ladderNormal;

			climbAngles = climbDir.toAngles();
			climbAngles.AngleVectors( &climbForward, &climbLeft, &climbUp );

			// Determine if we want to push against the ladder
			
			trace = G_Trace( origin, mins, maxs, origin + climbForward * 4, this, edict->clipmask, true, "ClientMoveLadder" );

			if ( trace.fraction < 1.0f )
				pushForward = false;
			else
				pushForward = true;

			// Get the forward/backwards movement of the player

			if ( ucmd->forwardmove < 0 )
				playerForward *= -1;

			// Get the up/down amount from the forward movement 

			upAmount = playerForward * climbUp;

			if ( ( upAmount >= -0.1f ) && ( upAmount <= 0.1f ) )
				upAmount = 0.1f;

			forwardAmount =  abs( (int)(playerForward * climbForward) );

			if ( upAmount >= 0.0f )
				upAmount += forwardAmount;
			else
				upAmount -= forwardAmount;

			// Get the left/right amount from the forward movement 

			rightAmount = playerForward * climbLeft;

			if ( ( rightAmount >= -0.1f ) && ( rightAmount <= 0.1f ) )
				rightAmount = 0.0f;

			// Calculate the forward movement

			forward = ( climbUp * upAmount + climbLeft * rightAmount ) * 0.5f;
			forward.normalize();

			if ( pushForward )
			{
				forward = ( climbForward + forward ) * 0.5f;
			}

			// Get the left/right movement of the player

			if ( ucmd->rightmove > 0 )
				playerLeft *= -1;

			// Get the up/down amount from the strafe movement 

			upAmount = playerLeft * climbUp;

			forwardAmount = playerLeft * climbForward;

			upAmount += forwardAmount;

			// Get the left/right amount from the strafe movement 

			rightAmount = playerLeft * climbLeft;

			if ( ( rightAmount >= -0.1f ) && ( rightAmount <= 0.1f ) )
				rightAmount = 0.0f;

			// Calculate the strafe movement

			left = ( climbUp * upAmount + climbLeft * rightAmount ) * 0.5f;
			left.normalize();

			if ( pushForward )
			{
				left = ( climbForward + left ) * 0.5f;
			}

			// Change our velocity based on the forward/strafe movements calculated

			forward.normalize();

			forward *= abs( ucmd->forwardmove ) / 127.0f * sv_maxspeed->value * 0.75f;

			left *= abs( ucmd->rightmove ) / 127.0f * sv_maxspeed->value * 0.75f;
			
			velocity = forward + left;
			
			ucmd->forwardmove = 0;
			
			client->ps.pm_flags |= PMF_NO_GRAVITY;

			// If we have a groundentity and we are going down get off the ladder

			if ( groundentity && !goingUp )
			{
				_nextLadderTime = level.time + 0.20;
			}
		}

		_onLadder = false;
	}
}

void Player::ClientMoveDuck( usercmd_t *ucmd )
{
	if ( client->ps.pm_flags & PMF_DUCKED )
	{
		// See if we can stand where we are, otherwise we have to stay ducked.
		Vector newmins( mins );
		Vector newmaxs( maxs );
		Vector tmporg( origin );
		trace_t trace;
		tmporg[ 2 ] += 2.0f;
		newmins[ 2 ] = kDefaultPlayerHull.minsZ;
		newmaxs[ 2 ] = kDefaultPlayerHull.standMaxZ;
		trace = G_Trace( tmporg, newmins, newmaxs, tmporg, this, edict->clipmask, true, "checkcanstand" );
		if ( trace.startsolid )
		{
			client->ps.pm_flags |= PMF_DUCKED;
		}
		else
		{
			client->ps.pm_flags &= ~PMF_DUCKED;
		}
	}
	
	if ( ucmd->upmove < 0 && sv_cancrouch->integer )
		client->ps.pm_flags |= PMF_DUCKED;
}

//-----------------------------------------------
//	Name:			ClientMoveLean
//
//	Class:			Player
//
//	Description:	Leans the player
//
//	Parameters:		ucmd - the structure of user commands from the client
//
//	Returns:		None
//-----------------------------------------------
void Player::ClientMoveLean( usercmd_t * )
{
/*
	client->ps.pm_flags &= ~(PMF_LEAN_RIGHT | PMF_LEAN_LEFT);
	
	if(ucmd->lean > 0)
	{
		client->ps.pm_flags |= PMF_LEAN_RIGHT;
	}
	
	if(ucmd->lean < 0)
	{
		client->ps.pm_flags |= PMF_LEAN_LEFT;
	}
	*/
}

void Player::ClientMoveFlagsAndSpeeds( int moveSpeed, int noclipSpeed, int crouchSpeed, int airSpeed )
{
	if ( level.playerfrozen || ( flags & FL_STUNNED ) )
	{
		client->ps.pm_flags |= PMF_FROZEN;
	}
	
	if ( ( flags & FL_IMMOBILE ) || ( flags & FL_PARTIAL_IMMOBILE ) )
	{
		client->ps.pm_flags |= PMF_NO_MOVE;
		//client->ps.pm_flags |= PMF_NO_PREDICTION;
	}
	
	if ( movecontrol == MOVECONTROL_ANIM )
		client->ps.pm_flags |= PMF_NO_PREDICTION;
	
	if ( !groundentity )
	{
		client->ps.speed = airSpeed;
	}
	else if ( getMoveType() == MOVETYPE_NOCLIP || ( waterlevel > 1 ) )
	{
		// No clip underwater speeds
		if ( last_ucmd.buttons & BUTTON_RUN )
			client->ps.speed = noclipSpeed;
		else
			client->ps.speed = noclipSpeed/2;
	}
	else
	{
		// Duck speed
		if ( client->ps.pm_flags & PMF_DUCKED )
		{
			client->ps.speed = crouchSpeed;	
		}
		else
		{
			// Normal run/walk speed
			if ( sv_useanimmovespeed->integer || movecontrol == MOVECONTROL_ANIM )
			{
				client->ps.speed = (int) animspeed;
			}
			else
			{
				if ( last_ucmd.buttons & BUTTON_RUN )
					client->ps.speed = moveSpeed;
				else
					client->ps.speed = moveSpeed/2;
			}
		}
	}
	
	if ( getMoveType() == MOVETYPE_NOCLIP )
	{
		// Normal noclip speed (run/walk)
		if ( last_ucmd.buttons & BUTTON_RUN )
			client->ps.speed = noclipSpeed;
		else
			client->ps.speed = noclipSpeed/2;
	}
	
	if ( sv_instantjump->integer )
		client->ps.instantJump = true;
	else
		client->ps.instantJump = false;

	if ( sv_strafeJumpingAllowed->integer )
		client->ps.strafeJumpingAllowed = true;
	else
		client->ps.strafeJumpingAllowed = false;
}

void Player::ClientMoveMisc( usercmd_t *ucmd )
{
	// We're falling, can't move around in the air
	if ( client->ps.feetfalling && ( waterlevel < 2 ) && !( client->ps.pm_time ) )
	{
		ucmd->forwardmove = 0;
		ucmd->rightmove = 0;
	}
	
	// Fake player, cancel any movement input
	if ( fakePlayer_active || movecontrol == MOVECONTROL_ANIM )
	{
		ucmd->forwardmove = 0;
		ucmd->rightmove = 0;
		ucmd->upmove = 0;
	}
}

void Player::ClientMove( usercmd_t *ucmd )
{
	pmove_t pm;
	Vector move;
	
	int moveSpeed;
	int noclipSpeed = (int) sv_noclipspeed->value;
	int crouchSpeed;
	int airSpeed;
	
	if ( world->getPhysicsVar( WORLD_PHYSICS_MAXSPEED ) != -1.0f )
		moveSpeed = (int) world->getPhysicsVar( WORLD_PHYSICS_MAXSPEED );
	else
		moveSpeed = (int) sv_maxspeed->value;
	
	if ( sv_crouchspeed->value > 0.0f )
		crouchSpeed = (int) sv_crouchspeed->value;
	else
		crouchSpeed = (int)((float)moveSpeed * 0.5);
	
	if ( sv_airmaxspeed->value > 0.0f )
		airSpeed = (int) sv_airmaxspeed->value;
	else
		airSpeed = moveSpeed;
	
	// Save off current origin
	oldorigin = origin;
	
	client->ps.pm_type = GetMovePlayerMoveType();
	
	// Clear movement flags
	client->ps.pm_flags &= ~( PMF_FLIGHT | PMF_FROZEN | PMF_NO_PREDICTION | PMF_NO_MOVE | PMF_HAVETARGET | PMF_NO_GRAVITY );
	
	// Modify speeds 
	
	ApplyPowerupEffects( moveSpeed );
	applyWeaponSpeedModifiers( &moveSpeed );
	
	ApplyPowerupEffects( crouchSpeed );
	applyWeaponSpeedModifiers( &crouchSpeed );
	
	ApplyPowerupEffects( airSpeed );
	applyWeaponSpeedModifiers( &airSpeed );
	
	// Handle ducking
	ClientMoveDuck(ucmd);
	
	//Handle leaning
	ClientMoveLean(ucmd);
	
	// Movement speed and mobility flags
	ClientMoveFlagsAndSpeeds(moveSpeed, noclipSpeed, crouchSpeed, airSpeed);
	
	// Misc movement stuff, like falling, and fake player control
	ClientMoveMisc(ucmd);
	
	// Handle ladder situations
	ClientMoveLadder(ucmd);
	
	// Gravity modifier
	client->ps.gravity = (int)(sv_currentGravity->value * gravity);

	// Perform ground trace first so Mag-Lock sees current ground contact.
	CheckGround();

	auto& zg = hz_sim::ZeroGSystem::Get();
	hz_sim::PlayerZeroGState& pst = zg.GetPlayerStateMutable();
	const float cmdDt = std::clamp( static_cast<float>( ucmd->msec ) * 0.001f, 0.001f, 0.1f );
	const float playerPos[3] = { origin.x, origin.y, origin.z };
	pst.inZeroG = zg.IsPointInZeroG( playerPos );
	pst.inVacuum = zg.IsPointInVacuum( playerPos );
	pst.magLeapCooldown = std::max( 0.0f, pst.magLeapCooldown - cmdDt );

	zg.UpdatePlayerO2( pst.o2Pct, pst.inVacuum, cmdDt );
	if ( pst.inVacuum && pst.o2Pct <= 0.0f && !( flags & FL_GODMODE ) && health > 0.0f )
	{
		pst.o2DamageAccum += cmdDt;
		if ( pst.o2DamageAccum >= 1.0f )
		{
			pst.o2DamageAccum -= 1.0f;
			Damage( world, world, 4.0f, origin, vec_zero, vec_zero, 0, DAMAGE_NO_ARMOR, MOD_DROWN );
		}
	}
	else
	{
		pst.o2DamageAccum = 0.0f;
	}

	if ( !pst.magLocked && getMoveType() != MOVETYPE_NOCLIP )
	{
		float pullVel[3]{};
		if ( zg.ComputeBreachPull( playerPos, pullVel ) )
		{
			velocity.x += pullVel[0] * cmdDt;
			velocity.y += pullVel[1] * cmdDt;
			velocity.z += pullVel[2] * cmdDt;
		}
	}

	const bool wasMagLeaping = pst.magLeaping;
	const bool wasZeroGSymmetric = ( client->ps.pm_flags & PMF_ZEROG_SYMMETRIC_HULL ) != 0;
	if ( getMoveType() == MOVETYPE_NOCLIP || !pst.inZeroG )
	{
		const Vector prevUp( pst.magNormal[0], pst.magNormal[1], pst.magNormal[2] );
		pst.mode = hz_sim::ZeroGMode::Gravity;
		pst.magLocked = false;
		pst.magLeaping = false;
		pst.hasMagLeapTargetNormal = false;
		pst.magNormal[0] = 0.0f;
		pst.magNormal[1] = 0.0f;
		pst.magNormal[2] = 1.0f;
		client->ps.pm_flags &= ~( PMF_MAG_LOCK | PMF_ZEROG_SYMMETRIC_HULL );
		client->ps.magNormal[0] = 0.0f;
		client->ps.magNormal[1] = 0.0f;
		client->ps.magNormal[2] = 1.0f;

		if ( wasZeroGSymmetric && getMoveType() != MOVETYPE_NOCLIP )
		{
			// De-penetrate before expanding from symmetric [-18..18]^3 hull back to full standing hull.
			const Vector standMins( kDefaultPlayerHull.minsX, kDefaultPlayerHull.minsY, kDefaultPlayerHull.minsZ );
			const Vector standMaxs( kDefaultPlayerHull.maxsX, kDefaultPlayerHull.maxsY, kDefaultPlayerHull.standMaxZ );
			const Vector crouchMaxs( kDefaultPlayerHull.maxsX, kDefaultPlayerHull.maxsY, kDefaultPlayerHull.crouchMaxZ );
			const trace_t standCheck = G_Trace( origin, standMins, standMaxs, origin, this, edict->clipmask, true, "ZeroGExitStand" );
			if ( standCheck.startsolid || standCheck.allsolid )
			{
				bool resolved = false;
				const Vector candidates[3] = {
					origin + prevUp * 64.0f,
					origin + Vector( 0.0f, 0.0f, -64.0f ),
					origin + Vector( 0.0f, 0.0f, 32.0f )
				};
				for ( int ci = 0; ci < 3; ++ci )
				{
					const trace_t sweep = G_Trace( origin, mins, maxs, candidates[ci], this, edict->clipmask, true, "ZeroGExitSweep" );
					const Vector tryPos( sweep.endpos[0], sweep.endpos[1], sweep.endpos[2] );
					const trace_t verify = G_Trace( tryPos, standMins, standMaxs, tryPos, this, edict->clipmask, true, "ZeroGExitVerify" );
					if ( !verify.startsolid && !verify.allsolid )
					{
						setOrigin( tryPos );
						client->ps.origin[0] = tryPos.x;
						client->ps.origin[1] = tryPos.y;
						client->ps.origin[2] = tryPos.z;
						resolved = true;
						break;
					}
				}
				if ( !resolved )
				{
					client->ps.pm_flags |= PMF_DUCKED;
					setSize( standMins, crouchMaxs );
					viewheight = kDefaultPlayerHull.crouchViewHeight;
					client->ps.viewheight = kDefaultPlayerHull.crouchViewHeight;
				}
			}
		}
	}
	else
	{
		client->ps.pm_flags |= PMF_ZEROG_SYMMETRIC_HULL;
		float curUp[3];
		hz_sim::ZeroGSystem::NormalizeOrUp( pst.magNormal, curUp );
		trace_t magTrace = G_Trace(
			origin, mins, maxs,
			origin - Vector( curUp[0], curUp[1], curUp[2] ) * hz_sim::ZeroGSystem::kMagLockMaxSurfaceDist,
			this, edict->clipmask, true, "ZeroGMagLock" );
		// Fallback radial wall/ceiling probe so mag-boots latch onto nearby walls or ceilings.
		if ( magTrace.fraction >= 1.0f && pst.magLockPreferred && !pst.magLeaping )
		{
			static const float kDirs[6][3] = {
				{ 0, 0, -1 }, { 0, 0, 1 }, { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }
			};
			for ( int di = 0; di < 6; ++di )
			{
				const trace_t probe = G_Trace(
					origin, mins, maxs,
					origin + Vector( kDirs[di][0], kDirs[di][1], kDirs[di][2] ) * hz_sim::ZeroGSystem::kMagLockMaxSurfaceDist,
					this, edict->clipmask, true, "ZeroGMagProbe" );
				if ( probe.fraction < magTrace.fraction )
				{
					magTrace = probe;
				}
			}
		}
		const float hitNormLen = VectorLength( magTrace.plane.normal );
		const bool nearSurface = ( groundentity != nullptr ) ||
								 ( magTrace.fraction < 1.0f && hitNormLen > 0.5f );

		if ( pst.magLeaping )
		{
			pst.mode = hz_sim::ZeroGMode::Eva;
			pst.magLocked = false;
			client->ps.pm_flags &= ~PMF_MAG_LOCK;
			client->ps.pm_flags |= PMF_NO_GRAVITY;
			client->ps.gravity = 0;
		}
		else if ( pst.magLockPreferred && nearSurface )
		{
			if ( magTrace.fraction < 1.0f && hitNormLen > 0.5f )
			{
				hz_sim::ZeroGSystem::NormalizeOrUp( magTrace.plane.normal, pst.magNormal );
			}
			pst.mode = hz_sim::ZeroGMode::MagLock;
			pst.magLocked = true;
			client->ps.pm_flags |= PMF_MAG_LOCK;
			client->ps.pm_flags |= PMF_NO_GRAVITY;
			client->ps.gravity = 0;
			if ( ucmd->upmove >= 10 && !( client->ps.pm_flags & PMF_JUMP_HELD ) && pst.magLeapCooldown <= 0.0f )
			{
				float eyeArr[3]{};
				hz_sim::ZeroGSystem::ComputeMagEyePos( playerPos, pst.magNormal, static_cast<float>( viewheight ), eyeArr );
				const Vector eye( eyeArr[0], eyeArr[1], eyeArr[2] );
				float fwdArr[3]{}, leftArr[3]{}, upArr[3]{};
				const float angArr[3] = { v_angle.x, v_angle.y, v_angle.z };
				hz_sim::ZeroGSystem::ComputeMagBasis( pst.magNormal, angArr, fwdArr, leftArr, upArr );
				const Vector fwd( fwdArr[0], fwdArr[1], fwdArr[2] );
				const trace_t leapTrace = G_Trace(
					eye, vec_zero, vec_zero, eye + fwd * hz_sim::ZeroGSystem::kMagLeapMaxRange,
					this, MASK_PLAYERSOLID, false, "MagLeap" );
				if ( leapTrace.fraction < 1.0f )
				{
					const float targetPt[3] = { leapTrace.endpos[0], leapTrace.endpos[1], leapTrace.endpos[2] };
					const bool gyro = hz_sim::ProgressionSystem::Get().IsModuleEquipped( hz_sim::MODBIT_ZEROG_GYRO );
					float launchVel[3]{};
					if ( zg.ComputeMagLeapVelocity( playerPos, targetPt, gyro, launchVel ) )
					{
						velocity.setXYZ( launchVel[0], launchVel[1], launchVel[2] );
						pst.magLeaping = true;
						pst.magLocked = false;
						pst.mode = hz_sim::ZeroGMode::Eva;
						pst.magLeapCooldown = 0.35f;
						hz_sim::ZeroGSystem::NormalizeOrUp( leapTrace.plane.normal, pst.magLeapTargetNormal );
						pst.hasMagLeapTargetNormal = true;
						client->ps.pm_flags &= ~PMF_MAG_LOCK;
						client->ps.pm_flags |= ( PMF_NO_GRAVITY | PMF_JUMP_HELD );
						client->ps.gravity = 0;
						ucmd->upmove = 0;
						groundentity = nullptr;
					}
				}
			}
		}
		else
		{
			pst.mode = hz_sim::ZeroGMode::Eva;
			pst.magLocked = false;
			client->ps.pm_flags &= ~PMF_MAG_LOCK;
			client->ps.pm_flags |= PMF_NO_GRAVITY;
			client->ps.gravity = 0;
		}
		client->ps.magNormal[0] = pst.magNormal[0];
		client->ps.magNormal[1] = pst.magNormal[1];
		client->ps.magNormal[2] = pst.magNormal[2];
	}

	// Apply progression mag-boot speed multiplier when Mag-Lock is active.
	if ( pst.mode == hz_sim::ZeroGMode::MagLock )
	{
		client->ps.speed = (int)( (float)client->ps.speed * hz_sim::ProgressionSystem::Get().GetMagBootSpeedMultiplier() );
	}

	// MOV-01: Tactical slide (grounded or mag-locked; 49u hull fits 52u Jefferies tubes).
	if ( getMoveType() != MOVETYPE_NOCLIP && !deadflag && !vehicle && !_onLadder )
	{
		const bool groundedOrMag = ( groundentity != nullptr ) || pst.magLocked;
		const bool wantsJump = ( ucmd->upmove >= 10 ) && !( client->ps.pm_flags & PMF_JUMP_HELD );
		const bool wantsCrouch = ( ucmd->upmove < 0 ) || ( ( client->ps.pm_flags & PMF_DUCKED ) != 0 && !wantsJump );
		float slideVel[3] = { velocity.x, velocity.y, velocity.z };
		bool jumpCancelled = false;
		const bool slidingNow = zg.StepSlide(
			groundedOrMag, wantsCrouch, wantsJump, pst.magNormal, slideVel, cmdDt, nullptr, &jumpCancelled );
		if ( slidingNow || jumpCancelled )
		{
			velocity.setXYZ( slideVel[0], slideVel[1], slideVel[2] );
			const float curSpd = std::sqrt( slideVel[0] * slideVel[0] + slideVel[1] * slideVel[1] + slideVel[2] * slideVel[2] );
			client->ps.speed = std::max( client->ps.speed, static_cast<int>( std::ceil( curSpd ) ) );
		}
		if ( slidingNow )
		{
			client->ps.pm_flags |= PMF_DUCKED;
		}
		else if ( jumpCancelled )
		{
			const Vector standMaxs( maxs.x, maxs.y, kDefaultPlayerHull.standMaxZ );
			const Vector probeOrg = origin + Vector( 0.0f, 0.0f, 2.0f );
			const trace_t headTr = G_Trace( probeOrg, mins, standMaxs, probeOrg, this, edict->clipmask, true, "SlideJumpStand" );
			if ( !headTr.startsolid )
			{
				client->ps.pm_flags &= ~PMF_DUCKED;
			}
		}
	}

	// Perform the move
	SetMoveInfo( &pm, ucmd );
	Pmove( &pm );
	GetMoveInfo( &pm );
	ProcessPmoveEvents( pm.pmoveEvent );

	// Land MagLeap only on solid world/brush impact, ignoring triggers and pickups.
	bool hitSolidSurface = ( groundentity != nullptr || moveresult == MOVERESULT_HITWALL );
	if ( wasMagLeaping && pst.magLeaping && !hitSolidSurface )
	{
		for ( int ti = 0; ti < pm.numtouch; ++ti )
		{
			const int entNum = pm.touchents[ ti ];
			if ( entNum < 0 || entNum >= MAX_GENTITIES )
			{
				continue;
			}
			const gentity_t *ge = &g_entities[ entNum ];
			if ( !ge->inuse || ( ge->solid != SOLID_BSP && ge->solid != SOLID_BBOX ) )
			{
				continue;
			}
			if ( ge->entity && ( ge->entity->isSubclassOf( Trigger ) || ge->entity->isSubclassOf( Item ) ) )
			{
				continue;
			}
			hitSolidSurface = true;
			break;
		}
	}

	if ( wasMagLeaping && pst.magLeaping && hitSolidSurface )
	{
		pst.magLeaping = false;
		pst.magLocked = true;
		pst.magLockPreferred = true;
		pst.mode = hz_sim::ZeroGMode::MagLock;
		if ( pst.hasMagLeapTargetNormal )
		{
			pst.magNormal[0] = pst.magLeapTargetNormal[0];
			pst.magNormal[1] = pst.magLeapTargetNormal[1];
			pst.magNormal[2] = pst.magLeapTargetNormal[2];
			pst.hasMagLeapTargetNormal = false;
		}
		client->ps.magNormal[0] = pst.magNormal[0];
		client->ps.magNormal[1] = pst.magNormal[1];
		client->ps.magNormal[2] = pst.magNormal[2];
		client->ps.pm_flags |= PMF_MAG_LOCK;
		velocity = vec_zero;
		client->ps.velocity[0] = client->ps.velocity[1] = client->ps.velocity[2] = 0.0f;
	}
	
	// Animation driven stuff happens here
	if ( ( getMoveType() == MOVETYPE_NOCLIP ) || !( client->ps.pm_flags & PMF_NO_PREDICTION ) )
	{
		total_delta = vec_zero;
	}
	else
	{
		if ( movecontrol == MOVECONTROL_ABSOLUTE )
		{
			velocity = vec_zero;
		}
		
		if ( total_delta != vec_zero )
		{
			// Animation driven move
			MatrixTransformVector( total_delta, orientation, move );
			CheckMove( move, &origin );
			setOrigin( origin );
			CheckGround();
		}
	}
	
	total_delta = vec_zero;
	
	TouchStuff( &pm );
	
	// Debug output
	if ( ( whereami->integer ) && ( origin != oldorigin ) )
		gi.DPrintf( "x %8.2f y%8.2f z %8.2f area %2d\n", origin[ 0 ], origin[ 1 ], origin[ 2 ], edict->areanum );
}

/*
==============
ClientThink

This will be called once for each client frame, which will
usually be a couple times for each server frame.
==============
*/
void Player::ClientThink( Event * )
{
	// sanity check the command time to prevent speedup cheating
	if ( current_ucmd->serverTime > level.inttime )
	{
		//
		// we don't want any future commands, these could be from the previous game
		//
		return;
	   }
	
	if ( current_ucmd->serverTime < ( level.inttime - 1000 ) )
	{
		current_ucmd->serverTime = level.inttime - 1000;
	   }
	
	if ( ( current_ucmd->serverTime - client->ps.commandTime ) < 1 )
	{
		return;
	}
	
	_started = true;

	last_ucmd   = *current_ucmd;
	new_buttons	= current_ucmd->buttons & ~buttons;
	buttons		= current_ucmd->buttons;
	
	// Handle Heath Regen if it's in the gameplay database
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	str scopestr = "CurrentPlayer.HPRegen";
	if ( gpm->hasObject(scopestr) )
	{
		int value = (int)gpm->getFloatValue(scopestr, "value");
		if ( level.inttime > _nextRegenTime && value > 0 )
		{
			_nextRegenTime = level.inttime + ((6-value) * 1000);
			AddHealth(1.0f);
		}
	}
	
	if ( _useEntityStartTimer != 0.0f )
	{
		if ( level.time > _useEntityStartTimer )
		{
			_usingEntity = false;
			_useEntityStartTimer = 0.0f;
		}
	}
		
	if ( current_ucmd->thirdperson )
		_isThirdPerson = true;
	else
		_isThirdPerson = false;
	
	// Set cvar values
	if ( world->getPhysicsVar( WORLD_PHYSICS_AIRACCELERATE ) != -1.0f )
		client->ps.pm_airaccelerate = (int)  world->getPhysicsVar( WORLD_PHYSICS_AIRACCELERATE );
	else
		client->ps.pm_airaccelerate = (int) sv_airaccelerate->value;
	
	client->ps.pm_wateraccelerate = (int) sv_wateraccelerate->value;
	client->ps.pm_stopspeed = (int) sv_stopspeed->value;
	client->ps.pm_friction = (int) sv_friction->value;
	client->ps.pm_waterfriction = (int) sv_waterfriction->value;
	client->ps.jumpvelocity = (int) sv_jumpvelocity->value;
	
	client->ps.crouchjumpvelocity = (int) sv_crouchjumpvelocity->value;
	
	client->ps.pm_accelerate = (int) sv_accelerate->value;
	const int defaultVh = ( sv_defaultviewheight && sv_defaultviewheight->value >= 64.0f )
		? (int)sv_defaultviewheight->value : kDefaultPlayerHull.standViewHeight;
	client->ps.pm_defaultviewheight = defaultVh;
	
	viewheight = client->ps.pm_defaultviewheight;
	
	
	
	if ( level.intermissiontime )
	{
		client->ps.pm_flags |= PMF_FROZEN;
		
		if (g_endintermission->integer > 0 )
		{
			g_endintermission->integer = 0;
			level.exitintermission = true;
		}
		// can exit intermission after 10 seconds (default)
		if ( (( level.time - level.intermissiontime ) > level.intermission_advancetime)
			&& (level.intermission_advancetime != 0))
		{
			level.exitintermission = true;
		}
		
		// Save cmd angles so that we can get delta angle movements next frame
		client->cmd_angles[ 0 ] = SHORT2ANGLE( current_ucmd->angles[ 0 ] );
		client->cmd_angles[ 1 ] = SHORT2ANGLE( current_ucmd->angles[ 1 ] );
		client->cmd_angles[ 2 ] = SHORT2ANGLE( current_ucmd->angles[ 2 ] );
		
		return;
	}
	
	moveresult = MOVERESULT_NONE;
	
	if ( !vehicle || !vehicle->Drive( current_ucmd ) )
	{
		ClientMove( current_ucmd );
	}
	
	if ( vehicle )
	{
		pmove_t pm;
		
		SetMoveInfo( &pm, current_ucmd );
		Pmove( &pm );
	}
	

	if(current_ucmd)
	{
		_crossHairXOffset		= current_ucmd->choffset[0];
		_crossHairYOffset		= current_ucmd->choffset[1];
	}
	

	client->ps.pm_flags &= ~(PMF_RADAR_MODE | PMF_SCANNER );
	
	CheckForTargetedEntity();
	ProcessTargetedEntity();
	
	Weapon *weap;
	weap = GetActiveWeapon( WEAPON_DUAL );
	if ( weap )
	{
		if(weap->GetPutaway())
		{
			//			weap->SetTargetedEntity(0);
		}
		else
		{
			//			weap->SetRealViewOrigin();
			//			weap->SetThirdPerson();
			//			weap->SetCHOffset( current_ucmd->choffset[0],  current_ucmd->choffset[1]);
	
			weap->ProcessTargetedEntity(GetTargetedEntity());
		}

		if ( ( ( weap->GetFireType( FIRE_MODE1 ) == FT_CONTROL_PROJECTILE ) && ( new_buttons & BUTTON_ATTACKLEFT ) ) ||
			 ( ( weap->GetFireType( FIRE_MODE2 ) == FT_CONTROL_PROJECTILE ) && ( new_buttons & BUTTON_ATTACKRIGHT ) ) )
		{
			weap->toggleProjectileControl();
		}

		if ( ( ( weap->GetFireType( FIRE_MODE1 ) == FT_CONTROL_ZOOM ) && ( new_buttons & BUTTON_ATTACKLEFT ) ) ||
			 ( ( weap->GetFireType( FIRE_MODE2 ) == FT_CONTROL_ZOOM ) && ( new_buttons & BUTTON_ATTACKRIGHT ) ) )
		{
			weap->changeZoomStage( 40.0f, 10.0f );
		}

		if ( ( last_ucmd.buttons & ( BUTTON_ATTACKLEFT | BUTTON_ATTACKRIGHT ) ) &&
			 ( weap->getName().icmpn( "Tricorder", 9 ) == 0 || weap->getName().icmpn( "Phaser", 6 ) == 0 ) )
		{
			trace_t vt{};
			GetViewTrace( vt, MASK_SHOT, 256.0f );
			if ( vt.fraction < 1.0f && ( !vt.ent || !vt.ent->entity || !vt.ent->entity->isSubclassOf( Actor ) ) )
			{
				const float hitPt[3] = { vt.endpos[0], vt.endpos[1], vt.endpos[2] };
				hz_sim::ZeroGSystem::Get().TryFieldRepairAt( hitPt, 45.0f * level.frametime, 96.0f );
			}
		}
	}
	
	// If we're charging up for a special move, set the current time
	if ( specialMoveCharge > 0.0f )
	{
		specialMoveCharge = level.time;
		//gi.Printf("Charging Up... Time: %.2f\n",specialMoveEndTime - level.time);
	}
	
	
	// only evaluate the state when not noclipping
	if ( getMoveType() == MOVETYPE_NOCLIP )
	{
		// force the stand animation if were in noclip
		SetAnim( "idle", all );
	}
	else
	{
		// set flags for state machine
		CheckMoveFlags();
		EvaluateState();
		
		if ( groundentity && groundentity->entity && groundentity->entity->isSubclassOf( Actor ) )
		{
			Event *event = new Event( EV_Actor_Push );
			event->AddVector( Vector( 0.0f, 0.0f, -10.0f ) );
			groundentity->entity->PostEvent( event, 0.0f );
		}
	}
	
	oldvelocity = velocity;
	old_v_angle  = v_angle;
	
	// If we're dying, check for respawn
	if ( ( deadflag == DEAD_DEAD && ( level.time > respawn_time ) ) )
	{
		if ( ( new_buttons & BUTTON_ATTACKRIGHT ) || ( new_buttons & BUTTON_ATTACKLEFT ) )
		{
			G_RestartLevelWithDelay( 1.0f );
		}
	}
	
	// Save cmd angles so that we can get delta angle movements next frame
	client->cmd_angles[ 0 ] = SHORT2ANGLE( current_ucmd->angles[ 0 ] );
	client->cmd_angles[ 1 ] = SHORT2ANGLE( current_ucmd->angles[ 1 ] );
	client->cmd_angles[ 2 ] = SHORT2ANGLE( current_ucmd->angles[ 2 ] );

	if ( client->ps.pm_flags & PMF_CAMERA_VIEW )
	{
		VectorCopy( current_ucmd->realvieworigin, client->ps.camera_origin );
		VectorCopy( current_ucmd->realviewangles, client->ps.camera_angles );
	}
	
	if ( g_logstats->integer )
	{
		if ( !_logfile_started )
		{
			ProcessEvent( EV_Player_LogStats );
			_logfile_started = true;
		}
	}
	
	if ( ( last_ucmd.buttons & BUTTON_USE ) != 0 )
		ProcessEvent( EV_Player_DoUse );
	
	if ( ( last_ucmd.buttons & BUTTON_DROP_RUNE ) != 0 )
		dropRune();
	
	if ( ( last_ucmd.buttons & BUTTON_TRANSFER_ENERGY ) != 0 )
		transferEnergy();
	
	// Check for incoming melee attacks and set the incomingMeleeAttack flag
	incomingMeleeAttack = false;
	if ( meleeAttackerList.NumObjects() )
	{
		Entity *attacker;
		int i;
		for( i = meleeAttackerList.NumObjects() ; i >= 1 ; i-- )
		{
			attacker = (Entity*)meleeAttackerList.ObjectAt(i);
			if ( !attacker )
				continue;
			
			if ( attacker->isSubclassOf(Actor) )
			{
				Actor *act = (Actor *)attacker;
				if ( act->in_melee_attack )
					incomingMeleeAttack = true;
				else
					meleeAttackerList.RemoveObjectAt( i );
			}
		}
		
		// No one is attacking us, make sure the list is clear
		if ( !incomingMeleeAttack )
			meleeAttackerList.ClearObjectList();
	}
}

void Player::turnTowardsEntity( Event *ev )
{
	Entity *entity;
	Vector dir;
	Vector angles;
	Event *turnEvent;
	float currentYaw;
	float yawDiff;

	entity = ev->GetEntity( 1 );

	if ( !entity )
		return;

	// Get the angles to the entity

	dir = entity->origin - origin;
	dir.normalize();

	angles = dir.toAngles();

	// Get the yaw difference

	currentYaw = anglemod( v_angle[ YAW ] );

	yawDiff = angles[ YAW ] - currentYaw;

	yawDiff = AngleNormalize180( yawDiff );

	// Actually turn the appropriate amount
	
	turnEvent = new Event( EV_Player_Turn );
	turnEvent->AddFloat( yawDiff );
	ProcessEvent( turnEvent );
}

void Player::Turn( Event *ev )
{
	float yaw;
	float time;
	int numFrames;
	
	yaw = ev->GetFloat( 1 );

	if ( ev->NumArgs() > 1 )
		time = ev->GetFloat( 2 );
	else
		time = 0.5;

	numFrames = (int)(time * ( 1 / level.frametime ));
	time = numFrames * level.frametime;
	
	CancelEventsOfType( EV_Player_TurnUpdate );
	
	if ( time > 0 )
	{
		ev = new Event( EV_Player_TurnUpdate );
		ev->AddFloat( yaw / numFrames );
		ev->AddFloat( time );
		ProcessEvent( ev );
	}
	else
	{
		v_angle[ YAW ] += yaw;
		SetViewAngles( v_angle );
	}
}

void Player::TurnUpdate( Event *ev )
{
	float yaw;
	float timeleft;
	
	yaw = ev->GetFloat( 1 );
	timeleft = ev->GetFloat( 2 );

	// Remove some time

	timeleft -= level.frametime;

	// Turn the specified amount

	v_angle[ YAW ] += yaw;
	SetViewAngles( v_angle );

	// Repost the turn event if we have time remaining

	if ( timeleft > 0.0f )
	{
		ev = new Event( EV_Player_TurnUpdate );
		ev->AddFloat( yaw );
		ev->AddFloat( timeleft );
		PostEvent( ev, level.frametime );
	}
}

void Player::TurnLegs( Event *ev )
{
	float yaw;
	
	yaw = ev->GetFloat( 1 );
	
	angles[ YAW ] += yaw;
	setAngles( angles );
}

void Player::DontTurnLegs( Event *ev )
{
	dont_turn_legs = ev->GetBoolean( 1 );
}

/*
===============
CalcRoll

===============
*/
float Player::CalcRoll( void )
{
	float	sign;
	float	side;
	float	value;
	Vector l;
	
	angles.AngleVectors( NULL, &l, NULL );
	side = velocity * l;
	sign = side < 0.0f ? 4.0f : -4.0f;
	side = fabs( side );
	
	value = sv_rollangle->value;
	
	if ( side < sv_rollspeed->value )
	{
		side = side * value / sv_rollspeed->value;
	}
	else
	{
		side = value;
	}
	
	return side * sign;
}

void Player::GravityNodes( void )
{
	Vector grav;
	Vector gravnorm;
	Vector velnorm;
	float  dot;
	qboolean force;
	float max_speed;
	Vector new_velocity;
	
	//
	// Check for gravity pulling points
	//
	
	// no pull during waterjumps
	if ( client->ps.pm_flags & PMF_TIME_WATERJUMP )
	{
		return;
	}
	
	grav = gravPathManager.CalculateGravityPull( *this, origin, &force, &max_speed );
	
	// Check for unfightable gravity.
	if ( force && ( grav != vec_zero ) )
	{
		velnorm = velocity;
		velnorm.normalize();
		
		gravnorm = grav;
		gravnorm.normalize();
		
		dot = ( gravnorm.x * velnorm.x ) + ( gravnorm.y * velnorm.y ) + ( gravnorm.z * velnorm.z );
		
		// This prevents the player from trying to swim upstream
		if ( dot < 0.0f )
		{
			float tempdot;
			Vector tempvec;
			
			tempdot = 0.2f - dot;
			tempvec = velocity * tempdot;
			velocity = velocity - tempvec;
		}
	}
	
	if ( grav != vec_zero )
	{
		new_velocity = velocity + grav;
		
		if ( new_velocity.length() < velocity.length() )
		{
			// Is slowing down, defintely need to apply grav
			velocity = new_velocity;
		}
		else if ( velocity.length() < max_speed )
		{
			// Applay grav
			
			velocity = new_velocity;
			
			// Make sure we aren't making the player go too fast
			
			if ( velocity.length() > max_speed )
			{
				velocity.normalize();
				velocity *= max_speed;
			}
		}
		else
		{
			// Going too fast but still want to pull the player up if any z velocity in grav
			
			grav.x = 0;
			grav.y = 0;
			
			velocity = velocity + grav;
		}
	}
}

//
// PMove Events
//
void Player::ProcessPmoveEvents( int event )
{
	float damage;
	
	switch( event )
	{
	case EV_NONE:
		break;
	case EV_FALL_VERY_SHORT:
	case EV_FALL_SHORT:
	case EV_FALL_MEDIUM:
	case EV_FALL_FAR:
	case EV_FALL_VERY_FAR:
	case EV_FALL_FATAL:
		damage = 0.0f;
		if ( event == EV_FALL_VERY_SHORT )
			damage = 5.0f;
		else if ( event == EV_FALL_SHORT )
			damage = 10.0f;
		else if ( event == EV_FALL_MEDIUM )
			damage = 25.0f;
		else if ( event == EV_FALL_FAR )
			damage = 50.0f;
		else if ( event == EV_FALL_VERY_FAR )
			damage = 100.0f;
		else if ( event == EV_FALL_FATAL )
			damage = 1000.0f;
		
		Damage( world, world, damage, origin, vec_zero, vec_zero, 0, DAMAGE_NO_ARMOR, MOD_FALLING );
		break;
	case EV_TERMINAL_VELOCITY:
		Sound( "snd_fall", CHAN_VOICE );
		break;
		
	case EV_WATER_TOUCH:   // foot touches
		if ( watertype & CONTENTS_LAVA )
		{
			Sound( "snd_burn", CHAN_LOCAL );
		}
		else
		{
			Entity *water;
			trace_t trace;
			Vector start;
			float scale;
			
			Sound( "impact_playersplash", CHAN_AUTO );
			
			// Find the correct place to put the splash
			
			start = origin + Vector( 0.0f, 0.0f, 90.0f );
			trace = G_Trace( start, vec_zero, vec_zero, origin, NULL, MASK_WATER, false, "ProcessPmoveEvents" );
			
			// Figure out a good scale for the splash
			
			scale = 1.0f + ( velocity[2] + 400.0f ) / -1500.0f;
			
			if ( scale < 1.0f )
				scale = 1.0f;
			else if ( scale > 1.5f )
				scale = 1.5f;
			
			// Spawn in a water splash
			
			water = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
			
			water->setOrigin( trace.endpos );
			water->setModel( "fx_splashsmall.tik" );
			water->setScale( scale );
			water->animate->RandomAnimate( "idle" );
			water->PostEvent( EV_Remove, 5.0f );
			
		}
		break;
	case EV_WATER_LEAVE:   // foot leaves
		Sound( "impact_playerleavewater", CHAN_AUTO );
		break;
	case EV_WATER_UNDER:   // head touches
		Sound( "impact_playersubmerge", CHAN_AUTO );
		break;
	case EV_WATER_CLEAR:   // head leaves
		Sound( "snd_gasp", CHAN_LOCAL );
		break;
	}
}
/*
==================
SwingAngles
==================
*/
void Player::SwingAngles( float destination, float swingTolerance, float clampTolerance, float speed, float *angle,
		qboolean *swinging )
{
	float	swing;
	float	move;
	float	scale;
	
	if ( !*swinging )
	{
		// see if a swing should be started
		swing = AngleSubtract( *angle, destination );
		if ( ( swing > swingTolerance ) || ( swing < -swingTolerance ) )
		{
			*swinging = true;
			// we intentionally return so that we can start the animation before turning
			return;
		}
	}
	
	if ( !*swinging )
	{
		return;
	}
	
	// modify the speed depending on the delta
	// so it doesn't seem so linear
	swing = AngleSubtract( destination, *angle );
	scale = fabs( swing );
	scale = 1.0f;
	
	// swing towards the destination angle
	if ( swing >= 0.0f )
	{
		move = level.frametime * scale * speed;
		if ( move >= swing )
		{
			move = swing;
			*swinging = false;
		}
		
		*angle = AngleMod( *angle + move );
	}
	else if ( swing < 0.0f )
	{
		move = level.frametime * scale * -speed;
		if ( move <= swing )
		{
			move = swing;
			*swinging = false;
		}
		*angle = AngleMod( *angle + move );
	}
	
	// clamp to no more than tolerance
	swing = AngleSubtract( destination, *angle );
	if ( swing > clampTolerance )
	{
		*angle = AngleMod( destination - ( clampTolerance - 1.0f ) );
	}
	else if ( swing < -clampTolerance )
	{
		*angle = AngleMod( destination + ( clampTolerance - 1.0f ) );
	}
}

   
/*
===============
PlayerAngles
===============
*/
void Player::PlayerAngles( void )
{
	float    deltayaw;
	Vector   moveangles;
	float		speed;
	float    yawAngle;
	float    speedscale;
	vec3_t   temp;
	Vector   dir;
	Vector   newAimAngles;
	
	if ( gi.Anim_Flags( edict->s.modelindex, CurrentAnim( legs ) ) & MDL_ANIM_DEFAULT_ANGLES )
	{
		//SetControllerAngles( HEAD_TAG, vec_zero );
		SetControllerAngles( TORSO_TAG, vec_zero );
		setAngles( Vector( 0.0f, v_angle.y, 0.0f ) );
		return;
	}
	
	// set the head and torso directly
	headAngles.setXYZ( v_angle.x, AngleMod( v_angle.y ), v_angle.z );
	torsoAngles.setXYZ( v_angle.x, AngleMod( v_angle.y ), v_angle.z );
	
	dir = Vector( velocity.x, velocity.y, 0.0f );
	speed = VectorNormalize( dir );
	
	// If moving, angle the legs toward the direction we are moving
	if ( ( speed > 32.0f ) && groundentity && ( last_ucmd.forwardmove || last_ucmd.rightmove ) )
	{
		speedscale = 3;
		yawing   = true; // always center
		deltayaw = AngleSubtract( dir.toYaw(), headAngles[ YAW ] );
	}
	else
	{
		speedscale = 1;
		deltayaw = 0;
	}
	
	// --------- yaw -------------
	// Clamp to g_legclampangle
	if ( fabs( deltayaw ) > 90.0f )
		deltayaw = AngleSubtract( deltayaw, 180.0f );
	
	if ( deltayaw > g_legclampangle->value )
		deltayaw = g_legclampangle->value;
	else if ( deltayaw < -g_legclampangle->value )
		deltayaw = -g_legclampangle->value;
	
	yawAngle = headAngles[ YAW ] + deltayaw;
	
	yawing_left = false;
	yawing_right = false;
	
	if ( client->ps.walking && client->ps.groundPlane && ( movecontrol == MOVECONTROL_LEGS ) &&
		!last_ucmd.forwardmove && !last_ucmd.rightmove && ( client->ps.groundTrace.plane.normal[ 2 ] < SLOPE_22_MAX ) )
	{
		float groundyaw;
		float yawdelta;
		
		groundyaw = ( int )vectoyaw( client->ps.groundTrace.plane.normal );
		yawdelta = anglemod( v_angle.y - groundyaw );
		yawdelta = (float)( ( ( ( int )yawdelta + 45 ) / 90 ) * 90.0f );
		angles.y = groundyaw + yawdelta;
	}
	else
	{
		// if purely strafing, don't swing the legs
		if ( dont_turn_legs )
		{
			setAngles( Vector( 0, v_angle.y, 0 ) );
		}
		else
		{
			SwingAngles( yawAngle, g_legtolerance->value, g_legclamptolerance->value, g_legswingspeed->value * speedscale, &angles[ YAW ], &yawing );
			/*if ( yawing )
            {
            float swing;
			swing = AngleSubtract( yawAngle, angles[ YAW ] );
			if ( swing > 0.0f )
			{
			yawing_left = true;
			}
            else
			{
			yawing_right = true;
			}
		}*/
			
			if(last_ucmd.deltaAngles[ YAW ] > 0.0f)
				yawing_left = true;
			if(last_ucmd.deltaAngles[ YAW] < 0.0f)
				yawing_right = true;
		}
	}
	
	if ( ( deadflag == DEAD_DYING ) || ( deadflag == DEAD_DEAD ) )
		headAngles[PITCH] = 0.0f;
	
	// --------- pitch -------------
	headAngles[PITCH] *= 0.65f; // Nerf head angles alittle... head pitch 90 degrees is not reasonable.
	
	// only show a fraction of the pitch angle in the torso
	if ( headAngles[ PITCH ] > 180.0f )
	{
		torsoAngles[PITCH] = ( -360.0f + headAngles[ PITCH ] ) * bendTorsoMult;
	}
	else
	{
		torsoAngles[PITCH] = headAngles[ PITCH ] * bendTorsoMult;
	}
	
	if ( _headWatchAllowed )
		AcquireHeadTarget();
	else
		head_target = NULL;
	
	// Adjust head and torso angles for the target if needed
	if ( head_target )
	{
		//newAimAngles   = GetAngleToTarget( head_target, "Bip01 Head", 60, 45, torsoAngles );
		newAimAngles   = GetAngleToTarget( head_target, "Bip01 Head", 40.0f, 30.0f, torsoAngles );
		
		headAimAngles[PITCH]  = LerpAngle( headAimAngles[PITCH], newAimAngles[PITCH], 0.25f );
		headAimAngles[YAW]    = LerpAngle( headAimAngles[YAW],   newAimAngles[YAW],   0.25f );
		
		torsoAimAngles[PITCH] = LerpAngle( torsoAimAngles[PITCH], 0.0f, 0.5f );
		torsoAimAngles[YAW]   = LerpAngle( torsoAimAngles[YAW],   0.0f, 0.5f );
	}
	else // Otherwise return to them to 0
	{
		headAimAngles[PITCH]  = LerpAngle( headAimAngles[PITCH],  0.0f, 0.5f );
		headAimAngles[YAW]    = LerpAngle( headAimAngles[YAW],    0.0f, 0.1f );
		
		torsoAimAngles[PITCH] = LerpAngle( torsoAimAngles[PITCH], 0.0f, 0.5f );
		torsoAimAngles[YAW]   = LerpAngle( torsoAimAngles[YAW],   0.0f, 0.5f );
	}

	{
		// pull the head angles back out of the hierarchial chain
		AnglesSubtract( headAngles, torsoAngles, temp );
		
		// Add in the aim angles for the head
		VectorAdd( temp, headAimAngles, temp );
		
		// Update the head controller
		SetControllerAngles( HEAD_TAG, temp );
		
		// pull the torso angles back out of the hierarchial chain
		AnglesSubtract( torsoAngles, angles, temp );
		
		// Add in the aim angles for the torso
		VectorAdd( temp, torsoAimAngles, temp );
		
		// Update the torso controller
		SetControllerAngles( TORSO_TAG, temp );
	}
	
	// Set the rest (legs)
	setAngles( angles );
}

void Player::FinishMove( void )
{
	//
	// If the origin or velocity have changed since ClientThink(),
	// update the pmove values.  This will happen when the client
	// is pushed by a bmodel or kicked by an explosion.
	//
	// If it wasn't updated here, the view position would lag a frame
	// behind the body position when pushed -- "sinking into plats"
	//
	if ( !( client->ps.pm_flags & PMF_FROZEN ) && !( client->ps.pm_flags & PMF_NO_MOVE ))
	{
		origin.copyTo( client->ps.origin );
		velocity.copyTo( client->ps.velocity );
	}
	
	if ( !( client->ps.pm_flags & PMF_FROZEN ) )
	{
		PlayerAngles();
	}
	
	// burn from lava, etc
	WorldEffects();
	
	// determine the view offsets
	DamageFeedback();
	CalcBlend();
}

void Player::EndAnim_Legs( Event * )
{
	if ( vehicle )
		return;
	
	animdone_Legs = true;
	animate->SetAnimDoneEvent( EV_Player_AnimLoop_Legs, legs );
	EvaluateState();
}

void Player::EndAnim_Torso( Event * )
{
	if ( vehicle )
		return;
	
	animdone_Torso = true;
	animate->SetAnimDoneEvent( EV_Player_AnimLoop_Torso, torso );
	EvaluateState();
}

void Player::SetAnim( const char *anim, bodypart_t part, bool force )
{
	assert( anim );
	
	if ( !force && ( part != all ) && ( partAnim[ part ] == anim ) )
	{
		return;
	}
	
	if ( !force && ( part == all ) && ( partAnim[ legs ] == anim ) && ( partAnim[ torso ] == anim ) )
	{
		return;
	}
	
	if ( getMoveType() == MOVETYPE_NOCLIP )
	{
		anim = "idle";
	}
	
	if ( part != all )
	{
		partAnim[ part ] = anim;
	}
	else
	{
		partAnim[ legs ] = anim;
		partAnim[ torso ] = anim;
	}
	
	switch( part )
	{
	default :
	case all :
		animate->RandomAnimate( anim, EV_Player_AnimLoop_Legs, part );
		break;
		
	case legs :
		animate->RandomAnimate( anim, EV_Player_AnimLoop_Legs, part );
		break;
		
	case torso :
		animate->RandomAnimate( anim, EV_Player_AnimLoop_Torso, part );
		break;
	}
	
	if ( ( part == legs ) || ( part == all ) )
	{
		Vector animmove;
		float time;
		float len;
		
		time = gi.Anim_Time( edict->s.modelindex, CurrentAnim() );
		gi.Anim_Delta( edict->s.modelindex, CurrentAnim(), animmove );
		len = animmove.length();
		if ( ( len == 0.0f ) || ( time == 0.0f ) )
		{
			animspeed = 0;
		}
		else
		{
			animspeed = len / time;
		}
	}
}

void Player::Jump( Event *ev )
{
	float maxheight;
	
	maxheight = ev->GetFloat( 1 );
	
	if ( maxheight > 16.0f )
	{
		// v^2 = 2ad
		velocity[ 2 ] += sqrt( 2.0f * sv_currentGravity->integer * maxheight );
		
		// make sure the player leaves the ground
		client->ps.walking = false;
	}
}

void Player::JumpXY( Event *ev )
{
	float forwardmove;
	float sidemove;
	float distance;
	float time;
	float speed;
	
	forwardmove = ev->GetFloat( 1 );
	sidemove    = ev->GetFloat( 2 );
	speed       = ev->GetFloat( 3 );
	
	velocity = ( yaw_forward * forwardmove ) - ( yaw_left * sidemove );
	distance = velocity.length();
	velocity *= speed / distance;
	time = distance / speed;
	velocity[ 2 ] = sv_currentGravity->integer * time * 0.5f;
	
	airspeed = distance;
	
	// make sure the player leaves the ground
	client->ps.walking = false;
}

void Player::SetViewAngles( Vector newViewangles )
{
	// set the delta angle
	client->ps.delta_angles[0] = ANGLE2SHORT( newViewangles.x - client->cmd_angles[0] );
	client->ps.delta_angles[1] = ANGLE2SHORT( newViewangles.y - client->cmd_angles[1] );
	client->ps.delta_angles[2] = ANGLE2SHORT( newViewangles.z - client->cmd_angles[2] );
	
	v_angle = newViewangles;
	
	// get the pitch and roll from our leg angles
	newViewangles.x = angles.x;
	newViewangles.z = angles.z;
	AnglesToMat( newViewangles, orientation );
	yaw_forward = orientation[ 0 ];
	yaw_left = orientation[ 1 ];
	
	//MatrixTransformVector( base_righthand_pos, orientation, righthand_pos );
	//MatrixTransformVector( base_lefthand_pos, orientation, lefthand_pos );
	MatrixTransformVector( base_rightfoot_pos, orientation, rightfoot_pos );
	MatrixTransformVector( base_leftfoot_pos, orientation, leftfoot_pos );
	//righthand_pos += origin;
	//lefthand_pos += origin;
	rightfoot_pos += origin;
	leftfoot_pos += origin;
}

void Player::AdjustTorso( Event *ev )
{
	adjust_torso = ev->GetBoolean( 1 );
}

void Player::EvaluateTorsoAnim( Event * )
{
	str torsoAnim( currentState_Torso->getTorsoAnim( *this, &torso_conditionals ) );
	if ( !animate->HasAnim(torsoAnim) )
		torsoAnim = getGameplayAnim(torsoAnim);
	
	if ( torsoAnim == "" )
	{
		partAnim[ torso ] = "";
		animate->ClearTorsoAnim();
	}
	else if ( torsoAnim != "none" )
	{
		SetAnim( torsoAnim.c_str(), torso );
	}
}

void Player::setAngles( const Vector &ang )
{
	Vector new_ang;
	
	new_ang = ang;
	
	// set the angles normally
	Entity::setAngles( new_ang );
	
	// set the orientation based off of the current view, also update our yaw_forward and yaw_left
	new_ang[ YAW ] = v_angle[ YAW ];
	AnglesToMat( new_ang, orientation );
	yaw_forward = orientation[ 0 ];
	yaw_left = orientation[ 1 ];
}

qboolean TryPush( int entnum, vec3_t move_origin, vec3_t move_end )
{
	Actor *act;
	Vector dir;
	Vector dir2;
	Entity *ent;
	
	if ( entnum == ENTITYNUM_NONE )
		return false;
	
	ent = G_GetEntity( entnum );
	
	if ( ent->isSubclassOf( Actor ) )
	{
		act = (Actor *) ent;
		
		dir = act->origin - move_origin;
		dir.z = 0.0f;
		dir.normalize();
		
		dir2 = move_end;
		dir2 -= move_origin;
		
		if ( act->flags & FL_FLY )
		{
			dir *= dir2.length() / 2.0f;
			
			if ( act->movementSubsystem->Push( dir ) )
				return true;
		}
		else
		{
			dir *= dir2.length();
			
			Event *event = new Event( EV_Actor_Push );
			event->AddVector( dir );
			act->PostEvent( event, 0.0f );
		}
	}
	
	return false;
}

void Player::VelocityModified( void )
{
	if ( velocity.z > 32.0f )
	{
		do_rise = true;
	}
}

int Player::GetKnockback( int original_knockback, qboolean blocked )
{
	int new_knockback;
	
	new_knockback = original_knockback;
	
	// If blocked, absorb some of the knockback
	
	if ( blocked )
	{
		if ( LargeShieldActive() )
			new_knockback -= 150;
		else
			new_knockback -= 50;
	}
	
	// See if we still have enough knockback to knock the player down
	
	if ( ( new_knockback >= 200.0f ) && take_pain )
	{
		knockdown = true;
		
		if ( blocked )
		{
			float damage;
			
			damage = new_knockback / 50;
			
			if ( damage > 10.0f )
				damage = 10.0f;
			
			Damage( world, world, damage, origin, vec_zero, vec_zero, 0, DAMAGE_NO_ARMOR, MOD_CRUSH );
		}
	}
	
	// Make sure knockback is still at least 0
	
	if ( new_knockback < 0 )
		new_knockback = 0;
	
	return new_knockback;
}

void Player::WarpToPoint( const Entity *spawnpoint )
{
	if ( !spawnpoint )
		return;
	
	NoLerpThisFrame();
	setOrigin( spawnpoint->origin + Vector( "0 0 1" ) );
	origin.copyTo( edict->s.origin2 );
	setAngles( spawnpoint->angles );
	SetViewAngles( angles );
	CameraCut();

	oldvelocity = vec_zero;
	velocity    = vec_zero;
}

qboolean Player::GetCrouch( void )
{
	if ( last_ucmd.upmove < 0 ) // check for downward movement
		return true;
	return false;
}

void Player::SetViewAnglesEvent( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		SetViewAngles(ev->GetVector(1));
}

//----------------------------------------------------------------
// Name:			PlayerKnockback
// Class:			Player
//
// Description:		Sets the player knockback value.
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::PlayerKnockback(Event *ev)
{
	playerKnockback = ev->GetInteger( 1 );
}

//----------------------------------------------------------------
// Name:			KnockbackMultiplier
// Class:			Player
//
// Description:		Sets the player knockback multiplier
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::KnockbackMultiplier(Event *ev)
{
	knockbackMultiplier = ev->GetInteger( 1 );
}

//----------------------------------------------------------------
// Name:			ChangeStance
// Class:			Player
//
// Description:		Changes to the stance specified
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::ChangeStance(Event *ev)
{
	if ( ev->NumArgs() < 1 )
		return;
	
	changedStanceTorso = true;
	changedStanceLegs = true;
	stanceNumber = ev->GetInteger( 1 );
}

//----------------------------------------------------------------
// Name:			ClearStanceTorso
// Class:			Player
//
// Description:		Clears internal torso stance data
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::ClearStanceTorso(Event *)
{
	changedStanceTorso = false;
}

//----------------------------------------------------------------
// Name:			ClearStanceLegs
// Class:			Player
//
// Description:		Clears internal legs stance data
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::ClearStanceLegs(Event *)
{
	changedStanceLegs = false;
}

//----------------------------------------------------------------
// Name:			SetBendTorso
// Class:			Player
//
// Description:		Sets the torso bending for the player
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::SetBendTorso(Event *ev)
{
	if ( ev->NumArgs() > 0 )
		bendTorsoMult = ev->GetFloat( 1 );
	else
		bendTorsoMult = standardTorsoMult;
}

bool Player::isButtonDown( int button )
{
	if ( last_ucmd.buttons & button )
		return true;
	else
		return false;
}

void Player::touchingLadder( Trigger *, const Vector &normal, float top )
{
	// Make sure we are allowed to get on the ladder time wise

	if ( level.time < _nextLadderTime )
		return;

	// If we are near the top of the ladder and we have a groundentity don't get on the ladder

	if ( groundentity && origin.z > top - 48 )
		return;

	// Save off all necessary info

	_onLadder = true;
	_ladderNormal = normal;
	_ladderTop = top;
}

void Player::warp( Event *ev )
{
	setOrigin( ev->GetVector( 1 ) );
	NoLerpThisFrame();
	client->ps.pm_flags |= PMF_TIME_TELEPORT;
	CameraCut();
}

void Player::forceMoveType( Event *ev )
{
	str moveTypeName;

	moveTypeName = ev->GetString( 1 );

	if ( stricmp( moveTypeName, "secret" ) == 0 )
		_forcedMoveType = PM_SECRET_MOVE_MODE;
	else if ( stricmp( moveTypeName, "3rdPerson" ) == 0 )
		_forcedMoveType = PM_3RD_PERSON;
	else if ( stricmp( moveTypeName, "none" ) == 0 )
		_forcedMoveType = PM_NONE;
}

void Player::isPlayerOnGround( Event *ev )
{
	float onGround;

	if ( client->ps.walking ) 
		{
		onGround = 1.0f;
		}
	else
		{
		onGround = 0.0f;
		}

	ev->ReturnFloat( onGround );
}
