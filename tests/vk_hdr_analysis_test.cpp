/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Unit tests for vk_hdr_analysis.h:
//   - PBR-07 pre-tonemap HDR scene stats (>1.0 fraction, bloom threshold, percentiles, NaN guard)
//   - PBR-32 trimmed log2-luminance histogram auto-exposure vs linear average

#include "render/vulkan/vk_hdr_analysis.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

static int s_failed = 0;

#define EXPECT(cond, msg) do { \
	if ( !(cond) ) { \
		std::fprintf( stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg ); \
		++s_failed; \
	} \
} while (0)

static uint16_t FloatToHalf( float v )
{
	uint32_t bits = 0;
	std::memcpy( &bits, &v, sizeof( bits ) );
	const uint32_t sign = ( bits >> 16 ) & 0x8000u;
	const int exp = (int)( ( bits >> 23 ) & 0xffu ) - 127;
	const uint32_t mant = bits & 0x007fffffu;
	if ( exp == 128 ) {
		return (uint16_t)( sign | 0x7c00u | ( mant ? 1u : 0u ) );
	}
	if ( exp > 15 ) {
		return (uint16_t)( sign | 0x7bffu );
	}
	if ( exp < -14 ) {
		return (uint16_t)sign;
	}
	return (uint16_t)( sign | ( (uint32_t)( exp + 15 ) << 10 ) | ( mant >> 13 ) );
}

static void PackHalfRgba( std::vector<uint8_t> &buf, float r, float g, float b, float a = 1.0f )
{
	uint16_t h[4] = { FloatToHalf( r ), FloatToHalf( g ), FloatToHalf( b ), FloatToHalf( a ) };
	const size_t off = buf.size();
	buf.resize( off + 8u );
	std::memcpy( buf.data() + off, h, 8u );
}

static void TestHdrStats_PBR07()
{
	std::vector<uint8_t> img;
	// 100 pixels: 70 at 0.25, 20 at 0.80, 7 at 1.50, 3 at 4.00
	for ( int i = 0; i < 70; ++i ) PackHalfRgba( img, 0.25f, 0.25f, 0.25f );
	for ( int i = 0; i < 20; ++i ) PackHalfRgba( img, 0.80f, 0.80f, 0.80f );
	for ( int i = 0; i <  7; ++i ) PackHalfRgba( img, 1.50f, 0.50f, 0.50f ); // max>1.0, lum=0.7126<1.0
	for ( int i = 0; i <  3; ++i ) PackHalfRgba( img, 4.00f, 4.00f, 4.00f ); // max>1.0, lum=4.0>1.0

	df3_hdr_stats_t st;
	EXPECT( DF3_ComputeHdrStats( VK_FORMAT_R16G16B16A16_SFLOAT, img.data(), 100u, 1.0f, &st ), "stats succeed" );
	EXPECT( st.valid_pixels == 100u && st.nan_inf_pixels == 0u, "100 valid pixels" );
	EXPECT( std::fabs( st.frac_gt_1 - 0.10f ) < 1e-4f, "exact 10% pixels have maxRGB > 1.0" );
	EXPECT( std::fabs( st.frac_lum_gt_1 - 0.03f ) < 1e-4f, "exact 3% pixels have lum > 1.0" );
	EXPECT( std::fabs( st.frac_gt_threshold - 0.10f ) < 1e-4f, "bloom threshold 1.0 matches 10%" );
	EXPECT( std::fabs( st.p50_lum - 0.25f ) < 0.01f, "p50 is 0.25" );
	EXPECT( std::fabs( st.max_channel - 4.0f ) < 0.01f, "max channel is 4.0" );

	// Higher bloom threshold (2.0) should select only the 3% pixels at 4.0.
	EXPECT( DF3_ComputeHdrStats( VK_FORMAT_R16G16B16A16_SFLOAT, img.data(), 100u, 2.0f, &st ), "stats thresh 2.0" );
	EXPECT( std::fabs( st.frac_gt_threshold - 0.03f ) < 1e-4f, "bloom threshold 2.0 selects 3%" );

	// NaN pixel is counted and ignored rather than poisoning stats.
	uint16_t nan_px[4] = { 0x7e00u, 0x7e00u, 0x7e00u, 0x3c00u };
	const size_t off = img.size();
	img.resize( off + 8u );
	std::memcpy( img.data() + off, nan_px, 8u );
	EXPECT( DF3_ComputeHdrStats( VK_FORMAT_R16G16B16A16_SFLOAT, img.data(), 101u, 1.0f, &st ), "stats survive NaN" );
	EXPECT( st.valid_pixels == 100u && st.nan_inf_pixels == 1u, "NaN isolated" );
	EXPECT( std::isfinite( st.mean_lum ) && std::isfinite( st.log_avg_lum ), "outputs finite" );
}

