/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "audio/dfmusic.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

#define STB_VORBIS_HEADER_ONLY
#include "stb/stb_vorbis.c"

namespace dfmusic
{

namespace
{

constexpr int kMaxSecondaryVoices = 4; // outgoing fade + transition + 2 stingers
constexpr int kMixScratchFrames   = 4096;

std::string LowerAscii( const std::string &s )
{
	std::string out;
	out.reserve( s.size() );
	for ( char c : s ) {
		out.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) ) );
	}
	return out;
}

int16_t ClampSample( float v )
{
	if ( v > 32767.0f ) return 32767;
	if ( v < -32768.0f ) return -32768;
	return static_cast<int16_t>( std::lrint( v ) );
}

float DbToLinear( double db )
{
	return static_cast<float>( std::pow( 10.0, db / 20.0 ) );
}

bool ParseMeter( const std::string &s, int &num, int &den )
{
	const size_t slash = s.find( '/' );
	if ( slash == std::string::npos ) {
		return false;
	}
	const int n = std::atoi( s.substr( 0, slash ).c_str() );
	const int d = std::atoi( s.substr( slash + 1 ).c_str() );
	if ( n <= 0 || d <= 0 ) {
		return false;
	}
	num = n;
	den = d;
	return true;
}

bool ReadSingleText( const dfscript::Node &n, std::string &out, std::string &err )
{
	if ( n.bBlock || n.items.size() != 1 || n.items[0].bVector ) {
		err = n.Where() + ": `" + n.name + "` expects a single value";
		return false;
	}
	out = n.items[0].text;
	return true;
}

// Built-in stb_vorbis memory stream with LOOPSTART / LOOPLENGTH tag support (spec sec. 5.2).
class VorbisMemoryStream final : public AudioStream
{
public:
	VorbisMemoryStream( std::vector<uint8_t> bytes, stb_vorbis *vorbis, int rate, int channels,
	                    int64_t totalFrames, int64_t loopStart, int64_t loopEnd )
		: m_bytes( std::move( bytes ) )
		, m_vorbis( vorbis )
		, m_rate( rate )
		, m_channels( channels )
		, m_totalFrames( totalFrames )
		, m_loopStart( loopStart )
		, m_loopEnd( loopEnd )
	{
	}

	~VorbisMemoryStream() override
	{
		if ( m_vorbis ) {
			stb_vorbis_close( m_vorbis );
			m_vorbis = nullptr;
		}
	}

	int     SampleRate() const override { return m_rate; }
	int     Channels() const override { return m_channels; }
	int64_t TotalFrames() const override { return m_totalFrames; }
	int64_t LoopStartFrame() const override { return m_loopStart; }
	int64_t LoopEndFrame() const override { return m_loopEnd; }
	int64_t CurrentFrame() const override { return m_cursor; }

	bool SeekFrame( int64_t frame ) override
	{
		if ( !m_vorbis ) return false;
		if ( frame < 0 ) frame = 0;
		if ( m_totalFrames > 0 && frame >= m_totalFrames ) frame = frame % m_totalFrames;
		const int ok = ( frame == 0 )
			? stb_vorbis_seek_start( m_vorbis )
			: stb_vorbis_seek( m_vorbis, static_cast<unsigned int>( frame ) );
		if ( ok ) {
			m_cursor = frame;
			return true;
		}
		return false;
	}

	int ReadStereo16( int16_t *dstInterleaved, int maxFrames, bool loop ) override
	{
		if ( !m_vorbis || !dstInterleaved || maxFrames <= 0 ) {
			return 0;
		}
		int produced = 0;
		int wrapGuard = 0;
		while ( produced < maxFrames && wrapGuard < 4 ) {
			int want = maxFrames - produced;
			if ( loop && m_loopEnd > m_loopStart && m_cursor < m_loopEnd ) {
				const int64_t toEnd = m_loopEnd - m_cursor;
				if ( want > toEnd ) {
					want = static_cast<int>( toEnd );
				}
			}

			int got = stb_vorbis_get_samples_short_interleaved(
				m_vorbis, 2, dstInterleaved + produced * 2, want * 2 );
			if ( got > 0 ) {
				produced += got;
				m_cursor += got;
				if ( loop && m_loopEnd > m_loopStart && m_cursor >= m_loopEnd ) {
					SeekFrame( m_loopStart );
					++wrapGuard;
				}
				continue;
			}

			if ( !loop ) {
				break;
			}
			// End of stream while looping: wrap to loopStart seamlessly.
			if ( !SeekFrame( m_loopStart ) ) {
				break;
			}
			++wrapGuard;
		}
		return produced;
	}

private:
	std::vector<uint8_t> m_bytes;
	stb_vorbis          *m_vorbis      = nullptr;
	int                  m_rate        = 48000;
	int                  m_channels    = 2;
	int64_t              m_totalFrames = 0;
	int64_t              m_loopStart   = 0;
	int64_t              m_loopEnd     = 0;
	int64_t              m_cursor      = 0;
};

} // namespace

const char *StateToString( State s )
{
	switch ( s ) {
		case State::Silence:  return "silence";
		case State::Explore:  return "explore";
		case State::Tension:  return "tension";
		case State::Combat:   return "combat";
		case State::Boss:     return "boss";
		case State::Setpiece: return "setpiece";
		case State::Death:    return "death";
	}
	return "silence";
}

bool ParseStateName( const std::string &name, State &out )
{
	const std::string low = LowerAscii( name );
	if ( low == "silence" || low == "ambience" ) { out = State::Silence; return true; }
	if ( low == "explore" || low == "cover" )    { out = State::Explore; return true; }
	if ( low == "tension" || low == "alert" )    { out = State::Tension; return true; }
	if ( low == "combat"  || low == "action" )   { out = State::Combat; return true; }
	if ( low == "boss" )                         { out = State::Boss; return true; }
	if ( low == "setpiece" || low == "flight" )  { out = State::Setpiece; return true; }
	if ( low == "death" )                        { out = State::Death; return true; }
	return false;
}

