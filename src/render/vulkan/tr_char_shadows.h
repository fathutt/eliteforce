/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// ENG-44 (BUG-12): Pure C++20 math & policy helpers for 3-layer character and
// dynamic .dfo shadows:
//   1) World-space oriented AABB & light/cascade intersection (for DFO shadow_atlas casters)
//   2) Texel-snapped dynamic-only sun/moon ortho shadow box (for baked dflBakerVersion>=1 maps)
//   3) Analytical foot contact grounding AO (smooth over uneven boulders/stairs, zero MSAA edge)
// Zero Vulkan dependencies; unit-tested in tests/char_shadows_test.cpp.

#ifndef DF3_TR_CHAR_SHADOWS_H
#define DF3_TR_CHAR_SHADOWS_H

#include "tr_sun_shadow.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace df3::char_shadows {

constexpr int kMaxContactShadows = 16;

struct ContactShadowEntry {
	float feetPos[3];
	float radius;
	float distSqToCam;
};

// Arvo's exact oriented-box transform: local [localMins, localMaxs] with entity
// origin + 3x3 axis rows (axis[b] = world image of local basis vector b) -> world AABB.
inline void ComputeEntityWorldAabb(
	const float origin[3],
	const float axis[3][3],
	const float localMins[3],
	const float localMaxs[3],
	float outMins[3],
	float outMaxs[3] ) noexcept
{
	for ( int a = 0; a < 3; ++a ) {
		float mn = origin[a];
		float mx = origin[a];
		for ( int b = 0; b < 3; ++b ) {
			const float e = axis[b][a] * localMins[b];
			const float f = axis[b][a] * localMaxs[b];
			if ( e < f ) {
				mn += e;
				mx += f;
			} else {
				mn += f;
				mx += e;
			}
		}
		outMins[a] = mn;
		outMaxs[a] = mx;
	}
}

// Conservative world-space AABB vs point-light sphere or linear sun-cascade capsule.
// Tests against world-space dl->origin / dl->origin2 directly so it never depends
// on R_TransformDlights() entity-local state.
inline bool AabbIntersectsLightWorld(
	const float mins[3],
	const float maxs[3],
	const float origin[3],
	const float origin2[3],
	float radius,
	bool linear ) noexcept
{
	if ( radius <= 0.0f ) {
		return false;
	}

	if ( linear ) {
		for ( int a = 0; a < 3; ++a ) {
			if ( origin[a] - radius > maxs[a] && origin2[a] - radius > maxs[a] )
				return false;
			if ( origin[a] + radius < mins[a] && origin2[a] + radius < mins[a] )
				return false;
		}
		return true;
	}

	float distSq = 0.0f;
	for ( int a = 0; a < 3; ++a ) {
		const float c = std::clamp( origin[a], mins[a], maxs[a] );
		const float d = origin[a] - c;
		distSq += d * d;
	}
	return distSq <= ( radius * radius );
}

