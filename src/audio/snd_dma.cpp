/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026, DF3 Engine contributors

This file is part of the OpenJK / DF3 Engine source code.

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

// snd_dma.cpp -- OpenAL 3D positional audio front-end, sound cache, loops,
// deterministic voice lip-sync hooks (DET-03/04), and music streaming (SND-12).

#include "../server/exe_headers.h"

#include "platform/openal/al_sound.h"
#include "snd_ambient.h"
#include "snd_local.h"
#include "snd_codec.h"
#include "snd_dsp.h"
#include "snd_music.h"
#include "snd_music_path.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

static void S_Play_f( void );
static void S_SoundList_f( void );
static void S_Music_f( void );
static void S_StopMusic_f( void );
static void S_SetDynamicMusic_f( void );
static void S_ListOutputDevices_f( void );

void S_StopAllSounds( void );
sfx_t *S_FindName( const char *name );
static int SND_FreeSFXMem( sfx_t *sfx );

extern qboolean Sys_LowPhysicalMemory();

// =======================================================================
// Legacy dynamic/background music state (replaced by dfmusic in SND-13;
// feeds OpenAL through the same pure PCM callback hook dfmusic will use).
// =======================================================================

typedef struct MusicInfo_s
{
	qboolean		bIsMP3;
	soundStream_t	streamState_Bgrnd;
	char			sTrackName[MAX_QPATH];

	// Memory-resident compressed file for dynamic music seeking/cloning.
	byte			*pLoadedData;
	char			sLoadedDataName[MAX_QPATH];
	int				iLoadedDataLen;

	// Dynamic crossfade fields.
	int				iXFadeVolumeSeekTime;
	int				iXFadeVolumeSeekTo;
	int				iXFadeVolume;
	qboolean		bActive;
	qboolean		bExists;

	qboolean		bTrackSwitchPending;
	MusicState_e	eTS_NewState;
	float			fTS_NewTime;

	// Generic streaming state.
	int				iDebugReads;
	int				iStreamCursor;		// decoded frame cursor for S_CodecStreamRead
	fileHandle_t	s_backgroundFile;	// valid handle, or -1 for in-memory compressed
	wavinfo_t		s_backgroundInfo;
	int				s_backgroundSamples;

	void Rewind()
	{
		S_CodecStreamRewind( &streamState_Bgrnd );
		iStreamCursor       = 0;
		s_backgroundSamples = s_backgroundInfo.samples;
	}

	void SeekTo( float fTime )
	{
		if ( !S_CodecStreamSeekSeconds( &streamState_Bgrnd, fTime ) )
		{
			Com_Printf( S_COLOR_YELLOW "Music \"%s\": cannot seek to %.1f s, playing from the start\n",
				sTrackName, fTime );
		}
		iStreamCursor       = 0;
		s_backgroundSamples = s_backgroundInfo.samples;
	}

	MusicInfo_s &operator=( const MusicInfo_s & ) = delete;
} MusicInfo_t;

static void S_SetDynamicMusicState( MusicState_e musicState );

#define fDYNAMIC_XFADE_SECONDS (1.0f)

static MusicInfo_t	tMusic_Info[eBGRNDTRACK_NUMBEROF] = {};
static qboolean		bMusic_IsDynamic                  = qfalse;
static MusicState_e	eMusic_StateActual                = eBGRNDTRACK_EXPLORE;
static MusicState_e	eMusic_StateRequest               = eBGRNDTRACK_EXPLORE;
static char			sMusic_BackgroundLoop[MAX_QPATH]  = { 0 };
static char			sInfoOnly_CurrentDynamicMusicSet[64];
static char			gsIntroMusic[MAX_QPATH]           = { 0 };
static char			gsLoopMusic[MAX_QPATH]            = { 0 };
static qboolean		s_musicNeedsRestartLoop           = qfalse;
static int			s_musicCallbackRate               = 0;

// =======================================================================
// Internal sound state
// =======================================================================

// Matches Raven's linear attenuation distances (full up to ref, zero at max).
#define SOUND_FULLVOLUME	256.0f
#define SOUND_ATTENUATE		0.0008f
#define VOICE_ATTENUATE		0.004f

static const float	SOUND_FMAXVOL = 0.75f;
static const int	SOUND_MAXVOL  = 255;

int			s_soundStarted = 0;
qboolean	s_soundMuted   = qfalse;

int			listener_number = 0;
vec3_t		listener_origin;
vec3_t		listener_axis[3];

#define MAX_SFX 10000
sfx_t		s_knownSfx[MAX_SFX];
int			s_numSfx = 0;

#define LOOP_HASH 128
static sfx_t *sfxHash[LOOP_HASH];

cvar_t *s_alDevice          = NULL;
cvar_t *s_allowDynamicMusic = NULL;
cvar_t *s_debugdynamic      = NULL;
cvar_t *s_initsound         = NULL;
cvar_t *s_nosound           = NULL;
cvar_t *s_khz               = NULL;
cvar_t *s_language          = NULL;
cvar_t *s_lip_threshold_1   = NULL;
cvar_t *s_lip_threshold_2   = NULL;
cvar_t *s_lip_threshold_3   = NULL;
cvar_t *s_lip_threshold_4   = NULL;
cvar_t *s_lipSyncRate       = NULL;
cvar_t *s_musicVolume       = NULL;
cvar_t *s_reverb            = NULL;
cvar_t *s_reverbGain        = NULL;
cvar_t *s_reverbPreset      = NULL;
cvar_t *s_show              = NULL;
cvar_t *s_volume            = NULL;
cvar_t *s_volumeVoice       = NULL;
cvar_t *s_soundpoolmegs     = NULL;

typedef struct
{
	unsigned char	volume;
	vec3_t			origin;
	sfx_t			*sfx;
	int				entnum;
	soundChannel_t	entchan;
	qboolean		isAmbient;
} loopSound_t;

#define MAX_LOOP_SOUNDS 64
static int			numLoopSounds = 0;
static loopSound_t	loopSounds[MAX_LOOP_SOUNDS];

// Per-pool-slot unscaled master volume (0..1) so live s_volume / s_volumeVoice
// adjustments update playing sources cleanly on S_Update().
static constexpr int kMaxTrackedSlots = 256;
static float		s_slotMasterScale[kMaxTrackedSlots];

static int64_t		s_alTotalBufferBytes = 0;
static int64_t		s_lastUpdateUs       = 0;

vec3_t		s_entityPosition[MAX_GENTITIES];

// Deterministic voice timing & lip-sync latches (DET-03 / DET-04).
// Always driven by the game clock and file metadata, never the audio device.
int					s_entityVoiceStartMs[MAX_GENTITIES];
static sfxHandle_t	s_entityVoiceSfx[MAX_GENTITIES];

// =======================================================================
// Helpers
// =======================================================================

static void S_AlLogSink( int level, const char *msg )
{
	if ( level >= 2 )
		Com_Printf( S_COLOR_RED "%s", msg );
	else if ( level == 1 )
		Com_Printf( S_COLOR_YELLOW "%s", msg );
	else
		Com_Printf( "%s", msg );
}

static int S_ExpandKHzToHz( int khz )
{
	switch ( khz )
	{
		case 48: return 48000;
		case 44: return 44100;
		case 22: return 22050;
		case 11: return 11025;
		default: return 48000;
	}
}

static inline float S_ClampVol( const cvar_t *cv )
{
	if ( !cv )
		return 1.0f;
	const float v = cv->value;
	if ( v < 0.0f ) return 0.0f;
	if ( v > 1.0f ) return 1.0f;
	return v;
}

static inline bool S_IsVoiceChannel( int chan )
{
	return chan == CHAN_VOICE || chan == CHAN_VOICE_ATTEN || chan == CHAN_VOICE_GLOBAL;
}

static inline bool S_IsLocalNonDiegeticChannel( int chan )
{
	return chan == CHAN_VOICE_GLOBAL || chan == CHAN_ANNOUNCER
		|| chan == CHAN_LOCAL || chan == CHAN_LOCAL_SOUND;
}

static bool S_CheckChannelStomp( int chan1, int chan2 )
{
	if ( chan1 == chan2 )
		return true;
	if ( S_IsVoiceChannel( chan1 ) && S_IsVoiceChannel( chan2 ) )
		return true;
	return false;
}

static void S_ChannelAttenuation( soundChannel_t chan, float *outRefDist, float *outMaxDist )
{
	float refDist  = SOUND_FULLVOLUME;
	float distMult = SOUND_ATTENUATE;

	if ( chan == CHAN_VOICE )
	{
		refDist = SOUND_FULLVOLUME * 3.0f;
	}
	else if ( chan == CHAN_LESS_ATTEN )
	{
		refDist = SOUND_FULLVOLUME * 5.0f;
	}
	else if ( chan == CHAN_VOICE_ATTEN )
	{
		refDist  = SOUND_FULLVOLUME * 1.35f;
		distMult = VOICE_ATTENUATE;
	}
	*outRefDist = refDist;
	*outMaxDist = refDist + ( 1.0f / distMult );
}

// =======================================================================
// Info / Console commands
// =======================================================================

static void DynamicMusicInfoPrint( void )
{
	if ( bMusic_IsDynamic )
	{
		const char *psRequestMusicState = Music_BaseStateToString( eMusic_StateRequest );
		const char *psActualMusicState  = Music_BaseStateToString( eMusic_StateActual, qtrue );
		if ( !psRequestMusicState ) psRequestMusicState = "<unknown>";
		if ( !psActualMusicState )  psActualMusicState  = "<unknown>";
		Com_Printf( "( Dynamic music ON, request state: '%s'(%d), actual: '%s' (%d) )\n",
			psRequestMusicState, eMusic_StateRequest, psActualMusicState, eMusic_StateActual );
	}
	else
	{
		Com_Printf( "( Dynamic music OFF )\n" );
	}
}

void S_SoundInfo_f( void )
{
	Com_Printf( "----- Sound Info -----\n" );

	if ( !s_soundStarted )
	{
		Com_Printf( "sound system not started\n" );
	}
	else
	{
		const df3::al::DeviceInfo info  = df3::al::GetDeviceInfo();
		const df3::al::Stats      stats = df3::al::GetStats();
		Com_Printf( "OpenAL device: \"%s\" (%s %s)\n",
			info.deviceName.c_str(), info.renderer.c_str(), info.version.c_str() );
		Com_Printf( "%5d Hz output rate\n", info.sampleRateHz );
		Com_Printf( "%5d / %d 3D sources active (%d played, %d evicted, %d errors)\n",
			stats.poolActive, stats.poolCapacity, stats.totalPlayed, stats.totalEvicted, stats.alErrors );
		Com_Printf( "EFX reverb: %s (preset \"%s\", s_reverb %d, gain %.2f)\n",
			info.efxAvailable ? "enabled" : "unavailable (dry fallback)",
			df3::al::ReverbPresetName( df3::al::GetReverbPreset() ),
			s_reverb ? s_reverb->integer : 0,
			S_ClampVol( s_reverbGain ) );

		if ( bMusic_IsDynamic )
		{
			DynamicMusicInfoPrint();
			Com_Printf( "( Dynamic music set name: \"%s\" )\n", sInfoOnly_CurrentDynamicMusicSet );
		}
		else
		{
			if ( !s_allowDynamicMusic->integer )
				Com_Printf( "( Dynamic music inhibited (s_allowDynamicMusic == 0) )\n" );
			if ( tMusic_Info[eBGRNDTRACK_NONDYNAMIC].s_backgroundFile )
				Com_Printf( "Background file: %s\n", sMusic_BackgroundLoop );
			else
				Com_Printf( "No background file.\n" );
		}
	}
	S_DisplayFreeMemory();
	Com_Printf( "----------------------\n" );
}

