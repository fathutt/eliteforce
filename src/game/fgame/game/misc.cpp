//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/misc.cpp                                  $
// $Revision:: 38                                                             $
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
// Basically the big stew pot of the DLLs, or maybe a garbage bin, whichever
// metaphore you prefer.  This really should be cleaned up.  Anyway, this
// should contain utility functions that could be used by any entity.
// Right now it contains everything from entities that could be in their
// own file to my mother's pot roast recipes.
//

#include "_pch_cpp.h"
#include "entity.h"
#include "trigger.h"
#include "explosion.h"
#include "misc.h"
#include "navigate.h"
#include "specialfx.h"
#include "player.h"
#include "g_utils.h"
#include "weaputils.h"
#include <qcommon/gameplaymanager.h>

/*****************************************************************************/
/*QUAKED detail (0.5 0 1.0) ?

Used to fake detail brushes, convenient for grouping

******************************************************************************/

/*****************************************************************************/
/*QUAKED func_group (0.5 0.5 0.5) ?

Used to group brushes together just for editor convenience.

******************************************************************************/

/*****************************************************************************/
/*QUAKED misc_model (1 0.5 1) (0 0 0) (0 0 0)
"model"     arbitrary .tik file to display
******************************************************************************/

CLASS_DECLARATION( Entity, MiscModel, "misc_model" )
{
	{ NULL, NULL }
};

MiscModel::MiscModel()
{
	PostEvent( EV_Remove, EV_REMOVE );
}


/*****************************************************************************/
/*QUAKED info_null (0 0.5 0) (-4 -4 -4) (4 4 4)

Used as a positional target for spotlights, etc.

******************************************************************************/

CLASS_DECLARATION( Listener, InfoNull, "info_null" )
{
	{ NULL, NULL }
};

InfoNull::InfoNull()
{
	PostEvent( EV_Remove, EV_REMOVE );
}

/*****************************************************************************/
/*QUAKED info_notnull (0 0.5 0) (-4 -4 -4) (4 4 4)

Used as a positional target for lightning.

******************************************************************************/

CLASS_DECLARATION( Entity, InfoNotNull, "info_notnull" )
{
	{ NULL, NULL }
};



/*****************************************************************************/
/*QUAKED func_explodingwall (0 0.25 0.5) ? RANDOMANGLES LANDSHATTER NOT_PLAYERS MONSTERS PROJECTILES INVISIBLE ACCUMALATIVE TWOSTAGE

Blows up on activation or when attacked

"explosions"      number of explosions to spawn ( default 1 )
"land_angles"     The angles you want this piece to\
                  orient to when it lands on the ground
"land_radius"     The distance of the ground the piece\
                  should be when on the ground ( default 16 )
"anglespeed"      Speed at which pieces rotate ( default 100 ) \
                  if RANDOMANGLES ( default is 600 )
"key"             The item needed to activate this. (default nothing)
"base_velocity"   The speed that the debris will have when triggered.  (default 0 0 280)
"random_velocity" The variation of the velocity. x & y will be from -n < X,Y < n and z is 0 <= Z < n.  (default 140 140 140)


IF RANDOMANGLES is set, object randomly spins while in the air.
IF LANDSHATTER is set, object shatters when it hits the ground.
IF TWOSTAGE is set, object can be shattered once it lands on the ground.
IF ACCUMALATIVE is set, damage is accumlative not threshold
IF INVISIBLE is set, these are invisible and not solid until triggered
If NOT_PLAYERS is set, the trigger does not respond to players
If MONSTERS is set, the trigger will respond to monsters
If PROJECTILES is set, the trigger will respond to projectiles (rockets, grenades, etc.)

******************************************************************************/
#define RANDOMANGLES ( 1 << 0 )
#define LANDSHATTER  ( 1 << 1 )
#define INVISIBLE    ( 1 << 5 )
#define ACCUMULATIVE ( 1 << 6 )
#define TWOSTAGE     ( 1 << 7 )