int64_t CueManifest::BarStartFrame( int64_t barIndex, int sampleRateHz ) const
{
	const double barSamples = BarSamples( sampleRateHz );
	return static_cast<int64_t>( std::llround( static_cast<double>( barIndex ) * barSamples ) );
}

int64_t CueManifest::NextQuantizeFrame( int64_t currentFrame, int sampleRateHz ) const
{
	const double barSamples = BarSamples( sampleRateHz );
	if ( barSamples <= 1.0 ) {
		return currentFrame;
	}
	const int qBars = std::max( 1, quantizeBars );
	const int64_t curBar = ( currentFrame <= 0 )
		? 0
		: static_cast<int64_t>( std::floor( static_cast<double>( currentFrame ) / barSamples ) );
	int64_t nextBar = ( ( curBar / qBars ) + 1 ) * qBars;
	int64_t frame = BarStartFrame( nextBar, sampleRateHz );
	while ( frame <= currentFrame ) {
		nextBar += qBars;
		frame = BarStartFrame( nextBar, sampleRateHz );
	}
	return frame;
}

bool LoadCueManifest( const std::string &path, const dfscript::ReadFn &readFile,
                      CueManifest &out, std::string &err )
{
	out = CueManifest{};
	err.clear();
	if ( !readFile ) {
		err = path + ": no file reader configured";
		return false;
	}

	dfscript::Doc doc;
	if ( !dfscript::Load( { path }, readFile, doc, err ) ) {
		return false;
	}

	const dfscript::Node *pCue = doc.Section( "cue" );
	if ( !pCue || !pCue->bBlock ) {
		err = path + ": missing `cue { ... }` section";
		return false;
	}

	for ( const dfscript::Node &kv : pCue->kids ) {
		const std::string &k = kv.name;
		if ( !kv.bBlock ) {
			if ( k == "id" ) {
				if ( !ReadSingleText( kv, out.id, err ) ) return false;
			} else if ( k == "bpm" ) {
				if ( !dfscript::Float( kv, out.bpm, err ) ) return false;
				if ( out.bpm <= 0.0 ) {
					err = kv.Where() + ": bpm must be > 0";
					return false;
				}
			} else if ( k == "meter" ) {
				std::string m;
				if ( !ReadSingleText( kv, m, err ) ) return false;
				if ( !ParseMeter( m, out.meterNum, out.meterDen ) ) {
					err = kv.Where() + ": invalid meter `" + m + "` (expected N/D)";
					return false;
				}
			} else if ( k == "quantize_bars" ) {
				if ( !dfscript::Int( kv, out.quantizeBars, err ) ) return false;
				if ( out.quantizeBars < 1 ) out.quantizeBars = 1;
			} else if ( k == "combat_cooldown" ) {
				if ( !dfscript::Float( kv, out.combatCooldown, err ) ) return false;
				out.combatCooldown = std::clamp( out.combatCooldown, 0.0, 60.0 );
			} else if ( k == "duck_db" ) {
				if ( !dfscript::Float( kv, out.duckDb, err ) ) return false;
				out.duckDb = std::clamp( out.duckDb, -24.0, 0.0 );
			} else if ( k == "duck_attack" ) {
				if ( !dfscript::Float( kv, out.duckAttackSec, err ) ) return false;
				out.duckAttackSec = std::clamp( out.duckAttackSec, 0.01, 5.0 );
			} else if ( k == "duck_release" ) {
				if ( !dfscript::Float( kv, out.duckReleaseSec, err ) ) return false;
				out.duckReleaseSec = std::clamp( out.duckReleaseSec, 0.01, 5.0 );
			} else if ( k == "crossfade_bars" ) {
				if ( !dfscript::Float( kv, out.crossfadeBars, err ) ) return false;
				out.crossfadeBars = std::clamp( out.crossfadeBars, 0.05, 8.0 );
			} else if ( k == "silence_fade" ) {
				if ( !dfscript::Float( kv, out.silenceFadeSec, err ) ) return false;
				out.silenceFadeSec = std::clamp( out.silenceFadeSec, 0.05, 15.0 );
			} else if ( k == "tension_mode" ) {
				std::string tm;
				if ( !ReadSingleText( kv, tm, err ) ) return false;
				const std::string low = LowerAscii( tm );
				if ( low == "layer" ) {
					out.tensionMode = TensionMode::Layer;
				} else if ( low == "replace" ) {
					out.tensionMode = TensionMode::Replace;
				} else {
					err = kv.Where() + ": invalid tension_mode `" + tm + "` (expected `layer` or `replace`)";
					return false;
				}
			} else if ( k == "boss" ) {
				if ( !ReadSingleText( kv, out.bossLoop, err ) ) return false;
			} else if ( k == "death" ) {
				if ( !ReadSingleText( kv, out.deathCue, err ) ) return false;
			}
			continue;
		}

		if ( k == "layers" ) {
			for ( const dfscript::Node &l : kv.kids ) {
				if ( l.bBlock ) continue;
				std::string v;
				if ( !ReadSingleText( l, v, err ) ) return false;
				if ( l.name == "explore" )      out.layerExplore = v;
				else if ( l.name == "tension" ) out.layerTension = v;
				else if ( l.name == "combat" || l.name == "action" ) out.layerCombat = v;
				else if ( l.name == "boss" )    out.bossLoop = v;
				else if ( l.name == "death" )   out.deathCue = v;
			}
		} else if ( k == "boss" ) {
			for ( const dfscript::Node &b : kv.kids ) {
				if ( b.bBlock ) continue;
				std::string v;
				if ( !ReadSingleText( b, v, err ) ) return false;
				if ( b.name == "loop" || b.name == "phase1" ) out.bossLoop = v;
				else if ( b.name == "phase2" ) out.bossPhase2 = v;
				else if ( b.name == "tail" )   out.bossTail = v;
			}
		} else if ( k == "setpiece" ) {
			for ( const dfscript::Node &sp : kv.kids ) {
				if ( sp.bBlock ) continue;
				std::string v;
				if ( !ReadSingleText( sp, v, err ) ) return false;
				out.setpieceStages.push_back( v );
			}
		} else if ( k == "transitions" ) {
			for ( const dfscript::Node &tr : kv.kids ) {
				if ( tr.bBlock ) continue;
				std::string v;
				if ( !ReadSingleText( tr, v, err ) ) return false;
				out.transitions[LowerAscii( tr.name )] = v;
			}
		} else if ( k == "stingers" ) {
			for ( const dfscript::Node &st : kv.kids ) {
				if ( st.bBlock ) continue;
				std::string v;
				if ( !ReadSingleText( st, v, err ) ) return false;
				out.stingers[LowerAscii( st.name )] = v;
			}
		}
	}

	if ( out.id.empty() ) {
		out.id = path;
	}
	return true;
}

