//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/vehicle.cpp                               $
// $Revision:: 34                                                             $
//   $Author:: Singlis                                                        $
//     $Date:: 9/26/03 2:36p                                                  $
//
// Copyright (C) 1997 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// Script controlled Vehicles.
//

#include "_pch_cpp.h"
#include "scriptslave.h"
#include "vehicle.h"
#include "player.h"
#include "specialfx.h"
#include "explosion.h"
#include "earthquake.h"
#include "gibs.h"
#include "player.h"

Event EV_Vehicle_Start
(
	"start",
	EV_DEFAULT,
	NULL,
	NULL,
	"Initialize the vehicle."
);
Event EV_Vehicle_Enter
(
	"enter",
	EV_CODEONLY,
	"eS",
	"vehicle driver_anim",
	"Called when someone gets into a vehicle."
);
Event EV_Vehicle_Exit
(
	"exit",
	EV_DEFAULT,
	"e",
	"vehicle",
	"Called when driver gets out of the vehicle."
);
Event EV_Vehicle_Drivable
(
	"drivable",
	EV_DEFAULT,
	NULL,
	NULL,
	"Make the vehicle drivable"
);
Event EV_Vehicle_UnDrivable
(
	"undriveable",
	EV_DEFAULT,
	NULL,
	NULL,
	"Make the vehicle undrivable"
);
Event EV_Vehicle_Jumpable
(
	"canjump",
	EV_DEFAULT,
	"b",
	"jumpable",
	"Sets whether or not the vehicle can jump"
);
Event EV_Vehicle_Lock
(
	"lock",
	EV_DEFAULT,
	NULL,
	NULL,
	"Sets the vehicle to be locked"
);
Event EV_Vehicle_UnLock
(
	"unlock",
	EV_DEFAULT,
	NULL,
	NULL,
	"Sets the vehicle to be unlocked"
);
Event EV_Vehicle_SeatAnglesOffset
(
	"seatanglesoffset",
	EV_DEFAULT,
	"v",
	"angles",
	"Set the angles offset of the seat"
);
Event EV_Vehicle_SeatOffset
(
	"seatoffset",
	EV_DEFAULT,
	"v",
	"offset",
	"Set the offset of the seat"
);
Event EV_Vehicle_DriverAnimation
(
	"driveranim",
	EV_DEFAULT,
	"s",
	"animation",
	"Set the animation of the driver to use when the driver is in the vehicle"
);
Event EV_Vehicle_SetWeapon
(
	"setweapon",
	EV_DEFAULT,
	"s",
	"weaponname",
	"Set the weapon for the vehicle"
);
Event EV_Vehicle_SetSpeed
(
	"vehiclespeed",
	EV_DEFAULT,
	"f",
	"speed",
	"Set the speed of the vehicle"
);
Event EV_Vehicle_SetTurnRate
(
	"turnrate",
	EV_DEFAULT,
	"f",
	"rate",
	"Set the turning rate of the vehicle"
);
Event EV_Vehicle_SteerInPlace
(
	"steerinplace",
	EV_DEFAULT,
	NULL,
	NULL,
	"Set the vehicle to turn in place"
);
Event EV_Vehicle_ShowWeapon
(
	"showweapon",
	EV_DEFAULT,
	NULL,
	NULL,
	"Set the weapon to be show in the view"
);
Event EV_Vehicle_RestrictPitch
(
	"restrictpitch",
	EV_DEFAULT,
	"f",
	"pitchDelta",
	"The max and minimum pitch of the driver"
);
Event EV_Vehicle_RestrictRotation
(
	"restrictrotation",
	EV_DEFAULT,
	"f",
	"rotateDelta",
	"The max and min rotation of the driver"
);
Event EV_Vehicle_NoPrediction
(
	"noprediction",
	EV_DEFAULT,
	"b",
	"bool",
	"Turns no prediction on or off"
);

Event EV_Vehicle_DisableInventory
(
	"disableinventory",
	EV_DEFAULT,
	NULL,
	NULL,
	"Disables the inventory when the player uses this vehicle"
);

