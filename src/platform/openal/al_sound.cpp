/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

This file is part of the DF3 Engine source code.

DF3 Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation -- version 2 only, not
"or any later version".

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// OpenAL Soft 3D positional backend (SND-12):
//   - Single-threaded main-thread pump: zero mutex/thread-exit races (FND-96/97),
//     zero alGetError() cross-thread races, safe FS_Read in legacy music streams.
//   - AL_LINEAR_DISTANCE_CLAMPED with DF3 world-unit->metre scaling (0.0254 m/u)
//     and Doppler off (DF-Shared-AV-Spec 3.4; linear avoids clicks at maxDist).
//   - ALC_SOFT_HRTF forced OFF (Apache-2.0 dataset excluded, LIC-01).
//   - ALC_SOFT_output_limiter forced ON.
//   - Dedicated music streaming sources with pure PCM callback (SND-13 dfmusic).
//   - Dedicated cinematic/raw streaming source (never collides with music).

#include "platform/openal/al_sound.h"

#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <AL/efx.h>
#include <AL/efx-presets.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <vector>

namespace df3::al
{
namespace
{

constexpr int kMaxRawBuffers = 128;
constexpr int kMaxErrorLogs  = 16;

struct PoolSlot
{
	ALuint   source        = 0;
	ALuint   buffer        = 0;
	uint32_t tag           = 0;
	uint64_t stamp         = 0;
	int      entityNum     = -1;
	int      channel       = 0;
	float    pos[3]        = { 0.0f, 0.0f, 0.0f };
	float    refDist       = 256.0f;
	float    maxDist       = 1506.0f;
	float    baseGain      = 1.0f;
	bool     active        = false;
	bool     pausedByFocus = false;
	bool     pausedByWorld = false;
	bool     relative      = false;
	bool     looping       = false;
	bool     isVoice       = false;
	bool     isListener    = false;
	bool     fixedOrigin   = true;
	bool     isAmbientLoop = false;
	bool     sendReverb    = true;
	bool     bypassHelmetFilter = false;
	bool     touched       = false;
};

struct MusicStream
{
	ALuint               source          = 0;
	ALuint               buffers[kMusicBuffers] = {};
	std::vector<ALuint>  freeBuffers;
	std::vector<int16_t> scratch;
	MusicPcmCallback     cb              = nullptr;
	void                *user            = nullptr;
	int                  sampleRateHz    = 48000;
	int                  chunkFrames     = kMusicChunkFrames;
	float                gain            = 1.0f;
	bool                 paused          = false;
	bool                 pausedByFocus   = false;
	bool                 started         = false;
};

struct RawStream
{
	ALuint              source        = 0;
	std::vector<ALuint> allBuffers;
	std::vector<ALuint> freeBuffers;
	ALenum              currentFormat = 0;
	int                 currentRate   = 0;
	bool                pausedByFocus = false;
};

struct CinStream
{
	ALuint               source            = 0;
	ALuint               buffers[kCinBuffers] = {};
	std::vector<ALuint>  freeBuffers;
	std::vector<int>     queuedFrames; // FIFO parallel to AL buffer queue
	std::vector<int16_t> scratch;
	MusicPcmCallback     cb                = nullptr;
	void                *user              = nullptr;
	int                  sampleRateHz      = 48000;
	int                  chunkFrames       = kCinChunkFrames;
	int64_t              processedFrames   = 0;
	int64_t              totalQueuedFrames = 0;
	float                gain              = 1.0f;
	bool                 pausedByFocus     = false;
	bool                 started           = false;
	bool                 eos               = false;
};

struct EfxState
{
	LPALGENEFFECTS                 genEffects      = nullptr;
	LPALDELETEEFFECTS              deleteEffects   = nullptr;
	LPALEFFECTI                    effecti         = nullptr;
	LPALEFFECTF                    effectf         = nullptr;
	LPALEFFECTFV                   effectfv        = nullptr;
	LPALGENAUXILIARYEFFECTSLOTS    genSlots        = nullptr;
	LPALDELETEAUXILIARYEFFECTSLOTS deleteSlots     = nullptr;
	LPALAUXILIARYEFFECTSLOTI       sloti           = nullptr;
	LPALAUXILIARYEFFECTSLOTF       slotf           = nullptr;
	LPALGENFILTERS                 genFilters      = nullptr;
	LPALDELETEFILTERS              deleteFilters   = nullptr;
	LPALFILTERI                    filteri         = nullptr;
	LPALFILTERF                    filterf         = nullptr;

