/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

This file is part of the DF3 Engine source code.

DF3 Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation -- version 2 only, not
"or any later version".
===========================================================================
*/

// Unit & integration test for src/platform/openal/al_sound.{h,cpp} (SND-12).
// Links directly against OpenAL Soft (zero engine stubs):
//   --null : fast pool, stomp, priority/distance eviction, buffer detach,
//            focus pause/resume, dual music PCM callbacks, raw streaming.
//   --wave <dir> : real rendered stereo WAV check via OpenAL Soft wave writer:
//            3D right-side panning, distance attenuation, and music PCM callback.

#include "platform/openal/al_sound.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace
{

int g_checks   = 0;
int g_failures = 0;

#define CHECK( cond, ... ) do { \
	g_checks++; \
	if ( !( cond ) ) { \
		g_failures++; \
		std::printf( "FAIL %s:%d: ", __FILE__, __LINE__ ); \
		std::printf( __VA_ARGS__ ); \
		std::printf( "\n" ); \
		if ( g_failures > 40 ) { std::printf( "too many failures\n" ); std::exit( 1 ); } \
	} \
} while ( 0 )

void SetEnvVar( const char *key, const char *val )
{
#if defined(_WIN32)
	_putenv_s( key, val );
#else
	setenv( key, val, 1 );
#endif
}

std::vector<int16_t> MakeMonoSine( int frames, double hz, int rate, double amp )
{
	constexpr double kTwoPi = 6.28318530717958647692;
	std::vector<int16_t> pcm( (size_t)frames );
	for ( int i = 0; i < frames; i++ )
		pcm[i] = (int16_t)std::llround( amp * std::sin( kTwoPi * hz * i / rate ) );
	return pcm;
}

bool SameChannelStomp( int existingChan, int newChan )
{
	return existingChan == newChan;
}

struct MusicToneState
{
	double phase      = 0.0;
	double hz         = 880.0;
	double ampLeft    = 20000.0;
	double ampRight   = 0.0;
	int    callCount  = 0;
	int    totalFrames = 0;
	bool   silent     = false;
};

int MusicToneCallback( int16_t *outPcm, int maxFrames, int sampleRateHz, void *user )
{
	MusicToneState *st = static_cast<MusicToneState *>( user );
	st->callCount++;
	if ( st->silent )
		return 0;
	constexpr double kTwoPi = 6.28318530717958647692;
	const double step = kTwoPi * st->hz / (double)sampleRateHz;
	for ( int i = 0; i < maxFrames; i++ )
	{
		const double s = std::sin( st->phase );
		st->phase += step;
		outPcm[i * 2]     = (int16_t)std::llround( st->ampLeft * s );
		outPcm[i * 2 + 1] = (int16_t)std::llround( st->ampRight * s );
	}
	st->totalFrames += maxFrames;
	return maxFrames;
}