static void S_ListOutputDevices_f( void )
{
	const std::vector<std::string> devices = df3::al::ListOutputDevices();
	for ( int i = 0; i < (int)devices.size(); i++ )
		Com_Printf( "  %2d: %s\n", i, devices[i].c_str() );
	Com_Printf( "%d OpenAL output device(s); s_alDevice \"%s\"\n",
		(int)devices.size(), s_alDevice ? s_alDevice->string : "" );
}

// =======================================================================
// Initialization and Shutdown
// =======================================================================

void S_Init( void )
{
	Com_Printf( "\n------- sound initialization -------\n" );

	s_alDevice          = Cvar_Get( "s_alDevice",          "",        CVAR_ARCHIVE_ND | CVAR_LATCH,
		"OpenAL output device by name, empty for the system default; s_alDevices lists them" );
	s_allowDynamicMusic = Cvar_Get( "s_allowDynamicMusic", "1",       CVAR_ARCHIVE_ND,
		"0 plays the plain streamed explore track instead of the dynamic music set" );
	s_debugdynamic      = Cvar_Get( "s_debugdynamic",      "0",       0,
		"print what the dynamic music is doing as it changes state" );
	s_initsound         = Cvar_Get( "s_initsound",         "1",       CVAR_ARCHIVE | CVAR_LATCH,
		"0 skips all sound init: no OpenAL device, no sound commands" );
	s_nosound           = Cvar_Get( "s_nosound",           "0",       0,
		"mute one-shot audio playback while keeping deterministic voice timings" );
	s_khz               = Cvar_Get( "s_khz",               "48",      CVAR_ARCHIVE | CVAR_LATCH,
		"requested output rate in kHz: 11, 22, 44 or 48, any other value falls back to 48" );
	s_language          = Cvar_Get( "s_language",          "english", CVAR_ARCHIVE | CVAR_NORESTART );
	s_lip_threshold_1   = Cvar_Get( "s_threshold1",        "0.3",     0,
		"lip sync silence cut, times the sound peak: below it the mouth counts as shut" );
	s_lip_threshold_2   = Cvar_Get( "s_threshold2",        "4",       0,
		"lip sync cut between mouth levels 1 and 2, times the sound peak volume" );
	s_lip_threshold_3   = Cvar_Get( "s_threshold3",        "6",       0,
		"lip sync cut between mouth levels 2 and 3, times the sound peak volume" );
	s_lip_threshold_4   = Cvar_Get( "s_threshold4",        "8",       0,
		"lip sync cut between mouth levels 3 and 4, times the sound peak volume" );
	s_lipSyncRate       = Cvar_Get( "s_lipSyncRate",       "50",      CVAR_ARCHIVE_ND,
		"interval in ms between mouth-amplitude samples for lip sync" );
	s_musicVolume       = Cvar_Get( "s_musicvolume",       "0.25",    CVAR_ARCHIVE,
		"background music stream volume, 0 to 1, also the target for fades" );
	s_reverb            = Cvar_Get( "s_reverb",            "1",       CVAR_ARCHIVE,
		"enable ALC_EXT_EFX zone reverberation (0 forces dry sound)" );
	s_reverbGain        = Cvar_Get( "s_reverbGain",        "0.7",     CVAR_ARCHIVE,
		"EFX reverb wet mix scale, 0 to 1" );
	s_reverbPreset      = Cvar_Get( "s_reverbPreset",      "",        0,
		"override EFX reverb preset by name (none/room/corridor/hall/hangar/cave/sewer/canyon/forest/outdoor/underwater/metal), empty for zone auto" );
	s_show              = Cvar_Get( "s_show",              "0",       CVAR_CHEAT,
		"print every sound as it starts playing" );
	s_volume            = Cvar_Get( "s_volume",            "0.5",     CVAR_ARCHIVE,
		"master volume for sound effects and cinematic audio, 0 to 1" );
	s_volumeVoice       = Cvar_Get( "s_volumeVoice",       "1.0",     CVAR_ARCHIVE,
		"volume for the voice channels (dialogue), 0 to 1, separate from s_volume" );

	if ( !s_initsound->integer )
	{
		s_soundStarted = 0;
		Com_Printf( "not initializing.\n" );
		Com_Printf( "------------------------------------\n" );
		// Ambient sets still initialize with s_initsound 0 so entity loopSound
		// handles stay identical in saves/replays (DET-04).
		AS_Init();
		return;
	}

	Cmd_AddCommand( "play", S_Play_f );
	Cmd_AddCommand( "music", S_Music_f );
	Cmd_AddCommand( "stopmusic", S_StopMusic_f );
	Cmd_AddCommand( "soundlist", S_SoundList_f );
	Cmd_AddCommand( "soundinfo", S_SoundInfo_f );
	Cmd_AddCommand( "soundstop", S_StopAllSounds );
	Cmd_AddCommand( "s_dynamic", S_SetDynamicMusic_f );
	Cmd_AddCommand( "s_alDevices", S_ListOutputDevices_f );

	df3::al::InitConfig cfg;
	cfg.deviceName     = s_alDevice->string;
	cfg.sampleRateHz   = S_ExpandKHzToHz( s_khz->integer );
	cfg.maxPoolSources = 64;
	cfg.logFn          = S_AlLogSink;

	df3::al::DeviceInfo info;
	if ( df3::al::Init( cfg, &info ) )
	{
		// Bench checks for this exact prefix after OpenAL is live.
		Com_Printf( "OpenAL device is \"%s\".\n", info.deviceName.c_str() );
		Com_Printf( "  %s %s, %d Hz, %d 3D sources%s, %s\n",
			info.renderer.c_str(), info.version.c_str(), info.sampleRateHz,
			info.poolSources, info.directChannels ? ", direct channels" : "",
			info.efxAvailable ? "EFX reverb" : "EFX dry fallback" );

		s_soundStarted = 1;
		s_soundMuted   = qtrue;
		s_lastUpdateUs = Sys_Microseconds();
		memset( s_slotMasterScale, 0, sizeof( s_slotMasterScale ) );
		S_StopAllSounds();
	}

	AS_Init();
}

#ifdef _DEBUG
static void S_DefaultSound( sfx_t *sfx );
#endif

void S_ReloadAllUsedSounds( void )
{
	if ( s_soundStarted && !s_soundMuted )
	{
#ifdef _DEBUG
		if ( s_numSfx > 0 && !s_knownSfx[0].alBuffer && s_knownSfx[0].bDefaultSound )
			S_DefaultSound( &s_knownSfx[0] );
#endif
		for ( int i = 1; i < s_numSfx; i++ )
		{
			sfx_t *sfx = &s_knownSfx[i];
			if ( !sfx->bInMemory && !sfx->bDefaultSound && sfx->iLastLevelUsedOn == re.RegisterMedia_GetLevel() )
				S_memoryLoad( sfx );
		}
	}
}

void S_Shutdown( void )
{
	if ( !s_soundStarted )
	{
		// Even with s_initsound 0, S_VoiceEnvelope may allocate pVoiceEnvelope on
		// any registered sfx, and AS_Init() always runs (FND-125).
		for ( int i = 0; i < s_numSfx; i++ )
			SND_FreeSFXMem( &s_knownSfx[i] );
		AS_Free();
		return;
	}

	S_StopAllSounds();
	S_FreeAllSFXMem();
	if ( s_numSfx > 0 )
		SND_FreeSFXMem( &s_knownSfx[0] );
	S_UnCacheDynamicMusic();

	const df3::al::Stats st = df3::al::GetStats();
	Com_Printf( "Closing OpenAL device...\n" );
	Com_Printf( "OpenAL: pool %d source(s), %d played, %d evicted, %d update(s), %d music refill(s), %d error(s)\n",
		st.poolCapacity, st.totalPlayed, st.totalEvicted, st.updateTicks, st.musicRefills, st.alErrors );
	df3::al::Shutdown();
	Com_Printf( "OpenAL device shut down.\n" );

	s_soundStarted       = 0;
	s_alTotalBufferBytes = 0;

	Cmd_RemoveCommand( "play" );
	Cmd_RemoveCommand( "music" );
	Cmd_RemoveCommand( "stopmusic" );
	Cmd_RemoveCommand( "stopsound" );
	Cmd_RemoveCommand( "soundlist" );
	Cmd_RemoveCommand( "soundinfo" );
	Cmd_RemoveCommand( "soundstop" );
	Cmd_RemoveCommand( "s_dynamic" );
	Cmd_RemoveCommand( "s_alDevices" );
	AS_Free();
}

void S_ResetCache( void )
{
	extern void Music_Free( void );
	if ( s_soundStarted )
	{
		S_StopAllSounds();
		S_FreeAllSFXMem();
	}
	for ( int i = 0; i < s_numSfx; i++ )
		SND_FreeSFXMem( &s_knownSfx[i] );

	s_numSfx             = 0;
	s_alTotalBufferBytes = 0;
	memset( s_knownSfx, 0, sizeof( s_knownSfx ) );
	memset( sfxHash, 0, sizeof( sfxHash ) );
	S_UnCacheDynamicMusic();
	Music_Free();
	AS_Free();
}

// =======================================================================
// Sound registration
// =======================================================================

static long S_HashSFXName( const char *name )
{
	int  i    = 0;
	long hash = 0;
	while ( name[i] != '\0' )
	{
		char letter = (char)tolower( (unsigned char)name[i] );
		if ( letter == '.' ) break;
		if ( letter == '\\' ) letter = '/';
		hash += (long)( letter ) * ( i + 119 );
		i++;
	}
	return hash & ( LOOP_HASH - 1 );
}

sfx_t *S_FindName( const char *name )
{
	if ( !name )
		Com_Error( ERR_FATAL, "S_FindName: NULL" );
	if ( !name[0] )
		Com_Error( ERR_FATAL, "S_FindName: empty name" );
	if ( strlen( name ) >= MAX_QPATH )
		Com_Error( ERR_FATAL, "Sound name too long: %s", name );

	char sSoundNameNoExt[MAX_QPATH];
	COM_StripExtension( name, sSoundNameNoExt, sizeof( sSoundNameNoExt ) );

	const long hash = S_HashSFXName( sSoundNameNoExt );
	for ( sfx_t *sfx = sfxHash[hash]; sfx; sfx = sfx->next )
	{
		if ( !Q_stricmp( sfx->sSoundName, sSoundNameNoExt ) )
			return sfx;
	}

	int i = s_numSfx;
	if ( s_numSfx == MAX_SFX )
	{
		for ( i = 0; i < s_numSfx; i++ )
		{
			if ( s_knownSfx[i].bDefaultSound )
				break;
		}
		if ( i == s_numSfx )
			Com_Error( ERR_FATAL, "S_FindName: out of sfx_t" );
	}
	else
	{
		s_numSfx++;
	}

	sfx_t *sfx = &s_knownSfx[i];
	memset( sfx, 0, sizeof( *sfx ) );
	Q_strncpyz( sfx->sSoundName, sSoundNameNoExt, sizeof( sfx->sSoundName ) );
	Q_strlwr( sfx->sSoundName );

	sfx->next     = sfxHash[hash];
	sfxHash[hash] = sfx;
	return sfx;
}

#ifdef _DEBUG
static void S_DefaultSound( sfx_t *sfx )
{
	sfx->bDefaultSound         = true;
	sfx->bInMemory             = true;
	sfx->iSoundLengthInSamples = 512;
	sfx->iSampleRate           = 22050;
	if ( df3::al::IsInitialized() && !sfx->alBuffer )
	{
		int16_t pcm[512];
		for ( int i = 0; i < 512; i++ )
			pcm[i] = (int16_t)i;
		sfx->alBuffer       = df3::al::CreateBufferMono16( pcm, 512, 22050 );
		sfx->iAlBufferBytes = sfx->alBuffer ? (int)sizeof( pcm ) : 0;
		if ( sfx->iAlBufferBytes )
			SND_AccountAlBuffer( sfx->iAlBufferBytes, sfx );
	}
}
#endif

