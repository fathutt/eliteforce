//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/powerups.cpp                              $
// $Revision:: 58                                                             $
//   $Author:: Singlis                                                        $
//     $Date:: 9/26/03 2:36p                                                  $
//
// Copyright (C) 2001 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:

#include "_pch_cpp.h"
#include "powerups.h"
#include "player.h"


Event EV_Powerup_ModelToAttach
(
	"powerup_modelToAttach",
	EV_DEFAULT,
	"sSF",
	"modelName tagName removeTime",
	"Sets the model info to use when the powerup is used."
);
Event EV_Powerup_Shader
(
	"powerup_shader",
	EV_DEFAULT,
	"s",
	"shaderName",
	"Sets the shader use when the powerup is used."
);
Event EV_Powerup_ModelToSpawn
(
	"powerup_modelToSpawn",
	EV_DEFAULT,
	"s",
	"modelName",
	"Sets the model to spawn when the powerup is used (only works on certain models)."
);

CLASS_DECLARATION( Item, PowerupBase, NULL )
{
	{ &EV_Item_SetAmount,				&PowerupBase::amountEvent },

	{ &EV_Powerup_ModelToAttach,		&PowerupBase::setModelToAttachOnUse },
	{ &EV_Powerup_ModelToSpawn,			&PowerupBase::setModelToSpawnOnUse },
	{ &EV_Powerup_Shader,				&PowerupBase::setShaderToDisplayOnUse },

	{ NULL, NULL }
};

PowerupBase::PowerupBase()
{

	if ( LoadingSavegame )
	{
		// all data will be setup by the archive function
		return;
	}

	setName( "UnknownItem" );
	amount = 30;
}

void PowerupBase::init( const str &modelName, Sentient *owner )
{
	_modelName = modelName;
	_owner = owner;

	setModel( modelName );

	CancelEventsOfType( EV_ProcessInitCommands );
	ProcessInitCommands( gi.modelindex( modelName.c_str() ) );

	CancelEventsOfType( EV_Item_DropToFloor );

	setSolidType( SOLID_NOT );
	hideModel();
}

void PowerupBase::amountEvent( Event *ev )
{
	amount = ev->GetInteger( 1 );
}

void PowerupBase::setModelToAttachOnUse( Event *ev )
{
	_modelToAttachOnUse = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		_modelToAttachOnUseTag = ev->GetString( 2 );
	else
		_modelToAttachOnUseTag = "Bip01";

	if ( ev->NumArgs() > 2 )
		_modelToAttachOnUseRemoveTime = ev->GetFloat( 3 );
	else
		_modelToAttachOnUseRemoveTime = 0.0f;
}

void PowerupBase::setModelToSpawnOnUse( Event *ev )
{
	_modelToSpawn = ev->GetString( 1 );
}

void PowerupBase::setShaderToDisplayOnUse( Event *ev )
{
	_shaderToDisplayOnUse = ev->GetString( 1 );
}

void PowerupBase::getModelToAttachOnUse( str &modelName, str &tagName, float &modelRemoveTime )
{
	modelName       = _modelToAttachOnUse;
	tagName         = _modelToAttachOnUseTag;
	modelRemoveTime = _modelToAttachOnUseRemoveTime;
}

void PowerupBase::getShaderToDisplayOnUse( str &modelName )
{
	modelName = _shaderToDisplayOnUse;
}

Item *PowerupBase::ItemPickup( Entity *other, qboolean, qboolean )
{
	Player *player;
	str      realname;

	if ( !other->isSubclassOf( Player ) )
		return NULL;

	if ( !Pickupable( other ) )
		return NULL;

	player = ( Player * )other;

	// Play pickup sound
	realname = GetRandomAlias( "snd_pickup" );
	if ( realname.length() > 1 )
		player->Sound( realname, CHAN_ITEM );

	// Cancel some events
	CancelEventsOfType( EV_Item_DropToFloor );
	CancelEventsOfType( EV_Item_Respawn );
	CancelEventsOfType( EV_FadeOut );

	// Hide the model
	setSolidType( SOLID_NOT );

	if ( _missingSkin )
	{
		ChangeSkin( _missingSkin, true );
	}
	else
	{
		hideModel();
	}

	// Respawn?
	if ( !Respawnable() )
		PostEvent( EV_Remove, FRAMETIME );
	else
		PostEvent( EV_Item_Respawn, RespawnTime() );

	// fire off any pickup_thread's
	if ( pickup_thread.length() )
      {
      ExecuteThread( pickup_thread );
      }

	givePlayerItem( player );

	return NULL; // This doesn't create any items
}

float PowerupBase::RespawnTime( void )
{
	return respawntime;
}

CLASS_DECLARATION( PowerupBase, Powerup, NULL )
{
	//{ &EV_Item_IconName,				iconNameEvent },
	{ &EV_Item_SetAmount,				&Powerup::amountEvent },
	{ NULL, NULL }
};

