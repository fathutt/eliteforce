/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_G_CAMPAIGN_STATE_H
#define DF3_G_CAMPAIGN_STATE_H

// ARC-87: Game-owned inter-level player transition state serialized via
// sg_export/sg_import into an opaque engine-held blob / PLTR autosave chunk.
// Replaces SV_Player_EndOfLevelSave() and the playersave/playerammo/playerinv/
// playerfplvl cvars.

#include "core/q_shared.h"
#include "core/rpg_rules.h"
#include "core/saved_game_helper.h"
#include "sim/weapons.h"
#include "sim/bg_public.h"

struct df3CampaignPlayerState_t
{
	int32_t		health;
	int32_t		armor;
	int32_t		weapons;
	int32_t		items;
	int32_t		weapon;
	int32_t		weaponstate;
	int32_t		batteryCharge;
	int32_t		batteryChargeSub;
	vec3_t		viewangles;

	int32_t		forcePowersKnown;
	int32_t		forcePower;
	int32_t		forcePowerMax;
	int64_t		forcePowerRegenRate;
	int32_t		forcePowerRegenAmount;

	char		saberName[MAX_SABERS][MAX_QPATH];
	int8_t		saberBladeActive[MAX_SABERS][MAX_BLADES];
	int32_t		saberBladeColor[MAX_SABERS][MAX_BLADES];
	int32_t		saberStylesKnown;
	int32_t		saberAnimLevel;
	int32_t		saberLockEnemy;
	int64_t		saberLockTime;

	int32_t		ammo[AMMO_MAX];
	int32_t		inventory[INV_MAX];
	int32_t		forcePowerLevel[NUM_FORCE_POWERS];
	df3RpgState_t rpg;

	void sg_export( df3::SavedGameHelper& saved_game ) const
	{
		saved_game.write<int32_t>( health );
		saved_game.write<int32_t>( armor );
		saved_game.write<int32_t>( weapons );
		saved_game.write<int32_t>( items );
		saved_game.write<int32_t>( weapon );
		saved_game.write<int32_t>( weaponstate );
		saved_game.write<int32_t>( batteryCharge );
		saved_game.write<int32_t>( batteryChargeSub );
		saved_game.write<float>( viewangles );

		saved_game.write<int32_t>( forcePowersKnown );
		saved_game.write<int32_t>( forcePower );
		saved_game.write<int32_t>( forcePowerMax );
		saved_game.write<int64_t>( forcePowerRegenRate );
		saved_game.write<int32_t>( forcePowerRegenAmount );

		saved_game.write<int8_t>( saberName );
		saved_game.write<int8_t>( saberBladeActive );
		saved_game.write<int32_t>( saberBladeColor );
		saved_game.write<int32_t>( saberStylesKnown );
		saved_game.write<int32_t>( saberAnimLevel );
		saved_game.write<int32_t>( saberLockEnemy );
		saved_game.write<int64_t>( saberLockTime );

		saved_game.write<int32_t>( ammo );
		saved_game.write<int32_t>( inventory );
		saved_game.write<int32_t>( forcePowerLevel );

		saved_game.write<uint32_t>( rpg.xpTotal );
		saved_game.write<uint16_t>( rpg.spAvail );
		saved_game.write<uint16_t>( rpg.spSpent );
		saved_game.write<uint64_t>( rpg.skillNodes );
		saved_game.write<uint8_t>( rpg.perkSlotsMax );
		saved_game.write<uint8_t>( rpg.ngFlags );
		saved_game.write<uint16_t>( rpg.equippedPerks );
		saved_game.write<uint16_t>( rpg.secretsAwarded );
		saved_game.write<uint8_t>( rpg.workbenchUnlocked );
		saved_game.write<uint8_t>( rpg.midpointReached );
	}

	void sg_import( df3::SavedGameHelper& saved_game )
	{
		saved_game.read<int32_t>( health );
		saved_game.read<int32_t>( armor );
		saved_game.read<int32_t>( weapons );
		saved_game.read<int32_t>( items );
		saved_game.read<int32_t>( weapon );
		saved_game.read<int32_t>( weaponstate );
		saved_game.read<int32_t>( batteryCharge );
		saved_game.read<int32_t>( batteryChargeSub );
		saved_game.read<float>( viewangles );

		saved_game.read<int32_t>( forcePowersKnown );
		saved_game.read<int32_t>( forcePower );
		saved_game.read<int32_t>( forcePowerMax );
		saved_game.read<int64_t>( forcePowerRegenRate );
		saved_game.read<int32_t>( forcePowerRegenAmount );

		saved_game.read<int8_t>( saberName );
		saved_game.read<int8_t>( saberBladeActive );
		saved_game.read<int32_t>( saberBladeColor );
		saved_game.read<int32_t>( saberStylesKnown );
		saved_game.read<int32_t>( saberAnimLevel );
		saved_game.read<int32_t>( saberLockEnemy );
		saved_game.read<int64_t>( saberLockTime );

		saved_game.read<int32_t>( ammo );
		saved_game.read<int32_t>( inventory );
		saved_game.read<int32_t>( forcePowerLevel );

		saved_game.read<uint32_t>( rpg.xpTotal );
		saved_game.read<uint16_t>( rpg.spAvail );
		saved_game.read<uint16_t>( rpg.spSpent );
		saved_game.read<uint64_t>( rpg.skillNodes );
		saved_game.read<uint8_t>( rpg.perkSlotsMax );
		saved_game.read<uint8_t>( rpg.ngFlags );
		saved_game.read<uint16_t>( rpg.equippedPerks );
		saved_game.read<uint16_t>( rpg.secretsAwarded );
		saved_game.read<uint8_t>( rpg.workbenchUnlocked );
		saved_game.read<uint8_t>( rpg.midpointReached );
	}
};

extern void G_CapturePlayerTransition( void );
extern bool G_LoadPlayerTransition( df3CampaignPlayerState_t& out );

#endif // DF3_G_CAMPAIGN_STATE_H