Event EV_ExplodingWall_StopRotating
(
	"stoprotating",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Stop rotating the wall."
);
Event EV_ExplodingWall_OnGround
(
	"checkonground",
	EV_CODEONLY,
	NULL,
	NULL,
	"Check if exploding wall is on ground."
);
Event EV_ExplodingWall_AngleSpeed
(
	"anglespeed",
	EV_SCRIPTONLY,
	"f",
	"speed",
	"Set the angle speed."
);
Event EV_ExplodingWall_LandRadius
(
	"land_radius",
	EV_SCRIPTONLY,
	"f",
	"radius",
	"Set the land radius."
);
Event EV_ExplodingWall_LandAngles
(
	"land_angles",
	EV_SCRIPTONLY,
	"v",
	"angles",
	"Set the land angles."
);
Event EV_ExplodingWall_BaseVelocity
(
	"base_velocity",
	EV_SCRIPTONLY,
	"v",
	"velocity",
	"Set the base velocity."
);
Event EV_ExplodingWall_RandomVelocity
(
	"random_velocity",
	EV_SCRIPTONLY,
	"v",
	"velocity",
	"Set the amount of random variation of the base velocity."
);
Event EV_ExplodingWall_SetDmg
(
	"dmg",
	EV_SCRIPTONLY,
	"i",
	"dmg",
	"Set the damage from the exploding wall."
);
Event EV_ExplodingWall_SetExplosions
(
	"explosions",
	EV_SCRIPTONLY,
	"i",
	"explosions",
	"Set the number of explosions."
);
Event EV_ExplodingWall_Setup
(
	"setup",
	EV_CODEONLY,
	NULL,
	NULL,
	"Initializes the exploding wall."
);

CLASS_DECLARATION( Trigger, ExplodingWall, "func_explodingwall" )
{
	{ &EV_ExplodingWall_Setup,						&ExplodingWall::Setup },
	{ &EV_Trigger_Effect,							&ExplodingWall::Explode },
	{ &EV_Damage,									&ExplodingWall::DamageEvent },
	{ &EV_Touch,									&ExplodingWall::TouchFunc },
	{ &EV_ExplodingWall_StopRotating,				&ExplodingWall::StopRotating },
	{ &EV_ExplodingWall_OnGround,					&ExplodingWall::CheckOnGround },
	{ &EV_ExplodingWall_AngleSpeed,					&ExplodingWall::AngleSpeed },
	{ &EV_ExplodingWall_LandRadius,					&ExplodingWall::LandRadius },
	{ &EV_ExplodingWall_LandAngles,					&ExplodingWall::LandAngles },
	{ &EV_ExplodingWall_BaseVelocity,				&ExplodingWall::BaseVelocity },
	{ &EV_ExplodingWall_RandomVelocity,				&ExplodingWall::RandomVelocity },
	{ &EV_ExplodingWall_SetDmg,						&ExplodingWall::SetDmg },
	{ &EV_ExplodingWall_SetExplosions,				&ExplodingWall::SetExplosions },
	{ &EV_SetGameplayDamage,						&ExplodingWall::setDamage },

	{ NULL, NULL }
};

//--------------------------------------------------------------
//
// Name:			setDamage
// Class:			ExplodingWall
//
// Description:		This function acts as a filter to the real function.
//					It gets data from the database, and then passes it
//					along to the original event.  This is here as an attempt
//					to sway people into using the database standard instead of
//					hardcoded numbers.
//
// Parameters:		Event *ev
//						str -- The value keyword from the database (low, medium, high, etc).
//
// Returns:			None
//
//--------------------------------------------------------------
void ExplodingWall::setDamage( Event *ev )
{
	if ( ev->NumArgs() < 1 )
		return;

	GameplayManager *gpm = GameplayManager::getTheGameplayManager();	
	if ( !gpm->hasFormula("OffensiveDamage") )
		return;

	str damagestr = ev->GetString( 1 );
	float damagemod = 1.0f;
	if ( gpm->getDefine(damagestr) != "" )
		damagemod = Q_atof(gpm->getDefine(damagestr));
	GameplayFormulaData fd(this, 0, 0, "");
	float finaldamage = gpm->calculate("OffensiveDamage", fd, damagemod);
	Event *newev = new Event(EV_ExplodingWall_SetDmg);
	newev->AddInteger((int)finaldamage);
	ProcessEvent(newev);
}

