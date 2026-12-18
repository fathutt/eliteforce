/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// SAV-22: Pure C++20 forward-compatible savegame version negotiation and
// canonical MAP-04 automap fog-of-war (FOWM) codec (zero engine dependencies).

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace df3::save_migration {

inline constexpr uint32_t kFowSchemaVersion = 1u;
inline constexpr uint32_t kMaxFowClusters   = 1u << 20; // 1,048,576 clusters (128 KiB bitset)
inline constexpr size_t   kFowHeaderBytes   = 12u;      // schemaVersion(4) + numClusters(4) + bitBytes(4)

enum class VersionCheck : uint8_t {
	Compatible = 0, // minCompat <= found <= current
	TooOld     = 1, // found < minCompat
	TooNew     = 2, // found > current
};

inline VersionCheck CheckFormatVersion( uint32_t found, uint32_t minCompat, uint32_t current ) {
	if ( found < minCompat ) {
		return VersionCheck::TooOld;
	}
	if ( found > current ) {
		return VersionCheck::TooNew;
	}
	return VersionCheck::Compatible;
}

inline bool NeedsMinorMigration( uint32_t found, uint32_t minCompat, uint32_t current ) {
	return found >= minCompat && found < current;
}

inline void WriteLe32( std::vector<uint8_t> &dst, uint32_t v ) {
	dst.push_back( static_cast<uint8_t>( v & 0xFFu ) );
	dst.push_back( static_cast<uint8_t>( ( v >> 8 ) & 0xFFu ) );
	dst.push_back( static_cast<uint8_t>( ( v >> 16 ) & 0xFFu ) );
	dst.push_back( static_cast<uint8_t>( ( v >> 24 ) & 0xFFu ) );
}

inline uint32_t ReadLe32( const uint8_t *src ) {
	return static_cast<uint32_t>( src[0] )
	     | ( static_cast<uint32_t>( src[1] ) << 8 )
	     | ( static_cast<uint32_t>( src[2] ) << 16 )
	     | ( static_cast<uint32_t>( src[3] ) << 24 );
}

// Mask unused high bits in the final byte of a cluster bitset so serialized
// payloads are strictly canonical across record/replay (sav_compare.py).
inline void CanonicalizeBitsetTail( uint32_t numClusters, std::vector<uint8_t> &bits ) {
	const uint32_t rem = numClusters & 7u;
	if ( rem != 0 && !bits.empty() ) {
		bits.back() &= static_cast<uint8_t>( ( 1u << rem ) - 1u );
	}
}

// Encode MAP-04 automap fog-of-war into a deterministic FOWM chunk payload.
// Clamps/pads bitset to exact (numClusters + 7) / 8 bytes and masks trailing bits.
inline void EncodeFogOfWar( uint32_t numClusters,
                            const uint8_t *bits,
                            size_t bitBytes,
                            std::vector<uint8_t> &outPayload ) {
	outPayload.clear();
	if ( numClusters > kMaxFowClusters ) {
		numClusters = 0;
	}
	const uint32_t expectedBytes = ( numClusters + 7u ) / 8u;
	outPayload.reserve( kFowHeaderBytes + expectedBytes );
	WriteLe32( outPayload, kFowSchemaVersion );
	WriteLe32( outPayload, numClusters );
	WriteLe32( outPayload, expectedBytes );

	if ( expectedBytes > 0 ) {
		std::vector<uint8_t> canonical( expectedBytes, 0u );
		if ( bits && bitBytes > 0 ) {
			const size_t copyLen = bitBytes < expectedBytes ? bitBytes : expectedBytes;
			std::memcpy( canonical.data(), bits, copyLen );
		}
		CanonicalizeBitsetTail( numClusters, canonical );
		outPayload.insert( outPayload.end(), canonical.begin(), canonical.end() );
	}
}

// Decode FOWM chunk payload. Returns false on truncated/corrupt/unsupported data.
inline bool DecodeFogOfWar( const uint8_t *payload,
                            size_t payloadSize,
                            uint32_t &outNumClusters,
                            std::vector<uint8_t> &outBits ) {
	outNumClusters = 0;
	outBits.clear();
	if ( !payload || payloadSize < kFowHeaderBytes ) {
		return false;
	}
	const uint32_t schema = ReadLe32( payload + 0 );
	const uint32_t numClusters = ReadLe32( payload + 4 );
	const uint32_t bitBytes = ReadLe32( payload + 8 );

	if ( schema != kFowSchemaVersion ) {
		return false;
	}
	if ( numClusters > kMaxFowClusters ) {
		return false;
	}
	const uint32_t expectedBytes = ( numClusters + 7u ) / 8u;
	if ( bitBytes != expectedBytes ) {
		return false;
	}
	if ( payloadSize != kFowHeaderBytes + static_cast<size_t>( bitBytes ) ) {
		return false;
	}

	outNumClusters = numClusters;
	if ( bitBytes > 0 ) {
		outBits.assign( payload + kFowHeaderBytes, payload + kFowHeaderBytes + bitBytes );
		CanonicalizeBitsetTail( numClusters, outBits );
	}
	return true;
}

} // namespace df3::save_migration
