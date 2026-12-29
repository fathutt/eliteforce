/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from player.cpp/player_systems.cpp (Player weapons, inventory, powerups, armor and cheats)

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

/*
void Player::InitArmorValue
   (
	void
	)

	{
   //ArmorValue = 0;
	}
*/

void Player::InitHealth( void )
{
	// Don't do anything if we're loading a server game.
	// This is either a loadgame or a restart
	if ( LoadingSavegame )
	{
		return;
	}
	
	// reset the health values
	health	  = 100;
	max_health = 100;
}

void Player::InitWeapons( void )
{
	// Don't do anything if we're loading a server game.
	// This is either a loadgame or a restart
	if ( LoadingSavegame )
	{
		return;
	}

	ClearNewActiveWeapon();
}

void Player::InitInventory( void )
{
}

//-----------------------------------------------------
//
// Name:		disableInventory
// Class:		Player
//
// Description:	Disables the player's inventory
//
// Parameters:	None
//
// Returns:		None
//-----------------------------------------------------
void Player::disableInventory( void )
{
	client->ps.pm_flags |= PMF_DISABLE_INVENTORY;
}


//-----------------------------------------------------
//
// Name:		enableInventory
// Class:		Player
//
// Description:	Enables the players inventory
//
// Parameters:	None
//
// Returns:		None
//-----------------------------------------------------
void Player::enableInventory( void )
{
	client->ps.pm_flags &= ~PMF_DISABLE_INVENTORY;
}

void Player::EventUseItem( Event *ev )
{
	const char  *name;
	weaponhand_t hand = WEAPON_DUAL;
	
	if ( deadflag || _disableUseWeapon )
	{
		return;
	}

	name = ev->GetString( 1 );
	
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	
	str objectName("CurrentPlayer.");
	objectName += name ;
	if ( gpm->hasProperty( objectName, "name" ) )
		name = gpm->getStringValue( objectName, "name" );
	else if ( gpm->hasProperty(name, "consumable" ) )
	{
		str slotname = gpm->getStringValue(name, "invslot");
		if ( !gpm->hasProperty(slotname, "quantity") )
			return;
		
		float quantity = gpm->getFloatValue(slotname, "quantity");
		if ( quantity < 1.0f )
			return;
		
		// Give the model, decrement the quantity
		str model = gpm->getStringValue(name, "model");
		giveItem(model);
		gpm->setFloatValue(slotname, "quantity", quantity-1.0f);
	}
	
	Item *item = ( Item * )FindItem( name );
	
	if ( item && item->isSubclassOf( InventoryItem ) )
	{
		InventoryItem *ii = ( InventoryItem * )item;
		Event *ev1;
		
		ev1 = new Event( EV_InventoryItem_Use );
		ev1->AddEntity( this );
		ii->ProcessEvent( ev1 );
		return;
	}
	else if ( ev->NumArgs() > 1 )
	{
		hand = WeaponHandNameToNum( ev->GetString( 2 ) );
	}
	
	useWeapon( name, hand );	
}

void Player::GiveWeaponCheat( Event *ev )
{
	giveItem( ev->GetString( 1 ) );
}

void Player::GiveCheat( Event *ev )
{
	str name;
	
	if ( deadflag )
	{
		return;
	}
	
	name = ev->GetString( 1 );
	
	if ( !name.icmp( "all" ) )
	{
		GiveAllCheat( ev );
		return;
	}
	EventGiveItem( ev );
}

void Player::GiveAllCheat( Event *ev )
{
	int numEvents;
	float postTime;


	if ( deadflag )
	{
		return;
	}

	if ( !gi.isClientActive( this->edict ) )
	{
		PostEvent( *ev, FRAMETIME );
		return;
	}

	numEvents = 0;
	postTime = 0.0f;

	if ( gi.FS_ReadFile( "global/giveall.dfscript", NULL, true ) != -1 )
	{
		Script giveScript;
		giveScript.LoadFile( "global/giveall.dfscript" );
		while ( giveScript.TokenAvailable( true ) )
		{
			const char *cmdTok = giveScript.GetToken( true );
			if ( !cmdTok || !cmdTok[0] )
				break;

			ev = new Event( cmdTok );
			while ( giveScript.TokenAvailable( false ) )
			{
				const char *argTok = giveScript.GetToken( false );
				if ( argTok && argTok[0] )
					ev->AddToken( argTok );
			}

			if ( numEvents >= 5 )
			{
				numEvents = 0;
				postTime += 1.0f;
			}

			PostEvent( ev, postTime );
			numEvents++;
		}
	}
}

void Player::GodCheat( Event *ev )
{
	const char *msg;
	
	if ( ev->NumArgs() > 0 )
	{
		if ( ev->GetInteger( 1 ) )
		{
			flags |= FL_GODMODE;
		}
		else
		{
			flags &= ~FL_GODMODE;
		}
	}
	else
	{
		flags ^= FL_GODMODE;
	}
	
	if ( ev->GetSource() == EV_FROM_CONSOLE )
	{
		if ( !( flags & FL_GODMODE ) )
		{
			msg = "godmode OFF\n";
		}
		else
		{
			msg = "godmode ON\n";
		}
		
		gi.SendServerCommand( edict-g_entities, "print \"%s\"", msg );
	}
}

void Player::Kill( Event * )
{
	if ( ( level.time - respawn_time ) < 5.0f )
	{
		return;
	}
	
	flags &= ~FL_GODMODE;
	health = 1.0f;
	Damage( this, this, 10.0f, origin, vec_zero, vec_zero, 0, DAMAGE_NO_PROTECTION, MOD_SUICIDE );
}

void Player::NoTargetCheat( Event * )
{
	const char *msg;
	
	flags ^= FL_NOTARGET;
	if ( !( flags & FL_NOTARGET ) )
	{
		msg = "notarget OFF\n";
	}
	else
	{
		msg = "notarget ON\n";
	}
	
	gi.SendServerCommand( edict-g_entities, "print \"%s\"", msg );
}

//--------------------------------------------------------------
//
// Name:			NoclipCheat
// Class:			Player
//
// Description:		This is the event that puts the player in noclip mode
//
// Parameters:		Event *ev - No params
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::NoclipCheat( Event *	)
{
	const char *msg;
	
	if ( vehicle )
		msg = "Must exit vehicle first\n";
	else if ( getMoveType() == MOVETYPE_NOCLIP )
	{
		setMoveType( MOVETYPE_WALK );
		msg = "noclip OFF\n";
		
		// reset the state machine so that her animations are correct
		SetState("STAND", "STAND");
	}
	else
	{
		client->ps.feetfalling = false;
		movecontrol = MOVECONTROL_USER;
		
		setMoveType( MOVETYPE_NOCLIP );
		msg = "noclip ON\n";
	}
	
	gi.SendServerCommand( edict-g_entities, "print \"%s\"", msg );
}