std::unique_ptr<AudioStream> OpenVorbisMemoryStream( std::vector<uint8_t> bytes, std::string &err )
{
	err.clear();
	if ( bytes.empty() ) {
		err = "empty OGG buffer";
		return nullptr;
	}
	int vErr = 0;
	stb_vorbis *v = stb_vorbis_open_memory( bytes.data(), static_cast<int>( bytes.size() ), &vErr, nullptr );
	if ( !v ) {
		err = "stb_vorbis_open_memory failed (code " + std::to_string( vErr ) + ")";
		return nullptr;
	}
	const stb_vorbis_info info = stb_vorbis_get_info( v );
	if ( info.sample_rate <= 0 || info.channels <= 0 ) {
		stb_vorbis_close( v );
		err = "invalid OGG stream info";
		return nullptr;
	}
	const int64_t totalFrames = static_cast<int64_t>( stb_vorbis_stream_length_in_samples( v ) );
	int64_t loopStart = 0;
	int64_t loopLength = 0;
	const stb_vorbis_comment comment = stb_vorbis_get_comment( v );
	for ( int i = 0; i < comment.comment_list_length; ++i ) {
		const char *c = comment.comment_list[i];
		if ( !c ) continue;
		const std::string entry( c );
		const size_t eq = entry.find( '=' );
		if ( eq == std::string::npos ) continue;
		const std::string tag = LowerAscii( entry.substr( 0, eq ) );
		const std::string val = entry.substr( eq + 1 );
		if ( tag == "loopstart" ) {
			loopStart = std::atoll( val.c_str() );
		} else if ( tag == "looplength" ) {
			loopLength = std::atoll( val.c_str() );
		}
	}
	int64_t loopEnd = totalFrames;
	if ( loopStart > 0 && loopStart < totalFrames ) {
		if ( loopLength > 0 && loopStart + loopLength <= totalFrames ) {
			loopEnd = loopStart + loopLength;
		}
	} else {
		loopStart = 0;
	}

	return std::make_unique<VorbisMemoryStream>(
		std::move( bytes ), v, static_cast<int>( info.sample_rate ), info.channels,
		totalFrames, loopStart, loopEnd );
}

std::string SerializeSaveState( const SaveState &s )
{
	std::ostringstream oss;
	oss << "v1|" << s.cuePath << "|" << s.cueId << "|" << StateToString( s.state )
	    << "|" << s.setpieceStage << "|" << s.bossPhase;
	return oss.str();
}

bool DeserializeSaveState( const std::string &text, SaveState &out )
{
	out = SaveState{};
	std::vector<std::string> parts;
	size_t pos = 0;
	while ( pos <= text.size() ) {
		const size_t bar = text.find( '|', pos );
		if ( bar == std::string::npos ) {
			parts.push_back( text.substr( pos ) );
			break;
		}
		parts.push_back( text.substr( pos, bar - pos ) );
		pos = bar + 1;
	}
	if ( parts.size() != 6 || parts[0] != "v1" ) {
		return false;
	}
	State st = State::Silence;
	if ( !ParseStateName( parts[3], st ) ) {
		return false;
	}
	out.cuePath       = parts[1];
	out.cueId         = parts[2];
	out.state         = st;
	out.setpieceStage = std::atoi( parts[4].c_str() );
	out.bossPhase     = std::atoi( parts[5].c_str() );
	return true;
}

Engine::Engine( EngineConfig cfg )
	: m_cfg( std::move( cfg ) )
	, m_sampleRateHz( m_cfg.sampleRateHz > 0 ? m_cfg.sampleRateHz : 48000 )
{
}

Engine::~Engine() = default;

void Engine::SetConfig( EngineConfig cfg )
{
	std::lock_guard<std::mutex> lock( m_mutex );
	m_cfg = std::move( cfg );
	if ( m_cfg.sampleRateHz > 0 && !m_loaded ) {
		m_sampleRateHz = m_cfg.sampleRateHz;
	}
}

std::unique_ptr<AudioStream> Engine::OpenAudioPath( const std::string &path, std::string &err ) const
{
	if ( path.empty() ) {
		return nullptr;
	}
	// Native OGG Vorbis via stb_vorbis first (DF-Shared-Audio-iMUSE sec. 5.2).
	const std::string low = LowerAscii( path );
	const bool looksOgg = ( low.size() >= 4 && low.compare( low.size() - 4, 4, ".ogg" ) == 0 );
	if ( looksOgg && m_cfg.readBytes ) {
		std::vector<uint8_t> bytes;
		std::string readErr;
		if ( m_cfg.readBytes( path, bytes, readErr ) ) {
			std::string vorbisErr;
			auto stream = OpenVorbisMemoryStream( std::move( bytes ), vorbisErr );
			if ( stream ) {
				return stream;
			}
			err = path + ": " + vorbisErr;
		} else {
			err = readErr;
		}
	}
	// Optional engine fallback (e.g. legacy .mp3/.wav before AST-32 audio conversion).
	if ( m_cfg.openStream ) {
		std::string customErr;
		auto stream = m_cfg.openStream( path, customErr );
		if ( stream ) {
			err.clear();
			return stream;
		}
		if ( err.empty() ) err = customErr;
	}
	// If path had no extension or non-.ogg extension, still try readBytes + stb_vorbis as last resort.
	if ( !looksOgg && m_cfg.readBytes ) {
		std::vector<uint8_t> bytes;
		std::string readErr;
		if ( m_cfg.readBytes( path, bytes, readErr ) ) {
			std::string vorbisErr;
			auto stream = OpenVorbisMemoryStream( std::move( bytes ), vorbisErr );
			if ( stream ) {
				err.clear();
				return stream;
			}
		}
	}
	if ( err.empty() ) {
		err = "unable to open audio stream `" + path + "`";
	}
	return nullptr;
}