	ALuint       effect            = 0;
	ALuint       slot              = 0;
	ALuint       helmetFilter      = 0;
	bool         available         = false;
	bool         filterAvailable   = false;
	bool         isEaxReverb       = false;
	ReverbPreset targetPreset      = ReverbPreset::None;
	EFXEAXREVERBPROPERTIES startProps  = EFX_REVERB_PRESET_GENERIC;
	EFXEAXREVERBPROPERTIES curProps    = EFX_REVERB_PRESET_GENERIC;
	EFXEAXREVERBPROPERTIES targetProps = EFX_REVERB_PRESET_GENERIC;
	float        startWet          = 0.0f;
	float        curWet            = 0.0f;
	float        targetWet         = 0.0f;
	float        blendElapsed      = 0.0f;
	float        blendDuration     = 0.0f;
	bool         blending          = false;
};

ALCdevice  *g_device       = nullptr;
ALCcontext *g_context      = nullptr;
LogCallback g_logFn        = nullptr;
DeviceInfo  g_info         = {};
Stats       g_stats        = {};
bool        g_initialized  = false;
bool        g_active       = true;
bool        g_worldPaused  = false;
bool        g_helmetFilter = false;
uint64_t    g_playStamp    = 0;
float       g_listenerPos[3] = { 0.0f, 0.0f, 0.0f };

std::vector<PoolSlot> g_pool;
MusicStream           g_music[kMaxMusicStreams];
RawStream             g_raw;
CinStream             g_cin[kMaxCinStreams];
EfxState              g_efx;

void LogMsg( int level, const char *fmt, ... )
{
	if ( !g_logFn )
		return;
	char buf[512];
	va_list args;
	va_start( args, fmt );
	vsnprintf( buf, sizeof( buf ), fmt, args );
	va_end( args );
	g_logFn( level, buf );
}

// Check OpenAL error unconditionally (Debug and Release, rate-limited; FND-125).
bool CheckAlError( const char *where )
{
	const ALenum err = alGetError();
	if ( err == AL_NO_ERROR )
		return true;

	g_stats.alErrors++;
	if ( g_stats.alErrors <= kMaxErrorLogs )
	{
		LogMsg( 1, "OpenAL: error 0x%x in %s\n", (unsigned)err, where );
	}
	return false;
}

inline float ClampGain( float g )
{
	if ( !( g > 0.0f ) )
		return 0.0f;
	return g > 2.0f ? 2.0f : g;
}

EFXEAXREVERBPROPERTIES PresetToEfxProps( ReverbPreset preset )
{
	switch ( preset )
	{
		case ReverbPreset::Room:       return EFX_REVERB_PRESET_ROOM;
		case ReverbPreset::Corridor:   return EFX_REVERB_PRESET_HALLWAY;
		case ReverbPreset::Hall:       return EFX_REVERB_PRESET_STONEROOM;
		case ReverbPreset::Hangar:     return EFX_REVERB_PRESET_HANGAR;
		case ReverbPreset::Cave:       return EFX_REVERB_PRESET_CAVE;
		case ReverbPreset::Sewer:      return EFX_REVERB_PRESET_SEWERPIPE;
		case ReverbPreset::Canyon:     return EFX_REVERB_PRESET_MOUNTAINS;
		case ReverbPreset::Forest:     return EFX_REVERB_PRESET_FOREST;
		case ReverbPreset::Outdoor:    return EFX_REVERB_PRESET_PLAIN;
		case ReverbPreset::Underwater: return EFX_REVERB_PRESET_UNDERWATER;
		case ReverbPreset::Metal:      return EFX_REVERB_PRESET_FACTORY_MEDIUMROOM;
		case ReverbPreset::None:
		default:                       return EFX_REVERB_PRESET_GENERIC;
	}
}

inline float LerpF( float a, float b, float t )
{
	if ( t <= 0.0f )
		return a;
	if ( t >= 1.0f )
		return b;
	return a + ( b - a ) * t;
}

EFXEAXREVERBPROPERTIES LerpReverbProps( const EFXEAXREVERBPROPERTIES &a, const EFXEAXREVERBPROPERTIES &b, float t )
{
	EFXEAXREVERBPROPERTIES out = b;
	out.flDensity               = LerpF( a.flDensity, b.flDensity, t );
	out.flDiffusion             = LerpF( a.flDiffusion, b.flDiffusion, t );
	out.flGain                  = LerpF( a.flGain, b.flGain, t );
	out.flGainHF                = LerpF( a.flGainHF, b.flGainHF, t );
	out.flGainLF                = LerpF( a.flGainLF, b.flGainLF, t );
	out.flDecayTime             = LerpF( a.flDecayTime, b.flDecayTime, t );
	out.flDecayHFRatio          = LerpF( a.flDecayHFRatio, b.flDecayHFRatio, t );
	out.flDecayLFRatio          = LerpF( a.flDecayLFRatio, b.flDecayLFRatio, t );
	out.flReflectionsGain       = LerpF( a.flReflectionsGain, b.flReflectionsGain, t );
	out.flReflectionsDelay      = LerpF( a.flReflectionsDelay, b.flReflectionsDelay, t );
	out.flLateReverbGain        = LerpF( a.flLateReverbGain, b.flLateReverbGain, t );
	out.flLateReverbDelay       = LerpF( a.flLateReverbDelay, b.flLateReverbDelay, t );
	out.flEchoTime              = LerpF( a.flEchoTime, b.flEchoTime, t );
	out.flEchoDepth             = LerpF( a.flEchoDepth, b.flEchoDepth, t );
	out.flModulationTime        = LerpF( a.flModulationTime, b.flModulationTime, t );
	out.flModulationDepth       = LerpF( a.flModulationDepth, b.flModulationDepth, t );
	out.flAirAbsorptionGainHF   = LerpF( a.flAirAbsorptionGainHF, b.flAirAbsorptionGainHF, t );
	out.flHFReference           = LerpF( a.flHFReference, b.flHFReference, t );
	out.flLFReference           = LerpF( a.flLFReference, b.flLFReference, t );
	out.flRoomRolloffFactor     = LerpF( a.flRoomRolloffFactor, b.flRoomRolloffFactor, t );
	return out;
}

void UploadEfxProps( const EFXEAXREVERBPROPERTIES &p, float wetGain )
{
	if ( !g_efx.available || !g_efx.effect || !g_efx.slot )
		return;

	const EFXEAXREVERBPROPERTIES clamped = [&]() {
		EFXEAXREVERBPROPERTIES r = p;
		r.flDensity             = std::clamp( r.flDensity,             AL_EAXREVERB_MIN_DENSITY,               AL_EAXREVERB_MAX_DENSITY );
		r.flDiffusion           = std::clamp( r.flDiffusion,           AL_EAXREVERB_MIN_DIFFUSION,             AL_EAXREVERB_MAX_DIFFUSION );
		r.flGain                = std::clamp( r.flGain,                AL_EAXREVERB_MIN_GAIN,                  AL_EAXREVERB_MAX_GAIN );
		r.flGainHF              = std::clamp( r.flGainHF,              AL_EAXREVERB_MIN_GAINHF,                AL_EAXREVERB_MAX_GAINHF );
		r.flGainLF              = std::clamp( r.flGainLF,              AL_EAXREVERB_MIN_GAINLF,                AL_EAXREVERB_MAX_GAINLF );
		r.flDecayTime           = std::clamp( r.flDecayTime,           AL_EAXREVERB_MIN_DECAY_TIME,            AL_EAXREVERB_MAX_DECAY_TIME );
		r.flDecayHFRatio        = std::clamp( r.flDecayHFRatio,        AL_EAXREVERB_MIN_DECAY_HFRATIO,         AL_EAXREVERB_MAX_DECAY_HFRATIO );
		r.flDecayLFRatio        = std::clamp( r.flDecayLFRatio,        AL_EAXREVERB_MIN_DECAY_LFRATIO,         AL_EAXREVERB_MAX_DECAY_LFRATIO );
		r.flReflectionsGain     = std::clamp( r.flReflectionsGain,     AL_EAXREVERB_MIN_REFLECTIONS_GAIN,      AL_EAXREVERB_MAX_REFLECTIONS_GAIN );
		r.flReflectionsDelay    = std::clamp( r.flReflectionsDelay,    AL_EAXREVERB_MIN_REFLECTIONS_DELAY,     AL_EAXREVERB_MAX_REFLECTIONS_DELAY );
		r.flLateReverbGain      = std::clamp( r.flLateReverbGain,      AL_EAXREVERB_MIN_LATE_REVERB_GAIN,      AL_EAXREVERB_MAX_LATE_REVERB_GAIN );
		r.flLateReverbDelay     = std::clamp( r.flLateReverbDelay,     AL_EAXREVERB_MIN_LATE_REVERB_DELAY,     AL_EAXREVERB_MAX_LATE_REVERB_DELAY );
		r.flEchoTime            = std::clamp( r.flEchoTime,            AL_EAXREVERB_MIN_ECHO_TIME,             AL_EAXREVERB_MAX_ECHO_TIME );
		r.flEchoDepth           = std::clamp( r.flEchoDepth,           AL_EAXREVERB_MIN_ECHO_DEPTH,            AL_EAXREVERB_MAX_ECHO_DEPTH );
		r.flModulationTime      = std::clamp( r.flModulationTime,      AL_EAXREVERB_MIN_MODULATION_TIME,       AL_EAXREVERB_MAX_MODULATION_TIME );
		r.flModulationDepth     = std::clamp( r.flModulationDepth,     AL_EAXREVERB_MIN_MODULATION_DEPTH,      AL_EAXREVERB_MAX_MODULATION_DEPTH );
		r.flAirAbsorptionGainHF = std::clamp( r.flAirAbsorptionGainHF, AL_EAXREVERB_MIN_AIR_ABSORPTION_GAINHF, AL_EAXREVERB_MAX_AIR_ABSORPTION_GAINHF );
		r.flHFReference         = std::clamp( r.flHFReference,         AL_EAXREVERB_MIN_HFREFERENCE,           AL_EAXREVERB_MAX_HFREFERENCE );
		r.flLFReference         = std::clamp( r.flLFReference,         AL_EAXREVERB_MIN_LFREFERENCE,           AL_EAXREVERB_MAX_LFREFERENCE );
		r.flRoomRolloffFactor   = std::clamp( r.flRoomRolloffFactor,   AL_EAXREVERB_MIN_ROOM_ROLLOFF_FACTOR,   AL_EAXREVERB_MAX_ROOM_ROLLOFF_FACTOR );
		r.iDecayHFLimit         = std::clamp( r.iDecayHFLimit,         AL_EAXREVERB_MIN_DECAY_HFLIMIT,         AL_EAXREVERB_MAX_DECAY_HFLIMIT );
		return r;
	}();

	if ( g_efx.isEaxReverb )
	{
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_DENSITY,               clamped.flDensity );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_DIFFUSION,             clamped.flDiffusion );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_GAIN,                  clamped.flGain );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_GAINHF,                clamped.flGainHF );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_GAINLF,                clamped.flGainLF );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_DECAY_TIME,            clamped.flDecayTime );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_DECAY_HFRATIO,         clamped.flDecayHFRatio );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_DECAY_LFRATIO,         clamped.flDecayLFRatio );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_REFLECTIONS_GAIN,      clamped.flReflectionsGain );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_REFLECTIONS_DELAY,     clamped.flReflectionsDelay );
		g_efx.effectfv( g_efx.effect, AL_EAXREVERB_REFLECTIONS_PAN,      clamped.flReflectionsPan );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_LATE_REVERB_GAIN,      clamped.flLateReverbGain );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_LATE_REVERB_DELAY,     clamped.flLateReverbDelay );
		g_efx.effectfv( g_efx.effect, AL_EAXREVERB_LATE_REVERB_PAN,      clamped.flLateReverbPan );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_ECHO_TIME,             clamped.flEchoTime );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_ECHO_DEPTH,            clamped.flEchoDepth );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_MODULATION_TIME,       clamped.flModulationTime );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_MODULATION_DEPTH,      clamped.flModulationDepth );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_AIR_ABSORPTION_GAINHF, clamped.flAirAbsorptionGainHF );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_HFREFERENCE,           clamped.flHFReference );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_LFREFERENCE,           clamped.flLFReference );
		g_efx.effectf( g_efx.effect, AL_EAXREVERB_ROOM_ROLLOFF_FACTOR,   clamped.flRoomRolloffFactor );
		g_efx.effecti( g_efx.effect, AL_EAXREVERB_DECAY_HFLIMIT,         clamped.iDecayHFLimit );
	}
	else
	{
		g_efx.effectf( g_efx.effect, AL_REVERB_DENSITY,                  clamped.flDensity );
		g_efx.effectf( g_efx.effect, AL_REVERB_DIFFUSION,                clamped.flDiffusion );
		g_efx.effectf( g_efx.effect, AL_REVERB_GAIN,                     clamped.flGain );
		g_efx.effectf( g_efx.effect, AL_REVERB_GAINHF,                   clamped.flGainHF );
		g_efx.effectf( g_efx.effect, AL_REVERB_DECAY_TIME,               clamped.flDecayTime );
		g_efx.effectf( g_efx.effect, AL_REVERB_DECAY_HFRATIO,            clamped.flDecayHFRatio );
		g_efx.effectf( g_efx.effect, AL_REVERB_REFLECTIONS_GAIN,         clamped.flReflectionsGain );
		g_efx.effectf( g_efx.effect, AL_REVERB_REFLECTIONS_DELAY,        clamped.flReflectionsDelay );
		g_efx.effectf( g_efx.effect, AL_REVERB_LATE_REVERB_GAIN,         clamped.flLateReverbGain );
		g_efx.effectf( g_efx.effect, AL_REVERB_LATE_REVERB_DELAY,        clamped.flLateReverbDelay );
		g_efx.effectf( g_efx.effect, AL_REVERB_AIR_ABSORPTION_GAINHF,    clamped.flAirAbsorptionGainHF );
		g_efx.effectf( g_efx.effect, AL_REVERB_ROOM_ROLLOFF_FACTOR,      clamped.flRoomRolloffFactor );
		g_efx.effecti( g_efx.effect, AL_REVERB_DECAY_HFLIMIT,            clamped.iDecayHFLimit );
	}

	g_efx.sloti( g_efx.slot, AL_EFFECTSLOT_EFFECT, (ALint)g_efx.effect );
	g_efx.slotf( g_efx.slot, AL_EFFECTSLOT_GAIN, std::clamp( wetGain, 0.0f, 1.0f ) );
	CheckAlError( "UploadEfxProps" );
}