qboolean Player::GetTagPositionAndOrientation( int tagnum, orientation_t *new_or )
{
	int            i;
	orientation_t  tag_or;
	vec3_t         axis[3];
	
	tag_or = gi.Tag_OrientationEx( edict->s.modelindex,
			CurrentAnim( legs ),
			CurrentFrame( legs ),
			tagnum & TAG_MASK,
			edict->s.scale,
			edict->s.bone_tag,
			edict->s.bone_quat,
			0,
			0,
			1.0f,
			( edict->s.anim & ANIM_BLEND ) != 0,
			( edict->s.torso_anim & ANIM_BLEND ) != 0,
			CurrentAnim( torso ),
			CurrentFrame( torso ),
			0,
			0,
			1.0f
			);
	
	AnglesToAxis( angles, axis );
	VectorCopy( origin, new_or->origin );
	
	for ( i=0;  i<3; i++ )
		VectorMA( new_or->origin, tag_or.origin[i], axis[i], new_or->origin );
	
	MatrixMultiply( tag_or.axis, axis, new_or->axis );
	return true;
}

qboolean Player::GetTagPositionAndOrientation( const str &tagname, orientation_t *new_or )
{
	int            tagnum;
	
	tagnum = gi.Tag_NumForName( edict->s.modelindex, tagname );
	
	if ( tagnum < 0 )
	{
		warning( "Player::GetTagPositionAndOrientation", "Could not find tag \"%s\"", tagname.c_str() );
		return false;
	}
	
	return GetTagPositionAndOrientation( tagnum, new_or );
}

Vector Player::GetAngleToTarget( const Entity *ent, const str &tag, float yawclamp, float pitchclamp, 
		const Vector &baseangles )
{
	assert( ent );
	
	if ( ent )
	{
		Vector         delta,angs;
		orientation_t  tag_or;
		
		int tagnum = gi.Tag_NumForName( edict->s.modelindex, tag.c_str() );
		
		if ( tagnum < 0 )
			return Vector( 0.0f, 0.0f, 0.0f );
		
		GetTagPositionAndOrientation( tagnum, &tag_or );
		
		delta = ent->centroid - tag_or.origin;
		delta.normalize();
		
		angs = delta.toAngles();
		
		//AnglesSubtract( angs, baseangles, angs );
		angs -= baseangles;
		
		angs[PITCH] = AngleNormalize180( angs[PITCH] );
		angs[YAW]   = AngleNormalize180( angs[YAW] );
		
		if ( angs[PITCH] > pitchclamp )
			angs[PITCH] = pitchclamp;
		else if ( angs[PITCH] < -pitchclamp )
			angs[PITCH] = -pitchclamp;
		
		if ( angs[YAW] > yawclamp )
			angs[YAW] = yawclamp;
		else if ( angs[YAW] < -yawclamp )
			angs[YAW] = -yawclamp;
		
		return angs;
	}
	else
	{
		return Vector( 0.0f, 0.0f, 0.0f );
	}
}

void Player::DebugWeaponTags( int controller_tag, Weapon *weapon, const str &weapon_tagname )
{
	int i;
	orientation_t  bone_or, tag_weapon_or, barrel_or, final_barrel_or;
	
	GetTagPositionAndOrientation( edict->s.bone_tag[controller_tag], &bone_or );
	//G_DrawCoordSystem( Vector( bone_or.origin ), Vector( bone_or.axis[0] ), Vector( bone_or.axis[1] ), Vector( bone_or.axis[2] ), 20 );
	
	GetTagPositionAndOrientation( gi.Tag_NumForName( edict->s.modelindex, weapon_tagname ), &tag_weapon_or );
	//G_DrawCoordSystem( Vector( tag_weapon_or.origin ), Vector( tag_weapon_or.axis[0] ), Vector( tag_weapon_or.axis[1] ), Vector( tag_weapon_or.axis[2] ), 40 );
	
	weapon->GetRawTag( "tag_barrel", &barrel_or );
	VectorCopy( tag_weapon_or.origin, final_barrel_or.origin );
	
	for ( i = 0 ; i < 3 ; i++ )
		VectorMA( final_barrel_or.origin, barrel_or.origin[i], tag_weapon_or.axis[i], final_barrel_or.origin );
	
	MatrixMultiply( barrel_or.axis, tag_weapon_or.axis, final_barrel_or.axis );
	//G_DrawCoordSystem( Vector( final_barrel_or.origin ), Vector( final_barrel_or.axis[0] ), Vector( final_barrel_or.axis[1] ), Vector( final_barrel_or.axis[2] ), 80 );
}

Entity const * Player::GetTarget( void ) const
{
	return targetEnemy;
}

bool Player::GetProjectileLaunchAngles( Vector &launchAngles, const Vector &launchPoint, const float initialSpeed, const float gravity ) const
{
	Entity const *target = GetTarget();
	if ( target && targetEnemyLocked)
	{
		const Vector targetPoint( target->centroid );
		
		Trajectory projectileTrajectory( launchPoint, targetPoint, initialSpeed, gravity * -sv_currentGravity->value );
		if ( projectileTrajectory.GetTravelTime() > 0.0f )
		{
			launchAngles.setPitch( projectileTrajectory.GetLaunchAngle() );

			Vector direction( targetPoint - launchPoint );
			direction.z = 0.0f;
			direction.normalize();

			launchAngles.setYaw( direction.toYaw() );
			launchAngles.setRoll( 0.0f );
			return true;
		}

	}
	return false;
}

void Player::AcquireTarget( void )
{
	targetEnemyLocked = false;
	
	if ( GetTarget() )
	{
		GetTarget()->edict->s.eFlags &= ~PMF_ENEMY_TARGETED;
	}
	
	// Find a right hand target ( might be the same one )
	
	Weapon *weapon = GetActiveWeapon( WEAPON_RIGHT );
	if ( ! (weapon && weapon->autoAimTargetSelectionAngle) )
	{
		weapon = GetActiveWeapon( WEAPON_LEFT );
	}
	if ( weapon && weapon->autoAimTargetSelectionAngle )
	{
		Entity *newTarget = FindClosestEntityInRadius( weapon->autoAimTargetSelectionAngle, 170.0f, weapon->GetMaxRange() );
		targetEnemy = newTarget;
		if ( newTarget )
		{
			
			if ( FindClosestEntityInRadius( weapon->autoAimLockonAngle, 170.0f, weapon->GetMaxRange() ) )
			{
				targetEnemyLocked = true;
				targetEnemy->edict->s.eFlags |= PMF_ENEMY_TARGETED;
			}
			return;
		}
	}

}