bool Engine::IsVerticalState( State s )
{
	return s == State::Explore || s == State::Tension || s == State::Combat;
}

bool Engine::LoadCue( const std::string &manifestPath, std::string &err )
{
	CueManifest manifest;
	{
		std::lock_guard<std::mutex> lock( m_mutex );
		if ( !LoadCueManifest( manifestPath, m_cfg.readText, manifest, err ) ) {
			return false;
		}
	}
	return LoadCue( manifest, err, manifestPath );
}

bool Engine::LoadCue( const CueManifest &manifest, std::string &err, const std::string &manifestPath )
{
	std::lock_guard<std::mutex> lock( m_mutex );
	err.clear();

	std::unique_ptr<AudioStream> stems[3];
	const std::string stemPaths[3] = { manifest.layerExplore, manifest.layerTension, manifest.layerCombat };
	int detectedRate = 0;

	for ( int i = 0; i < 3; ++i ) {
		if ( stemPaths[i].empty() ) continue;
		std::string openErr;
		stems[i] = OpenAudioPath( stemPaths[i], openErr );
		if ( stems[i] && detectedRate == 0 && stems[i]->SampleRate() > 0 ) {
			detectedRate = stems[i]->SampleRate();
		}
	}

	// Verify at least one playable audio path exists across stems or horizontal states.
	std::unique_ptr<AudioStream> probeHorizontal;
	if ( !stems[0] && !stems[1] && !stems[2] ) {
		std::string firstHoriz = !manifest.setpieceStages.empty() ? manifest.setpieceStages[0] : manifest.bossLoop;
		if ( !firstHoriz.empty() ) {
			std::string openErr;
			probeHorizontal = OpenAudioPath( firstHoriz, openErr );
			if ( probeHorizontal && detectedRate == 0 && probeHorizontal->SampleRate() > 0 ) {
				detectedRate = probeHorizontal->SampleRate();
			}
		}
	}

	if ( !stems[0] && !stems[1] && !stems[2] && !probeHorizontal ) {
		err = "cue `" + manifest.id + "` has no openable audio layers";
		return false;
	}

	m_cue                  = manifest;
	m_manifestPath         = manifestPath;
	m_sampleRateHz         = ( detectedRate > 0 ) ? detectedRate : ( m_cfg.sampleRateHz > 0 ? m_cfg.sampleRateHz : 48000 );
	m_loaded               = true;
	m_gridFrame            = 0;
	m_hasPendingHorizontal = false;
	m_pendingSwitchFrame   = -1;
	m_combatHoldFrames     = 0;
	m_setpieceStage        = 0;
	m_bossPhase            = 0;
	m_secondaryVoices.clear();
	m_horizontalStream.reset();
	m_horizontalFadeIn = 1.0f;

	for ( int i = 0; i < 3; ++i ) {
		m_stems[i]      = std::move( stems[i] );
		m_stemGain[i]   = 0.0f;
		m_stemTarget[i] = 0.0f;
	}

	if ( m_stems[0] || m_stems[1] || m_stems[2] ) {
		m_activeState    = State::Explore;
		m_requestedState = State::Explore;
		m_stemGain[0]    = m_stems[0] ? 1.0f : 0.0f;
		UpdateVerticalTargetsLocked();
		m_masterGain     = 0.0f; // smooth fade-in on start
		m_masterTarget   = 1.0f;
	} else {
		m_horizontalStream = std::move( probeHorizontal );
		m_activeState      = !manifest.setpieceStages.empty() ? State::Setpiece : State::Boss;
		m_requestedState   = m_activeState;
		m_masterGain       = 0.0f;
		m_masterTarget     = 1.0f;
	}
	return true;
}

void Engine::Unload()
{
	std::lock_guard<std::mutex> lock( m_mutex );
	m_loaded = false;
	m_manifestPath.clear();
	m_cue = CueManifest{};
	for ( int i = 0; i < 3; ++i ) {
		m_stems[i].reset();
		m_stemGain[i]   = 0.0f;
		m_stemTarget[i] = 0.0f;
	}
	m_horizontalStream.reset();
	m_secondaryVoices.clear();
	m_activeState          = State::Silence;
	m_requestedState       = State::Silence;
	m_hasPendingHorizontal = false;
	m_pendingSwitchFrame   = -1;
	m_combatHoldFrames     = 0;
	m_gridFrame            = 0;
	m_masterGain           = 0.0f;
	m_masterTarget         = 0.0f;
}

bool Engine::IsLoaded() const
{
	std::lock_guard<std::mutex> lock( m_mutex );
	return m_loaded;
}

int Engine::SampleRateHz() const
{
	std::lock_guard<std::mutex> lock( m_mutex );
	return m_sampleRateHz;
}

