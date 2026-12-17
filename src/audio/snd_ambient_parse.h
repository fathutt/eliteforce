/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_SND_AMBIENT_PARSE_H
#define DF3_SND_AMBIENT_PARSE_H

/*
THE GRAMMAR ABOVE THE TOKENISER, BEHIND A SINK OF FIVE POINTERS.

WHY IT MOVED, and the reason is a defect rather than tidiness. The tokeniser
went into src/core/amb_parse.h and got 1358266 checks. The layer above
it - which keyword belongs to which kind of set, when a set ends, and WHERE THE
CURSOR IS LEFT when it ends - stayed in snd_ambient.cpp, where a test cannot
reach it without an engine, a sound system and an allocator.

It cost a defect the same day, and the defect was introduced by the rewrite
below it. sscanf reads a token WITHOUT CONSUMING IT, so when the keyword loop
ended on the name of the NEXT set, AS_ParseSet resumed on that name and found
it. A reader that consumes does not: a file with two generalSet lines gave ONE.
Measured by running both readers over one file - the shipped one said sets=2 on
CRLF, the new one said 1 - and nothing in the tree would have caught it, because
it is behaviour of snd_ambient.cpp and not of the header under it.

So the grammar is here, the two name tables came with it - they were file
statics beside the parser, which meant a test could only ever check a COPY of
them - and tests/amb_sets_test.cpp drives the real entry point, DF3_AmbParseFile,
with no engine at all.

THE CLAIM IS THE TOKENISER'S, ONE STOREY UP. Not about tokens but about sets:

    one file, four forms of line ending, ONE ANSWER - the sets, and the list of
    sounds it asked for, in order

and on 40000 single-byte mutations the LF and CRLF forms of the MUTATED file
have to agree. That is exactly the property the shipped reader broke, checked on
what the game receives rather than on what the tokeniser returned.

WHAT THE SINK IS FOR. Five pointers, and each one is a thing only an engine can
do: register a sound and get a handle, say whether a set name was precached,
take a finished set, warn, and die. Everything else - every buffer, every bound,
every decision about what a line means - is here and is testable.

A SET IS HANDED OVER WHEN IT IS FINISHED, not when its name is read. The shipped
reader called CSetGroup::AddSet first and the keyword handlers wrote into the
set it returned; that cannot cross a sink without the sink knowing what an
ambientSet_t is. Sets are still added in file order and nothing between the name
and the end of the body ever looks at the group, so the order the engine sees is
the same one - and the defaults are named constants HERE, read by both this file
and CSetGroup::AddSet, because two copies of "10 and 25" is how the defaults got
overwritten in the first place.

RECOVERED 31 August / 1 September from the patch series that was deleted with
the project's mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#include <stdarg.h>
#include <stdio.h>

#include "../core/amb_parse.h"

/* These mirror MAX_WAVES_PER_GROUP and MAX_SET_NAME_LENGTH in snd_ambient.h,
   which cannot be included here: it pulls in sstring, vector, map and the
   engine's vector types. snd_ambient.cpp static_asserts that they agree. */
#define DF3_AMB_MAX_WAVES		8
#define DF3_AMB_SET_NAME		64
#define DF3_AMB_REVERB_NAME		32

/* The defaults a keyword with no numbers KEEPS. One copy, read by the engine
   too - see the note above. */
#define DF3_AMB_DEFAULT_VOLUME		255
#define DF3_AMB_DEFAULT_RADIUS		250
#define DF3_AMB_DEFAULT_TIME_START	10
#define DF3_AMB_DEFAULT_TIME_END	25

/* The kinds of set, and the keywords. The order is snd_ambient.h's set_e and
   setKeyword_e and the static_asserts there hold them to it. */
typedef enum {
	DF3_AMB_SET_GENERAL = 0,
	DF3_AMB_SET_LOCAL,
	DF3_AMB_SET_BMODEL,
	DF3_AMB_NUM_SETS
} df3AmbSetKind_t;

