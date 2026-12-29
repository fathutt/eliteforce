// GAME-03: Decomposed from player.cpp (state-machine conditionals)
//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/player.cpp                                $
// $Revision:: 590                                                            $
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
// Class definition of the player.
//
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
#include "teammateroster.hpp"
#include <qcommon/gameplaymanager.h>

qboolean Player::checkturnleft( Conditional &condition )
{
	float yaw;
	
	yaw = SHORT2ANGLE( last_ucmd.angles[ YAW ] + client->ps.delta_angles[ YAW ] );
	
	return ( angledist( old_v_angle[ YAW ] - yaw ) < -8.0f );
}

qboolean Player::checkturnright( Conditional &condition )
{
	float yaw;
	
	yaw = SHORT2ANGLE( last_ucmd.angles[ YAW ] + client->ps.delta_angles[ YAW ] );
	
	return ( angledist( old_v_angle[ YAW ] - yaw ) > 8.0f );
}

qboolean Player::checkforward( Conditional &condition )
{
	return last_ucmd.forwardmove > 0;
}

qboolean Player::checkbackward( Conditional &condition )
{
	return last_ucmd.forwardmove < 0;
}

qboolean Player::checkstrafeleft( Conditional &condition )
{
	return last_ucmd.rightmove < 0;
}

qboolean Player::checkstraferight( Conditional &condition )
{
	return last_ucmd.rightmove > 0;
}

qboolean Player::checkleanleft(Conditional &condition)
{
	if( client->ps.leanDelta > 0 )
	{
		return qtrue;
	}
	
	return qfalse;
}

qboolean Player::checkleanright( Conditional &condition )
{
	
	if(client->ps.leanDelta < 0)
	{
		return qtrue;
	}
	
	return qfalse;
}

qboolean Player::checkduck( Conditional &condition )
{
	if ( client->ps.pm_flags & PMF_DUCKED )
		return qtrue;
	else
		return qfalse;
}

qboolean Player::checkrise( Conditional &condition )
{
	if ( ( do_rise ) && ( velocity.z > 32.0f ) )
	{
		return qtrue;
	}
	do_rise = qfalse;
	
	return qfalse;
}

qboolean Player::checkjump( Conditional &condition )
{
	if ( sv_instantjump->integer )
		return client->ps.jumped;
	else
		return last_ucmd.upmove > 0;
}

qboolean Player::checkcrouch( Conditional &condition )
{
	if ( last_ucmd.upmove < 0 ) // check for downward movement
		return qtrue;
	
	return qfalse;
}

qboolean Player::checkjumpflip( Conditional &condition )
{
	return velocity.z < ( sv_currentGravity->value * 0.5f );
}

qboolean Player::checkanimdone_legs( Conditional &condition )
{
	if ( ( edict->s.anim & ANIM_BLEND ) == 0 )
		return true;
	
	return animdone_Legs;
}

qboolean Player::checkanimdone_torso( Conditional &condition )
{
	if ( ( edict->s.torso_anim & ANIM_BLEND ) == 0 )
		return true;

	return animdone_Torso;
}

qboolean Player::checkattackleft( Conditional &condition )
{
	if ( level.playerfrozen || ( flags & FL_IMMOBILE ) )
	{
		return qfalse;
	}
	
	// Make sure we aren't leaning
	
	if ( client->ps.leanDelta != 0 )
		return false;
	
	if ( last_ucmd.buttons & BUTTON_ATTACKLEFT )
	{
		Weapon *weapon;
		
		last_attack_button = BUTTON_ATTACKLEFT;
		
		weapon = GetActiveWeapon( WEAPON_LEFT );
		if ( weapon )
		{
			weapon->CheckReload( FIRE_MODE1 );
			return qtrue;
		}
		
		weapon = GetActiveWeapon( WEAPON_RIGHT );
		if ( weapon )
		{
			weapon->CheckReload( FIRE_MODE1 );
			return qtrue;
		}
		
		weapon = GetActiveWeapon( WEAPON_DUAL );
		if ( weapon )
		{
			weapon->CheckReload( FIRE_MODE1 );
			return qtrue;
		}
		
		// No ammo
		return qfalse;
	}
	else
	{
		return qfalse;
	}
}

qboolean Player::checkattackbuttonleft( Conditional &condition )
{
	if ( level.playerfrozen || ( flags & FL_IMMOBILE ) )
	{
		return qfalse;
	}
	
	return ( last_ucmd.buttons & BUTTON_ATTACKLEFT );
}