void Engine::UpdateVerticalTargetsLocked()
{
	m_stemTarget[0] = 0.0f;
	m_stemTarget[1] = 0.0f;
	m_stemTarget[2] = 0.0f;

	if ( m_activeState == State::Explore ) {
		m_stemTarget[0] = m_stems[0] ? 1.0f : 0.0f;
	} else if ( m_activeState == State::Tension ) {
		// Layer mode mixes Tension on top of Explore (0.65 * Explore + 1.0 * Tension) for DAW stems;
		// Replace mode crossfades exclusively to Tension (0.0 * Explore + 1.0 * Tension) for OST cues.
		if ( m_stems[1] ) {
			m_stemTarget[0] = ( m_cue.tensionMode == TensionMode::Layer && m_stems[0] ) ? 0.65f : 0.0f;
			m_stemTarget[1] = 1.0f;
		} else if ( m_stems[0] ) {
			m_stemTarget[0] = 1.0f;
		}
	} else if ( m_activeState == State::Combat ) {
		if ( m_stems[2] ) {
			m_stemTarget[2] = 1.0f;
		} else if ( m_stems[1] ) {
			m_stemTarget[1] = 1.0f;
		} else if ( m_stems[0] ) {
			m_stemTarget[0] = 1.0f;
		}
	}
}

void Engine::PushSecondaryFadeOutLocked( std::unique_ptr<AudioStream> outgoing, double fadeSec )
{
	if ( !outgoing ) return;
	if ( static_cast<int>( m_secondaryVoices.size() ) >= kMaxSecondaryVoices ) {
		m_secondaryVoices.erase( m_secondaryVoices.begin() );
	}
	const double frames = std::max( 1.0, fadeSec * static_cast<double>( m_sampleRateHz ) );
	OverlayVoice v;
	v.stream     = std::move( outgoing );
	v.gain       = 1.0f;
	v.gainTarget = 0.0f;
	v.gainStep   = static_cast<float>( -1.0 / frames );
	v.loop       = false;
	m_secondaryVoices.push_back( std::move( v ) );
}

void Engine::TriggerTransitionBridgeLocked( State fromState, State toState )
{
	std::string key;
	if ( toState == State::Combat && fromState != State::Combat ) {
		key = "to_combat";
	} else if ( toState == State::Tension && fromState != State::Tension ) {
		key = "to_tension";
	} else if ( toState == State::Explore
	            && ( fromState == State::Combat
	                 || ( fromState == State::Tension && m_cue.tensionMode == TensionMode::Replace ) ) ) {
		key = "to_explore";
	} else if ( toState == State::Boss ) {
		key = "to_boss";
	} else if ( toState == State::Silence ) {
		key = "to_silence";
	}
	if ( key.empty() ) return;
	const auto it = m_cue.transitions.find( key );
	if ( it == m_cue.transitions.end() || it->second.empty() ) return;

	std::string openErr;
	auto stream = OpenAudioPath( it->second, openErr );
	if ( !stream ) return;

	if ( static_cast<int>( m_secondaryVoices.size() ) >= kMaxSecondaryVoices ) {
		m_secondaryVoices.erase( m_secondaryVoices.begin() );
	}
	OverlayVoice v;
	v.stream     = std::move( stream );
	v.gain       = 1.0f;
	v.gainTarget = 1.0f;
	v.gainStep   = 0.0f;
	v.loop       = false;
	m_secondaryVoices.push_back( std::move( v ) );
}

void Engine::CommitHorizontalSwitchLocked( State targetState, int targetStage, int targetBossPhase )
{
	const State prevState = m_activeState;

	// Move outgoing horizontal stream to Stream 1 with 200ms fade-out (or dedicated boss tail).
	if ( m_horizontalStream ) {
		if ( prevState == State::Boss && !m_cue.bossTail.empty() ) {
			std::string openErr;
			if ( auto tail = OpenAudioPath( m_cue.bossTail, openErr ) ) {
				OverlayVoice v;
				v.stream = std::move( tail );
				v.gain = 1.0f;
				v.gainTarget = 1.0f;
				v.gainStep = 0.0f;
				v.loop = false;
				if ( static_cast<int>( m_secondaryVoices.size() ) >= kMaxSecondaryVoices ) {
					m_secondaryVoices.erase( m_secondaryVoices.begin() );
				}
				m_secondaryVoices.push_back( std::move( v ) );
			}
			m_horizontalStream.reset();
		} else {
			PushSecondaryFadeOutLocked( std::move( m_horizontalStream ), 0.22 );
		}
	}

	TriggerTransitionBridgeLocked( prevState, targetState );

	m_activeState          = targetState;
	m_setpieceStage        = targetStage;
	m_bossPhase            = targetBossPhase;
	m_hasPendingHorizontal = false;
	m_pendingSwitchFrame   = -1;

	if ( targetState == State::Silence ) {
		m_masterTarget = 0.0f;
		return;
	}

	m_masterTarget = 1.0f;
	if ( IsVerticalState( targetState ) ) {
		UpdateVerticalTargetsLocked();
		return;
	}

	// Open horizontal stream for Boss, Setpiece, or Death.
	std::string path;
	if ( targetState == State::Boss ) {
		path = ( targetBossPhase >= 1 && !m_cue.bossPhase2.empty() ) ? m_cue.bossPhase2 : m_cue.bossLoop;
	} else if ( targetState == State::Setpiece ) {
		if ( !m_cue.setpieceStages.empty() ) {
			const int clamped = std::clamp( targetStage, 0, static_cast<int>( m_cue.setpieceStages.size() ) - 1 );
			path = m_cue.setpieceStages[static_cast<size_t>( clamped )];
		}
	} else if ( targetState == State::Death ) {
		path = m_cue.deathCue;
	}

	if ( !path.empty() ) {
		std::string openErr;
		m_horizontalStream = OpenAudioPath( path, openErr );
		m_horizontalFadeIn = 0.0f;
	}
}

