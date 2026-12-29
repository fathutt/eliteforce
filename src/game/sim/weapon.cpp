// GAME-10: Decomposed (core Weapon lifecycle, holstering, equipping and auto-switch)
//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/weapon.cpp                                    $
// $Revision:: 263                                                            $
//   $Author:: Steven                                                         $
//     $Date:: 10/13/03 9:43a                                                 $
//
// Copyright (C) 1997 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// Source file for Weapon class.  The weapon class is the base class for
// all weapons in the game.  Any entity created from a class derived from the weapon
// class will be usable by any Sentient (players and monsters) as a weapon.
//

#include "_pch_cpp.h"
#include "entity.h"
#include "item.h"
#include "weapon.h"
#include "scriptmaster.h"
#include "sentient.h"
#include "misc.h"
#include "specialfx.h"
#include "actor.h"
#include "weaputils.h"
#include "player.h"
#include "decals.h"
#include "gameplaymanager.h"
#include "borg_adapt.h"
#include "progression_system.h"
#include "zerog_system.h"

#include "sim_local.h"

//======================
//Weapon::Weapon
//======================
Weapon::Weapon()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	
	// Owner of the weapon
	owner					      = NULL;
	
	// Starting rank of the weapon
	rank					      = 0;
	
	// Amount of ammo required for weapon
	INITIALIZE_WEAPONMODE_VAR( ammorequired, 0 );
	
	// Starting ammo of the weapon
	INITIALIZE_WEAPONMODE_VAR( startammo, 0 );

	INITIALIZE_WEAPONMODE_VAR( _ammoBoost, 0 );
	
	// Amount of ammo the clip can hold
	INITIALIZE_WEAPONMODE_VAR( ammo_clip_size, 0 );
	
	// Amount of ammo in clip
	INITIALIZE_WEAPONMODE_VAR( ammo_in_clip, 0 );
	
	// Amount of time to pass before broadcasting a weapon sound again
	nextweaponsoundtime     = 0;
	
	// The initial state of the weapon
	weaponstate			      = WEAPON_HOLSTERED;
	
	// Is the weapon droppable when the owner is killed
	notdroppable            = false;
	
	// Aim animation for behavior of monsters
	aimanim                 = -1;
	aimframe                = 0;
	
	// start off unattached
	attached = false;
	
	// maximum effective firing distance (for autoaim)
	maxrange = 1000;
	
	// minimum safe firing distance (for AI)
	minrange = 0;
	
	// speed of the projectile (0 == infinite speed)
	memset( projectilespeed, 0, sizeof( projectilespeed ) );
	
	// default action_level_increment
	INITIALIZE_WEAPONMODE_VAR( action_level_increment, 2 );
	
	// Weapons don't move
	setMoveType( MOVETYPE_NONE );
	
	// What type of ammo this weapon fires
	INITIALIZE_WEAPONMODE_VAR( firetype, (firetype_t)0 );
	
	// Init the bullet specs
	INITIALIZE_WEAPONMODE_VAR( bulletdamage,    0 );
	INITIALIZE_WEAPONMODE_VAR( bulletcount,     1 );
	INITIALIZE_WEAPONMODE_VAR( bulletrange,     1024 );
	INITIALIZE_WEAPONMODE_VAR( bulletknockback, 0 );
	INITIALIZE_WEAPONMODE_VAR( ammo_type,       "" );
	INITIALIZE_WEAPONMODE_VAR( loopfire,        false );
	//INITIALIZE_WEAPONMODE_VAR( fullanimfire,    false );
	INITIALIZE_WEAPONMODE_VAR( burstmode,		  false);
	burstcount = 0;
	burstcountmax = 0;
	
	// Init the max amount of time a weapon may be charged (5 seconds)
	INITIALIZE_WEAPONMODE_VAR( max_charge_time,   5 );
	charge_fraction = 1.0f;
	
	// Tag to attach this weapon to on its owner when used in the left hand and in the right hand
	left_attachToTag  = "tag_lhand";
	right_attachToTag = "tag_rhand";
	dual_attachToTag  = "tag_weapon_dual";
	
	// putaway is flagged true when the weapon should be put away by state machine
	putaway = false;
	
	// Default to being able to use the weapon in any hand
	hand    = WEAPON_ANY;
	
	// This is used for setting mode functionality when initializing stuff
	firemodeindex = FIRE_MODE1;
	
	// Name and index
	setName( "Unnamed Weapon" );
	
	// do better lighting on all weapons
	edict->s.renderfx |= RF_EXTRALIGHT;
	
	// make all weapons RF_WEAPONMODELs
	edict->s.renderfx |= RF_WEAPONMODEL;
	
	// Weapons do not auto aim automatically
	autoAimTargetSelectionAngle = 0;
	autoAimLockonAngle = 0;
	// No crosshair visible
	crosshair = false;
	
	// Don't torsoaim
	torsoaim = false;
	
	// Weapons default to making noise
	quiet = false;
	next_noise_time = 0;
	next_noammo_time = 0;
	
	// Used to keep track of last angles and scale before holstering
	lastValid = false;
	lastScale = 1.0f;
	holsterScale = 1.0f;
	_weildedScale = 0.5f;
	
	// Weapon will not be putaway by default when out of ammo
	auto_putaway = false;
	
	// Weapon will be able to be used when it has no ammo
	use_no_ammo  = true;
	
	// Default accuracy value
	for ( int i=0; i<MAX_FIREMODES; i++ )
	{
		for ( int j=0; j<MAX_ACCURACYTYPES; j++ )
		{
			accuracy[i][j] = 0.0; // Defaults to perfect accuracy
		}
	}
		
	aimtype = ACCURACY_STOPPED;
	
	// Reticule and zoom fov defaults
	reticuletime = 0.0;
	zoomfov = 90.0;
	_lastZoomFov = 90.0f;
	
	usesameclip = false;
	
	curmode = FIRE_MODE1;
	maxmode = FIRE_MODE2;
	
	chargetime = 0.0;
	
	switchmode = false;
	targetidle = false;
	targetidleflag = false;
	
	chx = 0;
	chy = 0;
	
	donefiring = false;
	
	zoomed = false;
	useActorAiming = false;
	
	INITIALIZE_WEAPONMODE_VAR(next_fire_time, 0.0f);
	INITIALIZE_WEAPONMODE_VAR(fire_timer, 0.0f);
	
	INITIALIZE_WEAPONMODE_VAR( meansofdeath, MOD_SWORD );
	
	targetingSkin = 0;
	shootingSkin = 0;
	_fullAmmoSkin = 0;
	_fullAmmoMode = FIRE_MODE1;
	
	_powerRating	  = 0.0f;
	_projectileDamage = 0.0f;
	_projectileSpeed  = 0.0f;
	_arcProjectile = false;
	_lowArcRange = 256.0f;
	_playMissSound = false;
	
	defaultMoveSpeedModifier = 1.0f;
	INITIALIZE_WEAPONMODE_VAR( shootingMoveSpeedModifier, 1.0f );
	
	INITIALIZE_WEAPONMODE_VAR( _viewShakeMagnitude, 0.0f );
	INITIALIZE_WEAPONMODE_VAR( _viewShakeDuration, 0.0f );

	_maxViewShakeChange = 10.0f;
	
	INITIALIZE_WEAPONMODE_VAR( _burstModeDelay, 0.0f );
	
	INITIALIZE_WEAPONMODE_VAR( _noAmmoMode, false );
	
	INITIALIZE_WEAPONMODE_VAR( _noDelay, false );

	INITIALIZE_WEAPONMODE_VAR( _chargedModels, 0 );
	
	PostEvent( EV_Weapon_Idle, 0.0f );

	_controllingProjectile = false;
	_controllingProjectileHidden = false;

	startfiretime = 0.0f;

	INITIALIZE_WEAPONMODE_VAR( _spreadAnims, 0 );
	INITIALIZE_WEAPONMODE_VAR( _spreadTime, 0.0f );

	INITIALIZE_WEAPONMODE_VAR( _meleeWidth,   15.0f );
	INITIALIZE_WEAPONMODE_VAR( _meleeHeight , 45.0f );
	INITIALIZE_WEAPONMODE_VAR( _meleeLength,  96.0f );

	// Regen stuff

	INITIALIZE_WEAPONMODE_VAR( _regenAmount,  0 );
	INITIALIZE_WEAPONMODE_VAR( _regenTime,  0.0f );
	INITIALIZE_WEAPONMODE_VAR( _regenOnlyWhenIdle,  false );
	INITIALIZE_WEAPONMODE_VAR( _nextRegenTime,  0.0f );

	_zoomStage = ZOOM_STAGE_1;

	setRespawnTime( 10 );

	_autoReload = true;

	_allowAutoSwitch = true;

	edict->s.renderfx |= RF_CHILDREN_DONT_INHERIT_ALPHA;

	_nextSwitchTime = 0.0f;

	phaserMode_ = hz_sim::PhaserMode::Kill;
	freqBand_ = 0;
	lastReloadButton_ = false;
	turnThinkOn();
}

