/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from player.cpp/player_systems.cpp (Player camera, view blends, HUD, music/reverb and stats)

#include <vector>
#include "_pch_cpp.h"
#include "entity.h"
#include "player.h"
#include "zerog_system.h"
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

void Player::GameVersion( Event * )
{
	gi.SendServerCommand( edict-g_entities, "print \"%s : %s\n\"", GAME_NAME, __DATE__ );
}

void Player::SetFov( float newFov, bool forced )
{
	fov = newFov;
	(void)forced;

	//if ( !forced )
	//{
	//	_userFovChoice = newFov;
	//}
	
	if ( fov < 1.0f )
	{
		fov = sv_defaultFov->value;
	}
	else if ( fov > 160.0f )
	{
		fov = 160.0f;
	}

	str tempString( fov );
	gi.cvar_set( "r_fov", tempString.c_str() );
}

float Player::getDefaultFov( void )
{
	return userFov;
}

void Player::Fov( Event *ev )
{
	CancelEventsOfType(EV_Player_Fov);
	if ( ev->NumArgs() > 1 )
	{
		Event *event = new Event( EV_Player_Fov );
		event->AddFloat( ev->GetFloat( 1 ) );
		PostEvent ( event, ev->GetFloat( 2 ) );
		return;
	}
	
	if ( ev->NumArgs() < 1 )
	{
		gi.SendServerCommand( edict-g_entities, "print \"Fov = %d\n\"", fov );
		return;
	}
	
	SetFov( ev->GetFloat( 1 ) );
}

/*
=============
AddBlend
=============
*/
void Player::AddBlend( float r, float g, float b, float a )
{
	float	a2;
	float a3;
	
	if ( a <= 0.0f )
	{
		return;
	}
	
	// new total alpha
	a2 = blend[ 3 ] + ( 1.0f - blend[ 3 ] ) * a;
	
	// fraction of color from old
	a3 = blend[ 3 ] / a2;
	
	blend[ 0 ] = ( blend[ 0 ] * a3 ) + ( r * ( 1.0f - a3 ) );
	blend[ 1 ] = ( blend[ 1 ] * a3 ) + ( g * ( 1.0f - a3 ) );
	blend[ 2 ] = ( blend[ 2 ] * a3 ) + ( b * ( 1.0f - a3 ) );
	blend[ 3 ] = a2;
}

/*
=============
SetBlend
=============
*/
void Player::SetBlend( float r, float g, float b, float a, int additive )
{
	client->ps.blend[ 0 ] = r;
	client->ps.blend[ 1 ] = g;
	client->ps.blend[ 2 ] = b;
	client->ps.blend[ 3 ] = a;
	
	client->ps.stats[ STAT_ADDFADE ] = additive;
}

void Player::SetBlend( int additive )
{
	SetBlend( blend[ 0 ], blend[ 1 ], blend[ 2 ], blend[ 3], additive );
}

/*
=============
CalcBlend
=============
*/
void Player::CalcBlend( void )
{
	int		contents;
	Vector	vieworg;
	Vector	viewModeColor;
	float		viewModeAlpha;
	qboolean	viewModeAdditive;
	
	client->ps.stats[STAT_ADDFADE] = 0;
	blend[ 0 ] = blend[ 1 ] = blend[ 2 ] = blend[ 3 ] = 0;
	SetBlend( false );
	
	// Set to view mode blend if necessary
	
	if ( gi.GetViewModeScreenBlend( getViewMode(), viewModeColor, &viewModeAlpha, &viewModeAdditive ) )
	{
		AddBlend( viewModeColor[ 0 ], viewModeColor[ 1 ], viewModeColor[ 2 ], viewModeAlpha );
		SetBlend( viewModeAdditive );
		
		return;
	}
	
	// add for contents
	vieworg = origin;
	vieworg[ 2 ] += viewheight;	
	
	contents = gi.pointcontents( vieworg, 0 );
	
	if ( flags & FL_STUNNED )
	{
		AddBlend( 0.0f, 0.0f, 0.5f, 0.1f );
		SetBlend( true );
	}
	else if ( contents & CONTENTS_SOLID )
	{
		// Outside of world
		//AddBlend( 0.8, 0.5, 0.0, 0.2 );
	}
	else if ( contents & CONTENTS_LAVA )
	{
		AddBlend( level.lava_color[0], level.lava_color[1], level.lava_color[2], level.lava_alpha );
		SetBlend( true );
	}
	else if ( contents & CONTENTS_WATER )
	{
		AddBlend( level.water_color[0], level.water_color[1], level.water_color[2], level.water_alpha );
		SetBlend( true );
	}
	else if ( contents & CONTENTS_SLIME )
	{
		AddBlend( level.slime_color[0], level.slime_color[1], level.slime_color[2], level.slime_alpha );
		SetBlend( true );
	}
	
	// add for damage
	if ( _doDamageScreenFlash && ( damage_alpha > 0 ) )
	{
		AddBlend( damage_blend[ 0 ], damage_blend[ 1 ], damage_blend[ 2 ], damage_alpha );
		SetBlend( false );
		
		// drop the damage value
		/* damage_alpha -= 0.06;
		
		if ( damage_alpha < 0 )
		{
			damage_alpha = 0;
		} */
	}
	
	// Add screen flash
	
	if ( level.time < _flashMaxTime )
	{
		float currentFlashAlpha;
		
		currentFlashAlpha = _flashAlpha;
		
		if ( level.time > _flashMinTime )
		{
			currentFlashAlpha = _flashAlpha * ( _flashMaxTime - level.time ) / ( _flashMaxTime - _flashMinTime );
		}
		
		AddBlend( _flashBlend[ 0 ], _flashBlend[ 1 ], _flashBlend[ 2 ], currentFlashAlpha );
		SetBlend( false );
	}
	
	
	// Do the cinematic fading
	float alpha=1;
	
	level.m_fade_time -= level.frametime;
	
	// Return if we are completely faded in
	if ( ( level.m_fade_time <= 0.0f ) && ( level.m_fade_type == fadein ) )
	{
		//client->ps.blend[3] = 0 + damage_alpha;
		return;
	}
	
	// If we are faded out, and another fade out is coming in, then don't bother
	/* if ( ( level.m_fade_time_start > 0 ) && ( level.m_fade_type == fadeout ) )
	{
	if ( client->ps.blend[3] >= 1 )
	return;
} */
	
	if ( level.m_fade_time_start > 0.0f )
		alpha = level.m_fade_time / level.m_fade_time_start;
	
	if ( level.m_fade_type == fadeout )
		alpha = 1.0f - alpha;
	
	if ( alpha < 0.0f )
		alpha = 0.0f;
	
	if ( alpha > 1.0f )
		alpha = 1.0f;
	
	if ( level.m_fade_style == additive )
	{
		if ( client->ps.stats[STAT_ADDFADE] == 1 )
		{
			AddBlend( level.m_fade_color[0] * level.m_fade_alpha * alpha, level.m_fade_color[1] * level.m_fade_alpha * alpha, 
				level.m_fade_color[2] * level.m_fade_alpha * alpha, level.m_fade_alpha * alpha );
			SetBlend( true );
		}
		else
		{
			SetBlend( level.m_fade_color[0] * level.m_fade_alpha * alpha, level.m_fade_color[1] * level.m_fade_alpha * alpha, 
				level.m_fade_color[2] * level.m_fade_alpha * alpha, level.m_fade_alpha * alpha, true );
		}
	}
	else
	{
		SetBlend( level.m_fade_color[0], level.m_fade_color[1], level.m_fade_color[2], level.m_fade_alpha * alpha, false );
	}
}

void Player::setFlash( const Vector &color, float alpha, float minTime, float maxTime )
{
	_flashBlend = color;
	_flashAlpha = alpha;
	_flashMinTime = level.time + minTime;
	_flashMaxTime = level.time + maxTime;
}

/*
===============
P_DamageFeedback

Handles color blends and view kicks
===============
*/

#define DAMAGE_MAX_PITCH_SCALE 0.3f
#define DAMAGE_MAX_YAW_SCALE 0.3f

