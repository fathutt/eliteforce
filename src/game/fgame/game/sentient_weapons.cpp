/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from sentient.cpp (Sentient weapons, ammo, inventory and attack state)

#include "_pch_cpp.h"
#include "entity.h"
#include "sentient.h"
#include "weapon.h"
#include "WeaponDualWield.h"
#include "weaputils.h"
#include "scriptmaster.h"
#include "ammo.h"
#include "armor.h"
#include "misc.h"
#include "inventoryitem.h"
#include "player.h"
#include "actor.h"
#include <qcommon/gameplaymanager.h>
#include "decals.h"

void Sentient::StartChargeFire( Event *ev )
{
	firemode_t     mode=FIRE_MODE1;
	weaponhand_t   hand=WEAPON_RIGHT;
	
	
	hand = WeaponHandNameToNum( "dualhand" );
	
	if ( ev->NumArgs() > 0 )
	{
		mode = WeaponModeNameToNum( ev->GetString( 1 ) );
		
		if ( mode < 0 )
			return;
	}
	
	
	if ( hand > MAX_ACTIVE_WEAPONS )
	{
		warning( "Sentient::StartChargeFire", "Weapon hand number \"%d\" is out of bounds of 0 to MAX_ACTIVE_WEAPONS:%d\n", hand, MAX_ACTIVE_WEAPONS );
		return;
	}
	
	// start charging the active weapon
	
    // Save off firing animation and frame
	/*firing_anim  = ev->GetAnimationNumber();
	firing_frame = ev->GetAnimationFrame();*/
	
	knock_start_time = level.time;

	/* if ( ( activeWeapon ) && activeWeapon->ReadyToFire( mode ) )
	{
		knock_start_time = level.time;
		
		if ( mode == FIRE_MODE1 )
			activeWeapon->SetAnim( "charge", EV_Weapon_DrawBowStrain);			
		else if ( mode == FIRE_MODE2 )
			activeWeapon->SetAnim( "alternatecharge", EV_Weapon_AltDrawBowStrain );
	} */
}


void Sentient::BeginAttack( Event * )
{
	if ( !inheritsFrom( "Player" ) )
	{
		return;
	}
	Weapon *weapon = GetActiveWeapon( WEAPON_RIGHT );
	if ( !weapon )
	{
		weapon = GetActiveWeapon( WEAPON_LEFT );
	}

	if ( !weapon )
	{
		return;
	}

	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	
	float animationRate = 1.0f;
	if (gpm->hasProperty( weapon->getArchetype(), "animationRate" ) )
	{
		animationRate = gpm->getFloatValue( weapon->getArchetype(), "animationRate" );
	}
	
	animate->SetAnimationRate( animationRate );
}

void Sentient::EndAttack( Event * )
{
	animate->RestoreAnimationRate();
}

void Sentient::FireWeapon( Event *ev )
{
	Weapon      *activeWeapon;
	firemode_t  mode=FIRE_MODE1;
	int         number=0;
	str         modestring, side;
	
	if ( ev->NumArgs() > 0 )
	{
		side = ev->GetString( 1 );
		
		if ( !stricmp( side, "righthand" ) )
			number = WEAPON_RIGHT;
		else if ( !stricmp( side, "lefthand" ) )
			number = WEAPON_LEFT;
		else if ( !stricmp( side, "dualhand" ) )
		{
			number = WEAPON_DUAL;
			
			if ( ev->NumArgs() == 2 )
            {
				modestring = ev->GetString( 2 );
				mode = WeaponModeNameToNum(modestring);
				//if ( !modestring.icmp( "primary" ) )
				//   mode = FIRE_MODE1;
				//else if ( !modestring.icmp( "alternate" ) )
				//   mode = FIRE_MODE2;
				//else
				//   warning( "Sentient::FireWeapon", "Invalid fire mode %s\n", modestring );
            }
		}
		else
			number = atoi( side.c_str() );
	}
	
	if ( ( number > MAX_ACTIVE_WEAPONS ) || ( number < 0 ) )
	{
		warning( "Sentient::FireWeapon", "Weapon number \"%d\" is out of bounds of 0 to MAX_ACTIVE_WEAPONS:%d\n", number, MAX_ACTIVE_WEAPONS );
		return;
	}
	
	// Save off firing animation and frame
	//firing_anim  = ev->GetAnimationNumber();
	//firing_frame = ev->GetAnimationFrame();
	
	activeWeapon = activeWeaponList[ number ];
	
	if ( ( activeWeapon ) && activeWeapon->ReadyToFire( mode ) )
	{
		activeWeapon->Fire( mode );
	}
	else
	{
		if ( !activeWeapon )
			gi.WDPrintf( "No active weapon in slot #: \"%i\"\n", number );
	}
}

void Sentient::StopFireWeapon( Event *ev )
{
	Weapon      *activeWeapon;
	int         number=0;
	str         side;
	
	if ( ev->NumArgs() > 0 )
	{
		side = ev->GetString( 1 );
		
		if ( !stricmp( side, "righthand" ) )
			number = WEAPON_RIGHT;
		else if ( !stricmp( side, "lefthand" ) )
			number = WEAPON_LEFT;
		else if ( !stricmp( side, "dualhand" ) )
			number = WEAPON_DUAL;
		else
			number = atoi( side.c_str() );
	}
	
	if ( ( number > MAX_ACTIVE_WEAPONS ) || ( number < 0 ) )
	{
		warning( "Sentient::StopFireWeapon", "Weapon number \"%d\" is out of bounds of 0 to MAX_ACTIVE_WEAPONS:%d\n", number, MAX_ACTIVE_WEAPONS );
		return;
	}
	
	activeWeapon = activeWeaponList[ number ];
	
	if ( activeWeapon )
	{
		if ( activeWeapon->animate->HasAnim("fire_stop") )
			activeWeapon->SetAnim("fire_stop");
		else
			activeWeapon->ForceIdle();
	}
	else
	{
		gi.WDPrintf( "No active weapon in slot #: \"%i\"\n", number );
	}
}