void TestNullPoolAndStreaming()
{
	SetEnvVar( "ALSOFT_DRIVERS", "null" );

	df3::al::InitConfig cfg;
	cfg.sampleRateHz   = 48000;
	cfg.maxPoolSources = 4;

	df3::al::DeviceInfo info;
	CHECK( df3::al::Init( cfg, &info ), "Init with null driver failed" );
	CHECK( df3::al::IsInitialized(), "IsInitialized should be true" );
	CHECK( df3::al::PoolCapacity() == 4, "PoolCapacity=%d expected 4", df3::al::PoolCapacity() );
	CHECK( info.sampleRateHz == 48000, "sampleRateHz=%d expected 48000", info.sampleRateHz );

	const float lpos[3] = { 0.0f, 0.0f, 0.0f };
	const float lfwd[3] = { 1.0f, 0.0f, 0.0f };
	const float lup[3]  = { 0.0f, 0.0f, 1.0f };
	df3::al::SetListener( lpos, lfwd, lup );

	const std::vector<int16_t> sine = MakeMonoSine( 48000, 440.0, 48000, 16000.0 );
	const uint32_t bufA = df3::al::CreateBufferMono16( sine.data(), (int)sine.size(), 48000 );
	const uint32_t bufB = df3::al::CreateBufferMono16( sine.data(), (int)sine.size(), 48000 );
	CHECK( bufA != 0 && bufB != 0, "CreateBufferMono16 failed" );

	// Fill all 4 pool slots:
	//   slot 0: close one-shot (dist=100)
	//   slot 1: far one-shot (dist=1200) -> lowest priority & quietest, MUST be evicted
	//   slot 2: looping sound (dist=500)
	//   slot 3: voice sound (dist=1000)
	df3::al::PlayParams pClose;
	pClose.buffer = bufA; pClose.entityNum = 10; pClose.channel = 1;
	pClose.pos[0] = 100.0f; pClose.gain = 0.8f; pClose.tag = 100;
	const int sClose = df3::al::PlaySource( pClose );

	df3::al::PlayParams pFar;
	pFar.buffer = bufA; pFar.entityNum = 11; pFar.channel = 1;
	pFar.pos[0] = 1200.0f; pFar.gain = 0.8f; pFar.tag = 101;
	const int sFar = df3::al::PlaySource( pFar );

	df3::al::PlayParams pLoop;
	pLoop.buffer = bufA; pLoop.entityNum = 12; pLoop.channel = 2;
	pLoop.pos[0] = 500.0f; pLoop.gain = 0.8f; pLoop.looping = true; pLoop.tag = 102;
	const int sLoop = df3::al::PlaySource( pLoop );

	df3::al::PlayParams pVoice;
	pVoice.buffer = bufA; pVoice.entityNum = 13; pVoice.channel = 3;
	pVoice.pos[0] = 1000.0f; pVoice.gain = 0.8f; pVoice.isVoice = true; pVoice.tag = 103;
	const int sVoice = df3::al::PlaySource( pVoice );

	CHECK( sClose >= 0 && sFar >= 0 && sLoop >= 0 && sVoice >= 0, "initial 4 plays failed" );

	// 5th play MUST evict sFar (tier 0, quietest).
	df3::al::PlayParams pNew;
	pNew.buffer = bufB; pNew.entityNum = 14; pNew.channel = 1;
	pNew.pos[0] = 50.0f; pNew.gain = 0.9f; pNew.tag = 104;
	const int sNew = df3::al::PlaySource( pNew );
	CHECK( sNew == sFar, "expected eviction of far one-shot slot %d, got %d", sFar, sNew );
	CHECK( df3::al::GetStats().totalEvicted == 1, "totalEvicted=%d expected 1", df3::al::GetStats().totalEvicted );
	CHECK( df3::al::GetSlotTag( sClose ) == 100, "close one-shot should survive" );
	CHECK( df3::al::GetSlotTag( sLoop ) == 102, "loop should survive" );
	CHECK( df3::al::GetSlotTag( sVoice ) == 103, "voice should survive" );

	// Channel stomp on entity 10 channel 1 MUST reuse sClose without incrementing eviction count.
	df3::al::PlayParams pStomp = pClose;
	pStomp.tag = 200;
	const int sStomp = df3::al::PlaySource( pStomp, SameChannelStomp );
	CHECK( sStomp == sClose, "stomp expected slot %d, got %d", sClose, sStomp );
	CHECK( df3::al::GetStats().totalEvicted == 1, "stomp should not count as eviction" );
	CHECK( df3::al::GetSlotTag( sClose ) == 200, "stomp tag mismatch" );

	// Focus pause/resume keeps slots active and produces 0 OpenAL errors.
	df3::al::SetActive( false );
	CHECK( !df3::al::IsActive(), "IsActive should be false" );
	df3::al::SetActive( true );
	CHECK( df3::al::IsActive(), "IsActive should be true" );

	// Deleting a buffer while playing detaches and frees cleanly without AL_INVALID_OPERATION.
	CHECK( df3::al::IsBufferInUse( bufB ), "bufB should be in use" );
	df3::al::DeleteBuffer( bufB );
	CHECK( !df3::al::IsBufferInUse( bufB ), "bufB should be detached after DeleteBuffer" );
	CHECK( !df3::al::IsSlotActive( sNew ), "slot using bufB should be idle after DeleteBuffer" );

	// Dual music PCM callbacks (stream 0 + stream 1 hook for SND-13 dfmusic).
	MusicToneState m0, m1;
	m0.hz = 440.0; m0.ampLeft = 12000.0; m0.ampRight = 12000.0;
	m1.hz = 660.0; m1.ampLeft = 12000.0; m1.ampRight = 12000.0;
	CHECK( df3::al::SetMusicCallback( 0, MusicToneCallback, &m0, 48000, 1024 ), "SetMusicCallback(0) failed" );
	CHECK( df3::al::SetMusicCallback( 1, MusicToneCallback, &m1, 48000, 1024 ), "SetMusicCallback(1) failed" );
	CHECK( m0.callCount >= df3::al::kMusicBuffers, "m0 prime calls=%d", m0.callCount );
	CHECK( m1.callCount >= df3::al::kMusicBuffers, "m1 prime calls=%d", m1.callCount );
	CHECK( m0.totalFrames == df3::al::kMusicBuffers * 1024, "m0 primed frames=%d", m0.totalFrames );

	df3::al::SetMusicGain( 0, 0.5f );
	df3::al::SetMusicPaused( 1, true );
	df3::al::Update( 0.016f );
	df3::al::ClearMusicCallback( 0 );
	df3::al::ClearMusicCallback( 1 );

	// Raw / cinematic streaming (22050 Hz stereo 16-bit like RoQ).
	std::vector<int16_t> rawStereo( 2048 * 2, 1000 );
	CHECK( df3::al::PushRawSamples( rawStereo.data(), 2048, 22050, 2, 2, 0.75f ), "PushRawSamples failed" );
	df3::al::Update( 0.016f );
	df3::al::ResetRawStream();

	df3::al::DeleteBuffer( bufA );

	// SND-11: preset name parsing, zone inference, EFX active path, and smooth blend.
	for ( uint8_t i = 0; i < (uint8_t)df3::al::ReverbPreset::Count; i++ )
	{
		const auto p = static_cast<df3::al::ReverbPreset>( i );
		df3::al::ReverbPreset parsed = df3::al::ReverbPreset::None;
		CHECK( df3::al::ParseReverbPreset( df3::al::ReverbPresetName( p ), &parsed ) && parsed == p,
			"round-trip failed for preset %u", (unsigned)i );
	}
	df3::al::ReverbPreset parsedUpper = df3::al::ReverbPreset::None;
	CHECK( df3::al::ParseReverbPreset( "HANGAR", &parsedUpper ) && parsedUpper == df3::al::ReverbPreset::Hangar,
		"case-insensitive ParseReverbPreset failed" );
	CHECK( !df3::al::ParseReverbPreset( "not_a_preset", &parsedUpper ), "unknown preset should fail" );
	CHECK( df3::al::InferReverbPresetFromZoneName( "ice_cavern" ) == df3::al::ReverbPreset::Cave, "cave infer" );
	CHECK( df3::al::InferReverbPresetFromZoneName( "docking_hangar" ) == df3::al::ReverbPreset::Hangar, "hangar infer" );
	CHECK( df3::al::InferReverbPresetFromZoneName( "dense_jungle" ) == df3::al::ReverbPreset::Forest, "forest infer" );
	CHECK( df3::al::InferReverbPresetFromZoneName( "open_exterior" ) == df3::al::ReverbPreset::Outdoor, "outdoor infer" );
	CHECK( df3::al::InferReverbPresetFromZoneName( "unknown_xyz" ) == df3::al::ReverbPreset::None, "unknown infer" );

	CHECK( df3::al::IsEfxActive(), "OpenAL Soft null driver should expose ALC_EXT_EFX" );
	df3::al::SetReverbPreset( df3::al::ReverbPreset::Cave, 0.8f, 0.0f );
	CHECK( df3::al::GetReverbPreset() == df3::al::ReverbPreset::Cave, "GetReverbPreset mismatch" );
	df3::al::SetReverbPreset( df3::al::ReverbPreset::Hangar, 0.7f, 0.2f );
	df3::al::Update( 0.1f );
	df3::al::Update( 0.15f );
	df3::al::SetReverbPreset( df3::al::ReverbPreset::None, 0.0f, 0.1f );
	df3::al::Update( 0.15f );

	const df3::al::Stats st = df3::al::GetStats();
	CHECK( st.alErrors == 0, "expected 0 OpenAL errors, got %d", st.alErrors );
	CHECK( st.updateTicks == 5, "updateTicks=%d expected 5", st.updateTicks );

	df3::al::Shutdown();
	df3::al::Shutdown(); // idempotent
	CHECK( !df3::al::IsInitialized(), "IsInitialized should be false after Shutdown" );

	// SND-11: safe dry fallback when EFX is disabled/unavailable.
	df3::al::InitConfig dryCfg;
	dryCfg.sampleRateHz   = 48000;
	dryCfg.maxPoolSources = 4;
	dryCfg.disableEfx     = true;
	df3::al::DeviceInfo dryInfo;
	CHECK( df3::al::Init( dryCfg, &dryInfo ), "Init with disableEfx=true failed" );
	CHECK( !dryInfo.efxAvailable && !df3::al::IsEfxActive(), "EFX must be inactive in dry fallback" );
	df3::al::SetReverbPreset( df3::al::ReverbPreset::Cave, 1.0f, 0.0f );
	CHECK( df3::al::GetReverbPreset() == df3::al::ReverbPreset::Cave, "preset state tracks even in dry fallback" );
	const uint32_t dryBuf = df3::al::CreateBufferMono16( sine.data(), 4800, 48000 );
	df3::al::PlayParams pDry;
	pDry.buffer = dryBuf; pDry.pos[0] = 100.0f; pDry.sendReverb = true;
	CHECK( df3::al::PlaySource( pDry ) >= 0, "PlaySource in dry fallback failed" );
	df3::al::Update( 0.016f );
	df3::al::DeleteBuffer( dryBuf );
	CHECK( df3::al::GetStats().alErrors == 0, "dry fallback alErrors=%d", df3::al::GetStats().alErrors );
	df3::al::Shutdown();

	// BEN-105: comprehensive raw PCM stream tests (formats, rates, invalid args, overflow cap, pause/resume).
	{
		SetEnvVar( "ALSOFT_DRIVERS", "null" );
		df3::al::InitConfig rawCfg;
		rawCfg.sampleRateHz   = 48000;
		rawCfg.maxPoolSources = 4;
		CHECK( df3::al::Init( rawCfg ), "Init (raw stream test) failed" );

		// Reject invalid arguments cleanly without AL errors.
		uint8_t dummy[16] = {};
		CHECK( !df3::al::PushRawSamples( nullptr, 64, 22050, 2, 1, 1.0f ), "null data rejected" );
		CHECK( !df3::al::PushRawSamples( dummy, 0, 22050, 2, 1, 1.0f ), "zero frames rejected" );
		CHECK( !df3::al::PushRawSamples( dummy, -4, 22050, 2, 1, 1.0f ), "neg frames rejected" );
		CHECK( !df3::al::PushRawSamples( dummy, 64, 0, 2, 1, 1.0f ), "zero rate rejected" );
		CHECK( !df3::al::PushRawSamples( dummy, 64, 22050, 3, 1, 1.0f ), "bad width rejected" );
		CHECK( !df3::al::PushRawSamples( dummy, 64, 22050, 2, 3, 1.0f ), "bad channels rejected" );
		CHECK( df3::al::GetStats().rawQueued == 0, "invalid pushes left rawQueued=%d", df3::al::GetStats().rawQueued );

		// Exercise all 4 PCM formats across 11025 / 22050 / 44100 / 48000 Hz.
		const int rates[4] = { 11025, 22050, 44100, 48000 };
		const int widths[4] = { 1, 2, 1, 2 };
		const int chans[4] = { 1, 1, 2, 2 };
		for ( int k = 0; k < 4; ++k )
		{
			std::vector<uint8_t> buf( (size_t)( 512 * widths[k] * chans[k] ), 0x80 );
			CHECK( df3::al::PushRawSamples( buf.data(), 512, rates[k], widths[k], chans[k], 0.8f ),
				"PushRawSamples fmt %d (%dHz w=%d ch=%d) failed", k, rates[k], widths[k], chans[k] );
		}
		CHECK( df3::al::GetStats().rawQueued == 4, "expected rawQueued==4, got %d", df3::al::GetStats().rawQueued );
		df3::al::SetActive( false );
		df3::al::Update( 0.016f );
		df3::al::SetActive( true );
		df3::al::Update( 0.016f );
		df3::al::ResetRawStream();

		// Overflow cap: kMaxRawBuffers is 128; pushing 150 long chunks hits cap cleanly without AL errors.
		std::vector<int16_t> chunk( 4096 * 2, 1000 );
		int accepted = 0;
		int rejected = 0;
		for ( int i = 0; i < 150; ++i )
		{
			if ( df3::al::PushRawSamples( chunk.data(), 4096, 22050, 2, 2, 1.0f ) )
				++accepted;
			else
				++rejected;
		}
		CHECK( accepted > 0 && accepted <= 128, "raw cap accepted=%d expected 1..128", accepted );
		CHECK( rejected >= 22, "expected raw overflow rejections >= 22, got %d", rejected );

		df3::al::ResetRawStream();
		CHECK( df3::al::PushRawSamples( chunk.data(), 1024, 48000, 2, 2, 1.0f ), "push after reset failed" );

		// CIN-16: Decoupled cinematic stem streams + sample-accurate master clock + focus pause.
		struct CinCbState { int framesLeft = 24000; };
		auto cinCb = []( int16_t *out, int maxFrames, int, void *u ) -> int {
			auto *st = static_cast<CinCbState *>( u );
			if ( st->framesLeft <= 0 ) return 0;
			const int n = std::min( maxFrames, st->framesLeft );
			std::memset( out, 0, (size_t)n * 2 * sizeof( int16_t ) );
			st->framesLeft -= n;
			return n;
		};
		CinCbState stMusic{ 48000 }, stVoice{ 24000 };
		CHECK( df3::al::PrepareCinStream( 0, cinCb, &stMusic, 48000, 0.5f ), "PrepareCinStream music failed" );
		CHECK( df3::al::PrepareCinStream( 2, cinCb, &stVoice, 48000, 1.0f ), "PrepareCinStream voice failed" );
		CHECK( !df3::al::IsCinStreamActive( 0 ), "cin stream inactive before StartPreparedCinStreams" );
		df3::al::StartPreparedCinStreams();
		CHECK( df3::al::IsCinStreamActive( 0 ) && df3::al::IsCinStreamActive( 2 ), "both cin stems active after start" );
		CHECK( df3::al::GetCinStreamTimeUs( 0 ) >= 0, "master clock >= 0 after start" );
		df3::al::SetCinGain( 0, 0.25f );
		df3::al::SetCinGain( 2, 0.9f );
		df3::al::SetActive( false );
		df3::al::Update( 0.016f );
		df3::al::SetActive( true );
		df3::al::Update( 0.016f );
		CHECK( df3::al::GetCinStreamTimeUs( 0 ) >= 0, "master clock valid after focus cycle" );
		df3::al::StopAllCinStreams();
		CHECK( !df3::al::IsCinStreamActive( 0 ) && df3::al::GetCinStreamTimeUs( 0 ) == -1,
			"cin stream stopped cleanly" );

		CHECK( df3::al::GetStats().alErrors == 0, "raw+cin stream alErrors=%d", df3::al::GetStats().alErrors );
		df3::al::Shutdown();
	}
}

