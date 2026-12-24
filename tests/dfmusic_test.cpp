/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// SND-13: Unit tests for the shared 3-project Audio-iMUSE library (dfmusic).
// Tests @kind music manifest + @include/@extend, exact double bar-grid at 92 BPM,
// real stb_vorbis OGG decoding, 0-drift vertical stem mix, horizontal bar-quantized
// transitions, stingers, COMBAT hysteresis, voice auto-ducking, and save/restore.

#include "audio/dfmusic.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

static int g_checks = 0;
static int g_failures = 0;

static void Check( bool cond, const char *msg )
{
	++g_checks;
	if ( !cond ) {
		++g_failures;
		std::fprintf( stderr, "FAIL: %s\n", msg );
	}
}

// Deterministic constant-amplitude stereo test stream (tracks exact frame cursor).
class ConstStream final : public dfmusic::AudioStream
{
public:
	ConstStream( int16_t leftVal, int16_t rightVal, int rate, int64_t totalFrames )
		: m_l( leftVal ), m_r( rightVal ), m_rate( rate ), m_total( totalFrames )
	{
	}

	int     SampleRate() const override { return m_rate; }
	int     Channels() const override { return 2; }
	int64_t TotalFrames() const override { return m_total; }
	int64_t CurrentFrame() const override { return m_pos; }

	bool SeekFrame( int64_t frame ) override
	{
		m_pos = ( m_total > 0 ) ? ( frame % m_total ) : 0;
		return true;
	}

	int ReadStereo16( int16_t *dst, int maxFrames, bool loop ) override
	{
		int done = 0;
		while ( done < maxFrames ) {
			if ( m_pos >= m_total ) {
				if ( !loop ) break;
				m_pos = 0;
			}
			dst[done * 2 + 0] = m_l;
			dst[done * 2 + 1] = m_r;
			++done;
			++m_pos;
		}
		return done;
	}

private:
	int16_t m_l;
	int16_t m_r;
	int     m_rate;
	int64_t m_total;
	int64_t m_pos = 0;
};

static void TestManifestIncludeAndExtend()
{
	std::map<std::string, std::string> vfs;
	vfs["shared/common_stingers.dfscript"] =
		"@version 1\n"
		"@kind music\n\n"
		"%common_stingers {\n"
		"  secret_found: music/stinger_secret.ogg\n"
		"  saber_ignite: music/stinger_saber.ogg\n"
		"}\n";

	vfs["music/danuta.dfscript"] =
		"@version 1\n"
		"@kind music\n\n"
		"@include shared/common_stingers.dfscript\n\n"
		"cue {\n"
		"  id: df1_m01_danuta\n"
		"  bpm: 92\n"
		"  meter: 4/4\n"
		"  quantize_bars: 2\n"
		"  combat_cooldown: 6.0\n"
		"  duck_db: -4.5\n"
		"  layers {\n"
		"    explore: music/explore.ogg\n"
		"    tension: music/tension.ogg\n"
		"    combat: music/combat.ogg\n"
		"  }\n"
		"  boss {\n"
		"    loop: music/boss1.ogg\n"
		"    phase2: music/boss2.ogg\n"
		"    tail: music/boss_tail.ogg\n"
		"  }\n"
		"  setpiece {\n"
		"    stage1: music/sp1.ogg\n"
		"    stage2: music/sp2.ogg\n"
		"  }\n"
		"  transitions {\n"
		"    to_combat: music/tr_combat.ogg\n"
		"    to_explore: music/tr_explore.ogg\n"
		"  }\n"
		"  stingers {\n"
		"    @extend %common_stingers\n"
		"    vault_opened: music/stinger_vault.ogg\n"
		"  }\n"
		"}\n";

	auto reader = [&]( const std::string &path, std::string &out, std::string &err ) -> bool {
		auto it = vfs.find( path );
		if ( it == vfs.end() ) { err = "not found: " + path; return false; }
		out = it->second;
		return true;
	};

	dfmusic::CueManifest m;
	std::string err;
	Check( dfmusic::LoadCueManifest( "music/danuta.dfscript", reader, m, err ),
	       "LoadCueManifest resolves @include and @extend %common_stingers" );
	Check( m.id == "df1_m01_danuta", "cue id parsed" );
	Check( std::fabs( m.bpm - 92.0 ) < 1e-6, "bpm = 92" );
	Check( m.meterNum == 4 && m.meterDen == 4, "meter = 4/4" );
	Check( m.quantizeBars == 2, "quantize_bars = 2" );
	Check( std::fabs( m.combatCooldown - 6.0 ) < 1e-6, "combat_cooldown = 6.0" );
	Check( std::fabs( m.duckDb - ( -4.5 ) ) < 1e-6, "duck_db = -4.5" );
	Check( m.layerExplore == "music/explore.ogg", "explore layer" );
	Check( m.layerTension == "music/tension.ogg", "tension layer" );
	Check( m.layerCombat == "music/combat.ogg", "combat layer" );
	Check( m.bossLoop == "music/boss1.ogg" && m.bossPhase2 == "music/boss2.ogg", "boss phases" );
	Check( m.setpieceStages.size() == 2 && m.setpieceStages[1] == "music/sp2.ogg", "setpiece stages" );
	Check( m.transitions["to_combat"] == "music/tr_combat.ogg", "transition bridge parsed" );
	Check( m.stingers.size() == 3 && m.stingers["secret_found"] == "music/stinger_secret.ogg"
	       && m.stingers["vault_opened"] == "music/stinger_vault.ogg",
	       "stingers inherited from @include %common_stingers + local override" );
}