static void TestLogHistogramExposure_PBR32()
{
	const df3_exposure_params_t params = DF3_DefaultExposureParams( 0.18f, 0.25f, 4.0f );

	// 1. Unwritten zeroed readback buffer reports invalid.
	std::vector<uint8_t> zeros( 64u * 8u, 0u );
	df3_exposure_result_t r0 = DF3_ComputeLogHistogramExposure(
		VK_FORMAT_R16G16B16A16_SFLOAT, zeros.data(), 64u, params );
	EXPECT( !r0.valid, "all-zero unwritten buffer is invalid" );

	// 2. Key-neutral uniform grey 0.18 -> exposure ~1.0.
	std::vector<uint8_t> grey;
	for ( int i = 0; i < 400; ++i ) PackHalfRgba( grey, 0.18f, 0.18f, 0.18f );
	df3_exposure_result_t rg = DF3_ComputeLogHistogramExposure(
		VK_FORMAT_R16G16B16A16_SFLOAT, grey.data(), 400u, params );
	EXPECT( rg.valid, "grey valid" );
	EXPECT( std::fabs( rg.target_exposure - 1.0f ) < 0.08f, "0.18 scene gives ~1.0 exposure" );

	// 3. Dark interior (98% at 0.10) + tiny bright saber/lamp (2% at 100.0):
	// Linear average would be ~2.1 (crushing exposure to 0.25), whereas trimmed
	// log histogram ignores the top 5% outlier and keeps log_avg near 0.10 -> exposure ~1.8.
	std::vector<uint8_t> lamp_room;
	for ( int i = 0; i < 980; ++i ) PackHalfRgba( lamp_room, 0.10f, 0.10f, 0.10f );
	for ( int i = 0; i <  20; ++i ) PackHalfRgba( lamp_room, 100.0f, 100.0f, 100.0f );
	df3_exposure_result_t rl = DF3_ComputeLogHistogramExposure(
		VK_FORMAT_R16G16B16A16_SFLOAT, lamp_room.data(), 1000u, params );
	EXPECT( rl.valid, "lamp room valid" );
	EXPECT( rl.log_avg_lum < 0.15f, "2% bright lamp trimmed out of log histogram" );
	EXPECT( rl.target_exposure > 1.4f && rl.target_exposure < 2.2f, "dark room stays properly exposed (~1.8)" );

	// 4. Sky on (50% room 0.15, 50% bright sky 2.0) vs fastsky black (50% room 0.15, 50% black 0.0):
	// Turning sky off must raise exposure noticeably (smoketonemap invariant).
	std::vector<uint8_t> sky_on, sky_off;
	for ( int i = 0; i < 500; ++i ) {
		PackHalfRgba( sky_on, 0.15f, 0.15f, 0.15f );
		PackHalfRgba( sky_off, 0.15f, 0.15f, 0.15f );
	}
	for ( int i = 0; i < 500; ++i ) {
		PackHalfRgba( sky_on, 2.0f, 2.0f, 2.0f );
		PackHalfRgba( sky_off, 0.0f, 0.0f, 0.0f );
	}
	df3_exposure_result_t r_on = DF3_ComputeLogHistogramExposure(
		VK_FORMAT_R16G16B16A16_SFLOAT, sky_on.data(), 1000u, params );
	df3_exposure_result_t r_off = DF3_ComputeLogHistogramExposure(
		VK_FORMAT_R16G16B16A16_SFLOAT, sky_off.data(), 1000u, params );
	EXPECT( r_on.valid && r_off.valid, "sky on/off valid" );
	EXPECT( r_off.target_exposure > r_on.target_exposure * 2.0f, "dark sky raises exposure vs bright sky" );

	// 5. Snow exterior (0.90 linear) stays clamped cleanly below 1.0 exposure (no clipping).
	std::vector<uint8_t> snow;
	for ( int i = 0; i < 400; ++i ) PackHalfRgba( snow, 0.90f, 0.90f, 0.90f );
	df3_exposure_result_t rs = DF3_ComputeLogHistogramExposure(
		VK_FORMAT_R16G16B16A16_SFLOAT, snow.data(), 400u, params );
	EXPECT( rs.valid && rs.target_exposure >= 0.25f && rs.target_exposure <= 0.30f, "snow exposure clamped cleanly" );
}

int main()
{
	TestHdrStats_PBR07();
	TestLogHistogramExposure_PBR32();

	if ( s_failed ) {
		std::fprintf( stderr, "vk_hdr_analysis_test: %d FAILED\n", s_failed );
		return 1;
	}
	std::printf( "vk_hdr_analysis_test: ALL PASS\n" );
	return 0;
}