typedef enum {
	DF3_AMB_KEY_TIMEBETWEENWAVES = 0,
	DF3_AMB_KEY_SUBWAVES,
	DF3_AMB_KEY_LOOPEDWAVE,
	DF3_AMB_KEY_VOLRANGE,
	DF3_AMB_KEY_RADIUS,
	DF3_AMB_KEY_TYPE,
	DF3_AMB_KEY_AMSDIR,
	DF3_AMB_KEY_OUTDIR,
	DF3_AMB_KEY_BASEDIR,
	DF3_AMB_KEY_REVERB,
	DF3_AMB_NUM_KEYWORDS
} df3AmbKeyword_t;

static const char *df3AmbSetNames[DF3_AMB_NUM_SETS] = {
	"generalSet",
	"localSet",
	"bmodelSet"
};

static const char *df3AmbKeywordNames[DF3_AMB_NUM_KEYWORDS] = {
	"timeBetweenWaves",
	"subWaves",
	"loopedWave",
	"volRange",
	"radius",
	"type",
	"amsdir",
	"outdir",
	"basedir",
	"reverb"
};

/* What a finished set says. Only the fields the file can set: loopedVolume,
   masterVolume, id and fadeTime are the engine's and no keyword names them. */
typedef struct {
	df3AmbSetKind_t	kind;
	char			name[DF3_AMB_SET_NAME];
	int				time_start, time_end;
	int				volRange_start, volRange_end;
	int				numSubWaves;
	int				subWaves[DF3_AMB_MAX_WAVES];
	int				loopedWave;
	int				radius;
	char			reverbPreset[DF3_AMB_REVERB_NAME];
} df3AmbSet_t;

typedef struct {
	void	*user;

	/* A sound file to a handle. <= 0 is "it is not there". */
	int		(*registerSound)( void *user, const char *name );

	/* Was this set name asked for by a map? Sets that were not are skipped -
	   and this is why "no set was created" proves nothing on its own: it has
	   two causes, and a mutation hid behind that three times. */
	int		(*isPrecached)( void *user, const char *setName );

	/* A finished set. Called once per set that survives the precache test. */
	void	(*addSet)( void *user, const df3AmbSet_t *set );

	void	(*warn)( void *user, const char *text );

	/* Does not return. The header stops anyway, so a sink that returns leaves
	   a parse that gives up rather than one that runs on. */
	void	(*die)( void *user, const char *text );
} df3AmbSink_t;

typedef struct {
	df3AmbParse_t		p;
	const df3AmbSink_t	*sink;
	int					sets;		/* handed over */
	int					setLines;	/* found, precached or not */
	int					died;		/* the sink was told to die and came back */
} df3AmbCtx_t;

static int DF3_AmbStricmp( const char *a, const char *b )
{
	while ( *a != 0 && *b != 0 ) {
		char	ca = *a, cb = *b;

		if ( ca >= 'A' && ca <= 'Z' ) {
			ca = (char)( ca - 'A' + 'a' );
		}
		if ( cb >= 'A' && cb <= 'Z' ) {
			cb = (char)( cb - 'A' + 'a' );
		}
		if ( ca != cb ) {
			return ( ca < cb ) ? -1 : 1;
		}
		a++;
		b++;
	}
	if ( *a == *b ) {
		return 0;
	}
	return ( *a == 0 ) ? -1 : 1;
}

#if defined( __GNUC__ ) || defined( __clang__ )
	#if defined( __MINGW32__ ) || defined( __MINGW64__ )
__attribute__(( format( gnu_printf, 2, 3 ) ))
	#else
__attribute__(( format( printf, 2, 3 ) ))
	#endif
#endif
static void DF3_AmbWarn( const df3AmbCtx_t *c, const char *fmt, ... )
{
	char	text[1024];
	va_list	ap;

	if ( c->sink == nullptr || c->sink->warn == nullptr ) {
		return;
	}
	va_start( ap, fmt );
	vsnprintf( text, sizeof( text ), fmt, ap );
	va_end( ap );
	c->sink->warn( c->sink->user, text );
}