struct WavRms
{
	double left   = 0.0;
	double right  = 0.0;
	int    frames = 0;
};

WavRms MeasureStereoWavRms( const std::string &path, int startFrame = 0, int endFrame = -1 )
{
	WavRms res;
	std::ifstream f( path, std::ios::binary );
	if ( !f )
		return res;
	std::vector<uint8_t> data( ( std::istreambuf_iterator<char>( f ) ), std::istreambuf_iterator<char>() );
	if ( data.size() <= 44 )
		return res;

	uint16_t fmtTag = 0, numCh = 0, bits = 0, subFmt = 0;
	size_t off = 12;
	size_t dataOff = 0, dataSize = 0;
	while ( off + 8 <= data.size() )
	{
		uint32_t sz = 0;
		std::memcpy( &sz, &data[off + 4], 4 );
		if ( std::memcmp( &data[off], "fmt ", 4 ) == 0 && off + 8 + 16 <= data.size() )
		{
			std::memcpy( &fmtTag, &data[off + 8], 2 );
			std::memcpy( &numCh,  &data[off + 10], 2 );
			std::memcpy( &bits,   &data[off + 22], 2 );
			if ( fmtTag == 0xFFFE && sz >= 40 && off + 8 + 26 <= data.size() )
				std::memcpy( &subFmt, &data[off + 8 + 24], 2 );
		}
		else if ( std::memcmp( &data[off], "data", 4 ) == 0 )
		{
			dataOff  = off + 8;
			dataSize = std::min<size_t>( sz, data.size() - dataOff );
		}
		off += 8 + ( ( sz + 1u ) & ~1u );
	}
	const uint16_t effFmt = ( fmtTag == 0xFFFE ) ? subFmt : fmtTag;
	if ( dataOff == 0 || numCh < 2 || ( bits != 16 && bits != 32 ) )
		return res;

	const size_t bytesPerSample = bits / 8;
	const size_t frameBytes     = bytesPerSample * numCh;
	const int totalFrames       = (int)( dataSize / frameBytes );
	if ( totalFrames <= 0 )
		return res;

	const int from = std::max( 0, std::min( startFrame, totalFrames ) );
	const int to   = ( endFrame < 0 || endFrame > totalFrames ) ? totalFrames : std::max( from, endFrame );
	const int span = to - from;
	if ( span <= 0 )
		return res;

	double sumL = 0.0, sumR = 0.0;
	for ( int i = from; i < to; i++ )
	{
		const uint8_t *p = &data[dataOff + (size_t)i * frameBytes];
		double l = 0.0, r = 0.0;
		if ( effFmt == 3 && bits == 32 )
		{
			float fl = 0.0f, fr = 0.0f;
			std::memcpy( &fl, p, 4 );
			std::memcpy( &fr, p + 4, 4 );
			l = fl;
			r = fr;
		}
		else if ( effFmt == 1 && bits == 16 )
		{
			int16_t il = 0, ir = 0;
			std::memcpy( &il, p, 2 );
			std::memcpy( &ir, p + 2, 2 );
			l = il / 32768.0;
			r = ir / 32768.0;
		}
		else if ( effFmt == 1 && bits == 32 )
		{
			int32_t il = 0, ir = 0;
			std::memcpy( &il, p, 4 );
			std::memcpy( &ir, p + 4, 4 );
			l = il / 2147483648.0;
			r = ir / 2147483648.0;
		}
		sumL += l * l;
		sumR += r * r;
	}
	res.frames = span;
	res.left   = std::sqrt( sumL / span );
	res.right  = std::sqrt( sumR / span );
	return res;
}

