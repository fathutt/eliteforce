/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from weaputils.cpp (Projectile Event definitions, CLASS_DECLARATION and simulation)

#include "_pch_cpp.h"
#include "weaputils.h"
#include "specialfx.h"
#include "sentient.h"
#include "actor.h"
#include "decals.h"
#include "weapon.h"
#include "player.h"
#include <qcommon/gameplaymanager.h>

Event EV_Projectile_Speed
(
	"speed",
	EV_DEFAULT,
	"f",
	"projectileSpeed",
	"set the speed of the projectile"
);
Event EV_Projectile_MinSpeed
(
	"minspeed",
	EV_TIKIONLY,
	"f",
	"minspeed",
	"set the minimum speed of the projectile (this is for charge up weapons)"
);
Event EV_Projectile_ChargeSpeed
(
	"chargespeed",
	EV_TIKIONLY,
	NULL,
	NULL,
	"set the projectile's speed to be determined by the charge time"
);
Event EV_Projectile_Damage
(
	"hitdamage",
	EV_TIKIONLY,
	"f",
	"projectileHitDamage",
	"set the damage a projectile does when it hits something"
);
Event EV_Projectile_Life
(
	"life",
	EV_DEFAULT,
	"f",
	"projectileLife",
	"set the life of the projectile"
);
Event EV_Projectile_MinLife
(
	"minlife",
	EV_TIKIONLY,
	"f",
	"minProjectileLife",
	"set the minimum life of the projectile (this is for charge up weapons)"
);
Event EV_Projectile_ChargeLife
(
	"chargelife",
	EV_TIKIONLY,
	NULL,
	NULL,
	"set the projectile's life to be determined by the charge time"
);
Event EV_Projectile_Knockback
(
	"knockback",
	EV_TIKIONLY,
	"f",
	"projectileKnockback",
	"set the knockback of the projectile when it hits something"
);
Event EV_Projectile_DLight
(
	"dlight",
	EV_TIKIONLY,
	"ffff",
	"color_red color_green color_blue intensity",
	"set the color and intensity of the dynamic light on the projectile"
);
Event EV_Projectile_Avelocity
(
	"avelocity",
	EV_TIKIONLY,
	"SFSFSF",
	"[random|crandom] yaw [random|crandom] pitch [random|crandom] roll",
	"set the angular velocity of the projectile"
);
Event EV_Projectile_MeansOfDeath
(
	"meansofdeath",
	EV_TIKIONLY,
	"s",
	"meansOfDeath",
	"set the meansOfDeath of the projectile"
);
Event EV_Projectile_BeamCommand
(
	"beam",
	EV_TIKIONLY,
	"sSSSSSS",
	"command arg1 arg2 arg3 arg4 arg5 arg6",
	"send a command to the beam of this projectile"
);
Event EV_Projectile_UpdateBeam
(
	"updatebeam",
	EV_CODEONLY,
	NULL,
	NULL,
	"Update the attached beam"
);
Event EV_Projectile_SetQuietExpire
(
	"setquietexpire",
	EV_TIKIONLY,
	NULL,
	NULL,
	"If projectile times out without dying, make it not play explosion tiki"
);
Event EV_Projectile_BounceFactor
(
	"bouncefactor",
	EV_TIKIONLY,
	"f",
	"bounceFactor",
	"set the amount of velocity retained when a projectile bounces"
);
Event EV_Projectile_BounceTouch
(
	"bouncetouch",
	EV_TIKIONLY,
	"s",
	"bouncetype",
	"Make the projectile bounce when it hits a non-damageable solid"
);
Event EV_Projectile_BounceSound
(
	"bouncesound",
	EV_DEFAULT,
	NULL,
	NULL,
	"Set the name of the sound that is played when the projectile bounces"
);
Event EV_Projectile_Explode
(
	"explode",
	EV_DEFAULT,
	NULL,
	NULL,
	"Make the projectile explode"
);
Event EV_Projectile_ImpactMarkShader
(
	"impactmarkshader",
	EV_TIKIONLY,
	"s",
	"shader",
	"Set the impact mark of the shader"
);
Event EV_Projectile_ImpactMarkRadius
(
	"impactmarkradius",
	EV_TIKIONLY,
	"f",
	"radius",
	"Set the radius of the impact mark"
);
Event EV_Projectile_ImpactMarkOrientation
(
	"impactmarkorientation",
	EV_TIKIONLY,
	"f",
	"degrees",
	"Set the orientation of the impact mark"
);
Event EV_Projectile_SetExplosionModel
(
	"explosionmodel",
	EV_TIKIONLY,
	"s",
	"modelname",
	"Set the modelname of the explosion to be spawned"
);
Event EV_Projectile_SetAddVelocity
(
	"addvelocity",
	EV_TIKIONLY,
	"fff",
	"velocity_x velocity_y velocity_z",
	"Set a velocity to be added to the projectile when it is created"
);
Event EV_Projectile_AddOwnerVelocity
(
	"addownervelocity",
	EV_TIKIONLY,
	"b",
	"bool",
	"Set whether or not the owner's velocity is added to the projectile's velocity"
);
Event EV_Projectile_HeatSeek
(
	"heatseek",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Make the projectile heat seek"
);
Event EV_Projectile_Drunk
(
	"drunk",
	EV_TIKIONLY,
	"BF",
	"drunkFlag angleModifier",
	"Make the projectile drunk"
);
Event EV_Projectile_SetCanHitOwner
(
	"canhitowner",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Make the projectile be able to hit its owner"
);
Event EV_Projectile_ClearOwner
(
	"clearowner",
	EV_CODEONLY,
	NULL,
	NULL,
	"Make the projectile be able to hit its owner now"
);
Event EV_Projectile_RemoveWhenStopped
(
	"removewhenstopped",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Make the projectile get removed when it stops"
);
Event EV_Projectile_SetOwnerControl
(
	"ownercontrol",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Make the projectile's angles controlled by the player"
);
Event EV_Projectile_SetOwnerControlLaser
(
	"ownerControlLaser",
	EV_TIKIONLY,
	"B",
	"bool",
	"Make's the projectile's angles controlled by the player (laser method)"
);
Event EV_Projectile_SetControlTurnSpeed
(
	"controlTurnSpeed",
	EV_TIKIONLY,
	"f",
	"controlTurnSpeed",
	"Sets the max turn speed of a controlled projectile"
);
Event EV_Projectile_StickOnTouch
(
	"stickontouch",
	EV_TIKIONLY,
	"B",
	"stick_on_touch",
	"sets whether or not the projectile sticks on contact" 
);
Event EV_Projectile_TriggerDetonate
(
	"triggerdetonate",
	EV_TIKIONLY,
	"B",
	"bool",
	"Make the projectile explode when triggered."
);
Event EV_Projectile_AngleThink
(
	"anglethink",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Make the projectile update it's angles in flight"
);
Event EV_Projectile_ScaleByCharge
(
	"scaleByCharge",
	EV_TIKIONLY,
	"ff",
	"minScale maxScale",
	"Makes the projectile size scaled by the charge."
);
Event EV_Projectile_ScaleExplosion
(
	"scaleExplosion",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Make the explosion scale with the projectile."
);