//======================
//Weapon::Weapon
//======================
Weapon::Weapon( const char * )
{
	// The tik file holds all the information available for a weapon
	Weapon();
}

//======================
//Weapon::~Weapon
//======================
Weapon::~Weapon()
{
	DetachGun();
}

//======================
//Weapon::GetRank
//======================
int Weapon::GetRank( void )
{
	return rank;
}

//======================
//Weapon::GetOrder
//======================
int Weapon::GetOrder( void )
{
	return order;
}

//======================
//Weapon::GetStartAmmo
//======================
int Weapon::GetStartAmmo( firemode_t mode )
{
	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );
	
	if ( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) )
		return startammo[mode];
	else
	{
		warning( "Weapon::GetStartAmmo", "Invalid mode %d\n", mode );
		return 0;
	}
}

int Weapon::getAmmoBoost( firemode_t mode )
{
	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );
	
	if ( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) )
	{
		return _ammoBoost[ mode ];
	}
	else
	{
		warning( "Weapon::getAmmoBoost", "Invalid mode %d\n", mode );
		return 0;
	}
}

//======================
//Weapon::GetAmmoType
//======================
str Weapon::GetAmmoType( firemode_t mode )
{
	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );
	
	if ( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) )
		return ammo_type[mode];
	else
	{
		warning( "Weapon::GetAmmoType", "Invalid mode %d\n", mode );
		return "UnknownAmmo";
	}
}

//-----------------------------------------------------
//
// Name:		GetRequiredAmmo	
// Class:		Weapon
//
// Description:	Retrieves the required amount of ammo to fire one round
//
// Parameters:	mode - the firing mode.
//
// Returns:		None
//-----------------------------------------------------
int Weapon::GetRequiredAmmo( firemode_t mode )
{
	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );

	return ammorequired[mode];
}

//======================
//Weapon::GetClipSize
//======================
int Weapon::GetClipSize( firemode_t mode )
{
	firemode_t clipToUse;
	
	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );
	
	if ( usesameclip )
		clipToUse = FIRE_MODE1;
	else
		clipToUse = mode;
	
	if ( ( clipToUse >= 0 ) && ( clipToUse < MAX_FIREMODES ) )
		return ammo_clip_size[clipToUse];
	else
	{
		warning( "Weapon::GetClipSize", "Invalid mode %d\n", clipToUse );
		return 0;
	}
}

