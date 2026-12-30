/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

#include "tr_local.h"
#include "tr_decal_pool.h"
#include "tr_pbr_specialty.h"
#include "asset/dfm.h"
#include "core/dfm_load.h"
#include <algorithm>
#include <string>
#include <vector>

// tr_shader.c -- this file deals with the parsing and definition of shaders

// the shader is parsed into these global variables, then copied into
// dynamically allocated memory if it is valid.
static	shaderStage_t	stages[MAX_SHADER_STAGES] = {{ 0 }};
static	shader_t		shader;
static	texModInfo_t	texMods[MAX_SHADER_STAGES][TR_MAX_TEXMODS];

#define FILE_HASH_SIZE		1024
static	shader_t* hashTable[FILE_HASH_SIZE];

const int lightmapsNone[MAXLIGHTMAPS] =
{
	LIGHTMAP_NONE,
	LIGHTMAP_NONE,
	LIGHTMAP_NONE,
	LIGHTMAP_NONE
};

const int lightmaps2d[MAXLIGHTMAPS] =
{
	LIGHTMAP_2D,
	LIGHTMAP_2D,
	LIGHTMAP_2D,
	LIGHTMAP_2D
};

const int lightmapsVertex[MAXLIGHTMAPS] =
{
	LIGHTMAP_BY_VERTEX,
	LIGHTMAP_BY_VERTEX,
	LIGHTMAP_BY_VERTEX,
	LIGHTMAP_BY_VERTEX
};

const int lightmapsFullBright[MAXLIGHTMAPS] =
{
	LIGHTMAP_WHITEIMAGE,
	LIGHTMAP_WHITEIMAGE,
	LIGHTMAP_WHITEIMAGE,
	LIGHTMAP_WHITEIMAGE
};

const byte stylesDefault[MAXLIGHTMAPS] =
{
	LS_NORMAL,
	LS_NONE,
	LS_NONE,
	LS_NONE
};

void setDefaultShader( void )
{
	shader.defaultShader = qtrue;
}

/*
================
return a hash value for the filename
================
*/
static long generateHashValue( const char *fname, const int size ) {
	int		i;
	long	hash;
	char	letter;

	hash = 0;
	i = 0;
	while (fname[i] != '\0') {
		letter = tolower((unsigned char)fname[i]);
		if (letter == '.') break;				// don't include extension
		if (letter == '\\') letter = '/';		// damn path names
		if (letter == PATH_SEP) letter = '/';		// damn path names
		hash += (long)(letter) * (i + 119);
		i++;
	}
	hash = (hash ^ (hash >> 10) ^ (hash >> 20));
	hash &= (size - 1);
	return hash;
}

/*
===============
NameToSrcBlendMode
===============
*/
static int NameToSrcBlendMode( const char *name )
{
	if (!Q_stricmp(name, "GL_ONE"))
	{
		return GLS_SRCBLEND_ONE;
	}
	else if (!Q_stricmp(name, "GL_ZERO"))
	{
		return GLS_SRCBLEND_ZERO;
	}
	else if (!Q_stricmp(name, "GL_DST_COLOR"))
	{
		return GLS_SRCBLEND_DST_COLOR;
	}
	else if (!Q_stricmp(name, "GL_ONE_MINUS_DST_COLOR"))
	{
		return GLS_SRCBLEND_ONE_MINUS_DST_COLOR;
	}
	else if (!Q_stricmp(name, "GL_SRC_ALPHA"))
	{
		return GLS_SRCBLEND_SRC_ALPHA;
	}
	else if (!Q_stricmp(name, "GL_ONE_MINUS_SRC_ALPHA"))
	{
		return GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA;
	}
	else if (!Q_stricmp(name, "GL_DST_ALPHA"))
	{
		return GLS_SRCBLEND_DST_ALPHA;
	}
	else if (!Q_stricmp(name, "GL_ONE_MINUS_DST_ALPHA"))
	{
		return GLS_SRCBLEND_ONE_MINUS_DST_ALPHA;
	}
	else if (!Q_stricmp(name, "GL_SRC_ALPHA_SATURATE"))
	{
		return GLS_SRCBLEND_ALPHA_SATURATE;
	}

	CL_RefPrintf( PRINT_WARNING, "WARNING: unknown blend mode '%s' in shader '%s', substituting GL_ONE\n", name, shader.name);
	return GLS_SRCBLEND_ONE;
}

/*
===============
NameToDstBlendMode
===============
*/
static int NameToDstBlendMode( const char *name )
{
	if (!Q_stricmp(name, "GL_ONE"))
	{
		return GLS_DSTBLEND_ONE;
	}
	else if (!Q_stricmp(name, "GL_ZERO"))
	{
		return GLS_DSTBLEND_ZERO;
	}
	else if (!Q_stricmp(name, "GL_SRC_ALPHA"))
	{
		return GLS_DSTBLEND_SRC_ALPHA;
	}
	else if (!Q_stricmp(name, "GL_ONE_MINUS_SRC_ALPHA"))
	{
		return GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;
	}
	else if (!Q_stricmp(name, "GL_DST_ALPHA"))
	{
		return GLS_DSTBLEND_DST_ALPHA;
	}
	else if (!Q_stricmp(name, "GL_ONE_MINUS_DST_ALPHA"))
	{
		return GLS_DSTBLEND_ONE_MINUS_DST_ALPHA;
	}
	else if (!Q_stricmp(name, "GL_SRC_COLOR"))
	{
		return GLS_DSTBLEND_SRC_COLOR;
	}
	else if (!Q_stricmp(name, "GL_ONE_MINUS_SRC_COLOR"))
	{
		return GLS_DSTBLEND_ONE_MINUS_SRC_COLOR;
	}

	CL_RefPrintf( PRINT_WARNING, "WARNING: unknown blend mode '%s' in shader '%s', substituting GL_ONE\n", name, shader.name);
	return GLS_DSTBLEND_ONE;
}

/*
===============
NameToGenFunc
===============
*/
static genFunc_t NameToGenFunc( const char *funcname )
{
	if (!Q_stricmp(funcname, "sin"))
	{
		return GF_SIN;
	}
	else if (!Q_stricmp(funcname, "square"))
	{
		return GF_SQUARE;
	}
	else if (!Q_stricmp(funcname, "triangle"))
	{
		return GF_TRIANGLE;
	}
	else if (!Q_stricmp(funcname, "sawtooth"))
	{
		return GF_SAWTOOTH;
	}
	else if (!Q_stricmp(funcname, "inversesawtooth"))
	{
		return GF_INVERSE_SAWTOOTH;
	}
	else if (!Q_stricmp(funcname, "noise"))
	{
		return GF_NOISE;
	}
	else if (!Q_stricmp(funcname, "random"))
	{
		return GF_RAND;

	}
	CL_RefPrintf( PRINT_WARNING, "WARNING: invalid genfunc name '%s' in shader '%s'\n", funcname, shader.name);
	return GF_SIN;
}

// this table is also present in q3map

typedef struct infoParm_s {
	const char	*name;
	uint32_t	clearSolid, surfaceFlags, contents;
} infoParm_t;

infoParm_t	infoParms[] = {
	// Game content Flags
	{ "nonsolid",		~CONTENTS_SOLID,						SURF_NONE,			CONTENTS_NONE },		// special hack to clear solid flag
	{ "nonopaque",		~CONTENTS_OPAQUE,						SURF_NONE,			CONTENTS_NONE },		// special hack to clear opaque flag
	{ "lava",			~CONTENTS_SOLID,						SURF_NONE,			CONTENTS_LAVA },		// very damaging
	{ "slime",			~CONTENTS_SOLID,						SURF_NONE,			CONTENTS_SLIME },		// mildly damaging
	{ "water",			~CONTENTS_SOLID,						SURF_NONE,			CONTENTS_WATER },		//
	{ "fog",			~CONTENTS_SOLID,						SURF_NONE,			CONTENTS_FOG},			// carves surfaces entering
	{ "shotclip",		~CONTENTS_SOLID,						SURF_NONE,			CONTENTS_SHOTCLIP },	// block shots, but not people
	{ "playerclip",		~(CONTENTS_SOLID | CONTENTS_OPAQUE),	SURF_NONE,			CONTENTS_PLAYERCLIP },	// block only the player
	{ "monsterclip",	~(CONTENTS_SOLID | CONTENTS_OPAQUE),	SURF_NONE,			CONTENTS_MONSTERCLIP },	//
	{ "botclip",		~(CONTENTS_SOLID | CONTENTS_OPAQUE),	SURF_NONE,			CONTENTS_BOTCLIP },		// for bots
	{ "trigger",		~(CONTENTS_SOLID | CONTENTS_OPAQUE),	SURF_NONE,			CONTENTS_TRIGGER },		//
	{ "nodrop",			~(CONTENTS_SOLID | CONTENTS_OPAQUE),	SURF_NONE,			CONTENTS_NODROP },		// don't drop items or leave bodies (death fog, lava, etc)
	{ "terrain",		~(CONTENTS_SOLID | CONTENTS_OPAQUE),	SURF_NONE,			CONTENTS_TERRAIN },		// use special terrain collsion
	{ "ladder",			~(CONTENTS_SOLID | CONTENTS_OPAQUE),	SURF_NONE,			CONTENTS_LADDER },		// climb up in it like water
	{ "abseil",			~(CONTENTS_SOLID | CONTENTS_OPAQUE),	SURF_NONE,			CONTENTS_ABSEIL },		// can abseil down this brush
	{ "outside",		~(CONTENTS_SOLID | CONTENTS_OPAQUE),	SURF_NONE,			CONTENTS_OUTSIDE },		// volume is considered to be in the outside (i.e. not indoors)
	{ "inside",			~(CONTENTS_SOLID | CONTENTS_OPAQUE),	SURF_NONE,			CONTENTS_INSIDE },		// volume is considered to be inside (i.e. indoors)

	{ "detail",			CONTENTS_ALL,							SURF_NONE,			CONTENTS_DETAIL },		// don't include in structural bsp
	{ "trans",			CONTENTS_ALL,							SURF_NONE,			CONTENTS_TRANSLUCENT },	// surface has an alpha component

	/* Game surface flags */
	{ "sky",			CONTENTS_ALL,							SURF_SKY,			CONTENTS_NONE },		// emit light from an environment map
	{ "slick",			CONTENTS_ALL,							SURF_SLICK,			CONTENTS_NONE },		//

	{ "nodamage",		CONTENTS_ALL,							SURF_NODAMAGE,		CONTENTS_NONE },		//
	{ "noimpact",		CONTENTS_ALL,							SURF_NOIMPACT,		CONTENTS_NONE },		// don't make impact explosions or marks
	{ "nomarks",		CONTENTS_ALL,							SURF_NOMARKS,		CONTENTS_NONE },		// don't make impact marks, but still explode
	{ "nodraw",			CONTENTS_ALL,							SURF_NODRAW,		CONTENTS_NONE },		// don't generate a drawsurface (or a lightmap)
	{ "nosteps",		CONTENTS_ALL,							SURF_NOSTEPS,		CONTENTS_NONE },		//
	{ "nodlight",		CONTENTS_ALL,							SURF_NODLIGHT,		CONTENTS_NONE },		// don't ever add dynamic lights
	{ "metalsteps",		CONTENTS_ALL,							SURF_METALSTEPS,	CONTENTS_NONE },		//
	{ "nomiscents",		CONTENTS_ALL,							SURF_NOMISCENTS,	CONTENTS_NONE },		// No misc ents on this surface
	{ "forcefield",		CONTENTS_ALL,							SURF_FORCEFIELD,	CONTENTS_NONE },		//
	{ "forcesight",		CONTENTS_ALL,							SURF_FORCESIGHT,	CONTENTS_NONE },		// only visible with force sight
};

static void ApplySurfaceParm( const char *name ) {
	if ( !name || !name[0] ) {
		return;
	}
	const int numInfoParms = (int)( sizeof( infoParms ) / sizeof( infoParms[0] ) );
	for ( int i = 0; i < numInfoParms; i++ ) {
		if ( !Q_stricmp( name, infoParms[i].name ) ) {
			shader.surfaceFlags |= infoParms[i].surfaceFlags;
			shader.contentFlags |= infoParms[i].contents;
			shader.contentFlags &= infoParms[i].clearSolid;
			break;
		}
	}
}

const char *materialNames[MATERIAL_LAST] =
{
	MATERIALS
};

static void ApplyMaterialType( const char *name )
{
	if ( !name || !name[0] ) {
		return;
	}
	for ( int i = 0; i < MATERIAL_LAST; i++ ) {
		if ( !Q_stricmp( name, materialNames[i] ) ) {
			shader.surfaceFlags |= i;
			break;
		}
	}
}

/*
/////===== Part of the VERTIGON system =====/////
===================
ParseSurfaceSprites
===================
*/
// surfaceSprites <type> <width> <height> <density> <fadedist>
//
// NOTE:  This parsing function used to be 12 pages long and very complex.  The new version of surfacesprites
// utilizes optional parameters parsed in ParseSurfaceSpriteOptional.
static bool ParseSurfaceSprites( const char *_text, shaderStage_t *stage )
{
	const char *token;
	const char **text = &_text;
	float width, height, density, fadedist;
	int sstype = SURFSPRITE_NONE;

	//
	// spritetype
	//
	token = COM_ParseExt(text, qfalse);

	if (token[0] == 0)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfaceSprites params in shader '%s'\n", shader.name);
		return false;
	}

	if (!Q_stricmp(token, "vertical"))
	{
		sstype = SURFSPRITE_VERTICAL;
	}
	else if (!Q_stricmp(token, "oriented"))
	{
		sstype = SURFSPRITE_ORIENTED;
	}
	else if (!Q_stricmp(token, "effect"))
	{
		sstype = SURFSPRITE_EFFECT;
	}
	else if (!Q_stricmp(token, "flattened"))
	{
		sstype = SURFSPRITE_FLATTENED;
	}
	else
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: invalid type in shader '%s'\n", shader.name);
		return false;
	}

	//
	// width
	//
	token = COM_ParseExt(text, qfalse);
	if (token[0] == 0)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfaceSprites params in shader '%s'\n", shader.name);
		return false;
	}
	width = Q_atof(token);
	if (width <= 0)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: invalid width in shader '%s'\n", shader.name);
		return false;
	}

	//
	// height
	//
	token = COM_ParseExt(text, qfalse);
	if (token[0] == 0)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfaceSprites params in shader '%s'\n", shader.name);
		return false;
	}
	height = Q_atof(token);
	if (height <= 0)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: invalid height in shader '%s'\n", shader.name);
		return false;
	}

	//
	// density
	//
	token = COM_ParseExt(text, qfalse);
	if (token[0] == 0)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfaceSprites params in shader '%s'\n", shader.name);
		return false;
	}
	density = Q_atof(token);
	if (density <= 0)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: invalid density in shader '%s'\n", shader.name);
		return false;
	}

	//
	// fadedist
	//
	token = COM_ParseExt(text, qfalse);
	if (token[0] == 0)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfaceSprites params in shader '%s'\n", shader.name);
		return false;
	}
	fadedist = Q_atof(token);
	if (fadedist < 32)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: invalid fadedist (%f < 32) in shader '%s'\n", fadedist, shader.name);
		return false;
	}

	if (!stage->ss)
	{
		stage->ss = (surfaceSprite_t*)R_Hunk_Alloc(sizeof(surfaceSprite_t), h_low);
	}

	// These are all set by the command lines.
	stage->ss->type = sstype;
	stage->ss->width = width;
	stage->ss->height = height;
	stage->ss->density = density;
	stage->ss->fadeDist = fadedist;

	// These are defaults that can be overwritten.
	stage->ss->fadeMax = fadedist * 1.33;
	stage->ss->fadeScale = 0.0;
	stage->ss->wind = 0.0;
	stage->ss->windIdle = 0.0;
	stage->ss->variance[0] = 0.0;
	stage->ss->variance[1] = 0.0;
	stage->ss->facing = SURFSPRITE_FACING_NORMAL;

	// A vertical parameter that needs a default regardless
	stage->ss->vertSkew = 0.0f;

	// These are effect parameters that need defaults nonetheless.
	stage->ss->fxDuration = 1000;		// 1 second
	stage->ss->fxGrow[0] = 0.0;
	stage->ss->fxGrow[1] = 0.0;
	stage->ss->fxAlphaStart = 1.0;
	stage->ss->fxAlphaEnd = 0.0;

	return true;
}

/*
/////===== Part of the VERTIGON system =====/////
===========================
ParseSurfaceSpritesOptional
===========================
*/
// ssFademax <fademax>
// ssFadescale <fadescale>
static bool ParseSurfaceSpritesOptional( const char *param, const char *_text, shaderStage_t *stage )
{
	const char *token;
	const char **text = &_text;
	float	value;

	if (!stage->ss)
	{
		stage->ss = (surfaceSprite_t*)R_Hunk_Alloc(sizeof(surfaceSprite_t), h_low);
	}
	//
	// cards (P4-4 / ENG-35: optional per-material override 1 | 2 | 3)
	//
	if (!Q_stricmp(param, "ssCards"))
	{
		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfacesprite cards in shader '%s'\n", shader.name);
			return false;
		}
		const int cards = atoi(token);
		if (cards < 1 || cards > 3)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: invalid surfacesprite cards (%d, expected 1..3) in shader '%s'\n", cards, shader.name);
			return false;
		}
		stage->ss->cards = cards;
		return true;
	}

	//
	// fademax
	//
	if (!Q_stricmp(param, "ssFademax"))
	{
		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfacesprite fademax in shader '%s'\n", shader.name);
			return false;
		}
		value = Q_atof(token);
		if (value <= stage->ss->fadeDist)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: invalid surfacesprite fademax (%.2f <= fadeDist(%.2f)) in shader '%s'\n", value, stage->ss->fadeDist, shader.name);
			return false;
		}
		stage->ss->fadeMax = value;
		return true;
	}

	//
	// fadescale
	//
	if (!Q_stricmp(param, "ssFadescale"))
	{
		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfacesprite fadescale in shader '%s'\n", shader.name);
			return false;
		}
		value = Q_atof(token);
		stage->ss->fadeScale = value;
		return true;
	}

	//
	// variance
	//
	if (!Q_stricmp(param, "ssVariance"))
	{
		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfacesprite variance width in shader '%s'\n", shader.name);
			return false;
		}
		value = Q_atof(token);
		if (value < 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: invalid surfacesprite variance width in shader '%s'\n", shader.name);
			return false;
		}
		stage->ss->variance[0] = value;

		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfacesprite variance height in shader '%s'\n", shader.name);
			return false;
		}
		value = Q_atof(token);
		if (value < 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: invalid surfacesprite variance height in shader '%s'\n", shader.name);
			return false;
		}
		stage->ss->variance[1] = value;
		return true;
	}

	//
	// hangdown
	//
	if (!Q_stricmp(param, "ssHangdown"))
	{
		if (stage->ss->facing != SURFSPRITE_FACING_NORMAL)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: Hangdown facing overrides previous facing in shader '%s'\n", shader.name);
			return false;
		}
		stage->ss->facing = SURFSPRITE_FACING_DOWN;
		return true;
	}

	//
	// anyangle
	//
	if (!Q_stricmp(param, "ssAnyangle"))
	{
		if (stage->ss->facing != SURFSPRITE_FACING_NORMAL)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: Anyangle facing overrides previous facing in shader '%s'\n", shader.name);
			return false;
		}
		stage->ss->facing = SURFSPRITE_FACING_ANY;
		return true;
	}

	//
	// faceup
	//
	if (!Q_stricmp(param, "ssFaceup"))
	{
		if (stage->ss->facing != SURFSPRITE_FACING_NORMAL)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: Faceup facing overrides previous facing in shader '%s'\n", shader.name);
			return false;
		}
		stage->ss->facing = SURFSPRITE_FACING_UP;
		return true;
	}

	//
	// wind
	//
	if (!Q_stricmp(param, "ssWind"))
	{
		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfacesprite wind in shader '%s'\n", shader.name);
			return false;
		}
		value = Q_atof(token);
		if (value < 0.0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: invalid surfacesprite wind in shader '%s'\n", shader.name);
			return false;
		}
		stage->ss->wind = value;
		if (stage->ss->windIdle <= 0)
		{	// Also override the windidle, it usually is the same as wind
			stage->ss->windIdle = value;
		}
		return true;
	}

	//
	// windidle
	//
	if (!Q_stricmp(param, "ssWindidle"))
	{
		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfacesprite windidle in shader '%s'\n", shader.name);
			return false;
		}
		value = Q_atof(token);
		if (value < 0.0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: invalid surfacesprite windidle in shader '%s'\n", shader.name);
			return false;
		}
		stage->ss->windIdle = value;
		return true;
	}

	//
	// vertskew
	//
	if (!Q_stricmp(param, "ssVertskew"))
	{
		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfacesprite vertskew in shader '%s'\n", shader.name);
			return false;
		}
		value = Q_atof(token);
		if (value < 0.0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: invalid surfacesprite vertskew in shader '%s'\n", shader.name);
			return false;
		}
		stage->ss->vertSkew = value;
		return true;
	}

	//
	// fxduration
	//
	if (!Q_stricmp(param, "ssFXDuration"))
	{
		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfacesprite duration in shader '%s'\n", shader.name);
			return false;
		}
		value = Q_atof(token);
		if (value <= 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: invalid surfacesprite duration in shader '%s'\n", shader.name);
			return false;
		}
		stage->ss->fxDuration = value;
		return true;
	}

	//
	// fxgrow
	//
	if (!Q_stricmp(param, "ssFXGrow"))
	{
		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfacesprite grow width in shader '%s'\n", shader.name);
			return false;
		}
		value = Q_atof(token);
		if (value < 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: invalid surfacesprite grow width in shader '%s'\n", shader.name);
			return false;
		}
		stage->ss->fxGrow[0] = value;

		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfacesprite grow height in shader '%s'\n", shader.name);
			return false;
		}
		value = Q_atof(token);
		if (value < 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: invalid surfacesprite grow height in shader '%s'\n", shader.name);
			return false;
		}
		stage->ss->fxGrow[1] = value;
		return true;
	}

	//
	// fxalpharange
	//
	if (!Q_stricmp(param, "ssFXAlphaRange"))
	{
		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfacesprite fxalpha start in shader '%s'\n", shader.name);
			return false;
		}
		value = Q_atof(token);
		if (value < 0 || value > 1.0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: invalid surfacesprite fxalpha start in shader '%s'\n", shader.name);
			return false;
		}
		stage->ss->fxAlphaStart = value;

		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing surfacesprite fxalpha end in shader '%s'\n", shader.name);
			return false;
		}
		value = Q_atof(token);
		if (value < 0 || value > 1.0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: invalid surfacesprite fxalpha end in shader '%s'\n", shader.name);
			return false;
		}
		stage->ss->fxAlphaEnd = value;
		return true;
	}

	//
	// fxweather
	//
	if (!Q_stricmp(param, "ssFXWeather"))
	{
		if (stage->ss->type != SURFSPRITE_EFFECT)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: weather applied to non-effect surfacesprite in shader '%s'\n", shader.name);
			return false;
		}
		stage->ss->type = SURFSPRITE_WEATHERFX;
		return true;
	}

	//
	// invalid ss command.
	//
	CL_RefPrintf( PRINT_WARNING, "WARNING: invalid optional surfacesprite param '%s' in shader '%s'\n", param, shader.name);
	return false;
}