void Engine::RequestState( State state, bool immediate )
{
	std::lock_guard<std::mutex> lock( m_mutex );
	if ( !m_loaded ) return;

	// If the requested horizontal state has no authored track, stay on current state cleanly.
	if ( state == State::Boss && m_cue.bossLoop.empty() ) return;
	if ( state == State::Death && m_cue.deathCue.empty() ) return;
	if ( state == State::Setpiece && m_cue.setpieceStages.empty() ) return;

	m_requestedState = state;

	// Combat hysteresis: holding Combat for combatCooldown (5-8s) before falling back to Explore/Tension.
	if ( state == State::Combat ) {
		m_combatHoldFrames = 0;
		if ( m_activeState == State::Explore || m_activeState == State::Tension ) {
			TriggerTransitionBridgeLocked( m_activeState, State::Combat );
			m_activeState = State::Combat;
			m_masterTarget = 1.0f;
			UpdateVerticalTargetsLocked();
			return;
		}
		if ( m_activeState == State::Silence ) {
			m_activeState = State::Combat;
			m_masterTarget = 1.0f;
			UpdateVerticalTargetsLocked();
			return;
		}
	}

	if ( !immediate && m_activeState == State::Combat && ( state == State::Explore || state == State::Tension ) ) {
		m_postCombatState = state;
		if ( m_combatHoldFrames <= 0 ) {
			m_combatHoldFrames = static_cast<int64_t>( std::llround( m_cue.combatCooldown * m_sampleRateHz ) );
		}
		return;
	}

	// Any other state request clears combat hold.
	m_combatHoldFrames = 0;

	if ( state == State::Silence ) {
		m_hasPendingHorizontal = false;
		m_pendingSwitchFrame   = -1;
		TriggerTransitionBridgeLocked( m_activeState, State::Silence );
		m_activeState          = State::Silence;
		m_masterTarget         = 0.0f;
		return;
	}

	// Vertical-to-vertical (Explore <-> Tension, or immediate Combat -> Explore/Tension).
	if ( IsVerticalState( state ) && ( IsVerticalState( m_activeState ) || m_activeState == State::Silence ) ) {
		m_hasPendingHorizontal = false;
		m_pendingSwitchFrame   = -1;
		if ( m_activeState != state && m_activeState != State::Silence ) {
			TriggerTransitionBridgeLocked( m_activeState, state );
		}
		m_activeState  = state;
		m_masterTarget = 1.0f;
		UpdateVerticalTargetsLocked();
		return;
	}

	// Horizontal transitions (Boss, Setpiece, Death, or returning from Boss/Setpiece to Vertical):
	// Death is immediate; others quantize to the bar grid unless immediate == true.
	if ( immediate || state == State::Death || m_activeState == State::Silence ) {
		CommitHorizontalSwitchLocked( state, m_setpieceStage, m_bossPhase );
	} else {
		m_hasPendingHorizontal = true;
		m_pendingState         = state;
		m_pendingStage         = m_setpieceStage;
		m_pendingBossPhase     = m_bossPhase;
		m_pendingSwitchFrame   = m_cue.NextQuantizeFrame( m_gridFrame, m_sampleRateHz );
	}
}

void Engine::SetSetpieceStage( int stageIndex, bool immediate )
{
	std::lock_guard<std::mutex> lock( m_mutex );
	if ( !m_loaded || m_cue.setpieceStages.empty() ) return;
	const int clamped = std::clamp( stageIndex, 0, static_cast<int>( m_cue.setpieceStages.size() ) - 1 );
	m_requestedState = State::Setpiece;
	if ( m_activeState == State::Setpiece && m_setpieceStage == clamped ) {
		return;
	}
	if ( immediate || m_activeState == State::Silence ) {
		CommitHorizontalSwitchLocked( State::Setpiece, clamped, m_bossPhase );
	} else {
		m_hasPendingHorizontal = true;
		m_pendingState         = State::Setpiece;
		m_pendingStage         = clamped;
		m_pendingBossPhase     = m_bossPhase;
		m_pendingSwitchFrame   = m_cue.NextQuantizeFrame( m_gridFrame, m_sampleRateHz );
	}
}

void Engine::SetBossPhase( int phaseIndex, bool immediate )
{
	std::lock_guard<std::mutex> lock( m_mutex );
	if ( !m_loaded || m_cue.bossLoop.empty() ) return;
	const int clamped = ( phaseIndex >= 1 && !m_cue.bossPhase2.empty() ) ? 1 : 0;
	m_requestedState = State::Boss;
	if ( m_activeState == State::Boss && m_bossPhase == clamped ) {
		return;
	}
	if ( immediate || m_activeState == State::Silence ) {
		CommitHorizontalSwitchLocked( State::Boss, m_setpieceStage, clamped );
	} else {
		m_hasPendingHorizontal = true;
		m_pendingState         = State::Boss;
		m_pendingStage         = m_setpieceStage;
		m_pendingBossPhase     = clamped;
		m_pendingSwitchFrame   = m_cue.NextQuantizeFrame( m_gridFrame, m_sampleRateHz );
	}
}

bool Engine::TriggerStinger( const std::string &stingerName )
{
	std::lock_guard<std::mutex> lock( m_mutex );
	if ( !m_loaded ) return false;
	const auto it = m_cue.stingers.find( LowerAscii( stingerName ) );
	if ( it == m_cue.stingers.end() || it->second.empty() ) {
		return false;
	}
	std::string openErr;
	auto stream = OpenAudioPath( it->second, openErr );
	if ( !stream ) {
		return false;
	}
	if ( static_cast<int>( m_secondaryVoices.size() ) >= kMaxSecondaryVoices ) {
		m_secondaryVoices.erase( m_secondaryVoices.begin() );
	}
	OverlayVoice v;
	v.stream     = std::move( stream );
	v.gain       = 1.0f;
	v.gainTarget = 1.0f;
	v.gainStep   = 0.0f;
	v.loop       = false;
	m_secondaryVoices.push_back( std::move( v ) );
	return true;
}

void Engine::SetVoiceActive( bool active )
{
	std::lock_guard<std::mutex> lock( m_mutex );
	m_voiceActive = active;
}

