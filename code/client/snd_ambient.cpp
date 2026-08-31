/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// Ambient Sound System (ASS!)
#include "../server/exe_headers.h"

#include "client.h"
#include "snd_ambient.h"
#include "snd_local.h"
#include "../qcommon/jkx_amb_parse.h"

static const int MAX_SET_VOLUME =	255;

static void AS_GetGeneralSet( ambientSet_t & );
static void AS_GetLocalSet( ambientSet_t & );
static void AS_GetBModelSet( ambientSet_t & );

//Current set and old set for crossfading
static int	currentSet	= -1;
static int oldSet		= -1;
static int crossDelay	= 1000;	//1 second

static int currentSetTime = 0;
static int oldSetTime = 0;

// Globals for debug purposes
static int		numSets	= 0;

// Main ambient sound group
static CSetGroup*	aSets = NULL;

// The file, and the cursor over it. parsePos and the shared 1024-byte token
// buffer are gone: the cursor lives in a jkxAmbParse_t and every token goes
// into a buffer whose size the caller names.
static char	*parseBuffer	= NULL;
static int		parseSize		= 0;


//NOTENOTE: Be sure to change the mirrored code in g_spawn.cpp, and cg_main.cpp
typedef	std::map<sstring_t, unsigned char>	namePrecache_m;
static namePrecache_m	*pMap;

// Used for enum / string matching
static const char	*setNames[NUM_AS_SETS] =
					{
						"generalSet",
						"localSet",
						"bmodelSet",
					};

// Used for enum / function matching
static const parseFunc_t 	parseFuncs[NUM_AS_SETS] =
							{
								AS_GetGeneralSet,
								AS_GetLocalSet,
								AS_GetBModelSet,
							};

// Used for keyword / enum matching
static const char	*keywordNames[NUM_AS_KEYWORDS]=
					{
						"timeBetweenWaves",
						"subWaves",
						"loopedWave",
						"volRange",
						"radius",
						"type",
						"amsdir",
						"outdir",
						"basedir",
					};


CSetGroup::CSetGroup(void)
{
	m_ambientSets = new std::vector<ambientSet_t*>;
	m_setMap = new std::map<sstring_t, ambientSet_t*>;
	m_numSets = 0;
}


CSetGroup::~CSetGroup(void)
{
	delete m_ambientSets;
	delete m_setMap;
}

/*
-------------------------
Free
-------------------------
*/

void CSetGroup::Free( void )
{
	std::vector<ambientSet_t *>::iterator	ai;

	for ( ai = m_ambientSets->begin(); ai != m_ambientSets->end(); ++ai )
	{
		Z_Free ( (*ai) );
	}

	//Do this in place of clear() so it *really* frees the memory.
	delete m_ambientSets;
	delete m_setMap;
	m_ambientSets = new std::vector<ambientSet_t*>;
	m_setMap = new std::map<sstring_t, ambientSet_t*>;

	m_numSets = 0;
}

/*
-------------------------
AddSet
-------------------------
*/

ambientSet_t *CSetGroup::AddSet( const char *name )
{
	ambientSet_t	*set;

	//Allocate the memory
	set = (ambientSet_t *) Z_Malloc( sizeof( ambientSet_t ), TAG_AMBIENTSET, qtrue);

	//Set up some defaults
	Q_strncpyz(set->name,name,sizeof(set->name));
	set->loopedVolume = MAX_SET_VOLUME;
	set->masterVolume = MAX_SET_VOLUME;
	set->radius = 250;
	set->time_start = 10;
	set->time_end	= 25;

	set->volRange_start = MAX_SET_VOLUME;
	set->volRange_end	= MAX_SET_VOLUME;

	m_ambientSets->insert( m_ambientSets->end(), set );

	set->id = m_numSets++;

	//Map the name to the pointer for reference later
	(*m_setMap)[name] = set;

	return set;
}

/*
-------------------------
GetSet
-------------------------
*/

ambientSet_t *CSetGroup::GetSet( const char *name )
{
	std::map<sstring_t, ambientSet_t *>::iterator	mi;

	if ( name == NULL )
		return NULL;

	mi = m_setMap->find( name );

	if ( mi == m_setMap->end() )
		return NULL;

	return (*mi).second;
}

