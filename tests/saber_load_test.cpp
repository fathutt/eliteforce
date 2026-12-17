/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FMT-18: Unit tests for shared df3::saber::Catalog (.dfscript) and
// ConvertSabersToDfscript round-trip.

#include "core/saber_catalog.h"
#include "tools/migrate/game_def.h"

#include <cmath>
#include <cstdio>
#include <string>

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
	// 1. Multi-file load with per-blade overrides, no_blade, sith_sword, and first-one-wins duplicates.
	{
		const std::string sabA =
			"df3_staff\n{\n"
			"  name \"@DF3_STAFF\"\n"
			"  saberType SABER_STAFF\n"
			"  saberModel \"models/df3hilt/hilt.glm\"\n"
			"  customSkin \"models/df3hilt/alt.skin\"\n"
			"  numBlades 2\n"
			"  saberLength 30\n"
			"  saberLength2 50\n"
			"  saberRadius 4\n"
			"  saberRadius2 2.5\n"
			"  saberColor red\n"
			"  saberColor2 purple\n"
			"  brokenSaber1 single_1\n"
			"  brokenSaber2 single_2\n"
			"  singleBladeStyle medium\n"
			"  singleBladeThrowable 1\n"
			"  twoHanded 1\n"
			"  throwable 0\n"
			"  disarmable 0\n"
			"  maxChain 3\n"
			"  lockBonus 2\n"
			"  parryBonus 1\n"
			"  breakParryBonus 4\n"
			"  disarmBonus 5\n"
			"}\n"
			"df3_hidden\n{\n"
			"  name \"@DF3_HIDDEN\"\n"
			"  saberModel \"models/df3hilt/hilt.glm\"\n"
			"  noBlade 1\n"
			"}\n";

		const std::string sabB =
			"df3_staff\n{\n"
			"  saberModel \"models/should_not_win.glm\"\n"
			"  saberLength 99\n"
			"}\n"
			"sith_sword\n{\n"
			"  saberType SABER_SITH_SWORD\n"
			"  saberModel \"models/weapons2/sith_sword/sith_sword.glm\"\n"
			"}\n";

		std::string dfA, dfB, err;
		Check( "ConvertSabersToDfscript A", df3migrate::ConvertSabersToDfscript( sabA, dfA, err ) );
		Check( "ConvertSabersToDfscript B", df3migrate::ConvertSabersToDfscript( sabB, dfB, err ) );

		df3::saber::Catalog cat;
		Check( "Catalog Load A", cat.LoadFromText( dfA.data(), dfA.size(), "a.dfscript", err ) );
		Check( "Catalog Load B", cat.LoadFromText( dfB.data(), dfB.size(), "b.dfscript", err ) );
		Check( "3 unique sabers loaded", cat.Count() == 3 );

		const df3::saber::SaberDef* staff = cat.Find( "DF3_STAFF" );
		Check( "case-insensitive Find", staff != nullptr );
		if ( staff ) {
			Check( "first-one-wins model", staff->model == "models/df3hilt/hilt.glm" );
			Check( "custom_skin preserved", staff->customSkin == "models/df3hilt/alt.skin" );
			Check( "2 blades", staff->numBlades == 2 );
			Check( "blade 1 length 30", std::fabs( staff->bladeLength[0] - 30.0f ) < 1e-4f );
			Check( "blade 2 length 50", std::fabs( staff->bladeLength[1] - 50.0f ) < 1e-4f );
			Check( "blade 1 radius 4", std::fabs( staff->bladeRadius[0] - 4.0f ) < 1e-4f );
			Check( "blade 2 radius 2.5", std::fabs( staff->bladeRadius[1] - 2.5f ) < 1e-4f );
			Check( "blade 1 color red", staff->bladeColor[0] == "red" );
			Check( "blade 2 color purple", staff->bladeColor[1] == "purple" );
			Check( "broken_saber_1/2", staff->brokenSaber1 == "single_1" && staff->brokenSaber2 == "single_2" );
			Check( "single_blade_style", staff->singleBladeStyle == "medium" );
			Check( "single_blade_throwable", staff->hasSingleBladeThrowable && staff->singleBladeThrowable );
			Check( "two_handed/throwable/disarmable", staff->twoHanded && !staff->throwable && !staff->disarmable );
			Check( "bonuses", staff->maxChain == 3 && staff->lockBonus == 2 && staff->parryBonus == 1 &&
				staff->breakParryBonus == 4 && staff->disarmBonus == 5 );
		}

		const df3::saber::SaberDef* hidden = cat.Find( "df3_hidden" );
		Check( "df3_hidden found", hidden != nullptr );
		if ( hidden ) {
			Check( "no_blade hides blade 0 while keeping default length 40",
				!hidden->bladeShown[0] && std::fabs( hidden->bladeLength[0] - 40.0f ) < 1e-4f );
		}

		const df3::saber::SaberDef* sword = cat.Find( "sith_sword" );
		Check( "sith_sword type == 12 (SABER_SITH_SWORD)",
			sword != nullptr && df3::saber::ParseSaberTypeId( sword->type.c_str() ) == 12 );
	}

	// 2. Malformed .dfscript rejected.
	{
		df3::saber::Catalog cat;
		std::string err;
		const std::string bad = "not a dfscript\n";
		Check( "malformed rejected", !cat.LoadFromText( bad.data(), bad.size(), "bad.dfscript", err ) );
	}

	std::printf( "saber_load_test: %d check(s), %d failure(s)\n", g_checks, g_fails );
	return g_fails == 0 ? 0 : 1;
}
