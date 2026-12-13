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

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

// REPLAY-01 / DET-10 / ENG-17: binary little-endian tape header and periodic world CRC.
//
// File layout for journal.dfr (version 3, no backward compatibility):
//   Header:
//     magic[4]      = "DF3R"
//     version       = u32 LE (3)
//     hashStride    = u32 LE (server ticks between world CRC records; 0 = off)
//     buildHash     = u32 LE length + UTF-8 bytes (GIT_TAG)
//     gameId        = u32 LE length + UTF-8 bytes ("academy" | "outcast")
//     argv          = u32 LE length + UTF-8 bytes (startup commandLine)
//   Seed:
//     engineSeed    = i32 LE (written/read by Com_JournalSeed)
//   Stream of tagged records until EOF:
//     tag = 1 (DF3_JREC_EVENT):     i64 LE evTime + 4 x i32 LE + evPtrLength bytes
//     tag = 2 (DF3_JREC_WORLD_CRC): i64 LE svTimeUs + u32 LE tickIndex +
//                                   4 x u32 LE (total, player, entities, config)
namespace df3 {

constexpr char DF3_JOURNAL_MAGIC[4] = { 'D', 'F', '3', 'R' };
constexpr uint32_t DF3_JOURNAL_VERSION = 3u;
constexpr uint32_t DF3_JOURNAL_DEFAULT_HASH_STRIDE = 20u;

constexpr uint32_t DF3_JOURNAL_MAX_BUILD_LEN = 256u;
constexpr uint32_t DF3_JOURNAL_MAX_GAME_LEN = 64u;
constexpr uint32_t DF3_JOURNAL_MAX_ARGV_LEN = 16384u;

constexpr uint8_t DF3_JREC_EVENT = 1u;
constexpr uint8_t DF3_JREC_WORLD_CRC = 2u;

struct JournalHeader {
	uint32_t version = DF3_JOURNAL_VERSION;
	uint32_t hashStride = DF3_JOURNAL_DEFAULT_HASH_STRIDE;
	std::string buildHash;
	std::string gameId;
	std::string argv;
};

struct JournalWorldCrc {
	int64_t svTime = 0;
	uint32_t tickIndex = 0;
	uint32_t crcTotal = 0;
	uint32_t crcPlayer = 0;
	uint32_t crcEntities = 0;
	uint32_t crcConfig = 0;
};

// Standard IEEE 802.3 CRC-32 (polynomial 0xEDB88320), portable and deterministic.
class Crc32 {
public:
	Crc32() : state_( 0xFFFFFFFFu ) {}

	void update( const void *data, size_t len ) {
		const auto *bytes = static_cast<const uint8_t *>( data );
		uint32_t crc = state_;
		for ( size_t i = 0; i < len; ++i ) {
			crc ^= bytes[i];
			for ( int bit = 0; bit < 8; ++bit ) {
				const uint32_t mask = static_cast<uint32_t>( -static_cast<int32_t>( crc & 1u ) );
				crc = ( crc >> 1 ) ^ ( 0xEDB88320u & mask );
			}
		}
		state_ = crc;
	}

	void updateU8( uint8_t v ) {
		update( &v, 1 );
	}

	void updateU32( uint32_t v ) {
		const uint8_t le[4] = {
			static_cast<uint8_t>( v & 0xFFu ),
			static_cast<uint8_t>( ( v >> 8 ) & 0xFFu ),
			static_cast<uint8_t>( ( v >> 16 ) & 0xFFu ),
			static_cast<uint8_t>( ( v >> 24 ) & 0xFFu )
		};
		update( le, 4 );
	}

	void updateI32( int32_t v ) {
		updateU32( static_cast<uint32_t>( v ) );
	}

	void updateU64( uint64_t v ) {
		const uint8_t le[8] = {
			static_cast<uint8_t>( v & 0xFFu ),
			static_cast<uint8_t>( ( v >> 8 ) & 0xFFu ),
			static_cast<uint8_t>( ( v >> 16 ) & 0xFFu ),
			static_cast<uint8_t>( ( v >> 24 ) & 0xFFu ),
			static_cast<uint8_t>( ( v >> 32 ) & 0xFFu ),
			static_cast<uint8_t>( ( v >> 40 ) & 0xFFu ),
			static_cast<uint8_t>( ( v >> 48 ) & 0xFFu ),
			static_cast<uint8_t>( ( v >> 56 ) & 0xFFu )
		};
		update( le, 8 );
	}

