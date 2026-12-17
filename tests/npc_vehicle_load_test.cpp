/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FMT-16 / FND-100: Unit tests for direct .dfscript loading of NPC templates,
// vehicles, and vehicle weapons via df3::tables::TemplateCatalog, plus team ID
// bounds safety.

#include "sim/dfscript_tables.h"

#include <cstdio>
#include <cstring>
#include <string>

static int g_checks = 0;
static int g_failures = 0;

static void Check( bool cond, const char* msg )
{
	++g_checks;
	if ( !cond ) {
		++g_failures;
		std::fprintf( stderr, "FAIL: %s\n", msg );
	}
}

static const std::string* FindProp( const df3::tables::TemplateEntry* entry, const char* key )
{
	if ( !entry ) return nullptr;
	for ( const auto& p : entry->props ) {
		if ( p.key == key ) return &p.value;
	}
	return nullptr;
}

static void TestNpcTemplates()
{
	const char* src =
		"@version 1\n"
		"@kind data\n\n"
		"templates {\n"
		"  %base_jedi {\n"
		"    player_team: team_player\n"
		"    fp_push: 3\n"
		"  }\n"
		"  Kyle {\n"
		"    @extend %base_jedi\n"
		"    model: kyle\n"
		"    skin: default\n"
		"    full_name: Katarn, Kyle\n"
		"    surf_off: head head_face\n"
		"    saber_2: single_4\n"
		"    yaw_speed: 120\n"
		"    health: 250\n"
		"  }\n"
		"}\n";

	df3::tables::TemplateCatalog cat;
	std::string err;
	Check( cat.LoadFromDfscript( src, std::strlen( src ), "kyle.dfscript", "templates", err ),
	       "load valid NPC template .dfscript" );
	Check( cat.Size() == 1, "base block %base_jedi skipped, 1 concrete NPC loaded" );

	const auto* e = cat.Find( "kyle" ); // case-insensitive lookup
	Check( e != nullptr, "case-insensitive lookup finds Kyle" );
	if ( e ) {
		const auto* model = FindProp( e, "playermodel" );
		Check( model && *model == "kyle", "model maps to playermodel" );
		const auto* skin = FindProp( e, "customskin" );
		Check( skin && *skin == "default", "skin maps to customskin" );
		const auto* team = FindProp( e, "playerteam" );
		Check( team && *team == "team_player", "@extend inherited player_team" );
		const auto* fp = FindProp( e, "fp_push" );
		Check( fp && *fp == "3", "fp_* preserves underscore for FPTable" );
		const auto* fn = FindProp( e, "fullname" );
		Check( fn && *fn == "Katarn, Kyle", "comma-separated full_name reconstructed" );
		const auto* surf = FindProp( e, "surfoff" );
		Check( surf && *surf == "head head_face", "space-separated surf_off preserved" );
		const auto* s2 = FindProp( e, "saber2" );
		Check( s2 && *s2 == "single_4", "saber_2 maps to saber2" );
		const auto* ys = FindProp( e, "yawspeed" );
		Check( ys && *ys == "120", "yaw_speed maps to yawspeed" );
	}
}

