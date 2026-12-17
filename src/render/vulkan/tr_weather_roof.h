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
#include <cmath>
#include <cstdint>
#include <vector>

namespace df3::weather {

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
		std::vector<df3::fx::GpuFxInstance> &outInstances )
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

		outInstances.reserve( n / 2u + 64u );

		for ( uint32_t i = 0; i < n; ++i ) {
			float px = posX_[i];
			float py = posY_[i];
			float pz = posZ_[i];
			float vx = velX_[i];
			float vy = velY_[i];
			float vz = velZ_[i];

			if ( !frozen ) {
				float wind[3] = { globalWind[0], globalWind[1], globalWind[2] };
				if ( hasLocalWind ) {
					const float p3[3] = { px, py, pz };
					EvalWindAt( p3, globalWind, localZones, localZoneCount, wind );
				}
				const float invMass = 1.0f / mass_[i];
				vx = ( vx + wind[0] * invMass ) * fric;
				vy = ( vy + wind[1] * invMass ) * fric;
				vz = ( vz + ( wind[2] - cfg_.gravity ) * invMass ) * fric;

				px = WrapCoord( px + vx * dtSec, minX, maxX );
				py = WrapCoord( py + vy * dtSec, minY, maxY );
				pz = WrapCoord( pz + vz * dtSec, minZ, maxZ );

				posX_[i] = px; posY_[i] = py; posZ_[i] = pz;
				velX_[i] = vx; velY_[i] = vy; velZ_[i] = vz;
			}

			// Strict VOL-08 roof culling: 0 particles emitted under any roof.
			if ( hasRoof && roof.IsUnderRoof( px, py, pz ) ) {
				alpha_[i] = 0.0f;
				continue;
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
				const float tailX = px - dirX * cfg_.height;
				const float tailY = py - dirY * cfg_.height;
				const float tailZ = pz - dirZ * cfg_.height;
				if ( hasRoof && roof.IsUnderRoof( tailX, tailY, tailZ ) ) {
					continue;
				}
				inst.posRadius[0] = px;
				inst.posRadius[1] = py;
				inst.posRadius[2] = pz;
				inst.posRadius[3] = cfg_.width;
				inst.axisOrEnd[0] = tailX;
				inst.axisOrEnd[1] = tailY;
				inst.axisOrEnd[2] = tailZ;
				inst.axisOrEnd[3] = cfg_.width;
				inst.fxParams[0] = static_cast<float>( df3::fx::FxMode::VelocityStreak );
			} else {
				// Camera-facing billboard (Mode 0) for snow, sand, fog, spacedust.
				inst.posRadius[0] = px;
				inst.posRadius[1] = py;
				inst.posRadius[2] = pz;
				inst.posRadius[3] = std::max( cfg_.width, cfg_.height );
				inst.axisOrEnd[3] = rotationRad + seed_[i];
				inst.fxParams[0] = static_cast<float>( df3::fx::FxMode::Billboard );
			}

			if ( cfg_.additive ) {
				inst.color[0] = cfg_.color[0] * a;
				inst.color[1] = cfg_.color[1] * a;
				inst.color[2] = cfg_.color[2] * a;
				inst.color[3] = a;
			} else {
				inst.color[0] = cfg_.color[0];
				inst.color[1] = cfg_.color[1];
				inst.color[2] = cfg_.color[2];
				inst.color[3] = a;
			}
			inst.fxParams[1] = cfg_.softDist;
			inst.fxParams[2] = 1.0f;
			inst.fxParams[3] = seed_[i];

			outInstances.push_back( inst );
		}

		return static_cast<uint32_t>( outInstances.size() );
	}

private:
	WeatherCloudConfig cfg_{};
	std::vector<float> posX_, posY_, posZ_;
	std::vector<float> velX_, velY_, velZ_;
	std::vector<float> mass_;
	std::vector<float> alpha_;
	std::vector<float> seed_;
	uint32_t rng_ = 0x517cc1b7u;
	bool populated_ = false;
};

} // namespace df3::weather

#endif // DF3_RENDER_VULKAN_TR_WEATHER_ROOF_H