/*
===================
ParseTexMod
===================
*/
static void ParseTexMod( char *_text, shaderStage_t *stage )
{
	const char		*token;
	char			**text = &_text;
	texModInfo_t	*tmi;

	if (stage->bundle[0].numTexMods == TR_MAX_TEXMODS) {
		CL_RefPrintf( PRINT_WARNING, "ERROR: too many tcMod stages in shader '%s'\n", shader.name);
		return;
	}

	tmi = &stage->bundle[0].texMods[stage->bundle[0].numTexMods];
	stage->bundle[0].numTexMods++;

	token = COM_ParseExt((const char**)text, qfalse);

	//
	// turb
	//
	if (!Q_stricmp(token, "turb"))
	{
		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing tcMod turb parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->wave.base = Q_atof(token);
		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing tcMod turb in shader '%s'\n", shader.name);
			return;
		}
		tmi->wave.amplitude = Q_atof(token);
		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing tcMod turb in shader '%s'\n", shader.name);
			return;
		}
		tmi->wave.phase = Q_atof(token);
		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing tcMod turb in shader '%s'\n", shader.name);
			return;
		}
		tmi->wave.frequency = Q_atof(token);

		tmi->type = TMOD_TURBULENT;
	}
	//
	// scale
	//
	else if (!Q_stricmp(token, "scale"))
	{
		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing scale parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->translate[0] = Q_atof(token);

		token = COM_ParseExt((const char**)text, qfalse);
		tmi->translate[1] = (token[0] != 0) ? Q_atof(token) : tmi->translate[0];
		tmi->type = TMOD_SCALE;
	}
	//
	// scroll
	//
	else if (!Q_stricmp(token, "scroll"))
	{
		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing scale scroll parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->translate[0] = Q_atof(token);
		token = COM_ParseExt((const char**)text, qfalse);
		tmi->translate[1] = (token[0] != 0) ? Q_atof(token) : 0.0f;
		tmi->type = TMOD_SCROLL;
	}
	//
	// stretch
	//
	else if (!Q_stricmp(token, "stretch"))
	{
		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing stretch parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->wave.func = NameToGenFunc(token);

		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing stretch parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->wave.base = Q_atof(token);

		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing stretch parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->wave.amplitude = Q_atof(token);

		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing stretch parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->wave.phase = Q_atof(token);

		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing stretch parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->wave.frequency = Q_atof(token);

		tmi->type = TMOD_STRETCH;
	}
	//
	// transform
	//
	else if (!Q_stricmp(token, "transform"))
	{
		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing transform parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->matrix[0][0] = Q_atof(token);

		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing transform parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->matrix[0][1] = Q_atof(token);

		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing transform parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->matrix[1][0] = Q_atof(token);

		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing transform parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->matrix[1][1] = Q_atof(token);

		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing transform parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->translate[0] = Q_atof(token);

		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing transform parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->translate[1] = Q_atof(token);

		tmi->type = TMOD_TRANSFORM;
	}
	//
	// rotate
	//
	else if (!Q_stricmp(token, "rotate"))
	{
		token = COM_ParseExt((const char**)text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing tcMod rotate parms in shader '%s'\n", shader.name);
			return;
		}
		tmi->translate[0] = Q_atof(token);
		tmi->type = TMOD_ROTATE;
	}
	//
	// offset (EF2 static UV translation)
	//
	else if (!Q_stricmp(token, "offset"))
	{
		tmi->matrix[0][0] = 1.0f;
		tmi->matrix[0][1] = 0.0f;
		tmi->matrix[1][0] = 0.0f;
		tmi->matrix[1][1] = 1.0f;
		token = COM_ParseExt((const char**)text, qfalse);
		tmi->translate[0] = token[0] ? Q_atof(token) : 0.0f;
		token = COM_ParseExt((const char**)text, qfalse);
		tmi->translate[1] = token[0] ? Q_atof(token) : 0.0f;
		tmi->type = TMOD_TRANSFORM;
	}
	//
	// parallax (EF2 view-coupled UV drift approximated as slow scroll)
	//
	else if (!Q_stricmp(token, "parallax"))
	{
		token = COM_ParseExt((const char**)text, qfalse);
		const float rx = token[0] ? Q_atof(token) : 0.0f;
		token = COM_ParseExt((const char**)text, qfalse);
		const float ry = token[0] ? Q_atof(token) : 0.0f;
		tmi->translate[0] = rx * 0.25f;
		tmi->translate[1] = ry * 0.25f;
		tmi->type = TMOD_SCROLL;
	}
	//
	// entityTranslate
	//
	else if (!Q_stricmp(token, "entityTranslate"))
	{
		tmi->type = TMOD_ENTITY_TRANSLATE;
	}
	else
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: unknown tcMod '%s' in shader '%s'\n", token, shader.name);
	}
}

/*
===================
ParseWaveForm
===================
*/
static void ParseWaveForm( const char **text, waveForm_t *wave )
{
	const char *token;

	token = COM_ParseExt(text, qfalse);
	if (token[0] == 0)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: missing waveform parm in shader '%s'\n", shader.name);
		return;
	}
	wave->func = NameToGenFunc(token);

	// BASE, AMP, PHASE, FREQ
	token = COM_ParseExt(text, qfalse);
	if (token[0] == 0)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: missing waveform parm in shader '%s'\n", shader.name);
		return;
	}
	wave->base = Q_atof(token);

	token = COM_ParseExt(text, qfalse);
	if (token[0] == 0)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: missing waveform parm in shader '%s'\n", shader.name);
		return;
	}
	wave->amplitude = Q_atof(token);

	token = COM_ParseExt(text, qfalse);
	if (token[0] == 0)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: missing waveform parm in shader '%s'\n", shader.name);
		return;
	}
	wave->phase = Q_atof(token);

	token = COM_ParseExt(text, qfalse);
	if (token[0] == 0)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: missing waveform parm in shader '%s'\n", shader.name);
		return;
	}
	wave->frequency = Q_atof(token);
}

// ParseDeform
static void ParseDeform( const char **text ) {
	const char		*token;
	deformStage_t	*ds;

	token = COM_ParseExt(text, qfalse);
	if (token[0] == 0)
	{
		CL_RefPrintf( PRINT_WARNING, "WARNING: missing deform parm in shader '%s'\n", shader.name);
		return;
	}

	if (shader.numDeforms == MAX_SHADER_DEFORMS) {
		CL_RefPrintf( PRINT_WARNING, "WARNING: MAX_SHADER_DEFORMS in '%s'\n", shader.name);
		return;
	}

	shader.deforms[shader.numDeforms] = (deformStage_t*)R_Hunk_Alloc(sizeof(deformStage_t), h_low);

	ds = shader.deforms[shader.numDeforms];
	shader.numDeforms++;

	if (!Q_stricmp(token, "projectionShadow")) {
		shader.numDeforms--;
		return;
	}

	if (!Q_stricmp(token, "autosprite")) {
		ds->deformation = DEFORM_AUTOSPRITE;
		return;
	}

	if (!Q_stricmp(token, "autosprite2")) {
		ds->deformation = DEFORM_AUTOSPRITE2;
		return;
	}

	if (!Q_stricmpn(token, "text", 4)) {
		int		n;

		n = token[4] - '0';
		if (n < 0 || n > 7) {
			n = 0;
		}
		ds->deformation = (deform_t)(DEFORM_TEXT0 + n);
		return;
	}

	if (!Q_stricmp(token, "bulge")) {
		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing deformVertexes bulge parm in shader '%s'\n", shader.name);
			return;
		}
		ds->bulgeWidth = Q_atof(token);

		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing deformVertexes bulge parm in shader '%s'\n", shader.name);
			return;
		}
		ds->bulgeHeight = Q_atof(token);

		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing deformVertexes bulge parm in shader '%s'\n", shader.name);
			return;
		}
		ds->bulgeSpeed = Q_atof(token);

		ds->deformation = DEFORM_BULGE;
		return;
	}

	if (!Q_stricmp(token, "wave") || !Q_stricmp(token, "heightwave"))
	{
		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing deformVertexes parm in shader '%s'\n", shader.name);
			return;
		}

		if (Q_atof(token) != 0)
		{
			ds->deformationSpread = 1.0f / Q_atof(token);
		}
		else
		{
			ds->deformationSpread = 100.0f;
			CL_RefPrintf( PRINT_WARNING, "WARNING: illegal div value of 0 in deformVertexes command for shader '%s'\n", shader.name);
		}

		ParseWaveForm(text, &ds->deformationWave);
		ds->deformation = DEFORM_WAVE;
		return;
	}

	if (!Q_stricmp(token, "normal"))
	{
		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing deformVertexes parm in shader '%s'\n", shader.name);
			return;
		}
		ds->deformationWave.amplitude = Q_atof(token);

		token = COM_ParseExt(text, qfalse);
		if (token[0] == 0)
		{
			CL_RefPrintf( PRINT_WARNING, "WARNING: missing deformVertexes parm in shader '%s'\n", shader.name);
			return;
		}
		ds->deformationWave.frequency = Q_atof(token);

		ds->deformation = DEFORM_NORMALS;
		return;
	}

	if (!Q_stricmp(token, "move")) {
		int		i;

		for (i = 0; i < 3; i++) {
			token = COM_ParseExt(text, qfalse);
			if (token[0] == 0) {
				CL_RefPrintf( PRINT_WARNING, "WARNING: missing deformVertexes parm in shader '%s'\n", shader.name);
				return;
			}
			ds->moveVector[i] = Q_atof(token);
		}

		ParseWaveForm(text, &ds->deformationWave);
		ds->deformation = DEFORM_MOVE;
		return;
	}

	CL_RefPrintf( PRINT_WARNING, "WARNING: unknown deformVertexes subtype '%s' found in shader '%s'\n", token, shader.name);
}

/*
===============
ParseSkyParms

skyParms <outerbox> <cloudheight> <innerbox>
===============
*/
static void ParseSkyCubemap( const char *outerbox );

static void ApplySkyParms( const char *outerBox, float cloudHeight, const char *innerBox ) {
	static const char	*suf[6] = { "rt", "bk", "lf", "ft", "up", "dn" };
	char				pathname[MAX_QPATH];
	char				outerboxName[MAX_QPATH];
	imgFlags_t			imgFlags;

	outerboxName[0] = '\0';

	imgFlags = IMGFLAG_MIPMAP | IMGFLAG_PICMIP;
	if ( shader.noTC ) {
		imgFlags |= IMGFLAG_NO_COMPRESSION;
	}
	if ( r_neatsky->integer ) {
		imgFlags &= ~( IMGFLAG_MIPMAP | IMGFLAG_PICMIP );
	}

	shader.sky = (skyParms_t *)R_Hunk_Alloc( sizeof( skyParms_t ), h_low );

	if ( outerBox && outerBox[0] && strcmp( outerBox, "-" ) ) {
		Q_strncpyz( outerboxName, outerBox, sizeof( outerboxName ) );
	}

	shader.sky->cloudHeight = ( cloudHeight != 0.0f ) ? cloudHeight : 512.0f;
	R_InitSkyTexCoords( shader.sky->cloudHeight );

	if ( innerBox && innerBox[0] && strcmp( innerBox, "-" ) ) {
		for ( int i = 0; i < 6; i++ ) {
			Com_sprintf( pathname, sizeof( pathname ), "%s_%s", innerBox, suf[i] );
			shader.sky->innerbox[i] = R_FindImageFile( (char *)pathname, imgFlags, 0 );
			if ( !shader.sky->innerbox[i] ) {
				shader.sky->innerbox[i] = i ? shader.sky->innerbox[i - 1] : tr.defaultImage;
			}
		}
	}

	shader.isSky = qtrue;
	ParseSkyCubemap( outerboxName );
}

static void ParseSkyCubemap( const char *outerbox )
{
	if ( !shader.isSky || shader.sky == nullptr || outerbox == nullptr || outerbox[0] == '\0' ) {
		return;
	}

	R_SkyBuildCubemap( &shader, outerbox );
}

static void ApplyBackdropCube( const char *cubeName )
{
	if ( !cubeName || !cubeName[0] ) {
		return;
	}

	shader.backdropCube = R_BuildBackdropCubemap( cubeName );

	if ( shader.backdropCube == nullptr ) {
		CL_RefPrintf( PRINT_DEVELOPER,
			"df3BackdropCube %s: no cube, '%s' draws as it did\n",
			cubeName, shader.name );
	}
}

static void ApplySortName( const char *token ) {
	if ( !token || !token[0] ) {
		return;
	}

	if (!Q_stricmp(token, "portal")) {
		shader.sort = SS_PORTAL;
	}
	else if (!Q_stricmp(token, "sky")) {
		shader.sort = SS_ENVIRONMENT;
	}
	else if (!Q_stricmp(token, "opaque")) {
		shader.sort = SS_OPAQUE;
	}
	else if (!Q_stricmp(token, "decal")) {
		shader.sort = SS_DECAL;
	}
	else if (!Q_stricmp(token, "seeThrough")) {
		shader.sort = SS_SEE_THROUGH;
	}
	else if (!Q_stricmp(token, "banner")) {
		shader.sort = SS_BANNER;
	}
	else if (!Q_stricmp(token, "additive")) {
		shader.sort = SS_BLEND1;
	}
	else if (!Q_stricmp(token, "nearest")) {
		shader.sort = SS_NEAREST;
	}
	else if (!Q_stricmp(token, "underwater")) {
		shader.sort = SS_UNDERWATER;
	}
	else if (!Q_stricmp(token, "inside")) {
		shader.sort = SS_INSIDE;
	}
	else if (!Q_stricmp(token, "mid_inside")) {
		shader.sort = SS_MID_INSIDE;
	}
	else if (!Q_stricmp(token, "middle")) {
		shader.sort = SS_MIDDLE;
	}
	else if (!Q_stricmp(token, "mid_outside")) {
		shader.sort = SS_MID_OUTSIDE;
	}
	else if (!Q_stricmp(token, "outside")) {
		shader.sort = SS_OUTSIDE;
	}
	else {
		shader.sort = Q_atof(token);
	}
}

/*
==================
R_FindShaderByName

Will always return a valid shader, but it might be the
default shader if the real one can't be found.
==================
*/
shader_t *R_FindShaderByName( const char *name ) {
	char		strippedName[MAX_QPATH];
	int			hash;
	shader_t	*sh;

	if ((name == nullptr) || (name[0] == 0)) {
		return tr.defaultShader;
	}

	COM_StripExtension(name, strippedName, sizeof(strippedName));

	hash = generateHashValue(strippedName, FILE_HASH_SIZE);

	//
	// see if the shader is already loaded
	//
	sh = hashTable[hash];
	while (sh)
	{
		// NOTE: if there was no shader or image available with the name strippedName
		// then a default shader is created with lightmapIndex == LIGHTMAP_NONE, so we
		// have to check all default shaders otherwise for every call to R_FindShader
		// with that same strippedName a new default shader is created.
		if (Q_stricmp(sh->name, strippedName) == 0) {
			return sh;
		}

		sh = sh->next;
	}

	return tr.defaultShader;
}

qhandle_t RE_RegisterShaderLightMap( const char *name, const int *lightmapIndex, const byte *styles )
{
	shader_t *sh;

	if (strlen(name) >= MAX_QPATH) {
		CL_RefPrintf(PRINT_ALL, "Shader name exceeds MAX_QPATH\n");
		return 0;
	}

	sh = R_FindShader(name, lightmapIndex, styles, qtrue);

	// we want to return 0 if the shader failed to
	// load for some reason, but R_FindShader should
	// still keep a name allocated for it, so if
	// something calls RE_RegisterShader again with
	// the same name, we don't try looking for it again
	if (sh->defaultShader) {
		return 0;
	}

	return sh->index;
}

void R_RemapShader( const char *shaderName, const char *newShaderName, const char *timeOffset )
{
	char		strippedName[MAX_QPATH];
	int			hash;
	shader_t	*sh, *sh2;
	qhandle_t	h;

	sh = R_FindShaderByName( shaderName );
	if (sh == nullptr || sh == tr.defaultShader) {
		h = RE_RegisterShaderLightMap(shaderName, lightmapsNone, stylesDefault);
		sh = R_GetShaderByHandle(h);
	}
	if (sh == nullptr || sh == tr.defaultShader) {
		CL_RefPrintf( PRINT_WARNING, "WARNING: RE_RemapShader: shader %s not found\n", shaderName );
		return;
	}

	sh2 = R_FindShaderByName( newShaderName );
	if (sh2 == nullptr || sh2 == tr.defaultShader) {
		h = RE_RegisterShaderLightMap(newShaderName, lightmapsNone, stylesDefault);
		sh2 = R_GetShaderByHandle(h);
	}

	if (sh2 == nullptr || sh2 == tr.defaultShader) {
		CL_RefPrintf( PRINT_WARNING, "WARNING: RE_RemapShader: new shader %s not found\n", newShaderName );
		return;
	}

	COM_StripExtension(shaderName, strippedName, sizeof(strippedName));
	hash = generateHashValue(strippedName, FILE_HASH_SIZE);
	sh = hashTable[hash];

	// remap all the shaders with the given name
	// even tho they might have different lightmaps
	while (sh)
	{
		if (Q_stricmp(sh->name, strippedName) == 0)
		{
			if (sh != sh2)
			{
				sh->remappedShader = sh2;
			}
			else
			{
				sh->remappedShader = nullptr;
			}
		}
		sh = sh->next;
	}

	if (timeOffset)
	{
		sh2->timeOffset = Q_atof(timeOffset);
	}
}

//added for ui -rww
const char *RE_ShaderNameFromIndex( int index)
{
	assert(index >= 0 && index < tr.numShaders && tr.shaders[index]);
	return tr.shaders[index]->name;
}

// R_FindShader
inline qboolean IsShader( shader_t *sh, const char *name, const int *lightmapIndex, const byte *styles )
{
	int	i;

	if (Q_stricmp(sh->name, name))
	{
		return qfalse;
	}

	if (!sh->defaultShader)
	{
		for (i = 0; i < MAXLIGHTMAPS; i++)
		{
			if (sh->lightmapSearchIndex[i] != lightmapIndex[i])
			{
				return qfalse;
			}
			if (sh->styles[i] != styles[i])
			{
				return qfalse;
			}
		}
	}

	return qtrue;
}

static bool DfmReadFromVfs( const std::string &path, std::string &outText, std::string &err )
{
	void *buf = nullptr;
	const long len = FS_ReadFile( path.c_str(), &buf );
	if ( len <= 0 || !buf ) {
		if ( buf ) {
			FS_FreeFile( buf );
		}
		err = "cannot read '" + path + "'";
		return false;
	}
	outText.assign( static_cast<const char *>( buf ), static_cast<size_t>( len ) );
	FS_FreeFile( buf );
	return true;
}