ambientSet_t *CSetGroup::GetSet( int ID )
{
	if ( m_ambientSets->empty() )
		return NULL;

	if ( ID < 0 )
		return NULL;

	if ( ID >= m_numSets )
		return NULL;

	return (*m_ambientSets)[ID];
}


/*
===============================================

File Parsing

===============================================
*/

/*
-------------------------
AS_GetSetNameIDForString
-------------------------
*/

static int AS_GetSetNameIDForString( const char *name )
{
	//Make sure it's valid
	if ( name == NULL || name[0] == '\0' )
		return -1;

	for ( int i = 0; i < NUM_AS_SETS; i++ )
	{
		if ( Q_stricmp( name, setNames[i] ) == 0 )
			return i;
	}

	return -1;
}

/*
-------------------------
AS_GetKeywordIDForString
-------------------------
*/

static int AS_GetKeywordIDForString( const char *name )
{
	//Make sure it's valid
	if ( name == NULL || name[0] == '\0' )
		return -1;

	for ( int i = 0; i < NUM_AS_KEYWORDS; i++ )
	{
		if ( Q_stricmp( name, keywordNames[i] ) == 0 )
			return i;
	}

	return -1;
}

/*
-------------------------
THE CURSOR, AND THE ONE RULE THAT GOVERNS IT.

A TOKEN NEVER CROSSES THE END OF A LINE. Everything below asks
code/qcommon/jkx_amb_parse.h for the next token ON THIS LINE and is told when
there is not one, instead of moving a pointer by strlen and hoping.

What that replaces, and all of it measured - see the long note at the top of
that header: four write overflows from sscanf("%s") with no field width; a
subWaves list that never ended on a file with LF endings, so five keywords and
two numbers were registered as sounds and every setting after it silently kept
its default; and a skip that landed ON the newline of a CRLF pair, so every
keyword line was parsed twice and every looped wave registered twice.
-------------------------
*/

static jkxAmbParse_t	as_parse;

/*
One token from the current line, or nothing. A token that does not fit is
REFUSED rather than truncated - truncation turns a long sound name into a short
one that might exist - and it is consumed, because a boundary that stops by not
moving turns a fault into a hang.
*/
static qboolean AS_Token( char *out, int outSize, const char *what )
{
	switch ( JKX_AmbToken( &as_parse, out, outSize ) )
	{
	case JKX_AMB_TOKEN:
		return qtrue;

	case JKX_AMB_TOO_LONG:
		#ifndef FINAL_BUILD
		Com_Printf( S_COLOR_YELLOW"WARNING: a %s in an ambient set file is longer than %i characters and was refused\n",
			what, outSize - 1 );
		#endif
		return qfalse;

	default:
		return qfalse;
	}
}

/*
A whole number from the current line.

THE DEFAULTS ARE NOT WRITTEN OVER WHEN THE NUMBERS ARE NOT THERE. The shipped
reader took two ints out of the second and third conversions of an sscanf
without looking at how many had matched, and stored them on top of the defaults
AddSet had just written: "timeBetweenWaves" with no numbers turned 10..25 into
0..0.
*/
static qboolean AS_TokenInt( int *out, const char *what )
{
	char	buffer[64];
	int		i = 0, sign = 1, value = 0;

	if ( !AS_Token( buffer, sizeof( buffer ), what ) )
		return qfalse;

	if ( buffer[0] == '-' || buffer[0] == '+' )
	{
		sign = ( buffer[0] == '-' ) ? -1 : 1;
		i = 1;
	}
	if ( buffer[i] == '\0' )
		return qfalse;

	for ( ; buffer[i]; i++ )
	{
		if ( buffer[i] < '0' || buffer[i] > '9' )
		{
			#ifndef FINAL_BUILD
			Com_Printf( S_COLOR_YELLOW"WARNING: \"%s\" wanted a number and got \"%s\"\n", what, buffer );
			#endif
			return qfalse;
		}
		value = value * 10 + ( buffer[i] - '0' );
	}

	*out = value * sign;
	return qtrue;
}

/*
-------------------------
AS_GetTimeBetweenWaves

timeBetweenWaves <start> <end>
-------------------------
*/

