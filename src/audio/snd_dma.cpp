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
#include "asset/cin_timeline.h"
#include "asset/dfls.h"
#include "audio/dfmusic.h"
#include "core/game_desc.h"
#include "snd_ambient.h"
#include "snd_local.h"
#include "snd_codec.h"
#include "snd_music_path.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace df3::al
{
void SetWorldPaused( bool paused );
}

static void S_Play_f( void );
static void S_SoundList_f( void );
static void S_Music_f( void );
static void S_StopMusic_f( void );
static void S_SetDynamicMusic_f( void );
static void S_ListOutputDevices_f( void );

void S_StopAllSounds( void );
sfx_t *S_FindName( const char *name );
static int SND_FreeSFXMem( sfx_t *sfx );
qboolean S_FileExists( const char *psFilename );

extern qboolean Sys_LowPhysicalMemory();

// =======================================================================
// Adaptive music (SND-13 dfmusic Audio-iMUSE) + explicit single-track music
// =======================================================================

struct NonDynamicTrack_t
{
	qboolean		bIsCompressed = qfalse;
	soundStream_t	streamState   = {};
	char			sTrackName[MAX_OSPATH] = { 0 };
	int				iDebugReads   = 0;
	int				iStreamCursor = 0;
	fileHandle_t	fileHandle    = 0;
	wavinfo_t		info          = {};
	int				samplesLeft   = 0;
};

static NonDynamicTrack_t s_nonDynTrack;
static dfmusic::Engine   s_dfMusic;
static qboolean          bMusic_IsDynamic                  = qfalse;
static char              sMusic_BackgroundLoop[MAX_OSPATH] = { 0 };
static char              s_musicLevelName[MAX_QPATH]       = { 0 };
static char              gsIntroMusic[MAX_OSPATH]          = { 0 };
static char              gsLoopMusic[MAX_OSPATH]           = { 0 };
static qboolean          s_musicNeedsRestartLoop           = qfalse;
static int               s_musicCallbackRate               = 0;
static char              s_lastRequestedMusicState[64]     = { 0 };
static bool              s_worldPaused                     = false;

// Bridges DF3's S_CodecStreamOpen (MP3/WAV) into dfmusic::AudioStream so legacy
// audio files keep playing seamlessly until converted to OGG Vorbis (AST-32).
class CodecAudioStream final : public dfmusic::AudioStream
{
public:
	CodecAudioStream( std::vector<uint8_t> bytes, soundStream_t stream, int rate, int channels, int64_t totalFrames )
		: m_bytes( std::move( bytes ) )
		, m_stream( stream )
		, m_rate( rate )
		, m_channels( channels )
		, m_totalFrames( totalFrames )
	{
	}

	~CodecAudioStream() override
	{
		S_CodecStreamClose( &m_stream );
	}

	int     SampleRate() const override { return m_rate; }
	int     Channels() const override { return m_channels; }
	int64_t TotalFrames() const override { return m_totalFrames; }
	int64_t CurrentFrame() const override { return m_cursor; }

	bool SeekFrame( int64_t frame ) override
	{
		if ( frame <= 0 ) {
			S_CodecStreamRewind( &m_stream );
			m_cursor = 0;
			return true;
		}
		const float sec = ( m_rate > 0 ) ? ( static_cast<float>( frame ) / static_cast<float>( m_rate ) ) : 0.0f;
		if ( S_CodecStreamSeekSeconds( &m_stream, sec ) ) {
			m_cursor = frame;
			return true;
		}
		return false;
	}

	int ReadStereo16( int16_t *dst, int maxFrames, bool loop ) override
	{
		if ( !dst || maxFrames <= 0 ) return 0;
		int16_t tmp[1024 * 2];
		int done = 0;
		int wrapGuard = 0;
		while ( done < maxFrames && wrapGuard < 4 ) {
			const int want = std::min( maxFrames - done, 1024 );
			if ( S_CodecStreamRead( &m_stream, static_cast<int>( m_cursor ), want, tmp ) ) {
				for ( int i = 0; i < want; ++i ) {
					dst[( done + i ) * 2 + 0] = ( m_channels >= 2 ) ? tmp[i * 2 + 0] : tmp[i];
					dst[( done + i ) * 2 + 1] = ( m_channels >= 2 ) ? tmp[i * 2 + 1] : tmp[i];
				}
				done += want;
				m_cursor += want;
			} else {
				if ( !loop ) break;
				S_CodecStreamRewind( &m_stream );
				m_cursor = 0;
				++wrapGuard;
			}
		}
		return done;
	}

private:
	std::vector<uint8_t> m_bytes;
	soundStream_t        m_stream      = {};
	int                  m_rate        = 44100;
	int                  m_channels    = 2;
	int64_t              m_totalFrames = 0;
	int64_t              m_cursor      = 0;
};

static dfmusic::EngineConfig S_MakeDfMusicConfig( void )
{
	dfmusic::EngineConfig cfg;
	cfg.sampleRateHz = 48000;
	cfg.readText = []( const std::string &path, std::string &out, std::string &err ) -> bool {
		char *buf = nullptr;
		const int len = FS_ReadFile( path.c_str(), (void **)&buf );
		if ( len < 0 || !buf ) {
			err = "cannot read `" + path + "`";
			return false;
		}
		out.assign( buf, static_cast<size_t>( len ) );
		FS_FreeFile( buf );
		return true;
	};
	cfg.readBytes = []( const std::string &path, std::vector<uint8_t> &out, std::string &err ) -> bool {
		const std::string resolved = df3::audio::ResolveMusicPath(
			path, []( const char *p ) { return S_FileExists( p ) != qfalse; } );
		byte *buf = nullptr;
		const int len = FS_ReadFile( resolved.c_str(), (void **)&buf );
		if ( len <= 0 || !buf ) {
			err = "cannot read audio `" + resolved + "`";
			return false;
		}
		out.assign( buf, buf + len );
		FS_FreeFile( buf );
		return true;
	};
	cfg.openStream = []( const std::string &path, std::string &err ) -> std::unique_ptr<dfmusic::AudioStream> {
		const std::string resolved = df3::audio::ResolveMusicPath(
			path, []( const char *p ) { return S_FileExists( p ) != qfalse; } );
		byte *buf = nullptr;
		const int len = FS_ReadFile( resolved.c_str(), (void **)&buf );
		if ( len <= 0 || !buf ) {
			err = "cannot open `" + resolved + "`";
			return nullptr;
		}
		std::vector<uint8_t> bytes( buf, buf + len );
		FS_FreeFile( buf );
		soundStream_t st = {};
		if ( !S_CodecStreamOpen( &st, bytes.data(), static_cast<int>( bytes.size() ), qtrue ) ) {
			err = "codec failed to open `" + resolved + "`";
			return nullptr;
		}
		const int rate = S_CodecStreamRate( &st ) > 0 ? S_CodecStreamRate( &st ) : 44100;
		const int ch   = S_CodecStreamChannels( &st ) >= 2 ? 2 : 1;
		const float lenSec = S_CodecStreamLengthSeconds( &st );
		const int64_t totalFrames = ( lenSec > 0.0f ) ? static_cast<int64_t>( lenSec * rate ) : 0;
		return std::make_unique<CodecAudioStream>( std::move( bytes ), st, rate, ch, totalFrames );
	};
	return cfg;
}