static qboolean ApplyStageDef( shaderStage_t *stage, const df3::dfm::StageDef &sd )
{
	int depthMaskBits = GLS_DEPTHMASK_TRUE;
	int blendSrcBits = 0, blendDstBits = 0, atestBits = 0, depthFuncBits = 0;
	qboolean depthMaskExplicit = sd.depthWriteExplicit ? qtrue : qfalse;
	qboolean hasMapImage = qfalse;

	stage->active = qtrue;
	stage->normalMapType = PHYS_NONE;
	stage->physicalMapType = PHYS_NONE;

	auto baseFlags = [&]() -> imgFlags_t {
		imgFlags_t flags = IMGFLAG_NONE;
		if ( !shader.noMipMaps )   flags |= IMGFLAG_MIPMAP;
		if ( !shader.noPicMip )    flags |= IMGFLAG_PICMIP;
		if ( shader.noTC )         flags |= IMGFLAG_NO_COMPRESSION;
		if ( shader.noLightScale ) flags |= IMGFLAG_NOLIGHTSCALE;
		return flags;
	};

	switch ( sd.mapKind ) {
		case df3::dfm::MapKind::WhiteImage:
			stage->bundle[0].image[0] = tr.whiteImage;
			break;
		case df3::dfm::MapKind::Lightmap:
			stage->bundle[0].isLightmap = qtrue;
			if ( shader.lightmapIndex[0] < 0 || shader.lightmapIndex[0] >= tr.numLightmaps ) {
				stage->bundle[0].image[0] = tr.whiteImage;
			} else {
				stage->bundle[0].image[0] = tr.lightmaps[shader.lightmapIndex[0]];
#ifdef HDR_DELUXE_LIGHTMAP
				if ( r_deluxeMapping->integer && tr.worldDeluxeMapping ) {
					stage->bundle[0].deluxeMap = tr.deluxemaps[shader.lightmapIndex[0]];
				}
#endif
			}
			break;
		case df3::dfm::MapKind::Deluxemap:
#ifdef HDR_DELUXE_LIGHTMAP
			if ( !tr.worldDeluxeMapping ) {
				CL_RefPrintf( PRINT_WARNING, "WARNING: shader '%s' wants a deluxe map in a map compiled without them\n", shader.name );
				return qfalse;
			}
			stage->bundle[0].isLightmap = qtrue;
			if ( shader.lightmapIndex[0] < 0 || shader.lightmapIndex[0] >= tr.numLightmaps ) {
				stage->bundle[0].image[0] = tr.whiteImage;
			} else {
				stage->bundle[0].image[0] = tr.deluxemaps[shader.lightmapIndex[0]];
				stage->bundle[0].deluxeMap = tr.deluxemaps[shader.lightmapIndex[0]];
			}
#endif
			break;
		case df3::dfm::MapKind::Image:
		case df3::dfm::MapKind::ClampImage:
		case df3::dfm::MapKind::ScreenMap: {
			imgFlags_t flags = baseFlags();
			const bool isVfxSpriteCard =
				( Q_stristr( sd.mapName.c_str(), "sprites/" ) != nullptr ||
				  Q_stristr( sd.mapName.c_str(), "gfx/effects/" ) != nullptr ) &&
				sd.tcMods.empty();
			if ( sd.mapKind == df3::dfm::MapKind::ClampImage || isVfxSpriteCard ) {
				flags |= IMGFLAG_CLAMPTOEDGE;
			} else if ( sd.mapKind == df3::dfm::MapKind::ScreenMap ) {
				stage->bundle[0].isScreenMap = qtrue;
				shader.hasScreenMap = 1;
			}
			stage->bundle[0].image[0] = R_FindImageFile( sd.mapName.c_str(), flags, 0 );
			if ( !stage->bundle[0].image[0] ) {
				CL_RefPrintf( PRINT_WARNING, "WARNING: R_FindImageFile could not find '%s' in shader '%s'\n",
					sd.mapName.c_str(), shader.name );
				return qfalse;
			}
			hasMapImage = qtrue;
			break;
		}
		case df3::dfm::MapKind::AnimMap:
		case df3::dfm::MapKind::ClampAnimMap:
		case df3::dfm::MapKind::OneShotAnimMap: {
			const bool bClamp = ( sd.mapKind == df3::dfm::MapKind::ClampAnimMap );
			const bool oneShot = ( sd.mapKind == df3::dfm::MapKind::OneShotAnimMap );
			stage->bundle[0].imageAnimationSpeed = sd.animFps;
			stage->bundle[0].oneShotAnimMap = oneShot;
			imgFlags_t flags = baseFlags();
			if ( bClamp ) {
				flags |= IMGFLAG_CLAMPTOEDGE;
			}
			int count = 0;
			for ( const std::string &frame : sd.animFrames ) {
				if ( count >= MAX_IMAGE_ANIMATIONS ) {
					break;
				}
				image_t *img = R_FindImageFile( frame.c_str(), flags, 0 );
				if ( !img ) {
					CL_RefPrintf( PRINT_WARNING, "WARNING: R_FindImageFile could not find '%s' in shader '%s'\n",
						frame.c_str(), shader.name );
					return qfalse;
				}
				stage->bundle[0].image[count++] = img;
			}
			stage->bundle[0].numImageAnimations = count;
			if ( (int)sd.animFrames.size() > MAX_IMAGE_ANIMATIONS ) {
				CL_RefPrintf( PRINT_WARNING, "WARNING: ignoring excess images for 'animMap' (found %d, max is %d) in shader '%s'\n",
					(int)sd.animFrames.size(), MAX_IMAGE_ANIMATIONS, shader.name );
			}
			break;
		}
		case df3::dfm::MapKind::VideoMap: {
			const int handle = R_PlayCinematic( sd.mapName.c_str(), 0, 0, 256, 256, ( CIN_loop | CIN_silent | CIN_shader ) );
			if ( handle != -1 ) {
				if ( !tr.scratchImage[handle] ) {
					tr.scratchImage[handle] = R_CreateImage( va( "*scratch%i", handle ), nullptr, 256, 256,
						IMGFLAG_CLAMPTOEDGE | IMGFLAG_RGB | IMGFLAG_NOSCALE | IMGFLAG_NO_COMPRESSION, 0, 0 );
				}
				stage->bundle[0].isVideoMap = qtrue;
				stage->bundle[0].videoMapHandle = handle;
				stage->bundle[0].image[0] = tr.scratchImage[handle];
			} else {
				CL_RefPrintf( PRINT_WARNING, "WARNING: could not load '%s' for 'videoMap' keyword in shader '%s'\n",
					sd.mapName.c_str(), shader.name );
			}
			break;
		}
		case df3::dfm::MapKind::None:
		default:
			break;
	}

#ifdef USE_VK_PBR
	if ( sd.normalKind != df3::dfm::NormalMapKind::None ) {
		stage->normalMapType = ( sd.normalKind == df3::dfm::NormalMapKind::NormalHeight )
			? PHYS_NORMALHEIGHT : PHYS_NORMAL;
		VectorSet4( stage->normalScale, r_baseNormalX->value, r_baseNormalY->value, 1.0f, r_baseParallax->value );
	}
	if ( sd.physicalKind != df3::dfm::PhysicalMapKind::None ) {
		switch ( sd.physicalKind ) {
			case df3::dfm::PhysicalMapKind::Orm:  stage->physicalMapType = PHYS_ORM;  break;
			case df3::dfm::PhysicalMapKind::Orms: stage->physicalMapType = PHYS_ORMS; break;
			case df3::dfm::PhysicalMapKind::Rmo:  stage->physicalMapType = PHYS_RMO;  break;
			case df3::dfm::PhysicalMapKind::Rmos: stage->physicalMapType = PHYS_RMOS; break;
			case df3::dfm::PhysicalMapKind::Moxr: stage->physicalMapType = PHYS_MOXR; break;
			case df3::dfm::PhysicalMapKind::Mosr: stage->physicalMapType = PHYS_MOSR; break;
			default: break;
		}
		if ( !Q_stricmp( sd.physicalMap.c_str(), "$whiteimage" ) ) {
			stage->physicalMap = tr.whiteImage;
		}
	}
#endif

	if ( sd.hasNormalScale ) {
		stage->normalScale[0] = sd.normalScale[0];
		stage->normalScale[1] = ( sd.normalScaleCount >= 2 ) ? sd.normalScale[1] : sd.normalScale[0];
		if ( sd.normalScaleCount >= 3 ) {
			stage->normalScale[3] = sd.normalScale[2];
		}
	}
	if ( sd.hasParallaxDepth ) {
		stage->normalScale[3] = sd.parallaxDepth;
	}
	if ( sd.hasParallaxBias ) {
		stage->parallaxBias = sd.parallaxBias;
	}
	if ( sd.hasSpecularReflectance ) {
		const float r = Com_Clamp( 0.0f, 1.0f, sd.specularReflectance );
		stage->specularScale[0] = stage->specularScale[1] = stage->specularScale[2] = r;
	}
	if ( sd.hasSpecularExponent ) {
		const float expVal = Com_Clamp( 1.0f, 8192.0f, sd.specularExponent );
		stage->specularScale[3] = logf( expVal ) / logf( 8192.0f );
	}
	if ( sd.hasSpecularScale ) {
		if ( sd.specularScaleCount == 2 ) {
			stage->specularScale[0] = stage->specularScale[1] = stage->specularScale[2] = sd.specularScale[0];
			stage->specularScale[3] = 1.0f - sd.specularScale[1];
		} else if ( sd.specularScaleCount == 3 ) {
			stage->specularScale[0] = sd.specularScale[0];
			stage->specularScale[1] = sd.specularScale[1];
			stage->specularScale[2] = sd.specularScale[2];
		} else if ( sd.specularScaleCount >= 4 ) {
			stage->specularScale[0] = sd.specularScale[0];
			stage->specularScale[1] = sd.specularScale[1];
			stage->specularScale[2] = sd.specularScale[2];
			stage->specularScale[3] = 1.0f - sd.specularScale[3];
		}
	}
	if ( sd.hasRoughness ) {
		stage->specularScale[3] = sd.roughness;
	}

	switch ( sd.alphaTest ) {
		case df3::dfm::AlphaTest::Gt0:   atestBits = GLS_ATEST_GT_0; break;
		case df3::dfm::AlphaTest::Lt128: atestBits = GLS_ATEST_LT_80; break;
		case df3::dfm::AlphaTest::Ge128: atestBits = GLS_ATEST_GE_80; break;
		case df3::dfm::AlphaTest::Ge192: atestBits = GLS_ATEST_GE_C0; break;
		default: break;
	}
	switch ( sd.depthFunc ) {
		case df3::dfm::DepthFunc::Equal:   depthFuncBits = GLS_DEPTHFUNC_EQUAL; break;
		case df3::dfm::DepthFunc::Disable: depthFuncBits = GLS_DEPTHTEST_DISABLE; break;
		case df3::dfm::DepthFunc::Lequal:
		default: break;
	}
	if ( sd.isDetail ) {
		stage->isDetail = qtrue;
	}
	if ( sd.glow ) {
		stage->glow = stage->bundle[0].glow = true;
	}
	stage->glowHdrScale = sd.glowHdrScale;

	if ( depthMaskExplicit ) {
		depthMaskBits = sd.depthWrite ? GLS_DEPTHMASK_TRUE : 0;
	}
	if ( sd.hasBlend ) {
		blendSrcBits = NameToSrcBlendMode( sd.blendSrc.c_str() );
		blendDstBits = NameToDstBlendMode( sd.blendDst.c_str() );
		if ( !depthMaskExplicit ) {
			depthMaskBits = 0;
		}
	}

	auto fillWave = []( const df3::dfm::WaveFormDef &src, waveForm_t &dst ) {
		dst.func = NameToGenFunc( src.func.c_str() );
		dst.base = src.base;
		dst.amplitude = src.amplitude;
		dst.phase = src.phase;
		dst.frequency = src.frequency;
	};

	switch ( sd.rgbGen ) {
		case df3::dfm::RgbGen::Identity:              stage->bundle[0].rgbGen = CGEN_IDENTITY; break;
		case df3::dfm::RgbGen::IdentityLighting:      stage->bundle[0].rgbGen = CGEN_IDENTITY_LIGHTING; break;
		case df3::dfm::RgbGen::Entity:                stage->bundle[0].rgbGen = CGEN_ENTITY; break;
		case df3::dfm::RgbGen::OneMinusEntity:        stage->bundle[0].rgbGen = CGEN_ONE_MINUS_ENTITY; break;
		case df3::dfm::RgbGen::Vertex:
			stage->bundle[0].rgbGen = CGEN_VERTEX;
			if ( sd.alphaGen == df3::dfm::AlphaGen::Auto ) {
				stage->bundle[0].alphaGen = AGEN_VERTEX;
			}
			break;
		case df3::dfm::RgbGen::ExactVertex:           stage->bundle[0].rgbGen = CGEN_EXACT_VERTEX; break;
		case df3::dfm::RgbGen::OneMinusVertex:        stage->bundle[0].rgbGen = CGEN_ONE_MINUS_VERTEX; break;
		case df3::dfm::RgbGen::LightingDiffuse:       stage->bundle[0].rgbGen = CGEN_LIGHTING_DIFFUSE; break;
		case df3::dfm::RgbGen::LightingDiffuseEntity: stage->bundle[0].rgbGen = CGEN_LIGHTING_DIFFUSE_ENTITY; break;
		case df3::dfm::RgbGen::Const:
			stage->bundle[0].constantColor[0] = (byte)Com_Clamp( 0.0f, 255.0f, 255.0f * sd.rgbConst[0] );
			stage->bundle[0].constantColor[1] = (byte)Com_Clamp( 0.0f, 255.0f, 255.0f * sd.rgbConst[1] );
			stage->bundle[0].constantColor[2] = (byte)Com_Clamp( 0.0f, 255.0f, 255.0f * sd.rgbConst[2] );
			stage->bundle[0].rgbGen = CGEN_CONST;
			break;
		case df3::dfm::RgbGen::Wave:
			fillWave( sd.rgbWave, stage->bundle[0].rgbWave );
			stage->bundle[0].rgbGen = CGEN_WAVEFORM;
			break;
		case df3::dfm::RgbGen::Auto:
		default:
			break;
	}

	switch ( sd.alphaGen ) {
		case df3::dfm::AlphaGen::Identity:         stage->bundle[0].alphaGen = AGEN_IDENTITY; break;
		case df3::dfm::AlphaGen::Entity:           stage->bundle[0].alphaGen = AGEN_ENTITY; break;
		case df3::dfm::AlphaGen::OneMinusEntity:   stage->bundle[0].alphaGen = AGEN_ONE_MINUS_ENTITY; break;
		case df3::dfm::AlphaGen::Vertex:           stage->bundle[0].alphaGen = AGEN_VERTEX; break;
		case df3::dfm::AlphaGen::OneMinusVertex:   stage->bundle[0].alphaGen = AGEN_ONE_MINUS_VERTEX; break;
		case df3::dfm::AlphaGen::LightingSpecular: stage->bundle[0].alphaGen = AGEN_LIGHTING_SPECULAR; break;
		case df3::dfm::AlphaGen::Dot:
			stage->bundle[0].alphaGen = AGEN_DOT;
			stage->bundle[0].alphaMin = sd.alphaMin;
			stage->bundle[0].alphaMax = sd.alphaMax;
			break;
		case df3::dfm::AlphaGen::OneMinusDot:
			stage->bundle[0].alphaGen = AGEN_ONE_MINUS_DOT;
			stage->bundle[0].alphaMin = sd.alphaMin;
			stage->bundle[0].alphaMax = sd.alphaMax;
			break;
		case df3::dfm::AlphaGen::Portal:
			stage->bundle[0].alphaGen = AGEN_PORTAL;
			shader.portalRange = sd.hasPortalRange ? sd.portalRange : 256.0f;
			shader.portalRangeR = ( shader.portalRange < 0.001f ) ? 0.0f : ( 1.0f / shader.portalRange );
			break;
		case df3::dfm::AlphaGen::Const:
			stage->bundle[0].constantColor[3] = (byte)Com_Clamp( 0.0f, 255.0f, 255.0f * sd.alphaConst );
			stage->bundle[0].alphaGen = AGEN_CONST;
			break;
		case df3::dfm::AlphaGen::Wave:
			fillWave( sd.alphaWave, stage->bundle[0].alphaWave );
			stage->bundle[0].alphaGen = AGEN_WAVEFORM;
			break;
		case df3::dfm::AlphaGen::Auto:
		default:
			break;
	}

	switch ( sd.tcGen ) {
		case df3::dfm::TcGen::Environment: stage->bundle[0].tcGen = TCGEN_ENVIRONMENT_MAPPED; break;
		case df3::dfm::TcGen::Lightmap:    stage->bundle[0].tcGen = TCGEN_LIGHTMAP; break;
		case df3::dfm::TcGen::Texture:     stage->bundle[0].tcGen = TCGEN_TEXTURE; break;
		case df3::dfm::TcGen::Uv2:         stage->bundle[0].tcGen = TCGEN_UV2; break;
		case df3::dfm::TcGen::Vector:
			stage->bundle[0].tcGenVectors = (vec3_t *)R_Hunk_Alloc( 2 * sizeof( vec3_t ), h_low );
			VectorCopy( sd.tcGenVectors[0], stage->bundle[0].tcGenVectors[0] );
			VectorCopy( sd.tcGenVectors[1], stage->bundle[0].tcGenVectors[1] );
			stage->bundle[0].tcGen = TCGEN_VECTOR;
			break;
		case df3::dfm::TcGen::Auto:
		default:
			break;
	}

	for ( const std::string &mod : sd.tcMods ) {
		char buf[1024];
		Q_strncpyz( buf, mod.c_str(), sizeof( buf ) );
		ParseTexMod( buf, stage );
	}

	if ( !sd.surfaceSprites.empty() ) {
		const bool hasSS = ( stage->ss != nullptr );
		if ( ParseSurfaceSprites( sd.surfaceSprites.c_str(), stage ) && !hasSS ) {
			shader.surface_sprites.num_stages++;
		}
	}
	for ( const auto &opt : sd.ssOptions ) {
		const bool hasSS = ( stage->ss != nullptr );
		if ( ParseSurfaceSpritesOptional( opt.first.c_str(), opt.second.c_str(), stage ) && !hasSS ) {
			shader.surface_sprites.num_stages++;
		}
	}

#ifdef USE_VK_PBR
	if ( hasMapImage || stage->physicalMapType != PHYS_NONE || stage->normalMapType != PHYS_NONE ) {
		imgFlags_t flags = IMGFLAG_NOLIGHTSCALE | IMGFLAG_NO_COMPRESSION;
		if ( !shader.noMipMaps ) flags |= IMGFLAG_MIPMAP;
		if ( !shader.noPicMip )  flags |= IMGFLAG_PICMIP;

		if ( !stage->physicalMap && stage->physicalMapType != PHYS_NONE && !sd.physicalMap.empty() ) {
			vk_create_phyisical_texture( stage, sd.physicalMap.c_str(), flags );
			if ( sd.hasRoughness ) {
				stage->specularScale[3] = sd.roughness;
			}
		}
		if ( stage->normalMapType != PHYS_NONE && !sd.normalMap.empty() ) {
			vk_create_normal_texture( stage, sd.normalMap.c_str(), flags );
		}
	}
#endif

	if ( stage->bundle[0].rgbGen == CGEN_BAD ) {
		if ( blendSrcBits == GLS_SRCBLEND_ONE || blendSrcBits == GLS_SRCBLEND_SRC_ALPHA ) {
			stage->bundle[0].rgbGen = CGEN_IDENTITY_LIGHTING;
		} else {
			stage->bundle[0].rgbGen = CGEN_IDENTITY;
		}
	}

	if ( blendSrcBits == GLS_SRCBLEND_ONE && blendDstBits == GLS_DSTBLEND_ZERO ) {
		blendDstBits = blendSrcBits = 0;
		depthMaskBits = GLS_DEPTHMASK_TRUE;
	}

	if ( stage->bundle[0].alphaGen == AGEN_IDENTITY ) {
		if ( stage->bundle[0].rgbGen == CGEN_IDENTITY || stage->bundle[0].rgbGen == CGEN_LIGHTING_DIFFUSE ) {
			stage->bundle[0].alphaGen = AGEN_SKIP;
		}
	}

	stage->stateBits = depthMaskBits | blendSrcBits | blendDstBits | atestBits | depthFuncBits;
	return qtrue;
}

static qboolean ApplyMaterialDef( const df3::dfm::MaterialDef &def, df3::dfm::DefaultLighting lighting )
{
	if ( def.noMipMaps ) {
		shader.noMipMaps = 1;
		shader.noPicMip = 1;
	}
	if ( def.noPicMip )       shader.noPicMip = 1;
	if ( def.polygonOffset )  shader.polygonOffset = qtrue;
	if ( def.noTC )           shader.noTC = 1;
	if ( def.entityMergable ) shader.entityMergable = qtrue;
	if ( def.noGlFog )        shader.fogPass = FP_NONE;
	if ( def.distanceField )  shader.distanceField = qtrue;
	if ( def.hasClampTime )   shader.clampTime = def.clampTime;
	if ( def.lightVolumeOverride != 0 ) shader.lightVolumeOverride = def.lightVolumeOverride;
	if ( def.portal )         shader.sort = SS_PORTAL;

	if ( def.hasCull ) {
		switch ( def.cull ) {
			case df3::dfm::CullMode::None:  shader.cullType = CT_TWO_SIDED; break;
			case df3::dfm::CullMode::Back:  shader.cullType = CT_BACK_SIDED; break;
			case df3::dfm::CullMode::Front: shader.cullType = CT_FRONT_SIDED; break;
		}
	}

	for ( const std::string &sp : def.surfaceParms ) {
		ApplySurfaceParm( sp.c_str() );
	}
	if ( !def.materialType.empty() ) {
		ApplyMaterialType( def.materialType.c_str() );
	}
	if ( !def.sort.empty() ) {
		ApplySortName( def.sort.c_str() );
	}
	if ( def.hasFogParms ) {
		VectorCopy( def.fogColor, shader.fogParms.color );
		shader.fogParms.depthForOpaque = def.fogDepth;
	}
	if ( def.hasSky ) {
		ApplySkyParms( def.skyOuter.c_str(), def.skyCloudHeight, def.skyInner.c_str() );
		shader.noPicMip = 1;
		shader.noMipMaps = 1;
	}
	if ( !def.backdropCube.empty() ) {
		ApplyBackdropCube( def.backdropCube.c_str() );
	}
	if ( def.hasSun ) {
		VectorCopy( def.sunColor, tr.sunLight );
		VectorNormalize( tr.sunLight );
		VectorScale( tr.sunLight, def.sunIntensity, tr.sunLight );
		const float a = def.sunDegrees / 180.0f * (float)M_PI;
		const float b = def.sunElevation / 180.0f * (float)M_PI;
		tr.sunDirection[0] = cosf( a ) * cosf( b );
		tr.sunDirection[1] = sinf( a ) * cosf( b );
		tr.sunDirection[2] = sinf( b );
	}
	if ( def.hasSurfacelight ) {
		tr.sunSurfaceLight = (int)def.surfacelight;
	}
	for ( const std::string &deform : def.deforms ) {
		const char *p = deform.c_str();
		ParseDeform( &p );
	}

	if ( def.hasLiquid ) {
		shader.liquidParams = def.liquid;
		shader.hasLiquidParams = qtrue;
		if ( def.liquid.kindExplicit ) {
			shader.liquidOverride = R_FromDfmLiquidKind( def.liquid.kind );
			shader.liquidOverridden = qtrue;
		}
	}
	if ( def.hasGlass ) {
		shader.glassParams = def.glass;
		shader.hasGlassParams = qtrue;
		shader.useDistortion = qtrue;
		shader.contentFlags |= CONTENTS_TRANSLUCENT;
		if ( !shader.sort ) {
			shader.sort = SS_SEE_THROUGH;
		}
	}
	if ( def.hasEnergy ) {
		shader.energyParams = def.energy;
		shader.hasEnergyParams = qtrue;
		shader.useDistortion = qtrue;
		shader.contentFlags |= CONTENTS_TRANSLUCENT;
		if ( !shader.sort ) {
			shader.sort = SS_SEE_THROUGH;
		}
	}
	if ( def.hasSss ) {
		shader.sssParams = def.sss;
		shader.hasSssParams = qtrue;
	}
	if ( def.hasMacroVariation ) {
		shader.macroVariation = def.macroVariation;
		shader.hasMacroVariation = qtrue;
	}

	int s = 0;
	auto pushStage = [&]( const df3::dfm::StageDef &sd ) -> qboolean {
		if ( s >= MAX_SHADER_STAGES ) {
			CL_RefPrintf( PRINT_WARNING, "WARNING: too many stages in shader %s (max is %i)\n",
				shader.name, MAX_SHADER_STAGES );
			return qfalse;
		}
		if ( !ApplyStageDef( &stages[s], sd ) ) {
			return qfalse;
		}
		stages[s].active = qtrue;
		if ( stages[s].glow ) {
			shader.hasGlow = qtrue;
		}
		s++;
		return qtrue;
	};

	if ( !def.stages.empty() ) {
		for ( const df3::dfm::StageDef &sd : def.stages ) {
			if ( !pushStage( sd ) ) {
				return qfalse;
			}
		}
	} else if ( def.hasTopLevelVisual || def.isEmpty ) {
		const std::string albedo = !def.albedo.empty()
			? def.albedo
			: ( ( def.flat || def.hasGlass || def.hasEnergy ) ? std::string( "$whiteimage" ) : df3::dfm::NormalizeStem( shader.name ) );

		auto makeAlbedoStage = [&]() -> df3::dfm::StageDef {
			df3::dfm::StageDef st = def.topLevelPbr;
			if ( !Q_stricmp( albedo.c_str(), "$whiteimage" ) ) {
				st.mapKind = df3::dfm::MapKind::WhiteImage;
			} else {
				st.mapKind = df3::dfm::MapKind::Image;
				st.mapName = albedo;
			}
			return st;
		};

		if ( lighting == df3::dfm::DefaultLighting::Ui2D ) {
			df3::dfm::StageDef st = makeAlbedoStage();
			st.hasBlend = true;
			st.blendSrc = "GL_SRC_ALPHA";
			st.blendDst = "GL_ONE_MINUS_SRC_ALPHA";
			st.rgbGen = df3::dfm::RgbGen::Vertex;
			st.alphaGen = df3::dfm::AlphaGen::Vertex;
			if ( !pushStage( st ) ) return qfalse;
		} else if ( def.translucent ) {
			df3::dfm::StageDef st = makeAlbedoStage();
			st.hasBlend = true;
			st.blendSrc = "GL_SRC_ALPHA";
			st.blendDst = "GL_ONE_MINUS_SRC_ALPHA";
			if ( lighting == df3::dfm::DefaultLighting::Diffuse ) {
				st.rgbGen = df3::dfm::RgbGen::LightingDiffuse;
			} else if ( lighting == df3::dfm::DefaultLighting::Vertex ) {
				st.rgbGen = df3::dfm::RgbGen::ExactVertex;
			} else {
				st.rgbGen = df3::dfm::RgbGen::Identity;
			}
			if ( !pushStage( st ) ) return qfalse;
		} else if ( lighting == df3::dfm::DefaultLighting::Lightmap ) {
			df3::dfm::StageDef lm;
			lm.mapKind = df3::dfm::MapKind::Lightmap;
			lm.rgbGen = df3::dfm::RgbGen::Identity;
			if ( !pushStage( lm ) ) return qfalse;

			df3::dfm::StageDef st = makeAlbedoStage();
			st.hasBlend = true;
			st.blendSrc = "GL_DST_COLOR";
			st.blendDst = "GL_ZERO";
			st.rgbGen = df3::dfm::RgbGen::Identity;
			if ( !pushStage( st ) ) return qfalse;
		} else if ( lighting == df3::dfm::DefaultLighting::WhiteImage ) {
			df3::dfm::StageDef wi;
			wi.mapKind = df3::dfm::MapKind::WhiteImage;
			wi.rgbGen = df3::dfm::RgbGen::IdentityLighting;
			if ( !pushStage( wi ) ) return qfalse;

			df3::dfm::StageDef st = makeAlbedoStage();
			st.hasBlend = true;
			st.blendSrc = "GL_DST_COLOR";
			st.blendDst = "GL_ZERO";
			st.rgbGen = df3::dfm::RgbGen::Identity;
			if ( !pushStage( st ) ) return qfalse;
		} else if ( lighting == df3::dfm::DefaultLighting::Vertex ) {
			df3::dfm::StageDef st = makeAlbedoStage();
			st.rgbGen = df3::dfm::RgbGen::ExactVertex;
			if ( !pushStage( st ) ) return qfalse;
		} else {
			df3::dfm::StageDef st = makeAlbedoStage();
			st.rgbGen = df3::dfm::RgbGen::LightingDiffuse;
			if ( !pushStage( st ) ) return qfalse;
		}

		// Top-level PBR emissive + emissive_scale shorthand (console screens, nav lights, engines).
		if ( def.hasEmissive && !def.emissive.empty() ) {
			const float maxScale = std::max( { def.emissiveScale[0], def.emissiveScale[1], def.emissiveScale[2] } );
			if ( maxScale > 1e-4f ) {
				df3::dfm::StageDef em;
				em.mapKind = df3::dfm::MapKind::Image;
				em.mapName = def.emissive;
				em.hasBlend = true;
				em.blendSrc = "GL_ONE";
				em.blendDst = "GL_ONE";
				em.glow = true;
				em.glowHdrScale = maxScale;
				em.rgbGen = df3::dfm::RgbGen::Const;
				const float invMax = 1.0f / maxScale;
				em.rgbConst[0] = def.emissiveScale[0] * invMax;
				em.rgbConst[1] = def.emissiveScale[1] * invMax;
				em.rgbConst[2] = def.emissiveScale[2] * invMax;
				if ( !pushStage( em ) ) return qfalse;
			}
		}
	}

	if ( s == 0 && !shader.isSky && !( shader.contentFlags & CONTENTS_FOG ) ) {
		return qfalse;
	}

	shader.explicitlyDefined = qtrue;
	return qtrue;
}

