// GAME-10: Decomposed (core Sentient lifecycle, CLASS_DECLARATION and serialization)
//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/sentient.cpp                              $
// $Revision:: 197                                                            $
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
// Base class of entity that can carry other entities, and use weapons.
//

#include "_pch_cpp.h"
#include "entity.h"
#include "sentient.h"
#include "weapon.h"
#include "weapon_dual_wield.h"
#include "weaputils.h"
#include "scriptmaster.h"
#include "ammo.h"
#include "armor.h"
#include "misc.h"
#include "inventoryitem.h"
#include "player.h"
#include "actor.h"
#include "gameplaymanager.h"

#include "decals.h"

Event EV_Sentient_BeginAttack
(
	"beginattack",
	EV_DEFAULT,
	NULL,
	NULL,
	"Called before attack animation begins"
);
Event EV_Sentient_EndAttack
(
	"endattack",
	EV_DEFAULT,
	NULL,
	NULL,
	"Called after attack animation ends"
);
Event EV_Sentient_Attack
(
	"fire",
	EV_DEFAULT,
	"SS",
	"hand mode",
	"Fires the weapon in the specified hand. With the specified mode (primary, alternate)"
);
Event EV_Sentient_StopFire
(
	"stopfire",
	EV_TIKIONLY,
	"s",
	"hand",
	"Stops the firing of the weapon in the specified hand."
);
Event EV_Sentient_StartChargeFire
(
	"startcharge",
	EV_DEFAULT,
	"s",
	"firemode",
	"Draws back the bow string"
);
Event EV_Sentient_ReleaseAttack
(
	"releasefire",
	EV_TIKIONLY,
	"f",
	"fireholdtime",
	"Releases the attack in the time specified."
);
Event EV_Sentient_GiveWeapon
(
	"weapon",
	EV_DEFAULT,
	"s",
	"weapon_modelname",
	"Gives the sentient the weapon specified."
);
Event EV_Sentient_Take
(
	"take",
	EV_DEFAULT,
	"s",
	"item_name",
	"Takes away the specified item from the sentient."
);
Event EV_Sentient_GiveAmmo
(
	"ammo",
	EV_DEFAULT,
	"siI",
	"type amount max_amount",
	"Gives the sentient some ammo."
);
Event EV_Sentient_GiveAmmoOverTime
(
	"giveAmmoOverTime",
	EV_DEFAULT,
	"sif",
	"type amount time",
	"Gives the sentient some ammo over the specified period of time."
);
Event EV_Sentient_GiveArmor
(
	"armor",
	EV_DEFAULT,
	"sFB",
	"type amount pickedup",
	"Gives the sentient some armor."
);
Event EV_Sentient_GiveItem
(
	"item",
	EV_DEFAULT,
	"si",
	"type amount",
	"Gives the sentient the specified amount of the specified item."
);
Event EV_Sentient_GiveTargetname
(
	"give",
	EV_CHEAT | EV_TIKIONLY | EV_SCRIPTONLY,
	"s",
	"name",
	"Gives the sentient the targeted item."
);
Event EV_Sentient_GiveHealth
(
	"health",
	EV_CHEAT | EV_TIKIONLY,
	"f",
	"health",
	"Gives the sentient the specified amount health."
);
Event EV_Sentient_SetBloodModel
(
	"bloodmodel",
	EV_TIKIONLY,
	"s",
	"bloodModel",
	"set the model to be used when showing blood"
);
Event EV_Sentient_TurnOffShadow
(
	"noshadow",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Turns off the shadow for this sentient."
);
Event EV_Sentient_TurnOnShadow
(
	"shadow",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Turns on the shadow for this sentient."
);
Event EV_Sentient_AddImmunity
(
	"immune",
	EV_DEFAULT,
	"sSSSSS",
	"immune_string1 immune_string2 immune_string3 immune_string4 immune_string5 immune_string6",
	"Adds to the immunity list for this sentient."
);
Event EV_Sentient_AddResistance
(
	"resistance",
	EV_DEFAULT,
	"si",
	"resistance_string resistance_amount",
	"Adds to the resistance list for this sentient."
);
Event EV_Sentient_RemoveImmunity
(
	"removeimmune",
	EV_DEFAULT,
	"sSSSSS",
	"immune_string1 immune_string2 immune_string3 immune_string4 immune_string5 immune_string6",
	"Removes from the immunity list for this sentient."
);
Event EV_Sentient_RemoveResistance
(
	"removeresistance",
	EV_DEFAULT,
	"s",
	"resistance_string",
	"Removes from the resistance list for this sentient."
);
Event EV_Sentient_UpdateOffsetColor
(
	"updateoffsetcolor",
	EV_CODEONLY,
	NULL,
	NULL,
	"Updates the offset color."
);
Event EV_Sentient_JumpXY
(
	"jumpxy",
	EV_DEFAULT,
	"fff",
	"forwardmove sidemove speed",
	"Makes the sentient jump."
);
Event EV_Sentient_MeleeAttackStart
(
	"meleeattackstart",
	EV_TIKIONLY,
	"S",
	"hand",
	"Is the start of the sentient's melee attack."
);
Event EV_Sentient_MeleeAttackEnd
(
	"meleeattackend",
	EV_TIKIONLY,
	"S",
	"hand",
	"Is the end of the sentient's melee attack."
);
Event EV_Sentient_RangedAttackStart
(
	"rangedattackstart",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Is the start of the sentient's hitscan attack."
);
Event EV_Sentient_RangedAttackEnd
(
	"rangedattackend",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Is the end of the sentient's hitscan attack."
);
Event EV_Sentient_BlockStart
(
	"blockstart",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Is the start of the sentient's block."
);
Event EV_Sentient_BlockEnd
(
	"blockend",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Is the end of the sentient's block."
);
Event EV_Sentient_StunStart
(
	"stunstart",
	EV_CODEONLY,
	NULL,
	NULL,
	"Is the start of the sentient's stun."
);
Event EV_Sentient_StunEnd
(
	"stunend",
	EV_CODEONLY,
	NULL,
	NULL,
	"Is the end of the sentient's stun."
);
Event EV_Sentient_SetMouthAngle
(
	"mouthangle",
	EV_DEFAULT,
	"f",
	"mouth_angle",
	"Sets the mouth angle of the sentient."
);
Event EV_Sentient_SetMaxMouthAngle
(
	"maxmouthangle",
	EV_TIKIONLY,
	"f",
	"max_mouth_angle",
	"Sets the max mouth angle."
);
Event EV_Sentient_OnFire
(
	"onfire",
	EV_CODEONLY,
	NULL,
	NULL,
	"Called every frame when the sentient is on fire."
);
Event EV_Sentient_StopOnFire
(
	"stoponfire",
	EV_CODEONLY,
	NULL,
	NULL,
	"Stops the sentient from being on fire."
);
Event EV_Sentient_SpawnBloodyGibs
(
	"spawnbloodygibs",
	EV_DEFAULT,
	"IF",
	"number_of_gibs scale",
	"Spawns some bloody generic gibs."
);
Event EV_Sentient_SetMaxGibs
(
	"maxgibs",
	EV_TIKIONLY,
	"i",
	"max_number_of_gibs",
	"Sets the maximum amount of generic gibs this sentient will spawn when hit."
);
Event EV_Sentient_CheckAnimations
(
	"checkanims",
	EV_CONSOLE,
	NULL,
	NULL,
	"Check the animations in the .tik file versus the statefile"
);
Event EV_Sentient_SetStateFile
(
	"setstatefile",
	EV_DEFAULT,
	"s",
	"state_file",
	"Change the state file associated with this character"
);

