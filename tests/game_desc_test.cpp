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

	// 6. AST-02 refusal: vehicle referencing unknown vehicle_weapon.
	{
		std::string bad = validBase +
			"\nvehicle_weapons {\n"
			"  laser {\n"
			"    name: laser\n"
			"    damage: 25\n"
			"    speed: 2000\n"
			"  }\n"
			"}\n"
			"vehicles {\n"
			"  swoop {\n"
			"    type: VH_SPEEDER\n"
			"    model: swoop\n"
			"    speed_max: 900\n"
			"    weapon_1: missing_gun\n"
			"  }\n"
			"}\n";
		std::map<std::string, std::string> files = {{"game.dfscript", bad}};
		df3GameDesc_t desc;
		std::string err;
		CHECK( !DF3_GameDesc_LoadFromReader( "game.dfscript", MapReader( files ), desc, err ) &&
			   Has( err, "missing_gun" ) );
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
	// Load games/ja/game.dfscript (with @include campaign.dfscript).
	{
		df3GameDesc_t ja;
		std::string err;
		const bool ok = DF3_GameDesc_LoadFromReader( "game.dfscript", DirReader( gamesDir / "ja" ), ja, err );
		if ( !ok ) {
			fprintf( stderr, "ja load err: %s\n", err.c_str() );
		}
		CHECK( ok );
		CHECK( ja.id == 0 && strcmp( ja.dir, "ja" ) == 0 );
		CHECK( strcmp( ja.deathMusic, "death_music" ) == 0 );
		CHECK( strcmp( ja.defaultMap, "yavin" ) == 0 );
		CHECK( ja.movieCount == 17 );

		const df3MovieDesc_t* intro = DF3_FindMovieDesc( &ja, "VIDEO/JK0101_SW" );
		CHECK( intro != nullptr && intro->holdFirst && !intro->hold );
		CHECK( intro && strcmp( intro->audio, "music/cinematic_1" ) == 0 );
		CHECK( intro && strcmp( intro->crawlIntro, "ENGINE_CRAWL_INTRO" ) == 0 );
		CHECK( intro && strcmp( intro->crawlLogo, "icon-title-logo" ) == 0 );
		CHECK( intro && strcmp( intro->crawlTitle, "UI_CRAWL_TITLE" ) == 0 );
		CHECK( intro && strcmp( intro->crawlText, "UI_CRAWL_BODY" ) == 0 );
		CHECK( ja.openingMovieCount == 1 && strcmp( ja.openingMovies[0], "openinglogos" ) == 0 );

		const df3MovieDesc_t* cin5 = DF3_FindMovieDesc( &ja, "video/jk05" );
		CHECK( cin5 != nullptr && cin5->foreignSilent &&
			   strcmp( cin5->foreignAudio, "sound/chars/video/cinematic_5" ) == 0 );
		const df3MovieDesc_t* ja01 = DF3_FindMovieDesc( &ja, "video/ja01" );
		CHECK( ja01 != nullptr && strcmp( ja01->audioSfx, "sound/video/ja01" ) == 0 );
		const df3MovieDesc_t* jaLogos = DF3_FindMovieDesc( &ja, "video/openinglogos" );
		CHECK( jaLogos != nullptr && strcmp( jaLogos->audioSfx, "sound/video/openinglogos" ) == 0 );

		CHECK( ja.campaign.tierCount == 3 && ja.campaign.nameCount == 15 );
		CHECK( DF3_CampaignTierOf( &ja.campaign, "t1_fatal" ) == 1 );
		CHECK( DF3_CampaignTierOf( &ja.campaign, "t2_wedge" ) == 2 );
		CHECK( DF3_CampaignTierOf( &ja.campaign, "t3_stamp" ) == 3 );
		CHECK( DF3_CampaignTierFromStory( &ja.campaign, 1 ) == 1 );
		CHECK( DF3_CampaignTierFromStory( &ja.campaign, 7 ) == 2 );
		CHECK( DF3_CampaignTierFromStory( &ja.campaign, 12 ) == 3 );
		CHECK( DF3_CampaignHighestTier( &ja.campaign, "t1_fatal 2 t3_stamp 2" ) == 3 );

		// AMG-11: linear 3-act campaign sequence with repeat Academy returns, stitched planets, and optional flight maps.
		CHECK( DF3_CampaignIsLinear( &ja.campaign ) == 1 );
		CHECK( ja.campaign.stepCount == 31 );
		auto noFutureMaps = []( const char* map ) -> int {
			return ( strncmp( map, "ja_flight_", 10 ) != 0 && strcmp( map, "ja_narkreeta_broker" ) != 0 ) ? 1 : 0;
		};
		std::string cur = ja.campaign.steps[0].map;
		std::string completed;
		int walked = 1;
		while ( const char* next = DF3_CampaignNextMap( &ja.campaign, cur.c_str(), completed.c_str(), noFutureMaps ) ) {
			if ( !completed.empty() ) {
				completed.push_back( ' ' );
			}
			completed += cur;
			cur = next;
			walked++;
			if ( walked > 50 ) {
				break;
			}
		}
		CHECK( walked == 27 );
		CHECK( cur == "korriban" );
		// Verify repeat-hub disambiguation & optional spawntarget forwarding (yavin prologue vs s05 academy_hall return).
		const df3CampaignStep_t* yavinFirst = DF3_CampaignNextStep( &ja.campaign, "yavin", "", noFutureMaps );
		const df3CampaignStep_t* toYavinReturn = DF3_CampaignNextStep( &ja.campaign, "t1_sour", "yavin t1_surprise t1_danger", noFutureMaps );
		const df3CampaignStep_t* yavinSecond = DF3_CampaignNextStep( &ja.campaign, "yavin", "yavin t1_surprise t1_danger t1_sour", noFutureMaps );
		const char* a6First = DF3_CampaignNextMap( &ja.campaign, "academy6", "t3_bounty t3_stamp", noFutureMaps );
		const char* a6Second = DF3_CampaignNextMap( &ja.campaign, "academy6", "t3_bounty t3_stamp academy6 t3_hevil t3_rift t3_byss", noFutureMaps );
		CHECK( yavinFirst && strcmp( yavinFirst->map, "t1_surprise" ) == 0 && yavinFirst->spawn[0] == '\0' );
		CHECK( toYavinReturn && strcmp( toYavinReturn->map, "yavin" ) == 0 && strcmp( toYavinReturn->spawn, "academy_hall" ) == 0 );
		CHECK( yavinSecond && strcmp( yavinSecond->map, "t1_rail" ) == 0 );
		CHECK( a6First && strcmp( a6First, "t3_hevil" ) == 0 );
		CHECK( a6Second && strcmp( a6Second, "taspir" ) == 0 );
		CHECK( DF3_CampaignActOf( &ja.campaign, "yavin", "" ) == 1 );
		CHECK( DF3_CampaignActOf( &ja.campaign, "vjun", "academy4" ) == 2 );
		CHECK( DF3_CampaignActOf( &ja.campaign, "korriban", "taspir" ) == 3 );

		// ARC-92, ARC-88, ARC-99: map flags, strip tables, force awards, RPG unlocks, skeletons, cvars.
		const df3MapDesc_t* hoth = DF3_FindMapDesc( &ja, "HOTH" );
		CHECK( hoth != nullptr && strcmp( hoth->overrideTorso, "torso_g1" ) == 0 &&
			   strcmp( hoth->overrideLegs, "lower_e1" ) == 0 && !hoth->noWindAnim &&
			   strcmp( hoth->stripFallback, "HOTH2" ) == 0 && hoth->stripExtraCount == 1 &&
			   strcmp( hoth->stripExtras[0], "HOTH3" ) == 0 &&
			   hoth->forcePoints == 2 && strcmp( hoth->forceAct, "hoth" ) == 0 );
		const df3MapDesc_t* wedge = DF3_FindMapDesc( &ja, "t2_wedge" );
		CHECK( wedge != nullptr && wedge->noWindAnim && wedge->overrideTorso[0] == '\0' );
		const df3MapDesc_t* yavin = DF3_FindMapDesc( &ja, "yavin" );
		CHECK( yavin != nullptr && strcmp( yavin->stripFallback, "YAVIN1" ) == 0 &&
			   yavin->stripExtraCount == 3 && strcmp( yavin->stripExtras[0], "YAVIN1B" ) == 0 &&
			   strcmp( yavin->stripExtras[1], "ACADEMY1" ) == 0 &&
			   strcmp( yavin->stripExtras[2], "YAVIN2" ) == 0 && yavin->forcePoints == 1 );
		CHECK( DF3_FindMapDesc( &ja, "academy2" ) == nullptr );
		CHECK( ja.tierForcePoints == 1 && ja.workbenchStartUnlocked );
		CHECK( DF3_GameDescIsMidpointAct( &ja, "vjun" ) && DF3_GameDescIsMidpointAct( &ja, "VJUN" ) );
		CHECK( !DF3_GameDescIsMidpointAct( &ja, "jo_bespin" ) );

		CHECK( DF3_IsHumanoidSkeleton( &ja, "models/players/_humanoid/_humanoid" ) );
		CHECK( DF3_IsHumanoidSkeleton( &ja, "models/players/wampa/wampa" ) );
		CHECK( !DF3_IsHumanoidSkeleton( &ja, "models/players/rancor/rancor" ) );

		CHECK( DF3_HasScriptCvar( &ja, "ui_prisonerobj_currtotal" ) );
		CHECK( DF3_HasScriptCvar( &ja, "UI_PRISONEROBJ_MAXTOTAL" ) );
		CHECK( !DF3_HasScriptCvar( &ja, "ui_prisonerobj_mintotal" ) );

		// ARC-83: platform behavior flags and aliases from game.dfscript.
		CHECK( DF3_GameDescHasAlias( &ja, "academy" ) );
		CHECK( !DF3_GameDescHasAlias( &ja, "outcast" ) );
		CHECK( strcmp( ja.defaultName, "Jaden" ) == 0 );
		CHECK( strcmp( ja.defaultSnd, "jaden_fmle" ) == 0 );
		CHECK( ja.characterCount == 1 );
		CHECK( strcmp( ja.characters[0].model, "jedi_hf" ) == 0 );
		CHECK( strcmp( ja.characters[0].snd, "jaden_fmle" ) == 0 );
		CHECK( !ja.customCharacter && !ja.legacyBlockButton && !ja.legacyAnimTable && !ja.legacyBinds && ja.opaqueAreaPortals );
		CHECK( strcmp( ja.autosaveSkipPrefix, "academy" ) == 0 );
	}

	// Load games/jo/game.dfscript.
	{
		df3GameDesc_t jo;
		std::string err;
		const bool ok = DF3_GameDesc_LoadFromReader( "game.dfscript", DirReader( gamesDir / "jo" ), jo, err );
		if ( !ok ) {
			fprintf( stderr, "jo load err: %s\n", err.c_str() );
		}
		CHECK( ok );
		CHECK( jo.id == 1 && strcmp( jo.dir, "jo" ) == 0 );
		CHECK( strcmp( jo.deathMusic, "death_music" ) == 0 );
		CHECK( strcmp( jo.defaultMap, "kejim" ) == 0 );
		CHECK( jo.movieCount == 13 );
		const df3MovieDesc_t* joCin5 = DF3_FindMovieDesc( &jo, "video/jk05" );
		CHECK( joCin5 != nullptr && strcmp( joCin5->audioSfx, "sound/video/jk05" ) == 0 &&
			   strcmp( joCin5->foreignAudio, "sound/chars/video/cinematic_5" ) == 0 && joCin5->foreignSilent );
		const df3MovieDesc_t* joIntro = DF3_FindMovieDesc( &jo, "video/jk0101" );
		CHECK( joIntro != nullptr && strcmp( joIntro->audioSfx, "sound/video/jk0101" ) == 0 );
		const df3MapDesc_t* joKejim = DF3_FindMapDesc( &jo, "KEJIM" );
		CHECK( joKejim != nullptr && strcmp( joKejim->stripFallback, "KEJIM_POST" ) == 0 &&
			   joKejim->stripExtraCount == 2 && strcmp( joKejim->stripExtras[0], "KEJIM_BASE" ) == 0 );
		const df3MapDesc_t* joCairn = DF3_FindMapDesc( &jo, "cairn" );
		CHECK( joCairn != nullptr && joCairn->forcePoints == 5 && strcmp( joCairn->forceAct, "jo_cairn" ) == 0 );
		CHECK( !jo.workbenchStartUnlocked && !DF3_GameDescIsWorkbenchUnlockAct( &jo, "jo_valley" ) );
		CHECK( DF3_GameDescIsMidpointAct( &jo, "jo_bespin" ) && DF3_GameDescIsMidpointAct( &jo, "jo_cairn" ) );

		const df3MovieDesc_t* intro = DF3_FindMovieDesc( &jo, "video/jk0101_sw" );
		CHECK( intro != nullptr && intro->holdFirst && !intro->hold );
		CHECK( intro && strcmp( intro->crawlIntro, "ENGINE_CRAWL_INTRO" ) == 0 );
		CHECK( intro && strcmp( intro->crawlLogo, "icon-title-logo" ) == 0 );
		CHECK( intro && strcmp( intro->crawlTitle, "UI_CRAWL_TITLE" ) == 0 );
		CHECK( intro && strcmp( intro->crawlText, "UI_CRAWL_BODY" ) == 0 );
		CHECK( jo.openingMovieCount == 1 && strcmp( jo.openingMovies[0], "openinglogos" ) == 0 );
		CHECK( jo.campaign.tierCount == 0 && jo.campaign.nameCount == 0 );
		CHECK( DF3_IsHumanoidSkeleton( &jo, "models/players/_humanoid/_humanoid" ) );
		CHECK( DF3_IsHumanoidSkeleton( &jo, "models/players/protocol/protocol" ) );
		CHECK( !DF3_IsHumanoidSkeleton( &jo, "models/players/wampa/wampa" ) );
		CHECK( !DF3_HasScriptCvar( &jo, "ui_prisonerobj_currtotal" ) );

		CHECK( DF3_GameDescHasAlias( &jo, "OUTCAST" ) );
		CHECK( !DF3_GameDescHasAlias( &jo, "academy" ) );
		CHECK( strcmp( jo.defaultName, "Kyle" ) == 0 );
		CHECK( jo.defaultSnd[0] == '\0' );
		CHECK( !jo.customCharacter && jo.legacyBlockButton && jo.legacyAnimTable && jo.legacyBinds && !jo.opaqueAreaPortals );
		CHECK( jo.autosaveSkipPrefix[0] == '\0' );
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