void Player::DamageFeedback( void )
{
	if ( _lastDamagedTimeFront + 0.25f >= level.time )
		client->ps.pm_flags |= PMF_DAMAGE_FRONT;
	else
		client->ps.pm_flags &= ~PMF_DAMAGE_FRONT;

	if ( _lastDamagedTimeBack + 0.25f >= level.time )
		client->ps.pm_flags |= PMF_DAMAGE_BACK;
	else
		client->ps.pm_flags &= ~PMF_DAMAGE_BACK;

	if ( _lastDamagedTimeLeft + 0.25f >= level.time )
		client->ps.pm_flags |= PMF_DAMAGE_LEFT;
	else
		client->ps.pm_flags &= ~PMF_DAMAGE_LEFT;

	if ( _lastDamagedTimeRight + 0.25f >= level.time )
		client->ps.pm_flags |= PMF_DAMAGE_RIGHT;
	else
		client->ps.pm_flags &= ~PMF_DAMAGE_RIGHT;

	// if we are dead, don't setup any feedback

	if ( health <= 0.0f )
	{
		damage_count = 0;
		damage_blood = 0;
		damage_alpha = 0;
		VectorClear( damage_angles );
		return;
	}
	
	if ( damage_blood > damage_count )
	{
		Vector delta;
		Vector damageDir;
		
		//damageDir = damage_from * -1.0f;
		damageDir = damage_from;

		delta = damageDir.toAngles();

		delta[ PITCH ] = AngleDelta( delta[ PITCH ], v_angle[ PITCH ] );
		delta[ YAW ]   = AngleDelta( delta[ YAW ], v_angle[ YAW ] );
		delta[ ROLL ]  = AngleDelta( delta[ ROLL ], v_angle[ ROLL ] );

		// Dim it down by a factor of a hundred so we can multiple it by our built up damage later

		delta *= 0.01f;
		
		damage_angles = delta;
	}
	
	if ( damage_count > 0 )
	{
		// decay damage_count over time
		const float dtScale = level.frametime / 0.05f;

		if ( damage_count * 0.1f < 0.25f )
		{
			damage_count -= 0.25f * dtScale;
		}
		else
		{
			damage_count *= powf( 0.9f, dtScale );
		}

		if ( damage_count < 0.1f )
		{
			damage_count = 0;
		}
	}

	damage_count += damage_blood;

	if ( damage_count <= 0.0f )
	{
		damage_alpha = 0.0f;
		return;
	}

	// the total alpha of the blend is always proportional to count
	
	damage_alpha = damage_count / 25.0f;

	// Make sure the alpha is within a reasonable range

	if ( damage_alpha < 0.1f )
	{
		damage_alpha = 0.1f;
	}
	else if ( damage_alpha > 0.6f )
	{
		damage_alpha = 0.6f;
	}

	//damage_blend = bcolor;
	
	// clear totals

	damage_blood = 0;
}

void Player::GetPlayerView( Vector *pos, Vector *angle )
{
	const auto& zg = hz_sim::ZeroGSystem::Get().GetPlayerState();
	const bool useMagFrame = zg.magLocked && zg.magNormal[2] < 0.999f;
	const int vh = client ? client->ps.viewheight : viewheight;

	if ( pos )
	{
		if ( zg.magLocked )
		{
			const float orgArr[3] = { origin.x, origin.y, origin.z };
			float eyeArr[3]{};
			hz_sim::ZeroGSystem::ComputeMagEyePos( orgArr, zg.magNormal, static_cast<float>( vh ), eyeArr );
			pos->setXYZ( eyeArr[0], eyeArr[1], eyeArr[2] );
		}
		else
		{
			*pos = origin;
			pos->z += vh;
		}
	}
	
	if ( angle )
	{
		if ( useMagFrame )
		{
			float fwdArr[3]{}, leftArr[3]{}, upArr[3]{};
			hz_sim::ZeroGSystem::ComputeMagBasis( zg.magNormal, client->ps.viewangles, fwdArr, leftArr, upArr );
			float axis[3][3];
			axis[0][0] = fwdArr[0];  axis[0][1] = fwdArr[1];  axis[0][2] = fwdArr[2];
			axis[1][0] = leftArr[0]; axis[1][1] = leftArr[1]; axis[1][2] = leftArr[2];
			axis[2][0] = upArr[0];   axis[2][1] = upArr[1];   axis[2][2] = upArr[2];
			vec3_t worldAng;
			MatrixToEulerAngles( axis, worldAng );
			*angle = Vector( worldAng );
		}
		else
		{
			*angle = Vector( client->ps.viewangles );
		}
	}
}

#define EARTHQUAKE_SCREENSHAKE_PITCH 2
#define EARTHQUAKE_SCREENSHAKE_YAW 2
#define EARTHQUAKE_SCREENSHAKE_ROLL 3

void Player::SetClientViewAngles( const Vector &position, const float cameraoffset, const Vector &ang, const Vector &vel, const float camerafov ) const
{
	if ( client->ps.useCameraFocalPoint )
	{
		client->ps.cameraFocalPoint[ 0 ] = position[ 0 ];
		client->ps.cameraFocalPoint[ 1 ] = position[ 1 ];
		client->ps.cameraFocalPoint[ 2 ] = position[ 2 ] + cameraoffset + 18.0f;
	}

	client->ps.origin[ 0 ] = position[ 0 ];
	client->ps.origin[ 1 ] = position[ 1 ];
	client->ps.origin[ 2 ] = position[ 2 ];
	
	client->ps.viewheight = (int) cameraoffset;

	client->ps.viewangles[ 0 ] = ang[ 0 ];
	client->ps.viewangles[ 1 ] = ang[ 1 ];
	client->ps.viewangles[ 2 ] = ang[ 2 ];
	
	client->ps.velocity[ 0 ] = vel[ 0 ];
	client->ps.velocity[ 1 ] = vel[ 1 ];
	client->ps.velocity[ 2 ] = vel[ 2 ];
	
	client->ps.fov = camerafov;
}

void Player::ShakeCamera( void )
{
	// Shake the player's view
	
	VectorClear( client->ps.damage_angles );

	// Don't shake camera if in cinematic and not allowed to

	if ( ( playerCameraMode == PLAYER_CAMERA_MODE_CINEMATIC ) && !world->canShakeCamera() )
		return;
	
	// Add earthquake shaking
	
	float earthquakeMagnitude = level.getEarthquakeMagnitudeAtPosition( origin );

	if ( earthquakeMagnitude > 0.0f )
	{
		client->ps.damage_angles[ PITCH ] += G_CRandom() * earthquakeMagnitude * EARTHQUAKE_SCREENSHAKE_PITCH;
		client->ps.damage_angles[ YAW ]   += G_CRandom() * earthquakeMagnitude * EARTHQUAKE_SCREENSHAKE_YAW;
		client->ps.damage_angles[ ROLL ]  += G_CRandom() * earthquakeMagnitude * EARTHQUAKE_SCREENSHAKE_ROLL;
	}

	// Don't do anything else to the camera if in a cinematic

	if ( playerCameraMode == PLAYER_CAMERA_MODE_CINEMATIC )
		return;

	VectorAdd( client->ps.damage_angles, getWeaponViewShake(), client->ps.damage_angles );
	
	// Add damage shaking
	
	if ( damage_count && sv_showdamageshake->integer )
	{
		if ( health <= 0.0f )
		{
			damage_angles = vec_zero;
		}
		else
		{
			damage_angles[ YAW ]   = G_CRandom( 0.2f );
			damage_angles[ PITCH ] = G_CRandom( 0.2f );
			damage_angles[ ROLL ]  = G_CRandom( 0.2f );
		}

		client->ps.damage_angles[ YAW ]   += damage_angles[ YAW ]   * damage_count;
		client->ps.damage_angles[ PITCH ] += damage_angles[ PITCH ] * damage_count;
		client->ps.damage_angles[ ROLL ]  += damage_angles[ ROLL ]  * damage_count;
	}
}

void Player::SetPlayerViewUsingNoClipController( void )
{
	client->ps.pm_flags &= ~PMF_CAMERA_VIEW;
	
	// Force camera to behind in NOCLIP
	client->ps.camera_flags = client->ps.camera_flags & CF_CAMERA_CUT_BIT;
}

void Player::SetPlayerViewUsingCinematicController( Camera *camera )
{
	client->ps.camera_angles[ 0 ] = camera->angles[ 0 ];
	client->ps.camera_angles[ 1 ] = camera->angles[ 1 ];
	client->ps.camera_angles[ 2 ] = camera->angles[ 2 ];
	
	client->ps.camera_origin[ 0 ] = camera->origin[ 0 ];
	client->ps.camera_origin[ 1 ] = camera->origin[ 1 ];
	client->ps.camera_origin[ 2 ] = camera->origin[ 2 ];
	client->ps.pm_flags |= PMF_CAMERA_VIEW;
	
	//
	// clear out the flags, but preserve the CF_CAMERA_CUT_BIT
	//
	client->ps.camera_flags = client->ps.camera_flags & CF_CAMERA_CUT_BIT;

	ShakeCamera();
}