void S_SetMusicLevelName( const char *levelName )
{
	if ( !levelName || !levelName[0] ) {
		s_musicLevelName[0] = '\0';
		return;
	}
	const char *base = strrchr( levelName, '/' );
	base = base ? ( base + 1 ) : levelName;
	Q_strncpyz( s_musicLevelName, base, sizeof( s_musicLevelName ) );
	char *dot = strrchr( s_musicLevelName, '.' );
	if ( dot ) *dot = '\0';
}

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

cvar_t *s_alDevice          = nullptr;
cvar_t *s_allowDynamicMusic = nullptr;
cvar_t *s_debugdynamic      = nullptr;
cvar_t *s_initsound         = nullptr;
cvar_t *s_nosound           = nullptr;
cvar_t *s_khz               = nullptr;
cvar_t *s_language          = nullptr;
cvar_t *s_lip_threshold_1   = nullptr;
cvar_t *s_lip_threshold_2   = nullptr;
cvar_t *s_lip_threshold_3   = nullptr;
cvar_t *s_lip_threshold_4   = nullptr;
cvar_t *s_musicVolume       = nullptr;
cvar_t *s_reverb            = nullptr;
cvar_t *s_reverbGain        = nullptr;
cvar_t *s_reverbPreset      = nullptr;
cvar_t *s_show              = nullptr;
cvar_t *s_volume            = nullptr;
cvar_t *s_volumeVoice       = nullptr;
cvar_t *s_soundpoolmegs     = nullptr;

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
	if ( bMusic_IsDynamic && s_dfMusic.IsLoaded() )
	{
		const dfmusic::Telemetry t = s_dfMusic.GetTelemetry();
		Com_Printf( "( dfmusic ON: cue='%s', req='%s', active='%s', stems=[%.2f,%.2f,%.2f], duck=%.2f, cooldown=%.1fs )\n",
			t.cueId.c_str(),
			dfmusic::StateToString( t.requestedState ),
			dfmusic::StateToString( t.activeState ),
			t.stemGain[0], t.stemGain[1], t.stemGain[2],
			t.duckGain, t.combatCooldownRemaining );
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

		if ( bMusic_IsDynamic && s_dfMusic.IsLoaded() )
		{
			DynamicMusicInfoPrint();
		}
		else
		{
			if ( !s_allowDynamicMusic->integer )
				Com_Printf( "( Dynamic music inhibited (s_allowDynamicMusic == 0) )\n" );
			if ( s_nonDynTrack.fileHandle )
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
	s_musicVolume       = Cvar_Get( "s_musicvolume",       "0.5",     CVAR_ARCHIVE,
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
	Cmd_AddCommand( "stopsound", S_StopAllSounds );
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
		// Do not mute on init: boot cinematics stream S_RawSamples before the
		// first map calls S_BeginRegistration (BEN-105).
		s_soundMuted   = qfalse;
		s_worldPaused  = false;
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
	S_CinAudioStop();
	Com_Printf( "Closing OpenAL device...\n" );
	Com_Printf( "OpenAL: pool %d source(s), %d played, %d evicted, %d update(s), %d music refill(s), %d error(s)\n",
		st.poolCapacity, st.totalPlayed, st.totalEvicted, st.updateTicks, st.musicRefills, st.alErrors );
	df3::al::Shutdown();
	Com_Printf( "OpenAL device shut down.\n" );

	s_soundStarted       = 0;
	s_worldPaused        = false;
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

	char sSoundNameNoExt[MAX_OSPATH];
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
	if ( s_numSfx == MAX_SFX && sfx->sSoundName[0] )
	{
		// Unlink recycled slot from its old hash bucket before zeroing to prevent cycles.
		const long oldHash = S_HashSFXName( sfx->sSoundName );
		for ( sfx_t **pp = &sfxHash[oldHash]; *pp; pp = &(*pp)->next )
		{
			if ( *pp == sfx )
			{
				*pp = sfx->next;
				break;
			}
		}
		SND_FreeSFXMem( sfx );
	}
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
		if ( !name || !name[0] || strlen( name ) >= MAX_OSPATH )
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

	if ( !name || !name[0] || strlen( name ) >= MAX_OSPATH )
	{
		if ( name && strlen( name ) >= MAX_OSPATH )
			Com_Printf( S_COLOR_RED "Sound name exceeds MAX_OSPATH - %s\n", name );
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

// MDL-09: Lazy-load companion precomputed Rhubarb lip-sync track (.dfls) from
// lipsync/<rel-stem>.dfls, returning nullptr when absent (never blocks/errors).
static const df3::dfls::Track *S_VoiceLipsyncTrack( sfx_t *sfx )
{
	if ( !sfx )
		return nullptr;
	if ( sfx->iVoiceLipsyncState > 0 )
		return static_cast<const df3::dfls::Track *>( sfx->pVoiceLipsync );
	if ( sfx->iVoiceLipsyncState < 0 )
		return nullptr;

	sfx->iVoiceLipsyncState = -1;
	const std::string path = df3::dfls::SoundPathToLipsyncPath( sfx->sSoundName );
	if ( path.empty() )
		return nullptr;

	void *raw = nullptr;
	const long len = FS_ReadFile( path.c_str(), &raw );
	if ( len <= 0 || !raw )
	{
		if ( raw )
			FS_FreeFile( raw );
		return nullptr;
	}

	auto track = std::make_unique<df3::dfls::Track>();
	std::string err;
	const bool ok = df3::dfls::Decode( static_cast<const uint8_t *>( raw ), (size_t)len, *track, err );
	FS_FreeFile( raw );
	if ( !ok )
	{
		Com_DPrintf( S_COLOR_YELLOW "WARNING: invalid lipsync file %s (%s)\n", path.c_str(), err.c_str() );
		return nullptr;
	}

	sfx->pVoiceLipsync      = track.release();
	sfx->iVoiceLipsyncState = 1;
	return static_cast<const df3::dfls::Track *>( sfx->pVoiceLipsync );
}

// MDL-09: Sample Preston Blair viseme (0=X, 1..8=A..H) and smooth blend weight [0..1]
// for a talking entity. Returns -1 when not talking (msLeft <= 0).
// Uses precomputed .dfls when present, otherwise deterministic fallback from S_VoiceRung.
int S_VoiceViseme( int entityNum, int msLeft, float *outWeight )
{
	if ( outWeight )
		*outWeight = 0.0f;
	if ( msLeft <= 0 || entityNum < 0 || entityNum >= MAX_GENTITIES )
		return -1;

	const sfxHandle_t h = s_entityVoiceSfx[entityNum];
	if ( h > 0 && h < s_numSfx )
	{
		sfx_t *sfx = &s_knownSfx[h];
		const int len = S_VoiceLengthMs( sfx );
		const int elapsedMs = ( len > 0 ) ? std::max( 0, len - msLeft ) : 0;
		if ( const df3::dfls::Track *track = S_VoiceLipsyncTrack( sfx ) )
		{
			const df3::dfls::Sample sample = df3::dfls::SampleViseme( *track, (float)elapsedMs * 0.001f );
			if ( outWeight )
				*outWeight = sample.weight;
			return (int)sample.viseme;
		}
		const int rung = S_VoiceRung( entityNum, msLeft );
		const df3::dfls::Sample fb = df3::dfls::FallbackFromRung( rung, entityNum, elapsedMs );
		if ( outWeight )
			*outWeight = fb.weight;
		return (int)fb.viseme;
	}

	const df3::dfls::Sample fb = df3::dfls::FallbackFromRung( 1, entityNum, 0 );
	if ( outWeight )
		*outWeight = fb.weight;
	return (int)fb.viseme;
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
	p.fixedOrigin   = ( origin != nullptr );
	p.isAmbientLoop = false;
	p.sendReverb    = !isLocalUI;
	p.bypassHelmetFilter = isLocalUI;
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
		return;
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
	S_StartSound( nullptr, listener_number, (soundChannel_t)channelNum, sfxHandle );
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
	df3::al::SetHelmetFilter( false );
	memset( s_slotMasterScale, 0, sizeof( s_slotMasterScale ) );
	memset( s_entityVoiceStartMs, 0, sizeof( s_entityVoiceStartMs ) );
	memset( s_entityVoiceSfx, 0, sizeof( s_entityVoiceSfx ) );
}

void S_StopEntitySound( int entityNum, int channel )
{
	if ( !s_soundStarted || entityNum < 0 )
		return;

	const int cap = df3::al::PoolCapacity();
	for ( int i = 0; i < cap; ++i )
	{
		if ( !df3::al::IsSlotActive( i ) || df3::al::GetSlotEntity( i ) != entityNum )
			continue;
		if ( channel >= 0 && channel != CHAN_AUTO && df3::al::GetSlotChannel( i ) != channel )
			continue;
		df3::al::StopSource( i );
		s_slotMasterScale[i] = 0.0f;
	}
	if ( entityNum < MAX_GENTITIES && ( channel < 0 || channel == CHAN_VOICE || channel == CHAN_VOICE_ATTEN || channel == CHAN_VOICE_GLOBAL ) )
	{
		s_entityVoiceStartMs[entityNum] = 0;
		s_entityVoiceSfx[entityNum] = 0;
	}
}

void S_StopAllSounds( void )
{
	if ( !s_soundStarted )
		return;
	S_StopBackgroundTrack();
	S_CinAudioStop();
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

// Rank loop sounds for eviction when MAX_LOOP_SOUNDS (64) is saturated on
// large stitched maps: local/listener loops always win, otherwise smaller
// range-normalized squared distance to the listener wins.
static float S_LoopSoundEvictionMetric( const vec3_t origin, int entnum, soundChannel_t chan, qboolean isAmbient )
{
	if ( ( !isAmbient && entnum == listener_number ) || S_IsLocalNonDiegeticChannel( chan ) )
		return -1.0f;

	float refDist = SOUND_FULLVOLUME, maxDist = SOUND_FULLVOLUME + ( 1.0f / SOUND_ATTENUATE );
	S_ChannelAttenuation( chan, &refDist, &maxDist );

	const float dx = origin[0] - listener_origin[0];
	const float dy = origin[1] - listener_origin[1];
	const float dz = origin[2] - listener_origin[2];
	const float d2 = dx * dx + dy * dy + dz * dz;
	const float invMax2 = ( maxDist > 1.0f ) ? ( 1.0f / ( maxDist * maxDist ) ) : 1.0f;
	return d2 * invMax2;
}

static int S_FindLoopSoundSlot( const vec3_t origin, int entnum, soundChannel_t chan, qboolean isAmbient )
{
	if ( numLoopSounds < MAX_LOOP_SOUNDS )
		return numLoopSounds;

	const float newMetric = S_LoopSoundEvictionMetric( origin, entnum, chan, isAmbient );
	int farthestIdx = -1;
	float farthestMetric = newMetric;
	for ( int i = 0; i < MAX_LOOP_SOUNDS; i++ )
	{
		const loopSound_t &cur = loopSounds[i];
		const float curMetric = S_LoopSoundEvictionMetric( cur.origin, cur.entnum, cur.entchan, cur.isAmbient );
		if ( curMetric > farthestMetric )
		{
			farthestMetric = curMetric;
			farthestIdx = i;
		}
	}
	return farthestIdx;
}

void S_AddLoopingSound( int entityNum, const vec3_t origin, const vec3_t /*velocity*/,
	sfxHandle_t sfxHandle, soundChannel_t chan )
{
	if ( !s_soundStarted || s_soundMuted )
		return;
	if ( sfxHandle < 0 || sfxHandle >= s_numSfx )
		Com_Error( ERR_DROP, "S_AddLoopingSound: handle %i out of range", sfxHandle );

	const int slot = S_FindLoopSoundSlot( origin, entityNum, chan, qfalse );
	if ( slot < 0 )
		return;

	sfx_t *sfx = &s_knownSfx[sfxHandle];
	if ( !sfx->bInMemory )
		S_memoryLoad( sfx );
	SND_TouchSFX( sfx );

	if ( S_LoopSoundIsSilent( sfx ) )
		return;

	if ( slot == numLoopSounds )
		numLoopSounds++;

	loopSound_t &ls = loopSounds[slot];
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
	if ( sfxHandle < 0 || sfxHandle >= s_numSfx )
		Com_Error( ERR_DROP, "S_AddAmbientLoopingSound: handle %i out of range", sfxHandle );

	const int slot = S_FindLoopSoundSlot( origin, -1, CHAN_AMBIENT, qtrue );
	if ( slot < 0 )
		return;

	sfx_t *sfx = &s_knownSfx[sfxHandle];
	if ( !sfx->bInMemory )
		S_memoryLoad( sfx );
	SND_TouchSFX( sfx );

	if ( S_LoopSoundIsSilent( sfx ) )
		return;

	if ( slot == numLoopSounds )
		numLoopSounds++;

	loopSound_t &ls = loopSounds[slot];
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

	// Cap concurrent loop sources sorted by attenuated loudness so ambient hums
	// never exhaust the 64-source pool and evict combat one-shots.
	struct LoopCand
	{
		int   idx;
		float refDist;
		float maxDist;
		float score;
		bool  isListener;
		bool  relative;
	};
	LoopCand cands[MAX_LOOP_SOUNDS];
	int numCands = 0;

	for ( int i = 0; i < numLoopSounds; i++ )
	{
		const loopSound_t &ls = loopSounds[i];
		if ( !ls.sfx || !ls.sfx->alBuffer || ls.volume == 0 )
			continue;

		const bool isListener = ( !ls.isAmbient && ls.entnum == listener_number );
		const bool relative   = isListener || S_IsLocalNonDiegeticChannel( ls.entchan );

		float refDist = SOUND_FULLVOLUME, maxDist = SOUND_FULLVOLUME + ( 1.0f / SOUND_ATTENUATE );
		S_ChannelAttenuation( ls.entchan, &refDist, &maxDist );

		float att = 1.0f;
		if ( !relative )
		{
			const float dx = ls.origin[0] - listener_origin[0];
			const float dy = ls.origin[1] - listener_origin[1];
			const float dz = ls.origin[2] - listener_origin[2];
			const float d2 = dx * dx + dy * dy + dz * dz;
			if ( d2 >= maxDist * maxDist )
				continue;
			const float dist = std::sqrt( d2 );
			if ( dist > refDist && maxDist > refDist )
				att = 1.0f - ( dist - refDist ) / ( maxDist - refDist );
		}

		const float masterScale = (float)ls.volume / 255.0f;
		const float score = ( relative ? 2.0f : 0.0f ) + ( !ls.isAmbient ? 0.25f : 0.0f ) + masterScale * att;
		cands[numCands++] = LoopCand{ i, refDist, maxDist, score, isListener, relative };
	}

	constexpr int kMaxActiveLoopSources = 28;
	const int maxLoops = std::min( kMaxActiveLoopSources, std::max( 1, cap / 2 ) );
	if ( numCands > maxLoops )
	{
		std::partial_sort( cands, cands + maxLoops, cands + numCands,
			[]( const LoopCand &a, const LoopCand &b ) { return a.score > b.score; } );
		numCands = maxLoops;
	}

	for ( int ci = 0; ci < numCands; ci++ )
	{
		const LoopCand    &cand       = cands[ci];
		const loopSound_t &ls         = loopSounds[cand.idx];
		const bool         isListener = cand.isListener;
		const bool         relative   = cand.relative;
		const float        refDist    = cand.refDist;
		const float        maxDist    = cand.maxDist;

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
			p.bypassHelmetFilter = S_IsLocalNonDiegeticChannel( ls.entchan );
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
	// Raw PCM streams (boot / cutscene cinematics) do not depend on registered
	// s_knownSfx[] handles, so S_DisableSounds (s_soundMuted) must not silence them (BEN-105).
	if ( !s_soundStarted )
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
// Decoupled cinematic stem streams with OpenAL master clock (CIN-16)
// =======================================================================

struct CinStemTrack
{
	fileHandle_t  fileHandle   = 0;
	soundStream_t stream       = {};
	int           sampleRateHz = 48000;
	int           cursorFrames = 0;
	bool          active       = false;
	bool          eof          = false;
};

static CinStemTrack s_cinStems[df3::al::kMaxCinStreams];
static int          s_cinMasterIdx = -1;

static int S_CinStemPcmCallback( int16_t *outPcm, int maxFrames, int /*sampleRateHz*/, void *user )
{
	CinStemTrack *t = static_cast<CinStemTrack *>( user );
	if ( !t || !t->active || t->eof || !outPcm || maxFrames <= 0 )
		return 0;

	// S_CodecStreamRead returns qboolean (1 = more data, 0 = EOF), not frame count.
	const int channels = S_CodecStreamChannels( &t->stream );
	int16_t tmp[1024 * 2];
	int done = 0;
	while ( done < maxFrames )
	{
		const int want = std::min( maxFrames - done, 1024 );
		if ( S_CodecStreamRead( &t->stream, t->cursorFrames, want, tmp ) )
		{
			for ( int i = 0; i < want; ++i )
			{
				outPcm[( done + i ) * 2 + 0] = ( channels >= 2 ) ? tmp[i * 2 + 0] : tmp[i];
				outPcm[( done + i ) * 2 + 1] = ( channels >= 2 ) ? tmp[i * 2 + 1] : tmp[i];
			}
			done += want;
			t->cursorFrames += want;
		}
		else
		{
			t->eof = true;
			break;
		}
	}
	return done;
}

static void S_CinAudioUpdateGains( void )
{
	if ( !s_soundStarted )
		return;
	df3::al::SetCinGain( 0, S_ClampVol( s_musicVolume ) );
	df3::al::SetCinGain( 1, S_ClampVol( s_volume ) );
	df3::al::SetCinGain( 2, S_ClampVol( s_volumeVoice ) );
}

static qboolean S_OpenCinStem( int idx, const char *rawPath, bool tryLocalized, float gain )
{
	if ( idx < 0 || idx >= df3::al::kMaxCinStreams || !rawPath || !rawPath[0] )
		return qfalse;

	const std::string lang = ( s_language && s_language->string ) ? s_language->string : "english";
	std::string resolved = df3::cin::ResolveStemPath(
		rawPath, lang, tryLocalized,
		[]( const char *p ) { return S_FileExists( p ) != qfalse; } );
	if ( resolved.empty() )
	{
		resolved = df3::audio::ResolveMusicPath(
			rawPath,
			[]( const char *p ) { return S_FileExists( p ) != qfalse; } );
		if ( !S_FileExists( resolved.c_str() ) )
			resolved.clear();
	}
	if ( resolved.empty() )
	{
		Com_Printf( S_COLOR_YELLOW "S_CinAudioStart: stem not found: %s\n", rawPath );
		return qfalse;
	}

	CinStemTrack &t = s_cinStems[idx];
	t = {};
	FS_FOpenFileRead( resolved.c_str(), &t.fileHandle, qtrue );
	if ( !t.fileHandle )
	{
		Com_Printf( S_COLOR_YELLOW "S_CinAudioStart: failed to open %s\n", resolved.c_str() );
		return qfalse;
	}

	if ( !S_CodecStreamOpenFile( &t.stream, t.fileHandle, qtrue ) )
	{
		Com_Printf( S_COLOR_YELLOW "S_CinAudioStart: failed to stream %s\n", resolved.c_str() );
		FS_FCloseFile( t.fileHandle );
		t.fileHandle = 0;
		return qfalse;
	}

	const int rate = S_CodecStreamRate( &t.stream );
	t.sampleRateHz = ( rate > 0 ) ? rate : 48000;
	t.cursorFrames = 0;
	t.active       = true;
	t.eof          = false;

	if ( !df3::al::PrepareCinStream( idx, S_CinStemPcmCallback, &t, t.sampleRateHz, gain ) )
	{
		S_CodecStreamClose( &t.stream );
		FS_FCloseFile( t.fileHandle );
		t = {};
		return qfalse;
	}

	Com_DPrintf( "CIN-16: prepared stem[%d] %s (%d Hz)\n", idx, resolved.c_str(), t.sampleRateHz );
	return qtrue;
}

qboolean S_CinAudioStart( const char *musicPath, const char *sfxPath, const char *voicePath )
{
	S_CinAudioStop();
	if ( !s_soundStarted )
		return qfalse;

	const qboolean okMusic = S_OpenCinStem( 0, musicPath, false, S_ClampVol( s_musicVolume ) );
	const qboolean okSfx   = S_OpenCinStem( 1, sfxPath,   false, S_ClampVol( s_volume ) );
	const qboolean okVoice = S_OpenCinStem( 2, voicePath, true,  S_ClampVol( s_volumeVoice ) );

	if ( !okMusic && !okSfx && !okVoice )
		return qfalse;

	// Prefer music or sfx as master clock (usually full cutscene duration), else voice.
	if ( okMusic )      s_cinMasterIdx = 0;
	else if ( okSfx )   s_cinMasterIdx = 1;
	else                s_cinMasterIdx = 2;

	df3::al::StartPreparedCinStreams();
	return qtrue;
}

void S_CinAudioStop( void )
{
	if ( s_soundStarted )
		df3::al::StopAllCinStreams();

	for ( int i = 0; i < df3::al::kMaxCinStreams; i++ )
	{
		CinStemTrack &t = s_cinStems[i];
		if ( t.active )
			S_CodecStreamClose( &t.stream );
		if ( t.fileHandle )
			FS_FCloseFile( t.fileHandle );
		t = {};
	}
	s_cinMasterIdx = -1;
}

qboolean S_CinAudioIsPlaying( void )
{
	if ( !s_soundStarted || s_cinMasterIdx < 0 )
		return qfalse;
	for ( int i = 0; i < df3::al::kMaxCinStreams; i++ )
	{
		if ( df3::al::IsCinStreamActive( i ) )
			return qtrue;
	}
	return qfalse;
}

int64_t S_CinAudioGetTimeUs( void )
{
	if ( !s_soundStarted || s_cinMasterIdx < 0 )
		return -1;
	if ( df3::al::IsCinStreamActive( s_cinMasterIdx ) )
		return df3::al::GetCinStreamTimeUs( s_cinMasterIdx );
	for ( int i = 0; i < df3::al::kMaxCinStreams; i++ )
	{
		if ( df3::al::IsCinStreamActive( i ) )
			return df3::al::GetCinStreamTimeUs( i );
	}
	return -1;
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

	// Hard vacuum has no acoustic room reflections while helmet filter is active.
	if ( df3::al::IsHelmetFilterActive() )
		return df3::al::ReverbPreset::None;

	if ( s_reverbPreset && s_reverbPreset->string[0] )
	{
		df3::al::ReverbPreset forced = df3::al::ReverbPreset::None;
		if ( df3::al::ParseReverbPreset( s_reverbPreset->string, &forced ) )
			return forced;
	}

	if ( inwater )
		return df3::al::ReverbPreset::Underwater;

	const char *explicitPreset = nullptr;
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

void S_SetHelmetFilter( bool active )
{
	if ( !s_soundStarted )
		return;
	df3::al::SetHelmetFilter( active );
}

static qboolean S_MusicWouldFightACinematic( void );
static const char *S_Music_GetRequestedState( void );

void S_Update( void )
{
	if ( !s_soundStarted )
		return;
	S_CinAudioUpdateGains();
	if ( s_soundMuted )
	{
		// Keep pumping OpenAL so raw & decoupled cinematic buffers reclaim even
		// while SFX registration is muted between maps (BEN-105 / CIN-16).
		df3::al::Update( 0.0f );
		return;
	}

	const int64_t nowUs = Sys_Microseconds();
	float dtSec = ( s_lastUpdateUs > 0 && nowUs > s_lastUpdateUs )
		? (float)( nowUs - s_lastUpdateUs ) / 1000000.0f : 0.0f;
	if ( dtSec > 0.25f )
		dtSec = 0.25f;
	s_lastUpdateUs = nowUs;

	const bool isPaused = ( Cvar_VariableIntegerValue( "cl_paused" ) != 0 );
	if ( isPaused != s_worldPaused )
	{
		s_worldPaused = isPaused;
		df3::al::SetWorldPaused( isPaused );
		if ( bMusic_IsDynamic && s_dfMusic.IsLoaded() )
			s_dfMusic.SetPaused( isPaused );
	}

	// Apply live volume cvar adjustments and detect active voice slots for auto-ducking (SND-13).
	const float sfxVol   = S_ClampVol( s_volume );
	const float voiceVol = S_ClampVol( s_volumeVoice );
	const int   cap      = df3::al::PoolCapacity();
	bool        anyVoiceActive = false;
	for ( int s = 0; s < cap && s < kMaxTrackedSlots; s++ )
	{
		if ( !df3::al::IsSlotActive( s ) )
			continue;
		const bool isVoice = df3::al::IsSlotVoice( s );
		if ( isVoice )
			anyVoiceActive = true;
		const float bus = isVoice ? voiceVol : sfxVol;
		df3::al::UpdateSourceGain( s, s_slotMasterScale[s] * bus );
	}

	if ( bMusic_IsDynamic && s_dfMusic.IsLoaded() )
	{
		s_dfMusic.SetVoiceActive( anyVoiceActive );
		const char *cmd = S_Music_GetRequestedState();
		if ( cmd && cmd[0] && Q_stricmp( cmd, s_lastRequestedMusicState ) != 0 )
		{
			Q_strncpyz( s_lastRequestedMusicState, cmd, sizeof( s_lastRequestedMusicState ) );
			if ( !Q_stricmpn( cmd, "setpiece:", 9 ) )
			{
				s_dfMusic.SetSetpieceStage( atoi( cmd + 9 ) );
			}
			else
			{
				dfmusic::State parsed = dfmusic::State::Explore;
				if ( dfmusic::ParseStateName( cmd, parsed ) )
					s_dfMusic.RequestState( parsed );
			}
		}
		if ( s_debugdynamic && s_debugdynamic->integer == 2 )
			DynamicMusicInfoPrint();
	}

	// Pause background music while a cinematic video owns the speakers (or paused in non-dynamic mode).
	const bool cinActive = ( S_MusicWouldFightACinematic() != qfalse );
	const bool pauseMusicStream = cinActive || ( isPaused && !bMusic_IsDynamic );
	df3::al::SetMusicPaused( 0, pauseMusicStream );
	df3::al::SetMusicPaused( 1, pauseMusicStream );

	// Apply live music volume (and non-dynamic "silence" configstring).
	float musicGain = S_ClampVol( s_musicVolume );
	if ( !bMusic_IsDynamic )
	{
		const char *cmd = S_Music_GetRequestedState();
		if ( cmd && !Q_stricmp( cmd, "silence" ) )
			musicGain = 0.0f;
	}
	df3::al::SetMusicGain( 0, musicGain );
	df3::al::SetMusicGain( 1, musicGain );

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
	if ( Cmd_Argc() >= 2 )
	{
		if ( !bMusic_IsDynamic || !s_dfMusic.IsLoaded() )
		{
			DynamicMusicInfoPrint();
			return;
		}
		if ( !Q_stricmp( Cmd_Argv( 1 ), "stinger" ) && Cmd_Argc() >= 3 )
		{
			if ( !s_dfMusic.TriggerStinger( Cmd_Argv( 2 ) ) )
				Com_Printf( "Unknown or missing stinger '%s'\n", Cmd_Argv( 2 ) );
			return;
		}
		if ( !Q_stricmp( Cmd_Argv( 1 ), "setpiece" ) && Cmd_Argc() >= 3 )
		{
			s_dfMusic.SetSetpieceStage( atoi( Cmd_Argv( 2 ) ) );
			return;
		}
		dfmusic::State st = dfmusic::State::Explore;
		if ( dfmusic::ParseStateName( Cmd_Argv( 1 ), st ) )
		{
			s_dfMusic.RequestState( st );
			return;
		}
	}

	Com_Printf( "Usage: s_dynamic <explore|tension|combat|action|silence|boss|setpiece [stage]|death|stinger <name>>\n" );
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

static void S_StopNonDynTrack( void )
{
	S_CodecStreamClose( &s_nonDynTrack.streamState );
	s_nonDynTrack.iStreamCursor = 0;
	s_nonDynTrack.iDebugReads   = 0;
	s_nonDynTrack.samplesLeft   = 0;
	s_nonDynTrack.bIsCompressed = qfalse;
	if ( s_nonDynTrack.fileHandle )
	{
		FS_FCloseFile( s_nonDynTrack.fileHandle );
		s_nonDynTrack.fileHandle = 0;
	}
}

void S_UnCacheDynamicMusic( void )
{
	df3::al::ClearMusicCallback( 0 );
	df3::al::ClearMusicCallback( 1 );
	s_musicCallbackRate = 0;
	bMusic_IsDynamic    = qfalse;
	s_lastRequestedMusicState[0] = '\0';
	s_dfMusic.Unload();
	S_StopNonDynTrack();
}

static qboolean S_OpenNonDynTrack( const char *intro, const char *loop )
{
	char name[MAX_OSPATH];
	Q_strncpyz( sMusic_BackgroundLoop, loop ? loop : "", sizeof( sMusic_BackgroundLoop ) );
	{
		const std::string resolved = df3::audio::ResolveMusicPath(
			intro ? intro : "",
			[]( const char *path ) { return S_FileExists( path ) != qfalse; } );
		Q_strncpyz( name, resolved.c_str(), sizeof( name ) );
	}

	S_StopNonDynTrack();
	if ( !intro || !intro[0] )
		return qfalse;

	if ( COM_CompareExtension( name, ".mp3" ) || COM_CompareExtension( name, ".ogg" ) )
	{
		FS_FOpenFileRead( name, &s_nonDynTrack.fileHandle, qtrue );
		if ( !s_nonDynTrack.fileHandle )
		{
			Com_Printf( S_COLOR_RED "Couldn't open music file %s\n", name );
			return qfalse;
		}

		if ( S_CodecStreamOpenFile( &s_nonDynTrack.streamState, s_nonDynTrack.fileHandle, qtrue ) )
		{
			const int rate     = S_CodecStreamRate( &s_nonDynTrack.streamState );
			const int channels = S_CodecStreamChannels( &s_nonDynTrack.streamState );
			Q_strncpyz( s_nonDynTrack.sTrackName, name, sizeof( s_nonDynTrack.sTrackName ) );
			s_nonDynTrack.info.format   = WAV_FORMAT_MP3;
			s_nonDynTrack.info.channels = ( channels >= 2 ) ? 2 : 1;
			s_nonDynTrack.info.rate     = ( rate > 0 ) ? rate : 44100;
			s_nonDynTrack.info.width    = 2;
			s_nonDynTrack.info.samples  = 0x7FFFFFFF;
			s_nonDynTrack.samplesLeft   = 0x7FFFFFFF;
			s_nonDynTrack.iStreamCursor = 0;
			s_nonDynTrack.bIsCompressed = qtrue;
			return qtrue;
		}

		Com_Printf( S_COLOR_RED "Error streaming music file %s\n", name );
		FS_FCloseFile( s_nonDynTrack.fileHandle );
		s_nonDynTrack.fileHandle = 0;
		return qfalse;
	}

	char dump[16];
	FS_FOpenFileRead( name, &s_nonDynTrack.fileHandle, qtrue );
	if ( !s_nonDynTrack.fileHandle )
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: couldn't open music file %s\n", name );
		return qfalse;
	}

	FS_Read( dump, 12, s_nonDynTrack.fileHandle );
	if ( !S_FindWavChunk( s_nonDynTrack.fileHandle, "fmt " ) )
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: No fmt chunk in %s\n", name );
		FS_FCloseFile( s_nonDynTrack.fileHandle );
		s_nonDynTrack.fileHandle = 0;
		return qfalse;
	}

	s_nonDynTrack.info.format   = FGetLittleShort( s_nonDynTrack.fileHandle );
	s_nonDynTrack.info.channels = FGetLittleShort( s_nonDynTrack.fileHandle );
	s_nonDynTrack.info.rate     = FGetLittleLong( s_nonDynTrack.fileHandle );
	FGetLittleLong( s_nonDynTrack.fileHandle );
	FGetLittleShort( s_nonDynTrack.fileHandle );
	s_nonDynTrack.info.width    = FGetLittleShort( s_nonDynTrack.fileHandle ) / 8;

	if ( s_nonDynTrack.info.format != WAV_FORMAT_PCM )
	{
		FS_FCloseFile( s_nonDynTrack.fileHandle );
		s_nonDynTrack.fileHandle = 0;
		Com_Printf( S_COLOR_YELLOW "WARNING: Not a microsoft PCM format wav: %s\n", name );
		return qfalse;
	}

	const int len = S_FindWavChunk( s_nonDynTrack.fileHandle, "data" );
	if ( len == 0 || s_nonDynTrack.info.width <= 0 || s_nonDynTrack.info.channels <= 0 )
	{
		FS_FCloseFile( s_nonDynTrack.fileHandle );
		s_nonDynTrack.fileHandle = 0;
		Com_Printf( S_COLOR_YELLOW "WARNING: Invalid wav data in %s\n", name );
		return qfalse;
	}

	Q_strncpyz( s_nonDynTrack.sTrackName, name, sizeof( s_nonDynTrack.sTrackName ) );
	s_nonDynTrack.info.samples = len / ( s_nonDynTrack.info.width * s_nonDynTrack.info.channels );
	s_nonDynTrack.samplesLeft  = s_nonDynTrack.info.samples;
	return qtrue;
}

static const char *S_Music_GetRequestedState( void )
{
	const char *state = cl_levelState.dynamicMusicState.c_str();
	return state[0] ? state : nullptr;
}

static qboolean S_MusicWouldFightACinematic( void )
{
	extern clientStatic_t cls;
	if ( cls.state == CA_CINEMATIC )
		return qtrue;
	return CL_IsRunningInGameCinematic();
}

static int S_DfMusicPrimaryCallback( int16_t *outPcm, int maxFrames, int sampleRateHz, void * /*user*/ )
{
	if ( !s_soundStarted || s_soundMuted || S_MusicWouldFightACinematic() )
		return 0;
	if ( S_ClampVol( s_musicVolume ) <= 0.0f )
		return 0;
	return s_dfMusic.MixPrimary( outPcm, maxFrames, sampleRateHz );
}

static int S_DfMusicSecondaryCallback( int16_t *outPcm, int maxFrames, int sampleRateHz, void * /*user*/ )
{
	if ( !s_soundStarted || s_soundMuted || S_MusicWouldFightACinematic() )
		return 0;
	if ( S_ClampVol( s_musicVolume ) <= 0.0f )
		return 0;
	return s_dfMusic.MixSecondary( outPcm, maxFrames, sampleRateHz );
}

static int S_NonDynMusicCallback( int16_t *outPcm, int maxFrames, int /*sampleRateHz*/, void * /*user*/ )
{
	if ( !s_soundStarted || s_soundMuted || S_MusicWouldFightACinematic() )
		return 0;
	if ( S_ClampVol( s_musicVolume ) <= 0.0f || !s_nonDynTrack.fileHandle )
		return 0;

	const int count = std::min( maxFrames, df3::al::kMusicChunkFrames );
	static int16_t decodeBuf[df3::al::kMusicChunkFrames * 2];
	static byte    wavRaw[df3::al::kMusicChunkFrames * 4];

	int done = 0;
	while ( done < count )
	{
		const int want = std::min( count - done, 1024 );
		int got = 0;
		qboolean hitEnd = qfalse;

		if ( s_nonDynTrack.bIsCompressed )
		{
			const int ch = s_nonDynTrack.info.channels;
			if ( !S_CodecStreamRead( &s_nonDynTrack.streamState, s_nonDynTrack.iStreamCursor, want, decodeBuf ) )
			{
				hitEnd = qtrue;
				s_nonDynTrack.iDebugReads = 0;
			}
			else
			{
				s_nonDynTrack.iStreamCursor += want;
				s_nonDynTrack.iDebugReads++;
				got = want;
				for ( int i = 0; i < got; i++ )
				{
					outPcm[( done + i ) * 2 + 0] = ( ch == 2 ) ? decodeBuf[i * 2]     : decodeBuf[i];
					outPcm[( done + i ) * 2 + 1] = ( ch == 2 ) ? decodeBuf[i * 2 + 1] : decodeBuf[i];
				}
			}
		}
		else
		{
			const int ch    = s_nonDynTrack.info.channels;
			const int width = s_nonDynTrack.info.width;
			const int chunk = std::min( want, s_nonDynTrack.samplesLeft );
			if ( chunk <= 0 )
			{
				hitEnd = qtrue;
			}
			else
			{
				const int bytes = chunk * ch * width;
				if ( FS_Read( wavRaw, bytes, s_nonDynTrack.fileHandle ) != bytes )
				{
					S_StopNonDynTrack();
					return done;
				}
				S_ByteSwapRawSamples( chunk, width, ch, wavRaw );
				for ( int i = 0; i < chunk; i++ )
				{
					int16_t l = 0, r = 0;
					if ( width == 2 )
					{
						const int16_t *s16 = (const int16_t *)wavRaw;
						l = ( ch == 2 ) ? s16[i * 2]     : s16[i];
						r = ( ch == 2 ) ? s16[i * 2 + 1] : s16[i];
					}
					else
					{
						l = (int16_t)( ( (int)wavRaw[i * ch] - 128 ) << 8 );
						r = ( ch == 2 ) ? (int16_t)( ( (int)wavRaw[i * 2 + 1] - 128 ) << 8 ) : l;
					}
					outPcm[( done + i ) * 2 + 0] = l;
					outPcm[( done + i ) * 2 + 1] = r;
				}
				s_nonDynTrack.samplesLeft -= chunk;
				got = chunk;
				if ( s_nonDynTrack.samplesLeft <= 0 )
					hitEnd = qtrue;
			}
		}

		done += got;
		if ( hitEnd )
		{
			const std::string resolved = df3::audio::ResolveMusicPath(
				sMusic_BackgroundLoop,
				[]( const char *path ) { return S_FileExists( path ) != qfalse; } );
			if ( !resolved.empty() && S_FileExists( resolved.c_str() ) )
			{
				if ( !S_OpenNonDynTrack( sMusic_BackgroundLoop, sMusic_BackgroundLoop ) )
					break;
				if ( s_nonDynTrack.info.rate != s_musicCallbackRate )
				{
					s_musicNeedsRestartLoop = qtrue;
					break;
				}
				if ( got == 0 )
					break;
			}
			else
			{
				s_musicNeedsRestartLoop = qtrue;
				break;
			}
		}
	}
	return done;
}

void S_RestartMusic( void )
{
	if ( s_soundStarted && !s_soundMuted )
	{
		const dfmusic::SaveState saved = s_dfMusic.CaptureSaveState();
		S_StartBackgroundTrack( gsIntroMusic, gsLoopMusic, qfalse );
		if ( bMusic_IsDynamic && s_dfMusic.IsLoaded() && saved.state != dfmusic::State::Silence )
		{
			std::string err;
			dfmusic::SaveState localSaved = saved;
			localSaved.cuePath.clear();
			s_dfMusic.RestoreSaveState( localSaved, err );
		}
	}
}

static bool S_FindMusicManifest( const char *introLabel, std::string &outPath )
{
	auto tryLabel = [&]( const char *lbl ) -> bool {
		if ( !lbl || !lbl[0] ) return false;
		char clean[MAX_QPATH];
		Q_strncpyz( clean, lbl, sizeof( clean ) );
		Q_strlwr( clean );
		// Strip leading "music/" and extension if any
		const char *p = clean;
		if ( !Q_stricmpn( p, "music/", 6 ) ) p += 6;
		char candidate[MAX_QPATH];
		Com_sprintf( candidate, sizeof( candidate ), "music/%s.dfscript", p );
		if ( S_FileExists( candidate ) ) {
			outPath = candidate;
			return true;
		}
		return false;
	};
	if ( tryLabel( introLabel ) ) return true;
	if ( tryLabel( s_musicLevelName ) ) return true;
	if ( const df3GameDesc_t *gd = DF3_GameDesc() ) {
		if ( const df3MapDesc_t *md = DF3_FindMapDesc( gd, s_musicLevelName ) ) {
			if ( md->stripFallback[0] && tryLabel( md->stripFallback ) ) return true;
		}
	}
	return false;
}

void S_StartBackgroundTrack( const char *intro, const char *loop, qboolean bCalledByCGameStart )
{
	bMusic_IsDynamic             = qfalse;
	s_musicNeedsRestartLoop      = qfalse;
	s_lastRequestedMusicState[0] = '\0';

	if ( !s_soundStarted )
		return;

	df3::al::ClearMusicCallback( 0 );
	df3::al::ClearMusicCallback( 1 );
	s_musicCallbackRate = 0;
	s_dfMusic.Unload();
	S_StopNonDynTrack();

	if ( !intro )
		intro = "";
	if ( !loop || !loop[0] )
		loop = intro;

	if ( intro != gsIntroMusic )
		Q_strncpyz( gsIntroMusic, intro, sizeof( gsIntroMusic ) );
	if ( loop != gsLoopMusic )
		Q_strncpyz( gsLoopMusic, loop, sizeof( gsLoopMusic ) );

	if ( bCalledByCGameStart )
	{
		S_StopBackgroundTrack();
		return;
	}

	// 1. Check explicit non-dynamic track path (e.g. music/endcredits.mp3, music/death_music.mp3).
	char sNameIntro[MAX_OSPATH];
	char sNameLoop[MAX_OSPATH];
	{
		auto existsFn = []( const char *path ) { return S_FileExists( path ) != qfalse; };
		const std::string resolvedIntro = df3::audio::ResolveMusicPath( intro, existsFn );
		const std::string resolvedLoop  = df3::audio::ResolveMusicPath( loop, existsFn );
		Q_strncpyz( sNameIntro, resolvedIntro.c_str(), sizeof( sNameIntro ) );
		Q_strncpyz( sNameLoop,  resolvedLoop.c_str(),  sizeof( sNameLoop ) );
	}

	if ( strstr( sNameIntro, "/" ) && S_FileExists( sNameIntro ) )
	{
		const char *psLoopName = S_FileExists( sNameLoop ) ? sNameLoop : sNameIntro;
		Com_DPrintf( "S_StartBackgroundTrack: non-dynamic track '%s' (loop: '%s')\n", sNameIntro, psLoopName );
		if ( S_OpenNonDynTrack( sNameIntro, psLoopName ) && s_nonDynTrack.info.rate > 0 )
		{
			s_musicCallbackRate = s_nonDynTrack.info.rate;
			df3::al::SetMusicGain( 0, S_ClampVol( s_musicVolume ) );
			df3::al::SetMusicCallback( 0, S_NonDynMusicCallback, nullptr, s_musicCallbackRate );
		}
		return;
	}

	// 2. Check @kind music .dfscript cue manifest via dfmusic (SND-13).
	std::string manifestPath;
	if ( S_FindMusicManifest( intro, manifestPath ) )
	{
		// EF2 map soundtrack manifests use `music { ... }` parsed by cgame, not DF3 `cue { ... }`.
		void *mBuf = nullptr;
		const long mLen = FS_ReadFile( manifestPath.c_str(), &mBuf );
		if ( mLen > 0 && mBuf )
		{
			const bool isEf2Table = df3::audio::IsEf2SoundtrackManifest(
				std::string_view( static_cast<const char *>( mBuf ), static_cast<size_t>( mLen ) ) );
			FS_FreeFile( mBuf );
			if ( isEf2Table )
				return;
		}
		else if ( mBuf )
		{
			FS_FreeFile( mBuf );
		}
		s_dfMusic.SetConfig( S_MakeDfMusicConfig() );
		if ( !s_allowDynamicMusic->integer )
		{
			dfmusic::CueManifest m;
			std::string err;
			const dfmusic::EngineConfig cfg = S_MakeDfMusicConfig();
			if ( dfmusic::LoadCueManifest( manifestPath, cfg.readText, m, err ) && !m.layerExplore.empty() )
			{
				if ( S_OpenNonDynTrack( m.layerExplore.c_str(), m.layerExplore.c_str() ) && s_nonDynTrack.info.rate > 0 )
				{
					s_musicCallbackRate = s_nonDynTrack.info.rate;
					df3::al::SetMusicGain( 0, S_ClampVol( s_musicVolume ) );
					df3::al::SetMusicCallback( 0, S_NonDynMusicCallback, nullptr, s_musicCallbackRate );
				}
			}
			return;
		}

		std::string err;
		if ( s_dfMusic.LoadCue( manifestPath, err ) )
		{
			bMusic_IsDynamic    = qtrue;
			s_musicCallbackRate = s_dfMusic.SampleRateHz();
			const float gain    = S_ClampVol( s_musicVolume );
			df3::al::SetMusicGain( 0, gain );
			df3::al::SetMusicGain( 1, gain );
			df3::al::SetMusicCallback( 0, S_DfMusicPrimaryCallback, nullptr, s_musicCallbackRate );
			df3::al::SetMusicCallback( 1, S_DfMusicSecondaryCallback, nullptr, s_musicCallbackRate );
			Com_DPrintf( "S_StartBackgroundTrack: dfmusic loaded '%s' (%d Hz)\n",
				manifestPath.c_str(), s_musicCallbackRate );
			return;
		}
		Com_Printf( S_COLOR_YELLOW "dfmusic: failed to load '%s': %s\n", manifestPath.c_str(), err.c_str() );
	}
	else if ( sNameIntro[0] != '\0' && sNameIntro[0] != '.' )
	{
		Com_Printf( S_COLOR_RED "Unable to find music \"%s\" as explicit track or dfmusic cue!\n", sNameIntro );
	}
}

void S_StopBackgroundTrack( void )
{
	df3::al::ClearMusicCallback( 0 );
	df3::al::ClearMusicCallback( 1 );
	s_musicCallbackRate          = 0;
	s_musicNeedsRestartLoop      = qfalse;
	bMusic_IsDynamic             = qfalse;
	s_lastRequestedMusicState[0] = '\0';
	sMusic_BackgroundLoop[0]     = '\0';
	gsIntroMusic[0]              = '\0';
	gsLoopMusic[0]               = '\0';
	s_dfMusic.Unload();
	S_StopNonDynTrack();
}

// =======================================================================
// Sound memory / OpenAL buffer budget
// =======================================================================

void SND_setup( void )
{
	s_soundpoolmegs = Cvar_Get( "s_soundpoolmegs", "256", CVAR_ARCHIVE,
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
		iBytesFreed             += static_cast<int>( Z_Free( sfx->pVoiceEnvelope ) );
		sfx->pVoiceEnvelope      = nullptr;
		sfx->iVoiceEnvelopeBins  = 0;
	}
	if ( sfx->pVoiceLipsync )
	{
		delete static_cast<df3::dfls::Track *>( sfx->pVoiceLipsync );
		sfx->pVoiceLipsync      = nullptr;
	}
	sfx->iVoiceLipsyncState = 0;

	sfx->bInMemory = false;
	return iBytesFreed;
}

void S_DisplayFreeMemory( void )
{
	const int64_t iSoundDataSize = s_alTotalBufferBytes;
	const int64_t iMusicDataSize = Z_MemSize( TAG_SND_DYNAMICMUSIC );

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
	return SND_FreeOldestSound( nullptr );
}

extern qboolean gbInsideLoadSound;
qboolean SND_RegisterAudio_LevelLoadEnd( qboolean bDeleteEverythingNotUsedThisLevel )
{
	qboolean bAtLeastOneSoundDropped = qfalse;
	Com_DPrintf( "SND_RegisterAudio_LevelLoadEnd():\n" );

	if ( !gbInsideLoadSound )
	{
		const int     iPoolMegs      = ( s_soundpoolmegs && s_soundpoolmegs->integer > 0 ) ? s_soundpoolmegs->integer : 25;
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