#if defined( __GNUC__ ) || defined( __clang__ )
	#if defined( __MINGW32__ ) || defined( __MINGW64__ )
__attribute__(( format( gnu_printf, 2, 3 ) ))
	#else
__attribute__(( format( printf, 2, 3 ) ))
	#endif
#endif
static void DF3_AmbDie( df3AmbCtx_t *c, const char *fmt, ... )
{
	char	text[1024];
	va_list	ap;

	/* SET BEFORE THE CALL, not after, because the engine's die does not come
	   back: Com_Error longjmps out of the whole load. A sink that DOES come
	   back - a test's - must leave a parse that has given up rather than one
	   that carries on into the sets, which is what returning from the header
	   used to do. */
	c->died = 1;

	if ( c->sink == nullptr || c->sink->die == nullptr ) {
		return;
	}
	va_start( ap, fmt );
	vsnprintf( text, sizeof( text ), fmt, ap );
	va_end( ap );
	c->sink->die( c->sink->user, text );
}

static int DF3_AmbSetKindForString( const char *name )
{
	int		i;

	if ( name == nullptr || name[0] == 0 ) {
		return -1;
	}
	for ( i = 0; i < DF3_AMB_NUM_SETS; i++ ) {
		if ( DF3_AmbStricmp( name, df3AmbSetNames[i] ) == 0 ) {
			return i;
		}
	}
	return -1;
}

static int DF3_AmbKeywordForString( const char *name )
{
	int		i;

	if ( name == nullptr || name[0] == 0 ) {
		return -1;
	}
	for ( i = 0; i < DF3_AMB_NUM_KEYWORDS; i++ ) {
		if ( DF3_AmbStricmp( name, df3AmbKeywordNames[i] ) == 0 ) {
			return i;
		}
	}
	return -1;
}

/*
One token from the current line, or nothing. A token that does not fit is
REFUSED rather than truncated - truncation turns a long sound name into a short
one that might exist - and it is consumed even so, because a boundary that stops
by not moving turns a fault into a hang.
*/
static int DF3_AmbNext( df3AmbCtx_t *c, char *out, int outSize, const char *what )
{
	switch ( DF3_AmbToken( &c->p, out, outSize ) ) {
	case DF3_AMB_TOKEN:
		return 1;

	case DF3_AMB_TOO_LONG:
		DF3_AmbWarn( c, "a %s in an ambient set file is longer than %d characters and was refused",
			what, outSize - 1 );
		return 0;

	default:
		return 0;
	}
}

/*
A whole number from the current line.

THE DEFAULTS ARE NOT WRITTEN OVER WHEN THE NUMBERS ARE NOT THERE. The shipped
reader took two ints out of the second and third conversions of one sscanf
without looking at how many had matched and stored them on top of the defaults:
"timeBetweenWaves" with no numbers turned 10..25 into 0..0.
*/
static int DF3_AmbNextInt( df3AmbCtx_t *c, int *out, const char *what )
{
	char	buffer[64];
	int		i = 0, sign = 1, value = 0;

	if ( !DF3_AmbNext( c, buffer, (int)sizeof( buffer ), what ) ) {
		return 0;
	}

	if ( buffer[0] == '-' || buffer[0] == '+' ) {
		sign = ( buffer[0] == '-' ) ? -1 : 1;
		i = 1;
	}
	if ( buffer[i] == 0 ) {
		return 0;
	}

	for ( ; buffer[i] != 0; i++ ) {
		if ( buffer[i] < '0' || buffer[i] > '9' ) {
			DF3_AmbWarn( c, "\"%s\" wanted a number and got \"%s\"", what, buffer );
			return 0;
		}
		value = value * 10 + ( buffer[i] - '0' );
	}

	*out = value * sign;
	return 1;
}