void Player::AutoAim( void )
{
	if ( deadflag )
		return;
	
	// Check for targets in the FOV
	AcquireTarget();

	// Update Crosshair
	if ( _targetSelectedHighlight )
	{
		_targetSelectedHighlight->hideModel();
	}

	if ( _targetLockedHighlight )
	{
		_targetLockedHighlight->hideModel();
	}

	EntityPtr currentHighlight = _targetSelectedHighlight;
	if ( targetEnemyLocked )
	{
		currentHighlight = _targetLockedHighlight;
	}

	if ( currentHighlight && !level.cinematic)
	{
		if ( !GetTarget() )
		{
			return;
		}
		Weapon *weapon = GetActiveWeapon( WEAPON_RIGHT );
		if ( !(weapon && weapon->crosshair) )
		{
			weapon = GetActiveWeapon( WEAPON_LEFT );
		}
		if ( weapon && weapon->crosshair )
        {
			Vector newCrosshairLocation( GetTarget()->origin );
			currentHighlight->setOrigin( newCrosshairLocation );
			currentHighlight->showModel();
		}

	}
}

void Player::CheckReloadWeapons( void )
{
	Weapon *weap;
	
	weap = GetActiveWeapon( WEAPON_DUAL );

	if ( weap )
	{
		weap->CheckReload();
	}
	else
	{
		weap = GetActiveWeapon( WEAPON_LEFT );
		if ( weap )
		{
			weap->CheckReload();
		}
		
		weap = GetActiveWeapon( WEAPON_RIGHT );
		if ( weap )
		{
			weap->CheckReload();
		}
	}
}


void Player::GibEvent( Event *ev )
{
	qboolean hidemodel;
	
	hidemodel = !ev->GetInteger( 1 );
	
	if ( com_blood->integer )
	{
		if ( hidemodel )
		{
			gibbed = true;
			takedamage = DAMAGE_NO;
			setSolidType( SOLID_NOT );
			hideModel();
		}
		
		CreateGibs( this, health, 0.75f, 3 );
	}
}

void Player::GotKill( Event * )
{
}

/* void Player::SetPowerupTimer
   (
   Event *ev
   )

   {
   Event *event;

   poweruptimer = ev->GetInteger( 1 );
   poweruptype  = (powerup_t)ev->GetInteger( 2 );
   event = new Event( EV_Player_UpdatePowerupTimer );
   PostEvent ( event, 1.0f );

	if ( p_heuristics )
		p_heuristics->IncrementItemsPickedUp();	
   } */

/* void Player::UpdatePowerupTimer
   (
   Event *ev
   )

   {
   poweruptimer -= 1;
   if ( poweruptimer > 0 )
      {
      Event *event = new Event( EV_Player_UpdatePowerupTimer );
		PostEvent ( event, 1.0f );
      }
   else
      {
		// Reset any flags as necessary, powerup is done
		if ( poweruptype == POWERUP_STEALTH && (flags & FL_NOTARGET) )
			flags ^= FL_NOTARGET;
		if ( poweruptype == POWERUP_PROTECTION && (flags & FL_GODMODE) )
			flags ^= FL_GODMODE;

		if ( poweruptype == POWERUP_ACCURACY )
			{
			Weapon *weap;
			weap = GetActiveWeapon( WEAPON_DUAL );
			// Tell the weapon we lost the accuracy powerup
			if ( weap )
				weap->SetAccuracyPowerup( false );
			}

      poweruptype = POWERUP_NONE;
      }
   } */

void Player::ChangeMusic( const char * current, const char * fallback, qboolean force )
{
	int current_mood_num;
	int fallback_mood_num;
	
	music_forced = force;
	if ( str( current ) == "normal" )
	{
		music_forced = false;
	}

	// We no longer let any music be forced
	//music_forced = false;
	
	// zero out action_level so that we do get a change
	//
	action_level = 0;
	
	if ( current )
	{
		current_mood_num = MusicMood_NameToNum( current );
		if ( current_mood_num < 0 )
		{
			gi.DPrintf( "current music mood %s not found", current );
		}
		else
		{
			music_current_mood = current_mood_num;
		}
	}
	
	if ( fallback )
	{
		fallback_mood_num = MusicMood_NameToNum( fallback );
		if ( fallback_mood_num < 0 )
		{
			gi.DPrintf( "fallback music mood %s not found", fallback );
			fallback = NULL;
		}
		else
		{
			music_fallback_mood = fallback_mood_num;
		}
	}
}

void Player::UseDualWield( Event * )
{
	// This is triggered by the state machine.
	// If there is a weapon in the dual wield list, use it, then remove it from the list.
	if ( dual_wield_weaponlist.NumObjects() )
	{
		WeaponSetItem *dw;
		
		dw = dual_wield_weaponlist.ObjectAt( 1 );
		
		useWeapon( dw->name, dw->hand );
		dual_wield_weaponlist.RemoveObjectAt( 1 );
		delete dw;
	}
	else
	{
		dual_wield_active = false;  // We are done wielding all the weapons
	}
}

void Player::DualWield( Event *ev )
{
	str      leftweap, rightweap;
	Weapon   *leftactweap, *rightactweap, *dualactweap;
	
	leftweap  = ev->GetString( 1 );
	rightweap = ev->GetString( 2 );
	
	// Set the putaway flags on any active weapons
	leftactweap  = GetActiveWeapon( WEAPON_LEFT );
	rightactweap = GetActiveWeapon( WEAPON_RIGHT );
	dualactweap  = GetActiveWeapon( WEAPON_DUAL );
	
	// Check for any dual handed weapon being out, and mark it for putaway
	if ( dualactweap )
	{
		dualactweap->SetPutAway( true );
	}
	
	// if the left and right weapons are already out, then holster them both
	if (
        ( leftactweap && !leftweap.icmp( leftactweap->getName() ) ) &&
        ( rightactweap && !rightweap.icmp( rightactweap->getName() ) )
		)
	{
		leftactweap->SetPutAway( true );
		rightactweap->SetPutAway( true );
		return;
	}
	
	WeaponSetItem *dualweap;
	
	// Putaway the old weapons, and add the new ones to the dual_wield list
	if ( !leftactweap )
	{
		dualweap = new WeaponSetItem;
		dualweap->name = leftweap;
		dualweap->hand = WEAPON_LEFT;
		dual_wield_weaponlist.AddObject( dualweap );
	}
	else if ( leftweap.icmp( leftactweap->getName() ) )
	{
		leftactweap->SetPutAway( true );
		
		dualweap = new WeaponSetItem;
		dualweap->name = leftweap;
		dualweap->hand = WEAPON_LEFT;
		dual_wield_weaponlist.AddObject( dualweap );
	}
	
	if ( !rightactweap )
	{
		dualweap = new WeaponSetItem;
		dualweap->name = rightweap;
		dualweap->hand = WEAPON_RIGHT;
		dual_wield_weaponlist.AddObject( dualweap );
	}
	else if ( rightweap.icmp( rightactweap->getName() ) )
	{
		rightactweap->SetPutAway( true );
		
		dualweap = new WeaponSetItem;
		dualweap->name = rightweap;
		dualweap->hand = WEAPON_RIGHT;
		dual_wield_weaponlist.AddObject( dualweap );
	}
	
	dual_wield_active = true;
}

void Player::NextPainTime( Event *ev )
{
	nextpaintime = level.time + ev->GetFloat( 1 );
	pain_type    = MOD_NONE;
	pain         = 0;
}