static void AS_GetTimeBetweenWaves( ambientSet_t &set )
{
	char	keyword[64];
	int		startTime, endTime;

	AS_Token( keyword, sizeof( keyword ), "keyword" );

	if ( !AS_TokenInt( &startTime, "timeBetweenWaves start" )
		|| !AS_TokenInt( &endTime, "timeBetweenWaves end" ) )
	{
		#ifndef FINAL_BUILD
		Com_Printf( S_COLOR_YELLOW"WARNING: \"timeBetweenWaves\" on set \"%s\" has no two numbers, so its defaults are kept\n",
			set.name );
		#endif
		JKX_AmbSkipLine( &as_parse );
		return;
	}

	//Check for swapped start / end
	if ( startTime > endTime )
	{
		#ifndef FINAL_BUILD
		Com_Printf(S_COLOR_YELLOW"WARNING: Corrected swapped start / end times in a \"timeBetweenWaves\" keyword\n");
		#endif

		int swap = startTime;
		startTime = endTime;
		endTime = swap;
	}

	set.time_start	= startTime;
	set.time_end	= endTime;

	JKX_AmbSkipLine( &as_parse );
}

/*
-------------------------
AS_GetSubWaves

subWaves <directory> <wave1> <wave2> ...
-------------------------
*/

static void AS_GetSubWaves( ambientSet_t &set )
{
	char	keyword[64], dirBuffer[512], waveBuffer[256], waveName[1024];

	// NO TRUNCATION HERE, AND THE COMPILER SAYS SO. "sound/" + a 511-byte
	// directory + "/" + a 255-byte name + ".wav" + a terminator is 778 bytes;
	// waveName used to be MAX_QPATH * 2, which does not hold it, and
	// -Wformat-truncation said so. Cutting a name the game will not find turns
	// it into a different one that might - the silent half of the defect the
	// field widths were for.
	static_assert( sizeof( waveName ) >= 6 + sizeof( dirBuffer ) + 1 + sizeof( waveBuffer ) + 4 + 1,
		"a directory and a name of their full length have to fit without being cut" );

	AS_Token( keyword, sizeof( keyword ), "keyword" );

	if ( !AS_Token( dirBuffer, sizeof( dirBuffer ), "subWaves directory" ) )
	{
		#ifndef FINAL_BUILD
		Com_Printf( S_COLOR_YELLOW"WARNING: \"subWaves\" on set \"%s\" names no directory\n", set.name );
		#endif
		JKX_AmbSkipLine( &as_parse );
		return;
	}

	// AND THIS LOOP ENDS. It used to move the cursor by strlen + 1 and then ask
	// whether it had landed on a newline, which on a file with LF endings put
	// it on the first character of the NEXT line.
	while ( AS_Token( waveBuffer, sizeof( waveBuffer ), "subWaves name" ) )
	{
		if ( set.numSubWaves >= MAX_WAVES_PER_GROUP )
		{
			#ifndef FINAL_BUILD
			Com_Printf(S_COLOR_YELLOW"WARNING: Too many subwaves on set \"%s\"\n", set.name );
			#endif
			continue;
		}

		//Construct the wave name (pretty, huh?)
		Com_sprintf( waveName, sizeof(waveName), "sound/%s/%s.wav", dirBuffer, waveBuffer );

		//Precache the file at this point and store off the ID instead of the name
		if ( ( set.subWaves[set.numSubWaves++] = S_RegisterSound( waveName ) ) <= 0 )
		{
			#ifndef FINAL_BUILD
			Com_Printf(S_COLOR_RED"ERROR: Unable to load ambient sound \"%s\"\n", waveName);
			#endif
		}
	}

	JKX_AmbSkipLine( &as_parse );
}

/*
-------------------------
AS_GetLoopedWave

loopedWave <name>
-------------------------
*/

static void AS_GetLoopedWave( ambientSet_t &set )
{
	char	keyword[64], waveBuffer[256], waveName[1024];

	static_assert( sizeof( waveName ) >= 6 + sizeof( waveBuffer ) + 4 + 1,
		"a name of its full length has to fit without being cut" );

	AS_Token( keyword, sizeof( keyword ), "keyword" );

	if ( !AS_Token( waveBuffer, sizeof( waveBuffer ), "loopedWave name" ) )
	{
		#ifndef FINAL_BUILD
		Com_Printf( S_COLOR_YELLOW"WARNING: \"loopedWave\" on set \"%s\" names no sound\n", set.name );
		#endif
		JKX_AmbSkipLine( &as_parse );
		return;
	}

	Com_sprintf( waveName, sizeof(waveName), "sound/%s.wav", waveBuffer );

	//Precache the file at this point and store off the ID instead of the name
	if ( ( set.loopedWave = S_RegisterSound( waveName ) ) <= 0 )
	{
		#ifndef FINAL_BUILD
		Com_Printf(S_COLOR_RED"ERROR: Unable to load ambient sound \"%s\"\n", waveName);
		#endif
	}

	JKX_AmbSkipLine( &as_parse );
}