static void DF3_AmbTimeBetweenWaves( df3AmbCtx_t *c, df3AmbSet_t *set )
{
	char	keyword[64];
	int		startTime = 0, endTime = 0;

	DF3_AmbNext( c, keyword, (int)sizeof( keyword ), "keyword" );

	if ( !DF3_AmbNextInt( c, &startTime, "timeBetweenWaves start" )
		|| !DF3_AmbNextInt( c, &endTime, "timeBetweenWaves end" ) ) {
		DF3_AmbWarn( c, "\"timeBetweenWaves\" on set \"%s\" has no two numbers, so its defaults are kept",
			set->name );
		DF3_AmbSkipLine( &c->p );
		return;
	}

	if ( startTime > endTime ) {
		int	swap = startTime;

		DF3_AmbWarn( c, "Corrected swapped start / end times in a \"timeBetweenWaves\" keyword" );
		startTime = endTime;
		endTime = swap;
	}

	set->time_start = startTime;
	set->time_end = endTime;

	DF3_AmbSkipLine( &c->p );
}

static void DF3_AmbSubWaves( df3AmbCtx_t *c, df3AmbSet_t *set )
{
	char	keyword[64], dirBuffer[512], waveBuffer[256], waveName[1024];

	/* NO TRUNCATION HERE, AND THE COMPILER SAYS SO. "sound/" + a 511-byte
	   directory + "/" + a 255-byte name + ".wav" + a terminator is 778 bytes;
	   waveName was MAX_QPATH * 2, which does not hold it, and
	   -Wformat-truncation said so. Cutting a name the game will not find turns
	   it into a different one that might. */
	static_assert( sizeof( waveName ) >= 6 + sizeof( dirBuffer ) + 1 + sizeof( waveBuffer ) + 4 + 1,
		"a directory and a name of their full length have to fit without being cut" );

	DF3_AmbNext( c, keyword, (int)sizeof( keyword ), "keyword" );

	if ( !DF3_AmbNext( c, dirBuffer, (int)sizeof( dirBuffer ), "subWaves directory" ) ) {
		DF3_AmbWarn( c, "\"subWaves\" on set \"%s\" names no directory", set->name );
		DF3_AmbSkipLine( &c->p );
		return;
	}

	/* AND THIS LOOP ENDS. It used to move the cursor by strlen + 1 and then ask
	   whether it had landed on a newline, which on a file with LF endings put
	   it on the first character of the NEXT line. */
	while ( DF3_AmbNext( c, waveBuffer, (int)sizeof( waveBuffer ), "subWaves name" ) ) {
		int	handle;

		if ( set->numSubWaves >= DF3_AMB_MAX_WAVES ) {
			DF3_AmbWarn( c, "Too many subwaves on set \"%s\"", set->name );
			continue;
		}

		snprintf( waveName, sizeof( waveName ), "sound/%s/%s.wav", dirBuffer, waveBuffer );

		handle = c->sink->registerSound( c->sink->user, waveName );
		set->subWaves[set->numSubWaves++] = handle;

		if ( handle <= 0 ) {
			DF3_AmbWarn( c, "Unable to load ambient sound \"%s\"", waveName );
		}
	}

	DF3_AmbSkipLine( &c->p );
}

static void DF3_AmbLoopedWave( df3AmbCtx_t *c, df3AmbSet_t *set )
{
	char	keyword[64], waveBuffer[256], waveName[1024];

	static_assert( sizeof( waveName ) >= 6 + sizeof( waveBuffer ) + 4 + 1,
		"a name of its full length has to fit without being cut" );

	DF3_AmbNext( c, keyword, (int)sizeof( keyword ), "keyword" );

	if ( !DF3_AmbNext( c, waveBuffer, (int)sizeof( waveBuffer ), "loopedWave name" ) ) {
		DF3_AmbWarn( c, "\"loopedWave\" on set \"%s\" names no sound", set->name );
		DF3_AmbSkipLine( &c->p );
		return;
	}

	snprintf( waveName, sizeof( waveName ), "sound/%s.wav", waveBuffer );

	set->loopedWave = c->sink->registerSound( c->sink->user, waveName );

	if ( set->loopedWave <= 0 ) {
		DF3_AmbWarn( c, "Unable to load ambient sound \"%s\"", waveName );
	}

	DF3_AmbSkipLine( &c->p );
}