qboolean Player::WeaponsOut( void )
{
	return ( GetActiveWeapon( WEAPON_LEFT ) || GetActiveWeapon( WEAPON_RIGHT ) || GetActiveWeapon( WEAPON_DUAL ) );
}

qboolean Player::IsDualWeaponActive( void )
{
	if(GetActiveWeapon( WEAPON_LEFT ) || GetActiveWeapon( WEAPON_RIGHT ))
	{
		return qfalse;
	}
	
	return qtrue;
}


void Player::Holster( qboolean putaway )
{
//	if(client->ps.pm_flags & PMF_DISABLE_INVENTORY)
//		return;

	Weapon   *leftWeap, *rightWeap, *dualWeap;
	
	leftWeap  = GetActiveWeapon( WEAPON_LEFT );
	rightWeap = GetActiveWeapon( WEAPON_RIGHT );
	dualWeap  = GetActiveWeapon( WEAPON_DUAL );
	
	// Holster
	if ( leftWeap || rightWeap || dualWeap )
	{
		if ( putaway )
		{
			if ( leftWeap )
            {
				leftWeap->SetPutAway( true );
				holsteredWeapons[WEAPON_LEFT] = leftWeap;
            }
			if ( rightWeap )
            {
				rightWeap->SetPutAway( true );
				holsteredWeapons[WEAPON_RIGHT] = rightWeap;
            }
			if ( dualWeap )
            {
				dualWeap->SetPutAway( true );
				holsteredWeapons[WEAPON_DUAL] = dualWeap;
            }
			
			// Set a level var so the script can know if the player is going to holster
			levelVars.SetVariable( "holster_active", 1 );
		}
	}
	else
	{
		if ( !putaway )
		{
			// Unholster
			if ( holsteredWeapons[WEAPON_DUAL] )
            {
				useWeapon( holsteredWeapons[WEAPON_DUAL], WEAPON_DUAL );
            }
			else if ( holsteredWeapons[WEAPON_LEFT] && holsteredWeapons[WEAPON_RIGHT] )
            {
				Event *ev1;
				
				ev1 = new Event( EV_Player_DualWield );
				ev1->AddString( holsteredWeapons[WEAPON_LEFT]->getName() );
				ev1->AddString( holsteredWeapons[WEAPON_RIGHT]->getName() );
				ProcessEvent( ev1 );
            }
			else if ( holsteredWeapons[WEAPON_RIGHT] )
            {
				useWeapon( holsteredWeapons[WEAPON_RIGHT], WEAPON_RIGHT );
            }
			else if ( holsteredWeapons[WEAPON_LEFT] )
            {
				useWeapon( holsteredWeapons[WEAPON_LEFT], WEAPON_LEFT );
            }
			
			holsteredWeapons[WEAPON_LEFT]  = NULL;
			holsteredWeapons[WEAPON_RIGHT] = NULL;
			holsteredWeapons[WEAPON_DUAL]  = NULL;
			// Set a level var to let the script know there is no holstering
			levelVars.SetVariable( "holster_active", 0 );
		}
	}
}

void Player::SafeHolster( qboolean putaway )
{
	if ( WeaponsOut() )
	{
		if ( putaway )
		{
			weapons_holstered_by_code = true;
			Holster( true );
		}
	}
	else
	{
		if ( putaway )
		{
			if ( !fakePlayer_active )
            {
				WeaponsHolstered();
            }
		}
		else
		{
			if ( weapons_holstered_by_code )
            {
				weapons_holstered_by_code = false;
				Holster( false );
            }
		}
	}
}

void Player::WeaponsNotHolstered( void )
{
}

void Player::WeaponsHolstered( void )
{
}

void Player::HolsterToggle( Event * )
{
	if ( WeaponsOut() )
	{
		Holster( true );
	}
	else
	{
		Holster( false );
	}
}

void Player::Holster( Event *ev )
{

	SafeHolster( ev->GetBoolean( 1 ) );
}

void Player::WeaponCommand( Event *ev )
{
	weaponhand_t   hand;
	Weapon         *weap;
	int            i;
	
	if ( ev->NumArgs() < 2 )
		return;
	
	hand = WeaponHandNameToNum( ev->GetString( 1 ) );
	weap = GetActiveWeapon( hand );
	
	if ( !weap )
		return;
	
	Event *e;
	e = new Event( ev->GetToken( 2 ) );
	
	for( i=3; i<=ev->NumArgs(); i++ )
		e->AddToken( ev->GetToken( i ) );
	
	weap->ProcessEvent( e );
}

void Player::ActivateDualWeapons( Event * )
{
	int i;
	
	Weapon *weapon = 0;
	for ( i=dual_wield_weaponlist.NumObjects(); i>=1; i-- )
	{
		WeaponSetItem   *dw;
		
		dw = dual_wield_weaponlist.ObjectAt( i );
		
		weapon = ( Weapon * )FindItem( dw->name, weapon );
		
		// Check to see if player has the weapon
		if ( !weapon )
		{
			warning( "Player::ActivateDualWeapons", "Player does not have weapon %s", dw->name.c_str() );
			return;
		}
		
		ChangeWeapon( weapon, dw->hand );
		dual_wield_weaponlist.RemoveObjectAt( i );
		delete dw;
	}
	
	// Clear out the newActiveWeapon
	ClearNewActiveWeapon();
	
	// Clear out the holstered weapons
	holsteredWeapons[WEAPON_LEFT]  = NULL;
	holsteredWeapons[WEAPON_RIGHT] = NULL;
	holsteredWeapons[WEAPON_DUAL]  = NULL;
	
	// let the player know that our weapons are not holstered
	WeaponsNotHolstered();
}

void Player::ResetHaveItem( Event *ev )
{
	str fullname;
	ScriptVariable * var;
	
	fullname = str( "playeritem_" ) + ev->GetString( 1 );
	
	var = gameVars.GetVariable( fullname.c_str() );
	
	if ( var )
		var->setIntValue( 0 );
}

