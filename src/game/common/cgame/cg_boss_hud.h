/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#pragma once

// Pure C++ boss HUD selection and display-name formatting (UI-94).
// Shared between cg_hud.cpp and unit tests.

#include <cctype>
#include <cstddef>

typedef struct df3BossCandidate_s {
	int			entNum;
	int			health;
	int			maxHealth;
	bool		isBoss;
	bool		isHostile;
	bool		inCombat;
	bool		invulnerable;
	float		distSq;
	const char	*fullName;
	const char	*npcType;
} df3BossCandidate_t;

inline void DF3_FormatBossDisplayName( const char *fullName, const char *npcType,
	char *out, size_t outSize )
{
	if ( !out || outSize == 0 ) {
		return;
	}
	out[0] = '\0';

	if ( fullName && fullName[0] ) {
		size_t i = 0;
		for ( ; fullName[i] && i + 1 < outSize; ++i ) {
			out[i] = fullName[i];
		}
		out[i] = '\0';
		return;
	}

	if ( !npcType || !npcType[0] ) {
		return;
	}

	// Fallback: humanize snake_case NPC_type ("galak_mech" -> "Galak Mech").
	size_t dst = 0;
	bool capNext = true;
	for ( size_t i = 0; npcType[i] && dst + 1 < outSize; ++i ) {
		const unsigned char c = (unsigned char)npcType[i];
		if ( c == '_' || c == '-' ) {
			if ( dst > 0 && out[dst - 1] != ' ' ) {
				out[dst++] = ' ';
			}
			capNext = true;
		} else {
			out[dst++] = capNext ? (char)std::toupper( c ) : (char)c;
			capNext = false;
		}
	}
	out[dst] = '\0';
}

// Selects the active boss to display on the HUD, or returns -1 if none qualify.
// Policy (UI-94):
//  - Hidden while inCamera is true (appears after pre-battle cutscene).
//  - Only hostile, living, engaged bosses qualify (never allied Luke/Kyle/Yoda).
//  - Multiple active bosses tie-break: crosshair target first, then closest.
inline int DF3_SelectBossForHud( const df3BossCandidate_t *candidates, int count,
	int crosshairEntNum, bool inCamera )
{
	if ( inCamera || !candidates || count <= 0 ) {
		return -1;
	}

	int best = -1;
	for ( int i = 0; i < count; ++i ) {
		const df3BossCandidate_t &c = candidates[i];
		if ( !c.isBoss || !c.isHostile || !c.inCombat || c.health <= 0 ) {
			continue;
		}
		if ( best < 0 ) {
			best = i;
			continue;
		}
		const bool cTargeted = ( crosshairEntNum > 0 && c.entNum == crosshairEntNum );
		const bool bTargeted = ( crosshairEntNum > 0 && candidates[best].entNum == crosshairEntNum );
		if ( cTargeted && !bTargeted ) {
			best = i;
		} else if ( cTargeted == bTargeted && c.distSq < candidates[best].distSq ) {
			best = i;
		}
	}
	return best;
}
