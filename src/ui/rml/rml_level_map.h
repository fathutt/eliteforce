/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#pragma once

// Pure C++ 2D level-map projection, zoom/pan camera, line-quad extrusion, and
// cluster-based fog-of-war (MAP-04). Shared by cl_rml_map.cpp and unit tests.

#include <cmath>
#include <cstdint>
#include <vector>

constexpr float DF3_MAP_MIN_ZOOM = 0.02f;
constexpr float DF3_MAP_MAX_ZOOM = 2.00f;

typedef struct df3MapView_s {
	float	centerX = 0.0f;
	float	centerY = 0.0f;
	float	centerZ = 0.0f;
	float	zoom = 0.14f;	// screen dp per world unit
	float	yawDeg = 35.0f;	// 3D isometric azimuth (degrees)
	float	pitchDeg = 32.0f;	// 3D isometric elevation (degrees)
	int		floorIndex = -1;	// -1 = auto-follow player Z
	bool	followPlayer = true;
	bool	mode3D = false;
} df3MapView_t;

inline void DF3_MapClampZoom( df3MapView_t &v )
{
	if ( v.zoom < DF3_MAP_MIN_ZOOM ) {
		v.zoom = DF3_MAP_MIN_ZOOM;
	} else if ( v.zoom > DF3_MAP_MAX_ZOOM ) {
		v.zoom = DF3_MAP_MAX_ZOOM;
	}
}

inline void DF3_MapAdjustZoom( df3MapView_t &v, float factor )
{
	if ( factor <= 0.0f ) {
		return;
	}
	v.zoom *= factor;
	DF3_MapClampZoom( v );
}

inline void DF3_MapFitBounds( df3MapView_t &v, float minX, float minY, float maxX, float maxY,
	float boxW, float boxH )
{
	const float spanX = maxX - minX;
	const float spanY = maxY - minY;
	v.centerX = 0.5f * ( minX + maxX );
	v.centerY = 0.5f * ( minY + maxY );
	if ( spanX > 1.0f && spanY > 1.0f && boxW > 1.0f && boxH > 1.0f ) {
		const float zx = ( boxW * 0.85f ) / spanX;
		const float zy = ( boxH * 0.85f ) / spanY;
		v.zoom = ( zx < zy ) ? zx : zy;
		DF3_MapClampZoom( v );
	}
}

// World Z-up (+X east, +Y north) -> screen 2D (+X right, +Y down).
inline void DF3_MapWorldToScreen( const df3MapView_t &v, float boxX, float boxY,
	float boxW, float boxH, float wx, float wy, float &outX, float &outY )
{
	outX = boxX + boxW * 0.5f + ( wx - v.centerX ) * v.zoom;
	outY = boxY + boxH * 0.5f - ( wy - v.centerY ) * v.zoom;
}

// Isometric 3D world (X, Y, Z) -> screen 2D (+X right, +Y down).
// At yawDeg=0, pitchDeg=90 this reduces identically to DF3_MapWorldToScreen.
inline void DF3_MapWorld3DToScreen( const df3MapView_t &v, float boxX, float boxY,
	float boxW, float boxH, float wx, float wy, float wz,
	float &outX, float &outY, float *outDepth = nullptr )
{
	constexpr float kDegToRad = 0.017453292519943295f;
	const float yaw = v.yawDeg * kDegToRad;
	const float pitch = v.pitchDeg * kDegToRad;
	const float cy = std::cos( yaw );
	const float sy = std::sin( yaw );
	const float cp = std::cos( pitch );
	const float sp = std::sin( pitch );

	const float dx = wx - v.centerX;
	const float dy = wy - v.centerY;
	const float dz = wz - v.centerZ;

	const float rx = dx * cy + dy * sy;
	const float ry = -dx * sy + dy * cy;
	const float screenRight = rx;
	const float screenUp = ry * sp + dz * cp;
	const float depth = ry * cp - dz * sp;

	outX = boxX + boxW * 0.5f + screenRight * v.zoom;
	outY = boxY + boxH * 0.5f - screenUp * v.zoom;
	if ( outDepth ) {
		*outDepth = depth;
	}
}

