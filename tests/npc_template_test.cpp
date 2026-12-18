/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// AI-06: Unit tests for declarative NPC spawn table (npc_spawn_table.h) and
// table-driven NPC parameter parsers (npc_parm_parser.h).

#include "sim/npc_parm_parser.h"
#include "sim/npc_spawn_table.h"

#include <cstdio>
#include <cstring>
#include <set>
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

void TestSpawnTable()
{
	// 1. All 85 entries have unique classnames and resolve cleanly.
	CHECK( kDf3NpcSpawnTableCount == 85 );
	std::set<std::string> seen;
	auto zeroRand = []( int lo, int ) -> int { return lo; };
	auto pickRebel = []() -> const char * { return "Rebel"; };
	auto pickWorker = []() -> const char * { return "ImpWorker"; };

	for ( size_t i = 0; i < kDf3NpcSpawnTableCount; ++i ) {
		const char *cls = kDf3NpcSpawnTable[i].classname;
		CHECK( cls && cls[0] != '\0' );
		CHECK( seen.insert( cls ).second );
		const df3NpcSpawnResult_t r = DF3_ResolveNpcSpawnType(
			cls, 0, nullptr, false, zeroRand, "", pickRebel, pickWorker );
		CHECK( r.matched && r.npcType && r.npcType[0] != '\0' );
	}

	// Unknown classname does not match.
	{
		const df3NpcSpawnResult_t r = DF3_ResolveNpcSpawnType(
			"NPC_DoesNotExist", 0, nullptr, false, zeroRand, "", pickRebel, pickWorker );
		CHECK( !r.matched );
	}

	// Override vs preserve existing NPC_type.
	{
		const df3NpcSpawnResult_t ov = DF3_ResolveNpcSpawnType(
			"NPC_Kyle", 1, "custom_kyle", false, zeroRand, "", pickRebel, pickWorker );
		CHECK( ov.matched && strcmp( ov.npcType, "Kyle_boss" ) == 0 );

		const df3NpcSpawnResult_t keep = DF3_ResolveNpcSpawnType(
			"NPC_Reborn", 1, "custom_reborn", false, zeroRand, "", pickRebel, pickWorker );
		CHECK( keep.matched && strcmp( keep.npcType, "custom_reborn" ) == 0 );
	}

	// 2-axis Reborn_New & Cultist_Saber / Cultist_Saber_Powers (including fixed &4 ALL + throw2).
	{
		const df3NpcSpawnResult_t r1 = DF3_ResolveNpcSpawnType(
			"NPC_Reborn_New", 8 | 2, nullptr, false, zeroRand, "", pickRebel, pickWorker );
		CHECK( strcmp( r1.npcType, "RebornMasterStaff" ) == 0 );

		const df3NpcSpawnResult_t c1 = DF3_ResolveNpcSpawnType(
			"NPC_Cultist_Saber", 4 | 8, nullptr, false, zeroRand, "", pickRebel, pickWorker );
		CHECK( strcmp( c1.npcType, "cultist_saber_all_throw" ) == 0 );

		const df3NpcSpawnResult_t c2 = DF3_ResolveNpcSpawnType(
			"NPC_Cultist_Saber_Powers", 8, nullptr, false, zeroRand, "", pickRebel, pickWorker );
		CHECK( strcmp( c2.npcType, "cultist_saber_throw2" ) == 0 );

		const df3NpcSpawnResult_t c3 = DF3_ResolveNpcSpawnType(
			"NPC_Cultist_Saber_Powers", 4, nullptr, false, zeroRand, "", pickRebel, pickWorker );
		CHECK( strcmp( c3.npcType, "cultist_saber_all2" ) == 0 );
	}

	// Special hooks: Galak precache, Human_Merc message priority, StormtrooperOfficer flag, Jedi random skip player model.
	{
		const df3NpcSpawnResult_t g1 = DF3_ResolveNpcSpawnType(
			"NPC_Galak", 1, nullptr, false, zeroRand, "", pickRebel, pickWorker );
		CHECK( strcmp( g1.npcType, "Galak_Mech" ) == 0 && g1.precacheGalakMech );

		const df3NpcSpawnResult_t g0 = DF3_ResolveNpcSpawnType(
			"NPC_Galak", 0, nullptr, false, zeroRand, "", pickRebel, pickWorker );
		CHECK( strcmp( g0.npcType, "Galak" ) == 0 && !g0.precacheGalakMech );

		const df3NpcSpawnResult_t hm = DF3_ResolveNpcSpawnType(
			"NPC_Human_Merc", 1, nullptr, true, zeroRand, "", pickRebel, pickWorker );
		CHECK( strcmp( hm.npcType, "human_merc_key" ) == 0 );

		const df3NpcSpawnResult_t sto = DF3_ResolveNpcSpawnType(
			"NPC_StormtrooperOfficer", 0, nullptr, false, zeroRand, "", pickRebel, pickWorker );
		CHECK( strcmp( sto.npcType, "stofficer" ) == 0 && ( sto.spawnflags & 1 ) != 0 );

		int calls = 0;
		auto seqRand = [&calls]( int, int ) -> int { return calls++ == 0 ? 0 : 2; };
		const df3NpcSpawnResult_t jr = DF3_ResolveNpcSpawnType(
			"NPC_Jedi", 4, nullptr, false, seqRand, "jedi_hf", pickRebel, pickWorker );
		CHECK( strcmp( jr.npcType, "jedi_hm1" ) == 0 );
	}

	// RMG aliases.
	{
		const df3NpcSpawnResult_t rmg = DF3_ResolveNpcSpawnType(
			"NPC_Manuel_Vergara_RMG", 0, nullptr, false, zeroRand, "", pickRebel, pickWorker );
		CHECK( rmg.matched && strcmp( rmg.npcType, "Desann" ) == 0 );
	}
}