void Player::SetPlayerViewUsingActorController( Camera *camera )
{
	if ( actor_camera )
	{
		// Find the focal point ( either the actor's watch offset or top of the bounding box)
		
		// Go a little above the view height
		
		actor_camera->origin = origin;
		const int baseVh = ( client->ps.pm_defaultviewheight >= 64 )
			? client->ps.pm_defaultviewheight : kDefaultPlayerHull.standViewHeight;
		actor_camera->origin[2] += baseVh + 10.f;
		
		// Shift the camera back just a little
		
		Vector forward;
		Vector left;
		angles.AngleVectors( &forward, &left );
		actor_camera->origin -= forward * 15.0f;
		
		// Shift the camera a little to the left or right
		actor_camera->origin -= left * 15.0f;
		
		// Set the camera's position
		
		actor_camera->setOrigin( actor_camera->origin );
		
		// Set the camera's angles
		
		actor_camera->setAngles( angles );
		
		// Set this as our camera
		
		SetCamera( actor_camera, 0.5f );

	}
	else if ( ( level.automatic_cameras.NumObjects() > 0 ) && ( !camera || camera->IsAutomatic() ) )
	{
		// if we currently are not in a camera or the camera we are looking through is automatic, evaluate our camera choices
		AutomaticallySelectedNewCamera();
	}

	client->ps.camera_angles[ 0 ] = camera->angles[ 0 ];
	client->ps.camera_angles[ 1 ] = camera->angles[ 1 ];
	client->ps.camera_angles[ 2 ] = camera->angles[ 2 ];
	
	client->ps.camera_origin[ 0 ] = camera->origin[ 0 ];
	client->ps.camera_origin[ 1 ] = camera->origin[ 1 ];
	client->ps.camera_origin[ 2 ] = camera->origin[ 2 ];
	client->ps.pm_flags |= PMF_CAMERA_VIEW;
	
	//
	// clear out the flags, but preserve the CF_CAMERA_CUT_BIT
	//
	client->ps.camera_flags = client->ps.camera_flags & CF_CAMERA_CUT_BIT;
}

void Player::SetPlayerViewUsingEntityWatchingController( void )
{

	SetPlayerViewNormal();

	// Find the focal point ( either the actor's watch offset or top of the bounding box)
	
	Vector focal_point;
	const int baseVh = ( client->ps.pm_defaultviewheight >= 64 )
		? client->ps.pm_defaultviewheight : kDefaultPlayerHull.standViewHeight;
	if ( entity_to_watch->watch_offset != vec_zero )
	{
		MatrixTransformVector( entity_to_watch->watch_offset, entity_to_watch->orientation, focal_point );
		focal_point += entity_to_watch->origin;
		focal_point[2] += baseVh + 18.0f;
	}
	else
	{
		focal_point = entity_to_watch->origin;
		focal_point[2] += baseVh + 18.0f;
	}

	if ( client->ps.useCameraFocalPoint )
	{
		client->ps.cameraFocalPoint[ 0 ] = focal_point[ 0 ];
		client->ps.cameraFocalPoint[ 1 ] = focal_point[ 1 ];
		client->ps.cameraFocalPoint[ 2 ] = focal_point[ 2 ];
	}
	
}

void Player::SetPlayerViewNormal( void )
{
	client->ps.pm_flags &= ~PMF_CAMERA_VIEW;
	
	//
	// make sure the third person camera is setup correctly.
	//
	
	int camera_type = currentState_Torso->getCameraType();
	if ( last_camera_type != camera_type )
    {
		//
		// clear out the flags, but preserve the CF_CAMERA_CUT_BIT
		//
		client->ps.camera_flags = client->ps.camera_flags & CF_CAMERA_CUT_BIT;
		bool do_cut = false;
		switch( camera_type )
		{
		case CAMERA_TOPDOWN:
			client->ps.camera_flags |= CF_CAMERA_ANGLES_IGNORE_PITCH;
			client->ps.camera_offset[ PITCH ] = -75;
			client->ps.camera_flags |= CF_CAMERA_ANGLES_ALLOWOFFSET;
			break;
		case CAMERA_FRONT:
			client->ps.camera_flags |= CF_CAMERA_ANGLES_IGNORE_PITCH;
			client->ps.camera_flags |= CF_CAMERA_ANGLES_ALLOWOFFSET;
			client->ps.camera_offset[ YAW ] = 180;
			client->ps.camera_offset[ PITCH ] = 0;
			do_cut = true;
			break;
		case CAMERA_SIDE:
			client->ps.camera_flags |= CF_CAMERA_ANGLES_IGNORE_PITCH;
			client->ps.camera_flags |= CF_CAMERA_ANGLES_ALLOWOFFSET;
			// randomly invert the YAW
			if ( G_Random( 1.0f ) > 0.5f )
			{
				client->ps.camera_offset[ YAW ] = -90;
			}
			else
			{
				client->ps.camera_offset[ YAW ] = 90;
			}
			client->ps.camera_offset[ PITCH ] = 0;
			break;
		case CAMERA_SIDE_LEFT:
			client->ps.camera_flags |= CF_CAMERA_ANGLES_IGNORE_PITCH;
			client->ps.camera_flags |= CF_CAMERA_ANGLES_ALLOWOFFSET;
			client->ps.camera_offset[ YAW ] = 90;
			client->ps.camera_offset[ PITCH ] = 0;
			break;
		case CAMERA_SIDE_RIGHT:
			client->ps.camera_flags |= CF_CAMERA_ANGLES_IGNORE_PITCH;
			client->ps.camera_flags |= CF_CAMERA_ANGLES_ALLOWOFFSET;
			client->ps.camera_offset[ YAW ] = -90;
			client->ps.camera_offset[ PITCH ] = 0;
			break;
		case CAMERA_BEHIND_FIXED:
			client->ps.camera_offset[ YAW ] = 0;
			client->ps.camera_offset[ PITCH ] = 0;
			client->ps.camera_flags |= CF_CAMERA_ANGLES_ALLOWOFFSET;
			break;
		case CAMERA_BEHIND_NOPITCH:
			client->ps.camera_flags |= CF_CAMERA_ANGLES_IGNORE_PITCH;
			client->ps.camera_offset[ YAW ] = 0;
			client->ps.camera_offset[ PITCH ] = 0;
			break;
		case CAMERA_BEHIND:
			client->ps.camera_offset[ YAW ] = 0;
			client->ps.camera_offset[ PITCH ] = 0;
			break;
		default:
			client->ps.camera_offset[ YAW ] = 0;
			client->ps.camera_offset[ PITCH ] = 0;
			break;
		}
		last_camera_type = camera_type;
		if ( do_cut )
			CameraCut();
	}
	
	// Add weapon shaking
	ShakeCamera();

}

void Player::SetupView(	void )
{
	// Check for change of state
	// These switch statements are indicative that we need a polymorphic set of classes based off a base class called PlayerCameraController
	switch( playerCameraMode )
	{
	case PLAYER_CAMERA_MODE_NORMAL:
	case PLAYER_CAMERA_MODE_CINEMATIC:
		break;

	case PLAYER_CAMERA_MODE_ACTOR:
		{
			if ( !entity_to_watch  || entity_to_watch->deadflag )
			{
				DestroyActorCamera();
			}
			else
			{
				trace_t trace = G_Trace( actor_camera->origin, Vector(-5, -5, -5), Vector(5, 5, 5), actor_camera->origin, actor_camera, MASK_DEADSOLID, false, "SetupView" );
				if ( trace.startsolid )
				{
					DestroyActorCamera();
				}
			}
		}
		break;
	
	case PLAYER_CAMERA_MODE_ENTITY_WATCHING:
		// See if we still want to watch this actor
		{
			if ( entity_to_watch )
			{
				Vector cameraPosition;
				Vector cameraAngles;
				GetPlayerView( &cameraPosition, &cameraAngles );
				Vector directionToWatchedEntity( entity_to_watch->origin - cameraPosition );
				Vector cameraForward;
				cameraAngles.AngleVectors( &cameraForward );
				const float angleToWatchedEntity = RAD2DEG( Vector::AngleBetween( directionToWatchedEntity, cameraForward ) );
				if ( angleToWatchedEntity > maximumAngleToWatchedEntity )
				{
					if ( watchEntityForEntireDuration )
					{
						client->ps.useCameraFocalPoint = false;
					}
					else
					{
						StopWatchingEntity();
					}
				}
				else
				{
					client->ps.useCameraFocalPoint = true;
				}

			}
		}
		break;
	
	case PLAYER_CAMERA_MODE_NO_CLIP:
		break;
	
	default:
		assert( false ); // default case is not valid
	}

	
	
	// Select the camera mode for the player (btw I hate that the player knows anything about cameras) -BillS
	if ( actor_camera)
	{
		playerCameraMode = PLAYER_CAMERA_MODE_ACTOR;
		if ( !camera )
		{
			AutomaticallySelectedNewCamera();
		}
	}
	else if ( entity_to_watch )
	{
		playerCameraMode = PLAYER_CAMERA_MODE_ENTITY_WATCHING;
	}
	else if ( camera )
	{
		playerCameraMode = PLAYER_CAMERA_MODE_CINEMATIC;
	}
	else if ( getMoveType() == MOVETYPE_NOCLIP )
	{
		playerCameraMode = PLAYER_CAMERA_MODE_NO_CLIP;
	}
	else
	{
		playerCameraMode = PLAYER_CAMERA_MODE_NORMAL;
	}

	
	// Update the camera position using the appropriate controller 
	switch( playerCameraMode )
	{
	case PLAYER_CAMERA_MODE_NORMAL:
		{
			SetClientViewAngles( origin, client->ps.viewheight, v_angle, velocity, fov );
			SetPlayerViewNormal();		
		}
		break;

	case PLAYER_CAMERA_MODE_ACTOR:
		{
			// Create the camera if we don't have one yet
			if ( !actor_camera )
			{
				actor_camera = new Camera();
			}
			if ( !camera )
			{
				SetCamera( actor_camera, 0.5f );
			}
			SetClientViewAngles( origin, viewheight, v_angle, velocity, camera->Fov() );
			SetPlayerViewUsingActorController( camera );
		}
		break;
	
	case PLAYER_CAMERA_MODE_ENTITY_WATCHING:
		{
			SetClientViewAngles( origin, client->ps.viewheight, v_angle, velocity, fov);
			SetPlayerViewUsingEntityWatchingController();
		}
		break;
	
	case PLAYER_CAMERA_MODE_NO_CLIP:
		{
			SetClientViewAngles( origin, client->ps.viewheight, v_angle, velocity, fov );
			SetPlayerViewUsingNoClipController();
		}
		break;

	case PLAYER_CAMERA_MODE_CINEMATIC:
		{
			SetClientViewAngles( origin, viewheight, v_angle, velocity, camera->Fov() );
			SetPlayerViewUsingCinematicController( camera );
		}
		break;
	
	default:
		assert( false ); // default case is not valid
	}
}