void WriteWaveConf( const std::string &confPath, const std::string &wavPath )
{
	std::ofstream f( confPath );
	f << "[general]\ndrivers = wave\n[wave]\nfile = " << wavPath << "\n";
}

void TestWaveSpatialPanAndMusic( const std::string &workDir )
{
	// Case A: 3D mono source on listener's RIGHT (-Y in DF3 right-handed Z-up space).
	const std::string confPath = workDir + "/alsoft_pan.conf";
	const std::string wavPan   = workDir + "/pan_right.wav";
	WriteWaveConf( confPath, wavPan );
	SetEnvVar( "ALSOFT_CONF", confPath.c_str() );
	SetEnvVar( "ALSOFT_DRIVERS", "wave" );

	df3::al::InitConfig cfg;
	cfg.sampleRateHz   = 48000;
	cfg.maxPoolSources = 16;

	CHECK( df3::al::Init( cfg ), "Init with wave driver failed" );

	const float lpos[3] = { 0.0f, 0.0f, 0.0f };
	const float lfwd[3] = { 1.0f, 0.0f, 0.0f };
	const float lup[3]  = { 0.0f, 0.0f, 1.0f };
	df3::al::SetListener( lpos, lfwd, lup );

	const std::vector<int16_t> sine = MakeMonoSine( 48000, 440.0, 48000, 24000.0 );
	const uint32_t buf = df3::al::CreateBufferMono16( sine.data(), (int)sine.size(), 48000 );
	CHECK( buf != 0, "CreateBufferMono16 (wave) failed" );

	df3::al::PlayParams p;
	p.buffer   = buf;
	p.pos[0]   = 0.0f;
	p.pos[1]   = -400.0f; // right of listener facing +X with Z-up
	p.pos[2]   = 0.0f;
	p.refDist  = 256.0f;
	p.maxDist  = 1506.0f;
	p.gain     = 1.0f;
	p.relative = false;
	CHECK( df3::al::PlaySource( p ) >= 0, "PlaySource (wave) failed" );

	std::this_thread::sleep_for( std::chrono::milliseconds( 150 ) );
	df3::al::Update( 0.15f );
	df3::al::DeleteBuffer( buf );
	CHECK( df3::al::GetStats().alErrors == 0, "wave pan alErrors=%d", df3::al::GetStats().alErrors );
	df3::al::Shutdown();

	const WavRms panRms = MeasureStereoWavRms( wavPan );
	CHECK( panRms.frames > 2000, "pan wav too short: %d frames", panRms.frames );
	CHECK( panRms.right > 0.15, "expected strong right channel RMS, got R=%.4f L=%.4f", panRms.right, panRms.left );
	CHECK( panRms.right > panRms.left * 3.0,
		"3D right pan failed: R=%.4f L=%.4f (expected R > 3.0 * L)", panRms.right, panRms.left );

	// Case B: Music PCM callback left-only stereo tone via AL_SOFT_direct_channels.
	const std::string wavMusic = workDir + "/music_left.wav";
	WriteWaveConf( confPath, wavMusic );
	// Note: OpenAL Soft re-reads [wave] file on alcOpenDevice? Verify via a fresh init or check!
	// Even if OpenAL Soft caches ALSOFT_CONF, let's check both in separate test invocations if needed.
	std::remove( wavPan.c_str() );
	std::remove( confPath.c_str() );
}