void S_DisableSounds( void )
{
	S_StopAllSounds();
	s_soundMuted = qtrue;
}

void S_BeginRegistration( void )
{
	s_soundMuted = qfalse;

	if ( s_numSfx == 0 )
	{
		SND_setup();
		s_numSfx = 0;
		memset( s_knownSfx, 0, sizeof( s_knownSfx ) );
		memset( sfxHash, 0, sizeof( sfxHash ) );

#ifdef _DEBUG
		sfx_t *sfx = S_FindName( "***DEFAULT***" );
		S_DefaultSound( sfx );
#else
		S_RegisterSound( "sound/null.wav" );
#endif
	}
}

sfxHandle_t S_RegisterSound( const char *name )
{
	if ( !s_soundStarted )
	{
		// Keep handle assignment and existence probing identical to sound-on (DET-04).
		if ( !name || !name[0] || strlen( name ) >= MAX_QPATH )
			return 0;
		sfx_t *sfx = S_FindName( name );
		if ( !sfx->bProbed )
		{
			sfx->bProbed = true;
			if ( !S_SoundFileFound( sfx ) )
				sfx->bDefaultSound = true;
		}
		return sfx->bDefaultSound ? 0 : (sfxHandle_t)( sfx - s_knownSfx );
	}

	if ( !name || !name[0] || strlen( name ) >= MAX_QPATH )
	{
		if ( name && strlen( name ) >= MAX_QPATH )
			Com_Printf( S_COLOR_RED "Sound name exceeds MAX_QPATH - %s\n", name );
		return 0;
	}

	sfx_t *sfx = S_FindName( name );
	SND_TouchSFX( sfx );

	if ( sfx->bDefaultSound )
		return 0;

	if ( sfx->alBuffer )
		return (sfxHandle_t)( sfx - s_knownSfx );

	sfx->bInMemory = false;
	S_memoryLoad( sfx );

	if ( sfx->bDefaultSound )
	{
#ifndef FINAL_BUILD
		Com_DPrintf( S_COLOR_YELLOW "WARNING: could not find %s - using default\n", sfx->sSoundName );
#endif
		return 0;
	}

	return (sfxHandle_t)( sfx - s_knownSfx );
}

void S_memoryLoad( sfx_t *sfx )
{
	if ( !S_LoadSound( sfx ) )
		sfx->bDefaultSound = true;
	sfx->bInMemory = true;
}

// =======================================================================
// Deterministic voice timing & lip-sync (DET-03 / DET-04)
// =======================================================================

static void S_LatchVoice( int entityNum, soundChannel_t entchannel, sfxHandle_t sfxHandle )
{
	if ( S_IsVoiceChannel( entchannel ) && entityNum >= 0 && entityNum < MAX_GENTITIES )
	{
		const int ms = ( sfxHandle > 0 && sfxHandle < s_numSfx )
			? S_VoiceLengthMs( &s_knownSfx[sfxHandle] ) : 0;
		s_entityVoiceStartMs[entityNum] = ms > 0 ? ms : 1;
		s_entityVoiceSfx[entityNum]     = sfxHandle;
	}
}

int S_VoiceRung( int entityNum, int msLeft )
{
	if ( msLeft <= 0 || entityNum < 0 || entityNum >= MAX_GENTITIES )
		return 0;
	const sfxHandle_t h = s_entityVoiceSfx[entityNum];
	if ( h <= 0 || h >= s_numSfx )
		return 1;
	sfx_t *sfx = &s_knownSfx[h];
	const int len = S_VoiceLengthMs( sfx );
	if ( len <= 0 || !S_VoiceEnvelope( sfx ) )
		return 1;
	const int elapsed = len - msLeft;
	if ( elapsed < 0 )
		return 1;
	const int bin = elapsed / VOICE_ENVELOPE_MS;
	if ( bin >= sfx->iVoiceEnvelopeBins )
		return -1;

	const float total = (float)sfx->pVoiceEnvelope[bin];
	const float range = sfx->fVoiceVolRange;
	const float t1    = s_lip_threshold_1 ? s_lip_threshold_1->value : 0.3f;
	const float t2    = s_lip_threshold_2 ? s_lip_threshold_2->value : 4.0f;
	const float t3    = s_lip_threshold_3 ? s_lip_threshold_3->value : 6.0f;
	const float t4    = s_lip_threshold_4 ? s_lip_threshold_4->value : 8.0f;
	if ( total < range * t1 ) return -1;
	if ( total < range * t2 ) return 1;
	if ( total < range * t3 ) return 2;
	if ( total < range * t4 ) return 3;
	return 4;
}

// =======================================================================
// One-shot & ambient sound playback (3D OpenAL source pool)
// =======================================================================

static void S_StartOneShot( const vec3_t origin, int entityNum, soundChannel_t entchannel,
	int masterVol, sfxHandle_t sfxHandle )
{
	sfx_t *sfx = &s_knownSfx[sfxHandle];
	if ( !sfx->alBuffer )
		return;

	const bool isVoice    = S_IsVoiceChannel( entchannel );
	const bool isListener = ( !origin && entityNum == listener_number );
	const bool isLocalUI  = S_IsLocalNonDiegeticChannel( entchannel );
	const bool relative   = isLocalUI || isListener;

	float refDist = SOUND_FULLVOLUME, maxDist = SOUND_FULLVOLUME + ( 1.0f / SOUND_ATTENUATE );
	S_ChannelAttenuation( entchannel, &refDist, &maxDist );

	df3::al::PlayParams p;
	p.buffer        = sfx->alBuffer;
	p.entityNum     = entityNum;
	p.channel       = (int)entchannel;
	p.refDist       = refDist;
	p.maxDist       = maxDist;
	p.relative      = relative;
	p.looping       = false;
	p.isVoice       = isVoice;
	p.isListener    = isListener;
	p.fixedOrigin   = ( origin != NULL );
	p.isAmbientLoop = false;
	p.sendReverb    = !isLocalUI;
	p.tag           = (uint32_t)sfxHandle;

	if ( !relative )
	{
		const float *srcPos = origin ? origin : s_entityPosition[entityNum];
		p.pos[0] = srcPos[0];
		p.pos[1] = srcPos[1];
		p.pos[2] = srcPos[2];

		// Skip non-voice sounds already beyond maxDist so distant events don't thrash the pool.
		if ( !isVoice )
		{
			const float dx = p.pos[0] - listener_origin[0];
			const float dy = p.pos[1] - listener_origin[1];
			const float dz = p.pos[2] - listener_origin[2];
			if ( dx * dx + dy * dy + dz * dz >= maxDist * maxDist )
				return;
		}
	}

	const float masterScale = (float)masterVol / 255.0f;
	const float busVol      = isVoice ? S_ClampVol( s_volumeVoice ) : S_ClampVol( s_volume );
	p.gain = masterScale * busVol;

	df3::al::StompPredicate stomp =
		( entchannel == CHAN_AUTO || entchannel == CHAN_LESS_ATTEN ) ? nullptr : S_CheckChannelStomp;

	const int slot = df3::al::PlaySource( p, stomp );
	if ( slot >= 0 && slot < kMaxTrackedSlots )
		s_slotMasterScale[slot] = masterScale;
}

void S_StartAmbientSound( const vec3_t origin, int entityNum, unsigned char volume, sfxHandle_t sfxHandle )
{
	if ( !s_soundStarted || s_soundMuted )
		return;
	if ( !origin && ( entityNum < 0 || entityNum >= MAX_GENTITIES ) )
		Com_Error( ERR_DROP, "S_StartAmbientSound: bad entitynum %i", entityNum );
	if ( sfxHandle < 0 || sfxHandle >= s_numSfx )
		Com_Error( ERR_DROP, "S_StartAmbientSound: handle %i out of range", sfxHandle );

	sfx_t *sfx = &s_knownSfx[sfxHandle];
	if ( !sfx->bInMemory )
		S_memoryLoad( sfx );
	SND_TouchSFX( sfx );

	if ( s_show->integer == 1 )
		Com_Printf( "%s on (%d) Ambient\n", sfx->sSoundName, entityNum );

	if ( volume == 0 )
		return;

	S_StartOneShot( origin, entityNum, CHAN_AMBIENT, (int)volume, sfxHandle );
}

void S_StartSound( const vec3_t origin, int entityNum, soundChannel_t entchannel, sfxHandle_t sfxHandle )
{
	if ( !s_soundStarted )
	{
		S_LatchVoice( entityNum, entchannel, sfxHandle );
		return;
	}
	if ( !origin && ( entityNum < 0 || entityNum >= MAX_GENTITIES ) )
		Com_Error( ERR_DROP, "S_StartSound: bad entitynum %i", entityNum );
	if ( sfxHandle < 0 || sfxHandle >= s_numSfx )
		Com_Error( ERR_DROP, "S_StartSound: handle %i out of range", sfxHandle );

	sfx_t *sfx = &s_knownSfx[sfxHandle];
	if ( !sfx->bInMemory )
		S_memoryLoad( sfx );
	SND_TouchSFX( sfx );

	if ( s_show->integer == 1 )
		Com_Printf( "%s for ent %d, chan=%d\n", sfx->sSoundName, entityNum, entchannel );

	// Always latch deterministic voice timing before mute or channel checks (DET-03).
	S_LatchVoice( entityNum, entchannel, sfxHandle );

	if ( s_soundMuted || ( s_nosound && s_nosound->integer ) )
		return;

	int masterVol = SOUND_MAXVOL;
	if ( entchannel < CHAN_AMBIENT && entityNum == listener_number )
		masterVol = (int)( SOUND_MAXVOL * SOUND_FMAXVOL );

	S_StartOneShot( origin, entityNum, entchannel, masterVol, sfxHandle );
}

void S_StartLocalSound( sfxHandle_t sfxHandle, int channelNum )
{
	if ( !s_soundStarted || s_soundMuted )
		return;
	if ( sfxHandle < 0 || sfxHandle >= s_numSfx )
		Com_Error( ERR_DROP, "S_StartLocalSound: handle %i out of range", sfxHandle );
	S_StartSound( NULL, listener_number, (soundChannel_t)channelNum, sfxHandle );
}

void S_StartLocalLoopingSound( sfxHandle_t sfxHandle )
{
	vec3_t nullVec = { 0, 0, 0 };
	if ( !s_soundStarted || s_soundMuted )
		return;
	if ( sfxHandle < 0 || sfxHandle >= s_numSfx )
		Com_Error( ERR_DROP, "S_StartLocalLoopingSound: handle %i out of range", sfxHandle );
	S_AddLoopingSound( listener_number, nullVec, nullVec, sfxHandle );
}

float S_GetSampleLengthInMilliSeconds( sfxHandle_t sfxHandle )
{
	if ( sfxHandle <= 0 || sfxHandle >= s_numSfx )
		return 0.0f;

	sfx_t *sfx = &s_knownSfx[sfxHandle];
	if ( s_soundStarted && sfx->iSampleRate > 0 && sfx->iSoundLengthInSamples > 0 )
		return ( (float)sfx->iSoundLengthInSamples * 1000.0f ) / (float)sfx->iSampleRate;

	// When sound is off (s_initsound 0) or the sample has not been decoded into
	// OpenAL yet, probe the header duration deterministically (DET-03 / UI-08).
	return (float)S_VoiceLengthMs( sfx );
}