void ShutdownEfx()
{
	if ( g_efx.available )
	{
		if ( g_efx.helmetFilter && g_efx.deleteFilters )
			g_efx.deleteFilters( 1, &g_efx.helmetFilter );
		if ( g_efx.slot )
		{
			if ( g_efx.sloti )
				g_efx.sloti( g_efx.slot, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL );
			if ( g_efx.deleteSlots )
				g_efx.deleteSlots( 1, &g_efx.slot );
		}
		if ( g_efx.effect && g_efx.deleteEffects )
			g_efx.deleteEffects( 1, &g_efx.effect );
	}
	g_efx = {};
}

bool ShouldFilterSlot( const PoolSlot &slot )
{
	return g_helmetFilter && !slot.bypassHelmetFilter && !( slot.relative && !slot.sendReverb );
}

void ApplyHelmetFilterToSlot( const PoolSlot &slot )
{
	if ( !g_efx.available || !g_efx.filterAvailable || !slot.source )
		return;

	const ALint filterId = ShouldFilterSlot( slot )
		? static_cast<ALint>( g_efx.helmetFilter )
		: AL_FILTER_NULL;
	alSourcei( slot.source, AL_DIRECT_FILTER, filterId );
	const ALint auxSlot = slot.sendReverb ? static_cast<ALint>( g_efx.slot ) : AL_EFFECTSLOT_NULL;
	alSource3i( slot.source, AL_AUXILIARY_SEND_FILTER, auxSlot, 0, filterId );
}

bool TryInitEfx()
{
	g_efx = {};
	ALCint maxSends = 0;
	alcGetIntegerv( g_device, ALC_MAX_AUXILIARY_SENDS, 1, &maxSends );
	if ( maxSends < 1 )
		return false;

	g_efx.genEffects    = reinterpret_cast<LPALGENEFFECTS>( alGetProcAddress( "alGenEffects" ) );
	g_efx.deleteEffects = reinterpret_cast<LPALDELETEEFFECTS>( alGetProcAddress( "alDeleteEffects" ) );
	g_efx.effecti       = reinterpret_cast<LPALEFFECTI>( alGetProcAddress( "alEffecti" ) );
	g_efx.effectf       = reinterpret_cast<LPALEFFECTF>( alGetProcAddress( "alEffectf" ) );
	g_efx.effectfv      = reinterpret_cast<LPALEFFECTFV>( alGetProcAddress( "alEffectfv" ) );
	g_efx.genSlots      = reinterpret_cast<LPALGENAUXILIARYEFFECTSLOTS>( alGetProcAddress( "alGenAuxiliaryEffectSlots" ) );
	g_efx.deleteSlots   = reinterpret_cast<LPALDELETEAUXILIARYEFFECTSLOTS>( alGetProcAddress( "alDeleteAuxiliaryEffectSlots" ) );
	g_efx.sloti         = reinterpret_cast<LPALAUXILIARYEFFECTSLOTI>( alGetProcAddress( "alAuxiliaryEffectSloti" ) );
	g_efx.slotf         = reinterpret_cast<LPALAUXILIARYEFFECTSLOTF>( alGetProcAddress( "alAuxiliaryEffectSlotf" ) );

	if ( !g_efx.genEffects || !g_efx.deleteEffects || !g_efx.effecti || !g_efx.effectf
		|| !g_efx.effectfv || !g_efx.genSlots || !g_efx.deleteSlots || !g_efx.sloti || !g_efx.slotf )
	{
		g_efx = {};
		return false;
	}

	alGetError();
	g_efx.genSlots( 1, &g_efx.slot );
	g_efx.genEffects( 1, &g_efx.effect );
	if ( alGetError() != AL_NO_ERROR || !g_efx.slot || !g_efx.effect )
	{
		g_efx.available = true;
		ShutdownEfx();
		alGetError();
		return false;
	}

	g_efx.effecti( g_efx.effect, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB );
	if ( alGetError() == AL_NO_ERROR )
	{
		g_efx.isEaxReverb = true;
	}
	else
	{
		g_efx.effecti( g_efx.effect, AL_EFFECT_TYPE, AL_EFFECT_REVERB );
		if ( alGetError() != AL_NO_ERROR )
		{
			g_efx.available = true;
			ShutdownEfx();
			alGetError();
			return false;
		}
		g_efx.isEaxReverb = false;
	}

	g_efx.available    = true;
	g_efx.targetPreset = ReverbPreset::None;
	g_efx.curProps     = EFX_REVERB_PRESET_GENERIC;
	g_efx.startProps   = EFX_REVERB_PRESET_GENERIC;
	g_efx.targetProps  = EFX_REVERB_PRESET_GENERIC;
	g_efx.curWet       = 0.0f;
	g_efx.targetWet    = 0.0f;
	UploadEfxProps( g_efx.curProps, 0.0f );

	g_efx.genFilters    = reinterpret_cast<LPALGENFILTERS>( alGetProcAddress( "alGenFilters" ) );
	g_efx.deleteFilters = reinterpret_cast<LPALDELETEFILTERS>( alGetProcAddress( "alDeleteFilters" ) );
	g_efx.filteri       = reinterpret_cast<LPALFILTERI>( alGetProcAddress( "alFilteri" ) );
	g_efx.filterf       = reinterpret_cast<LPALFILTERF>( alGetProcAddress( "alFilterf" ) );
	if ( g_efx.genFilters && g_efx.deleteFilters && g_efx.filteri && g_efx.filterf )
	{
		alGetError();
		g_efx.genFilters( 1, &g_efx.helmetFilter );
		if ( alGetError() == AL_NO_ERROR && g_efx.helmetFilter )
		{
			g_efx.filteri( g_efx.helmetFilter, AL_FILTER_TYPE, AL_FILTER_LOWPASS );
			g_efx.filterf( g_efx.helmetFilter, AL_LOWPASS_GAIN, 0.72f );
			g_efx.filterf( g_efx.helmetFilter, AL_LOWPASS_GAINHF, 0.14f );
			if ( alGetError() == AL_NO_ERROR )
			{
				g_efx.filterAvailable = true;
			}
			else
			{
				g_efx.deleteFilters( 1, &g_efx.helmetFilter );
				g_efx.helmetFilter = 0;
			}
		}
	}
	return true;
}

void StepEfxTransition( float dtSec )
{
	if ( !g_efx.available || !g_efx.blending )
		return;

	if ( dtSec <= 0.0f )
		return;

	g_efx.blendElapsed += dtSec;
	const float t = ( g_efx.blendDuration > 0.0f )
		? std::clamp( g_efx.blendElapsed / g_efx.blendDuration, 0.0f, 1.0f ) : 1.0f;

	g_efx.curProps = LerpReverbProps( g_efx.startProps, g_efx.targetProps, t );
	g_efx.curWet   = LerpF( g_efx.startWet, g_efx.targetWet, t );
	UploadEfxProps( g_efx.curProps, g_efx.curWet );

	if ( t >= 1.0f )
		g_efx.blending = false;
}

float EstimateAttenuation( const PoolSlot &slot )
{
	if ( slot.relative )
		return 1.0f;
	const float dx = slot.pos[0] - g_listenerPos[0];
	const float dy = slot.pos[1] - g_listenerPos[1];
	const float dz = slot.pos[2] - g_listenerPos[2];
	const float dist = std::sqrt( dx * dx + dy * dy + dz * dz );
	if ( dist <= slot.refDist || slot.maxDist <= slot.refDist )
		return 1.0f;
	if ( dist >= slot.maxDist )
		return 0.0f;
	return 1.0f - ( dist - slot.refDist ) / ( slot.maxDist - slot.refDist );
}

int SlotPriorityTier( const PoolSlot &slot )
{
	// Ambient loops are lowest tier so background hums never evict combat one-shots;
	// entity loops and one-shots share tier 1 and compete by attenuated loudness.
	if ( slot.isListener )
		return 3;
	if ( slot.isVoice )
		return 2;
	if ( slot.isAmbientLoop )
		return 0;
	return 1;
}

void ResetSlotToIdle( PoolSlot &slot )
{
	if ( slot.source )
	{
		alSourceStop( slot.source );
		alSourcei( slot.source, AL_BUFFER, 0 );
		if ( g_efx.available )
		{
			alSourcei( slot.source, AL_DIRECT_FILTER, AL_FILTER_NULL );
			alSource3i( slot.source, AL_AUXILIARY_SEND_FILTER, AL_EFFECTSLOT_NULL, 0, AL_FILTER_NULL );
		}
		alSourcei( slot.source, AL_LOOPING, AL_FALSE );
		alSourcef( slot.source, AL_GAIN, 0.0f );
		alSourcei( slot.source, AL_SOURCE_RELATIVE, AL_FALSE );
		alSource3f( slot.source, AL_POSITION, 0.0f, 0.0f, 0.0f );
		alSource3f( slot.source, AL_VELOCITY, 0.0f, 0.0f, 0.0f );
		alSourcef( slot.source, AL_REFERENCE_DISTANCE, 1.0f );
		alSourcef( slot.source, AL_MAX_DISTANCE, 100.0f );
		alSourcef( slot.source, AL_ROLLOFF_FACTOR, 1.0f );
	}
	slot.buffer        = 0;
	slot.tag           = 0;
	slot.stamp         = 0;
	slot.entityNum     = -1;
	slot.channel       = 0;
	slot.pos[0] = slot.pos[1] = slot.pos[2] = 0.0f;
	slot.refDist       = 256.0f;
	slot.maxDist       = 1506.0f;
	slot.baseGain      = 0.0f;
	slot.active        = false;
	slot.pausedByFocus = false;
	slot.pausedByWorld = false;
	slot.relative      = false;
	slot.looping       = false;
	slot.isVoice       = false;
	slot.isListener    = false;
	slot.fixedOrigin   = true;
	slot.isAmbientLoop = false;
	slot.sendReverb    = true;
	slot.bypassHelmetFilter = false;
	slot.touched       = false;
}