qboolean Player::checkattackright( Conditional &condition )
{
	Weapon *weapon;
	
	if ( level.playerfrozen || ( flags & FL_IMMOBILE ) )
	{
		return qfalse;
	}
	
	// Make sure we aren't leaning
	
	if ( client->ps.leanDelta != 0 )
		return false;
	
	// If we're in the middle of a reload, we're not done attacking
	/*	weapon = GetActiveWeapon( WEAPON_RIGHT );
	if (weapon )
	{
		if ( weapon->weaponstate == WEAPON_RELOADING )
			return true;
	}*/
	
	if ( last_ucmd.buttons & BUTTON_ATTACKRIGHT )
	{
		last_attack_button = BUTTON_ATTACKRIGHT;
		
		weapon = GetActiveWeapon( WEAPON_RIGHT );
		if ( weapon )
		{
			weapon->CheckReload( FIRE_MODE2 );
			return qtrue;
		}
		
		weapon = GetActiveWeapon( WEAPON_LEFT );
		if ( weapon )
		{
			weapon->CheckReload( FIRE_MODE2 );
			return qtrue;
		}
		
		weapon = GetActiveWeapon( WEAPON_DUAL );
		if ( weapon )
		{
			weapon->CheckReload( FIRE_MODE2 );
			return qtrue;
		}
		
		// No ammo
		return qfalse;
	}
	else
	{
		return qfalse;
	}
}

qboolean Player::checkattackbuttonright( Conditional &condition )
{
	if ( level.playerfrozen || ( flags & FL_IMMOBILE ) )
	{
		return qfalse;
	}
	
	return ( last_ucmd.buttons & BUTTON_ATTACKRIGHT );
}

qboolean Player::checksneak( Conditional &condition )
{
	return qfalse; //( last_ucmd.buttons & BUTTON_SNEAK ) != 0;
}

qboolean Player::checkrun( Conditional &condition )
{
	return ( last_ucmd.buttons & BUTTON_RUN ) != 0;
}

qboolean Player::checkwasrunning( Conditional &condition )
{
	return ( pm_lastruntime > MINIMUM_RUNNING_TIME );
}

qboolean Player::checkholsterweapon( Conditional &condition )
{
	if(client->ps.pm_flags & PMF_DISABLE_INVENTORY || _disableUseWeapon)
	{
		return qfalse;
	}

	return ( last_ucmd.buttons & BUTTON_HOLSTERWEAPON ) != 0;
}

qboolean Player::checkuse( Conditional &condition )
{
	return ( last_ucmd.buttons & BUTTON_USE ) != 0;
}

qboolean Player::checkcanturn( Conditional &condition )
{
	float yaw;
	Vector oldang( v_angle );
	qboolean result;
	
	yaw = (float)atof( condition.getParm( 1 ) );
	
	v_angle[ YAW ] = (float)( ( int )( anglemod( v_angle[ YAW ] + yaw ) / 22.5f ) * 22.5f );
	SetViewAngles( v_angle );
	
	result = qtrue; //CheckMove( vec_zero );
	
	SetViewAngles( oldang );
	
	return result;
}

qboolean Player::checkblocked( Conditional &condition )
{
	int test_moveresult;
	
	test_moveresult = moveresult;
	
	if ( flags & FL_IMMOBILE )
		test_moveresult = MOVERESULT_BLOCKED;
	
	if ( condition.numParms() )
	{
		return test_moveresult >= atoi( condition.getParm( 1 ) );
	}
	
	return test_moveresult >= MOVERESULT_BLOCKED;
}

qboolean Player::checkonground( Conditional &condition )
{
	return client->ps.walking;
}

qboolean Player::check22degreeslope( Conditional &condition )
{
	if ( client->ps.walking && client->ps.groundPlane && ( client->ps.groundTrace.plane.normal[ 2 ] < SLOPE_22_MAX ) &&
		( client->ps.groundTrace.plane.normal[ 2 ] >= SLOPE_22_MIN ) )
	{
		return qtrue;
	}
	
	return qfalse;
}

qboolean Player::check45degreeslope( Conditional &condition )
{
	if ( client->ps.walking && client->ps.groundPlane && ( client->ps.groundTrace.plane.normal[ 2 ] < SLOPE_45_MAX ) &&
		( client->ps.groundTrace.plane.normal[ 2 ] >= SLOPE_45_MIN ) )
	{
		return qtrue;
	}
	
	return qfalse;
}

qboolean Player::checkrightleghigh( Conditional &condition )
{
	float groundyaw;
	float yawdelta;
	int which;
	
	groundyaw = ( int )vectoyaw( client->ps.groundTrace.plane.normal );
	yawdelta = anglemod( v_angle.y - groundyaw );
	which = ( ( int )yawdelta + 45 ) / 90;
	
	return ( which == 3 );
}

