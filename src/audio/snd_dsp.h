/*
===========================================================================
Copyright (C) 2026 the DF3 contributors
Copyright (C) 2026 the OpenJK contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// snd_dsp.h -- the two pieces of sample arithmetic the mixer leans on, with no
// engine underneath them so tests/snd_dsp_test.cpp can ask them questions:
// converting a sound to the mixer's rate as it loads, and bringing a mix that
// went past full scale back into sixteen bits.
//
// Both come from OpenJK PR #1355 (Rugaliz, October 2026), the PR whose third
// part, the raw ring, landed as SND-09. Taken as SND-10.

#pragma once

#include <math.h>
#include <array>

namespace snd_dsp {

/*
LOAD-TIME RATE CONVERSION. Retail sounds are 11 and 22 kHz and the mixer runs at
44.1. What Raven shipped repeated each source sample (or skipped some, going
down); repeating mirrors a sound's top octave back into the audible range, and
that mirror is the harshness of old 22 kHz sounds on a 44.1 kHz mix. A sound is
converted once, as it loads, so the cost of doing it properly is load time and
nothing while playing.

	quality 0  linear going up, averaging going down
	quality 1  Catmull-Rom going up, averaging going down
	quality 2  windowed sinc both ways (Blackman-Harris, 16 lobes a side) - default
*/
constexpr int SINC_HALF_TAPS = 16;
constexpr int SINC_TABLE_RES = 256;
constexpr int SINC_TABLE_SIZE = SINC_HALF_TAPS * SINC_TABLE_RES + 2;

// sinc(u) * window for u in [0, SINC_HALF_TAPS], built on first use. A function
// local static, so two threads loading sounds at once build it once.
inline const float *SincTable( void )
{
	static const std::array<float, SINC_TABLE_SIZE> table = [] {
		std::array<float, SINC_TABLE_SIZE> t{};
		for ( int n = 0; n < SINC_TABLE_SIZE; n++ )
		{
			const double u = (double)n / SINC_TABLE_RES;
			if ( u >= SINC_HALF_TAPS )
			{
				t[n] = 0.0f;
				continue;
			}
			const double pi = 3.14159265358979323846;
			const double sinc = ( n == 0 ) ? 1.0 : sin( pi * u ) / ( pi * u );
			const double w = u / SINC_HALF_TAPS;	// 0..1 across the half window
			const double window = 0.35875 + 0.48829 * cos( pi * w ) + 0.14128 * cos( 2.0 * pi * w ) + 0.01168 * cos( 3.0 * pi * w );
			t[n] = (float)( sinc * window );
		}
		return t;
	}();
	return table.data();
}

inline float SincKernel( const float *table, float u )
{
	if ( u < 0.0f )
		u = -u;
	if ( u >= SINC_HALF_TAPS )
		return 0.0f;
	const float f = u * SINC_TABLE_RES;
	const int i = (int)f;
	const float t = f - i;
	return table[i] + ( table[i + 1] - table[i] ) * t;
}

// One source sample as sixteen bits, the sound's ends repeated outwards. The
// file's bytes are little-endian whatever the machine is, so they are put
// together by hand rather than read as a short.
inline int FetchSample( const unsigned char *pData, int iInWidth, int iInCount, int idx )
{
	if ( idx < 0 )
		idx = 0;
	else if ( idx >= iInCount )
		idx = iInCount - 1;

	if ( iInWidth == 2 )
		return (int)(short)( pData[idx * 2] | ( pData[idx * 2 + 1] << 8 ) );

	return ( (int)pData[idx] - 128 ) * 256;
}

inline int ClampShort( float f )
{
	if ( f > 32767.0f )		return 32767;
	if ( f < -32768.0f )	return -32768;
	return (int)f;
}

// How many output samples iInCount source samples make at dStepScale (source
// rate over mixer rate) - what Raven computed, so a sound's length is unchanged.
inline int ResampledLength( int iInCount, double dStepScale )
{
	return (int)( iInCount / dStepScale );
}