void SetupStreamSource2D( ALuint src )
{
	alSourcei( src, AL_SOURCE_RELATIVE, AL_TRUE );
	alSource3f( src, AL_POSITION, 0.0f, 0.0f, 0.0f );
	alSource3f( src, AL_VELOCITY, 0.0f, 0.0f, 0.0f );
	alSourcef( src, AL_ROLLOFF_FACTOR, 0.0f );
	alSourcef( src, AL_GAIN, 1.0f );
	if ( g_info.directChannels )
		alSourcei( src, AL_DIRECT_CHANNELS_SOFT, AL_TRUE );
}

void PumpMusicStream( MusicStream &m )
{
	if ( !m.source || !m.cb || m.paused || !g_active )
		return;

	ALint processed = 0;
	alGetSourcei( m.source, AL_BUFFERS_PROCESSED, &processed );
	if ( CheckAlError( "PumpMusicStream(PROCESSED)" ) && processed > 0 )
	{
		while ( processed-- > 0 )
		{
			ALuint buf = 0;
			alSourceUnqueueBuffers( m.source, 1, &buf );
			if ( !CheckAlError( "PumpMusicStream(Unqueue)" ) || !buf )
				break;
			m.freeBuffers.push_back( buf );
		}
	}

	while ( !m.freeBuffers.empty() )
	{
		const int want = m.chunkFrames;
		if ( (int)m.scratch.size() < want * 2 )
			m.scratch.resize( (size_t)want * 2 );

		const int got = m.cb( m.scratch.data(), want, m.sampleRateHz, m.user );
		if ( got <= 0 )
			break;

		const int clamped = ( got > want ) ? want : got;
		const ALuint buf = m.freeBuffers.back();
		m.freeBuffers.pop_back();

		alBufferData( buf, AL_FORMAT_STEREO16, m.scratch.data(),
			clamped * 2 * (ALsizei)sizeof( int16_t ), m.sampleRateHz );
		if ( !CheckAlError( "PumpMusicStream(BufferData)" ) )
		{
			m.freeBuffers.push_back( buf );
			break;
		}
		alSourceQueueBuffers( m.source, 1, &buf );
		if ( !CheckAlError( "PumpMusicStream(Queue)" ) )
		{
			m.freeBuffers.push_back( buf );
			break;
		}
		g_stats.musicRefills++;
	}

	ALint queued = 0;
	alGetSourcei( m.source, AL_BUFFERS_QUEUED, &queued );
	if ( queued > 0 )
	{
		ALint state = AL_INITIAL;
		alGetSourcei( m.source, AL_SOURCE_STATE, &state );
		if ( CheckAlError( "PumpMusicStream(STATE)" ) && state != AL_PLAYING )
		{
			if ( m.started && state == AL_STOPPED )
				g_stats.musicUnderruns++;
			alSourcePlay( m.source );
			CheckAlError( "PumpMusicStream(Play)" );
			m.started = true;
		}
	}
}

void ReclaimRawBuffers()
{
	if ( !g_raw.source )
		return;
	ALint processed = 0;
	alGetSourcei( g_raw.source, AL_BUFFERS_PROCESSED, &processed );
	if ( !CheckAlError( "ReclaimRawBuffers(PROCESSED)" ) || processed <= 0 )
		return;
	while ( processed-- > 0 )
	{
		ALuint buf = 0;
		alSourceUnqueueBuffers( g_raw.source, 1, &buf );
		if ( !CheckAlError( "ReclaimRawBuffers(Unqueue)" ) || !buf )
			break;
		g_raw.freeBuffers.push_back( buf );
	}
}

void FillCinStreamBuffers( CinStream &c )
{
	while ( !c.freeBuffers.empty() && !c.eos && c.cb )
	{
		const int want = c.chunkFrames;
		if ( (int)c.scratch.size() < want * 2 )
			c.scratch.resize( (size_t)want * 2 );

		const int got = c.cb( c.scratch.data(), want, c.sampleRateHz, c.user );
		if ( got <= 0 )
		{
			c.eos = true;
			break;
		}

		const int clamped = ( got > want ) ? want : got;
		const ALuint buf = c.freeBuffers.back();
		c.freeBuffers.pop_back();

		alBufferData( buf, AL_FORMAT_STEREO16, c.scratch.data(),
			clamped * 2 * (ALsizei)sizeof( int16_t ), c.sampleRateHz );
		if ( !CheckAlError( "FillCinStreamBuffers(BufferData)" ) )
		{
			c.freeBuffers.push_back( buf );
			break;
		}
		alSourceQueueBuffers( c.source, 1, &buf );
		if ( !CheckAlError( "FillCinStreamBuffers(Queue)" ) )
		{
			c.freeBuffers.push_back( buf );
			break;
		}
		c.queuedFrames.push_back( clamped );
		c.totalQueuedFrames += clamped;
		if ( clamped < want )
		{
			c.eos = true;
		}
	}
}

void PumpCinStream( CinStream &c )
{
	if ( !c.source || !c.cb || !c.started || !g_active )
		return;

	ALint processed = 0;
	alGetSourcei( c.source, AL_BUFFERS_PROCESSED, &processed );
	if ( CheckAlError( "PumpCinStream(PROCESSED)" ) && processed > 0 )
	{
		while ( processed-- > 0 )
		{
			ALuint buf = 0;
			alSourceUnqueueBuffers( c.source, 1, &buf );
			if ( !CheckAlError( "PumpCinStream(Unqueue)" ) || !buf )
				break;
			c.freeBuffers.push_back( buf );
			if ( !c.queuedFrames.empty() )
			{
				c.processedFrames += c.queuedFrames.front();
				c.queuedFrames.erase( c.queuedFrames.begin() );
			}
		}
	}

	FillCinStreamBuffers( c );

	if ( !c.eos )
	{
		ALint queued = 0;
		alGetSourcei( c.source, AL_BUFFERS_QUEUED, &queued );
		if ( queued > 0 )
		{
			ALint state = AL_INITIAL;
			alGetSourcei( c.source, AL_SOURCE_STATE, &state );
			if ( CheckAlError( "PumpCinStream(STATE)" ) && state != AL_PLAYING )
			{
				alSourcePlay( c.source );
				CheckAlError( "PumpCinStream(Play)" );
			}
		}
	}
}

ALCdevice *OpenDeviceWithFallback( const char *name )
{
	ALCdevice *dev = alcOpenDevice( ( name && *name ) ? name : nullptr );
	if ( !dev && name && *name )
	{
		LogMsg( 1, "OpenAL: no device \"%s\", opening the default one\n", name );
		dev = alcOpenDevice( nullptr );
	}
	return dev;
}

} // namespace