Event EV_Sentient_AddHealth
(
	"addhealth",
	EV_SCRIPTONLY,
	"fF",
	"health_to_add maxhealth",
	"Adds health to the sentient."
);
Event EV_Sentient_SetViewMode
(
	"setviewmode",
	EV_SCRIPTONLY,
	"sB",
	"viewModeName override",
	"Puts this sentient into the specified view mode.\n"
	"Override defaults to true."
);
Event EV_Sentient_GetActiveWeaponName
(
	"getActiveWeaponName",
	EV_SCRIPTONLY,
	"@sS",
	"weaponName hand",
	"Gets the name of the weapon in the specified hand (left, right, or dual).\n"
	"If no hand is specified it will return the first it finds"
);
Event EV_Sentient_CatchOnFire
(
	"catchonfire",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Catches the actor on fire."
);
Event EV_Sentient_AddMeleeAttacker
(
	"addmeleeattacker",
	EV_CODEONLY,
	"e",
	"attack_ent",
	"Adds the entity to the melee attacker list."
);
Event EV_Sentient_SwipeOn
(
	"swipeon",
	EV_TIKIONLY,
	"s",
	"hand",
	"Turn on the sword swiping for the weapon in the specified hand"
);
Event EV_Sentient_SwipeOff
(
	"swipeoff",
	EV_TIKIONLY,
	"s",
	"hand",
	"Turn off the sword swiping for the weapon in the specified hand"
);
Event EV_Sentient_WeaponAnim
(
	"weaponanimon",
	EV_TIKIONLY,
	"ss",
	"animname hand",
	"Put the weapon in hand in the animation specified"
);
Event EV_Sentient_HealOverTime
(
	"healovertime",
	EV_DEFAULT,
	"ffff",
	"add_immediately add_at_interval interval max_percentage",
	"Will add specified amount of health immediatly, then add more at each specified time interval\n"
	"until health reaches the maxPercentage"
);
Event EV_Sentient_HealAtInterval
(
	"healatinterval",
	EV_CODEONLY,
	"fff",
	"percentageToAdd interval maxPercentage",
	"Will add the specified amount to health, then, if necessary , will generate a new event of its\n"
	"own type to continue the regen process"
);
Event EV_Sentient_GroupMemberInjured
(
	"groupmemberinjured",
	EV_DEFAULT,
	"b",
	"injured",
	"Informs us that a group member is injured or not"
);
Event EV_Sentient_SetCriticalHealthPercentage
(
	"setcriticalhealthpercentage",
	EV_DEFAULT,
	"f",
	"percentage",
	"Sets the percentage of health that qualifies as critical -- Note, values must be entered as\n"
	"floating point numbers... .10 for example is 10 percent"
);
Event EV_Sentient_HeadWatchAllowed
(
	"headwatchallowed",
	EV_DEFAULT,
	"B",
	"flag",
	"Sets whether to headwatch or not, default is true."
);
Event EV_Sentient_SetDamageThreshold
(
	"setdamagethreshold",
	EV_DEFAULT,
	"ff",
	"maxDamage duration",
	"Sets up the damage threshold"
);
Event EV_Sentient_DisplayFireEffect
(
	"displayfireeffect",
	EV_DEFAULT,
	"B",
	"flag",
	"Sets whether or not this sentient displays the fire effect when on fire."
);
Event EV_Sentient_ClearDamageThreshold
(
	"cleardamagethreshold",
	EV_DEFAULT,
	NULL,
	NULL,
	"Clears out and resets the damage threshold"
);
Event EV_Sentient_DropItem
(
	"dropitem",
	EV_DEFAULT,
	"s",
	"itemName",
	"Drops the item by the specified name."
);
Event EV_Sentient_SetArmorActiveStatus
(
	"setmyarmorstatus",
	EV_DEFAULT,
	"b",
	"flag",
	"Sets The Active Status on Armor"
);