Event EV_Projectile_NotifyActors
(
	"notifyactors",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Notify's active actors when close"
);
Event EV_Projectile_NotShootable
(
	"proj_NotShootable",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Specifies that this projectile is not shootable and can't hit shootable only stuff."
);
Event EV_Projectile_HitsProjectiles
(
	"proj_HitsProjectiles",
	EV_TIKIONLY,
	"b",
	"hitsProjectilesBool",
	"Specifies whether or not this projectile will hit other projectiles."
);
Event EV_Projectile_MinOnGroundTime
(
	"minOnGroundTime",
	EV_TIKIONLY,
	"f",
	"minOnGroundTime",
	"Specifies how long the projectile has to stay on the ground until it changes it's animation."
);

CLASS_DECLARATION( Entity, Projectile, NULL )
{
	{ &EV_Touch,								&Projectile::Touch						},
	{ &EV_Projectile_Speed,						&Projectile::SetSpeed					},
	{ &EV_Projectile_MinSpeed,					&Projectile::SetMinSpeed					},
	{ &EV_Projectile_ChargeSpeed,				&Projectile::SetChargeSpeed				},
	{ &EV_Projectile_Damage,					&Projectile::SetDamage					},
	{ &EV_Projectile_Life,						&Projectile::SetLife						},
	{ &EV_Projectile_MinLife,					&Projectile::SetMinLife					},
	{ &EV_Projectile_ChargeLife,				&Projectile::SetChargeLife				},
	{ &EV_Projectile_Knockback,					&Projectile::SetKnockback				},
	{ &EV_Projectile_DLight,					&Projectile::SetDLight					},
	{ &EV_Projectile_Avelocity,					&Projectile::SetAvelocity				},
	{ &EV_Projectile_MeansOfDeath,				&Projectile::SetMeansOfDeath				},
	{ &EV_Projectile_SetQuietExpire,			&Projectile::SetQuietExpire				},
	{ &EV_Projectile_BounceFactor,				&Projectile::SetBounceFactor				},
	{ &EV_Projectile_BounceTouch,				&Projectile::SetBounceTouch				},
	{ &EV_Projectile_BounceSound,				&Projectile::SetBounceSound				},
	{ &EV_Projectile_BeamCommand,				&Projectile::BeamCommand					},
	{ &EV_Projectile_UpdateBeam,				&Projectile::UpdateBeam					},
	{ &EV_Projectile_Explode,					&Projectile::Explode						},
	{ &EV_Projectile_ImpactMarkShader,			&Projectile::SetImpactMarkShader			},
	{ &EV_Projectile_ImpactMarkRadius,			&Projectile::SetImpactMarkRadius			},
	{ &EV_Projectile_ImpactMarkOrientation,		&Projectile::SetImpactMarkOrientation	},
	{ &EV_Projectile_SetExplosionModel,			&Projectile::SetExplosionModel			},
	{ &EV_Projectile_SetAddVelocity,			&Projectile::SetAddVelocity				},
	{ &EV_Projectile_AddOwnerVelocity,			&Projectile::AddOwnerVelocity			},
	{ &EV_Projectile_HeatSeek,					&Projectile::HeatSeek					},
	{ &EV_Projectile_Drunk,						&Projectile::Drunk						},
	{ &EV_Projectile_SetCanHitOwner,			&Projectile::SetCanHitOwner				},
	{ &EV_Projectile_ClearOwner,				&Projectile::ClearOwner					},
	{ &EV_Projectile_RemoveWhenStopped,			&Projectile::RemoveWhenStopped			},
	{ &EV_Killed,								&Projectile::destroyed					},
	{ &EV_Stop,									&Projectile::Stopped						},
	{ &EV_Projectile_SetOwnerControl,			&Projectile::SetOwnerControl				},
	{ &EV_Projectile_SetOwnerControlLaser,		&Projectile::setOwnerControlLaser		},
	{ &EV_Projectile_SetControlTurnSpeed,		&Projectile::setControlTurnSpeed			},
	{ &EV_Projectile_StickOnTouch,				&Projectile::StickOnTouch				},
	{ &EV_Projectile_TriggerDetonate,			&Projectile::TriggerDetonate				},
	{ &EV_Projectile_AngleThink,				&Projectile::AngleThink					},
	{ &EV_Projectile_ScaleByCharge,				&Projectile::setScaleByCharge			},
	{ &EV_Projectile_ScaleExplosion,			&Projectile::setScaleExplosion			},
	{ &EV_Projectile_NotifyActors,				&Projectile::setNotifyActors				},
	{ &EV_Projectile_NotShootable,				&Projectile::setNotShootable				},
	{ &EV_Projectile_HitsProjectiles,			&Projectile::setHitsProjectiles			},
	{ &EV_Projectile_MinOnGroundTime,			&Projectile::setMinOnGroundTime			},
	{ NULL, NULL }
};