//======================
//Weapon::SetOwner
//======================
void Weapon::SetOwner( Sentient *ent )
{
	assert( ent );
	if ( !ent )
	{
		// return to avoid any buggy behaviour
		return;
	}
	
	Item::SetOwner( ent );
	
	setOrigin( vec_zero );
	setAngles( vec_zero );
}

//======================
//Weapon::ForceState
//======================
void Weapon::ForceState( weaponstate_t state )
{
	weaponstate = state;
}

//======================
//Weapon::PutAway
//======================
void Weapon::PutAway( void )
{
	//	int i;
	//	int original_ammo_count;
	//	int new_ammo_count;
	
	if ( owner && owner->isSubclassOf( Actor ) )
	{
		Event *newEvent = new Event( EV_DisplayEffect );
		newEvent->AddString( "TransportOut" );
		newEvent->AddString( "FederationWeapons" );
		ProcessEvent( newEvent );
	}

	if ( _controllingProjectile )
	{
		toggleProjectileControl();
	}
	
	// set the putaway flag to true, so the state machine know to put this weapon away
	putaway = true;
	
	if ( !owner )
		return;

	Uninitialize();
	
	// Give ammo back to owner
	/*
	for( i = 0 ; i < MAX_FIREMODES ; i++ )
	{
		if ( ammo_in_clip[ i ] )
		{
			// Add ammo to owner
			original_ammo_count = owner->AmmoCount( ammo_type[ i ] );
			owner->GiveAmmo( ammo_type[ i ], ammo_in_clip[ i ] );
			new_ammo_count = owner->AmmoCount( ammo_type[ i ] );
	
			// Subtract ammo from weapon
	  
			ammo_in_clip[ i ] = ammo_in_clip[ i ] - (new_ammo_count - original_ammo_count);
		
			owner->AmmoAmountInClipChanged( ammo_type[ i ], ammo_in_clip[ i ] );
		}
	}*/
}

//======================
//Weapon::DetachFromOwner
//======================
void Weapon::DetachFromOwner( void )
{
	if ( edict->s.renderfx | RF_DONTDRAW )
		animate->StopAnimatingAtEnd();
	else
		animate->StopAnimating();

	DetachGun();
	weaponstate = WEAPON_HOLSTERED;
	current_attachToTag = "";

	Uninitialize();
}

//======================
//Weapon::AttachToOwner
//======================
void Weapon::AttachToOwner( weaponhand_t hand )
{
	AttachGun( hand , false );
	turnThinkOn();
	
	if ( targetidle )
		PostEvent(EV_Weapon_TargetIdleThink, TargetIdleTime);

	ForceIdle();
}

//======================
//Weapon::AttachToHolster
//======================
void Weapon::AttachToHolster( weaponhand_t hand )
{
	AttachGun( hand, true );
	animate->RandomAnimate( "holster", EV_Weapon_Idle );
}

//======================
//Weapon::Drop
//======================
qboolean Weapon::Drop( void )
{
	float radius;
	Vector temp;
	int i;
	
	if ( !owner )
	{
		return false;
	}
	
	if ( !IsDroppable() )
	{
		return false;
	}
	
	DetachGun();

	// Get rid of special effect stuff

	CancelEventsOfType( EV_DisplayEffect );
	CancelEventsOfType( EV_FadeIn );
	clearCustomShader();
	setAlpha( 1.0f );
	edict->s.renderfx &= ~RF_FORCE_ALPHA_EFFECTS;
	edict->s.renderfx &= ~RF_FORCE_ALPHA;

	if ( _controllingProjectile )
	{
		toggleProjectileControl();
	}

	temp[ 1 ] = 64.0;
	temp[ 2 ] = 48.0;
	if ( owner )
	{
		setOrigin( owner->origin + temp );
	}
	else
	{
		setOrigin( origin + temp );
	}
	
	// hack to fix the bounds when the gun is dropped
	// once dropped reset the rotated bounds
	flags |= FL_ROTATEDBOUNDS;
	
	if ( ( mins == vec_zero ) && ( maxs == vec_zero ) )
	{
		gi.CalculateBounds( edict->s.modelindex, edict->s.scale, mins, maxs );
		radius = ( mins - maxs ).length() * 2.0f;
		mins.x = mins.y = -radius;
		maxs.x = maxs.y = radius;
		setSize( mins, maxs );
	}
	
	// stop animating
	ForceIdle();
	animate->SetFrame( 0 );
	
	// drop the weapon
	PlaceItem();
	if ( owner )
	{
		temp[ 0 ] = G_CRandom( 50.0f );
		temp[ 1 ] = G_CRandom( 50.0f );
		temp[ 2 ] = 250.0f;
		velocity = owner->velocity * 0.5f + temp;
		setAngles( owner->angles );
	}
	
	avelocity = Vector( 0.0f, G_CRandom( 360.0f ), 0.0f );

	// Get rid of all of the ammo in the weapon

	for ( i = 0 ; i < MAX_FIREMODES ; i++ )
	{
		ammo_in_clip[ i ] = 0;
	}
	
	// FIXME - Make this work right if we need it
	/*
	if ( owner && owner->isClient() )
	{
		spawnflags |= DROPPED_PLAYER_ITEM;
		if ( ammo_clip_size )
			startammo = ammo_in_clip;
		else
			startammo = 0;
	
		// If owner is dead, put all his ammo of that type in the gun.
		if ( owner->deadflag )
		{
			startammo = AmmoAvailable();
		}
	}
	else
	{
		spawnflags |= DROPPED_ITEM;
		if ( ammo_clip_size && ammo_in_clip )
			startammo = ammo_in_clip;
		else
			startammo >>= 2;
	  
		if ( startammo == 0 )
		{
			startammo = 1;
		}
	}
	*/
	
	// Wait some time before the last owner can pickup this weapon
	last_owner = owner;
	last_owner_trigger_time = level.time + 2.5f;
	
	// Cancel reloading events
	CancelEventsOfType( EV_Weapon_DoneReloading );
	CancelEventsOfType( EV_Weapon_DoneReloadingBurst );
	
	// Remove this from the owner's item list
	if ( owner )
	{
		owner->RemoveItem( this );
	}
	
	owner = NULL;

	// Fade out dropped weapons, to keep down the clutter
	PostEvent( EV_FadeOut, 30.0f );

	Uninitialize();
	return true;
}