Event EV_Sentient_SetArmorMultiplier
(
	"setmyarmormultiplier",
	EV_DEFAULT,
	"f",
	"multiplier",
	"Sets the mulitplier of the armor"
);

Event EV_Sentient_AddToMyArmor
(
	"addtomyarmor",
	EV_DEFAULT,
	"f",
	"amountToAdd",
	"Adds the amount to the current Armor"
);

Event EV_Sentient_SetMyArmorAmount
(
	"setmyarmoramount",
	EV_DEFAULT,
	"f",
	"amount",
	"Sets the amount of armor to the specifed number"
);

Event EV_Sentient_FreeInventory
(
	"freeInventory",
	EV_DEFAULT,
	NULL,
	NULL,
	"Frees the sentient's inventory"
);

Event EV_Sentient_ArmorCommand
(
	"armorcommand",
	EV_CODEONLY,
	"sSSSSSSS",
	"arg1 arg2 arg3 arg4 arg5 arg6 arg7 arg8",
	"Pass the args to the active armor"
);

Event EV_Sentient_SetHateModifier
(
	"sethatemodifier",
	EV_DEFAULT,
	"f",
	"hate_modifier",
	"Sets the hate modifier"
);

Event EV_Sentient_CacheStateMachineAnims
(
	"cacheStateMachineAnims",
	EV_CACHE,
	"s",
	"stateMachineName",
	"Caches all of the anims needed by the statemachine"
);