static void TestBarGridPrecision92Bpm()
{
	// 92 BPM, 4/4, 48000 Hz => barSamples = (60/92)*4*48000 = 125217.39130434782...
	dfmusic::CueManifest m;
	m.bpm = 92.0;
	m.meterNum = 4;
	m.meterDen = 4;
	m.quantizeBars = 2;

	const double exactBar = ( 60.0 / 92.0 ) * 4.0 * 48000.0;
	const int64_t bar128 = m.BarStartFrame( 128, 48000 );
	const int64_t expected128 = static_cast<int64_t>( std::llround( 128.0 * exactBar ) );
	Check( bar128 == expected128, "bar 128 at 92 BPM / 48 kHz has zero cumulative drift" );
	// Integer truncation of barSamples would be 128 * 125217 = 16027776 (50 samples off!).
	Check( std::llabs( bar128 - ( 128LL * 125217LL ) ) == 50, "exact double avoids 50-sample integer truncation drift" );

	// Quantize mid-bar 1 -> snaps to bar 2.
	const int64_t bar2 = m.BarStartFrame( 2, 48000 );
	Check( m.NextQuantizeFrame( 50000, 48000 ) == bar2, "NextQuantizeFrame mid-bar 0 snaps to bar 2" );
	Check( m.NextQuantizeFrame( bar2, 48000 ) == m.BarStartFrame( 4, 48000 ), "NextQuantizeFrame at bar 2 snaps to bar 4" );
}

static void TestRealVorbisOggStream( const std::string &oggPath )
{
	std::ifstream f( oggPath, std::ios::binary );
	Check( f.good(), "open tone_stereo.ogg fixture" );
	if ( !f.good() ) return;
	std::vector<uint8_t> bytes( ( std::istreambuf_iterator<char>( f ) ), std::istreambuf_iterator<char>() );
	std::string err;
	auto stream = dfmusic::OpenVorbisMemoryStream( std::move( bytes ), err );
	Check( stream != nullptr, "OpenVorbisMemoryStream decodes real OGG fixture" );
	if ( !stream ) return;
	Check( stream->SampleRate() > 0 && stream->TotalFrames() > 0, "OGG stream has valid rate and length" );

	// Read past the end with loop=true to verify seamless wrap-around.
	const int total = static_cast<int>( stream->TotalFrames() );
	std::vector<int16_t> buf( static_cast<size_t>( total + 512 ) * 2, 0 );
	int got = 0;
	while ( got < total + 512 ) {
		const int chunk = std::min( 1024, ( total + 512 ) - got );
		const int n = stream->ReadStereo16( buf.data() + got * 2, chunk, true );
		if ( n <= 0 ) break;
		got += n;
	}
	Check( got == total + 512, "OGG stream seamlessly loops past EOF" );
	bool hasAudio = false;
	for ( int16_t s : buf ) {
		if ( s != 0 ) { hasAudio = true; break; }
	}
	Check( hasAudio, "OGG stream produced non-zero PCM audio" );
}