//--------------------------------------------------------------
// Name:		Projectile()
// Class:		Projectile
//
// Description:	Constructor
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
Projectile::Projectile()
{
	animate = new Animate( this );
	
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	
	m_beam						= NULL;
	speed						= 0;
	minspeed					= 0;
	bouncefactor				= 0;
	damage						= 0;
	life						= 5;
	knockback					= 0;
	dlight_radius				= 0;
	dlight_color				= Vector( 1.0f, 1.0f, 1.0f );
	avelocity					= Vector( 0.0f, 0.0f, 0.0f );
	mins						= Vector( -1.0f, -1.0f, -1.0f );
	maxs						= Vector( 1.0f, 1.0f, 1.0f );
	meansofdeath				= (meansOfDeath_t )0;
	projFlags					= 0;
	gravity						= 0;
	impactmarkradius			= 10;
	charge_fraction				= 1.0f;
	target						= NULL;
	addownervelocity			= true;
	drunk						= false;
	can_hit_owner				= false;
	remove_when_stopped			= false;
	stick_on_touch				= false;
	takedamage					= DAMAGE_NO;
	ownercontrol				= false;
	_ownerControlLaser			= false;
	_ownerControlUsed			= false;
	_controlTurnSpeed			= 20.0f;
	firstTimeOwnerControl		= true;
	triggerdetonate				= false;
	drunkAngleModifier			= 1.0;
	_notifyActors				= false;
	
	_scaleByCharge = false;
	_scaleExplosion = false;
	
	_minScaleFromCharge = 1.0f;
	_maxScaleFromCharge = 1.0f;
	
	// make this shootable but non-solid on the client
	setContents( CONTENTS_SHOOTABLE_ONLY );
	setFullTrace( true );
	//
	// touch triggers by default
	//
	flags |= FL_TOUCH_TRIGGERS;
	
	startTime = level.time;

	_notShootable = false;
	_hitsProjectiles = true;

	_minOnGroundTime = 0.0f;
	_onGround = false;
	_startOnGroundTime = 0.0f;

	minlife = 0.0f;

	_heatSeek = false;

	_damagedSomething = false;
}

//--------------------------------------------------------------
// Name:		~Projectile()
// Class:		Projectile
//
// Description:	Destructor
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
Projectile::~Projectile()
{
	detach();
}

float Projectile::ResolveMinimumDistance( Entity *potential_target, float currmin )
{
	float		currdist;
	float		dot;
	Vector	angle;
	Vector	delta;
	Vector	norm;
	float		sine = 0.4f;
	
	delta = potential_target->centroid - this->origin;
	
	norm = delta;
	norm.normalize();
	
	// Test if the target is in front of the missile
	dot = norm * orientation[ 0 ];
	if ( dot < 0.0f )
	{
		return currmin;
	}
	
	// Test if we're within the rocket's viewcone (45 degree cone)
	dot = norm * orientation[ 1 ];
	if ( fabs( dot ) > sine )
	{
		return currmin;
	}
	
	dot = norm * orientation[ 2 ];
	if ( fabs( dot ) > sine )
	{
		return currmin;
	}
	
	currdist = delta.length();
	if ( currdist < currmin )
	{
		currmin = currdist;
		target = potential_target;
	}
	
	return currmin;
}

float Projectile::AdjustAngle( float maxadjust, float currangle, float targetangle )
{
	float dangle;
	float magangle;
	
	dangle = currangle - targetangle;
	
	if ( dangle )
	{
		magangle = ( float )fabs( dangle );
		
		while( magangle >= 360.0f )
		{
			magangle -= 360.0f;
		}
		
		if ( magangle < maxadjust )
		{
			currangle = targetangle;
		}
		else
		{
			if ( magangle > 180.0f  )
			{
				maxadjust = -maxadjust;
			}
			if ( dangle > 0 )
			{
				maxadjust = -maxadjust;
			}
			currangle += maxadjust;
		}
	}
	
	while( currangle >= 360.0f )
	{
		currangle -= 360.0f;
	}
	
	while( currangle < 0.0f )
	{
		currangle += 360.0f;
	}
	
	return currangle;
}

