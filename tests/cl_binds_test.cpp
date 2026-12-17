/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Ratchet test for DF-Shared-Default-Controls.md applied to cl_binds.cpp (UI-91).

#include "client/client.h"
#include "client/cl_binds.h"
#include "core/game_desc.h"

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>

static df3GameDesc_t g_fakeDesc = {};

const df3GameDesc_t *DF3_GameDesc( void ) { return &g_fakeDesc; }

static std::map<std::string, int> g_nameToKey;
static std::map<int, std::string> g_keyToBind;
static int g_nextFakeKey = 10;

int Key_StringToKeynum( char *str )
{
	if ( !str || !str[0] ) {
		return -1;
	}
	std::string up;
	for ( const char *p = str; *p; ++p ) {
		up.push_back( (char)std::toupper( (unsigned char)*p ) );
	}
	auto it = g_nameToKey.find( up );
	if ( it == g_nameToKey.end() ) {
		int id = g_nextFakeKey++;
		g_nameToKey[up] = id;
		return id;
	}
	return it->second;
}

void Key_SetBinding( int keynum, const char *binding )
{
	if ( !binding || !binding[0] ) {
		g_keyToBind.erase( keynum );
	} else {
		g_keyToBind[keynum] = binding;
	}
}

const char *Key_GetBinding( int keynum )
{
	auto it = g_keyToBind.find( keynum );
	return ( it != g_keyToBind.end() ) ? it->second.c_str() : "";
}

const char *Key_KeynumToString( int keynum )
{
	for ( const auto &kv : g_nameToKey ) {
		if ( kv.second == keynum ) {
			return kv.first.c_str();
		}
	}
	return "";
}

qboolean SE_HasString( const char * ) { return qfalse; }
const char *SE_GetString( const char * ) { return ""; }
void Com_Printf( const char *, ... ) {}

namespace {

int g_failures = 0;

void Fail( const char *msg )
{
	std::fprintf( stderr, "FAIL: %s\n", msg );
	g_failures++;
}

std::string Upper( const char *s )
{
	std::string out;
	if ( !s ) return out;
	for ( const char *p = s; *p; ++p ) {
		out.push_back( (char)std::toupper( (unsigned char)*p ) );
	}
	return out;
}

uint64_t Fnv1aUpdate( uint64_t h, const char *s )
{
	if ( s ) {
		for ( const unsigned char *p = (const unsigned char *)s; *p; ++p ) {
			h ^= (uint64_t)*p;
			h *= 1099511628211ULL;
		}
	}
	h ^= 0xFFu;
	h *= 1099511628211ULL;
	return h;
}

uint64_t HashActiveTable( void )
{
	uint64_t h = 14695981039346656037ULL;
	const int n = UI_BindCount();
	for ( int i = 0; i < n; ++i ) {
		const uiBind_t *b = UI_BindAt( i );
		h = Fnv1aUpdate( h, b->command );
		h = Fnv1aUpdate( h, b->key1 ? b->key1 : "" );
		h = Fnv1aUpdate( h, b->key2 ? b->key2 : "" );
	}
	return h;
}

const uiBind_t *FindBind( const char *cmd )
{
	for ( int i = 0; i < UI_BindCount(); ++i ) {
		const uiBind_t *b = UI_BindAt( i );
		if ( !std::strcmp( b->command, cmd ) ) {
			return b;
		}
	}
	return nullptr;
}

void ExpectBind( const char *cmd, const char *k1, const char *k2 )
{
	const uiBind_t *b = FindBind( cmd );
	if ( !b ) {
		std::fprintf( stderr, "FAIL: missing command '%s'\n", cmd );
		g_failures++;
		return;
	}
	const std::string got1 = b->key1 ? b->key1 : "";
	const std::string got2 = b->key2 ? b->key2 : "";
	const std::string exp1 = k1 ? k1 : "";
	const std::string exp2 = k2 ? k2 : "";
	if ( got1 != exp1 || got2 != exp2 ) {
		std::fprintf( stderr, "FAIL: '%s' keys=(%s,%s) expected=(%s,%s)\n",
			cmd, got1.c_str(), got2.c_str(), exp1.c_str(), exp2.c_str() );
		g_failures++;
	}
}

void CheckInvariantsForGame( const char *gameName )
{
	static const char *const kForbidden[] = {
		"V", "ALT", "CAPSLOCK", "T",
		"UPARROW", "DOWNARROW", "LEFTARROW", "RIGHTARROW",
		"PGUP", "PGDN", "END", "/"
	};

	std::set<std::string> seen;
	for ( int i = 0; i < UI_BindCount(); ++i ) {
		const uiBind_t *b = UI_BindAt( i );
		const char *keys[2] = { b->key1, b->key2 };
		for ( const char *k : keys ) {
			if ( !k || !k[0] ) continue;
			const std::string up = Upper( k );
			if ( !seen.insert( up ).second ) {
				std::fprintf( stderr, "FAIL [%s]: duplicate default key '%s' on '%s'\n",
					gameName, k, b->command );
				g_failures++;
			}
			if ( up.rfind( "KP_", 0 ) == 0 ) {
				std::fprintf( stderr, "FAIL [%s]: numpad key '%s' bound on '%s'\n",
					gameName, k, b->command );
				g_failures++;
			}
			for ( const char *f : kForbidden ) {
				if ( up == f ) {
					std::fprintf( stderr, "FAIL [%s]: forbidden/reserved key '%s' bound on '%s'\n",
						gameName, k, b->command );
					g_failures++;
				}
			}
		}
	}

	// Shared DF-Shared-Default-Controls.md named assertions.
	ExpectBind( "+forward", "w", nullptr );
	ExpectBind( "+back", "s", nullptr );
	ExpectBind( "+moveleft", "a", nullptr );
	ExpectBind( "+moveright", "d", nullptr );
	ExpectBind( "+moveup", "SPACE", nullptr );
	ExpectBind( "+movedown", "CTRL", nullptr );
	ExpectBind( "+speed", "SHIFT", nullptr );
	ExpectBind( "+attack", "MOUSE1", nullptr );
	ExpectBind( "+altattack", "MOUSE2", nullptr );
	ExpectBind( "+use", "f", nullptr );
	ExpectBind( "+useforce", "e", nullptr );
	ExpectBind( "forceprev", "1", nullptr );
	ExpectBind( "forcenext", "3", nullptr );
	ExpectBind( "force_heal", nullptr, nullptr );
	ExpectBind( "+weaponwheel", "q", nullptr );
	ExpectBind( "weapnext", "MWHEELDOWN", nullptr );
	ExpectBind( "weapprev", "MWHEELUP", nullptr );
	ExpectBind( "weapon 0", nullptr, nullptr );
	ExpectBind( "weapon 1", nullptr, nullptr );
	ExpectBind( "weapon 2", "2", nullptr );
	ExpectBind( "weapon 3", nullptr, nullptr );
	ExpectBind( "weapon 4", "4", nullptr );
	ExpectBind( "invnext", "r", "]" );
	ExpectBind( "invprev", "[", nullptr );
	ExpectBind( "invuse", "ENTER", nullptr );
	ExpectBind( "use_bacta", "x", nullptr );
	ExpectBind( "use_lightamp_goggles", "n", nullptr );
	ExpectBind( "datapad", "TAB", "m" );

	// Verify UI_BindApplyDefaults populates bindings cleanly.
	g_keyToBind.clear();
	UI_BindApplyDefaults();
	const int f5 = Key_StringToKeynum( (char *)"F5" );
	if ( !Key_GetBinding( f5 )[0] ) {
		Fail( "F5 not bound after UI_BindApplyDefaults" );
	}
}

} // namespace