void Player::AutomaticallySelectedNewCamera( void )
{
	float bestScore = 999;
	Camera *bestCamera = NULL;

	for( int i = 1; i <= level.automatic_cameras.NumObjects(); i++ )
	{
		Camera *cam = level.automatic_cameras.ObjectAt( i );
		float score = cam->CalculateScore( this, currentState_Torso->getName() );
		
		// if this is our current camera, scale down the score a bit to favor it.
		if ( cam == camera )
		{
			score *= 0.9f;
		}
		
		if ( score < bestScore )
		{
			bestScore = score;
			bestCamera = cam;
		}
	}
	if ( bestScore <= 1.0f )
	{
		// we have a camera to switch to
		if ( bestCamera != camera )
		{
			if ( camera )
			{
				camera->AutomaticStop( this );
			}
			SetCamera( bestCamera, bestCamera->AutomaticStart( this ) );
		}
	}
	else
	{
		// we don't have a camera to switch to
		if ( camera )
		{
			SetCamera( NULL, camera->AutomaticStop( this ) );
		}
	}
}

//----------------------------------------------------------------
// Name:			getWeaponViewShake
// Class:			Player
//
// Description:		Gets the view shake from the current weapon(s)
//
// Parameters:		none
//
// Returns:			Vector					- angles to shake the view by
//----------------------------------------------------------------

Vector Player::getWeaponViewShake( void )
{
	Vector viewShake;
	Weapon *weapon;

	// Try dual hand 

	weapon = GetActiveWeapon( WEAPON_DUAL );

	if ( weapon )
	{
		viewShake = weapon->getViewShake();
	}
	else
	{
		// Try left hand 

		weapon = GetActiveWeapon( WEAPON_LEFT );

		if ( weapon )
		{
			viewShake = weapon->getViewShake();
		}

		// Try right hand 

		weapon = GetActiveWeapon( WEAPON_RIGHT );

		if ( weapon )
		{
			viewShake += weapon->getViewShake();
		}
	}

	return viewShake;
}

void Player::StopWatchingEntity( void )
{
	entity_to_watch = NULL;
	maximumAngleToWatchedEntity = 0.0f;
	client->ps.useCameraFocalPoint = false;
	client->ps.pm_flags &= ~PMF_CAMERA_VIEW;
}

void Player::DestroyActorCamera( void )
{
	if ( actor_camera )
	{
		delete actor_camera;
		actor_camera = NULL;
		SetCamera( NULL, .5f );
	}
}

