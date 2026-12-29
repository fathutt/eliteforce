/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for src/core/dfscript.{h,cpp} and src/core/game_desc.{h,cpp}
// (FMT-14, ARC-89, AST-02).

#include "../src/core/campaign.h"
#include "../src/core/dfscript.h"
#include "../src/core/game_desc.h"

#include <stdio.h>
#include <string.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace
{

int g_checks = 0;
int g_failures = 0;

#define CHECK( cond )                                                                                                  \
	do {                                                                                                               \
		++g_checks;                                                                                                    \
		if ( !( cond ) ) {                                                                                             \
			fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond );                                          \
			++g_failures;                                                                                              \
		}                                                                                                              \
	} while ( 0 )

bool Has( const std::string& hay, const char* needle )
{
	return hay.find( needle ) != std::string::npos;
}

dfscript::ReadFn MapReader( const std::map<std::string, std::string>& files )
{
	return [&files]( const std::string& path, std::string& out, std::string& err ) -> bool {
		auto it = files.find( path );
		if ( it == files.end() ) {
			err = "not found: " + path;
			return false;
		}
		out = it->second;
		return true;
	};
}

dfscript::ReadFn DirReader( const std::filesystem::path& baseDir )
{
	return [baseDir]( const std::string& relPath, std::string& out, std::string& err ) -> bool {
		std::filesystem::path p = baseDir / relPath;
		std::ifstream f( p, std::ios::binary );
		if ( !f ) {
			err = "cannot open: " + p.string();
			return false;
		}
		std::ostringstream ss;
		ss << f.rdbuf();
		out = ss.str();
		return true;
	};
}

void TestDfscriptGrammar()
{
	// 1. Header validation: missing @version or @kind, wrong version/kind.
	{
		std::map<std::string, std::string> files = {
			{"bad1.dfscript", "game { id: 0 }\n"},
			{"bad2.dfscript", "@version 2\n@kind data\ngame { id: 0 }\n"},
			{"bad3.dfscript", "@version 1\n@kind script\ngame { id: 0 }\n"},
			{"bad4.dfscript", "@version 1\n@kind data\ngame { id 0 }\n"},
		};
		dfscript::Doc doc;
		std::string err;
		CHECK( !dfscript::Load( {"bad1.dfscript"}, MapReader( files ), doc, err ) && Has( err, "@version" ) );
		CHECK( !dfscript::Load( {"bad2.dfscript"}, MapReader( files ), doc, err ) && Has( err, "version 1" ) );
		CHECK( !dfscript::Load( {"bad3.dfscript"}, MapReader( files ), doc, err ) && Has( err, "@kind script" ) );
		CHECK( !dfscript::Load( {"bad4.dfscript"}, MapReader( files ), doc, err ) && Has( err, ":" ) );
	}

	// 2. @include, @extend, %base inheritance, vectors, bools, difficulty Pick().
	{
		std::map<std::string, std::string> files = {
			{"game.dfscript",
			 "@version 1\n"
			 "@kind data\n"
			 "@include sub.dfscript\n"
			 "game {\n"
			 "  id: 0\n"
			 "  dir: test\n"
			 "  title: Test Game\n"
			 "  difficulty: easy, normal, hard\n"
			 "}\n"},
			{"sub.dfscript",
			 "@version 1\n"
			 "@kind data\n"
			 "weapons {\n"
			 "  %base_rifle {\n"
			 "    ammo: AMMO_BLASTER\n"
			 "    fire_time: 200\n"
			 "    missile_light_color: (0.2, 0.5, 1.0)\n"
			 "  }\n"
			 "  e11 {\n"
			 "    @extend %base_rifle\n"
			 "    slot: WP_BLASTER\n"
			 "    damage { easy: 10\n normal: 20\n hard: 30 }\n"
			 "  }\n"
			 "}\n"},
		};
		dfscript::Doc doc;
		std::string err;
		CHECK( dfscript::Load( {"game.dfscript"}, MapReader( files ), doc, err ) );
		const dfscript::Node* weapons = doc.Section( "weapons" );
		CHECK( weapons != nullptr );
		const dfscript::Node* e11 = weapons ? weapons->Kid( "e11" ) : nullptr;
		CHECK( e11 != nullptr );
		CHECK( e11 && e11->Kid( "ammo" ) != nullptr );
		CHECK( e11 && e11->Kid( "fire_time" ) != nullptr );

		double rgb[3] = {};
		CHECK( e11 && e11->Kid( "missile_light_color" ) &&
			   dfscript::Vector3( *e11->Kid( "missile_light_color" ), rgb, err ) &&
			   rgb[0] > 0.19 && rgb[0] < 0.21 && rgb[2] > 0.99 && rgb[2] < 1.01 );

		std::vector<std::string> diffs;
		CHECK( dfscript::Difficulties( doc, diffs, err ) && diffs.size() == 3 );
		const dfscript::Node* dmg = e11 ? e11->Kid( "damage" ) : nullptr;
		int val = 0;
		const dfscript::Node* p0 = dmg ? dfscript::Pick( *dmg, diffs, 0, err ) : nullptr;
		CHECK( p0 && dfscript::Int( *p0, val, err ) && val == 10 );
		const dfscript::Node* p2 = dmg ? dfscript::Pick( *dmg, diffs, 2, err ) : nullptr;
		CHECK( p2 && dfscript::Int( *p2, val, err ) && val == 30 );
	}

	// 3. Include cycle refused.
	{
		std::map<std::string, std::string> files = {
			{"a.dfscript", "@version 1\n@kind data\n@include b.dfscript\n"},
			{"b.dfscript", "@version 1\n@kind data\n@include a.dfscript\n"},
		};
		dfscript::Doc doc;
		std::string err;
		CHECK( !dfscript::Load( {"a.dfscript"}, MapReader( files ), doc, err ) && Has( err, "already loaded" ) );
	}

	// 4. @extend cycle refused.
	{
		std::map<std::string, std::string> files = {
			{"loop.dfscript",
			 "@version 1\n@kind data\n"
			 "weapons {\n"
			 "  %a { @extend %b }\n"
			 "  %b { @extend %a }\n"
			 "}\n"},
		};
		dfscript::Doc doc;
		std::string err;
		CHECK( !dfscript::Load( {"loop.dfscript"}, MapReader( files ), doc, err ) && Has( err, "cycle" ) );
	}
}