	void updateI64( int64_t v ) {
		updateU64( static_cast<uint64_t>( v ) );
	}

	void updateFloat( float f ) {
		uint32_t bits = 0;
		if ( std::isnan( f ) ) {
			bits = 0x7FC00000u;
		} else {
			if ( f == 0.0f ) {
				f = 0.0f; // canonicalize -0.0f to +0.0f
			}
			std::memcpy( &bits, &f, sizeof( bits ) );
		}
		updateU32( bits );
	}

	void updateVec3( const float v[3] ) {
		updateFloat( v[0] );
		updateFloat( v[1] );
		updateFloat( v[2] );
	}

	void updateString( const char *s ) {
		if ( !s ) {
			updateU32( 0u );
			return;
		}
		const size_t len = std::strlen( s );
		updateU32( static_cast<uint32_t>( len ) );
		if ( len > 0 ) {
			update( s, len );
		}
	}

	uint32_t finish() const {
		return state_ ^ 0xFFFFFFFFu;
	}

private:
	uint32_t state_;
};

inline uint32_t CombineWorldCrc( int64_t svTime, uint32_t crcPlayer, uint32_t crcEntities, uint32_t crcConfig ) {
	Crc32 total;
	total.updateI64( svTime );
	total.updateU32( crcPlayer );
	total.updateU32( crcEntities );
	total.updateU32( crcConfig );
	return total.finish();
}

// Temporary ENG-17 verification shim (removed in ENG-13): verifies svTime is an
// exact multiple of 1000 us and hashes svTime / 1000 at pre-ENG-17 32-bit width.
inline bool CombineWorldCrcMsCompat( int64_t svTime, uint32_t crcPlayer, uint32_t crcEntities, uint32_t crcConfig, uint32_t &outTotal ) {
	if ( ( svTime % 1000LL ) != 0 ) {
		return false;
	}
	Crc32 total;
	total.updateI32( static_cast<int32_t>( svTime / 1000LL ) );
	total.updateU32( crcPlayer );
	total.updateU32( crcEntities );
	total.updateU32( crcConfig );
	outTotal = total.finish();
	return true;
}

namespace detail {

template <typename WriteFn>
inline bool WriteU32LE( WriteFn &&writeFn, uint32_t v ) {
	const uint8_t le[4] = {
		static_cast<uint8_t>( v & 0xFFu ),
		static_cast<uint8_t>( ( v >> 8 ) & 0xFFu ),
		static_cast<uint8_t>( ( v >> 16 ) & 0xFFu ),
		static_cast<uint8_t>( ( v >> 24 ) & 0xFFu )
	};
	return writeFn( le, 4 );
}

template <typename ReadFn>
inline bool ReadU32LE( ReadFn &&readFn, uint32_t &out ) {
	uint8_t le[4];
	if ( !readFn( le, 4 ) ) {
		return false;
	}
	out = static_cast<uint32_t>( le[0] )
		| ( static_cast<uint32_t>( le[1] ) << 8 )
		| ( static_cast<uint32_t>( le[2] ) << 16 )
		| ( static_cast<uint32_t>( le[3] ) << 24 );
	return true;
}

template <typename WriteFn>
inline bool WriteU64LE( WriteFn &&writeFn, uint64_t v ) {
	const uint8_t le[8] = {
		static_cast<uint8_t>( v & 0xFFu ),
		static_cast<uint8_t>( ( v >> 8 ) & 0xFFu ),
		static_cast<uint8_t>( ( v >> 16 ) & 0xFFu ),
		static_cast<uint8_t>( ( v >> 24 ) & 0xFFu ),
		static_cast<uint8_t>( ( v >> 32 ) & 0xFFu ),
		static_cast<uint8_t>( ( v >> 40 ) & 0xFFu ),
		static_cast<uint8_t>( ( v >> 48 ) & 0xFFu ),
		static_cast<uint8_t>( ( v >> 56 ) & 0xFFu )
	};
	return writeFn( le, 8 );
}

template <typename ReadFn>
inline bool ReadU64LE( ReadFn &&readFn, uint64_t &out ) {
	uint8_t le[8];
	if ( !readFn( le, 8 ) ) {
		return false;
	}
	out = static_cast<uint64_t>( le[0] )
		| ( static_cast<uint64_t>( le[1] ) << 8 )
		| ( static_cast<uint64_t>( le[2] ) << 16 )
		| ( static_cast<uint64_t>( le[3] ) << 24 )
		| ( static_cast<uint64_t>( le[4] ) << 32 )
		| ( static_cast<uint64_t>( le[5] ) << 40 )
		| ( static_cast<uint64_t>( le[6] ) << 48 )
		| ( static_cast<uint64_t>( le[7] ) << 56 );
	return true;
}

template <typename WriteFn>
inline bool WriteSizedString( WriteFn &&writeFn, const std::string &s, uint32_t maxLen ) {
	const uint32_t len = static_cast<uint32_t>( s.size() > maxLen ? maxLen : s.size() );
	if ( !WriteU32LE( writeFn, len ) ) {
		return false;
	}
	if ( len > 0 && !writeFn( s.data(), len ) ) {
		return false;
	}
	return true;
}

template <typename ReadFn>
inline bool ReadSizedString( ReadFn &&readFn, std::string &out, uint32_t maxLen, const char *fieldName, std::string &errOut ) {
	uint32_t len = 0;
	if ( !ReadU32LE( readFn, len ) ) {
		errOut = std::string( "truncated header while reading " ) + fieldName + " length";
		return false;
	}
	if ( len > maxLen ) {
		char buf[128];
		std::snprintf( buf, sizeof( buf ), "header field %s length %u exceeds limit %u", fieldName, len, maxLen );
		errOut = buf;
		return false;
	}
	out.assign( len, '\0' );
	if ( len > 0 && !readFn( &out[0], len ) ) {
		errOut = std::string( "truncated header while reading " ) + fieldName + " bytes";
		return false;
	}
	return true;
}

} // namespace detail

template <typename WriteFn>
inline bool WriteJournalHeader( WriteFn &&writeFn, const JournalHeader &hdr ) {
	if ( !writeFn( DF3_JOURNAL_MAGIC, 4 ) ) {
		return false;
	}
	if ( !detail::WriteU32LE( writeFn, hdr.version ) ) {
		return false;
	}
	if ( !detail::WriteU32LE( writeFn, hdr.hashStride ) ) {
		return false;
	}
	if ( !detail::WriteSizedString( writeFn, hdr.buildHash, DF3_JOURNAL_MAX_BUILD_LEN ) ) {
		return false;
	}
	if ( !detail::WriteSizedString( writeFn, hdr.gameId, DF3_JOURNAL_MAX_GAME_LEN ) ) {
		return false;
	}
	if ( !detail::WriteSizedString( writeFn, hdr.argv, DF3_JOURNAL_MAX_ARGV_LEN ) ) {
		return false;
	}
	return true;
}

template <typename ReadFn>
inline bool ReadJournalHeader( ReadFn &&readFn, JournalHeader &out, std::string &errOut ) {
	char magic[4];
	if ( !readFn( magic, 4 ) || std::memcmp( magic, DF3_JOURNAL_MAGIC, 4 ) != 0 ) {
		errOut = "journal.dfr is not a DF3R tape";
		return false;
	}
	if ( !detail::ReadU32LE( readFn, out.version ) ) {
		errOut = "truncated header while reading version";
		return false;
	}
	if ( out.version != DF3_JOURNAL_VERSION ) {
		char buf[96];
		std::snprintf( buf, sizeof( buf ), "journal.dfr version %u does not match expected version %u",
			out.version, DF3_JOURNAL_VERSION );
		errOut = buf;
		return false;
	}
	if ( !detail::ReadU32LE( readFn, out.hashStride ) ) {
		errOut = "truncated header while reading hashStride";
		return false;
	}
	if ( !detail::ReadSizedString( readFn, out.buildHash, DF3_JOURNAL_MAX_BUILD_LEN, "buildHash", errOut ) ) {
		return false;
	}
	if ( !detail::ReadSizedString( readFn, out.gameId, DF3_JOURNAL_MAX_GAME_LEN, "gameId", errOut ) ) {
		return false;
	}
	if ( !detail::ReadSizedString( readFn, out.argv, DF3_JOURNAL_MAX_ARGV_LEN, "argv", errOut ) ) {
		return false;
	}
	return true;
}

inline bool ValidateJournalHeader( const JournalHeader &taped,
	const std::string &runningBuild,
	const std::string &runningGame,
	std::string &errOut ) {
	if ( taped.version != DF3_JOURNAL_VERSION ) {
		char buf[96];
		std::snprintf( buf, sizeof( buf ), "tape version %u does not match expected %u",
			taped.version, DF3_JOURNAL_VERSION );
		errOut = buf;
		return false;
	}
	if ( taped.buildHash.empty() || taped.buildHash != runningBuild ) {
		errOut = "tape build \"" + taped.buildHash + "\" does not match running build \"" + runningBuild + "\"";
		return false;
	}
	if ( taped.gameId.empty() || taped.gameId != runningGame ) {
		errOut = "tape game \"" + taped.gameId + "\" does not match running game \"" + runningGame + "\"";
		return false;
	}
	return true;
}

template <typename WriteFn>
inline bool WriteJournalWorldCrcRecord( WriteFn &&writeFn, const JournalWorldCrc &rec ) {
	const uint8_t tag = DF3_JREC_WORLD_CRC;
	return writeFn( &tag, 1 )
		&& detail::WriteU64LE( writeFn, static_cast<uint64_t>( rec.svTime ) )
		&& detail::WriteU32LE( writeFn, rec.tickIndex )
		&& detail::WriteU32LE( writeFn, rec.crcTotal )
		&& detail::WriteU32LE( writeFn, rec.crcPlayer )
		&& detail::WriteU32LE( writeFn, rec.crcEntities )
		&& detail::WriteU32LE( writeFn, rec.crcConfig );
}

template <typename ReadFn>
inline bool ReadJournalWorldCrcPayload( ReadFn &&readFn, JournalWorldCrc &out ) {
	uint64_t rawSvTime = 0;
	if ( !detail::ReadU64LE( readFn, rawSvTime )
		|| !detail::ReadU32LE( readFn, out.tickIndex )
		|| !detail::ReadU32LE( readFn, out.crcTotal )
		|| !detail::ReadU32LE( readFn, out.crcPlayer )
		|| !detail::ReadU32LE( readFn, out.crcEntities )
		|| !detail::ReadU32LE( readFn, out.crcConfig ) ) {
		return false;
	}
	out.svTime = static_cast<int64_t>( rawSvTime );
	return true;
}

inline bool CompareJournalWorldCrc( const JournalWorldCrc &expected,
	const JournalWorldCrc &actual,
	const char *mapName,
	std::string &diffOut ) {
	if ( expected.svTime == actual.svTime
		&& expected.tickIndex == actual.tickIndex
		&& expected.crcTotal == actual.crcTotal
		&& expected.crcPlayer == actual.crcPlayer
		&& expected.crcEntities == actual.crcEntities
		&& expected.crcConfig == actual.crcConfig ) {
		return true;
	}

	std::string parts;
	auto appendPart = [&parts]( const char *name ) {
		if ( !parts.empty() ) {
			parts += ",";
		}
		parts += name;
	};
	if ( expected.tickIndex != actual.tickIndex ) appendPart( "tick" );
	if ( expected.svTime != actual.svTime ) appendPart( "svTime" );
	if ( expected.crcPlayer != actual.crcPlayer ) appendPart( "player" );
	if ( expected.crcEntities != actual.crcEntities ) appendPart( "entities" );
	if ( expected.crcConfig != actual.crcConfig ) appendPart( "config" );
	if ( parts.empty() && expected.crcTotal != actual.crcTotal ) appendPart( "total" );

	char buf[384];
	std::snprintf( buf, sizeof( buf ),
		"world CRC desync on map \"%s\" at tick %u (sv.time=%lld, taped tick=%u sv.time=%lld) in [%s]: "
		"total %08x!=%08x (player %08x/%08x, entities %08x/%08x, config %08x/%08x)",
		( mapName && mapName[0] ) ? mapName : "<none>",
		actual.tickIndex, static_cast<long long>( actual.svTime ),
		expected.tickIndex, static_cast<long long>( expected.svTime ),
		parts.c_str(),
		actual.crcTotal, expected.crcTotal,
		actual.crcPlayer, expected.crcPlayer,
		actual.crcEntities, expected.crcEntities,
		actual.crcConfig, expected.crcConfig );
	diffOut = buf;
	return false;
}

} // namespace df3
