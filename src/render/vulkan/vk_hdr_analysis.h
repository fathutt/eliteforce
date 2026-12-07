/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Pure HDR buffer analysis helpers:
//   - PBR-07: pre-tonemap HDR scene statistics (>1.0 fraction, >bloom threshold,
//     luminance percentiles and log-average) from raw VkFormat pixel data.
//   - PBR-32: trimmed log-luminance histogram auto-exposure (Q2RTX/UE approach)
//     operating on a 64x64 downsampled HDR mip without requiring compute queues.

#ifndef VK_HDR_ANALYSIS_H
#define VK_HDR_ANALYSIS_H

#include "vk_device_pick.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

constexpr uint32_t DF3_HISTOGRAM_BINS = 64u;

typedef struct df3_hdr_stats_s {
	uint32_t valid_pixels;
	uint32_t nan_inf_pixels;
	float    frac_gt_1;         // fraction of valid pixels with max(R,G,B) > 1.0
	float    frac_lum_gt_1;     // fraction of valid pixels with Rec.709 lum > 1.0
	float    frac_gt_threshold; // fraction of valid pixels with max(R,G,B) > bloom_threshold
	float    mean_lum;
	float    log_avg_lum;
	float    p50_lum;
	float    p90_lum;
	float    p99_lum;
	float    max_channel;
} df3_hdr_stats_t;

typedef struct df3_exposure_params_s {
	float key_value;      // middle-grey target (default 0.18)
	float min_exposure;   // lower clamp (default 0.25)
	float max_exposure;   // upper clamp (default 4.0)
	float min_log_lum;    // log2(lum) floor (default -6.0 -> 0.0156)
	float max_log_lum;    // log2(lum) ceiling (default +4.0 -> 16.0)
	float low_percent;    // lower tail trim (default 0.05)
	float high_percent;   // upper tail trim (default 0.95)
} df3_exposure_params_t;

typedef struct df3_exposure_result_s {
	bool  valid;
	float log_avg_lum;
	float target_exposure;
} df3_exposure_result_t;

static inline df3_exposure_params_t DF3_DefaultExposureParams(
	float key_value, float min_exposure, float max_exposure )
{
	df3_exposure_params_t p;
	p.key_value    = key_value;
	p.min_exposure = min_exposure;
	p.max_exposure = max_exposure;
	// Floor at 2^-4 = 0.0625 (matches C-LOOK dark shadow threshold L < 0.06)
	// and trim the bottom 42% / top 5% tails (UE4-style mid-histogram window)
	// so deep dark shadows in interiors (20-35% < 0.06) do not lift rooms to
	// grey and small bright lights/sabers (< 5%) do not crush exposure.
	p.min_log_lum  = -4.0f;
	p.max_log_lum  =  4.0f;
	p.low_percent  =  0.42f;
	p.high_percent =  0.95f;
	return p;
}

static inline bool DF3_ComputeHdrStats(
	VkFormat format,
	const uint8_t *pixels,
	uint32_t pixel_count,
	float bloom_threshold,
	df3_hdr_stats_t *out )
{
	if ( !out ) {
		return false;
	}
	*out = {};

	const uint32_t bpp = vk_format_bytes_per_pixel( format );
	if ( bpp == 0u || !pixels || pixel_count == 0u ) {
		return false;
	}

	std::vector<float> lums;
	lums.reserve( pixel_count );

	double sum_lum = 0.0;
	double sum_log_lum = 0.0;
	uint32_t gt_1 = 0u;
	uint32_t lum_gt_1 = 0u;
	uint32_t gt_thresh = 0u;
	uint32_t bad = 0u;
	float max_ch = 0.0f;

	for ( uint32_t i = 0u; i < pixel_count; ++i ) {
		float r = 0.0f, g = 0.0f, b = 0.0f;
		if ( !vk_decode_rgb_pixel( format, pixels + (size_t)i * bpp, &r, &g, &b ) ) {
			return false;
		}
		if ( !std::isfinite( r ) || !std::isfinite( g ) || !std::isfinite( b ) ) {
			++bad;
			continue;
		}
		const float cr = std::max( r, 0.0f );
		const float cg = std::max( g, 0.0f );
		const float cb = std::max( b, 0.0f );
		const float max_rgb = std::max( cr, std::max( cg, cb ) );
		const float lum = 0.2126f * cr + 0.7152f * cg + 0.0722f * cb;

		if ( max_rgb > 1.0f ) ++gt_1;
		if ( lum > 1.0f ) ++lum_gt_1;
		if ( max_rgb > bloom_threshold ) ++gt_thresh;
		if ( max_rgb > max_ch ) max_ch = max_rgb;

		sum_lum += (double)lum;
		sum_log_lum += std::log( (double)std::max( lum, 1e-4f ) );
		lums.push_back( lum );
	}

	out->nan_inf_pixels = bad;
	out->valid_pixels = (uint32_t)lums.size();
	if ( lums.empty() ) {
		return true;
	}

	const float inv_n = 1.0f / (float)lums.size();
	out->frac_gt_1 = (float)gt_1 * inv_n;
	out->frac_lum_gt_1 = (float)lum_gt_1 * inv_n;
	out->frac_gt_threshold = (float)gt_thresh * inv_n;
	out->mean_lum = (float)( sum_lum * (double)inv_n );
	out->log_avg_lum = (float)std::exp( sum_log_lum * (double)inv_n );
	out->max_channel = max_ch;

	std::sort( lums.begin(), lums.end() );
	const auto pct = [&]( float q ) -> float {
		const size_t idx = (size_t)( q * (float)( lums.size() - 1u ) );
		return lums[idx];
	};
	out->p50_lum = pct( 0.50f );
	out->p90_lum = pct( 0.90f );
	out->p99_lum = pct( 0.99f );
	return true;
}