// Build a texel-snapped orthographic shadow box tightly centered around focusPos
// along sunDir for dynamic-only character/prop shadows on baked HDR maps.
inline void FitDynamicSunShadowBox(
	const float focusPos[3],
	const float sunDir[3],
	float halfExtent,
	int texelsPerSide,
	float depthPad,
	float outView[16],
	float outProj[16],
	float *outDepth,
	float outCullOrigin[3],
	float outCullOrigin2[3],
	float *outCullRadius ) noexcept
{
	const float radius = ( halfExtent > SUN_SHADOW_EPSILON ) ? halfExtent : 256.0f;
	const float pad = ( depthPad > 0.0f ) ? depthPad : 512.0f;

	float forward[3], left[3], up[3];
	SunShadowBasis( sunDir, forward, left, up );

	float centre[3] = { focusPos[0], focusPos[1], focusPos[2] };

	// Snap centre along all three light-basis axes so sub-texel camera motion
	// keeps both view and depth range bit-stable (zero shadow crawl/shimmer).
	if ( texelsPerSide > 0 ) {
		const float texel = ( 2.0f * radius ) / static_cast<float>( texelsPerSide );
		float lx = centre[0] * left[0] + centre[1] * left[1] + centre[2] * left[2];
		float ly = centre[0] * up[0] + centre[1] * up[1] + centre[2] * up[2];
		float lz = centre[0] * forward[0] + centre[1] * forward[1] + centre[2] * forward[2];

		lx = std::floor( lx / texel + 0.5f ) * texel;
		ly = std::floor( ly / texel + 0.5f ) * texel;
		lz = std::floor( lz / texel + 0.5f ) * texel;

		centre[0] = left[0] * lx + up[0] * ly + forward[0] * lz;
		centre[1] = left[1] * lx + up[1] * ly + forward[1] * lz;
		centre[2] = left[2] * lx + up[2] * ly + forward[2] * lz;
	}

	const float depth = 2.0f * radius + pad;
	const float eye[3] = {
		centre[0] - forward[0] * ( radius + pad ),
		centre[1] - forward[1] * ( radius + pad ),
		centre[2] - forward[2] * ( radius + pad )
	};

	SunShadowView( eye, sunDir, outView );
	SunShadowOrtho( radius, radius, 0.0f, depth, 1, outProj );

	if ( outDepth ) {
		*outDepth = depth;
	}
	SunShadowCullBounds( centre, sunDir, radius, pad, outCullOrigin, outCullOrigin2, outCullRadius );
}

// Map a level's linear sky sun/moon radiance into a directional darkening factor
// for dynamic character shadows on baked HDR lightmaps (0 = indoor/no sun,
// ~0.43 = dim night moonlight, ~0.70 = bright daytime sun preserving GI bounce).
inline float ComputeBakedDynamicShadowStrength( const float sunColorLinear[3] ) noexcept
{
	const float maxC = std::max( sunColorLinear[0], std::max( sunColorLinear[1], sunColorLinear[2] ) );
	if ( maxC <= 1e-4f ) {
		return 0.0f;
	}
	const float t = std::clamp( std::sqrt( maxC / 0.85f ), 0.0f, 1.0f );
	return 0.30f + 0.40f * t;
}

// Build a ground-contact shadow entry for a skeletal character model.
// Rejects tiny props/weapons, floating non-grounded meshes, and distant characters.
inline bool BuildContactShadowEntry(
	const float entOrigin[3],
	const float localMins[3],
	const float localMaxs[3],
	float scaleXY,
	float scaleZ,
	const float camOrigin[3],
	float maxDist,
	ContactShadowEntry &out ) noexcept
{
	const float sXY = ( scaleXY > 0.01f ) ? scaleXY : 1.0f;
	const float sZ  = ( scaleZ > 0.01f ) ? scaleZ : 1.0f;
	const float height = ( localMaxs[2] - localMins[2] ) * sZ;
	if ( height < 34.0f || height > 240.0f || localMins[2] >= -6.0f ) {
		return false;
	}

	const float minZClamped = std::clamp( localMins[2] * sZ, -48.0f * sZ, -10.0f * sZ );
	const float feetZ = entOrigin[2] + minZClamped;

	const float dx = entOrigin[0] - camOrigin[0];
	const float dy = entOrigin[1] - camOrigin[1];
	const float dz = feetZ - camOrigin[2];
	const float distSq = dx * dx + dy * dy + dz * dz;
	if ( distSq > maxDist * maxDist ) {
		return false;
	}

	const float extX = 0.5f * ( localMaxs[0] - localMins[0] ) * sXY;
	const float extY = 0.5f * ( localMaxs[1] - localMins[1] ) * sXY;
	const float rad = std::clamp( std::max( extX, extY ) * 1.15f, 15.0f, 24.0f * sXY );

	out.feetPos[0] = entOrigin[0];
	out.feetPos[1] = entOrigin[1];
	out.feetPos[2] = feetZ;
	out.radius = rad;
	out.distSqToCam = distSq;
	return true;
}

