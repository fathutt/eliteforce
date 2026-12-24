/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

// Shared 3-project Audio-iMUSE adaptive music library (SND-13).
// Specification: docs/SHARED/DF-Shared-Audio-iMUSE.md v1.2.
//
// Engine-agnostic C++20: depends only on the standard library,
// src/core/dfscript.h, and third_party/stb/stb_vorbis.c. Compiles standalone
// into unit tests and plugs directly into df3::al::SetMusicCallback(0/1, ...).

#include "core/dfscript.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace dfmusic
{

enum class State
{
	Silence = 0,
	Explore,
	Tension,
	Combat,
	Boss,
	Setpiece,
	Death
};

enum class TensionMode
{
	Layer = 0, // default: Tension mixes on top of Explore (0.65 * Explore + 1.0 * Tension) for DAW stems
	Replace    // exclusive crossfade (0.0 * Explore + 1.0 * Tension) for standalone/OST cues
};

const char *StateToString( State s );
bool        ParseStateName( const std::string &name, State &out );

struct CueManifest
{
	std::string id;
	double      bpm            = 92.0;
	int         meterNum       = 4;
	int         meterDen       = 4;
	int         quantizeBars   = 2;
	double      combatCooldown = 6.0;  // seconds (spec: 5-8s hysteresis)
	double      duckDb         = -4.5; // dB (spec: -3..-6 dB)
	double      duckAttackSec  = 0.30; // seconds (spec: 0.25-0.35 s)
	double      duckReleaseSec = 0.65; // seconds (spec: 0.5-0.8 s)
	double      crossfadeBars  = 1.5;  // vertical layer crossfade (spec: 1-2 bars)
	double      silenceFadeSec = 2.5;  // fade-out to silence (spec: 2-4 s)
	TensionMode tensionMode    = TensionMode::Layer;

	// Vertical synchronous layers (Stream 0 PCM sum)
	std::string layerExplore;
	std::string layerTension;
	std::string layerCombat;

	// Horizontal cues
	std::string bossLoop;
	std::string bossPhase2;
	std::string bossTail;
	std::string deathCue;
	std::vector<std::string> setpieceStages; // stage1, stage2, ...

	// Transition bridges (1-2 bar horizontal links, keyed e.g. "to_combat", "to_explore", "to_boss", "to_silence")
	std::map<std::string, std::string> transitions;

	// Overlay stingers (one-shot phrases on Stream 1)
	std::map<std::string, std::string> stingers;

	double QuarterBeatsPerBar() const
	{
		return ( meterDen > 0 ) ? ( static_cast<double>( meterNum ) * ( 4.0 / static_cast<double>( meterDen ) ) ) : 4.0;
	}

	double BarDurationSec() const
	{
		return ( bpm > 0.0 ) ? ( ( 60.0 / bpm ) * QuarterBeatsPerBar() ) : 2.0;
	}

	double BarSamples( int sampleRateHz ) const
	{
		return BarDurationSec() * static_cast<double>( sampleRateHz > 0 ? sampleRateHz : 48000 );
	}

	// Exact double-precision bar boundary (0 cumulative drift at fractional barSamples, e.g. 92 BPM @ 48 kHz).
	int64_t BarStartFrame( int64_t barIndex, int sampleRateHz ) const;
	int64_t NextQuantizeFrame( int64_t currentFrame, int sampleRateHz ) const;
};

// Loads a `@version 1 / @kind music` .dfscript manifest (resolving @include and @extend).
bool LoadCueManifest( const std::string &path, const dfscript::ReadFn &readFile,
                      CueManifest &out, std::string &err );

// Abstract PCM stream interface (stereo 16-bit signed frames).
// Built-in VorbisMemoryStream decodes OGG Vorbis via stb_vorbis with LOOPSTART/LOOPLENGTH.
class AudioStream
{
public:
	virtual ~AudioStream() = default;
	virtual int     SampleRate() const = 0;
	virtual int     Channels() const = 0;
	virtual int64_t TotalFrames() const = 0;
	virtual int64_t LoopStartFrame() const { return 0; }
	virtual int64_t LoopEndFrame() const { return TotalFrames(); }
	virtual int64_t CurrentFrame() const = 0;
	virtual int     ReadStereo16( int16_t *dstInterleaved, int maxFrames, bool loop ) = 0;
	virtual bool    SeekFrame( int64_t frame ) = 0;
};

// Built-in OGG Vorbis memory decoder (parses LOOPSTART / LOOPLENGTH Vorbis comments).
std::unique_ptr<AudioStream> OpenVorbisMemoryStream( std::vector<uint8_t> bytes, std::string &err );

// Optional hook for host engines to decode legacy formats (.mp3/.wav) alongside native OGG.
using ReadBytesFn    = std::function<bool( const std::string &path, std::vector<uint8_t> &out, std::string &err )>;
using CustomStreamFn = std::function<std::unique_ptr<AudioStream>( const std::string &path, std::string &err )>;

struct EngineConfig
{
	int            sampleRateHz = 48000;
	dfscript::ReadFn readText;     // reads .dfscript manifests
	ReadBytesFn    readBytes;      // reads audio files for built-in stb_vorbis
	CustomStreamFn openStream;     // optional fallback (e.g. legacy mp3/wav) when OGG fails or non-OGG
};

struct SaveState
{
	std::string cuePath;
	std::string cueId;
	State       state         = State::Silence;
	int         setpieceStage = 0;
	int         bossPhase     = 0;
};

std::string SerializeSaveState( const SaveState &s );
bool        DeserializeSaveState( const std::string &text, SaveState &out );

struct Telemetry
{
	bool        loaded          = false;
	std::string cueId;
	State       requestedState  = State::Silence;
	State       activeState     = State::Silence;
	int         setpieceStage   = 0;
	int         sampleRateHz    = 48000;
	int64_t     gridFrame       = 0;
	int64_t     pendingSwitchAt = -1;
	float       stemGain[3]     = { 0.0f, 0.0f, 0.0f }; // explore, tension, combat
	float       duckGain        = 1.0f;
	float       masterGain      = 1.0f;
	double      combatCooldownRemaining = 0.0;
	int         activeStingers  = 0;
	bool        paused          = false;
};

class Engine
{
public:
	explicit Engine( EngineConfig cfg = {} );
	~Engine();

	Engine( const Engine & ) = delete;
	Engine &operator=( const Engine & ) = delete;

	void SetConfig( EngineConfig cfg );

	// Load cue from a `@version 1 / @kind music` manifest path.
	bool LoadCue( const std::string &manifestPath, std::string &err );

	// Load cue from an already-parsed CueManifest (useful for unit tests & synthetic cues).
	bool LoadCue( const CueManifest &manifest, std::string &err, const std::string &manifestPath = {} );

	void Unload();
	bool IsLoaded() const;
	int  SampleRateHz() const;

	// State control
	void RequestState( State state, bool immediate = false );
	void SetSetpieceStage( int stageIndex, bool immediate = false );
	void SetBossPhase( int phaseIndex, bool immediate = false );
	bool TriggerStinger( const std::string &stingerName );

	// Voice auto-ducking (-3..-6 dB, attack 0.25-0.35s, release 0.5-0.8s)
	void SetVoiceActive( bool active );

	// Pause menu attenuation/pause
	void SetPaused( bool paused );

	// Save / restore (restore starts with click-free fade-in)
	SaveState CaptureSaveState() const;
	bool      RestoreSaveState( const SaveState &saved, std::string &err );

	Telemetry GetTelemetry() const;

	// Pull callbacks for OpenAL streaming sources 0 (primary + vertical mix) and 1 (horizontal fade/transitions/stingers).
	// Returns number of stereo 16-bit frames written (0 = idle/silent).
	int MixPrimary( int16_t *outPcm, int maxFrames, int sampleRateHz );
	int MixSecondary( int16_t *outPcm, int maxFrames, int sampleRateHz );

private:
	struct OverlayVoice
	{
		std::unique_ptr<AudioStream> stream;
		float                        gain       = 1.0f;
		float                        gainTarget = 1.0f;
		float                        gainStep   = 0.0f;
		bool                         loop       = false;
	};

	std::unique_ptr<AudioStream> OpenAudioPath( const std::string &path, std::string &err ) const;
	void                         CommitHorizontalSwitchLocked( State targetState, int targetStage, int targetBossPhase );
	void                         PushSecondaryFadeOutLocked( std::unique_ptr<AudioStream> outgoing, double fadeSec );
	void                         TriggerTransitionBridgeLocked( State fromState, State toState );
	void                         UpdateVerticalTargetsLocked();
	static bool                  IsVerticalState( State s );

	mutable std::mutex m_mutex;
	EngineConfig       m_cfg;
	bool               m_loaded = false;
	std::string        m_manifestPath;
	CueManifest        m_cue;
	int                m_sampleRateHz = 48000;

	State              m_requestedState = State::Silence;
	State              m_activeState    = State::Silence;
	int                m_setpieceStage  = 0;
	int                m_bossPhase      = 0;

	// Quantized horizontal transition state
	bool               m_hasPendingHorizontal = false;
	State              m_pendingState         = State::Silence;
	int                m_pendingStage         = 0;
	int                m_pendingBossPhase     = 0;
	int64_t            m_pendingSwitchFrame   = -1;

	// Combat hysteresis countdown (frames remaining before leaving Combat for Explore/Tension)
	int64_t            m_combatHoldFrames     = 0;
	State              m_postCombatState      = State::Explore;

	// Vertical stems: 0 = explore, 1 = tension, 2 = combat
	std::unique_ptr<AudioStream> m_stems[3];
	float                        m_stemGain[3]   = { 0.0f, 0.0f, 0.0f };
	float                        m_stemTarget[3] = { 0.0f, 0.0f, 0.0f };
	int64_t                      m_gridFrame     = 0;

	// Active horizontal stream (Boss / Setpiece / Death)
	std::unique_ptr<AudioStream> m_horizontalStream;
	float                        m_horizontalFadeIn = 1.0f;

	// Master silence / pause / restore fade envelope
	float              m_masterGain   = 0.0f;
	float              m_masterTarget = 0.0f;
	bool               m_paused       = false;

	// Voice auto-ducking envelope
	bool               m_voiceActive  = false;
	float              m_duckGain     = 1.0f;

	// Stream 1 voices: outgoing horizontal fade-outs, transition bridges, and up to 2 stingers
	std::vector<OverlayVoice> m_secondaryVoices;
};

} // namespace dfmusic