// No-op: OpenAL discrete sources and streaming queues do not stutter on disk I/O
// (kept for files.cpp / cl_main.cpp / qcommon.h callers).
void S_ClearSoundBuffer( void )
{
}

void S_CIN_StopSound( sfxHandle_t sfxHandle )
{
	if ( sfxHandle < 0 || sfxHandle >= s_numSfx )
		Com_Error( ERR_DROP, "S_CIN_StopSound: handle %i out of range", sfxHandle );

	df3::al::StopSourcesWithTag( (uint32_t)sfxHandle );
	SND_FreeSFXMem( &s_knownSfx[sfxHandle] );
}

void S_StopSounds( void )
{
	if ( !s_soundStarted )
		return;

	S_ClearLoopingSounds();
	df3::al::StopAllPoolSources();
	df3::al::ResetRawStream();
	df3::al::SetReverbPreset( df3::al::ReverbPreset::None, 0.0f, 0.0f );
	memset( s_slotMasterScale, 0, sizeof( s_slotMasterScale ) );
	memset( s_entityVoiceStartMs, 0, sizeof( s_entityVoiceStartMs ) );
	memset( s_entityVoiceSfx, 0, sizeof( s_entityVoiceSfx ) );
}

void S_StopAllSounds( void )
{
	if ( !s_soundStarted )
		return;
	S_StopBackgroundTrack();
	S_StopSounds();
}

// =======================================================================
// Continuous looping sounds (persistent OpenAL loop sources reconciled
// per frame in S_Respatialize so hums never restart at frame 0)
// =======================================================================

void S_ClearLoopingSounds( void )
{
	numLoopSounds = 0;
}

static qboolean S_LoopSoundIsSilent( sfx_t *sfx )
{
	if ( sfx->iSoundLengthInSamples > 0 && sfx->alBuffer )
		return qfalse;

	if ( !sfx->bReported )
	{
		sfx->bReported = true;
		Com_Printf( S_COLOR_YELLOW "WARNING: looping sound %s has no samples - not played\n",
			sfx->sSoundName );
	}
	return qtrue;
}

void S_AddLoopingSound( int entityNum, const vec3_t origin, const vec3_t /*velocity*/,
	sfxHandle_t sfxHandle, soundChannel_t chan )
{
	if ( !s_soundStarted || s_soundMuted )
		return;
	if ( numLoopSounds >= MAX_LOOP_SOUNDS )
	{
#ifndef FINAL_BUILD
		Com_Printf( "S_AddLoopingSound: MAX_LOOP_SOUNDS\n" );
#endif
		return;
	}
	if ( sfxHandle < 0 || sfxHandle >= s_numSfx )
		Com_Error( ERR_DROP, "S_AddLoopingSound: handle %i out of range", sfxHandle );

	sfx_t *sfx = &s_knownSfx[sfxHandle];
	if ( !sfx->bInMemory )
		S_memoryLoad( sfx );
	SND_TouchSFX( sfx );

	if ( S_LoopSoundIsSilent( sfx ) )
		return;

	loopSound_t &ls = loopSounds[numLoopSounds++];
	VectorCopy( origin, ls.origin );
	ls.sfx       = sfx;
	ls.volume    = SOUND_MAXVOL;
	ls.entnum    = entityNum;
	ls.entchan   = chan;
	ls.isAmbient = qfalse;
}

void S_AddAmbientLoopingSound( const vec3_t origin, unsigned char volume, sfxHandle_t sfxHandle )
{
	if ( !s_soundStarted || s_soundMuted )
		return;
	if ( numLoopSounds >= MAX_LOOP_SOUNDS )
		return;
	if ( sfxHandle < 0 || sfxHandle >= s_numSfx )
		Com_Error( ERR_DROP, "S_AddAmbientLoopingSound: handle %i out of range", sfxHandle );

	sfx_t *sfx = &s_knownSfx[sfxHandle];
	if ( !sfx->bInMemory )
		S_memoryLoad( sfx );
	SND_TouchSFX( sfx );

	if ( S_LoopSoundIsSilent( sfx ) )
		return;

	loopSound_t &ls = loopSounds[numLoopSounds++];
	VectorCopy( origin, ls.origin );
	ls.sfx       = sfx;
	ls.volume    = volume;
	ls.entnum    = -1;
	ls.entchan   = CHAN_AMBIENT;
	ls.isAmbient = qtrue;
}

static void S_ReconcileLoopSounds( void )
{
	const int cap    = df3::al::PoolCapacity();
	const float sfxV = S_ClampVol( s_volume );

	for ( int s = 0; s < cap; s++ )
	{
		if ( df3::al::IsSlotActive( s ) && df3::al::IsSlotLooping( s ) )
			df3::al::SetSlotTouched( s, false );
	}

	for ( int i = 0; i < numLoopSounds; i++ )
	{
		const loopSound_t &ls = loopSounds[i];
		if ( !ls.sfx || !ls.sfx->alBuffer || ls.volume == 0 )
			continue;

		const bool isListener = ( !ls.isAmbient && ls.entnum == listener_number );
		const bool relative   = isListener || S_IsLocalNonDiegeticChannel( ls.entchan );

		float refDist = SOUND_FULLVOLUME, maxDist = SOUND_FULLVOLUME + ( 1.0f / SOUND_ATTENUATE );
		S_ChannelAttenuation( ls.entchan, &refDist, &maxDist );

		if ( !relative )
		{
			const float dx = ls.origin[0] - listener_origin[0];
			const float dy = ls.origin[1] - listener_origin[1];
			const float dz = ls.origin[2] - listener_origin[2];
			if ( dx * dx + dy * dy + dz * dz >= maxDist * maxDist )
				continue;
		}

		// Match an existing continuous OpenAL loop source so playback never restarts.
		int matched = -1;
		if ( !ls.isAmbient )
		{
			for ( int s = 0; s < cap; s++ )
			{
				if ( df3::al::IsSlotActive( s ) && df3::al::IsSlotLooping( s )
					&& !df3::al::IsSlotAmbientLoop( s ) && !df3::al::GetSlotTouched( s )
					&& df3::al::GetSlotEntity( s ) == ls.entnum
					&& df3::al::GetSlotBuffer( s ) == ls.sfx->alBuffer )
				{
					matched = s;
					break;
				}
			}
		}
		else
		{
			float bestDistSq = 1e30f;
			for ( int s = 0; s < cap; s++ )
			{
				if ( df3::al::IsSlotActive( s ) && df3::al::IsSlotLooping( s )
					&& df3::al::IsSlotAmbientLoop( s ) && !df3::al::GetSlotTouched( s )
					&& df3::al::GetSlotBuffer( s ) == ls.sfx->alBuffer )
				{
					float pos[3];
					df3::al::GetSlotPosition( s, pos );
					const float dx = pos[0] - ls.origin[0];
					const float dy = pos[1] - ls.origin[1];
					const float dz = pos[2] - ls.origin[2];
					const float d2 = dx * dx + dy * dy + dz * dz;
					if ( d2 < bestDistSq )
					{
						bestDistSq = d2;
						matched    = s;
					}
				}
			}
		}

		const float masterScale = (float)ls.volume / 255.0f;
		if ( matched >= 0 )
		{
			df3::al::SetSlotTouched( matched, true );
			if ( !relative )
				df3::al::UpdateSourcePosition( matched, ls.origin );
			if ( matched < kMaxTrackedSlots )
				s_slotMasterScale[matched] = masterScale;
			df3::al::UpdateSourceGain( matched, masterScale * sfxV );
		}
		else
		{
			df3::al::PlayParams p;
			p.buffer        = ls.sfx->alBuffer;
			p.entityNum     = ls.entnum;
			p.channel       = (int)ls.entchan;
			p.pos[0]        = ls.origin[0];
			p.pos[1]        = ls.origin[1];
			p.pos[2]        = ls.origin[2];
			p.refDist       = refDist;
			p.maxDist       = maxDist;
			p.gain          = masterScale * sfxV;
			p.relative      = relative;
			p.looping       = true;
			p.isVoice       = false;
			p.isListener    = isListener;
			p.fixedOrigin   = true;
			p.isAmbientLoop = ( ls.isAmbient != qfalse );
			p.sendReverb    = !S_IsLocalNonDiegeticChannel( ls.entchan );
			p.tag           = (uint32_t)( ls.sfx - s_knownSfx );

			const int slot = df3::al::PlaySource( p, nullptr );
			if ( slot >= 0 && slot < kMaxTrackedSlots )
				s_slotMasterScale[slot] = masterScale;
		}
	}

	// Stop looping sources that were not requested this frame.
	for ( int s = 0; s < cap; s++ )
	{
		if ( df3::al::IsSlotActive( s ) && df3::al::IsSlotLooping( s ) && !df3::al::GetSlotTouched( s ) )
			df3::al::StopSource( s );
	}
}

// =======================================================================
// Raw / cinematic audio streaming (RoQ / WebM)
// =======================================================================

static void S_ByteSwapRawSamples( int samples, int width, int channels, const byte *data )
{
	if ( width != 2 || LittleShort( 256 ) == 256 )
		return;
	if ( channels == 2 )
		samples <<= 1;
	for ( int i = 0; i < samples; i++ )
		( (short *)data )[i] = LittleShort( ( (short *)data )[i] );
}

void S_RawSamples( int samples, int rate, int width, int channels, const byte *data,
	float volume, qboolean /*bFirstOrOnlyUpdateThisFrame*/ )
{
	if ( !s_soundStarted || s_soundMuted )
		return;
	if ( samples <= 0 || rate <= 0 || !data
		|| ( width != 1 && width != 2 ) || ( channels != 1 && channels != 2 ) )
	{
		return;
	}
	df3::al::PushRawSamples( data, samples, rate, width, channels, volume );
}

void S_RawReset( void )
{
	if ( !s_soundStarted )
		return;
	df3::al::ResetRawStream();
}

// =======================================================================
// Entity tracking, spatialization, and per-frame update
// =======================================================================

void S_UpdateEntityPosition( int entityNum, const vec3_t origin )
{
	if ( entityNum < 0 || entityNum >= MAX_GENTITIES )
		Com_Error( ERR_DROP, "S_UpdateEntityPosition: bad entitynum %i", entityNum );
	VectorCopy( origin, s_entityPosition[entityNum] );
}

static df3::al::ReverbPreset S_ResolveZoneReverbPreset( qboolean inwater )
{
	if ( !s_reverb || !s_reverb->integer )
		return df3::al::ReverbPreset::None;

	if ( s_reverbPreset && s_reverbPreset->string[0] )
	{
		df3::al::ReverbPreset forced = df3::al::ReverbPreset::None;
		if ( df3::al::ParseReverbPreset( s_reverbPreset->string, &forced ) )
			return forced;
	}

	if ( inwater )
		return df3::al::ReverbPreset::Underwater;

	const char *explicitPreset = NULL;
	const char *zoneName       = AS_GetActiveReverbZone( &explicitPreset );
	if ( explicitPreset && explicitPreset[0] )
	{
		df3::al::ReverbPreset parsed = df3::al::ReverbPreset::None;
		if ( df3::al::ParseReverbPreset( explicitPreset, &parsed ) )
			return parsed;
	}
	if ( zoneName && zoneName[0] )
		return df3::al::InferReverbPresetFromZoneName( zoneName );

	return df3::al::ReverbPreset::None;
}

