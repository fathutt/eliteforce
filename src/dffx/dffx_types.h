/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-18: Shared, engine-agnostic core types for dffx (DF1/DF2/DF3).
// Zero includes from cgame, engine, Q3 shaders, or Ghoul2.

#ifndef DFFX_TYPES_H
#define DFFX_TYPES_H

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dffx {

inline constexpr uint32_t kDffxVersion = 1u;

using EffectId       = int32_t;
using MaterialHandle = int32_t;
using ModelHandle    = int32_t;
using SoundHandle    = int32_t;

struct Vec3 {
	float x = 0.0f;
	float y = 0.0f;
	float z = 0.0f;

	constexpr Vec3() noexcept = default;
	constexpr Vec3( float ix, float iy, float iz ) noexcept : x( ix ), y( iy ), z( iz ) {}
	explicit Vec3( const float v[3] ) noexcept : x( v[0] ), y( v[1] ), z( v[2] ) {}

	void CopyTo( float out[3] ) const noexcept {
		out[0] = x;
		out[1] = y;
		out[2] = z;
	}
};

struct Mat3 {
	Vec3 axis[3] = {
		{ 1.0f, 0.0f, 0.0f },
		{ 0.0f, 1.0f, 0.0f },
		{ 0.0f, 0.0f, 1.0f }
	};

	void CopyTo( float out[3][3] ) const noexcept {
		for ( int i = 0; i < 3; ++i ) {
			axis[i].CopyTo( out[i] );
		}
	}

	static Mat3 FromFloat3x3( const float in[3][3] ) noexcept {
		Mat3 m;
		for ( int i = 0; i < 3; ++i ) {
			m.axis[i] = Vec3( in[i] );
		}
		return m;
	}
};

struct Color4f {
	float r = 1.0f;
	float g = 1.0f;
	float b = 1.0f;
	float a = 1.0f;
};

struct RangeF {
	float minVal = 0.0f;
	float maxVal = 0.0f;

	constexpr void Set( float v ) noexcept { minVal = v; maxVal = v; }
	constexpr void Set( float lo, float hi ) noexcept {
		minVal = ( lo <= hi ) ? lo : hi;
		maxVal = ( lo <= hi ) ? hi : lo;
	}
};

struct RangeInt {
	int32_t minVal = 0;
	int32_t maxVal = 0;

	constexpr void Set( int32_t v ) noexcept { minVal = v; maxVal = v; }
	constexpr void Set( int32_t lo, int32_t hi ) noexcept {
		minVal = ( lo <= hi ) ? lo : hi;
		maxVal = ( lo <= hi ) ? hi : lo;
	}
};

struct RangeVec3 {
	Vec3 minVal{};
	Vec3 maxVal{};

	constexpr void Set( const Vec3 &v ) noexcept { minVal = v; maxVal = v; }
	constexpr void Set( const Vec3 &lo, const Vec3 &hi ) noexcept {
		minVal = { std::min( lo.x, hi.x ), std::min( lo.y, hi.y ), std::min( lo.z, hi.z ) };
		maxVal = { std::max( lo.x, hi.x ), std::max( lo.y, hi.y ), std::max( lo.z, hi.z ) };
	}
};

enum class PrimType : uint8_t {
	None = 0,
	Particle,
	Line,
	Tail,
	Sound,
	Cylinder,
	Electricity,
	Emitter,
	Decal,
	OrientedParticle,
	FxRunner,
	Light,
	CameraShake,
	ScreenFlash,
	Debris
};

// FX-19: Game-generation profile tier for shared dffx assets (DF1/DF2/DF3/DF4).
enum class Profile : uint8_t {
	Unspecified = 0,
	DF1 = 1,
	DF2 = 2,
	DF3 = 3,
	DF4 = 4
};

enum class DebrisMaterial : uint8_t {
	Rock = 0,
	Metal,
	Wood,
	Concrete,
	Glass
};

// Curve evaluation mode bits (aligned with FxPrimitives.h for exact parity).
namespace curve_flags {
	inline constexpr uint32_t kLinear    = 0x01u;
	inline constexpr uint32_t kRand      = 0x02u;
	inline constexpr uint32_t kNonlinear = 0x04u;
	inline constexpr uint32_t kWave      = 0x08u;
	inline constexpr uint32_t kClamp     = 0x0Cu;
	inline constexpr uint32_t kParmMask  = 0x0Cu;
	inline constexpr uint32_t kMask      = 0x0Fu;
} // namespace curve_flags

// Per-primitive runtime behavior flags (aligned with FxPrimitives.h layout).
namespace prim_flags {
	inline constexpr uint32_t kAlphaShift        = 0u;
	inline constexpr uint32_t kRgbShift          = 4u;
	inline constexpr uint32_t kSizeShift         = 8u;
	inline constexpr uint32_t kLengthShift       = 12u;
	inline constexpr uint32_t kSize2Shift        = 16u;
	inline constexpr uint32_t kDepthHack         = 0x00100000u;
	inline constexpr uint32_t kRelative          = 0x00200000u;
	inline constexpr uint32_t kSetShaderTime     = 0x00400000u;
	inline constexpr uint32_t kExpensivePhysics  = 0x00800000u;
	inline constexpr uint32_t kTaper             = 0x01000000u;
	inline constexpr uint32_t kBranch            = 0x02000000u;
	inline constexpr uint32_t kGrow              = 0x04000000u;
	inline constexpr uint32_t kG2Collide         = 0x00020000u;
	inline constexpr uint32_t kG2Decals          = 0x00040000u;
	inline constexpr uint32_t kUseModel          = 0x01000000u;
	inline constexpr uint32_t kUseParticles      = 0x00000000u;
	inline constexpr uint32_t kNonRandom         = 0x00000000u;
	inline constexpr uint32_t kApplyPhysics      = 0x02000000u;
	inline constexpr uint32_t kUsePhysics        = 0x02000000u;
	inline constexpr uint32_t kUseBBox           = 0x04000000u;
	inline constexpr uint32_t kUseAlpha          = 0x08000000u;
	inline constexpr uint32_t kEmitFx            = 0x10000000u;
	inline constexpr uint32_t kDeathFx           = 0x20000000u;
	inline constexpr uint32_t kKillOnImpact      = 0x40000000u;
	inline constexpr uint32_t kImpactFx          = 0x80000000u;
} // namespace prim_flags

// Template spawn flags (matching FxScheduler.h).
namespace spawn_flags {
	inline constexpr uint32_t kOrgOnSphere        = 0x00001u;
	inline constexpr uint32_t kAxisFromSphere     = 0x00002u;
	inline constexpr uint32_t kOrgOnCylinder      = 0x00004u;
	inline constexpr uint32_t kOrg2FromTrace      = 0x00010u;
	inline constexpr uint32_t kTraceImpactFx      = 0x00020u;
	inline constexpr uint32_t kOrg2IsOffset       = 0x00040u;
	inline constexpr uint32_t kCheapOrgCalc       = 0x00100u;
	inline constexpr uint32_t kCheapOrg2Calc      = 0x00200u;
	inline constexpr uint32_t kVelIsAbsolute      = 0x00400u;
	inline constexpr uint32_t kAccelIsAbsolute    = 0x00800u;
	inline constexpr uint32_t kRandRotAroundFwd   = 0x01000u;
	inline constexpr uint32_t kEvenDistribution   = 0x02000u;
	inline constexpr uint32_t kRgbComponentInterp = 0x04000u;
	inline constexpr uint32_t kAffectedByWind     = 0x10000u;
	inline constexpr uint32_t kSndLessAttenuation = 0x20000u;
} // namespace spawn_flags

// Isolated visual-FX PRNG stream (SplitMix64) so visual particles never touch
// or perturb gameplay simulation RNG (DF-Shared-Principles.md FX-SHARED).
class Rng {
public:
	explicit constexpr Rng( uint64_t seed = 0x9E3779B97F4A7C15ull ) noexcept
		: state_( seed ? seed : 0x9E3779B97F4A7C15ull ) {}

	constexpr void Seed( uint64_t seed ) noexcept {
		state_ = seed ? seed : 0x9E3779B97F4A7C15ull;
	}

	constexpr uint64_t NextU64() noexcept {
		uint64_t z = ( state_ += 0x9E3779B97F4A7C15ull );
		z = ( z ^ ( z >> 30 ) ) * 0xBF58476D1CE4E5B9ull;
		z = ( z ^ ( z >> 27 ) ) * 0x94D049BB133111EBull;
		return z ^ ( z >> 31 );
	}

	// Uniform float in [0.0f, 1.0f).
	float NextUnit() noexcept {
		const uint32_t bits = static_cast<uint32_t>( NextU64() >> 40 );
		return static_cast<float>( bits ) * ( 1.0f / 16777216.0f );
	}

	float NextFloat( float minVal, float maxVal ) noexcept {
		if ( minVal >= maxVal ) {
			return minVal;
		}
		return minVal + NextUnit() * ( maxVal - minVal );
	}

	int32_t NextInt( int32_t minVal, int32_t maxVal ) noexcept {
		if ( minVal >= maxVal ) {
			return minVal;
		}
		const uint64_t span = static_cast<uint64_t>( static_cast<int64_t>( maxVal ) - static_cast<int64_t>( minVal ) ) + 1ull;
		return static_cast<int32_t>( static_cast<int64_t>( minVal ) + static_cast<int64_t>( NextU64() % span ) );
	}

	float Sample( const RangeF &r ) noexcept { return NextFloat( r.minVal, r.maxVal ); }
	int32_t Sample( const RangeInt &r ) noexcept { return NextInt( r.minVal, r.maxVal ); }
	Vec3 Sample( const RangeVec3 &r ) noexcept {
		return {
			NextFloat( r.minVal.x, r.maxVal.x ),
			NextFloat( r.minVal.y, r.maxVal.y ),
			NextFloat( r.minVal.z, r.maxVal.z )
		};
	}

private:
	uint64_t state_;
};

// Computes per-instance soft-particle depth fade distance for fx_particle.frag:
//   < 0 : soft-particle depth fade disabled (crisp energy lines/tails/sparks/wall flashes)
//   > 0 : explicit fade distance in world units (scaled to billboard radius)
// mode: 0 = billboard, 1 = oriented quad, 2 = ribbon/line/tail, 3 = velocity streak.
inline float ComputeSoftParticleDist( int mode, float radius, float explicitSoftDist ) noexcept {
	if ( explicitSoftDist < 0.0f ) {
		return -1.0f;
	}
	if ( explicitSoftDist > 0.0f ) {
		return explicitSoftDist;
	}
	if ( mode != 0 ) {
		return -1.0f;
	}
	if ( radius < 2.5f ) {
		return -1.0f;
	}
	return std::min( radius * 1.5f, 32.0f );
}

} // namespace dffx

#endif // DFFX_TYPES_H
