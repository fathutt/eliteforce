/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Deterministic non-zero 15-bit model ID for animevent_t::modelOnly matching.
// Returns 0 for null/empty strings; otherwise returns a value in [1..32767].
inline int16_t DF3_AnimEventModelId( const char *modelDir )
{
	if ( !modelDir || !modelDir[0] ) {
		return 0;
	}
	uint32_t h = 2166136261u;
	for ( const unsigned char *p = reinterpret_cast<const unsigned char *>( modelDir ); *p; ++p ) {
		h ^= static_cast<uint32_t>( std::tolower( *p ) );
		h *= 16777619u;
	}
	uint32_t folded = ( h ^ ( h >> 15 ) ) & 0x7FFFu;
	if ( folded == 0 ) {
		folded = 1;
	}
	return static_cast<int16_t>( folded );
}

// ANI-05: Resolve the model directory name used to stamp modelOnly anim events
// in G_ParseAnimFileSet / G_ParseAnimationEvtFile.
// Priority:
//   1) Extract <dir> from ghoul2/DFO model path ("models/players/<dir>/..." or
//      "model/players/<dir>/...") -- immune to the 32-byte renderInfo.modelName cap.
//   2) renderInfo.modelName (stripped at '/') if non-empty.
//   3) NPC_type fallback when neither model path nor renderModelName is set.
inline const char *DF3_ResolveAnimEventModelDir(
	const char *g2FileName,
	const char *renderModelName,
	const char *npcType,
	char *outBuf,
	size_t outSize )
{
	if ( !outBuf || outSize == 0 ) {
		return "";
	}
	outBuf[0] = '\0';

	auto copySegment = [&]( const char *src ) -> bool {
		if ( !src || !src[0] ) {
			return false;
		}
		size_t n = 0;
		while ( src[n] && src[n] != '/' && src[n] != '\\' && n + 1 < outSize ) {
			outBuf[n] = src[n];
			++n;
		}
		outBuf[n] = '\0';
		return n > 0;
	};

	if ( g2FileName && g2FileName[0] ) {
		// Find "players/" segment case-insensitively.
		const char *p = g2FileName;
		while ( *p ) {
			if ( ( p == g2FileName || p[-1] == '/' || p[-1] == '\\' ) &&
				 ( std::tolower( (unsigned char)p[0] ) == 'p' ) &&
				 ( std::tolower( (unsigned char)p[1] ) == 'l' ) &&
				 ( std::tolower( (unsigned char)p[2] ) == 'a' ) &&
				 ( std::tolower( (unsigned char)p[3] ) == 'y' ) &&
				 ( std::tolower( (unsigned char)p[4] ) == 'e' ) &&
				 ( std::tolower( (unsigned char)p[5] ) == 'r' ) &&
				 ( std::tolower( (unsigned char)p[6] ) == 's' ) &&
				 ( p[7] == '/' || p[7] == '\\' ) ) {
				if ( copySegment( p + 8 ) ) {
					return outBuf;
				}
			}
			++p;
		}
	}

	if ( copySegment( renderModelName ) ) {
		return outBuf;
	}

	if ( copySegment( npcType ) ) {
		return outBuf;
	}

	return outBuf;
}