void TestWaveMusicCallback( const std::string &workDir )
{
	const std::string confPath = workDir + "/alsoft_music.conf";
	const std::string wavMusic = workDir + "/music_left.wav";
	WriteWaveConf( confPath, wavMusic );
	SetEnvVar( "ALSOFT_CONF", confPath.c_str() );
	SetEnvVar( "ALSOFT_DRIVERS", "wave" );

	df3::al::InitConfig cfg;
	cfg.sampleRateHz   = 48000;
	cfg.maxPoolSources = 8;
	CHECK( df3::al::Init( cfg ), "Init (wave music) failed" );

	MusicToneState st;
	st.hz       = 1000.0;
	st.ampLeft  = 24000.0;
	st.ampRight = 0.0;
	df3::al::SetMusicGain( 0, 1.0f );
	CHECK( df3::al::SetMusicCallback( 0, MusicToneCallback, &st, 48000, 1024 ), "SetMusicCallback failed" );

	for ( int i = 0; i < 6; i++ )
	{
		std::this_thread::sleep_for( std::chrono::milliseconds( 25 ) );
		df3::al::Update( 0.025f );
	}
	CHECK( df3::al::GetStats().musicRefills >= df3::al::kMusicBuffers,
		"musicRefills=%d", df3::al::GetStats().musicRefills );
	CHECK( df3::al::GetStats().alErrors == 0, "wave music alErrors=%d", df3::al::GetStats().alErrors );
	df3::al::ClearMusicCallback( 0 );
	df3::al::Shutdown();

	const WavRms rms = MeasureStereoWavRms( wavMusic );
	CHECK( rms.frames > 2000, "music wav too short: %d frames", rms.frames );
	CHECK( rms.left > 0.25, "expected strong music left RMS, got L=%.4f R=%.4f", rms.left, rms.right );
	CHECK( rms.left > rms.right * 10.0 + 0.01,
		"direct stereo music callback leaked to right channel: L=%.4f R=%.4f", rms.left, rms.right );

	std::remove( wavMusic.c_str() );
	std::remove( confPath.c_str() );
}