static void DF3_AmbVolumeRange( df3AmbCtx_t *c, df3AmbSet_t *set )
{
	char	keyword[64];
	int		lo = 0, hi = 0;

	DF3_AmbNext( c, keyword, (int)sizeof( keyword ), "keyword" );

	if ( !DF3_AmbNextInt( c, &lo, "volRange minimum" )
		|| !DF3_AmbNextInt( c, &hi, "volRange maximum" ) ) {
		DF3_AmbWarn( c, "\"volRange\" on set \"%s\" has no two numbers, so its defaults are kept",
			set->name );
		DF3_AmbSkipLine( &c->p );
		return;
	}

	if ( lo > hi ) {
		int	swap = lo;

		DF3_AmbWarn( c, "Corrected swapped min / max range in a \"volRange\" keyword" );
		lo = hi;
		hi = swap;
	}

	set->volRange_start = lo;
	set->volRange_end = hi;

	DF3_AmbSkipLine( &c->p );
}

static void DF3_AmbRadius( df3AmbCtx_t *c, df3AmbSet_t *set )
{
	char	keyword[64];
	int		radius = 0;

	DF3_AmbNext( c, keyword, (int)sizeof( keyword ), "keyword" );

	if ( !DF3_AmbNextInt( c, &radius, "radius" ) ) {
		DF3_AmbWarn( c, "\"radius\" on set \"%s\" has no number, so its default is kept", set->name );
		DF3_AmbSkipLine( &c->p );
		return;
	}

	set->radius = radius;

	DF3_AmbSkipLine( &c->p );
}

static void DF3_AmbReverb( df3AmbCtx_t *c, df3AmbSet_t *set )
{
	char	keyword[1024];
	char	preset[DF3_AMB_REVERB_NAME];
	int		i;

	DF3_AmbNext( c, keyword, (int)sizeof( keyword ), "keyword" );

	if ( !DF3_AmbNext( c, preset, (int)sizeof( preset ), "reverb preset" ) ) {
		DF3_AmbWarn( c, "\"reverb\" on set \"%s\" has no preset name", set->name );
		DF3_AmbSkipLine( &c->p );
		return;
	}

	for ( i = 0; i + 1 < (int)sizeof( set->reverbPreset ) && preset[i] != 0; i++ ) {
		set->reverbPreset[i] = preset[i];
	}
	set->reverbPreset[i] = 0;

	DF3_AmbSkipLine( &c->p );
}

#define DF3_AMB_ALLOW( keyword )	( 1 << (keyword) )

static int DF3_AmbAllowedFor( df3AmbSetKind_t kind )
{
	switch ( kind ) {
	case DF3_AMB_SET_GENERAL:
		return DF3_AMB_ALLOW( DF3_AMB_KEY_TIMEBETWEENWAVES )
			| DF3_AMB_ALLOW( DF3_AMB_KEY_SUBWAVES )
			| DF3_AMB_ALLOW( DF3_AMB_KEY_LOOPEDWAVE )
			| DF3_AMB_ALLOW( DF3_AMB_KEY_VOLRANGE )
			| DF3_AMB_ALLOW( DF3_AMB_KEY_REVERB );

	case DF3_AMB_SET_LOCAL:
		return DF3_AMB_ALLOW( DF3_AMB_KEY_TIMEBETWEENWAVES )
			| DF3_AMB_ALLOW( DF3_AMB_KEY_SUBWAVES )
			| DF3_AMB_ALLOW( DF3_AMB_KEY_LOOPEDWAVE )
			| DF3_AMB_ALLOW( DF3_AMB_KEY_VOLRANGE )
			| DF3_AMB_ALLOW( DF3_AMB_KEY_RADIUS );

	case DF3_AMB_SET_BMODEL:
		return DF3_AMB_ALLOW( DF3_AMB_KEY_SUBWAVES );

	default:
		return 0;
	}
}