void Sentient::ReleaseFireWeapon( Event *ev )
{
	Weapon      *activeWeapon;
	float       charge_time=0;
	firemode_t  mode=FIRE_MODE1;
	int         number=0;
	str         modestring, side;
	
	charge_time = level.time - knock_start_time;
	
	// Reset the down timer
	knock_start_time  = 0;
	
	if ( ev->NumArgs() > 0 )
	{
		side = ev->GetString( 1 );
		
		if ( !stricmp( side, "righthand" ) )
			number = WEAPON_RIGHT;
		else if ( !stricmp( side, "lefthand" ) )
			number = WEAPON_LEFT;
		else if ( !stricmp( side, "dualhand" ) )
		{
			number = WEAPON_DUAL;
			if ( ev->NumArgs() == 2 )
            {
				modestring = ev->GetString( 2 );
				mode = WeaponModeNameToNum(modestring);
				//if ( !modestring.icmp( "primary" ) )
				//   mode = FIRE_MODE1;
				//else if ( !modestring.icmp( "alternate" ) )
				//   mode = FIRE_MODE2;
				//else
				//   warning( "Sentient::FireWeapon", "Invalid fire mode %s\n", modestring );
            }
		}
		else
			number = atoi( side.c_str() );
	}
	
	if ( ( number > MAX_ACTIVE_WEAPONS ) || ( number < 0 ) )
	{
		warning( "Sentient::FireWeapon", "Weapon number \"%d\" is out of bounds of 0 to MAX_ACTIVE_WEAPONS:%d\n", number, MAX_ACTIVE_WEAPONS );
		return;
	}
	
	// Save off firing animation and frame
	//firing_anim  = ev->GetAnimationNumber();
	//firing_frame = ev->GetAnimationFrame();
	
	activeWeapon = activeWeaponList[ number ];
	
	if ( activeWeapon )
	{
		activeWeapon->ReleaseFire( mode, charge_time );
	}
}

void Sentient::AddItem( const Item *object )
{
	inventory.AddObject( object->entnum );
}

void Sentient::RemoveItem( Item *object )
{
	int i;

	inventory.RemoveObject( object->entnum );
	
	if ( object->isSubclassOf( Weapon ) )
		DeactivateWeapon( (Weapon *)object );
	
	for ( i=0; i<MAX_ACTIVE_WEAPONS; i++ )
	{
		Weapon *weap = activeWeaponList[i];
		
		if ( object == weap )
        {
			activeWeaponList[i] = NULL;
        }
	}

	//
	// let the sent know about it
	//
	RemovedItem( object );
}

Item *Sentient::FindBaseArmor( void )
{
	int	num;
	int	i;
	Item	*item;
	
	num = inventory.NumObjects();
	for( i = 1; i <= num; i++ )
	{
		item = ( Item * )G_GetEntity( inventory.ObjectAt( i ) );
		assert( item );
		if ( item->isSubclassOf( Armor ) )
		{
			return item;
		}
	}
	
	return NULL;
}

//--------------------------------------------------------------
//
// Name:			FindItemByExternalName
// Class:			Sentient
//
// Description:		Finds the item by its name
//
// Parameters:		const char *itemname -- Name to find
//					Item *current (default, 0) -- Item to start searching from
//
// Returns:			Item * or NULL
//
//--------------------------------------------------------------
Item *Sentient::FindItemByExternalName( const char *itemname, Item *current )
{
	int	num, i;
	Item *item;
	bool seeking;
	
	if ( current )
		seeking = true;
	else
		seeking = false;
	
	num = inventory.NumObjects();
	for( i = 1; i <= num; i++ )
	{
		item = ( Item * )G_GetEntity( inventory.ObjectAt( i ) );
		assert( item );
		if ( item == current )
		{
			seeking = false;
			continue; // Start compares with the next item
		}
		
		if ( seeking )
			continue;
		
		if ( !Q_stricmp( item->getName(), itemname ) )
			return item;
	}
	
	return NULL;
}


//--------------------------------------------------------------
//
// Name:			FindItemByModelname
// Class:			Sentient
//
// Description:		Finds the item by its name
//
// Parameters:		const char *mdl -- Model name to find
//					Item *current (default, 0) -- Item to start searching from
//
// Returns:			Item * or NULL
//
//--------------------------------------------------------------
Item *Sentient::FindItemByModelname( const char *mdl, Item *current )
{
	int i, num;
	bool seeking;
	Item *item;
	str tmpmdl;
	
	if ( current )
		seeking = true;
	else
		seeking = false;
	
	if ( strnicmp( "models/", mdl, 7 ) )
		tmpmdl = "models/";
	
	tmpmdl += mdl;
	
	num = inventory.NumObjects();
	for( i = 1; i <= num; i++ )
	{
		item = ( Item * )G_GetEntity( inventory.ObjectAt( i ) );
		assert( item );
		if ( item == current )
		{
			seeking = false;
			continue; // Start compares with the next item
		}
		
		if ( seeking )
			continue;
		
		if ( !Q_stricmp( item->model, tmpmdl ) )
			return item;
	}
	
	return NULL;
}


//--------------------------------------------------------------
//
// Name:			FindItemByClassName
// Class:			Sentient
//
// Description:		Finds the item by its name
//
// Parameters:		const char *classname -- Classname to find
//					Item *current (default, 0) -- Item to start searching from
//
// Returns:			Item * or NULL
//
//--------------------------------------------------------------
Item *Sentient::FindItemByClassName( const char *classname, Item *current )
{
	int	num, i;
	Item *item;
	bool seeking;
	
	if ( current )
		seeking = true;
	else
		seeking = false;
	
	num = inventory.NumObjects();
	for( i = 1; i <= num; i++ )
	{
		item = ( Item * )G_GetEntity( inventory.ObjectAt( i ) );
		assert( item );
		
		if ( item == current )
		{
			seeking = false;
			continue; // Start compares with the next item
		}
		
		if ( seeking )
			continue;
		
		if ( !Q_stricmp( item->edict->entname, classname ) )
			return item;
	}
	
	return NULL;
}