int main()
{
	// Jedi Academy view
	g_fakeDesc.loaded = qtrue;
	g_fakeDesc.legacyBinds = qfalse;
	CheckInvariantsForGame( "JA" );
	ExpectBind( "save quick", "F5", nullptr );
	ExpectBind( "load quick", "F9", nullptr );
	const uint64_t jaHash = HashActiveTable();

	// Jedi Outcast view
	g_fakeDesc.legacyBinds = qtrue;
	CheckInvariantsForGame( "JO" );
	ExpectBind( "save quik*", "F5", nullptr );
	ExpectBind( "load quik", "F9", nullptr );
	const uint64_t joHash = HashActiveTable();

	// Ratchet hashes (recorded in UI-91, updated in UI-19 for +weaponwheel on Q).
	constexpr uint64_t kExpectedJaHash = 0x3f7ce9a37ce7eae9ULL;
	constexpr uint64_t kExpectedJoHash = 0xd0eb90c3be005f00ULL;
	std::printf( "cl_binds_test: ja_hash=0x%016llx jo_hash=0x%016llx\n",
		(unsigned long long)jaHash, (unsigned long long)joHash );
	if ( jaHash != kExpectedJaHash ) {
		std::fprintf( stderr, "FAIL: JA table hash drifted: got=0x%016llx expected=0x%016llx\n",
			(unsigned long long)jaHash, (unsigned long long)kExpectedJaHash );
		g_failures++;
	}
	if ( joHash != kExpectedJoHash ) {
		std::fprintf( stderr, "FAIL: JO table hash drifted: got=0x%016llx expected=0x%016llx\n",
			(unsigned long long)joHash, (unsigned long long)kExpectedJoHash );
		g_failures++;
	}

	if ( g_failures ) {
		std::fprintf( stderr, "cl_binds_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "cl_binds_test: OK\n" );
	return 0;
}