void Player::ReceivedItem( Item * item )
{
	qboolean forced;
	qboolean first;
	str fullname;
	str dialog;
	str anim;
	ScriptVariable * var;
	
	//
	// set our global game variables
	//
	
	if ( item->isSubclassOf( Weapon ) )
	{
		setItemText( item->getIcon(), va( "$$PickedUpThe$$ $$Weapon-%s$$\n", item->getName().c_str() ) );
		//gi.centerprintf ( edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$PickedUpThe$$ $$%s$$\n", item->getName() );
	}
	else if ( item->getAmount() > 1 )
	{
		if ( item->getName() == "health" )  // I know this is horrible :(
			setItemText( item->getIcon(), va( "$$PickedUp$$ %d $$Item-%s$$\n", (int)item->getAmount(), item->getName().c_str() ) );
			//gi.centerprintf ( edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$PickedUp$$ %d %s\n", (int)item->getAmount(), item->getName() );
		else
			setItemText( item->getIcon(), va( "$$PickedUp$$ %d $$Item-%s$$s\n", (int)item->getAmount(), item->getName().c_str() ) );
			//gi.centerprintf ( edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$PickedUp$$ %d %ss\n", (int)item->getAmount(), item->getName() );
	}
	else
	{
		setItemText( item->getIcon(), va( "$$PickedUpThe$$ $$Item-%s$$\n", item->getName().c_str() ) );
		//gi.centerprintf ( edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$PickedUpThe$$ %s\n", item->getName() );
	}
	
	fullname = str( "playeritem_" ) + item->getName();
	
	first = true;
	
	var = gameVars.GetVariable( fullname.c_str() );
	if ( !var )
	{
		gameVars.SetVariable( fullname.c_str(), 1 );
	}
	else
	{
		int amount;
		
		amount = var->intValue() + 1;
		var->setIntValue( amount );
		//
		// if we just received it, let the player know
		//
		if ( amount > 1 )
		{
			first = false;
		}
	}
	
	var = levelVars.GetVariable( fullname.c_str() );
	if ( !var )
	{
		levelVars.SetVariable( fullname.c_str(), 1 );
	}
	else
	{
		int amount;
		
		amount = var->intValue() + 1;
		var->setIntValue( amount );
	}
	
	if ( item->IsItemCool( &dialog, &anim, &forced ) )
	{
		if ( first || forced )
		{
			cool_item = item;
			cool_dialog = dialog;
			cool_anim = anim;
		}
	}
}

void Player::RemovedItem( Item * item )
{
	str fullname;
	ScriptVariable * var;
	
	//
	// set our global game variables if client
	//
	
	fullname = str( "playeritem_" ) + item->getName();
	
	var = levelVars.GetVariable( fullname.c_str() );
	if ( var )
	{
		int amount;
		
		amount = var->intValue() - 1;
		if ( amount < 0 )
			amount = 0;
		var->setIntValue( amount );
	}
	
	var = gameVars.GetVariable( fullname.c_str() );
	if ( var )
	{
		int amount;
		
		amount = var->intValue() - 1;
		if ( amount < 0 )
			amount = 0;
		var->setIntValue( amount );
	}
}

void Player::AmmoAmountChanged( Ammo * ammo, int ammo_in_clip )
{
	str fullname;
	ScriptVariable * var;
	
	//
	// set our level variables
	//
	fullname = str( "playerammo_" ) + ammo->getName();
	
	var = levelVars.GetVariable( fullname.c_str() );
	if ( !var )
	{
		levelVars.SetVariable( fullname.c_str(), ammo->getAmount() + ammo_in_clip );
	}
	else
	{
		var->setIntValue( ammo->getAmount() + ammo_in_clip );
	}
}


void Player::SetDamageMultiplier( Event *ev )
{
	damage_multiplier = ev->GetFloat( 1 );
}

void Player::SetTakePain( Event *ev )
{
	take_pain = ev->GetBoolean( 1 );
}

void Player::Gib( void )
{
	/* str gib_name;
	int number_of_gibs;
	float scale;
	Entity *ent;
	str real_gib_name;
	
	if ( !com_blood->integer )
		return;
	
	gib_name       = "fx_rgib";
	number_of_gibs = 5;
	scale          = 1.3;
	
	// Spawn the gibs
	real_gib_name = gib_name;
	real_gib_name += number_of_gibs;
	real_gib_name += ".tik";
	
	ent = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
	ent->setModel( real_gib_name.c_str() );
	ent->setScale( scale );
	ent->setOrigin( centroid );
	ent->animate->RandomAnimate( "idle" );
	ent->PostEvent( EV_Remove, 1.0f );
	
	this->hideModel();
	Sound( "snd_decap", CHAN_BODY, 1.0f, 300.0f );
	gibbed = true; */
}

void Player::ArmorDamage( Event *ev )
{
	float oldHealth;

	::Damage damage(ev);
	
	// Quick dirty hack to do no damage when you have the shield up.
	if ( shield_active )
	{
		// Code to be implemented soon.
		Weapon *weapon = GetActiveWeapon(WEAPON_RIGHT);
		if ( !weapon )
			return;
		
		Vector attack_angle;
		float yaw_diff;
		attack_angle = damage.attacker->angles;
		yaw_diff = angles[YAW] - attack_angle[YAW] + 180.0f;
		yaw_diff = AngleNormalize180( yaw_diff );
		if ( ( yaw_diff > -45.0f ) && ( yaw_diff < 45.0f ) )
		{
			int tagnum = 0;
			tagnum = gi.Tag_NumForName( weapon->edict->s.modelindex, "tag_swipe1" );
			if ( tagnum >= 0)
			{
				Vector pos, pos2, sparkpos;
				weapon->GetActorMuzzlePosition(&pos, NULL, NULL, NULL, "tag_swipe1");
				weapon->GetActorMuzzlePosition(&pos2, NULL, NULL, NULL, "tag_swipe2");
				sparkpos = (pos + pos2) / 2.0f; // Spark is halfway between the two points
				WeaponEffectsAndSound( weapon, "Parry", sparkpos );
			}
			
			if ( damage.attacker->isSubclassOf( Sentient ) )
			{
				Sentient *sent = ( Sentient * )damage.attacker;
				sent->SetAttackBlocked( true );
			}
			
			//attack_blocked = true;
			return;
		}
	}
	
	if ( _powerup )
		damage.damage = _powerup->getDamageTaken( damage.attacker, damage.damage, damage.meansofdeath );
	
	if ( _rune )
		damage.damage = _rune->getDamageTaken( damage.attacker, damage.damage, damage.meansofdeath );
	
	if ( damage.meansofdeath != MOD_FALLING )
	{
		GameplayManager *gpm;
		float damageMultiplier;
		int skillLevel;
		
		skillLevel = getSkill();

		gpm = GameplayManager::getTheGameplayManager();
		
		if ( gpm->hasObject( "SkillLevel-PlayerDamage" ) )
		{
			if ( skillLevel == 0 )
				damageMultiplier = gpm->getFloatValue( "SkillLevel-PlayerDamage", "Easy" );
			else if ( skillLevel == 1 )
				damageMultiplier = gpm->getFloatValue( "SkillLevel-PlayerDamage", "Normal" );
			else if ( skillLevel == 2 )
				damageMultiplier = gpm->getFloatValue( "SkillLevel-PlayerDamage", "Hard" );
			else
				damageMultiplier = gpm->getFloatValue( "SkillLevel-PlayerDamage", "VeryHard" );
			
			
			damage.damage *= damageMultiplier;
		}
	}

	oldHealth = health;
	
	Sentient::ArmorDamage(damage);
	(void)oldHealth;
}