/*
ONE KEYWORD LOOP, NOT THREE. What each kind of set accepts is a bit mask read
out of the three copies that used to be here rather than decided again; the
twenty-eight lines around it were identical in all three.
*/
static void DF3_AmbSetBody( df3AmbCtx_t *c, df3AmbSet_t *set )
{
	char	token[1024];
	int		allowed = DF3_AmbAllowedFor( set->kind );

	while ( !DF3_AmbAtEnd( &c->p ) ) {
		int	save = c->p.at;
		int	keywordID;

		if ( DF3_AmbToken( &c->p, token, (int)sizeof( token ) ) != DF3_AMB_TOKEN ) {
			/* An empty line, or one whose first token was refused. Neither ends
			   a set; the shipped reader skipped over both because %s skips
			   newlines as well as spaces. */
			DF3_AmbSkipLine( &c->p );
			continue;
		}

		keywordID = DF3_AmbKeywordForString( token );

		if ( keywordID >= 0 && ( allowed & DF3_AMB_ALLOW( keywordID ) ) != 0 ) {
			/* The handlers read the keyword themselves, so the cursor goes back
			   to the front of it. */
			c->p.at = save;

			switch ( keywordID ) {
			case DF3_AMB_KEY_TIMEBETWEENWAVES:	DF3_AmbTimeBetweenWaves( c, set );	break;
			case DF3_AMB_KEY_SUBWAVES:			DF3_AmbSubWaves( c, set );			break;
			case DF3_AMB_KEY_LOOPEDWAVE:		DF3_AmbLoopedWave( c, set );		break;
			case DF3_AMB_KEY_VOLRANGE:			DF3_AmbVolumeRange( c, set );		break;
			case DF3_AMB_KEY_RADIUS:			DF3_AmbRadius( c, set );			break;
			case DF3_AMB_KEY_REVERB:			DF3_AmbReverb( c, set );			break;
			default:							DF3_AmbSkipLine( &c->p );			break;
			}
			continue;
		}

		/* AND THE CURSOR GOES BACK BEFORE THIS RETURNS, which is the defect the
		   rewrite introduced. sscanf did not CONSUME the token it read, so when
		   this loop ended on the name of the NEXT set the scan resumed on that
		   name and found it. A reader that consumes does not: a file with two
		   generalSet lines gave one. */
		c->p.at = save;

		if ( DF3_AmbSetKindForString( token ) != -1 ) {
			return;
		}

		if ( token[0] == ';' ) {
			/* A COMMENT ENDS THE SET. That is how it has always been and it is
			   left alone - changing it changes what the game plays on files
			   nobody here can see. What it did NOT do was say so. */
			DF3_AmbWarn( c, "a comment ends the set \"%s\"; anything after it belongs to no set",
				set->name );
			return;
		}

		DF3_AmbWarn( c, "Unknown ambient set keyword \"%s\"", token );
		return;
	}
}

static void DF3_AmbSetDefaults( df3AmbSet_t *set, df3AmbSetKind_t kind )
{
	int		i;

	set->kind = kind;
	set->name[0] = 0;
	set->time_start = DF3_AMB_DEFAULT_TIME_START;
	set->time_end = DF3_AMB_DEFAULT_TIME_END;
	set->volRange_start = DF3_AMB_DEFAULT_VOLUME;
	set->volRange_end = DF3_AMB_DEFAULT_VOLUME;
	set->numSubWaves = 0;
	for ( i = 0; i < DF3_AMB_MAX_WAVES; i++ ) {
		set->subWaves[i] = 0;
	}
	set->loopedWave = 0;
	set->radius = DF3_AMB_DEFAULT_RADIUS;
	set->reverbPreset[0] = 0;
}

