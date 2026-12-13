/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "client.h"
#include "cl_saber.h"
#include "../core/ext_data.h"

#define CL_MAX_SABERS		256
#define MAX_SABER_DATA		0x40000

typedef struct {
	char		name[MAX_QPATH];

	// Where this sabre's block starts in cl_saberData - AT the opening brace,
	// which is what the parser below expects to see first.
	int			at;
} clSaber_t;

static char			*cl_saberData;
static int			cl_saberDataLen;

static clSaber_t	cl_sabers[CL_MAX_SABERS];
static int			cl_saberCount;
static qboolean		cl_sabersRead;

/*
=================
CL_SaberIndexAll

Walk the joined text once and write down where each sabre is.

The format is a flat list of "<name> { ... }", so the index is a matter of
reading a name, recording the offset of the brace after it, and skipping the
braced section. FIRST ONE WINS on a duplicate, which is not a choice: the old
reader breaks out of its search at the first match, and two pk3s defining the
same hilt is an ordinary thing for this game.
=================
*/
static void CL_SaberIndexAll( void )
{
	const char	*p = cl_saberData;
	const char	*token;

	cl_saberCount = 0;

	COM_BeginParseSession();

	while ( p ) {
		token = COM_ParseExt( &p, qtrue );

		if ( !token[0] ) {
			break;
		}

		if ( cl_saberCount >= CL_MAX_SABERS ) {
			Com_Printf( S_COLOR_YELLOW "sabers: more than %i hilts, the rest "
				"are ignored\n", CL_MAX_SABERS );
			break;
		}

		Q_strncpyz( cl_sabers[cl_saberCount].name, token, MAX_QPATH );
		cl_sabers[cl_saberCount].at = (int)( p - cl_saberData );

		if ( CL_SaberIndex( cl_sabers[cl_saberCount].name ) < 0 ) {
			cl_saberCount++;
		}

		SkipBracedSection( &p );
	}

	COM_EndParseSession();
}

void CL_SaberForget( void )
{
	if ( cl_saberData ) {
		Z_Free( cl_saberData );
		cl_saberData = NULL;
	}
	cl_saberDataLen = 0;
	cl_saberCount = 0;
	cl_sabersRead = qfalse;
	CL_SaberRendererLost();
}

/*
=================
CL_SaberEnsure

Read every .sab there is, once, and join them.

The joining is the original's and the reason is in it: a file that ends on a
closing brace butted straight against the next file's first name would make one
token out of two, so a space goes between. Kept because the files on disk are
the ones the game shipped and one of them does end that way.

IT IS src/core/ext_data.h's NOW, and this file is the reason that header
can be trusted at all. The same twenty lines existed in SIX places - here, both
vehicle loaders, wp_saberLoad.cpp and NPC_stats.cpp in both games - and this is
the only one of the six with a lane behind it: smokermlsettings reads
ext_data/sabers/df3_a.sab and df3_b.sab through the "sabers" command and asserts
four hilts by name, across two files, precisely because a reader that stopped at
the first hilt in a file would find two and the count alone would not say which.
Every other copy could be emptied completely without a single lane going red -
measured, and written down in the working documents.
=================
*/
static void CL_SaberEnsure( void )
{
	char		list[4096];
	char		*name;
	df3ExtData_t	parms;
	int		fileCount;

	if ( cl_sabersRead ) {
		return;
	}

	cl_sabersRead = qtrue;

	cl_saberData = (char *)Z_Malloc( MAX_SABER_DATA, TAG_GP2, qtrue );
	DF3_ExtDataInit( &parms, cl_saberData, MAX_SABER_DATA );

	fileCount = FS_GetFileList( "ext_data/sabers", ".sab", list, sizeof( list ) );
	name = list;

	for ( int i = 0; i < fileCount; i++, name += strlen( name ) + 1 ) {
		char	*buffer;
		int	len = FS_ReadFile( va( "ext_data/sabers/%s", name ),
					(void **)&buffer );

		// ANY negative, not just -1.
		if ( len < 0 || !buffer ) {
			Com_Printf( S_COLOR_YELLOW "sabers: could not read %s\n", name );
			continue;
		}

		len = COM_Compress( buffer );

		if ( !DF3_ExtDataAppend( &parms, buffer, len ) ) {
			Com_Printf( S_COLOR_YELLOW "sabers: out of room before %s, the "
				"rest of the definitions are not read\n", name );
			FS_FreeFile( buffer );
			break;
		}

		FS_FreeFile( buffer );
	}

	cl_saberDataLen = parms.used;

	CL_SaberIndexAll();
}