CLASS_DECLARATION( Entity, Sentient, NULL )
{
	{ &EV_Sentient_BeginAttack,					&Sentient::BeginAttack					},
	{ &EV_Sentient_EndAttack,					&Sentient::EndAttack					},
	{ &EV_Sentient_Attack,						&Sentient::FireWeapon					},
	{ &EV_Sentient_StopFire,					&Sentient::StopFireWeapon				},
	{ &EV_Sentient_StartChargeFire,				&Sentient::StartChargeFire				},
	{ &EV_Sentient_ReleaseAttack,				&Sentient::ReleaseFireWeapon			},
	{ &EV_Sentient_GiveAmmo,					&Sentient::EventGiveAmmo				},
	{ &EV_Sentient_GiveAmmoOverTime,			&Sentient::giveAmmoOverTime				},
	{ &EV_Sentient_GiveWeapon,					&Sentient::EventGiveItem				},
	{ &EV_Sentient_GiveArmor,					&Sentient::EventGiveArmor				},
	{ &EV_Sentient_GiveItem,					&Sentient::EventGiveItem				},
	{ &EV_Sentient_GiveHealth,					&Sentient::EventGiveHealth				},
	{ &EV_Sentient_Take,						&Sentient::EventTake					},
	{ &EV_Sentient_SetBloodModel,				&Sentient::SetBloodModel				},
	{ &EV_Sentient_GiveTargetname,				&Sentient::EventGiveTargetname			},
	{ &EV_Damage,								&Sentient::ArmorDamage					},
	{ &EV_Sentient_TurnOffShadow,				&Sentient::TurnOffShadow				},
	{ &EV_Sentient_TurnOnShadow,				&Sentient::TurnOnShadow					},
	{ &EV_Sentient_AddImmunity,					&Sentient::AddImmunity					},
	{ &EV_Sentient_RemoveImmunity,				&Sentient::RemoveImmunity				},
	{ &EV_Sentient_AddResistance,				&Sentient::AddResistance				},
	{ &EV_Sentient_RemoveResistance,			&Sentient::RemoveResistance				},
	{ &EV_Sentient_UpdateOffsetColor,			&Sentient::UpdateOffsetColor			},
	{ &EV_Sentient_JumpXY,						&Sentient::JumpXY						},
	{ &EV_Sentient_MeleeAttackStart,			&Sentient::MeleeAttackStart				},
	{ &EV_Sentient_MeleeAttackEnd,				&Sentient::MeleeAttackEnd				},
	{ &EV_Sentient_RangedAttackStart,			&Sentient::RangedAttackStart			},
	{ &EV_Sentient_RangedAttackEnd,				&Sentient::RangedAttackEnd				},
	{ &EV_Sentient_BlockStart,					&Sentient::BlockStart					},
	{ &EV_Sentient_BlockEnd,					&Sentient::BlockEnd						},
	{ &EV_Sentient_StunStart,					&Sentient::StunStart					},
	{ &EV_Sentient_StunEnd,						&Sentient::StunEnd						},
	{ &EV_Sentient_SetMaxMouthAngle,			&Sentient::SetMaxMouthAngle				},
	{ &EV_Sentient_OnFire,						&Sentient::OnFire						},
	{ &EV_Sentient_StopOnFire,					&Sentient::StopOnFire					},
	{ &EV_Sentient_SpawnBloodyGibs,				&Sentient::SpawnBloodyGibs				},
	{ &EV_Sentient_SetMaxGibs,					&Sentient::SetMaxGibs					},
	{ &EV_Sentient_CheckAnimations,				&Sentient::CheckAnimations				},
	{ &EV_Sentient_SetStateFile,				&Sentient::SetStateFile					},
	{ &EV_Sentient_AddHealth,					&Sentient::AddHealth					},
	{ &EV_Sentient_SetViewMode,					&Sentient::setViewMode					},
	{ &EV_Sentient_GetActiveWeaponName,			&Sentient::getActiveWeaponName			},
	{ &EV_Sentient_CatchOnFire,					&Sentient::CatchOnFire					},
	{ &EV_Sentient_SwipeOn,						&Sentient::SwipeOn						},
	{ &EV_Sentient_SwipeOff,					&Sentient::SwipeOff						},
	{ &EV_Sentient_HealOverTime,				&Sentient::AddHealthOverTime			},
	{ &EV_Sentient_HealAtInterval,				&Sentient::AddHealthAtInterval			},
	{ &EV_Sentient_SetCriticalHealthPercentage,	&Sentient::SetCriticalHealthPercentage	},
	{ &EV_Sentient_HeadWatchAllowed,			&Sentient::HeadWatchAllowed				},
	{ &EV_Sentient_WeaponAnim,					&Sentient::SetWeaponAnim				},
	{ &EV_Sentient_SetDamageThreshold,			&Sentient::SetDamageThreshold			},
	{ &EV_Sentient_DisplayFireEffect,			&Sentient::DisplayFireEffect			},
	{ &EV_Sentient_ClearDamageThreshold,		&Sentient::ClearDamageThreshold			},
	{ &EV_Sentient_DropItem,					&Sentient::DropItemEvent				},
	{ &EV_Sentient_SetArmorActiveStatus,		&Sentient::SetArmorActiveStatus			},
	{ &EV_Sentient_SetArmorMultiplier,			&Sentient::SetArmorMultiplier			},
	{ &EV_Sentient_AddToMyArmor,				&Sentient::AddToMyArmor					},
	{ &EV_Sentient_SetMyArmorAmount,			&Sentient::SetMyArmorAmount				},
	{ &EV_Sentient_ArmorCommand,				&Sentient::ArmorEvent					},
	{ &EV_Sentient_SetHateModifier,				&Sentient::SetHateModifier				},

	{ &EV_Sentient_FreeInventory,				&Sentient::FreeInventory				},
	{ &EV_Sentient_CacheStateMachineAnims,		&Sentient::cacheStateMachineAnims		},
	{ NULL, NULL }
};

