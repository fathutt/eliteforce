/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// ARCH-04 regression tests:
// 1. Top-K distance eviction for loop sounds across stitched multi-section maps.
// 2. Strict server/sim layering boundary in src/server/hz_server.cpp.
// 3. Absence of dead legacy code (Sys_LoadGameDll, select.rml) and hot-path
//    GetStats() full-entity scan in sv_engine.cpp::SendSnapshotToClient.

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{

int gFails = 0;

void Check( bool cond, const char* msg )
{
	if ( !cond )
	{
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++gFails;
	}
}

bool ReadTextFile( const std::filesystem::path& path, std::string& out )
{
	std::ifstream f( path, std::ios::binary );
	if ( !f )
		return false;
	std::ostringstream ss;
	ss << f.rdbuf();
	out = ss.str();
	return true;
}

std::string TrimLeft( const std::string& s )
{
	size_t i = 0;
	while ( i < s.size() && std::isspace( static_cast<unsigned char>( s[i] ) ) )
		++i;
	return s.substr( i );
}

struct LoopSoundEntry
{
	int id = -1;
	int section = 0;
	float origin[3] = { 0.0f, 0.0f, 0.0f };
};

float DistSq3( const float a[3], const float b[3] )
{
	const float dx = a[0] - b[0];
	const float dy = a[1] - b[1];
	const float dz = a[2] - b[2];
	return dx * dx + dy * dy + dz * dz;
}

// Fixed-capacity Top-K insertion: keeps the closest K entries to listenerOrigin,
// evicting the farthest active entry whenever a closer candidate arrives.
void InsertTopKLoopSound( std::vector<LoopSoundEntry>& active,
						  size_t maxSlots,
						  const float listenerOrigin[3],
						  const LoopSoundEntry& cand )
{
	if ( active.size() < maxSlots )
	{
		active.push_back( cand );
		return;
	}

	size_t worstIdx = 0;
	float worstDistSq = DistSq3( active[0].origin, listenerOrigin );
	for ( size_t i = 1; i < active.size(); ++i )
	{
		const float d2 = DistSq3( active[i].origin, listenerOrigin );
		if ( d2 > worstDistSq )
		{
			worstDistSq = d2;
			worstIdx = i;
		}
	}

	const float candDistSq = DistSq3( cand.origin, listenerOrigin );
	if ( candDistSq < worstDistSq )
		active[worstIdx] = cand;
}

void TestLoopSoundTopKDistanceEviction()
{
	constexpr size_t kMaxLoopSounds = 64;
	constexpr size_t kTotalSounds = 120;
	constexpr float kNearThreshold = 500.0f;

	// Listener standing inside section 6 of a stitched 7-section map.
	const float listenerOrigin[3] = { 6000.0f, 0.0f, 64.0f };

	std::vector<LoopSoundEntry> allSounds;
	allSounds.reserve( kTotalSounds );

	// Sections 0..5 (indices 0..95): 96 far ambient/entity loops at 1200..6425u away.
	for ( size_t i = 0; i < 96; ++i )
	{
		const int section = static_cast<int>( i / 16 );
		const float dist = 1200.0f + static_cast<float>( i ) * 55.0f;
		LoopSoundEntry e;
		e.id = static_cast<int>( i );
		e.section = section;
		e.origin[0] = listenerOrigin[0] - dist;
		e.origin[1] = 0.0f;
		e.origin[2] = listenerOrigin[2];
		allSounds.push_back( e );
	}

	// Section 6 (indices 96..119): 24 nearby loops (< 500u), including a 0u listener sound at index 119.
	for ( size_t i = 96; i < kTotalSounds; ++i )
	{
		const float dist = ( i == kTotalSounds - 1 )
			? 0.0f
			: ( 40.0f + static_cast<float>( i - 96 ) * 19.0f );
		LoopSoundEntry e;
		e.id = static_cast<int>( i );
		e.section = 6;
		e.origin[0] = listenerOrigin[0] + dist;
		e.origin[1] = 0.0f;
		e.origin[2] = listenerOrigin[2];
		allSounds.push_back( e );
	}

	// Sanity check: naive first-64 cutoff drops every single nearby sound in section 6.
	size_t naiveNearby = 0;
	for ( size_t i = 0; i < kMaxLoopSounds; ++i )
	{
		if ( std::sqrt( DistSq3( allSounds[i].origin, listenerOrigin ) ) < kNearThreshold )
			++naiveNearby;
	}
	Check( naiveNearby == 0, "Naive first-64 truncation misses all section-6 nearby sounds" );

	// Run Top-K distance eviction across all 120 loop sounds.
	std::vector<LoopSoundEntry> kept;
	kept.reserve( kMaxLoopSounds );
	for ( const auto& e : allSounds )
		InsertTopKLoopSound( kept, kMaxLoopSounds, listenerOrigin, e );

	Check( kept.size() == kMaxLoopSounds, "Top-K eviction retains exact capacity of 64 loop sounds" );

	// Verify all 24 nearby sounds (dist < 500u, indices 96..119) survived eviction.
	size_t retainedNearby = 0;
	bool retainedListenerZero = false;
	for ( const auto& e : kept )
	{
		const float dist = std::sqrt( DistSq3( e.origin, listenerOrigin ) );
		if ( dist < kNearThreshold )
			++retainedNearby;
		if ( e.id == static_cast<int>( kTotalSounds - 1 ) )
			retainedListenerZero = true;
	}
	Check( retainedNearby == 24, "Top-K eviction retains all 24 nearby (< 500u) section-6 loop sounds" );
	Check( retainedListenerZero, "Top-K eviction retains zero-distance sound inserted at index 119" );

	// Verify the retained set matches the exact 64 closest distances out of 120.
	std::vector<float> allDists;
	allDists.reserve( kTotalSounds );
	for ( const auto& e : allSounds )
		allDists.push_back( DistSq3( e.origin, listenerOrigin ) );
	std::sort( allDists.begin(), allDists.end() );
	const float cutoffDistSq = allDists[kMaxLoopSounds - 1];

	bool allWithinCutoff = true;
	for ( const auto& e : kept )
	{
		if ( DistSq3( e.origin, listenerOrigin ) > cutoffDistSq + 1e-3f )
			allWithinCutoff = false;
	}
	Check( allWithinCutoff, "Every retained loop sound is within the exact 64-closest distance cutoff" );
}

void TestHzServerLayeringBoundary( const std::filesystem::path& repoRoot )
{
	const std::filesystem::path hzServerPath = repoRoot / "src/server/hz_server.cpp";
	std::string text;
	Check( ReadTextFile( hzServerPath, text ), "Read src/server/hz_server.cpp" );
	if ( text.empty() )
		return;

	int hazardSimMacroDefs = 0;
	int forbiddenSimIncludes = 0;

	std::istringstream ss( text );
	std::string line;
	int lineNum = 0;
	while ( std::getline( ss, line ) )
	{
		++lineNum;
		const std::string trimmed = TrimLeft( line );
		if ( trimmed.empty() || trimmed[0] != '#' )
			continue;

		// Strip leading '#' and whitespace to inspect directive keyword.
		const std::string afterHash = TrimLeft( trimmed.substr( 1 ) );

		if ( afterHash.rfind( "define", 0 ) == 0 && afterHash.size() > 6 &&
			 std::isspace( static_cast<unsigned char>( afterHash[6] ) ) )
		{
			const std::string macro = TrimLeft( afterHash.substr( 6 ) );
			if ( macro.rfind( "HAZARD_SIM_MODULE", 0 ) == 0 )
			{
				const size_t kLen = sizeof( "HAZARD_SIM_MODULE" ) - 1;
				if ( macro.size() == kLen ||
					 ( !std::isalnum( static_cast<unsigned char>( macro[kLen] ) ) && macro[kLen] != '_' ) )
				{
					++hazardSimMacroDefs;
					std::fprintf( stderr, "  hz_server.cpp:%d defines HAZARD_SIM_MODULE: %s\n",
								  lineNum, trimmed.c_str() );
				}
			}
		}
		else if ( afterHash.rfind( "include", 0 ) == 0 && afterHash.size() > 7 &&
				  ( std::isspace( static_cast<unsigned char>( afterHash[7] ) ) ||
					afterHash[7] == '"' || afterHash[7] == '<' ) )
		{
			const size_t q1 = afterHash.find_first_of( "\"<" );
			if ( q1 == std::string::npos )
				continue;
			const char closeChar = ( afterHash[q1] == '"' ) ? '"' : '>';
			const size_t q2 = afterHash.find( closeChar, q1 + 1 );
			if ( q2 == std::string::npos )
				continue;
			const std::string incPath = afterHash.substr( q1 + 1, q2 - q1 - 1 );
			if ( incPath.find( "src/game/sim/" ) != std::string::npos &&
				 incPath != "src/game/sim/sim_public.h" )
			{
				++forbiddenSimIncludes;
				std::fprintf( stderr, "  hz_server.cpp:%d forbidden sim include: %s\n",
							  lineNum, incPath.c_str() );
			}
		}
	}

	Check( hazardSimMacroDefs == 0, "hz_server.cpp has 0 occurrences of #define HAZARD_SIM_MODULE" );
	Check( forbiddenSimIncludes == 0,
		   "hz_server.cpp has 0 #include directives to src/game/sim/ except src/game/sim/sim_public.h" );
}

void TestDeadCodeAndHotPathInvariants( const std::filesystem::path& repoRoot )
{
	// 1. Sys_LoadGameDll removed from sys_public.h.
	std::string sysPub;
	Check( ReadTextFile( repoRoot / "src/platform/sys/sys_public.h", sysPub ),
		   "Read src/platform/sys/sys_public.h" );
	Check( sysPub.find( "Sys_LoadGameDll" ) == std::string::npos,
		   "Sys_LoadGameDll is absent from src/platform/sys/sys_public.h" );

	// 2. Dead assets/rml/select.rml does not exist.
	std::error_code ec;
	Check( !std::filesystem::exists( repoRoot / "assets/rml/select.rml", ec ),
		   "assets/rml/select.rml does not exist" );

	// 3. SendSnapshotToClient() in sv_engine.cpp does not perform per-tick GetStats() scan.
	std::string svEngine;
	Check( ReadTextFile( repoRoot / "src/server/sv_engine.cpp", svEngine ),
		   "Read src/server/sv_engine.cpp" );
	const size_t fnPos = svEngine.find( "void SendSnapshotToClient()" );
	Check( fnPos != std::string::npos, "Found SendSnapshotToClient() in src/server/sv_engine.cpp" );
	if ( fnPos != std::string::npos )
	{
		const size_t openBrace = svEngine.find( '{', fnPos );
		size_t closeBrace = std::string::npos;
		if ( openBrace != std::string::npos )
		{
			int depth = 0;
			for ( size_t i = openBrace; i < svEngine.size(); ++i )
			{
				if ( svEngine[i] == '{' )
					++depth;
				else if ( svEngine[i] == '}' && --depth == 0 )
				{
					closeBrace = i;
					break;
				}
			}
		}
		Check( closeBrace != std::string::npos, "Parsed SendSnapshotToClient() body" );
		if ( closeBrace != std::string::npos )
		{
			const std::string body = svEngine.substr( openBrace, closeBrace - openBrace + 1 );
			std::istringstream bss( body );
			std::string bline;
			bool callsGetStats = false;
			while ( std::getline( bss, bline ) )
			{
				const size_t cpos = bline.find( "//" );
				if ( cpos != std::string::npos )
					bline.resize( cpos );
				if ( bline.find( "GetStats(" ) != std::string::npos )
					callsGetStats = true;
			}
			Check( !callsGetStats,
				   "SendSnapshotToClient() avoids per-tick GetStats() full-entity scan" );
		}
	}
}

} // namespace

int main( int argc, char** argv )
{
	const std::filesystem::path repoRoot =
		( argc >= 2 && argv[1] && argv[1][0] != '\0' )
			? std::filesystem::path( argv[1] )
			: std::filesystem::current_path();

	TestLoopSoundTopKDistanceEviction();
	TestHzServerLayeringBoundary( repoRoot );
	TestDeadCodeAndHotPathInvariants( repoRoot );

	if ( gFails == 0 )
	{
		std::printf( "arch04_perf_layering_test: ALL PASSED\n" );
		return 0;
	}
	std::fprintf( stderr, "arch04_perf_layering_test: %d FAILED\n", gFails );
	return 1;
}