int CL_SaberCount( void )
{
	CL_SaberEnsure();

	return cl_saberCount;
}

const char *CL_SaberName( int saber )
{
	CL_SaberEnsure();

	if ( saber < 0 || saber >= cl_saberCount ) {
		return "";
	}

	return cl_sabers[saber].name;
}

int CL_SaberIndex( const char *name )
{
	if ( !name || !name[0] ) {
		return -1;
	}

	for ( int i = 0; i < cl_saberCount; i++ ) {
		if ( !Q_stricmp( cl_sabers[i].name, name ) ) {
			return i;
		}
	}

	return -1;
}

qboolean CL_SaberParm( const char *saberName, const char *parm,
	char *out, size_t size )
{
	const char	*p;
	const char	*token;
	const char	*value;

	CL_SaberEnsure();

	const int index = CL_SaberIndex( saberName );

	if ( index < 0 || !parm || !parm[0] ) {
		return qfalse;
	}

	p = cl_saberData + cl_sabers[index].at;

	COM_BeginParseSession();

	token = COM_ParseExt( &p, qtrue );

	if ( Q_stricmp( token, "{" ) ) {
		Com_Printf( S_COLOR_RED "sabers: %s does not open with a brace\n",
			saberName );
		COM_EndParseSession();
		return qfalse;
	}

	while ( 1 ) {
		token = COM_ParseExt( &p, qtrue );

		if ( !token[0] ) {
			Com_Printf( S_COLOR_RED "sabers: %s ends before its brace does\n",
				saberName );
			COM_EndParseSession();
			return qfalse;
		}

		if ( !Q_stricmp( token, "}" ) ) {
			break;
		}

		if ( !Q_stricmp( token, parm ) ) {
			if ( COM_ParseString( &p, &value ) ) {
				continue;
			}

			Q_strncpyz( out, value, (int)size );
			COM_EndParseSession();
			return qtrue;
		}

		SkipRestOfLine( &p );
	}

	COM_EndParseSession();
	return qfalse;
}

/*
=================
The parameters, with their defaults.

A STATIC BUFFER for the three that answer with text, because every caller uses
the answer immediately and none of them keeps it. Four of them rotating, for the
reason va() has four: a row that shows a hilt's model and its skin side by side
asks twice before it draws once.
=================
*/
static const char *CL_SaberText( const char *saberName, const char *parm )
{
	static char	buffers[4][MAX_QPATH];
	static int	which;

	char *out = buffers[which & 3];

	which++;
	out[0] = '\0';

	CL_SaberParm( saberName, parm, out, MAX_QPATH );

	return out;
}

const char *CL_SaberModel( const char *saberName )
{
	return CL_SaberText( saberName, "saberModel" );
}

const char *CL_SaberSkin( const char *saberName )
{
	return CL_SaberText( saberName, "customSkin" );
}

const char *CL_SaberProperName( const char *saberName )
{
	return CL_SaberText( saberName, "name" );
}