//======================
//Weapon::DetachGun
//======================
void Weapon::DetachGun( void )
{
	if ( attached )
	{
		StopSound( CHAN_WEAPONIDLE );
		attached = false;
		detach();
		hideModel();

		clearDisplayEffects();

		if ( lastValid )
		{
			// Restore the last scale

			setScale( lastScale );
			lastValid = false;
		}
	}
}

//======================
//Weapon::AttachGun
//======================
void Weapon::AttachGun( weaponhand_t hand, qboolean holstering )
{
	int tag_num = 0;
	
	if ( !owner )
	{
		current_attachToTag = "";
		return;
	}
	
	if ( attached )
	{
		DetachGun();
	}
	
	if ( holstering )
	{
		// Save off these values if we are holstering the weapon.  We will restore them when
		// the users raises the weapons again.
		lastAngles = this->angles;
		lastScale  = this->edict->s.scale;
		lastValid  = true;
	}
	else
	{
		lastScale  = this->edict->s.scale;
		lastValid  = true;

		if ( owner->isSubclassOf( Player ) )
		{
			if ( mp_bigGunMode->integer )
				setScale( _weildedScale * 2.0f );
			else
				setScale( _weildedScale );
		}
	}
	/* else if ( lastValid )
	{

		// Restore the last
		setScale( lastScale );
		setAngles( lastAngles );
		lastValid = false;
	} */

	
	switch( hand )
	{
	case WEAPON_LEFT:
		if ( holstering )
		{
			current_attachToTag = leftholster_attachToTag;
			setAngles( leftHolsterAngles );
			setScale( holsterScale );
		}
		else
		{
			current_attachToTag = left_attachToTag;
		}
		break;
	case WEAPON_RIGHT:
	case WEAPON_DUAL:
		if ( holstering )
		{
			current_attachToTag = rightholster_attachToTag;
			setAngles( rightHolsterAngles );
			setScale( holsterScale );
		}
		else
		{
			current_attachToTag = right_attachToTag;
		}
		break;
		
	default:
		warning( "Weapon::AttachGun", "Invalid hand for attachment of weapon specified" );
		break;
	}
	
	if ( !current_attachToTag.length() )
		return;
	
	tag_num = gi.Tag_NumForName( owner->edict->s.modelindex, this->current_attachToTag.c_str() );
	
	NoLerpThisFrame();
	if	( tag_num >= 0 )
	   {
		attached = true;
		
		attach( owner->entnum, tag_num, false );
		
		showModel();
		setOrigin();

		if ( owner && owner->isSubclassOf( Actor ) )
		{
			Event *newEvent = new Event( EV_DisplayEffect );
			newEvent->AddString( "TransportIn" );
			newEvent->AddString( "FederationWeapons" );
			ProcessEvent( newEvent );
		}
	}
	else
	{
		warning( "Weapon::AttachGun", "Attachment of weapon to tag \"%s\": Tag Not Found\n", this->current_attachToTag.c_str() );
	}
}

//======================
//Weapon::GiveStartingAmmo
//======================
void Weapon::GiveStartingAmmo( Event *ev )
{
	str   ammotype;
	int   mode;
	Entity *entityToGiveAmmo;
	Sentient *sentient;
	
	if ( ev->NumArgs() > 0 )
		entityToGiveAmmo = ev->GetEntity( 1 );
	else
		entityToGiveAmmo = owner;
	
	if ( !entityToGiveAmmo || !entityToGiveAmmo->isSubclassOf( Sentient ) )
	{
		assert( entityToGiveAmmo );
		
		warning( "Weapon::GiveStartingAmmo", "Could not give ammo\n" );
		return;
	}
	
	sentient = reinterpret_cast<Sentient *>(entityToGiveAmmo);
	
	// Give the player the starting ammo
	
	for ( mode=FIRE_MODE1; mode<MAX_FIREMODES; mode++ )
	{
		ammotype = GetAmmoType( ( firemode_t )mode );
		
		if ( ammotype.length() )
		{
			sentient->GiveAmmo( ammotype, this->GetStartAmmo( ( firemode_t )mode ), false );
		}
	}
}