void S_Respatialize( int entityNum, const vec3_t head, vec3_t axis[3], qboolean inwater )
{
	if ( !s_soundStarted || s_soundMuted )
		return;

	listener_number = entityNum;
	VectorCopy( head, listener_origin );
	VectorCopy( axis[0], listener_axis[0] );
	VectorCopy( axis[1], listener_axis[1] );
	VectorCopy( axis[2], listener_axis[2] );

	df3::al::SetListener( head, axis[0], axis[2] );
	df3::al::SetReverbPreset( S_ResolveZoneReverbPreset( inwater ), S_ClampVol( s_reverbGain ) );

	// Track moving entities for non-fixed-origin 3D one-shots.
	const int cap = df3::al::PoolCapacity();
	for ( int s = 0; s < cap; s++ )
	{
		if ( !df3::al::IsSlotActive( s ) || df3::al::IsSlotLooping( s )
			|| df3::al::IsSlotRelative( s ) || df3::al::IsSlotFixedOrigin( s ) )
		{
			continue;
		}
		const int ent = df3::al::GetSlotEntity( s );
		if ( ent >= 0 && ent < MAX_GENTITIES )
			df3::al::UpdateSourcePosition( s, s_entityPosition[ent] );
	}

	S_ReconcileLoopSounds();
}

static qboolean S_MusicWouldFightACinematic( void );
static const char *S_Music_GetRequestedState( void );

void S_Update( void )
{
	if ( !s_soundStarted || s_soundMuted )
		return;

	const int64_t nowUs = Sys_Microseconds();
	float dtSec = ( s_lastUpdateUs > 0 && nowUs > s_lastUpdateUs )
		? (float)( nowUs - s_lastUpdateUs ) / 1000000.0f : 0.0f;
	if ( dtSec > 0.25f )
		dtSec = 0.25f;
	s_lastUpdateUs = nowUs;

	// Apply live volume cvar adjustments to active pool sources.
	const float sfxVol   = S_ClampVol( s_volume );
	const float voiceVol = S_ClampVol( s_volumeVoice );
	const int   cap      = df3::al::PoolCapacity();
	for ( int s = 0; s < cap && s < kMaxTrackedSlots; s++ )
	{
		if ( !df3::al::IsSlotActive( s ) )
			continue;
		const float bus = df3::al::IsSlotVoice( s ) ? voiceVol : sfxVol;
		df3::al::UpdateSourceGain( s, s_slotMasterScale[s] * bus );
	}

	// Pause background music while a cinematic video owns the speakers.
	const bool cinActive = ( S_MusicWouldFightACinematic() != qfalse );
	df3::al::SetMusicPaused( 0, cinActive );

	// Apply live music volume (and non-dynamic "silence" configstring).
	float musicGain = S_ClampVol( s_musicVolume );
	if ( !bMusic_IsDynamic )
	{
		const char *cmd = S_Music_GetRequestedState();
		if ( cmd && !Q_stricmp( cmd, "silence" ) )
			musicGain = 0.0f;
	}
	df3::al::SetMusicGain( 0, musicGain );

	if ( s_show->integer == 2 )
	{
		for ( int s = 0; s < cap; s++ )
		{
			if ( df3::al::IsSlotActive( s ) )
			{
				const uint32_t tag = df3::al::GetSlotTag( s );
				const char *name = ( tag < (uint32_t)s_numSfx ) ? s_knownSfx[tag].sSoundName : "?";
				Com_Printf( "(%d) gain=%.2f %s\n",
					df3::al::GetSlotEntity( s ), df3::al::GetSlotBaseGain( s ), name );
			}
		}
	}

	df3::al::Update( dtSec );

	if ( s_musicNeedsRestartLoop )
	{
		s_musicNeedsRestartLoop = qfalse;
		S_StartBackgroundTrack( sMusic_BackgroundLoop, sMusic_BackgroundLoop, qfalse );
	}
}

// =======================================================================
// Console commands
// =======================================================================

static void S_Play_f( void )
{
	char name[256];
	for ( int i = 1; i < Cmd_Argc(); i++ )
	{
		if ( !strrchr( Cmd_Argv( i ), '.' ) )
			Com_sprintf( name, sizeof( name ), "%s.wav", Cmd_Argv( i ) );
		else
			Q_strncpyz( name, Cmd_Argv( i ), sizeof( name ) );
		sfxHandle_t h = S_RegisterSound( name );
		if ( h )
			S_StartLocalSound( h, CHAN_LOCAL_SOUND );
	}
}

static void S_Music_f( void )
{
	const int c = Cmd_Argc();
	if ( c == 2 )
		S_StartBackgroundTrack( Cmd_Argv( 1 ), Cmd_Argv( 1 ), qfalse );
	else if ( c == 3 )
		S_StartBackgroundTrack( Cmd_Argv( 1 ), Cmd_Argv( 2 ), qfalse );
	else
		Com_Printf( "music <musicfile> [loopfile]\n" );
}

static void S_StopMusic_f( void )
{
	S_StopBackgroundTrack();
}

static void S_SetDynamicMusic_f( void )
{
	if ( Cmd_Argc() == 2 )
	{
		if ( !bMusic_IsDynamic )
		{
			DynamicMusicInfoPrint();
			return;
		}
		if ( !Q_stricmp( Cmd_Argv( 1 ), "explore" ) )
		{
			S_SetDynamicMusicState( eBGRNDTRACK_EXPLORE );
			return;
		}
		if ( !Q_stricmp( Cmd_Argv( 1 ), "action" ) )
		{
			S_SetDynamicMusicState( eBGRNDTRACK_ACTION );
			return;
		}
		if ( !Q_stricmp( Cmd_Argv( 1 ), "silence" ) )
		{
			S_SetDynamicMusicState( eBGRNDTRACK_SILENCE );
			return;
		}
		if ( !Q_stricmp( Cmd_Argv( 1 ), "boss" ) )
		{
			if ( tMusic_Info[eBGRNDTRACK_BOSS].bExists )
				S_SetDynamicMusicState( eBGRNDTRACK_BOSS );
			else
				Com_Printf( "No 'boss' music defined in current dynamic set\n" );
			return;
		}
		if ( !Q_stricmp( Cmd_Argv( 1 ), "death" ) )
		{
			if ( tMusic_Info[eBGRNDTRACK_DEATH].bExists )
				S_SetDynamicMusicState( eBGRNDTRACK_DEATH );
			else
				Com_Printf( "No 'death' music defined in current dynamic set\n" );
			return;
		}
	}

	Com_Printf( "Usage: s_dynamic <explore/action/silence/boss/death>\n" );
	DynamicMusicInfoPrint();
}

void S_SoundList_f( void )
{
	int     totalSamples = 0;
	int64_t totalBytes   = 0;

	Com_Printf( "\n Slot   Smpls  Rate  In? Lev  Name\n" );
	for ( int i = 0; i < s_numSfx; i++ )
	{
		const sfx_t *sfx = &s_knownSfx[i];
		if ( sfx->bDefaultSound )
		{
			Com_Printf( "%5d Missing file: \"%s\"\n", i, sfx->sSoundName );
		}
		else
		{
			if ( sfx->bInMemory && sfx->alBuffer )
			{
				totalBytes   += sfx->iAlBufferBytes;
				totalSamples += sfx->iSoundLengthInSamples;
			}
			Com_Printf( "%5d %7i %5i  %s  %2d  %s\n",
				i, sfx->iSoundLengthInSamples, sfx->iSampleRate,
				sfx->bInMemory ? "y" : "n", sfx->iLastLevelUsedOn, sfx->sSoundName );
		}
	}
	Com_Printf( "Total resident samples: %i\n", totalSamples );
	Com_Printf( "%d out of %d sfx_t slots used\n", s_numSfx, MAX_SFX );
	Com_Printf( "%.2fMB uploaded in OpenAL buffers\n", (float)totalBytes / 1024.0f / 1024.0f );
	S_DisplayFreeMemory();
}

// =======================================================================
// Background music streaming (driven by df3::al::MusicPcmCallback)
// =======================================================================

static int FGetLittleLong( fileHandle_t f )
{
	int v = 0;
	FS_Read( &v, sizeof( v ), f );
	return LittleLong( v );
}

static int FGetLittleShort( fileHandle_t f )
{
	short v = 0;
	FS_Read( &v, sizeof( v ), f );
	return LittleShort( v );
}

static int S_FindWavChunk( fileHandle_t f, const char *chunk )
{
	char name[5] = {};
	if ( FS_Read( name, 4, f ) != 4 )
		return 0;
	int len = FGetLittleLong( f );
	if ( len < 0 || len > 0xfffffff )
		return 0;
	len = ( len + 1 ) & ~1;
	if ( strcmp( name, chunk ) )
		return 0;
	return len;
}

qboolean S_FileExists( const char *psFilename )
{
	fileHandle_t fhTemp = 0;
	FS_FOpenFileRead( psFilename, &fhTemp, qtrue );
	if ( !fhTemp )
		return qfalse;
	FS_FCloseFile( fhTemp );
	return qtrue;
}

static void S_StopBackgroundTrack_Actual( MusicInfo_t *pMusicInfo )
{
	S_CodecStreamClose( &pMusicInfo->streamState_Bgrnd );
	pMusicInfo->iStreamCursor = 0;
	if ( pMusicInfo->s_backgroundFile )
	{
		if ( pMusicInfo->s_backgroundFile != -1 )
			FS_FCloseFile( pMusicInfo->s_backgroundFile );
		pMusicInfo->s_backgroundFile = 0;
	}
}

static void FreeMusic( MusicInfo_t *pMusicInfo )
{
	S_CodecStreamClose( &pMusicInfo->streamState_Bgrnd );
	if ( pMusicInfo->pLoadedData )
	{
		Z_Free( pMusicInfo->pLoadedData );
		pMusicInfo->pLoadedData        = NULL;
		pMusicInfo->sLoadedDataName[0] = '\0';
		pMusicInfo->iLoadedDataLen     = 0;
	}
}

void S_UnCacheDynamicMusic( void )
{
	df3::al::ClearMusicCallback( 0 );
	s_musicCallbackRate = 0;
	for ( int i = 0; i < eBGRNDTRACK_NUMBEROF; i++ )
		S_StopBackgroundTrack_Actual( &tMusic_Info[i] );
	for ( int i = eBGRNDTRACK_DATABEGIN; i != eBGRNDTRACK_DATAEND; i++ )
		FreeMusic( &tMusic_Info[i] );
}