// Writes iOutCount samples. Every read is clamped to the source, so iInCount
// of one is enough; iInCount of zero writes nothing.
inline void Resample( const unsigned char *pData, int iInWidth, int iInCount, double dStepScale,
	int iQuality, short *pOut, int iOutCount )
{
	if ( iInCount <= 0 )
		return;

	const float *table = ( iQuality >= 2 && dStepScale != 1.0 ) ? SincTable() : nullptr;

	// The sinc's cutoff as a share of the source's Nyquist: all of it going up,
	// and going down only what the lower rate can still hold.
	const float	fCutoff = ( dStepScale > 1.0 ) ? (float)( 1.0 / dStepScale ) : 1.0f;
	const float	fSupport = SINC_HALF_TAPS / fCutoff;	// source samples used either side

	for ( int i = 0; i < iOutCount; i++ )
	{
		int iSample;
		const double dSrcPos = i * dStepScale;
		const int iSrcSample = (int)dSrcPos;

		if ( dStepScale == 1.0 )
		{
			iSample = FetchSample( pData, iInWidth, iInCount, iSrcSample );
		}
		else if ( table )
		{
			const int iFirst = (int)ceil( dSrcPos - fSupport );
			const int iLast = (int)floor( dSrcPos + fSupport );
			float fSum = 0.0f, fWeightSum = 0.0f;
			for ( int k = iFirst; k <= iLast; k++ )
			{
				const float fWeight = SincKernel( table, (float)( dSrcPos - k ) * fCutoff );
				fSum += fWeight * FetchSample( pData, iInWidth, iInCount, k );
				fWeightSum += fWeight;
			}
			iSample = ClampShort( ( fWeightSum > 0.0f ) ? fSum / fWeightSum : 0.0f );
		}
		else if ( dStepScale < 1.0 )
		{
			const float t  = (float)( dSrcPos - iSrcSample );
			const float p1 = (float)FetchSample( pData, iInWidth, iInCount, iSrcSample );
			const float p2 = (float)FetchSample( pData, iInWidth, iInCount, iSrcSample + 1 );
			float f;
			if ( iQuality == 1 )
			{
				const float p0 = (float)FetchSample( pData, iInWidth, iInCount, iSrcSample - 1 );
				const float p3 = (float)FetchSample( pData, iInWidth, iInCount, iSrcSample + 2 );
				f = p1 + 0.5f * t * ( ( p2 - p0 ) + t * ( ( 2.0f*p0 - 5.0f*p1 + 4.0f*p2 - p3 ) + t * ( 3.0f*( p1 - p2 ) + p3 - p0 ) ) );
			}
			else
			{
				f = p1 + ( p2 - p1 ) * t;
			}
			iSample = ClampShort( f );
		}
		else
		{
			// going down: the average of the source samples this one covers
			const int iEnd = (int)( ( i + 1 ) * dStepScale );
			const int iLast = ( iEnd > iSrcSample ) ? iEnd - 1 : iSrcSample;
			int iSum = 0;
			for ( int j = iSrcSample; j <= iLast; j++ )
			{
				iSum += FetchSample( pData, iInWidth, iInCount, j );
			}
			iSample = iSum / ( iLast - iSrcSample + 1 );
		}

		pOut[i] = (short)iSample;
	}
}

/*
THE OUTPUT LIMITER. The mix is summed in ints and can go far past sixteen bits
when loud sounds overlap - a saber clash on a blaster volley on music. Raven
clipped it, and a clipped waveform is the harsh crackle of a busy fight. Now the
top quarter of the range is a knee: everything up to three quarters of full
scale passes untouched, and above it peaks are folded towards full scale along
a tanh, never reaching past it. Normal and quiet sound does not change by a bit.

OpenAL Soft's own output limiter (asked for in SND-01) cannot do this job: it
sees the mix after it was already cut to sixteen bits here.
*/
constexpr int LIMITER_THRESHOLD = 24576;	// 0.75 of full scale

inline short LimitSample( int val )
{
	const int abs_val = ( val < 0 ) ? -val : val;

	if ( abs_val <= LIMITER_THRESHOLD )
	{
		return (short)val;
	}

	const float range = (float)( 0x7fff - LIMITER_THRESHOLD );
	int limited = LIMITER_THRESHOLD + (int)( range * tanhf( ( abs_val - LIMITER_THRESHOLD ) / range ) );
	if ( limited > 0x7fff )
		limited = 0x7fff;

	return (short)( ( val < 0 ) ? -limited : limited );
}

} // namespace snd_dsp
