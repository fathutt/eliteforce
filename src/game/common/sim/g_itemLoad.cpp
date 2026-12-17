/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 Engine contributors

This file is part of the DF3 Engine source code.

DF3 Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// g_itemLoad.cpp
// FMT-17: reads items.dfscript directly into bg_itemlist[] via dfscript::Parse.

#include "sim/g_local.h"
#include "sim/g_items.h"
#include "sim/dfscript_tables.h"

#define PICKUPSOUND "sound/weapons/w_pkup.wav"

extern gitem_t bg_itemlist[];

void IT_ResetItemParms( void ) {
	memset( bg_itemlist, 0, (ITM_NUM_ITEMS + 1) * sizeof( gitem_t ) );
}

namespace {

struct NamedInt {
	const char *name;
	int value;
};

// Note: tools/verify/make_item_tables.py scans "ITM_*" literals in this file.
const NamedInt kItemSlotNames[] = {
	{ "ITM_NONE",                    ITM_NONE },
	{ "ITM_STUN_BATON_PICKUP",       ITM_STUN_BATON_PICKUP },
	{ "ITM_SABER_PICKUP",            ITM_SABER_PICKUP },
	{ "ITM_BRYAR_PISTOL_PICKUP",     ITM_BRYAR_PISTOL_PICKUP },
	{ "ITM_BLASTER_PICKUP",          ITM_BLASTER_PICKUP },
	{ "ITM_DISRUPTOR_PICKUP",        ITM_DISRUPTOR_PICKUP },
	{ "ITM_BOWCASTER_PICKUP",        ITM_BOWCASTER_PICKUP },
	{ "ITM_REPEATER_PICKUP",         ITM_REPEATER_PICKUP },
	{ "ITM_DEMP2_PICKUP",            ITM_DEMP2_PICKUP },
	{ "ITM_FLECHETTE_PICKUP",        ITM_FLECHETTE_PICKUP },
	{ "ITM_ROCKET_LAUNCHER_PICKUP",  ITM_ROCKET_LAUNCHER_PICKUP },
	{ "ITM_THERMAL_DET_PICKUP",      ITM_THERMAL_DET_PICKUP },
	{ "ITM_TRIP_MINE_PICKUP",        ITM_TRIP_MINE_PICKUP },
	{ "ITM_DET_PACK_PICKUP",         ITM_DET_PACK_PICKUP },
	{ "ITM_BOT_LASER_PICKUP",        ITM_BOT_LASER_PICKUP },
	{ "ITM_EMPLACED_GUN_PICKUP",     ITM_EMPLACED_GUN_PICKUP },
	{ "ITM_TURRET_PICKUP",           ITM_TURRET_PICKUP },
	{ "ITM_MELEE",                   ITM_MELEE },
	{ "ITM_ATST_MAIN_PICKUP",        ITM_ATST_MAIN_PICKUP },
	{ "ITM_ATST_SIDE_PICKUP",        ITM_ATST_SIDE_PICKUP },
	{ "ITM_TIE_FIGHTER_PICKUP",      ITM_TIE_FIGHTER_PICKUP },
	{ "ITM_RAPID_FIRE_CONC_PICKUP",  ITM_RAPID_FIRE_CONC_PICKUP },
	{ "ITM_JAWA_PICKUP",             ITM_JAWA_PICKUP },
	{ "ITM_TUSKEN_RIFLE_PICKUP",     ITM_TUSKEN_RIFLE_PICKUP },
	{ "ITM_TUSKEN_STAFF_PICKUP",     ITM_TUSKEN_STAFF_PICKUP },
	{ "ITM_SCEPTER_PICKUP",          ITM_SCEPTER_PICKUP },
	{ "ITM_NOGHRI_STICK_PICKUP",     ITM_NOGHRI_STICK_PICKUP },
	{ "ITM_AMMO_FORCE_PICKUP",       ITM_AMMO_FORCE_PICKUP },
	{ "ITM_AMMO_BLASTER_PICKUP",     ITM_AMMO_BLASTER_PICKUP },
	{ "ITM_AMMO_POWERCELL_PICKUP",   ITM_AMMO_POWERCELL_PICKUP },
	{ "ITM_AMMO_METAL_BOLTS_PICKUP", ITM_AMMO_METAL_BOLTS_PICKUP },
	{ "ITM_AMMO_ROCKETS_PICKUP",     ITM_AMMO_ROCKETS_PICKUP },
	{ "ITM_AMMO_EMPLACED_PICKUP",    ITM_AMMO_EMPLACED_PICKUP },
	{ "ITM_AMMO_THERMAL_PICKUP",     ITM_AMMO_THERMAL_PICKUP },
	{ "ITM_AMMO_TRIPMINE_PICKUP",    ITM_AMMO_TRIPMINE_PICKUP },
	{ "ITM_AMMO_DETPACK_PICKUP",     ITM_AMMO_DETPACK_PICKUP },
	{ "ITM_FORCE_HEAL_PICKUP",       ITM_FORCE_HEAL_PICKUP },
	{ "ITM_FORCE_LEVITATION_PICKUP", ITM_FORCE_LEVITATION_PICKUP },
	{ "ITM_FORCE_SPEED_PICKUP",      ITM_FORCE_SPEED_PICKUP },
	{ "ITM_FORCE_PUSH_PICKUP",       ITM_FORCE_PUSH_PICKUP },
	{ "ITM_FORCE_PULL_PICKUP",       ITM_FORCE_PULL_PICKUP },
	{ "ITM_FORCE_TELEPATHY_PICKUP",  ITM_FORCE_TELEPATHY_PICKUP },
	{ "ITM_FORCE_GRIP_PICKUP",       ITM_FORCE_GRIP_PICKUP },
	{ "ITM_FORCE_LIGHTNING_PICKUP",  ITM_FORCE_LIGHTNING_PICKUP },
	{ "ITM_FORCE_SABERTHROW_PICKUP", ITM_FORCE_SABERTHROW_PICKUP },
	{ "ITM_BATTERY_PICKUP",          ITM_BATTERY_PICKUP },
	{ "ITM_SEEKER_PICKUP",           ITM_SEEKER_PICKUP },
	{ "ITM_SHIELD_PICKUP",           ITM_SHIELD_PICKUP },
	{ "ITM_BACTA_PICKUP",            ITM_BACTA_PICKUP },
	{ "ITM_DATAPAD_PICKUP",          ITM_DATAPAD_PICKUP },
	{ "ITM_BINOCULARS_PICKUP",       ITM_BINOCULARS_PICKUP },
	{ "ITM_SENTRY_GUN_PICKUP",       ITM_SENTRY_GUN_PICKUP },
	{ "ITM_LA_GOGGLES_PICKUP",       ITM_LA_GOGGLES_PICKUP },
	{ "ITM_BLASTER_PISTOL_PICKUP",   ITM_BLASTER_PISTOL_PICKUP },
	{ "ITM_CONCUSSION_RIFLE_PICKUP", ITM_CONCUSSION_RIFLE_PICKUP },
	{ "ITM_MEDPAK_PICKUP",           ITM_MEDPAK_PICKUP },
	{ "ITM_SHIELD_SM_PICKUP",        ITM_SHIELD_SM_PICKUP },
	{ "ITM_SHIELD_LRG_PICKUP",       ITM_SHIELD_LRG_PICKUP },
	{ "ITM_GOODIE_KEY_PICKUP",       ITM_GOODIE_KEY_PICKUP },
	{ "ITM_SECURITY_KEY_PICKUP",     ITM_SECURITY_KEY_PICKUP },
};

const NamedInt kItemTagNames[] = {
	{ "WP_NONE",                WP_NONE },
	{ "WP_STUN_BATON",          WP_STUN_BATON },
	{ "WP_SABER",               WP_SABER },
	{ "WP_BRYAR_PISTOL",        WP_BRYAR_PISTOL },
	{ "WP_BLASTER",             WP_BLASTER },
	{ "WP_DISRUPTOR",           WP_DISRUPTOR },
	{ "WP_BOWCASTER",           WP_BOWCASTER },
	{ "WP_REPEATER",            WP_REPEATER },
	{ "WP_DEMP2",               WP_DEMP2 },
	{ "WP_FLECHETTE",           WP_FLECHETTE },
	{ "WP_ROCKET_LAUNCHER",     WP_ROCKET_LAUNCHER },
	{ "WP_THERMAL",             WP_THERMAL },
	{ "WP_TRIP_MINE",           WP_TRIP_MINE },
	{ "WP_DET_PACK",            WP_DET_PACK },
	{ "WP_CONCUSSION",          WP_CONCUSSION },
	{ "WP_BOT_LASER",           WP_BOT_LASER },
	{ "WP_EMPLACED_GUN",        WP_EMPLACED_GUN },
	{ "WP_MELEE",               WP_MELEE },
	{ "WP_TURRET",              WP_TURRET },
	{ "WP_ATST_MAIN",           WP_ATST_MAIN },
	{ "WP_ATST_SIDE",           WP_ATST_SIDE },
	{ "WP_TIE_FIGHTER",         WP_TIE_FIGHTER },
	{ "WP_RAPID_FIRE_CONC",     WP_RAPID_FIRE_CONC },
	{ "WP_JAWA",                WP_JAWA },
	{ "WP_TUSKEN_RIFLE",        WP_TUSKEN_RIFLE },
	{ "WP_TUSKEN_STAFF",        WP_TUSKEN_STAFF },
	{ "WP_SCEPTER",             WP_SCEPTER },
	{ "WP_NOGHRI_STICK",        WP_NOGHRI_STICK },
	{ "WP_BLASTER_PISTOL",      WP_BLASTER_PISTOL },
	{ "AMMO_FORCE",             AMMO_FORCE },
	{ "AMMO_BLASTER",           AMMO_BLASTER },
	{ "AMMO_POWERCELL",         AMMO_POWERCELL },
	{ "AMMO_METAL_BOLTS",       AMMO_METAL_BOLTS },
	{ "AMMO_ROCKETS",           AMMO_ROCKETS },
	{ "AMMO_EMPLACED",          AMMO_EMPLACED },
	{ "AMMO_THERMAL",           AMMO_THERMAL },
	{ "AMMO_TRIPMINE",          AMMO_TRIPMINE },
	{ "AMMO_DETPACK",           AMMO_DETPACK },
	{ "FP_HEAL",                FP_HEAL },
	{ "FP_LEVITATION",          FP_LEVITATION },
	{ "FP_SPEED",               FP_SPEED },
	{ "FP_PUSH",                FP_PUSH },
	{ "FP_PULL",                FP_PULL },
	{ "FP_TELEPATHY",           FP_TELEPATHY },
	{ "FP_GRIP",                FP_GRIP },
	{ "FP_LIGHTNING",           FP_LIGHTNING },
	{ "FP_SABERTHROW",          FP_SABERTHROW },
	{ "ITM_BATTERY_PICKUP",     ITM_BATTERY_PICKUP },
	{ "INV_SEEKER",             INV_SEEKER },
	{ "ITM_SHIELD_PICKUP",      ITM_SHIELD_PICKUP },
	{ "INV_BACTA_CANISTER",     INV_BACTA_CANISTER },
	{ "ITM_DATAPAD_PICKUP",     ITM_DATAPAD_PICKUP },
	{ "INV_ELECTROBINOCULARS",  INV_ELECTROBINOCULARS },
	{ "INV_SENTRY",             INV_SENTRY },
	{ "INV_LIGHTAMP_GOGGLES",   INV_LIGHTAMP_GOGGLES },
	{ "INV_GOODIE_KEY",         INV_GOODIE_KEY },
	{ "INV_SECURITY_KEY",       INV_SECURITY_KEY },
	{ "ITM_MEDPAK_PICKUP",      ITM_MEDPAK_PICKUP },
	{ "ITM_SHIELD_SM_PICKUP",   ITM_SHIELD_SM_PICKUP },
	{ "ITM_SHIELD_LRG_PICKUP",  ITM_SHIELD_LRG_PICKUP },
};

const NamedInt kItemKindNames[] = {
	{ "IT_BAD",      IT_BAD },
	{ "IT_WEAPON",   IT_WEAPON },
	{ "IT_AMMO",     IT_AMMO },
	{ "IT_ARMOR",    IT_ARMOR },
	{ "IT_HEALTH",   IT_HEALTH },
	{ "IT_HOLDABLE", IT_HOLDABLE },
	{ "IT_BATTERY",  IT_BATTERY },
	{ "IT_HOLOCRON", IT_HOLOCRON },
};

template <size_t N>
bool LookupNamedInt( const NamedInt (&table)[N], const char *name, int &out )
{
	for ( size_t i = 0; i < N; ++i ) {
		if ( !Q_stricmp( name, table[i].name ) ) {
			out = table[i].value;
			return true;
		}
	}
	return false;
}

void IT_SetDefaults( int slot )
{
	bg_itemlist[slot].mins[0] = -16;
	bg_itemlist[slot].mins[1] = -16;
	bg_itemlist[slot].mins[2] = -2;
	bg_itemlist[slot].maxs[0] = 16;
	bg_itemlist[slot].maxs[1] = 16;
	bg_itemlist[slot].maxs[2] = 16;
	bg_itemlist[slot].pickup_sound = PICKUPSOUND;
	bg_itemlist[slot].precaches = nullptr;
	bg_itemlist[slot].sounds = nullptr;
}

} // namespace