//--------------------------------------------------------------
//
// Name:			FindItem
// Class:			Sentient
//
// Description:		Finds the item by its name
//
// Parameters:		const char *classname -- Classname to find
//					Item *current (default, 0) -- Item to start searching from
//
// Returns:			Item * or NULL
//
//--------------------------------------------------------------
Item *Sentient::FindItem( const char *itemname, Item *current )
{
	Item *item = NULL;
	
	if ( !itemname )
		return NULL;
	
	item = FindItemByExternalName( itemname, current );
	if ( !item )
	{
		item = FindItemByModelname( itemname, current );
		if ( !item )
		{
			item = FindItemByClassName( itemname, current );
		}
	}
	
	return item;
}

void Sentient::AttachAllActiveWeapons( void )
{
	int i;
	
	for ( i=0; i<MAX_ACTIVE_WEAPONS; i++ )
	{
		Weapon *weap = activeWeaponList[i];
		
		if ( weap )
			weap->AttachToOwner( (weaponhand_t )i );
	}
}

void Sentient::DetachAllActiveWeapons( void )
{
	int i;
	
	for ( i=0; i<MAX_ACTIVE_WEAPONS; i++ )
	{
		Weapon *weap = activeWeaponList[i];
		
		if ( weap )
			weap->DetachFromOwner();
	}
}

void Sentient::FreeInventory( Event * )
{
	FreeInventory();
}

void Sentient::FreeInventory( void )
{
	int	num;
	int	i;
	Item	*item;
	Ammo  *ammo;
	
	// Detach all Weapons
	DetachAllActiveWeapons();
	
	// Delete all inventory items ( this includes weapons )

	num = inventory.NumObjects();
	for( i = num; i > 0; i-- )
	{
		item = ( Item * )G_GetEntity( inventory.ObjectAt( i ) );
		delete item;
	}
	inventory.ClearObjectList();
	
	// Remove all ammo
	num = ammo_inventory.NumObjects();
	for( i = num; i > 0; i-- )
	{
		ammo = ( Ammo * )ammo_inventory.ObjectAt( i );
		delete ammo;
	}

	ammo_inventory.ClearObjectList();

	for( i = 0 ; i < MAX_ACTIVE_WEAPONS ; i++ )
	{
		activeWeaponList[i] = NULL;
	}

}


qboolean Sentient::HasItem( const char *itemname )
{
	return ( FindItem( itemname ) != NULL );
}

int Sentient::NumWeapons( void )
{
	int	num;
	int	i;
	Item	*item;
	int   numweaps;
	
	numweaps = 0;
	
	num = inventory.NumObjects();
	for( i = 1; i <= num; i++ )
	{
		item = ( Item * )G_GetEntity( inventory.ObjectAt( i ) );
		if ( checkInheritance( &Weapon::ClassInfo, item->getClassname() ) )
		{
			numweaps++;
		}
	}
	
	return numweaps;
}

bool Sentient::ChangeWeapon( Weapon *weapon, weaponhand_t hand )
{
	if ( ( hand > MAX_ACTIVE_WEAPONS ) )
	{
		warning( "Sentient::ChangeWeapon", "Weapon hand number \"%d\" is out of bounds of 0 to MAX_ACTIVE_WEAPONS:%d\n", hand, MAX_ACTIVE_WEAPONS );
		return false;
	}

	// Check if weapon is already active in the slot
	if ( weapon == activeWeaponList[hand] )
		return false;
	
	ActivateWeapon( weapon, hand );
	return true;
}

void Sentient::DeactivateWeapon( weaponhand_t hand )
{
	int i;
	
	if ( !activeWeaponList[hand] )
	{
		warning( "Sentient::DeactivateWeapon", "Tried to deactivate a non-active weapon in hand %d\n", hand );
		return;
	}
	
	activeWeaponList[hand]->AttachToHolster( hand );
	activeWeaponList[hand]->SetPutAway( false );
	activeWeaponList[hand]->animate->RandomAnimate( "putaway" );
	
	// Check the player's inventory and detach any weapons that are already attached to that spot
	for ( i=1; i<=inventory.NumObjects(); i++ )
	{
		Item *item = ( Item * )G_GetEntity( inventory.ObjectAt( i ) );
		
		if ( item->isSubclassOf( Weapon ) )
		{
			Weapon *weap = ( Weapon * )item;
			
			if (
				( weap != activeWeaponList[hand] ) &&
				( !str::cmp( weap->GetCurrentAttachToTag(), activeWeaponList[hand]->GetCurrentAttachToTag() ) )
				)
            {
				weap->DetachFromOwner();
            }
		}
	}
	activeWeaponList[hand] = NULL;
}

void Sentient::DeactivateWeapon( Weapon *weapon )
{
	int i;
	
	for ( i=0; i<MAX_ACTIVE_WEAPONS; i++ )
	{
		if ( activeWeaponList[i] == weapon )
		{
			activeWeaponList[i]->DetachFromOwner();
			activeWeaponList[i]->SetPutAway( false );
			activeWeaponList[i] = NULL;
		}
	}
}

void Sentient::ActivateWeapon( Weapon *weapon, weaponhand_t hand )
{
	int i;
	
	if ( weapon->isSubclassOf(WeaponDualWield) )
	   {
		WeaponDualWield *dw = (WeaponDualWield*)weapon;
		activeWeaponList[WEAPON_LEFT] = dw->getLeftWeapon();
		activeWeaponList[WEAPON_RIGHT] = dw->getRightWeapon();
	   }
	else
 		activeWeaponList[hand] = weapon;
	
	str holsterTag;
	
	switch( hand )
	{
	case WEAPON_LEFT:
		holsterTag = weapon->GetLeftHolsterTag();
		break;
	case WEAPON_RIGHT:
		holsterTag = weapon->GetRightHolsterTag();
		break;
	case WEAPON_DUAL:
		holsterTag = weapon->GetDualHolsterTag();
		break;
	default:
		holsterTag = "";
		break;
	}
	
	// Check the player's inventory and detach any weapons that are currently attached to that tag.
	for ( i=1; i<=inventory.NumObjects(); i++ )
	{
		Item *item = ( Item * )G_GetEntity( inventory.ObjectAt( i ) );
		
		if ( item->isSubclassOf( Weapon ) )
		{
			Weapon *weap = ( Weapon * )item;
			
			if (
				( !str::cmp( holsterTag, weap->GetCurrentAttachToTag() ) )
				)
            {
				weap->DetachFromOwner();
            }
		}
	}
	weapon->AttachToOwner( hand );
	
	weapon->playAnim( "raise", true );
}