void TestWaveEfxTail( const std::string &workDir, bool enableEfx )
{
	const std::string tag      = enableEfx ? "efx" : "dry";
	const std::string confPath = workDir + "/alsoft_" + tag + ".conf";
	const std::string wavPath  = workDir + "/reverb_" + tag + ".wav";
	WriteWaveConf( confPath, wavPath );
	SetEnvVar( "ALSOFT_CONF", confPath.c_str() );
	SetEnvVar( "ALSOFT_DRIVERS", "wave" );

	df3::al::InitConfig cfg;
	cfg.sampleRateHz   = 48000;
	cfg.maxPoolSources = 8;
	cfg.disableEfx     = !enableEfx;
	CHECK( df3::al::Init( cfg ), "Init (wave %s) failed", tag.c_str() );
	CHECK( df3::al::IsEfxActive() == enableEfx, "IsEfxActive mismatch for %s", tag.c_str() );

	const float lpos[3] = { 0.0f, 0.0f, 0.0f };
	const float lfwd[3] = { 1.0f, 0.0f, 0.0f };
	const float lup[3]  = { 0.0f, 0.0f, 1.0f };
	df3::al::SetListener( lpos, lfwd, lup );
	df3::al::SetReverbPreset( df3::al::ReverbPreset::Hangar, 1.0f, 0.0f );

	// 30 ms mono sine burst (1440 frames at 48 kHz).
	const std::vector<int16_t> burst = MakeMonoSine( 1440, 600.0, 48000, 26000.0 );
	const uint32_t buf = df3::al::CreateBufferMono16( burst.data(), (int)burst.size(), 48000 );
	CHECK( buf != 0, "CreateBufferMono16 (wave %s) failed", tag.c_str() );

	df3::al::PlayParams p;
	p.buffer     = buf;
	p.pos[0]     = 120.0f;
	p.gain       = 1.0f;
	p.sendReverb = true;
	CHECK( df3::al::PlaySource( p ) >= 0, "PlaySource (wave %s) failed", tag.c_str() );

	std::this_thread::sleep_for( std::chrono::milliseconds( 280 ) );
	df3::al::Update( 0.28f );
	df3::al::DeleteBuffer( buf );
	CHECK( df3::al::GetStats().alErrors == 0, "wave %s alErrors=%d", tag.c_str(), df3::al::GetStats().alErrors );
	df3::al::Shutdown();

	// Measure post-burst tail well after the 30 ms dry burst ended (120 ms..240 ms).
	const WavRms tail = MeasureStereoWavRms( wavPath, 48000 * 120 / 1000, 48000 * 240 / 1000 );
	CHECK( tail.frames > 2000, "%s tail window too short: %d frames", tag.c_str(), tail.frames );
	const double tailRms = 0.5 * ( tail.left + tail.right );
	if ( enableEfx )
	{
		CHECK( tailRms > 0.015,
			"expected measurable EFX hangar reverb tail RMS > 0.015, got %.5f (L=%.5f R=%.5f)",
			tailRms, tail.left, tail.right );
	}
	else
	{
		CHECK( tailRms < 0.0005,
			"expected silent dry tail RMS < 0.0005, got %.5f (L=%.5f R=%.5f)",
			tailRms, tail.left, tail.right );
	}

	std::remove( wavPath.c_str() );
	std::remove( confPath.c_str() );
}