qboolean Player::checkleftleghigh( Conditional &condition )
{
	float groundyaw;
	float yawdelta;
	int which;
	
	groundyaw = ( int )vectoyaw( client->ps.groundTrace.plane.normal );
	yawdelta = anglemod( v_angle.y - groundyaw );
	which = ( ( int )yawdelta + 45 ) / 90;
	
	return ( which == 1 );
}

qboolean Player::checkfacingupslope( Conditional &condition )
{
	float groundyaw;
	float yawdelta;
	int which;
	
	groundyaw = ( int )vectoyaw( client->ps.groundTrace.plane.normal );
	yawdelta = anglemod( v_angle.y - groundyaw );
	which = ( ( int )yawdelta + 45 ) / 90;
	
	return ( which == 2 );
}

qboolean Player::checkfacingdownslope( Conditional &condition )
{
	float groundyaw;
	float yawdelta;
	int which;
	
	groundyaw = ( int )vectoyaw( client->ps.groundTrace.plane.normal );
	yawdelta = anglemod( v_angle.y - groundyaw );
	which = ( ( int )yawdelta + 45 ) / 90;
	
	return ( ( which == 0 ) || ( which == 4 ) );
}

qboolean Player::checkfalling( Conditional &condition )
{
	return falling;
}

qboolean Player::checkgroundentity( Conditional &condition )
{
	return ( groundentity != NULL );
}

qboolean Player::checkhardimpact( Conditional &condition )
{
	return hardimpact;
}

qboolean Player::checkcanfall( Conditional &condition )
{
	return canfall;
}

qboolean Player::checkatdoor( Conditional &condition )
{
	// Check if the player is at a door
	return ( atobject && atobject->isSubclassOf( Door ) );
}

qboolean Player::checkatuseanim( Conditional &condition )
{
	// Check if the player is at a useanim
	if ( atobject && atobject->isSubclassOf( UseAnim ) )
	{
		return ( ( UseAnim * )( Entity * )atobject )->canBeUsed( this );
	}
	
	return qfalse;
}

qboolean Player::checktouchuseanim( Conditional &condition )
{
	if ( toucheduseanim )
	{
		return ( ( UseAnim * )( Entity * )toucheduseanim )->canBeUsed( this );
	}
	
	return qfalse;
}

qboolean Player::checkuseanimfinished( Conditional &condition )
{
	return ( useanim_numloops <= 0 );
}

qboolean Player::checkatuseobject( Conditional &condition )
{
	// Check if the player is at a useanim
	if ( atobject && atobject->isSubclassOf( UseObject ) )
	{
		return ( ( UseObject * )( Entity * )atobject )->canBeUsed( origin, yaw_forward );
	}
	
	return qfalse;
}

qboolean Player::checkloopuseobject( Conditional &condition )
{
	// Check if the player is at a useanim
	if ( useitem_in_use && useitem_in_use->isSubclassOf( UseObject ) )
	{
		return ( ( UseObject * )( Entity * )useitem_in_use )->Loop();
	}
	
	return qfalse;
}

qboolean Player::checkdead( Conditional &condition )
{
	return ( deadflag );
}

qboolean Player::checkhealth( Conditional &condition )
{
	return health < atoi( condition.getParm( 1 ) );
}

qboolean Player::checkpain( Conditional &condition )
{
	return ( ( pain != 0 ) || ( knockdown != 0 ) );
}

qboolean Player::checkknockdown( Conditional &condition )
{
	if ( knockdown )
	{
		knockdown = false;
		return qtrue;
	}
	else
	{
		return qfalse;
	}
}

qboolean Player::checkpaintype( Conditional &condition )
{
	if ( pain_type == MOD_NameToNum( condition.getParm( 1 ) ) )
	{
		return qtrue;
	}
	else
	{
		return qfalse;
	}
}

qboolean Player::checkpaindirection( Conditional &condition )
{
	if ( pain_dir == Pain_string_to_int( condition.getParm( 1 ) ) )
	{
		return qtrue;
	}
	else
	{
		return qfalse;
	}
}

qboolean Player::checkaccumulatedpain( Conditional &condition )
{
	float threshold = (float)atof( condition.getParm( 1 ) );
	
	if ( accumulated_pain >= threshold )
	{
		accumulated_pain = 0; // zero out accumulation
		return qtrue;
	}
	else
	{
		return qfalse;
	}
}