//======================
//Weapon::PickupWeapon
//======================
void Weapon::PickupWeapon( Event *ev )
{
	Sentient       *sen;
	Entity         *other;
	Weapon         *weapon;
	qboolean       hasweapon;
	//qboolean       giveammo[MAX_FIREMODES];
	//int            mode;
	
	other = ev->GetEntity( 1 );
	
	if ( !other )
		return;
	
	if ( !other->isSubclassOf( Sentient ) )
	{
		return;
	}
	
	sen = ( Sentient * )other;

	if ( !Pickupable( other ) )
		return;
	
	// If this is the last owner, check to see if he can pick it up
	if ( ( sen == last_owner ) && ( level.time < last_owner_trigger_time ) )
	{
		return;
	}
	
	hasweapon = sen->HasItem( item_name );
	
	
	if ( hasweapon )
	{
		Event *event;
		
		event = new Event( EV_Weapon_GiveAmmoBoost );
		event->AddEntity( other );
		ProcessEvent( event );
		
		ItemPickup( other, false );
	}
	else
	{
		weapon = ( Weapon * )ItemPickup( other );
		
		if ( !weapon )
		{
			// Item Pickup failed, so don't give ammo either.
			return;
		}
	}
	/*   else
	{
		for ( mode = FIRE_MODE1; mode < MAX_FIREMODES; mode++ )
		{
			giveammo[mode] = ( sen->isClient() && ammo_type[mode].length() && startammo[mode] );
	
			if ( !giveammo[mode] )
			{
				return;
			}
	  
			sen->GiveAmmo( ammo_type[mode].c_str(), startammo[mode] );
		}
	} */
}

//======================
//Weapon::ForceIdle
//======================
void Weapon::ForceIdle( void )
{
	// Force the weapon to the idle animation
	weaponstate = WEAPON_READY;
	
	// Clear our fire timer
	//INITIALIZE_WEAPONMODE_VAR(next_fire_time, 0.0);
	
	float r = G_Random(100.0f);
	char anim[128];
	
	
	int animNum = gi.Anim_NumForName( edict->s.modelindex, "idle_onground" );
	(void)animNum;
	
	// If this is a switchmode weapon, we have a very different idle system
	if ( switchmode )
	{
		if ( r < 5.0f )
		{
			snprintf( anim, sizeof( anim ), "idle_rare_mode%d", (int)curmode + 1 );
			if ( animate->HasAnim( anim ) )
			{
				animate->RandomAnimate( anim );
				return;
			}
		}
		
		if ( r < 15.0f )
		{
			snprintf( anim, sizeof( anim ), "idle_uncommon_mode%d", (int)curmode + 1 );
			if ( animate->HasAnim( anim ) )
			{
				animate->RandomAnimate( anim );
				return;
			}
		}
		
		snprintf( anim, sizeof( anim ), "idle_common_mode%d", (int)curmode + 1 );
		if ( animate->HasAnim( anim ) )
		{
			animate->RandomAnimate( anim );
			return;
		}
		
		// We shouldn't get here if the anims are set up correctly
		// for the switch mode weapon
		animate->RandomAnimate("idle");
		return;
	}
	
	if ( r < 5.0f && animate->HasAnim("idle_rare") )
	{
		animate->RandomAnimate( "idle_rare" );
		return;
	}
	
	if ( r < 15.0 && animate->HasAnim("idle_uncommon") )
	{
		animate->RandomAnimate("idle_uncommon");
		return;
	}
	
	if ( animate->HasAnim("idle_common") )
	{
		animate->RandomAnimate( "idle_common" );
		return;
	}
	
	// We shouldn't get here if the anims are set up correctly
	animate->RandomAnimate("idle");
}

//======================
//Weapon::DoneRaising
//======================
void Weapon::DoneRaising( Event * )
{
	Event *event;
	
	weaponstate = WEAPON_READY;
	ForceIdle();
	
	if ( !owner )
	{
		PostEvent( EV_Remove, 0.0f );
		return;
	}
	
	event = new Event( EV_Weapon_DoneReloading );
	event->AddInteger( FIRE_MODE1 );
	ProcessEvent( event );
	
	event = new Event( EV_Weapon_DoneReloading );
	event->AddInteger( FIRE_MODE2 );
	ProcessEvent( event );
	
	if ( targetidle )
		PostEvent(EV_Weapon_TargetIdleThink, TargetIdleTime);
}

//----------------------------------------------------------------
// Name:			playAnim
// Class:			Weapon
//
// Description:		Plays the specified animation and marks its weapon state as animating
//
// Parameters:		const str &animName			- name of the animation to play
//					bool animatingFlag			- defaults to true
//
// Returns:			none
//----------------------------------------------------------------
void Weapon::playAnim( const str &animName, bool animatingFlag )
{ 
	if ( animate->HasAnim( animName.c_str() ) )
	{
		if ( animatingFlag )
			weaponstate = WEAPON_ANIMATING;

		SetAnim( animName, EV_Weapon_DoneAnimating );
	}
}

//===============================================================
// Name:		PassToAnimate
// Class:		Weapon
//
// Description: Passes the event to the animation object, and gives
//				the weapon a chance to add additional special effects.
//				If the animation object doesn't exist, creates it.
// 
// Parameters:	Event* -- an animation related event.
//
// Returns:		None
// 
//===============================================================
void Weapon::PassToAnimate( Event *ev )
{
	if ( !animate )
	{
		animate = new Animate( this );
	}
	Event *new_event = new Event( ev );
	animate->ProcessEvent( new_event );
	AddEffectsAnims();
}

//===============================================================
// Name:		AddEffectsAnims
// Class:		Weapon
//
// Description: Adds the effect anims for a weapon.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void Weapon::AddEffectsAnims( void )
{
}

//======================
//Weapon::DoneAnimating
//======================
void Weapon::DoneAnimating( Event * )
{
	weaponstate = WEAPON_READY;
	
	if ( !owner )
		PostEvent( EV_Remove, 0.0f );
	
	return;
}

//======================
//Weapon::GetMaxRange
//======================
float	Weapon::GetMaxRange( void )
{
	return maxrange;
}

//======================
//Weapon::GetMinRange
//======================
float	Weapon::GetMinRange( void )
{
	return minrange;
}

//======================
//Weapon::SetMaxRange
//======================
void Weapon::SetMaxRange( float val )
{
	maxrange = val;
}

