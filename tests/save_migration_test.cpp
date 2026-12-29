/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// SAV-22: Unit tests for forward-compatible savegame version checks,
// optional trailing chunk framing/skipping, and MAP-04 fog-of-war FOWM codec.

#include "core/saved_game_migration.h"

#include <cstdio>
#include <vector>

namespace {

int gFailures = 0;

void Check( bool cond, const char *msg ) {
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++gFailures;
	}
}

void TestVersionCompatibilityRange() {
	using namespace df3::save_migration;
	constexpr uint32_t kMin = 45;
	constexpr uint32_t kCur = 46;

	Check( CheckFormatVersion( 44, kMin, kCur ) == VersionCheck::TooOld, "v44 rejected as TooOld" );
	Check( CheckFormatVersion( 0, kMin, kCur ) == VersionCheck::TooOld, "v0 rejected as TooOld" );
	Check( CheckFormatVersion( 45, kMin, kCur ) == VersionCheck::Compatible, "v45 accepted in [45..46]" );
	Check( CheckFormatVersion( 46, kMin, kCur ) == VersionCheck::Compatible, "v46 accepted in [45..46]" );
	Check( CheckFormatVersion( 47, kMin, kCur ) == VersionCheck::TooNew, "v47 rejected as TooNew" );

	Check( NeedsMinorMigration( 45, kMin, kCur ), "v45 triggers minor migration notice" );
	Check( !NeedsMinorMigration( 46, kMin, kCur ), "v46 does not need migration" );
	Check( !NeedsMinorMigration( 44, kMin, kCur ), "v44 is below compat floor" );
}

void TestFogOfWarCodec() {
	using namespace df3::save_migration;

	// Empty (0 clusters) round-trips deterministically.
	std::vector<uint8_t> emptyPayload;
	EncodeFogOfWar( 0, nullptr, 0, emptyPayload );
	Check( emptyPayload.size() == kFowHeaderBytes, "0-cluster FOWM is exact 12-byte header" );
	uint32_t outClusters = 99;
	std::vector<uint8_t> outBits;
	Check( DecodeFogOfWar( emptyPayload.data(), emptyPayload.size(), outClusters, outBits ),
	       "Decode 0-cluster FOWM succeeds" );
	Check( outClusters == 0 && outBits.empty(), "0-cluster FOWM yields empty bitset" );

	// 13 clusters -> 2 bytes; upper 3 bits of byte 1 must be canonically zeroed.
	const uint8_t rawBits[2] = { 0xA5u, 0xFFu };
	std::vector<uint8_t> payload;
	EncodeFogOfWar( 13, rawBits, sizeof( rawBits ), payload );
	Check( payload.size() == kFowHeaderBytes + 2u, "13-cluster FOWM is 14 bytes" );
	Check( DecodeFogOfWar( payload.data(), payload.size(), outClusters, outBits ),
	       "Decode 13-cluster FOWM succeeds" );
	Check( outClusters == 13 && outBits.size() == 2 && outBits[0] == 0xA5u && outBits[1] == 0x1Fu,
	       "Trailing unused bits masked canonically to 0x1F" );

	// Re-encoding produces bit-identical bytes.
	std::vector<uint8_t> payload2;
	EncodeFogOfWar( outClusters, outBits.data(), outBits.size(), payload2 );
	Check( payload == payload2, "FOWM encode->decode->encode is byte-identical" );

	// Corrupt / malformed rejections.
	Check( !DecodeFogOfWar( payload.data(), payload.size() - 1, outClusters, outBits ),
	       "Truncated FOWM rejected" );
	auto badSchema = payload;
	badSchema[0] = 99;
	Check( !DecodeFogOfWar( badSchema.data(), badSchema.size(), outClusters, outBits ),
	       "Unknown FOWM schema version rejected" );
	auto badSize = payload;
	badSize[8] = 10; // claim 10 bitBytes while numClusters == 13 expects 2
	Check( !DecodeFogOfWar( badSize.data(), badSize.size(), outClusters, outBits ),
	       "Mismatched bitBytes rejected" );
	auto hugeClusters = emptyPayload;
	hugeClusters[4] = 0xFF; hugeClusters[5] = 0xFF; hugeClusters[6] = 0xFF; hugeClusters[7] = 0x7F;
	Check( !DecodeFogOfWar( hugeClusters.data(), hugeClusters.size(), outClusters, outBits ),
	       "Excessive cluster count rejected" );
}

} // namespace

int main() {
	TestVersionCompatibilityRange();
	TestFogOfWarCodec();

	if ( gFailures != 0 ) {
		std::fprintf( stderr, "save_migration_test: %d failure(s)\n", gFailures );
		return 1;
	}
	std::printf( "save_migration_test: PASS\n" );
	return 0;
}