void Player::DeadBody( Event * )
{
	// Spawn a dead body at the spot
	Body *body;
	int surfaceNum;
	
	if ( ( pain_type == MOD_VAPORIZE ) || ( pain_type == MOD_VAPORIZE_COMP ) || 
		( pain_type == MOD_VAPORIZE_DISRUPTOR ) || ( pain_type == MOD_VAPORIZE_PHOTON ) || ( pain_type == MOD_SNIPER ))
		return;
	
	body = new Body;
	
	if ( gibbed )
		return;
	
	body->setModel( this->model );
	body->ProcessInitCommands( body->edict->s.modelindex );
	body->edict->s.anim        = this->edict->s.anim;
	body->edict->s.frame       = this->edict->s.frame;
	
	//body->edict->s.torso_anim  = this->edict->s.anim;
	//body->edict->s.torso_frame = this->edict->s.frame;
	
	body->edict->s.torso_anim  = this->edict->s.torso_anim;
	body->edict->s.torso_frame = this->edict->s.torso_frame;
	body->edict->s.scale       = this->edict->s.scale;
	
	body->setOrigin( this->origin );
	body->setAngles( this->angles );

	// Copy over all of the surface data from the player to the body

	for( surfaceNum = 0 ; surfaceNum < numsurfaces ; surfaceNum++ )
	{
		body->edict->s.surfaces[ surfaceNum ] = edict->s.surfaces[ surfaceNum ];
	}
}

void Player::FireWeapon( Event *ev )
{	
	Sentient::FireWeapon(ev);
}

void Player::ReleaseFireWeapon( Event *ev )
{
	Sentient::ReleaseFireWeapon(ev);
}

void Player::SetAimType( Event *ev )
{
	Weapon* weapon = 0;
	weapon = GetActiveWeapon( WEAPON_DUAL );
	if (!weapon )
		return;
	
	// Forward the event to the weapon itself
	weapon->SetAimType( ev );
}

void Player::ReloadWeapon( Event * )
{
	Weapon* weapon = 0;
	weapon = GetActiveWeapon( WEAPON_DUAL );
	if (!weapon )
		return;
	
	// Reload
	weapon->ForceReload();
}

void Player::AnimateWeapon( Event *ev )
{
	Weapon* weapon = 0;
	weaponhand_t hand = WEAPON_DUAL;
	bool animatingFlag = true;
	
	if ( ev->NumArgs() > 1 )
		hand = WeaponHandNameToNum(ev->GetString( 2 ));
	
	if ( ev->NumArgs() > 2 )
		animatingFlag = ev->GetBoolean( 3 );
	
	weapon = GetActiveWeapon( hand );
	if ( !weapon )
		return;
	
	weapon->playAnim( ev->GetString( 1 ), animatingFlag );
}

void Player::SwitchWeaponMode( Event * )
{
	Weapon* weapon = 0;
	weapon = GetActiveWeapon( WEAPON_DUAL );
	if (!weapon )
		return;
	
	// Switch Modes
	weapon->SwitchMode();
}

void Player::ProjDetonate(Event *ev)
{
	if ( ev->NumArgs() > 0 )
		projdetonate = ev->GetBoolean(1);
}

void Player::SetProjDetonate(qboolean value)
{
	projdetonate = value;
}

qboolean Player::GetProjDetonate()
{
	Weapon *weapon;

	if ( projdetonate )
		return true;

	weapon = GetActiveWeapon( WEAPON_DUAL );

	if ( !weapon )
		return false;

	if ( ( weapon->GetFireType( FIRE_MODE1 ) == FT_TRIGGER_PROJECTILE ) && ( isButtonDown( BUTTON_ATTACKLEFT ) ) )
		return true;

	if ( ( weapon->GetFireType( FIRE_MODE2 ) == FT_TRIGGER_PROJECTILE ) && ( isButtonDown( BUTTON_ATTACKRIGHT ) ) )
		return true;

	return false;
}

//----------------------------------------------------------------
// Name:			MeleeEvent
// Class:			Player
//
// Description:		Performs a weaponless melee attack.
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::MeleeEvent( Event *ev )
{
	Vector melee_pos;
	Vector melee_end;
	float damage = 20;
	str means_of_death_string;
	meansOfDeath_t attack_means_of_death;
	float knockback;
	
	// Get all of the parameters
	
	if ( ev->NumArgs() > 0 )
		damage = ev->GetFloat( 1 );
	
	if ( ev->NumArgs() > 1 )
		means_of_death_string = ev->GetString( 2 );
	
	if ( ev->NumArgs() > 2 )
		knockback = ev->GetFloat( 3 );
	else
		knockback = damage * 8.0f;
	
	melee_pos = centroid;
	melee_end = centroid + Vector( orientation[0] ) * 96.0f;
	
	if ( means_of_death_string.length() > 0 )
		attack_means_of_death = (meansOfDeath_t)MOD_NameToNum( means_of_death_string );
	else
		attack_means_of_death = MOD_CRUSH;
	
	// Do the actual attack
	MeleeAttack( melee_pos, melee_end, damage, this, attack_means_of_death, 15.0f, -45.0f, 45.0f, knockback );
}

//----------------------------------------------------------------
// Name:			MeleeDamageStart
// Class:			Player
//
// Description:		Sets flags to perform melee damage with the weapon
//					in the hand specified (defaults to right hand)
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::MeleeDamageStart( Event *ev )
{
	Weapon *weapon;
	weaponhand_t hand = WEAPON_RIGHT;
	
	if ( ev->NumArgs() > 0 )
		hand = WeaponHandNameToNum(ev->GetString( 1 ));
	
	weapon = GetActiveWeapon( hand );
	if ( !weapon )
		return;
	
	// Make sure the tags are there on the weapon, or it will crash.
	int tag_num = 0;
	tag_num += gi.Tag_NumForName( weapon->edict->s.modelindex, "tag_swipe1" );
	tag_num += gi.Tag_NumForName( weapon->edict->s.modelindex, "tag_swipe2" );
	if ( tag_num < 0 )
		return;
	
	weapon->ClearMeleeVictims();
	if ( hand == WEAPON_RIGHT )
		meleeAttackFlags |= MELEE_ATTACK_RIGHT;
	if ( hand == WEAPON_LEFT )
		meleeAttackFlags |= MELEE_ATTACK_LEFT;
}

//----------------------------------------------------------------
// Name:			MeleeDamageEnd
// Class:			Player
//
// Description:		Stops doing damage with the melee weapon in the hand
//					specified.
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::MeleeDamageEnd( Event *ev )
{	
	weaponhand_t hand = WEAPON_RIGHT;
	
	if ( ev->NumArgs() > 0 )
		hand = WeaponHandNameToNum(ev->GetString( 1 ));
	
	if ( hand == WEAPON_RIGHT )
		meleeAttackFlags &= ~MELEE_ATTACK_RIGHT;
	if ( hand == WEAPON_LEFT )
		meleeAttackFlags &= ~MELEE_ATTACK_LEFT;
}

//----------------------------------------------------------------
// Name:			ClearIncomingMelee
// Class:			Player
//
// Description:		Clears the incoming melee flag
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::ClearIncomingMelee(Event *)
{
	incomingMeleeAttack = false;
}