extern Event EV_Player_DisableUseWeapon;
extern Event EV_Player_PutawayWeapon;

CLASS_DECLARATION( ScriptModel, VehicleBase, NULL )
{
	{ NULL, NULL }
};

VehicleBase::VehicleBase()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	
	takedamage = DAMAGE_NO;
	showModel();
	setSolidType( SOLID_NOT );
	setMoveType( MOVETYPE_NONE );
	setOrigin( GetLocalOrigin() + Vector( "0 0 30") );
	
	//
	// we want the bounds of this model auto-rotated
	//
	flags |= FL_ROTATEDBOUNDS;
	
	//
	// rotate the mins and maxs for the model
	//
	setSize( mins, maxs );
	
	vlink = NULL;
	offset = Vector(0, 0, 0);
	
	PostEvent( EV_BecomeNonSolid, EV_POSTSPAWN );
}

CLASS_DECLARATION( VehicleBase, Vehicle, "script_vehicle" )
{
	{ &EV_Blocked,					    &Vehicle::VehicleBlocked	},
	{ &EV_Touch,					    &Vehicle::VehicleTouched	},
	{ &EV_Use,						    &Vehicle::DriverUse		},
	{ &EV_Vehicle_Start,			    &Vehicle::VehicleStart	},
	{ &EV_Vehicle_Drivable,		        &Vehicle::Drivable		},
	{ &EV_Vehicle_UnDrivable,	        &Vehicle::UnDrivable		},
	{ &EV_Vehicle_Jumpable,	            &Vehicle::Jumpable		},
	{ &EV_Vehicle_SeatAnglesOffset,     &Vehicle::SeatAnglesOffset},
	{ &EV_Vehicle_SeatOffset,           &Vehicle::SeatOffset		},
	{ &EV_Vehicle_Lock,		            &Vehicle::Lock			},
	{ &EV_Vehicle_UnLock,	            &Vehicle::UnLock			},
	{ &EV_Vehicle_SetWeapon,            &Vehicle::SetWeapon		},
	{ &EV_Vehicle_DriverAnimation,      &Vehicle::DriverAnimation },
	{ &EV_Vehicle_SetSpeed,             &Vehicle::SetSpeed		},
	{ &EV_Vehicle_SetTurnRate,          &Vehicle::SetTurnRate		},
	{ &EV_Vehicle_SteerInPlace,         &Vehicle::SteerInPlace	},
	{ &EV_Vehicle_ShowWeapon,           &Vehicle::ShowWeaponEvent },
	{ &EV_Vehicle_RestrictPitch,		&Vehicle::RestrictPitch	},
	{ &EV_Vehicle_RestrictRotation,		&Vehicle::RestrictRotation},
	{ &EV_Vehicle_NoPrediction,			&Vehicle::SetNoPrediction },
	{ &EV_Vehicle_DisableInventory,		&Vehicle::DisableInventory},
	{ NULL, NULL }
};

Vehicle::Vehicle()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	takedamage = DAMAGE_YES;
	seatangles = vec_zero;
	driveroffset = vec_zero;
	seatoffset = vec_zero;
	driver = 0;
	lastdriver = 0;
	currentspeed = 0;
	turnangle = 0;
	turnimpulse = 0;
	moveimpulse = 0;
	jumpimpulse = 0;
	conesize = 75;
	hasweapon = false;
	locked = false;
	steerinplace = false;
	drivable = true;
	jumpable = false;
	showweapon = false;
	flags |= FL_DIE_EXPLODE;
	// touch triggers by default
	flags |= FL_TOUCH_TRIGGERS;
	gravity = 1;
	mass = size.length() * 10.0f;
	
	health      = 1000;
	speed       = 1200;
	maxturnrate = 40.0f;
	
	usetime     = 0.0f;
	
	maxtracedist = 0;
	
	
	_restrictPitch = false;
	_restrictYaw = false;
	_noPrediction = false;
	
	_disableInventory = false;

	PostEvent( EV_Vehicle_Start, FRAMETIME );
}

