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

// A three-component vector that is a type rather than an array.

#include <stddef.h>

struct Vec3
{
	float	x, y, z;

	// Element access, so that the thousands of existing v[0] / v[1] / v[2]
	// sites read the same after a file moves over. Bounds are not checked:
	// this is the innermost thing in the engine and an index that is not 0, 1
	// or 2 is a bug in the caller, not a runtime condition.
	float &operator[]( size_t i ) { return ( &x )[i]; }
	const float &operator[]( size_t i ) const { return ( &x )[i]; }

	// The pointer, spelled out. Every cast to float* that survives the
	// migration should go through this instead, so that "this is being handed
	// to something that wants an array" is visible rather than implied.
	float *data() { return &x; }
	const float *data() const { return &x; }

	Vec3 &operator+=( const Vec3 &b ) { x += b.x; y += b.y; z += b.z; return *this; }
	Vec3 &operator-=( const Vec3 &b ) { x -= b.x; y -= b.y; z -= b.z; return *this; }
	Vec3 &operator*=( float s ) { x *= s; y *= s; z *= s; return *this; }
};

inline Vec3 operator+( const Vec3 &a, const Vec3 &b )
{
	return Vec3{ a.x + b.x, a.y + b.y, a.z + b.z };
}

inline Vec3 operator-( const Vec3 &a, const Vec3 &b )
{
	return Vec3{ a.x - b.x, a.y - b.y, a.z - b.z };
}

inline Vec3 operator-( const Vec3 &a )
{
	return Vec3{ -a.x, -a.y, -a.z };
}

inline Vec3 operator*( const Vec3 &a, float s )
{
	return Vec3{ a.x * s, a.y * s, a.z * s };
}

inline Vec3 operator*( float s, const Vec3 &a )
{
	return a * s;
}

inline bool operator==( const Vec3 &a, const Vec3 &b )
{
	// Exact, like VectorCompare, and for the same reason: this answers "is it
	// the same vector", not "is it near enough". VectorCompare2 is the one
	// with a tolerance, and a tolerance belongs at the call site where somebody
	// can say how much.
	return a.x == b.x && a.y == b.y && a.z == b.z;
}

inline bool operator!=( const Vec3 &a, const Vec3 &b )
{
	return !( a == b );
}

inline float Dot( const Vec3 &a, const Vec3 &b )
{
	return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 Cross( const Vec3 &a, const Vec3 &b )
{
	return Vec3{ a.y * b.z - a.z * b.y,
		a.z * b.x - a.x * b.z,
		a.x * b.y - a.y * b.x };
}

// The layout promises. Nothing here is decoration: the engine casts between
// this shape and float[3] in the savegame serialisers, in the BSP and model
// loaders and in every renderer path that uploads vertices.
static_assert( sizeof( Vec3 ) == 3 * sizeof( float ), "Vec3 must be three floats" );
static_assert( offsetof( Vec3, x ) == 0, "Vec3::x must be first" );
static_assert( offsetof( Vec3, y ) == sizeof( float ), "Vec3::y must follow x" );
static_assert( offsetof( Vec3, z ) == 2 * sizeof( float ), "Vec3::z must follow y" );