void ExplodingWall::AngleSpeed( Event *ev )
{
	angle_speed = ev->GetFloat( 1 );
}

void ExplodingWall::LandRadius( Event *ev )
{
	land_radius = ev->GetFloat( 1 );
}

void ExplodingWall::LandAngles( Event *ev )
{
	land_angles = ev->GetVector( 1 );
}

void ExplodingWall::BaseVelocity( Event *ev )
{
	base_velocity = ev->GetVector( 1 );
}

void ExplodingWall::RandomVelocity( Event *ev )
{
	random_velocity = ev->GetVector( 1 );
}

void ExplodingWall::SetDmg( Event *ev )
{
	dmg = ev->GetInteger( 1 );
}

void ExplodingWall::SetExplosions( Event *ev )
{
	explosions = ev->GetInteger( 1 );
}

void ExplodingWall::Explode( Event *ev )
{
	Entity		*other;
	Vector		pos;
	Vector      mins, maxs;
	int			i;
	
	if ( spawnflags & INVISIBLE )
	{
		showModel();
		setSolidType( SOLID_BSP );
		takedamage = DAMAGE_YES;
	}
	
	if ( takedamage == DAMAGE_NO )
	{
		return;
	}
	
	other = ev->GetEntity( 1 );
	
	health = 0;
	takedamage = DAMAGE_NO;
	
	// Create explosions
	for( i = 0; i < explosions; i++ )
	{
		pos[ 0 ] = absmin[ 0 ] + G_Random( size[ 0 ] );
		pos[ 1 ] = absmin[ 1 ] + G_Random( size[ 1 ] );
		pos[ 2 ] = absmin[ 2 ] + G_Random( size[ 2 ] );
		
		CreateExplosion( pos, dmg, this, other, this );
	}
	
	// throw itself
	state = 1;
	on_ground = false;
	PostEvent( EV_ExplodingWall_OnGround, FRAMETIME );
	
	velocity.x = base_velocity.x + G_CRandom( random_velocity.x );
	velocity.y = base_velocity.y + G_CRandom( random_velocity.y );
	velocity.z = base_velocity.z + G_Random( random_velocity.z );
	
	setMoveType( MOVETYPE_BOUNCE );
	//	setSolidType(SOLID_NOT);
	
	if ( spawnflags & RANDOMANGLES )
	{
		avelocity[ 0 ] = G_Random( angle_speed );
		avelocity[ 1 ] = G_Random( angle_speed );
		avelocity[ 2 ] = G_Random( angle_speed );
	}
	else
	{
		Vector delta;
		float most;
		float time;
		int   t;
		
		delta = land_angles - angles;
		if ( delta[ 0 ] > 180.0f )
			delta[ 0 ] -= 360.0f;
		if ( delta[ 0 ] < -180.0f )
			delta[ 0 ] += 360.0f;
		if ( delta[ 1 ] > 180.0f )
			delta[ 1 ] -= 360.0f;
		if ( delta[ 1 ] < -180.0f )
			delta[ 1 ] += 360.0f;
		if ( delta[ 2 ] > 180.0f )
			delta[ 2 ] -= 360.0f;
		if ( delta[ 2 ] < -180.0f )
			delta[ 2 ] += 360.0f;
		most = MaxValue( delta );
		if ( !angle_speed )
			angle_speed = 1;
		t = (int)(10.0f * most / angle_speed);
		time = (float)t / 10.0f;
		delta = delta * (1.0f / time);
		avelocity = delta;
		PostEvent( EV_ExplodingWall_StopRotating, time );
		state = 2;
	}
	
	ActivateTargets( ev );
	
	if ( land_radius > 0.0f )
	{
		mins[0] = mins[1] = mins[2] = -land_radius;
		maxs[0] = maxs[1] = maxs[2] = land_radius;
		setSize( mins, maxs );
	}
	
	attack_finished = 0;
}