void Vehicle::VehicleStart( Event * )
{
	Entity *ent;
	VehicleBase *last;
	Vector   drivemins, drivemaxs;
	float    max;
	float    width,height;
	orientation_t orn;
	
	// become solid
	setSolidType( SOLID_BBOX );
	
	last = this;
	
	for( ent = G_NextEntity( NULL ); ent != NULL; ent = G_NextEntity( ent ) )
	{
		if ( ( ent != this ) && ( ent->isSubclassOf( VehicleBase ) ) )
		{
			if ( ( ent->absmax.x >= absmin.x ) && ( ent->absmax.y >= absmin.y ) && ( ent->absmax.z >= absmin.z ) &&
				( ent->absmin.x <= absmax.x ) && ( ent->absmin.y <= absmax.y ) && ( ent->absmin.z <= absmax.z ) )
			{
				last->vlink = ( VehicleBase * )ent;
				last = ( VehicleBase * )ent;
				last->offset = last->origin - origin;
				last->offset = getLocalVector( last->offset );
				last->edict->s.scale *= edict->s.scale;
			}
		}
	}
	
	last->vlink = NULL;
	
	//
	// get the seat offset
	//
	if ( GetRawTag( "tag_rider", &orn ) )
	{
		driveroffset = Vector( orn.origin );
	}
	driveroffset += seatoffset * edict->s.scale;
	
	SetDriverAngles( angles + seatangles );
	
	
	
	max_health = health;
	
	//
	// calculate drive mins and maxs
	//
	max = 0;
	if ( fabs( mins[ 0 ] ) > max )
		max = fabs( mins[ 0 ] );
	if ( fabs( maxs[ 0 ] ) > max )
		max = fabs( maxs[ 0 ] );
	if ( fabs( mins[ 1 ] ) > max )
		max = fabs( mins[ 1 ] );
	if ( fabs( maxs[ 1 ] ) > max )
		max = fabs( maxs[ 1 ] );
	drivemins = Vector( -max, -max, mins[ 2 ] ) * edict->s.scale;
	drivemaxs = Vector( max, max, maxs[ 2 ] ) * edict->s.scale;
	
	width = maxs[ 1 ] - mins[ 1 ];
	height = maxs[ 0 ] - mins[ 0 ];
	
	maxtracedist = height;
	
	Corners[ 0 ][ 0 ] = -( width / 4.0f );
	Corners[ 0 ][ 1 ] = ( height / 4.0f );
	Corners[ 0 ][ 2 ] = 0.0f;
	
	Corners[ 1 ][ 0 ] = ( width / 4.0f );
	Corners[ 1 ][ 1 ] = ( height / 4.0f );
	Corners[ 1 ][ 2 ] = 0.0f;
	
	Corners[ 2 ][ 0 ] = -( width / 4.0f );
	Corners[ 2 ][ 1 ] = -( height / 4.0f );
	Corners[ 2 ][ 2 ] = 0.0f;
	
	Corners[ 3 ][ 0 ] = ( width / 4.0f );
	Corners[ 3 ][ 1 ] = -( height / 4.0f );
	Corners[ 3 ][ 2 ] = 0.0f;
	if ( drivable )
	{
		// drop everything back to the floor
		//droptofloor( 250.0f );
		Postthink();
	}
	last_origin = origin;
	setSize( drivemins, drivemaxs );
}

void Vehicle::Drivable( Event * )
{
	setMoveType( MOVETYPE_NONE );
	drivable = true;
}

void Vehicle::UnDrivable( Event * )
{
	setMoveType( MOVETYPE_PUSH );
	drivable = false;
}

void Vehicle::Jumpable( Event * )
{
	jumpable = true;
}

void Vehicle::Lock( Event * )
{
	locked = true;
}

void Vehicle::UnLock( Event * )
{
	locked = false;
}

void Vehicle::SteerInPlace( Event * )
{
	steerinplace = true;
}

