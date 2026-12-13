/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

This file is part of DF3 Engine.

DF3 Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation -- version 2 only, not
"or any later version".

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// DET-10: unit tests for REPLAY-01 journal.dfr header validation,
// world CRC calculation, and desync reporting.

#include "../src/core/journal_tape.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

#define CHECK(cond, msg) do { \
	if (!(cond)) { \
		std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
		++g_failures; \
	} \
} while (0)

struct MemStream {
	std::vector<uint8_t> data;
	size_t pos = 0;

	bool write( const void *buf, size_t n ) {
		const auto *p = static_cast<const uint8_t *>( buf );
		data.insert( data.end(), p, p + n );
		return true;
	}

	bool read( void *buf, size_t n ) {
		if ( pos + n > data.size() ) {
			return false;
		}
		std::memcpy( buf, data.data() + pos, n );
		pos += n;
		return true;
	}
};

void TestCrc32StandardVector() {
	df3::Crc32 crc;
	const char *vec = "123456789";
	crc.update( vec, 9 );
	CHECK( crc.finish() == 0xCBF43926u, "IEEE CRC-32 test vector '123456789' must equal 0xCBF43926" );

	// -0.0f and +0.0f must hash identically so float sign-of-zero cannot cause false desyncs.
	df3::Crc32 a, b;
	a.updateFloat( 0.0f );
	b.updateFloat( -0.0f );
	CHECK( a.finish() == b.finish(), "-0.0f must canonicalize to +0.0f in world CRC" );
}

void TestHeaderRoundTripAndValidation() {
	df3::JournalHeader in;
	in.version = df3::DF3_JOURNAL_VERSION;
	in.hashStride = 20u;
	in.buildHash = "7a2b4433";
	in.gameId = "academy";
	in.argv = "+set com_game academy +set journal 1 +map yavin1b";

	MemStream ms;
	auto writer = [&ms]( const void *p, size_t n ) { return ms.write( p, n ); };
	auto reader = [&ms]( void *p, size_t n ) { return ms.read( p, n ); };

	CHECK( df3::WriteJournalHeader( writer, in ), "WriteJournalHeader must succeed" );

	df3::JournalHeader out;
	std::string err;
	CHECK( df3::ReadJournalHeader( reader, out, err ), "ReadJournalHeader must succeed" );
	CHECK( out.version == in.version, "version preserved" );
	CHECK( out.hashStride == in.hashStride, "hashStride preserved" );
	CHECK( out.buildHash == in.buildHash, "buildHash preserved" );
	CHECK( out.gameId == in.gameId, "gameId preserved" );
	CHECK( out.argv == in.argv, "argv preserved" );
	CHECK( ms.pos == ms.data.size(), "header consumed exact byte count" );

	CHECK( df3::ValidateJournalHeader( out, "7a2b4433", "academy", err ),
		"matching buildHash and gameId must validate" );

	CHECK( !df3::ValidateJournalHeader( out, "deadbeef", "academy", err ),
		"mismatched buildHash must fail validation" );
	CHECK( err.find( "7a2b4433" ) != std::string::npos && err.find( "deadbeef" ) != std::string::npos,
		"buildHash error must name both builds" );

	CHECK( !df3::ValidateJournalHeader( out, "7a2b4433", "outcast", err ),
		"mismatched gameId must fail validation" );
	CHECK( err.find( "academy" ) != std::string::npos && err.find( "outcast" ) != std::string::npos,
		"gameId error must name both games" );
}

void TestHeaderRejectsBadMagicVersionAndOversizedField() {
	std::string err;
	df3::JournalHeader out;

	// Bad magic (old DF3J format must be rejected cleanly).
	{
		MemStream ms;
		const char oldMagic[4] = { 'D', 'F', '3', 'J' };
		ms.write( oldMagic, 4 );
		auto reader = [&ms]( void *p, size_t n ) { return ms.read( p, n ); };
		CHECK( !df3::ReadJournalHeader( reader, out, err ), "old DF3J magic must be rejected" );
	}

	// Wrong version (including legacy version 2).
	{
		MemStream ms;
		ms.write( df3::DF3_JOURNAL_MAGIC, 4 );
		const uint8_t ver2[4] = { 2, 0, 0, 0 };
		ms.write( ver2, 4 );
		auto reader = [&ms]( void *p, size_t n ) { return ms.read( p, n ); };
		CHECK( !df3::ReadJournalHeader( reader, out, err ), "version 2 must be rejected" );
	}

	// Oversized buildHash length.
	{
		MemStream ms;
		ms.write( df3::DF3_JOURNAL_MAGIC, 4 );
		const uint8_t ver3[4] = { 3, 0, 0, 0 };
		const uint8_t stride[4] = { 20, 0, 0, 0 };
		const uint8_t huge[4] = { 0xFF, 0xFF, 0x00, 0x00 };
		ms.write( ver3, 4 );
		ms.write( stride, 4 );
		ms.write( huge, 4 );
		auto reader = [&ms]( void *p, size_t n ) { return ms.read( p, n ); };
		CHECK( !df3::ReadJournalHeader( reader, out, err ), "oversized buildHash must be rejected" );
	}
}