Container<Sentient *> SentientList;

Sentient::Sentient()
{
	animate = new Animate( this );
	SentientList.AddObject( ( Sentient * )this );

	setContents( CONTENTS_BODY );
	inventory.ClearObjectList();
	
	newWeapon         = NULL;
	currentBaseArmor  = NULL;
	eyeposition       = Vector(0, 0, 64);
	shotsFiredThisVolley = 0;
	//firing_frame      = -1;
	//firing_anim       = -1;
	knock_start_time = 0;
	// do better lighting on all sentients
	edict->s.renderfx |= RF_EXTRALIGHT;
	edict->s.renderfx |= RF_SHADOW;
	// sentients have precise shadows
	edict->s.renderfx |= RF_SHADOW_PRECISE;

	in_melee_attack = false;
	in_ranged_attack = false;
	in_block = false;
	in_stun = false;
	attack_blocked = false;
	max_mouth_angle = 10;
	// touch triggers by default
	flags |= FL_TOUCH_TRIGGERS;
	on_fire = false;
	max_gibs = 0;
	next_bleed_time = 0;
	
	last_surface_hit = -1;
	last_bone_hit = -1;
	_canSendInjuredEvent = true;
	_headWatchAllowed = true;
	_hateModifier = 1.0;
	
	addAffectingViewModes( gi.GetViewModeClassMask( "sentient" ) );
	SetCriticalHealthPercentage( .5 );
	
	//Initial Max Value for _damageThreshold is set to -1 so that
	//we won't do a lot of processing unless we specifically set
	//our max value
	_damageThreshold.maxDamage = -1.0f;
	_displayFireEffect = true;

	on_fire_tagnums[ 0 ] = -1;
	on_fire_tagnums[ 1 ] = -1;
	on_fire_tagnums[ 2 ] = -1;
}

Sentient::~Sentient()
{
	Sentient *sentient;
	
	for ( int i = 1; i <= resistances.NumObjects(); i++ )
	{
		if (resistances.ObjectAt( i ) )
		{
			delete resistances.ObjectAt( i );
			resistances.ObjectAt( i ) = 0;
		}
	}
	
	sentient = this;
	
	SentientList.RemoveObject( sentient );
	FreeInventory();
}

// HACK HACK HACK
void Sentient::UpdateOffsetColor( Event * )
{
	G_SetConstantLight( &edict->s.constantLight, &offset_color[ 0 ], &offset_color[ 1 ], &offset_color[ 2 ], NULL );
	offset_color -= offset_delta;
	offset_time -= FRAMETIME;
	if ( offset_time > 0.0f )
	{
		PostEvent( EV_Sentient_UpdateOffsetColor, FRAMETIME );
	}
	else
	{
		CancelEventsOfType( EV_Sentient_UpdateOffsetColor );
		edict->s.renderfx &= ~RF_LIGHTOFFSET;
		offset_color[ 0 ] = offset_color[ 1 ] = offset_color[ 2 ] = 0;
		G_SetConstantLight( &edict->s.constantLight, &offset_color[ 0 ], &offset_color[ 1 ], &offset_color[ 2 ], NULL );
	}
}

void Sentient::SetOffsetColor( float r, float g, float b, float time )
{
	// kill all pending events
	CancelEventsOfType( EV_Sentient_UpdateOffsetColor );
	
	offset_color[ 0 ] = r;
	offset_color[ 1 ] = g;
	offset_color[ 2 ] = b;
	
	G_SetConstantLight( &edict->s.constantLight, &offset_color[ 0 ], &offset_color[ 1 ], &offset_color[ 2 ], NULL );
	
	// delta is a little less so we don't go below zero
	offset_delta = offset_color * ( FRAMETIME / ( time + ( 0.5f * FRAMETIME ) ) );
	offset_time = time;
	
	edict->s.renderfx |= RF_LIGHTOFFSET;
	
	PostEvent( EV_Sentient_UpdateOffsetColor, FRAMETIME );
}

Vector Sentient::EyePosition( void )
{
	int tagNum;

	tagNum = gi.Tag_NumForName( edict->s.modelindex, "tag_eyes" );

	if ( tagNum >= 0 )
	{
		Vector tag_pos;

		GetTag( tagNum, &tag_pos );

		return tag_pos;
	}
	else
	{
		return origin + eyeposition;
	}
}

Vector Sentient::GunPosition( void )
{
	return origin;
}