/*
-------------------------
AS_GetVolumeRange
-------------------------
*/

static void AS_GetVolumeRange( ambientSet_t &set )
{
	char	keyword[64];
	int		min, max;

	AS_Token( keyword, sizeof( keyword ), "keyword" );

	if ( !AS_TokenInt( &min, "volRange minimum" ) || !AS_TokenInt( &max, "volRange maximum" ) )
	{
		#ifndef FINAL_BUILD
		Com_Printf( S_COLOR_YELLOW"WARNING: \"volRange\" on set \"%s\" has no two numbers, so its defaults are kept\n",
			set.name );
		#endif
		JKX_AmbSkipLine( &as_parse );
		return;
	}

	//Check for swapped min / max
	if ( min > max )
	{
		#ifndef FINAL_BUILD
		Com_Printf(S_COLOR_YELLOW"WARNING: Corrected swapped min / max range in a \"volRange\" keyword\n");
		#endif

		int swap = min;
		min = max;
		max = swap;
	}

	set.volRange_start	= min;
	set.volRange_end	= max;

	JKX_AmbSkipLine( &as_parse );
}

/*
-------------------------
AS_GetRadius
-------------------------
*/

static void AS_GetRadius( ambientSet_t &set )
{
	char	keyword[64];
	int		radius;

	AS_Token( keyword, sizeof( keyword ), "keyword" );

	if ( !AS_TokenInt( &radius, "radius" ) )
	{
		#ifndef FINAL_BUILD
		Com_Printf( S_COLOR_YELLOW"WARNING: \"radius\" on set \"%s\" has no number, so its default is kept\n",
			set.name );
		#endif
		JKX_AmbSkipLine( &as_parse );
		return;
	}

	set.radius = radius;

	JKX_AmbSkipLine( &as_parse );
}

/*
-------------------------
AS_GetSetBody

ONE KEYWORD LOOP, NOT THREE. What each kind of set accepts is a bit mask read
out of the three copies that used to be here rather than decided again; the
twenty-eight lines around it were identical in all three.
-------------------------
*/

#define AS_ALLOW( keyword )	( 1 << (keyword) )

static void AS_GetSetBody( ambientSet_t &set, int allowed )
{
	char	token[1024];

	while ( !JKX_AmbAtEnd( &as_parse ) )
	{
		int	save = as_parse.at;
		int	keywordID;

		if ( JKX_AmbToken( &as_parse, token, sizeof( token ) ) != JKX_AMB_TOKEN )
		{
			//An empty line, or one whose first token was refused. Neither ends
			//a set; the shipped reader skipped over both because %s skips
			//newlines as well as spaces.
			JKX_AmbSkipLine( &as_parse );
			continue;
		}

		keywordID = AS_GetKeywordIDForString( token );

		if ( keywordID >= 0 && ( allowed & AS_ALLOW( keywordID ) ) )
		{
			//The handlers read the keyword themselves, so the cursor goes back
			//to the front of it.
			as_parse.at = save;

			switch ( keywordID )
			{
			case SET_KEYWORD_TIMEBETWEENWAVES:	AS_GetTimeBetweenWaves( set );	break;
			case SET_KEYWORD_SUBWAVES:			AS_GetSubWaves( set );			break;
			case SET_KEYWORD_LOOPEDWAVE:		AS_GetLoopedWave( set );		break;
			case SET_KEYWORD_VOLRANGE:			AS_GetVolumeRange( set );		break;
			case SET_KEYWORD_RADIUS:			AS_GetRadius( set );			break;
			default:							JKX_AmbSkipLine( &as_parse );	break;
			}
			continue;
		}

		// AND THE CURSOR GOES BACK BEFORE THIS RETURNS, which is a defect this
		// rewrite introduced and had to be measured out again. sscanf did not
		// CONSUME the token it read, so when this loop ended on the name of the
		// NEXT set, AS_ParseSet resumed on that name and found it. A reader
		// that consumes does not: a file with two generalSet lines gave one.
		as_parse.at = save;

		if ( AS_GetSetNameIDForString( token ) != -1 )
			return;

		if ( token[0] == ';' )
		{
			// A COMMENT ENDS THE SET. That is how it has always been and it is
			// left alone - changing it changes what the game plays on files
			// nobody here can see. What it did NOT do was say so.
			#ifndef FINAL_BUILD
			Com_Printf( S_COLOR_YELLOW"WARNING: a comment ends the set \"%s\"; anything after it belongs to no set\n",
				set.name );
			#endif
			return;
		}

		#ifndef FINAL_BUILD
		Com_Printf( S_COLOR_YELLOW"WARNING: Unknown ambient set keyword \"%s\"\n", token );
		#endif
		return;
	}
}