// PBR-32: Trimmed log2-luminance histogram exposure estimator.
// Trims low_percent and high_percent tails so tiny ultra-bright emitters
// (lightsabers, specular glints, lamps) do not crush dark corridors, while
// global changes (sky vs dark room) still shift exposure smoothly.
static inline df3_exposure_result_t DF3_ComputeLogHistogramExposure(
	VkFormat format,
	const uint8_t *pixels,
	uint32_t pixel_count,
	const df3_exposure_params_t &params )
{
	df3_exposure_result_t res = { false, 0.0f, params.key_value };

	const uint32_t bpp = vk_format_bytes_per_pixel( format );
	const float log_range = params.max_log_lum - params.min_log_lum;
	if ( bpp == 0u || !pixels || pixel_count == 0u || !( log_range > 0.0f ) ) {
		return res;
	}

	uint32_t bins[DF3_HISTOGRAM_BINS] = {};
	uint32_t valid_count = 0u;
	const float inv_log_range = 1.0f / log_range;
	const float floor_lum = std::exp2( params.min_log_lum );

	for ( uint32_t i = 0u; i < pixel_count; ++i ) {
		float r = 0.0f, g = 0.0f, b = 0.0f;
		if ( !vk_decode_rgb_pixel( format, pixels + (size_t)i * bpp, &r, &g, &b ) ) {
			return res;
		}
		if ( !std::isfinite( r ) || !std::isfinite( g ) || !std::isfinite( b ) ) {
			continue;
		}
		const float lum = std::max( 0.2126f * std::max( r, 0.0f )
			+ 0.7152f * std::max( g, 0.0f )
			+ 0.0722f * std::max( b, 0.0f ), floor_lum );
		const float log_lum = std::log2( lum );
		float t = ( log_lum - params.min_log_lum ) * inv_log_range;
		if ( t < 0.0f ) t = 0.0f;
		if ( t > 1.0f ) t = 1.0f;
		uint32_t bin = (uint32_t)( t * (float)( DF3_HISTOGRAM_BINS - 1u ) + 0.5f );
		if ( bin >= DF3_HISTOGRAM_BINS ) bin = DF3_HISTOGRAM_BINS - 1u;
		bins[bin]++;
		valid_count++;
	}

	if ( valid_count == 0u ) {
		return res;
	}

	// If the entire buffer is still zeroed (first frames before GPU wrote it),
	// report invalid so the caller keeps key-neutral exposure until ready.
	uint32_t non_floor = 0u;
	for ( uint32_t b = 1u; b < DF3_HISTOGRAM_BINS; ++b ) {
		non_floor += bins[b];
	}
	if ( non_floor == 0u ) {
		// Check whether every pixel was literally 0 (unwritten readback buffer).
		bool any_nonzero = false;
		for ( uint32_t i = 0u; i < pixel_count; ++i ) {
			float r = 0.0f, g = 0.0f, b = 0.0f;
			vk_decode_rgb_pixel( format, pixels + (size_t)i * bpp, &r, &g, &b );
			if ( r > 0.0f || g > 0.0f || b > 0.0f ) {
				any_nonzero = true;
				break;
			}
		}
		if ( !any_nonzero ) {
			return res;
		}
	}

	const float low_cut = std::clamp( params.low_percent, 0.0f, 0.49f ) * (float)valid_count;
	const float high_cut = std::clamp( params.high_percent, 0.51f, 1.0f ) * (float)valid_count;

	double weighted_log_sum = 0.0;
	double kept_weight = 0.0;
	double cumulative = 0.0;

	for ( uint32_t b = 0u; b < DF3_HISTOGRAM_BINS; ++b ) {
		const double count = (double)bins[b];
		if ( count <= 0.0 ) {
			continue;
		}
		const double start = cumulative;
		const double end = cumulative + count;
		cumulative = end;

		const double lo = std::max( start, (double)low_cut );
		const double hi = std::min( end, (double)high_cut );
		if ( hi <= lo ) {
			continue;
		}

		const double kept = hi - lo;
		const double bin_log = (double)params.min_log_lum
			+ ( (double)b / (double)( DF3_HISTOGRAM_BINS - 1u ) ) * (double)log_range;
		weighted_log_sum += kept * bin_log;
		kept_weight += kept;
	}

	const double avg_log = ( kept_weight > 0.0 )
		? ( weighted_log_sum / kept_weight )
		: (double)params.min_log_lum;
	const float log_avg = (float)std::exp2( avg_log );

	float target = params.key_value / std::max( log_avg, 1e-5f );
	target = std::max( params.min_exposure, std::min( params.max_exposure, target ) );

	res.valid = true;
	res.log_avg_lum = log_avg;
	res.target_exposure = target;
	return res;
}

#endif // VK_HDR_ANALYSIS_H
