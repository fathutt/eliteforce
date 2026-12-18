/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for CIN-06 video frame-source interface, opener probing,
// AV1 hard-refusal contract, and BT.709/BT.601 YUV420->RGBA8 conversion.

#include "src/asset/video_source.h"

#include <cmath>
#include <cstdio>
#include <cstring>

static int g_failures = 0;

#define CHECK( cond, msg ) \
	do { \
		if ( !( cond ) ) { \
			std::fprintf( stderr, "FAIL: %s (line %d)\n", msg, __LINE__ ); \
			++g_failures; \
		} \
	} while ( 0 )

namespace
{

class MockSource final : public df3::video::IFrameSource
{
public:
	MockSource()
	{
		m_info.codec = df3::video::Codec::Vp9;
		m_info.width = 4;
		m_info.height = 2;
		m_info.frameSeconds = 1.0 / 25.0;
		m_info.durationSeconds = 0.08;
		m_rgba.assign( 4 * 2 * 4, 0u );
	}

	const df3::video::Info& GetInfo() const override { return m_info; }

	df3::video::StepResult Step( int64_t movieTimeUs, df3::video::AudioCallback onAudio, void* user,
								 bool* outFrameUpdated ) override
	{
		if ( outFrameUpdated ) *outFrameUpdated = false;
		if ( movieTimeUs >= 80000 ) {
			return df3::video::StepResult::End;
		}
		const int targetFrame = (int)( movieTimeUs / 40000 );
		if ( targetFrame != m_frameIndex ) {
			m_frameIndex = targetFrame;
			const uint8_t val = (uint8_t)( 60 + targetFrame * 100 );
			for ( size_t i = 0; i < m_rgba.size(); i += 4 ) {
				m_rgba[i + 0] = val;
				m_rgba[i + 1] = val;
				m_rgba[i + 2] = val;
				m_rgba[i + 3] = 255u;
			}
			if ( outFrameUpdated ) *outFrameUpdated = true;
			if ( onAudio ) {
				const int16_t pcm[4] = { 100, -100, 200, -200 };
				onAudio( pcm, 2, 48000, 2, user );
			}
		}
		return df3::video::StepResult::Ok;
	}

	bool GetCurrentFrame( df3::video::Frame* out ) const override
	{
		if ( m_frameIndex < 0 || !out ) return false;
		out->rgba = m_rgba.data();
		out->width = m_info.width;
		out->height = m_info.height;
		out->ptsUs = (int64_t)m_frameIndex * 40000;
		return true;
	}

	bool Reset() override
	{
		m_frameIndex = -1;
		return true;
	}

private:
	df3::video::Info m_info;
	std::vector<uint8_t> m_rgba;
	int m_frameIndex = -1;
};

std::unique_ptr<df3::video::IFrameSource> OpenRefuseAv1( std::vector<uint8_t> bytes, std::string& outErr )
{
	if ( bytes.size() >= 4 && std::memcmp( bytes.data(), "AV01", 4 ) == 0 ) {
		outErr = "AV1 is reserved but not built yet";
	}
	return nullptr;
}

std::unique_ptr<df3::video::IFrameSource> OpenMock( std::vector<uint8_t> bytes, std::string& outErr )
{
	(void)outErr;
	if ( bytes.size() >= 4 && std::memcmp( bytes.data(), "MOCK", 4 ) == 0 ) {
		return std::make_unique<MockSource>();
	}
	return nullptr;
}

} // namespace

int main()
{
	// 1. Probing order + hard refusal short-circuit (AV1 slot).
	const df3::video::SourceOpener openers[2] = {
		{ "av1-refuse", df3::video::Codec::Av1, OpenRefuseAv1 },
		{ "mock",       df3::video::Codec::Vp9, OpenMock },
	};

	std::string err;
	auto av1 = df3::video::OpenFromBytes( openers, 2, { 'A', 'V', '0', '1' }, err );
	CHECK( !av1 && err.find( "AV1" ) != std::string::npos, "AV1 hard refusal stops probe with named error" );

	auto unknown = df3::video::OpenFromBytes( openers, 2, { 'N', 'O', 'P', 'E' }, err );
	CHECK( !unknown && !err.empty(), "unknown bytes return null with error" );

	auto src = df3::video::OpenFromBytes( openers, 2, { 'M', 'O', 'C', 'K' }, err );
	CHECK( src != nullptr && err.empty(), "probe falls through to matching mock opener" );

	// 2. Stepping, audio callback, and reset.
	int audioFrames = 0;
	auto onAudio = []( const int16_t*, int numFrames, int rate, int ch, void* user ) {
		if ( rate == 48000 && ch == 2 ) {
			*(int*)user += numFrames;
		}
	};

	bool updated = false;
	CHECK( src->Step( 0, onAudio, &audioFrames, &updated ) == df3::video::StepResult::Ok && updated, "frame 0 decoded" );
	df3::video::Frame f = {};
	CHECK( src->GetCurrentFrame( &f ) && f.rgba && f.rgba[0] == 60 && f.width == 4 && f.height == 2, "frame 0 pixels" );
	CHECK( audioFrames == 2, "audio callback delivered frame 0 PCM" );

	CHECK( src->Step( 20000, onAudio, &audioFrames, &updated ) == df3::video::StepResult::Ok && !updated, "same pts holds frame" );
	CHECK( src->Step( 40000, onAudio, &audioFrames, &updated ) == df3::video::StepResult::Ok && updated, "frame 1 decoded" );
	CHECK( src->GetCurrentFrame( &f ) && f.rgba[0] == 160, "frame 1 pixels updated" );
	CHECK( src->Step( 80000, onAudio, &audioFrames, &updated ) == df3::video::StepResult::End, "EOS at duration" );
	CHECK( src->Reset() && src->Step( 0, nullptr, nullptr, &updated ) == df3::video::StepResult::Ok && updated, "reset rewinds to frame 0" );

	// 3. YUV420 -> RGBA8 conversion accuracy (BT.709 limited range: Y=16 -> black 0, Y=235 -> white 255).
	const uint8_t yLim[4] = { 16, 235, 16, 235 };
	const uint8_t uMid[1] = { 128 };
	const uint8_t vMid[1] = { 128 };
	const uint8_t* planes[3] = { yLim, uMid, vMid };
	const int32_t strides[3] = { 2, 1, 1 };
	uint8_t rgba[2 * 2 * 4] = {};
	df3::video::ConvertYuv420ToRgba( planes, strides, 2, 2, df3::video::ColorMatrix::Bt709, true, rgba );
	CHECK( rgba[0] == 0 && rgba[1] == 0 && rgba[2] == 0 && rgba[3] == 255, "limited range Y=16 maps to pure black (0,0,0)" );
	CHECK( rgba[4] == 255 && rgba[5] == 255 && rgba[6] == 255 && rgba[7] == 255, "limited range Y=235 maps to pure white (255,255,255)" );

	// Full range Y=16 must NOT clamp to 0 (proves range flag actually applies).
	df3::video::ConvertYuv420ToRgba( planes, strides, 2, 2, df3::video::ColorMatrix::Bt709, false, rgba );
	CHECK( rgba[0] >= 15 && rgba[0] <= 17, "full range Y=16 stays ~16" );

	// Codec name check (including reserved AV1 slot).
	CHECK( std::strcmp( df3::video::CodecName( df3::video::Codec::Av1 ), "av1" ) == 0, "AV1 codec slot named" );

	if ( g_failures != 0 ) {
		std::fprintf( stderr, "video_source_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "video_source_test: all checks passed\n" );
	return 0;
}