qboolean Player::checkpainthreshold( Conditional &condition )
{
	float threshold = (float)atof( condition.getParm( 1 ) );
	
	if ( (  pain >= threshold ) && ( level.time > nextpaintime ) )
	{
		accumulated_pain = 0; // zero out accumulation since we are going into a pain anim right now
		return qtrue;
	}
	else
	{
		return qfalse;
	}
}

qboolean Player::checklegsstate( Conditional &condition )
{
	if ( currentState_Legs )
	{
		str current = currentState_Legs->getName();
		str compare = condition.getParm( 1 );
		
		if ( current == compare )
		{
			return qtrue;
		}
	}
	
	return qfalse;
}

qboolean Player::checktorsostate( Conditional &condition )
{
	if ( currentState_Torso )
	{
		str current = currentState_Torso->getName();
		str compare = condition.getParm( 1 );
		
		if ( current == compare )
		{
			return qtrue;
		}
	}
	
	return qfalse;
}

qboolean Player::checkhasweapon( Conditional &condition )
{
	if ( condition.numParms() > 0 )
	{
		weaponhand_t hand = WeaponHandNameToNum( condition.getParm( 1 ) );
		if ( GetActiveWeapon( hand ) )
			return true;
		else
			return false;
	}
	
	return WeaponsOut();
}

qboolean Player::checkhasdualweapon( Conditional & condition )
{
	return IsDualWeaponActive();
}

qboolean Player::checknewweapon( Conditional &condition )
{
	Weapon * weapon;
	
	weapon = GetNewActiveWeapon();
	
	if ( weapon && _disableUseWeapon == false)
		return qtrue;
	else
		return qfalse;
}

// Check to see if a weapon has been raised
qboolean Player::checkuseweapon( Conditional &condition )
{
	const char     *weaponName;
	const char     *parm;
	
	weaponhand_t   hand;
	Weapon         *weap;
	
	weap = GetNewActiveWeapon();
	parm = condition.getParm( 1 );
	
	if ( !str::icmp( parm, "ERROR" ) )
	{
		if ( weap )
			warning( "Player::checkuseweapon", "%s does not have a valid RAISE_WEAPON state\n", weap->item_name.c_str() );
		else
			warning( "Player::checkuseweapon", "New Active weapon does not exist\n" );
		
		ClearNewActiveWeapon();
		return qtrue;
	}
	
	hand = WeaponHandNameToNum( parm );
	
	if ( hand == WEAPON_ERROR )
		return qfalse;
	
	weaponName = condition.getParm( 2 );
	
	if (
        ( weap != NULL ) &&
        ( GetNewActiveWeaponHand() == hand ) &&
        ( !stricmp( weap->item_name, weaponName ) )
		)
	{
		return qtrue;
	}
	else
	{
		return qfalse;
	}
}

// Checks to see if any weapon is active in the specified hand
qboolean Player::checkanyweaponactive( Conditional &condition )
{
	weaponhand_t   hand;
	Weapon         *weap;
	
	hand = WeaponHandNameToNum( condition.getParm( 1 ) );
	
	if ( hand == WEAPON_ERROR )
		return qfalse;
	
	weap = GetActiveWeapon( hand );
	return ( weap != NULL );
}

// Checks to see if any weapon is active in the specified hand
qboolean Player::checkweaponhasammo( Conditional &condition )
{
	weaponhand_t   hand;
	Weapon         *weap;
	firemode_t     mode = FIRE_MODE1;
	int numShots = 1;
	
	hand = WeaponHandNameToNum( condition.getParm( 1 ) );
	
	if ( condition.numParms() > 1 )
		mode = WeaponModeNameToNum( condition.getParm( 2 ) );
	
	if ( condition.numParms() > 2 )
		numShots = atoi( condition.getParm( 3 ) );
	
	if ( hand == WEAPON_ERROR )
		return qfalse;
	
	weap = GetActiveWeapon( hand );
	
	if ( !weap )
		return qfalse;
	else
		return ( weap->HasAmmo( mode, numShots ) );
}

qboolean Player::checkweaponhasfullammo( Conditional &condition )
{
	str ammoName;

	ammoName = condition.getParm( 1 );

	if ( AmmoCount( ammoName ) == MaxAmmoCount( ammoName ) )
		return true;
	else
		return false;
}

