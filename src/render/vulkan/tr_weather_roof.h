/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// VOL-07 / VOL-08: Pure C++20 top-down roof depth sampler, local wind zones,
// and SoA instanced precipitation simulator (4k-8k rain/snow/fog particles)
// emitting 80-byte FX-17 GpuFxInstance records for 1-draw Vulkan instancing.
// Zero Vulkan dependencies (unit-tested in tests/weather_roof_test.cpp).

#ifndef DF3_RENDER_VULKAN_TR_WEATHER_ROOF_H
#define DF3_RENDER_VULKAN_TR_WEATHER_ROOF_H

#include "asset/dfw.h"
#include "render/vulkan/tr_fx_batch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace df3::weather {

// ENG-31: Fx flag bit 5 (32) requests procedural smooth raindrop / splash / steam / spark
// shading in fx_particle.frag (retail-free, zero texture artifacts).
constexpr uint32_t kFxFlagProceduralWeather = 32u;

enum class SurfaceKind : uint8_t {
	None  = 0,
	Solid = 1,
	Water = 2
};

struct RainLight {
	float pos[3] = { 0.0f, 0.0f, 0.0f };
	float radius = 0.0f;
	float color[3] = { 0.0f, 0.0f, 0.0f };
};

struct RainSaberSegment {
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float dir[3] = { 0.0f, 0.0f, 1.0f };
	float length = 0.0f;
	float radius = 1.0f;
	float color[3] = { 1.0f, 0.88f, 0.08f };
};

struct RainSurfaceGrid {
	static constexpr int kDim = 32;
	static constexpr float kCellSize = 32.0f;
	float originX = 0.0f;
	float originY = 0.0f;
	bool valid = false;
	float surfaceZ[kDim * kDim] = {};
	uint8_t kind[kDim * kDim] = {};

	void Reset( float centerX, float centerY ) noexcept {
		originX = centerX - ( kDim * 0.5f ) * kCellSize;
		originY = centerY - ( kDim * 0.5f ) * kCellSize;
		valid = false;
		for ( int i = 0; i < kDim * kDim; ++i ) {
			surfaceZ[i] = -1e9f;
			kind[i] = static_cast<uint8_t>( SurfaceKind::None );
		}
	}

	void SetCell( int ix, int iy, float z, SurfaceKind k ) noexcept {
		if ( ix < 0 || ix >= kDim || iy < 0 || iy >= kDim ) return;
		const int idx = iy * kDim + ix;
		surfaceZ[idx] = z;
		kind[idx] = static_cast<uint8_t>( k );
		valid = true;
	}

	bool Sample( float x, float y, float &outZ, SurfaceKind &outKind ) const noexcept {
		if ( !valid ) return false;
		const int ix = static_cast<int>( std::floor( ( x - originX ) / kCellSize ) );
		const int iy = static_cast<int>( std::floor( ( y - originY ) / kCellSize ) );
		if ( ix < 0 || ix >= kDim || iy < 0 || iy >= kDim ) return false;
		const int idx = iy * kDim + ix;
		const auto k = static_cast<SurfaceKind>( kind[idx] );
		if ( k == SurfaceKind::None ) return false;
		outZ = surfaceZ[idx];
		outKind = k;
		return true;
	}
};

struct RainEnvInput {
	const RainSurfaceGrid *surfaces = nullptr;
	const RainSaberSegment *sabers = nullptr;
	uint32_t saberCount = 0;
	const RainLight *lights = nullptr;
	uint32_t lightCount = 0;
	float ambientTint[3] = { 0.42f, 0.48f, 0.58f };
	float timeSec = 0.0f;
	std::vector<df3::fx::GpuFxInstance> *outAlphaReactions = nullptr;
	std::vector<df3::fx::GpuFxInstance> *outAddReactions = nullptr;
	std::vector<std::array<float, 3>> *outWaterRipples = nullptr;
};

// ENG-31: Smooth near-camera rain fade (eliminates thick white bars right in front of the lens).
inline float EvalRainNearFade( float dist ) noexcept {
	constexpr float kNearZero = 26.0f;
	constexpr float kNearFull = 88.0f;
	if ( dist <= kNearZero ) {
		return 0.0f;
	}
	if ( dist >= kNearFull ) {
		return 1.0f;
	}
	const float t = ( dist - kNearZero ) / ( kNearFull - kNearZero );
	return t * t * ( 3.0f - 2.0f * t );
}