/*
====================
RE_RegisterShader

This is the exported shader entry point for the rest of the system.
It will always return an index that will be valid.

This should really only be used for explicit shaders, because there is no
way to ask for different implicit lighting modes (vertex, lightmap, etc)
====================
*/
qhandle_t RE_RegisterShader( const char *name )
{
	shader_t	*sh;

	// Same as RE_RegisterShaderNoMip below: a null name is a caller with
	// nothing to register, not a program error, and strlen may not be handed
	// one.
	if (!name || strlen(name) >= MAX_QPATH) {
		vk_debug("Shader name is empty or exceeds MAX_QPATH\n");
		return 0;
	}

	R_RegisterBatchEnter( DF3_REG_SHADER );
	sh = R_FindShader(name, lightmaps2d, stylesDefault, qtrue);
	R_RegisterBatchLeave();

	// we want to return 0 if the shader failed to
	// load for some reason, but R_FindShader should
	// still keep a name allocated for it, so if
	// something calls RE_RegisterShader again with
	// the same name, we don't try looking for it again
	if (sh->defaultShader) {
		return 0;
	}

	return sh->index;
}

/*
====================
RE_RegisterShaderNoMip

For menu graphics that should never be picmiped
====================
*/
qhandle_t RE_RegisterShaderNoMip( const char *name )
{
	shader_t *sh;

	// A caller with nothing to register passes nothing, and strlen is declared
	// never to take a null - UndefinedBehaviorSanitizer says so on the first map
	// load, where the interface asks for a shader an item has not named. Handle
	// zero is what the length check already returns for a name it will not
	// accept, so there is an answer for this case already.
	if (!name || strlen(name) >= MAX_QPATH) {
		vk_debug("Shader name is empty or exceeds MAX_QPATH\n");
		return 0;
	}

	R_RegisterBatchEnter( DF3_REG_SHADER_NOMIP );
	sh = R_FindShader(name, lightmaps2d, stylesDefault, qfalse);
	R_RegisterBatchLeave();

	// we want to return 0 if the shader failed to
	// load for some reason, but R_FindShader should
	// still keep a name allocated for it, so if
	// something calls RE_RegisterShader again with
	// the same name, we don't try looking for it again
	if (sh->defaultShader) {
		return 0;
	}

	return sh->index;
}

// Verify that at least one game .dfm material exists in the VFS (outside embedded UI icons)
// and warn loudly if not.
static void CheckMaterialsPresent( void )
{
	int numDfmFiles = 0;
	char **texDfm = FS_ListFiles( "texture", ".dfm", &numDfmFiles );
	if ( texDfm ) {
		FS_FreeFileList( texDfm );
	}
	if ( numDfmFiles == 0 && FS_ReadFile( "console.dfm", nullptr ) <= 0 ) {
		Com_Printf( S_COLOR_YELLOW "WARNING: no .dfm material files found - "
			"every surface will use the default material\n" );
	}
}

shader_t *R_CreateShaderFromTextureBundle( const char *name, const textureBundle_t *bundle, uint32_t stateBits )
{
	shader_t *result = R_FindShaderByName(name);
	if ( result == tr.defaultShader )
	{
		Com_Memset( static_cast<void *>( &shader ), 0, sizeof(shader) );
		Com_Memset(&stages, 0, sizeof(stages));

		Q_strncpyz(shader.name, name, sizeof(shader.name));

		stages[0].active = qtrue;
		stages[0].bundle[0] = *bundle;
		stages[0].stateBits = stateBits;
		result = FinishShader();
	}
	return result;
}

/*
===============
InitShader
===============
*/
static void InitShader( const char *name, const int *lightmapIndex, const byte *styles ) {
	int i;

	// clear the global shader
	Com_Memset( static_cast<void *>( &shader ), 0, sizeof(shader) );
	Com_Memset(&stages, 0, sizeof(stages));

	Q_strncpyz(shader.name, name, sizeof(shader.name));
	//shader->lightmapIndex = lightmapIndex;

	Com_Memcpy(shader.lightmapIndex, lightmapIndex, sizeof(shader.lightmapIndex));
	Com_Memcpy(shader.styles, styles, sizeof(shader.styles));

	// we need to know original (unmodified) lightmap index
	// because shader search functions expects this
	// otherwise they will fail and cause massive duplication
	Com_Memcpy(shader.lightmapSearchIndex, shader.lightmapIndex, sizeof(shader.lightmapSearchIndex));

	for (i = 0; i < MAX_SHADER_STAGES; i++) {
		stages[i].bundle[0].texMods = texMods[i];
		stages[i].bundle[0].mGLFogColorOverride = GLFOGOVERRIDE_NONE;

#ifdef USE_VK_PBR
		// default normal/specular
		VectorSet4(stages[i].normalScale, 0.0f, 0.0f, 0.0f, 0.0f);
		stages[i].specularScale[0] =
		stages[i].specularScale[1] =
		stages[i].specularScale[2] = r_baseSpecular->value;
		stages[i].specularScale[3] = 0.99f;
#endif
	}

	shader.contentFlags = CONTENTS_SOLID | CONTENTS_OPAQUE;

#ifdef USE_VBO_SS
	shader.surface_sprites.num_stages = 0;
	shader.surface_sprites.ssbo_index = ~0U;
#endif
}

/*
 ===============
 R_FindLightmaps
 ===============
 */
static inline const int *R_FindLightmaps( const int *lightmapIndexes )
{
	// don't bother with vertex lighting
	if ( *lightmapIndexes < 0 )
		return lightmapIndexes;

	// do the lightmaps exist?
	for ( int i = 0; i < MAXLIGHTMAPS; i++ )
	{
		if ( lightmapIndexes[i] >= tr.numLightmaps || tr.lightmaps[lightmapIndexes[i]] == nullptr )
			return lightmapsVertex;
	}

	return lightmapIndexes;
}

// WHAT FINDING A SHADER COSTS, AND WHICH HALF OF IT IS PICTURES - LOAD-05.
static int64_t	tr_shFindNs;
static int64_t	tr_shTextNs;
static int64_t	tr_shParseNs;
static int64_t	tr_shFinishNs;
static int64_t	tr_shPicturesNs;
static int		tr_shCalls;
static int		tr_shCacheHits;
static int		tr_shFromText;
static int		tr_shFromDfm;
static int		tr_shFromImage;

// And inside "finishing", which is the largest of the three - 876 ms over
// about seven hundred real shaders, a millisecond and a third each, for what
// reads like bookkeeping.
static int64_t	tr_shLookupNs;
static int64_t	tr_shSteps;
static int		tr_shWorstBucket;

static int64_t	tr_shSetupNs;
static int64_t	tr_shPipelineNs;
static int64_t	tr_shPermanentNs;

// THE SAME COUNTERS, READ AROUND ONE CALLER.
void R_ShaderCostSnapshot( df3ShaderCost_t *out )
{
	out->calls = tr_shCalls;
	out->cacheHits = tr_shCacheHits;
	out->fromText = tr_shFromText;
	out->fromImage = tr_shFromImage;
	out->lookupNs = tr_shLookupNs;
	out->parseNs = tr_shParseNs;
	out->finishNs = tr_shFinishNs;
	out->picturesNs = tr_shPicturesNs;
}

void R_ShaderCostReport( void )
{
	if ( tr_shCalls <= 0 ) {
		return;
	}

	CL_RefPrintf( PRINT_ALL, "find shader: %i call(s), %i ms; %i from the cache, "
		"%i from material text, %i from a picture alone\n",
		tr_shCalls, (int)( tr_shFindNs / 1000000 ),
		tr_shCacheHits, tr_shFromText, tr_shFromImage );

	// The cache walk, and what it walked. A census of the table itself is taken
	// here rather than counted as we go: the shape of a hash table is a
	// property of the table, and one pass over 1024 pointers at the end of a
	// load costs nothing and cannot drift from what the counters say.
	{
		int	i, used = 0, longest = 0, entries = 0;

		for ( i = 0; i < FILE_HASH_SIZE; i++ ) {
			const shader_t	*sh;
			int				n = 0;

			for ( sh = hashTable[i]; sh; sh = sh->next ) {
				n++;
			}

			entries += n;
			if ( n > 0 ) {
				used++;
			}
			if ( n > longest ) {
				longest = n;
			}
		}

		CL_RefPrintf( PRINT_ALL, "  %-14s %5i ms over %i.%01i M step(s); %i shader(s) "
			"in %i of %i bucket(s), longest %i, worst walk %i\n",
			"cache walk", (int)( tr_shLookupNs / 1000000 ),
			(int)( tr_shSteps / 1000000 ), (int)( ( tr_shSteps % 1000000 ) * 10 / 1000000 ),
			entries, used, FILE_HASH_SIZE, longest, tr_shWorstBucket );
	}

	CL_RefPrintf( PRINT_ALL, "  %-14s %5i ms\n", "finding text", (int)( tr_shTextNs / 1000000 ) );

	CL_RefPrintf( PRINT_ALL, "  %-14s %5i ms\n", "parsing",      (int)( tr_shParseNs / 1000000 ) );
	CL_RefPrintf( PRINT_ALL, "  %-14s %5i ms\n", "finishing",    (int)( tr_shFinishNs / 1000000 ) );
	CL_RefPrintf( PRINT_ALL, "    %-12s %5i ms\n", "stage setup",  (int)( tr_shSetupNs / 1000000 ) );
	CL_RefPrintf( PRINT_ALL, "    %-12s %5i ms\n", "pipelines",    (int)( tr_shPipelineNs / 1000000 ) );
	CL_RefPrintf( PRINT_ALL, "    %-12s %5i ms\n", "making it permanent", (int)( tr_shPermanentNs / 1000000 ) );

	// Inside the parse rather than beside it, and said so, because a reader who
	// adds these four together and compares them to the total deserves to know
	// which one is nested.
	CL_RefPrintf( PRINT_ALL, "  %-14s %5i ms  (inside the parse)\n", "pictures",
		(int)( tr_shPicturesNs / 1000000 ) );

	tr_shFindNs = 0;
	tr_shTextNs = 0;
	tr_shParseNs = 0;
	tr_shFinishNs = 0;
	tr_shPicturesNs = 0;
	tr_shCalls = 0;
	tr_shCacheHits = 0;
	tr_shFromText = 0;
	tr_shFromDfm = 0;
	tr_shFromImage = 0;
	tr_shSetupNs = 0;
	tr_shPipelineNs = 0;
	tr_shPermanentNs = 0;
	tr_shLookupNs = 0;
	tr_shSteps = 0;
	tr_shWorstBucket = 0;
}

static void R_ShaderLookupDone( int64_t started, int walked )
{
	tr_shLookupNs += Sys_Nanoseconds() - started;
	tr_shSteps += walked;

	if ( walked > tr_shWorstBucket ) {
		tr_shWorstBucket = walked;
	}
}

static shader_t *R_FindShaderInner( const char *name, const int *lightmapIndexes, const byte *styles, qboolean mipRawImage );

shader_t *R_FindShader( const char *name, const int *lightmapIndexes, const byte *styles, qboolean mipRawImage )
{
	const int64_t	started = Sys_Nanoseconds();
	const int64_t	pictures = tr_imageLoadNs;
	shader_t		*sh = R_FindShaderInner( name, lightmapIndexes, styles, mipRawImage );

	tr_shFindNs += Sys_Nanoseconds() - started;
	tr_shPicturesNs += tr_imageLoadNs - pictures;
	tr_shCalls++;

	return sh;
}

static shader_t *R_FindShaderInner( const char *name, const int *lightmapIndexes, const byte *styles, qboolean mipRawImage )
{
	char		strippedName[MAX_QPATH];
	int			hash;
	image_t		*image;
	shader_t	*sh;
	
	if (name[0] == '\0') {
		return tr.defaultShader;
	}

	if ( lightmapIndexes[0] >= 0 && lightmapIndexes[0] >= tr.numLightmaps ) {
		lightmapIndexes = lightmapsVertex;
	} else if (lightmapIndexes[0] < LIGHTMAP_2D)
	{
		// negative lightmap indexes cause stray pointers (think tr.lightmaps[lightmapIndex])
		CL_RefPrintf( PRINT_WARNING, "WARNING: shader '%s' has invalid lightmap index of %d\n", name, lightmapIndexes[0] );
		lightmapIndexes = lightmapsVertex;
	}

	lightmapIndexes = R_FindLightmaps(lightmapIndexes);

	const int64_t	lookupStart = Sys_Nanoseconds();
	int				walked = 0;

	COM_StripExtension(name, strippedName, sizeof(strippedName));

	hash = generateHashValue(strippedName, FILE_HASH_SIZE);

	sh = hashTable[hash];
	while (sh)
	{
		// NOTE: if there was no shader or image available with the name strippedName
		// then a default shader is created with lightmapIndex == LIGHTMAP_NONE, so we
		// have to check all default shaders otherwise for every call to R_FindShader
		// with that same strippedName a new default shader is created.
		walked++;

		if (IsShader(sh, strippedName, lightmapIndexes, styles))
		{
			tr_shCacheHits++;
			R_ShaderLookupDone( lookupStart, walked );
			return sh;
		}

		sh = sh->next;
	}

	// A miss walked the WHOLE bucket, which is the expensive kind, and it is
	// what every one of the 2632 misses on a retail load pays before anything
	// else in this function happens.
	R_ShaderLookupDone( lookupStart, walked );

	// clear the global shader
	InitShader(strippedName, lightmapIndexes, styles);

	//
	// attempt to define shader from a .dfm material file (MAT-05, dfscript @version 2)
	// directly into MaterialDef without lowering through Q3 .shader text.
	//
	{
		const std::string dfmPath = df3::dfm::MaterialPath( strippedName );
		if ( !dfmPath.empty() ) {
			void *dfmBuf = nullptr;
			const long dfmLen = FS_ReadFile( dfmPath.c_str(), &dfmBuf );
			if ( dfmLen > 0 && dfmBuf != nullptr ) {
				const std::string dfmText( static_cast<const char *>( dfmBuf ), static_cast<size_t>( dfmLen ) );
				FS_FreeFile( dfmBuf );

				df3::dfm::MaterialDef def;
				std::vector<std::string> warnings;
				std::string err;
				if ( !df3::dfm::Load( dfmText, dfmPath, DfmReadFromVfs, def, warnings, err ) ) {
					CL_RefPrintf( PRINT_WARNING, "WARNING: refusing invalid .dfm '%s': %s\n",
						dfmPath.c_str(), err.c_str() );
					setDefaultShader();
					return FinishShader();
				}
				for ( const std::string &w : warnings ) {
					CL_RefPrintf( PRINT_WARNING, "%s\n", w.c_str() );
				}

				df3::dfm::DefaultLighting lighting = df3::dfm::DefaultLighting::Lightmap;
				if ( shader.lightmapIndex[0] == LIGHTMAP_NONE ) {
					lighting = df3::dfm::DefaultLighting::Diffuse;
				} else if ( shader.lightmapIndex[0] == LIGHTMAP_BY_VERTEX ) {
					lighting = df3::dfm::DefaultLighting::Vertex;
				} else if ( shader.lightmapIndex[0] == LIGHTMAP_2D ) {
					lighting = df3::dfm::DefaultLighting::Ui2D;
				} else if ( shader.lightmapIndex[0] == LIGHTMAP_WHITEIMAGE ) {
					lighting = df3::dfm::DefaultLighting::WhiteImage;
				}

				tr_shFromDfm++;
				tr_shFromText++;
				if ( r_printShaders->integer ) {
					CL_RefPrintf( PRINT_ALL, "*DFM* %s (%s)\n", name, dfmPath.c_str() );
				}

				{
					const int64_t t = Sys_Nanoseconds();
					if ( !ApplyMaterialDef( def, lighting ) ) {
						setDefaultShader();
					}
					tr_shParseNs += Sys_Nanoseconds() - t;
				}

				{
					const int64_t t = Sys_Nanoseconds();
					sh = FinishShader();
					tr_shFinishNs += Sys_Nanoseconds() - t;
				}
				return sh;
			}
			if ( dfmBuf != nullptr ) {
				FS_FreeFile( dfmBuf );
			}
		}
	}

	//
	// if not defined in the in-memory shader descriptions,
	// look for a single TGA, BMP, or PCX
	//
	{
		imgFlags_t flags;

		flags = IMGFLAG_NONE;

		if (mipRawImage)
		{
			flags |= IMGFLAG_MIPMAP | IMGFLAG_PICMIP;
		}
		else
		{
			flags |= IMGFLAG_CLAMPTOEDGE;
		}

		tr_shFromImage++;
		image = R_FindImageFile(strippedName, flags, 0 );
		if (!image) {
			vk_debug("shader [%s] image [%s] not found, fallback to default shader\n", name, strippedName);
			setDefaultShader();
			return FinishShader();
		}
	}

	R_CreateDefaultShadingCmds(image);

	return FinishShader();
}

shader_t *R_FindServerShader( const char *name, const int *lightmapIndex, const byte *styles, qboolean mipRawImage )
{
	char		strippedName[MAX_QPATH];
	int			hash;
	shader_t	*sh;

	vk_debug("find server shader \n");

	if (name[0] == 0) {
		return tr.defaultShader;
	}

	COM_StripExtension(name, strippedName, sizeof(strippedName));

	hash = generateHashValue(strippedName, FILE_HASH_SIZE);

	sh = hashTable[hash];
	while (sh)
	{
		// NOTE: if there was no shader or image available with the name strippedName
		// then a default shader is created with lightmapIndex == LIGHTMAP_NONE, so we
		// have to check all default shaders otherwise for every call to R_FindShader
		// with that same strippedName a new default shader is created.
		if (IsShader(sh, strippedName, lightmapIndex, styles))
		{
			return sh;
		}

		sh = sh->next;
	}

	InitShader(strippedName, lightmapIndex, styles);

	setDefaultShader();

	return FinishShader();
}

/*
========================================================================================

SHADER OPTIMIZATION AND FOGGING

========================================================================================
*/

typedef struct {
	int		blendA;
	int		blendB;

	int		multitextureEnv;
	int		multitextureBlend;
} collapse_t;

static const collapse_t collapse[] = {
	{ 0, GLS_DSTBLEND_SRC_COLOR | GLS_SRCBLEND_ZERO,
		GL_MODULATE, 0 },

	{ 0, GLS_DSTBLEND_ZERO | GLS_SRCBLEND_DST_COLOR,
		GL_MODULATE, 0 },

	{ GLS_DSTBLEND_ZERO | GLS_SRCBLEND_DST_COLOR, GLS_DSTBLEND_ZERO | GLS_SRCBLEND_DST_COLOR,
		GL_MODULATE, GLS_DSTBLEND_ZERO | GLS_SRCBLEND_DST_COLOR },

	{ GLS_DSTBLEND_SRC_COLOR | GLS_SRCBLEND_ZERO, GLS_DSTBLEND_ZERO | GLS_SRCBLEND_DST_COLOR,
		GL_MODULATE, GLS_DSTBLEND_ZERO | GLS_SRCBLEND_DST_COLOR },

	{ GLS_DSTBLEND_ZERO | GLS_SRCBLEND_DST_COLOR, GLS_DSTBLEND_SRC_COLOR | GLS_SRCBLEND_ZERO,
		GL_MODULATE, GLS_DSTBLEND_ZERO | GLS_SRCBLEND_DST_COLOR },

	{ GLS_DSTBLEND_SRC_COLOR | GLS_SRCBLEND_ZERO, GLS_DSTBLEND_SRC_COLOR | GLS_SRCBLEND_ZERO,
		GL_MODULATE, GLS_DSTBLEND_ZERO | GLS_SRCBLEND_DST_COLOR },

	{ 0, GLS_DSTBLEND_ONE | GLS_SRCBLEND_ONE,
		GL_ADD, 0 },

	{ GLS_DSTBLEND_ONE | GLS_SRCBLEND_ONE, GLS_DSTBLEND_ONE | GLS_SRCBLEND_ONE,
		GL_ADD, GLS_DSTBLEND_ONE | GLS_SRCBLEND_ONE },

	{ GLS_DSTBLEND_ONE | GLS_SRCBLEND_SRC_ALPHA, GLS_DSTBLEND_ONE | GLS_SRCBLEND_SRC_ALPHA,
		GL_BLEND_ALPHA, GLS_DSTBLEND_ONE | GLS_SRCBLEND_ONE},

	{ GLS_DSTBLEND_ONE | GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA, GLS_DSTBLEND_ONE | GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA,
		GL_BLEND_ONE_MINUS_ALPHA, GLS_DSTBLEND_ONE | GLS_SRCBLEND_ONE},

	{ 0, GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_SRCBLEND_SRC_ALPHA,
		GL_BLEND_MIX_ALPHA, 0},

	{ 0, GLS_DSTBLEND_SRC_ALPHA | GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA,
		GL_BLEND_MIX_ONE_MINUS_ALPHA, 0},

	{ 0, GLS_DSTBLEND_SRC_ALPHA | GLS_SRCBLEND_DST_COLOR,
		GL_BLEND_DST_COLOR_SRC_ALPHA, 0},

	{ -1 }
};

