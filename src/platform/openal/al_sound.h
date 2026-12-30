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

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "platform/openal/al_efx.h"

// Engine-agnostic OpenAL Soft backend (SND-12, SND-11):
//   - Positional 3D source pool with priority/distance eviction
//   - Dedicated music streaming sources driven by a pure PCM callback (SND-13 hook)
//   - Dedicated raw/cinematic streaming source (RoQ / WebM video audio)
//   - Optional ALC_EXT_EFX reverb slot (wired in SND-11)
//
// Zero engine globals: compiles standalone into tests/snd_openal_test.cpp.

namespace df3::al
{

// 1 DF3 world unit = 0.0254 metres (1 inch, matching .dfw / .dfo).
constexpr float kMetresPerUnit = 0.0254f;

// Music stream 0 = primary / vertical stem mix, stream 1 = horizontal fade/tail (SND-13).
// FIX-02: 8 x 8192 frames (~1.36s at 48 kHz) absorbs frame/IO spikes without MP3 underruns.
constexpr int kMaxMusicStreams  = 2;
constexpr int kMusicBuffers     = 8;
constexpr int kMusicChunkFrames = 8192;

// Decoupled cinematic stem streams (CIN-16): 0 = music, 1 = sfx, 2 = voice.
constexpr int kMaxCinStreams    = 3;
constexpr int kCinBuffers       = 4;
constexpr int kCinChunkFrames   = 4096;

// Pull callback for a music streaming source. Writes up to maxFrames interleaved
// stereo 16-bit signed PCM frames (maxFrames * 2 shorts) into outPcm and returns
// the number of frames written (0 = currently idle/silent).
using MusicPcmCallback = int ( * )( int16_t *outPcm, int maxFrames, int sampleRateHz, void *user );

// Diagnostic sink: level 0 = info, 1 = warning, 2 = error.
using LogCallback = void ( * )( int level, const char *msg );

// Predicate for same-entity channel override (matches S_CheckChannelStomp).
using StompPredicate = bool ( * )( int existingChannel, int newChannel );

struct InitConfig
{
	const char *deviceName     = nullptr; // nullptr or "" = system default
	int         sampleRateHz   = 48000;   // 0 = device native
	int         maxPoolSources = 64;      // capped to device ALC_MONO_SOURCES + ALC_STEREO_SOURCES
	bool        disableEfx     = false;   // forces dry path (s_reverb 0 or fallback test)
	LogCallback logFn          = nullptr;
};

struct DeviceInfo
{
	std::string deviceName;
	std::string renderer;
	std::string version;
	int         sampleRateHz   = 0;
	int         poolSources    = 0;
	int         monoSources    = 0;
	int         stereoSources  = 0;
	bool        directChannels = false;
	bool        efxAvailable   = false;
};

struct Stats
{
	int poolCapacity   = 0;
	int poolActive     = 0;
	int totalPlayed    = 0;
	int totalEvicted   = 0;
	int updateTicks    = 0;
	int musicRefills   = 0;
	int musicUnderruns = 0;
	int rawQueued      = 0;
	int alErrors       = 0;
};

struct PlayParams
{
	uint32_t buffer        = 0;
	int      entityNum     = -1;
	int      channel       = 0;
	float    pos[3]        = { 0.0f, 0.0f, 0.0f }; // world units
	float    refDist       = 256.0f;               // world units
	float    maxDist       = 1506.0f;              // world units
	float    gain          = 1.0f;                 // linear [0..1]
	bool     relative      = false;                // true = 2D / head-locked
	bool     looping       = false;
	bool     isVoice       = false;
	bool     isListener    = false;
	bool     fixedOrigin   = true;
	bool     isAmbientLoop = false;
	bool     sendReverb    = true;
	bool     bypassHelmetFilter = false;
	uint32_t tag           = 0;                    // caller handle (e.g. sfxHandle_t)
};

// Lifecycle
bool Init( const InitConfig &cfg, DeviceInfo *outInfo = nullptr );
void Shutdown();
bool IsInitialized();
DeviceInfo GetDeviceInfo();
Stats GetStats();
std::vector<std::string> ListOutputDevices();

// Window focus pause/resume (pauses active sources, resumes only those paused here)
void SetActive( bool active );
bool IsActive();

// World-pause toggle for diegetic PADD / pause menus (FIX-09: keeps UI clicks active)
void SetWorldPaused( bool paused );

// Listener (world units, right-handed Q3 basis: forward = axis[0], up = axis[2])
void SetListener( const float pos[3], const float forward[3], const float up[3] );

// Mono 16-bit PCM sample buffers at native rate
uint32_t CreateBufferMono16( const int16_t *pcm, int numFrames, int sampleRateHz );
void     DeleteBuffer( uint32_t buffer );
bool     IsBufferInUse( uint32_t buffer );

// 3D source pool
int  PlaySource( const PlayParams &params, StompPredicate stomp = nullptr );
void UpdateSourcePosition( int slot, const float pos[3] );
void UpdateSourceGain( int slot, float gain );
void StopSource( int slot );
void StopAllPoolSources();
void StopSourcesWithTag( uint32_t tag );
void ReclaimStoppedSources();

// Pool slot queries (used by snd_dma.cpp for entity tracking and loop reconciliation)
int      PoolCapacity();
bool     IsSlotActive( int slot );
bool     IsSlotLooping( int slot );
bool     IsSlotAmbientLoop( int slot );
bool     IsSlotRelative( int slot );
bool     IsSlotFixedOrigin( int slot );
bool     IsSlotVoice( int slot );
int      GetSlotEntity( int slot );
int      GetSlotChannel( int slot );
uint32_t GetSlotTag( int slot );
uint32_t GetSlotBuffer( int slot );
float    GetSlotBaseGain( int slot );
void     GetSlotPosition( int slot, float outPos[3] );
void     SetSlotTouched( int slot, bool touched );
bool     GetSlotTouched( int slot );

// Music streaming sources (PCM callback interface for SND-13 dfmusic / Audio-iMUSE)
bool SetMusicCallback( int streamIdx, MusicPcmCallback cb, void *user, int sampleRateHz,
	int chunkFrames = kMusicChunkFrames );
void ClearMusicCallback( int streamIdx );
void SetMusicGain( int streamIdx, float gain );
void SetMusicPaused( int streamIdx, bool paused );
void FlushMusicStream( int streamIdx );

// Raw / cinematic streaming source (RoQ / WebM video audio)
bool PushRawSamples( const void *data, int numFrames, int sampleRateHz,
	int widthBytes, int channels, float gain );
void ResetRawStream();

// Decoupled cinematic stem streams with sample-accurate master clock (CIN-16).
bool    PrepareCinStream( int streamIdx, MusicPcmCallback cb, void *user,
	int sampleRateHz, float gain, int chunkFrames = kCinChunkFrames );
void    StartPreparedCinStreams();
void    ClearCinStream( int streamIdx );
void    StopAllCinStreams();
void    SetCinGain( int streamIdx, float gain );
bool    IsCinStreamActive( int streamIdx );
int64_t GetCinStreamTimeUs( int streamIdx );

// Zone reverberation (ALC_EXT_EFX, SND-11; safe dry no-op when EFX is unavailable)
void         SetReverbPreset( ReverbPreset preset, float wetGain = 0.7f, float transitionSec = 0.35f );
ReverbPreset GetReverbPreset();
bool         IsEfxActive();

// Suit/helmet lowpass acoustic filter (ZEROG-01; safe no-op if EFX filter unavailable)
void         SetHelmetFilter( bool active );
bool         IsHelmetFilterActive();
inline void  AL_SetHelmetFilter( bool active ) { SetHelmetFilter( active ); }

// Per-frame pump: reclaims stopped sources, refills music callbacks, reclaims raw buffers,
// and steps smooth EFX reverb zone transitions.
void Update( float dtSeconds = 0.0f );

} // namespace df3::al