void ExplodingWall::DamageEvent( Event *ev )
{
	Event			*event;
	//Entity		*inflictor;
	Entity		*attacker;
	float			damage;
	
	if ( takedamage == DAMAGE_NO )
	{
		return;
	}
	
	if ( on_ground )
	{
		GroundDamage( ev );
		return;
	}
	
	damage		= ev->GetFloat( 1 );
	//inflictor	= ev->GetEntity( 2 );
	attacker		= ev->GetEntity( 3 );
	
	if ( spawnflags & ACCUMULATIVE )
	{
		health -= damage;
		if ( health > 0.0f )
			return;
	}
	else
	{
		if ( damage < health )
		{
			return;
		}
	}
	
	event = new Event( EV_Activate );
	event->AddEntity( attacker );
	ProcessEvent( event );
}

void ExplodingWall::GroundDamage( Event *ev )
{
	//Entity		*inflictor;
	Entity		*attacker;
	Vector		pos;
	int			damage;
	
	if ( takedamage == DAMAGE_NO )
	{
		return;
	}
	
	damage		= ev->GetInteger( 1 );
	//inflictor	= ev->GetEntity( 2 );
	attacker		= ev->GetEntity( 3 );
	
	if ( spawnflags & ACCUMULATIVE )
	{
		health -= damage;
		if ( health > 0.0f )
			return;
	}
	else
	{
		if ( damage < health )
		{
			return;
		}
	}
	
	if ( explosions )
	{
		pos[ 0 ] = absmin[ 0 ] + G_Random( size[ 0 ] );
		pos[ 1 ] = absmin[ 1 ] + G_Random( size[ 1 ] );
		pos[ 2 ] = absmin[ 2 ] + G_Random( size[ 2 ] );
		
		CreateExplosion( pos, damage, this, attacker, this );
	}
	takedamage = DAMAGE_NO;
	hideModel();
	BroadcastSound();
	PostEvent( EV_Remove, 0.0f );
}

void ExplodingWall::SetupSecondStage( void )
{
	health = max_health;
	takedamage = DAMAGE_YES;
}

void ExplodingWall::StopRotating( Event * )
{
	avelocity = vec_zero;
	setAngles( land_angles );
	if ( spawnflags & TWOSTAGE )
		SetupSecondStage();
}

void ExplodingWall::CheckOnGround( Event *ev )
{
	if ( ( velocity == vec_zero ) && groundentity )
	{
		Vector delta;
		float most;
		float time;
		float   t;
		
		delta = land_angles - angles;
		if ( delta.length() > 1.0f )
		{
			if ( delta[ 0 ] > 180.0f )
				delta[ 0 ] -= 360.0f;
			if ( delta[ 0 ] < -180.0f )
				delta[ 0 ] += 360.0f;
			if ( delta[ 1 ] > 180.0f )
				delta[ 1 ] -= 360.0f;
			if ( delta[ 1 ] < -180.0f )
				delta[ 1 ] += 360.0f;
			if ( delta[ 2 ] > 180.0f )
				delta[ 2 ] -= 360.0f;
			if ( delta[ 2 ] < -180.0f )
				delta[ 2 ] += 360.0f;
			most = MaxValue( delta );
			if ( angle_speed > 3.0f )
				t = 10.0f * most / ( angle_speed / 3.0f );
			else
				t = 10.0f * most;
			time = t / 10.0f;
			delta = delta * ( 1.0f / time );
			avelocity = delta;
			PostEvent( EV_ExplodingWall_StopRotating, time );
		}
		state = 2;
		setSize( orig_mins, orig_maxs );
		on_ground = true;
	}
	else
		PostEvent( ev, FRAMETIME );
}

void ExplodingWall::TouchFunc( Event *ev )
{
	Entity *other;
	
	if ( ( velocity == vec_zero ) || ( level.time < attack_finished ) )
	{
		return;
	}
	
	other = ev->GetEntity( 1 );
	
	if ( ( spawnflags & LANDSHATTER ) && ( other == world ) )
	{
		Vector pos;
		
		takedamage = DAMAGE_NO;
		
		if ( explosions )
		{
			pos[ 0 ] = absmin[ 0 ] + G_Random( size[ 0 ] );
			pos[ 1 ] = absmin[ 1 ] + G_Random( size[ 1 ] );
			pos[ 2 ] = absmin[ 2 ] + G_Random( size[ 2 ] );
			
			CreateExplosion( pos, dmg, this, other, this );
		}
		hideModel();
		BroadcastSound();
		PostEvent( EV_Remove, 0.0f );
		return;
	}
	
	if ( other->takedamage )
	{
		other->Damage( this, activator, dmg, origin, vec_zero, vec_zero, 20, 0, MOD_EXPLODEWALL );
		Sound( "debris_generic", CHAN_WEAPON );
		attack_finished = level.time + FRAMETIME;
	}
}

