/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// MIG-19 (+ FX-14, ENG-31): Procedural HDR lightsaber blade palette, single
// per-blade deterministic flicker scalar, and monolithic seamless 3D capsule
// mesh builder (opaque core + concentric plasma sheath/halo shells).
// Pure C++20 header with zero Vulkan dependencies (unit-tested in
// tests/saber_render_test.cpp).

#ifndef DF3_TR_SABER_H
#define DF3_TR_SABER_H

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace df3::saber {

struct PaletteEntry {
	float auraRgb[3];   // linear saturated plasma aura color (0..1)
	float dlightRgb[3]; // dynamic light color sent to scene lighting
};

// Emissive HDR lightsaber color palette indexed by saber_colors_t (0..5).
inline PaletteEntry GetPalette( int colorIdx ) noexcept {
	switch ( colorIdx ) {
		case 0: // SABER_RED
			return { { 1.00f, 0.08f, 0.05f }, { 1.00f, 0.12f, 0.08f } };
		case 1: // SABER_ORANGE
			return { { 1.00f, 0.36f, 0.04f }, { 1.00f, 0.45f, 0.08f } };
		case 2: // SABER_YELLOW
			return { { 1.00f, 0.88f, 0.08f }, { 1.00f, 0.90f, 0.15f } };
		case 3: // SABER_GREEN
			return { { 0.10f, 1.00f, 0.22f }, { 0.15f, 1.00f, 0.25f } };
		case 4: // SABER_BLUE
			return { { 0.12f, 0.42f, 1.00f }, { 0.18f, 0.48f, 1.00f } };
		case 5: // SABER_PURPLE
			return { { 0.72f, 0.14f, 1.00f }, { 0.78f, 0.20f, 1.00f } };
		default: // Fallback blue
			return { { 0.12f, 0.42f, 1.00f }, { 0.18f, 0.48f, 1.00f } };
	}
}

// FX-14: Single deterministic flicker scalar per blade per frame in [0.92, 1.08].
// Keeps core width, HDR glow halo, and dynamic light intensity locked in phase.
inline float EvalFlicker( float timeSec, float seed ) noexcept {
	const float p1 = timeSec * 47.0f + seed * 11.3f;
	const float p2 = timeSec * 113.0f + seed * 29.7f;
	const float wave = 0.65f * std::sin( p1 ) + 0.35f * std::sin( p2 );
	return 1.0f + 0.07f * wave;
}

// Monolithic 3D capsule mesh geometry (14 circumferential slices, 11 profile rings,
// emitter pole + tip pole = 156 verts, 308 triangles = 924 indices).
// Single continuous indexed mesh with shared ring vertices and C1-smooth
// tapered rounded tip (no separate detached tip cap).
constexpr int kCapsuleSlices = 14;
constexpr int kCapsuleRings  = 11;
constexpr int kCapsuleMaxVerts   = 2 + kCapsuleRings * kCapsuleSlices;
constexpr int kCapsuleMaxIndices = ( 2 * kCapsuleSlices + ( kCapsuleRings - 1 ) * kCapsuleSlices * 2 ) * 3;

struct BladeShellRadii {
	float coreRadius;   // opaque white-hot 3D core
	float sheathRadius; // tight saturated inner plasma sheath
	float haloRadius;   // slim outer HDR halo
};

inline BladeShellRadii ComputeBladeRadii( float entityRadius, float flicker ) noexcept {
	const float f = std::clamp( flicker, 0.85f, 1.15f );
	const float baseR = std::max( entityRadius, 0.5f );
	const float coreR = std::clamp( baseR * 0.36f * f, 0.48f, 1.15f );
	return { coreR, coreR * 1.75f, coreR * 2.95f };
}

struct CapsuleMesh {
	float pos[kCapsuleMaxVerts][3];
	float normal[kCapsuleMaxVerts][3];
	float axialT[kCapsuleMaxVerts]; // 0 at emitter base .. 1 at blade tip
	uint32_t indices[kCapsuleMaxIndices];
	int numVerts = 0;
	int numIndices = 0;
};

// Builds one continuous closed 3D capsule surface of revolution along dirIn
// starting at origin with total length `length` and emitter base radius `radius`.
// Ring layout (11 rings + 2 poles):
//   pole 0       : emitter base cap pole (z = -baseCapLen, r = 0, N = -dir)
//   rings 0..1   : smooth ellipsoidal emitter base transition into shaft
//   rings 2..4   : subtly tapered cylindrical blade body (r0 -> 0.86*r0)
//   rings 5..10  : C1-continuous ellipsoidal rounded tip (shared vertices, no detached cap)
//   pole N-1     : blade tip pole (z = length, r = 0, N = +dir)
// Returns false on degenerate length/radius/dir.
inline bool BuildCapsuleMesh(
	const float origin[3],
	const float dirIn[3],
	float length,
	float radius,
	CapsuleMesh &out ) noexcept
{
	if ( length < 0.25f || radius <= 0.01f ) {
		return false;
	}

	const float dLen = std::sqrt( dirIn[0] * dirIn[0] + dirIn[1] * dirIn[1] + dirIn[2] * dirIn[2] );
	if ( dLen < 1e-5f ) {
		return false;
	}
	const float dir[3] = { dirIn[0] / dLen, dirIn[1] / dLen, dirIn[2] / dLen };

	// Construct stable orthonormal basis (u, v, dir) independent of view angle.
	const bool useZ = std::fabs( dir[2] ) < 0.9f;
	const float ref[3] = { useZ ? 0.0f : 1.0f, 0.0f, useZ ? 1.0f : 0.0f };
	float u[3] = {
		dir[1] * ref[2] - dir[2] * ref[1],
		dir[2] * ref[0] - dir[0] * ref[2],
		dir[0] * ref[1] - dir[1] * ref[0]
	};
	const float uLen = std::sqrt( u[0] * u[0] + u[1] * u[1] + u[2] * u[2] );
	if ( uLen < 1e-5f ) {
		return false;
	}
	u[0] /= uLen; u[1] /= uLen; u[2] /= uLen;
	const float v[3] = {
		dir[1] * u[2] - dir[2] * u[1],
		dir[2] * u[0] - dir[0] * u[2],
		dir[0] * u[1] - dir[1] * u[0]
	};

	const float baseCapLen = std::min( radius * 0.48f, length * 0.15f );
	const float tipLen     = std::clamp( length * 0.20f, std::min( radius * 1.4f, length * 0.45f ),
		std::min( radius * 3.4f, length * 0.55f ) );
	const float zShoulder  = std::max( length - tipLen, 0.01f );
	const float rShoulder  = radius * 0.86f;

	// Analytical slope of the slightly tapered shaft for smooth ring normals.
	const float shaftDr = ( radius - rShoulder );
	const float shaftNormLen = std::sqrt( zShoulder * zShoulder + shaftDr * shaftDr );
	const float shaftNr = ( shaftNormLen > 1e-5f ) ? ( zShoulder / shaftNormLen ) : 1.0f;
	const float shaftNz = ( shaftNormLen > 1e-5f ) ? ( shaftDr / shaftNormLen ) : 0.0f;

	constexpr float kPi = 3.14159265358979323846f;
	struct RingDef {
		float z;
		float r;
		float nr;
		float nz;
	};
	RingDef rings[kCapsuleRings];

	// Emitter base hemisphere rings (angles -60 deg, -30 deg)
	{
		const float angs[2] = { -kPi / 3.0f, -kPi / 6.0f };
		for ( int i = 0; i < 2; ++i ) {
			const float c = std::cos( angs[i] );
			const float s = std::sin( angs[i] );
			const float nrRaw = baseCapLen * c;
			const float nzRaw = radius * s;
			const float nl = std::sqrt( nrRaw * nrRaw + nzRaw * nzRaw );
			rings[i] = { baseCapLen * s, radius * c, nrRaw / nl, nzRaw / nl };
		}
	}

	// Blade shaft rings (emitter exit -> mid-blade -> tip shoulder)
	rings[2] = { 0.0f,             radius,                       shaftNr, shaftNz };
	rings[3] = { zShoulder * 0.5f, 0.5f * ( radius + rShoulder ), shaftNr, shaftNz };
	rings[4] = { zShoulder,        rShoulder,                    shaftNr, shaftNz };

	// Monolithic C1-smooth rounded tip rings (angles 14..82 deg into tip pole)
	{
		const float tipAngDeg[6] = { 14.0f, 28.0f, 43.0f, 58.0f, 72.0f, 83.0f };
		for ( int i = 0; i < 6; ++i ) {
			const float th = tipAngDeg[i] * ( kPi / 180.0f );
			const float c = std::cos( th );
			const float s = std::sin( th );
			const float nrRaw = tipLen * c;
			const float nzRaw = rShoulder * s;
			const float nl = std::sqrt( nrRaw * nrRaw + nzRaw * nzRaw );
			rings[5 + i] = { zShoulder + tipLen * s, rShoulder * c, nrRaw / nl, nzRaw / nl };
		}
	}

	// Precompute slice trig table.
	float cosPhi[kCapsuleSlices];
	float sinPhi[kCapsuleSlices];
	for ( int s = 0; s < kCapsuleSlices; ++s ) {
		const float phi = ( 2.0f * kPi * static_cast<float>( s ) ) / static_cast<float>( kCapsuleSlices );
		cosPhi[s] = std::cos( phi );
		sinPhi[s] = std::sin( phi );
	}

	int vIdx = 0;
	// Vertex 0: emitter pole
	for ( int c = 0; c < 3; ++c ) {
		out.pos[vIdx][c] = origin[c] - dir[c] * baseCapLen;
		out.normal[vIdx][c] = -dir[c];
	}
	out.axialT[vIdx] = 0.0f;
	++vIdx;

	// Rings 0..kCapsuleRings-1
	for ( int r = 0; r < kCapsuleRings; ++r ) {
		const RingDef &rd = rings[r];
		const float tAx = std::clamp( rd.z / length, 0.0f, 1.0f );
		for ( int s = 0; s < kCapsuleSlices; ++s ) {
			const float cp = cosPhi[s];
			const float sp = sinPhi[s];
			for ( int c = 0; c < 3; ++c ) {
				const float radDir = u[c] * cp + v[c] * sp;
				out.pos[vIdx][c] = origin[c] + dir[c] * rd.z + radDir * rd.r;
				out.normal[vIdx][c] = radDir * rd.nr + dir[c] * rd.nz;
			}
			out.axialT[vIdx] = tAx;
			++vIdx;
		}
	}

	// Final vertex: blade tip pole
	const int tipPoleIdx = vIdx;
	for ( int c = 0; c < 3; ++c ) {
		out.pos[vIdx][c] = origin[c] + dir[c] * length;
		out.normal[vIdx][c] = dir[c];
	}
	out.axialT[vIdx] = 1.0f;
	++vIdx;

	int iIdx = 0;
	// Emitter cap fan (pole 0 -> ring 0)
	for ( int s = 0; s < kCapsuleSlices; ++s ) {
		const uint32_t sNext = static_cast<uint32_t>( ( s + 1 ) % kCapsuleSlices );
		out.indices[iIdx++] = 0u;
		out.indices[iIdx++] = 1u + sNext;
		out.indices[iIdx++] = 1u + static_cast<uint32_t>( s );
	}

	// Continuous quad strips connecting all 11 rings
	for ( int r = 0; r < kCapsuleRings - 1; ++r ) {
		const uint32_t rowA = 1u + static_cast<uint32_t>( r * kCapsuleSlices );
		const uint32_t rowB = rowA + static_cast<uint32_t>( kCapsuleSlices );
		for ( int s = 0; s < kCapsuleSlices; ++s ) {
			const uint32_t s0 = static_cast<uint32_t>( s );
			const uint32_t s1 = static_cast<uint32_t>( ( s + 1 ) % kCapsuleSlices );
			out.indices[iIdx++] = rowA + s0;
			out.indices[iIdx++] = rowA + s1;
			out.indices[iIdx++] = rowB + s1;
			out.indices[iIdx++] = rowA + s0;
			out.indices[iIdx++] = rowB + s1;
			out.indices[iIdx++] = rowB + s0;
		}
	}

	// Tip cap fan (last ring -> tip pole)
	const uint32_t lastRow = 1u + static_cast<uint32_t>( ( kCapsuleRings - 1 ) * kCapsuleSlices );
	for ( int s = 0; s < kCapsuleSlices; ++s ) {
		const uint32_t sNext = static_cast<uint32_t>( ( s + 1 ) % kCapsuleSlices );
		out.indices[iIdx++] = lastRow + static_cast<uint32_t>( s );
		out.indices[iIdx++] = lastRow + sNext;
		out.indices[iIdx++] = static_cast<uint32_t>( tipPoleIdx );
	}

	out.numVerts = vIdx;
	out.numIndices = iIdx;
	return true;
}

} // namespace df3::saber

#endif // DF3_TR_SABER_H