saberType_t CL_SaberType( const char *saberName )
{
	static const struct { const char *name; saberType_t type; } types[] = {
		{ "SABER_SINGLE",		SABER_SINGLE },
		{ "SABER_STAFF",		SABER_STAFF },
		{ "SABER_DAGGER",		SABER_DAGGER },
		{ "SABER_BROAD",		SABER_BROAD },
		{ "SABER_PRONG",		SABER_PRONG },
		{ "SABER_ARC",			SABER_ARC },
		{ "SABER_SAI",			SABER_SAI },
		{ "SABER_CLAW",			SABER_CLAW },
		{ "SABER_LANCE",		SABER_LANCE },
		{ "SABER_STAR",			SABER_STAR },
		{ "SABER_TRIDENT",		SABER_TRIDENT },
		{ "SABER_SITH_SWORD",	SABER_SITH_SWORD },
	};

	char text[MAX_QPATH] = { 0 };

	CL_SaberParm( saberName, "saberType", text, sizeof( text ) );

	for ( size_t i = 0; i < ARRAY_LEN( types ); i++ ) {
		if ( !Q_stricmp( text, types[i].name ) ) {
			return types[i].type;
		}
	}

	// A single blade for anything unnamed, which is the original's answer and
	// the right one: a hilt whose type nobody wrote down is a hilt.
	return SABER_SINGLE;
}

int CL_SaberNumBlades( const char *saberName )
{
	char text[8] = { 0 };

	CL_SaberParm( saberName, "numBlades", text, sizeof( text ) );

	const int blades = atoi( text );

	if ( blades < 1 ) {
		return 1;
	}

	if ( blades > 8 ) {
		return 8;
	}

	return blades;
}

qboolean CL_SaberBladeShown( const char *saberName, int blade )
{
	char	text[8] = { 0 };
	int		style2 = 0;

	CL_SaberParm( saberName, "bladeStyle2Start", text, sizeof( text ) );

	if ( text[0] ) {
		style2 = atoi( text );
	}

	text[0] = '\0';

	// A hilt can be given two styles, the second one starting at a blade
	// number, and each style says separately whether its blades are drawn at
	// all. A staff with a dead second half is written this way.
	CL_SaberParm( saberName,
		( style2 && blade >= style2 ) ? "noBlade2" : "noBlade",
		text, sizeof( text ) );

	return ( text[0] && atoi( text ) ) ? qfalse : qtrue;
}

/*
=================
CL_SaberBladeNumber

The general value, then the one for this blade if there is one.

Both are read every time and the second wins, which is the original's order and
matters: saberLength sets every blade and saberLength2 sets the second, so a
staff with one long blade and one short one is two lines rather than a list.
=================
*/
static float CL_SaberBladeNumber( const char *saberName, const char *parm,
	int blade, float fallback )
{
	char	text[16] = { 0 };
	float	value = fallback;

	CL_SaberParm( saberName, parm, text, sizeof( text ) );

	if ( text[0] ) {
		value = Q_atof( text );
	}

	text[0] = '\0';

	CL_SaberParm( saberName, va( "%s%d", parm, blade + 1 ), text,
		sizeof( text ) );

	if ( text[0] ) {
		value = Q_atof( text );
	}

	return ( value < 0.0f ) ? 0.0f : value;
}

float CL_SaberBladeLength( const char *saberName, int blade )
{
	return CL_SaberBladeNumber( saberName, "saberLength", blade, 40.0f );
}

float CL_SaberBladeRadius( const char *saberName, int blade )
{
	return CL_SaberBladeNumber( saberName, "saberRadius", blade, 3.0f );
}

// The six colours, in the order the enumeration has them, so a name and a
// number are the same table read two ways.
static const char *cl_saberColors[] = {
	"red", "orange", "yellow", "green", "blue", "purple"
};

saber_colors_t CL_SaberColor( const char *name )
{
	if ( name ) {
		for ( size_t i = 0; i < ARRAY_LEN( cl_saberColors ); i++ ) {
			if ( !Q_stricmp( name, cl_saberColors[i] ) ) {
				return (saber_colors_t)i;
			}
		}
	}

	return SABER_BLUE;
}

const char *CL_SaberColorName( saber_colors_t color )
{
	if ( color < 0 || (size_t)color >= ARRAY_LEN( cl_saberColors ) ) {
		return "blue";
	}

	return cl_saberColors[color];
}