void ExplodingWall::Setup( Event * )
{
	if ( spawnflags & INVISIBLE )
	{
		if ( Targeted() )
			takedamage = DAMAGE_YES;
		else
			takedamage = DAMAGE_NO;
		hideModel();
		setSolidType( SOLID_NOT );
	}
	else
	{
		showModel();
		setSolidType( SOLID_BSP );
		takedamage = DAMAGE_YES;
	}
	
	setMoveType( MOVETYPE_PUSH );
	setOrigin();
}

ExplodingWall::ExplodingWall()
{
	if ( LoadingSavegame )
	{
		return;
	}
	
	health = 60;
	max_health = health;
	on_ground = false;
	
	state = 0;
	angle_speed = ( spawnflags & RANDOMANGLES ) ? 600 : 100;
	land_radius = 16;
	dmg = 10;
	explosions = 1;
	
	base_velocity     = Vector( 0.0f, 0.0f, 280.0f );
	random_velocity   = Vector( 140.0f, 140.0f, 140.0f );
	
	orig_mins = mins;
	orig_maxs = maxs;
	
	respondto = spawnflags ^ TRIGGER_PLAYERS;
	
	attack_finished = false;
	
	PostEvent( EV_ExplodingWall_Setup, EV_POSTSPAWN );
}

/*****************************************************************************/
/*QUAKED trigger_teleport (0.5 0.5 0.5) ? VISIBLE x NOT_PLAYERS NOT_MONSTERS NOT_PROJECTILES NO_EFFECTS FAST_EFFECTS

Touching this entity will teleport players to the targeted object.

"key"						The item needed to activate this. (default nothing)

"teleportthread"		The thread that is run when the player is teleported

If NOT_PLAYERS is set, the teleporter does not teleport players
If NOT_MONSTERS is set, the teleporter does not teleport monsters
If NOT_PROJECTILES is set, the teleporter does not teleport projectiles (rockets, grenades, etc.)
If NO_EFFECTS is set, the special effect will not happen and the teleport will be instant
If FAST_EFFECTS is set, the teleport will be instant, and the effects will appear
******************************************************************************/

#define NO_EFFECTS ( 1 << 5 )
#define FAST_EFFECTS ( 1 << 6 )

Event EV_Teleporter_Teleport
(
	"teleport",
	EV_CODEONLY,
	"e",
	"entity",
	"Teleports the entity to destination."
);
Event EV_Teleporter_StopTeleport
(
	"stopteleport",
	EV_CODEONLY,
	"e",
	"entity",
	"Releases the entity at the end of the teleport."
);
Event EV_Teleporter_SetThread
(
	"teleportthread",
	EV_SCRIPTONLY,
	"s",
	"thread_name",
	"Sets the thread to run when the player is teleported."
);

CLASS_DECLARATION( Trigger, Teleporter, "trigger_teleport" )
{
	{ &EV_Trigger_Effect,						&Teleporter::StartTeleport },
	{ &EV_Teleporter_Teleport,					&Teleporter::Teleport },
	{ &EV_Teleporter_StopTeleport,				&Teleporter::StopTeleport },
	{ &EV_Teleporter_SetThread,					&Teleporter::SetThread },

	{ NULL, NULL }
};

void Teleporter::SetThread( Event *ev )
{
	teleport_thread = ev->GetString( 1 );
}