static void TestVehiclesAndWeapons()
{
	const char* vehSrc =
		"@version 1\n"
		"@kind data\n\n"
		"vehicles {\n"
		"  atst_drivable {\n"
		"    name: atst_drivable\n"
		"    type: VH_WALKER\n"
		"    model: atst\n"
		"    health: 800\n"
		"    deceleration: 10\n"
		"    weapon_1: atst_drivable_main\n"
		"    weapon_2: atst_drivable_side\n"
		"    hide_rider: yes\n"
		"    flammable: no\n"
		"    center_of_gravity: (0.0, 0.5, -0.25)\n"
		"  }\n"
		"}\n";

	df3::tables::TemplateCatalog vehCat;
	std::string err;
	Check( vehCat.LoadFromDfscript( vehSrc, std::strlen( vehSrc ), "atst.dfscript", "vehicles", err ),
	       "load valid vehicle .dfscript" );
	const auto* v = vehCat.Find( "ATST_DRIVABLE" );
	Check( v != nullptr, "vehicle case-insensitive find" );
	if ( v ) {
		const auto* armor = FindProp( v, "armor" );
		Check( armor && *armor == "800", "vehicle health maps to armor" );
		const auto* decel = FindProp( v, "decelidle" );
		Check( decel && *decel == "10", "vehicle deceleration maps to decelidle" );
		const auto* w1 = FindProp( v, "weap1" );
		Check( w1 && *w1 == "atst_drivable_main", "vehicle weapon_1 maps to weap1" );
		const auto* w2 = FindProp( v, "weap2" );
		Check( w2 && *w2 == "atst_drivable_side", "vehicle weapon_2 maps to weap2" );
		const auto* hr = FindProp( v, "hiderider" );
		Check( hr && *hr == "1", "yes normalizes to 1" );
		const auto* fl = FindProp( v, "flammable" );
		Check( fl && *fl == "0", "no normalizes to 0" );
		const auto* cog = FindProp( v, "centerofgravity" );
		Check( cog && *cog == "0.0 0.5 -0.25", "vector value space-joined for VF_VECTOR" );
	}

	const char* vwpSrc =
		"@version 1\n"
		"@kind data\n\n"
		"vehicle_weapons {\n"
		"  atst_drivable_main {\n"
		"    name: atst_drivable_main\n"
		"    is_projectile: true\n"
		"    has_gravity: false\n"
		"    ammo_per_shot: 1\n"
		"  }\n"
		"}\n";

	df3::tables::TemplateCatalog vwpCat;
	Check( vwpCat.LoadFromDfscript( vwpSrc, std::strlen( vwpSrc ), "atst_main.dfscript", "vehicle_weapons", err ),
	       "load valid vehicle_weapon .dfscript" );
	const auto* w = vwpCat.Find( "atst_drivable_main" );
	Check( w != nullptr, "vehicle weapon find" );
	if ( w ) {
		const auto* proj = FindProp( w, "projectile" );
		Check( proj && *proj == "1", "is_projectile true -> projectile 1" );
		const auto* grav = FindProp( w, "hasgravity" );
		Check( grav && *grav == "0", "has_gravity false -> hasgravity 0" );
	}
}

static void TestMalformedAndTeamBounds()
{
	df3::tables::TemplateCatalog cat;
	std::string err;

	const char* badKind = "@version 1\n@kind script\n";
	Check( !cat.LoadFromDfscript( badKind, std::strlen( badKind ), "bad.dfscript", "templates", err ),
	       "reject @kind script" );

	const char* badSyntax = "@version 1\n@kind data\ntemplates { broken { model: x \n";
	Check( !cat.LoadFromDfscript( badSyntax, std::strlen( badSyntax ), "bad2.dfscript", "templates", err ),
	       "reject unclosed brace" );

	// FND-100: Team ID bounds safety
	Check( !df3::tables::IsValidTeamId( -1, 4 ), "team -1 is invalid" );
	Check( !df3::tables::IsValidTeamId( 4, 4 ), "team == TEAM_NUM_TEAMS is invalid" );
	Check( df3::tables::IsValidTeamId( 0, 4 ), "TEAM_FREE (0) is valid" );
	Check( df3::tables::IsValidTeamId( 3, 4 ), "TEAM_NEUTRAL (3) is valid" );
	Check( df3::tables::SanitizeTeamId( -1, 4, 0 ) == 0, "unknown team (-1) clamps to TEAM_FREE" );
	Check( df3::tables::SanitizeTeamId( 2, 4, 0 ) == 2, "valid team preserved" );
}

int main()
{
	TestNpcTemplates();
	TestVehiclesAndWeapons();
	TestMalformedAndTeamBounds();
	std::printf( "npc_vehicle_load_test: %d checks, %d failures\n", g_checks, g_failures );
	return g_failures == 0 ? 0 : 1;
}