static void AS_GetGeneralSet( ambientSet_t &set )
{
	AS_GetSetBody( set, AS_ALLOW( SET_KEYWORD_TIMEBETWEENWAVES )
		| AS_ALLOW( SET_KEYWORD_SUBWAVES )
		| AS_ALLOW( SET_KEYWORD_LOOPEDWAVE )
		| AS_ALLOW( SET_KEYWORD_VOLRANGE ) );
}

static void AS_GetLocalSet( ambientSet_t &set )
{
	AS_GetSetBody( set, AS_ALLOW( SET_KEYWORD_TIMEBETWEENWAVES )
		| AS_ALLOW( SET_KEYWORD_SUBWAVES )
		| AS_ALLOW( SET_KEYWORD_LOOPEDWAVE )
		| AS_ALLOW( SET_KEYWORD_VOLRANGE )
		| AS_ALLOW( SET_KEYWORD_RADIUS ) );
}

static void AS_GetBModelSet( ambientSet_t &set )
{
	AS_GetSetBody( set, AS_ALLOW( SET_KEYWORD_SUBWAVES ) );
}

/*
-------------------------
AS_ParseSet

Parses an individual set group out of a set file buffer
-------------------------
*/

static qboolean AS_ParseSet( int setID, CSetGroup *sg )
{
	ambientSet_t	*set;
	const char		*name;
	char			setName[1024];

	//Make sure we're not overstepping the name array
	if ( setID >= NUM_AS_SETS )
		return qfalse;

	JKX_AmbInit( &as_parse, parseBuffer, parseSize );

	name = setNames[setID];

	//Iterate through the whole file and find every occurance of a set
	while ( !JKX_AmbAtEnd( &as_parse ) )
	{
		// AN INDENTED SET LINE USED TO LOSE THE WHOLE SET, SILENTLY, and
		// "generalSetwater" used to open a set called water. See
		// JKX_AmbLineOpensSet.
		int	after = JKX_AmbLineOpensSet( &as_parse, name );

		if ( after < 0 )
		{
			//If not found on this line, go down another and check again
			JKX_AmbSkipLine( &as_parse );
			continue;
		}

		//Update the debug info
		numSets++;

		//Push past the set specifier and on to the name
		as_parse.at = after;

		//Get the set name (this MUST be first)
		if ( !AS_Token( setName, sizeof( setName ), "set name" ) )
			setName[0] = 0;

		JKX_AmbSkipLine( &as_parse );

		if ( setName[0] == 0 )
		{
			#ifndef FINAL_BUILD
			Com_Printf( S_COLOR_YELLOW"WARNING: a \"%s\" line with no name after it\n", name );
			#endif
			continue;
		}

		//Not in our precache listings, so skip it
		if ( pMap->find( (const char *) &setName ) == pMap->end() )
			continue;

		//Create a new set
		set = sg->AddSet( (const char *) &setName );

		//Run the function to parse the data out
		parseFuncs[setID]( *set );
	}

	return qtrue;
}

/*
-------------------------
AS_ParseHeader

Parses the directory information out of the beginning of the file
-------------------------
*/