void Sentient::setModel( const char *mdl )
{
	// Rebind all active weapons
	
	DetachAllActiveWeapons();
	Entity::setModel( mdl );
	AttachAllActiveWeapons();
}

void Sentient::TurnOffShadow( Event * )
{
	edict->s.renderfx &= ~RF_SHADOW;
}

void Sentient::TurnOnShadow( Event * )
{
	edict->s.renderfx |= RF_SHADOW;
}

void Sentient::Archive( Archiver &arc )
{
	int i;
	int num;
	Resistance *resistance;

	Entity::Archive( arc );

	arc.ArchiveFloat( &_criticalHealthPercentage );

	// Archive Damage Threshold;
	arc.ArchiveFloat( &_damageThreshold.duration	  );
	arc.ArchiveFloat( &_damageThreshold.startTime	  );
	arc.ArchiveFloat( &_damageThreshold.maxDamage	  );
	arc.ArchiveFloat( &_damageThreshold.currentDamage );
	arc.ArchiveFloat( &shotsFiredThisVolley );

	arc.ArchiveFloat( &_hateModifier );

	inventory.Archive( arc );

	if ( arc.Saving() )
	{
		num = ammo_inventory.NumObjects();
	}
	else
	{
		for ( i = 1; i <= ammo_inventory.NumObjects(); i++ )
		{
			delete ammo_inventory.ObjectAt( i );
		}
		ammo_inventory.ClearObjectList();
	}

	arc.ArchiveInteger( &num );
	if ( !arc.NoErrors() || num < 0 || num > 100000 )
	{
		if ( arc.NoErrors() )
		{
			arc.FileError( "Sentient::Archive: invalid ammo_inventory count %d.", num );
		}
		return;
	}

	for( i = 1; i <= num; i++ )
	{
		Ammo * ptr;

		if ( arc.Loading() )
		{
			ptr = new Ammo;
			ammo_inventory.AddObject( ptr );
		}
		else
		{
			ptr = ammo_inventory.ObjectAt( i );
		}

		arc.ArchiveObject( ptr );
	}

	arc.ArchiveSafePointer( &newWeapon );
	arc.ArchiveSafePointer( &currentBaseArmor );

	//arc.ArchiveInteger( &firing_frame );
	//arc.ArchiveInteger( &firing_anim );

	arc.ArchiveVector( &offset_color );
	arc.ArchiveVector( &offset_delta );
	arc.ArchiveFloat( &offset_time );

	arc.ArchiveFloat( &knock_start_time );

	arc.ArchiveString( &blood_model );

	arc.ArchiveInteger( &last_surface_hit );
	arc.ArchiveInteger( &last_bone_hit );
	arc.ArchiveUnsigned( &last_region_hit );

	immunities.Archive( arc );

	if ( arc.Saving() )
	{
		num = resistances.NumObjects();

		arc.ArchiveInteger( &num );

		for( i = 1 ; i <= num ; i++ )
		{
			resistance = resistances.ObjectAt( i );

			arc.ArchiveInteger( &resistance->MODIndex );
			arc.ArchiveInteger( &resistance->ResistanceAmount );
		}
	}
	else
	{
		arc.ArchiveInteger( &num );

		for( i = 1 ; i <= num ; i++ )
		{
			resistance = new Resistance;
			resistances.AddObject( resistance );

			arc.ArchiveInteger( &resistance->MODIndex );
			arc.ArchiveInteger( &resistance->ResistanceAmount );
		}
	}

	for( i = 0; i < MAX_ACTIVE_WEAPONS; i++ )
	{
		arc.ArchiveSafePointer( &activeWeaponList[ i ] );
	}

	arc.ArchiveUnsigned( &_viewMode );

	arc.ArchiveBool( &_canSendInjuredEvent );
	arc.ArchiveBool( &_headWatchAllowed );
	arc.ArchiveBool( &_displayFireEffect );

	arc.ArchiveVector( &gunoffset );
	arc.ArchiveVector( &eyeposition );
	arc.ArchiveInteger( &viewheight );
	arc.ArchiveInteger( &means_of_death );
	arc.ArchiveBoolean( &in_melee_attack );
	arc.ArchiveBoolean( &in_ranged_attack );
	arc.ArchiveBoolean( &in_block );
	arc.ArchiveBoolean( &in_stun );

	arc.ArchiveBoolean( &on_fire );
	arc.ArchiveFloat( &on_fire_stop_time );
	arc.ArchiveFloat( &next_catch_on_fire_time );
	arc.ArchiveInteger( &on_fire_tagnums[ 0 ] );
	arc.ArchiveInteger( &on_fire_tagnums[ 1 ] );
	arc.ArchiveInteger( &on_fire_tagnums[ 2 ] );
	arc.ArchiveSafePointer( &fire_owner );

	arc.ArchiveBoolean( &attack_blocked );
	arc.ArchiveFloat( &attack_blocked_time );

	arc.ArchiveFloat( &max_mouth_angle );
	arc.ArchiveInteger( &max_gibs );

	arc.ArchiveFloat( &next_bleed_time );
}