/*
=================
THE BLADE.

Two ref entities per blade and no geometry of our own: a glow, which is its own
ref type because it is a great many sprites and doing them one at a time would
eat the entity budget, and a line for the hot core down the middle. The renderer
knows how to draw both; what this works out is WHERE.
=================
*/
/*
=================
CL_SaberShaders

The two shaders one blade colour is drawn with, ASKED FOR EVERY TIME.

Not cached, and the cache this replaces was a real defect rather than a missed
optimisation - the same one the cursor had, and the comment there says it
plainly: a shader handle is an index into a table the renderer rebuilds on
every map load. Held across one, it points at whatever now occupies that slot.

Measured here too, on the bench, and it is the reason this note exists. The
front menu draws a sabre, which registers the six colours; a map loads, which
rebuilds the table; the pause screen then draws its sabre with the old numbers
and gets the default material - a grey bar instead of a green blade. Both
frames of the check were grey, so choosing a colour changed nothing and the
check said exactly that.

vid_restart has a hook for this and a map load does not, which is what makes a
cache look safe here. Registering by name is a hash lookup on a shader that is
already loaded, twice per blade per frame, only while a sabre is on screen.
=================
*/
static void CL_SaberShaders( saber_colors_t color, qhandle_t *glow, qhandle_t *core )
{
	const int c = ( color < 0 || (size_t)color >= ARRAY_LEN( cl_saberColors ) )
		? (int)SABER_BLUE : (int)color;

	*glow = re.RegisterShader( va( "gfx/effects/sabers/%s_glow", cl_saberColors[c] ) );
	*core = re.RegisterShader( va( "gfx/effects/sabers/%s_line", cl_saberColors[c] ) );
}

void CL_SaberRendererLost( void )
{
	// Nothing to drop: the shaders are asked for by name every time they are
	// drawn, for the reason above. Kept as an entry point because the client
	// calls it beside the other two and an empty one here is cheaper than a
	// reader wondering why the sabre is missing from that list.
}

/*
=================
CL_SaberDoBlade

One blade, from a point along a direction.

The radius wobbles a little each frame and that is deliberate in the original -
a blade with a fixed thickness looks dead. The wobble is around a value that
grows as the blade gets shorter, so a blade coming out of the hilt is briefly
fat, which is the flare.
=================
*/
static void CL_SaberDoBlade( const vec3_t origin, const vec3_t dir,
	float length, float radius, saber_colors_t color )
{
	refEntity_t	saber;

	// Shorter than half a unit is not a blade, it is a hilt. The original says
	// so too, and the reason is arithmetic rather than taste: the flare below
	// divides by the length.
	if ( length < 0.5f ) {
		return;
	}

	qhandle_t glow, core;

	CL_SaberShaders( color, &glow, &core );

	memset( &saber, 0, sizeof( saber ) );

	const float radiusRange = radius * 0.075f;
	const float radiusStart = radius - radiusRange;

	saber.saberLength = length;
	saber.radius = radiusStart + Q_flrand( -1.0f, 1.0f ) * radiusRange;

	VectorCopy( origin, saber.origin );
	VectorCopy( dir, saber.axis[0] );

	saber.reType = RT_SABER_GLOW;
	saber.customShader = glow;
	saber.shaderRGBA[0] = saber.shaderRGBA[1] = 0xff;
	saber.shaderRGBA[2] = saber.shaderRGBA[3] = 0xff;

	re.AddRefEntityToScene( &saber );

	// And the core, which is a line from the base to the tip. It starts one
	// unit BEHIND the base so the end cap is inside the hilt rather than
	// floating at its mouth.
	VectorMA( origin, length, dir, saber.origin );
	VectorMA( origin, -1.0f, dir, saber.oldorigin );

	saber.reType = RT_LINE;
	saber.customShader = core;
	saber.radius = ( radius / 3.0f ) + Q_flrand( -1.0f, 1.0f ) * radiusRange;

	re.AddRefEntityToScene( &saber );
}

