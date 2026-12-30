/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/core/q_shared.h"
#include "src/core/render_types.h"
#include "src/engine/api/cg_public.h"
#include "src/engine/api/datapad.h"
#include "src/engine/api/hud.h"
#include "src/ui/rml/rml_hud_logic.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <string>
#include <type_traits>
#include <vector>

namespace
{

int g_checks = 0;
int g_failures = 0;

#define CHECK( cond ) \
	do { \
		++g_checks; \
		if ( !( cond ) ) { \
			std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond ); \
			++g_failures; \
		} \
	} while ( 0 )

void TestSharedContracts()
{
	static_assert( std::is_standard_layout_v<hudSquadMember_t>, "hudSquadMember_t must remain POD" );
	static_assert( std::is_trivially_copyable_v<hudSquadMember_t>, "hudSquadMember_t must remain trivially copyable" );
	static_assert( std::is_standard_layout_v<hudState_t>, "hudState_t must remain POD" );
	static_assert( std::is_trivially_copyable_v<hudState_t>, "hudState_t must remain trivially copyable" );
	static_assert( std::is_standard_layout_v<datapadEps_t>, "datapadEps_t must remain POD" );
	static_assert( std::is_standard_layout_v<datapadProg_t>, "datapadProg_t must remain POD" );
	static_assert( std::is_standard_layout_v<datapadDialog_t>, "datapadDialog_t must remain POD" );
	static_assert( std::is_standard_layout_v<datapadState_t>, "datapadState_t must remain POD" );
	static_assert( std::is_trivially_copyable_v<datapadState_t>, "datapadState_t must remain trivially copyable" );

	CHECK( DF3_OVERLAY_CLOAK == 8 );
	CHECK( DF3_OVERLAY_HOLO_GRID == 9 );
	CHECK( CG_R_EXTINGUISH_SCREEN_LIGHT > CG_R_CLEARDFOSCORCH );
	CHECK( HUD_STATE_VERSION == 3 );
	CHECK( HUD_USE_PROMPT_MAX == 64 );

	hudState_t hud{};
	hud.version = HUD_STATE_VERSION;
	hud.deckAlertLevel = 4;
	hud.thermalCoreCooldownSec = 6.5f;
	hud.holoDecoyRemainingSec = 8.0f;
	hud.tacticalFlags = 0x0F;
	CHECK( hud.deckAlertLevel == 4 && hud.tacticalFlags == 0x0F );
	hud.coolWinStartPct = 42;
	hud.coolWinEndPct = 66;
	hud.weaponHeatPct = 55;
	hud.weaponOverheatState = 1;
	hud.weaponVentPct = 48;
	hud.zeroGMode = 1;
	hud.inVacuum = 1;
	hud.o2Pct = 82;
	hud.weaponMode = 2;
	hud.weaponFreqBand = 5;
	hud.shieldAdaptedWarn = 1;
	hud.squadStance = 3;
	hud.downedBleedoutPct = 64;
	hud.ctxMarkerValid = 1;
	hud.ctxMarkerKind = 2;
	hud.ctxMarkerX = 0.52f;
	hud.ctxMarkerY = 0.44f;
	hud.tachyonTargetsVisible = 3;
	hud.enhancersPlaced = 2;
	CHECK( hud.coolWinStartPct == 42 && hud.coolWinEndPct == 66 );
	CHECK( hud.enhancersPlaced == 2 && hud.tachyonTargetsVisible == 3 );

	datapadState_t dp{};
	dp.version = DATAPAD_VERSION;
	dp.eps.totalBudgetMW = 100;
	dp.eps.alloc[0] = 25;
	dp.prog.techData = 4;
	dp.dialog.active = 1;
	dp.dialog.choiceCount = 2;
	CHECK( dp.eps.totalBudgetMW == 100 );
	CHECK( dp.prog.techData == 4 && dp.dialog.choiceCount == 2 );
}