void TestGameDescStrictAst02()
{
	const std::string validBase =
		"@version 1\n"
		"@kind data\n"
		"game {\n"
		"  id: 0\n"
		"  dir: sample\n"
		"  title: Sample Game\n"
		"  difficulty: easy, normal, hard\n"
		"  death_music: death_music\n"
		"  default_map: map01\n"
		"}\n";

	// 1. Valid minimal game description loads cleanly.
	{
		std::map<std::string, std::string> files = {{"game.dfscript", validBase}};
		df3GameDesc_t desc;
		std::string err;
		CHECK( DF3_GameDesc_LoadFromReader( "game.dfscript", MapReader( files ), desc, err ) );
		CHECK( desc.loaded && desc.id == 0 && strcmp( desc.dir, "sample" ) == 0 );
		CHECK( strcmp( desc.title, "Sample Game" ) == 0 );
		CHECK( strcmp( desc.deathMusic, "death_music" ) == 0 );
		CHECK( strcmp( desc.defaultMap, "map01" ) == 0 );
		CHECK( desc.difficultyCount == 3 && strcmp( desc.difficulties[2], "hard" ) == 0 );
	}

	// 2. AST-02 refusal: unknown key in `game`.
	{
		std::string bad = validBase;
		bad.insert( bad.rfind( '}' ), "  surprise_key: 123\n" );
		std::map<std::string, std::string> files = {{"game.dfscript", bad}};
		df3GameDesc_t desc;
		std::string err;
		CHECK( !DF3_GameDesc_LoadFromReader( "game.dfscript", MapReader( files ), desc, err ) &&
			   Has( err, "surprise_key" ) );
	}

	// 3. AST-02 refusal: unknown top-level section.
	{
		std::string bad = validBase + "\nbogus_section { foo { bar: 1 } }\n";
		std::map<std::string, std::string> files = {{"game.dfscript", bad}};
		df3GameDesc_t desc;
		std::string err;
		CHECK( !DF3_GameDesc_LoadFromReader( "game.dfscript", MapReader( files ), desc, err ) &&
			   Has( err, "bogus_section" ) );
	}

	// 4. AST-02 refusal: 4 difficulties instead of DF3's 3.
	{
		std::string bad =
			"@version 1\n@kind data\n"
			"game {\n"
			"  id: 0\n"
			"  dir: sample\n"
			"  title: Sample\n"
			"  difficulty: padawan, jedi, knight, master\n"
			"}\n";
		std::map<std::string, std::string> files = {{"game.dfscript", bad}};
		df3GameDesc_t desc;
		std::string err;
		CHECK( !DF3_GameDesc_LoadFromReader( "game.dfscript", MapReader( files ), desc, err ) &&
			   Has( err, "3 difficulties" ) );
	}

	// 5. AST-02 refusal: missing required key (`damage`) on a non-base weapon.
	{
		std::string bad = validBase +
			"\nweapons {\n"
			"  blaster {\n"
			"    slot: WP_BLASTER\n"
			"    ammo: AMMO_BLASTER\n"
			"    fire_time: 200\n"
			"  }\n"
			"}\n";
		std::map<std::string, std::string> files = {{"game.dfscript", bad}};
		df3GameDesc_t desc;
		std::string err;
		CHECK( !DF3_GameDesc_LoadFromReader( "game.dfscript", MapReader( files ), desc, err ) &&
			   Has( err, "damage" ) );
	}

	// 6. AST-02 refusal: legacy vehicles / vehicle_weapons sections are rejected (REF-08).
	{
		std::string badVeh = validBase +
			"\nvehicles {\n"
			"  swoop {\n"
			"    type: VH_SPEEDER\n"
			"    model: swoop\n"
			"    speed_max: 900\n"
			"  }\n"
			"}\n";
		std::map<std::string, std::string> files = {{"game.dfscript", badVeh}};
		df3GameDesc_t desc;
		std::string err;
		CHECK( !DF3_GameDesc_LoadFromReader( "game.dfscript", MapReader( files ), desc, err ) &&
			   Has( err, "vehicles" ) );

		std::string badVW = validBase +
			"\nvehicle_weapons {\n"
			"  laser {\n"
			"    name: laser\n"
			"    damage: 25\n"
			"    speed: 2000\n"
			"  }\n"
			"}\n";
		files["game.dfscript"] = badVW;
		CHECK( !DF3_GameDesc_LoadFromReader( "game.dfscript", MapReader( files ), desc, err ) &&
			   Has( err, "vehicle_weapons" ) );
	}

	// 7. Full multi-section load with %base + @extend + difficulty blocks + force + sabers + templates.
	{
		std::string full = validBase +
			"\nitems {\n"
			"  bacta {\n"
			"    classname: item_medpak_instant\n"
			"    kind: IT_HEALTH\n"
			"    tag: INV_BACTA_CANISTER\n"
			"    count { easy: 50\n normal: 35\n hard: 25 }\n"
			"    min: (-16, -16, -2)\n"
			"    max: (16, 16, 16)\n"
			"  }\n"
			"}\n"
			"force {\n"
			"  push {\n"
			"    slot: FP_PUSH\n"
			"    side: neutral\n"
			"    cost { easy: 15\n normal: 20\n hard: 25 }\n"
			"  }\n"
			"}\n"
			"sabers {\n"
			"  kyle {\n"
			"    model: models/weapons2/saber/saber_w.glm\n"
			"    blades: 1\n"
			"    blade_length: 40\n"
			"    throwable: yes\n"
			"    two_handed: no\n"
			"  }\n"
			"}\n"
			"templates {\n"
			"  %base_trooper {\n"
			"    class: CLASS_STORMTROOPER\n"
			"    weapon: WP_BLASTER\n"
			"  }\n"
			"  stormtrooper {\n"
			"    @extend %base_trooper\n"
			"    model: stormtrooper\n"
			"    health { easy: 30\n normal: 45\n hard: 60 }\n"
			"  }\n"
			"}\n";
		std::map<std::string, std::string> files = {{"game.dfscript", full}};
		df3GameDesc_t desc;
		std::string err;
		CHECK( DF3_GameDesc_LoadFromReader( "game.dfscript", MapReader( files ), desc, err ) );
		CHECK( desc.counts.items == 1 && desc.counts.force == 1 &&
			   desc.counts.sabers == 1 && desc.counts.templates == 1 );
	}
}

