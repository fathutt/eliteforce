/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-16: Unified inline curve evaluator (~45 LOC), replacing all 7 duplicate
// UpdateSize/UpdateRGB/UpdateAlpha/UpdateLength/UpdateSize2 blocks.

#ifndef DFFX_CURVE_H
#define DFFX_CURVE_H

#include "dffx/dffx_types.h"

#include <cmath>
#include <cstdint>

namespace dffx {

// Evaluates the start-value blend weight `perc1` (1.0 = start, 0.0 = end) for
// a single curve channel given its shifted 4-bit flags (curve_flags::kLinear,
// kNonlinear, kWave, kClamp, kRand).
// Note: when kRand is set, if applyRand is true we multiply by randUnit();
// for alpha, legacy clamps interpolated alpha before applying kRand, so callers
// can pass applyRand = false and apply kRand after clamping.
template <typename RandUnitFn>
inline float EvalCurveWeight(
	int64_t nowUs,
	int64_t startUs,
	int64_t endUs,
	double parm,
	uint32_t channelFlags,
	RandUnitFn &&randUnit,
	bool applyRand = true ) noexcept
{
	float perc1 = 1.0f;
	float perc2 = 1.0f;

	const bool isLinear = ( channelFlags & curve_flags::kLinear ) != 0u;
	if ( isLinear ) {
		const int64_t span = endUs - startUs;
		const float frac = ( span > 0 )
			? static_cast<float>( static_cast<double>( nowUs - startUs ) / static_cast<double>( span ) )
			: 1.0f;
		perc1 = 1.0f - frac;
	}

	const uint32_t mode = channelFlags & curve_flags::kParmMask;
	if ( mode == curve_flags::kNonlinear ) {
		if ( static_cast<double>( nowUs ) > parm ) {
			const double denom = static_cast<double>( endUs ) - parm;
			perc2 = ( std::fabs( denom ) > 1e-6 )
				? ( 1.0f - static_cast<float>( ( static_cast<double>( nowUs ) - parm ) / denom ) )
				: 0.0f;
		}
		perc1 = isLinear ? ( perc1 * 0.5f + perc2 * 0.5f ) : perc2;
	} else if ( mode == curve_flags::kWave ) {
		const double elapsedMs = static_cast<double>( nowUs - startUs ) * 0.001;
		perc1 *= static_cast<float>( std::cos( elapsedMs * parm ) );
	} else if ( mode == curve_flags::kClamp ) {
		if ( static_cast<double>( nowUs ) < parm ) {
			const double denom = parm - static_cast<double>( startUs );
			perc2 = ( std::fabs( denom ) > 1e-6 )
				? static_cast<float>( ( parm - static_cast<double>( nowUs ) ) / denom )
				: 0.0f;
		} else {
			perc2 = 0.0f;
		}
		perc1 = isLinear ? ( perc1 * 0.5f + perc2 * 0.5f ) : perc2;
	}

	if ( applyRand && ( channelFlags & curve_flags::kRand ) != 0u ) {
		perc1 *= randUnit();
	}

	return perc1;
}

inline float EvalCurve(
	int64_t nowUs,
	int64_t startUs,
	int64_t endUs,
	double parm,
	uint32_t channelFlags,
	Rng &rng,
	bool applyRand = true ) noexcept
{
	return EvalCurveWeight(
		nowUs, startUs, endUs, parm, channelFlags,
		[&rng]() noexcept { return rng.NextUnit(); },
		applyRand );
}

inline float LerpCurve( float startVal, float endVal, float weight ) noexcept {
	return startVal * weight + endVal * ( 1.0f - weight );
}

} // namespace dffx

#endif // DFFX_CURVE_H