static void AS_ParseHeader( void )
{
	char	typeBuffer[128];
	char	token[1024];

	JKX_AmbInit( &as_parse, parseBuffer, parseSize );

	while ( !JKX_AmbAtEnd( &as_parse ) )
	{
		if ( JKX_AmbToken( &as_parse, token, sizeof( token ) ) == JKX_AMB_TOKEN )
		{
			switch ( AS_GetKeywordIDForString( token ) )
			{
			case SET_KEYWORD_TYPE:
				if ( !AS_Token( typeBuffer, sizeof( typeBuffer ), "set type" ) )
				{
					Com_Error( ERR_DROP, "AS_ParseHeader: \"type\" with no set type after it\n" );
				}

				if ( !Q_stricmp( (const char *) typeBuffer, "ambientSet" ) )
				{
					return;
				}
				Com_Error( ERR_DROP, "AS_ParseHeader: Set type \"%s\" is not a valid set type!\n", typeBuffer );
				break;

			case SET_KEYWORD_AMSDIR:
				//TODO: Implement
				break;

			case SET_KEYWORD_OUTDIR:
				//TODO: Implement
				break;

			case SET_KEYWORD_BASEDIR:
				//TODO: Implement
				break;

			default:
				break;
			}
		}

		JKX_AmbSkipLine( &as_parse );
	}
}

/*
-------------------------
AS_ParseFile

Opens and parses a sound set file
-------------------------
*/

static qboolean AS_ParseFile( const char *filename, CSetGroup *sg )
{
	//Open the file and read the information from it
	parseSize = FS_ReadFile( filename, (void **) &parseBuffer );

	if ( parseSize <= 0 )
		return qfalse;

	//Parse the directory information out of the file
	AS_ParseHeader();

	//Parse all the relevent sets out of it
	for ( int i = 0; i < NUM_AS_SETS; i++ )
		AS_ParseSet( i, sg );

	//Free the memory and close the file
	FS_FreeFile( parseBuffer );

	return qtrue;
}

/*
===============================================

Main code

===============================================
*/

/*
-------------------------
AS_Init

Loads the ambient sound sets and prepares to play them when needed
-------------------------
*/

static namePrecache_m *TheNamePrecache()
{
	// we use these singletons so we can find memory leaks
	// if you let things like this leak, you never can tell
	// what is really leaking and what is merely not ever freed
	static namePrecache_m singleton;
	return &singleton;
}

void AS_Init( void )
{
	if (!aSets)
	{
		numSets = 0;

		pMap = TheNamePrecache();

		//Setup the structure
		aSets = new CSetGroup();
		aSets->Init();
	}
}

/*
-------------------------
AS_AddPrecacheEntry
-------------------------
*/

void AS_AddPrecacheEntry( const char *name ) {
	if ( !pMap ) { // s_initsound 0 probably
		return;
	}
	if (!Q_stricmp(name,"#clear"))
	{
		pMap->clear();
		currentSet	= -1;
		oldSet		= -1;
	}
	else
	{
		(*pMap)[ name ] = 1;
	}
}

/*
-------------------------
AS_ParseSets

Called on the client side to load and precache all the ambient sound sets
-------------------------
*/

void AS_ParseSets( void )
{
	if ( !s_initsound->integer ) {
		return;
	}

	AS_Init();

	// The file named here is not sound. It is a small language describing which
	// waves make up each ambient set and how often they play, so a missing file
	// costs the player the background layer of a level and nothing else. It used
	// to be ERR_FATAL, which meant an installation with its data in the wrong
	// place died here rather than in the menu where the message could be read.
	// The compiled-in default is the empty set group AS_Init just built: every
	// lookup misses, and every miss is silence.
	if ( AS_ParseFile( AMBIENT_SET_FILENAME, aSets ) == qfalse )
	{
		Com_Printf( S_COLOR_YELLOW"WARNING: no ambient sound sets in %s - levels will play no ambient audio\n",
			AMBIENT_SET_FILENAME );
		return;
	}

	//Com_Printf( "AS_ParseFile: Loaded %d of %d ambient set(s)\n", pMap.size(), numSets );

	// A set the map asks for that the file does not define is a hole in the data,
	// and the consequence of the hole is that one soundscape is silent. Being
	// thrown out of the level is a strictly worse outcome than that, so this
	// names every missing set once and carries on.
	int iMissing = 0;
	for (namePrecache_m::iterator it = pMap->begin(); it != pMap->end(); ++it)
	{
		const char* str = (*it).first.c_str();
		ambientSet_t *aSet = aSets->GetSet( str );
		if (!aSet)
		{
			Com_Printf( S_COLOR_YELLOW"WARNING: ambient soundset \"%s\" is not in %s\n", str, AMBIENT_SET_FILENAME );
			iMissing++;
		}
	}

	if (iMissing)
	{
		Com_Printf( S_COLOR_YELLOW"WARNING: %d ambient set(s) missing (see above) - those areas will be silent\n", iMissing );
	}

//	//Done with the precache info, it will be rebuilt on a restart
//	pMap->clear();	// do NOT do this here now
}