Weapon *Sentient::BestWeapon( Weapon *ignore )
{
	Item		*next;
	int		n;
	int		j;
	int		bestrank;
	Weapon	*bestweapon;
	
	n = inventory.NumObjects();
	
	// Search forewards until we find a weapon
	bestweapon = NULL;
	bestrank = -999999;
	for( j = 1; j <= n; j++ )
	{
		next = ( Item * )G_GetEntity( inventory.ObjectAt( j ) );
		
		assert( next );
		
		if ( ( next != ignore ) && next->isSubclassOf( Weapon ) && ( ( ( Weapon * )next )->GetRank() > bestrank ) &&
			( ( ( Weapon * )next )->HasAmmo( FIRE_MODE1 ) )	)
		{
			bestweapon = ( Weapon * )next;
			bestrank = bestweapon->GetRank();
		}
	}
	
	return bestweapon;
}

Weapon *Sentient::NextWeapon( Weapon *weapon )
{
	Item		*item;
	int		i;
	int		n;
	int		weaponorder;
	Weapon	*choice;
	int		choiceorder;
	Weapon	*bestchoice;
	int		bestorder;
	Weapon	*worstchoice;
	int		worstorder;
	
	if ( !inventory.ObjectInList( weapon->entnum ) )
	{
		error( "NextWeapon", "Weapon not in list" );
	}
	
	weaponorder = weapon->GetOrder();
	bestchoice = weapon;
	bestorder = 65535;
	worstchoice = weapon;
	worstorder = weaponorder;
	
	n = inventory.NumObjects();
	for( i = 1; i <= n; i++ )
	{
		item = ( Item * )G_GetEntity( inventory.ObjectAt( i ) );
		
		assert( item );
		
		if ( item->isSubclassOf( Weapon ) )
		{
			choice = ( Weapon * )item;
			if ( !choice->HasAmmo( FIRE_MODE1 ) || !choice->AutoChange() )
			{
				continue;
			}
			
			choiceorder = choice->GetOrder();
			if ( ( choiceorder > weaponorder ) && ( choiceorder < bestorder ) )
			{
				bestorder = choiceorder;
				bestchoice = choice;
			}
			
			if ( choiceorder < worstorder )
			{
				worstorder = choiceorder;
				worstchoice = choice;
			}
		}
	}
	
	if ( bestchoice == weapon )
	{
		return worstchoice;
	}
	
	return bestchoice;
}

Weapon *Sentient::PreviousWeapon( Weapon *weapon )
{
	Item		*item;
	int		i;
	int		n;
	int		weaponorder;
	Weapon	*choice;
	int		choiceorder;
	Weapon	*bestchoice;
	int		bestorder;
	Weapon	*worstchoice;
	int		worstorder;
	
	if ( !inventory.ObjectInList( weapon->entnum ) )
	{
		error( "PreviousWeapon", "Weapon not in list" );
	}
	
	weaponorder = weapon->GetOrder();
	bestchoice = weapon;
	bestorder = -65535;
	worstchoice = weapon;
	worstorder = weaponorder;
	
	n = inventory.NumObjects();
	for( i = 1; i <= n; i++ )
	{
		item = ( Item * )G_GetEntity( inventory.ObjectAt( i ) );
		
		assert( item );
		
		if ( item->isSubclassOf( Weapon ) )
		{
			choice = ( Weapon * )item;
			if ( !choice->HasAmmo( FIRE_MODE1 ) || !choice->AutoChange() )
			{
				continue;
			}
			
			choiceorder = choice->GetOrder();
			if ( ( choiceorder < weaponorder ) && ( choiceorder > bestorder ) )
			{
				bestorder = choiceorder;
				bestchoice = choice;
			}
			
			if ( choiceorder > worstorder )
			{
				worstorder = choiceorder;
				worstchoice = choice;
			}
		}
	}
	
	if ( bestchoice == weapon )
	{
		return worstchoice;
	}
	
	return bestchoice;
}

Weapon *Sentient::GetActiveWeapon( weaponhand_t hand )
{
	if ( ( hand > MAX_ACTIVE_WEAPONS ) || ( hand < 0 ) )
	{
		warning( "Sentient::GetActiveWeapon", "Weapon hand number \"%d\" is out of bounds of 0 to MAX_ACTIVE_WEAPONS:%d\n", hand, MAX_ACTIVE_WEAPONS );
		return NULL;
	}
	else if ( hand == WEAPON_ANY )
	{
		if ( activeWeaponList[ WEAPON_LEFT ] )
			return activeWeaponList[ WEAPON_LEFT ];
		else if ( activeWeaponList[ WEAPON_RIGHT ] )
			return activeWeaponList[ WEAPON_RIGHT ];
		else if ( activeWeaponList[ WEAPON_DUAL ] )
			return activeWeaponList[ WEAPON_DUAL ];
		else
			return NULL;
	}
	else
	{
		return activeWeaponList[hand];
	}
}

qboolean Sentient::IsActiveWeapon( const Weapon *weapon )
{
	int i;
	
	for( i=0; i<MAX_ACTIVE_WEAPONS; i++ )
	{
		Weapon *activeWeap = activeWeaponList[i];
		
		if ( activeWeap == weapon )
			return true;
	}
	
	return false;
}

void Sentient::EventGiveTargetname( Event *ev )
{
	int         i;
	TargetList  *tlist;
	str         name;
	const char *ptr;
	qboolean    found;
	
	name = ev->GetString( 1 );
	
	ptr = name.c_str();
	
	// skip over the $
	ptr++;
	
	found = false;
	
	tlist = world->GetTargetList( str( ptr ) );
	for ( i = 1; i <= tlist->list.NumObjects(); i++ )
	{
		Entity * ent;
		
		ent = tlist->list.ObjectAt( i );
		assert( ent );
		
		if ( ent->isSubclassOf( Item ) )
		{
			Item *item;
			
			item = ( Item * )ent;
			item->SetOwner( this );
			item->ProcessPendingEvents();
			AddItem( item );
			found = true;
		}
	}
	
	if ( !found )
	{
		ev->Error( "Could not give item with targetname %s to this sentient.\n", name.c_str() );
	}
}