void Player::UpdateStats( void )
{
	int i,count;
	float healthToDisplay;
	float armorToDisplay;
	
	//
	// Health
	//

	healthToDisplay = health;
	armorToDisplay = GetArmorValue();

	// Round health a little so that it doesn't mislead the player when it gets changed to an int

	if ( ( healthToDisplay < 1.0f ) && ( healthToDisplay > 0.0f ) )
	{
		client->ps.stats[ STAT_HEALTH ] = 1;
	}
	else
	{
		client->ps.stats[ STAT_HEALTH ] = (int)healthToDisplay;
	}

	if ( health <= 0.0f )
	{
		Vector damageAngles = damage_from * -1;
		damageAngles = damageAngles.toAngles();
		client->ps.stats[ STAT_DEAD_YAW ] = (int)  damageAngles[ YAW ];
	}
	else
	{
		client->ps.stats[ STAT_DEAD_YAW ] = 0;
	}
	
	//ArmorValue Stat Update
	client->ps.stats[ STAT_ARMOR_LEVEL ] = (int) armorToDisplay;
	
	Weapon *leftweapon  = GetActiveWeapon( WEAPON_LEFT );
	Weapon *rightweapon = GetActiveWeapon( WEAPON_RIGHT );
	Weapon *dualweapon  = GetActiveWeapon( WEAPON_DUAL );
	
	client->ps.stats[STAT_AMMO_LEFT]                 = 0;
	client->ps.stats[STAT_AMMO_RIGHT]                = 0;
	client->ps.stats[STAT_CLIPAMMO_LEFT]             = 0;
	client->ps.stats[STAT_CLIPAMMO_RIGHT]            = 0;
	client->ps.stats[STAT_NUM_SHOTS_LEFT]			 = 0;
	client->ps.stats[STAT_MAX_NUM_SHOTS_LEFT]		 = 0;
	client->ps.stats[STAT_NUM_SHOTS_RIGHT]			 = 0;
	client->ps.stats[STAT_MAXAMMO_LEFT]              = 0;
	client->ps.stats[STAT_MAXAMMO_RIGHT]             = 0;
	client->ps.stats[STAT_MAXCLIPAMMO_LEFT]          = 0;
	client->ps.stats[STAT_MAXCLIPAMMO_RIGHT]         = 0;

	client->ps.stats[STAT_AMMO_TYPE1]				 = 0;
	client->ps.stats[STAT_AMMO_TYPE2]				 = 0;
	client->ps.stats[STAT_AMMO_TYPE3]				 = 0;
	client->ps.stats[STAT_AMMO_TYPE4]				 = 0;

	if ( _powerup )
		client->ps.stats[ STAT_POWERUPTIME ] = static_cast<int>( _powerup->getTimeLeft() );
	else
		client->ps.stats[ STAT_POWERUPTIME ] = 0;
	
	client->ps.stats[ STAT_ACCUMULATED_PAIN]         = (int) accumulated_pain;
	
	client->ps.activeItems[ ITEM_NAME_AMMO_LEFT		]		= -1;
	client->ps.activeItems[ ITEM_NAME_AMMO_RIGHT	]		= -1;
	client->ps.activeItems[ ITEM_NAME_WEAPON_LEFT	]		= -1;
	client->ps.activeItems[ ITEM_NAME_WEAPON_RIGHT	]		= -1;
	client->ps.activeItems[ ITEM_NAME_WEAPON_DUAL	]		= -1;
	//
	// mission objectives
	//
	client->ps.stats[STAT_NUM_OBJECTIVES]			= gi.MObjective_GetNumActiveObjectives();
	client->ps.stats[STAT_COMPLETE_OBJECTIVES]		= gi.MObjective_GetNumCompleteObjectives();
	client->ps.stats[STAT_FAILED_OBJECTIVES]		= gi.MObjective_GetNumFailedObjectives();
	client->ps.stats[STAT_INCOMPLETE_OBJECTIVES]	= gi.MObjective_GetNumIncompleteObjectives();

	// misc stats
	if ( client->ps.stats[ STAT_SHOTS_FIRED ] > 0 )
		client->ps.stats[STAT_ACCURACY] = (int)((float)( (float)client->ps.stats[ STAT_SHOTS_HIT ] / (float)client->ps.stats[ STAT_SHOTS_FIRED ] ) * 100.0f);
	else
		client->ps.stats[STAT_ACCURACY] = 100;
		
	client->ps.stats[STAT_MISSION_DURATION] = (int) level.timeInLevel;
	
	client->ps.stats[ STAT_WEAPON_GENERIC1 ] = 0;
	client->ps.stats[ STAT_WEAPON_GENERIC2 ] = 0;
	
	if ( dualweapon )
	{
		// Left is PRIMARY
		if ( dualweapon->GetClipSize( FIRE_MODE1 ) > 0 )
		{
			//set the max ammo to contain the number of clips and the max number of clips.
			client->ps.stats[STAT_AMMO_LEFT]        = AmmoCount( dualweapon->GetAmmoType( FIRE_MODE1 ) ) / dualweapon->GetClipSize( FIRE_MODE1 );
			client->ps.stats[STAT_MAXAMMO_LEFT]     = MaxAmmoCount( dualweapon->GetAmmoType( FIRE_MODE1 ) ) / dualweapon->GetClipSize( FIRE_MODE1 );

			client->ps.stats[STAT_CLIPAMMO_LEFT]    = dualweapon->ClipAmmo( FIRE_MODE1 );
			client->ps.stats[STAT_MAXCLIPAMMO_LEFT] = dualweapon->GetClipSize( FIRE_MODE1 );

			if( dualweapon->ammorequired[FIRE_MODE1] != 0)
			{
				client->ps.stats[STAT_NUM_SHOTS_LEFT]		= dualweapon->ClipAmmo( FIRE_MODE1 ) / dualweapon->ammorequired[FIRE_MODE1]; 
				client->ps.stats[STAT_MAX_NUM_SHOTS_LEFT]	= dualweapon->GetClipSize( FIRE_MODE1 ) / dualweapon->ammorequired[FIRE_MODE1];
			}
		}
		else
		{
			client->ps.stats[STAT_AMMO_LEFT]        = AmmoCount( dualweapon->GetAmmoType( FIRE_MODE1 ) );
			client->ps.stats[STAT_MAXAMMO_LEFT]     = MaxAmmoCount( dualweapon->GetAmmoType( FIRE_MODE1 ) );

			client->ps.stats[STAT_CLIPAMMO_LEFT]    = AmmoCount( dualweapon->GetAmmoType( FIRE_MODE1 ) );
			client->ps.stats[STAT_MAXCLIPAMMO_LEFT] = MaxAmmoCount( dualweapon->GetAmmoType( FIRE_MODE1 ) );

			if( dualweapon->ammorequired[FIRE_MODE1] != 0)
			{
				client->ps.stats[STAT_NUM_SHOTS_LEFT]		= AmmoCount( dualweapon->GetAmmoType( FIRE_MODE1 ) ) / dualweapon->ammorequired[FIRE_MODE1]; 
				client->ps.stats[STAT_MAX_NUM_SHOTS_LEFT]	= MaxAmmoCount( dualweapon->GetAmmoType( FIRE_MODE1 ) ) / dualweapon->ammorequired[FIRE_MODE1];
			}
			

		}

		
		client->ps.activeItems[ITEM_NAME_AMMO_LEFT]     = AmmoIndex( dualweapon->GetAmmoType( FIRE_MODE1 ) );
		
		// Right is AlTERNATE
		client->ps.stats[STAT_AMMO_RIGHT]               = AmmoCount( dualweapon->GetAmmoType( FIRE_MODE2 ) );
		client->ps.stats[STAT_MAXAMMO_RIGHT]            = MaxAmmoCount( dualweapon->GetAmmoType( FIRE_MODE2 ) );
		
		if ( dualweapon->GetClipSize( FIRE_MODE2 ) > 0 )
		{
			client->ps.stats[STAT_CLIPAMMO_RIGHT]    = dualweapon->ClipAmmo( FIRE_MODE2 );
			client->ps.stats[STAT_MAXCLIPAMMO_RIGHT] = dualweapon->GetClipSize( FIRE_MODE2 );

			if(dualweapon->ammorequired[FIRE_MODE2] != 0)
				client->ps.stats[STAT_NUM_SHOTS_RIGHT]	 = dualweapon->ClipAmmo( FIRE_MODE2 ) / dualweapon->ammorequired[FIRE_MODE2]; 
		}
		else
		{
			client->ps.stats[STAT_CLIPAMMO_RIGHT]    = AmmoCount( dualweapon->GetAmmoType( FIRE_MODE2 ) );
			client->ps.stats[STAT_MAXCLIPAMMO_RIGHT] = MaxAmmoCount( dualweapon->GetAmmoType( FIRE_MODE2 ) );

			if(dualweapon->ammorequired[FIRE_MODE2] != 0)
				client->ps.stats[STAT_NUM_SHOTS_RIGHT]	 = AmmoCount( dualweapon->GetAmmoType( FIRE_MODE2 ) ) / dualweapon->ammorequired[FIRE_MODE2]; 

		}
		

		
		client->ps.activeItems[ITEM_NAME_AMMO_RIGHT]    = AmmoIndex( dualweapon->GetAmmoType( FIRE_MODE2 ) );
		
		client->ps.activeItems[ITEM_NAME_WEAPON_DUAL] = dualweapon->getIndex();

		//Send the # for all ammo groups
		//This should be fixed since its a poor implementation.

		for( int i = 1; i <= ammo_inventory.NumObjects(); i++ )
		{
			if(ammo_inventory.ObjectAt(i)->getName() == "Plasma")
			{
				client->ps.stats[STAT_AMMO_TYPE1] = ammo_inventory.ObjectAt(i)->getAmount();
			}
			else if(ammo_inventory.ObjectAt(i)->getName() == "Fed")
			{
				client->ps.stats[STAT_AMMO_TYPE2] = ammo_inventory.ObjectAt(i)->getAmount();
			}
			else if(ammo_inventory.ObjectAt(i)->getName() == "Idryll")
			{
				client->ps.stats[STAT_AMMO_TYPE3] = ammo_inventory.ObjectAt(i)->getAmount();
			}
			else if( ammo_inventory.ObjectAt(i)->getName() == "Phaser" )
			{
				client->ps.stats[STAT_AMMO_TYPE4] = ammo_inventory.ObjectAt(i)->getAmount();
			}
		}

		client->ps.stats[ STAT_WEAPON_GENERIC1 ] = dualweapon->getStat( STAT_WEAPON_GENERIC1 );
		client->ps.stats[ STAT_WEAPON_GENERIC2 ] = dualweapon->getStat( STAT_WEAPON_GENERIC2 );
	}
	else
	{
		if ( leftweapon )
		{
			client->ps.stats[STAT_AMMO_LEFT]                = AmmoCount( leftweapon->GetAmmoType( FIRE_MODE1 ) );
			client->ps.stats[STAT_MAXAMMO_LEFT]             = MaxAmmoCount( leftweapon->GetAmmoType( FIRE_MODE1 ) );
			client->ps.stats[STAT_CLIPAMMO_LEFT]            = leftweapon->ClipAmmo( FIRE_MODE1 );
			client->ps.stats[STAT_MAXCLIPAMMO_LEFT]         = leftweapon->GetClipSize( FIRE_MODE1 );
			client->ps.activeItems[ITEM_NAME_AMMO_LEFT]     = AmmoIndex( leftweapon->GetAmmoType( FIRE_MODE1 ) );
			client->ps.activeItems[ITEM_NAME_WEAPON_LEFT]   = leftweapon->getIndex();
			
		}
		
		if ( rightweapon )
		{
			client->ps.stats[STAT_AMMO_RIGHT]               = AmmoCount( rightweapon->GetAmmoType( FIRE_MODE1 ) );
			client->ps.stats[STAT_MAXAMMO_RIGHT]            = MaxAmmoCount( rightweapon->GetAmmoType( FIRE_MODE1 ) );
			client->ps.stats[STAT_CLIPAMMO_RIGHT]           = rightweapon->ClipAmmo( FIRE_MODE1 );
			client->ps.stats[STAT_MAXCLIPAMMO_RIGHT]        = rightweapon->GetClipSize( FIRE_MODE1 );
			client->ps.activeItems[ITEM_NAME_AMMO_RIGHT]    = AmmoIndex( rightweapon->GetAmmoType( FIRE_MODE1 ) );
			client->ps.activeItems[ITEM_NAME_WEAPON_RIGHT]  = rightweapon->getIndex();
			
		}
	}
	
	
	//
	// set boss health and name
	//
	
	if ( bosshealth->value > 0.0f )
	{
		client->ps.stats[ STAT_BOSSHEALTH ] = (int)(bosshealth->value * 100.0f);
		
		if ( ( ( bosshealth->value * 100.0f ) > 0 ) && ( client->ps.stats[ STAT_BOSSHEALTH ] == 0 ) )
		{
			client->ps.stats[ STAT_BOSSHEALTH ] = 1;
		}
		
		client->ps.stats[ STAT_BOSSNAME_CONFIGINDEX ] = G_FindConfigstringIndex( bossname->string, CS_GENERAL_STRINGS, MAX_GENERAL_STRINGS, true ) + CS_GENERAL_STRINGS;
		//client->ps.stats[ STAT_BOSSNAME_CONFIGINDEX ] = gi.soundindex( bossname->string ) + CS_SOUNDS;
	}
	else
	{
		client->ps.stats[ STAT_BOSSHEALTH ] = 0;
	}

	if ( _itemText.length() > 0  )
	{
		client->ps.stats[ STAT_ITEMICON ] = _itemIcon;
		
		client->ps.stats[ STAT_ITEMTEXT ] = G_FindConfigstringIndex( _itemText.c_str(), CS_GENERAL_STRINGS, MAX_GENERAL_STRINGS, true ) + CS_GENERAL_STRINGS;
		//client->ps.stats[ STAT_BOSSNAME_CONFIGINDEX ] = gi.soundindex( bossname->string ) + CS_SOUNDS;
	}
	else
	{
		client->ps.stats[ STAT_ITEMTEXT ] = -1;
	}
	
	if ( specialMoveEndTime > 0.0f )
	{
		float beginTime = specialMoveEndTime - specialMoveChargeTime;
		float timeElapsed = specialMoveCharge - beginTime;
		float percentElapsed = timeElapsed / specialMoveChargeTime;
		float finalValue = percentElapsed * 100.0f;
		if ( finalValue > 100.0f )
			finalValue = 100.0f;
		client->ps.stats[ STAT_SPECIALMOVETIMER ] = (int) finalValue;
	}	
	else
		client->ps.stats[ STAT_SPECIALMOVETIMER ] = 0;
	
	client->ps.stats[ STAT_POINTS ] = points;

	client->ps.stats[ STAT_SECRETS_TOTAL ] = level.total_secrets;
	client->ps.stats[ STAT_SECRETS_FOUND ] = level.found_secrets;
	client->ps.stats[ STAT_ITEMS_TOTAL ] = level.total_specialItems;
	client->ps.stats[ STAT_ITEMS_FOUND ] = level.found_specialItems;
	
	
	// Set cinematic stuff
	
	client->ps.stats[ STAT_CINEMATIC ] = 0;
	
	if ( level.cinematic )
		client->ps.stats[ STAT_CINEMATIC ] = (1<<0);
	
	if ( actor_camera )
		client->ps.stats[ STAT_CINEMATIC ] += (1<<1);
	
	// Go through all the player's weapons and send over the indexes of the names
	memset( client->ps.inventory_name_index, 0, sizeof( client->ps.inventory_name_index ) );
	memset( client->ps.ammo_in_clip, 0, sizeof(client->ps.ammo_in_clip));
	
	count = inventory.NumObjects();
	
	if ( count > MAX_INVENTORY )
	{
		count = MAX_INVENTORY;
		warning( "Player::UpdateStats", "Max inventory exceeded\n" );
	}
	
	Weapon* weapon;
	Ammo*	ammo;
	int		ammoRequired;
	for ( i=1; i<=count; i++ )
	{
		int entnum = inventory.ObjectAt( i );
		Item *item = ( Item * )G_GetEntity( entnum );

		if ( item )
		{
			client->ps.inventory_name_index[i-1] = item->getIndex();
			if( item->isSubclassOf(Weapon) )
			{
				weapon = (Weapon*) item;
				ammo = FindAmmoByName(weapon->GetAmmoType(FIRE_MODE1));
				if( ammo == 0)
					continue;
				client->ps.inventory_weapon_ammo_index[ i - 1 ]		= ammo->getIndex();
				
				ammoRequired = weapon->GetRequiredAmmo(FIRE_MODE1);
				client->ps.inventory_weapon_required_ammo[i - 1]	= ammoRequired;
				
				client->ps.ammo_in_clip[ i - 1 ] = weapon->getAmmoInClip(FIRE_MODE1);
			}
		}
	}
	
	// Go through all the player's ammo and send over the names/amounts
	memset( client->ps.ammo_amount, 0, sizeof( client->ps.ammo_amount ) );
	count = ammo_inventory.NumObjects();
	
	assert( count < MAX_AMMO );
	if ( count > MAX_AMMO )
	{
		gi.Error( ERR_DROP, "Player::UpdateStats : Exceeded MAX_AMMO\n" );
	}
	
	for ( i=1; i<=count; i++ )
	{
		Ammo *ammo = ammo_inventory.ObjectAt( i );
		
		if ( ammo )
		{
			client->ps.ammo_amount[i-1]     = ammo->getAmount();
			client->ps.max_ammo_amount[i-1] = ammo->getMaxAmount();
			client->ps.ammo_name_index[i-1] = ammo->getIndex();
		}
	}
	
	// Do letterbox
	
	// Check for letterbox fully out
	if ( ( level.m_letterbox_time <= 0.0f ) && ( level.m_letterbox_dir == letterbox_in ) )
	{
		client->ps.stats[STAT_LETTERBOX] = (int)(level.m_letterbox_fraction * MAX_LETTERBOX_SIZE);
		return;
	}
	else if ( ( level.m_letterbox_time <= 0.0f ) && ( level.m_letterbox_dir == letterbox_out ) )
	{
		client->ps.stats[STAT_LETTERBOX] = 0;
		return;
	}
	
	float frac;
	
	level.m_letterbox_time -= level.frametime;
	
	frac = level.m_letterbox_time / level.m_letterbox_time_start;
	
	if ( frac > 1.0f )
		frac = 1.0f;
	if ( frac < 0.0f )
		frac = 0.0f;
	
	if ( level.m_letterbox_dir == letterbox_in )
		frac = 1.0f - frac;
	
	client->ps.stats[STAT_LETTERBOX] = (int)((float)( frac * level.m_letterbox_fraction ) * MAX_LETTERBOX_SIZE);
	
	// Stats for Mission Status
}