void Sentient::ArchivePersistantData( Archiver &arc, qboolean )
{
	int i;
	int num;
	
	
	if ( arc.Loading() )
		FreeInventory();
	
	// archive the inventory
	if ( arc.Saving() )
	{
		// count up the total number
		num = inventory.NumObjects();
	}
	else
	{
		inventory.ClearObjectList();
	}
	// archive the number
	arc.ArchiveInteger( &num );
	// archive each item
	for( i = 1; i <= num; i++ )
	{
		str name;
		int amount;
		Item * item = NULL;
		
		if ( arc.Saving() )
		{
			Entity * ent;
			
			ent = G_GetEntity( inventory.ObjectAt( i ) );

			if ( ent && ent->isSubclassOf( Armor ) )
			{
				item = ( Item * )ent;
				name = item->getName();
				amount = item->getAmount();
			}
			else if ( ent && ent->isSubclassOf( Item ) )
            {
				item = ( Item * )ent;
				name = item->model;
				amount = item->getAmount();
            }
			else
            {
				error( "ArchivePersistantData", "Non Item in inventory\n" );
            }
		}
		arc.ArchiveString( &name );
		arc.ArchiveInteger( &amount );
		if ( arc.Loading() )
		{
			item = giveItem( name, amount );
			item->CancelEventsOfType( EV_Weapon_GiveStartingAmmo );
			item->ProcessPendingEvents();
		}

		if ( item )
		{
			item->ArchivePersistantData( arc );
		}
	}
	
	// archive the ammo inventory
	if ( arc.Saving() )
	{
		// count up the total number
		num = ammo_inventory.NumObjects();
	}
	else
	{
		ammo_inventory.ClearObjectList();
	}
	// archive the number
	arc.ArchiveInteger( &num );
	// archive each item
	for( i = 1; i <= num; i++ )
	{
		str name;
		int amount;
		int maxamount;
		Ammo * ptr;
		
		if ( arc.Saving() )
		{
			ptr = ammo_inventory.ObjectAt( i );
			name = ptr->getName();
			amount = ptr->getAmount();
			maxamount = ptr->getMaxAmount();
		}
		arc.ArchiveString( &name );
		arc.ArchiveInteger( &amount );
		arc.ArchiveInteger( &maxamount );
		if ( arc.Loading() )
		{
			GiveAmmo( name, amount, false, maxamount );
		}
	}
	
	for( i = 0; i < MAX_ACTIVE_WEAPONS; i++ )
	{
		str name;
		if ( arc.Saving() )
		{
			if ( activeWeaponList[ i ] )
            {
				name = activeWeaponList[ i ]->getName();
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
				Weapon * weapon;
				weapon = ( Weapon * )FindItem( name );
				if ( weapon )
				{
					ChangeWeapon( weapon, ( weaponhand_t )i );
				}
            }
		}
	}
	
	arc.ArchiveFloat( &health );
	arc.ArchiveFloat( &max_health );

	if ( arc.Loading() )
	{
		currentBaseArmor = (Armor *)FindBaseArmor();
	}
}

void Sentient::JumpXY( Event *ev )
{
	float forwardmove;
	float sidemove;
	float distance;
	float time;
	float speed;
	Vector yaw_forward;
	Vector yaw_left;
	
	forwardmove = ev->GetFloat( 1 );
	sidemove    = ev->GetFloat( 2 );
	speed       = ev->GetFloat( 3 );
	
	Vector( 0.0f, angles.y, 0.0f ).AngleVectors( &yaw_forward, &yaw_left );
	
	velocity = ( yaw_forward * forwardmove ) - ( yaw_left * sidemove );
	distance = velocity.length();
	velocity *= speed / distance;
	time = distance / speed;
	velocity[ 2 ] = sv_currentGravity->integer * time * 0.5f;
}

void Sentient::SetAttackBlocked( qboolean blocked )
{
	attack_blocked      = blocked;
	attack_blocked_time = level.time;
}

void Sentient::SetMaxMouthAngle( Event *ev )
{
	max_mouth_angle = ev->GetFloat( 1 );
}

void Sentient::GetStateAnims( Container<const char *> * )
{
}