void Projectile::Drunk( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		drunk = ev->GetBoolean( 1 );
	else
		drunk = true;

	if ( ev->NumArgs() > 1 )
		drunkAngleModifier = ev->GetFloat( 2 );
	
	if ( drunk )
	{
		turnThinkOn();
	}
}

void Projectile::TriggerDetonate( Event *ev )
{
	if( ev->NumArgs() > 0 )
		triggerdetonate = ev->GetBoolean(1);
	else
		triggerdetonate = true;
	
	if ( triggerdetonate )
	{
		turnThinkOn();
	}
}

void Projectile::SetOwnerControl( Event *ev )
{
	ownercontrol = ev->GetBoolean( 1 );
	
	if ( ownercontrol )
	{
		turnThinkOn();
	}
}

void Projectile::setOwnerControlLaser( Event *ev )
{
	if ( ev->NumArgs() > 0 )
	{
		_ownerControlLaser = ev->GetBoolean( 1 );
	}
	else
	{
		_ownerControlLaser = true;
	}
}

void Projectile::setControlTurnSpeed( Event *ev )
{
	_controlTurnSpeed = ev->GetFloat( 1 );
}

void Projectile::HeatSeek( Event * )
{
	float		mindist;
	Entity	*ent;
	trace_t  trace;
	Vector	delta;
	Vector	v;
	int      n;
	int      i;

	_heatSeek = true;
	
	if ( ( !target ) || ( target == world ) )
	{
		mindist = 8192.0f;
		
		n = SentientList.NumObjects();
		for( i = 1; i <= n; i++ )
		{
			ent = SentientList.ObjectAt( i );
			if ( ent->entnum == owner )
			{
				continue;
			}
			
			if ( ( ( ent->takedamage != DAMAGE_AIM ) || ( ent->health <= 0.0f ) ) && !( edict->svflags & SVF_MONSTER ) )
			{
				continue;
			}
			
			trace = G_Trace( this->origin, vec_zero, vec_zero, ent->centroid, this, MASK_SHOT, false, "DrunkMissile::HeatSeek" );
			if ( ( trace.fraction != 1.0f ) && ( trace.ent != ent->edict ) )
			{
				continue;
			}
			
			mindist = ResolveMinimumDistance( ent, mindist );
		}
	}
	else
	{
		float angspeed;
		
		delta = target->centroid - this->origin;
		v = delta.toAngles();
		
		angspeed = 5.0f;
		angles.x = AdjustAngle( angspeed, angles.x, v.x );
		angles.y = AdjustAngle( angspeed, angles.y, v.y );
		angles.z = AdjustAngle( angspeed, angles.z, v.z );

		setAngles( angles );
		velocity = Vector( orientation[ 0 ] ) * speed;
	}
	PostEvent( EV_Projectile_HeatSeek, 0.1f );
	//turnThinkOn();
}

void Projectile::AngleThink( Event * )
{
	turnThinkOn();
}

void Projectile::NotifyActors()
{
	Actor *act;
	Vector selfToActor;
	float distanceToActor;
	Event *projCloseEvent;
   //First loop through the awake list
	for( int i = 1; i <= ActiveList.NumObjects(); i++ )
		{
		act = ActiveList.ObjectAt( i );
		selfToActor = act->origin - origin;
		distanceToActor = selfToActor.length();
		if ( distanceToActor < 192 )
			{
			projCloseEvent = new Event(EV_Actor_ProjectileClose);
			projCloseEvent->AddEntity( G_GetEntity(owner) );
			act->ProcessEvent(projCloseEvent);
			}
		}

}