Item *Sentient::giveItem( const str &itemname, int amount, bool pickedUp, float skillLevel )
{
	ClassDef	*cls;
	Item     *item;
	
	item = FindItem( itemname );
	if ( item )
	{
		item->Add( amount );
		item->SetSkillLevel( skillLevel );
		return item;
	}
	else
	{
		qboolean set_the_model = false;
		
		// we don't have it, so lets try to resolve the item name
		// first lets see if it is a registered class name
		cls = getClass( itemname );
		if ( !cls )
		{
			SpawnArgs args;
			
			// if that didn't work lets try to resolve it as a model
			args.setArg( "model", itemname );
			
			cls = args.getClassDef();
			if ( !cls )
            {
				gi.WDPrintf( "No item called '%s'\n", itemname.c_str() );
				return NULL;
			}
			set_the_model = true;
		}
		assert( cls );
		item = ( Item * )cls->newInstance();
		
		if ( !item )
		{
			gi.WDPrintf( "Could not spawn an item called '%s'\n", itemname.c_str() );
			return NULL;
		}
		
		if ( !item->isSubclassOf( Item ) )
		{
			gi.WDPrintf( "Could not spawn an item called '%s'\n", itemname.c_str() );
			delete item;
			return NULL;
		}
		
		if ( set_the_model )
		{
			// Set the model
			item->setModel( itemname );
		}
		
		item->SetOwner( this );
		item->ProcessPendingEvents();
		if ( amount )
			item->setAmount( amount );
		item->hideModel();
		
		item->SetSkillLevel( skillLevel );
		AddItem( item );
		
		if ( item->isSubclassOf( Weapon ) )
		{
			// Post an event to give the ammo to the sentient
			Event *ev1;
			
			// Remove the fullbright from the weapon
			
			item->edict->s.renderfx &= ~RF_FULLBRIGHT;
			
			ev1 = new Event( EV_Weapon_GiveStartingAmmo );
			ev1->AddEntity( this );
			item->ProcessEvent( ev1 );
			
			if ( this->isSubclassOf( Player ) )
			{
				Player *player = (Player *)this;
				Weapon *weapon = (Weapon *)item;
				Weapon *currentWeapon;
				
				if ( pickedUp && player->getAutoSwitchWeapons() )
				{
					currentWeapon = GetActiveWeapon( WEAPON_DUAL );

					if ( ( !currentWeapon ) || ( weapon->getWeaponPriority() < currentWeapon->getWeaponPriority() ) )
					{
						ev1 = new Event( EV_Player_UseItem );
						ev1->AddString( item->getName() );
						PostEvent( ev1, FRAMETIME );
					}
				}
			}
		}
		
		return item;
	}
}

void Sentient::takeItem( const char *name )
{
	Item * item;
	
	item = FindItem( name );
	if ( item )
	{
		gi.DPrintf( "Taking item %s away from player\n", item->getName().c_str() );
		
		item->PostEvent( EV_Remove, 0.0f );
		return;
	}
	
	Ammo *ammo;
	ammo = FindAmmoByName( name );
	if ( ammo )
	{
		gi.DPrintf( "Taking ammo %s away from player\n", name );
		
		ammo->setAmount( 0 );
	}
}

bool Sentient::useWeapon( const char *weaponname, weaponhand_t hand )
{
	Weapon *weapon;
	
	assert( weaponname );
	
	if ( !weaponname )
	{
		warning( "Sentient::useWeapon", "weaponname is NULL\n" );
		return false;
	}

	if ( deadflag )
		return false;
	
	// Find the item in the sentient's inventory
	weapon = ( Weapon * )FindItem( weaponname );
	
	// If it exists, then make the change to the slot number specified
	if ( weapon )
	{
		return ChangeWeapon( weapon, hand );
	}
	return false;
}

void Sentient::EventTake( Event *ev )
{
	takeItem( ev->GetString( 1 ) );
}

void Sentient::EventGiveAmmo( Event *ev )
{
	int			amount,maxamount=-1;
	const char	*type;
	
	type        = ev->GetString( 1 );
	amount      = ev->GetInteger( 2 );
	
	if ( ev->NumArgs() == 3 )
		maxamount   = ev->GetInteger( 3 );
	
	GiveAmmo( type, amount, false, maxamount );
}

void Sentient::giveAmmoOverTime( Event *ev )
{
	Event *event;
	float ammoToAdd;
	float ammoToAddThisFrame;
	float timeLeft;
	int numFrames;
	const char	*ammoType;

	ammoType  = ev->GetString( 1 );
	ammoToAdd = ev->GetInteger( 2 );
	timeLeft  = ev->GetFloat( 3 );

	// Figure out how much ammo to add this frame

	if ( timeLeft < level.frametime )
		numFrames = 1;
	else
		numFrames = timeLeft / level.frametime;

	ammoToAddThisFrame = ammoToAdd / numFrames;

	// Actually add the ammo to the entity

	GiveAmmo( ammoType, ammoToAddThisFrame, false, -1 );

	// Post the event for the next frame

	ammoToAdd -= ammoToAddThisFrame;
	timeLeft -= level.frametime;

	//CancelEventsOfType( EV_Sentient_GiveAmmoOverTime );

	if ( timeLeft > 0.0f )
	{
		event = new Event( EV_Sentient_GiveAmmoOverTime );
		event->AddString( ammoType );
		event->AddInteger( ammoToAdd );
		event->AddFloat( timeLeft );
		PostEvent( event, level.frametime );
	}
}

void Sentient::EventGiveItem( Event *ev )
{
	const char	*type;
	float       amount;
	
	type     = ev->GetString( 1 );
	if ( ev->NumArgs() > 1 )
		amount   = ev->GetInteger( 2 );
	else
		amount = 1;
	
	giveItem( type, amount );
}

int Sentient::NumInventoryItems( void )
{
	return inventory.NumObjects();
}

