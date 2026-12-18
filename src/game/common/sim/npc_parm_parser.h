/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// AI-06: Pure table-driven helpers for NPC_ParseParms in NPC_stats.cpp
// (customRGBA palettes, saber blade indexing, NPC flags, bounded stats).
// Zero engine headers so tests/npc_template_test.cpp can test directly.

#ifndef DF3_NPC_PARM_PARSER_H
#define DF3_NPC_PARM_PARSER_H

#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace df3_npc_parm
{

inline bool EqNoCase( const char *a, const char *b )
{
	if ( !a || !b )
	{
		return false;
	}
	while ( *a && *b )
	{
		if ( tolower( (unsigned char)*a ) != tolower( (unsigned char)*b ) )
		{
			return false;
		}
		++a;
		++b;
	}
	return *a == '\0' && *b == '\0';
}

inline bool EqNoCaseN( const char *a, const char *b, size_t n )
{
	if ( !a || !b )
	{
		return false;
	}
	for ( size_t i = 0; i < n; ++i )
	{
		if ( tolower( (unsigned char)a[i] ) != tolower( (unsigned char)b[i] ) )
		{
			return false;
		}
		if ( a[i] == '\0' )
		{
			return true;
		}
	}
	return true;
}

struct PaletteDesc
{
	const char		*name;
	const uint8_t	(*colors)[3];
	int				count;
};

static constexpr uint8_t kPal_Random1[][3] = {
	{127, 153, 255}, {177, 29, 13}, {47, 90, 40},
	{181, 207, 255}, {138, 83, 0}, {254, 199, 14},
};
static constexpr uint8_t kPal_JediHf[][3] = {
	{165, 48, 21}, {254, 230, 132}, {181, 207, 255}, {233, 183, 208},
	{161, 226, 240}, {101, 159, 255}, {255, 157, 114}, {216, 160, 255},
};
static constexpr uint8_t kPal_JediHm[][3] = {
	{252, 243, 180}, {69, 109, 255}, {254, 197, 73}, {178, 78, 18},
	{112, 153, 161}, {123, 182, 255}, {0, 88, 105}, {138, 0, 0},
};
static constexpr uint8_t kPal_JediKdm[][3] = {
	{85, 120, 255}, {173, 142, 219}, {254, 197, 73}, {138, 83, 0},
	{254, 199, 14}, {68, 194, 217}, {170, 3, 30}, {225, 226, 144},
	{167, 202, 255},
};
static constexpr uint8_t kPal_JediRm[][3] = {
	{127, 153, 255}, {208, 249, 85}, {181, 207, 255}, {138, 83, 0},
	{224, 171, 44}, {49, 155, 131}, {163, 79, 17}, {148, 104, 228},
	{138, 136, 0},
};
static constexpr uint8_t kPal_JediTf[][3] = {
	{255, 235, 100}, {62, 155, 255}, {255, 110, 120},
	{180, 150, 255}, {255, 200, 212}, {255, 255, 255},
};
static constexpr uint8_t kPal_JediZf[][3] = {
	{204, 19, 21}, {255, 107, 40}, {255, 148, 155}, {255, 164, 59},
	{216, 160, 255}, {101, 159, 255}, {161, 226, 240}, {37, 155, 181},
};

static constexpr PaletteDesc kCustomRgbaPalettes[] = {
	{ "random1",  kPal_Random1, (int)( sizeof( kPal_Random1 ) / sizeof( kPal_Random1[0] ) ) },
	{ "jedi_hf",  kPal_JediHf,  (int)( sizeof( kPal_JediHf ) / sizeof( kPal_JediHf[0] ) ) },
	{ "jedi_hm",  kPal_JediHm,  (int)( sizeof( kPal_JediHm ) / sizeof( kPal_JediHm[0] ) ) },
	{ "jedi_kdm", kPal_JediKdm, (int)( sizeof( kPal_JediKdm ) / sizeof( kPal_JediKdm[0] ) ) },
	{ "jedi_rm",  kPal_JediRm,  (int)( sizeof( kPal_JediRm ) / sizeof( kPal_JediRm[0] ) ) },
	{ "jedi_tf",  kPal_JediTf,  (int)( sizeof( kPal_JediTf ) / sizeof( kPal_JediTf[0] ) ) },
	{ "jedi_zf",  kPal_JediZf,  (int)( sizeof( kPal_JediZf ) / sizeof( kPal_JediZf[0] ) ) },
};

// Parses customRGBA value ("random", palette name, or "r g b [a]").
template <typename RandFn>
inline void ParseCustomRgba( const char *value, uint8_t outRgba[4], RandFn &&randRange )
{
	if ( !value || !value[0] )
	{
		return;
	}
	if ( EqNoCase( value, "random" ) )
	{
		outRgba[0] = (uint8_t)randRange( 0, 255 );
		outRgba[1] = (uint8_t)randRange( 0, 255 );
		outRgba[2] = (uint8_t)randRange( 0, 255 );
		outRgba[3] = 255;
		return;
	}
	for ( const PaletteDesc &pal : kCustomRgbaPalettes )
	{
		if ( EqNoCase( value, pal.name ) )
		{
			int idx = randRange( 0, pal.count - 1 );
			if ( idx < 0 || idx >= pal.count )
			{
				idx = 0;
			}
			outRgba[0] = pal.colors[idx][0];
			outRgba[1] = pal.colors[idx][1];
			outRgba[2] = pal.colors[idx][2];
			outRgba[3] = 255;
			return;
		}
	}
	int c0 = 0, c1 = 0, c2 = 0, c3 = 255;
	const int got = sscanf( value, "%d %d %d %d", &c0, &c1, &c2, &c3 );
	if ( got >= 1 ) outRgba[0] = (uint8_t)c0;
	if ( got >= 2 ) outRgba[1] = (uint8_t)c1;
	if ( got >= 3 ) outRgba[2] = (uint8_t)c2;
	if ( got >= 4 ) outRgba[3] = (uint8_t)c3;
}

// Parses blade-indexed saber keys ("saberColor", "saberColor2".."saberColor8", etc.).
// Returns:
//   0 = token does not start with prefix
//   1 = valid; outBladeIdx == -1 means all blades, or 1..7 for specific blade
//  -1 = prefix matched, but suffix is invalid (caller should warn)
inline int ParseSaberBladeKey( const char *token, const char *prefix, int &outBladeIdx )
{
	if ( !token || !prefix )
	{
		return 0;
	}
	const size_t plen = strlen( prefix );
	if ( !EqNoCaseN( token, prefix, plen ) )
	{
		return 0;
	}
	const size_t tlen = strlen( token );
	if ( tlen == plen )
	{
		outBladeIdx = -1;
		return 1;
	}
	if ( tlen == plen + 1 )
	{
		const int idx = atoi( &token[plen] ) - 1;
		if ( idx >= 1 && idx <= 7 )
		{
			outBladeIdx = idx;
			return 1;
		}
	}
	return -1;
}

enum class FlagTarget
{
	AiFlags,
	ScriptFlags,
	EntityFlags,
};

struct NpcFlagEntry
{
	const char *name;
	FlagTarget  target;
	int         flagId; // maps to enum bit in caller
};

enum NpcFlagId
{
	FLAG_HEAL_ROSH = 0,
	FLAG_ROSH_BOSS,
	FLAG_BOSS_CHARACTER,
	FLAG_SUBBOSS_CHARACTER,
	FLAG_DONT_FIRE,
	FLAG_NO_GROUPS,
	FLAG_NO_FORCE,
	FLAG_DONT_FLEE,
	FLAG_IGNORE_ALERTS,
	FLAG_SHIELDED,
	FLAG_NO_KNOCKBACK,
};

static constexpr NpcFlagEntry kNpcFlagTable[] = {
	{ "heal_rosh",         FlagTarget::AiFlags,     FLAG_HEAL_ROSH },
	{ "rosh_boss",         FlagTarget::AiFlags,     FLAG_ROSH_BOSS },
	{ "boss_character",    FlagTarget::AiFlags,     FLAG_BOSS_CHARACTER },
	{ "subboss_character", FlagTarget::AiFlags,     FLAG_SUBBOSS_CHARACTER },
	{ "dont_fire",         FlagTarget::ScriptFlags, FLAG_DONT_FIRE },
	{ "no_groups",         FlagTarget::ScriptFlags, FLAG_NO_GROUPS },
	{ "no_force",          FlagTarget::ScriptFlags, FLAG_NO_FORCE },
	{ "dont_flee",         FlagTarget::ScriptFlags, FLAG_DONT_FLEE },
	{ "ignore_alerts",     FlagTarget::ScriptFlags, FLAG_IGNORE_ALERTS },
	{ "shielded",          FlagTarget::EntityFlags, FLAG_SHIELDED },
	{ "no_knockback",      FlagTarget::EntityFlags, FLAG_NO_KNOCKBACK },
};

// Splits a comma/whitespace-separated flags string and invokes cb(entry) for each known flag.
template <typename Cb>
inline void ParseNpcFlagList( const char *value, Cb &&cb )
{
	const char *p = value;
	while ( p && *p )
	{
		while ( *p == ' ' || *p == '\t' || *p == ',' )
		{
			++p;
		}
		if ( !*p )
		{
			break;
		}
		const char *start = p;
		while ( *p && *p != ' ' && *p != '\t' && *p != ',' )
		{
			++p;
		}
		const size_t len = (size_t)( p - start );
		for ( const NpcFlagEntry &e : kNpcFlagTable )
		{
			if ( strlen( e.name ) == len && EqNoCaseN( start, e.name, len ) )
			{
				cb( e );
				break;
			}
		}
	}
}

} // namespace df3_npc_parm

#endif // DF3_NPC_PARM_PARSER_H