void Projectile::Think( void )
{
	Vector end;
	Vector f, r, u;
	Vector delta;
	Entity *own;
	Player *player;


	if ( _notifyActors )
	{
		NotifyActors();
	}
	
	if ( drunk )
	{
		angles += Vector( G_CRandom( drunkAngleModifier ), G_CRandom( drunkAngleModifier ), 0.0f );
		velocity = Vector( orientation[ 0 ] ) * speed;
	}

	if ( !_onGround )
	{
		setAngles( velocity.toAngles() );
	}

	// Determine if the projectile is on the ground (if needed)

	if ( ( _minOnGroundTime > 0.0f ) && !_onGround )
	{
		trace_t trace = G_Trace( origin, vec_zero, vec_zero, origin - Vector( 0, 0, maxs[2] - mins[2] ) , this, MASK_PROJECTILE, false, "Projectile::Think" );
			
		if ( trace.ent && trace.ent->entity && trace.ent->entity == world )
		{
			// Projectile is on the ground

			if ( _startOnGroundTime == 0.0f )
			{
				_startOnGroundTime = level.time;
			}

			if ( _startOnGroundTime + _minOnGroundTime < level.time )
			{
				_onGround = true;

				if ( animate && animate->HasAnim( "onground" ) )
				{
					animate->RandomAnimate( "onground" );
				}

				velocity = vec_zero;
			}
		}
		else
		{
			_startOnGroundTime = 0.0f;
		}
	}
	
	if ( this->owner != ENTITYNUM_NONE )
	{
		own = G_GetEntity(owner);
		if ( own && own->isSubclassOf( Player ) )
		{
			player = (Player *)own;
			
			if ( ownercontrol )
			{
				if ( firstTimeOwnerControl && !_ownerControlLaser )
				{
					setAngles( player->GetVAngles() );
					prevPlayerAngles = player->GetVAngles();
					firstTimeOwnerControl = false;
					//towcam = new Camera;
					//towcam->setOrigin( origin );
					//towcam->setAngles( player->GetVAngles() );
					//towcam->FollowEntity((Entity *)this, 25.0, MASK_SOLID, (Entity *)this);
					//player->SetCamera(towcam, 0);
				}
				else
				{
					if ( _ownerControlLaser )
					{
						Vector pos;
						Vector dir;
						Vector forward;
						Weapon *weapon;
						Vector goalAngles;
						
						weapon = player->GetActiveWeapon( WEAPON_DUAL );
						
						if ( weapon && weapon->getControllingProjectile() )
						{
							if ( !_ownerControlUsed )
							{
								_ownerControlUsed = true;

								if ( animate && animate->HasAnim( "controlled" ) )
								{
									animate->RandomAnimate( "controlled" );
								}
							}

							weapon->GetMuzzlePosition( &pos, &forward, NULL, NULL );
							
							trace_t trace = G_Trace( pos, vec_zero, vec_zero, pos + 2000 * forward, NULL, MASK_SOLID, false, "Projectile::Think" );
							
							dir = trace.endpos - origin;
							goalAngles = dir.toAngles();
							
							delta = goalAngles - angles;
							
							delta.EulerNormalize();

							// Don't let the projectile try to turn all of the way around

							if ( ( delta[ YAW ]   < -135.0f ) || ( delta[ YAW ]   > 135.0f ) ||
								 ( delta[ PITCH ] < -135.0f ) || ( delta[ PITCH ] > 135.0f ) )
							{
								delta[ YAW ] = 0.0f;
								delta[ PITCH ] = 0.0f;
							}

							delta.EulerNormalize();

							if ( delta[ YAW ] < -_controlTurnSpeed )
								delta[ YAW ] = -_controlTurnSpeed;
							if ( delta[ YAW ] > _controlTurnSpeed )
								delta[ YAW ] = _controlTurnSpeed;
							if ( delta[ PITCH ] < -_controlTurnSpeed )
								delta[ PITCH ] = -_controlTurnSpeed;
							if ( delta[ PITCH ] > _controlTurnSpeed )
								delta[ PITCH ] = _controlTurnSpeed;
							
							setAngles( angles + delta );
						}
					}
					else
					{
						delta = (player->GetVAngles() - prevPlayerAngles);
						prevPlayerAngles = player->GetVAngles();
						
						if ( player->isButtonDown( BUTTON_ATTACKRIGHT ) )
						{
							setAngles( angles + delta );
						}
					}
				}
				AngleVectorsLeft( angles, f, r, u );
				orientation[0][0] = f.x; orientation[0][1] = f.y; orientation[0][2] = f.z;
				orientation[1][0] = r.x; orientation[1][1] = r.y; orientation[1][2] = r.z;
				orientation[2][0] = u.x; orientation[2][1] = u.y; orientation[2][2] = u.z;
			}
			
			if ( triggerdetonate )
			{
				if ( ( player->getHealth() <= 0.0f ) || ( player->deadflag != DEAD_NO ) )
				{
					PostEvent( EV_Remove, 0.0f );
				}
				else if ( player->GetProjDetonate() )
				{
					Event *newEvent = new Event( EV_Player_Weapon );
					newEvent->AddString( "dual" );
					newEvent->AddString( "nextSwitchTime" );
					newEvent->AddFloat( 0.0f );
					player->ProcessEvent( newEvent );

					if ( level.time > startTime + minlife )
						ProcessEvent( EV_Projectile_Explode );
					else
						PostEvent( EV_Projectile_Explode, startTime + minlife - level.time );
				}
				
			}
		}
	}
	else
		setAngles( angles );
	
	if ( ownercontrol )
	{
		velocity = Vector( orientation[ 0 ] ) * speed;
	}
}

void Projectile::AddOwnerVelocity( Event *ev )
{
	addownervelocity = ev->GetBoolean( 1 );
}

void Projectile::SetAddVelocity( Event *ev )
{
	addvelocity.x = ev->GetFloat( 1 );
	addvelocity.y = ev->GetFloat( 2 );
	addvelocity.z = ev->GetFloat( 3 );
}

void Projectile::SetExplosionModel( Event *ev )
{
	explosionmodel = ev->GetString( 1 );

	CacheResource( explosionmodel, this );
}

void Projectile::SetImpactMarkShader( Event *ev )
{
	impactmarkshader = ev->GetString( 1 );
}

void Projectile::SetImpactMarkRadius( Event *ev )
{
	impactmarkradius = ev->GetFloat( 1 );
}

void Projectile::SetImpactMarkOrientation( Event *ev )
{
	impactmarkorientation = ev->GetString( 1 );
}