static qboolean S_StartBackgroundTrack_Actual( MusicInfo_t *pMusicInfo, qboolean qbDynamic,
	const char *intro, const char *loop )
{
	char name[MAX_QPATH];

	Q_strncpyz( sMusic_BackgroundLoop, loop, sizeof( sMusic_BackgroundLoop ) );
	{
		const std::string resolved = df3::audio::ResolveMusicPath(
			intro ? intro : "",
			[]( const char *path ) { return S_FileExists( path ) != qfalse; } );
		Q_strncpyz( name, resolved.c_str(), sizeof( name ) );
	}

	S_StopBackgroundTrack_Actual( pMusicInfo );
	pMusicInfo->bIsMP3 = qfalse;

	if ( !intro[0] )
		return qfalse;

	if ( Q_stricmp( name, pMusicInfo->sLoadedDataName ) )
		FreeMusic( pMusicInfo );

	if ( COM_CompareExtension( name, ".mp3" ) || COM_CompareExtension( name, ".ogg" ) )
	{
		if ( pMusicInfo->pLoadedData )
			pMusicInfo->s_backgroundFile = -1;
		else
			pMusicInfo->iLoadedDataLen = FS_FOpenFileRead( name, &pMusicInfo->s_backgroundFile, qtrue );

		if ( !pMusicInfo->s_backgroundFile )
		{
			Com_Printf( S_COLOR_RED "Couldn't open music file %s\n", name );
			return qfalse;
		}

		qboolean bOpened = qfalse;
		if ( qbDynamic )
		{
			if ( !pMusicInfo->pLoadedData )
			{
				pMusicInfo->pLoadedData = (byte *)Z_Malloc( pMusicInfo->iLoadedDataLen, TAG_SND_DYNAMICMUSIC, qfalse );
				FS_Read( pMusicInfo->pLoadedData, pMusicInfo->iLoadedDataLen, pMusicInfo->s_backgroundFile );
				Q_strncpyz( pMusicInfo->sLoadedDataName, name, sizeof( pMusicInfo->sLoadedDataName ) );
			}
			bOpened = S_CodecStreamOpen( &pMusicInfo->streamState_Bgrnd,
				pMusicInfo->pLoadedData, pMusicInfo->iLoadedDataLen, qtrue );
		}
		else
		{
			bOpened = S_CodecStreamOpenFile( &pMusicInfo->streamState_Bgrnd,
				pMusicInfo->s_backgroundFile, qtrue );
		}

		if ( bOpened )
		{
			const int rate     = S_CodecStreamRate( &pMusicInfo->streamState_Bgrnd );
			const int channels = S_CodecStreamChannels( &pMusicInfo->streamState_Bgrnd );
			Q_strncpyz( pMusicInfo->sTrackName, name, sizeof( pMusicInfo->sTrackName ) );
			pMusicInfo->s_backgroundInfo.format   = WAV_FORMAT_MP3;
			pMusicInfo->s_backgroundInfo.channels = ( channels >= 2 ) ? 2 : 1;
			pMusicInfo->s_backgroundInfo.rate     = ( rate > 0 ) ? rate : 44100;
			pMusicInfo->s_backgroundInfo.width    = 2;
			pMusicInfo->s_backgroundInfo.samples  = 0x7FFFFFFF;
			pMusicInfo->s_backgroundSamples       = 0x7FFFFFFF;
			pMusicInfo->iStreamCursor             = 0;

			if ( qbDynamic && pMusicInfo->s_backgroundFile != -1 )
			{
				FS_FCloseFile( pMusicInfo->s_backgroundFile );
				pMusicInfo->s_backgroundFile = -1;
			}
			pMusicInfo->bIsMP3 = qtrue;
			return qtrue;
		}

		Com_Printf( S_COLOR_RED "Error streaming music file %s\n", name );
		if ( pMusicInfo->s_backgroundFile != -1 )
			FS_FCloseFile( pMusicInfo->s_backgroundFile );
		pMusicInfo->s_backgroundFile = 0;
		return qfalse;
	}
	else
	{
		char dump[16];
		FS_FOpenFileRead( name, &pMusicInfo->s_backgroundFile, qtrue );
		if ( !pMusicInfo->s_backgroundFile )
		{
			Com_Printf( S_COLOR_YELLOW "WARNING: couldn't open music file %s\n", name );
			return qfalse;
		}

		FS_Read( dump, 12, pMusicInfo->s_backgroundFile );
		if ( !S_FindWavChunk( pMusicInfo->s_backgroundFile, "fmt " ) )
		{
			Com_Printf( S_COLOR_YELLOW "WARNING: No fmt chunk in %s\n", name );
			FS_FCloseFile( pMusicInfo->s_backgroundFile );
			pMusicInfo->s_backgroundFile = 0;
			return qfalse;
		}

		pMusicInfo->s_backgroundInfo.format   = FGetLittleShort( pMusicInfo->s_backgroundFile );
		pMusicInfo->s_backgroundInfo.channels = FGetLittleShort( pMusicInfo->s_backgroundFile );
		pMusicInfo->s_backgroundInfo.rate     = FGetLittleLong( pMusicInfo->s_backgroundFile );
		FGetLittleLong( pMusicInfo->s_backgroundFile );
		FGetLittleShort( pMusicInfo->s_backgroundFile );
		pMusicInfo->s_backgroundInfo.width    = FGetLittleShort( pMusicInfo->s_backgroundFile ) / 8;

		if ( pMusicInfo->s_backgroundInfo.format != WAV_FORMAT_PCM )
		{
			FS_FCloseFile( pMusicInfo->s_backgroundFile );
			pMusicInfo->s_backgroundFile = 0;
			Com_Printf( S_COLOR_YELLOW "WARNING: Not a microsoft PCM format wav: %s\n", name );
			return qfalse;
		}

		const int len = S_FindWavChunk( pMusicInfo->s_backgroundFile, "data" );
		if ( len == 0 || pMusicInfo->s_backgroundInfo.width <= 0 || pMusicInfo->s_backgroundInfo.channels <= 0 )
		{
			FS_FCloseFile( pMusicInfo->s_backgroundFile );
			pMusicInfo->s_backgroundFile = 0;
			Com_Printf( S_COLOR_YELLOW "WARNING: Invalid wav data in %s\n", name );
			return qfalse;
		}

		Q_strncpyz( pMusicInfo->sTrackName, name, sizeof( pMusicInfo->sTrackName ) );
		pMusicInfo->s_backgroundInfo.samples = len / ( pMusicInfo->s_backgroundInfo.width * pMusicInfo->s_backgroundInfo.channels );
		pMusicInfo->s_backgroundSamples      = pMusicInfo->s_backgroundInfo.samples;
		return qtrue;
	}
}

static void S_Music_CopyToFader( MusicInfo_t *pFade, const MusicInfo_t *pSrc )
{
	if ( pFade == pSrc )
		return;

	S_CodecStreamClose( &pFade->streamState_Bgrnd );
	memcpy( (void *)pFade, (const void *)pSrc, sizeof( *pFade ) );
	memset( &pFade->streamState_Bgrnd, 0, sizeof( pFade->streamState_Bgrnd ) );

	pFade->pLoadedData        = NULL;
	pFade->iLoadedDataLen     = 0;
	pFade->sLoadedDataName[0] = '\0';
	pFade->s_backgroundFile   = -1;

	if ( !S_CodecStreamClone( &pFade->streamState_Bgrnd, &pSrc->streamState_Bgrnd ) )
		pFade->bActive = qfalse;
}

static void S_SwitchDynamicTracks( MusicState_e eOldState, MusicState_e eNewState, qboolean bNewTrackStartsFullVolume )
{
	S_Music_CopyToFader( &tMusic_Info[eBGRNDTRACK_FADE], &tMusic_Info[eOldState] );
	tMusic_Info[eBGRNDTRACK_FADE].iXFadeVolumeSeekTime = Sys_Milliseconds();
	tMusic_Info[eBGRNDTRACK_FADE].iXFadeVolumeSeekTo   = 0;

	tMusic_Info[eOldState].bActive = qfalse;

	tMusic_Info[eNewState].bActive              = qtrue;
	tMusic_Info[eNewState].iXFadeVolumeSeekTime = Sys_Milliseconds();
	tMusic_Info[eNewState].iXFadeVolumeSeekTo   = 255;
	tMusic_Info[eNewState].iXFadeVolume         = bNewTrackStartsFullVolume ? 255 : 0;

	eMusic_StateActual = eNewState;

	if ( s_debugdynamic->integer )
	{
		const char *ps = Music_BaseStateToString( eNewState, qtrue );
		Com_Printf( S_COLOR_MAGENTA "S_SwitchDynamicTracks( \"%s\" )\n", ps ? ps : "<unknown>" );
	}
}

static void S_SetDynamicMusicState( MusicState_e eNewState )
{
	if ( eMusic_StateRequest != eNewState )
	{
		eMusic_StateRequest = eNewState;
		if ( s_debugdynamic->integer )
		{
			const char *ps = Music_BaseStateToString( eNewState, qtrue );
			Com_Printf( S_COLOR_MAGENTA "S_SetDynamicMusicState( Request: \"%s\" )\n", ps ? ps : "<unknown>" );
		}
	}
}

static void S_HandleDynamicMusicStateChange( void )
{
	if ( eMusic_StateRequest == eMusic_StateActual )
		return;
	if ( !Music_StateCanBeInterrupted( eMusic_StateActual, eMusic_StateRequest ) )
		return;

	const soundStream_t *pStreamActual = &tMusic_Info[eMusic_StateActual].streamState_Bgrnd;

	switch ( eMusic_StateRequest )
	{
		case eBGRNDTRACK_EXPLORE:
			switch ( eMusic_StateActual )
			{
				case eBGRNDTRACK_ACTION:
				{
					const float elapsed = S_CodecStreamLengthSeconds( pStreamActual )
						- S_CodecStreamRemainingSeconds( pStreamActual );
					MusicState_e eTransition;
					float fNewTrackEntryTime = 0.0f;
					if ( Music_AllowedToTransition( elapsed, eBGRNDTRACK_ACTION, &eTransition, &fNewTrackEntryTime ) )
					{
						S_SwitchDynamicTracks( eMusic_StateActual, eTransition, qfalse );
						tMusic_Info[eTransition].Rewind();
						tMusic_Info[eTransition].bTrackSwitchPending = qtrue;
						tMusic_Info[eTransition].eTS_NewState        = eMusic_StateRequest;
						tMusic_Info[eTransition].fTS_NewTime         = fNewTrackEntryTime;
					}
					break;
				}
				case eBGRNDTRACK_SILENCE:
					S_SwitchDynamicTracks( eMusic_StateActual, eMusic_StateRequest, qfalse );
					tMusic_Info[eMusic_StateRequest].Rewind();
					break;
				default:
					assert( 0 );
					S_SwitchDynamicTracks( eMusic_StateActual, eBGRNDTRACK_SILENCE, qfalse );
					break;
			}
			break;

		case eBGRNDTRACK_SILENCE:
			switch ( eMusic_StateActual )
			{
				case eBGRNDTRACK_ACTION:
				case eBGRNDTRACK_EXPLORE:
				{
					const float elapsed = S_CodecStreamLengthSeconds( pStreamActual )
						- S_CodecStreamRemainingSeconds( pStreamActual );
					MusicState_e eTransition;
					float fNewTrackEntryTime = 0.0f;
					if ( Music_AllowedToTransition( elapsed, eMusic_StateActual, &eTransition, &fNewTrackEntryTime ) )
					{
						S_SwitchDynamicTracks( eMusic_StateActual, eTransition, qfalse );
						tMusic_Info[eTransition].Rewind();
						tMusic_Info[eTransition].bTrackSwitchPending = qtrue;
						tMusic_Info[eTransition].eTS_NewState        = eMusic_StateRequest;
						tMusic_Info[eTransition].fTS_NewTime         = 0.0f;
					}
					break;
				}
				default:
					assert( 0 );
					// fall through
				case eBGRNDTRACK_BOSS:
					S_SwitchDynamicTracks( eMusic_StateActual, eBGRNDTRACK_SILENCE, qfalse );
					break;
			}
			break;

		case eBGRNDTRACK_ACTION:
			if ( eMusic_StateActual == eBGRNDTRACK_SILENCE )
			{
				S_SwitchDynamicTracks( eMusic_StateActual, eMusic_StateRequest, qfalse );
				tMusic_Info[eMusic_StateRequest].Rewind();
			}
			else
			{
				S_SwitchDynamicTracks( eMusic_StateActual, eMusic_StateRequest, qtrue );
				const float fEntryTime = Music_GetRandomEntryTime( eMusic_StateRequest );
				tMusic_Info[eMusic_StateRequest].SeekTo( fEntryTime );
			}
			break;

		case eBGRNDTRACK_BOSS:
			S_SwitchDynamicTracks( eMusic_StateActual, eMusic_StateRequest, qfalse );
			break;

		case eBGRNDTRACK_DEATH:
			S_SwitchDynamicTracks( eMusic_StateActual, eMusic_StateRequest, qtrue );
			break;

		default:
			assert( 0 );
			break;
	}
}