void Player::UpdateMusic( void )
{
	
	if ( !g_allowActionMusic->integer || !_allowActionMusic )
	{
		action_level = 0.0f;
	}
	
	if ( music_forced )
	{
		client->ps.current_music_mood = music_current_mood;
		client->ps.fallback_music_mood = music_fallback_mood;
	}
	else if ( action_level > 30.0f )
	{
		client->ps.current_music_mood = mood_action;
		client->ps.fallback_music_mood = mood_normal;
	}
	else if ( action_level < 15.0f )
	{
		client->ps.current_music_mood = music_current_mood;
		client->ps.fallback_music_mood = music_fallback_mood;
	}
	
	if ( action_level > 0.0f )
	{
		action_level -= level.fixedframetime * 15.0f;

		if ( action_level > 80.0f )
		{
			action_level = 80.0f;
		}
	}
	else
	{
		action_level = 0.0f;
	}
	
	//
	// set the music
	// naturally decay the action level
	//
	if ( s_debugmusic->integer )
	{
		gi.DPrintf( "%s's action_level = %4.2f\n", client->pers.netname, action_level );
	}
	
	// Copy music volume and fade time to player state
	client->ps.music_volume				= music_current_volume;
	client->ps.music_volume_fade_time	= music_volume_fade_time;
	client->ps.allowMusicDucking		= _allowMusicDucking;
}

void Player::SetReverb( int type, float level )
{
	reverb_type  = type;
	reverb_level = level;
}

void Player::SetReverb( const str &type, float level )
{
	reverb_type  = EAXMode_NameToNum( type );
	reverb_level = level;
}

void Player::SetReverb( Event *ev )
{
	if ( ev->NumArgs() < 2 )
		return;
	
	SetReverb( ev->GetInteger( 1 ), ev->GetFloat( 2 ) );
}

void Player::UpdateReverb( void )
{
	client->ps.reverb_type  = reverb_type;
	client->ps.reverb_level = reverb_level;
}

void Player::UpdateMisc( void )
{
	//
	// clear out the level exit flag
	//
	client->ps.pm_flags &= ~PMF_LEVELEXIT;
	
	//
	// see if our camera is the level exit camera
	//
	if ( camera && camera->IsLevelExit() )
	{
		client->ps.pm_flags |= PMF_LEVELEXIT;
	}
	else if ( level.near_exit )
	{
		client->ps.pm_flags |= PMF_LEVELEXIT;
	}
	//
	// do anything special for level exits
	//
	if ( client->ps.pm_flags & PMF_LEVELEXIT )
	{
		//
		// change music
		//
		if ( music_current_mood != mood_success )
		{
			ChangeMusic( "success", "normal", false );
		}
	}

	if(_updateGameFrames == true)
		_totalGameFrames++;

	//Update the dialog information.
	client->ps.dialogEntnum			= _dialogEntnum;
	client->ps.dialogSoundIndex		= _dialogSoundIndex;
	client->ps.dialogTextSoundIndex = _dialogTextSoundIndex;
}

void Player::ChangeMusicVolume( float volume, float fade_time )
{
	music_volume_fade_time = fade_time;
	music_saved_volume     = music_current_volume;
	music_current_volume   = volume;
}

void Player::RestoreMusicVolume( float fade_time )
{
	music_volume_fade_time = fade_time;
	music_current_volume   = music_saved_volume;
	music_saved_volume     = -1.0f;
}

