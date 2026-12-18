/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// AI-05: Unit tests for DF3 script interface helpers and setTable invariants
// (no duplicate ENUM2STRING entries, enum/table parity, counter increments,
// dev_screenshot filename sanitization).

#include "game/common/sim/df3_script_helpers.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>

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

bool IsIdentChar( char c )
{
	const unsigned char u = static_cast<unsigned char>( c );
	return std::isalnum( u ) != 0 || c == '_';
}

bool HasQ3Identifier( const std::string& text )
{
	size_t pos = 0;
	while ( ( pos = text.find( "Q3_", pos ) ) != std::string::npos ) {
		const bool leftBoundary = ( pos == 0 || !IsIdentChar( text[pos - 1] ) );
		const bool rightIdent = ( pos + 3 < text.size() && IsIdentChar( text[pos + 3] ) );
		if ( leftBoundary && rightIdent ) {
			return true;
		}
		pos += 3;
	}
	return false;
}

void TestHelpers()
{
	CHECK( std::fabs( DF3_CheckStringCounterIncrement( "+5" ) - 5.0f ) < 1e-5f );
	CHECK( std::fabs( DF3_CheckStringCounterIncrement( "+12.5" ) - 12.5f ) < 1e-5f );
	CHECK( std::fabs( DF3_CheckStringCounterIncrement( "-3.25" ) - ( -3.25f ) ) < 1e-5f );
	CHECK( std::fabs( DF3_CheckStringCounterIncrement( "42" ) ) < 1e-5f );
	CHECK( std::fabs( DF3_CheckStringCounterIncrement( "" ) ) < 1e-5f );
	CHECK( std::fabs( DF3_CheckStringCounterIncrement( nullptr ) ) < 1e-5f );

	char buf[32] = {};
	CHECK( DF3_SanitizeScreenshotName( "shot_01-final", buf, sizeof( buf ) ) == 13 );
	CHECK( strcmp( buf, "shot_01-final" ) == 0 );

	CHECK( DF3_SanitizeScreenshotName( "../bad; quit\n", buf, sizeof( buf ) ) == 7 );
	CHECK( strcmp( buf, "badquit" ) == 0 );

	CHECK( DF3_SanitizeScreenshotName( "../../../", buf, sizeof( buf ) ) == 0 );
	CHECK( buf[0] == '\0' );

	CHECK( DF3_SanitizeScreenshotName( nullptr, buf, sizeof( buf ) ) == 0 );
}

std::string ReadWholeFile( const std::filesystem::path& p )
{
	std::ifstream f( p, std::ios::binary );
	if ( !f ) {
		return {};
	}
	return std::string( ( std::istreambuf_iterator<char>( f ) ), std::istreambuf_iterator<char>() );
}

void TestSetTableInvariants( const std::filesystem::path& simDir )
{
	const std::string hdr = ReadWholeFile( simDir / "df3_script_iface.h" );
	const std::string ent = ReadWholeFile( simDir / "df3_script_entity.cpp" );
	const std::string cam = ReadWholeFile( simDir / "df3_script_camera.cpp" );
	const std::string qry = ReadWholeFile( simDir / "df3_script_query.cpp" );
	CHECK( !hdr.empty() && !ent.empty() && !cam.empty() && !qry.empty() );

	// 1. Scan all ENUM2STRING(SET_*) from setTable[] and verify zero duplicates.
	std::set<std::string> seenTable;
	int dupCount = 0;
	size_t pos = 0;
	while ( ( pos = ent.find( "ENUM2STRING(", pos ) ) != std::string::npos ) {
		pos += 12;
		while ( pos < ent.size() && std::isspace( static_cast<unsigned char>( ent[pos] ) ) ) {
			++pos;
		}
		const size_t start = pos;
		while ( pos < ent.size() && IsIdentChar( ent[pos] ) ) {
			++pos;
		}
		const std::string key = ent.substr( start, pos - start );
		if ( key.rfind( "SET_", 0 ) == 0 ) {
			if ( !seenTable.insert( key ).second ) {
				fprintf( stderr, "duplicate setTable entry: %s\n", key.c_str() );
				++dupCount;
			}
		}
	}
	CHECK( dupCount == 0 );
	CHECK( seenTable.size() >= 190 );
	CHECK( seenTable.count( "SET_BEHAVIOR_STATE" ) == 1 );
	CHECK( seenTable.count( "SET_FACE_MOVE_DIR" ) == 1 );
	CHECK( seenTable.count( "SET_HOLOGRAM" ) == 1 );
	CHECK( seenTable.count( "SET_SPAWN_NPC" ) == 1 );
	// Pruned dead EF1/Voyager keys must stay gone.
	CHECK( seenTable.count( "SET_LCARSTEXT" ) == 0 );
	CHECK( seenTable.count( "SET_SCROLLTEXT" ) == 0 );
	CHECK( seenTable.count( "SET_TREASONED" ) == 0 );
	CHECK( seenTable.count( "SET_INTERFACE" ) == 0 );

	// 2. Verify zero Q3_* identifiers remain in any of the 4 DF3 script interface files.
	CHECK( !HasQ3Identifier( hdr ) );
	CHECK( !HasQ3Identifier( ent ) );
	CHECK( !HasQ3Identifier( cam ) );
	CHECK( !HasQ3Identifier( qry ) );

	// 3. Scan kSetDispatchEntries and verify every entry is unique and in setTable.
	const size_t tblPos = ent.find( "kSetDispatchEntries[]" );
	CHECK( tblPos != std::string::npos );
	if ( tblPos != std::string::npos ) {
		const size_t tblEnd = ent.find( "};", tblPos );
		CHECK( tblEnd != std::string::npos );
		std::set<std::string> seenDispatch;
		int dupDispatch = 0;
		size_t p = tblPos;
		while ( ( p = ent.find( "SET_", p ) ) != std::string::npos && p < tblEnd ) {
			const size_t start = p;
			while ( p < tblEnd && IsIdentChar( ent[p] ) ) {
				++p;
			}
			const std::string key = ent.substr( start, p - start );
			if ( !seenDispatch.insert( key ).second ) {
				fprintf( stderr, "duplicate kSetDispatchEntries entry: %s\n", key.c_str() );
				++dupDispatch;
			}
			CHECK( seenTable.count( key ) == 1 );
		}
		CHECK( dupDispatch == 0 );
		CHECK( seenDispatch.size() >= 190 );
	}
}

} // namespace

int main( int argc, char** argv )
{
	TestHelpers();
	if ( argc > 1 ) {
		TestSetTableInvariants( argv[1] );
	}
	if ( g_failures ) {
		fprintf( stderr, "df3_script_iface_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	printf( "df3_script_iface_test: %d checks passed\n", g_checks );
	return 0;
}