Item *Sentient::NextItem( Item *item )
{
	Item		*next_item;
	int		i;
	int		n;
	qboolean item_found = false;
	
	if ( !item )
	{
		item_found = true;
	}
	else if ( !inventory.ObjectInList( item->entnum ) )
	{
		error( "NextItem", "Item not in list" );
	}
	
	n = inventory.NumObjects();
	
	for( i = 1; i <= n; i++ )
	{
		next_item = ( Item * )G_GetEntity( inventory.ObjectAt( i ) );
		assert( next_item );
		
		if ( ( next_item->isSubclassOf( InventoryItem ) || ( next_item->isSubclassOf( Weapon ) ) )&& item_found )
			return next_item;
		
		if ( next_item == item )
			item_found = true;
	}
	
	return NULL;
}

Item *Sentient::PrevItem( Item *item )
{
	Item		*prev_item;
	int		i;
	int		n;
	qboolean item_found = false;
	
	if ( !item )
	{
		item_found = true;
	}
	else if ( !inventory.ObjectInList( item->entnum ) )
	{
		error( "NextItem", "Item not in list" );
	}
	
	n = inventory.NumObjects();
	
	for( i = n; i >= 1; i-- )
	{
		prev_item = ( Item * )G_GetEntity( inventory.ObjectAt( i ) );
		assert( prev_item );
		
		if ( prev_item->isSubclassOf( InventoryItem ) && item_found)
			return prev_item;
		
		if ( prev_item == item )
			item_found = true;
	}
	
	return NULL;
}

void Sentient::DropInventoryItems( void )
{
	int   num;
	int   i;
	Item  *item;
	
	// Drop any inventory items
	num = inventory.NumObjects();
	for( i = num; i >= 1; i-- )
	{
		item = ( Item * )G_GetEntity( inventory.ObjectAt( i ) );
		if ( item->isSubclassOf( InventoryItem ) )
		{
			item->Drop();
		}
	}
}

void Sentient::WeaponKnockedFromHands( void )
{
	str realname;
	
	realname = GetRandomAlias( "snd_lostweapon" );
	if ( realname.length() > 1 )
	{
		Sound( realname.c_str() , CHAN_VOICE );
	}
	else
	{
		Sound( "snd_pain", CHAN_VOICE );
	}
}

Ammo *Sentient::FindAmmoByName( const str &name )
{
	int count, i;
	
	count = ammo_inventory.NumObjects();
	
	for ( i=1; i<=count; i++ )
	{
		Ammo *ammo = ammo_inventory.ObjectAt( i );
		if ( name == ammo->getName() )
		{
			return ammo;
		}
	}
	return NULL;
}

int Sentient::AmmoIndex( const str &type )
{
	Ammo *ammo;
	
	ammo = FindAmmoByName( type );
	
	if ( ammo )
		return ammo->getIndex();
	else
		return 0;
}

int Sentient::AmmoCount( const str &type )
{
	Ammo *ammo;
	
	if ( !type.length() )
		return 0;
	
	ammo = FindAmmoByName( type );
	
	if ( ammo )
		return ammo->getAmount();
	else
		return 0;
}

int Sentient::MaxAmmoCount( const str &type )
{
	Ammo *ammo;
	
	ammo = FindAmmoByName( type );
	
	if ( ammo )
		return ammo->getMaxAmount();
	else
		return 0;
}

int Sentient::GiveAmmo( const str &type, int amount, bool pickedUp, int maxamount )
{
	Ammo *ammo;
	int startAmount = 0;
	int totalAmount = 0;
	int amountLeft;
	
	ammo = FindAmmoByName( type );
	
	if ( ammo )
	{
		// Add amount to current amount
		startAmount = ammo->getAmount();
		
		if ( maxamount >= 0 )
			ammo->setMaxAmount( maxamount );

		ammo->setAmount( ammo->getAmount() + amount );
	}
	else
	{
		// Create a new inventory entry with this name
		ammo = new Ammo;
		
		if ( maxamount >= 0 )
			ammo->setMaxAmount( maxamount );
		
		ammo->setAmount( amount );
		
		ammo->setName( type );
		ammo_inventory.AddObject( ammo );
	}
	
	totalAmount = ammo->getAmount() - startAmount;

	amountLeft = amount - totalAmount;

	if ( amountLeft > 0 )
	{
		int entnum;
		Item *item;
		Weapon *weapon;
		int roomLeftInClip;
		int amountToAdd;
		int i;

		// Try to give directly to weapons now
	
		for ( i = 1 ; i <= inventory.NumObjects() ; i++ )
		{
			entnum = inventory.ObjectAt( i );

			item = ( Item * )G_GetEntity( entnum );

			if ( item->isSubclassOf( Weapon ) )
			{
				weapon = (Weapon *)item;

				if ( weapon->HasFullClip() )
					continue;

				if ( stricmp( weapon->GetAmmoType( FIRE_MODE1 ).c_str(), type.c_str() ) != 0 )
					continue;

				roomLeftInClip = weapon->GetClipSize( FIRE_MODE1 ) - weapon->getAmmoInClip( FIRE_MODE1 );

				if ( roomLeftInClip )
				{
					if ( amountLeft > roomLeftInClip )
						amountToAdd = roomLeftInClip;
					else
						amountToAdd = amountLeft;

					amountLeft -= amountToAdd;

					weapon->SetAmmoAmount( weapon->getAmmoInClip( FIRE_MODE1 ) + amountToAdd, FIRE_MODE1 );
				}

				if ( amountLeft <= 0 )
				{
					break;
				}
			}
		}

	}
	
	if ( pickedUp && this->isSubclassOf( Player ) && ( amount - amountLeft > 0 ) )
	{
		int iconIndex;
		str imageName;

		imageName = "sysimg/icons/items/ammo_";
		imageName += type;

		iconIndex = gi.imageindex( imageName );

		((Player *)this)->setItemText( iconIndex, va( "$$PickedUp$$ %d $$Ammo-%s$$\n", amount, type.c_str() ) );
		//((Player *)this)->setItemText( iconIndex, va( "$$PickedUp$$ %d $$Ammo-%s$$\n", amount - amountLeft, type.c_str() ) );
		//gi.centerprintf ( edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$PickedUp$$ %d %s\n", totalAmount, type.c_str() );
	}
	
	AmmoAmountChanged( ammo );

	return amount - amountLeft;
}