static int vk_get_light_mode_collapse( shaderStage_t *stage ) 
{
	if ( stage->bundle[0].rgbGen == CGEN_LIGHTING_DIFFUSE || 
		 stage->bundle[0].rgbGen == CGEN_LIGHTING_DIFFUSE_ENTITY ) {
		return LIGHTDEF_USE_LIGHT_VECTOR;
	}

	if ( stage->bundle[0].rgbGen == CGEN_VERTEX || 
		 stage->bundle[0].rgbGen == CGEN_EXACT_VERTEX ) {
		return LIGHTDEF_USE_LIGHT_VERTEX;
	}

	return 0;
}

/*
================
CollapseMultitexture

Attempt to combine two stages into a single multitexture stage
FIXME: I think modulated add + modulated add collapses incorrectly
=================
*/
static int CollapseMultitexture( unsigned int st0bits, shaderStage_t *st0, shaderStage_t *st1, int num_stages, qboolean firstStage ) {
	int abits, bbits;
	int i, mtEnv;
	textureBundle_t tmpBundle;
	qboolean nonIdenticalColors;
	qboolean swapLightmap;

	//if ( shader.numDeforms == 1 )
	//	return 0;

	// make sure both stages are active
	if (!st0->active || !st1->active) {
		return 0;
	}

	// do not collapse surface sprite stages
	if ( st0->ss || st1->ss )
		return 0;

	const qboolean isAtestLightmap =
		( !st0->depthFragment && !st0->mtEnv && ( st0->stateBits & GLS_ATEST_BITS ) != 0 &&
		  ( st0bits & GLS_BLEND_BITS ) == 0 && st1->bundle[0].isLightmap &&
		  ( st1->stateBits & GLS_BLEND_BITS ) == ( GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ZERO ) ) ? qtrue : qfalse;

	if ( st0->depthFragment || ( ( st0->stateBits & GLS_ATEST_BITS ) && !isAtestLightmap ) ) {
		return 0;
	}

	// dont collapse non matching light types stages
	if ( vk_get_light_mode_collapse( st0 ) != vk_get_light_mode_collapse( st1 ) )
		return 0;

	abits = st0bits; // st0->stateBits;
	bbits = st1->stateBits;

	// make sure that both stages have identical state other than blend modes
	// (alpha-tested albedo + $lightmap may differ in ATEST and DEPTHFUNC_EQUAL,
	// which stays on st0 as ATEST + standard depth test/write).
	const unsigned int ignoreBits = isAtestLightmap
		? ( GLS_BLEND_BITS | GLS_DEPTHMASK_TRUE | GLS_ATEST_BITS | GLS_DEPTHFUNC_EQUAL )
		: ( GLS_BLEND_BITS | GLS_DEPTHMASK_TRUE );
	if ( ( abits & ~ignoreBits ) != ( bbits & ~ignoreBits ) ) {
		return 0;
	}

	abits &= GLS_BLEND_BITS;
	bbits &= GLS_BLEND_BITS;

	// search for a valid multitexture blend function
	for (i = 0; collapse[i].blendA != -1; i++) {
		if (abits == collapse[i].blendA && bbits == collapse[i].blendB) {
			break;
		}
	}

	// nothing found
	if (collapse[i].blendA == -1) {
		return 0;
	}

	mtEnv = collapse[i].multitextureEnv;

	// GL_ADD is a separate extension
	if ( mtEnv == GL_ADD && !glConfig.textureEnvAddAvailable ) {
		return 0;
	}

	if (mtEnv == GL_ADD && st0->bundle[0].rgbGen != CGEN_IDENTITY) {
		mtEnv = GL_ADD_NONIDENTITY;
	}

	if (st0->mtEnv && st0->mtEnv != mtEnv) {
		// we don't support different blend modes in 3x mode, yet
		return 0;
	}

	nonIdenticalColors = qfalse;

	// make sure waveforms have identical parameters
	if ((st0->bundle[0].rgbGen != st1->bundle[0].rgbGen) || (st0->bundle[0].alphaGen != st1->bundle[0].alphaGen)) {
		nonIdenticalColors = qtrue;
	}

	if (st0->bundle[0].rgbGen == CGEN_WAVEFORM)
	{
		if (memcmp(&st0->bundle[0].rgbWave, &st1->bundle[0].rgbWave, sizeof(stages[0].bundle[0].rgbWave)))
		{
			nonIdenticalColors = qtrue;
		}
	}

	if (st0->bundle[0].alphaGen == AGEN_WAVEFORM)
	{
		if (memcmp(&st0->bundle[0].alphaWave, &st1->bundle[0].alphaWave, sizeof(stages[0].bundle[0].alphaWave)))
		{
			nonIdenticalColors = qtrue;
		}
	}

	if (nonIdenticalColors)
	{
		switch (mtEnv)
		{
		case GL_ADD:
		case GL_ADD_NONIDENTITY: mtEnv = GL_BLEND_ADD; break;
		case GL_MODULATE: mtEnv = GL_BLEND_MODULATE; break;
		}
	}

	switch (mtEnv) {
	case GL_MODULATE:
	case GL_ADD:
		swapLightmap = qtrue;
		break;
	default:
		swapLightmap = qfalse;
		break;
	}

	// make sure that lightmaps are in bundle 1
	if (swapLightmap && st0->bundle[0].isLightmap && !st0->mtEnv)
	{
		tmpBundle = st0->bundle[0];
		st0->bundle[0] = st1->bundle[0];
		st0->bundle[1] = tmpBundle;
	}
	else
	{
		if (st0->mtEnv)
			st0->bundle[2] = st1->bundle[0]; // add to third bundle
		else
			st0->bundle[1] = st1->bundle[0];
	}

	// use +cl blend shader for multi-lightmap stage
	if (st0->bundle[0].isLightmap && st1->bundle[0].isLightmap)
	{
		mtEnv = GL_BLEND_ADD;
	}

	// preserve lightmap style
	if (st1->lightmapStyle[0])
	{
		st0->lightmapStyle[1] = st1->lightmapStyle[0];
	}

	// set the new blend state bits
	st0->stateBits &= ~GLS_BLEND_BITS;
	st0->stateBits |= collapse[i].multitextureBlend;

	st0->mtEnv = mtEnv;
	shader.multitextureEnv = qtrue;

	st0->numTexBundles++;

	if ( st1->vk_pbr_flags ) 
	{
		st0->vk_pbr_flags = st1->vk_pbr_flags;
		st0->normalMap = st1->normalMap;
		st0->physicalMap = st1->physicalMap;
		VectorCopy4( st1->specularScale, st0->specularScale );
		VectorCopy4( st1->normalScale, st0->normalScale );
	}

	//
	// move down subsequent shaders
	//
	if (num_stages > 2)
	{
		memmove(st1, st1 + 1, sizeof(stages[0]) * (num_stages - 2));
	}

	Com_Memset(st0 + num_stages - 1, 0, sizeof(stages[0]));

	return 1;
}


// FindLiquidStage
static void FindLiquidStage( const int stage ) {
	int	i;

	shader.liquidStage = 0;

	if ( shader.liquidType == LIQUID_NONE ) {
		return;
	}

	for ( i = 0; i < stage; i++ ) {
		const shaderStage_t	*st = &stages[i];
		const unsigned int	blend = st->stateBits & GLS_BLEND_BITS;

		if ( !st->active ) {
			break;
		}

		if ( blend == ( GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ZERO ) ) {
			continue;
		}

		if ( blend == ( GLS_SRCBLEND_ZERO | GLS_DSTBLEND_SRC_COLOR ) ) {
			continue;
		}

		shader.liquidStage = i;
		return;
	}

	// Every stage was a modulation - textures/yavin/coolant_test is one such -
	// so there is no better answer than the first, and zero is what the path
	// used to do unconditionally.
}


static int tcmodWeight2( const shaderStage_t* st )
{
	int i;

	for ( i = 0; i < st->bundle[0].numTexMods; i++ ) {
		switch ( st->bundle[0].texMods[i].type ) {
		case TMOD_NONE:
		case TMOD_SCALE:
		case TMOD_TRANSFORM:
			break;
		default:
			return 0;
		}
	}
	return 1;
}


// FindLightingStage
static void FindLightingStage( const int stage ) {
	int i, selected, lightmap, whiteImage;

	shader.lightingBundle = 0;
	shader.lightingStage = -1;

	if ( shader.isSky || (shader.surfaceFlags & (SURF_NODLIGHT | SURF_SKY)) /* || shader.sort == SS_ENVIRONMENT || shader.sort >= SS_FOG */ ) {
		return;
	}

	selected = -2;
	lightmap = -2;
	whiteImage = -1;
	for ( i = 0; i < stage; i++ ) {
		const shaderStage_t *st = &stages[i];
		const textureBundle_t *b = &st->bundle[0];
		if ( !st->active ) {
			break;
		}
		if ( b->isLightmap ) {
			// 1. prefer stages near lightmap
			if ( selected == i - 1 ) {
				break;
			}
			lightmap = i;
			continue;
		}
		if ( b->tcGen != TCGEN_TEXTURE ) {
			continue;
		}
		if ( b->image[0] == tr.whiteImage ) {
			if ( whiteImage < 0 ) {
				whiteImage = i;
			}
			continue;
		}
		if ( selected >= 0 ) {
			// 2. skip detail textures
			if ( st->isDetail ) {
				continue;
			}
			// 3. prefer non-animated stages
			if ( stages[selected].bundle[0].numImageAnimations < b->numImageAnimations ) {
				continue;
			}
			// 4. prefer static tcgens
			if ( tcmodWeight2( &stages[selected] ) > tcmodWeight2( st ) ) {
				continue;
			}
			// 5. special case for lun3dm5 crete6gs stage #2
			if ( ( st->stateBits & GLS_BLEND_BITS ) == ( GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_SRC_COLOR ) ) {
				if ( ( stages[selected].stateBits & GLS_BLEND_BITS ) == ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_SRC_ALPHA ) ) {
					continue;
				}
			}
			// 6. special case for q3w8 bounce_red_v/bounce_blue_v
			if ( ( st->stateBits == ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE ) ) ) {
				if ( stages[selected].stateBits == ( GLS_DEPTHMASK_TRUE | GLS_ATEST_GE_80 ) ) {
					break;
				}
			}
		}
		selected = i;
		// 1. prefer stages near lightmap
		if ( i == lightmap + 1 ) {
			break;
		}
	}

	// 7. special case for simpsons_q3 textures/simpsons/generic_white - use the only available lighmap
	if ( selected < 0 /*&& whiteImage >= 0*/ && lightmap >= 0 ) {
		selected = lightmap;
	}

	if ( selected >= 0 ) {
		shader.lightingStage = selected;
		stages[selected].bundle[0].dlight = 1;
	}
}


/*
====================
FindLightingStage

Set shader.lightingStage and shader.lightingBundle depending from marked .dlight field
====================
*/
static void FindLightingBundle( void )
{
	int i, n;

	if ( shader.lightingStage < 0 ) {
		return;
	}

	shader.lightingStage = -1;

	if ( /*shader.isSky || (shader.surfaceFlags & (SURF_SKY)) || */ shader.sort == (float)SS_ENVIRONMENT || shader.sort >= (float)SS_FOG ) {
		return;
	}

	for ( i = 0; i < shader.numUnfoggedPasses; i++ ) {
		const shaderStage_t* st = &stages[i];
		if ( !st->active ) {
			break;
		}
		for ( n = 0; n < (int)st->numTexBundles; n++ ) {
			if ( st->bundle[n].dlight ) {
				shader.lightingStage = i;
				shader.lightingBundle = n;
			}
		}
	}
}

/*
=================
VertexLightingCollapse

If vertex lighting is enabled, only render a single
pass, trying to guess which is the correct one to best aproximate
what it is supposed to look like.
=================
*/

static qboolean EqualACgen( const shaderStage_t *st1, const shaderStage_t *st2 )
{
	if (st1 == nullptr || st2 == nullptr) {
		return qfalse;
	}

	if (st1->bundle[0].adjustColorsForFog != st2->bundle[0].adjustColorsForFog) {
		return qfalse;
	}

	return qtrue;
}

static qboolean EqualRGBgen( const shaderStage_t *st1, const shaderStage_t *st2 )
{
	if (st1 == nullptr || st2 == nullptr) {
		return qfalse;
	}

	if (st1->bundle[0].rgbGen != st2->bundle[0].rgbGen || st1->active != st2->active) {
		return qfalse;
	}

	if (st1->bundle[0].rgbGen == CGEN_CONST) {
		if (memcmp(st1->bundle[0].constantColor, st2->bundle[0].constantColor, 4) != 0) {
			return qfalse;
		}
	}

	if (st1->bundle[0].rgbGen == CGEN_WAVEFORM) {
		if (memcmp(&st1->bundle[0].rgbWave, &st2->bundle[0].rgbWave, sizeof(st1->bundle[0].rgbWave)) != 0) {
			return qfalse;
		}
	}

	if (st1->bundle[0].alphaGen != st2->bundle[0].alphaGen) {
		return qfalse;
	}

	if (st1->bundle[0].alphaGen == AGEN_CONST) {
		if (st1->bundle[0].rgbGen != CGEN_CONST) {
			if (st1->bundle[0].constantColor[3] != st2->bundle[0].constantColor[3]) {
				return qfalse;
			}
		}
	}

	if (st1->bundle[0].alphaGen == AGEN_WAVEFORM) {
		if (memcmp(&st1->bundle[0].alphaWave, &st2->bundle[0].alphaWave, sizeof(st1->bundle[0].alphaWave)) != 0) {
			return qfalse;
		}
	}

	if (st1->bundle[0].alphaGen == AGEN_DOT || st1->bundle[0].alphaGen == AGEN_ONE_MINUS_DOT) {
		if (st1->bundle[0].alphaMin != st2->bundle[0].alphaMin ||
			st1->bundle[0].alphaMax != st2->bundle[0].alphaMax) {
			return qfalse;
		}
	}

	return qtrue;
}

static qboolean EqualTCgen( int bundle, const shaderStage_t *st1, const shaderStage_t *st2 )
{
	const textureBundle_t* b1, * b2;
	const texModInfo_t* tm1, * tm2;
	int tm;

	if (st1 == nullptr || st2 == nullptr)
		return qfalse;

	if (st1->active != st2->active)
		return qfalse;

	b1 = &st1->bundle[bundle];
	b2 = &st2->bundle[bundle];

	if (b1->tcGen != b2->tcGen) {
		return qfalse;
	}

	if (b1->tcGen == TCGEN_VECTOR) {
		if (memcmp(b1->tcGenVectors, b2->tcGenVectors, sizeof(*b1->tcGenVectors) * 2) != 0) {
			return qfalse;
		}
	}

	//if ( b1->tcGen == TCGEN_ENVIRONMENT_MAPPED_FP ) {
	//	if ( b1->isScreenMap != b2->isScreenMap ) {
	//		return qfalse;
	//	}
	//}

	//if (b1->tcGen != TCGEN_LIGHTMAP && b1->isLightmap != b2->isLightmap && r_mergeLightmaps->integer) {
	//	return qfalse;
	//}

	if (b1->numTexMods != b2->numTexMods) {
		return qfalse;
	}

	for (tm = 0; tm < b1->numTexMods; tm++) {
		tm1 = &b1->texMods[tm];
		tm2 = &b2->texMods[tm];
		if (tm1->type != tm2->type) {
			return qfalse;
		}

		if (tm1->type == TMOD_TURBULENT || tm1->type == TMOD_STRETCH) {
			if (memcmp(&tm1->wave, &tm2->wave, sizeof(tm1->wave)) != 0) {
				return qfalse;
			}
			continue;
		}

		if (tm1->type == TMOD_SCROLL) {
			if (memcmp(tm1->translate, tm2->translate, sizeof(tm1->translate)) != 0) {
				return qfalse;
			}
			continue;
		}

		if (tm1->type == TMOD_SCALE) {
			if (memcmp(tm1->translate, tm2->translate, sizeof(tm1->translate)) != 0) {
				return qfalse;
			}
			continue;
		}

		if (tm1->type == TMOD_TRANSFORM) {
			if (memcmp(tm1->matrix, tm2->matrix, sizeof(tm1->matrix)) != 0) {
				return qfalse;
			}
			if (memcmp(tm1->translate, tm2->translate, sizeof(tm1->translate)) != 0) {
				return qfalse;
			}
			continue;
		}

		//if (tm1->type == TMOD_ROTATE && tm1->rotateSpeed != tm2->rotateSpeed) {
		//	return qfalse;
		//}
	}

	return qtrue;
}

/*
===================
ComputeDepthPrepass

How this shader takes part in the depth pre-pass, decided once here rather than
per surface per frame.

Three conditions have to hold before a surface may write depth ahead of the
scene, and each of them is a correctness condition rather than a saving:

  - it has to be opaque. SS_OPAQUE is the sort class, and everything after it
    either blends or is a decal that leans on the depth somebody else wrote.
    A blended surface does not own the depth of the pixels it covers;
  - it must not deform. A deform moves vertices at draw time, and the pre-pass
    would have to move them identically or write depth for geometry that is not
    where the main pass puts it. That is checked rather than arranged: the whole
    point of running the pre-pass through the ordinary tessellation path is that
    it cannot disagree - but numDeforms is cheap insurance and it is what the
    reference implementation does;
  - its first stage must not blend. A shader whose first stage is additive
    contributes light, not surface.

What is left is the distinction between the two kinds that do write depth: a
stage with an alpha test needs its texture to know its own shape, and one
without does not. The second can be drawn with nothing bound.

Only the first active stage is examined, and deliberately so: it is the one that
decides whether the surface is there at all. Later stages add to a surface whose
extent the first one already fixed.
===================
*/
static void ComputeDepthPrepass( void )
{
	int i;

	// Everything past SS_OPAQUE either blends or leans on depth somebody else
	// wrote, and the sky before it is at the far plane by construction. Asked
	// here rather than in the back end so that one place decides and the sweep
	// only has to ask.
	// Include SS_OPAQUE and alpha-tested opaque surfaces placed at SS_OPAQUE + 0.01f
	// (FX-12: foliage/grates write depth in pre-pass so GTAO sees them).
	if ( shader.sort < (float)SS_OPAQUE || shader.sort > (float)SS_OPAQUE + 0.02f ) {
		shader.depthPrepass = DEPTHPREPASS_SKIP;
		return;
	}

	// The conservative answer, and the one a shader keeps unless it earns
	// something better - including every deforming shader. A deform is not a
	// reason to skip: the sweep runs the ordinary tessellation path, so the
	// vertices it writes depth for are the ones the main pass will draw. It is
	// only a reason not to call the shader simple.
	shader.depthPrepass = DEPTHPREPASS_ALPHATESTED;

	if ( shader.numDeforms != 0 ) {
		return;
	}

	for ( i = 0; i < MAX_SHADER_STAGES; i++ ) {
		const shaderStage_t *pStage = &stages[i];

		if ( !pStage->active ) {
			continue;
		}

		if ( pStage->stateBits & ( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS ) ) {
			// Sorted opaque and yet its first stage blends. That is a surface
			// which adds light to what is behind it rather than replacing it,
			// and writing its depth would hide what it is adding to.
			shader.depthPrepass = DEPTHPREPASS_SKIP;
		} else if ( !( pStage->stateBits & GLS_ATEST_BITS ) ) {
			// Nothing can discard, so the driver is free to throw the fragment
			// shader away entirely once the pre-pass masks colour off. That is
			// where most of the saving in this whole feature lives, and it falls
			// out of the state bits rather than out of a second shader.
			shader.depthPrepass = DEPTHPREPASS_SIMPLE;
		}

		return;
	}
}

/*
===================
ComputeStageIteratorFunc

See if we can use on of the simple fastpath stage functions,
otherwise set to the generic stage function
===================
*/
static void ComputeStageIteratorFunc( void )
{
	//
	// see if this should go into the sky path
	//
	if (shader.isSky)
	{
		shader.optimalStageIteratorFunc = RB_StageIteratorSky;
	}
	// AFTER the sky and not before it: a material that says both is a material
	// that means the sky, because skyParms already answers "what colour is this
	// direction" and answering it twice would draw the box over the sky.
	else if (shader.backdropCube != nullptr)
	{
		shader.optimalStageIteratorFunc = RB_StageIteratorBackdrop;
	}
	else
	{
		shader.optimalStageIteratorFunc = RB_StageIteratorGeneric;
	}
}

// R_IsFakeLightVolume
static qboolean R_IsFakeLightVolume( void )
{
	int			i;
	qboolean	additiveClamped = qfalse;

	if ( shader.lightVolumeOverride != 0 ) {
		return (qboolean)( shader.lightVolumeOverride > 0 );
	}

	if ( shader.liquidType != LIQUID_NONE ) {
		return qfalse;
	}

	if ( shader.contentFlags & CONTENTS_SOLID ) {
		return qfalse;
	}

	// Recognize EF2/EF1 fake volumetric light cones & beam strips (texture/lights/volume_*,
	// texture/lights/acyel, texture/*/light_volume_*) which are nonsolid alphaGen dot
	// meshes and omit SURF_NOMARKS. Solid lamp fixtures (lightcone/lightfaces) are excluded above.
	if ( Q_stristr( shader.name, "lights/volume_" ) != nullptr ||
		 Q_stristr( shader.name, "light_volume_" ) != nullptr ||
		 Q_stristr( shader.name, "lights/acyel" ) != nullptr ||
		 Q_stristr( shader.name, "lights/acblue" ) != nullptr ||
		 Q_stristr( shader.name, "lights/acred" ) != nullptr ) {
		return qtrue;
	}

	if ( ( shader.surfaceFlags & ( SURF_NOMARKS | SURF_NOIMPACT ) ) != ( SURF_NOMARKS | SURF_NOIMPACT ) ) {
		return qfalse;
	}

	for ( i = 0; i < shader.numDeforms; i++ ) {
		if ( shader.deforms[i]->deformation == DEFORM_AUTOSPRITE ||
			 shader.deforms[i]->deformation == DEFORM_AUTOSPRITE2 ) {
			return qfalse;
		}
	}

	for ( i = 0; i < MAX_SHADER_STAGES; i++ ) {
		const shaderStage_t	*st = &stages[i];
		const image_t		*image;

		if ( !st->active ) {
			continue;
		}

		// A lightmap stage anywhere means the world is lighting this surface,
		// so it is a surface and not a light.
		if ( st->bundle[0].isLightmap || st->bundle[1].isLightmap ) {
			return qfalse;
		}

		if ( ( st->stateBits & GLS_BLEND_BITS ) != ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE ) ) {
			continue;
		}

		image = st->bundle[0].image[0];
		if ( image && ( image->flags & IMGFLAG_CLAMPTOEDGE ) ) {
			additiveClamped = qtrue;
		}
	}

	return additiveClamped;
}


// FinishShader

