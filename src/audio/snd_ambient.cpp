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

#include "client/client.h"
#include "snd_ambient.h"
#include "snd_local.h"
#include "snd_ambient_parse.h"

/*
THE READER IS NOT IN THIS FILE ANY MORE, and the reason is a defect rather than
tidiness - see the note at the top of snd_ambient_parse.h. What is left here is
the SINK: five things only an engine can do. Everything above them is in the
header and is driven by tests/amb_sets_test.cpp with no engine at all.
*/

static const int MAX_SET_VOLUME =	DF3_AMB_DEFAULT_VOLUME;

/* The header cannot include snd_ambient.h - sstring, vector, map and the
   engine's vector types come with it - so it carries its own copies of these
   two bounds and of the three set kinds. Held to the originals here, where both
   are visible, rather than by a comment. */
static_assert( DF3_AMB_MAX_WAVES == MAX_WAVES_PER_GROUP,
	"the parser's subwave array and the engine's are the same array" );
static_assert( DF3_AMB_SET_NAME == MAX_SET_NAME_LENGTH,
	"the parser's set name and the engine's are the same name" );
static_assert( (int)DF3_AMB_NUM_SETS == (int)NUM_AS_SETS
	&& (int)DF3_AMB_SET_GENERAL == (int)AS_SET_GENERAL
	&& (int)DF3_AMB_SET_LOCAL == (int)AS_SET_LOCAL
	&& (int)DF3_AMB_SET_BMODEL == (int)AS_SET_BMODEL,
	"the parser's set kinds and set_e are the same enumeration" );

//Current set and old set for crossfading
static int	currentSet	= -1;
static int oldSet		= -1;
static int64_t crossDelay	= DF3_USEC_PER_SEC;	//1 second

static int64_t currentSetTime = 0;
static int64_t oldSetTime = 0;

// Globals for debug purposes
static int		numSets	= 0;

// Main ambient sound group
static CSetGroup*	aSets = nullptr;



//NOTENOTE: Be sure to change the mirrored code in g_spawn.cpp, and cg_main.cpp
using namePrecache_m = std::map<sstring_t, unsigned char>;
static namePrecache_m	*pMap;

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
	ambientSet_t	*set = GetSet( name );

	if ( set )
	{
		// Reuse existing entry on duplicate name instead of leaking Z_Malloc memory.
		const int existingId = set->id;
		Com_Memset( set, 0, sizeof( ambientSet_t ) );
		set->id = existingId;
	}
	else
	{
		//Allocate the memory
		set = (ambientSet_t *) Z_Malloc( sizeof( ambientSet_t ), TAG_AMBIENTSET, qtrue);
		m_ambientSets->insert( m_ambientSets->end(), set );
		set->id = m_numSets++;
	}

	// ONE COPY OF THE DEFAULTS, and they were two. The reader keeps a keyword's
	// default when the keyword has no numbers after it, so the numbers it keeps
	// and the numbers written here have to be the same numbers - and the defect
	// that started all of this was a keyword writing 0..0 over the 10..25 that
	// had just been written here. They are named in snd_ambient_parse.h now and
	// both sides read them from there.
	Q_strncpyz(set->name,name,sizeof(set->name));
	set->loopedVolume = MAX_SET_VOLUME;
	set->masterVolume = MAX_SET_VOLUME;
	set->radius = DF3_AMB_DEFAULT_RADIUS;
	set->time_start = DF3_AMB_DEFAULT_TIME_START;
	set->time_end	= DF3_AMB_DEFAULT_TIME_END;

	set->volRange_start = DF3_AMB_DEFAULT_VOLUME;
	set->volRange_end	= DF3_AMB_DEFAULT_VOLUME;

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

	if ( name == nullptr )
		return nullptr;

	mi = m_setMap->find( name );

	if ( mi == m_setMap->end() )
		return nullptr;

	return (*mi).second;
}

ambientSet_t *CSetGroup::GetSet( int ID )
{
	if ( m_ambientSets->empty() )
		return nullptr;

	if ( ID < 0 )
		return nullptr;

	if ( ID >= m_numSets )
		return nullptr;

	return (*m_ambientSets)[ID];
}


/*
===============================================

File Parsing

===============================================
*/

// THE SINK: the five things the reader cannot do for itself.

static int AS_SinkRegisterSound( void *user, const char *name )
{
	(void)user;
	return S_RegisterSound( name );
}

static int AS_SinkPrecached( void *user, const char *setName )
{
	(void)user;
	return ( pMap->find( setName ) != pMap->end() ) ? 1 : 0;
}

static void AS_SinkAddSet( void *user, const df3AmbSet_t *parsed )
{
	CSetGroup		*sg = (CSetGroup *)user;
	ambientSet_t	*set = sg->AddSet( parsed->name );
	int				i;

	// A SET IS HANDED OVER WHEN IT IS FINISHED, not when its name is read. The
	// shipped reader called AddSet first and wrote into what it returned, which
	// cannot cross a sink without the sink knowing what an ambientSet_t is.
	// Sets are still added in file order and nothing between the name and the
	// end of the body looks at the group, so the order is the one it was.
	set->time_start		= parsed->time_start;
	set->time_end		= parsed->time_end;
	set->volRange_start	= parsed->volRange_start;
	set->volRange_end	= parsed->volRange_end;
	set->loopedWave		= parsed->loopedWave;
	set->radius			= parsed->radius;
	set->numSubWaves	= (unsigned char)parsed->numSubWaves;
	Q_strncpyz( set->reverbPreset, parsed->reverbPreset, sizeof( set->reverbPreset ) );

	for ( i = 0; i < parsed->numSubWaves; i++ )
		set->subWaves[i] = parsed->subWaves[i];
}