// Checks to see if any weapon is active in the specified hand
qboolean Player::checkweaponhasinvammo( Conditional &condition )
{
	weaponhand_t   hand;
	Weapon         *weap;
	firemode_t     mode = FIRE_MODE1;
	
	hand = WeaponHandNameToNum( condition.getParm( 1 ) );
	
	if ( condition.numParms() > 1 )
		mode = WeaponModeNameToNum( condition.getParm( 2 ) );
	
	if ( hand == WEAPON_ERROR )
		return qfalse;
	
	weap = GetActiveWeapon( hand );
	
	if ( !weap )
		return qfalse;
	else
		return ( weap->HasInvAmmo( mode ) );
}

// Checks to see if weapon is active
qboolean Player::checkweaponactive( Conditional &condition )
{
	const char *weaponName;
	weaponhand_t hand;
	
	weaponName = condition.getParm( 2 );
	hand = WeaponHandNameToNum( condition.getParm( 1 ) );
	
	if ( hand == WEAPON_ERROR )
		return qfalse;
	
	Weapon *weapon = GetActiveWeapon( hand );
	
	return ( weapon && !strcmp( weaponName, weapon->item_name ) );
}

qboolean Player::checkweaponreload( Conditional &condition )
{
	Weapon *weapon = GetActiveWeapon( WEAPON_DUAL );
	if ( weapon && weapon->weaponstate == WEAPON_RELOADING )
		return qtrue;
	return qfalse;
}

qboolean Player::checkweaponswitchmode( Conditional &condition )
{
	Weapon *weapon = GetActiveWeapon( WEAPON_DUAL );
	if ( weapon && weapon->weaponstate == WEAPON_SWITCHINGMODE )
		return qtrue;
	return qfalse;
}

qboolean Player::checkweaponinmode( Conditional &condition )
{
	Weapon *weapon = GetActiveWeapon( WEAPON_DUAL );
	str mode;
	
	if ( weapon )
	{
		if ( condition.numParms() > 0 )
			mode = condition.getParm( 1 );
		if ( weapon->GetCurMode() == WeaponModeNameToNum( mode ) )
			return qtrue;
		else
			return qfalse;
	}
	
	return qfalse;
}

qboolean Player::checkweapondonefiring( Conditional &condition )
{
	Weapon      *weapon = GetActiveWeapon( WEAPON_DUAL );
	
	// Weapon there check
	if ( !weapon )
		return qtrue;
	
	return weapon->IsDoneFiring();
}

// Checks to see if weapon is active and ready to fire
qboolean Player::checkweaponreadytofire( Conditional &condition )
{
	firemode_t     mode = FIRE_MODE1;
	str            weaponName="None";
	weaponhand_t   hand;
	qboolean    ready;
	
	if ( level.playerfrozen || ( flags & FL_IMMOBILE ) )
	{
		return qfalse;
	}
	
	hand = WeaponHandNameToNum( condition.getParm( 1 ) );
	
	if ( hand == WEAPON_DUAL )
	{
		gi.DPrintf( "This check should only be used for single handed weapons\n" );
		return qfalse;
	}
	
	if ( condition.numParms() > 1 )
		weaponName = condition.getParm( 2 );
	
	if ( hand == WEAPON_ERROR )
		return qfalse;
	
	Weapon *weapon = GetActiveWeapon( hand );
	
	// Weapon there check
	if ( !weapon )
		return qfalse;
	
	// Name check
	if ( condition.numParms() > 1 )
	{
		if ( strcmp( weaponName, weapon->item_name ) )
		{
			return qfalse;
		}
	}
	
	// Ammo check
	ready = weapon->ReadyToFire( mode );
	return( ready );
}

qboolean Player::checkdualweaponreadytofire( Conditional &condition )
{
	firemode_t  mode      = FIRE_MODE1;
	str         weaponName="None";
	Weapon      *weapon = GetActiveWeapon( WEAPON_DUAL );
	qboolean    ready;


	mode = WeaponModeNameToNum( condition.getParm( 1 ) );

	if ( condition.numParms() > 1 )
		weaponName = condition.getParm( 2 );

	// Make sure we aren't leaning

	if ( client->ps.leanDelta != 0 )
		return false;

	// Weapon there check
	if ( !weapon )
		return qfalse;

	// Name check
	if ( condition.numParms() > 1 )
	{
		if ( strcmp( weaponName, weapon->item_name ) )
		{
			return qfalse;
		}
	}

	// Ammo check
	ready = weapon->ReadyToFire( mode );

	// Fire timer checks

	if ( !weapon->isModeNoDelay( mode ) )
	{
		if ( weapon->next_fire_time[mode] > level.time )
			return qfalse;

		if ( weapon->next_fire_time[FIRE_MODE1] > level.time )
			return qfalse;

		if ( weapon->next_fire_time[FIRE_MODE2] > level.time )
			return qfalse;
	}

	return( ready );
}