Powerup::Powerup()
{
	if ( LoadingSavegame )
	{
		// all data will be setup by the archive function
		return;
	}

	setRespawn( true );
	setRespawnTime( 60 );

	_timeLeft = 0.0f;
}

void Powerup::amountEvent( Event *ev )
{
	_timeLeft = ev->GetInteger( 1 );
	amount = _timeLeft;
}

void Powerup::givePlayerItem( Player *player )
{
	Powerup *powerup;
	const char *modelName;

	modelName = gi.NameForNum( edict->s.modelindex );

	if ( !modelName )
		return;

	powerup = Powerup::CreatePowerup( item_name, modelName, player );

	Event *event = new Event( EV_Item_SetAmount );
	event->AddFloat( amount );
	powerup->ProcessEvent( event );

	player->setPowerup( powerup );
}

Powerup *Powerup::CreatePowerup( const str &className, const str &modelName, Sentient *sentient )
{
	str fullname;
	SpawnArgs args;
	ClassDef *cls;
	Powerup *powerup;


	fullname = "Powerup";
	fullname += className;

	args.setArg( "classname", fullname.c_str() );

	cls = args.getClassDef();

	if ( !cls )
		return NULL;

	if ( !checkInheritance( &Powerup::ClassInfo, cls ) )
		return NULL;

	powerup = (Powerup *)cls->newInstance();

	if ( !powerup )
		return NULL;

	powerup->init( modelName, sentient );

	return powerup;
}

void Powerup::update( float frameTime )
{
	_timeLeft -= frameTime;

	amount = _timeLeft;

	if ( _timeLeft <= 0 && _owner )
	{
		if ( _owner->isSubclassOf( Player ) )
		{
			Player *player = (Player *)(Sentient *)_owner;
			player->setItemText( getIcon(), va( "$$Item-%s$$ $$TimeRanOut$$", getName().c_str() ) );
		}

		//gi.centerprintf ( _owner->edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$Item-%s$$ $$TimeRanOut$$", getName() );
		_owner->PostEvent( EV_Player_RemovePowerup, 0.0f );
	}

	// Display custom shader if needed and possible

	if ( _owner && _owner->isSubclassOf( Player ) )
	{
		str shaderName;
		Player *player = (Player *)(Sentient *)_owner;

		getShaderToDisplayOnUse( shaderName );

		if ( ( shaderName.length() > 0 ) && !player->hasCustomShader() )
		{
			if ( !player->hasCustomShader() )
			{
				player->setCustomShader( shaderName.c_str() );
			}
		} 
	}

	specificUpdate( frameTime );
}

void Powerup::spawn( const Vector &origin )
{
	SpawnArgs args;
	Entity *ent;
	Item *item;

	if ( _timeLeft <= 0.0f )
		return;

	args.setArg( "model", _modelName );

	ent = args.Spawn();

	if ( !ent || !ent->isSubclassOf( Item ) )
		return;

	item = (Item *)ent;

	item->setOrigin( origin );

	item->ProcessPendingEvents();

	item->PlaceItem();
	item->setOrigin( origin );
	//item->velocity = Vector( G_CRandom( 100.0f ), G_CRandom( 100.0f ), 200.0f + G_Random( 200.0f ) );
	item->edict->clipmask = CONTENTS_SOLID | CONTENTS_PLAYERCLIP;
	item->_nextPickupTime = level.time + 1.0f;

	item->setAmount( (int)( _timeLeft + 1.0f ) );

	item->setRespawn( false );
}		

void Powerup::cacheStrings( void )
{
	G_FindConfigstringIndex( va( "$$Using$$ $$Item-%s$$", getName().c_str() ), CS_GENERAL_STRINGS, MAX_GENERAL_STRINGS, true );
	G_FindConfigstringIndex( va( "$$Item-%s$$ $$TimeRanOut$$", getName().c_str() ), CS_GENERAL_STRINGS, MAX_GENERAL_STRINGS, true );
}

//
// RUNES
//

Event EV_Rune_Respawn
(
	"powerup_respawn",
	EV_CODEONLY,
	NULL,
	NULL,
	"Makes the rune respawn in its original position."
);

CLASS_DECLARATION( PowerupBase, Rune, NULL )
{
	{ &EV_Rune_Respawn,			&Rune::respawnAtOriginalOrigin },

	{ NULL, NULL }
};

Rune::Rune()
{
	if ( LoadingSavegame )
	{
		// all data will be setup by the archive function
		return;
	}

	setRespawn( false );

	_originalOriginSet = false;
}

void Rune::setOrigin( const Vector &point )
{
	PowerupBase::setOrigin( point );

	setOriginalOrigin( point, false );
}

void Rune::setOriginalOrigin( const Vector &point, bool force )
{
	if ( !_originalOriginSet || force )
	{
		_originalOrigin = point;
		_originalOriginSet = true;
	}
}