void TestWorldCrcRecordAndDesyncReport() {
	df3::JournalWorldCrc rec;
	rec.svTime = 5000004200000LL; // exceeds 32-bit signed range (5000004.2 seconds in usec)
	rec.tickIndex = 80;
	rec.crcPlayer = 0x11223344u;
	rec.crcEntities = 0x55667788u;
	rec.crcConfig = 0x99AABBCCu;
	rec.crcTotal = df3::CombineWorldCrc( rec.svTime, rec.crcPlayer, rec.crcEntities, rec.crcConfig );

	MemStream ms;
	auto writer = [&ms]( const void *p, size_t n ) { return ms.write( p, n ); };
	auto reader = [&ms]( void *p, size_t n ) { return ms.read( p, n ); };
	CHECK( df3::WriteJournalWorldCrcRecord( writer, rec ), "WriteJournalWorldCrcRecord must succeed" );

	uint8_t tag = 0;
	CHECK( reader( &tag, 1 ) && tag == df3::DF3_JREC_WORLD_CRC, "record tag must be DF3_JREC_WORLD_CRC" );

	df3::JournalWorldCrc readBack;
	CHECK( df3::ReadJournalWorldCrcPayload( reader, readBack ), "ReadJournalWorldCrcPayload must succeed" );
	CHECK( readBack.svTime == rec.svTime, "64-bit svTime must round-trip without 32-bit truncation" );

	std::string diff;
	CHECK( df3::CompareJournalWorldCrc( readBack, rec, "yavin1b", diff ), "identical world CRC must match" );

	df3::JournalWorldCrc mutated = rec;
	mutated.crcEntities ^= 0x00000001u;
	mutated.crcTotal = df3::CombineWorldCrc( mutated.svTime, mutated.crcPlayer, mutated.crcEntities, mutated.crcConfig );
	CHECK( !df3::CompareJournalWorldCrc( readBack, mutated, "yavin1b", diff ), "mutated entities CRC must fail" );
	CHECK( diff.find( "tick 80" ) != std::string::npos, "desync report must name tick" );
	CHECK( diff.find( "yavin1b" ) != std::string::npos, "desync report must name map" );
	CHECK( diff.find( "[entities]" ) != std::string::npos, "desync report must name differing world part" );

	// ENG-17 MS_COMPAT: exact ms multiples hash identically to pre-ENG-17 32-bit svTime;
	// non-multiples of 1000 us must be rejected.
	uint32_t compatCrc = 0;
	CHECK( df3::CombineWorldCrcMsCompat( 4200000LL, rec.crcPlayer, rec.crcEntities, rec.crcConfig, compatCrc ),
		"CombineWorldCrcMsCompat must accept exact multiple of 1000 us" );
	df3::Crc32 ref32;
	ref32.updateI32( 4200 );
	ref32.updateU32( rec.crcPlayer );
	ref32.updateU32( rec.crcEntities );
	ref32.updateU32( rec.crcConfig );
	CHECK( compatCrc == ref32.finish(), "CombineWorldCrcMsCompat must match pre-ENG-17 32-bit CRC" );
	CHECK( !df3::CombineWorldCrcMsCompat( 4200500LL, rec.crcPlayer, rec.crcEntities, rec.crcConfig, compatCrc ),
		"CombineWorldCrcMsCompat must reject non-multiple of 1000 us" );
}

} // namespace

int main() {
	TestCrc32StandardVector();
	TestHeaderRoundTripAndValidation();
	TestHeaderRejectsBadMagicVersionAndOversizedField();
	TestWorldCrcRecordAndDesyncReport();
	if ( g_failures > 0 ) {
		std::fprintf( stderr, "journal_tape_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "journal_tape_test: ok\n" );
	return 0;
}