//======================
//Weapon::SetMinRange
//======================
void Weapon::SetMinRange( float val )
{
	minrange = val;
}

//======================
//Weapon::Removable
//======================
qboolean Weapon::Removable( void )
{
	return true;
}

//======================
//Weapon::Pickupable
//======================
qboolean Weapon::Pickupable( Entity *other )
{
	Sentient *sen;
	
	if ( !other->isSubclassOf( Sentient ) )
	{
		return false;
	}
	else if ( !other->isClient() )
	{
		return false;
	}

	if ( getSolidType() == SOLID_NOT )
	{
		return false;
	}

	sen = ( Sentient * )other;
	(void)sen;
	return true;
}

//======================
//Weapon::AutoChange
//======================
qboolean Weapon::AutoChange( void )
{
	return true;
}

//======================
//Weapon::ClipAmmo
//======================
int Weapon::ClipAmmo( firemode_t mode )
{
	firemode_t clipToUse;
	
	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );
	
	if ( !( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) ) )
		warning( "Weapon::ClipAmmo", "Invalid mode %d\n", mode );
	
	if ( usesameclip )
		clipToUse = FIRE_MODE1;
	else
		clipToUse = mode;
	
	if (ammo_clip_size[clipToUse])
		return ammo_in_clip[clipToUse];
	else
		return -1;
}

//======================
//Weapon::SetActionLevelIncrement
//======================
void Weapon::SetActionLevelIncrement( Event *ev )
{
	assert( ( firemodeindex >= 0 ) && ( firemodeindex < MAX_FIREMODES ) );
	action_level_increment[firemodeindex] = ev->GetInteger( 1 );
}

//======================
//Weapon::ActionLevelIncrement
//======================
int Weapon::ActionLevelIncrement( firemode_t mode )
{
	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );
	
	if ( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) )
		return action_level_increment[mode];
	else
	{
		warning( "Weapon::ActionLevelIncrement", "Invalid mode %d\n", mode );
		return 0;
	}
}

//======================
//Weapon::IsDroppable
//======================
qboolean Weapon::IsDroppable( void )
{
	if ( notdroppable )
	{
		return false;
	}
	else
	{
		return true;
	}
}

//======================
//Weapon::GetFireType
//======================
firetype_t Weapon::GetFireType( firemode_t mode )
{
	return firetype[mode];
}

//======================
//Weapon::GetMeansOfDeath
//======================
meansOfDeath_t Weapon::GetMeansOfDeath( firemode_t mode )
{
	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );
	
	if ( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) )
		return meansofdeath[mode];
	else
	{
		warning( "Weapon::GetMeansOfDeath", "Invalid mode %d\n", mode );
		return MOD_NONE;
	}
}

void Weapon::DonePutaway( Event * )
{
	//int i;

	// Tell the state machine we're lowering the weapon
	// so it will continue to do it's normal deactivate code
	weaponstate = WEAPON_LOWERING;

	if ( zoomed )
	{
		CancelEventsOfType( EV_Weapon_Zoom );	
		ProcessEvent( EV_Weapon_Zoom );	
	}

	if ( _controllingProjectile )
	{
		toggleProjectileControl();
	}

	// No longer targeting anyone

	//SetTargetedEntity( NULL );

	if ( targetidle )
		CancelEventsOfType( EV_Weapon_TargetIdleThink );

	// Move ammo from weapon back to owner if possible

	/* if ( owner )
	{
		for ( i = 0 ; i < MAX_FIREMODES ; i++ )
		{
			if ( ammo_in_clip[ i ] )
			{
				int maxAmount;
				int amount;

				maxAmount = owner->MaxAmmoCount( ammo_type[ i ] ) - owner->AmmoCount( ammo_type[ i ] );

				if ( maxAmount > ammo_in_clip[ i ] )
					amount = ammo_in_clip[ i ];
				else
					amount = maxAmount;

				owner->GiveAmmo( ammo_type[ i ], amount, false );
				ammo_in_clip[ i ] -= amount;
				owner->AmmoAmountInClipChanged( ammo_type[ i ], ammo_in_clip[ i ] );
			}
		}
	} */
}

void Weapon::SetCHOffset(int chx, int chy)
{
	this->chx = chx;
	this->chy = chy;
}

void Weapon::SetRealViewOrigin( const Vector &rv )
{
	realvieworg = rv;
}

void Weapon::SetThirdPerson( qboolean tp )
{
	thirdperson = tp;
}

void Weapon::ProcessTargetedEntity( EntityPtr entity )
{
	
	Player* player;
	assert(owner);

	if ( !owner )
		return;

	player =  (Player*) (Sentient*)owner;
	if(player == 0)
		return;
	
	if ( targetingSkin )
	{
		ChangeSkin( targetingSkin, false );
		
		if ( entity && entity->isSubclassOf( Actor ) )
		{
			
			Actor *actor = (Actor *)entity.Pointer();
			
			if ( !actor->deadflag && ( actor->actortype == IS_ENEMY ) )
				ChangeSkin( targetingSkin, true );
				
		}
	}

	if(entity != 0)
	{
		entity->edict->s.eFlags |= EF_DISPLAY_DESC1;
	}

}

//----------------------------------------------------------------
// Name:			setMoveSpeedModifier
// Class:			Weapon
//
// Description:		Sets the move speed modifier (when not firing)
//
// Parameters:		Event *ev			- float, specifies modifier
//
// Returns:			none
//----------------------------------------------------------------
void Weapon::setMoveSpeedModifier( Event *ev )
{
	defaultMoveSpeedModifier = ev->GetFloat( 1 );
}