static void AS_SinkWarn( void *user, const char *text )
{
	(void)user;
	(void)text;
	#ifndef FINAL_BUILD
	Com_Printf( S_COLOR_YELLOW"WARNING: %s\n", text );
	#endif
}

static void AS_SinkDie( void *user, const char *text )
{
	(void)user;
	Com_Error( ERR_DROP, "%s\n", text );
}

/*
-------------------------
AS_ParseFile

Opens and parses a sound set file
-------------------------
*/

static qboolean AS_ParseFile( const char *filename, CSetGroup *sg )
{
	df3AmbSink_t	sink;
	char			*buffer = nullptr;
	int				size, setLines = 0;

	size = FS_ReadFile( filename, (void **) &buffer );

	if ( size <= 0 )
		return qfalse;

	sink.user			= sg;
	sink.registerSound	= AS_SinkRegisterSound;
	sink.isPrecached	= AS_SinkPrecached;
	sink.addSet			= AS_SinkAddSet;
	sink.warn			= AS_SinkWarn;
	sink.die			= AS_SinkDie;

	DF3_AmbParseFile( buffer, size, &sink, &setLines );

	// The old debug counter: how many set lines were FOUND, precached or not.
	// It counts a different thing from how many sets exist, and saying so out
	// loud because "no set was created" has two causes.
	numSets += setLines;

	FS_FreeFile( buffer );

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
	// With the sound off too: what the sets name is registered and looked up
	// by the game (S_Init says why), even if nothing will ever play. DET-04.
	AS_Init();

	// Clear prior map's sets before reparsing so map loads never leak duplicate allocations.
	aSets->Free();
	currentSet = -1;
	oldSet = -1;
	numSets = 0;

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
		aSets = nullptr;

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
	int64_t deltaTime;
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

static void AS_PlayLocalSet( vec3_t listenerOrigin, vec3_t origin, const ambientSet_t *set, int entID, int64_t *lastTime ) {
	//Make sure it's valid
	if ( !set ) {
		return;
	}

	vec3_t dir;
	VectorSubtract( origin, listenerOrigin, dir );
	float dist = VectorLength( dir );

	//Determine the volume based on distance (NOTE: This sits on top of what SpatializeOrigin does)
	float distScale;
	if ( set->radius < 0 ) {
		distScale = 1.0f;
	} else if ( set->radius == 0 ) {
		distScale = 0.0f;
	} else {
		distScale = ( dist < ( set->radius * 0.5f ) ) ? 1.0f : ( set->radius - dist ) / ( set->radius * 0.5f );
	}
	unsigned char volume = ( distScale > 1.0f || distScale < 0.0f ) ? 0 : (unsigned char) ( set->masterVolume * distScale );

	//Add the looping sound
	if ( set->loopedWave ) {
		S_AddAmbientLoopingSound( origin, volume, set->loopedWave );
	}

	// Cache scheduled next-fire timestamp in *lastTime instead of re-rolling Q_irand every frame (REF-01).
	const int64_t time = cl.serverTime;
	const int64_t maxDelayUs = DF3_MsToUs( static_cast<int64_t>( std::max( set->time_start, set->time_end ) ) * 1000LL );
	if ( *lastTime > 0 && time < *lastTime && ( *lastTime - time ) <= maxDelayUs ) {
		return;
	}

	const int64_t nextDelayUs = DF3_MsToUs( static_cast<int64_t>( Q_irand( set->time_start, set->time_end ) ) * 1000LL );
	const bool firstInit = ( *lastTime == 0 );
	*lastTime = time + std::max<int64_t>( nextDelayUs, 1000LL );
	if ( firstInit ) {
		return;
	}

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

static void AS_PlayAmbientSet( vec3_t origin, const ambientSet_t *set, int64_t *lastTime ) {
	//Make sure it's valid
	if ( !set ) {
		return;
	}

	//Add the looping sound
	if ( set->loopedWave ) {
		S_AddAmbientLoopingSound( origin, (unsigned char) set->masterVolume, set->loopedWave );
	}

	// Cache scheduled next-fire timestamp in *lastTime instead of re-rolling Q_irand every frame (REF-01).
	const int64_t time = cls.realtime;
	const int64_t maxDelayUs = static_cast<int64_t>( std::max( set->time_start, set->time_end ) ) * DF3_USEC_PER_SEC;
	if ( *lastTime > 0 && time < *lastTime && ( *lastTime - time ) <= maxDelayUs ) {
		return;
	}

	const int64_t nextDelayUs = static_cast<int64_t>( Q_irand( set->time_start, set->time_end ) ) * DF3_USEC_PER_SEC;
	const bool firstInit = ( *lastTime == 0 );
	*lastTime = time + std::max<int64_t>( nextDelayUs, 1000LL );
	if ( firstInit ) {
		return;
	}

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

int64_t S_AddLocalSet( const char *name, vec3_t listenerOrigin, vec3_t origin, int entID, int64_t time ) {
	if ( !aSets ) {
		return cl.serverTime;
	}

	const ambientSet_t *set = aSets->GetSet( name );
	if ( !set ) {
		return cl.serverTime;
	}

	int64_t currentTime = time;
	AS_PlayLocalSet( listenerOrigin, origin, set, entID, &currentTime );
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

const char *AS_GetActiveReverbZone( const char **outExplicitPreset )
{
	if ( outExplicitPreset )
		*outExplicitPreset = nullptr;
	if ( !aSets )
		return nullptr;

	const ambientSet_t *current = aSets->GetSet( currentSet );
	if ( !current )
		return nullptr;

	if ( outExplicitPreset && current->reverbPreset[0] )
		*outExplicitPreset = current->reverbPreset;
	return current->name;
}