/*
=================
CL_SaberBladeAt

Where blade number N comes out of this hilt, and which way it points.

The bolt is named "*blade1", "*blade2" and so on. A hilt that has no such bolt
is not broken - every Outcast-era model predates the convention - so the fall
back is "*flash", the tag the weapon uses for its muzzle, and after that the
root bone. The root bone is NOT an emitter: a blade drawn from it comes out of
the middle of the hilt along whichever way the model itself points, which is
what a blade at ninety degrees to its own hilt looks like. Said out loud once
per hilt, because the fallback used to be silent and the symptom then arrived
with no cause attached.

Returns false when there is nothing to draw.
=================
*/
static qboolean CL_SaberBladeAt( CGhoul2Info_v &ghoul2, int saberModel,
	const char *saberName, saberType_t type, int blade,
	const vec3_t angles, const vec3_t origin, float scale,
	vec3_t bladeOrigin, vec3_t bladeDir )
{
	mdxaBone_t	boltMatrix;
	vec3_t		axis[3];
	qboolean	tagHack = qfalse;

	if ( saberModel < 0 || saberModel >= (int)ghoul2.size() ) {
		return qfalse;
	}

	int bolt = re.G2API_AddBolt( &ghoul2[saberModel], va( "*blade%d", blade + 1 ) );

	if ( bolt == -1 ) {
		tagHack = qtrue;
		bolt = re.G2API_AddBolt( &ghoul2[saberModel], "*flash" );

		if ( bolt == -1 ) {
			static char lastComplaint[MAX_QPATH] = { 0 };

			if ( Q_stricmp( lastComplaint, saberName ) ) {
				Q_strncpyz( lastComplaint, saberName, sizeof( lastComplaint ) );
				Com_Printf( S_COLOR_YELLOW "saber %s: neither *blade%d nor "
					"*flash is a bolt, so this hilt has no blade\n",
					saberName, blade + 1 );
			}

			// AND THEN NOTHING, rather than bolt zero.
			//
			// The original writes "bolt = 0" here and gets away with it,
			// because by the time it runs the item has already added bolts of
			// its own and index zero names one of them. Here the hilt may have
			// no bolts at all, and asking for bolt zero of an empty list gets
			// the IDENTITY matrix back - so the blade comes out at the
			// ENTITY's own origin, which for a hilt in somebody's hand is the
			// middle of the picture rather than the hand. Measured: three
			// elements, three different models, one origin printed for all of
			// them.
			//
			// A hilt with no emitter is a hilt whose blade cannot be placed,
			// and not drawing it is the honest answer. The complaint above is
			// what says so.
			return qfalse;
		}
	}

	re.G2API_GetBoltMatrix( ghoul2, saberModel, bolt, &boltMatrix, angles,
		origin, DF3_UsToMs( cls.realtime ), NULL, vec3_origin );

	// A LOCAL AND THEN A COPY, because the parameter is a pointer.
	//
	// vec3_t in a parameter list decays to float*, and this call wants a
	// reference to an array of three - the two are not the same type and the
	// compiler is right to say so. The alternative is to change the caller's
	// signature, which would spread the shape of a renderer entry point into
	// every screen that draws a blade.
	vec3_t	at;

	re.G2API_GiveMeVectorFromMatrix( boltMatrix, ORIGIN, at );
	VectorCopy( at, bladeOrigin );

	// NEGATIVE_X and not NEGATIVE_Y, and the comment in the original says why:
	// the md3-to-glm exporter mangles this tag, and the axis that comes out
	// pointing along the blade is the one nobody would have picked.
	re.G2API_GiveMeVectorFromMatrix( boltMatrix, NEGATIVE_X, axis[0] );
	re.G2API_GiveMeVectorFromMatrix( boltMatrix, NEGATIVE_Y, axis[1] );
	re.G2API_GiveMeVectorFromMatrix( boltMatrix, POSITIVE_Z, axis[2] );

	// A HILT WITH ONE BOLT AND SEVERAL BLADES has to place them itself, and
	// this is the table that does it. It only runs on the fallback path: a
	// model with proper *blade bolts has already been told where each blade
	// goes by whoever built it. Ported unchanged because these numbers describe
	// SHIPPED models - they are measurements of art, not decisions.
	if ( tagHack ) {
		switch ( type ) {
		case SABER_STAFF:
			if ( blade == 1 ) {
				VectorScale( axis[0], -1.0f, axis[0] );
				VectorMA( bladeOrigin, 16.0f * scale, axis[0], bladeOrigin );
			}
			break;

		case SABER_BROAD:
			if ( blade == 0 ) {
				VectorMA( bladeOrigin, -1.0f * scale, axis[1], bladeOrigin );
			} else if ( blade == 1 ) {
				VectorMA( bladeOrigin, 1.0f * scale, axis[1], bladeOrigin );
			}
			break;

		case SABER_PRONG:
			if ( blade == 0 ) {
				VectorMA( bladeOrigin, -3.0f * scale, axis[1], bladeOrigin );
			} else if ( blade == 1 ) {
				VectorMA( bladeOrigin, 3.0f * scale, axis[1], bladeOrigin );
			}
			break;

		case SABER_SAI:
			if ( blade == 1 ) {
				VectorMA( bladeOrigin, -3.0f * scale, axis[1], bladeOrigin );
			} else if ( blade == 2 ) {
				VectorMA( bladeOrigin, 3.0f * scale, axis[1], bladeOrigin );
			}
			break;

		case SABER_CLAW:
			if ( blade >= 0 && blade <= 2 ) {
				VectorMA( bladeOrigin, 2.0f * scale, axis[0], bladeOrigin );
				VectorMA( bladeOrigin, 2.0f * scale, axis[2], bladeOrigin );

				if ( blade == 1 ) {
					VectorMA( bladeOrigin, 2.0f * scale, axis[1], bladeOrigin );
				} else if ( blade == 2 ) {
					VectorMA( bladeOrigin, -2.0f * scale, axis[1], bladeOrigin );
				}
			}
			break;

		case SABER_ARC:
			VectorSubtract( axis[1], axis[2], axis[1] );
			VectorNormalize( axis[1] );

			switch ( blade ) {
			case 0:
				VectorMA( bladeOrigin, 8.0f * scale, axis[0], bladeOrigin );
				VectorScale( axis[0], 0.75f, axis[0] );
				VectorScale( axis[1], 0.25f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
				break;
			case 1:
				VectorScale( axis[0], 0.25f, axis[0] );
				VectorScale( axis[1], 0.75f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
				break;
			case 2:
				VectorMA( bladeOrigin, -8.0f * scale, axis[0], bladeOrigin );
				VectorScale( axis[0], -0.25f, axis[0] );
				VectorScale( axis[1], 0.75f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
				break;
			case 3:
				VectorMA( bladeOrigin, -16.0f * scale, axis[0], bladeOrigin );
				VectorScale( axis[0], -0.75f, axis[0] );
				VectorScale( axis[1], 0.25f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
				break;
			}
			break;

		case SABER_STAR:
			switch ( blade ) {
			case 1:
				VectorScale( axis[0], 0.33f, axis[0] );
				VectorScale( axis[2], 0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
				break;
			case 2:
				VectorScale( axis[0], -0.33f, axis[0] );
				VectorScale( axis[2], 0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
				break;
			case 3:
				VectorScale( axis[0], -1.0f, axis[0] );
				break;
			case 4:
				VectorScale( axis[0], -0.33f, axis[0] );
				VectorScale( axis[2], -0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
				break;
			case 5:
				VectorScale( axis[0], 0.33f, axis[0] );
				VectorScale( axis[2], -0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
				break;
			}

			VectorMA( bladeOrigin, 8.0f * scale, axis[0], bladeOrigin );
			break;

		case SABER_TRIDENT:
			switch ( blade ) {
			case 0:
				VectorMA( bladeOrigin, 24.0f * scale, axis[0], bladeOrigin );
				break;
			case 1:
				VectorMA( bladeOrigin, -6.0f * scale, axis[1], bladeOrigin );
				VectorMA( bladeOrigin, 24.0f * scale, axis[0], bladeOrigin );
				break;
			case 2:
				VectorMA( bladeOrigin, 6.0f * scale, axis[1], bladeOrigin );
				VectorMA( bladeOrigin, 24.0f * scale, axis[0], bladeOrigin );
				break;
			case 3:
				VectorMA( bladeOrigin, -32.0f * scale, axis[0], bladeOrigin );
				VectorScale( axis[0], -1.0f, axis[0] );
				break;
			}
			break;

		default:
			break;
		}
	}

	VectorCopy( axis[0], bladeDir );

	return qtrue;
}

void CL_SaberDrawBlades( CGhoul2Info_v &ghoul2, int saberModel,
	const char *saberName, saber_colors_t color,
	const vec3_t angles, const vec3_t origin, float scale )
{
	if ( !saberName || !saberName[0] ) {
		return;
	}

	const saberType_t type = CL_SaberType( saberName );

	// A SITH SWORD IS A SWORD. It has a hilt, a blade shape and no light in it
	// at all, and the file says which by its type rather than by a length of
	// zero - so a screen that read only the numbers would light one up.
	if ( type == SABER_SITH_SWORD ) {
		return;
	}

	const int blades = CL_SaberNumBlades( saberName );


	for ( int i = 0; i < blades; i++ ) {
		if ( !CL_SaberBladeShown( saberName, i ) ) {
			continue;
		}

		vec3_t bladeOrigin, bladeDir;

		if ( !CL_SaberBladeAt( ghoul2, saberModel, saberName, type, i,
				angles, origin, scale, bladeOrigin, bladeDir ) ) {
			continue;
		}

		CL_SaberDoBlade( bladeOrigin, bladeDir,
			CL_SaberBladeLength( saberName, i ),
			CL_SaberBladeRadius( saberName, i ), color );
	}
}

/*
=================
CL_Sabers_f

What a sabre screen would offer, as text.

Same reason as "characters" next door: a screen that shows nothing and a disk
that holds nothing make the same picture. One line per hilt with the numbers
that decide how it is drawn, so a check can name what it expects.
=================
*/
static void CL_Sabers_f( void )
{
	const int count = CL_SaberCount();

	for ( int i = 0; i < count; i++ ) {
		const char	*name = CL_SaberName( i );
		const int	blades = CL_SaberNumBlades( name );

		Com_Printf( "sabers: %s, model %s, type %i, %i blade(s), "
			"length %.1f, radius %.1f, shown %i\n",
			name,
			CL_SaberModel( name ),
			(int)CL_SaberType( name ),
			blades,
			CL_SaberBladeLength( name, 0 ),
			CL_SaberBladeRadius( name, 0 ),
			CL_SaberBladeShown( name, 0 ) ? 1 : 0 );

		// THE BLADES AFTER THE FIRST, on lines of their own.
		//
		// Not decoration: a hilt states one length for all its blades and may
		// then state a different one for a numbered blade, and only the first
		// of those two rules is visible on the line above. A staff with two
		// blades of the same length would read identically to one whose reader
		// ignored the numbered value.
		for ( int blade = 1; blade < blades; blade++ ) {
			Com_Printf( "sabers: %s blade %i, length %.1f, radius %.1f, "
				"shown %i\n",
				name, blade + 1,
				CL_SaberBladeLength( name, blade ),
				CL_SaberBladeRadius( name, blade ),
				CL_SaberBladeShown( name, blade ) ? 1 : 0 );
		}
	}

	Com_Printf( "sabers: %i hilt(s) in %i byte(s)\n", count, cl_saberDataLen );
}

void CL_InitSabers( void )
{
	Cmd_AddCommand( "sabers", CL_Sabers_f );
}