//----------------------------------------------------------------
// Name:			setShootingMoveSpeedModifier
// Class:			Weapon
//
// Description:		Sets the move speed modified for a particular mode
//
// Parameters:		Event *ev			- float, specifies modifier
//
// Returns:			none
//----------------------------------------------------------------
void Weapon::setShootingMoveSpeedModifier( Event *ev )
{
	shootingMoveSpeedModifier[ firemodeindex ] = ev->GetFloat( 1 );
}

//----------------------------------------------------------------
// Name:			getMoveSpeedModifier
// Class:			Weapon
//
// Description:		Gets the current move speed modifier
//
// Parameters:		none
//
// Returns:			float				- the move speed modifier
//----------------------------------------------------------------
float Weapon::getMoveSpeedModifier( void )
{
	if ( weaponstate == WEAPON_FIRING )
		return shootingMoveSpeedModifier[ curmode ];
	else
		return defaultMoveSpeedModifier;
}

//----------------------------------------------------------------
// Name:			clearViewShake
// Class:			Weapon
//
// Description:		Clears the view shake angles
//
// Parameters:		none
//
// Returns:			none
//----------------------------------------------------------------
void Weapon::clearViewShake( Event * )
{
	viewShake = vec_zero;
	CancelEventsOfType( EV_Weapon_ReduceViewShake );
}

//----------------------------------------------------------------
// Name:			getViewShake
// Class:			Weapon
//
// Description:		Gets the angles to shake the view
//
// Parameters:		none
//
// Returns:			Vector					- angles to shake the view by
//----------------------------------------------------------------
Vector Weapon::getViewShake( void )
{
	return viewShake;
}

//--------------------------------------------------------------
//
// Name:			processGameplayData
// Class:			Weapon
//
// Description:		Called usually from the tiki file after all other
//					server side events are called.
//
// Parameters:		Event *ev -- not used
//
// Returns:			None
//
//--------------------------------------------------------------
void Weapon::processGameplayData( Event * )
{
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	if ( !gpm->hasObject(getArchetype()) )
		return;

	str objname = getArchetype();
	str useanim, usetype, usethread;
	if ( gpm->hasProperty(objname, "useanim") )
		useanim = gpm->getStringValue(objname, "useanim");
	if ( gpm->hasProperty(objname, "usethread") )
		usethread = gpm->getStringValue(objname, "usethread");
	if ( gpm->hasProperty(objname + ".Pickup", "icon") )
		usetype = gpm->getStringValue(objname + ".Pickup", "icon");

	// If any of these strings were set, add to our UseData object.
	if ( useanim.length() || usethread.length() || usetype.length() )
	{
		if ( !useData )
			useData = std::make_unique<UseData>();
		
		useData->setUseAnim(useanim);
		useData->setUseThread(usethread);
		useData->setUseType(usetype);
	}
}

float Weapon::RespawnTime( void )
{
	return respawntime;
}

bool Weapon::hasNoAmmoMode( firemode_t mode )
{
	return _noAmmoMode[ mode ];
}

bool Weapon::isModeNoDelay( firemode_t mode )
{
	return _noDelay[ mode ];
}

bool Weapon::getControllingProjectile( void )
{
	return _controllingProjectile;
}

bool Weapon::canReload( void )
{
	if ( weaponstate != WEAPON_READY )
		return false;

	return true;
}

int Weapon::getAmmoInClip( firemode_t mode )
{
	firemode_t clipToUse;
	
	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );
	
	if ( usesameclip )
		clipToUse = FIRE_MODE1;
	else
		clipToUse = mode;

	if ( ( clipToUse >= 0 ) && ( clipToUse < MAX_FIREMODES ) )
	{
		if ( ammo_clip_size[ clipToUse ] )
		{
			return ammo_in_clip[ clipToUse ];
		}
	}

	return 0;
}

void Weapon::cacheStrings( void )
{
	G_FindConfigstringIndex( va( "$$PickedUpThe$$ $$Weapon-%s$$\n", getName().c_str() ), CS_GENERAL_STRINGS, MAX_GENERAL_STRINGS, true );
}

void Weapon::Think( void )
{
	int i;

	for( i = 0 ; i < MAX_FIREMODES ; i++ )
	{
		if ( owner && ( _regenAmount[ i ] > 0 ) && ( _nextRegenTime[ i ] < level.time ) )
		//if ( ( attached ) && ( _regenAmount[ i ] > 0 ) && ( _nextRegenTime[ i ] < level.time ) )
		{
			owner->GiveAmmo( ammo_type[ i ], _regenAmount[ i ], false );

			_nextRegenTime[ i ] = level.time + _regenTime[ i ];
		}
	}

	if ( attached && _fullAmmoSkin )
	{
		bool full = false;
		firemode_t modeToCheck;

		if ( usesameclip )
			modeToCheck = FIRE_MODE1;
		else
			modeToCheck = _fullAmmoMode;

		if ( ammo_clip_size[ modeToCheck ] > 0 )
		{
			if ( ammo_in_clip[ modeToCheck ] == ammo_clip_size[ modeToCheck ] )
				full = true;
		}
		else
		{
			if ( ( owner ) && ( owner->AmmoCount( ammo_type[ modeToCheck ] ) == owner->MaxAmmoCount( ammo_type[ modeToCheck ] ) ) )
				full = true;
		}

		if ( full )
		{
			ChangeSkin( _fullAmmoSkin, true );
		}
		else
		{
			ChangeSkin( _fullAmmoSkin, false );
		}
	}

	if ( hz_sim::IsThermalFedWeapon( *this ) )
	{
		const float pos[3] = {
			owner ? owner->centroid.x : origin.x,
			owner ? owner->centroid.y : origin.y,
			owner ? owner->centroid.z : origin.z,
		};
		const bool inVacuum = hz_sim::ZeroGSystem::Get().IsPointInVacuum( pos );
		const bool cryo = hz_sim::ProgressionSystem::Get().IsModuleEquipped( hz_sim::MODBIT_CRYO_HEAT_SINK );

		if ( owner && owner->isSubclassOf( Player ) )
		{
			Player* pl = static_cast<Player*>( static_cast<Sentient*>( owner ) );
			if ( pl->IsActiveWeapon( this ) )
			{
				const bool reloadPressed = pl->isButtonDown( BUTTON_RELOAD );
				if ( reloadPressed && !lastReloadButton_ && thermalState_.phase == hz_sim::ThermalPhase::Overheated )
				{
					hz_sim::TryActiveCool( thermalState_ );
				}
				lastReloadButton_ = reloadPressed;
			}
		}

		hz_sim::UpdateThermalState( thermalState_, level.frametime, false, inVacuum,
									cryo ? 0.75f : 1.0f, cryo ? 1.30f : 1.0f );
	}
}