qboolean Player::checkweaponlowered( Conditional &condition )
{
	Weapon *weapon = GetActiveWeapon( WEAPON_DUAL );
	
	if ( !weapon )
		return true;
	else
		return ( weapon->weaponstate == WEAPON_LOWERING );
}

qboolean Player::checkweaponfiretimer( Conditional &condition )
{
	firemode_t mode = FIRE_MODE1;
	Weapon *weapon = GetActiveWeapon( WEAPON_DUAL );
	
	if ( weapon->GetSwitchMode() )
		mode = weapon->GetCurMode();
	else 
		mode = WeaponModeNameToNum( condition.getParm( 1 ) );
	
	if ( weapon->GetFireTime(mode) > level.time )
		return qfalse;
	
	return qtrue;
}

qboolean Player::checkweaponfullclip( Conditional &condition )
{
	Weapon *weapon = GetActiveWeapon( WEAPON_DUAL );
	
	if ( !weapon )
		return qtrue;
	
	return weapon->HasFullClip();
}

qboolean Player::checkweaponforcereload( Conditional &condition )
{
	return ( last_ucmd.buttons & BUTTON_RELOAD ) != 0;
}

qboolean Player::checkweaponcanreload( Conditional &condition )
{
	Weapon *weapon = GetActiveWeapon( WEAPON_DUAL );
	
	if ( !weapon )
		return qfalse;

	return weapon->canReload();
}

// Check to see if any of the active weapons need to be put away
qboolean Player::checkputawayleft( Conditional &condition )
{
	Weapon *weapon = GetActiveWeapon( WEAPON_LEFT );
	
	return weapon && weapon->GetPutaway();
}

qboolean Player::checkputawayright( Conditional &condition )
{
	Weapon *weapon = GetActiveWeapon( WEAPON_RIGHT );
	
	return weapon && weapon->GetPutaway();
}

qboolean Player::checkputawayboth( Conditional &condition )
{
	Weapon *weapon = GetActiveWeapon( WEAPON_DUAL );
	
	return weapon && weapon->GetPutaway();
}

qboolean Player::checktargetacquired( Conditional &condition )
{
	return (targetEnemy != NULL);
}

qboolean Player::returntrue( Conditional &condition )
{
	return qtrue;
}

qboolean Player::checkstatename( Conditional &condition )
{
	str part      = condition.getParm( 1 );
	str statename = condition.getParm( 2 );
	
	if ( currentState_Legs && !part.icmp( "legs" ) )
	{
		return ( !statename.icmpn( currentState_Legs->getName(), statename.length() ) );
	}
	else if ( !part.icmp( "torso" ) )
	{
		return ( !statename.icmpn( currentState_Torso->getName(), statename.length() ) );
	}
	
	return qfalse;
}

qboolean Player::checkattackblocked( Conditional &condition )
{
	if ( attack_blocked )
	{
		attack_blocked = false;
		return qtrue;
	}
	else
	{
		return qfalse;
	}
}

qboolean Player::checkblockdelay( Conditional &condition )
{
	float t = (float)atof ( condition.getParm( 1 ) );
	return ( level.time > ( attack_blocked_time + t ) );
}

qboolean Player::checkpush( Conditional &condition )
{
	// Check if the player is at a pushobject
	if ( atobject && atobject->isSubclassOf( PushObject ) && ( atobject_dist < ( PUSH_OBJECT_DISTANCE + 15.0f ) ) )
	{
		Vector dir;
		
		dir = atobject_dir * 8.0f;
		return ( ( PushObject * )( Entity * )atobject )->canPush( dir );
	}
	
	return qfalse;
}

qboolean Player::checkpull( Conditional &condition )
{
	// Check if the player is at a pushobject
	if ( atobject && atobject->isSubclassOf( PushObject ) && ( atobject_dist < ( PUSH_OBJECT_DISTANCE + 15.0f ) ) )
	{
		Vector dir;
		
		dir = atobject_dir * -64.0f;
		return ( ( PushObject * )( Entity * )atobject )->canPush( dir );
	}
	
	return qfalse;
}

qboolean Player::checkcharavailable( Conditional &condition )
{
	str character = condition.getParm( 1 );
	Actor *act = Actor::FindActorByName(character.c_str());
	if ( act )
		return true;
	
	return false;
}

qboolean Player::checkOnLadder( Conditional &condition )
{
	return _onLadder;
}