void Teleporter::StartTeleport( Event *ev )
{
	//Entity	*fx;
	Entity	*other;
	Event		*event;
	qboolean is_sentient;
	//Vector	new_position;
	
	
	if ( in_use )
		return;
	
	other = ev->GetEntity( 1 );
	
	if ( !other || other->isSubclassOf( Projectile ) )
		return;

	in_use = true;
	
	if ( doFullTeleport( other ) )
	{
		Sound( "snd_teleport", CHAN_AUTO, 1, 400 );
	}

	if ( spawnflags & NO_EFFECTS )
	{
		event = new Event( EV_Teleporter_Teleport );
		event->AddEntity( other );
		ProcessEvent( event );
		return;
	}
	
	if ( other->isSubclassOf( Sentient ) )
		is_sentient = true;
	else
		is_sentient = false;
	
	/*if ( is_sentient )
	{
		new_position = origin;
		new_position.z += mins.z;
		other->setOrigin( new_position );
	} */
	
	if ( doFullTeleport( other ) )
	{
		Event *newEvent = new Event( EV_DisplayEffect );
		newEvent->AddString( "TransportOut" );
		newEvent->AddString( "Multiplayer" );
		other->PostEvent( newEvent, 0.0f );
	}

	// Create the teleport special effect
	
	/* fx = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
	fx->setOrigin( other->origin );
	
	if ( is_sentient )
	{
		fx->setModel( "fx_bigteleport.tik" );
		//fx->Sound( "sound/environment/electric/singles/dimming.wav" );
	}
	else
	{
		fx->setModel( "fx_teleport2.tik" );
	}
	
	fx->animate->RandomAnimate( "idle", EV_Remove );
	
	if ( is_sentient && !( spawnflags & FAST_EFFECTS ) )
	{
		// Freeze the entity that went into the teleporter
		other->flags |= FL_IMMOBILE;
		other->takedamage = DAMAGE_NO;
	} */
	
	// Make the entity teleport
	
	event = new Event( EV_Teleporter_Teleport );
	event->AddEntity( other );
	
	if ( is_sentient && !( spawnflags & FAST_EFFECTS ) )
	{
		PostEvent( event, 4.0f );
		other->PostEvent( EV_Hide, 2.0f );
	}
	else
		PostEvent( event, 0.0f );
}

void Teleporter::Teleport( Event *ev )
{
	Entity		*dest;
	int			i;
	Entity		*other;
	Vector		mid;
	//Entity		*fx;
	//Event			*event;
	Event *newEvent;
	
	other = ev->GetEntity( 1 );
	
	if ( !other || ( other == world ) )
	{
		in_use = false;
		return;
	}
	
	dest = G_FindTarget( NULL, Target() );
	if ( !dest )
	{
		warning( "Teleport", "Couldn't find destination\n" );
		return;
	}
	
	assert( dest );
	
	// unlink to make sure it can't possibly interfere with KillBox
	other->unlink();
	
	if ( other->isSubclassOf( Sentient ) )
	{
		thePathManager.Teleport( other, other->origin, dest->origin );
		other->origin = dest->origin + Vector( 0.0f, 0.0f, 1.0f );
		other->velocity = vec_zero;
		other->origin.copyTo( other->edict->s.origin2 );
		other->NoLerpThisFrame();
	}
	else
	{
		mid = ( absmax - absmin ) * 0.5f;
		other->origin = dest->origin + Vector( 0.0f, 0.0f, 1.0f );
		other->origin += mid;
	}
	
	// set angles
	other->setAngles( dest->angles );
	
	if ( other->client )
	{
		client = other->client;
		
		// clear the velocity and hold them in place briefly
		client->ps.pm_time = 100;
		client->ps.pm_flags |= PMF_TIME_TELEPORT;
		
		// cut the camera on the client
		( ( Player * )other )->CameraCut();
		
		for( i = 0; i < 3; i++ )
		{
			client->ps.delta_angles[ i ] = ANGLE2SHORT( dest->angles[ i ] - client->cmd_angles[ i ] );
		}
		
		VectorCopy( angles, client->ps.viewangles );
	}
	
	if ( dest->isSubclassOf( TeleporterDestination ) )
	{
		float len;
		
		len = other->velocity.length();
		//
		// give them a bit of a push
		//
		if ( len < 400.0f )
			len = 400.0f;
		other->velocity = ( ( TeleporterDestination * )dest )->movedir * len;
	}
	
	// kill anything at the destination
	//don't do this if spectator

	if ( doFullTeleport( other ) )
	{
		KillBox( other );

		dest->Sound( "snd_teleport", CHAN_AUTO, 1, 400 );
	}
	
	other->setOrigin( other->origin );
	other->origin.copyTo( other->edict->s.origin2 );
	
	// Run the teleport thread if set
	
	if ( teleport_thread.length() && other->isSubclassOf( Player ) )
	{
		if ( !ExecuteThread( teleport_thread.c_str() ) )
			warning( "RunThread", "could not process thread" );
	}
	
	// Skip effects if no_effects set
	
	if ( spawnflags & NO_EFFECTS )
	{
		Event *event = new Event( EV_Teleporter_StopTeleport );
		event->AddEntity( other );
		ProcessEvent( event );
		return;
	}

	// Add teleport effect

	if ( doFullTeleport( other ) )
	{
		newEvent = new Event( EV_DisplayEffect );
		newEvent->AddString( "TransportIn" );
		newEvent->AddString( "Multiplayer" );
		other->PostEvent( newEvent, 0.0f );
	}

	// Always turn off teleport instantly

	newEvent = new Event( EV_Teleporter_StopTeleport );
	newEvent->AddEntity( other );
	ProcessEvent( newEvent );

	/* // Spawn in effect
	
	fx = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
	
	fx->setOrigin( other->origin );
	
	if ( other->isSubclassOf( Sentient ) )
	{
		fx->setModel( "fx_bigteleport.tik" );
		//fx->Sound( "sound/environment/electric/singles/dimming.wav" );
	}
	else
	{
		fx->setModel( "fx_teleport2.tik" );
	}
	
	fx->animate->RandomAnimate( "idle", EV_Remove );
	
	event = new Event( EV_Teleporter_StopTeleport );
	event->AddEntity( other );
	
	if ( other->isSubclassOf( Sentient ) )
		PostEvent( event, 1.75f );
	else
		PostEvent( event, FRAMETIME ); */
}