// Sky, liquid and decals: what the material says this surface IS, before
// anything is worked out about how to draw it.
static void SetShaderSurfaceClass( void )
{
	//
	// set sky stuff appropriate
	//
	if (shader.isSky) {
		shader.sort = SS_ENVIRONMENT;
	}

	// A liquid is what the material says it is, and the material says it with
	// `surfaceparm water` / `slime` / `lava`.
	if ( shader.liquidOverridden )
		shader.liquidType = shader.liquidOverride;
	else if ( shader.contentFlags & CONTENTS_LAVA )
		shader.liquidType = LIQUID_LAVA;
	else if ( shader.contentFlags & CONTENTS_SLIME )
		shader.liquidType = LIQUID_SLIME;
	else if ( shader.contentFlags & CONTENTS_WATER )
		shader.liquidType = LIQUID_WATER;
	else
		shader.liquidType = LIQUID_NONE;

	// VOL-05: populate typed liquid defaults when no explicit .dfm overrides exist.
	if ( shader.liquidType != LIQUID_NONE ) {
		if ( !shader.hasLiquidParams ||
			 ( !shader.liquidParams.hasOverrides && shader.liquidParams.kind != R_ToDfmLiquidKind( shader.liquidType ) ) ) {
			shader.liquidParams = df3::dfm::DefaultLiquidParams( R_ToDfmLiquidKind( shader.liquidType ) );
			shader.hasLiquidParams = qtrue;
		}
	}

	shader.fakeLightVolume = R_IsFakeLightVolume();

	//
	// set polygon offset
	//
	if (shader.polygonOffset && shader.sort == (float)SS_BAD) {
		shader.sort = SS_DECAL;
	}
}

// The lightmap stage, and the extra stages the light styles need.
//
// A style is a second lightmap for the same surface, blended on top, and a map
// can carry up to MAXLIGHTMAPS of them. Each one becomes a copy of the lightmap
// stage with its own image and its own texture coordinate generator.
static void ExpandLightmapStyles( void )
{
	int i, lmStage, numStyles;

	//
	// set lightmap stage
	//
	for( lmStage = 0; lmStage < MAX_SHADER_STAGES; lmStage++ )
	{
		shaderStage_t *pStage = &stages[lmStage];

		if ( pStage->active && pStage->bundle[0].isLightmap )
			break;
	}

	if ( lmStage < MAX_SHADER_STAGES )
	{
		if ( shader.lightmapIndex[0] == LIGHTMAP_BY_VERTEX )
		{
			if ( lmStage == 0 )	//< MAX_SHADER_STAGES-1)
			{//copy the rest down over the lightmap slot
				memmove(&stages[lmStage], &stages[lmStage+1], sizeof(shaderStage_t) * ( MAX_SHADER_STAGES - lmStage - 1 ));
				memset(&stages[MAX_SHADER_STAGES-1], 0, sizeof(shaderStage_t));
				//change blending on the moved down stage
				stages[lmStage].stateBits = GLS_DEFAULT;
			}
			//change anything that was moved down (or the *white if LM is first) to use vertex color
			stages[lmStage].bundle[0].rgbGen = CGEN_EXACT_VERTEX;
			stages[lmStage].bundle[0].alphaGen = AGEN_SKIP;
			lmStage = MAX_SHADER_STAGES;	//skip the style checking below
		}
	}

	if ( lmStage < MAX_SHADER_STAGES )// && !r_fullbright->value)
	{
		for( numStyles =0 ; numStyles < MAXLIGHTMAPS; numStyles++ ) {
			if ( shader.styles[numStyles] >= LS_UNUSED )
				break;
		}

		numStyles--;

		if ( numStyles > 0 )
		{
			for( i = MAX_SHADER_STAGES - 1; i > lmStage+numStyles; i-- )
				stages[i] = stages[i-numStyles];

			for( i = 0; i <numStyles; i++ )
			{
				stages[lmStage+i+1] = stages[lmStage];
				
				shaderStage_t *pStage = &stages[lmStage+i+1];

				if ( shader.lightmapIndex[ i + 1 ] == LIGHTMAP_BY_VERTEX ) {
					pStage->bundle[0].image[0] = tr.whiteImage;
				}
				else if ( shader.lightmapIndex[ i + 1 ] < 0 ) {
					Com_Error( ERR_DROP, "FinishShader: light style with no light map or vertex color for shader %s", shader.name);
				}
				else {
					pStage->bundle[0].image[0] = tr.lightmaps[shader.lightmapIndex[i+1]];
					pStage->bundle[0].tcGen = (texCoordGen_t)( TCGEN_LIGHTMAP + i + 1 );
#ifdef HDR_DELUXE_LIGHTMAP
					if ( r_deluxeMapping->integer && tr.worldDeluxeMapping )
						pStage->bundle[0].deluxeMap = tr.deluxemaps[shader.lightmapIndex[0]];
#endif
				}

				pStage->bundle[0].rgbGen = CGEN_LIGHTMAPSTYLE;
				pStage->stateBits &= ~(GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS);
				pStage->stateBits |= GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE;
			}
		}

		for( i = 0; i <= numStyles; i++ )
			stages[lmStage+i].lightmapStyle[0] = shader.styles[i];
	}
}

// Walk the stages, fill in what the material did not say, and drop the ones
// that cannot draw. Returns how many are left, and sets hasLightmapStage on the
// way past because this loop is the only place it can be known.
static int SetupStages( qboolean *hasLightmapStage )
{
	int stage;

	*hasLightmapStage = qfalse;

	//
	// set appropriate stage information
	//
	for (stage = 0; stage < MAX_SHADER_STAGES;)
	{
		shaderStage_t* pStage = &stages[stage];

		if (!pStage->active) {
			break;
		}

		// check for a missing texture
		if (!pStage->bundle[0].image[0])
		{
			vk_debug("Shader %s has a stage with no image\n", shader.name);
			pStage->active = qfalse;
			stage++;
			continue;
		}

		//
		// ditch this stage if it's detail and detail textures are disabled
		//
		if (pStage->isDetail && !r_detailTextures->integer)
		{
			int index;

			for (index = stage + 1; index < MAX_SHADER_STAGES; index++)
			{
				if (!stages[index].active)
					break;
			}

			if (index < MAX_SHADER_STAGES)
				memmove(pStage, pStage + 1, sizeof(*pStage) * (index - stage));
			else
			{
				if (stage + 1 < MAX_SHADER_STAGES)
					memmove(pStage, pStage + 1, sizeof(*pStage) * (index - stage - 1));

				Com_Memset(&stages[index - 1], 0, sizeof(*stages));
			}

			continue;
		}

		//
		// default texture coordinate generation
		//
		if (pStage->bundle[0].isLightmap) {
			if (pStage->bundle[0].tcGen == TCGEN_BAD) {
				pStage->bundle[0].tcGen = TCGEN_LIGHTMAP;
#ifdef HDR_DELUXE_LIGHTMAP
				//if (r_deluxeMapping->integer && tr.worldDeluxeMapping)
				//	pStage->bundle[0].tcGen = TCGEN_LIGHTMAP;
#endif

			}
			*hasLightmapStage = qtrue;
		}
		else {
			if (pStage->bundle[0].tcGen == TCGEN_BAD) {
				pStage->bundle[0].tcGen = TCGEN_TEXTURE;
			}
		}

		// not a true lightmap but we want to leave existing
		// behaviour in place and not print out a warning
		//if (pStage->rgbGen == CGEN_VERTEX) {
		//  vertexLightmap = qtrue;
		//}

		//
		// determine sort order and fog color adjustment
		//
		if ((pStage->stateBits & (GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS)) &&
			(stages[0].stateBits & (GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS))) {
			int blendSrcBits = pStage->stateBits & GLS_SRCBLEND_BITS;
			int blendDstBits = pStage->stateBits & GLS_DSTBLEND_BITS;

			// fog color adjustment only works for blend modes that have a contribution
			// that aproaches 0 as the modulate values aproach 0 --
			// GL_ONE, GL_ONE
			// GL_ZERO, GL_ONE_MINUS_SRC_COLOR
			// GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA

			// modulate, additive
			if (((blendSrcBits == GLS_SRCBLEND_ONE) && (blendDstBits == GLS_DSTBLEND_ONE)) ||
				((blendSrcBits == GLS_SRCBLEND_ZERO) && (blendDstBits == GLS_DSTBLEND_ONE_MINUS_SRC_COLOR))) {
				pStage->bundle[0].adjustColorsForFog = ACFF_MODULATE_RGB;
			}
			// strict blend
			else if ((blendSrcBits == GLS_SRCBLEND_SRC_ALPHA) && (blendDstBits == GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA))
			{
				pStage->bundle[0].adjustColorsForFog = ACFF_MODULATE_ALPHA;
			}
			// premultiplied alpha
			else if ((blendSrcBits == GLS_SRCBLEND_ONE) && (blendDstBits == GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA))
			{
				pStage->bundle[0].adjustColorsForFog = ACFF_MODULATE_RGBA;
			}
			else {
				// we can't adjust this one correctly, so it won't be exactly correct in fog
			}

			// don't screw with sort order if this is a portal or environment
			if ( !shader.sort ) {
				// see through item, like a grill or grate
				if ( pStage->stateBits & GLS_DEPTHMASK_TRUE ) {
					shader.sort = SS_SEE_THROUGH;
				} else {
					if (( blendSrcBits == GLS_SRCBLEND_ONE ) && ( blendDstBits == GLS_DSTBLEND_ONE ))
					{
						// GL_ONE GL_ONE needs to come a bit later
						shader.sort = SS_BLEND1;
					}
					else
					{
						shader.sort = SS_BLEND0;
					}
				}
			}
		}

		stage++;
	}

	// there are times when you will need to manually apply a sort to
	// opaque alpha tested shaders that have later blend passes
	if ( !shader.sort ) {
		shader.sort = SS_OPAQUE;
	}

	return stage;
}

// Colours that are already known to match need no second comparison later.
static void FixRedundantAlphaGen( void )
{
	int i;

	// fix alphaGen flags to avoid redundant comparisons in R_ComputeColors()
	for (i = 0; i < MAX_SHADER_STAGES; i++) {
		shaderStage_t* pStage = &stages[i];
		if (!pStage->active)
			break;
		if (pStage->bundle[0].rgbGen == CGEN_IDENTITY && pStage->bundle[0].alphaGen == AGEN_IDENTITY)
			pStage->bundle[0].alphaGen = AGEN_SKIP;
		else if (pStage->bundle[0].rgbGen == CGEN_CONST && pStage->bundle[0].alphaGen == AGEN_CONST)
			pStage->bundle[0].alphaGen = AGEN_SKIP;
		else if (pStage->bundle[0].rgbGen == CGEN_VERTEX && pStage->bundle[0].alphaGen == AGEN_VERTEX)
			pStage->bundle[0].alphaGen = AGEN_SKIP;
	}
}

// Two stages that between them say what one stage could. Returns the new count.
static int CollapseIdentityStages( int stage )
{
	// identity texture + "filter" whiteimage rgbGen == texture + rgbGen
	if ( stage > 1 ) {
		if ( stages[0].bundle[0].rgbGen == CGEN_IDENTITY && stages[0].bundle[0].alphaGen == AGEN_SKIP && stages[1].bundle[0].alphaGen == AGEN_SKIP ) {
			if ( ( stages[1].stateBits & GLS_BLEND_BITS ) == ( GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ZERO ) ) {
				if ( stages[1].bundle[0].image[0] == tr.whiteImage && !stages[1].bundle[0].dlight ) {
					// .dfo models (LIGHTMAP_NONE) using a $lightmap .dfm (e.g. console_on, fern3)
					// must fall back to dynamic lightgrid lighting instead of fullbright whiteImage.
					const qboolean modelLightmapFallback =
						( shader.lightmapIndex[0] == LIGHTMAP_NONE && stages[1].bundle[0].isLightmap &&
						  ( stages[1].bundle[0].rgbGen == CGEN_IDENTITY || stages[1].bundle[0].rgbGen == CGEN_IDENTITY_LIGHTING ) )
						? qtrue : qfalse;
					stages[0].bundle[0].rgbGen = modelLightmapFallback ? CGEN_LIGHTING_DIFFUSE : stages[1].bundle[0].rgbGen;
					if ( stage > 2 ) {
						memmove( &stages[1], &stages[2], sizeof( stages[0] ) * ( stage - 2 ) );
					}
					stages[stage - 1].active = qfalse;
					stage--;
				}
			}
		}
	}

	// whiteimage + "filter" texture == texture
	if (stage > 1 && stages[0].bundle[0].image[0] == tr.whiteImage && stages[0].bundle[0].numImageAnimations <= 1 && stages[0].bundle[0].rgbGen == CGEN_IDENTITY && stages[0].bundle[0].alphaGen == AGEN_SKIP) {
		if ((stages[1].stateBits & ~GLS_DEPTHFUNC_EQUAL) == (GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ZERO)) {
			const qboolean modelLightmapFallback =
				( shader.lightmapIndex[0] == LIGHTMAP_NONE && stages[0].bundle[0].isLightmap &&
				  ( stages[1].bundle[0].rgbGen == CGEN_IDENTITY || stages[1].bundle[0].rgbGen == CGEN_IDENTITY_LIGHTING || stages[1].bundle[0].rgbGen == CGEN_BAD ) )
				? qtrue : qfalse;
			stages[1].stateBits = stages[0].stateBits & (GLS_DEPTHMASK_TRUE | GLS_DEPTHTEST_DISABLE | GLS_DEPTHFUNC_EQUAL);
			if ( modelLightmapFallback ) {
				stages[1].bundle[0].rgbGen = CGEN_LIGHTING_DIFFUSE;
			}
			memmove(&stages[0], &stages[1], sizeof(stages[0]) * (stage - 1));
			stages[stage - 1].active = qfalse;
			stage--;
		}
	}

	return stage;
}

static int CollapseMultitextureStages( int stage )
{
	int i;

	//
	// look for multitexture potential
	//
	//if (r_ext_multitexture->integer) {
	for (i = 0; i < stage - 1; i++) {
		stage -= CollapseMultitexture(stages[i + 0].stateBits, &stages[i + 0], &stages[i + 1], stage - i, ( i == 0 ? qtrue: qfalse ) );
	}
	//}
	return stage;
}

static void SetSortAndFogPass( int stage )
{
	//
	// compute number of passes
	//
	shader.numUnfoggedPasses = stage;

	// fogonly shaders don't have any normal passes
	// A BACKDROP NEEDS A STAGE, AND THE FIRST VERSION OF THIS SAID IT DID NOT.
	if (stage == 0 && !shader.isSky) {
		shader.sort = SS_FOG;
	}

	if (shader.sort <= (float)SS_SEE_THROUGH) {
		const bool isDecal = (shader.sort == (float)SS_DECAL);
		const bool writesDepth = (stage > 0) && ((stages[0].stateBits & GLS_DEPTHMASK_TRUE) != 0);
		if (df3::decals::DecalNeedsFogPass(isDecal, writesDepth)) {
			shader.fogPass = FP_EQUAL;
		}
	}
	else if (shader.contentFlags & CONTENTS_FOG) {
		shader.fogPass = FP_LE;
	}
}

// Which of the generated shaders draws this stage: how many textures it samples
// and how it combines them.
static void SelectStageShaderType( shaderStage_t *pStage, Vk_Pipeline_Def *def )
{
	switch (pStage->mtEnv) {
	case GL_MODULATE:
		pStage->tessFlags = TESS_RGBA0 | TESS_ST0 | TESS_ST1;
		def->shader_type = TYPE_MULTI_TEXTURE_MUL2;
		break;
	case GL_ADD:
		pStage->tessFlags = TESS_RGBA0 | TESS_ST0 | TESS_ST1;
		def->shader_type = TYPE_MULTI_TEXTURE_ADD2_IDENTITY;
		break;
	case GL_ADD_NONIDENTITY:
		pStage->tessFlags = TESS_RGBA0 | TESS_ST0 | TESS_ST1;
		def->shader_type = TYPE_MULTI_TEXTURE_ADD2;
		break;

	case GL_BLEND_MODULATE:
		pStage->tessFlags = TESS_RGBA0 | TESS_RGBA1 | TESS_ST0 | TESS_ST1;
		def->shader_type = TYPE_BLEND2_MUL;
		break;
	case GL_BLEND_ADD:
		pStage->tessFlags = TESS_RGBA0 | TESS_RGBA1 | TESS_ST0 | TESS_ST1;
		def->shader_type = TYPE_BLEND2_ADD;
		break;
	case GL_BLEND_ALPHA:
		pStage->tessFlags = TESS_RGBA0 | TESS_RGBA1 | TESS_ST0 | TESS_ST1;
		def->shader_type = TYPE_BLEND2_ALPHA;
		break;
	case GL_BLEND_ONE_MINUS_ALPHA:
		pStage->tessFlags = TESS_RGBA0 | TESS_RGBA1 | TESS_ST0 | TESS_ST1;
		def->shader_type = TYPE_BLEND2_ONE_MINUS_ALPHA;
		break;
	case GL_BLEND_MIX_ALPHA:
		pStage->tessFlags = TESS_RGBA0 | TESS_RGBA1 | TESS_ST0 | TESS_ST1;
		def->shader_type = TYPE_BLEND2_MIX_ALPHA;
		break;
	case GL_BLEND_MIX_ONE_MINUS_ALPHA:
		pStage->tessFlags = TESS_RGBA0 | TESS_RGBA1 | TESS_ST0 | TESS_ST1;
		def->shader_type = TYPE_BLEND2_MIX_ONE_MINUS_ALPHA;
		break;
	case GL_BLEND_DST_COLOR_SRC_ALPHA:
		pStage->tessFlags = TESS_RGBA0 | TESS_RGBA1 | TESS_ST0 | TESS_ST1;
		def->shader_type = TYPE_BLEND2_DST_COLOR_SRC_ALPHA;
		break;

	default:
		pStage->tessFlags = TESS_RGBA0 | TESS_ST0;
		def->shader_type = TYPE_SINGLE_TEXTURE;
		break;
	}
}

// MAT-04: TCGEN_ENVIRONMENT_MAPPED is computed by RB_CalcEnvironmentTexCoords
// on CPU tess and by GenTexCoords() on GPU VBO models, eliminating the USE_ENV
// vertex shader permutation axis. Ensure normals are populated for CPU tess.
static void EnsureEnvironmentNormals( const shaderStage_t *pStage )
{
	for ( uint32_t n = 0; n < pStage->numTexBundles; n++ ) {
		const textureBundle_t &bnd = pStage->bundle[n];
		if ( ( bnd.tcGen == TCGEN_ENVIRONMENT_MAPPED && !bnd.isLightmap ) ||
			 bnd.alphaGen == AGEN_DOT || bnd.alphaGen == AGEN_ONE_MINUS_DOT ) {
			shader.tessFlags |= TESS_NNN;
			return;
		}
	}
}

#ifdef USE_VK_PBR
// Explicit PBR material telemetry (MAT-03 / AST-18).
//
// Texture suffix probing (_n, _rmo, _orm, ...) has been removed: PBR maps are
// declared explicitly in .dfm (or legacy .shader) definitions. Both maps are
// still required together (AST-18); half-declared stages are dropped and counted.
static int	explicitPbrStages = 0;
static int	halfMaterials = 0;

extern int R_ImageDataLoadCount( void );

void R_ReportMaterialMaps( void )
{
	CL_RefPrintf( PRINT_ALL, "materials: %d .dfm loaded, %d explicit PBR stage(s), %d data/ PNG(s)\n",
		tr_shFromDfm, explicitPbrStages, R_ImageDataLoadCount() );
	if ( halfMaterials ) {
		CL_RefPrintf( PRINT_WARNING, "%d stage(s) had only one of the two material "
			"maps and use neither: both are required (AST-18)\n", halfMaterials );
	}
	explicitPbrStages = 0;
	halfMaterials = 0;
}

// BOTH MAPS OR NEITHER - the owner's decision of 24.09 on AST-18.
static void RequireBothMaterialMaps( shaderStage_t *pStage )
{
	const qboolean hasNormal = pStage->normalMap ? qtrue : qfalse;
	const qboolean hasPhysical = pStage->physicalMap ? qtrue : qfalse;

	if ( hasNormal && hasPhysical ) {
		explicitPbrStages++;
		return;
	}
	if ( !hasNormal && !hasPhysical ) {
		return;
	}

	CL_RefPrintf( PRINT_DEVELOPER, "shader '%s': a %s map and no %s map - both are "
		"required, the stage uses neither\n", shader.name,
		hasNormal ? "normal" : "physical", hasNormal ? "physical" : "normal" );

	pStage->normalMap = nullptr;
	pStage->normalMapType = PHYS_NONE;
	pStage->physicalMap = nullptr;
	pStage->physicalMapType = PHYS_NONE;
	pStage->vk_pbr_flags &= ~( PBR_HAS_NORMALMAP | PBR_HAS_PHYSICALMAP );
	halfMaterials++;
}
#endif

// What lights this stage, and what the vertex shader therefore has to produce.
static void SelectStageLighting( shaderStage_t *pStage, Vk_Pipeline_Def *def )
{
	if ( pStage->numTexBundles > 1 && pStage->bundle[1].isLightmap && !pStage->bundle[0].isLightmap )
		def->vk_light_flags |= LIGHTDEF_USE_LIGHTMAP;

	else if ( pStage->bundle[0].rgbGen == CGEN_LIGHTING_DIFFUSE ||
			  pStage->bundle[0].rgbGen == CGEN_LIGHTING_DIFFUSE_ENTITY )
	{
		def->vk_light_flags |= LIGHTDEF_USE_LIGHT_VECTOR;
	}

	else if ( pStage->bundle[0].rgbGen == CGEN_VERTEX || 
			  pStage->bundle[0].rgbGen == CGEN_EXACT_VERTEX )
		def->vk_light_flags |= LIGHTDEF_USE_LIGHT_VERTEX;
#ifdef USE_VK_PBR
	RequireBothMaterialMaps( pStage );
	def->vk_pbr_flags = pStage->vk_pbr_flags;
#endif

	// AND THE STAGE THE OTHER PATH WOULD HAVE LIT, when none of the three above
	// claimed it.
	if ( def->vk_light_flags == 0
		&& shader.lightingStage >= 0 && pStage == &stages[shader.lightingStage] )
	{
		def->vk_light_flags |= LIGHTDEF_USE_LIGHT_DYNAMIC;
	}

	if ( def->vk_light_flags ) 
	{
		pStage->tessFlags |= TESS_TANGENT | TESS_NNN;

		if ( !(def->vk_light_flags & LIGHTDEF_USE_LIGHT_VECTOR) )
			pStage->tessFlags |= TESS_LIGHTDIR;

#ifdef HDR_DELUXE_LIGHTMAP
		if ( def->vk_light_flags & LIGHTDEF_USE_LIGHTMAP && pStage->bundle[1].deluxeMap )
			def->vk_pbr_flags |= PBR_HAS_DELUXEMAP;
#endif
	}
}