// Ground-contact shadow entry for feet-origin skeletal characters (EF2/EF1 TIKI/Bip01 models
// whose entity origin already sits on the floor at Z=0 and whose bind pose may lie along +X/+Z).
inline bool BuildFeetOriginContactShadowEntry(
	const float entOrigin[3],
	const float localMins[3],
	const float localMaxs[3],
	float scaleXY,
	float scaleZ,
	const float camOrigin[3],
	float maxDist,
	ContactShadowEntry &out ) noexcept
{
	const float sXY = ( scaleXY > 0.01f ) ? scaleXY : 1.0f;
	const float sZ  = ( scaleZ > 0.01f ) ? scaleZ : 1.0f;
	const float spanX = ( localMaxs[0] - localMins[0] ) * sXY;
	const float spanY = ( localMaxs[1] - localMins[1] ) * sXY;
	const float spanZ = ( localMaxs[2] - localMins[2] ) * sZ;
	const float majorSpan = std::max( spanX, std::max( spanY, spanZ ) );
	if ( majorSpan < 32.0f || majorSpan > 260.0f ) {
		return false;
	}

	const float feetZ = entOrigin[2];
	const float dx = entOrigin[0] - camOrigin[0];
	const float dy = entOrigin[1] - camOrigin[1];
	const float dz = feetZ - camOrigin[2];
	const float distSq = dx * dx + dy * dy + dz * dz;
	if ( distSq > maxDist * maxDist ) {
		return false;
	}

	// Sort the three spans to pick the mid/minor horizontal body width regardless of bind-pose axis.
	float spans[3] = { spanX, spanY, spanZ };
	if ( spans[0] > spans[1] ) std::swap( spans[0], spans[1] );
	if ( spans[1] > spans[2] ) std::swap( spans[1], spans[2] );
	if ( spans[0] > spans[1] ) std::swap( spans[0], spans[1] );
	const float bodyHalfW = 0.5f * spans[1];
	const float rad = std::clamp( bodyHalfW * 1.05f, 15.0f, 26.0f * sXY );

	out.feetPos[0] = entOrigin[0];
	out.feetPos[1] = entOrigin[1];
	out.feetPos[2] = feetZ;
	out.radius = rad;
	out.distSqToCam = distSq;
	return true;
}

// Maintain the `capacity` closest contact shadow entries by squared camera distance.
inline void InsertContactShadowNearest(
	ContactShadowEntry *list,
	int &count,
	int capacity,
	const ContactShadowEntry &entry ) noexcept
{
	if ( capacity <= 0 || !list ) {
		return;
	}
	if ( count < capacity ) {
		list[count++] = entry;
		return;
	}
	int farIdx = 0;
	float farDistSq = list[0].distSqToCam;
	for ( int i = 1; i < count; ++i ) {
		if ( list[i].distSqToCam > farDistSq ) {
			farDistSq = list[i].distSqToCam;
			farIdx = i;
		}
	}
	if ( entry.distSqToCam < farDistSq ) {
		list[farIdx] = entry;
	}
}

// Reference analytical contact grounding AO matching gen_frag.tmpl bit-for-bit.
inline float EvalContactShadowAo(
	const float worldPos[3],
	const float worldNormal[3],
	const float feetPos[3],
	float radius,
	float strength ) noexcept
{
	auto smoothstep = []( float edge0, float edge1, float x ) noexcept -> float {
		const float t = std::clamp( ( x - edge0 ) / ( edge1 - edge0 ), 0.0f, 1.0f );
		return t * t * ( 3.0f - 2.0f * t );
	};

	const float upMask = smoothstep( 0.15f, 0.70f, worldNormal[2] );
	if ( upMask <= 1e-4f || strength <= 1e-4f ) {
		return 1.0f;
	}
	const float dz = feetPos[2] - worldPos[2];
	if ( dz <= -5.0f || dz >= 34.0f ) {
		return 1.0f;
	}
	const float dx = worldPos[0] - feetPos[0];
	const float dy = worldPos[1] - feetPos[1];
	const float rDen = std::max( radius * radius, 1.0f );
	const float r2 = ( dx * dx + dy * dy ) / rDen;
	if ( r2 >= 2.0f ) {
		return 1.0f;
	}
	const float vFade = smoothstep( -5.0f, 2.0f, dz ) * ( 1.0f - smoothstep( 6.0f, 34.0f, dz ) );
	const float hFade = std::exp( -r2 * 2.4f ) * smoothstep( 1.8f, 0.25f, r2 );
	return std::clamp( 1.0f - strength * upMask * vFade * hFade, 0.0f, 1.0f );
}