//----------------------------------------------------------------
// Name:			AddMeleeAttacker
// Class:			Player
//
// Description:		Adds the entity to the melee attacker container
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::AddMeleeAttacker( Event *ev)
{
	Entity *ent = ev->GetEntity( 1 );
	meleeAttackerList.AddUniqueObject( ent );
}

//
// Powerup stuff
//

void Player::addPowerupEffect( PowerupBase *powerup )
{
	str modelName;
	str tagName;
	float modelRemoveTime;
	str shaderName;

	if ( !powerup )
		return;

	// Attach a model to the player if necessary

	powerup->getModelToAttachOnUse( modelName, tagName, modelRemoveTime );

	if ( modelName.length() > 0 )
	{
		Event *attachModel;

		attachModel = new Event( EV_AttachModel );

		attachModel->AddString( modelName );
		attachModel->AddString( tagName );
		attachModel->AddFloat( 1.0f );
		attachModel->AddString( "" );
		attachModel->AddInteger( 0 );
		attachModel->AddFloat( modelRemoveTime );

		ProcessEvent( attachModel );
	}
}

void Player::removePowerupEffect( PowerupBase *powerup )
{
	str modelName;
	str tagName;
	float modelRemoveTime;
	str shaderName;

	if ( !powerup )
		return;

	// Remove the attached model from the player if attached before

	powerup->getModelToAttachOnUse( modelName, tagName, modelRemoveTime );

	if ( modelName.length() > 0 )
	{
		Event *removeAttachedModel;

		removeAttachedModel = new Event( EV_RemoveAttachedModel );
		
		removeAttachedModel->AddString( tagName );
		removeAttachedModel->AddFloat( 0.0f );
		removeAttachedModel->AddString( modelName );

		ProcessEvent( removeAttachedModel );
	}

	// Remove the custom shader from the player if set before

	powerup->getShaderToDisplayOnUse( shaderName );

	if ( shaderName.length() > 0 )
	{
		clearCustomShader( shaderName.c_str() );
	}
}

void Player::setPowerup( Powerup *powerup )
{
	// If this is the same powerup type, stack them

	if ( _powerup && powerup && ( _powerup->getName() == powerup->getName() ) && _powerup->canStack() && powerup->canStack() )
	{
		float newTimeLeft;
		newTimeLeft = _powerup->getTimeLeft() + powerup->getTimeLeft();
		_powerup->setTimeLeft( newTimeLeft );
	}
	else
	{
		removePowerup();

		CancelEventsOfType( EV_Player_RemovePowerup );

		_powerup = powerup;

		if ( !_powerup )
			return;

		addPowerupEffect( _powerup );
	}

	setItemText( _powerup->getIcon(), va( "$$Using$$ $$Item-%s$$", _powerup->getName().c_str() ) );
	//gi.centerprintf ( edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$Using$$ %s", _powerup->getRealName() );
}

void Player::removePowerup( void )
{
	if ( _powerup )
	{
		removePowerupEffect( _powerup );

		delete _powerup;
		_powerup = NULL;
	}
}

void Player::removePowerupEvent( Event * )
{
	removePowerup();
}

void Player::dropPowerup( void )
{
	if ( _powerup )
	{
		if ( _powerup->canDrop() )
		{
			_powerup->spawn( centroid );
		}

		removePowerup();
	}
}

//
// Rune stuff
//

bool Player::hasRune( void )
{
	if ( _rune )
		return true;
	else
		return false;
}

void Player::setRune( Rune *rune )
{
	removeRune();

	_rune = rune;

	if ( !_rune )
		return;

	addPowerupEffect( _rune );

	// Tell the player they are now using this rune

	setItemText( rune->getIcon(), va( "$$Using$$ $$Item-%s$$", _rune->getName().c_str() ) );
	//gi.centerprintf ( edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$Using$$ %s", _rune->getRealName() );
}

void Player::removeRune( void )
{
	if ( _rune )
	{
		removePowerupEffect( _rune );

		delete _rune;
		_rune = NULL;
	}
}

//
// Holdable item stuff
//

void Player::setHoldableItem( HoldableItem *holdableItem )
{
	removeHoldableItem();

	_holdableItem = holdableItem;
}

void Player::removeHoldableItem( void )
{
	if ( _holdableItem )
	{
		_holdableItem->PostEvent( EV_Remove, 0.0f );

		_holdableItem = NULL;
	}
}

void Player::useHoldableItem( void )
{
	if ( _holdableItem )
	{
		if ( _holdableItem->use() )
		{
			// Must check again if holdable item exists, because use might have caused the holdable item to be destroyed

			if ( _holdableItem )
			{
				addPowerupEffect( _holdableItem );

				setItemText( _holdableItem->getIcon(), va( "$$Used$$ $$Item-%s$$", _holdableItem->getName().c_str() ) );
				//gi.centerprintf ( edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$Using$$ $$Item-%s$$", _holdableItem->getName() );
				removeHoldableItem();
			}
		}
	}
}

HoldableItem* Player::getHoldableItem( void )
{
	return _holdableItem;
}

float Player::getDamageDone( float damage, int meansOfDeath, bool inMelee )
{
	float damageDone;


	damageDone = damage;

	if ( inMelee )
		damageDone *= damage_multiplier;

	if ( _powerup )
		damageDone = _powerup->getDamageDone( damageDone, meansOfDeath );

	if ( _rune )
		damageDone = _rune->getDamageDone( damageDone, meansOfDeath );
	
	return damageDone;
}

meansOfDeath_t Player::changetMeansOfDeath( meansOfDeath_t meansOfDeath )
{
	meansOfDeath_t realMeansOfDeath;

	realMeansOfDeath = meansOfDeath;

	if ( _powerup )
		realMeansOfDeath = _powerup->changetMeansOfDeath( realMeansOfDeath );

	if ( _rune )
		realMeansOfDeath = _rune->changetMeansOfDeath( realMeansOfDeath );

	if ( _finishActor && _doingFinishingMove )
		realMeansOfDeath = MOD_REDEMPTION; // Finishing move MOD... oh sweet irony

	return realMeansOfDeath;
}

void Player::dropRune( Event * )
{
	if ( _rune )
	{
		dropRune();
	}
}

void Player::dropRune( void )
{
	if ( _rune )
	{
		setItemText( _rune->getIcon(), va( "$$Dropping$$ $$Item-%s$$", _rune->getName().c_str() ) );
		//gi.centerprintf ( edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$Dropping$$ $$Item-%s$$", _rune->getName() );

		_rune->spawn( centroid );

		removeRune();
	}
	else
	{
	}
}

//----------------------------------------------------------------
// Name:			setCanTransferEnergy
// Class:			Player
//
// Description:		Makes the player allowed to transfer energy from ammo to armor
//
// Parameters:		Event *
//
// Returns:			none
//----------------------------------------------------------------