//----------------------------------------------------------------
// Name:			allowMusicDucking
// Class:			Player
//
// Description:		Specifies whether or not music ducking is allowed
//
// Parameters:		bool allowMusicDucking					- whether or not music ducking is allowed
//
// Returns:			none
//----------------------------------------------------------------

void Player::allowMusicDucking( bool allowMusicDucking )
{
	_allowMusicDucking = allowMusicDucking;
}

//----------------------------------------------------------------
// Name:			allowActionMusic
// Class:			Player
//
// Description:		Specifies whether or not action music is allowed
//
// Parameters:		bool allowActionMusic					- whether or not action music is allowed
//
// Returns:			none
//----------------------------------------------------------------

void Player::allowActionMusic( bool allowActionMusic )
{
	_allowActionMusic = allowActionMusic;
}

void Player::NightvisionToggle( Event * )
{
	if ( level.cinematic )
		return;

	client->ps.pm_flags ^= PMF_NIGHTVISION;

	Event *newEvent;
	newEvent = new Event( EV_Sentient_SetViewMode );
	if (client->ps.pm_flags & PMF_NIGHTVISION) 
		newEvent->AddString("nightvision");
	else
		newEvent->AddString("normal");
	ProcessEvent( newEvent );
}

void Player::IncreaseActionLevel( float action_level_increase )
{
	action_level += action_level_increase;
}

void Player::WatchEntity( Event *ev )
{
	if ( camera || ( currentState_Torso->getCameraType() != CAMERA_BEHIND ) )
		return;

	watchEntityForEntireDuration = false;

	if ( ev->NumArgs() > 1 )
	{
		Event *stopWatchingEvent = new Event( EV_Player_StopWatchingEntity );
		stopWatchingEvent->AddEntity( ev->GetEntity( 1 ) );
		const float timeToWatch = ev->GetFloat( 2 );
		PostEvent( stopWatchingEvent, timeToWatch );

		maximumAngleToWatchedEntity = ev->GetFloat( 3 );

		if ( ev->NumArgs() > 3 )
		{
			watchEntityForEntireDuration = ev->GetBoolean( 4 );
		}

	}

	entity_to_watch = ev->GetEntity( 1 );
}

void Player::StopWatchingEntity( Event * )
{
	StopWatchingEntity();
}

painDirection_t Player::Pain_string_to_int( const str &pain )
{
	if ( !pain.icmp( pain, "Front" ) )
		return PAIN_FRONT;
	else if ( !pain.icmp( pain, "Left" ) )
		return PAIN_LEFT;
	else if ( !pain.icmp( pain, "Right" ) )
		return PAIN_RIGHT;
	else if ( !pain.icmp( pain, "Rear" ) )
		return PAIN_REAR;
	else
		return PAIN_NONE;
}

void Player::ArchivePersistantData( Archiver &arc, qboolean sublevelTransition )
{
	int i;
	str model_name;
	bool anglesArchived;
	
	Sentient::ArchivePersistantData( arc, sublevelTransition );
	
	model_name = g_playermodel->string;
	
	arc.ArchiveString( &model_name );
	
	if ( arc.Loading() )
	{
		// set the cvar
		gi.cvar_set( "g_playermodel", model_name.c_str() );
		
		model_name += ".tik";
		setModel( model_name.c_str() );
	}
	
	for( i = 0; i < MAX_ACTIVE_WEAPONS; i++ )
	{
		str name;
		if ( arc.Saving() )
		{
			if ( holsteredWeapons[ i ] )
            {
				name = holsteredWeapons[ i ]->getName();
            }
			else
            {
				name = "none";
            }
		}
		arc.ArchiveString( &name );
		if ( arc.Loading() )
		{
			if ( name != "none" )
            {
				holsteredWeapons[ i ] = ( Weapon * )FindItem( name );
            }
		}
	}
	
	if ( arc.Saving() )
	{
		if ( sublevelTransition && level._saveOrientation )
		{
			anglesArchived = true;
			arc.ArchiveBool( &anglesArchived );
			arc.ArchiveVector( &angles );
			arc.ArchiveVector( &v_angle );
		}
		else
		{
			anglesArchived = false;
			arc.ArchiveBool( &anglesArchived );
		}
	}
	else
	{
		arc.ArchiveBool( &anglesArchived );
		
		if ( anglesArchived )
		{
			arc.ArchiveVector( &angles );
			arc.ArchiveVector( &v_angle );
			
			setAngles( angles );
			SetViewAngles( v_angle );
		}
	}
	
	
	// Force a re-evaluation of the player's state
	LoadStateTable();
	
	arc.ArchiveInteger(&_totalGameFrames);
	_updateGameFrames = true;

	arc.ArchiveInteger( &_secretsFound );

	arc.ArchiveInteger( &_skillLevel );

	for ( int i = 0; i < MAX_STATS; i++ )
	{
		arc.ArchiveInteger( &client->ps.stats[ i ] );
	}
}

const str Player::getPainShader( meansOfDeath_t mod, bool takeArmorIntoAccount )
{
	if ( ( takeArmorIntoAccount ) && ( GetArmorValue() >= 100 ) )
		return "ArmorDeflection";
	else
		return getPainShader( MOD_NumToName( mod )  );
}

const str Player::getPainShader( const char *MODName )
{
	GameplayManager *gpm;
	str modName;
	const char *defaultName = "default";

	gpm = GameplayManager::getTheGameplayManager();

	if ( !gpm )
		return str("");

	modName = "MOD";
	modName += MODName;

	if ( !gpm->hasObject( modName ) )
	{
		if ( stricmp( MODName, defaultName ) == 0 )
			return "";
		else
			return getPainShader( defaultName );
	}

	return gpm->getStringValue( modName, "PainShaderName" );

	/* switch ( mod )
	{
	case MOD_NONE:
		return "none";
		break;
	default:
		return "electriclines";
		break;
	} */
}

void Player::SpawnDamageEffect( meansOfDeath_t mod )
{
	/* switch ( mod )
	{
	case MOD_ELECTRIC:
		// lint -fallthrough
	case MOD_ELECTRICWATER:
		//SpawnEffect( "fx_elecstrike.tik", origin );
		//Sound( "sound/weapons/sword/electric/hitmix2.wav", 0 );
		
		break;
		
	default:
		break;
	} */
	(void)mod;
}

void Player::StartCoolItem( Event * )
{
	// turn off ai off during the cinematic
	level.ai_on = false;
	// make sure we don't take damage during this time
	takedamage = DAMAGE_NO;
	// freeze the player
	level.playerfrozen = true;
	// turn on cinematic mode
	G_StartCinematic();
	
	assert( ( Camera * )cool_camera == NULL );
	// start playing the success music
	if ( music_current_mood != mood_success )
	{
		ChangeMusic( "success", MusicMood_NumToName( music_current_mood ), false );
	}
	
	// create an orbit cam
	cool_camera = new Camera();
	cool_camera->SetOrbitHeight( 150.0f );
	cool_camera->Orbit( this, 200.0f, this, -90.0f );
	cool_camera->Cut( NULL );
	SetCamera( cool_camera, 1.0f );
}

void Player::ShowCoolItem( Event * )
{
	Entity *fx;
	Vector org;
	
	org = origin;
	org.z += 128.0f;
	
	fx = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
	
	fx->setOrigin( org );
	fx->setModel( "fx_coolitem.tik" );
	fx->animate->RandomAnimate( "idle" );
	fx->PostEvent( EV_Remove, 1.0f );
	
	if ( cool_item )
	{
		cool_item->setOrigin( org );
		cool_item->PostEvent( EV_Show, 0.1f );
		// place a lens flare on the object
		cool_item->edict->s.renderfx |= RF_VIEWLENSFLARE;
		
		if ( cool_dialog.length() )
		{
			Sound( cool_dialog, CHAN_DIALOG );
		}
	}
}

void Player::HideCoolItem( Event * )
{
	Entity *fx;
	Vector org;
	
	org = origin;
	org.z += 128.0f;
	
	fx = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
	
	fx->setOrigin( org );
	fx->setModel( "fx_coolitem_reverse.tik" );
	fx->animate->RandomAnimate( "idle" );
	fx->PostEvent( EV_Remove, 1.0f );
	
	if ( cool_item )
	{
		Event * event;
		
		cool_item->PostEvent( EV_Hide, 1.0f );
		
		event = new Event( EV_SetOrigin );
		event->AddVector( vec_zero );
		cool_item->PostEvent( event, 1.0f );
		// remove the lens flare on the object
		cool_item->edict->s.renderfx &= ~RF_VIEWLENSFLARE;
	}
}

void Player::StartCoolItemAnim( void )
{
	movecontrol = MOVECONTROL_ABSOLUTE;
	
	if ( cool_item && cool_anim.length() )
	{
		SetAnim( cool_anim, legs );
		// clear out anim till next time
		cool_anim = "";
	}
}