bool Init( const InitConfig &cfg, DeviceInfo *outInfo )
{
	if ( g_initialized )
	{
		if ( outInfo )
			*outInfo = g_info;
		return true;
	}

	g_logFn = cfg.logFn;
	g_info  = {};
	g_stats = {};
	g_active = true;
	g_worldPaused = false;
	g_helmetFilter = false;
	g_playStamp = 0;
	g_listenerPos[0] = g_listenerPos[1] = g_listenerPos[2] = 0.0f;

	g_device = OpenDeviceWithFallback( cfg.deviceName );
	if ( !g_device )
	{
		LogMsg( 2, "OpenAL: could not open an output device\n" );
		return false;
	}

	std::vector<ALCint> attrs;
	if ( cfg.sampleRateHz > 0 )
	{
		attrs.push_back( ALC_FREQUENCY );
		attrs.push_back( cfg.sampleRateHz );
	}
	if ( alcIsExtensionPresent( g_device, "ALC_SOFT_HRTF" ) == ALC_TRUE )
	{
		attrs.push_back( ALC_HRTF_SOFT );
		attrs.push_back( ALC_FALSE );
	}
	if ( alcIsExtensionPresent( g_device, "ALC_SOFT_output_limiter" ) == ALC_TRUE )
	{
		attrs.push_back( ALC_OUTPUT_LIMITER_SOFT );
		attrs.push_back( ALC_TRUE );
	}
	const bool wantEfx = !cfg.disableEfx && ( alcIsExtensionPresent( g_device, "ALC_EXT_EFX" ) == ALC_TRUE );
	if ( wantEfx )
	{
		attrs.push_back( ALC_MAX_AUXILIARY_SENDS );
		attrs.push_back( 1 );
	}
	attrs.push_back( 0 );

	g_context = alcCreateContext( g_device, attrs.data() );
	if ( !g_context || alcMakeContextCurrent( g_context ) != ALC_TRUE )
	{
		LogMsg( 2, "OpenAL: could not create a context\n" );
		if ( g_context )
		{
			alcDestroyContext( g_context );
			g_context = nullptr;
		}
		alcCloseDevice( g_device );
		g_device = nullptr;
		return false;
	}

	// Clear any prior error before creating OpenAL objects (FND-125).
	alGetError();

	// Linear clamped matches DF3's attenuation curve and reaches 0 cleanly at maxDist.
	alDistanceModel( AL_LINEAR_DISTANCE_CLAMPED );
	alDopplerFactor( 0.0f );
	alListener3f( AL_POSITION, 0.0f, 0.0f, 0.0f );
	alListener3f( AL_VELOCITY, 0.0f, 0.0f, 0.0f );
	const ALfloat defaultOri[6] = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
	alListenerfv( AL_ORIENTATION, defaultOri );
	alListenerf( AL_GAIN, 1.0f );
	CheckAlError( "Init(listener)" );

	g_info.directChannels = ( alIsExtensionPresent( "AL_SOFT_direct_channels" ) == ALC_TRUE );
	g_info.efxAvailable   = wantEfx ? TryInitEfx() : false;

	ALCint deviceRate = 0, monoSources = 0, stereoSources = 0;
	alcGetIntegerv( g_device, ALC_FREQUENCY, 1, &deviceRate );
	alcGetIntegerv( g_device, ALC_MONO_SOURCES, 1, &monoSources );
	alcGetIntegerv( g_device, ALC_STEREO_SOURCES, 1, &stereoSources );

	// Create dedicated streaming sources first (2 music + 1 cinematic raw).
	for ( int i = 0; i < kMaxMusicStreams; i++ )
	{
		MusicStream &m = g_music[i];
		m = {};
		alGenSources( 1, &m.source );
		alGenBuffers( kMusicBuffers, m.buffers );
		if ( !CheckAlError( "Init(music stream)" ) || !m.source || !m.buffers[0] )
		{
			Shutdown();
			return false;
		}
		SetupStreamSource2D( m.source );
		m.freeBuffers.assign( m.buffers, m.buffers + kMusicBuffers );
	}

	g_raw = {};
	alGenSources( 1, &g_raw.source );
	if ( !CheckAlError( "Init(raw stream)" ) || !g_raw.source )
	{
		Shutdown();
		return false;
	}
	SetupStreamSource2D( g_raw.source );

	for ( int i = 0; i < kMaxCinStreams; i++ )
	{
		CinStream &c = g_cin[i];
		c = {};
		alGenSources( 1, &c.source );
		alGenBuffers( kCinBuffers, c.buffers );
		if ( !CheckAlError( "Init(cin stream)" ) || !c.source || !c.buffers[0] )
		{
			Shutdown();
			return false;
		}
		SetupStreamSource2D( c.source );
		c.freeBuffers.assign( c.buffers, c.buffers + kCinBuffers );
	}

	// Size the 3D source pool from device capabilities (AV spec 3.5).
	const int reserved = kMaxMusicStreams + kMaxCinStreams + 1;
	int reportedTotal = monoSources + stereoSources;
	if ( reportedTotal <= reserved )
		reportedTotal = 32 + reserved;
	int targetPool = reportedTotal - reserved;
	if ( cfg.maxPoolSources > 0 && targetPool > cfg.maxPoolSources )
		targetPool = cfg.maxPoolSources;
	if ( targetPool < 1 )
		targetPool = 1;

	g_pool.clear();
	g_pool.reserve( (size_t)targetPool );
	for ( int i = 0; i < targetPool; i++ )
	{
		ALuint src = 0;
		alGetError();
		alGenSources( 1, &src );
		if ( alGetError() != AL_NO_ERROR || !src )
			break;
		PoolSlot slot;
		slot.source = src;
		ResetSlotToIdle( slot );
		g_pool.push_back( slot );
	}
	if ( g_pool.empty() )
	{
		LogMsg( 2, "OpenAL: could not create any 3D sources\n" );
		Shutdown();
		return false;
	}

	const bool hasEnumAll = ( alcIsExtensionPresent( nullptr, "ALC_ENUMERATE_ALL_EXT" ) == ALC_TRUE );
	const ALCchar *devName = alcGetString( g_device, hasEnumAll ? ALC_ALL_DEVICES_SPECIFIER : ALC_DEVICE_SPECIFIER );
	if ( !devName || !*devName )
		devName = alcGetString( g_device, ALC_DEVICE_SPECIFIER );
	const ALchar  *renderer = alGetString( AL_RENDERER );
	const ALchar  *version  = alGetString( AL_VERSION );

	g_info.deviceName    = devName ? devName : "";
	g_info.renderer      = renderer ? renderer : "?";
	g_info.version       = version ? version : "?";
	g_info.sampleRateHz  = deviceRate > 0 ? deviceRate : ( cfg.sampleRateHz > 0 ? cfg.sampleRateHz : 48000 );
	g_info.poolSources   = (int)g_pool.size();
	g_info.monoSources   = monoSources;
	g_info.stereoSources = stereoSources;

	g_stats.poolCapacity = g_info.poolSources;
	g_initialized        = true;

	if ( outInfo )
		*outInfo = g_info;
	return true;
}

void Shutdown()
{
	if ( !g_initialized && !g_device && !g_context && g_pool.empty() && !g_raw.source )
		return;

	if ( g_context )
	{
		for ( PoolSlot &slot : g_pool )
		{
			if ( slot.source )
			{
				alSourceStop( slot.source );
				alSourcei( slot.source, AL_BUFFER, 0 );
				if ( g_efx.available )
				{
					alSourcei( slot.source, AL_DIRECT_FILTER, AL_FILTER_NULL );
					alSource3i( slot.source, AL_AUXILIARY_SEND_FILTER, AL_EFFECTSLOT_NULL, 0, AL_FILTER_NULL );
				}
				alDeleteSources( 1, &slot.source );
				slot.source = 0;
			}
		}
		g_pool.clear();

		ShutdownEfx();

		for ( int i = 0; i < kMaxMusicStreams; i++ )
		{
			MusicStream &m = g_music[i];
			if ( m.source )
			{
				alSourceStop( m.source );
				alSourcei( m.source, AL_BUFFER, 0 );
				alDeleteSources( 1, &m.source );
				m.source = 0;
			}
			if ( m.buffers[0] )
			{
				alDeleteBuffers( kMusicBuffers, m.buffers );
				std::memset( m.buffers, 0, sizeof( m.buffers ) );
			}
			m.freeBuffers.clear();
			m.scratch.clear();
			m.cb   = nullptr;
			m.user = nullptr;
			m.started = false;
		}

		if ( g_raw.source )
		{
			alSourceStop( g_raw.source );
			alSourcei( g_raw.source, AL_BUFFER, 0 );
			alDeleteSources( 1, &g_raw.source );
			g_raw.source = 0;
		}
		if ( !g_raw.allBuffers.empty() )
		{
			alDeleteBuffers( (ALsizei)g_raw.allBuffers.size(), g_raw.allBuffers.data() );
			g_raw.allBuffers.clear();
		}
		g_raw.freeBuffers.clear();

		for ( int i = 0; i < kMaxCinStreams; i++ )
		{
			CinStream &c = g_cin[i];
			if ( c.source )
			{
				alSourceStop( c.source );
				alSourcei( c.source, AL_BUFFER, 0 );
				alDeleteSources( 1, &c.source );
				c.source = 0;
			}
			if ( c.buffers[0] )
			{
				alDeleteBuffers( kCinBuffers, c.buffers );
				std::memset( c.buffers, 0, sizeof( c.buffers ) );
			}
			c.freeBuffers.clear();
			c.queuedFrames.clear();
			c.scratch.clear();
			c.cb                = nullptr;
			c.user              = nullptr;
			c.processedFrames   = 0;
			c.totalQueuedFrames = 0;
			c.started           = false;
			c.eos               = false;
			c.pausedByFocus     = false;
		}

		alcMakeContextCurrent( nullptr );
		alcDestroyContext( g_context );
		g_context = nullptr;
	}

	if ( g_device )
	{
		alcCloseDevice( g_device );
		g_device = nullptr;
	}

	g_initialized = false;
	g_active      = true;
	g_worldPaused = false;
	g_helmetFilter = false;
}

bool IsInitialized() { return g_initialized; }
DeviceInfo GetDeviceInfo() { return g_info; }

Stats GetStats()
{
	Stats s = g_stats;
	int activeCount = 0;
	for ( const PoolSlot &slot : g_pool )
	{
		if ( slot.active )
			activeCount++;
	}
	s.poolActive = activeCount;
	return s;
}

std::vector<std::string> ListOutputDevices()
{
	std::vector<std::string> out;
	const bool all = ( alcIsExtensionPresent( nullptr, "ALC_ENUMERATE_ALL_EXT" ) == ALC_TRUE );
	const ALCchar *list = alcGetString( nullptr, all ? ALC_ALL_DEVICES_SPECIFIER : ALC_DEVICE_SPECIFIER );
	for ( const ALCchar *name = list; name && *name; name += std::strlen( name ) + 1 )
		out.emplace_back( name );
	return out;
}

