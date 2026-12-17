/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Unit tests for UI-94 boss HUD selection and display-name formatting.

#include "cgame/cg_boss_hud.h"

#include <cstdio>
#include <cstring>

static int g_failures = 0;

#define CHECK( cond, msg ) \
	do { \
		if ( !( cond ) ) { \
			std::fprintf( stderr, "FAIL: %s (line %d)\n", msg, __LINE__ ); \
			++g_failures; \
		} \
	} while ( 0 )

int main()
{
	// Display name formatting: explicit fullName vs snake_case NPC_type fallback.
	char name[64];
	DF3_FormatBossDisplayName( "Galak Fyyar", "galak_mech", name, sizeof( name ) );
	CHECK( std::strcmp( name, "Galak Fyyar" ) == 0, "explicit fullName wins" );

	DF3_FormatBossDisplayName( nullptr, "tavion_scepter", name, sizeof( name ) );
	CHECK( std::strcmp( name, "Tavion Scepter" ) == 0, "snake_case fallback humanized" );

	DF3_FormatBossDisplayName( "", "desann", name, sizeof( name ) );
	CHECK( std::strcmp( name, "Desann" ) == 0, "empty fullName falls back to npcType" );

	// Cutscene suppression: hidden while in_camera == true.
	df3BossCandidate_t list[4] = {};
	list[0] = { 10, 400, 400, true, false, true, false, 100.0f, "Luke Skywalker", "luke" }; // allied!
	list[1] = { 11, 300, 300, true, true, false, false, 200.0f, "Desann", "desann" };      // not yet engaged
	list[2] = { 12, 0, 500, true, true, true, false, 50.0f, "Alora", "alora_dual" };       // dead
	list[3] = { 13, 250, 400, true, true, true, true, 900.0f, "Tavion", "tavion_scepter" };

	CHECK( DF3_SelectBossForHud( list, 4, 13, true ) == -1, "hidden during cutscene" );
	CHECK( DF3_SelectBossForHud( list, 4, 0, false ) == 3, "skips ally, unengaged, dead; picks active hostile boss" );

	// Multi-boss tie-breaking: closest by default, crosshair target overrides distance.
	list[1].inCombat = true; // Desann now engaged at distSq 200 vs Tavion at 900
	CHECK( DF3_SelectBossForHud( list, 4, 0, false ) == 1, "closest active boss selected when no crosshair target" );
	CHECK( DF3_SelectBossForHud( list, 4, 13, false ) == 3, "crosshair-targeted boss overrides closer boss" );

	// Scripted threshold fight (e.g. FL_UNDYING at 1 HP) stays visible until health <= 0.
	list[1].health = 1;
	CHECK( DF3_SelectBossForHud( list, 4, 11, false ) == 1, "boss at 1 HP remains visible" );
	list[1].health = 0;
	CHECK( DF3_SelectBossForHud( list, 4, 11, false ) == 3, "boss at 0 HP disappears immediately" );

	if ( g_failures != 0 ) {
		std::fprintf( stderr, "boss_hud_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "boss_hud_test: all checks passed\n" );
	return 0;
}