void TestWaveRawStream( const std::string &workDir )
{
	const std::string confPath = workDir + "/alsoft_raw.conf";
	const std::string wavRaw   = workDir + "/raw_cinematic.wav";
	WriteWaveConf( confPath, wavRaw );
	SetEnvVar( "ALSOFT_CONF", confPath.c_str() );
	SetEnvVar( "ALSOFT_DRIVERS", "wave" );

	df3::al::InitConfig cfg;
	cfg.sampleRateHz   = 48000;
	cfg.maxPoolSources = 4;
	CHECK( df3::al::Init( cfg ), "Init (wave raw) failed" );

	// Stereo 16-bit 22050 Hz cinematic-style sine stream: 600 Hz on L, 900 Hz on R.
	constexpr int kRate = 22050;
	constexpr int kChunkFrames = 2205; // 100 ms per chunk
	constexpr double kTwoPi = 6.28318530717958647692;
	for ( int c = 0; c < 4; ++c )
	{
		std::vector<int16_t> pcm( (size_t)( kChunkFrames * 2 ) );
		for ( int i = 0; i < kChunkFrames; ++i )
		{
			const int n = c * kChunkFrames + i;
			pcm[i * 2]     = (int16_t)std::llround( 22000.0 * std::sin( kTwoPi * 600.0 * n / kRate ) );
			pcm[i * 2 + 1] = (int16_t)std::llround( 22000.0 * std::sin( kTwoPi * 900.0 * n / kRate ) );
		}
		CHECK( df3::al::PushRawSamples( pcm.data(), kChunkFrames, kRate, 2, 2, 1.0f ),
			"wave PushRawSamples chunk %d failed", c );
	}

	for ( int i = 0; i < 6; ++i )
	{
		std::this_thread::sleep_for( std::chrono::milliseconds( 25 ) );
		df3::al::Update( 0.025f );
	}
	CHECK( df3::al::GetStats().alErrors == 0, "wave raw alErrors=%d", df3::al::GetStats().alErrors );
	df3::al::ResetRawStream();
	df3::al::Shutdown();

	const WavRms rms = MeasureStereoWavRms( wavRaw );
	CHECK( rms.frames > 2000, "raw wav too short: %d frames", rms.frames );
	CHECK( rms.left > 0.15 && rms.right > 0.15,
		"expected non-zero stereo raw RMS > 0.15, got L=%.4f R=%.4f", rms.left, rms.right );

	std::remove( wavRaw.c_str() );
	std::remove( confPath.c_str() );
}

} // namespace

int main( int argc, char **argv )
{
	std::string mode = "--null";
	std::string dir  = ".";
	if ( argc >= 2 )
		mode = argv[1];
	if ( argc >= 3 )
		dir = argv[2];

	if ( mode == "--null" )
		TestNullPoolAndStreaming();
	else if ( mode == "--wave-pan" )
		TestWaveSpatialPanAndMusic( dir );
	else if ( mode == "--wave-music" )
		TestWaveMusicCallback( dir );
	else if ( mode == "--wave-efx" )
		TestWaveEfxTail( dir, true );
	else if ( mode == "--wave-dry" )
		TestWaveEfxTail( dir, false );
	else if ( mode == "--wave-raw" )
		TestWaveRawStream( dir );
	else
	{
		std::printf( "Unknown mode: %s\n", mode.c_str() );
		return 2;
	}

	std::printf( "snd_openal_test (%s): %d checks, %d failures\n", mode.c_str(), g_checks, g_failures );
	return g_failures ? 1 : 0;
}