void SetActive( bool active )
{
	if ( !g_initialized || g_active == active )
		return;
	g_active = active;

	if ( !active )
	{
		for ( PoolSlot &slot : g_pool )
		{
			if ( !slot.active || !slot.source )
				continue;
			ALint st = AL_STOPPED;
			alGetSourcei( slot.source, AL_SOURCE_STATE, &st );
			if ( st == AL_PLAYING )
			{
				alSourcePause( slot.source );
				slot.pausedByFocus = true;
			}
		}
		for ( int i = 0; i < kMaxMusicStreams; i++ )
		{
			MusicStream &m = g_music[i];
			if ( !m.source )
				continue;
			ALint st = AL_STOPPED;
			alGetSourcei( m.source, AL_SOURCE_STATE, &st );
			if ( st == AL_PLAYING )
			{
				alSourcePause( m.source );
				m.pausedByFocus = true;
			}
		}
		if ( g_raw.source )
		{
			ALint st = AL_STOPPED;
			alGetSourcei( g_raw.source, AL_SOURCE_STATE, &st );
			if ( st == AL_PLAYING )
			{
				alSourcePause( g_raw.source );
				g_raw.pausedByFocus = true;
			}
		}
		for ( int i = 0; i < kMaxCinStreams; i++ )
		{
			CinStream &c = g_cin[i];
			if ( !c.source )
				continue;
			ALint st = AL_STOPPED;
			alGetSourcei( c.source, AL_SOURCE_STATE, &st );
			if ( st == AL_PLAYING )
			{
				alSourcePause( c.source );
				c.pausedByFocus = true;
			}
		}
	}
	else
	{
		for ( PoolSlot &slot : g_pool )
		{
			if ( slot.active && slot.pausedByFocus && !slot.pausedByWorld && slot.source )
			{
				alSourcePlay( slot.source );
			}
			slot.pausedByFocus = false;
		}
		for ( int i = 0; i < kMaxMusicStreams; i++ )
		{
			MusicStream &m = g_music[i];
			if ( m.pausedByFocus && !m.paused && m.source )
			{
				alSourcePlay( m.source );
			}
			m.pausedByFocus = false;
		}
		if ( g_raw.pausedByFocus && g_raw.source )
		{
			alSourcePlay( g_raw.source );
		}
		g_raw.pausedByFocus = false;

		ALuint cinResume[kMaxCinStreams] = {};
		ALsizei cinCount = 0;
		for ( int i = 0; i < kMaxCinStreams; i++ )
		{
			CinStream &c = g_cin[i];
			if ( c.pausedByFocus && c.source )
			{
				cinResume[cinCount++] = c.source;
			}
			c.pausedByFocus = false;
		}
		if ( cinCount > 0 )
		{
			alSourcePlayv( cinCount, cinResume );
		}
	}
	CheckAlError( active ? "SetActive(true)" : "SetActive(false)" );
}

bool IsActive() { return g_active; }

void SetWorldPaused( bool paused )
{
	if ( !g_initialized || g_worldPaused == paused )
		return;
	g_worldPaused = paused;

	if ( paused )
	{
		for ( PoolSlot &slot : g_pool )
		{
			if ( !slot.active || !slot.source )
				continue;
			// Keep non-diegetic UI click/hover sounds playable over the pause menu.
			if ( slot.relative && !slot.sendReverb )
				continue;
			ALint st = AL_STOPPED;
			alGetSourcei( slot.source, AL_SOURCE_STATE, &st );
			if ( st == AL_PLAYING )
			{
				alSourcePause( slot.source );
				slot.pausedByWorld = true;
			}
		}
	}
	else
	{
		for ( PoolSlot &slot : g_pool )
		{
			if ( slot.active && slot.pausedByWorld && slot.source )
			{
				if ( g_active )
					alSourcePlay( slot.source );
				else
					slot.pausedByFocus = true;
			}
			slot.pausedByWorld = false;
		}
	}
	CheckAlError( paused ? "SetWorldPaused(true)" : "SetWorldPaused(false)" );
}

void SetListener( const float pos[3], const float forward[3], const float up[3] )
{
	if ( !g_initialized || !pos || !forward || !up )
		return;

	g_listenerPos[0] = pos[0];
	g_listenerPos[1] = pos[1];
	g_listenerPos[2] = pos[2];

	alListener3f( AL_POSITION,
		pos[0] * kMetresPerUnit, pos[1] * kMetresPerUnit, pos[2] * kMetresPerUnit );
	alListener3f( AL_VELOCITY, 0.0f, 0.0f, 0.0f );

	// Both DF3 (X-fwd, Y-left, Z-up) and OpenAL are right-handed: cross(fwd, up) = right.
	const ALfloat ori[6] = {
		forward[0], forward[1], forward[2],
		up[0],      up[1],      up[2]
	};
	alListenerfv( AL_ORIENTATION, ori );
	CheckAlError( "SetListener" );
}

uint32_t CreateBufferMono16( const int16_t *pcm, int numFrames, int sampleRateHz )
{
	if ( !g_initialized || !pcm || numFrames <= 0 || sampleRateHz <= 0 )
		return 0;

	ALuint buf = 0;
	alGenBuffers( 1, &buf );
	if ( !CheckAlError( "CreateBufferMono16(Gen)" ) || !buf )
		return 0;

	alBufferData( buf, AL_FORMAT_MONO16, pcm,
		numFrames * (ALsizei)sizeof( int16_t ), sampleRateHz );
	if ( !CheckAlError( "CreateBufferMono16(Data)" ) )
	{
		alDeleteBuffers( 1, &buf );
		return 0;
	}
	return (uint32_t)buf;
}

void DeleteBuffer( uint32_t buffer )
{
	if ( !g_initialized || !buffer )
		return;

	// Detach from any pool source first so alDeleteBuffers never fails AL_INVALID_OPERATION.
	for ( PoolSlot &slot : g_pool )
	{
		if ( slot.buffer == buffer )
			ResetSlotToIdle( slot );
	}
	ALuint buf = (ALuint)buffer;
	alDeleteBuffers( 1, &buf );
	CheckAlError( "DeleteBuffer" );
}

bool IsBufferInUse( uint32_t buffer )
{
	if ( !g_initialized || !buffer )
		return false;
	for ( const PoolSlot &slot : g_pool )
	{
		if ( slot.active && slot.buffer == buffer )
			return true;
	}
	return false;
}

void ReclaimStoppedSources()
{
	if ( !g_initialized )
		return;
	for ( PoolSlot &slot : g_pool )
	{
		if ( !slot.active || slot.pausedByFocus || slot.pausedByWorld )
			continue;
		ALint state = AL_STOPPED;
		alGetSourcei( slot.source, AL_SOURCE_STATE, &state );
		if ( state == AL_STOPPED || state == AL_INITIAL )
		{
			ResetSlotToIdle( slot );
		}
	}
}

int PlaySource( const PlayParams &params, StompPredicate stomp )
{
	if ( !g_initialized || !params.buffer || g_pool.empty() )
		return -1;

	ReclaimStoppedSources();

	int chosen = -1;

	// Pass 1: channel stomp on same entity (for non-looping one-shots when requested).
	if ( stomp && !params.looping )
	{
		for ( int i = 0; i < (int)g_pool.size(); i++ )
		{
			const PoolSlot &slot = g_pool[i];
			if ( slot.active && !slot.looping && slot.entityNum == params.entityNum
				&& stomp( slot.channel, params.channel ) )
			{
				chosen = i;
				break;
			}
		}
	}

	// Pass 2: first free slot.
	if ( chosen < 0 )
	{
		for ( int i = 0; i < (int)g_pool.size(); i++ )
		{
			if ( !g_pool[i].active )
			{
				chosen = i;
				break;
			}
		}
	}

	// Pass 3: pool full -- evict lowest-priority, quietest/farthest, oldest slot (AV spec 3.5).
	if ( chosen < 0 )
	{
		int      bestTier  = 99;
		float    bestLoud  = 1e9f;
		uint64_t bestStamp = UINT64_MAX;
		for ( int i = 0; i < (int)g_pool.size(); i++ )
		{
			const PoolSlot &slot = g_pool[i];
			if ( slot.isListener && !params.isListener )
				continue;
			const int   tier = SlotPriorityTier( slot );
			const float loud = slot.baseGain * EstimateAttenuation( slot );
			const bool better =
				( tier < bestTier ) ||
				( tier == bestTier && loud < bestLoud - 0.01f ) ||
				( tier == bestTier && std::fabs( loud - bestLoud ) <= 0.01f && slot.stamp < bestStamp );
			if ( better )
			{
				bestTier  = tier;
				bestLoud  = loud;
				bestStamp = slot.stamp;
				chosen    = i;
			}
		}
		if ( chosen < 0 )
			return -1;
		g_stats.totalEvicted++;
	}

	PoolSlot &slot = g_pool[chosen];
	ResetSlotToIdle( slot );

	slot.buffer        = (ALuint)params.buffer;
	slot.tag           = params.tag;
	slot.stamp         = ++g_playStamp;
	slot.entityNum     = params.entityNum;
	slot.channel       = params.channel;
	slot.pos[0]        = params.pos[0];
	slot.pos[1]        = params.pos[1];
	slot.pos[2]        = params.pos[2];
	slot.refDist       = params.refDist;
	slot.maxDist       = params.maxDist;
	slot.baseGain      = ClampGain( params.gain );
	slot.active        = true;
	slot.pausedByFocus = false;
	slot.pausedByWorld = false;
	slot.relative      = params.relative;
	slot.looping       = params.looping;
	slot.isVoice       = params.isVoice;
	slot.isListener    = params.isListener;
	slot.fixedOrigin   = params.fixedOrigin;
	slot.isAmbientLoop = params.isAmbientLoop;
	slot.sendReverb    = params.sendReverb;
	slot.bypassHelmetFilter = params.bypassHelmetFilter;
	slot.touched       = true;

	alSourcei( slot.source, AL_BUFFER, (ALint)slot.buffer );
	alSourcei( slot.source, AL_LOOPING, slot.looping ? AL_TRUE : AL_FALSE );
	alSourcef( slot.source, AL_GAIN, slot.baseGain );

	if ( slot.relative )
	{
		alSourcei( slot.source, AL_SOURCE_RELATIVE, AL_TRUE );
		alSource3f( slot.source, AL_POSITION, 0.0f, 0.0f, 0.0f );
		alSourcef( slot.source, AL_ROLLOFF_FACTOR, 0.0f );
	}
	else
	{
		const float refM = std::max( 0.001f, slot.refDist * kMetresPerUnit );
		const float maxM = std::max( refM, slot.maxDist * kMetresPerUnit );
		const float rolloff = ( maxM > refM ) ? 1.0f : 0.0f;
		alSourcei( slot.source, AL_SOURCE_RELATIVE, AL_FALSE );
		alSource3f( slot.source, AL_POSITION,
			slot.pos[0] * kMetresPerUnit, slot.pos[1] * kMetresPerUnit, slot.pos[2] * kMetresPerUnit );
		alSourcef( slot.source, AL_REFERENCE_DISTANCE, refM );
		alSourcef( slot.source, AL_MAX_DISTANCE, maxM );
		alSourcef( slot.source, AL_ROLLOFF_FACTOR, rolloff );
	}

	if ( g_efx.available )
	{
		if ( g_efx.filterAvailable )
		{
			ApplyHelmetFilterToSlot( slot );
		}
		else
		{
			const ALint auxSlot = slot.sendReverb ? (ALint)g_efx.slot : AL_EFFECTSLOT_NULL;
			alSource3i( slot.source, AL_AUXILIARY_SEND_FILTER, auxSlot, 0, AL_FILTER_NULL );
		}
	}

	const bool isLocalUi = ( slot.relative && !slot.sendReverb );
	if ( g_worldPaused && !isLocalUi )
	{
		slot.pausedByWorld = true;
	}
	else if ( g_active )
	{
		alSourcePlay( slot.source );
	}
	else
	{
		slot.pausedByFocus = true;
	}
	if ( !CheckAlError( "PlaySource" ) )
	{
		ResetSlotToIdle( slot );
		return -1;
	}

	g_stats.totalPlayed++;
	return chosen;
}