static const char *S_Music_GetRequestedState( void )
{
	const int iStringOffset = cl.gameState.stringOffsets[CS_DYNAMIC_MUSIC_STATE];
	if ( iStringOffset )
		return cl.gameState.stringData + iStringOffset;
	return NULL;
}

static void S_CheckDynamicMusicState( void )
{
	const char *psCommand = S_Music_GetRequestedState();
	if ( psCommand )
	{
		MusicState_e eNewState;
		if ( !Q_stricmpn( psCommand, "silence", 7 ) )
			eNewState = eBGRNDTRACK_SILENCE;
		else if ( !Q_stricmpn( psCommand, "action", 6 ) )
			eNewState = eBGRNDTRACK_ACTION;
		else if ( !Q_stricmpn( psCommand, "boss", 4 ) )
			eNewState = tMusic_Info[eBGRNDTRACK_BOSS].bExists ? eBGRNDTRACK_BOSS : eMusic_StateActual;
		else if ( !Q_stricmpn( psCommand, "death", 5 ) )
			eNewState = tMusic_Info[eBGRNDTRACK_DEATH].bExists ? eBGRNDTRACK_DEATH : eMusic_StateActual;
		else
			eNewState = eBGRNDTRACK_EXPLORE;

		S_SetDynamicMusicState( eNewState );
	}
	S_HandleDynamicMusicStateChange();
}

static qboolean S_MusicWouldFightACinematic( void )
{
	extern clientStatic_t cls;
	if ( cls.state == CA_CINEMATIC )
		return qtrue;
	return CL_IsRunningInGameCinematic();
}

static float S_StepMusicXFade( MusicInfo_t *mi )
{
	if ( mi->iXFadeVolume != mi->iXFadeVolumeSeekTo )
	{
		const int elapsed = Sys_Milliseconds() - mi->iXFadeVolumeSeekTime;
		if ( elapsed > (int)( fDYNAMIC_XFADE_SECONDS * 1000.0f ) )
		{
			mi->iXFadeVolume = mi->iXFadeVolumeSeekTo;
		}
		else
		{
			int v = (int)( 255.0f * ( (float)elapsed / ( fDYNAMIC_XFADE_SECONDS * 1000.0f ) ) );
			if ( mi->iXFadeVolumeSeekTo == 0 )
				v = 255 - v;
			mi->iXFadeVolume = std::clamp( v, 0, 255 );
		}
	}
	return (float)mi->iXFadeVolume / 255.0f;
}

// Decode up to `frames` stereo int16 pairs from `mi` and accumulate into `acc` (scaled by `gain`).
static int S_MixMusicTrackFrames( MusicInfo_t *mi, int32_t *acc, int frames, float gain, qboolean *outDeferredLoop )
{
	if ( !mi->s_backgroundFile || frames <= 0 )
		return 0;

	static int16_t decodeBuf[df3::al::kMusicChunkFrames * 2];
	static byte    wavRaw[df3::al::kMusicChunkFrames * 4];

	int done = 0;
	while ( done < frames )
	{
		const int want = std::min( frames - done, 1024 );
		int got = 0;
		qboolean hitEnd = qfalse;

		if ( mi->bIsMP3 )
		{
			const int ch = mi->s_backgroundInfo.channels;
			const qboolean ok = S_CodecStreamRead( &mi->streamState_Bgrnd, mi->iStreamCursor, want, decodeBuf );
			if ( !ok )
			{
				hitEnd = qtrue;
				if ( mi->iDebugReads == 0 )
				{
					Com_Printf( S_COLOR_RED "Music \"%s\": decoded nothing at frame %d (%d Hz, %d ch)\n",
						mi->sTrackName, mi->iStreamCursor,
						S_CodecStreamRate( &mi->streamState_Bgrnd ),
						S_CodecStreamChannels( &mi->streamState_Bgrnd ) );
				}
				mi->iDebugReads = 0;
			}
			else
			{
				mi->iStreamCursor += want;
				mi->iDebugReads++;
				got = want;
				for ( int i = 0; i < got; i++ )
				{
					const int16_t l = ( ch == 2 ) ? decodeBuf[i * 2]     : decodeBuf[i];
					const int16_t r = ( ch == 2 ) ? decodeBuf[i * 2 + 1] : decodeBuf[i];
					acc[( done + i ) * 2]     += (int32_t)( l * gain );
					acc[( done + i ) * 2 + 1] += (int32_t)( r * gain );
				}
			}
		}
		else
		{
			const int ch    = mi->s_backgroundInfo.channels;
			const int width = mi->s_backgroundInfo.width;
			const int chunk = std::min( want, mi->s_backgroundSamples );
			if ( chunk <= 0 )
			{
				hitEnd = qtrue;
			}
			else
			{
				const int bytes = chunk * ch * width;
				const int r = FS_Read( wavRaw, bytes, mi->s_backgroundFile );
				if ( r != bytes )
				{
					Com_Printf( S_COLOR_RED "StreamedRead failure on music track\n" );
					S_StopBackgroundTrack_Actual( mi );
					return done;
				}
				S_ByteSwapRawSamples( chunk, width, ch, wavRaw );
				for ( int i = 0; i < chunk; i++ )
				{
					int16_t l = 0, rSamp = 0;
					if ( width == 2 )
					{
						const int16_t *s16 = (const int16_t *)wavRaw;
						l     = ( ch == 2 ) ? s16[i * 2]     : s16[i];
						rSamp = ( ch == 2 ) ? s16[i * 2 + 1] : s16[i];
					}
					else
					{
						l     = (int16_t)( ( (int)wavRaw[i * ch] - 128 ) << 8 );
						rSamp = ( ch == 2 ) ? (int16_t)( ( (int)wavRaw[i * 2 + 1] - 128 ) << 8 ) : l;
					}
					acc[( done + i ) * 2]     += (int32_t)( l * gain );
					acc[( done + i ) * 2 + 1] += (int32_t)( rSamp * gain );
				}
				mi->s_backgroundSamples -= chunk;
				got = chunk;
				if ( mi->s_backgroundSamples <= 0 )
					hitEnd = qtrue;
			}
		}

		done += got;
		if ( hitEnd )
		{
			if ( bMusic_IsDynamic )
			{
				mi->Rewind();
				if ( got == 0 )
					break;
			}
			else
			{
				char sTestName[MAX_QPATH * 2];
				{
					const std::string resolved = df3::audio::ResolveMusicPath(
						sMusic_BackgroundLoop,
						[]( const char *path ) { return S_FileExists( path ) != qfalse; } );
					Q_strncpyz( sTestName, resolved.c_str(), sizeof( sTestName ) );
				}
				if ( S_FileExists( sTestName ) )
				{
					if ( !S_StartBackgroundTrack_Actual( mi, qfalse, sMusic_BackgroundLoop, sMusic_BackgroundLoop ) )
						break;
					if ( mi->s_backgroundInfo.rate != s_musicCallbackRate )
					{
						if ( outDeferredLoop )
							*outDeferredLoop = qtrue;
						break;
					}
					if ( got == 0 )
						break;
				}
				else
				{
					if ( outDeferredLoop )
						*outDeferredLoop = qtrue;
					break;
				}
			}
		}
	}
	return done;
}

// Pure PCM pull callback registered on OpenAL music stream 0 (SND-12; SND-13
// dfmusic plugs into the exact same df3::al::SetMusicCallback hook).
static int S_LegacyMusicPcmCallback( int16_t *outPcm, int maxFrames, int /*sampleRateHz*/, void * /*user*/ )
{
	if ( !s_soundStarted || s_soundMuted || S_MusicWouldFightACinematic() )
		return 0;
	if ( S_ClampVol( s_musicVolume ) <= 0.0f )
		return 0;

	const int count = std::min( maxFrames, df3::al::kMusicChunkFrames );
	static int32_t acc[df3::al::kMusicChunkFrames * 2];
	memset( acc, 0, (size_t)count * 2 * sizeof( int32_t ) );

	int produced = 0;

	if ( bMusic_IsDynamic )
	{
		if ( s_debugdynamic->integer == 2 )
			DynamicMusicInfoPrint();

		S_CheckDynamicMusicState();

		MusicInfo_t *pFade = &tMusic_Info[eBGRNDTRACK_FADE];
		if ( eMusic_StateActual != eBGRNDTRACK_SILENCE )
		{
			MusicInfo_t *pCurr = &tMusic_Info[( eMusic_StateActual == eBGRNDTRACK_FADE ) ? eBGRNDTRACK_EXPLORE : eMusic_StateActual];
			if ( pCurr->s_backgroundFile == -1 )
			{
				const float gCurr = S_StepMusicXFade( pCurr );
				produced = std::max( produced, S_MixMusicTrackFrames( pCurr, acc, count, gCurr, NULL ) );

				if ( pFade->bActive )
				{
					const float gFade = S_StepMusicXFade( pFade );
					produced = std::max( produced, S_MixMusicTrackFrames( pFade, acc, count, gFade, NULL ) );
					if ( pFade->iXFadeVolume == 0 )
						pFade->bActive = qfalse;
				}

				const float lenSec = S_CodecStreamLengthSeconds( &pCurr->streamState_Bgrnd );
				const float remSec = S_CodecStreamRemainingSeconds( &pCurr->streamState_Bgrnd );
				if ( lenSec > 0.0f && remSec < fDYNAMIC_XFADE_SECONDS * 2.0f )
				{
					if ( pCurr->bTrackSwitchPending )
					{
						pCurr->bTrackSwitchPending = qfalse;
						S_SwitchDynamicTracks( eMusic_StateActual, pCurr->eTS_NewState, qfalse );
						if ( tMusic_Info[pCurr->eTS_NewState].bExists )
							tMusic_Info[pCurr->eTS_NewState].SeekTo( pCurr->fTS_NewTime );
					}
					else
					{
						S_Music_CopyToFader( pFade, pCurr );
						pFade->iXFadeVolumeSeekTime = Sys_Milliseconds();
						pFade->iXFadeVolumeSeekTo   = 0;

						pCurr->Rewind();
						pCurr->iXFadeVolumeSeekTime = Sys_Milliseconds();
						pCurr->iXFadeVolumeSeekTo   = ( eMusic_StateActual == eBGRNDTRACK_DEATH ) ? 0 : 255;
						pCurr->iXFadeVolume         = 0;
					}
				}
			}
		}
		else if ( pFade->bActive )
		{
			const float gFade = S_StepMusicXFade( pFade );
			produced = std::max( produced, S_MixMusicTrackFrames( pFade, acc, count, gFade, NULL ) );
			if ( pFade->iXFadeVolume == 0 )
				pFade->bActive = qfalse;
		}
	}
	else
	{
		qboolean deferred = qfalse;
		produced = S_MixMusicTrackFrames( &tMusic_Info[eBGRNDTRACK_NONDYNAMIC], acc, count, 1.0f, &deferred );
		if ( deferred )
			s_musicNeedsRestartLoop = qtrue;
	}

	if ( produced <= 0 )
		return 0;

	for ( int i = 0; i < produced * 2; i++ )
		outPcm[i] = snd_dsp::LimitSample( acc[i] );
	return produced;
}

void S_RestartMusic( void )
{
	if ( s_soundStarted && !s_soundMuted )
	{
		const MusicState_e ePrevState = eMusic_StateRequest;
		S_StartBackgroundTrack( gsIntroMusic, gsLoopMusic, qfalse );
		S_SetDynamicMusicState( ePrevState );
	}
}