qboolean Player::checkcanstand( Conditional &condition )
{
	Vector newmins( mins );
	Vector newmaxs( maxs );
	Vector tmporg( origin );
	trace_t trace;
	
	// Start the trace alittle higher than the origin, for some
	// reason crouching causes the trace to start allsolid if you're 
	// on a slope
	tmporg[ 2 ] += 2.0f;
	newmins[ 2 ] = MINS_Z;
	const float standMaxZ = ( client && client->ps.pm_defaultviewheight > 0 && client->ps.pm_defaultviewheight < 64 )
		? (float)( client->ps.pm_defaultviewheight + 6 )
		: (float)MAXS_Z;
	newmaxs[ 2 ] = standMaxZ;
	
	trace = G_Trace( tmporg, newmins, newmaxs, tmporg, this, edict->clipmask, true, "checkcanstand" );
	if ( trace.startsolid )
	{
		return qfalse;
	}
	
	return qtrue;
}

qboolean Player::checkdualwield( Conditional &condition )
{
	// Only start the dual wield state if dual wield is set and the hands have no weapons
	
	return ( dual_wield_active );
}

qboolean Player::checkdualweapons( Conditional &condition )
{
	int i,j;
	
	for ( i=1; i<=condition.numParms(); i++ )
	{
		str weaponName;
		weaponName = condition.getParm( i );
		
		for ( j=1; j<=dual_wield_weaponlist.NumObjects(); j++ )
		{
			WeaponSetItem *dw;
			dw = dual_wield_weaponlist.ObjectAt( j );
			
			if ( dw->name == weaponName )
            {
				goto out;
            }
		}
		return qfalse;
out:
		;
	}
	
	return qtrue;
}

qboolean Player::checkchance( Conditional &condition )
{
	float percent_chance;
	
	percent_chance = (float)atof( condition.getParm( 1 ) );
	
	return ( G_Random() < percent_chance );
}

qboolean Player::checkturnedleft( Conditional &condition )
{
	return yawing_left;
}

qboolean Player::checkturnedright( Conditional &condition )
{
	return yawing_right;
}

//-----------------------------------------------------
//
// Name:		checkinvehicle
// Class:		Player
//
// Description:	Checks if the vehicle is in specific type of vehicle
//
// Parameters:	condition - the condition that contains the vehicle type
//
// Returns:		
//-----------------------------------------------------
qboolean Player::checkinvehicle( Conditional &condition )
{
	
	if(vehicle == NULL || vehicle->getArchetype() != condition.getParm(1))
		return qfalse;
	
	return qtrue;
	
}

qboolean Player::checksolidforward( Conditional &condition )
{
	// Trace out forward to see if there is a solid ahead
	float dist = (float)atof( condition.getParm( 1 ) );
	Vector end( centroid + ( yaw_forward * dist ) );
	
	trace_t trace = G_Trace( centroid, Vector( mins.x, mins.y, -8.0f ), Vector( maxs.x, maxs.y, 8.0f ),
		end, this, MASK_SOLID, true, "Player::checksolidforward" );
	
	return ( trace.fraction < 0.7f );
}

qboolean Player::checkweaponsholstered( Conditional &condition )
{
	
	if (
		( holsteredWeapons[WEAPON_DUAL] ) ||
		( holsteredWeapons[WEAPON_LEFT] ) ||
		( holsteredWeapons[WEAPON_RIGHT] )
		)
	{
		return qtrue;
	}
	else
	{
		return qfalse;
	}
}

qboolean Player::checkfakeplayeractive( Conditional &condition )
{
	return fakePlayer_active;
}

qboolean Player::checkspecialmovecharge( Conditional &condition )
{
	if ( specialMoveCharge >= specialMoveEndTime )
		return true;
	return false;
}

qboolean Player::checkstancechangedtorso( Conditional &condition )
{
	return changedStanceTorso;
}

qboolean Player::checkstancechangedlegs( Conditional &condition )
{
	return changedStanceLegs;
}

qboolean Player::checkstance( Conditional &condition )
{
	int stancenum;
	stancenum = (int)atoi( condition.getParm( 1 ) );
	
	if ( stancenum == stanceNumber )
		return true;
	
	return false;
}

qboolean Player::checkpoints( Conditional &condition )
{
	int pointnum;
	pointnum = (int)atoi( condition.getParm( 1 ) );
	
	if ( points >= pointnum )
		return true;
	
	return false;
}

qboolean Player::checkincomingmeleeattack( Conditional &condition )
{
	return incomingMeleeAttack;
}


qboolean Player::checkfinishingmove( Conditional &condition )
{
	if ( _finishActor )
		return true;
	return false;
}