void Vehicle::SeatAnglesOffset( Event *ev )
{
	seatangles = ev->GetVector( 1 );
}

void Vehicle::SeatOffset( Event *ev )
{
	seatoffset = ev->GetVector( 1 );
}

void Vehicle::SetWeapon( Event *ev )
{
	showweapon = true;
	hasweapon = true;
	weaponName = ev->GetString( 1 );
}

void Vehicle::ShowWeaponEvent( Event * )
{
	showweapon = true;
}

//-----------------------------------------------------
//
// Name:		RestrictPitch
// Class:		Vehicle
//
// Description:	Restricts the drivers pitch while in the vehicle. This calculates the pitchSeam. 
//				A seam is the location where the normalized angle range boundary. For example
//				on a normalized range of -180, 180, the seam is located at -180/180. To solve the seam
//				problem, the seam is always positioned directly (-180 degrees) behind the starting pitch.
//
// Parameters:	event - event containing the pitch restrictions
//
// Returns:		None
//-----------------------------------------------------
void Vehicle::RestrictPitch(Event* event)
{
	_startPitch = angles[PITCH];
	_pitchSeam = _startPitch - 180.0f;

	_minimumPitch = AngleNormalizeArbitrary( _startPitch - event->GetFloat(1), _pitchSeam);
	_maximumPitch = AngleNormalizeArbitrary( _startPitch + event->GetFloat(1), _pitchSeam);

	_restrictPitch = true;
}


//-----------------------------------------------------
//
// Name:		RestrictRotation
// Class:		Vehicle
//
// Description:	Restricts the drivers rotation while in the vehicle.This calculates the yawSeam. 
//				A seam is the location where the normalized angle range boundary. For example
//				on a normalized range of -180, 180, the seam is located at -180/180. To solve the seam
//				problem, the seam is always positioned directly (-180 degrees) behind the starting yaw.
//
// Parameters:	event - the event containing the rotation restrictions
//
// Returns:		None
//-----------------------------------------------------
void Vehicle::RestrictRotation(Event* event)
{
	_startYaw = angles[YAW];
	_yawSeam = _startYaw - 180.0f;
	
	_minimumYaw = AngleNormalizeArbitrary( _startYaw - event->GetFloat(1), _yawSeam);
	_maximumYaw = AngleNormalizeArbitrary( _startYaw + event->GetFloat(1), _yawSeam);

	_restrictYaw = true;
}


//-----------------------------------------------------
//
// Name:		SetNoPrediction
// Class:		Vehicle
//
// Description:	Turns the no prediction flag
//
// Parameters:	event - the event that turns no prediction on or off
//
// Returns:		None
//-----------------------------------------------------
void Vehicle::SetNoPrediction(Event* event)
{
	_noPrediction = event->GetBoolean(1);
}


void Vehicle::DisableInventory(Event*)
{
	_disableInventory = true;
}


void Vehicle::DriverAnimation( Event *ev )
{
	driveranim = ev->GetString( 1 );
}

qboolean Vehicle::HasWeapon( void )
{
	return hasweapon;
}

qboolean Vehicle::ShowWeapon( void )
{
	return showweapon;
}

void Vehicle::SetDriverAngles( const Vector &angles )
{
	int i;
	
	if ( !driver )
		return;
	
	for( i = 0; i < 3; i++ )
	{
		driver->client->ps.delta_angles[ i ] = ANGLE2SHORT( angles[ i ] - driver->client->cmd_angles[ i ] );
	}
}

void Vehicle::HandleEvent( Event * )
{

}