void TestParmParser()
{
	// 1. CustomRGBA palettes + numeric RGBA.
	{
		uint8_t rgba[4] = { 0, 0, 0, 0 };
		df3_npc_parm::ParseCustomRgba( "jedi_hf", rgba, []( int, int ) { return 0; } );
		CHECK( rgba[0] == 165 && rgba[1] == 48 && rgba[2] == 21 && rgba[3] == 255 );

		df3_npc_parm::ParseCustomRgba( "random", rgba, []( int, int ) { return 77; } );
		CHECK( rgba[0] == 77 && rgba[1] == 77 && rgba[2] == 77 && rgba[3] == 255 );

		df3_npc_parm::ParseCustomRgba( "10 20 30 128", rgba, []( int, int ) { return 0; } );
		CHECK( rgba[0] == 10 && rgba[1] == 20 && rgba[2] == 30 && rgba[3] == 128 );
	}

	// 2. Saber blade key parser.
	{
		int idx = -99;
		CHECK( df3_npc_parm::ParseSaberBladeKey( "weapon", "saberColor", idx ) == 0 );
		CHECK( df3_npc_parm::ParseSaberBladeKey( "saberColor", "saberColor", idx ) == 1 && idx == -1 );
		CHECK( df3_npc_parm::ParseSaberBladeKey( "saberColor2", "saberColor", idx ) == 1 && idx == 1 );
		CHECK( df3_npc_parm::ParseSaberBladeKey( "saberColor8", "saberColor", idx ) == 1 && idx == 7 );
		CHECK( df3_npc_parm::ParseSaberBladeKey( "saberColor1", "saberColor", idx ) == -1 );
		CHECK( df3_npc_parm::ParseSaberBladeKey( "saberColor9", "saberColor", idx ) == -1 );
		CHECK( df3_npc_parm::ParseSaberBladeKey( "saberColor10", "saberColor", idx ) == -1 );
	}

	// 3. Flag list splitting.
	{
		std::vector<int> ids;
		df3_npc_parm::ParseNpcFlagList( "boss_character, dont_flee shielded unknown_flag", [&]( const df3_npc_parm::NpcFlagEntry &e ) {
			ids.push_back( e.flagId );
		} );
		CHECK( ids.size() == 3 );
		CHECK( ids[0] == df3_npc_parm::FLAG_BOSS_CHARACTER );
		CHECK( ids[1] == df3_npc_parm::FLAG_DONT_FLEE );
		CHECK( ids[2] == df3_npc_parm::FLAG_SHIELDED );
	}
}

} // namespace

int main()
{
	TestSpawnTable();
	TestParmParser();
	if ( g_failures ) {
		fprintf( stderr, "npc_template_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	printf( "npc_template_test: %d checks passed\n", g_checks );
	return 0;
}
