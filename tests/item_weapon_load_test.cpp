/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FMT-17: Unit tests for direct .dfscript loading of items.dfscript and
// weapons.dfscript (weapons + ammo sections), plus weapons.dat/items.dat
// conversion round-trip.

#include "game/common/sim/dfscript_tables.h"
#include "tools/migrate/game_def.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

static int g_checks = 0;
static int g_fails = 0;

static void Check( const char* what, bool cond )
{
	++g_checks;
	if ( !cond ) {
		++g_fails;
		std::printf( "FAIL: %s\n", what );
	}
}

int main()
{
	// 1. Round-trip realistic retail weapons.dat (including AMMO blocks, weaponclass vs weapontype,
	//    ammolowcount, firingsound, missilemodel, missilefuncname) -> .dfscript -> ParseWeaponsDfscript.
	{
		const std::string weaponsDat =
			"{\n"
			"  weapontype WP_BLASTER\n"
			"  weaponclass weapon_blaster\n"
			"  weaponmodel models/weapons2/blaster_r/blaster.glm\n"
			"  weaponIcon gfx/hud/w_icon_blaster\n"
			"  ammotype 2\n"
			"  ammolowcount 20\n"
			"  energypershot 2\n"
			"  firetime 350\n"
			"  range 8192\n"
			"  altenergypershot 3\n"
			"  altfiretime 150\n"
			"  altrange 8192\n"
			"  firingsound sound/weapons/blaster/fire.wav\n"
			"  selectsound sound/weapons/blaster/select.wav\n"
			"  missilemodel models/weapons2/blaster_r/bolt.md3\n"
			"  missilelight 120\n"
			"  missilelightcolor 1.0 0.25 0.0\n"
			"  missilefuncname blaster_func\n"
			"  muzzleeffect blaster/muzzle_flash\n"
			"}\n"
			"{\n"
			"  AMMO AMMO_BLASTER\n"
			"  AMMOMAX 300\n"
			"  ammoicon gfx/hud/ammo_blaster\n"
			"}\n"
			"{\n"
			"  AMMO AMMO_ROCKETS\n"
			"  AMMOMAX 10\n"
			"}\n";

		std::string dfText, err;
		Check( "ConvertWeaponsDatToDfscript succeeds",
			df3migrate::ConvertWeaponsDatToDfscript( weaponsDat, dfText, err ) );

		std::vector<df3::tables::WeaponRecord> weapons;
		std::vector<df3::tables::AmmoRecord> ammo;
		Check( "ParseWeaponsDfscript succeeds",
			df3::tables::ParseWeaponsDfscript( dfText.data(), dfText.size(), "weapons.dfscript", weapons, ammo, err ) );
		Check( "exactly 1 weapon parsed", weapons.size() == 1 );
		if ( weapons.size() == 1 ) {
			const auto& w = weapons[0];
			Check( "weapon slot is wp_blaster (not overwritten by weaponclass)", w.slot == "wp_blaster" );
			Check( "weapon classname preserved", w.classname == "weapon_blaster" );
			Check( "weapon ammo numeric 2 mapped to ammo_blaster", w.ammo == "ammo_blaster" );
			Check( "weapon ammo_low parsed from ammolowcount", w.hasAmmoLow && w.ammoLow == 20 );
			Check( "weapon fire_sound parsed from firingsound", w.fireSound == "sound/weapons/blaster/fire.wav" );
			Check( "weapon select_sound parsed from selectsound", w.selectSound == "sound/weapons/blaster/select.wav" );
			Check( "weapon missile_model parsed from missilemodel", w.missileModel == "models/weapons2/blaster_r/bolt.md3" );
			Check( "weapon func parsed from missilefuncname", w.func == "blaster_func" );
			Check( "weapon missile_light_color parsed",
				w.hasMissileLightColor &&
				std::fabs( w.missileLightColor[0] - 1.0f ) < 1e-4f &&
				std::fabs( w.missileLightColor[1] - 0.25f ) < 1e-4f &&
				std::fabs( w.missileLightColor[2] - 0.0f ) < 1e-4f );
		}
		Check( "2 ammo records parsed", ammo.size() == 2 );
		if ( ammo.size() == 2 ) {
			Check( "ammo[0] is ammo_blaster max 300", ammo[0].slot == "ammo_blaster" && ammo[0].hasMax && ammo[0].max == 300 );
			Check( "ammo[0] icon preserved", ammo[0].icon == "gfx/hud/ammo_blaster" );
			Check( "ammo[1] is ammo_rockets max 10", ammo[1].slot == "ammo_rockets" && ammo[1].hasMax && ammo[1].max == 10 );
		}
	}

	// 2. Round-trip items.dat -> .dfscript -> ParseItemsDfscript.
	{
		const std::string itemsDat =
			"{\n"
			"  itemname ITM_SABER_PICKUP\n"
			"  classname weapon_saber\n"
			"  worldmodel models/weapons2/saber/saber_w.dfo\n"
			"  icon gfx/hud/w_icon_lightsaber\n"
			"  count 50\n"
			"  type IT_WEAPON\n"
			"  tag WP_SABER\n"
			"  min -16 -16 -8\n"
			"  max 16 16 16\n"
			"}\n";

		std::string dfText, err;
		Check( "ConvertItemsDatToDfscript succeeds",
			df3migrate::ConvertItemsDatToDfscript( itemsDat, dfText, err ) );

		std::vector<df3::tables::ItemRecord> items;
		Check( "ParseItemsDfscript succeeds",
			df3::tables::ParseItemsDfscript( dfText.data(), dfText.size(), "items.dfscript", items, err ) );
		Check( "1 item parsed", items.size() == 1 );
		if ( items.size() == 1 ) {
			const auto& it = items[0];
			Check( "item slot", it.slot == "itm_saber_pickup" );
			Check( "item classname", it.classname == "weapon_saber" );
			Check( "item kind", it.kind == "it_weapon" );
			Check( "item tag", it.tag == "wp_saber" );
			Check( "item count", it.hasCount && it.count == 50 );
			Check( "item mins", it.hasMin && std::fabs( it.mins[2] - (-8.0f) ) < 1e-4f );
			Check( "item maxs", it.hasMax && std::fabs( it.maxs[0] - 16.0f ) < 1e-4f );
		}
	}

	// 3. Reject malformed / wrong-kind .dfscript loudly.
	{
		const std::string bad = "@version 1\n@kind music\nitems {}\n";
		std::vector<df3::tables::ItemRecord> items;
		std::string err;
		Check( "wrong kind rejected",
			!df3::tables::ParseItemsDfscript( bad.data(), bad.size(), "bad.dfscript", items, err ) );
	}

	std::printf( "item_weapon_load_test: %d check(s), %d failure(s)\n", g_checks, g_fails );
	return g_fails == 0 ? 0 : 1;
}