// One pipeline per stage, plus one for each of the two things a stage can be
// asked to be later: seen in a mirror, and drawn as a depth fragment.
static void BuildStagePipelines( int stage )
{
	// create pipelines for each shader stage
	Vk_Pipeline_Def def;
	int i;

	Com_Memset(&def, 0, sizeof( def ) );
	def.face_culling = shader.cullType;
	def.polygon_offset = shader.polygonOffset;

	if ((stages[0].stateBits & GLS_DEPTHMASK_TRUE) == 0) {
		def.allow_discard = 1;
	}

	for ( i = 0; i < stage; i++ )
	{
		shaderStage_t *pStage = &stages[i];
		Vk_Shader_Type stype;

		def.state_bits = pStage->stateBits;
		def.vk_light_flags = 0;
		def.vk_pbr_flags = 0;

		SelectStageShaderType( pStage, &def );
		EnsureEnvironmentNormals( pStage );

		if ( pStage->ss && pStage->ss->type ) {
			def.face_culling = CT_TWO_SIDED;
		}

		if ( def.shader_type >= TYPE_GENERIC_BEGIN )
			SelectStageLighting( pStage, &def );

		stype = def.shader_type;
		def.mirror = qfalse;
		// vk_pipeline_eager rather than qtrue - SHD-14. These two are where a
		// retail load builds three hundred pipelines and spends 376 ms of 2089
		// doing it, and vk_bind_pipeline already builds one on demand.
		pStage->vk_pipeline[0] = vk_find_pipeline_ext(0, &def, vk_pipeline_eager());
		if (pStage->depthFragment) {
			def.shader_type = TYPE_SINGLE_TEXTURE_DF;
			pStage->vk_pipeline_df = vk_find_pipeline_ext(0, &def, vk_pipeline_eager());
			def.shader_type = stype;
		}

		def.mirror = qtrue;
		def.vk_pbr_flags = 0;
		pStage->vk_mirror_pipeline[0] = vk_find_pipeline_ext(0, &def, qfalse);
		if (pStage->depthFragment) {
			def.shader_type = TYPE_SINGLE_TEXTURE_DF;
			pStage->vk_mirror_pipeline_df = vk_find_pipeline_ext(0, &def, qfalse);
			def.shader_type = stype;
		}

		// this will be a copy of the vk_pipeline[0] but with faceculling disabled
		pStage->vk_2d_pipeline = 0;
	}
}

#ifdef USE_FOG_COLLAPSE
// A second pipeline for the one-stage world materials with the fog folded into
// it, so a fogged surface is one draw rather than two.
static void BuildFogCollapsePipelines( int stage )
{
	// single-stage, combined fog pipelines for world surfaces
	//if (vk.maxBoundDescriptorSets >= 6 && stage == 1 && tr.mapLoading && !(shader.contentFlags & CONTENTS_FOG)) {
	if (vk.maxBoundDescriptorSets >= 6 && stage == 1 && tr.mapLoading && !(shader.contentFlags & CONTENTS_FOG)) {
		Vk_Pipeline_Def def;
		Vk_Pipeline_Def def_mirror;
		
		shaderStage_t *pStage = &stages[0];

		vk_get_pipeline_def(pStage->vk_pipeline[0], &def);
		vk_get_pipeline_def(pStage->vk_mirror_pipeline[0], &def_mirror);
		
		def.fog_stage = 1;
		def_mirror.fog_stage = 1;
		pStage->vk_pipeline[1] = vk_find_pipeline_ext(0, &def, qfalse);
		pStage->vk_mirror_pipeline[1] = vk_find_pipeline_ext(0, &def_mirror, qfalse);

		shader.fogCollapse = qtrue;
		//stages[0].adjustColorsForFog = ACFF_NONE;
	}
}
#endif

// Per-stage work that the stage after can be told to skip.
//
// If the next stage generates the same texture coordinates, or the same colours
// from the same inputs, the arrays are already in the vertex buffer and it can
// use them where they lie.
static void TrimRedundantStageWork( void )
{
	shaderStage_t *lastStage[NUM_TEXTURE_BUNDLES];
	int i, n;

	// try to avoid redundant per-stage computations
	Com_Memset(lastStage, 0, sizeof(lastStage));
	for (i = 0; i < shader.numUnfoggedPasses - 1; i++) {
		if (!stages[i + 1].active)
			break;
		for (n = 0; n < NUM_TEXTURE_BUNDLES; n++) {
			if (stages[i].bundle[n].image[0] != nullptr) {
				lastStage[n] = &stages[i];
			}
			if ( EqualTCgen( n, lastStage[ n ], &stages[ i+1 ] ) && (lastStage[n]->tessFlags & (TESS_ST0 << n) ) ) {
				stages[i + 1].tessFlags &= ~(TESS_ST0 << n);
			}
			if ( EqualRGBgen( lastStage[n], &stages[ i+1 ] ) && EqualACgen( lastStage[n], &stages[ i+1 ] ) && (lastStage[n]->tessFlags & (TESS_RGBA0 << n) ) ) {
				stages[i + 1].tessFlags &= ~(TESS_RGBA0 << n);
			}
		}
	}
}

static void FixZeroStretchAmplitude( void )
{
	int i, n, m;

	// make sure that amplitude for TMOD_STRETCH is not zero
	for (i = 0; i < shader.numUnfoggedPasses; i++) {
		if (!stages[i].active) {
			continue;
		}
		for (n = 0; n < (int)stages[i].numTexBundles; n++) {
			for (m = 0; m < stages[i].bundle[n].numTexMods; m++) {
				if (stages[i].bundle[n].texMods[m].type == TMOD_STRETCH) {
					if (fabsf(stages[i].bundle[n].texMods[m].wave.amplitude) < EPSILON) {
						if (stages[i].bundle[n].texMods[m].wave.amplitude >= 0.0f) {
							stages[i].bundle[n].texMods[m].wave.amplitude = EPSILON;
						}
						else {
							stages[i].bundle[n].texMods[m].wave.amplitude = -EPSILON;
						}
					}
				}
			}
		}
	}
}

// UseDistanceFieldPipeline
static void UseDistanceFieldPipeline( int stage )
{
	Vk_Pipeline_Def def;

	if ( !shader.distanceField || stage < 1 ) {
		return;
	}

	vk_get_pipeline_def( stages[0].vk_pipeline[0], &def );

	def.shader_type = TYPE_SINGLE_TEXTURE_MSDF;
	def.face_culling = CT_TWO_SIDED;
	def.vk_light_flags = 0;
#ifdef USE_VK_PBR
	def.vk_pbr_flags = 0;
#endif

	stages[0].vk_pipeline[0] = vk_find_pipeline_ext( 0, &def, vk_pipeline_eager() );

	// The two-dimensional pipeline is derived from that one, lazily, and a
	// nought is what makes it derive again.
	stages[0].vk_2d_pipeline = 0;
}

static void FinalizeShaderScratch( void )
{
	qboolean	hasLightmapStage;
	int			stage, i;

	SetShaderSurfaceClass();
	ExpandLightmapStyles();

	{
		const int64_t	t = Sys_Nanoseconds();
		stage = SetupStages( &hasLightmapStage );
		tr_shSetupNs += Sys_Nanoseconds() - t;
	}

	FixRedundantAlphaGen();

	// Baked world geometry (misc_model compiled into model 0 with lm >= 0) can
	// reference a model material whose explicit stage specifies rgbGen lightingDiffuse
	// (e.g. models/map_objects/yavin/tree09). On tr.worldEntity lightingDiffuse reads
	// zero entity light and renders pitch black; promote it to the cluster's baked
	// lightmap (+ deluxemap) so it participates in unified world PBR lighting.
	if ( shader.lightmapIndex[0] >= 0 && shader.lightmapIndex[0] < tr.numLightmaps &&
		 !hasLightmapStage && stage >= 1 && stage < MAX_SHADER_STAGES &&
		 stages[0].active && !stages[0].bundle[0].isLightmap &&
		 ( stages[0].stateBits & GLS_BLEND_BITS ) == 0 &&
		 stages[0].bundle[0].rgbGen == CGEN_LIGHTING_DIFFUSE )
	{
		if ( stage > 1 ) {
			memmove( &stages[2], &stages[1], sizeof( stages[0] ) * ( stage - 1 ) );
		}
		stages[0].bundle[0].rgbGen = CGEN_IDENTITY;
		Com_Memset( &stages[1], 0, sizeof( stages[1] ) );
		stages[1].active = qtrue;
		stages[1].bundle[0].isLightmap = qtrue;
		stages[1].bundle[0].tcGen = TCGEN_LIGHTMAP;
		stages[1].bundle[0].rgbGen = CGEN_IDENTITY;
		stages[1].bundle[0].alphaGen = AGEN_IDENTITY;
		stages[1].bundle[0].image[0] = tr.lightmaps[shader.lightmapIndex[0]];
#ifdef HDR_DELUXE_LIGHTMAP
		if ( r_deluxeMapping->integer && tr.worldDeluxeMapping ) {
			stages[1].bundle[0].deluxeMap = tr.deluxemaps[shader.lightmapIndex[0]];
		}
#endif
		stages[1].stateBits = GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ZERO;
		stage++;
		hasLightmapStage = qtrue;
	}

	//
	// if we are in r_vertexLight mode, never use a lightmap texture
	//
	if (stage > 1 && (r_vertexLight->integer && !r_uiFullScreen->integer)) {
		//VertexLightingCollapse();
		//stage = 1;
		//rww - since this does bad things, I am commenting it out for now. If you want to attempt a fix, feel free.
		hasLightmapStage = qfalse;
	}

	stage = CollapseIdentityStages( stage );

	for (i = 0; i < stage; i++) {
		stages[i].numTexBundles = 1;
	}

	FindLightingStage( stage );
	stage = CollapseMultitextureStages( stage );

	// After the collapse, deliberately: it merges stages and renumbers what is
	// left, so a stage index chosen before it names a different stage after it.
	FindLiquidStage( stage );

	if (shader.lightmapIndex[0] >= 0 && !hasLightmapStage)
	{
		// EF2/EF1 maps pass cluster lightmap indices even to explicit unlit/emissive/blend .dfm shaders.
		memcpy(shader.lightmapIndex, lightmapsNone, sizeof(shader.lightmapIndex));
		memcpy(shader.styles, stylesDefault, sizeof(shader.styles));
	}

	SetSortAndFogPass( stage );

#ifdef USE_VBO_SS
	// ENV-01: Auto-populate 3D vertical grass surfaceSprites on outdoor terrain grass/moss
	// materials (SFA, Drull, Attrexian, Holodeck Temple/Western) without re-baking .dfw.
	if ( !shader.isSky && !shader.polygonOffset && shader.lightmapIndex[0] >= 0 &&
		 shader.surface_sprites.num_stages == 0 && stage > 0 && stage < MAX_SHADER_STAGES &&
		 shader.name[0] )
	{
		char lowName[MAX_QPATH];
		Q_strncpyz( lowName, shader.name, sizeof( lowName ) );
		Q_strlwr( lowName );
		const bool isOutdoorGrass =
			( strstr( lowName, "sfgrass" ) != nullptr ||
			  strstr( lowName, "newgrass" ) != nullptr ||
			  strstr( lowName, "1_grass" ) != nullptr ||
			  strstr( lowName, "t_grass" ) != nullptr ||
			  strstr( lowName, "grassdirt" ) != nullptr ||
			  strstr( lowName, "mossground" ) != nullptr ) &&
			strstr( lowName, "trim" ) == nullptr &&
			strstr( lowName, "wall" ) == nullptr &&
			strstr( lowName, "models/" ) == nullptr;
		if ( isOutdoorGrass )
		{
			image_t *grassImg = R_FindImageFile( "texture/env/grass_tuft",
				IMGFLAG_MIPMAP | IMGFLAG_PICMIP | IMGFLAG_CLAMPTOEDGE, 0 );
			if ( grassImg && grassImg != tr.defaultImage )
			{
				shaderStage_t *ssStage = &stages[stage];
				Com_Memset( ssStage, 0, sizeof( *ssStage ) );
				ssStage->active = qtrue;
				ssStage->numTexBundles = 1;
				ssStage->bundle[0].image[0] = grassImg;
				ssStage->bundle[0].tcGen = TCGEN_TEXTURE;
				ssStage->bundle[0].rgbGen = CGEN_EXACT_VERTEX;
				ssStage->bundle[0].alphaGen = AGEN_IDENTITY;
				ssStage->stateBits = GLS_ATEST_GE_80 | GLS_DEPTHMASK_TRUE;
				ssStage->ss = (surfaceSprite_t *)R_Hunk_Alloc( sizeof( surfaceSprite_t ), h_low );
				Com_Memset( ssStage->ss, 0, sizeof( *ssStage->ss ) );
				ssStage->ss->type = SURFSPRITE_VERTICAL;
				ssStage->ss->width = 16.0f;
				ssStage->ss->height = 14.0f;
				ssStage->ss->density = 2.2f;
				ssStage->ss->wind = 0.35f;
				ssStage->ss->windIdle = 0.25f;
				ssStage->ss->fadeDist = 720.0f;
				ssStage->ss->fadeMax = 960.0f;
				ssStage->ss->fadeScale = 0.5f;
				ssStage->ss->fxAlphaStart = 1.0f;
				ssStage->ss->fxAlphaEnd = 0.0f;
				ssStage->ss->facing = SURFSPRITE_FACING_NORMAL;
				ssStage->ss->cards = 2;
				shader.surface_sprites.num_stages = 1;
				stage++;
			}
		}
	}
#endif

	shader.tessFlags = TESS_XYZ;
	stages[0].tessFlags = TESS_RGBA0 | TESS_ST0;

	{
		const int64_t	t = Sys_Nanoseconds();

		BuildStagePipelines( stage );

		UseDistanceFieldPipeline( stage );

#ifdef USE_FOG_COLLAPSE
		BuildFogCollapsePipelines( stage );
#endif

		tr_shPipelineNs += Sys_Nanoseconds() - t;
	}

	FindLightingBundle();

	TrimRedundantStageWork();
	FixZeroStretchAmplitude();

	ComputeDepthPrepass();

	// determine which stage iterator function is appropriate
	ComputeStageIteratorFunc();

	// Precompute CRT/LCARS screen classification once at shader load (REF-01 / UX-01:
	// avoid tagging structural console housings/metal trims as glowing CRT screens).
	shader.isCrtScreen = qfalse;
	if ( !shader.isSky && shader.name[0] )
	{
		auto containsIcase = []( const char *haystack, const char *needle ) -> bool {
			for ( const char *h = haystack; *h; ++h ) {
				const char *a = h;
				const char *b = needle;
				while ( *a && *b && tolower( (unsigned char)*a ) == tolower( (unsigned char)*b ) ) {
					++a; ++b;
				}
				if ( !*b ) return true;
			}
			return false;
		};
		auto hasTokenIcase = []( const char *haystack, const char *token ) -> bool {
			for ( const char *h = haystack; *h; ++h ) {
				if ( h > haystack && isalpha( (unsigned char)h[-1] ) ) {
					continue;
				}
				const char *a = h;
				const char *b = token;
				while ( *a && *b && tolower( (unsigned char)*a ) == tolower( (unsigned char)*b ) ) {
					++a; ++b;
				}
				if ( !*b && ( !*a || !isalpha( (unsigned char)*a ) ) ) {
					return true;
				}
			}
			return false;
		};

		const char *sn = shader.name;
		const char *base = sn;
		for ( const char *p = sn; *p; ++p ) {
			if ( *p == '/' || *p == '\\' ) {
				base = p + 1;
			}
		}

		// Reject structural/housing suffixes on the material basename so directory
		// names like "starbase/" or "metal/" do not suppress genuine screens inside.
		const bool isStructuralHousing =
			containsIcase( base, "base" ) || containsIcase( base, "trim" ) || containsIcase( base, "frame" )
			|| containsIcase( base, "metal" ) || containsIcase( base, "wall" ) || containsIcase( base, "support" )
			|| containsIcase( base, "housing" ) || containsIcase( base, "pillar" ) || containsIcase( base, "panel_dark" )
			|| containsIcase( base, "console_top" ) || containsIcase( base, "console-top" )
			|| hasTokenIcase( base, "side" ) || containsIcase( base, "console_side" ) || containsIcase( base, "consoleside" )
			|| hasTokenIcase( base, "leg" ) || containsIcase( base, "console_leg" ) || containsIcase( base, "consoleleg" )
			|| hasTokenIcase( base, "back" ) || containsIcase( base, "console_back" ) || containsIcase( base, "consoleback" )
			|| hasTokenIcase( base, "edge" ) || containsIcase( base, "console_edge" ) || containsIcase( base, "consoleedge" )
			|| hasTokenIcase( base, "off" );

		if ( !isStructuralHousing ) {
			const bool isDirectDisplay =
				containsIcase( sn, "lcars" ) || containsIcase( sn, "monitor" ) || containsIcase( sn, "screen" )
				|| containsIcase( sn, "display" ) || containsIcase( sn, "viewscreen" ) || hasTokenIcase( sn, "crt" )
				|| containsIcase( sn, "holo_scr" ) || containsIcase( sn, "comp_scr" ) || containsIcase( sn, "computer_scr" )
				|| containsIcase( sn, "console_scr" ) || containsIcase( sn, "console_disp" ) || containsIcase( sn, "con_scr" )
				|| hasTokenIcase( sn, "gui" ) || containsIcase( sn, "readout" ) || containsIcase( sn, "status" );

			if ( isDirectDisplay ) {
				shader.isCrtScreen = qtrue;
			} else if ( containsIcase( sn, "console" ) ) {
				bool hasEmissiveStage = ( shader.hasGlow != qfalse );
				bool hasLightmapStage = false;
				for ( int si = 0; si < stage; ++si ) {
					const shaderStage_t &st = stages[si];
					if ( !st.active ) {
						continue;
					}
					if ( st.glow || ( st.stateBits & GLS_DSTBLEND_BITS ) == GLS_DSTBLEND_ONE || st.mtEnv == GL_ADD ) {
						hasEmissiveStage = true;
					}
					for ( uint32_t bi = 0; bi < st.numTexBundles && bi < NUM_TEXTURE_BUNDLES; ++bi ) {
						if ( st.bundle[bi].isLightmap ) {
							hasLightmapStage = true;
						}
						if ( st.bundle[bi].glow ) {
							hasEmissiveStage = true;
						}
					}
				}
				if ( !hasEmissiveStage && !hasLightmapStage && shader.lightmapIndex[0] == LIGHTMAP_NONE ) {
					for ( int si = 0; si < stage; ++si ) {
						const shaderStage_t &st = stages[si];
						if ( !st.active || st.numTexBundles == 0 ) {
							continue;
						}
						const colorGen_t cg = st.bundle[0].rgbGen;
						if ( cg == CGEN_IDENTITY || cg == CGEN_IDENTITY_LIGHTING || cg == CGEN_WAVEFORM ) {
							hasEmissiveStage = true;
							break;
						}
					}
				}

				if ( containsIcase( base, "scr" ) || containsIcase( base, "disp" ) || containsIcase( base, "glow" )
					|| hasTokenIcase( base, "lit" ) || hasTokenIcase( base, "on" )
					|| ( containsIcase( base, "panel" ) && hasEmissiveStage ) )
				{
					shader.isCrtScreen = qtrue;
				}
			}
		}
	}
	bool skinMat = false, eyeMat = false;
	if ( !shader.isSky && !shader.isCrtScreen && shader.name[0] ) {
		df3::pbr_specialty::ClassifySurfaceSpecialty( shader.name, skinMat, eyeMat );
	}
	shader.isSkinSurface = skinMat ? qtrue : qfalse;
	shader.isEyeSurface  = eyeMat ? qtrue : qfalse;
}

shader_t *FinishShader( void )
{
	FinalizeShaderScratch();

	// Deduplicate nolightmap world shaders: if a cluster passed lm >= 0 but
	// the shader has no lightmap stage (so FinalizeShaderScratch reset it to
	// LIGHTMAP_NONE), reuse any existing LIGHTMAP_NONE instance instead of
	// splitting identical surfaces into separate draw batches (e.g. cloudlayer).
	if ( !shader.defaultShader && shader.lightmapSearchIndex[0] >= 0 &&
		 shader.lightmapIndex[0] == LIGHTMAP_NONE )
	{
		const int hash = generateHashValue( shader.name, FILE_HASH_SIZE );
		for ( shader_t *existing = hashTable[hash]; existing; existing = existing->next )
		{
			if ( !existing->defaultShader && !Q_stricmp( existing->name, shader.name ) &&
				 existing->lightmapIndex[0] == LIGHTMAP_NONE &&
				 memcmp( existing->styles, stylesDefault, sizeof( stylesDefault ) ) == 0 )
			{
				return existing;
			}
		}
	}

	{
		const int64_t	t = Sys_Nanoseconds();
		shader_t		*result = GeneratePermanentShader();

		tr_shPermanentNs += Sys_Nanoseconds() - t;

		return result;
	}
}
//========================================================================================

/*
=============

FixRenderCommandList
https://zerowing.idsoftware.com/bugzilla/show_bug.cgi?id=493
Arnout: this is a nasty issue. Shaders can be registered after drawsurfaces are generated
but before the frame is rendered. This will, for the duration of one frame, cause drawsurfaces
to be rendered with bad shaders. To fix this, need to go through all render commands and fix
sortedIndex.
==============
*/
static void FixRenderCommandList( int newShader ) {

	// Between Hunk_Clear and R_Init there is no back end: its data block lives
	// in the hunk and RE_HunkClear nulls the pointer. Shaders are registered in
	// that window - it is where the game's models are loaded - and this used to
	// walk and write a command list through the freed pointer. See the sequence
	// written down above RE_HunkClear.
	if ( !backEndData )
		return;

	renderCommandList_t *cmdList = &backEndData->commands;

	if ( cmdList ) {
		if ( cmdList->used + (int)sizeof( int ) > MAX_RENDER_COMMANDS ) {
			return;
		}
		const void* curCmd = cmdList->cmds;

		*( (int *)( cmdList->cmds + cmdList->used ) ) = RC_END_OF_LIST;

		while ( 1 ) {
			curCmd = PADP(curCmd, sizeof(void *));

			switch (*(const int*)curCmd) {
			case RC_SET_COLOR:
			{
				const setColorCommand_t* sc_cmd = (const setColorCommand_t*)curCmd;
				curCmd = (const void*)(sc_cmd + 1);
				break;
			}
			case RC_STRETCH_PIC:
			{
				const stretchPicCommand_t* sp_cmd = (const stretchPicCommand_t*)curCmd;
				curCmd = (const void*)(sp_cmd + 1);
				break;
			}
			case RC_MESH_2D:
			{
				const mesh2DCommand_t* m2d_cmd = (const mesh2DCommand_t*)curCmd;
				const int vertBytes = PAD( m2d_cmd->numVerts * (int)sizeof( r2dVertex_t ), (int)sizeof( void * ) );
				const int idxBytes = PAD( m2d_cmd->numIndexes * (int)sizeof( unsigned short ), (int)sizeof( void * ) );
				curCmd = (const void*)( (const byte*)( m2d_cmd + 1 ) + vertBytes + idxBytes );
				break;
			}
			case RC_COMPILED_MESH_2D:
			{
				const compiledMesh2DCommand_t* cm_cmd = (const compiledMesh2DCommand_t*)curCmd;
				curCmd = (const void*)(cm_cmd + 1);
				break;
			}
			case RC_2D_SPACE:
			{
				const space2DCommand_t* s2d_cmd = (const space2DCommand_t*)curCmd;
				curCmd = (const void*)(s2d_cmd + 1);
				break;
			}
			case RC_VIDEOFRAME:
			{
				const videoFrameCommand_t* vf_cmd = (const videoFrameCommand_t*)curCmd;
				curCmd = (const void*)(vf_cmd + 1);
				break;
			}
			case RC_CONVOLVECUBEMAP:
			{
				const convolveCubemapCommand_t* cm_cmd = (const convolveCubemapCommand_t*)curCmd;
				curCmd = (const void*)(cm_cmd + 1);
				break;
			}
			case RC_SCISSOR:
			{
				const scissorCommand_t* sc_cmd = (const scissorCommand_t*)curCmd;
				curCmd = (const void*)(sc_cmd + 1);
				break;
			}
			case RC_DISSOLVE:
			{
				const dissolveCommand_t* dv_cmd = (const dissolveCommand_t*)curCmd;
				curCmd = (const void*)(dv_cmd + 1);
				break;
			}
			case RC_BACKDROP_BLUR:
			{
				const backdropBlurCommand_t* bb_cmd = (const backdropBlurCommand_t*)curCmd;
				curCmd = (const void*)(bb_cmd + 1);
				break;
			}
			case RC_ROTATE_PIC:
			{
				const rotatePicCommand_t* sp_cmd = (const rotatePicCommand_t*)curCmd;
				curCmd = (const void*)(sp_cmd + 1);
				break;
			}
			case RC_DRAW_SURFS:
			{
				int i;
				drawSurf_t	*drawSurf;
				shader_t	*surfShader;
				int			entityNum;
				int			sortedIndex;
				int			cubemap;
				const drawSurfsCommand_t* ds_cmd = (const drawSurfsCommand_t*)curCmd;

				for ( i = 0, drawSurf = ds_cmd->drawSurfs; i < ds_cmd->numDrawSurfs; i++, drawSurf++ ) {
					R_DecomposeSort( drawSurf->sort, &entityNum, &surfShader, &cubemap );
					sortedIndex = (int)(( drawSurf->sort >> QSORT_SHADERNUM_SHIFT ) & SHADERNUM_MASK);
					if ( sortedIndex >= newShader ) {
						sortedIndex = surfShader->sortedIndex;
						// Rebuilt from parts, so the post-render bit has to be
						// carried over explicitly or a remapped shader would
						// quietly lose its draw order.
						drawSurf->sort = R_CreateSortKey( entityNum, sortedIndex, cubemap,
							(int)(( drawSurf->sort >> QSORT_POSTRENDER_SHIFT ) & QSORT_POSTRENDER_MASK) );
					}
				}
				curCmd = (const void *)(ds_cmd + 1);
				break;
			}
			case RC_DRAW_BUFFER:
			case RC_WORLD_EFFECTS:
			{
				const drawBufferCommand_t* db_cmd = (const drawBufferCommand_t*)curCmd;
				curCmd = (const void*)(db_cmd + 1);
				break;
			}
			case RC_SWAP_BUFFERS:
			{
				const swapBuffersCommand_t* sb_cmd = (const swapBuffersCommand_t*)curCmd;
				curCmd = (const void*)(sb_cmd + 1);
				break;
			}
			case RC_CLEARCOLOR:
			{
				const clearColorCommand_t* cc_cmd = (const clearColorCommand_t*)curCmd;
				curCmd = (const void*)(cc_cmd + 1);
				break;
			}
			case RC_END_OF_LIST:
			default:
				return;
			}
		}
	}
}