//--------------------------------------------------------------
//
// Name:			checkatuseentity
// Class:			Player
//
// Description:		Conditional to see if the player is standing at a usable entity
//
// Parameters:		Conditional &condition
//
// Returns:			qboolean
//
//--------------------------------------------------------------
qboolean Player::checkatuseentity(Conditional &condition)
{
	// Check if the player is at a useentity
	if ( atobject )
	   {
	   Entity *ent = (Entity*)atobject;
	   if ( ent->hasUseData() )
		   return qtrue;
	   }

	return qfalse;
}

//--------------------------------------------------------------
//
// Name:			checkusingentity
// Class:			Player
//
// Description:		Conditional to see if the player is in the middle
//					of using an entity.
//
// Parameters:		Conditional &condition
//
// Returns:			qboolean
//
//--------------------------------------------------------------
qboolean Player::checkusingentity(Conditional &condition)
{
	return _usingEntity;
}

//--------------------------------------------------------------
//
// Name:			checkthirdperson
// Class:			Player
//
// Description:		Conditional to see if the player is in third person
//
// Parameters:		Conditional &condition
//
// Returns:			qboolean
//
//--------------------------------------------------------------
qboolean Player::checkthirdperson(Conditional &condition)
{
	return _isThirdPerson;
}


//--------------------------------------------------------------
//
// Name:			checkPropChance
// Class:			Player
//
// Description:		Check the chance based on the property passed.
//					This property should be located in the Actor's
//					StateData object in the gameplay database.
//
// Parameters:		Conditional &conditional
//
// Returns:			qboolean
//
//--------------------------------------------------------------
qboolean Player::checkPropChance( Conditional &condition )
{
	str propname;
	str objname = condition.getParm( 1 );
	if ( condition.numParms() > 1 )
		propname = condition.getParm( 2 );
	
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	str scopestr = getArchetype() + "." + objname;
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
// Class:			Player
//
// Description:		Check to see if the property exists
//					The Actor's StateData object will be asked
//					if it has the property.
//
// Parameters:		Conditional &conditional
//
// Returns:			qboolean
//
//--------------------------------------------------------------
qboolean Player::checkPropExists( Conditional &condition )
{
	str objname = condition.getParm( 1 );
	str propname = condition.getParm( 2 );
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	str scopestr = getArchetype() + "." + objname;
	if ( !gpm->hasProperty(scopestr, propname) )
		return false;
	
	return true;
}

//--------------------------------------------------------------
//
// Name:			checkEndAnimChain
// Class:			Player
//
// Description:		Check to see if the current animation chain is on
//					the last anim.
//
// Parameters:		Conditional &conditional
//
// Returns:			qboolean
//
//--------------------------------------------------------------
qboolean Player::checkEndAnimChain( Conditional &condition )
{
	if ( condition.numParms() < 1 )
		return false;
	
	str objname = condition.getParm( 1 );
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	str scopestr = "CurrentPlayer.ChainedMoves";
	if ( !gpm->hasObject(scopestr) )
		return false;
	
	int max = (int)gpm->getFloatValue(scopestr, "value");
	max++; // Increment to compensate for 0 based skill system, we always have to play the first anim
	if ( _gameplayAnimIdx > max )
		return false; // Loop anim
	
	if ( _gameplayAnimIdx == max )
		return true;
	
	return false;
}

qboolean Player::checkWeaponType( Conditional &condition )
{
	if ( condition.numParms() < 1 )
		return false;
	
	str type = condition.getParm( 1 );
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	Weapon* weap = GetActiveWeapon(WEAPON_RIGHT);
	if ( !weap )
		weap = GetActiveWeapon(WEAPON_LEFT);
	if ( !weap )
		return false;
	
	if ( !gpm->hasObject(weap->getArchetype()) )
		return false;
	
	str weaptype = gpm->getStringValue(weap->getArchetype(), "class");
	if ( weaptype == type )
		return true;
	
	return false;
}

qboolean Player::checkHasAnim( Conditional &condition )
{
	str animName;

	if ( condition.numParms() < 1 )
		return false;
	
	animName = condition.getParm( 1 );

	if ( gi.Anim_NumForName( edict->s.modelindex, animName.c_str() ) < 0 )
		return false;
	else
		return true;
}

qboolean Player::checkIsWeaponControllingProjectile( Conditional &condition )
{
	Weapon *weapon;

	// Only support dual handed weapon for now
		
	weapon = GetActiveWeapon( WEAPON_DUAL );

	if ( weapon )
	{
		if ( weapon->getControllingProjectile() )
			return true;
		else
			return false;
	}

	return false;
}