void Projectile::Explode( Event *ev )
{
	Entity *owner;
	Entity *ignoreEnt=NULL;
	
	if ( ev->NumArgs() == 1 )
		ignoreEnt = ev->GetEntity( 1 );
	
	// Get the owner of this projectile
	owner = G_GetEntity( this->owner );
	
	// If the owner's not here, make the world the owner
	if ( !owner )
		owner = world;

	takedamage = DAMAGE_NO;
	
	if (! ((level.time - startTime >= life-FRAMETIME) && (projFlags & P_QUIET_EXPIRE)) ) // if projectile didn't expire by timeout
	{											// or isn't set to quiet_expire (FRAMETIME required due to float roundoff errors)
		// Spawn an explosion model
		if ( explosionmodel.length() )
		{
			// Move the projectile back off the surface a bit so we can see
			// explosion effects.
			Vector dir, v;
			float scale;
			
			v = velocity;
			v.normalize();
			dir = v;
			//v = origin - ( v * 36 );
			
			if ( _scaleExplosion )
				scale = edict->s.scale;
			else
				scale = 1.0f;
			
			//ExplosionAttack( v, owner, explosionModleToUse, dir, ignoreEnt, scale );
			ExplosionAttack( centroid, owner, explosionmodel, dir, ignoreEnt, scale );
		}
	}
	
	CancelEventsOfType( EV_Projectile_UpdateBeam );
	
	// Kill the beam
	if ( m_beam )
	{
		m_beam->ProcessEvent( EV_Remove );
		m_beam = NULL;
	}
	
	// Remove the projectile
	
	PostEvent( EV_Remove, 0.0f );
}

//----------------------------------------------------------------
// Name:			SetQuietExpire
// Class:			Projectile
//
// Description:		sets projectile to not spawn explosionmodel if it times out
//
// Parameters:		None
//
// Returns:			void
//----------------------------------------------------------------
void Projectile::SetQuietExpire( Event * )
{
	projFlags |= P_QUIET_EXPIRE; // set projectile to not spawn explosionmodel if it times out
}

void Projectile::SetBounceFactor( Event *ev )
{
	bouncefactor = ev->GetFloat(1);
}

void Projectile::SetBounceTouch( Event *ev )
{
	// if arg1 is "all", make projectile bounce off *everything*
	if (ev->NumArgs() > 0)
	{
		str t = ev->GetString( 1 );
		// add more tests here if we want them (for p_bounce_actor, p_bounce_player, etc)
		if (!t.icmp("all"))
		{
			projFlags |= P_BOUNCE_ALL;
		}
	} // "bouncetouch all" should fall through and set P_BOUNCE_TOUCH and movetype anyway
	
	projFlags |= P_BOUNCE_TOUCH;   
	setMoveType( MOVETYPE_BOUNCE );
}

void Projectile::BeamCommand( Event *ev )
{
	int i;
	
	if ( !m_beam )
	{
		m_beam = new FuncBeam;
		
		m_beam->setOrigin( this->origin );
		m_beam->Ghost( NULL );
	}
	
	Event *beamev = new Event( ev->GetToken( 1 ) );
	
	for( i=2; i<=ev->NumArgs(); i++ )
	{
		beamev->AddToken( ev->GetToken( i ) );
	}
	
	m_beam->ProcessEvent( beamev );
	PostEvent( EV_Projectile_UpdateBeam, level.frametime );
}

void Projectile::UpdateBeam( Event * )
{
	if ( m_beam )
	{
		m_beam->setOrigin( this->origin );
		PostEvent( EV_Projectile_UpdateBeam, level.frametime );
	}
}

void Projectile::SetBounceSound( Event *ev )
{
	bouncesound = ev->GetString( 1 );
}

void Projectile::SetChargeLife( Event * )
{
	projFlags   |= P_CHARGE_LIFE;
}

void Projectile::SetMinLife( Event *ev )
{
	minlife  = ev->GetFloat( 1 );
	projFlags   |= P_CHARGE_LIFE;
}

void Projectile::SetLife( Event *ev )
{
	life = ev->GetFloat( 1 );
}

void Projectile::SetSpeed( Event *ev )
{
	speed = ev->GetFloat( 1 );
}

void Projectile::SetMinSpeed( Event *ev )
{
	minspeed = ev->GetFloat( 1 );
	projFlags   |= P_CHARGE_SPEED;
}

void Projectile::SetChargeSpeed( Event * )
{
	projFlags   |= P_CHARGE_SPEED;
}

void Projectile::SetAvelocity( Event *ev )
{
	int i=1;
	int j=0;
	str vel;
	
	if ( ev->NumArgs() < 3 )
	{
		warning( "ClientGameCommandManager::SetAngularVelocity", "Expecting at least 3 args for command randvel" );
	}
	
	while ( j < 3 )
	{
		vel = ev->GetString( i++ );
		if ( vel == "crandom" )
		{
			avelocity[j++] = ev->GetFloat( i++ ) * crandom();
		}
		else if ( vel == "random" )
		{
			avelocity[j++] = ev->GetFloat( i++ ) * random();
		}
		else
		{
			avelocity[j++] = Q_atof( vel.c_str() );
		}
	}
}

void Projectile::SetDamage( Event *ev )
{
	damage = ev->GetFloat( 1 );
}

void Projectile::SetKnockback( Event *ev )
{
	knockback = ev->GetFloat( 1 );
}

void Projectile::SetDLight( Event *ev )
{
	dlight_color[0] = ev->GetFloat( 1 );
	dlight_color[1] = ev->GetFloat( 2 );
	dlight_color[2] = ev->GetFloat( 3 );
	dlight_radius   = ev->GetFloat( 4 );
}