Item *Rune::ItemPickup( Entity *other, qboolean add_to_inventory, qboolean )
{
	Player *player;

	if ( !Pickupable( other ) )
		return NULL;

	if ( !other->isSubclassOf( Player ) )
		return NULL;

	player = ( Player * )other;

	if ( player->hasRune() )
		return NULL;

	return PowerupBase::ItemPickup( other, add_to_inventory, false );
}

void Rune::givePlayerItem( Player *player )
{
	Rune *rune;

	rune = Rune::CreateRune( item_name, gi.NameForNum( edict->s.modelindex ), player );

	player->setRune( rune );

	rune->setOriginalOrigin( getOriginalOrigin(), true );
}

Rune *Rune::CreateRune( const str &className, const str &modelName, Sentient *sentient )
{
	str fullname;
	SpawnArgs args;
	ClassDef *cls;
	Rune *rune;


	fullname = "Rune";
	fullname += className;

	args.setArg( "classname", fullname.c_str() );

	cls = args.getClassDef();

	if ( !cls )
		return NULL;

	if ( !checkInheritance( &Rune::ClassInfo, cls ) )
		return NULL;

	rune = (Rune *)cls->newInstance();

	if ( !rune )
		return NULL;

	rune->init( modelName, sentient );

	return rune;
}

void Rune::spawn( const Vector &origin )
{
	SpawnArgs args;
	Entity *ent;
	Item *item;

	args.setArg( "model", _modelName );

	ent = args.Spawn();

	if ( !ent || !ent->isSubclassOf( Item ) )
		return;

	item = (Item *)ent;

	item->setOrigin( origin );

	item->ProcessPendingEvents();

	item->PlaceItem();
	item->setOrigin( origin );
	//item->velocity = Vector( G_CRandom( 100.0f ), G_CRandom( 100.0f ), 200.0f + G_Random( 200.0f ) );
	item->edict->clipmask = CONTENTS_SOLID | CONTENTS_PLAYERCLIP;
	item->_nextPickupTime = level.time + 1.0f;

	item->animate->RandomAnimate( "idle" );

	if ( item->isSubclassOf( Rune ) )
	{
		Rune *rune = (Rune *)item;

		rune->setOriginalOrigin( getOriginalOrigin(), true );

		rune->PostEvent( EV_Rune_Respawn, 60.0f );
	}
}

void Rune::cacheStrings( void )
{
	G_FindConfigstringIndex( va( "$$Using$$ $$Item-%s$$", getName().c_str() ), CS_GENERAL_STRINGS, MAX_GENERAL_STRINGS, true );
	G_FindConfigstringIndex( va( "$$Dropping$$ $$Item-%s$$", getName().c_str() ), CS_GENERAL_STRINGS, MAX_GENERAL_STRINGS, true );
}

void Rune::respawnAtOriginalOrigin( Event * )
{
	if ( _originalOriginSet )
	{
		NoLerpThisFrame();
		setOrigin( _originalOrigin );
		ProcessEvent( EV_Item_DropToFloor );
	}
}

//
// Holdable items
//

CLASS_DECLARATION( PowerupBase, HoldableItem, NULL )
{
	{ NULL, NULL }
};

HoldableItem::HoldableItem()
{
	if ( LoadingSavegame )
	{
		// all data will be setup by the archive function
		return;
	}

	amount = 0;

	setRespawn( true );
	setRespawnTime( 60 );
}

void HoldableItem::givePlayerItem( Player *player )
{
	HoldableItem *holdableItem;

	holdableItem = HoldableItem::createHoldableItem( item_name, model, player );

	if ( holdableItem )
	{
		player->setItemText( holdableItem->getIcon(), va( "$$PickedUp$$ $$Item-%s$$", holdableItem->getName().c_str() ) );
		//gi.centerprintf ( player->edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$PickedUp$$ %s", holdableItem->getRealName() );

		player->setHoldableItem( holdableItem );
	}
}

HoldableItem *HoldableItem::createHoldableItem( const str &className, const str &modelName, Sentient *sentient )
{
	str fullname;
	SpawnArgs args;
	ClassDef *cls;
	HoldableItem *holdableItem;


	fullname = "HoldableItem";
	fullname += className;

	args.setArg( "classname", fullname.c_str() );

	cls = args.getClassDef();

	if ( !cls )
		return NULL;

	if ( !checkInheritance( &HoldableItem::ClassInfo, cls ) )
		return NULL;

	holdableItem = (HoldableItem *)cls->newInstance();

	if ( !holdableItem )
		return NULL;

	holdableItem->init( modelName, sentient );

	return holdableItem;
}

void HoldableItem::cacheStrings( void )
{
	G_FindConfigstringIndex( va( "$$Using$$ $$Item-%s$$", getName().c_str() ), CS_GENERAL_STRINGS, MAX_GENERAL_STRINGS, true );
	G_FindConfigstringIndex( va( "$$PickedUp$$ $$Item-%s$$", getName().c_str() ), CS_GENERAL_STRINGS, MAX_GENERAL_STRINGS, true );
}