void Engine::SetPaused( bool paused )
{
	std::lock_guard<std::mutex> lock( m_mutex );
	m_paused = paused;
}

SaveState Engine::CaptureSaveState() const
{
	std::lock_guard<std::mutex> lock( m_mutex );
	SaveState s;
	s.cuePath       = m_manifestPath;
	s.cueId         = m_cue.id;
	s.state         = m_requestedState;
	s.setpieceStage = m_setpieceStage;
	s.bossPhase     = m_bossPhase;
	return s;
}

bool Engine::RestoreSaveState( const SaveState &saved, std::string &err )
{
	if ( !saved.cuePath.empty() ) {
		if ( !LoadCue( saved.cuePath, err ) ) {
			return false;
		}
	}
	std::lock_guard<std::mutex> lock( m_mutex );
	if ( !m_loaded ) {
		err = "no cue loaded to restore state into";
		return false;
	}
	m_requestedState = saved.state;
	m_setpieceStage  = saved.setpieceStage;
	m_bossPhase      = saved.bossPhase;
	CommitHorizontalSwitchLocked( saved.state, saved.setpieceStage, saved.bossPhase );
	// Click-free fade-in on save load (spec sec. 3).
	m_masterGain   = 0.0f;
	m_masterTarget = ( saved.state == State::Silence ) ? 0.0f : 1.0f;
	return true;
}

Telemetry Engine::GetTelemetry() const
{
	std::lock_guard<std::mutex> lock( m_mutex );
	Telemetry t;
	t.loaded          = m_loaded;
	t.cueId           = m_cue.id;
	t.requestedState  = m_requestedState;
	t.activeState     = m_activeState;
	t.setpieceStage   = m_setpieceStage;
	t.sampleRateHz    = m_sampleRateHz;
	t.gridFrame       = m_gridFrame;
	t.pendingSwitchAt = m_hasPendingHorizontal ? m_pendingSwitchFrame : -1;
	for ( int i = 0; i < 3; ++i ) t.stemGain[i] = m_stemGain[i];
	t.duckGain        = m_duckGain;
	t.masterGain      = m_masterGain;
	t.combatCooldownRemaining = ( m_sampleRateHz > 0 )
		? ( static_cast<double>( m_combatHoldFrames ) / static_cast<double>( m_sampleRateHz ) )
		: 0.0;
	t.activeStingers  = static_cast<int>( m_secondaryVoices.size() );
	t.paused          = m_paused;
	return t;
}