inline void DF3_MapAdjustOrbit( df3MapView_t &v, float dYawDeg, float dPitchDeg )
{
	v.yawDeg = std::fmod( v.yawDeg + dYawDeg, 360.0f );
	if ( v.yawDeg < 0.0f ) {
		v.yawDeg += 360.0f;
	}
	v.pitchDeg += dPitchDeg;
	if ( v.pitchDeg < 10.0f ) {
		v.pitchDeg = 10.0f;
	} else if ( v.pitchDeg > 89.0f ) {
		v.pitchDeg = 89.0f;
	}
}

inline void DF3_MapPanByScreenDelta( df3MapView_t &v, float dx, float dy )
{
	if ( v.zoom <= 0.0f ) {
		return;
	}
	if ( v.mode3D ) {
		constexpr float kDegToRad = 0.017453292519943295f;
		const float yaw = v.yawDeg * kDegToRad;
		const float pitch = v.pitchDeg * kDegToRad;
		const float cy = std::cos( yaw );
		const float sy = std::sin( yaw );
		const float sp = std::sin( pitch );
		const float invSp = ( sp > 0.15f ) ? ( 1.0f / sp ) : 1.0f;
		const float worldRight = -dx / v.zoom;
		const float worldUp = ( dy / v.zoom ) * invSp;
		v.centerX += worldRight * cy - worldUp * sy;
		v.centerY += worldRight * sy + worldUp * cy;
	} else {
		v.centerX -= dx / v.zoom;
		v.centerY += dy / v.zoom;
	}
	v.followPlayer = false;
}

// Extrudes a 2D line segment into 4 quad corners (CCW/CW strip order 0,1,2,3).
inline bool DF3_MapLineQuad( float x0, float y0, float x1, float y1, float halfWidth,
	float outXY[4][2] )
{
	const float dx = x1 - x0;
	const float dy = y1 - y0;
	const float lenSq = dx * dx + dy * dy;
	if ( lenSq < 1e-6f ) {
		return false;
	}
	const float invLen = halfWidth / std::sqrt( lenSq );
	const float nx = -dy * invLen;
	const float ny =  dx * invLen;
	outXY[0][0] = x0 + nx; outXY[0][1] = y0 + ny;
	outXY[1][0] = x1 + nx; outXY[1][1] = y1 + ny;
	outXY[2][0] = x1 - nx; outXY[2][1] = y1 - ny;
	outXY[3][0] = x0 - nx; outXY[3][1] = y0 - ny;
	return true;
}

// Cluster-based fog-of-war bitset (updated from CM_PointAreaCluster + CM_ClusterPVS).
struct Df3FogOfWar
{
	int						numClusters = 0;
	std::vector<uint8_t>	bits;

	void Reset( int clusterCount )
	{
		numClusters = ( clusterCount > 0 ) ? clusterCount : 0;
		bits.assign( (size_t)( ( numClusters + 7 ) / 8 ), 0u );
	}

	void RevealCluster( int cluster )
	{
		if ( cluster < 0 || cluster >= numClusters ) {
			return;
		}
		bits[(size_t)( cluster >> 3 )] |= (uint8_t)( 1u << ( cluster & 7 ) );
	}

	void RevealFromPvs( int playerCluster, const uint8_t *pvsBits, int pvsClusters )
	{
		RevealCluster( playerCluster );
		if ( !pvsBits || pvsClusters <= 0 || numClusters <= 0 ) {
			return;
		}
		const int n = ( pvsClusters < numClusters ) ? pvsClusters : numClusters;
		const size_t fullBytes = (size_t)( n >> 3 );
		for ( size_t i = 0; i < fullBytes; ++i ) {
			bits[i] |= pvsBits[i];
		}
		for ( int c = (int)( fullBytes << 3 ); c < n; ++c ) {
			if ( ( pvsBits[c >> 3] & ( 1u << ( c & 7 ) ) ) != 0 ) {
				RevealCluster( c );
			}
		}
	}

	bool IsRevealed( int cluster, bool revealAll ) const
	{
		if ( revealAll || numClusters <= 0 || cluster < 0 || cluster >= numClusters ) {
			return true;
		}
		return ( bits[(size_t)( cluster >> 3 )] & ( 1u << ( cluster & 7 ) ) ) != 0;
	}

	int RevealedCount() const
	{
		int count = 0;
		for ( int c = 0; c < numClusters; ++c ) {
			if ( ( bits[(size_t)( c >> 3 )] & ( 1u << ( c & 7 ) ) ) != 0 ) {
				++count;
			}
		}
		return count;
	}
};