int Sentient::UseAmmo( const str &type, int amount )
{
	int count, i;
	
	count = ammo_inventory.NumObjects();
	
	for ( i=1; i<=count; i++ )
	{
		Ammo *ammo = ammo_inventory.ObjectAt( i );
		if ( type == ammo->getName() )
		{
			int ammo_amount = ammo->getAmount();
			
			// Less ammo than what we specified to use
			if ( ammo_amount < amount )
            {
				ammo->setAmount( 0 );
				AmmoAmountChanged( ammo );
				return ammo_amount;
            }
			else
            {
				ammo->setAmount( ammo->getAmount() - amount );
				AmmoAmountChanged( ammo );
				return amount;
            }
		}
	}
	return 0;
}

void Sentient::AmmoAmountInClipChanged( const str &type, int amount_in_clip )
{
	int count, i;
	
	count = ammo_inventory.NumObjects();
	
	for ( i=1; i<=count; i++ )
	{
		Ammo *ammo = ammo_inventory.ObjectAt( i );
		if ( type == ammo->getName() )
		{
			AmmoAmountChanged( ammo, amount_in_clip );
		}
	}
}

void Sentient::MeleeAttackStart( Event * )
{
	int i;
	Entity *victim;
	Vector mins, maxs, pos, end;
	Container<Entity *> potential_victimlist;
	
	mins = Vector( -8, -8, -8 );
	maxs = Vector( 8, 8, 8 );
	pos = centroid;
	end = centroid + Vector( orientation[0] ) * 96.0f;
	
	G_TraceEntities( pos, mins, maxs, end, &potential_victimlist, MASK_MELEE );
	
	for( i = 1 ; i <= potential_victimlist.NumObjects() ; i++ )
	{
		victim = potential_victimlist.ObjectAt( i );
		Event *event = new Event(EV_Sentient_AddMeleeAttacker);
		event->AddEntity(this);
		victim->ProcessEvent(event);
	}
	
	SetMeleeAttack(true);
}

void Sentient::MeleeAttackEnd( Event * )
{
	SetMeleeAttack(false);
}

void Sentient::SetMeleeAttack(bool value)
{
	in_melee_attack = value;
}

void Sentient::RangedAttackStart( Event * )
{
	in_ranged_attack = true;
}

void Sentient::RangedAttackEnd( Event * )
{
	in_ranged_attack = false;
}

void Sentient::BlockStart( Event * )
{
	in_block = true;
}

void Sentient::BlockEnd( Event * )
{
	in_block = false;
}

void Sentient::StunStart( Event * )
{
	in_stun = true;
}

void Sentient::StunEnd( Event * )
{
	in_stun = false;
}

void Sentient::ListInventory( void )
{
	int i,count;
	
	// Display normal inventory
	count = inventory.NumObjects();
	
	gi.Printf( "'Name' : 'Amount'\n" );
	
	for ( i=1; i<=count; i++ )
	{
		int entnum = inventory.ObjectAt( i );
		Item *item = ( Item * )G_GetEntity( entnum );
		gi.Printf( "'%s' : '%d'\n", item->getName().c_str(), item->getAmount() );
	}
	
	// Display ammo inventory
	count = ammo_inventory.NumObjects();
	
	for ( i=1; i<=count; i++ )
	{
		Ammo *ammo = ammo_inventory.ObjectAt( i );
		gi.Printf( "'%s' : '%d'\n", ammo->getName().c_str(), ammo->getAmount() );
	}
}


//----------------------------------------------------------------
// Name:			CatchOnFire
// Class:			Sentient
//
// Description:		Sets the character on fire
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Sentient::CatchOnFire( Event * )
{
	TryLightOnFire(MOD_FIRE, NULL);
}

void Sentient::ReceivedItem( Item * )
{
}

void Sentient::RemovedItem( Item * )
{
}

void Sentient::AmmoAmountChanged( Ammo *, int )
{
}

//----------------------------------------------------------------
// Name:			getActiveWeaponName
// Class:			Sentient
//
// Description:		Gets the name of the active weapon
//
// Parameters:		Event *ev						- contains name of the hand (left, right, or dual)
//
// Returns:			str (through the event)			- name of the active weapon
//----------------------------------------------------------------

void Sentient::getActiveWeaponName( Event *ev )
{
	weaponhand_t	hand = WEAPON_ANY;
	str				weaponName;

	// See which hand we are concerned about

	if ( ev->NumArgs() > 0 )
	{
		hand = WeaponHandNameToNum( ev->GetString( 1 ) );
	}
	else
	{
		hand = WEAPON_ANY;
	}

	getActiveWeaponName(hand, weaponName);

	ev->ReturnString(weaponName);
}

void Sentient::getActiveWeaponName( weaponhand_t	hand, str& weaponName)
{
	Weapon* weapon;

	weaponName = "None";
	// Get the name of the weapon
	if ( hand == WEAPON_ANY )
	{
		// Try the left hand

		weapon = GetActiveWeapon( WEAPON_LEFT );

		if ( weapon )
			weaponName = weapon->getName();

		// Try the right hand

		if ( !weapon )
		{
			weapon = GetActiveWeapon( WEAPON_RIGHT );

			if ( weapon )
				weaponName = weapon->getName();
		}

		// Try the both hands

		if ( !weapon )
		{
			weapon = GetActiveWeapon( WEAPON_DUAL );

			if ( weapon )
				weaponName = weapon->getName();
		}
	}
	else if ( ( hand == WEAPON_LEFT ) || ( hand == WEAPON_RIGHT ) || ( hand == WEAPON_DUAL ) )
	{
		weapon = GetActiveWeapon( hand );

		if ( weapon )
			weaponName = weapon->getName();
	}

}

//--------------------------------------------------------------
//
// Name:			SwipeOn
// Class:			Sentient
//
// Description:		Turn the weapon swipes on for this sentient's weapons
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Sentient::SwipeOn( Event *ev )
{
	Weapon         *weapon;
	weaponhand_t   hand;
	
	hand = WeaponHandNameToNum( ev->GetString( 1 ) );
	
	if ( hand == WEAPON_ERROR )
		return;
	
	weapon = GetActiveWeapon( hand );
	
	if ( weapon )
		weapon->SetAnim( "swipeon", NULL );
}