/*
==============
SortNewShader

Positions the most recently created shader in the tr.sortedShaders[]
array so that the shader->sort key is sorted reletive to the other
shaders.

Sets shader->sortedIndex
==============
*/
static void SortNewShader( void )
{
	int			i;
	float		sort;
	shader_t	*newShader;

	newShader = tr.shaders[tr.numShaders - 1];
	sort = newShader->sort;

	for (i = tr.numShaders - 2; i >= 0; i--)
	{
		if (tr.sortedShaders[i]->sort <= sort) {
			break;
		}
		tr.sortedShaders[i + 1] = tr.sortedShaders[i];
		tr.sortedShaders[i + 1]->sortedIndex++;
	}

	// Arnout: fix rendercommandlist
	// https://zerowing.idsoftware.com/bugzilla/show_bug.cgi?id=493
	FixRenderCommandList(i + 1);

	newShader->sortedIndex = i + 1;
	tr.sortedShaders[i + 1] = newShader;
}

shader_t *GeneratePermanentShader( void )
{
	shader_t	*newShader;
	int			i, b, size;

	if ( tr.numShaders == MAX_SHADERS ) {
		CL_RefPrintf( PRINT_WARNING, "WARNING: GeneratePermanentShader - MAX_SHADERS hit\n");
		return tr.defaultShader;
	}

	newShader = (shader_t*)R_Hunk_Alloc( sizeof(shader_t), h_low );

	*newShader = shader;

	tr.shaders[tr.numShaders] = newShader;
	newShader->index = tr.numShaders;

	tr.sortedShaders[tr.numShaders] = newShader;
	newShader->sortedIndex = tr.numShaders;

	tr.numShaders++;

	for ( i = 0; i < newShader->numUnfoggedPasses; i++ )
	{
		if ( !stages[i].active ) {
			break;
		}
		newShader->stages[i] = (shaderStage_t*)R_Hunk_Alloc( sizeof(stages[i]), h_low );
		*newShader->stages[i] = stages[i];
		for ( b = 0; b < NUM_TEXTURE_BUNDLES; b++ )
		{
			if ( newShader->stages[i]->bundle[b].numTexMods )
			{
				size = newShader->stages[i]->bundle[b].numTexMods * sizeof( texModInfo_t );
				if ( size ) {
					newShader->stages[i]->bundle[b].texMods = (texModInfo_t*)R_Hunk_Alloc( size, h_low );
					Com_Memcpy( newShader->stages[i]->bundle[b].texMods, stages[i].bundle[b].texMods, size );
				}
			} 
			else {
				newShader->stages[i]->bundle[b].texMods = nullptr;	//clear the globabl ptr jic
			}
		}
	}

	SortNewShader();

	const int hash = generateHashValue(newShader->name, FILE_HASH_SIZE);
	newShader->next = hashTable[hash];
	hashTable[hash] = newShader;

	return newShader;
}

static df3::dfm::DefaultLighting DefaultLightingForIndex( int lmIndex )
{
	if ( lmIndex == LIGHTMAP_NONE ) {
		return df3::dfm::DefaultLighting::Diffuse;
	}
	if ( lmIndex == LIGHTMAP_BY_VERTEX ) {
		return df3::dfm::DefaultLighting::Vertex;
	}
	if ( lmIndex == LIGHTMAP_2D ) {
		return df3::dfm::DefaultLighting::Ui2D;
	}
	if ( lmIndex == LIGHTMAP_WHITEIMAGE ) {
		return df3::dfm::DefaultLighting::WhiteImage;
	}
	return df3::dfm::DefaultLighting::Lightmap;
}

qboolean RE_ReloadMaterialByPath( const char *vfsPath )
{
	if ( !vfsPath || !vfsPath[0] || !tr.inited ) {
		return qfalse;
	}

	const std::string canonicalPath = df3::dfm::MaterialPath( vfsPath );
	if ( canonicalPath.empty() ) {
		return qfalse;
	}

	// Reset missing-image cache in case the updated .dfm references a newly added texture.
	R_ForgetMissingImages();

	void *dfmBuf = nullptr;
	const long dfmLen = FS_ReadFile( canonicalPath.c_str(), &dfmBuf );
	if ( dfmLen <= 0 || !dfmBuf ) {
		if ( dfmBuf ) {
			FS_FreeFile( dfmBuf );
		}
		CL_RefPrintf( PRINT_WARNING, "HotReload: failed to read .dfm '%s' - keeping last-known-good\n",
			canonicalPath.c_str() );
		return qfalse;
	}
	const std::string dfmText( static_cast<const char *>( dfmBuf ), static_cast<size_t>( dfmLen ) );
	FS_FreeFile( dfmBuf );

	df3::dfm::MaterialDef def;
	std::vector<std::string> loadWarnings;
	std::string err;
	if ( !df3::dfm::Load( dfmText, canonicalPath, DfmReadFromVfs, def, loadWarnings, err ) ) {
		CL_RefPrintf( PRINT_WARNING, "HotReload: invalid .dfm '%s' (%s) - keeping last-known-good\n",
			canonicalPath.c_str(), err.c_str() );
		return qfalse;
	}
	for ( const std::string &w : loadWarnings ) {
		CL_RefPrintf( PRINT_WARNING, "%s\n", w.c_str() );
	}

	std::vector<shader_t *> targets;
	for ( int i = 1; i < tr.numShaders; ++i ) {
		shader_t *sh = tr.shaders[i];
		if ( !sh || !sh->name[0] ) {
			continue;
		}
		if ( df3::dfm::MaterialPath( sh->name ) == canonicalPath ) {
			targets.push_back( sh );
		}
	}
	if ( targets.empty() ) {
		return qfalse;
	}

	bool needResort = false;
	int reloaded = 0;

	for ( shader_t *target : targets ) {
		// Guard ExpandLightmapStyles precondition so hot reload never triggers ERR_DROP.
		bool styleMismatch = false;
		for ( int s = 1; s < MAXLIGHTMAPS; ++s ) {
			if ( target->styles[s] != LS_NONE &&
				 target->lightmapSearchIndex[s] < 0 &&
				 target->lightmapSearchIndex[s] != LIGHTMAP_BY_VERTEX ) {
				styleMismatch = true;
				break;
			}
		}
		if ( styleMismatch ) {
			CL_RefPrintf( PRINT_WARNING,
				"HotReload: skipping shader '%s' with incompatible lightmap style layout\n",
				target->name );
			continue;
		}

		const df3::dfm::DefaultLighting lighting = DefaultLightingForIndex( target->lightmapSearchIndex[0] );

		InitShader( target->name, target->lightmapSearchIndex, target->styles );
		if ( !ApplyMaterialDef( def, lighting ) ) {
			CL_RefPrintf( PRINT_WARNING, "HotReload: ApplyMaterialDef rejected '%s' - keeping last-known-good\n",
				canonicalPath.c_str() );
			continue;
		}

		FinalizeShaderScratch();

		// Preserve identity, hash-chain, remap, and BSP-promoted liquid type.
		const int savedIndex = target->index;
		const int savedSortedIndex = target->sortedIndex;
		shader_t *savedNext = target->next;
		shader_t *savedRemapped = target->remappedShader;
		const float oldSort = target->sort;
		const liquidType_t oldLiquidType = target->liquidType;
		const qboolean oldLiquidOverridden = target->liquidOverridden;
		shaderStage_t *oldStages[MAX_SHADER_STAGES];
		for ( int s = 0; s < MAX_SHADER_STAGES; ++s ) {
			oldStages[s] = target->stages[s];
		}

		*target = shader;
		target->index = savedIndex;
		target->sortedIndex = savedSortedIndex;
		target->next = savedNext;
		target->remappedShader = savedRemapped;
		if ( !target->liquidOverridden && target->liquidType == LIQUID_NONE &&
			 !oldLiquidOverridden && oldLiquidType != LIQUID_NONE ) {
			target->liquidType = oldLiquidType;
		}

		for ( int s = 0; s < MAX_SHADER_STAGES; ++s ) {
			target->stages[s] = nullptr;
		}
		for ( int s = 0; s < target->numUnfoggedPasses; ++s ) {
			if ( !stages[s].active ) {
				break;
			}
			target->stages[s] = oldStages[s]
				? oldStages[s]
				: (shaderStage_t *)R_Hunk_Alloc( sizeof( stages[s] ), h_low );
			*target->stages[s] = stages[s];
			for ( int b = 0; b < NUM_TEXTURE_BUNDLES; ++b ) {
				if ( target->stages[s]->bundle[b].numTexMods ) {
					const int sz = target->stages[s]->bundle[b].numTexMods * (int)sizeof( texModInfo_t );
					if ( sz > 0 ) {
						target->stages[s]->bundle[b].texMods = (texModInfo_t *)R_Hunk_Alloc( sz, h_low );
						Com_Memcpy( target->stages[s]->bundle[b].texMods, stages[s].bundle[b].texMods, sz );
					}
				} else {
					target->stages[s]->bundle[b].texMods = nullptr;
				}
			}
		}

		if ( target->sort != oldSort ) {
			needResort = true;
		}
		++reloaded;
	}

	R_ImagePipeDrain();

	if ( needResort && tr.numShaders > 1 ) {
		std::stable_sort( tr.sortedShaders, tr.sortedShaders + tr.numShaders,
			[]( const shader_t *a, const shader_t *b ) {
				return a->sort < b->sort;
			} );
		for ( int i = 0; i < tr.numShaders; ++i ) {
			tr.sortedShaders[i]->sortedIndex = i;
		}
	}

	if ( reloaded > 0 ) {
		CL_RefPrintf( PRINT_ALL, "HotReload: reloaded material '%s' (%d shader variant%s)\n",
			canonicalPath.c_str(), reloaded, reloaded == 1 ? "" : "s" );
		return qtrue;
	}
	return qfalse;
}

void R_CreateDefaultShadingCmds( image_t *image )
{

	if (shader.lightmapIndex[0] == LIGHTMAP_NONE)
	{
		// dynamic colors at vertexes
		stages[0].bundle[0].image[0] = image;
		stages[0].active = qtrue;
		stages[0].bundle[0].rgbGen = CGEN_LIGHTING_DIFFUSE;
		stages[0].stateBits = GLS_DEFAULT;
	}
	else if (shader.lightmapIndex[0] == LIGHTMAP_BY_VERTEX)
	{
		// explicit colors at vertexes
		stages[0].bundle[0].image[0] = image;
		stages[0].active = qtrue;
		stages[0].bundle[0].rgbGen = CGEN_EXACT_VERTEX;
		stages[0].bundle[0].alphaGen = AGEN_SKIP;
		stages[0].stateBits = GLS_DEFAULT;
	}
	else if (shader.lightmapIndex[0] == LIGHTMAP_2D)
	{
		// GUI elements
		stages[0].bundle[0].image[0] = image;
		stages[0].active = qtrue;
		stages[0].bundle[0].rgbGen = CGEN_VERTEX;
		stages[0].bundle[0].alphaGen = AGEN_VERTEX;
		stages[0].stateBits = GLS_DEPTHTEST_DISABLE |
			GLS_SRCBLEND_SRC_ALPHA |
			GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;
	}
	else if (shader.lightmapIndex[0] == LIGHTMAP_WHITEIMAGE)
	{
		// fullbright level
		stages[0].bundle[0].image[0] = tr.whiteImage;
		stages[0].active = qtrue;
		stages[0].bundle[0].rgbGen = CGEN_IDENTITY_LIGHTING;
		stages[0].stateBits = GLS_DEFAULT;

		stages[1].bundle[0].image[0] = image;
		stages[1].active = qtrue;
		stages[1].bundle[0].rgbGen = CGEN_IDENTITY;
		stages[1].stateBits |= GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ZERO;
	}
	else
	{
		// two pass lightmap
		stages[0].bundle[0].image[0] = tr.lightmaps[shader.lightmapIndex[0]];
		stages[0].bundle[0].isLightmap = qtrue;
#ifdef HDR_DELUXE_LIGHTMAP
		if ( r_deluxeMapping->integer && tr.worldDeluxeMapping )
			stages[0].bundle[0].deluxeMap = tr.deluxemaps[shader.lightmapIndex[0]];
#endif
		stages[0].active = qtrue;
		stages[0].bundle[0].rgbGen = CGEN_IDENTITY;	// lightmaps are scaled on creation for identitylight
		stages[0].stateBits = GLS_DEFAULT;

		stages[1].bundle[0].image[0] = image;
		stages[1].active = qtrue;
		stages[1].bundle[0].rgbGen = CGEN_IDENTITY;
		stages[1].stateBits |= GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ZERO;
	}
}

/*
====================
R_GetShaderByHandle

When a handle is passed in by another module, this range checks
it and returns a valid (possibly default) shader_t to be used internally.
====================
*/
shader_t *R_GetShaderByHandle( qhandle_t hShader )
{
	if (hShader < 0) {
		vk_debug("R_GetShaderByHandle: out of range hShader '%d'\n", hShader); // bk: FIXME name
		return tr.defaultShader;
	}
	if (hShader >= tr.numShaders) {
		vk_debug("R_GetShaderByHandle: out of range hShader '%d'\n", hShader);
		return tr.defaultShader;
	}
	return tr.shaders[hShader];
}

// R_GetShaderImageSize
qboolean R_GetShaderImageSize( qhandle_t hShader, int *width, int *height )
{
	const shader_t	*sh;
	const image_t	*image;

	if ( hShader <= 0 || hShader >= tr.numShaders ) {
		return qfalse;
	}

	sh = tr.shaders[hShader];

	if ( !sh->stages[0] || !sh->stages[0]->active ) {
		return qfalse;
	}

	image = sh->stages[0]->bundle[0].image[0];

	if ( !image ) {
		return qfalse;
	}

	if ( width ) {
		*width = image->width;
	}

	if ( height ) {
		*height = image->height;
	}

	return qtrue;
}

/*
====================
CreateInternalShaders
====================
*/
static void CreateInternalShaders( void )
{
	vk_debug("CreateInternalShaders\n");

	tr.numShaders = 0;

	// init the default shader
	InitShader("<default>", lightmapsNone, stylesDefault);
	stages[0].bundle[0].image[0] = tr.defaultImage;
	stages[0].active = qtrue;
	stages[0].stateBits = GLS_DEFAULT;
	tr.defaultShader = FinishShader();

	// A marker, and nothing but: the surface-sprite draw surf carries it so that
	// R_AddDrawSurf has a shader to sort by, and RB_SurfaceSpritesVBO does the
	// drawing itself.
	InitShader("<marker>", lightmapsNone, stylesDefault);
	stages[0].bundle[0].image[0] = tr.defaultImage;
	stages[0].active = qtrue;
	stages[0].stateBits = GLS_DEFAULT;
	shader.sort = SS_BANNER;
	tr.markerShader = FinishShader();

	// SKY-09: internal sky surface shader for FMT-03 (.dfw) worlds whose sky is
	// defined in the map's SKY_ chunk instead of a legacy skyParms .shader.
	InitShader("<dfw_sky>", lightmapsNone, stylesDefault);
	shader.isSky = qtrue;
	shader.sort = SS_ENVIRONMENT;
	shader.sky = (skyParms_t *)R_Hunk_Alloc( sizeof( skyParms_t ), h_low );
	shader.sky->cloudHeight = 512.0f;
	tr.dfwSkyShader = FinishShader();

	InitShader("<volumetric_cone>", lightmapsNone, stylesDefault);
	stages[0].bundle[0].image[0] = tr.whiteImage;
	stages[0].active = qtrue;
	stages[0].stateBits = GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE;
	shader.sort = SS_BLEND1;
	tr.volumetricConeShader = FinishShader();

	// distortion shader is just a marker
	InitShader("internal_distortion", lightmapsNone, stylesDefault);
	stages[0].bundle[0].image[0] = tr.whiteImage;
	stages[0].active = qtrue;
	stages[0].stateBits = GLS_DEFAULT;
	shader.sort = SS_BLEND0;

	if ( vk.refractionActive ) 
	{
		shader.defaultShader = qfalse;
		tr.distortionShader = FinishShader();
		tr.distortionShader->useDistortion = qtrue;
	} 
	else 
	{
		// https://github.com/MBII/OpenJK/blob/8cf83b7a522bb7675074b576de929d6e149b429b/codemp/rd-vulkan/tr_shader.cpp#L4607
		stages[0].bundle[0].rgbGen = CGEN_CONST;
		stages[0].bundle[0].constantColor[0] = 80;
		stages[0].bundle[0].constantColor[1] = 90;
		stages[0].bundle[0].constantColor[2] = 100;
		stages[0].bundle[0].alphaGen = AGEN_WAVEFORM;
		stages[0].bundle[0].alphaWave.func = GF_SIN;
		stages[0].bundle[0].alphaWave.base = 0.07f;
		stages[0].bundle[0].alphaWave.amplitude = 0.03f;
		stages[0].bundle[0].alphaWave.phase = 0;
		stages[0].bundle[0].alphaWave.frequency = 0.33f;
		stages[0].stateBits = GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;
		shader.contentFlags = CONTENTS_TRANSLUCENT;
		tr.distortionShader = FinishShader();
	}

	InitShader("<white>", lightmapsNone, stylesDefault);
	stages[0].bundle[0].image[0] = tr.whiteImage;
	stages[0].active = qtrue;
	stages[0].bundle[0].rgbGen = CGEN_EXACT_VERTEX;
	stages[0].bundle[0].alphaGen = AGEN_VERTEX;
	stages[0].stateBits = GLS_DEPTHTEST_DISABLE | GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;
	tr.whiteShader = FinishShader();

	// Engine-guaranteed 2D solid shaders (no retail .shader dependency):
	// "white" uses straight alpha for StretchPic/fades; "<rml_white>" uses
	// premultiplied alpha matching RmlUi 6.3 vertex colors (UI-01).
	InitShader("white", lightmaps2d, stylesDefault);
	stages[0].bundle[0].image[0] = tr.whiteImage;
	stages[0].active = qtrue;
	stages[0].bundle[0].rgbGen = CGEN_EXACT_VERTEX;
	stages[0].bundle[0].alphaGen = AGEN_VERTEX;
	stages[0].stateBits = GLS_DEPTHTEST_DISABLE | GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;
	FinishShader();

	InitShader("<rml_white>", lightmaps2d, stylesDefault);
	stages[0].bundle[0].image[0] = tr.whiteImage;
	stages[0].active = qtrue;
	stages[0].bundle[0].rgbGen = CGEN_EXACT_VERTEX;
	stages[0].bundle[0].alphaGen = AGEN_VERTEX;
	stages[0].stateBits = GLS_DEPTHTEST_DISABLE | GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;
	FinishShader();

	// Two-sided depth-agnostic additive shader for 3D diegetic visor, barrel, and tricorder holograms.
	InitShader("*df3_diegetic_holo", lightmaps2d, stylesDefault);
	stages[0].bundle[0].image[0] = tr.whiteImage;
	stages[0].active = qtrue;
	stages[0].bundle[0].rgbGen = CGEN_EXACT_VERTEX;
	stages[0].bundle[0].alphaGen = AGEN_VERTEX;
	stages[0].stateBits = GLS_DEPTHTEST_DISABLE | GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE;
	shader.cullType = CT_TWO_SIDED;
	shader.sort = SS_BLEND1;
	FinishShader();

	InitShader("<cinematic>", lightmapsNone, stylesDefault);
	stages[0].bundle[0].image[0] = tr.defaultImage; // will be updated by specific cinematic images
	stages[0].active = qtrue;
	stages[0].bundle[0].rgbGen = CGEN_IDENTITY_LIGHTING;
	stages[0].stateBits = GLS_DEPTHTEST_DISABLE;
	tr.cinematicShader = FinishShader();
}

static void CreateExternalShaders( void )
{
	vk_debug("CreateExternalShaders\n");
	//tr.flareShader = R_FindShader("flareShader", lightmapsNone, stylesDefault, qtrue);
	tr.flareShader = R_FindShader("gfx/misc/Flareparticle", lightmapsNone, stylesDefault, qtrue);

	// Hack to make fogging work correctly on flares. Fog colors are calculated
	// in tr_flare.c already.
	if (!tr.flareShader->defaultShader)
	{
		int index;

		for (index = 0; index < tr.flareShader->numUnfoggedPasses; index++)
		{
			tr.flareShader->stages[index]->bundle[0].adjustColorsForFog = ACFF_NONE;
			tr.flareShader->stages[index]->stateBits |= GLS_DEPTHTEST_DISABLE;
		}
	}

	tr.sunShader = R_FindShader("sun", lightmapsNone, stylesDefault, qtrue);
}

void R_InitShaders( qboolean server )
{

	vk_debug("Initializing Shaders\n");

	memset(hashTable, 0, sizeof(hashTable));

	if ( !server )
	{
		CreateInternalShaders();

		CheckMaterialsPresent();

		CreateExternalShaders();
	}
}