/*
EVERY SET OF ONE KIND, over the whole file.

An indented set line used to lose the whole set, silently, and "generalSetwater"
used to open a set called water - both are DF3_AmbLineOpensSet's, and both were
measured through this sink.
*/
static void DF3_AmbParseKind( df3AmbCtx_t *c, const char *data, int length,
	df3AmbSetKind_t kind )
{
	char	setName[1024];

	DF3_AmbInit( &c->p, data, length );

	while ( !DF3_AmbAtEnd( &c->p ) ) {
		df3AmbSet_t	set;
		int			after = DF3_AmbLineOpensSet( &c->p, df3AmbSetNames[kind] );
		int			i;

		if ( after < 0 ) {
			DF3_AmbSkipLine( &c->p );
			continue;
		}

		c->setLines++;

		/* Past the set specifier and on to the name. */
		c->p.at = after;

		if ( !DF3_AmbNext( c, setName, (int)sizeof( setName ), "set name" ) ) {
			setName[0] = 0;
		}

		DF3_AmbSkipLine( &c->p );

		if ( setName[0] == 0 ) {
			DF3_AmbWarn( c, "a \"%s\" line with no name after it", df3AmbSetNames[kind] );
			continue;
		}

		if ( !c->sink->isPrecached( c->sink->user, setName ) ) {
			continue;
		}

		DF3_AmbSetDefaults( &set, kind );
		for ( i = 0; i + 1 < (int)sizeof( set.name ) && setName[i] != 0; i++ ) {
			set.name[i] = setName[i];
		}
		set.name[i] = 0;

		DF3_AmbSetBody( c, &set );

		c->sink->addSet( c->sink->user, &set );
		c->sets++;
	}
}

/*
The header: the file has to say it is an ambient set file, and anything else is
fatal. amsdir, outdir and basedir were never implemented and are still not.
*/
static void DF3_AmbParseHeader( df3AmbCtx_t *c, const char *data, int length )
{
	char	typeBuffer[128];
	char	token[1024];

	DF3_AmbInit( &c->p, data, length );

	while ( !DF3_AmbAtEnd( &c->p ) ) {
		if ( DF3_AmbToken( &c->p, token, (int)sizeof( token ) ) == DF3_AMB_TOKEN ) {
			switch ( DF3_AmbKeywordForString( token ) ) {
			case DF3_AMB_KEY_TYPE:
				if ( !DF3_AmbNext( c, typeBuffer, (int)sizeof( typeBuffer ), "set type" ) ) {
					DF3_AmbDie( c, "AS_ParseHeader: \"type\" with no set type after it" );
					return;
				}
				if ( DF3_AmbStricmp( typeBuffer, "ambientSet" ) == 0 ) {
					return;
				}
				DF3_AmbDie( c, "AS_ParseHeader: Set type \"%s\" is not a valid set type!", typeBuffer );
				return;

			case DF3_AMB_KEY_AMSDIR:
			case DF3_AMB_KEY_OUTDIR:
			case DF3_AMB_KEY_BASEDIR:
			default:
				break;
			}
		}

		DF3_AmbSkipLine( &c->p );
	}
}

/*
The whole file. Returns how many sets were handed to the sink.

setLines, when it is asked for, is how many set lines were FOUND - precached or
not. It is the engine's old numSets counter and it counts a different thing from
the return value; saying so out loud because "no set was created" has two causes
and a mutation hid behind that three times.
*/
static int DF3_AmbParseFile( const char *data, int length, const df3AmbSink_t *sink,
	int *setLines )
{
	df3AmbCtx_t	c;
	int			kind;

	c.sink = sink;
	c.sets = 0;
	c.setLines = 0;
	c.died = 0;
	DF3_AmbInit( &c.p, data, length );

	if ( data == nullptr || length <= 0 || sink == nullptr ) {
		if ( setLines != nullptr ) {
			*setLines = 0;
		}
		return 0;
	}

	DF3_AmbParseHeader( &c, data, length );

	for ( kind = 0; !c.died && kind < DF3_AMB_NUM_SETS; kind++ ) {
		DF3_AmbParseKind( &c, data, length, (df3AmbSetKind_t)kind );
	}

	if ( setLines != nullptr ) {
		*setLines = c.setLines;
	}
	return c.sets;
}

#endif