/*
=============
CheckWater
=============
*/
void Vehicle::CheckWater( void )
{
	Vector  point;
	int	  cont;
	int	  sample1;
	int	  sample2;
	VehicleBase *v;
	
	unlink();
	v = this;
	while( v->vlink )
	{
		v = v->vlink;
		v->unlink();
	}
	
	if ( driver )
	{
		driver->unlink();
	}
	
	//
	// get waterlevel
	//
	waterlevel = 0;
	watertype = 0;
	
	sample2 = maxs[ 2 ] - mins[ 2 ];
	sample1 = sample2 / 2;
	
	point = origin;
	point[ 2 ] += mins[ 2 ];
	cont = gi.pointcontents( point, 0 );
	
	if ( cont & MASK_WATER )
	{
		watertype = cont;
		waterlevel = 1;
		point[ 2 ] = origin[ 2 ] + mins[ 2 ] + sample1;
		cont = gi.pointcontents( point, 0 );
		if ( cont & MASK_WATER )
		{
			waterlevel = 2;
			point[ 2 ] = origin[ 2 ] + mins[ 2 ] + sample2;
			cont = gi.pointcontents( point, 0 );
			if ( cont & MASK_WATER )
            {
				waterlevel = 3;
            }
		}
	}
	
	link();
	v = this;
	while( v->vlink )
	{
		v = v->vlink;
		v->link();
	}
	
	if ( driver )
	{
		driver->link();
		driver->waterlevel = waterlevel;
		driver->watertype = watertype;
	}
}

/*
=============
WorldEffects
=============
*/
void Vehicle::WorldEffects( void )
{
	//
	// Check for earthquakes
	//
	/* if ( groundentity && ( level.earthquake > level.time ) )
	{
		velocity += Vector
			(
			level.earthquake_magnitude * EARTHQUAKE_STRENGTH * G_CRandom(),
			level.earthquake_magnitude * EARTHQUAKE_STRENGTH * G_CRandom(),
			level.earthquake_magnitude * 1.5f * G_Random()
			);
	} */
	
	//
	// check for lava
	//
	if ( watertype & CONTENTS_LAVA )
	{
		Damage( world, world, 20.0f * waterlevel, origin, vec_zero, vec_zero, 0, DAMAGE_NO_ARMOR, MOD_LAVA );
	}
}