/*
-------------------------
AS_Free

Frees up the ambient sound system
-------------------------
*/

void AS_Free( void )
{
	if (aSets)
	{
		aSets->Free();
		delete aSets;
		aSets = NULL;

		currentSet	= -1;
		oldSet		= -1;

		currentSetTime = 0;
		oldSetTime = 0;

		numSets	= 0;
	}
}


void AS_FreePartial(void)
{
	if (aSets)
	{
		aSets->Free();
		currentSet	= -1;
		oldSet		= -1;

		currentSetTime = 0;
		oldSetTime = 0;

		numSets	= 0;

		pMap = TheNamePrecache();
		pMap->clear();
	}
}

/*
===============================================

Sound code

===============================================
*/

/*
-------------------------
AS_UpdateSetVolumes

Fades volumes up or down depending on the action being taken on them.
-------------------------
*/

static void AS_UpdateSetVolumes( void ) {
	if ( !aSets ) {
		return;
	}

	//Get the sets and validate them
	ambientSet_t *current = aSets->GetSet( currentSet );
	if ( !current ) {
		return;
	}

	float scale;
	int deltaTime;
	if ( current->masterVolume < MAX_SET_VOLUME ) {
		deltaTime = cls.realtime - current->fadeTime;
		scale = ((float)(deltaTime)/(float)(crossDelay));
		current->masterVolume = (int)((scale) * (float)MAX_SET_VOLUME);
	}

	if ( current->masterVolume > MAX_SET_VOLUME ) {
		current->masterVolume = MAX_SET_VOLUME;
	}

	//Only update the old set if it's still valid
	if ( oldSet == -1 ) {
		return;
	}

	ambientSet_t *old = aSets->GetSet( oldSet );
	if ( !old ) {
		return;
	}

	//Update the volumes
	if ( old->masterVolume > 0 ) {
		deltaTime = cls.realtime - old->fadeTime;
		scale = ((float)(deltaTime)/(float)(crossDelay));
		old->masterVolume = MAX_SET_VOLUME - (int)((scale) * (float)MAX_SET_VOLUME);
	}

	if ( old->masterVolume <= 0 ) {
		old->masterVolume = 0;
		oldSet = -1;
	}
}

/*
-------------------------
S_UpdateCurrentSet

Does internal maintenance to keep track of changing sets.
-------------------------
*/

static void AS_UpdateCurrentSet( int id ) {
	if ( !aSets ) {
		return;
	}

	//Check for a change
	if ( id != currentSet ) {
		//This is new, so start the fading
		oldSet = currentSet;
		currentSet = id;

		ambientSet_t *current = aSets->GetSet( currentSet );
		// Ste, I just put this null check in for now, not sure if there's a more graceful way to exit this function - dmv
		if ( !current ) {
			return;
		}

		ambientSet_t *old = aSets->GetSet( oldSet );
		if ( old ) {
			old->masterVolume = MAX_SET_VOLUME;
			old->fadeTime = cls.realtime;
		}

		current->masterVolume = 0;

		//Set the fading starts
		current->fadeTime = cls.realtime;
	}

	//Update their volumes if fading
	AS_UpdateSetVolumes();
}

/*
-------------------------
AS_PlayLocalSet

Plays a local set taking volume and subwave playing into account.
Alters lastTime to reflect the time updates.
-------------------------
*/