void IT_LoadItemParms( void )
{
	char *buffer = nullptr;
	const int len = gi.FS_ReadFile( "items.dfscript", (void **)&buffer );
	if ( len <= 0 || !buffer ) {
		Com_Error( ERR_FATAL,
			"items.dfscript is missing.\n"
			"It is the DF3 item table - every pickup's classname, model, icon and name -\n"
			"and the game has no compiled-in copy of it." );
	}

	std::vector<df3::tables::ItemRecord> records;
	std::string err;
	const bool ok = df3::tables::ParseItemsDfscript( buffer, (size_t)len, "items.dfscript", records, err );
	gi.FS_FreeFile( buffer );
	if ( !ok ) {
		Com_Error( ERR_FATAL, "Invalid items.dfscript: %s", err.c_str() );
	}

	for ( const df3::tables::ItemRecord &rec : records ) {
		int slot = 0;
		if ( !LookupNamedInt( kItemSlotNames, rec.slot.c_str(), slot ) ) {
			gi.Printf( S_COLOR_YELLOW "WARNING: bad item slot in items.dfscript '%s'\n", rec.slot.c_str() );
			continue;
		}
		IT_SetDefaults( slot );
		if ( !rec.classname.empty() ) {
			bg_itemlist[slot].classname = G_NewString( rec.classname.c_str() );
		}
		if ( !rec.worldModel.empty() ) {
			bg_itemlist[slot].world_model = G_NewString( rec.worldModel.c_str() );
		}
		if ( !rec.icon.empty() ) {
			bg_itemlist[slot].icon = G_NewString( rec.icon.c_str() );
		}
		if ( !rec.pickupSound.empty() ) {
			bg_itemlist[slot].pickup_sound = G_NewString( rec.pickupSound.c_str() );
		}
		if ( !rec.kind.empty() ) {
			int kind = IT_BAD;
			if ( !LookupNamedInt( kItemKindNames, rec.kind.c_str(), kind ) ) {
				gi.Printf( S_COLOR_YELLOW "WARNING: bad item kind in items.dfscript '%s'\n", rec.kind.c_str() );
			}
			bg_itemlist[slot].giType = (itemType_t)kind;
		}
		if ( !rec.tag.empty() ) {
			int tag = WP_BLASTER_PISTOL;
			if ( !LookupNamedInt( kItemTagNames, rec.tag.c_str(), tag ) ) {
				gi.Printf( S_COLOR_YELLOW "WARNING: bad item tag in items.dfscript '%s'\n", rec.tag.c_str() );
			}
			bg_itemlist[slot].giTag = tag;
		}
		if ( rec.hasCount ) {
			if ( rec.count < 0 || rec.count > 1000 ) {
				gi.Printf( S_COLOR_YELLOW "WARNING: bad count in items.dfscript '%d'\n", rec.count );
			} else {
				bg_itemlist[slot].quantity = rec.count;
			}
		}
		if ( rec.hasMin ) {
			bg_itemlist[slot].mins[0] = rec.mins[0];
			bg_itemlist[slot].mins[1] = rec.mins[1];
			bg_itemlist[slot].mins[2] = rec.mins[2];
		}
		if ( rec.hasMax ) {
			bg_itemlist[slot].maxs[0] = rec.maxs[0];
			bg_itemlist[slot].maxs[1] = rec.maxs[1];
			bg_itemlist[slot].maxs[2] = rec.maxs[2];
		}
	}
}