void Projectile::SetMeansOfDeath( Event *ev )
{
	meansofdeath = (meansOfDeath_t )MOD_NameToNum( ev->GetString( 1 ) );
}

void Projectile::DoDecal( void )
{
	if ( impactmarkshader.length() )
	{
		Decal *decal = new Decal;
		decal->setShader( impactmarkshader );
		decal->setOrigin( level.impact_trace.endpos );
		decal->setDirection( level.impact_trace.plane.normal );
		decal->setOrientation( impactmarkorientation );
		decal->setRadius( impactmarkradius );
	}
}

void Projectile::Touch( Event *ev )
{
	// Other is what got hit
	Entity   *other = ev->GetEntity( 1 );
	assert( other );
	
	// *really* bouncy projectile
	if ( projFlags & P_BOUNCE_ALL )
	{
		if (bouncefactor)
			velocity *= bouncefactor;
		return;
	}
	
	// Don't touch teleporters
	if ( other->isSubclassOf( Teleporter ) )
	{
		return;
	}
	
	// Can't hit yourself with a projectile
	if ( other->entnum == edict->ownerNum )
	{
		return;
	}

	// Remove it if we hit the sky
	if ( HitSky() )
	{
		PostEvent( EV_Remove, 0.0f );
		return;
	}

	if ( can_hit_owner )
	{
		ProcessEvent( EV_Projectile_ClearOwner );
	}
	
	// Bouncy Projectile
	if ( ( projFlags & P_BOUNCE_TOUCH ) && !other->takedamage )
		//( !other->takedamage || other->health <= 0 ) )
	{
		Actor *act = (Actor *)other;

		if ( other->isSubclassOf(Actor) )
			{
			if ( act->GetActorFlag( ACTOR_FLAG_BOUNCE_OFF ) && (act->Immune( meansofdeath ) || act->takedamage == DAMAGE_NO ))
				{
				// Remove the owner so it can be hit after the bounce
				//this->owner     = ENTITYNUM_NONE;
				//edict->ownerNum = ENTITYNUM_NONE;
				edict->ownerNum = other->entnum;
				if ( bouncesound.length() )
					Sound( bouncesound, CHAN_BODY );
				
				//Bounce The Projectile
				velocity *= act->bounce_off_velocity;

				// Tell the actor something just bounced off of it
				
				Event *event = new Event( EV_Actor_BounceOff );
				event->AddVector( origin );
				act->PostEvent( event, 0.0f );
				return;
				}
			}

		if (bouncefactor)
			velocity *= bouncefactor;

		// Play a bouncy sound
		if ( !_onGround && bouncesound.length() )
		{
			Sound( bouncesound, CHAN_BODY );
		}
		BroadcastSound();
		return;
	}
	
	if ( stick_on_touch && other->projectilesCanStickToMe )
	{
		turnThinkOff();
		Vector forward;
		angles.AngleVectors(&forward);	   
		forward.normalize();
		
		Vector endOfTrace = ( forward * 1000.0f ) + origin;
		if ( other->entnum == ENTITYNUM_WORLD )
		{
			if ( animate && animate->HasAnim( "stuck" ) )
			{
				animate->RandomAnimate( "stuck" );
			}

			trace_t trace = G_Trace( origin, vec_zero, vec_zero, endOfTrace, NULL, MASK_PROJECTILE, false, "ProjectileTouch" );
			
			if( trace.ent && trace.ent->entity && trace.ent->entity == world )
			{
				origin.x = trace.endpos[0];
				origin.y = trace.endpos[1];
				origin.z = trace.endpos[2];
				setOrigin(origin);
			}
			
			setMoveType( MOVETYPE_NONE );
			
			CancelEventsOfType( EV_Projectile_AngleThink );
			velocity = Vector(0, 0, 0);
			return;
		}
		else
		{
			if ( animate && animate->HasAnim( "stuck_body" ) )
			{
				animate->RandomAnimate( "stuck_body" );
			}

			const trace_t trace = G_FullTrace( origin, vec_zero, vec_zero, endOfTrace, this, MASK_PROJECTILE, false, "ProjectileTouch" );
			
			if( trace.ent && trace.ent->entity )
			{
				const Vector targetDimensions( Vector( trace.ent->maxs ) - Vector( trace.ent->mins ) );
				
				const Vector translation( 
					( G_Random( 0.24f ) - 0.12f ) * targetDimensions.x, // Lots of magic numbers that generally makes the  
					( G_Random( 0.24f ) - 0.12f ) * targetDimensions.y, // projectile stick in the target's torso
					( G_Random( 0.12f ) + 0.12f ) * targetDimensions.z
					); 
				
				const float yawOffset = angles.yaw() - trace.ent->entity->angles.yaw();
				const float pitchOffset = angles.pitch() - trace.ent->entity->angles.pitch();
				const Vector rotation( pitchOffset, yawOffset, 0 );
				
				if ( !attach( trace.ent->entity->entnum, -1, false, translation, rotation ) )
				{
					PostEvent( EV_Remove, 0.0f );
					
				}
			}
			
			setMoveType( MOVETYPE_NONE );
			CancelEventsOfType( EV_Projectile_AngleThink );
			velocity = Vector(0, 0, 0);
		}
	}
	else
	{
		// See if we should bounce off object
		if ( other->isSubclassOf( Actor ) )
		{
			Actor *act = (Actor *)other;
			
			if ( act->GetActorFlag( ACTOR_FLAG_BOUNCE_OFF ) && (act->Immune( meansofdeath ) || act->takedamage == DAMAGE_NO ))
			{
				// Remove the owner so it can be hit after the bounce
				//this->owner     = ENTITYNUM_NONE;
				//edict->ownerNum = ENTITYNUM_NONE;
				edict->ownerNum = other->entnum;
				if ( bouncesound.length() )
					Sound( bouncesound, CHAN_BODY );
				
				//Bounce The Projectile
				velocity *= act->bounce_off_velocity;

				// Tell the actor something just bounced off of it
				
				Event *event = new Event( EV_Actor_BounceOff );
				event->AddVector( origin );
				act->PostEvent( event, 0.0f );
				return;
			}
		}		

		// Remove the projectile
		PostEvent( EV_Remove, 0.0f );
		// Call the explosion event
		Event *explEv;
		explEv = new Event( EV_Projectile_Explode );
		explEv->AddEntity( other );
		ProcessEvent( explEv );
	}
	
	
	// Make the projectile not solid
	setSolidType( SOLID_NOT );
	setMoveType( MOVETYPE_NONE );
	//hideModel();
	
	// Do a decal
	DoDecal();
	
	// Get the owner of this projectile
	Entity   *myOwner = G_GetEntity( owner );
	
	// If the owner's not here, make the world the owner
	if ( !myOwner )
		myOwner = world;
	
	
	str realname = GetRandomAlias( "impact_world" );
	if ( other->isSubclassOf( Sentient ) )
		realname = GetRandomAlias( "impact_flesh" );
	
	if ( realname.length() > 1 )
		Sound( realname, CHAN_VOICE );
	
	
	// 
	// Override damage if we're using the GameplayManager system
	//
	
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	if ( gpm->hasObject(getArchetype()) )
	{
		str attacktype = "";
		if ( myOwner->isSubclassOf( Player ) )
		{
			Player *player = (Player*)myOwner;
			attacktype = player->getAttackType();
		}
		GameplayFormulaData fd(myOwner, 0, this, attacktype);
		if ( gpm->hasFormula("OffensiveDamage") )
			damage = GameplayManager::getTheGameplayManager()->calculate("OffensiveDamage", fd);
		if ( gpm->hasFormula("Knockback") )
			knockback = GameplayManager::getTheGameplayManager()->calculate("Knockback", fd);
	}
	
	
	// Damage the thing that got hit
	if (other->takedamage)
	{
		if ( myOwner && myOwner->isSubclassOf( Player ) )
		{
			Player *player = (Player *)myOwner;
			
			damage = player->getDamageDone( damage, meansofdeath, false );
		}

		other->Damage( this,
			myOwner,
			damage,
			origin,
			velocity,
			level.impact_trace.plane.normal,
			knockback,
			0,
			meansofdeath,
			level.impact_trace.intersect.surface,
			level.impact_trace.intersect.bone
			);
	}
	
	BroadcastSound();
}