void TestHudFormattingLogic()
{
	CHECK( std::strcmp( DF3_HudWeaponModeLabel( 0 ), "STUN" ) == 0 );
	CHECK( std::strcmp( DF3_HudWeaponModeLabel( 1 ), "KILL" ) == 0 );
	CHECK( std::strcmp( DF3_HudWeaponModeLabel( 2 ), "WIDE" ) == 0 );
	CHECK( std::strcmp( DF3_HudWeaponModeLabel( 3 ), "OVERLOAD" ) == 0 );

	CHECK( std::strcmp( DF3_HudThermalStateLabel( 0, 20 ), "NOMINAL" ) == 0 );
	CHECK( std::strcmp( DF3_HudThermalStateLabel( 0, 80 ), "HIGH HEAT" ) == 0 );
	CHECK( std::strcmp( DF3_HudThermalStateLabel( 1, 100 ), "ACTIVE COOL" ) == 0 );
	CHECK( std::strcmp( DF3_HudThermalStateLabel( 2, 100 ), "VENT LOCK" ) == 0 );

	int leftPct = 0, widthPct = 0;
	DF3_HudClampSweetSpot( 42, 66, leftPct, widthPct );
	CHECK( leftPct == 42 && widthPct == 24 );
	DF3_HudClampSweetSpot( -10, 150, leftPct, widthPct );
	CHECK( leftPct == 0 && widthPct == 100 );

	CHECK( DF3_HudZeroGModeLabel( 0 ) == nullptr );
	CHECK( std::strcmp( DF3_HudZeroGModeLabel( 1 ), "MAG-LOCK" ) == 0 );
	CHECK( std::strcmp( DF3_HudZeroGModeLabel( 2 ), "EVA" ) == 0 );

	char o2Buf[24]{};
	DF3_HudFormatO2( 73, o2Buf, sizeof( o2Buf ) );
	CHECK( std::strcmp( o2Buf, "O2 73%" ) == 0 );
	DF3_HudFormatO2( -5, o2Buf, sizeof( o2Buf ) );
	CHECK( std::strcmp( o2Buf, "O2 0%" ) == 0 );
	DF3_HudFormatO2( 120, o2Buf, sizeof( o2Buf ) );
	CHECK( std::strcmp( o2Buf, "O2 100%" ) == 0 );

	CHECK( std::strcmp( DF3_HudSquadStanceLabel( 0 ), "FORM UP" ) == 0 );
	CHECK( std::strcmp( DF3_HudSquadStanceLabel( 1 ), "SEARCH" ) == 0 );
	CHECK( std::strcmp( DF3_HudSquadStanceLabel( 2 ), "SECURE" ) == 0 );
	CHECK( std::strcmp( DF3_HudSquadStanceLabel( 3 ), "RECALL" ) == 0 );

	CHECK( std::strcmp( DF3_HudSquadRoleTag( 0 ), "ENG" ) == 0 );
	CHECK( std::strcmp( DF3_HudSquadRoleTag( 1 ), "MED" ) == 0 );
	CHECK( std::strcmp( DF3_HudSquadRoleTag( 2 ), "TAC" ) == 0 );

	CHECK( std::strcmp( DF3_HudSquadStatusLabel( 0 ), "RDY" ) == 0 );
	CHECK( std::strcmp( DF3_HudSquadStatusLabel( 2 ), "DOWN" ) == 0 );
	CHECK( std::strcmp( DF3_HudSquadStatusLabel( 5 ), "MED" ) == 0 );

	CHECK( DF3_HudContextMarkerLabel( 0 ) == nullptr );
	CHECK( std::strcmp( DF3_HudContextMarkerLabel( 1 ), "REVIVE ALLY" ) == 0 );
	CHECK( std::strcmp( DF3_HudContextMarkerLabel( 3 ), "SEAL BREACH" ) == 0 );
	CHECK( std::strcmp( DF3_HudContextMarkerLabel( 7 ), "PLACE ENHANCER" ) == 0 );

	float sx = 0.0f, sy = 0.0f;
	DF3_HudClampMarkerScreen( 0.25f, 0.75f, sx, sy );
	CHECK( std::fabs( sx - 25.0f ) < 0.01f && std::fabs( sy - 75.0f ) < 0.01f );
	DF3_HudClampMarkerScreen( std::numeric_limits<float>::quiet_NaN(), 2.0f, sx, sy );
	CHECK( std::fabs( sx - 50.0f ) < 0.01f && std::fabs( sy - 92.0f ) < 0.01f );

	CHECK( DF3_HudRightVisorSafeRightDp( 2560.0f, 720.0f, 0.02f ) > 600.0f );
}

std::string ReadTextFile( const std::filesystem::path &p )
{
	std::ifstream f( p, std::ios::binary );
	if ( !f ) {
		return {};
	}
	return std::string( ( std::istreambuf_iterator<char>( f ) ), std::istreambuf_iterator<char>() );
}

std::string ToUpperAscii( std::string s )
{
	for ( char &c : s ) {
		c = static_cast<char>( std::toupper( static_cast<unsigned char>( c ) ) );
	}
	return s;
}