void Teleporter::StopTeleport( Event *ev )
{
	Entity *other;
	
	other = ev->GetEntity( 1 );
	
	if ( other && other->isSubclassOf( Sentient ) )
	{
		if ( doFullTeleport( other ) )
		{
			other->flags &= ~FL_IMMOBILE;
			other->takedamage = DAMAGE_AIM;
			other->showModel();
		}
	}
	
	//if ( !( spawnflags & NO_EFFECTS ) )
	//	other->Sound( "snd_teleport" );
	
	in_use = false;
}

bool Teleporter::doFullTeleport( Entity *entity )
{
	(void)entity;
	return true;
}

Teleporter::Teleporter()
{
	if ( LoadingSavegame )
	{
		return;
	}
	
	if ( spawnflags & 1 )
	{
		PostEvent( EV_Show, EV_POSTSPAWN );
	}
	
	//respondto = spawnflags ^ ( TRIGGER_PLAYERS | TRIGGER_MONSTERS | TRIGGER_PROJECTILES );
	respondto = spawnflags ^ ( TRIGGER_PLAYERS );
	
	in_use = false;
	
	// Cache all needed stuff
	
	if ( !( spawnflags & NO_EFFECTS ) )
	{
		//CacheResource( "models/fx_bigteleport.tik", this );
		//CacheResource( "sound/environment/electric/singles/dimming.wav", this );
		//CacheResource( "fx_teleport2.tik", this );
		//CacheResource( "snd_teleport", this );
	}
}

/*****************************************************************************/
/*QUAKED func_teleportdest (0 0.25 0.5) (-32 -32 0) (32 32 8)

Point trigger_teleport at these.

******************************************************************************/

CLASS_DECLARATION( Entity, TeleporterDestination, "func_teleportdest" )
{
	{ &EV_SetAngle,						&TeleporterDestination::SetMoveDir },

	{ NULL, NULL }
};

TeleporterDestination::TeleporterDestination()
{
	movedir = G_GetMovedir( 0.0f );
}

void TeleporterDestination::SetMoveDir( Event *ev )
{
	float angle;
	
	angle = ev->GetFloat( 1 );
	movedir = G_GetMovedir( angle );
	setAngles( movedir.toAngles() );
}