static void AS_PlayLocalSet( vec3_t listener_origin, vec3_t origin, const ambientSet_t *set, int entID, int *lastTime ) {
	//Make sure it's valid
	if ( !set ) {
		return;
	}

	vec3_t dir;
	VectorSubtract( origin, listener_origin, dir );
	float dist = VectorLength( dir );

	//Determine the volume based on distance (NOTE: This sits on top of what SpatializeOrigin does)
	float distScale = ( dist < ( set->radius * 0.5f ) ) ? 1 : ( set->radius - dist ) / ( set->radius * 0.5f );
	unsigned char volume = ( distScale > 1.0f || distScale < 0.0f ) ? 0 : (unsigned char) ( set->masterVolume * distScale );

	//Add the looping sound
	if ( set->loopedWave ) {
		S_AddAmbientLoopingSound( origin, volume, set->loopedWave );
	}

	//Check the time to start another one-shot subwave
	int time = cl.serverTime;
	if ( ( time - *lastTime ) < ( ( Q_irand( set->time_start, set->time_end ) ) * 1000 ) ) {
		return;
	}

	//Update the time
	*lastTime = time;

	//Scale the volume ranges for the subwaves based on the overall master volume
	float volScale = (float) volume / (float) MAX_SET_VOLUME;
	volume = (unsigned char) Q_irand( (int)(volScale*set->volRange_start), (int)(volScale*set->volRange_end) );

	//Add the random subwave
	if ( set->numSubWaves ) {
		S_StartAmbientSound( origin, entID, volume, set->subWaves[Q_irand( 0, set->numSubWaves-1)] );
	}
}

/*
-------------------------
AS_PlayAmbientSet

Plays an ambient set taking volume and subwave playing into account.
Alters lastTime to reflect the time updates.
-------------------------
*/

static void AS_PlayAmbientSet( vec3_t origin, const ambientSet_t *set, int *lastTime ) {
	//Make sure it's valid
	if ( !set ) {
		return;
	}

	//Add the looping sound
	if ( set->loopedWave ) {
		S_AddAmbientLoopingSound( origin, (unsigned char) set->masterVolume, set->loopedWave );
	}

	//Check the time to start another one-shot subwave
	int time = cls.realtime;
	if ( ( time - *lastTime ) < ( ( Q_irand( set->time_start, set->time_end ) ) * 1000 ) ) {
		return;
	}

	//Update the time
	*lastTime = time;

	//Scale the volume ranges for the subwaves based on the overall master volume
	float volScale = (float) set->masterVolume / (float) MAX_SET_VOLUME;
	unsigned char volume = Q_irand( (int)(volScale*set->volRange_start), (int)(volScale*set->volRange_end) );

	//Allow for softer noises than the masterVolume, but not louder
	if ( volume > set->masterVolume ) {
		volume = set->masterVolume;
	}

	//Add the random subwave
	if ( set->numSubWaves ) {
		S_StartAmbientSound( origin, 0, volume, set->subWaves[Q_irand( 0, set->numSubWaves-1)] );
	}
}

/*
-------------------------
S_UpdateAmbientSet

Does maintenance and plays the ambient sets (two if crossfading)
-------------------------
*/

void S_UpdateAmbientSet( const char *name, vec3_t origin ) {
	if ( !aSets ) {
		return;
	}

	const ambientSet_t *set = aSets->GetSet( name );
	if ( !set ) {
		return;
	}

	//Update the current and old set for crossfading
	AS_UpdateCurrentSet( set->id );

	const ambientSet_t *current = aSets->GetSet( currentSet );
	if ( current ) {
		AS_PlayAmbientSet( origin, set, &currentSetTime );
	}

	const ambientSet_t *old = aSets->GetSet( oldSet );
	if ( old ) {
		AS_PlayAmbientSet( origin, old, &oldSetTime );
	}
}

/*
-------------------------
S_AddLocalSet
-------------------------
*/

int S_AddLocalSet( const char *name, vec3_t listener_origin, vec3_t origin, int entID, int time ) {
	if ( !aSets ) {
		return cl.serverTime;
	}

	const ambientSet_t *set = aSets->GetSet( name );
	if ( !set ) {
		return cl.serverTime;
	}

	int currentTime = time;
	AS_PlayLocalSet( listener_origin, origin, set, entID, &currentTime );
	return currentTime;
}

/*
-------------------------
AS_GetBModelSound
-------------------------
*/

sfxHandle_t AS_GetBModelSound( const char *name, int stage ) {
	if ( !aSets ) {
		return -1;
	}

	//Stage must be within a valid range
	const ambientSet_t *set = aSets->GetSet( name );
	if ( !set || stage < 0 || stage > (set->numSubWaves - 1) ) {
		return -1;
	}

	return set->subWaves[stage];
}