//--------------------------------------------------------------
//
// Name:			SwipeOff
// Class:			Sentient
//
// Description:		Turn the weapon swipes off for this sentient's weapons
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Sentient::SwipeOff( Event *ev )
{
	Weapon         *weapon;
	weaponhand_t   hand;
	
	hand = WeaponHandNameToNum( ev->GetString( 1 ) );
	
	if ( hand == WEAPON_ERROR )
		return;
	
	weapon = GetActiveWeapon( hand );
	
	if ( weapon )
		weapon->SetAnim( "swipeoff", NULL );
}

//--------------------------------------------------------------
//
// Name:			SetWeaponAnim
// Class:			Sentient
//
// Description:		Put the weapon in the specified animation
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Sentient::SetWeaponAnim( Event *ev )
{
	Weapon			*weapon;
	weaponhand_t	hand;
	str				animname;
	
	animname = ev->GetString( 1 );
	hand = WeaponHandNameToNum( ev->GetString( 2 ) );
	
	if ( hand == WEAPON_ERROR )
		return;
	
	weapon = GetActiveWeapon( hand );
	
	if ( weapon )
		weapon->playAnim( animname );
}


//--------------------------------------------------------------
//
// Name:			DropItemEvent
// Class:			Sentient
//
// Description:		Drops the specified item to the ground as a pickup
//
// Parameters:		Event *ev
//						-- str itenName
//
// Returns:			None
//
//--------------------------------------------------------------
void Sentient::DropItemEvent( Event *ev )
{
	int   num, i;
	Item  *item;

	str itemName = ev->GetString( 1 );
	num = inventory.NumObjects();
	for( i = num; i >= 1; i-- )
	{
		item = ( Item * )G_GetEntity( inventory.ObjectAt( i ) );
		if ( item->getName() == itemName )
		{
			DropItem(item);
			return;
		}
	}
}


//--------------------------------------------------------------
//
// Name:			DropItem
// Class:			Sentient
//
// Description:		Drops the specified item.  This function 
//					may grow.
//
// Parameters:		Item *itemToDrop -- Item pointer to drop
//
// Returns:			None
//
//--------------------------------------------------------------
void Sentient::DropItem( Item *itemToDrop )
{
	if ( !itemToDrop )
		return;

	itemToDrop->Drop();
}


//--------------------------------------------------------------
//
// Name:			DropItemsOnDeath
// Class:			Sentient
//
// Description:		Drops the item/weapon when the sentient dies
//
// Parameters:		None
//
// Returns:			None
//
//--------------------------------------------------------------
void Sentient::DropItemsOnDeath()
{
	Weapon *weap = 0;
	weap = GetActiveWeapon(WEAPON_RIGHT);
	if ( !weap )
		weap = GetActiveWeapon(WEAPON_LEFT);
	if ( weap )
	{
		GameplayManager *gpm = GameplayManager::getTheGameplayManager();
		if ( gpm->hasProperty(weap->getArchetype(), "dropchance") )
		{
			float dropchance = gpm->getFloatValue(weap->getArchetype(), "dropchance");
			if ( G_Random() < dropchance )
				DropItem(weap);
		}

		if ( gpm->hasProperty(getArchetype(), "potionchance") )
		{
			str model;

			float potionchance = gpm->getFloatValue(getArchetype(), "potionchance");
			if ( G_Random() < potionchance )
			{
				model = gpm->getStringValue( "HealthPotion", "model");
			}
			else if ( G_Random() < potionchance * 2.0f )
			{
				model = gpm->getStringValue( "RedPotion", "model" );
			}

			if ( model.length() )
			{
				// Spawn the potion
				SpawnArgs args;
				Entity *ent;
				Item *item;
				args.setArg( "model", model );
				ent = args.Spawn();
				if ( !ent || !ent->isSubclassOf( Item ) )
					return;
				item = (Item *)ent;
				item->setOrigin( centroid );
				item->ProcessPendingEvents();
				item->PlaceItem();
				item->setOrigin( centroid );
				item->velocity = Vector( G_CRandom( 100.0f ), G_CRandom( 100.0f ), 200.0f + G_Random( 200.0f ) );
				item->edict->clipmask = CONTENTS_SOLID | CONTENTS_PLAYERCLIP;
				item->targetname = targetname;
				item->targetname += "_item";
				item->SetTargetName( item->targetname );
			}
		}
	}
}

//--------------------------------------------------------------
//
// Name:			WeaponEffectsAndSound
// Class:			Sentient
//
// Description:		Plays a weapon specified tiki effect at pos.
//					Also plays a sound.  All this comes from the gameplay database
//
// Parameters:		Entity *weapon -- The weapon to use (only need Entity portion)
//					const str& objname -- Object name to reference
//					Vector pos -- location for the tiki effect
//
// Returns:			None
//
//--------------------------------------------------------------
void Sentient::WeaponEffectsAndSound( Entity *weapon, const str& objname, Vector pos )
{
	if ( !weapon )
		return;

	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	str scopestr = weapon->getArchetype() + "." + objname;
	str effect = gpm->getStringValue(scopestr, "tikifx");
	if ( effect.length() )
		Entity::SpawnEffect(effect, pos, vec_zero, 2.0f);

	str snd = gpm->getStringValue(scopestr, "wav");
	if ( snd.length() )
	{
		float minpitch = gpm->getFloatValue(scopestr, "minpitch");
		float maxpitch = gpm->getFloatValue(scopestr, "maxpitch");
		float pitch = G_Random(maxpitch - minpitch) + minpitch;
		int channel = CHAN_BODY;
		float volume = -1.0f;
		float mindist = -1.0f;
		if ( gpm->hasProperty(scopestr,"channel") )
			channel = (int)gpm->getFloatValue(scopestr, "channel");
		if ( gpm->hasProperty(scopestr,"volume") )
			volume = (int)gpm->getFloatValue(scopestr, "volume");
		if ( gpm->hasProperty(scopestr,"mindist") )
			mindist = (int)gpm->getFloatValue(scopestr, "mindist");
		weapon->Sound(snd, channel, volume, mindist, NULL, pitch);
	}
}