void Projectile::SetCanHitOwner( Event * )
{
	can_hit_owner = true;
}

void Projectile::ClearOwner( Event * )
{
	//this->owner     = ENTITYNUM_NONE;
	edict->ownerNum = ENTITYNUM_NONE;
}

void Projectile::RemoveWhenStopped( Event * )
{
	remove_when_stopped = true;
}

void Projectile::StickOnTouch( Event *ev )
{
	if(ev->NumArgs() > 0 )
		stick_on_touch = ev->GetBoolean(1);
	else
		stick_on_touch = true;
}

void Projectile::Stopped( Event * )
{
	if ( remove_when_stopped )
		PostEvent( EV_Remove, 0.0f );
}

void Projectile::setScaleByCharge( Event *ev )
{
	_scaleByCharge = true;

	_minScaleFromCharge = ev->GetFloat( 1 );
	_maxScaleFromCharge = ev->GetFloat( 2 );
}

void Projectile::setScaleExplosion( Event * )
{
	_scaleExplosion = true;
}

void Projectile::setNotifyActors( Event *ev )
{
	_notifyActors = ev->GetBoolean( 1 );

	if ( _notifyActors )
	{
		turnThinkOn();
	}
}

void Projectile::setNotShootable( Event * )
{
	_notShootable = true;
}

void Projectile::setHitsProjectiles( Event *ev )
{
	_hitsProjectiles = ev->GetBoolean( 1 );
}

Entity *Projectile::getOwner( void )
{
	return G_GetEntity( owner );
}

void Projectile::setMinOnGroundTime( Event *ev )
{
	_minOnGroundTime = ev->GetFloat( 1 );

	turnThinkOn();
}

void Projectile::didDamage( void )
{
	if ( !_damagedSomething )
	{
		Entity *owner = getOwner();

		_damagedSomething = true;

		if ( owner && owner->isSubclassOf( Player ) )
		{
			Player *player = (Player *)owner;
			
			player->shotHit();
		}
	}
}

void Projectile::destroyed( Event *ev )
{
	Entity *shooter;

	shooter = ev->GetEntity( 1 );

	if ( shooter )
	{
		owner           = shooter->entnum;
		edict->ownerNum = shooter->entnum;
	}

	ProcessEvent( EV_Projectile_Explode );
}