void UpdateSourcePosition( int slotIdx, const float pos[3] )
{
	if ( !g_initialized || slotIdx < 0 || slotIdx >= (int)g_pool.size() || !pos )
		return;
	PoolSlot &slot = g_pool[slotIdx];
	if ( !slot.active || slot.relative )
		return;
	slot.pos[0] = pos[0];
	slot.pos[1] = pos[1];
	slot.pos[2] = pos[2];
	alSource3f( slot.source, AL_POSITION,
		pos[0] * kMetresPerUnit, pos[1] * kMetresPerUnit, pos[2] * kMetresPerUnit );
}

void UpdateSourceGain( int slotIdx, float gain )
{
	if ( !g_initialized || slotIdx < 0 || slotIdx >= (int)g_pool.size() )
		return;
	PoolSlot &slot = g_pool[slotIdx];
	if ( !slot.active )
		return;
	const float clamped = ClampGain( gain );
	if ( std::fabs( clamped - slot.baseGain ) > 1e-4f )
	{
		slot.baseGain = clamped;
		alSourcef( slot.source, AL_GAIN, clamped );
	}
}

void StopSource( int slotIdx )
{
	if ( !g_initialized || slotIdx < 0 || slotIdx >= (int)g_pool.size() )
		return;
	if ( g_pool[slotIdx].active )
		ResetSlotToIdle( g_pool[slotIdx] );
}

void StopAllPoolSources()
{
	if ( !g_initialized )
		return;
	for ( PoolSlot &slot : g_pool )
	{
		if ( slot.active )
			ResetSlotToIdle( slot );
	}
}

void StopSourcesWithTag( uint32_t tag )
{
	if ( !g_initialized )
		return;
	for ( PoolSlot &slot : g_pool )
	{
		if ( slot.active && slot.tag == tag )
			ResetSlotToIdle( slot );
	}
}

int PoolCapacity() { return (int)g_pool.size(); }

bool IsSlotActive( int slot )
{
	return slot >= 0 && slot < (int)g_pool.size() && g_pool[slot].active;
}
bool IsSlotLooping( int slot )
{
	return slot >= 0 && slot < (int)g_pool.size() && g_pool[slot].looping;
}
bool IsSlotAmbientLoop( int slot )
{
	return slot >= 0 && slot < (int)g_pool.size() && g_pool[slot].isAmbientLoop;
}
bool IsSlotRelative( int slot )
{
	return slot >= 0 && slot < (int)g_pool.size() && g_pool[slot].relative;
}
bool IsSlotFixedOrigin( int slot )
{
	return slot >= 0 && slot < (int)g_pool.size() && g_pool[slot].fixedOrigin;
}
bool IsSlotVoice( int slot )
{
	return slot >= 0 && slot < (int)g_pool.size() && g_pool[slot].isVoice;
}
int GetSlotEntity( int slot )
{
	return ( slot >= 0 && slot < (int)g_pool.size() ) ? g_pool[slot].entityNum : -1;
}
int GetSlotChannel( int slot )
{
	return ( slot >= 0 && slot < (int)g_pool.size() ) ? g_pool[slot].channel : 0;
}
uint32_t GetSlotTag( int slot )
{
	return ( slot >= 0 && slot < (int)g_pool.size() ) ? g_pool[slot].tag : 0;
}
uint32_t GetSlotBuffer( int slot )
{
	return ( slot >= 0 && slot < (int)g_pool.size() ) ? g_pool[slot].buffer : 0;
}
float GetSlotBaseGain( int slot )
{
	return ( slot >= 0 && slot < (int)g_pool.size() ) ? g_pool[slot].baseGain : 0.0f;
}
void GetSlotPosition( int slot, float outPos[3] )
{
	if ( !outPos )
		return;
	if ( slot >= 0 && slot < (int)g_pool.size() )
	{
		outPos[0] = g_pool[slot].pos[0];
		outPos[1] = g_pool[slot].pos[1];
		outPos[2] = g_pool[slot].pos[2];
	}
	else
	{
		outPos[0] = outPos[1] = outPos[2] = 0.0f;
	}
}
void SetSlotTouched( int slot, bool touched )
{
	if ( slot >= 0 && slot < (int)g_pool.size() )
		g_pool[slot].touched = touched;
}
bool GetSlotTouched( int slot )
{
	return slot >= 0 && slot < (int)g_pool.size() && g_pool[slot].touched;
}

bool SetMusicCallback( int streamIdx, MusicPcmCallback cb, void *user, int sampleRateHz, int chunkFrames )
{
	if ( !g_initialized || streamIdx < 0 || streamIdx >= kMaxMusicStreams )
		return false;

	MusicStream &m = g_music[streamIdx];
	FlushMusicStream( streamIdx );

	m.cb           = cb;
	m.user         = user;
	m.sampleRateHz = sampleRateHz > 0 ? sampleRateHz : 48000;
	m.chunkFrames  = std::clamp( chunkFrames, 256, 8192 );
	m.paused       = false;
	m.started      = false;

	if ( m.cb )
	{
		alSourcef( m.source, AL_GAIN, ClampGain( m.gain ) );
		PumpMusicStream( m );
	}
	return true;
}

void ClearMusicCallback( int streamIdx )
{
	if ( !g_initialized || streamIdx < 0 || streamIdx >= kMaxMusicStreams )
		return;
	FlushMusicStream( streamIdx );
	g_music[streamIdx].cb     = nullptr;
	g_music[streamIdx].user   = nullptr;
	g_music[streamIdx].paused = false;
}

void SetMusicGain( int streamIdx, float gain )
{
	if ( !g_initialized || streamIdx < 0 || streamIdx >= kMaxMusicStreams )
		return;
	MusicStream &m = g_music[streamIdx];
	m.gain = ClampGain( gain );
	if ( m.source )
		alSourcef( m.source, AL_GAIN, m.gain );
}

void SetMusicPaused( int streamIdx, bool paused )
{
	if ( !g_initialized || streamIdx < 0 || streamIdx >= kMaxMusicStreams )
		return;
	MusicStream &m = g_music[streamIdx];
	if ( m.paused == paused )
		return;
	m.paused = paused;
	if ( !m.source )
		return;
	if ( paused )
	{
		ALint st = AL_STOPPED;
		alGetSourcei( m.source, AL_SOURCE_STATE, &st );
		if ( st == AL_PLAYING )
			alSourcePause( m.source );
	}
	else if ( g_active )
	{
		ALint queued = 0;
		alGetSourcei( m.source, AL_BUFFERS_QUEUED, &queued );
		if ( queued > 0 )
			alSourcePlay( m.source );
	}
	CheckAlError( "SetMusicPaused" );
}

void FlushMusicStream( int streamIdx )
{
	if ( !g_initialized || streamIdx < 0 || streamIdx >= kMaxMusicStreams )
		return;
	MusicStream &m = g_music[streamIdx];
	if ( m.source )
	{
		alSourceStop( m.source );
		alSourcei( m.source, AL_BUFFER, 0 );
		CheckAlError( "FlushMusicStream" );
	}
	m.freeBuffers.assign( m.buffers, m.buffers + kMusicBuffers );
	m.pausedByFocus = false;
	m.started       = false;
}