void Player::setCanTransferEnergy( Event * )
{
	_canTransferEnergy = true;
}

//----------------------------------------------------------------
// Name:			transferEnergy
// Class:			Player
//
// Description:		Transfers some energy from ammo to the armor
//
// Parameters:		none
//
// Returns:			none
//----------------------------------------------------------------

void Player::transferEnergy( void )
{
	Event *armorEvent;

	// Make sure we are allowed to transfer energy

	if ( !_canTransferEnergy )
		return;

	// Make sure enough time has gone by to transfer more energy

	if ( _nextEnergyTransferTime > level.time )
		return;

	_nextEnergyTransferTime = level.time + level.frametime;

	// Make sure we have enough energy

	if ( AmmoCount( "Plasma" ) < 1 )
		return;

	// Make sure we still need more armor

	if ( GetArmorValue() >= 100 )
		return;

	// Give ourselves a little bit of armor

	armorEvent = new Event( EV_Sentient_GiveArmor );

	armorEvent->AddString( "BasicArmor" );
	armorEvent->AddFloat( 1.0f );

	ProcessEvent( armorEvent );	

	// Use up some energy

	UseAmmo( "Plasma", 1 );
}

//--------------------------------------------------------------
//
// Name:			AdvancedMeleeAttack
// Class:			Player
//
// Description:		Gets the waepon in the hand specified and calls
//					it's AdvancedMeleeAttack function.
//
// Parameters:		weaponhand_t hand -- weapon hand
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::AdvancedMeleeAttack(weaponhand_t hand)
{
	Weapon *weapon;
	bool	critical = false ;

	if ( hand == WEAPON_ERROR )
		return;

	weapon = GetActiveWeapon( hand );
	if ( !weapon )
		return;

	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	if ( gpm->hasProperty( "CurrentPlayer.Criticals", "value" ) )
	{
		float criticalSkill			= gpm->getFloatValue( "CurrentPlayer.Criticals", "value" );
		float criticalBaseChance	= gpm->getFloatValue( "Criticals", "baseChance" );
		float criticalChance		= criticalSkill * criticalBaseChance ;
		if ( G_Random() < criticalChance )
		{
			critical = true ;
		}
	}

	weapon->AdvancedMeleeAttack("tag_swipe1", "tag_swipe2", critical );
}


//-----------------------------------------------------
//
// Name:		SetDisableUseWeapon
// Class:		Player
//
// Description:	Can disable the use of a new weapon
//
// Parameters:	ev - the event that sets the disableUseWeapon
//
// Returns:		None
//-----------------------------------------------------
void Player::setDisableUseWeapon( Event* ev)
{
	if(ev->NumArgs() > 0)
	{
		_disableUseWeapon = ev->GetBoolean(1);
	}
	else
	{
		_disableUseWeapon = true;
	}


	Com_Printf("DisableUseWeapon %d", _disableUseWeapon);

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
void Player::setDisableInventory( Event* ev )
{
	if(ev->NumArgs() > 0)
	{
		disableInventory();
		return;
	}
	else if( ev->GetFloat(1))
	{
		enableInventory();
		return;
	}

	disableInventory();
}


//--------------------------------------------------------------
//
// Name:			EquipItems
// Class:			Player
//
// Description:		Equips items from the database
//
// Parameters:		Event *ev -- not used
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::equipItems( Event * )
{
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();

	str itemName, modelName;
	
	itemName	= gpm->getStringValue("CurrentPlayer.DualWield", "name");
	modelName	= gpm->getStringValue(itemName, "model");
	if ( modelName.length() )
		giveItem(modelName);

	itemName	= gpm->getStringValue("CurrentPlayer.TwoHanded", "name");
	modelName	= gpm->getStringValue(itemName, "model");
	if ( modelName.length() )
		giveItem(modelName);

	itemName	= gpm->getStringValue("CurrentPlayer.Ranged", "name");
	modelName	= gpm->getStringValue(itemName, "model");
	if ( modelName.length() )
		giveItem(modelName);

	itemName	= gpm->getStringValue("CurrentPlayer.Ring", "name");
	modelName	= gpm->getStringValue(itemName, "model");
	if ( modelName.length() )
		giveItem(modelName);

	itemName	= gpm->getStringValue("CurrentPlayer.Amulet", "name");
	modelName	= gpm->getStringValue(itemName, "model");
	if ( modelName.length() )
		giveItem(modelName);

	useWeapon("DualWield", WEAPON_RIGHT);
}


//--------------------------------------------------------------
//
// Name:			getFreeInventorySlot
// Class:			Player
//
// Description:		Finds a free inventory slot from the database
//
// Parameters:		None
//
// Returns:			Object name of the free slot, or "" if the inventory
//					is full.
//
//--------------------------------------------------------------
const str Player::getFreeInventorySlot()
{
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();

	int i;
	char tmpstr[128];
	for ( i=1; i<15; i++ )
	{
		snprintf(tmpstr, sizeof(tmpstr),"PartyInventory.Slot%d",i);
		str invitem = gpm->getStringValue(tmpstr, "name");
		if ( invitem == "Empty" )
			return tmpstr;
	}
	
	return "";
}

void Player::shotFired( void )
{
	if ( p_heuristics )
	{
		p_heuristics->IncrementShotsFired();
	}
	
	++client->ps.stats[ STAT_SHOTS_FIRED ];

}

void Player::shotHit( void )
{
	if ( p_heuristics )
	{
		p_heuristics->IncrementShotsHit();
	}

	++client->ps.stats[ STAT_SHOTS_HIT ];
}

void Player::loadUseItem( const str &item )
{
	Event *event;
	str itemName;

	itemName = item;

	if ( stricmp( item.c_str(), "tricorder" ) == 0 )
	{
		if ( HasItem( "Tricorder-stx" ) )
			itemName = "Tricorder-stx";
		else if ( HasItem( "Tricorder-rom" ) )
			itemName = "Tricorder-rom";
	}

	if ( itemName.length() )
	{
		event = new Event( EV_Player_UseItem );
		event->AddString( itemName );
		ProcessEvent( event );
	}
}

void Player::setBackpackAttachOffset( Event *ev )
{
	_backpackAttachOffset = ev->GetVector( 1 );
}

void Player::setBackpackAttachAngles( Event *ev )
{
	_backpackAttachAngles = ev->GetVector( 1 );
}

Vector Player::getBackpackAttachOffset( void )
{
	return _backpackAttachOffset;
}

Vector Player::getBackpackAttachAngles( void )
{
	return _backpackAttachAngles;
}

void Player::setFlagAttachOffset( Event *ev )
{
	_flagAttachOffset = ev->GetVector( 1 );
}

void Player::setFlagAttachAngles( Event *ev )
{
	_flagAttachAngles = ev->GetVector( 1 );
}

Vector Player::getFlagAttachOffset( void )
{
	return _flagAttachOffset;
}

Vector Player::getFlagAttachAngles( void )
{
	return _flagAttachAngles;
}