void Vehicle::DriverUse( Event *ev )
{
	Event *event;
	Entity *other;
	
	other = ev->GetEntity( 1 );
	if ( level.time < ( usetime + 1.0f ) )
		return;
	else
		usetime = level.time;
	
	if ( !other || !other->isSubclassOf( Sentient ) )
	{
		return;
	}
	
	if ( driver )
	{
//		int height;
//		int ang;
		Vector angles;
		Vector forward;
		Vector pos;
//		float ofs;
//		trace_t trace;
		
		if ( other != driver )
		{
			return;
		}
		
		if ( locked )
			return;
		/*
		//
		// place the driver on the ground
		//
		ofs = size.length() * 0.5f;
		for ( height = 0; height < 100; height += 16 )
		{
			for ( ang = 0; ang < 360; ang += 30 )
            {
				angles[ 1 ] = driver->angles[ 1 ] + ang + 90.0f;
				angles.AngleVectors( &forward, NULL, NULL );
				pos = origin + (forward * ofs);
				pos[2] += height;
				trace = G_Trace( pos, driver->mins, driver->maxs, pos, NULL, MASK_PLAYERSOLID, false, "Vehicle::DriverUse 1" );
				if ( !trace.startsolid && !trace.allsolid )
				{
					Vector end;
					
					end = pos;
					end[ 2 ] -= 128.0f;
					trace = G_Trace( pos, driver->mins, driver->maxs, end, NULL, MASK_PLAYERSOLID, false, "Vehicle::DriverUse 2" );
					if ( trace.fraction < 1.0f )
					{
						driver->setOrigin( pos );
						goto foundpos;
					}
				}
            }
		}
		*/

//		return;
		
//foundpos:
		
		turnimpulse = 0;
		moveimpulse = 0;
		jumpimpulse = 0;
		
		event = new Event( EV_Vehicle_Exit );
		event->AddEntity( this );
		driver->ProcessEvent( event );

		if ( drivable )
		{
			StopLoopSound();
			Sound( "snd_dooropen", CHAN_BODY );
			Sound( "snd_stop", CHAN_VOICE );
			driver->setSolidType( SOLID_BBOX );
		}

		driver->setOrigin(_oldOrigin);

		enableDriverInventory();

		if( hasweapon )
		{
			driver->DeactivateWeapon( WEAPON_DUAL );
			driver->takeItem( weaponName.c_str() );
		}

		driver = NULL;

	}
	else
	{
		driver = ( Sentient * )other;
		VectorCopy(driver->edict->client->ps.origin, _oldOrigin);
		
		lastdriver = driver;
		
		
		if ( drivable )
			setMoveType( MOVETYPE_VEHICLE );

		if ( hasweapon )
		{
			driver->giveItem( weaponName.c_str() );
			driver->useWeapon(weaponName.c_str(), WEAPON_DUAL);
		}

		disableDriverInventory();
		
		if ( drivable )
		{
			Sound( "snd_doorclose", CHAN_BODY );
			Sound( "snd_start", CHAN_VOICE );
			driver->setSolidType( SOLID_NOT );
		}
		
		event = new Event( EV_Vehicle_Enter );
		event->AddEntity( this );
		if ( driveranim.length() )
			event->AddString( driveranim );
		driver->ProcessEvent( event );
		
		offset = other->origin - origin;
		
		flags	|= FL_POSTTHINK;
		SetDriverAngles( angles + seatangles );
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
void Vehicle::disableDriverInventory( void )
{
	if( _disableInventory == false )
		return;

	if(driver != 0 && driver->isSubclassOf(Player))
	{
		((Player*)driver.Pointer())->disableInventory();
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
void Vehicle::enableDriverInventory( void )
{
	if( driver != 0 && driver->isSubclassOf(Player))
	{
		((Player*)driver.Pointer())->enableInventory();
	}
}

qboolean Vehicle::Drive( usercmd_t *ucmd )
{
	Vector i, j, k;
	
	if ( !driver || !driver->isClient() )
	{
		return false;
	}
	
	if ( !drivable )
	{
		driver->client->ps.pm_flags |= PMF_FROZEN;
		ucmd->forwardmove = 0;
		ucmd->rightmove = 0;
		return false;
	}
	
	if(_noPrediction )
	{
		driver->client->ps.pm_flags |= PMF_NO_PREDICTION;
	}
	
	moveimpulse = ( ( float )ucmd->forwardmove ) * 3.0f;
	//turnimpulse = ( ( float )-ucmd->rightmove ) * 3.0f;
	jumpimpulse = ( ( float )ucmd->upmove * gravity ) / 350.0f;

	ucmd->lean = 0;
	
	if ( ( jumpimpulse < 0.0f ) || ( !jumpable ) )
		jumpimpulse = 0.0f;
	
	turnimpulse = 10.0f * angledist( SHORT2ANGLE( ucmd->angles[ 1 ] ) - driver->client->cmd_angles[ 1 ] );
	
	return true;
}

void Vehicle::Postthink( void )
{
	float			turn;
	Vector		i, j, k;
	Vector      normalsum;
	Vector      temp;
	Vector      pitch;
	Vector      roll;
	VehicleBase *v;
	VehicleBase *last;
	float       drivespeed;
	

	if ( drivable )
	{
		currentspeed = moveimpulse / 4.0f;
		
		turnangle = turnangle * 0.25f + turnimpulse;
		if ( turnangle > maxturnrate )
		{
			turnangle = maxturnrate;
		}
		else if ( turnangle < -maxturnrate )
		{
			turnangle = -maxturnrate;
		}
		else if ( fabs( turnangle ) < 2.0f )
		{
			turnangle = 0;
		}
		
		CalculateOrientation();		
		
		turn = turnangle * ( 1.0f / 200.0f );
		
		const float dtScale = level.frametime / 0.05f;
		if ( groundentity )
		{
			float dot;
			Vector newvel;
			Vector flatvel;
			
			velocity[ 0 ] *= powf( 0.925f, dtScale );
			velocity[ 1 ] *= powf( 0.925f, dtScale );
			flatvel = Vector( orientation[ 0 ] );
			velocity += flatvel * currentspeed;
			flatvel[ 2 ] = 0;
			dot = velocity * flatvel;
			if ( dot > speed )
			{
				dot = speed;
			}
			else if ( dot < -speed )
			{
				dot = -speed;
			}
			else if ( fabs( dot ) < 20.0f )
			{
				dot = 0;
			}
			newvel = flatvel * dot;
			velocity[ 0 ] = newvel[ 0 ];
			velocity[ 1 ] = newvel[ 1 ];
			velocity[ 2 ] += dot * jumpimpulse;
			
			avelocity *= powf( 0.05f, dtScale );
			if ( steerinplace )
            {
				if ( dot < 350.0f )
					dot = 350.0f;
				avelocity.y += turn * dot;
            }
			else
            {
				avelocity.y += turn * dot;
            }
		}
		else
		{
			avelocity *= powf( 0.1f, dtScale );
		}
		angles += avelocity * level.frametime;
		setAngles( angles );
	}
	
	drivespeed = velocity * Vector( orientation[ 0 ] );
	
	if ( drivable && driver )
	{
		str sound_name;
		
		if ( currentspeed > 0.0f )
			sound_name = "snd_forward";
		else if ( currentspeed < 0.0f )
			sound_name = "snd_backward";
		else
			sound_name = "snd_idle";
		
		LoopSound( sound_name.c_str() );
	}
	
	i = Vector( orientation[ 0 ] );
	j = Vector( orientation[ 1 ] );
	k = Vector( orientation[ 2 ] );
	
	if ( driver )
	{
		Player * player;
		
		if ( driver->isSubclassOf ( Player ) )
		{
			player = ( Player * )( Sentient * )driver;
			player->setOrigin( origin + ( i * driveroffset[0] ) + ( j * driveroffset[1] ) + ( k * driveroffset[2] ) );
			if ( drivable )
			{
				player->velocity = vec_zero;
				Vector playerAngles = player->v_angle;
				Vector viewAngles = angles;
				
				if( _restrictPitch )
				{
					if(viewAngles[PITCH] > _maximumPitch)	
						viewAngles[PITCH] = _maximumPitch;
					else if(viewAngles[PITCH] < _minimumPitch)	
						viewAngles[PITCH] = _minimumPitch;
				}
				
				if( _restrictYaw )
				{
					if(viewAngles[YAW] > _maximumYaw)	
						viewAngles[YAW] = _maximumYaw;
					else if(viewAngles[YAW] <= _minimumYaw)	
						viewAngles[YAW] = _minimumYaw;
				}
				
				angles = viewAngles;
				playerAngles.y = angles.y;
				playerAngles.z = angles.z;
				player->SetViewAngles(playerAngles);
			}
		}
	}
	
	last = this;
	while( last->vlink )
	{
		v = last->vlink;
		v->setOrigin( origin + ( i * v->offset.x ) + ( j * v->offset.y ) + ( k * v->offset.z ) );
		v->avelocity = avelocity;
		v->velocity = velocity;
		v->angles[ ROLL ] = angles[ ROLL ];
		v->angles[ YAW ] = angles[ YAW ];
		v->angles[ PITCH ] = (float)( (int)( v->angles[ PITCH ] + (drivespeed/4) ) % 360 );
		v->setAngles( v->angles );
		
		last = v;
	}
	
	//CheckWater();
	WorldEffects();
	
	// save off last origin
	last_origin = origin;
	
	if ( !driver && !velocity.length() && groundentity && !( watertype & CONTENTS_LAVA ) )
	{
		flags &= ~FL_POSTTHINK;
		if ( drivable )
			setMoveType( MOVETYPE_NONE );
	}
}

/////////////////////////////////////////////////////////
//
// Name:  CalculateOrientation()
//
// Description: Calculates the orientation of the vehicle
// by getting the normals of all the poly's underneath 
// each corner of the vehicle's bounding box, this
// allows the vehicle to pitch appropriately
//
/////////////////////////////////////////////////////////

void Vehicle::CalculateOrientation( void )
{
	Vector      temp, pitch, normalsum;
	Vector      i, j, k;
	int         numnormals;
	trace_t     trace;
	
	temp[ PITCH ] = 0;
	temp[ YAW ] = angles[ YAW ];
	temp[ ROLL ] = 0;
	temp.AngleVectors( &i, &j, &k );
	j = vec_zero - j;
	
	//
	// figure out what our orientation is
	//
	
	numnormals = 0;
	for ( int index = 0; index < 4; index++ )
	{
		Vector start, end;
		Vector boxoffset;
		
		boxoffset = Corners[ index ];
		start = origin + ( i * boxoffset[0] ) + ( j * boxoffset[1] ) + ( k * boxoffset[2] );
		end = start;
		end[ 2 ] -= maxtracedist;
		trace = G_Trace( start, vec_zero, vec_zero, end, NULL, MASK_SOLID, false, "Vehicle::PostThink Corners" );
		
		if ( ( trace.fraction > 0.0f ) && ( trace.fraction != 1.0f ) && !trace.startsolid )
		{
			normalsum += Vector( trace.plane.normal );
			numnormals++;
		}
	}
	
	if ( numnormals > 1 )
	{
		temp = normalsum * ( 1.0f/ numnormals );
		temp.normalize();
		i = temp.CrossProduct( temp, j );
		pitch = i;
		
		// determine pitch
		angles[ 0 ] = -(pitch.toPitch());
	}
}

void Vehicle::VehicleTouched( Event *ev )
{
	Entity	*other;
	float		speed;
	Vector   delta;
	Vector	dir;
	
	other = ev->GetEntity( 1 );
	if ( other == driver )
	{
		return;
	}
	
	if ( other == world )
	{
		return;
	}
	
	if ( drivable && !driver )
	{
		return;
	}
	
	delta = origin - last_origin;
	speed = delta.length();
	if ( speed > 2 )
	{
		Sound( "vehicle_crash", true );
		dir = delta * ( 1.0f / speed );
		other->Damage( this, lastdriver, speed * 8.0f, origin, dir, vec_zero, speed * 15, 0, MOD_VEHICLE );
	}
	
}

void Vehicle::VehicleBlocked( Event * )
{
	return;
	/*
	Entity	*other;
	float		speed;
	float    damage;
	Vector   delta;
	Vector   newvel;
	Vector	dir;
	
	if ( !velocity[0] && !velocity[1] )
		return;
	  
	other = ev->GetEntity( 1 );
	if ( other == driver )
	{
		return;
	}
	if ( other->isSubclassOf( VehicleBase ) )
	{
		delta = other->origin - origin;
		delta.normalize();
		
		newvel = vec_zero - ( velocity) + ( other->velocity * 0.25 );
		if ( newvel * delta < 0 )
		{
			velocity = newvel;
			delta = velocity - other->velocity;
			damage = delta.length()/4;
		}
		else
		{
			return;
		}
	}
	else if ( ( velocity.length() < 350 ) )
	{
		other->velocity += velocity*1.25f;
		other->velocity[ 2 ] += 100;
		damage = velocity.length()/4;
	}
	else
	{
		damage = other->health + 1000;
	}
		  
	// Gib 'em outright
	speed = fabs( velocity.length() );
	dir = velocity * ( 1 / speed );
	other->Damage( this, lastdriver, damage, origin, dir, vec_zero, speed, 0, MOD_VEHICLE, -1, -1, 1.0f );
	*/
}

Sentient *Vehicle::Driver( void )
{
	return driver;
}

qboolean Vehicle::IsDrivable( void )
{
	return drivable;
}

void Vehicle::SetSpeed( Event *ev )
{
	speed = ev->GetFloat( 1 );
}

void Vehicle::SetTurnRate( Event *ev )
{
	maxturnrate = ev->GetFloat( 1 );
}


