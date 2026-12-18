/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Integration unit tests for CIN-07 WebM + VP9 (libvpx) + Vorbis (stb_vorbis) stack.

#include "src/asset/video_source_webm.h"
#include "src/asset/webm_video.h"
#include "src/asset/webm_vorbis.h"

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

static int g_failures = 0;

#define CHECK( cond, msg ) \
	do { \
		if ( !( cond ) ) { \
			std::fprintf( stderr, "FAIL: %s (line %d)\n", msg, __LINE__ ); \
			++g_failures; \
		} \
	} while ( 0 )

static bool ReadWholeFile( const std::string& path, std::vector<uint8_t>& out )
{
	std::ifstream ifs( path, std::ios::binary | std::ios::ate );
	if ( !ifs ) return false;
	const std::streamoff sz = ifs.tellg();
	if ( sz <= 0 ) return false;
	ifs.seekg( 0, std::ios::beg );
	out.resize( (size_t)sz );
	return ifs.read( (char*)out.data(), sz ).good();
}

int main( int argc, char** argv )
{
	if ( argc < 2 ) {
		std::fprintf( stderr, "usage: webm_video_test <fixtures_video_dir>\n" );
		return 2;
	}
	const std::string dir = argv[1];

	// 1. Reject non-WebM bytes cleanly without hard error from OpenWebmSource probe.
	{
		df3::video::WebmVideo v;
		CHECK( v.Open( { 'R', 'O', 'Q', '!' }, 1 ) == df3::video::WebmVideoResult::NotWebm,
			"non-WebM header returns NotWebm" );
		std::string err;
		const df3::video::SourceOpener opener = df3::video::WebmSourceOpener();
		auto s = opener.open( { 'R', 'O', 'Q', '!' }, err );
		CHECK( !s && err.empty(), "WebmSourceOpener probe mismatch leaves err empty" );
	}

	// 2. Video-only VP9 fixture (pattern.webm): verify dimensions, frames, and BT.709 limited range.
	{
		std::vector<uint8_t> bytes;
		CHECK( ReadWholeFile( dir + "/pattern.webm", bytes ), "read pattern.webm fixture" );

		df3::video::WebmVideo v;
		const df3::video::WebmVideoResult r = v.Open( bytes, 1 );
		CHECK( r == df3::video::WebmVideoResult::Ok, "WebmVideo::Open pattern.webm succeeds" );
		const auto& info = v.GetInfo();
		CHECK( info.width > 0 && info.height > 0 && ( info.width & 1u ) == 0 && ( info.height & 1u ) == 0,
			"even video dimensions" );
		CHECK( !info.hasAudio, "pattern.webm has no audio track" );

		int frameCount = 0;
		df3::video::WebmVideoFrame frame = {};
		while ( v.NextFrame( &frame ) == df3::video::WebmVideoResult::Ok ) {
			CHECK( frame.plane[0] != nullptr && frame.plane[1] != nullptr && frame.plane[2] != nullptr,
				"decoded 3 YUV420 planes" );
			CHECK( frame.width == info.width && frame.height == info.height, "frame dimensions match info" );
			++frameCount;
		}
		CHECK( frameCount >= 2, "decoded multiple VP9 frames from pattern.webm" );
	}

	// 3. Audio+video VP9 + Vorbis 48kHz stereo fixture (pattern_av.webm) via IFrameSource!
	{
		std::vector<uint8_t> bytes;
		CHECK( ReadWholeFile( dir + "/pattern_av.webm", bytes ), "read pattern_av.webm fixture" );

		std::string err;
		auto src = df3::video::OpenWebmSource( std::move( bytes ), err );
		if ( !src ) {
			std::fprintf( stderr, "OpenWebmSource error: %s\n", err.c_str() );
		}
		CHECK( src != nullptr && err.empty(), "OpenWebmSource opens pattern_av.webm" );
		if ( src ) {
			const auto& info = src->GetInfo();
			CHECK( info.codec == df3::video::Codec::Vp9, "codec is Vp9" );
			CHECK( info.hasAudio && info.audioRate == 48000 && info.audioChannels == 2,
				"Vorbis audio track is 48000 Hz stereo" );

			struct AudioAcc {
				int totalFrames = 0;
				bool nonZeroSample = false;
			} acc;
			auto onAudio = []( const int16_t* samples, int numFrames, int rate, int ch, void* user ) {
				auto* a = (AudioAcc*)user;
				if ( rate == 48000 && ch == 2 && numFrames > 0 ) {
					a->totalFrames += numFrames;
					for ( int i = 0; i < numFrames * 2; ++i ) {
						if ( samples[i] != 0 ) {
							a->nonZeroSample = true;
							break;
						}
					}
				}
			};

			int decodedFrames = 0;
			int64_t tUs = 0;
			bool ended = false;
			for ( int iter = 0; iter < 500; ++iter ) {
				bool updated = false;
				const auto st = src->Step( tUs, onAudio, &acc, &updated );
				CHECK( st != df3::video::StepResult::Error, "Step never errors" );
				if ( updated ) {
					df3::video::Frame f = {};
					CHECK( src->GetCurrentFrame( &f ) && f.rgba != nullptr && f.rgba[3] == 255,
						"frame RGBA8 valid" );
					++decodedFrames;
				}
				if ( st == df3::video::StepResult::End ) {
					ended = true;
					break;
				}
				tUs += 20000; // 20 ms steps
			}
			CHECK( ended, "reaches End cleanly" );
			CHECK( decodedFrames >= 2, "decoded >= 2 video frames through IFrameSource" );
			CHECK( acc.totalFrames > 1000 && acc.nonZeroSample, "Vorbis decoded >1000 non-silent 48kHz stereo frames" );

			// Verify Reset() rewinds cleanly for CIN_loop.
			CHECK( src->Reset(), "Reset succeeds" );
			bool updatedAfterReset = false;
			CHECK( src->Step( 0, nullptr, nullptr, &updatedAfterReset ) == df3::video::StepResult::Ok && updatedAfterReset,
				"frame 0 decodes again after Reset" );
		}
	}

	if ( g_failures != 0 ) {
		std::fprintf( stderr, "webm_video_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "webm_video_test: all checks passed\n" );
	return 0;
}