void TestBindsAndAssets()
{
	namespace fs = std::filesystem;
	const fs::path repoRoot = fs::path( __FILE__ ).parent_path().parent_path();

	const std::string bindsSrc = ReadTextFile( repoRoot / "src/client/cl_binds.cpp" );
	CHECK( !bindsSrc.empty() );

	const size_t arrStart = bindsSrc.find( "ui_binds[]" );
	const size_t arrEnd = ( arrStart != std::string::npos ) ? bindsSrc.find( "};", arrStart ) : std::string::npos;
	CHECK( arrStart != std::string::npos && arrEnd != std::string::npos );
	if ( arrStart == std::string::npos || arrEnd == std::string::npos ) {
		return;
	}

	const std::string block = bindsSrc.substr( arrStart, arrEnd - arrStart );
	std::set<std::string> seenKeys;
	std::set<std::string> seenCmds;
	size_t pos = 0;
	while ( pos < block.size() ) {
		const size_t ob = block.find( '{', pos );
		if ( ob == std::string::npos ) break;
		const size_t cb = block.find( '}', ob );
		if ( cb == std::string::npos ) break;
		const std::string row = block.substr( ob + 1, cb - ob - 1 );
		pos = cb + 1;

		std::vector<std::string> fields;
		size_t rpos = 0;
		while ( rpos < row.size() ) {
			while ( rpos < row.size() && ( row[rpos] == ' ' || row[rpos] == '\t' || row[rpos] == ',' || row[rpos] == '\r' || row[rpos] == '\n' ) ) {
				++rpos;
			}
			if ( rpos >= row.size() ) break;
			if ( row[rpos] == '"' ) {
				++rpos;
				const size_t qend = row.find( '"', rpos );
				if ( qend == std::string::npos ) break;
				fields.push_back( row.substr( rpos, qend - rpos ) );
				rpos = qend + 1;
			} else {
				const size_t wstart = rpos;
				while ( rpos < row.size() && row[rpos] != ',' ) ++rpos;
				std::string tok = row.substr( wstart, rpos - wstart );
				while ( !tok.empty() && std::isspace( static_cast<unsigned char>( tok.back() ) ) ) tok.pop_back();
				fields.push_back( tok == "nullptr" ? std::string() : tok );
			}
		}
		if ( fields.size() == 5 ) {
			seenCmds.insert( fields[0] );
			for ( size_t ki : { size_t( 3 ), size_t( 4 ) } ) {
				if ( !fields[ki].empty() ) {
					const std::string up = ToUpperAscii( fields[ki] );
					CHECK( seenKeys.insert( up ).second );
				}
			}
		}
	}

	for ( const char *cmd : {
		"maglock", "phaser_mode", "remodulate", "squad_context",
		"squad_formup", "squad_search", "squad_secure", "squad_recall"
	} ) {
		CHECK( seenCmds.count( cmd ) == 1 );
	}

	const std::string defText = ReadTextFile( repoRoot / "assets/text/en/df3_bind.def" );
	CHECK( !defText.empty() );
	for ( const char *lbl : {
		"MAGLOCK", "PHASER_MODE", "REMODULATE", "SQUAD_CONTEXT",
		"SQUAD_FORMUP", "SQUAD_SEARCH", "SQUAD_SECURE", "SQUAD_RECALL"
	} ) {
		CHECK( defText.find( lbl ) != std::string::npos );
	}

	const std::string hudRml = ReadTextFile( repoRoot / "assets/rml/hud.rml" );
	const std::string datapadRml = ReadTextFile( repoRoot / "assets/rml/datapad.rml" );
	const std::string dialogueRml = ReadTextFile( repoRoot / "assets/rml/dialogue.rml" );
	CHECK( hudRml.find( "hud-thermal-sweet" ) != std::string::npos );
	CHECK( hudRml.find( "visor-squad" ) != std::string::npos );
	CHECK( hudRml.find( "hud-ctx-marker" ) != std::string::npos );
	CHECK( datapadRml.find( "datapad_eps" ) != std::string::npos );
	CHECK( datapadRml.find( "datapad_research" ) != std::string::npos );
	CHECK( dialogueRml.find( "dialogue_choices" ) != std::string::npos );
}

} // namespace

int main()
{
	TestSharedContracts();
	TestHudFormattingLogic();
	TestBindsAndAssets();

	if ( g_failures )
	{
		std::fprintf( stderr, "ui_squad_hud_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	std::printf( "ui_squad_hud_test: %d checks passed\n", g_checks );
	return 0;
}