bool PushRawSamples( const void *data, int numFrames, int sampleRateHz,
	int widthBytes, int channels, float gain )
{
	if ( !g_initialized || !g_raw.source || !data || numFrames <= 0 || sampleRateHz <= 0 )
		return false;

	ALenum format = 0;
	if ( channels == 1 && widthBytes == 1 )      format = AL_FORMAT_MONO8;
	else if ( channels == 1 && widthBytes == 2 ) format = AL_FORMAT_MONO16;
	else if ( channels == 2 && widthBytes == 1 ) format = AL_FORMAT_STEREO8;
	else if ( channels == 2 && widthBytes == 2 ) format = AL_FORMAT_STEREO16;
	else return false;

	// OpenAL forbids queueing buffers with a different format or sample rate
	// onto a source that still holds queued buffers of another format.
	if ( g_raw.currentFormat != 0
		&& ( g_raw.currentFormat != format || g_raw.currentRate != sampleRateHz ) )
	{
		ResetRawStream();
	}

	ReclaimRawBuffers();

	ALuint buf = 0;
	if ( !g_raw.freeBuffers.empty() )
	{
		buf = g_raw.freeBuffers.back();
		g_raw.freeBuffers.pop_back();
	}
	else if ( (int)g_raw.allBuffers.size() < kMaxRawBuffers )
	{
		alGenBuffers( 1, &buf );
		if ( !CheckAlError( "PushRawSamples(Gen)" ) || !buf )
			return false;
		g_raw.allBuffers.push_back( buf );
	}
	else
	{
		return false; // raw queue cap reached
	}

	const ALsizei bytes = numFrames * widthBytes * channels;
	alBufferData( buf, format, data, bytes, sampleRateHz );
	if ( !CheckAlError( "PushRawSamples(BufferData)" ) )
	{
		g_raw.freeBuffers.push_back( buf );
		return false;
	}

	alSourcef( g_raw.source, AL_GAIN, ClampGain( gain ) );
	alSourceQueueBuffers( g_raw.source, 1, &buf );
	if ( !CheckAlError( "PushRawSamples(Queue)" ) )
	{
		g_raw.freeBuffers.push_back( buf );
		return false;
	}

	g_raw.currentFormat = format;
	g_raw.currentRate   = sampleRateHz;
	g_stats.rawQueued++;
	if ( g_active )
	{
		ALint state = AL_INITIAL;
		alGetSourcei( g_raw.source, AL_SOURCE_STATE, &state );
		if ( state != AL_PLAYING )
		{
			alSourcePlay( g_raw.source );
			CheckAlError( "PushRawSamples(Play)" );
		}
	}
	else
	{
		g_raw.pausedByFocus = true;
	}
	return true;
}

void ResetRawStream()
{
	if ( !g_initialized || !g_raw.source )
		return;
	alSourceStop( g_raw.source );
	alSourcei( g_raw.source, AL_BUFFER, 0 );
	CheckAlError( "ResetRawStream" );
	g_raw.freeBuffers   = g_raw.allBuffers;
	g_raw.currentFormat = 0;
	g_raw.currentRate   = 0;
	g_raw.pausedByFocus = false;
}

void SetReverbPreset( ReverbPreset preset, float wetGain, float transitionSec )
{
	const float clampedWet = ( preset == ReverbPreset::None ) ? 0.0f : std::clamp( wetGain, 0.0f, 1.0f );
	const bool presetChanged = ( preset != g_efx.targetPreset );
	const bool wetChanged    = ( std::fabs( clampedWet - g_efx.targetWet ) > 1e-3f );

	g_efx.targetPreset = preset;
	if ( !g_initialized || !g_efx.available )
	{
		g_efx.targetWet = clampedWet;
		return;
	}
	if ( !presetChanged && !wetChanged )
		return;

	const EFXEAXREVERBPROPERTIES nextProps = ( preset == ReverbPreset::None )
		? g_efx.curProps : PresetToEfxProps( preset );

	if ( transitionSec <= 0.0f )
	{
		g_efx.curProps      = nextProps;
		g_efx.targetProps   = nextProps;
		g_efx.curWet        = clampedWet;
		g_efx.targetWet     = clampedWet;
		g_efx.blending      = false;
		g_efx.blendElapsed  = 0.0f;
		g_efx.blendDuration = 0.0f;
		UploadEfxProps( g_efx.curProps, g_efx.curWet );
		return;
	}

	// If waking up from completely dry (wet == 0), snap preset parameters first
	// so we fade wet gain into the new room cleanly without morphing from stale room.
	if ( g_efx.curWet <= 1e-4f && preset != ReverbPreset::None )
		g_efx.curProps = nextProps;

	g_efx.startProps    = g_efx.curProps;
	g_efx.targetProps   = nextProps;
	g_efx.startWet      = g_efx.curWet;
	g_efx.targetWet     = clampedWet;
	g_efx.blendElapsed  = 0.0f;
	g_efx.blendDuration = transitionSec;
	g_efx.blending      = true;
}

ReverbPreset GetReverbPreset()
{
	return g_efx.targetPreset;
}

bool IsEfxActive()
{
	return g_initialized && g_efx.available;
}

void SetHelmetFilter( bool active )
{
	if ( g_helmetFilter == active )
		return;
	g_helmetFilter = active;
	if ( !g_initialized || !g_efx.available || !g_efx.filterAvailable )
		return;
	for ( const PoolSlot &slot : g_pool )
	{
		if ( slot.active )
			ApplyHelmetFilterToSlot( slot );
	}
	CheckAlError( "SetHelmetFilter" );
}

bool IsHelmetFilterActive()
{
	return g_helmetFilter;
}

void Update( float dtSeconds )
{
	if ( !g_initialized )
		return;
	g_stats.updateTicks++;
	ReclaimStoppedSources();
	for ( int i = 0; i < kMaxMusicStreams; i++ )
	{
		PumpMusicStream( g_music[i] );
	}
	for ( int i = 0; i < kMaxCinStreams; i++ )
	{
		PumpCinStream( g_cin[i] );
	}
	ReclaimRawBuffers();
	StepEfxTransition( dtSeconds );
}

bool PrepareCinStream( int streamIdx, MusicPcmCallback cb, void *user,
	int sampleRateHz, float gain, int chunkFrames )
{
	if ( !g_initialized || streamIdx < 0 || streamIdx >= kMaxCinStreams || !cb )
		return false;

	ClearCinStream( streamIdx );
	CinStream &c = g_cin[streamIdx];
	c.cb                = cb;
	c.user              = user;
	c.sampleRateHz      = sampleRateHz > 0 ? sampleRateHz : 48000;
	c.chunkFrames       = std::clamp( chunkFrames, 256, 8192 );
	c.gain              = ClampGain( gain );
	c.processedFrames   = 0;
	c.totalQueuedFrames = 0;
	c.started           = false;
	c.eos               = false;
	c.pausedByFocus     = false;

	alSourcef( c.source, AL_GAIN, c.gain );
	FillCinStreamBuffers( c );

	ALint queued = 0;
	alGetSourcei( c.source, AL_BUFFERS_QUEUED, &queued );
	if ( queued <= 0 )
	{
		ClearCinStream( streamIdx );
		return false;
	}
	return true;
}

void StartPreparedCinStreams()
{
	if ( !g_initialized )
		return;
	ALuint toPlay[kMaxCinStreams] = {};
	ALsizei count = 0;
	for ( int i = 0; i < kMaxCinStreams; i++ )
	{
		CinStream &c = g_cin[i];
		if ( !c.source || !c.cb || c.started )
			continue;
		ALint queued = 0;
		alGetSourcei( c.source, AL_BUFFERS_QUEUED, &queued );
		if ( queued > 0 )
		{
			c.started = true;
			if ( g_active )
			{
				toPlay[count++] = c.source;
			}
			else
			{
				c.pausedByFocus = true;
			}
		}
	}
	if ( count > 0 )
	{
		alSourcePlayv( count, toPlay );
		CheckAlError( "StartPreparedCinStreams(alSourcePlayv)" );
	}
}

void ClearCinStream( int streamIdx )
{
	if ( !g_initialized || streamIdx < 0 || streamIdx >= kMaxCinStreams )
		return;
	CinStream &c = g_cin[streamIdx];
	if ( c.source )
	{
		alSourceStop( c.source );
		alSourcei( c.source, AL_BUFFER, 0 );
		CheckAlError( "ClearCinStream" );
	}
	c.freeBuffers.assign( c.buffers, c.buffers + kCinBuffers );
	c.queuedFrames.clear();
	c.cb                = nullptr;
	c.user              = nullptr;
	c.processedFrames   = 0;
	c.totalQueuedFrames = 0;
	c.started           = false;
	c.eos               = false;
	c.pausedByFocus     = false;
}

void StopAllCinStreams()
{
	for ( int i = 0; i < kMaxCinStreams; i++ )
	{
		ClearCinStream( i );
	}
}

void SetCinGain( int streamIdx, float gain )
{
	if ( !g_initialized || streamIdx < 0 || streamIdx >= kMaxCinStreams )
		return;
	CinStream &c = g_cin[streamIdx];
	c.gain = ClampGain( gain );
	if ( c.source )
		alSourcef( c.source, AL_GAIN, c.gain );
}

bool IsCinStreamActive( int streamIdx )
{
	if ( !g_initialized || streamIdx < 0 || streamIdx >= kMaxCinStreams )
		return false;
	const CinStream &c = g_cin[streamIdx];
	if ( !c.source || !c.cb || !c.started )
		return false;
	if ( !c.eos )
		return true;
	ALint st = AL_STOPPED;
	alGetSourcei( c.source, AL_SOURCE_STATE, &st );
	return ( st == AL_PLAYING || st == AL_PAUSED );
}

int64_t GetCinStreamTimeUs( int streamIdx )
{
	if ( !g_initialized || streamIdx < 0 || streamIdx >= kMaxCinStreams )
		return -1;
	const CinStream &c = g_cin[streamIdx];
	if ( !c.source || !c.cb || !c.started || c.sampleRateHz <= 0 )
		return -1;

	ALint st = AL_STOPPED;
	alGetSourcei( c.source, AL_SOURCE_STATE, &st );
	if ( st == AL_PLAYING || st == AL_PAUSED )
	{
		ALint sampleOff = 0;
		alGetSourcei( c.source, AL_SAMPLE_OFFSET, &sampleOff );
		const int64_t frames = c.processedFrames + static_cast<int64_t>( sampleOff > 0 ? sampleOff : 0 );
		return ( frames * 1000000LL ) / static_cast<int64_t>( c.sampleRateHz );
	}
	if ( c.eos )
	{
		return ( c.totalQueuedFrames * 1000000LL ) / static_cast<int64_t>( c.sampleRateHz );
	}
	return ( c.processedFrames * 1000000LL ) / static_cast<int64_t>( c.sampleRateHz );
}

} // namespace df3::al