void TestRepoGameFiles( const std::filesystem::path& gamesDir )
{
	// Load games/ef1/game.dfscript.
	{
		df3GameDesc_t ef1;
		std::string err;
		const bool ok = DF3_GameDesc_LoadFromReader( "game.dfscript", DirReader( gamesDir / "ef1" ), ef1, err );
		if ( !ok ) {
			fprintf( stderr, "ef1 load err: %s\n", err.c_str() );
		}
		CHECK( ok );
		CHECK( ef1.id == 0 && strcmp( ef1.dir, "ef1" ) == 0 );
		CHECK( strcmp( ef1.title, "Season 1: USS Voyager" ) == 0 );
		CHECK( strcmp( ef1.defaultMap, "s01e01_borg_prologue" ) == 0 );
		CHECK( strcmp( ef1.defaultName, "Munro" ) == 0 );
		CHECK( ef1.difficultyCount == 3 );
		CHECK( ef1.openingMovieCount == 2 && strcmp( ef1.openingMovies[0], "eflogo" ) == 0 &&
			   strcmp( ef1.openingMovies[1], "intro" ) == 0 );
		CHECK( DF3_FindMovieDesc( &ef1, "video/eflogo" ) != nullptr );
		CHECK( DF3_FindMovieDesc( &ef1, "video/intro" ) != nullptr );
		CHECK( DF3_GameDescHasAlias( &ef1, "eliteforce1" ) );
		CHECK( DF3_GameDescHasAlias( &ef1, "voyager" ) );
		CHECK( !ef1.customCharacter && !ef1.legacyBlockButton && !ef1.legacyAnimTable &&
			   !ef1.legacyBinds && ef1.opaqueAreaPortals );
	}

	// Load games/ef2/game.dfscript.
	{
		df3GameDesc_t ef2;
		std::string err;
		const bool ok = DF3_GameDesc_LoadFromReader( "game.dfscript", DirReader( gamesDir / "ef2" ), ef2, err );
		if ( !ok ) {
			fprintf( stderr, "ef2 load err: %s\n", err.c_str() );
		}
		CHECK( ok );
		CHECK( ef2.id == 1 && strcmp( ef2.dir, "ef2" ) == 0 );
		CHECK( strcmp( ef2.title, "Season 2: USS Enterprise-E" ) == 0 );
		CHECK( strcmp( ef2.defaultMap, "s02e01_sfa" ) == 0 );
		CHECK( strcmp( ef2.defaultName, "Munro" ) == 0 );
		CHECK( ef2.difficultyCount == 3 );
		CHECK( ef2.openingMovieCount == 4 && strcmp( ef2.openingMovies[0], "paramount" ) == 0 &&
			   strcmp( ef2.openingMovies[3], "intro" ) == 0 );
		CHECK( DF3_FindMovieDesc( &ef2, "video/intro" ) != nullptr );
		CHECK( DF3_FindMovieDesc( &ef2, "video/paramount" ) != nullptr );
		CHECK( DF3_GameDescHasAlias( &ef2, "eliteforce2" ) );
		CHECK( !DF3_GameDescHasAlias( &ef2, "voyager" ) );
		CHECK( !ef2.customCharacter && !ef2.legacyBlockButton && !ef2.legacyAnimTable &&
			   !ef2.legacyBinds && ef2.opaqueAreaPortals );
	}
}

} // namespace

int main( int argc, char** argv )
{
	TestDfscriptGrammar();
	TestGameDescStrictAst02();
	if ( argc > 1 ) {
		TestRepoGameFiles( argv[1] );
	}

	if ( g_failures ) {
		fprintf( stderr, "game_desc_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	printf( "game_desc_test: %d checks passed\n", g_checks );
	return 0;
}