void Sentient::CheckAnimations( Event * )
{
	int i,j;
	Container<const char *>co;
	const char *cs;
	
	GetStateAnims( &co );
	
	gi.DPrintf( "Unused Animations in TIKI\n" );
	gi.DPrintf( "-------------------------\n" );
	for( i=0; i<animate->NumAnims(); i++ )
	{
		const char *c;
		
		c = gi.Anim_NameForNum( edict->s.modelindex, i );
		
		for ( j=1; j<=co.NumObjects(); j++ )
		{
			cs = co.ObjectAt( j );
			
			if ( !stricmp( c, cs ) )
            {
				goto out;
            }
			else if ( !strnicmp( c, cs, strlen( cs ) ) ) // partial match
            {
				size_t state_len = strlen( cs );
				
				// Animation in tik file is longer than the state machine's anim
				if ( strlen( c ) > state_len )
				{
					if ( c[state_len] != '_' ) // If next character is an '_' then no match
					{
						goto out;
					}
				}
				else
				{
					goto out;
				}
            }
		}
		// No match made
		gi.DPrintf( "%s used in TIK file but not statefile\n", c );
out:
		;
	}
	
	gi.DPrintf( "Unknown Animations in Statefile\n" );
	gi.DPrintf( "-------------------------------\n" );
	for ( j=1; j<=co.NumObjects(); j++ )
	{
		if ( !animate->HasAnim( co.ObjectAt( j ) ) )
		{
			gi.DPrintf( "%s in statefile is not in TIKI\n", co.ObjectAt( j ) );
		}
	}
}

void Sentient::SetStateFile( Event * )
{
	// This function is not defined for a Sentient
	// If Sentient was an abstract class then this would be pure virtual
}

//----------------------------------------------------------------
// Name:			setViewMode
// Class:			Sentient
//
// Description:		Sets the players current view mode
//
// Parameters:		Event *ev									- event (the name of the view mode to go to)
//
// Returns:			None
//----------------------------------------------------------------

void Sentient::setViewMode( Event *ev )
{
	str viewMode;
	bool override;

	viewMode = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		override = ev->GetBoolean( 2 );
	else
		override = true;

	if ( _viewMode && !override )
		return;

	setViewMode( ev->GetString( 1 ) );
}

//----------------------------------------------------------------
// Name:			setViewMode
// Class:			Sentient
//
// Description:		Sets the players current view mode
//
// Parameters:		const str &viewModeName					- the name of the view mode to go to
//
// Returns:			None
//----------------------------------------------------------------

void Sentient::setViewMode( const str &viewModeName )
{
	unsigned int newViewMode;

	newViewMode = gi.GetViewModeMask( viewModeName.c_str() );

	if ( _viewMode != newViewMode )
	{
		_viewMode = newViewMode;
	
		if ( this->isSubclassOf( Player ) )
		{
			gi.centerprintf ( edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$SwitchedTo$$ $$ViewMode-%s$$ $$Viewmode$$", viewModeName.c_str() );
		}
	}
}

//----------------------------------------------------------------
// Name:			getViewMode
// Class:			Sentient
//
// Description:		Gets the current view mode of this sentient
//
// Parameters:		None
//
// Returns:			unsigned int								- the current view mode bit(s)
//----------------------------------------------------------------

unsigned int Sentient::getViewMode( void )
{
	return _viewMode;
}

//----------------------------------------------------------------
// Name:			HeadWatchAllowed
// Class:			Sentient
//
// Description:		Sets whether to headwatch or not, defaults to true
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Sentient::HeadWatchAllowed(Event *ev)
{
	if ( ev->NumArgs() > 0 )
		HeadWatchAllowed( ev->GetBoolean( 1 ) );
	else
		HeadWatchAllowed( true );
}

void Sentient::HeadWatchAllowed( bool allowed )
{
	_headWatchAllowed = allowed;
}

void Sentient::SetHateModifier( Event *ev )
{
	float modifier;
	modifier = ev->GetFloat( 1 );
	SetHateModifier ( modifier );
}

void Sentient::SetHateModifier( float modifier )
{
	_hateModifier = modifier;
}

float Sentient::GetHateModifier()
{
	return _hateModifier;
}

void Sentient::cacheStateMachineAnims( Event *ev )
{
	G_CacheStateMachineAnims( this, ev->GetString( 1 ) );
}

void Sentient::freeConditionals( Container<Conditional *> &conditionalsToDelete )
{
	int i;
	Conditional *conditional;

	for ( i = conditionalsToDelete.NumObjects() ; i > 0 ; i-- )
	{
		conditional = conditionalsToDelete.ObjectAt( i );

		if ( conditional )
		{
			delete conditional;
		}
	}

	conditionalsToDelete.FreeObjectList();
}
