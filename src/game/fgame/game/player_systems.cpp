// GAME-03: Decomposed from player.cpp (weapons, inventory, viewmodes, dialog and HUD)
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

void Player::FinishMove( void )
{
	//
	// If the origin or velocity have changed since ClientThink(),
	// update the pmove values.  This will happen when the client
	// is pushed by a bmodel or kicked by an explosion.
	//
	// If it wasn't updated here, the view position would lag a frame
	// behind the body position when pushed -- "sinking into plats"
	//
	if ( !( client->ps.pm_flags & PMF_FROZEN ) && !( client->ps.pm_flags & PMF_NO_MOVE ))
	{
		origin.copyTo( client->ps.origin );
		velocity.copyTo( client->ps.velocity );
	}
	
	if ( !( client->ps.pm_flags & PMF_FROZEN ) )
	{
		PlayerAngles();
	}
	
	// burn from lava, etc
	WorldEffects();
	
	// determine the view offsets
	DamageFeedback();
	CalcBlend();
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
#ifndef DEDICATED	
	//
	// mission objectives
	//
	client->ps.stats[STAT_NUM_OBJECTIVES]			= gi.MObjective_GetNumActiveObjectives();
	client->ps.stats[STAT_COMPLETE_OBJECTIVES]		= gi.MObjective_GetNumCompleteObjectives();
	client->ps.stats[STAT_FAILED_OBJECTIVES]		= gi.MObjective_GetNumFailedObjectives();
	client->ps.stats[STAT_INCOMPLETE_OBJECTIVES]	= gi.MObjective_GetNumIncompleteObjectives();
#endif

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

	if ( _voteText.length() > 0  )
	{	
		client->ps.stats[ STAT_VOTETEXT ] = G_FindConfigstringIndex( _voteText.c_str(), CS_GENERAL_STRINGS, MAX_GENERAL_STRINGS, true ) + CS_GENERAL_STRINGS;
	}
	else
	{
		client->ps.stats[ STAT_VOTETEXT ] = -1;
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

//-----------------------------------------------------
//
// Name:		UpdateObjectiveStatus	
// Class:		Player	
//
// Description:	Updates the player state of the mission objectives.
//
// Parameters:	None
//
// Returns:		None
//-----------------------------------------------------
void Player::UpdateObjectiveStatus( void )
{
	client->ps.objectiveStates = _objectiveStates;
	client->ps.informationStates = _informationStates;
	client->ps.objectiveNameIndex = _objectiveNameIndex;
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

void Player::EndAnim_Legs( Event *ev )
{
	if ( vehicle )
		return;
	
	animdone_Legs = true;
	animate->SetAnimDoneEvent( EV_Player_AnimLoop_Legs, legs );
	EvaluateState();
}

void Player::EndAnim_Torso( Event *ev )
{
	if ( vehicle )
		return;
	
	animdone_Torso = true;
	animate->SetAnimDoneEvent( EV_Player_AnimLoop_Torso, torso );
	EvaluateState();
}

void Player::SetAnim( const char *anim, bodypart_t part, bool force )
{
	assert( anim );
	
	if ( !force && ( part != all ) && ( partAnim[ part ] == anim ) )
	{
		return;
	}
	
	if ( !force && ( part == all ) && ( partAnim[ legs ] == anim ) && ( partAnim[ torso ] == anim ) )
	{
		return;
	}
	
	if ( getMoveType() == MOVETYPE_NOCLIP )
	{
		anim = "idle";
	}
	
	if ( part != all )
	{
		partAnim[ part ] = anim;
	}
	else
	{
		partAnim[ legs ] = anim;
		partAnim[ torso ] = anim;
	}
	
	switch( part )
	{
	default :
	case all :
		animate->RandomAnimate( anim, EV_Player_AnimLoop_Legs, part );
		break;
		
	case legs :
		animate->RandomAnimate( anim, EV_Player_AnimLoop_Legs, part );
		break;
		
	case torso :
		animate->RandomAnimate( anim, EV_Player_AnimLoop_Torso, part );
		break;
	}
	
	if ( ( part == legs ) || ( part == all ) )
	{
		Vector animmove;
		float time;
		float len;
		
		time = gi.Anim_Time( edict->s.modelindex, CurrentAnim() );
		gi.Anim_Delta( edict->s.modelindex, CurrentAnim(), animmove );
		len = animmove.length();
		if ( ( len == 0.0f ) || ( time == 0.0f ) )
		{
			animspeed = 0;
		}
		else
		{
			animspeed = len / time;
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

/*
=================
EndFrame

Called for each player at the end of the server frame
and right after spawning
=================
*/
void Player::EndFrame( Event *ev )
{
	AutoAim();
	
	if ( meleeAttackFlags & MELEE_ATTACK_LEFT )
		AdvancedMeleeAttack(WEAPON_LEFT);
	
	if ( meleeAttackFlags & MELEE_ATTACK_RIGHT )
		AdvancedMeleeAttack(WEAPON_RIGHT);
	
	if ( finishableList.NumObjects() > 0 )
		HandleFinishableList();
	else
	{
		//G_EnableWidgetOfPlayer( edict, "ActionIcon_Kick", false ); // Temporary
		_doingFinishingMove = false;
		_finishActor = NULL;
		_finishState = "";
	}
	
	FinishMove();
	CheckReloadWeapons();
	UpdateStats();
	UpdateMusic();
	UpdateReverb();
	UpdateMisc();
	SetupView();
	UpdateObjectiveStatus();
	
	if ( _powerup )
		_powerup->update( level.frametime );
	
	if ( _rune )
		_rune->update( level.frametime );
	
	if ( _holdableItem )
		_holdableItem->update( level.frametime );

	if ( needToSendAllHudsToClient() )
	{
		sendAllHudsToClient();
	}

	if( _needToSendBranchDialog == true && _started )
	{
		_needToSendBranchDialog = false;
		if(_branchDialogActor)
			_branchDialogActor->setBranchDialog();
	}

	_cameraCutThisFrame = false;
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

void Player::GotKill( Event *ev )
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

void Player::GiveOxygen( float time )
{
	air_finished = level.time + time;
}

void Player::Jump( Event *ev )
{
	float maxheight;
	
	maxheight = ev->GetFloat( 1 );
	
	if ( maxheight > 16.0f )
	{
		// v^2 = 2ad
		velocity[ 2 ] += sqrt( 2.0f * sv_currentGravity->integer * maxheight );
		
		// make sure the player leaves the ground
		client->ps.walking = false;
	}
}

void Player::JumpXY( Event *ev )
{
	float forwardmove;
	float sidemove;
	float distance;
	float time;
	float speed;
	
	forwardmove = ev->GetFloat( 1 );
	sidemove    = ev->GetFloat( 2 );
	speed       = ev->GetFloat( 3 );
	
	velocity = ( yaw_forward * forwardmove ) - ( yaw_left * sidemove );
	distance = velocity.length();
	velocity *= speed / distance;
	time = distance / speed;
	velocity[ 2 ] = sv_currentGravity->integer * time * 0.5f;
	
	airspeed = distance;
	
	// make sure the player leaves the ground
	client->ps.walking = false;
}

void Player::StartFakePlayer( void )
{
	Actor * fake;
	
	//
	// if we don't have a fakePlayer active, no need to check
	//
	if ( !fakePlayer_active )
	{
		return;
	}
	
	fakePlayer_active = false;
	
	fakePlayer = new Actor;
	
	if ( !fakePlayer )
		return;
	
	fake = fakePlayer;
	
	CloneEntity( fake, this );
	
	fake->SetTargetName( "fakeplayer" );
	fake->ProcessEvent( EV_Actor_AIOff );
	
	// make sure it thinks so that it can fall when necessary
	fake->turnThinkOn();
	
	// Make the fake player a stepsize shorter to prevent some collision issues
	
	fake->maxs[2] -= STEPSIZE;
	fake->setSize( mins, maxs );
	
	fake->takedamage = DAMAGE_NO;
	
	// hide the player
	this->hideModel();
	this->ProcessEvent( EV_Sentient_TurnOffShadow );
	//
	// immobolize the player
	//
	this->flags |= FL_IMMOBILE;
	// make the player not solid
	setSolidType( SOLID_NOT );
	
	// let the scripts now we are ready
	PostEvent( EV_Player_Done, 0.0f );
}

void Player::FakePlayer( qboolean holster )
{
	//
	// make sure we don't have one already
	//
	if ( fakePlayer )
	{
		return;
	}
	
	fakePlayer_active = true;
	
	// if we are in the holster state, wait until next frame
	// if we aren't process immediately
	if ( !holster )
	{
		StartFakePlayer();
	}
	else
	{
		if ( WeaponsOut() )
		{
			SafeHolster( true );
		}
	}
}

void Player::RemoveFakePlayer( void )
{
	Actor * fake;
	
	//
	// make sure we have one
	//
	if ( !fakePlayer )
	{
		return;
	}
	fake = fakePlayer;
	
	//
	// warp the real player to the fakeplayer location
	//
	this->setOrigin( fake->origin );
	this->setAngles( fake->angles );
	this->SetViewAngles( fake->angles );
	// show the player
	this->showModel();
	this->ProcessEvent( EV_Sentient_TurnOnShadow );
	// allow the player to move
	this->flags &= ~FL_IMMOBILE;
	// make the player solid
	setSolidType( SOLID_BBOX );
	// remove the fake
	fake->PostEvent ( EV_Remove, 0.f );
	// null out the fake player
	fakePlayer = NULL;
	SafeHolster( false );
}

void Player::SetViewAngles( Vector newViewangles )
{
	// set the delta angle
	client->ps.delta_angles[0] = ANGLE2SHORT( newViewangles.x - client->cmd_angles[0] );
	client->ps.delta_angles[1] = ANGLE2SHORT( newViewangles.y - client->cmd_angles[1] );
	client->ps.delta_angles[2] = ANGLE2SHORT( newViewangles.z - client->cmd_angles[2] );
	
	v_angle = newViewangles;
	
	// get the pitch and roll from our leg angles
	newViewangles.x = angles.x;
	newViewangles.z = angles.z;
	AnglesToMat( newViewangles, orientation );
	yaw_forward = orientation[ 0 ];
	yaw_left = orientation[ 1 ];
	
	//MatrixTransformVector( base_righthand_pos, orientation, righthand_pos );
	//MatrixTransformVector( base_lefthand_pos, orientation, lefthand_pos );
	MatrixTransformVector( base_rightfoot_pos, orientation, rightfoot_pos );
	MatrixTransformVector( base_leftfoot_pos, orientation, leftfoot_pos );
	//righthand_pos += origin;
	//lefthand_pos += origin;
	rightfoot_pos += origin;
	leftfoot_pos += origin;
}

void Player::DumpState( Event *ev )
{
	gi.DPrintf( "Legs: %s Torso: %s\n", currentState_Legs ? currentState_Legs->getName() : "NULL", currentState_Torso->getName() );
}

void Player::ForceTorsoState( Event *ev )
{
	State *ts = statemap_Torso->FindState( ev->GetString( 1 ) );
	EvaluateState( ts );
}

void Player::TouchedUseAnim( Entity * ent )
{
	toucheduseanim = ent;
}

void Player::ClearTarget( Event *ev )
{
	targetEnemy = NULL;
}

void Player::AdjustTorso( Event *ev )
{
	adjust_torso = ev->GetBoolean( 1 );
}

void Player::UseDualWield( Event *ev )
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

void Player::EvaluateTorsoAnim( Event *ev )
{
	str torsoAnim( currentState_Torso->getTorsoAnim( *this, &torso_conditionals ) );
	if ( !animate->HasAnim(torsoAnim) )
		torsoAnim = getGameplayAnim(torsoAnim);
	
	if ( torsoAnim == "" )
	{
		partAnim[ torso ] = "";
		animate->ClearTorsoAnim();
	}
	else if ( torsoAnim != "none" )
	{
		SetAnim( torsoAnim.c_str(), torso );
	}
}

void Player::NextPainTime( Event *ev )
{
	nextpaintime = level.time + ev->GetFloat( 1 );
	pain_type    = MOD_NONE;
	pain         = 0;
}

void Player::SetMouthAngle( Event *ev )
{
	int tag_num;
	float angle_percent;
	Vector mouth_angles;
	
	
	angle_percent = ev->GetFloat( 1 );
	
	if ( angle_percent < 0.0f )
		angle_percent = 0.0f;
	
	if ( angle_percent > 1.0f )
		angle_percent = 1.0f;
	
	tag_num = gi.Tag_NumForName( edict->s.modelindex, "tag_mouth" );
	
	if ( tag_num != -1 )
	{
		SetControllerTag( MOUTH_TAG, tag_num );
		
		mouth_angles = vec_zero;
		mouth_angles[PITCH] = max_mouth_angle * angle_percent;
		
		SetControllerAngles( MOUTH_TAG, mouth_angles );
	}
}

void Player::EnterVehicle( Event *ev )
{
	Entity *ent;
	
	ent = ev->GetEntity( 1 );
	if ( ent && ent->isSubclassOf( Vehicle ) )
	{
		flags |= FL_PARTIAL_IMMOBILE;
		viewheight = STAND_EYE_HEIGHT;
		velocity = vec_zero;
		vehicle = ( Vehicle * )ent;
		if ( vehicle->IsDrivable() )
			setMoveType( MOVETYPE_VEHICLE );
		else
			setMoveType( MOVETYPE_NOCLIP );
	}
}

void Player::ExitVehicle( Event *ev )
{
	flags &= ~FL_PARTIAL_IMMOBILE;
	setMoveType( MOVETYPE_WALK );
	vehicle = NULL;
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

void Player::setTargeted( bool targeted )
{
	if ( targeted )
		{
		gi.SendServerCommand( entnum, "stufftext \"ui_addhud targetedhud\"\n");
		}
	else
		{
		gi.SendServerCommand( entnum, "stufftext \"ui_removehud targetedhud\"\n");
		}
}

void Player::NightvisionToggle( Event *ev )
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

void Player::HolsterToggle( Event *ev )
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

void Player::StopWatchingEntity( Event *ev )
{
	StopWatchingEntity();
}

void Player::setAngles( const Vector &ang )
{
	Vector new_ang;
	
	new_ang = ang;
	
	// set the angles normally
	Entity::setAngles( new_ang );
	
	// set the orientation based off of the current view, also update our yaw_forward and yaw_left
	new_ang[ YAW ] = v_angle[ YAW ];
	AnglesToMat( new_ang, orientation );
	yaw_forward = orientation[ 0 ];
	yaw_left = orientation[ 1 ];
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

qboolean TryPush( int entnum, vec3_t move_origin, vec3_t move_end )
{
	Actor *act;
	Vector dir;
	Vector dir2;
	Entity *ent;
	
	if ( entnum == ENTITYNUM_NONE )
		return false;
	
	ent = G_GetEntity( entnum );
	
	if ( ent->isSubclassOf( Actor ) )
	{
		act = (Actor *) ent;
		
		dir = act->origin - move_origin;
		dir.z = 0.0f;
		dir.normalize();
		
		dir2 = move_end;
		dir2 -= move_origin;
		
		if ( act->flags & FL_FLY )
		{
			dir *= dir2.length() / 2.0f;
			
			if ( act->movementSubsystem->Push( dir ) )
				return true;
		}
		else
		{
			dir *= dir2.length();
			
			Event *event = new Event( EV_Actor_Push );
			event->AddVector( dir );
			act->PostEvent( event, 0.0f );
		}
	}
	
	return false;
}

void Player::PlayerDone( Event *ev )
{
	// This is used to let scripts know that the player is done doing something
	
	// let any threads waiting on us know they can go ahead
	Director.PlayerSpawned();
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

	arc.ArchiveRaw( client->ps.stats, sizeof( client->ps.stats ) );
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

void Player::ActivateDualWeapons( Event *ev )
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

void Player::VelocityModified( void )
{
	if ( velocity.z > 32.0f )
	{
		do_rise = true;
	}
}

int Player::GetKnockback( int original_knockback, qboolean blocked )
{
	int new_knockback;
	
	new_knockback = original_knockback;
	
	// If blocked, absorb some of the knockback
	
	if ( blocked )
	{
		if ( LargeShieldActive() )
			new_knockback -= 150;
		else
			new_knockback -= 50;
	}
	
	// See if we still have enough knockback to knock the player down
	
	if ( ( new_knockback >= 200.0f ) && take_pain )
	{
		knockdown = true;
		
		if ( blocked )
		{
			float damage;
			
			damage = new_knockback / 50;
			
			if ( damage > 10.0f )
				damage = 10.0f;
			
			Damage( world, world, damage, origin, vec_zero, vec_zero, 0, DAMAGE_NO_ARMOR, MOD_CRUSH );
		}
	}
	
	// Make sure knockback is still at least 0
	
	if ( new_knockback < 0 )
		new_knockback = 0;
	
	return new_knockback;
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

void Player::StartCoolItem( Event *ev )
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

void Player::ShowCoolItem( Event *ev )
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

void Player::HideCoolItem( Event *ev )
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

void Player::StopCoolItem( Event *ev )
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

void Player::WaitForState( Event *ev )
{
	waitForState = ev->GetString( 1 );
}


void Player::SetDamageMultiplier( Event *ev )
{
	damage_multiplier = ev->GetFloat( 1 );
}

void Player::SetTakePain( Event *ev )
{
	take_pain = ev->GetBoolean( 1 );
}

void Player::Loaded( void )
{
}

void Player::PlayerShowModel( Event *ev )
{
	Entity::showModel();
}

void Player::showModel( void )
{
	Entity::showModel();
}

void Player::WarpToPoint( const Entity *spawnpoint )
{
	if ( !spawnpoint )
		return;
	
	NoLerpThisFrame();
	setOrigin( spawnpoint->origin + Vector( "0 0 1" ) );
	origin.copyTo( edict->s.origin2 );
	setAngles( spawnpoint->angles );
	SetViewAngles( angles );
	CameraCut();

	oldvelocity = vec_zero;
	velocity    = vec_zero;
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

void Player::DeadBody( Event *ev )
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

void Player::ShowHeuristics( Event *ev )
{
	
	if ( p_heuristics )
		p_heuristics->ShowHeuristics( this );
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

void Player::ReloadWeapon( Event *ev )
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

void Player::SwitchWeaponMode( Event *ev )
{
	Weapon* weapon = 0;
	weapon = GetActiveWeapon( WEAPON_DUAL );
	if (!weapon )
		return;
	
	// Switch Modes
	weapon->SwitchMode();
}

qboolean Player::GetCrouch( void )
{
	if ( last_ucmd.upmove < 0 ) // check for downward movement
		return true;
	return false;
}
	
void Player::ReloadTiki( Event *ev )
{
	(void)ev;
}

void Player::SetViewAnglesEvent( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		SetViewAngles(ev->GetVector(1));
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

void Player::PassEventToVehicle( Event *ev )
{
	if ( vehicle )
		vehicle->HandleEvent( ev );
}

void Player::UseSpecifiedEntity( Event *ev )
{
	Event  *event = NULL;
	Entity *ent = NULL;
	
	// Event with a param is old functionality
	if ( ev->NumArgs() > 0 )
	{
		ent = ev->GetEntity( 1 );
		if ( ent == 0 )
		{
			Com_Error ( ERR_DROP , "UseSpecifiedEntity(): NULL entity referenced\n" );
			return;
		}

		event = new Event( EV_Use );
		event->AddEntity( this );
		ent->ProcessEvent( event );
		return;
	}
	else // No params, new functionality
	{
		if ( !atobject )
			return;
		ent = (Entity *)atobject;
		if ( !ent->hasUseData() )
			return;
		
		ent->useData->useMe();
		
		if ( ent->useData->getUseAnim().length() > 0 && animate->HasAnim(ent->useData->getUseAnim()) )
		{
			// We are assuming we have a valid anim that
			// will manually trigger the use on a specific frame
			// using the "douseentity" call	
			
			SetAnim( ent->useData->getUseAnim(), legs );
			movecontrol = MOVECONTROL_ABSOLUTE;
			_usingEntity = true;
			_useEntityStartTimer = level.time + 2.5f;
		}
		else
		{
			// No animation, just call the thread and notify the entity
			// he's been used.
			if ( ent->useData->getUseThread().length() > 0 )
				ExecuteThread(ent->useData->getUseThread().c_str(), true, ent);
			
			_usingEntity = false; // No anim, so we can just leave the state immediately.
			
			// If it's an item, we're going to pick it up, so no need to call
			// it's use event.  Check the gameplay manager to make sure this item
			// cannot be auto-picked up.
			GameplayManager *gpm = GameplayManager::getTheGameplayManager();
			if ( ent->isSubclassOf(Item) && gpm->hasProperty(ent->getArchetype(), "noautopickup"))
			{
				Item *item = (Item *)ent;
				handlePickupItem(item);
				return;
			}
			
			event = new Event( EV_Use );
			event->AddEntity( this );
			ent->ProcessEvent( event );
		}
	}
}

//--------------------------------------------------------------
//
// Name:			handlePickupItem
// Class:			Player
//
// Description:		Called when the user has clicked on a useentity that
//					happens to be an item. The default behavior of this
//					action is to put the item in the inventory and remove
//					it from the world.
//
// Parameters:		Item *item -- The item to pick up
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::handlePickupItem( Item *item )
{
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	str type = item->getArchetype();
	str invslot = gpm->getStringValue(type, "invslot");
	if ( invslot.length() )
	{
		float quantity = gpm->getFloatValue(invslot, "quantity");
		quantity += 1.0f;
		gpm->setFloatValue(invslot, "quantity", quantity);
		gpm->setStringValue(invslot, "name", type);
	}
	else
	{
		str slotName = getFreeInventorySlot();
		if ( !slotName.length() )
			return;
		
		gpm->setStringValue(slotName, "name", type);
	}
	
	str snd = gpm->getStringValue(type + ".Pickup", "wav");
	if ( snd.length() )
	{
		int channel = CHAN_BODY;
		float volume = -1.0f;
		float mindist = -1.0f;
		if ( gpm->hasProperty(type + ".Pickup","channel") )
			channel = (int)gpm->getFloatValue(type + ".Pickup", "channel");
		if ( gpm->hasProperty(getArchetype() + ".Pickup","volume") )
			volume = (int)gpm->getFloatValue(getArchetype() + ".Pickup", "volume");
		if ( gpm->hasProperty(getArchetype() + ".Pickup","mindist") )
			mindist = (int)gpm->getFloatValue(getArchetype() + ".Pickup", "mindist");
		item->Sound(snd, channel, volume, mindist);
	}
	
	// Remove the item from the world
	item->ProcessEvent(EV_Remove);
}

//--------------------------------------------------------------
//
// Name:			doUseEntity
// Class:			Player
//
// Description:		Called from the tiki to do the actual useentity
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::doUseEntity( Event *ev )
{
	Entity *ent = NULL;
	Event *event = NULL;
	
	if ( !atobject )
		return;
	
	ent = (Entity *)atobject;
	if ( !ent->hasUseData() )
		return;
	
	if ( ent->useData->getUseThread().length() > 0 )
		ExecuteThread(ent->useData->getUseThread().c_str(), true, ent);
	
	// If it's an item, we're going to pick it up, so no need to call
	// it's use event.  Check the gameplay manager to make sure this item
	// cannot be auto-picked up.
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	if ( ent->isSubclassOf(Item) && gpm->hasProperty(ent->getArchetype(), "noautopickup"))
	{
		Item *item = (Item *)ent;
		handlePickupItem(item);
		return;
	}
	
	event = new Event( EV_Use );
	event->AddEntity( this );
	ent->ProcessEvent( event );
}

//--------------------------------------------------------------
//
// Name:			doneUseEntity
// Class:			Player
//
// Description:		Called when the useentity animation is done
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::doneUseEntity( Event *ev )
{
	_usingEntity = false;
	level.playerfrozen = false;
	_useEntityStartTimer = 0.0f;
	SetState("STAND", "STAND");
}

void Player::SetupDialog( Event *ev )
{
	Entity *entity;
	str soundName;
	
	entity = ev->GetEntity( 1 );
	soundName = ev->GetString( 2 );
	
	SetupDialog( entity, soundName );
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
void Player::SetupDialog( Entity *entity, const str &soundName )
{
	if( gi.SoundLength( soundName.c_str() ) <= 0 )
		return;
	
	//If we have an entity, then we are dealing with Dialog events.
	if ( entity )
	{
		handleDialogSetup(entity, soundName);
	}
	else
	{
		handleTextDialogSetup( soundName );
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
void Player::handleDialogSetup( Entity* entity, const str& soundName )
{
	// Set the correct info and post the clear event when done
	// Make sure all current clears are canceled
	CancelEventsOfType( EV_Player_ClearDialog );
	
	// Make sure current stuff is cleared properly
	
	ClearDialog();

	if ( gi.SoundLength( soundName.c_str() ) >= 0 )
	{
		_dialogEntnum = entity->entnum;
		_dialogSoundIndex = gi.soundindex( soundName.c_str() );

		PostEvent( EV_Player_ClearDialog, gi.SoundLength( soundName.c_str() ) );
	}
	else
	{
		ProcessEvent( EV_Player_ClearDialog );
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
void Player::handleTextDialogSetup( const str& soundName )
{
	// Set the correct info and post the clear event when done
	// Make sure all current clears are canceled
	CancelEventsOfType( EV_Player_ClearTextDialog );
	
	// Make sure current stuff is cleared properly
	ClearTextDialog();
	
	if ( gi.SoundLength( soundName.c_str() ) >= 0 )
	{
		_dialogTextSoundIndex = gi.soundindex( soundName.c_str() );
		PostEvent( EV_Player_ClearTextDialog, gi.SoundLength( soundName.c_str() ) );
	}
	else
	{
		ProcessEvent( EV_Player_ClearTextDialog );
	}
}


void Player::ClearDialog( Event *ev )
{
	ClearDialog();
}

void Player::ClearDialog( void )
{
	// Clear the dialog info
	_dialogEntnum = ENTITYNUM_NONE;
	_dialogSoundIndex = -1;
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
void Player::ClearTextDialog( Event* ev )
{
	ClearTextDialog();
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
void Player::ClearTextDialog( void )
{
	_dialogTextSoundIndex = -1;
}


//
// Objective Functions
//
void Player::SetObjectiveComplete( Event* ev )
{
	int ObjIndex;
	str ObjName;
	qboolean Complete;
	
	ObjName = ev->GetString( 1 );
	Complete = ev->GetBoolean( 2 );
	
	ObjIndex = gi.MObjective_GetIndexFromName( ObjName.c_str() );   
	if ( ObjIndex == 0 )
		return;
	
	switch ( ObjIndex )
	{
	case OBJECTIVE1:
		if ( Complete )
            _objectiveStates |= OBJECTIVE1_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE1_COMPLETE);
		break;
		
	case OBJECTIVE2:
		if ( Complete )
            _objectiveStates |= OBJECTIVE2_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE2_COMPLETE);
		break;
		
	case OBJECTIVE3:
		if ( Complete )
            _objectiveStates |= OBJECTIVE3_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE3_COMPLETE);
		
		break;
		
	case OBJECTIVE4:
		if ( Complete )
            _objectiveStates |= OBJECTIVE4_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE4_COMPLETE);
		
		break;
		
	case OBJECTIVE5:
		if ( Complete )
            _objectiveStates |= OBJECTIVE5_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE5_COMPLETE);
		
		break;
		
	case OBJECTIVE6:
		if ( Complete )
            _objectiveStates |= OBJECTIVE6_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE6_COMPLETE);
		
		break;
		
	case OBJECTIVE7:
		if ( Complete )
            _objectiveStates |= OBJECTIVE7_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE7_COMPLETE);
		
		break;
		
	case OBJECTIVE8:
		if ( Complete )
            _objectiveStates |= OBJECTIVE8_COMPLETE;
		else
            _objectiveStates &= ~(OBJECTIVE8_COMPLETE);
		
		break;
		
	default:
		break;
	}
	
	
	//   gi.MObjective_SetObjectiveComplete( ObjName.c_str() , Complete );         
}



void Player::SetObjectiveFailed( Event *ev )
{
	int ObjIndex;
	str ObjName;
	qboolean Failed;
	
	ObjName = ev->GetString( 1 );
	Failed = ev->GetBoolean( 2 );
	
	ObjIndex = gi.MObjective_GetIndexFromName( ObjName.c_str() );   
	if ( ObjIndex == 0 )
		return;
	
	switch ( ObjIndex )
	{
	case OBJECTIVE1:
		if ( Failed )
            _objectiveStates |= OBJECTIVE1_FAILED;
		else
            _objectiveStates &= ~(OBJECTIVE1_FAILED);
		break;
		
	case OBJECTIVE2:
		if ( Failed )
            _objectiveStates |= OBJECTIVE2_FAILED;
		else
            _objectiveStates &= ~(OBJECTIVE2_FAILED);
		
		break;
		
	case OBJECTIVE3:
		if ( Failed )
            _objectiveStates |= OBJECTIVE3_FAILED;
		else
			_objectiveStates &= ~(OBJECTIVE3_FAILED);
		
		break;
		
	case OBJECTIVE4:
		if ( Failed )
            _objectiveStates |= OBJECTIVE4_FAILED;
		else
            _objectiveStates &= ~(OBJECTIVE4_FAILED);
		
		break;
		
	case OBJECTIVE5:
		if ( Failed )
            _objectiveStates |= OBJECTIVE5_FAILED;
		else
            _objectiveStates &= ~(OBJECTIVE5_FAILED);
		
		break;
		
	case OBJECTIVE6:
		if ( Failed )
            _objectiveStates |= OBJECTIVE6_FAILED;
		else
            _objectiveStates &= ~(OBJECTIVE6_FAILED);
		
		break;
		
	case OBJECTIVE7:
		if ( Failed )
            _objectiveStates |= OBJECTIVE7_FAILED;
		else
            _objectiveStates &= ~(OBJECTIVE7_FAILED);
		
		
	case OBJECTIVE8:
		if ( Failed )
            _objectiveStates |= OBJECTIVE8_FAILED;
		else
            _objectiveStates &= ~(OBJECTIVE8_FAILED);
		
		break;
		
	default:
		break;
	}
	
	// gi.MObjective_SetObjectiveFailed( ObjName.c_str() , Failed );   
}


//-----------------------------------------------------
//
// Name:		LoadObjectives
// Class:		Player
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::LoadObjectives(Event* ev)
{
	loadObjectives(ev->GetString(1));
}


//-----------------------------------------------------
//
// Name:		loadObjectives
// Class:		Player
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::loadObjectives( const str& objectiveName )
{
	_objectiveStates   = 0;
	_informationStates = 0;
	gi.MObjective_Update(objectiveName);

	_objectiveNameIndex = gi.objectivenameindex(objectiveName);
}


//-----------------------------------------------------
//
// Name:		SetObjectiveShow
// Class:		Player
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Player::SetObjectiveShow( Event* ev )
{
	int ObjIndex;
	str ObjName;
	qboolean Show;
	bool playSound;

	playSound = false;
	
	ObjName = ev->GetString( 1 );
	Show = ev->GetBoolean( 2 );
	
	
	ObjIndex = gi.MObjective_GetIndexFromName( ObjName.c_str() );
	if ( ObjIndex == 0 )
		return;

	//Update the objective show flag.
	gi.MObjective_SetShowObjective(ObjName.c_str(), Show);


	//Set the appropriate bit on the flag passed to the client.
	unsigned int bitToChange;

	switch ( ObjIndex )
	{
	case OBJECTIVE1:
		bitToChange = OBJECTIVE1_SHOW;
		break;
	case OBJECTIVE2:
		bitToChange = OBJECTIVE2_SHOW;
		break;
	case OBJECTIVE3:
		bitToChange = OBJECTIVE3_SHOW;
		break;
	case OBJECTIVE4:
		bitToChange = OBJECTIVE4_SHOW;
		break;
	case OBJECTIVE5:
		bitToChange = OBJECTIVE5_SHOW;
		break;
	case OBJECTIVE6:
		bitToChange = OBJECTIVE6_SHOW;
		break;
	case OBJECTIVE7:
		bitToChange = OBJECTIVE7_SHOW;
		break;
	case OBJECTIVE8:
		bitToChange = OBJECTIVE8_SHOW;
		break;
	default:
		bitToChange = 0;
		break;
	}

	if ( Show && !(_objectiveStates & bitToChange) )
	{			
		_objectiveStates |= bitToChange;		
		playSound = true;
	}

	// Else is removed because if we call setobjectiveshow on the same objective twice, we will
	// actually hide it
	//else
	//{
    //    _objectiveStates &= ~bitToChange;
	//}

	if ( playSound )
		Sound( "snd_objectivechanged", CHAN_LOCAL );
}

void Player::SpecialMoveChargeStart( Event* ev )
{
	specialMoveCharge = level.time;
	specialMoveEndTime = level.time + specialMoveChargeTime;
}

void Player::SpecialMoveChargeEnd( Event* ev )
{
	specialMoveCharge = 0.0f;
	specialMoveChargeTime = 0.0f;
	specialMoveEndTime = 0.0f;
}

void Player::SpecialMoveChargeTime( Event* ev )
{
	if ( ev->NumArgs() > 0 )
		specialMoveChargeTime = ev->GetFloat( 1 );
}

void Player::SetInformationShow( Event* ev )
{
	int InfoIndex;
	str InfoName;
	qboolean Show;
	
	InfoName = ev->GetString( 1 );
	Show = ev->GetBoolean( 2 );
	
	InfoIndex = gi.MI_GetIndexFromName( InfoName.c_str() );
	if ( InfoIndex == 0 )
		return;
	
	
	switch ( InfoIndex )
	{
	case INFORMATION1:
		if ( Show )
            _informationStates |= INFORMATION1_SHOW;
		else
            _informationStates &= ~(INFORMATION1_SHOW);
		break;
		
	case INFORMATION2:
		if ( Show )
            _informationStates |= INFORMATION2_SHOW;
		else
            _informationStates &= ~(INFORMATION2_SHOW);
		
		break;
		
	case INFORMATION3:
		if ( Show )
            _informationStates |= INFORMATION3_SHOW;
		else
            _informationStates &= ~(INFORMATION3_SHOW);
		
		break;
		
	case INFORMATION4:
		if ( Show )
            _informationStates |= INFORMATION4_SHOW;
		else
            _informationStates &= ~(INFORMATION4_SHOW);
		
		break;
		
	case INFORMATION5:
		if ( Show )
            _informationStates |= INFORMATION5_SHOW;
		else
            _informationStates &= ~(INFORMATION5_SHOW);
		
		break;
		
	case INFORMATION6:
		if ( Show )
            _informationStates |= INFORMATION6_SHOW;
		else
            _informationStates &= ~(INFORMATION6_SHOW);
		
		break;
		
	case INFORMATION7:
		if ( Show )
            _informationStates |= INFORMATION7_SHOW;
		else
            _informationStates &= ~(INFORMATION7_SHOW);
		
		
	case INFORMATION8:
		if ( Show )
            _informationStates |= INFORMATION8_SHOW;
		else
            _informationStates &= ~(INFORMATION8_SHOW);
		
		break;
		
	default:
		break;
	}
}

void Player::MissionFailed( Event* ev )
{
	str reason = "DefaultFailure";
	if ( ev->NumArgs() > 0 )
		reason = ev->GetString( 1 );

	G_MissionFailed(reason);
}

void Player::setMissionFailed( void )
{
	client->ps.missionStatus |= MISSION_FAILED;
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

void Player::SetStateFile( Event *ev )
{
	str stateFileName(ev->GetString(1));
	gi.cvar_set( "g_statefile", stateFileName );
	LoadStateTable();
}

//----------------------------------------------------------------
// Name:			ShouldSendToClient
// Class:			Player
//
// Description:		Decides whether or not we should send this entity to the client
//
// Parameters:		Entity *entityToSend						- entity that we deciding about
//
// Returns:			qboolean										- whether or not we should send this entity
//----------------------------------------------------------------

qboolean Player::ShouldSendToClient( Entity *entityToSend )
{
	// For now, early out if we don't have care about any view modes

	if ( !entityToSend->_affectingViewModes )
		return true;


	// Check to see if we should send this entity based on the player's current view mode
	
	if ( entityToSend->_affectingViewModes & _viewMode )
		return gi.GetViewModeSendInMode( entityToSend->_affectingViewModes & _viewMode );
	else
		return gi.GetViewModeSendNotInMode( entityToSend->_affectingViewModes & (~_viewMode) );
}

void Player::UpdateEntityStateForClient( entityState_t *state )
{
	int i;

	if ( !state )
		return;

	// Single-player only: skip MP low-bandwidth angle culling.
	return;

	// Only update entity in low bandwidth mode

	if ( !client->pers.mp_lowBandwidth )
		return;

	// Clear net angles if a client

	if ( state->clientNum != ENTITYNUM_NONE )
	{
		VectorClear( state->netangles );
	}

	// Clear bone angles

	for ( i = 0 ; i < NUM_BONE_CONTROLLERS ; i++ )
	{
		VectorClear( state->bone_angles[ i ] );
	}
}

void Player::UpdatePlayerStateForClient( playerState_t *state )
{
	if ( !state )
		return;

	// Single-player only: skip MP spectator viewangle override.
	(void)state;
	return;
}

//----------------------------------------------------------------
// Name:			ExtraEntitiesToSendToClient
// Class:			Player
//
// Description:		Adds extra entities to send over to the client
//
// Parameters:		int *numExtraEntities					- the number of extra entities we added
//					int *extraEntities						- the list of entity numbers that we added
//
// Returns:			None
//----------------------------------------------------------------

void Player::ExtraEntitiesToSendToClient( int *numExtraEntities, int *extraEntities )
{
	*numExtraEntities = 0;
	
	// Add in our current dialog person (if any)
	if ( _dialogEntnum != ENTITYNUM_NONE )
	{
		extraEntities[ *numExtraEntities ] = _dialogEntnum;
		(*numExtraEntities)++;
		
		// Make sure we haven't added too many entities to the list
		
		if ( *numExtraEntities == MAX_EXTRA_ENTITIES_FROM_GAME )
			return;
	}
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

//----------------------------------------------------------------
// Name:			ChangeChar
// Class:			Player
//
// Description:		Starts the screen fading out.  When it fades to black
//					we switch characters.
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::ChangeChar( Event *ev )
{
	if ( changingChar ) // In the process of changing don't allow this event AGAIN until we're done.
		return;
	
	// Don't switch characters if we're already that character.
	str curChar = gi.cvar("g_playermodel","",0)->string;
	str curStateFile = gi.cvar("g_statefile","",0)->string;
	if ((ev->GetString( 1 ) == curStateFile) && (ev->GetString( 2 ) == curChar))
		return;
	
	Actor *act = Actor::FindActorByName(ev->GetString( 3 ));
	if ( act )
	{
		changingChar = true;
		G_FadeOut(1.0f);
		Event *ev2 = new Event(EV_Player_ChangeCharFadeIn);
		ev2->AddString(ev->GetString( 1 ));
		ev2->AddString(ev->GetString( 2 ));
		ev2->AddString(ev->GetString( 3 ));
		ev2->AddString(ev->GetString( 4 ));
		ev2->AddEntity(act);
		PostEvent(ev2, 1.0f);
	}
}

//----------------------------------------------------------------
// Name:			ChangeCharFadeIn
// Class:			Player
//
// Description:		Changes to the specified state machine and model
//					as the screen fades in.
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::ChangeCharFadeIn( Event *ev )
{
	str statemachine = ev->GetString( 1 );
	str newmodel = ev->GetString( 2 );
	str replacemodel = ev->GetString( 3 );
	str spawnNPC = ev->GetString( 4 );
	Actor *act = (Actor*)ev->GetEntity( 5 );

	ProcessEvent(EV_DetachAllChildren);

	gi.cvar_set( "g_statefile", statemachine.c_str() );
	gi.cvar_set( "g_playermodel", newmodel.c_str() );
	InitModel();
	LoadStateTable();

	Event *e = new Event( EV_Player_SpawnActor );
	e->AddString( spawnNPC.c_str() );
	e->AddString( "origin" );
	e->AddVector(origin);
	e->AddString( "angles" );
	e->AddVector(angles);
	// Spawn the actor where the player is currently positioned
	SpawnActor(e);

	// Set the player angles and origin to the new location
	origin = act->origin;
	SetViewAngles(act->angles);
	act->ProcessEvent(  EV_Remove );

	G_AutoFadeIn();
	changingChar = false;
}

//----------------------------------------------------------------
// Name:			SetPlayerChar
// Class:			Player
//
// Description:		Sets the player character
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::SetPlayerChar( Event *ev )
{
	str statemachine = ev->GetString( 1 );
	str newmodel = ev->GetString( 2 );
	
	// Don't switch characters if we're already that character.
	str curChar = gi.cvar("g_playermodel","",0)->string;
	str curStateFile = gi.cvar("g_statefile","",0)->string;
	if ((statemachine == curStateFile) && (newmodel == curChar))
		return;
	
	gi.cvar_set( "g_statefile", statemachine.c_str() );
	gi.cvar_set( "g_playermodel", newmodel.c_str() );
	ProcessEvent(EV_DetachAllChildren);
	InitModel();
	LoadStateTable();
}

//----------------------------------------------------------------
// Name:			PlayerKnockback
// Class:			Player
//
// Description:		Sets the player knockback value.
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::PlayerKnockback(Event *ev)
{
	playerKnockback = ev->GetInteger( 1 );
}

//----------------------------------------------------------------
// Name:			KnockbackMultiplier
// Class:			Player
//
// Description:		Sets the player knockback multiplier
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::KnockbackMultiplier(Event *ev)
{
	knockbackMultiplier = ev->GetInteger( 1 );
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
// Name:			ChangeStance
// Class:			Player
//
// Description:		Changes to the stance specified
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::ChangeStance(Event *ev)
{
	if ( ev->NumArgs() < 1 )
		return;
	
	changedStanceTorso = true;
	changedStanceLegs = true;
	stanceNumber = ev->GetInteger( 1 );
}

//----------------------------------------------------------------
// Name:			ClearStanceTorso
// Class:			Player
//
// Description:		Clears internal torso stance data
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::ClearStanceTorso(Event *ev)
{
	changedStanceTorso = false;
}

//----------------------------------------------------------------
// Name:			ClearStanceLegs
// Class:			Player
//
// Description:		Clears internal legs stance data
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::ClearStanceLegs(Event *ev)
{
	changedStanceLegs = false;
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
void Player::ClearIncomingMelee(Event *ev)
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

//----------------------------------------------------------------
// Name:			SetBendTorso
// Class:			Player
//
// Description:		Sets the torso bending for the player
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::SetBendTorso(Event *ev)
{
	if ( ev->NumArgs() > 0 )
		bendTorsoMult = ev->GetFloat( 1 );
	else
		bendTorsoMult = standardTorsoMult;
}

//----------------------------------------------------------------
// Name:			HeadWatchAllowed
// Class:			Player
//
// Description:		Sets whether to headwatch or not, defaults to true
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Player::HeadWatchAllowed(Event *ev)
{
	Sentient::HeadWatchAllowed( ev );
}

void Player::SetCurrentCallVolume( const str &volumeName )	
{
    currentCallVolume = volumeName;
}
	
str	Player::GetCurrentCallVolume()
{
	return currentCallVolume;
}

//
// Multiplayer stuff
//

void Player::Score( Event * )
{
}

void Player::joinTeam( Event * )
{
}

void Player::multiplayerCommand( Event * )
{
}

void Player::Disconnect( void )
{
}

void Player::CallVote( Event * )
{
}

void Player::Vote( Event * )
{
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

void Player::removePowerupEvent( Event *ev )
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

void Player::dropRune( Event *ev )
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

//--------------------------------------------------------------
// Name:			pointOfView
// Class:			Player
//
// Description:		Forces the player into a different point of view
//
// Parameters:		Event *ev - 1 = 1st person, 0 = 3rd person
//
// Returns:			None
//--------------------------------------------------------------

void Player::pointOfView( Event *ev )
{
	if ( ev->NumArgs() > 0 )
	{
		// More than one argument, we are attempting to SET
		// the point of view specifically.
		bool pov = ev->GetBoolean( 1 );
		if ( pov == _isThirdPerson )
			return;
	}
	
	// Toggle the point of view
	if ( _isThirdPerson )
	{
		G_SendCommandToPlayer(edict, "cg_3rd_person 0");
		_isThirdPerson = false;
	}
	else
	{
		G_SendCommandToPlayer(edict, "cg_3rd_person 1");
		_isThirdPerson = true;
	}
}

void Player::HandleFinishableList()
{
	int i,j;
	for ( i=1; i<=finishableList.NumObjects(); i++ )
	{
		Actor *act = finishableList.ObjectAt(i);
		for ( j=1; j<=finishingMoveList.NumObjects(); j++ )
		{
			FinishingMove *fm = finishingMoveList.ObjectAt(j);
			float fovdot = cos( DEG2RAD( fm->coneangle * 0.5f) );
			Vector delta = ( act->origin ) - origin;
			if ( delta.length() > fm->distance )
				continue; 
			
			// Enemy Angles not yet used...
			// Chance not yet used...
			
			delta.z = 0.0f;
			delta.normalize();
			float dot = 0.0f;
			switch ( fm->direction )
			{
			case 0 : dot = DotProduct( yaw_forward, delta ); break;
			case 1 : dot = DotProduct( yaw_forward*-1.0f, delta ); break;
			case 2 : dot = DotProduct( yaw_left, delta ); break;
			case 3 : dot = DotProduct( yaw_left*-1.0f, delta ); break;
			}
			
			if ( dot > fovdot )
			{
				//				G_EnableWidgetOfPlayer( edict, "ActionIcon_Kick", true );
				_finishActor = act;
				_finishState = fm->statename;
				return;
			}
		}
	}
	
	//	G_EnableWidgetOfPlayer( edict, "ActionIcon_Kick", false );
	_finishActor = NULL;
	_finishState = "";
}

//--------------------------------------------------------------
//
// Name:			addFinishingMove
// Class:			Player
//
// Description:		Add a finishing move to the list
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::addFinishingMove( Event *ev )
{
	str state, dirstr;
	float coneangle = 45.0f;
	float dist = 64.0f;
	float eyaw = 0.0f;
	float chance = 1.0f;
	
	state = ev->GetString( 1 );
	dirstr = ev->GetString( 2 );
	
	if ( ev->NumArgs() > 2 )
		coneangle = ev->GetFloat( 3 );
	if ( ev->NumArgs() > 3 )
		dist = ev->GetFloat( 4 );
	if ( ev->NumArgs() > 4 )
		eyaw = ev->GetFloat( 5 );
	if ( ev->NumArgs() > 5 )
		chance = ev->GetFloat( 6 );

	FinishingMove *fm = new FinishingMove();
	fm->statename = state;
	if ( dirstr == "front" )
		fm->direction = 0;
	else if ( dirstr == "behind" )
		fm->direction = 1;
	else if ( dirstr == "left" )
		fm->direction = 2;
	else if ( dirstr == "right" )
		fm->direction = 3;
	else 
		fm->direction = 0; // Front default
	fm->coneangle = coneangle;
	fm->distance = dist;
	fm->enemyyaw = eyaw;
	fm->chance = chance;

	finishingMoveList.AddObject(fm);
}

//--------------------------------------------------------------
//
// Name:			clearFinishingMove
// Class:			Player
//
// Description:		Clears the finishing move list.
//
// Parameters:		Event *ev -- no params
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::clearFinishingMove( Event *ev )
{
	int i;
	for ( i=1; i<=finishingMoveList.NumObjects(); i++ )
	{
		FinishingMove *fm = finishingMoveList.ObjectAt(i);
		delete fm;
	}
	finishingMoveList.FreeObjectList();
}

//--------------------------------------------------------------
//
// Name:			doFinishingMove
// Class:			Player
//
// Description:		Fires off the finishing move that's currently prepared
//
// Parameters:		Event *ev -- no params
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::doFinishingMove( Event *ev )
{
	movecontrol = MOVECONTROL_ABSOLUTE;
	
	if ( _finishState.length() )
	{
		State* newState = statemap_Torso->FindState( _finishState );
		if ( newState )
		{
			EvaluateState( newState );
			_doingFinishingMove = true;
			_finishActor->SetState("FINISH_ME");
		}
		else
			gi.WDPrintf( "Could not find state %s on doFinishingMove\n", _finishState.c_str() );
	}
}

//--------------------------------------------------------------
//
// Name:			forceTimeScale
// Class:			Player
//
// Description:		Forces timescale for the game
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::forceTimeScale( Event *ev )
{
	float timescale = 1.0f;
	if ( ev->NumArgs() > 0 )
		timescale = ev->GetFloat( 1 );

	char tmp[64];
	Com_sprintf( tmp, sizeof( tmp ), "timescale %f", timescale );

	G_SendCommandToPlayer(edict, tmp);
}

//--------------------------------------------------------------
//
// Name:			freezePlayer
// Class:			Player
//
// Description:		Freezes the player
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::freezePlayer( Event *ev )
{
	bool freeze = true;
	if ( ev->NumArgs() > 0 )
		freeze = ev->GetBoolean( 1 );

	level.playerfrozen = freeze;
}

//--------------------------------------------------------------
//
// Name:			immobilizePlayer
// Class:			Player
//
// Description:		Immobilizes the player (can only look around)
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::immobilizePlayer( Event *ev )
{
	bool freeze = true;

	if ( ev->NumArgs() > 0 )
		freeze = ev->GetBoolean( 1 );

	if ( freeze )
		flags |= FL_IMMOBILE;
	else
		flags &= ~FL_IMMOBILE;

}

//--------------------------------------------------------------
//
// Name:			setAttackType
// Class:			Player
//
// Description:		Sets the attack type of the attack
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::setAttackType( Event *ev )
{
	_attackType = ev->GetString( 1 );
}


//--------------------------------------------------------------
//
// Name:			getGameplayAnim
// Class:			Player
//
// Description:		Gets the anim name from the gameplay database
//					based on the current gameplayAnimIdx
//
// Parameters:		const str& objname -- The object
//
// Returns:			const str
//
//--------------------------------------------------------------
const str Player::getGameplayAnim(const str& objname)
{
	if ( !objname.length() || !getArchetype().length() )
		return "";

	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	str scopestr = getArchetype() + "." + objname;
	if ( !gpm->hasObject(scopestr) )
		return "";

	char tmpstr[6];
	snprintf(tmpstr, sizeof(tmpstr), "%d", _gameplayAnimIdx);
	return gpm->getStringValue(scopestr, tmpstr);
}


//--------------------------------------------------------------
//
// Name:			nextGameplayAnim
// Class:			Player
//
// Description:		Increment the the gameplay animation up to 
//					the maxchain value in the database.  Wrap
//					around afterwards.
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::nextGameplayAnim( Event *ev )
{
	if ( ev->NumArgs() < 1 )
		return;

	str objname = ev->GetString( 1 );
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	str scopestr = "CurrentPlayer.ChainedMoves";
	if ( !gpm->hasObject(scopestr) )
		return;

	int max = (int)gpm->getFloatValue(scopestr, "value");
	max++; // Increment to compensate for 0 based skill system, we always have to play the first anim
	if ( _gameplayAnimIdx < max )
		_gameplayAnimIdx++;
	else
		_gameplayAnimIdx = 1;

	// Max of 4 chains deep.
	if ( _gameplayAnimIdx > 4 )
		_gameplayAnimIdx = 1;
}

//--------------------------------------------------------------
//
// Name:			setGameplayAnim
// Class:			Player
//
// Description:		Sets the gameplayAnimIdx to the number specified
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::setGameplayAnim( Event *ev )
{
	int val = 1;
	if ( ev->NumArgs() > 0)
		val = ev->GetInteger( 1 );

	_gameplayAnimIdx = val;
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
// Name:			skillChanged
// Class:			Player
//
// Description:		Handles skills when they change
//
// Parameters:		const str& objname -- Object in the database that has changed
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::skillChanged(const str& objname)
{
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	if ( !gpm->hasObject(objname) )
		return;

	float value = gpm->getFloatValue(objname, "value");
	if ( objname == "CurrentPlayer.BonusHP" && value > 0.0f )
	{
		if ( gpm->hasFormula("BonusHP") )
		{
			GameplayFormulaData fd(this);
			float hp = gpm->calculate("BonusHP", fd);
			float maxhp = max_health + ( max_health * hp );
			setMaxHealth(maxhp);
		}
	}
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
void Player::equipItems( Event *ev )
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

void Player::usePlayer( Event * )
{
}


//-----------------------------------------------------
//
// Name:		addRosterTeammate1
// Class:		Player
//
// Description:	Sets the third teammate in the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::addRosterTeammate1( Event* ev )
{
}


//-----------------------------------------------------
//
// Name:		addRosterTeammate2
// Class:		Player
//
// Description:	Adds the second teammate from the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::addRosterTeammate2( Event* ev )
{
}


//-----------------------------------------------------
//
// Name:		addRosterTeammate3
// Class:		Player
//
// Description:	Adds the third teammate from the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::addRosterTeammate3( Event* ev )
{

}


//-----------------------------------------------------
//
// Name:		addRosterTeammate4
// Class:		Player
//
// Description:	Adds the fourth teammate from the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::addRosterTeammate4( Event* ev )
{

}


//-----------------------------------------------------
//
// Name:		removeRosterTeammate1
// Class:		Player
//
// Description:	Removes the first teammate from the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::removeRosterTeammate1( Event* ev )
{
}


//-----------------------------------------------------
//
// Name:		removeRosterTeammate2
// Class:		Player
//
// Description:	Removes the second teammate from the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::removeRosterTeammate2( Event* ev )
{
}


//-----------------------------------------------------
//
// Name:		removeRosterTeammate3
// Class:		Player
//
// Description:	Removes the third teammate from the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::removeRosterTeammate3( Event* ev )
{
}


//-----------------------------------------------------
//
// Name:		removeRosterTeammate4
// Class:		Player
//
// Description:	Removes the fourth teammate from the roster.
//
// Parameters:	ev
//
// Returns:		None
//-----------------------------------------------------
void Player::removeRosterTeammate4( Event* ev )
{
}


bool Player::isButtonDown( int button )
{
	if ( last_ucmd.buttons & button )
		return true;
	else
		return false;
}

void Player::notifyPlayerOfMultiplayerEvent( const char *eventName, const char *eventItemName, Player *eventPlayer )
{
	// Put stuff here :)
}

void Player::touchingLadder( Trigger *ladder, const Vector &normal, float top )
{
	// Make sure we are allowed to get on the ladder time wise

	if ( level.time < _nextLadderTime )
		return;

	// If we are near the top of the ladder and we have a groundentity don't get on the ladder

	if ( groundentity && origin.z > top - 48 )
		return;

	// Save off all necessary info

	_onLadder = true;
	_ladderNormal = normal;
	_ladderTop = top;
}

void Player::warp( Event *ev )
{
	setOrigin( ev->GetVector( 1 ) );
	NoLerpThisFrame();
	client->ps.pm_flags |= PMF_TIME_TELEPORT;
	CameraCut();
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

void Player::clearItemText( Event *ev )
{
	clearItemText();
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

void Player::setValidPlayerModel( Event *ev )
{
	_validPlayerModel = true;
}

void Player::setVoteText( const str &voteText )
{
	_voteText = voteText;
}

void Player::clearVoteText( void )
{
	_voteText = "";
}

void Player::incrementSecretsFound( void )
{
	_secretsFound++;

	// Update the cvar if we are greater

	if ( _secretsFound > g_secretCount->integer )
	{
		gi.cvar_set( "g_secretCount", va( "%d", _secretsFound ) );
	}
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

void Player::killAllDialog( Event *ev )
{
	killAllDialog();
}

void Player::killAllDialog()
{
	Actor *theActor;
	int i;

	for ( i = 1; i <= SleepList.NumObjects(); i++ )
		{
		theActor = (Actor*)SleepList.ObjectAt( i );
		theActor->StopDialog();
		}		

	for ( i = 1; i <= ActiveList.NumObjects(); i++ )
		{
		theActor = (Actor*)ActiveList.ObjectAt( i );
		theActor->StopDialog();
		}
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

void Player::setSkill( int skill )
{
	_skillLevel = skill;

	if ( _skillLevel < 0 )
		_skillLevel = 0;
	else if ( _skillLevel > 3 )
		_skillLevel = 3;


}

int Player::getSkill( void )
{
	return _skillLevel;
}

void Player::forceMoveType( Event *ev )
{
	str moveTypeName;

	moveTypeName = ev->GetString( 1 );

	if ( stricmp( moveTypeName, "secret" ) == 0 )
		_forcedMoveType = PM_SECRET_MOVE_MODE;
	else if ( stricmp( moveTypeName, "3rdPerson" ) == 0 )
		_forcedMoveType = PM_3RD_PERSON;
	else if ( stricmp( moveTypeName, "none" ) == 0 )
		_forcedMoveType = PM_NONE;
}

void Player::isPlayerOnGround( Event *ev )
{
	float onGround;

	if ( client->ps.walking ) 
		{
		onGround = 1.0f;
		}
	else
		{
		onGround = 0.0f;
		}


	ev->ReturnFloat( onGround );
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
void Player::setBranchDialogActor( const Actor* actor)
{
	if( _branchDialogActor != 0)
		_branchDialogActor->clearBranchDialog();

	_branchDialogActor = (Actor*)actor;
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
void Player::clearBranchDialogActor( void )
{
	if( _branchDialogActor != 0)
		_branchDialogActor->clearBranchDialog( );

	_branchDialogActor = 0;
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

bool Player::canRegenerate( void )
{
	if ( _powerup && !_powerup->canOwnerRegenerate() )
		return false;

	if ( _rune && !_rune->canOwnerRegenerate() )
		return false;

	return true;
}

void Player::modelChanged( void )
{
	if ( _powerup )
	{
		removePowerupEffect( _powerup );
		addPowerupEffect( _powerup );
	}

	if ( _rune )
	{
		removePowerupEffect( _rune );
		addPowerupEffect( _rune );
	}
}

void Player::setBackupModel( Event *ev )
{
	setBackupModel( ev->GetString( 1 ) );
}

void Player::setBackupModel( const str &modelName )
{
	gi.setviewmodel( edict, modelName );
}