void S_StartBackgroundTrack( const char *intro, const char *loop, qboolean bCalledByCGameStart )
{
	bMusic_IsDynamic        = qfalse;
	s_musicNeedsRestartLoop = qfalse;

	if ( !s_soundStarted )
		return;

	df3::al::ClearMusicCallback( 0 );
	s_musicCallbackRate = 0;

	if ( !intro )
		intro = "";
	if ( !loop || !loop[0] )
		loop = intro;

	if ( intro != gsIntroMusic )
		Q_strncpyz( gsIntroMusic, intro, sizeof( gsIntroMusic ) );
	if ( loop != gsLoopMusic )
		Q_strncpyz( gsLoopMusic, loop, sizeof( gsLoopMusic ) );

	char sNameIntro[MAX_QPATH];
	char sNameLoop[MAX_QPATH];
	{
		auto existsFn = []( const char *path ) { return S_FileExists( path ) != qfalse; };
		const std::string resolvedIntro = df3::audio::ResolveMusicPath( intro ? intro : "", existsFn );
		const std::string resolvedLoop  = df3::audio::ResolveMusicPath( loop ? loop : "", existsFn );
		Q_strncpyz( sNameIntro, resolvedIntro.c_str(), sizeof( sNameIntro ) );
		Q_strncpyz( sNameLoop,  resolvedLoop.c_str(),  sizeof( sNameLoop ) );
	}

	if ( !s_allowDynamicMusic->integer && Music_DynamicDataAvailable( intro ) )
	{
		const char *psMusicName = Music_GetFileNameForState( eBGRNDTRACK_DATABEGIN );
		if ( psMusicName && S_FileExists( psMusicName ) )
		{
			Q_strncpyz( sNameIntro, psMusicName, sizeof( sNameIntro ) );
			Q_strncpyz( sNameLoop,  psMusicName, sizeof( sNameLoop ) );
		}
	}

	int activeRate = 0;
	if ( strstr( sNameIntro, "/" ) && S_FileExists( sNameIntro ) )
	{
		const char *psLoopName = S_FileExists( sNameLoop ) ? sNameLoop : sNameIntro;
		Com_DPrintf( "S_StartBackgroundTrack: Found/using non-dynamic music track '%s' (loop: '%s')\n",
			sNameIntro, psLoopName );
		if ( S_StartBackgroundTrack_Actual( &tMusic_Info[eBGRNDTRACK_NONDYNAMIC], qfalse, sNameIntro, psLoopName ) )
			activeRate = tMusic_Info[eBGRNDTRACK_NONDYNAMIC].s_backgroundInfo.rate;
	}
	else if ( Music_DynamicDataAvailable( intro ) )
	{
		extern const char *Music_GetLevelSetName( void );
		Q_strncpyz( sInfoOnly_CurrentDynamicMusicSet, Music_GetLevelSetName(), sizeof( sInfoOnly_CurrentDynamicMusicSet ) );
		for ( int i = eBGRNDTRACK_DATABEGIN; i != eBGRNDTRACK_DATAEND; i++ )
		{
			qboolean bOk = qfalse;
			const char *psMusicName = Music_GetFileNameForState( (MusicState_e)i );
			if ( psMusicName && ( !Q_stricmp( tMusic_Info[i].sLoadedDataName, psMusicName ) || S_FileExists( psMusicName ) ) )
				bOk = S_StartBackgroundTrack_Actual( &tMusic_Info[i], qtrue, psMusicName, loop );
			tMusic_Info[i].bExists = bOk;
			if ( !bOk )
				FreeMusic( &tMusic_Info[i] );
		}

		for ( int i = 0; i < eBGRNDTRACK_NUMBEROF; i++ )
		{
			tMusic_Info[i].bActive             = qfalse;
			tMusic_Info[i].bTrackSwitchPending = qfalse;
		}

		if ( tMusic_Info[eBGRNDTRACK_EXPLORE].bExists && tMusic_Info[eBGRNDTRACK_ACTION].bExists )
		{
			Com_DPrintf( "S_StartBackgroundTrack: Found dynamic music tracks\n" );
			bMusic_IsDynamic   = qtrue;
			eMusic_StateActual = eMusic_StateRequest = eBGRNDTRACK_EXPLORE;

			MusicInfo_t *pInfo = &tMusic_Info[eMusic_StateActual];
			pInfo->bActive              = qtrue;
			pInfo->iXFadeVolumeSeekTime = Sys_Milliseconds();
			pInfo->iXFadeVolumeSeekTo   = 255;
			pInfo->iXFadeVolume         = 0;
			activeRate = pInfo->s_backgroundInfo.rate;
		}
		else
		{
			Com_Printf( S_COLOR_RED "Dynamic music did not have both 'action' and 'explore' versions, inhibiting...\n" );
			S_StopBackgroundTrack();
		}
	}
	else if ( sNameIntro[0] != '.' )
	{
		Com_Printf( S_COLOR_RED "Unable to find music \"%s\" as explicit track or dynamic music entry!\n", sNameIntro );
		S_StopBackgroundTrack();
	}

	if ( bCalledByCGameStart )
	{
		S_StopBackgroundTrack();
		return;
	}

	if ( activeRate > 0 )
	{
		s_musicCallbackRate = activeRate;
		df3::al::SetMusicGain( 0, S_ClampVol( s_musicVolume ) );
		df3::al::SetMusicCallback( 0, S_LegacyMusicPcmCallback, nullptr, activeRate );
	}
}

void S_StopBackgroundTrack( void )
{
	df3::al::ClearMusicCallback( 0 );
	s_musicCallbackRate     = 0;
	s_musicNeedsRestartLoop = qfalse;
	for ( int i = 0; i < eBGRNDTRACK_NUMBEROF; i++ )
		S_StopBackgroundTrack_Actual( &tMusic_Info[i] );
}

// =======================================================================
// Sound memory / OpenAL buffer budget
// =======================================================================

void SND_setup( void )
{
	s_soundpoolmegs = Cvar_Get( "s_soundpoolmegs", "25", CVAR_ARCHIVE,
		"sound cache budget in MB trimmed at level end; negative caps it on every alloc" );
	if ( Sys_LowPhysicalMemory() )
		Cvar_Set( "s_soundpoolmegs", "0" );
}

void SND_AccountAlBuffer( int deltaBytes, sfx_t *pKeepThisOne )
{
	s_alTotalBufferBytes += deltaBytes;
	if ( s_alTotalBufferBytes < 0 )
		s_alTotalBufferBytes = 0;

	if ( deltaBytes > 0 && s_soundpoolmegs && s_soundpoolmegs->integer < 0 )
	{
		const int64_t limit = (int64_t)( -s_soundpoolmegs->integer ) * 1024 * 1024;
		while ( s_alTotalBufferBytes > limit )
		{
			if ( SND_FreeOldestSound( pKeepThisOne ) == 0 )
				break;
		}
	}
}

static int SND_MemUsed( const sfx_t *sfx )
{
	return sfx->iAlBufferBytes;
}

static int SND_FreeSFXMem( sfx_t *sfx )
{
	int iBytesFreed = 0;

	if ( sfx->alBuffer )
	{
		df3::al::DeleteBuffer( sfx->alBuffer );
		sfx->alBuffer = 0;
	}
	if ( sfx->iAlBufferBytes > 0 )
	{
		iBytesFreed += sfx->iAlBufferBytes;
		SND_AccountAlBuffer( -sfx->iAlBufferBytes );
		sfx->iAlBufferBytes = 0;
	}
	if ( sfx->pVoiceEnvelope )
	{
		iBytesFreed             += Z_Free( sfx->pVoiceEnvelope );
		sfx->pVoiceEnvelope      = NULL;
		sfx->iVoiceEnvelopeBins  = 0;
	}

	sfx->bInMemory = false;
	return iBytesFreed;
}

void S_DisplayFreeMemory( void )
{
	const int64_t iSoundDataSize = s_alTotalBufferBytes;
	const int     iMusicDataSize = Z_MemSize( TAG_SND_DYNAMICMUSIC );

	if ( iSoundDataSize || iMusicDataSize )
	{
		Com_Printf( "\n%.2fMB audio data:  ( %.2fMB OpenAL PCM ) + ( %.2fMB Music )\n",
			(float)( iSoundDataSize + iMusicDataSize ) / 1024.0f / 1024.0f,
			(float)iSoundDataSize / 1024.0f / 1024.0f,
			(float)iMusicDataSize / 1024.0f / 1024.0f );

		int64_t levelBytes = 0;
		for ( int i = 1; i < s_numSfx; i++ )
		{
			const sfx_t *sfx = &s_knownSfx[i];
			if ( sfx->iLastLevelUsedOn == re.RegisterMedia_GetLevel() )
				levelBytes += SND_MemUsed( sfx );
		}
		Com_Printf( "%.2fMB in OpenAL SFX buffers loaded this level\n",
			(float)levelBytes / 1024.0f / 1024.0f );
	}
}

// Wall-clock stamp (not Com_Milliseconds) so cache LRU never touches the journal (DET-03).
void SND_TouchSFX( sfx_t *sfx )
{
	sfx->iLastTimeUsed    = Sys_Milliseconds() + 1;
	sfx->iLastLevelUsedOn = re.RegisterMedia_GetLevel();
}

void S_FreeAllSFXMem( void )
{
	for ( int i = 1; i < s_numSfx; i++ )
		SND_FreeSFXMem( &s_knownSfx[i] );
}

int SND_FreeOldestSound( sfx_t *pButNotThisOne )
{
	int iOldest = Sys_Milliseconds();
	int iUsed   = 0;

	for ( int i = 1; i < s_numSfx; i++ )
	{
		sfx_t *sfx = &s_knownSfx[i];
		if ( sfx == pButNotThisOne )
			continue;
		if ( !sfx->bDefaultSound && sfx->bInMemory && sfx->iLastTimeUsed < iOldest )
		{
			if ( !df3::al::IsBufferInUse( sfx->alBuffer ) )
			{
				iUsed   = i;
				iOldest = sfx->iLastTimeUsed;
			}
		}
	}

	if ( iUsed )
	{
		sfx_t *sfx = &s_knownSfx[iUsed];
		Com_DPrintf( "SND_FreeOldestSound: freeing sound %s\n", sfx->sSoundName );
		return SND_FreeSFXMem( sfx );
	}
	return 0;
}

int SND_FreeOldestSound( void )
{
	return SND_FreeOldestSound( NULL );
}

extern qboolean gbInsideLoadSound;
qboolean SND_RegisterAudio_LevelLoadEnd( qboolean bDeleteEverythingNotUsedThisLevel )
{
	qboolean bAtLeastOneSoundDropped = qfalse;
	Com_DPrintf( "SND_RegisterAudio_LevelLoadEnd():\n" );

	if ( !gbInsideLoadSound )
	{
		const int     iPoolMegs      = s_soundpoolmegs ? s_soundpoolmegs->integer : 25;
		const int64_t iMaxAudioBytes = (int64_t)iPoolMegs * 1024 * 1024;

		for ( int i = 1; i < s_numSfx && ( s_alTotalBufferBytes > iMaxAudioBytes || bDeleteEverythingNotUsedThisLevel ); i++ )
		{
			sfx_t *sfx = &s_knownSfx[i];
			if ( !sfx->bInMemory )
				continue;

			const qboolean bDeleteThis = bDeleteEverythingNotUsedThisLevel
				? (qboolean)( sfx->iLastLevelUsedOn != re.RegisterMedia_GetLevel() )
				: (qboolean)( sfx->iLastLevelUsedOn < re.RegisterMedia_GetLevel() );

			if ( bDeleteThis )
			{
				Com_DPrintf( "Dumping sfx_t \"%s\"\n", sfx->sSoundName );
				if ( SND_FreeSFXMem( sfx ) )
					bAtLeastOneSoundDropped = qtrue;
			}
		}
	}

	Com_DPrintf( "SND_RegisterAudio_LevelLoadEnd(): Ok\n" );
	return bAtLeastOneSoundDropped;
}