bool Weapon::shouldAutoSwitch( firemode_t mode )
{
	Player *player;
	int i;
	firemode_t modeToCheck;

	if ( !owner || !owner->isSubclassOf( Player ) )
		return false;

	player = (Player *)(Sentient *)owner;

	if ( HasAmmo( mode ) )
		return false;

	if ( !_allowAutoSwitch )
		return false;

	if ( player->edict->svflags & SVF_BOT )
		return true;

	if ( !player->getAutoSwitchWeapons() )
		return false;

	for ( i = 0 ; i < MAX_FIREMODES ; i++ )
	{
		if ( usesameclip )
			modeToCheck = FIRE_MODE1;
		else
			modeToCheck = (firemode_t)i;

		if ( HasAmmo( modeToCheck ) )
			return false;

		if ( firetype[ i ] == FT_TRIGGER_PROJECTILE )
		{
			if ( _nextSwitchTime > level.time )
			{
				return false;
			}
		}
	}

	return true;
}

int Weapon::getWeaponPriority( void )
{
	int priority;
	str currentWeaponName;

	for ( priority = 0 ; priority < 14 ; priority++ )
	{
		currentWeaponName = getWeaponByPriority( priority );

		if ( currentWeaponName == getName() )
			return priority;
	}

	return 100;
}

str Weapon::getWeaponByPriority( int priority )
{
	str weaponName;

	switch ( priority )
	{
	case 0 :
		weaponName = "PhotonBurst";
		break;
	case 1 :
		weaponName = "TetryonGatlingGun";
		break;
	case 2 :
		weaponName = "FederationSniperRifle";
		break;
	case 3 :
		weaponName = "RomulanRadGun";
		break;
	case 4 :
		weaponName = "AttrexianRifle";
		break;
	case 5 :
		weaponName = "BurstRifle";
		break;
	case 6 :
		weaponName = "GrenadeLauncher";
		break;
	case 7 :
		weaponName = "FieldAssaultRifle";
		break;
	case 8 :
		weaponName = "I-Mod";
		break;
	case 9 :
		weaponName = "CompressionRifle";
		break;
	case 10 :
		weaponName = "RomulanDisruptor";
		break;
	case 11 :
		weaponName = "DrullStaff";
		break;
	case 12 :
		weaponName = "Phaser-stx";
		break;
	case 13 :
		weaponName = "Phaser";
		break;
	}

	return weaponName;
}

void Weapon::autoSwitch()
{
	str weaponName;
	Weapon *weapon;
	Item *item;
	int i;
	Player *player;
	int ammoAvailable;

	if ( !owner || !owner->isSubclassOf( Player ) )
		return;

	player = (Player *)(Sentient *)owner;

	for ( i = 0 ; i < 14 ; i++ )
	{
		weaponName = getWeaponByPriority( i );

		if ( player->HasItem( weaponName ) )
		{
			item = player->FindItem( weaponName );

			if ( item && item->isSubclassOf( Weapon ) )
			{
				weapon = (Weapon *)item;

				ammoAvailable = weapon->getAmmoInClip( FIRE_MODE1 ) + weapon->AmmoAvailable( FIRE_MODE1 );

				if ( ammoAvailable > weapon->ammorequired[ FIRE_MODE1 ] )
				{
					Event *newEvent = new Event( EV_Player_UseItem );
					newEvent->AddString( weaponName );
					player->ProcessEvent( newEvent );

					return;
				}
			}
		}
	}
}

void Weapon::setNextSwitchTime( float time )
{
	_nextSwitchTime = level.time + time;
}

void Weapon::setNextSwitchTime( Event *ev )
{
	setNextSwitchTime( ev->GetFloat( 1 ) );
}

void Weapon::CycleSpecialPhaserMode( void )
{
	if ( !hz_sim::IsPhaserWeaponName( getName().c_str() ) )
	{
		return;
	}
	phaserMode_ = hz_sim::CyclePhaserMode( phaserMode_ );
}

void Weapon::CyclePhaserModeEvent( Event * )
{
	CycleSpecialPhaserMode();
}

void Weapon::SetFreqBand( int band )
{
	const int count = hz_sim::kNumWeaponFreqBands;
	freqBand_ = ( ( band % count ) + count ) % count;
}

void Weapon::Remodulate( void )
{
	const float pos[3] = {
		owner ? owner->centroid.x : origin.x,
		owner ? owner->centroid.y : origin.y,
		owner ? owner->centroid.z : origin.z,
	};
	freqBand_ = hz_sim::BorgAdaptationManager::Get().NextUnadaptedBandAt(
		getName().c_str(), freqBand_, pos );
}

void Weapon::RemodulateEvent( Event * )
{
	Remodulate();
}
