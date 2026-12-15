/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// IBL-02: Offline HDR local IBL cubemap baker (prefiltered GGX specular + irradiance)
// written directly to standalone KTX2 RGBA16F cubemaps alongside <map>.dfl.

#include "tools/bake/bake_core.h"
#include "tools/bake/bake_bvh.h"
#include "src/asset/dfl.h"
#include "src/asset/ktx2.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <thread>
#include <vector>

namespace df3::bake {
namespace {

constexpr float kPi    = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kInvPi = 1.0f / kPi;

struct Vec3 {
	float x = 0.0f, y = 0.0f, z = 0.0f;
	Vec3 operator+( const Vec3 &o ) const { return { x + o.x, y + o.y, z + o.z }; }
	Vec3 operator-( const Vec3 &o ) const { return { x - o.x, y - o.y, z - o.z }; }
	Vec3 operator*( float s ) const { return { x * s, y * s, z * s }; }
	Vec3 operator*( const Vec3 &o ) const { return { x * o.x, y * o.y, z * o.z }; }
};

inline float Dot( const Vec3 &a, const Vec3 &b ) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross( const Vec3 &a, const Vec3 &b )
{
	return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
inline Vec3 Normalize( const Vec3 &v )
{
	const float l2 = Dot( v, v );
	if ( l2 <= 1e-12f )
		return { 0.0f, 0.0f, 1.0f };
	const float inv = 1.0f / std::sqrt( l2 );
	return { v.x * inv, v.y * inv, v.z * inv };
}

inline void BuildOnb( const Vec3 &n, Vec3 &t, Vec3 &b )
{
	const Vec3 up = ( std::fabs( n.z ) < 0.999f ) ? Vec3{ 0.0f, 0.0f, 1.0f } : Vec3{ 1.0f, 0.0f, 0.0f };
	t = Normalize( Cross( up, n ) );
	b = Cross( n, t );
}

inline float RadicalInverseVdC( uint32_t bits )
{
	bits = ( bits << 16u ) | ( bits >> 16u );
	bits = ( ( bits & 0x55555555u ) << 1u ) | ( ( bits & 0xAAAAAAAAu ) >> 1u );
	bits = ( ( bits & 0x33333333u ) << 2u ) | ( ( bits & 0xCCCCCCCCu ) >> 2u );
	bits = ( ( bits & 0x0F0F0F0Fu ) << 4u ) | ( ( bits & 0xF0F0F0F0u ) >> 4u );
	bits = ( ( bits & 0x00FF00FFu ) << 8u ) | ( ( bits & 0xFF00FF00u ) >> 8u );
	return static_cast<float>( bits ) * 2.3283064365386963e-10f;
}

// Convert Vulkan cubemap face + (u, v) in [-1, 1] to DF3 world direction matching
// pbr.glsl (c = (wx, -wy, wz)) and tr_bsp.cpp::R_RenderCubemapSide.
inline Vec3 CubeFaceToWorldDir( uint32_t face, float u, float v )
{
	Vec3 c{};
	switch ( face )
	{
		case 0: c = {  1.0f, -v, -u }; break; // +X
		case 1: c = { -1.0f, -v,  u }; break; // -X
		case 2: c = {  u,  1.0f,  v }; break; // +Y
		case 3: c = {  u, -1.0f, -v }; break; // -Y
		case 4: c = {  u, -v,  1.0f }; break; // +Z
		default: c = { -u, -v, -1.0f }; break; // -Z
	}
	return Normalize( { c.x, -c.y, c.z } );
}

inline Vec3 SampleEnvCube( const std::vector<Vec3> &faces, uint32_t size, const Vec3 &worldDir )
{
	const Vec3 c{ worldDir.x, -worldDir.y, worldDir.z };
	const float ax = std::fabs( c.x );
	const float ay = std::fabs( c.y );
	const float az = std::fabs( c.z );

	uint32_t face = 0;
	float sc = 0.0f, tc = 0.0f, ma = 1.0f;
	if ( ax >= ay && ax >= az )
	{
		ma = ax;
		if ( c.x >= 0.0f ) { face = 0; sc = -c.z; tc = -c.y; }
		else               { face = 1; sc =  c.z; tc = -c.y; }
	}
	else if ( ay >= ax && ay >= az )
	{
		ma = ay;
		if ( c.y >= 0.0f ) { face = 2; sc =  c.x; tc =  c.z; }
		else               { face = 3; sc =  c.x; tc = -c.z; }
	}
	else
	{
		ma = az;
		if ( c.z >= 0.0f ) { face = 4; sc =  c.x; tc = -c.y; }
		else               { face = 5; sc = -c.x; tc = -c.y; }
	}

	const float invMa = ( ma > 1e-8f ) ? ( 1.0f / ma ) : 1.0f;
	const float u = 0.5f * ( sc * invMa + 1.0f );
	const float v = 0.5f * ( tc * invMa + 1.0f );

	const float fx = std::clamp( u * static_cast<float>( size ) - 0.5f, 0.0f, static_cast<float>( size - 1u ) );
	const float fy = std::clamp( v * static_cast<float>( size ) - 0.5f, 0.0f, static_cast<float>( size - 1u ) );
	const uint32_t x0 = static_cast<uint32_t>( fx );
	const uint32_t y0 = static_cast<uint32_t>( fy );
	const uint32_t x1 = std::min( x0 + 1u, size - 1u );
	const uint32_t y1 = std::min( y0 + 1u, size - 1u );
	const float tx = fx - static_cast<float>( x0 );
	const float ty = fy - static_cast<float>( y0 );

	const size_t base = static_cast<size_t>( face ) * size * size;
	const Vec3 &p00 = faces[base + static_cast<size_t>( y0 ) * size + x0];
	const Vec3 &p10 = faces[base + static_cast<size_t>( y0 ) * size + x1];
	const Vec3 &p01 = faces[base + static_cast<size_t>( y1 ) * size + x0];
	const Vec3 &p11 = faces[base + static_cast<size_t>( y1 ) * size + x1];

	const Vec3 top = p00 * ( 1.0f - tx ) + p10 * tx;
	const Vec3 bot = p01 * ( 1.0f - tx ) + p11 * tx;
	return top * ( 1.0f - ty ) + bot * ty;
}

inline Vec3 ReadLightmapTexel( const dfl::LightmapPage &page, uint32_t x, uint32_t y )
{
	x = std::min( x, page.width - 1u );
	y = std::min( y, page.height - 1u );
	const size_t idx = ( static_cast<size_t>( y ) * page.width + x ) * 8u;
	if ( idx + 6u > page.pixels.size() )
		return {};
	auto rd16 = [&]( size_t off ) -> float {
		uint16_t h = static_cast<uint16_t>( page.pixels[off] ) |
					 ( static_cast<uint16_t>( page.pixels[off + 1u] ) << 8u );
		return dfl::HalfToFloat( h );
	};
	return { rd16( idx + 0u ), rd16( idx + 2u ), rd16( idx + 4u ) };
}

inline Vec3 SampleLightmapBilinear( const dfl::LightmapPage &page, float u, float v )
{
	if ( page.width == 0 || page.height == 0 || page.pixels.empty() )
		return {};
	u = std::clamp( u, 0.0f, 1.0f );
	v = std::clamp( v, 0.0f, 1.0f );
	const float fx = std::clamp( u * static_cast<float>( page.width ) - 0.5f, 0.0f, static_cast<float>( page.width - 1u ) );
	const float fy = std::clamp( v * static_cast<float>( page.height ) - 0.5f, 0.0f, static_cast<float>( page.height - 1u ) );
	const uint32_t x0 = static_cast<uint32_t>( fx );
	const uint32_t y0 = static_cast<uint32_t>( fy );
	const uint32_t x1 = std::min( x0 + 1u, page.width - 1u );
	const uint32_t y1 = std::min( y0 + 1u, page.height - 1u );
	const float tx = fx - static_cast<float>( x0 );
	const float ty = fy - static_cast<float>( y0 );
	const Vec3 top = ReadLightmapTexel( page, x0, y0 ) * ( 1.0f - tx ) + ReadLightmapTexel( page, x1, y0 ) * tx;
	const Vec3 bot = ReadLightmapTexel( page, x0, y1 ) * ( 1.0f - tx ) + ReadLightmapTexel( page, x1, y1 ) * tx;
	return top * ( 1.0f - ty ) + bot * ty;
}

inline Vec3 EvalEnvSky( const BakeScene &scene, const Vec3 &dir )
{
	Vec3 col{};
	if ( scene.sky.enabled )
	{
		const float elev = std::clamp( dir.z, 0.0f, 1.0f );
		const float t = std::pow( elev, 0.6f );
		const Vec3 hz{ scene.sky.horizonLinear[0], scene.sky.horizonLinear[1], scene.sky.horizonLinear[2] };
		const Vec3 zn{ scene.sky.zenithLinear[0], scene.sky.zenithLinear[1], scene.sky.zenithLinear[2] };
		col = ( hz * ( 1.0f - t ) + zn * t ) * scene.sky.intensity;
		if ( dir.z < 0.0f )
		{
			const float down = std::clamp( -dir.z * 2.0f, 0.0f, 1.0f );
			col = col * ( 1.0f - 0.55f * down );
		}
	}
	if ( scene.sun.enabled )
	{
		const Vec3 sunDir = Normalize( { scene.sun.dirToSun[0], scene.sun.dirToSun[1], scene.sun.dirToSun[2] } );
		const float cosA = std::max( 0.0f, Dot( dir, sunDir ) );
		const float disc = std::pow( cosA, 180.0f ) * 3.5f + std::pow( cosA, 18.0f ) * 0.35f;
		const Vec3 sc{ scene.sun.colorLinear[0], scene.sun.colorLinear[1], scene.sun.colorLinear[2] };
		col = col + sc * ( scene.sun.intensity * disc );
	}
	// Gentle firefly clamp to keep GGX specular reflections clean
	col.x = std::clamp( col.x, 0.0f, 12.0f );
	col.y = std::clamp( col.y, 0.0f, 12.0f );
	col.z = std::clamp( col.z, 0.0f, 12.0f );
	return col;
}

inline void PackHalf4( const Vec3 &rgb, uint8_t dst[8] )
{
	const uint16_t h[4] = {
		dfl::FloatToHalf( std::max( 0.0f, rgb.x ) ),
		dfl::FloatToHalf( std::max( 0.0f, rgb.y ) ),
		dfl::FloatToHalf( std::max( 0.0f, rgb.z ) ),
		dfl::FloatToHalf( 1.0f ),
	};
	std::memcpy( dst, h, 8u );
}

template <typename Fn>
void ParallelForIbl( size_t count, int requestedThreads, Fn &&fn )
{
	if ( count == 0 )
		return;
	int nThreads = requestedThreads > 0 ? requestedThreads : static_cast<int>( std::thread::hardware_concurrency() );
	if ( nThreads < 1 ) nThreads = 1;
	if ( static_cast<size_t>( nThreads ) > count ) nThreads = static_cast<int>( count );
	if ( nThreads == 1 )
	{
		for ( size_t i = 0; i < count; ++i )
			fn( i );
		return;
	}
	std::atomic<size_t> next{ 0 };
	std::vector<std::thread> workers;
	workers.reserve( static_cast<size_t>( nThreads ) );
	for ( int t = 0; t < nThreads; ++t )
	{
		workers.emplace_back( [&]() {
			for ( ;; )
			{
				const size_t i = next.fetch_add( 1, std::memory_order_relaxed );
				if ( i >= count )
					break;
				fn( i );
			}
		} );
	}
	for ( auto &w : workers )
		w.join();
}

} // namespace

bool BakeIblProbe( const BakeScene &scene,
				   const dfl::LightFile &light,
				   const float origin[3],
				   const IblBakeOptions &opts,
				   df3::ktx2::Image &outPrefiltered,
				   df3::ktx2::Image &outIrradiance,
				   std::string &outError )
{
	outPrefiltered = df3::ktx2::Image{};
	outIrradiance  = df3::ktx2::Image{};
	outError.clear();

	const uint32_t envSize = std::clamp( opts.prefilterSize, 16u, 256u );
	const uint32_t irrSize = std::clamp( opts.irradianceSize, 8u, 64u );

	BakeBvh bvh;
	bvh.Build( scene );

	// 1. Capture 6-face HDR environment radiance at `origin`.
	std::vector<Vec3> env( static_cast<size_t>( 6u ) * envSize * envSize );
	const size_t totalEnvPixels = env.size();
	ParallelForIbl( totalEnvPixels, opts.threads, [&]( size_t idx ) {
		const uint32_t face = static_cast<uint32_t>( idx / ( envSize * envSize ) );
		const uint32_t rem  = static_cast<uint32_t>( idx % ( envSize * envSize ) );
		const uint32_t y    = rem / envSize;
		const uint32_t x    = rem % envSize;

		const float u = ( ( static_cast<float>( x ) + 0.5f ) / static_cast<float>( envSize ) ) * 2.0f - 1.0f;
		const float v = ( ( static_cast<float>( y ) + 0.5f ) / static_cast<float>( envSize ) ) * 2.0f - 1.0f;
		const Vec3 dir = CubeFaceToWorldDir( face, u, v );
		const float rd[3] = { dir.x, dir.y, dir.z };

		const RayHit h = bvh.Trace( origin, rd, 2.0f, 1e6f, -1 );
		if ( !h.hit || h.isSky )
		{
			env[idx] = EvalEnvSky( scene, dir );
			return;
		}

		const BakeTriangle &tri = scene.triangles[h.triIdx];
		const BakeMaterial &mat = scene.materials[tri.materialIdx];
		const float w0 = 1.0f - h.u - h.v;

		Vec3 rad{ mat.emissiveLinear[0], mat.emissiveLinear[1], mat.emissiveLinear[2] };
		const Vec3 alb{ mat.albedoLinear[0], mat.albedoLinear[1], mat.albedoLinear[2] };

		if ( tri.lmPage >= 0 && static_cast<size_t>( tri.lmPage ) < light.pages.size() )
		{
			const float lu = w0 * tri.uv1[0][0] + h.u * tri.uv1[1][0] + h.v * tri.uv1[2][0];
			const float lv = w0 * tri.uv1[0][1] + h.u * tri.uv1[1][1] + h.v * tri.uv1[2][1];
			const Vec3 lm = SampleLightmapBilinear( light.pages[static_cast<size_t>( tri.lmPage )], lu, lv );
			rad = rad + alb * ( lm * kInvPi );
		}
		else if ( mat.isOpaque )
		{
			// Unlightmapped world geometry (e.g. distant 3D skyline): approximate direct sun + sky shade.
			Vec3 n{
				w0 * tri.n[0][0] + h.u * tri.n[1][0] + h.v * tri.n[2][0],
				w0 * tri.n[0][1] + h.u * tri.n[1][1] + h.v * tri.n[2][1],
				w0 * tri.n[0][2] + h.u * tri.n[1][2] + h.v * tri.n[2][2]
			};
			n = Normalize( n );
			Vec3 shade = EvalEnvSky( scene, n ) * 0.65f;
			if ( scene.sun.enabled )
			{
				const Vec3 sdir = Normalize( { scene.sun.dirToSun[0], scene.sun.dirToSun[1], scene.sun.dirToSun[2] } );
				const float ndl = std::max( 0.0f, Dot( n, sdir ) );
				shade = shade + Vec3{ scene.sun.colorLinear[0], scene.sun.colorLinear[1], scene.sun.colorLinear[2] } *
									( scene.sun.intensity * ndl * 0.45f );
			}
			rad = rad + alb * shade;
		}

		rad.x = std::clamp( rad.x, 0.0f, 12.0f );
		rad.y = std::clamp( rad.y, 0.0f, 12.0f );
		rad.z = std::clamp( rad.z, 0.0f, 12.0f );
		env[idx] = rad;
	} );

	// 2. Build prefiltered GGX specular mip chain (7 mips for 64x64 -> matches `roughness * 6.0` in pbr.glsl).
	uint32_t mipCount = 1;
	for ( uint32_t s = envSize; s > 1; s >>= 1 )
		++mipCount;

	outPrefiltered.vkFormat  = df3::ktx2::kVkFormatR16G16B16A16Sfloat;
	outPrefiltered.width     = envSize;
	outPrefiltered.height    = envSize;
	outPrefiltered.faceCount = 6;
	outPrefiltered.levels.resize( mipCount );

	const uint32_t ggxSamples = std::clamp( opts.specularSamples, 16u, 256u );
	for ( uint32_t m = 0; m < mipCount; ++m )
	{
		const uint32_t ms = std::max( 1u, envSize >> m );
		auto &lvl = outPrefiltered.levels[m];
		lvl.width     = ms;
		lvl.height    = ms;
		lvl.faceBytes = ms * ms * 8u;
		lvl.data.resize( static_cast<size_t>( lvl.faceBytes ) * 6u );

		const float roughness = ( mipCount > 1 ) ? ( static_cast<float>( m ) / static_cast<float>( mipCount - 1u ) ) : 0.0f;
		const float alpha = std::max( roughness * roughness, 0.001f );
		const float alpha2 = alpha * alpha;

		ParallelForIbl( static_cast<size_t>( 6u ) * ms * ms, opts.threads, [&]( size_t idx ) {
			const uint32_t face = static_cast<uint32_t>( idx / ( ms * ms ) );
			const uint32_t rem  = static_cast<uint32_t>( idx % ( ms * ms ) );
			const uint32_t y    = rem / ms;
			const uint32_t x    = rem % ms;
			uint8_t *dst = lvl.data.data() + idx * 8u;

			if ( m == 0 )
			{
				PackHalf4( env[idx], dst );
				return;
			}

			const float u = ( ( static_cast<float>( x ) + 0.5f ) / static_cast<float>( ms ) ) * 2.0f - 1.0f;
			const float v = ( ( static_cast<float>( y ) + 0.5f ) / static_cast<float>( ms ) ) * 2.0f - 1.0f;
			const Vec3 N = CubeFaceToWorldDir( face, u, v );
			const Vec3 V = N;
			Vec3 T, B;
			BuildOnb( N, T, B );

			Vec3 accum{};
			float weightSum = 0.0f;
			for ( uint32_t s = 0; s < ggxSamples; ++s )
			{
				const float xi1 = ( static_cast<float>( s ) + 0.5f ) / static_cast<float>( ggxSamples );
				const float xi2 = RadicalInverseVdC( s );
				const float phi = kTwoPi * xi1;
				const float cosTheta = std::sqrt( ( 1.0f - xi2 ) / ( 1.0f + ( alpha2 - 1.0f ) * xi2 ) );
				const float sinTheta = std::sqrt( std::max( 0.0f, 1.0f - cosTheta * cosTheta ) );

				const Vec3 H = Normalize( T * ( std::cos( phi ) * sinTheta ) +
										  B * ( std::sin( phi ) * sinTheta ) +
										  N * cosTheta );
				const float vdh = Dot( V, H );
				const Vec3 L = Normalize( H * ( 2.0f * vdh ) - V );
				const float ndl = std::max( 0.0f, Dot( N, L ) );
				if ( ndl > 0.0f )
				{
					accum = accum + SampleEnvCube( env, envSize, L ) * ndl;
					weightSum += ndl;
				}
			}
			const Vec3 res = ( weightSum > 1e-6f ) ? ( accum * ( 1.0f / weightSum ) ) : SampleEnvCube( env, envSize, N );
			PackHalf4( res, dst );
		} );
	}

	// 3. Build cosine-weighted Lambertian irradiance cubemap (16x16, 1 mip).
	outIrradiance.vkFormat  = df3::ktx2::kVkFormatR16G16B16A16Sfloat;
	outIrradiance.width     = irrSize;
	outIrradiance.height    = irrSize;
	outIrradiance.faceCount = 6;
	outIrradiance.levels.resize( 1 );
	{
		auto &lvl = outIrradiance.levels[0];
		lvl.width     = irrSize;
		lvl.height    = irrSize;
		lvl.faceBytes = irrSize * irrSize * 8u;
		lvl.data.resize( static_cast<size_t>( lvl.faceBytes ) * 6u );

		const uint32_t irrSamples = std::clamp( opts.irradianceSamples, 32u, 512u );
		ParallelForIbl( static_cast<size_t>( 6u ) * irrSize * irrSize, opts.threads, [&]( size_t idx ) {
			const uint32_t face = static_cast<uint32_t>( idx / ( irrSize * irrSize ) );
			const uint32_t rem  = static_cast<uint32_t>( idx % ( irrSize * irrSize ) );
			const uint32_t y    = rem / irrSize;
			const uint32_t x    = rem % irrSize;

			const float u = ( ( static_cast<float>( x ) + 0.5f ) / static_cast<float>( irrSize ) ) * 2.0f - 1.0f;
			const float v = ( ( static_cast<float>( y ) + 0.5f ) / static_cast<float>( irrSize ) ) * 2.0f - 1.0f;
			const Vec3 N = CubeFaceToWorldDir( face, u, v );
			Vec3 T, B;
			BuildOnb( N, T, B );

			Vec3 accum{};
			for ( uint32_t s = 0; s < irrSamples; ++s )
			{
				const float xi1 = ( static_cast<float>( s ) + 0.5f ) / static_cast<float>( irrSamples );
				const float xi2 = RadicalInverseVdC( s );
				const float r = std::sqrt( xi1 );
				const float phi = kTwoPi * xi2;
				const float lx = r * std::cos( phi );
				const float ly = r * std::sin( phi );
				const float lz = std::sqrt( std::max( 0.0f, 1.0f - xi1 ) );
				const Vec3 L = Normalize( T * lx + B * ly + N * lz );
				accum = accum + SampleEnvCube( env, envSize, L );
			}
			const Vec3 irr = accum * ( 1.0f / static_cast<float>( irrSamples ) );
			PackHalf4( irr, lvl.data.data() + idx * 8u );
		} );
	}

	return true;
}

} // namespace df3::bake
