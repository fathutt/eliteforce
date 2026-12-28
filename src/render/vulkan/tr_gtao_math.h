/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// ENG-65: Portable CPU mirror of GTAO Bent Normals & Specular Occlusion math
// (octahedral normal packing, view-to-world camera basis transform matching
// assets/shaders/glsl/ao.frag, Lagarde 2014 + Jimenez 2016 specular occlusion).

#ifndef DF3_RENDER_VULKAN_TR_GTAO_MATH_H
#define DF3_RENDER_VULKAN_TR_GTAO_MATH_H

#include <algorithm>
#include <cmath>

namespace df3::gtao {

inline void Normalize3( float v[3] ) noexcept {
	const float len = std::sqrt( v[0] * v[0] + v[1] * v[1] + v[2] * v[2] );
	if ( len > 1e-6f ) {
		const float inv = 1.0f / len;
		v[0] *= inv;
		v[1] *= inv;
		v[2] *= inv;
	} else {
		v[0] = 0.0f;
		v[1] = 0.0f;
		v[2] = 1.0f;
	}
}

// Cigolle et al. (2014) octahedral unit-vector encoding into [-1, +1]^2.
inline void OctEncode( const float nIn[3], float outOct[2] ) noexcept {
	float n[3] = { nIn[0], nIn[1], nIn[2] };
	Normalize3( n );
	const float l1 = std::fabs( n[0] ) + std::fabs( n[1] ) + std::fabs( n[2] ) + 1e-6f;
	float ox = n[0] / l1;
	float oy = n[1] / l1;
	const float oz = n[2] / l1;
	if ( oz < 0.0f ) {
		const float sx = ( ox >= 0.0f ) ? 1.0f : -1.0f;
		const float sy = ( oy >= 0.0f ) ? 1.0f : -1.0f;
		const float tx = ( 1.0f - std::fabs( oy ) ) * sx;
		const float ty = ( 1.0f - std::fabs( ox ) ) * sy;
		ox = tx;
		oy = ty;
	}
	outOct[0] = ox;
	outOct[1] = oy;
}

inline void OctDecode( const float oct[2], float outN[3] ) noexcept {
	float nx = oct[0];
	float ny = oct[1];
	const float nz = 1.0f - std::fabs( nx ) - std::fabs( ny );
	const float t = std::max( -nz, 0.0f );
	nx += ( nx >= 0.0f ) ? -t : t;
	ny += ( ny >= 0.0f ) ? -t : t;
	outN[0] = nx;
	outN[1] = ny;
	outN[2] = nz;
	Normalize3( outN );
}

// Transforms a direction from ao.frag's reconstructed view space
// (x = +right, y = -up, z = +forward) into world space given Q3 ori.axis
// (axis[0] = forward, axis[1] = left, axis[2] = up).
inline void ViewDirToWorld(
	const float viewDir[3],
	const float axisForward[3],
	const float axisLeft[3],
	const float axisUp[3],
	float outWorld[3] ) noexcept
{
	const float right[3] = { -axisLeft[0], -axisLeft[1], -axisLeft[2] };
	const float negUp[3] = { -axisUp[0], -axisUp[1], -axisUp[2] };
	outWorld[0] = viewDir[0] * right[0] + viewDir[1] * negUp[0] + viewDir[2] * axisForward[0];
	outWorld[1] = viewDir[0] * right[1] + viewDir[1] * negUp[1] + viewDir[2] * axisForward[1];
	outWorld[2] = viewDir[0] * right[2] + viewDir[1] * negUp[2] + viewDir[2] * axisForward[2];
	Normalize3( outWorld );
}

inline float Smoothstep( float e0, float e1, float x ) noexcept {
	const float t = std::clamp( ( x - e0 ) / std::max( e1 - e0, 1e-6f ), 0.0f, 1.0f );
	return t * t * ( 3.0f - 2.0f * t );
}

// Lagarde & de Rousiers (2014) rough-aware specular occlusion modulated by
// Jimenez (2016) bent-normal reflection visibility cone.
// Exact identity (returns 1.0) whenever AO >= 1.0.
inline float ComputeSpecularOcclusion(
	float ndotv,
	float ao,
	float roughness,
	float rDotBentN ) noexcept
{
	const float cAo = std::clamp( ao, 0.0f, 1.0f );
	const float cR  = std::clamp( roughness, 0.04f, 1.0f );
	const float cNv = std::clamp( ndotv, 0.0f, 1.0f );
	const float lagarde = std::clamp(
		std::pow( std::max( cNv + cAo, 1e-5f ), std::exp2( -16.0f * cR - 1.0f ) ) - 1.0f + cAo,
		0.0f, 1.0f );
	const float bentVis = std::clamp( rDotBentN * 0.5f + 0.5f, 0.0f, 1.0f );
	const float coneTight = 1.0f + ( Smoothstep( 0.15f, 0.72f, bentVis ) - 1.0f )
		* ( 1.0f - cAo ) * ( 1.0f - cR * 0.65f );
	return std::clamp( lagarde * coneTight, 0.0f, 1.0f );
}

} // namespace df3::gtao

#endif // DF3_RENDER_VULKAN_TR_GTAO_MATH_H