void Player::StopCoolItem( Event * )
{
	if ( cool_item && cool_anim.length() )
	{
		State * newState;
		
		newState = statemap_Torso->FindState( "DO_COOL_ITEM_ANIM" );
		if ( newState )
		{
			currentState_Torso = newState;
			return;
		}
	}
	
	// turn ai back on
	level.ai_on = true;
	
	// turn damage back on
	takedamage = DAMAGE_AIM;
	
	// unfreeze the player
	level.playerfrozen = false;
	
	// turn off cinematic mode
	G_StopCinematic();
	
	cool_item = NULL;
	
	// delete our camera
	if ( cool_camera )
	{
		SetCamera( NULL, 1.0f );
		delete cool_camera;
		cool_camera = NULL;
	}
}

void Player::ReloadTiki( Event *ev )
{
	(void)ev;
}

void Player::SetStat( Event *ev )
{
	int stat_index;
	int stat_value;
	
	stat_index = PlayerStat_NameToNum( ev->GetString( 1 ) );
	
	if ( stat_index < 0 )
	{
		gi.Printf( "Couldn't find player stat %s\n", ev->GetString( 1 ) );
		return;
	}
	
	stat_value = ev->GetInteger( 2 );
	
	client->ps.stats[ stat_index ] = stat_value;
}

//----------------------------------------------------------------
// Name:			setViewMode
// Class:			Player
//
// Description:		Sets the players current view mode
//
// Parameters:		const str &viewModeName					- the name of the view mode to go to
//
// Returns:			None
//----------------------------------------------------------------

void Player::setViewMode( const str &viewModeName )
{
	Sentient::setViewMode( viewModeName );
	client->ps.viewMode = getViewMode();
}

//----------------------------------------------------------------
// Name:			AwardPoints
// Class:			Player
//
// Description:		Gives the player points
//
// Parameters:		int numPoints -- the number of points to give
//
// Returns:			int -- The new total number of points
//----------------------------------------------------------------
int Player::AwardPoints(int numPoints)
{
	points += numPoints;
	
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	if ( !gpm ) return points ;
	
	float maxPoints		= 0.0f ;
	float experience	= 0.0f ;
	
	if ( gpm->hasProperty( "CurrentPlayer", "maxPoints" ) )
	{
		maxPoints  = gpm->getFloatValue( "CurrentPlayer", "maxPoints" );
		experience = 100.0f * (points / maxPoints) ;
		gpm->setFloatValue( "CurrentPlayer", "experience", experience );
		
		if ( experience >= 100.0f )
		{
			float level			= gpm->getFloatValue( "CurrentPlayer", "level" );
			float skillPoints	= gpm->getFloatValue( "CurrentPlayer", "SkillPoints" );
			
			level		+= 1.0 ;
			skillPoints += level ;
			maxPoints	 = level * level * 100.0f ;
			experience	 = 0.0f ;
			
			gpm->setFloatValue( "CurrentPlayer", "level",		level );
			gpm->setFloatValue( "CurrentPlayer", "SkillPoints",	skillPoints );
			gpm->setFloatValue( "CurrentPlayer", "maxPoints",	maxPoints );
			gpm->setFloatValue( "CurrentPlayer", "experience",	experience );
			points = 0 ;
			
			G_EnableWidgetOfPlayer( edict, "level_up", true );
		}
	}
	
	return points;
}

//----------------------------------------------------------------
// Name:			TakePoints
// Class:			Player
//
// Description:		Takes points away (never below 0)
//
// Parameters:		int numPoints -- the number of points to take
//
// Returns:			int -- The new total number of points
//----------------------------------------------------------------
int Player::TakePoints(int numPoints)
{
	points -= numPoints;
	if ( points < 0 )
		points = 0;
	
	return points;
}

//----------------------------------------------------------------
// Name:			GivePointsEvent
// Class:			Player
//
// Description:		Gives the player points (from script)
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::GivePointsEvent( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		AwardPoints(ev->GetInteger( 1 ));
}

//----------------------------------------------------------------
// Name:			SetPointsEvent
// Class:			Player
//
// Description:		Sets the players total number of points
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::SetPointsEvent( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		points = ev->GetInteger( 1 );
}

//--------------------------------------------------------------
// Name:			setDoDamageScreenFlash
// Class:			Player
//
// Description:		Sets whether or not we want to flash the player's screen when he is damaged
//
// Parameters:		Event *ev					- optionally contains a bool specifying on or off
//
// Returns:			None
//--------------------------------------------------------------

void Player::setDoDamageScreenFlash( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		_doDamageScreenFlash = ev->GetBoolean( 1 );
	else
		_doDamageScreenFlash = true;
}

void Player::hudPrint( Event *ev )
{
	hudPrint( ev->GetString( 1 ) );
}

void Player::hudPrint( const str &string )
{
	str command;

	// Build the hud print command to send to the client

	command = "hudprint \"";
	command += string;
	command += "\"\n";

	// Send the HUD print command

	gi.SendServerCommand( edict - g_entities, command.c_str() );
}

void Player::setItemText( int itemIcon, const str &itemText )
{
	CancelEventsOfType( EV_Player_ClearItemText );

	_itemIcon = itemIcon;
	_itemText = itemText;

	PostEvent( EV_Player_ClearItemText, 2.0f );
}

void Player::clearItemText( void )
{
	_itemIcon = 0;
	_itemText = "";

	CancelEventsOfType( EV_Player_ClearItemText );
}

void Player::clearItemText( Event * )
{
	clearItemText();
}

void Player::cinematicStarted( void )
{

	// Turn off any viewmodes

	setViewMode( "normal" );

	// Kill the zoom if any

	Weapon *weapon = GetActiveWeapon( WEAPON_DUAL );

	if ( weapon )
	{
		weapon->ProcessEvent( "endZoom" );

		// Force the weapon to idle

		weapon->ForceIdle();
	}
}

void Player::cinematicStopped( void )
{
	Weapon *weapon;
	Equipment *equipment;

	weapon = GetActiveWeapon( WEAPON_DUAL );

	if ( weapon && weapon->isSubclassOf( Equipment ) )
	{
		equipment = (Equipment *)weapon;

		equipment->updateMode();
	}

	// Force the player's state back to idle

	SetAnim( "stand_idle", legs, true );
	SetAnim( "stand_idle", torso, true );
	LoadStateTable();
}

void Player::addHud( Event *ev )
{
	addHud( ev->GetString( 1 ) );
}

void Player::addHud( const str &hudName )
{
	if ( !_hudList.ObjectInList( hudName ) )
	{
		addHudToClient( hudName );

		_hudList.AddObject( hudName );
	}
}

void Player::removeHud( Event *ev )
{
	removeHud( ev->GetString( 1 ) );
}

void Player::removeHud( const str &hudName )
{
	if ( _hudList.ObjectInList( hudName ) )
	{
		removeHudFromClient( hudName );

		_hudList.RemoveObject( hudName );
	}
}

bool Player::needToSendAllHudsToClient( void )
{
	if ( _needToSendHuds && _started )
		return true;
	else
		return false;
}

void Player::sendAllHudsToClient( void )
{
	int i;
	str commandString;
	str hudName;

	if ( _needToSendHuds )
	{
		for( i = 1 ; i <= _hudList.NumObjects() ; i++ )
		{
			hudName = _hudList.ObjectAt( i );

			addHudToClient( hudName );
		}
	}

	_needToSendHuds = false;
}

void Player::clearAllHuds( void )
{
	int i;
	str commandString;
	str hudName;

	for( i = 1 ; i <= _hudList.NumObjects() ; i++ )
	{
		hudName = _hudList.ObjectAt( i );

		removeHudFromClient( hudName );
	}

	_hudList.ClearObjectList();
}

void Player::addHudToClient( const str &hudName )
{
	str commandString;

	commandString = "stufftext \"ui_addhud ";
	commandString += hudName;
	commandString += "\"\n";

	gi.SendServerCommand( entnum, commandString.c_str() );
}

void Player::removeHudFromClient( const str &hudName )
{
	str commandString;

	commandString = "stufftext \"ui_removehud ";
	commandString += hudName;
	commandString += "\"\n";

	gi.SendServerCommand( entnum, commandString.c_str() );
}

void Player::clearTempAttachments( void )
{
	int i;
	Entity *child;

	if ( bind_info )
	{
		for( i = 0; i < MAX_MODEL_CHILDREN ; i++ )
		{
			if ( bind_info->children[ i ] == ENTITYNUM_NONE )
				continue;

			child = ( Entity * )G_GetEntity( bind_info->children[ i ] );

			if ( child )
			{
				if ( child->isSubclassOf( Projectile ) || child->CancelEventsOfType( EV_Remove ) )
				{
					child->PostEvent( EV_Remove, 0.0f );			
				}
			}
		}
	}
}