// ENG-52 (BUG-16): Reference dynamic sun shadow multiplier matching gen_frag.tmpl.
// Modulates character sun shadow by baked deluxeDirectness so characters standing in
// deep building shade never cast a duplicate sun shadow across already-shaded floors.
inline float EvalDynamicSunShadowFactor(
	float nDotSun,
	float deluxeDirectness,
	float strength,
	float shadowSample ) noexcept
{
	auto smoothstep = []( float edge0, float edge1, float x ) noexcept -> float {
		const float t = std::clamp( ( x - edge0 ) / ( edge1 - edge0 ), 0.0f, 1.0f );
		return t * t * ( 3.0f - 2.0f * t );
	};

	const float sunFace = smoothstep( 0.05f, 0.35f, nDotSun );
	const float litMask = smoothstep( 0.15f, 0.55f, deluxeDirectness );
	const float sunMask = sunFace * litMask;
	if ( sunMask <= 0.001f ) {
		return 1.0f;
	}
	const float shaded = 1.0f - strength * sunMask;
	const float s = std::clamp( shadowSample, 0.0f, 1.0f );
	return shaded + ( 1.0f - shaded ) * s;
}

// ENG-52 (BUG-16): Attenuate leaked sun-aligned directedLight on characters standing
// inside building/overhang shadow while leaving indoor point lamps untouched.
inline float ComputeSunOcclusionDirectedMul(
	const float lightDir[3],
	const float sunDir[3],
	float sunVis ) noexcept
{
	const float vis = std::clamp( sunVis, 0.0f, 1.0f );
	if ( vis >= 0.999f ) {
		return 1.0f;
	}
	const float lLen = std::sqrt( lightDir[0] * lightDir[0] + lightDir[1] * lightDir[1] + lightDir[2] * lightDir[2] );
	const float sLen = std::sqrt( sunDir[0] * sunDir[0] + sunDir[1] * sunDir[1] + sunDir[2] * sunDir[2] );
	if ( lLen <= 1e-5f || sLen <= 1e-5f ) {
		return 1.0f;
	}
	const float dotLS = ( lightDir[0] * sunDir[0] + lightDir[1] * sunDir[1] + lightDir[2] * sunDir[2] ) / ( lLen * sLen );
	const float t = std::clamp( ( dotLS - 0.25f ) / ( 0.70f - 0.25f ), 0.0f, 1.0f );
	const float sunAlign = t * t * ( 3.0f - 2.0f * t );
	const float occludedMul = 0.14f + ( 1.0f - 0.14f ) * vis;
	return 1.0f + ( occludedMul - 1.0f ) * sunAlign;
}

// Smooth framerate-independent visibility damping across shadow boundaries (~150 ms).
inline float StepDampedVisibility(
	float prevVis,
	float targetVis,
	float dtSec,
	float rate = 9.0f ) noexcept
{
	const float tgt = std::clamp( targetVis, 0.0f, 1.0f );
	const float prev = std::clamp( prevVis, 0.0f, 1.0f );
	if ( dtSec <= 0.0f || rate <= 0.0f ) {
		return prev;
	}
	const float alpha = 1.0f - std::exp( -rate * std::clamp( dtSec, 0.0f, 0.25f ) );
	return prev + ( tgt - prev ) * alpha;
}

} // namespace df3::char_shadows

#endif // DF3_TR_CHAR_SHADOWS_H