int Engine::MixPrimary( int16_t *outPcm, int maxFrames, int /*sampleRateHz*/ )
{
	std::lock_guard<std::mutex> lock( m_mutex );
	if ( !m_loaded || !outPcm || maxFrames <= 0 ) {
		return 0;
	}
	if ( m_paused ) {
		std::memset( outPcm, 0, static_cast<size_t>( maxFrames ) * 2 * sizeof( int16_t ) );
		return maxFrames;
	}

	const int count = std::min( maxFrames, kMixScratchFrames );
	const double barSamples = std::max( 1.0, m_cue.BarSamples( m_sampleRateHz ) );
	const float stemRampStep = static_cast<float>( 1.0 / std::max( 1.0, m_cue.crossfadeBars * barSamples ) );
	const float masterFadeOutStep = static_cast<float>( 1.0 / std::max( 1.0, m_cue.silenceFadeSec * m_sampleRateHz ) );
	const float masterFadeInStep  = static_cast<float>( 1.0 / std::max( 1.0, 0.50 * m_sampleRateHz ) );
	const float horizFadeInStep   = static_cast<float>( 1.0 / std::max( 1.0, 0.15 * m_sampleRateHz ) );

	const float duckFloor   = DbToLinear( m_cue.duckDb );
	const float duckAtkStep = static_cast<float>( ( 1.0 - duckFloor ) / std::max( 1.0, m_cue.duckAttackSec * m_sampleRateHz ) );
	const float duckRelStep = static_cast<float>( ( 1.0 - duckFloor ) / std::max( 1.0, m_cue.duckReleaseSec * m_sampleRateHz ) );

	int done = 0;
	while ( done < count ) {
		int chunk = count - done;

		// Split chunk cleanly at exact quantized horizontal switch frame!
		if ( m_hasPendingHorizontal && m_pendingSwitchFrame >= m_gridFrame ) {
			const int64_t untilSwitch = m_pendingSwitchFrame - m_gridFrame;
			if ( untilSwitch == 0 ) {
				CommitHorizontalSwitchLocked( m_pendingState, m_pendingStage, m_pendingBossPhase );
				continue;
			}
			if ( untilSwitch < chunk ) {
				chunk = static_cast<int>( untilSwitch );
			}
		}

		// Split chunk at combat hysteresis expiry.
		if ( m_combatHoldFrames > 0 ) {
			if ( m_combatHoldFrames < chunk ) {
				chunk = static_cast<int>( m_combatHoldFrames );
			}
		}

		const bool useHorizontal = ( m_horizontalStream != nullptr ) && !IsVerticalState( m_activeState ) && ( m_activeState != State::Silence );

		int16_t stemBuf[3][kMixScratchFrames * 2];
		int stemGot[3] = { 0, 0, 0 };
		int16_t horizBuf[kMixScratchFrames * 2];
		int horizGot = 0;

		if ( useHorizontal ) {
			const bool loopHoriz = ( m_activeState != State::Death );
			horizGot = m_horizontalStream->ReadStereo16( horizBuf, chunk, loopHoriz );
			if ( horizGot < chunk ) {
				std::memset( horizBuf + horizGot * 2, 0, static_cast<size_t>( chunk - horizGot ) * 2 * sizeof( int16_t ) );
			}
		} else {
			// Lockstep read of all vertical stems: guaranteed 0.000 ms phase drift!
			for ( int s = 0; s < 3; ++s ) {
				if ( !m_stems[s] ) continue;
				stemGot[s] = m_stems[s]->ReadStereo16( stemBuf[s], chunk, true );
				if ( stemGot[s] < chunk ) {
					std::memset( stemBuf[s] + stemGot[s] * 2, 0, static_cast<size_t>( chunk - stemGot[s] ) * 2 * sizeof( int16_t ) );
				}
			}
		}

		for ( int f = 0; f < chunk; ++f ) {
			// Master envelope (fade-in / silence fade-out)
			if ( m_masterGain < m_masterTarget ) {
				m_masterGain = std::min( m_masterTarget, m_masterGain + masterFadeInStep );
			} else if ( m_masterGain > m_masterTarget ) {
				m_masterGain = std::max( m_masterTarget, m_masterGain - masterFadeOutStep );
			}

			// Voice auto-ducking envelope (-3..-6 dB)
			const float duckTarget = m_voiceActive ? duckFloor : 1.0f;
			if ( m_duckGain > duckTarget ) {
				m_duckGain = std::max( duckTarget, m_duckGain - duckAtkStep );
			} else if ( m_duckGain < duckTarget ) {
				m_duckGain = std::min( duckTarget, m_duckGain + duckRelStep );
			}

			float mixL = 0.0f;
			float mixR = 0.0f;

			if ( useHorizontal ) {
				if ( m_horizontalFadeIn < 1.0f ) {
					m_horizontalFadeIn = std::min( 1.0f, m_horizontalFadeIn + horizFadeInStep );
				}
				mixL = static_cast<float>( horizBuf[f * 2 + 0] ) * m_horizontalFadeIn;
				mixR = static_cast<float>( horizBuf[f * 2 + 1] ) * m_horizontalFadeIn;
			} else {
				for ( int s = 0; s < 3; ++s ) {
					if ( m_stemGain[s] < m_stemTarget[s] ) {
						m_stemGain[s] = std::min( m_stemTarget[s], m_stemGain[s] + stemRampStep );
					} else if ( m_stemGain[s] > m_stemTarget[s] ) {
						m_stemGain[s] = std::max( m_stemTarget[s], m_stemGain[s] - stemRampStep );
					}
					if ( m_stems[s] && m_stemGain[s] > 0.0f ) {
						mixL += static_cast<float>( stemBuf[s][f * 2 + 0] ) * m_stemGain[s];
						mixR += static_cast<float>( stemBuf[s][f * 2 + 1] ) * m_stemGain[s];
					}
				}
			}

			const float busGain = m_masterGain * m_duckGain;
			outPcm[( done + f ) * 2 + 0] = ClampSample( mixL * busGain );
			outPcm[( done + f ) * 2 + 1] = ClampSample( mixR * busGain );
		}

		done += chunk;
		m_gridFrame += chunk;

		// Advance combat hysteresis countdown.
		if ( m_combatHoldFrames > 0 ) {
			m_combatHoldFrames -= chunk;
			if ( m_combatHoldFrames <= 0 ) {
				m_combatHoldFrames = 0;
				if ( m_activeState == State::Combat && m_requestedState == m_postCombatState ) {
					TriggerTransitionBridgeLocked( State::Combat, m_postCombatState );
					m_activeState = m_postCombatState;
					UpdateVerticalTargetsLocked();
				}
			}
		}

		if ( m_hasPendingHorizontal && m_gridFrame >= m_pendingSwitchFrame ) {
			CommitHorizontalSwitchLocked( m_pendingState, m_pendingStage, m_pendingBossPhase );
		}
	}

	return done;
}

int Engine::MixSecondary( int16_t *outPcm, int maxFrames, int /*sampleRateHz*/ )
{
	std::lock_guard<std::mutex> lock( m_mutex );
	if ( !m_loaded || !outPcm || maxFrames <= 0 || m_paused || m_secondaryVoices.empty() ) {
		return 0;
	}

	const int count = std::min( maxFrames, kMixScratchFrames );
	float accL[kMixScratchFrames];
	float accR[kMixScratchFrames];
	std::memset( accL, 0, static_cast<size_t>( count ) * sizeof( float ) );
	std::memset( accR, 0, static_cast<size_t>( count ) * sizeof( float ) );

	int16_t tmp[kMixScratchFrames * 2];
	int maxProduced = 0;

	for ( auto it = m_secondaryVoices.begin(); it != m_secondaryVoices.end(); ) {
		OverlayVoice &v = *it;
		const int got = v.stream ? v.stream->ReadStereo16( tmp, count, v.loop ) : 0;
		bool finished = ( got < count && !v.loop );

		for ( int f = 0; f < got; ++f ) {
			if ( v.gainStep != 0.0f ) {
				v.gain += v.gainStep;
				if ( ( v.gainStep < 0.0f && v.gain <= v.gainTarget ) ||
				     ( v.gainStep > 0.0f && v.gain >= v.gainTarget ) ) {
					v.gain = v.gainTarget;
					v.gainStep = 0.0f;
					if ( v.gain <= 0.0f ) {
						finished = true;
						break;
					}
				}
			}
			accL[f] += static_cast<float>( tmp[f * 2 + 0] ) * v.gain;
			accR[f] += static_cast<float>( tmp[f * 2 + 1] ) * v.gain;
			if ( f + 1 > maxProduced ) {
				maxProduced = f + 1;
			}
		}

		if ( finished || ( v.gain <= 0.0f && v.gainTarget <= 0.0f ) ) {
			it = m_secondaryVoices.erase( it );
		} else {
			++it;
		}
	}

	if ( maxProduced <= 0 ) {
		return 0;
	}

	const float duck = m_duckGain;
	for ( int f = 0; f < maxProduced; ++f ) {
		outPcm[f * 2 + 0] = ClampSample( accL[f] * duck );
		outPcm[f * 2 + 1] = ClampSample( accR[f] * duck );
	}
	return maxProduced;
}

} // namespace dfmusic