static void TestEngineVerticalHorizontalHysteresisDuckingAndSave()
{
	dfmusic::CueManifest m;
	m.id             = "test_cue";
	m.bpm            = 120.0; // 1 bar = 2.0 s = 96000 frames @ 48 kHz
	m.meterNum       = 4;
	m.meterDen       = 4;
	m.quantizeBars   = 1;     // quantize every 1 bar (96000 frames)
	m.combatCooldown = 5.0;   // 5 s hysteresis
	m.duckDb         = -6.0;  // ~0.501x linear
	m.duckAttackSec  = 0.25;
	m.duckReleaseSec = 0.50;
	m.crossfadeBars  = 0.5;   // 1.0 s vertical crossfade
	m.silenceFadeSec = 1.0;
	m.layerExplore   = "stem:explore";
	m.layerTension   = "stem:tension";
	m.layerCombat    = "stem:combat";
	m.bossLoop       = "horiz:boss";
	m.transitions["to_boss"] = "tr:boss";
	m.stingers["secret"]     = "st:secret";

	dfmusic::EngineConfig cfg;
	cfg.sampleRateHz = 48000;
	cfg.openStream = []( const std::string &path, std::string & /*err*/ ) -> std::unique_ptr<dfmusic::AudioStream> {
		if ( path == "stem:explore" ) return std::make_unique<ConstStream>( 10000, 10000, 48000, 480000 );
		if ( path == "stem:tension" ) return std::make_unique<ConstStream>( 5000, 5000, 48000, 480000 );
		if ( path == "stem:combat" )  return std::make_unique<ConstStream>( 20000, 20000, 48000, 480000 );
		if ( path == "horiz:boss" )   return std::make_unique<ConstStream>( 15000, -15000, 48000, 480000 );
		if ( path == "tr:boss" )      return std::make_unique<ConstStream>( 4000, 4000, 48000, 4800 );
		if ( path == "st:secret" )    return std::make_unique<ConstStream>( 8000, 8000, 48000, 2400 );
		return nullptr;
	};

	dfmusic::Engine eng( cfg );
	std::string err;
	Check( eng.LoadCue( m, err, "music/test.dfscript" ), "Engine::LoadCue with synthetic streams" );

	std::vector<int16_t> pcm( 4096 * 2, 0 );
	std::vector<int16_t> sec( 4096 * 2, 0 );

	// 1. Fade in Explore over 0.6s (28800 frames).
	int totalFrames = 0;
	while ( totalFrames < 28800 ) {
		const int n = eng.MixPrimary( pcm.data(), 2400, 48000 );
		totalFrames += n;
	}
	auto tel = eng.GetTelemetry();
	Check( tel.activeState == dfmusic::State::Explore, "active state is Explore" );
	Check( std::fabs( tel.masterGain - 1.0f ) < 0.01f, "master fade-in reached 1.0" );
	Check( std::abs( pcm[2399 * 2] - 10000 ) <= 2, "Explore PCM level matches stem (~10000)" );

	// 2. Voice auto-ducking (-6 dB => ~0.501x linear over 0.25s = 12000 frames).
	eng.SetVoiceActive( true );
	for ( int i = 0; i < 6; ++i ) eng.MixPrimary( pcm.data(), 2400, 48000 );
	tel = eng.GetTelemetry();
	Check( tel.duckGain < 0.55f && tel.duckGain > 0.48f, "voice auto-ducking attenuated music by ~-6 dB" );
	Check( pcm[2399 * 2] < 5500 && pcm[2399 * 2] > 4800, "ducked PCM amplitude ~5012" );

	eng.SetVoiceActive( false );
	for ( int i = 0; i < 12; ++i ) eng.MixPrimary( pcm.data(), 2400, 48000 );
	tel = eng.GetTelemetry();
	Check( tel.duckGain > 0.98f, "voice ducking smoothly released back to 1.0" );

	// 3. Stinger on Stream 1 without stopping Stream 0.
	Check( eng.TriggerStinger( "secret" ), "TriggerStinger(secret) succeeded" );
	const int secGot = eng.MixSecondary( sec.data(), 2400, 48000 );
	Check( secGot == 2400 && std::abs( sec[0] - 8000 ) <= 2, "stinger rendered on Stream 1" );
	Check( eng.MixSecondary( sec.data(), 2400, 48000 ) == 0, "one-shot stinger finished cleanly" );

	// 4. Vertical Combat + 5-second COMBAT hysteresis.
	eng.RequestState( dfmusic::State::Combat );
	for ( int i = 0; i < 24; ++i ) eng.MixPrimary( pcm.data(), 2400, 48000 ); // 1.2s
	tel = eng.GetTelemetry();
	Check( tel.activeState == dfmusic::State::Combat && tel.stemGain[2] > 0.95f,
	       "Combat vertical layer faded in smoothly" );

	// Request Explore -> must hold Combat for 5s hysteresis!
	eng.RequestState( dfmusic::State::Explore );
	for ( int i = 0; i < 40; ++i ) eng.MixPrimary( pcm.data(), 2400, 48000 ); // 2.0s < 5.0s
	tel = eng.GetTelemetry();
	Check( tel.activeState == dfmusic::State::Combat && tel.combatCooldownRemaining > 2.5,
	       "COMBAT hysteresis holds Combat during cooldown" );

	// Mix another 3.5s -> cooldown expires, switches back to Explore!
	for ( int i = 0; i < 70; ++i ) eng.MixPrimary( pcm.data(), 2400, 48000 );
	tel = eng.GetTelemetry();
	Check( tel.activeState == dfmusic::State::Explore, "COMBAT returns to Explore after hysteresis expires" );

	// 5. Quantized horizontal transition to Boss (must wait for exact bar boundary).
	const int64_t curFrame = tel.gridFrame;
	const int64_t expectedSwitch = m.NextQuantizeFrame( curFrame, 48000 );
	eng.RequestState( dfmusic::State::Boss );
	tel = eng.GetTelemetry();
	Check( tel.activeState == dfmusic::State::Explore && tel.pendingSwitchAt == expectedSwitch,
	       "Boss switch quantized to exact bar boundary" );

	while ( eng.GetTelemetry().gridFrame < expectedSwitch ) {
		eng.MixPrimary( pcm.data(), 2400, 48000 );
	}
	tel = eng.GetTelemetry();
	Check( tel.activeState == dfmusic::State::Boss, "Boss activated exactly on bar boundary" );
	Check( eng.MixSecondary( sec.data(), 2400, 48000 ) > 0, "to_boss transition bridge plays on Stream 1" );

	// 6. SaveState round-trip + click-free restore fade-in.
	const dfmusic::SaveState saved = eng.CaptureSaveState();
	const std::string blob = dfmusic::SerializeSaveState( saved );
	dfmusic::SaveState parsed;
	Check( dfmusic::DeserializeSaveState( blob, parsed ), "SaveState deserialize" );
	Check( parsed.cueId == "test_cue" && parsed.state == dfmusic::State::Boss, "SaveState fields preserved" );

	// Restore on same engine without re-reading manifest from disk.
	parsed.cuePath.clear();
	Check( eng.RestoreSaveState( parsed, err ), "RestoreSaveState succeeded" );
	tel = eng.GetTelemetry();
	Check( tel.activeState == dfmusic::State::Boss && tel.masterGain == 0.0f,
	       "RestoreSaveState starts at masterGain 0.0 for click-free fade-in" );
}