// ENG-31: Closest-distance 3D segment-vs-segment test between a falling raindrop
// step [p0, p1] and an ignited lightsaber blade segment. Writes the contact point
// onto the blade surface when within (saber.radius + 3.8u).
inline bool TestRainSaberHit(
	const float p0[3],
	const float p1[3],
	const RainSaberSegment &saber,
	float hitOut[3] ) noexcept
{
	if ( saber.length < 0.5f ) {
		return false;
	}
	const float d1[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
	const float d2[3] = {
		saber.dir[0] * saber.length,
		saber.dir[1] * saber.length,
		saber.dir[2] * saber.length
	};
	const float r[3] = {
		p0[0] - saber.origin[0],
		p0[1] - saber.origin[1],
		p0[2] - saber.origin[2]
	};

	const float a = d1[0] * d1[0] + d1[1] * d1[1] + d1[2] * d1[2];
	const float e = d2[0] * d2[0] + d2[1] * d2[1] + d2[2] * d2[2];
	const float f = d2[0] * r[0] + d2[1] * r[1] + d2[2] * r[2];

	float s = 0.0f;
	float t = 0.0f;
	if ( a <= 1e-6f && e <= 1e-6f ) {
		s = 0.0f;
		t = 0.0f;
	} else if ( a <= 1e-6f ) {
		s = 0.0f;
		t = std::clamp( f / e, 0.0f, 1.0f );
	} else {
		const float c = d1[0] * r[0] + d1[1] * r[1] + d1[2] * r[2];
		if ( e <= 1e-6f ) {
			t = 0.0f;
			s = std::clamp( -c / a, 0.0f, 1.0f );
		} else {
			const float b = d1[0] * d2[0] + d1[1] * d2[1] + d1[2] * d2[2];
			const float denom = a * e - b * b;
			if ( denom > 1e-6f ) {
				s = std::clamp( ( b * f - c * e ) / denom, 0.0f, 1.0f );
			} else {
				// Nearly parallel segments: pick midpoint of drop step so contact sits inside [p0, p1].
				s = 0.5f;
			}
			t = ( b * s + f ) / e;
			if ( t < 0.0f ) {
				t = 0.0f;
				s = std::clamp( -c / a, 0.0f, 1.0f );
			} else if ( t > 1.0f ) {
				t = 1.0f;
				s = std::clamp( ( b - c ) / a, 0.0f, 1.0f );
			}
		}
	}

	const float c1[3] = { p0[0] + d1[0] * s, p0[1] + d1[1] * s, p0[2] + d1[2] * s };
	const float c2[3] = {
		saber.origin[0] + d2[0] * t,
		saber.origin[1] + d2[1] * t,
		saber.origin[2] + d2[2] * t
	};
	const float diff[3] = { c1[0] - c2[0], c1[1] - c2[1], c1[2] - c2[2] };
	const float distSq = diff[0] * diff[0] + diff[1] * diff[1] + diff[2] * diff[2];
	const float hitRadius = saber.radius + 3.8f;
	if ( distSq > hitRadius * hitRadius ) {
		return false;
	}

	if ( hitOut ) {
		const float dist = std::sqrt( distSq );
		if ( dist > 1e-4f ) {
			const float push = std::min( dist, saber.radius + 0.5f ) / dist;
			hitOut[0] = c2[0] + diff[0] * push;
			hitOut[1] = c2[1] + diff[1] * push;
			hitOut[2] = c2[2] + diff[2] * push;
		} else {
			hitOut[0] = c2[0];
			hitOut[1] = c2[1];
			hitOut[2] = c2[2];
		}
	}
	return true;
}

struct LocalWindZone {
	float mins[3] = { 0.0f, 0.0f, 0.0f };
	float maxs[3] = { 0.0f, 0.0f, 0.0f };
	float velocity[3] = { 0.0f, 0.0f, 0.0f };

	bool Contains( float x, float y, float z ) const noexcept {
		return x >= mins[0] && x <= maxs[0] &&
			   y >= mins[1] && y <= maxs[1] &&
			   z >= mins[2] && z <= maxs[2];
	}
};

inline void EvalWindAt(
	const float pos[3],
	const float globalWind[3],
	const LocalWindZone *zones,
	uint32_t zoneCount,
	float outWind[3] ) noexcept
{
	outWind[0] = globalWind[0];
	outWind[1] = globalWind[1];
	outWind[2] = globalWind[2];
	if ( !zones || zoneCount == 0 ) {
		return;
	}
	for ( uint32_t i = 0; i < zoneCount; ++i ) {
		if ( zones[i].Contains( pos[0], pos[1], pos[2] ) ) {
			outWind[0] += zones[i].velocity[0];
			outWind[1] += zones[i].velocity[1];
			outWind[2] += zones[i].velocity[2];
		}
	}
}

class RoofDepthSampler {
public:
	void Clear() noexcept {
		data_ = dfw::RoofDepthData{};
		invSpanX_ = 0.0f;
		invSpanY_ = 0.0f;
	}

	void SetFromDfw( const dfw::RoofDepthData *roof ) {
		Clear();
		if ( !roof || roof->width == 0 || roof->height == 0 ) {
			return;
		}
		const size_t expected = static_cast<size_t>( roof->width ) * static_cast<size_t>( roof->height );
		if ( roof->roofZ.size() != expected ) {
			return;
		}
		const float spanX = roof->maxX - roof->minX;
		const float spanY = roof->maxY - roof->minY;
		if ( !( spanX > 1.0f ) || !( spanY > 1.0f ) ) {
			return;
		}
		data_ = *roof;
		invSpanX_ = 1.0f / spanX;
		invSpanY_ = 1.0f / spanY;
	}

	void InitBounds( float minX, float minY, float maxX, float maxY, uint32_t width, uint32_t height ) {
		dfw::RoofDepthData d{};
		d.width = std::max<uint32_t>( 1u, width );
		d.height = std::max<uint32_t>( 1u, height );
		d.minX = minX;
		d.minY = minY;
		d.maxX = maxX;
		d.maxY = maxY;
		d.roofZ.assign( static_cast<size_t>( d.width ) * static_cast<size_t>( d.height ), dfw::kRoofNoOccluderZ );
		SetFromDfw( &d );
	}

	void RasterizeTriangle( const float v0[3], const float v1[3], const float v2[3] ) noexcept {
		if ( !IsValid() ) {
			return;
		}
		const float x0 = v0[0], y0 = v0[1], z0 = v0[2];
		const float x1 = v1[0], y1 = v1[1], z1 = v1[2];
		const float x2 = v2[0], y2 = v2[1], z2 = v2[2];
		const float area = ( x1 - x0 ) * ( y2 - y0 ) - ( x2 - x0 ) * ( y1 - y0 );
		if ( std::fabs( area ) < 1e-3f ) {
			return;
		}
		const float invArea = 1.0f / area;
		const float spanX = data_.maxX - data_.minX;
		const float spanY = data_.maxY - data_.minY;
		const float stepX = spanX / static_cast<float>( data_.width );
		const float stepY = spanY / static_cast<float>( data_.height );

		const float triMinX = std::min( x0, std::min( x1, x2 ) );
		const float triMaxX = std::max( x0, std::max( x1, x2 ) );
		const float triMinY = std::min( y0, std::min( y1, y2 ) );
		const float triMaxY = std::max( y0, std::max( y1, y2 ) );

		int ix0 = static_cast<int>( std::floor( ( triMinX - data_.minX ) * invSpanX_ * static_cast<float>( data_.width ) ) ) - 1;
		int ix1 = static_cast<int>( std::ceil( ( triMaxX - data_.minX ) * invSpanX_ * static_cast<float>( data_.width ) ) ) + 1;
		int iy0 = static_cast<int>( std::floor( ( triMinY - data_.minY ) * invSpanY_ * static_cast<float>( data_.height ) ) ) - 1;
		int iy1 = static_cast<int>( std::ceil( ( triMaxY - data_.minY ) * invSpanY_ * static_cast<float>( data_.height ) ) ) + 1;

		ix0 = std::max( 0, ix0 );
		iy0 = std::max( 0, iy0 );
		ix1 = std::min( static_cast<int>( data_.width ) - 1, ix1 );
		iy1 = std::min( static_cast<int>( data_.height ) - 1, iy1 );

		for ( int iy = iy0; iy <= iy1; ++iy ) {
			const float cy = data_.minY + ( static_cast<float>( iy ) + 0.5f ) * stepY;
			float *row = data_.roofZ.data() + static_cast<size_t>( iy ) * static_cast<size_t>( data_.width );
			for ( int ix = ix0; ix <= ix1; ++ix ) {
				const float cx = data_.minX + ( static_cast<float>( ix ) + 0.5f ) * stepX;
				const float w0 = ( ( x1 - cx ) * ( y2 - cy ) - ( x2 - cx ) * ( y1 - cy ) ) * invArea;
				const float w1 = ( ( x2 - cx ) * ( y0 - cy ) - ( x0 - cx ) * ( y2 - cy ) ) * invArea;
				const float w2 = 1.0f - w0 - w1;
				if ( w0 >= -1e-3f && w1 >= -1e-3f && w2 >= -1e-3f ) {
					const float z = w0 * z0 + w1 * z1 + w2 * z2;
					if ( z > row[ix] ) {
						row[ix] = z;
					}
				}
			}
		}
	}

	bool IsValid() const noexcept {
		return data_.width > 0 && data_.height > 0 &&
			   data_.roofZ.size() == static_cast<size_t>( data_.width ) * static_cast<size_t>( data_.height );
	}

	float SampleRoofZ( float x, float y ) const noexcept {
		if ( !IsValid() ) {
			return dfw::kRoofNoOccluderZ;
		}
		if ( x < data_.minX || x > data_.maxX || y < data_.minY || y > data_.maxY ) {
			return dfw::kRoofNoOccluderZ;
		}
		const float u = ( x - data_.minX ) * invSpanX_ * static_cast<float>( data_.width );
		const float v = ( y - data_.minY ) * invSpanY_ * static_cast<float>( data_.height );
		const uint32_t ix = static_cast<uint32_t>( std::clamp( static_cast<int>( std::floor( u ) ), 0, static_cast<int>( data_.width ) - 1 ) );
		const uint32_t iy = static_cast<uint32_t>( std::clamp( static_cast<int>( std::floor( v ) ), 0, static_cast<int>( data_.height ) - 1 ) );
		return data_.roofZ[static_cast<size_t>( iy ) * static_cast<size_t>( data_.width ) + ix];
	}

	bool IsUnderRoof( float x, float y, float z, float margin = 4.0f ) const noexcept {
		if ( !IsValid() ) {
			return false;
		}
		const float rz = SampleRoofZ( x, y );
		if ( rz <= dfw::kRoofNoOccluderZ * 0.5f ) {
			return false;
		}
		return z < ( rz - margin );
	}

	const dfw::RoofDepthData &Data() const noexcept { return data_; }

private:
	dfw::RoofDepthData data_{};
	float invSpanX_ = 0.0f;
	float invSpanY_ = 0.0f;
};

struct WeatherCloudConfig {
	uint32_t count = 4096;
	float boxHalf[3] = { 625.0f, 625.0f, 625.0f };
	float gravity = 2000.0f;
	float width = 1.2f;
	float height = 80.0f;
	float color[4] = { 0.5f, 0.5f, 0.5f, 0.5f };
	float fadeRate = 10.0f;
	float frictionInv = 0.7f;
	float massMin = 5.0f;
	float massMax = 10.0f;
	bool orientWithVelocity = true;
	bool additive = true;
	bool isRain = false;
	float softDist = 8.0f;
};

inline float NextDeterministic01( uint32_t &state ) noexcept {
	uint32_t x = state;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	state = x ? x : 0x9e3779b9u;
	return static_cast<float>( state & 0x00ffffffu ) * ( 1.0f / 16777216.0f );
}

inline float WrapCoord( float val, float minV, float maxV ) noexcept {
	const float span = maxV - minV;
	if ( !( span > 0.0f ) ) {
		return minV;
	}
	if ( val < minV ) {
		const float d = std::fmod( minV - val, span );
		return maxV - d;
	}
	if ( val > maxV ) {
		const float d = std::fmod( val - maxV, span );
		return minV + d;
	}
	return val;
}

// VOL-07: Cache-friendly SoA precipitation cloud (4k-8k particles) emitting
// FX-17 GpuFxInstance records for a single Vulkan instanced draw per cloud.
class WeatherCloudSim {
public:
	void Clear() noexcept {
		cfg_ = WeatherCloudConfig{};
		posX_.clear(); posY_.clear(); posZ_.clear();
		velX_.clear(); velY_.clear(); velZ_.clear();
		mass_.clear();
		alpha_.clear();
		seed_.clear();
		reactions_.clear();
		rippleCooldown_ = 0.0f;
		populated_ = false;
	}

	void Init( const WeatherCloudConfig &cfg, uint32_t rngSeed = 0x517cc1b7u ) {
		cfg_ = cfg;
		const uint32_t n = std::min<uint32_t>( cfg.count, df3::fx::kMaxFxGpuInstances );
		cfg_.count = n;
		posX_.assign( n, 0.0f );
		posY_.assign( n, 0.0f );
		posZ_.assign( n, 0.0f );
		velX_.assign( n, 0.0f );
		velY_.assign( n, 0.0f );
		velZ_.assign( n, 0.0f );
		mass_.resize( n );
		alpha_.assign( n, 0.0f );
		seed_.resize( n );
		reactions_.clear();
		reactions_.reserve( kMaxRainReactions );
		rippleCooldown_ = 0.0f;
		rng_ = rngSeed ? rngSeed : 0x517cc1b7u;
		populated_ = false;

		const float mLo = std::max( 0.1f, cfg_.massMin );
		const float mHi = std::max( mLo, cfg_.massMax );
		for ( uint32_t i = 0; i < n; ++i ) {
			mass_[i] = mLo + ( mHi - mLo ) * NextDeterministic01( rng_ );
			seed_[i] = NextDeterministic01( rng_ ) * 6.2831853f;
		}
	}

	uint32_t ParticleCount() const noexcept { return cfg_.count; }
	const WeatherCloudConfig &Config() const noexcept { return cfg_; }
	WeatherCloudConfig &MutableConfig() noexcept { return cfg_; }

	uint32_t StepAndBuildInstances(
		float dtSec,
		const float camPos[3],
		const float camFwd[3],
		const float globalWind[3],
		const LocalWindZone *localZones,
		uint32_t localZoneCount,
		const RoofDepthSampler &roof,
		float rotationRad,
		bool frozen,
		std::vector<df3::fx::GpuFxInstance> &outInstances,
		const RainEnvInput *rainEnv = nullptr )
	{
		outInstances.clear();
		const uint32_t n = cfg_.count;
		if ( n == 0 ) {
			return 0;
		}

		const float minX = camPos[0] - cfg_.boxHalf[0];
		const float maxX = camPos[0] + cfg_.boxHalf[0];
		const float minY = camPos[1] - cfg_.boxHalf[1];
		const float maxY = camPos[1] + cfg_.boxHalf[1];
		const float minZ = camPos[2] - cfg_.boxHalf[2];
		const float maxZ = camPos[2] + cfg_.boxHalf[2];

		if ( !populated_ ) {
			const float spanX = maxX - minX;
			const float spanY = maxY - minY;
			const float spanZ = maxZ - minZ;
			for ( uint32_t i = 0; i < n; ++i ) {
				posX_[i] = minX + spanX * NextDeterministic01( rng_ );
				posY_[i] = minY + spanY * NextDeterministic01( rng_ );
				posZ_[i] = minZ + spanZ * NextDeterministic01( rng_ );
				velX_[i] = 0.0f;
				velY_[i] = 0.0f;
				velZ_[i] = -cfg_.gravity / mass_[i];
				alpha_[i] = cfg_.color[3];
			}
			populated_ = true;
		}

		const float fadeStep = std::max( 0.01f, cfg_.fadeRate * dtSec );
		const float targetAlpha = cfg_.color[3];
		const float fric = cfg_.frictionInv;
		const bool hasLocalWind = ( localZones != nullptr && localZoneCount > 0 );
		const bool hasRoof = roof.IsValid();
		const bool isRainMode = cfg_.isRain && cfg_.orientWithVelocity;

		const RainSurfaceGrid *surfaces = ( isRainMode && rainEnv && rainEnv->surfaces && rainEnv->surfaces->valid )
			? rainEnv->surfaces : nullptr;
		const RainSaberSegment *sabers = ( isRainMode && rainEnv && rainEnv->sabers && rainEnv->saberCount > 0 )
			? rainEnv->sabers : nullptr;
		const uint32_t saberCount = sabers ? rainEnv->saberCount : 0u;
		const RainLight *lights = ( isRainMode && rainEnv && rainEnv->lights && rainEnv->lightCount > 0 )
			? rainEnv->lights : nullptr;
		const uint32_t lightCount = lights ? rainEnv->lightCount : 0u;

		float ambR = 1.0f, ambG = 1.0f, ambB = 1.0f;
		if ( isRainMode && rainEnv ) {
			ambR = rainEnv->ambientTint[0];
			ambG = rainEnv->ambientTint[1];
			ambB = rainEnv->ambientTint[2];
		}

		// Natural subtle wind lean & gusting for rain when the map defines no wind zone.
		float extraWindX = 0.0f;
		float extraWindY = 0.0f;
		if ( isRainMode ) {
			const float gwXY = std::sqrt( globalWind[0] * globalWind[0] + globalWind[1] * globalWind[1] );
			if ( gwXY < 50.0f ) {
				const float t = rainEnv ? rainEnv->timeSec : 0.0f;
				extraWindX = 180.0f + 70.0f * std::sin( t * 0.43f );
				extraWindY = 95.0f + 50.0f * std::cos( t * 0.31f );
			}
		}

		if ( !frozen && rippleCooldown_ > 0.0f ) {
			rippleCooldown_ = std::max( 0.0f, rippleCooldown_ - dtSec );
		}

		auto evalDropLight = [&]( float px, float py, float pz, float &rOut, float &gOut, float &bOut ) noexcept {
			float lr = cfg_.color[0] * ambR;
			float lg = cfg_.color[1] * ambG;
			float lb = cfg_.color[2] * ambB;
			for ( uint32_t li = 0; li < lightCount; ++li ) {
				const RainLight &dl = lights[li];
				if ( dl.radius <= 1.0f ) {
					continue;
				}
				const float ldx = px - dl.pos[0];
				const float ldy = py - dl.pos[1];
				const float ldz = pz - dl.pos[2];
				const float dSq = ldx * ldx + ldy * ldy + ldz * ldz;
				const float rSq = dl.radius * dl.radius;
				if ( dSq < rSq ) {
					const float att = 1.0f - std::sqrt( dSq ) / dl.radius;
					const float w = att * att * 1.25f;
					lr += dl.color[0] * w;
					lg += dl.color[1] * w;
					lb += dl.color[2] * w;
				}
			}
			rOut = std::min( lr, 2.2f );
			gOut = std::min( lg, 2.2f );
			bOut = std::min( lb, 2.2f );
		};

		auto pushReaction = [&]( const RainReaction &rc ) {
			if ( reactions_.size() < kMaxRainReactions ) {
				reactions_.push_back( rc );
			} else {
				const size_t slot = static_cast<size_t>( NextDeterministic01( rng_ ) * static_cast<float>( kMaxRainReactions ) ) % kMaxRainReactions;
				if ( reactions_[slot].age > reactions_[slot].life * 0.45f ) {
					reactions_[slot] = rc;
				}
			}
		};

		const float invBoxXY = 1.0f / std::max( 1.0f, std::min( cfg_.boxHalf[0], cfg_.boxHalf[1] ) );
		outInstances.reserve( n / 2u + 64u );

		for ( uint32_t i = 0; i < n; ++i ) {
			const float prevX = posX_[i];
			const float prevY = posY_[i];
			const float prevZ = posZ_[i];
			float px = prevX;
			float py = prevY;
			float pz = prevZ;
			float vx = velX_[i];
			float vy = velY_[i];
			float vz = velZ_[i];
			bool wrappedZ = false;

			if ( !frozen ) {
				float wind[3] = { globalWind[0] + extraWindX, globalWind[1] + extraWindY, globalWind[2] };
				if ( hasLocalWind ) {
					const float p3[3] = { px, py, pz };
					EvalWindAt( p3, globalWind, localZones, localZoneCount, wind );
					wind[0] += extraWindX;
					wind[1] += extraWindY;
				}
				const float invMass = 1.0f / mass_[i];
				vx = ( vx + wind[0] * invMass ) * fric;
				vy = ( vy + wind[1] * invMass ) * fric;
				vz = ( vz + ( wind[2] - cfg_.gravity ) * invMass ) * fric;

				const float rawZ = pz + vz * dtSec;
				wrappedZ = ( rawZ < minZ || rawZ > maxZ );
				px = WrapCoord( px + vx * dtSec, minX, maxX );
				py = WrapCoord( py + vy * dtSec, minY, maxY );
				pz = WrapCoord( rawZ, minZ, maxZ );

				posX_[i] = px; posY_[i] = py; posZ_[i] = pz;
				velX_[i] = vx; velY_[i] = vy; velZ_[i] = vz;
			}

			// Strict VOL-08 roof culling: 0 particles emitted under any roof.
			if ( hasRoof && roof.IsUnderRoof( px, py, pz ) ) {
				alpha_[i] = 0.0f;
				continue;
			}

			// ENG-31: Raindrop vs ignited lightsaber blade -> vaporize into steam + sizzle spark.
			if ( !frozen && sabers && !wrappedZ && pz < prevZ ) {
				const float stepP0[3] = { prevX, prevY, prevZ };
				const float stepP1[3] = { px, py, pz };
				bool hitBlade = false;
				for ( uint32_t si = 0; si < saberCount; ++si ) {
					float hitPos[3] = {};
					if ( TestRainSaberHit( stepP0, stepP1, sabers[si], hitPos ) ) {
						const RainSaberSegment &sb = sabers[si];
						// Rising warm-tinted micro-steam puff.
						RainReaction steam{};
						steam.kind = RainReaction::Kind::SaberSteam;
						steam.pos[0] = hitPos[0];
						steam.pos[1] = hitPos[1];
						steam.pos[2] = hitPos[2];
						steam.vel[0] = ( NextDeterministic01( rng_ ) - 0.5f ) * 16.0f;
						steam.vel[1] = ( NextDeterministic01( rng_ ) - 0.5f ) * 16.0f;
						steam.vel[2] = 22.0f + NextDeterministic01( rng_ ) * 22.0f;
						steam.color[0] = 0.62f + 0.38f * sb.color[0];
						steam.color[1] = 0.62f + 0.38f * sb.color[1];
						steam.color[2] = 0.62f + 0.38f * sb.color[2];
						steam.life = 0.26f + NextDeterministic01( rng_ ) * 0.20f;
						steam.startRadius = 1.6f;
						steam.endRadius = 6.8f;
						steam.rot = NextDeterministic01( rng_ ) * 6.2831853f;
						pushReaction( steam );

						// Crisp sizzle spark flicking off the plasma blade.
						RainReaction spark{};
						spark.kind = RainReaction::Kind::SaberSpark;
						spark.pos[0] = hitPos[0];
						spark.pos[1] = hitPos[1];
						spark.pos[2] = hitPos[2];
						spark.vel[0] = ( NextDeterministic01( rng_ ) - 0.5f ) * 75.0f;
						spark.vel[1] = ( NextDeterministic01( rng_ ) - 0.5f ) * 75.0f;
						spark.vel[2] = 28.0f + NextDeterministic01( rng_ ) * 55.0f;
						spark.color[0] = 0.85f + 1.05f * sb.color[0];
						spark.color[1] = 0.85f + 1.05f * sb.color[1];
						spark.color[2] = 0.85f + 1.05f * sb.color[2];
						spark.life = 0.09f + NextDeterministic01( rng_ ) * 0.08f;
						spark.startRadius = 1.15f;
						spark.endRadius = 0.35f;
						spark.rot = NextDeterministic01( rng_ ) * 6.2831853f;
						pushReaction( spark );

						// Respawn vaporized raindrop at top of volume.
						posZ_[i] = maxZ;
						alpha_[i] = 0.0f;
						hitBlade = true;
						break;
					}
				}
				if ( hitBlade ) {
					continue;
				}
			}

			// ENG-31: Raindrop vs ground / water surface -> splash + concentric water ripples.
			if ( surfaces ) {
				float surfZ = -1e9f;
				SurfaceKind surfKind = SurfaceKind::None;
				if ( surfaces->Sample( px, py, surfZ, surfKind ) ) {
					if ( !frozen && !wrappedZ && prevZ >= surfZ - 2.0f && pz <= surfZ ) {
						const float dxS = px - camPos[0];
						const float dyS = py - camPos[1];
						const float dzS = surfZ - camPos[2];
						const float distSqS = dxS * dxS + dyS * dyS + dzS * dzS;
						if ( distSqS < ( 440.0f * 440.0f ) &&
							 ( dxS * camFwd[0] + dyS * camFwd[1] + dzS * camFwd[2] ) > -32.0f ) {
							float sr, sg, sb;
							evalDropLight( px, py, surfZ + 1.5f, sr, sg, sb );
							RainReaction sp{};
							sp.kind = ( surfKind == SurfaceKind::Water )
								? RainReaction::Kind::WaterSplash
								: RainReaction::Kind::GroundSplash;
							sp.pos[0] = px;
							sp.pos[1] = py;
							sp.pos[2] = surfZ + 0.85f;
							sp.color[0] = std::min( sr * 1.15f + 0.10f, 1.5f );
							sp.color[1] = std::min( sg * 1.15f + 0.12f, 1.5f );
							sp.color[2] = std::min( sb * 1.15f + 0.15f, 1.5f );
							sp.life = ( surfKind == SurfaceKind::Water )
								? ( 0.24f + NextDeterministic01( rng_ ) * 0.14f )
								: ( 0.15f + NextDeterministic01( rng_ ) * 0.09f );
							sp.startRadius = ( surfKind == SurfaceKind::Water ) ? 1.8f : 1.3f;
							sp.endRadius   = ( surfKind == SurfaceKind::Water ) ? 10.5f : 5.8f;
							sp.rot = NextDeterministic01( rng_ ) * 6.2831853f;
							pushReaction( sp );

							if ( surfKind == SurfaceKind::Water &&
								 rippleCooldown_ <= 0.0f &&
								 rainEnv && rainEnv->outWaterRipples ) {
								rainEnv->outWaterRipples->push_back( { px, py, surfZ } );
								rippleCooldown_ = 0.065f;
							}
						}
						posZ_[i] = maxZ;
						alpha_[i] = 0.0f;
						continue;
					}
					if ( pz < surfZ - 1.5f ) {
						continue;
					}
				}
			}

			// Frustum front-hemisphere cull.
			const float dx = px - camPos[0];
			const float dy = py - camPos[1];
			const float dz = pz - camPos[2];
			if ( dx * camFwd[0] + dy * camFwd[1] + dz * camFwd[2] <= 0.0f ) {
				continue;
			}

			// Smooth fade-in once outside and in front of camera.
			float a = alpha_[i];
			if ( !frozen && a < targetAlpha ) {
				a = std::min( targetAlpha, a + fadeStep );
				alpha_[i] = a;
			}
			if ( a <= 0.002f ) {
				continue;
			}

			if ( isRainMode ) {
				const float dist = std::sqrt( dx * dx + dy * dy + dz * dz );
				const float nearFade = EvalRainNearFade( dist );
				if ( nearFade <= 0.001f ) {
					continue;
				}
				const float horizDist = std::sqrt( dx * dx + dy * dy );
				const float edgeT = std::clamp( ( 1.0f - horizDist * invBoxXY ) * 3.5f, 0.0f, 1.0f );
				a *= nearFade * edgeT;
				if ( a <= 0.002f ) {
					continue;
				}
			}

			df3::fx::GpuFxInstance inst{};
			if ( cfg_.orientWithVelocity ) {
				// Velocity streak (Mode 3) for crisp rain/acidrain streaks.
				float dirX = vx;
				float dirY = vy;
				float dirZ = vz;
				const float spd = std::sqrt( dirX * dirX + dirY * dirY + dirZ * dirZ );
				if ( spd > 1e-3f ) {
					const float inv = 1.0f / spd;
					dirX *= inv; dirY *= inv; dirZ *= inv;
				} else {
					dirX = 0.0f; dirY = 0.0f; dirZ = -1.0f;
				}
				const float varScale = isRainMode ? ( 0.78f + 0.44f * ( seed_[i] * ( 1.0f / 6.2831853f ) ) ) : 1.0f;
				const float dropLen = cfg_.height * varScale;
				const float dropW = cfg_.width * ( isRainMode ? ( 0.85f + 0.30f * ( seed_[i] * ( 1.0f / 6.2831853f ) ) ) : 1.0f );
				const float tailX = px - dirX * dropLen;
				const float tailY = py - dirY * dropLen;
				const float tailZ = pz - dirZ * dropLen;
				if ( hasRoof && roof.IsUnderRoof( tailX, tailY, tailZ ) ) {
					continue;
				}
				inst.posRadius[0] = px;
				inst.posRadius[1] = py;
				inst.posRadius[2] = pz;
				inst.posRadius[3] = dropW;
				inst.axisOrEnd[0] = tailX;
				inst.axisOrEnd[1] = tailY;
				inst.axisOrEnd[2] = tailZ;
				inst.axisOrEnd[3] = dropW * ( isRainMode ? 0.65f : 1.0f );
				const uint32_t modeBits = static_cast<uint32_t>( df3::fx::FxMode::VelocityStreak )
					| ( isRainMode ? kFxFlagProceduralWeather : 0u );
				inst.fxParams[0] = static_cast<float>( modeBits );
			} else {
				// Camera-facing billboard (Mode 0) for snow, sand, fog, spacedust.
				inst.posRadius[0] = px;
				inst.posRadius[1] = py;
				inst.posRadius[2] = pz;
				inst.posRadius[3] = std::max( cfg_.width, cfg_.height );
				inst.axisOrEnd[3] = rotationRad + seed_[i];
				inst.fxParams[0] = static_cast<float>( df3::fx::FxMode::Billboard );
			}

			float cr = cfg_.color[0];
			float cg = cfg_.color[1];
			float cb = cfg_.color[2];
			if ( isRainMode ) {
				evalDropLight( px, py, pz, cr, cg, cb );
			}

			if ( cfg_.additive ) {
				inst.color[0] = cr * a;
				inst.color[1] = cg * a;
				inst.color[2] = cb * a;
				inst.color[3] = a;
			} else {
				inst.color[0] = cr;
				inst.color[1] = cg;
				inst.color[2] = cb;
				inst.color[3] = a;
			}
			inst.fxParams[1] = cfg_.softDist;
			inst.fxParams[2] = 1.0f;
			inst.fxParams[3] = seed_[i];

			outInstances.push_back( inst );
		}

		// Step and emit rain reactions (ground/water splashes, saber steam & sizzle sparks).
		if ( isRainMode && rainEnv && !reactions_.empty() ) {
			size_t idx = 0;
			while ( idx < reactions_.size() ) {
				RainReaction &rc = reactions_[idx];
				if ( !frozen ) {
					rc.age += dtSec;
					if ( rc.age >= rc.life ) {
						reactions_[idx] = reactions_.back();
						reactions_.pop_back();
						continue;
					}
					rc.pos[0] += rc.vel[0] * dtSec;
					rc.pos[1] += rc.vel[1] * dtSec;
					rc.pos[2] += rc.vel[2] * dtSec;
					if ( rc.kind == RainReaction::Kind::SaberSpark ) {
						rc.vel[2] -= 160.0f * dtSec;
					} else if ( rc.kind == RainReaction::Kind::SaberSteam ) {
						rc.vel[0] *= 0.94f;
						rc.vel[1] *= 0.94f;
					}
				}

				const float lifeT = std::clamp( rc.age / std::max( 0.001f, rc.life ), 0.0f, 1.0f );
				const float rad = rc.startRadius + ( rc.endRadius - rc.startRadius ) * lifeT;
				df3::fx::GpuFxInstance inst{};
				inst.posRadius[0] = rc.pos[0];
				inst.posRadius[1] = rc.pos[1];
				inst.posRadius[2] = rc.pos[2];
				inst.posRadius[3] = rad;
				inst.fxParams[1] = 2.0f;
				inst.fxParams[2] = 1.0f;
				inst.fxParams[3] = rc.rot;

				if ( rc.kind == RainReaction::Kind::GroundSplash || rc.kind == RainReaction::Kind::WaterSplash ) {
					if ( rainEnv->outAlphaReactions ) {
						inst.axisOrEnd[0] = 0.0f;
						inst.axisOrEnd[1] = 0.0f;
						inst.axisOrEnd[2] = 1.0f;
						inst.axisOrEnd[3] = rc.rot;
						inst.color[0] = rc.color[0];
						inst.color[1] = rc.color[1];
						inst.color[2] = rc.color[2];
						inst.color[3] = ( rc.kind == RainReaction::Kind::WaterSplash ) ? 0.52f : 0.42f;
						inst.fxParams[0] = static_cast<float>( static_cast<uint32_t>( df3::fx::FxMode::OrientedQuad ) | kFxFlagProceduralWeather );
						inst.fireParams[2] = lifeT;
						inst.fireParams[3] = ( rc.kind == RainReaction::Kind::WaterSplash ) ? 1.0f : 0.0f;
						rainEnv->outAlphaReactions->push_back( inst );
					}
				} else if ( rc.kind == RainReaction::Kind::SaberSteam ) {
					if ( rainEnv->outAlphaReactions ) {
						const float fadeIn = std::min( 1.0f, lifeT * 5.0f );
						const float fadeOut = 1.0f - lifeT;
						inst.axisOrEnd[3] = rc.rot + lifeT * 0.8f;
						inst.color[0] = rc.color[0];
						inst.color[1] = rc.color[1];
						inst.color[2] = rc.color[2];
						inst.color[3] = 0.34f * fadeIn * fadeOut;
						inst.fxParams[0] = static_cast<float>( static_cast<uint32_t>( df3::fx::FxMode::Billboard ) | kFxFlagProceduralWeather );
						inst.fireParams[1] = lifeT;
						inst.fireParams[2] = 1.0f; // >= 0.5 => steam puff
						rainEnv->outAlphaReactions->push_back( inst );
					}
				} else {
					// SaberSpark (additive HDR)
					if ( rainEnv->outAddReactions ) {
						const float fade = 1.0f - lifeT;
						inst.axisOrEnd[3] = rc.rot;
						inst.color[0] = rc.color[0] * fade;
						inst.color[1] = rc.color[1] * fade;
						inst.color[2] = rc.color[2] * fade;
						inst.color[3] = fade;
						inst.fxParams[0] = static_cast<float>( static_cast<uint32_t>( df3::fx::FxMode::Billboard ) | kFxFlagProceduralWeather );
						inst.fireParams[2] = 0.0f; // < 0.5 => sizzle spark
						rainEnv->outAddReactions->push_back( inst );
					}
				}
				++idx;
			}
		}

		return static_cast<uint32_t>( outInstances.size() );
	}

private:
	static constexpr size_t kMaxRainReactions = 224;
	struct RainReaction {
		enum class Kind : uint8_t { GroundSplash, WaterSplash, SaberSteam, SaberSpark };
		Kind kind = Kind::GroundSplash;
		float pos[3] = { 0.0f, 0.0f, 0.0f };
		float vel[3] = { 0.0f, 0.0f, 0.0f };
		float color[3] = { 1.0f, 1.0f, 1.0f };
		float age = 0.0f;
		float life = 0.25f;
		float startRadius = 1.5f;
		float endRadius = 6.0f;
		float rot = 0.0f;
	};

	WeatherCloudConfig cfg_{};
	std::vector<float> posX_, posY_, posZ_;
	std::vector<float> velX_, velY_, velZ_;
	std::vector<float> mass_;
	std::vector<float> alpha_;
	std::vector<float> seed_;
	std::vector<RainReaction> reactions_;
	float rippleCooldown_ = 0.0f;
	uint32_t rng_ = 0x517cc1b7u;
	bool populated_ = false;
};

} // namespace df3::weather

#endif // DF3_RENDER_VULKAN_TR_WEATHER_ROOF_H