static void TestTensionModeLayerVsReplace()
{
	std::map<std::string, std::string> vfs;
	vfs["music/ost_replace.dfscript"] =
		"@version 1\n"
		"@kind music\n"
		"cue {\n"
		"  id: ost_cue\n"
		"  bpm: 120\n"
		"  crossfade_bars: 0.5\n"
		"  tension_mode: replace\n"
		"  layers {\n"
		"    explore: stem:explore\n"
		"    tension: stem:tension\n"
		"    combat: stem:combat\n"
		"  }\n"
		"  transitions {\n"
		"    to_tension: tr:tension\n"
		"  }\n"
		"}\n";
	vfs["music/ost_bad.dfscript"] =
		"@version 1\n"
		"@kind music\n"
		"cue {\n"
		"  id: bad_cue\n"
		"  tension_mode: bogus\n"
		"  layers {\n"
		"    explore: stem:explore\n"
		"  }\n"
		"}\n";

	auto reader = [&]( const std::string &path, std::string &out, std::string &err ) -> bool {
		auto it = vfs.find( path );
		if ( it == vfs.end() ) { err = "not found: " + path; return false; }
		out = it->second;
		return true;
	};

	dfmusic::CueManifest mReplace;
	std::string err;
	Check( dfmusic::LoadCueManifest( "music/ost_replace.dfscript", reader, mReplace, err ),
	       "LoadCueManifest parses tension_mode: replace" );
	Check( mReplace.tensionMode == dfmusic::TensionMode::Replace,
	       "CueManifest::tensionMode == TensionMode::Replace" );

	dfmusic::CueManifest mBad;
	Check( !dfmusic::LoadCueManifest( "music/ost_bad.dfscript", reader, mBad, err ),
	       "LoadCueManifest rejects invalid tension_mode" );

	dfmusic::EngineConfig cfg;
	cfg.sampleRateHz = 48000;
	cfg.openStream = []( const std::string &path, std::string & /*err*/ ) -> std::unique_ptr<dfmusic::AudioStream> {
		if ( path == "stem:explore" ) return std::make_unique<ConstStream>( 10000, 10000, 48000, 480000 );
		if ( path == "stem:tension" ) return std::make_unique<ConstStream>( 6000, 6000, 48000, 480000 );
		if ( path == "stem:combat" )  return std::make_unique<ConstStream>( 20000, 20000, 48000, 480000 );
		if ( path == "tr:tension" )   return std::make_unique<ConstStream>( 3000, 3000, 48000, 2400 );
		return nullptr;
	};

	std::vector<int16_t> pcm( 2400 * 2, 0 );
	std::vector<int16_t> sec( 2400 * 2, 0 );

	// 1. Replace mode: Explore must fade to 0.0 and Tension to 1.0 (PCM == 6000, NOT 0.65*10000 + 6000 = 12500).
	{
		dfmusic::Engine eng( cfg );
		Check( eng.LoadCue( mReplace, err ), "LoadCue(replace mode)" );
		for ( int i = 0; i < 16; ++i ) eng.MixPrimary( pcm.data(), 2400, 48000 );
		eng.RequestState( dfmusic::State::Tension );
		Check( eng.MixSecondary( sec.data(), 2400, 48000 ) == 2400 && std::abs( sec[0] - 3000 ) <= 2,
		       "to_tension transition bridge plays on Stream 1" );
		for ( int i = 0; i < 24; ++i ) eng.MixPrimary( pcm.data(), 2400, 48000 );
		const auto tel = eng.GetTelemetry();
		Check( tel.activeState == dfmusic::State::Tension, "Replace mode active state is Tension" );
		Check( tel.stemGain[0] < 0.02f && tel.stemGain[1] > 0.98f,
		       "Replace mode mutes Explore (0.0) and plays Tension (1.0)" );
		Check( std::abs( pcm[2399 * 2] - 6000 ) <= 10,
		       "Replace mode PCM amplitude matches pure Tension (~6000)" );
	}

	// 2. Default Layer mode: Explore stays at 0.65 + Tension at 1.0 (PCM == 12500).
	{
		dfmusic::CueManifest mLayer = mReplace;
		mLayer.tensionMode = dfmusic::TensionMode::Layer;
		dfmusic::Engine eng( cfg );
		Check( eng.LoadCue( mLayer, err ), "LoadCue(layer mode)" );
		for ( int i = 0; i < 16; ++i ) eng.MixPrimary( pcm.data(), 2400, 48000 );
		eng.RequestState( dfmusic::State::Tension );
		for ( int i = 0; i < 24; ++i ) eng.MixPrimary( pcm.data(), 2400, 48000 );
		const auto tel = eng.GetTelemetry();
		Check( std::fabs( tel.stemGain[0] - 0.65f ) < 0.02f && tel.stemGain[1] > 0.98f,
		       "Layer mode keeps Explore at 0.65 and Tension at 1.0" );
		Check( std::abs( pcm[2399 * 2] - 12500 ) <= 20,
		       "Layer mode PCM amplitude sums 0.65*Explore + Tension (~12500)" );
	}
}

int main( int argc, char **argv )
{
	const std::string oggPath = ( argc > 1 && argv[1] && argv[1][0] )
		? std::string( argv[1] )
		: std::string( "tools/verify/fixtures/tone_stereo.ogg" );

	TestManifestIncludeAndExtend();
	TestBarGridPrecision92Bpm();
	TestRealVorbisOggStream( oggPath );
	TestEngineVerticalHorizontalHysteresisDuckingAndSave();
	TestTensionModeLayerVsReplace();

	std::printf( "dfmusic_test: %d checks, %d failures\n", g_checks, g_failures );
	return g_failures == 0 ? 0 : 1;
}
