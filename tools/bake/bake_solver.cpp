/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/bake/bake_bvh.h"
#include "tools/bake/bake_core.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>
#include <unordered_map>
#include <vector>

namespace df3::bake {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kGoldenAngle = 2.39996322972865332f;

struct Vec3 {
	float x = 0.0f, y = 0.0f, z = 0.0f;
};

inline Vec3 MakeVec3( const float a[3] ) { return { a[0], a[1], a[2] }; }
inline Vec3 operator+( const Vec3 &a, const Vec3 &b ) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline Vec3 operator-( const Vec3 &a, const Vec3 &b ) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline Vec3 operator*( const Vec3 &a, float s ) { return { a.x * s, a.y * s, a.z * s }; }
inline Vec3 operator*( const Vec3 &a, const Vec3 &b ) { return { a.x * b.x, a.y * b.y, a.z * b.z }; }
inline float Dot( const Vec3 &a, const Vec3 &b ) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross( const Vec3 &a, const Vec3 &b )
{
	return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
inline float LengthSq( const Vec3 &a ) { return Dot( a, a ); }
inline float Length( const Vec3 &a ) { return std::sqrt( LengthSq( a ) ); }
inline Vec3 Normalize( const Vec3 &a, const Vec3 &fallback = { 0.0f, 0.0f, 1.0f } )
{
	const float l = Length( a );
	if ( l < 1e-7f )
		return fallback;
	const float inv = 1.0f / l;
	return { a.x * inv, a.y * inv, a.z * inv };
}
inline float Luminance( const Vec3 &c )
{
	return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z;
}

inline Vec3 ClampFirefly( const Vec3 &c, float maxLuma )
{
	if ( maxLuma <= 0.0f )
		return c;
	const float l = Luminance( c );
	if ( l > maxLuma && l > 1e-6f )
		return c * ( maxLuma / l );
	return c;
}

inline void WriteHalfLe( uint8_t *dst, float v )
{
	const float safe = ( std::isfinite( v ) && v > 0.0f ) ? v : 0.0f;
	const uint16_t h = dfl::FloatToHalf( safe );
	dst[0] = static_cast<uint8_t>( h & 0xFFu );
	dst[1] = static_cast<uint8_t>( ( h >> 8 ) & 0xFFu );
}

// Frisvad branchless orthonormal basis (safe for N = (0, 0, -1) ceilings/floors).
inline void BuildOnb( const Vec3 &n, Vec3 &t, Vec3 &b )
{
	if ( n.z < -0.999999f )
	{
		t = { 0.0f, -1.0f, 0.0f };
		b = { -1.0f, 0.0f, 0.0f };
		return;
	}
	const float a = 1.0f / ( 1.0f + n.z );
	const float c = -n.x * n.y * a;
	t = { 1.0f - n.x * n.x * a, c, -n.x };
	b = { c, 1.0f - n.y * n.y * a, -n.y };
}

inline uint32_t Hash32( uint32_t x )
{
	x ^= x >> 16;
	x *= 0x7feb352du;
	x ^= x >> 15;
	x *= 0x846ca68bu;
	x ^= x >> 16;
	return x;
}

inline float HashFloat01( uint32_t seed )
{
	return static_cast<float>( Hash32( seed ) & 0x00FFFFFFu ) * ( 1.0f / 16777216.0f );
}

inline float RadicalInverseVdC( uint32_t bits )
{
	bits = ( bits << 16 ) | ( bits >> 16 );
	bits = ( ( bits & 0x55555555u ) << 1 ) | ( ( bits & 0xAAAAAAAAu ) >> 1 );
	bits = ( ( bits & 0x33333333u ) << 2 ) | ( ( bits & 0xCCCCCCCCu ) >> 2 );
	bits = ( ( bits & 0x0F0F0F0Fu ) << 4 ) | ( ( bits & 0xF0F0F0F0u ) >> 4 );
	bits = ( ( bits & 0x00FF00FFu ) << 8 ) | ( ( bits & 0xFF00FF00u ) >> 8 );
	return static_cast<float>( bits ) * 2.3283064365386963e-10f;
}

inline Vec3 SampleCosineHemisphere( uint32_t sampleIdx, uint32_t totalSamples, float rotU, float rotV, const Vec3 &n )
{
	float u1 = ( static_cast<float>( sampleIdx ) + 0.5f ) / static_cast<float>( std::max<uint32_t>( 1u, totalSamples ) ) + rotU;
	float u2 = RadicalInverseVdC( sampleIdx ) + rotV;
	u1 -= std::floor( u1 );
	u2 -= std::floor( u2 );

	const float r = std::sqrt( u1 );
	const float phi = kTwoPi * u2;
	const float lx = r * std::cos( phi );
	const float ly = r * std::sin( phi );
	const float lz = std::sqrt( std::max( 0.0f, 1.0f - u1 ) );

	Vec3 t, b;
	BuildOnb( n, t, b );
	return Normalize( t * lx + b * ly + n * lz, n );
}

inline Vec3 EvalSkyRadiance( const BakeSkyLight &sky, const Vec3 &dir )
{
	if ( !sky.enabled )
		return {};
	const float elev = std::clamp( dir.z, 0.0f, 1.0f );
	const float t = std::pow( elev, 0.6f );
	const Vec3 hz = MakeVec3( sky.horizonLinear );
	const Vec3 zn = MakeVec3( sky.zenithLinear );
	return ( hz * ( 1.0f - t ) + zn * t ) * sky.intensity;
}

template <typename Fn>
void ParallelFor( size_t count, int requestedThreads, Fn &&fn )
{
	if ( count == 0 )
		return;
	int nThreads = requestedThreads;
	if ( nThreads <= 0 )
		nThreads = static_cast<int>( std::thread::hardware_concurrency() );
	nThreads = std::clamp( nThreads, 1, static_cast<int>( std::min<size_t>( count, 64u ) ) );

	if ( nThreads == 1 || count < 16u )
	{
		for ( size_t i = 0; i < count; ++i )
			fn( i );
		return;
	}

	std::atomic<size_t> next{ 0 };
	const size_t chunk = std::max<size_t>( 1u, count / static_cast<size_t>( nThreads * 8 ) );
	std::vector<std::thread> workers;
	workers.reserve( static_cast<size_t>( nThreads ) );
	for ( int t = 0; t < nThreads; ++t )
	{
		workers.emplace_back( [&]() {
			for ( ;; )
			{
				const size_t begin = next.fetch_add( chunk, std::memory_order_relaxed );
				if ( begin >= count )
					break;
				const size_t end = std::min( count, begin + chunk );
				for ( size_t i = begin; i < end; ++i )
					fn( i );
			}
		} );
	}
	for ( auto &w : workers )
		w.join();
}

// 2D barycentric coordinates for point (px, py) in triangle (a, b, c).
inline bool Barycentric2D( float px, float py, const float a[2], const float b[2], const float c[2],
						   float &outW0, float &outW1, float &outW2 )
{
	const float v0x = b[0] - a[0], v0y = b[1] - a[1];
	const float v1x = c[0] - a[0], v1y = c[1] - a[1];
	const float v2x = px - a[0], v2y = py - a[1];
	const float denom = v0x * v1y - v1x * v0y;
	if ( std::fabs( denom ) < 1e-9f )
		return false;
	const float inv = 1.0f / denom;
	const float w1 = ( v2x * v1y - v1x * v2y ) * inv;
	const float w2 = ( v0x * v2y - v2x * v0y ) * inv;
	const float w0 = 1.0f - w1 - w2;
	outW0 = w0;
	outW1 = w1;
	outW2 = w2;
	return true;
}

struct TexelSample {
	Vec3 pos;
	Vec3 smoothN;
	Vec3 geoN;
	Vec3 albedo;
	Vec3 selfEmit;
	uint32_t triIdx = 0;
	uint32_t chartId = 0;
	uint8_t valid = 0; // 0 = empty, 1 = rasterized interior, 2 = dilated
};

struct PageBuffer {
	uint32_t width = 0;
	uint32_t height = 0;
	std::vector<TexelSample> geom;
	std::vector<Vec3> direct;
	std::vector<Vec3> delta;
	std::vector<Vec3> nextDelta;
	std::vector<Vec3> total;
	std::vector<Vec3> deluxe;
	std::vector<float> directFrac;
};

struct SurfaceEmitter {
	Vec3 p0, p1, p2;
	Vec3 center;
	Vec3 normal;
	Vec3 radiance; // linear HDR W/sr/m^2-equivalent
	float area = 0.0f;
	float power = 0.0f;
	float maxDist2 = 0.0f;
	float cdf = 0.0f;
	uint32_t triIdx = 0;
};

// Bounds-clamped 2-phase dilation over a PageBuffer's color vector (prevents ASan OOB & scan-order smear).
void DilatePageVec3( uint32_t w, uint32_t h, const std::vector<uint8_t> &baseValid, std::vector<Vec3> &buf,
					 std::vector<Vec3> *optDeluxe, std::vector<float> *optDirectFrac, int passes )
{
	const size_t n = static_cast<size_t>( w ) * h;
	std::vector<uint8_t> state = baseValid;
	std::vector<Vec3> scratch( n );
	std::vector<Vec3> scratchDel;
	std::vector<float> scratchFrac;
	if ( optDeluxe )
		scratchDel.resize( n );
	if ( optDirectFrac )
		scratchFrac.resize( n );

	for ( int pass = 0; pass < passes; ++pass )
	{
		bool anyFilled = false;
		for ( uint32_t y = 0; y < h; ++y )
		{
			for ( uint32_t x = 0; x < w; ++x )
			{
				const size_t idx = static_cast<size_t>( y ) * w + x;
				if ( state[idx] != 0u )
					continue;

				Vec3 sum{};
				Vec3 sumDel{};
				float sumFrac = 0.0f;
				float wSum = 0.0f;
				const int y0 = ( y > 0u ) ? static_cast<int>( y ) - 1 : 0;
				const int y1 = ( y + 1u < h ) ? static_cast<int>( y ) + 1 : static_cast<int>( h ) - 1;
				const int x0 = ( x > 0u ) ? static_cast<int>( x ) - 1 : 0;
				const int x1 = ( x + 1u < w ) ? static_cast<int>( x ) + 1 : static_cast<int>( w ) - 1;
				for ( int ny = y0; ny <= y1; ++ny )
				{
					for ( int nx = x0; nx <= x1; ++nx )
					{
						if ( nx == static_cast<int>( x ) && ny == static_cast<int>( y ) )
							continue;
						const size_t nIdx = static_cast<size_t>( ny ) * w + static_cast<size_t>( nx );
						if ( state[nIdx] != 1u )
							continue;
						const float wt = ( nx == static_cast<int>( x ) || ny == static_cast<int>( y ) ) ? 1.0f : 0.5f;
						sum = sum + buf[nIdx] * wt;
						if ( optDeluxe )
							sumDel = sumDel + ( *optDeluxe )[nIdx] * wt;
						if ( optDirectFrac )
							sumFrac += ( *optDirectFrac )[nIdx] * wt;
						wSum += wt;
					}
				}
				if ( wSum > 0.0f )
				{
					scratch[idx] = sum * ( 1.0f / wSum );
					if ( optDeluxe )
						scratchDel[idx] = Normalize( sumDel, { 0.0f, 0.0f, 1.0f } );
					if ( optDirectFrac )
						scratchFrac[idx] = sumFrac / wSum;
					state[idx] = 2u;
					anyFilled = true;
				}
			}
		}
		if ( !anyFilled )
			break;
		for ( size_t i = 0; i < n; ++i )
		{
			if ( state[i] == 2u )
			{
				buf[i] = scratch[i];
				if ( optDeluxe )
					( *optDeluxe )[i] = scratchDel[i];
				if ( optDirectFrac )
					( *optDirectFrac )[i] = scratchFrac[i];
				state[i] = 1u;
			}
		}
	}
}

// Edge-stopping A-Trous wavelet denoiser operating strictly on valid texels within each chart.
void DenoisePageATrous( PageBuffer &pb, float worldUnitScale, int threads )
{
	const uint32_t w = pb.width;
	const uint32_t h = pb.height;
	std::vector<Vec3> src = pb.total;
	std::vector<Vec3> dst = pb.total;

	static constexpr float kKernel[3] = { 1.0f, 2.0f / 3.0f, 1.0f / 6.0f };
	const float posSigma = std::max( 8.0f, 0.75f / std::max( 1e-4f, worldUnitScale ) );
	const float invTwoPosSigma2 = 1.0f / ( 2.0f * posSigma * posSigma );

	for ( int step : { 1, 2, 4 } )
	{
		ParallelFor( h, threads, [&]( size_t y ) {
			for ( uint32_t x = 0; x < w; ++x )
			{
				const size_t idx = y * w + x;
				const TexelSample &g0 = pb.geom[idx];
				if ( g0.valid != 1u )
				{
					dst[idx] = src[idx];
					continue;
				}
				const Vec3 c0 = src[idx];
				const float l0 = Luminance( c0 );
				const float sigmaLuma = std::max( 0.15f, l0 * 0.45f );

				Vec3 sum = c0;
				float wSum = 1.0f;

				for ( int dy = -2; dy <= 2; ++dy )
				{
					const int ny = static_cast<int>( y ) + dy * step;
					if ( ny < 0 || ny >= static_cast<int>( h ) )
						continue;
					const float ky = kKernel[std::abs( dy )];
					for ( int dx = -2; dx <= 2; ++dx )
					{
						if ( dx == 0 && dy == 0 )
							continue;
						const int nx = static_cast<int>( x ) + dx * step;
						if ( nx < 0 || nx >= static_cast<int>( w ) )
							continue;
						const size_t nIdx = static_cast<size_t>( ny ) * w + static_cast<size_t>( nx );
						const TexelSample &g1 = pb.geom[nIdx];
						if ( g1.valid != 1u || g1.chartId != g0.chartId )
							continue;

						const float nd = std::max( 0.0f, Dot( g0.smoothN, g1.smoothN ) );
						if ( nd < 0.7f )
							continue;
						const float wN = std::pow( nd, 16.0f );
						const float dist2 = LengthSq( g1.pos - g0.pos );
						const float wP = std::exp( -dist2 * invTwoPosSigma2 );
						const float dL = std::fabs( Luminance( src[nIdx] ) - l0 );
						const float wL = std::exp( -dL / sigmaLuma );
						const float wt = ky * kKernel[std::abs( dx )] * wN * wP * wL;
						sum = sum + src[nIdx] * wt;
						wSum += wt;
					}
				}
				dst[idx] = sum * ( 1.0f / wSum );
			}
		} );
		src.swap( dst );
	}
	pb.total.swap( src );
}

// Quantized key for deduplicating F16Hdr LightGrid cells into a compact palette (u32 indices).
struct GridCellKey {
	uint8_t styles[4];
	uint8_t latLong[2];
	uint16_t amb[4][3];
	uint16_t dir[4][3];

	bool operator==( const GridCellKey &o ) const { return std::memcmp( this, &o, sizeof( *this ) ) == 0; }
};

struct GridCellKeyHash {
	size_t operator()( const GridCellKey &k ) const noexcept
	{
		const auto *bytes = reinterpret_cast<const uint8_t *>( &k );
		uint64_t h = 14695981039346656037ull;
		for ( size_t i = 0; i < sizeof( k ); ++i )
		{
			h ^= bytes[i];
			h *= 1099511628211ull;
		}
		return static_cast<size_t>( h );
	}
};

// Evaluate unoccluded irradiance of a point/spot light at `rayOrig`, plus distance & direction
// to its center. Returns false if light is out of range, backfacing, or outside spotlight cone.
inline bool EvalPointLightUnoccluded( const BakePointLight &L, const Vec3 &rayOrig, const Vec3 &surfN,
									  bool useNormal, float lightScale, Vec3 &outRad, Vec3 &outDirToLight,
									  float &outDist )
{
	const Vec3 lp = MakeVec3( L.pos );
	const Vec3 toL = lp - rayOrig;
	const float dist2 = LengthSq( toL );
	const float dist = std::sqrt( dist2 );
	if ( dist < 1e-4f )
		return false;

	const Vec3 dir = toL * ( 1.0f / dist );
	float ndotl = 1.0f;
	if ( useNormal )
	{
		ndotl = Dot( surfN, dir );
		if ( ndotl <= 0.0f )
			return false;
	}

	const float effIntensity = std::max( 0.0f, L.intensity * lightScale );
	if ( effIntensity <= 1e-5f )
		return false;
	const float maxRange = ( L.radius > 0.0f ) ? L.radius : std::max( 64.0f, effIntensity * 3.5f );
	if ( dist >= maxRange )
		return false;

	float spotFactor = 1.0f;
	if ( L.isSpot )
	{
		const Vec3 sdir = Normalize( MakeVec3( L.spotDir ), { 0.0f, 0.0f, -1.0f } );
		const float cosTheta = Dot( dir * -1.0f, sdir );
		if ( cosTheta <= L.cosOuter )
			return false;
		if ( cosTheta < L.cosInner )
		{
			const float t = ( cosTheta - L.cosOuter ) / std::max( 1e-4f, L.cosInner - L.cosOuter );
			spotFactor = t * t * ( 3.0f - 2.0f * t );
		}
	}

	float atten = 0.0f;
	if ( L.linearAtten )
	{
		const float f = std::max( 0.0f, 1.0f - dist / maxRange );
		atten = f * ( effIntensity / 150.0f );
	}
	else
	{
		const float ratio = dist / maxRange;
		const float r2 = ratio * ratio;
		const float win = std::max( 0.0f, 1.0f - r2 * r2 );
		atten = ( effIntensity * 75.0f ) / ( dist2 + 256.0f ) * ( win * win );
	}

	const float contribScalar = atten * spotFactor * ndotl;
	if ( contribScalar <= 1e-5f )
		return false;

	outRad = MakeVec3( L.colorLinear ) * contribScalar;
	outDirToLight = dir;
	outDist = dist;
	return true;
}

// Evaluate direct light from a point/spot light at world point `p` with surface normal `n`
// (pass useNormal=false for spherical lightgrid evaluation).
inline Vec3 EvalPointLight( const BakePointLight &L, const BakeBvh &bvh, const Vec3 &rayOrig, const Vec3 &surfN,
							bool useNormal, int32_t ignoreTri, float lightScale, Vec3 &outDirToLight )
{
	Vec3 rad{};
	float dist = 0.0f;
	if ( !EvalPointLightUnoccluded( L, rayOrig, surfN, useNormal, lightScale, rad, outDirToLight, dist ) )
		return {};

	const float ro[3] = { rayOrig.x, rayOrig.y, rayOrig.z };
	const float rd[3] = { outDirToLight.x, outDirToLight.y, outDirToLight.z };
	if ( bvh.Shadow( ro, rd, 0.0f, std::max( 0.0f, dist - 0.5f ), ignoreTri ) )
		return {};

	return rad;
}

inline Vec3 SamplePageTotal( const PageBuffer &pb, float u, float v )
{
	if ( pb.width == 0u || pb.height == 0u )
		return {};
	const float fx = std::clamp( u, 0.0f, 1.0f ) * static_cast<float>( pb.width ) - 0.5f;
	const float fy = std::clamp( v, 0.0f, 1.0f ) * static_cast<float>( pb.height ) - 0.5f;
	const int x = std::clamp( static_cast<int>( std::lround( fx ) ), 0, static_cast<int>( pb.width ) - 1 );
	const int y = std::clamp( static_cast<int>( std::lround( fy ) ), 0, static_cast<int>( pb.height ) - 1 );
	return pb.delta[static_cast<size_t>( y ) * pb.width + static_cast<size_t>( x )];
}

inline Vec3 SamplePageFinal( const PageBuffer &pb, float u, float v )
{
	if ( pb.width == 0u || pb.height == 0u )
		return {};
	const float fx = std::clamp( u, 0.0f, 1.0f ) * static_cast<float>( pb.width ) - 0.5f;
	const float fy = std::clamp( v, 0.0f, 1.0f ) * static_cast<float>( pb.height ) - 0.5f;
	const int x = std::clamp( static_cast<int>( std::lround( fx ) ), 0, static_cast<int>( pb.width ) - 1 );
	const int y = std::clamp( static_cast<int>( std::lround( fy ) ), 0, static_cast<int>( pb.height ) - 1 );
	return pb.total[static_cast<size_t>( y ) * pb.width + static_cast<size_t>( x )];
}

} // namespace

bool BakeFull( const BakeScene &scene, const BakeOptions &opts, dfl::LightFile &outLight, BakeStats &outStats,
			   std::string &outError )
{
	const auto t0 = std::chrono::steady_clock::now();
	outStats = BakeStats{};
	outError.clear();

	const int scale = std::clamp( opts.pageScale, 1, 8 );
	const float rayBias = std::max( 0.25f, 0.008f / std::max( 1e-4f, scene.metresPerUnit ) );

	// 1. Build SAH-BVH.
	BakeBvh bvh;
	bvh.Build( scene );

	// 2. Gather surface emitters (surfacelight > 0) and build power CDF.
	std::vector<SurfaceEmitter> surfEmitters;
	float totalEmitterPower = 0.0f;
	for ( size_t ti = 0; ti < scene.triangles.size(); ++ti )
	{
		const auto &tri = scene.triangles[ti];
		if ( tri.materialIdx >= scene.materials.size() )
			continue;
		const auto &mat = scene.materials[tri.materialIdx];
		if ( mat.surfacelight <= 0.0f || mat.isSky )
			continue;

		const Vec3 p0 = MakeVec3( tri.p[0] );
		const Vec3 p1 = MakeVec3( tri.p[1] );
		const Vec3 p2 = MakeVec3( tri.p[2] );
		const Vec3 cr = Cross( p1 - p0, p2 - p0 );
		const float area = 0.5f * Length( cr );
		if ( area < 1e-3f )
			continue;

		SurfaceEmitter se{};
		se.p0 = p0;
		se.p1 = p1;
		se.p2 = p2;
		se.center = ( p0 + p1 + p2 ) * ( 1.0f / 3.0f );
		Vec3 seN = Normalize( cr, MakeVec3( tri.n[0] ) );
		const Vec3 avgN = MakeVec3( tri.n[0] ) + MakeVec3( tri.n[1] ) + MakeVec3( tri.n[2] );
		if ( LengthSq( avgN ) > 1e-8f && Dot( seN, avgN ) < 0.0f )
			seN = seN * -1.0f;
		se.normal = seN;
		se.area = area;
		const float radScale = mat.surfacelight * opts.surfacelightScale * 0.008f;
		se.radiance = MakeVec3( mat.emissiveLinear ) * radScale;
		const float luma = Luminance( se.radiance );
		if ( luma <= 1e-6f )
			continue;
		se.power = luma * area;
		se.maxDist2 = se.power / ( kPi * 0.0015f );
		totalEmitterPower += se.power;
		se.cdf = totalEmitterPower;
		se.triIdx = static_cast<uint32_t>( ti );
		surfEmitters.push_back( se );
	}
	if ( totalEmitterPower > 0.0f )
	{
		for ( auto &se : surfEmitters )
			se.cdf /= totalEmitterPower;
	}

	outStats.triangles = static_cast<uint32_t>( scene.triangles.size() );
	outStats.emittersPoint = static_cast<uint32_t>( scene.pointLights.size() );
	outStats.emittersSurface = static_cast<uint32_t>( surfEmitters.size() );
	outStats.hasSun = scene.sun.enabled;
	outStats.hasSky = scene.sky.enabled;
	outStats.pages = static_cast<uint32_t>( scene.pages.size() );

	// 3. Allocate and rasterize lightmap pages by texel footprint (center + 4 half-texel corners).
	std::vector<PageBuffer> pages( scene.pages.size() );
	for ( size_t p = 0; p < scene.pages.size(); ++p )
	{
		const uint32_t w = std::max<uint32_t>( 1u, scene.pages[p].width * static_cast<uint32_t>( scale ) );
		const uint32_t h = std::max<uint32_t>( 1u, scene.pages[p].height * static_cast<uint32_t>( scale ) );
		if ( w > 8192u || h > 8192u )
		{
			outError = "BakeFull: scaled lightmap page exceeds 8192";
			return false;
		}
		auto &pb = pages[p];
		pb.width = w;
		pb.height = h;
		const size_t n = static_cast<size_t>( w ) * h;
		pb.geom.resize( n );
		pb.direct.resize( n );
		pb.delta.resize( n );
		pb.nextDelta.resize( n );
		pb.total.resize( n );
		pb.deluxe.resize( n, { 0.0f, 0.0f, 1.0f } );
		pb.directFrac.resize( n, 0.0f );
	}

	// Footprint sample offsets relative to texel center (center first, then 4 corners).
	static constexpr float kOffsets[5][2] = {
		{ 0.0f, 0.0f },
		{ -0.45f, -0.45f },
		{ 0.45f, -0.45f },
		{ -0.45f, 0.45f },
		{ 0.45f, 0.45f },
	};

	for ( size_t ti = 0; ti < scene.triangles.size(); ++ti )
	{
		const auto &tri = scene.triangles[ti];
		if ( tri.lmPage < 0 || static_cast<size_t>( tri.lmPage ) >= pages.size() )
			continue;
		if ( tri.materialIdx < scene.materials.size() && !scene.materials[tri.materialIdx].receivesLight )
			continue;

		outStats.lightmappedTriangles++;
		auto &pb = pages[static_cast<size_t>( tri.lmPage )];
		const float fw = static_cast<float>( pb.width );
		const float fh = static_cast<float>( pb.height );

		const float uvPx[3][2] = {
			{ tri.uv1[0][0] * fw, tri.uv1[0][1] * fh },
			{ tri.uv1[1][0] * fw, tri.uv1[1][1] * fh },
			{ tri.uv1[2][0] * fw, tri.uv1[2][1] * fh },
		};

		const float minXf = std::min( uvPx[0][0], std::min( uvPx[1][0], uvPx[2][0] ) );
		const float maxXf = std::max( uvPx[0][0], std::max( uvPx[1][0], uvPx[2][0] ) );
		const float minYf = std::min( uvPx[0][1], std::min( uvPx[1][1], uvPx[2][1] ) );
		const float maxYf = std::max( uvPx[0][1], std::max( uvPx[1][1], uvPx[2][1] ) );

		const int x0 = std::clamp( static_cast<int>( std::floor( minXf - 0.5f ) ), 0, static_cast<int>( pb.width ) - 1 );
		const int x1 = std::clamp( static_cast<int>( std::ceil( maxXf + 0.5f ) ), 0, static_cast<int>( pb.width ) - 1 );
		const int y0 = std::clamp( static_cast<int>( std::floor( minYf - 0.5f ) ), 0, static_cast<int>( pb.height ) - 1 );
		const int y1 = std::clamp( static_cast<int>( std::ceil( maxYf + 0.5f ) ), 0, static_cast<int>( pb.height ) - 1 );

		const Vec3 p0 = MakeVec3( tri.p[0] );
		const Vec3 p1 = MakeVec3( tri.p[1] );
		const Vec3 p2 = MakeVec3( tri.p[2] );
		const Vec3 n0 = Normalize( MakeVec3( tri.n[0] ) );
		const Vec3 n1 = Normalize( MakeVec3( tri.n[1] ) );
		const Vec3 n2 = Normalize( MakeVec3( tri.n[2] ) );
		Vec3 geoN = Normalize( Cross( p1 - p0, p2 - p0 ), n0 );
		if ( Dot( geoN, n0 + n1 + n2 ) < 0.0f )
			geoN = geoN * -1.0f;

		Vec3 albedo = { 0.5f, 0.5f, 0.5f };
		Vec3 selfEmit{};
		if ( tri.materialIdx < scene.materials.size() )
		{
			const auto &mat = scene.materials[tri.materialIdx];
			albedo = MakeVec3( mat.albedoLinear );
			if ( mat.surfacelight > 0.0f )
				selfEmit = MakeVec3( mat.emissiveLinear ) * std::min( mat.surfacelight * opts.surfacelightScale * 0.008f, 4.0f );
		}

		bool wroteAnyTexel = false;
		for ( int y = y0; y <= y1; ++y )
		{
			for ( int x = x0; x <= x1; ++x )
			{
				const size_t idx = static_cast<size_t>( y ) * pb.width + static_cast<size_t>( x );
				// If already hit by exact center of another triangle, don't overwrite with a corner tap.
				const bool alreadyCenter = ( pb.geom[idx].valid == 1u );

				float bw0 = 0.0f, bw1 = 0.0f, bw2 = 0.0f;
				bool found = false;
				int hitOffset = -1;
				for ( int k = 0; k < 5; ++k )
				{
					if ( k > 0 && alreadyCenter )
						break;
					const float sx = static_cast<float>( x ) + 0.5f + kOffsets[k][0];
					const float sy = static_cast<float>( y ) + 0.5f + kOffsets[k][1];
					float w0 = 0.0f, w1 = 0.0f, w2 = 0.0f;
					if ( Barycentric2D( sx, sy, uvPx[0], uvPx[1], uvPx[2], w0, w1, w2 ) &&
						 w0 >= -1e-3f && w1 >= -1e-3f && w2 >= -1e-3f )
					{
						w0 = std::max( 0.0f, w0 );
						w1 = std::max( 0.0f, w1 );
						w2 = std::max( 0.0f, w2 );
						const float inv = 1.0f / std::max( 1e-6f, w0 + w1 + w2 );
						bw0 = w0 * inv;
						bw1 = w1 * inv;
						bw2 = w2 * inv;
						found = true;
						hitOffset = k;
						break;
					}
				}
				if ( !found )
					continue;
				if ( alreadyCenter && hitOffset > 0 )
					continue;

				TexelSample &ts = pb.geom[idx];
				ts.pos = p0 * bw0 + p1 * bw1 + p2 * bw2;
				ts.smoothN = Normalize( n0 * bw0 + n1 * bw1 + n2 * bw2, geoN );
				ts.geoN = geoN;
				ts.albedo = albedo;
				ts.selfEmit = selfEmit;
				ts.triIdx = static_cast<uint32_t>( ti );
				ts.chartId = tri.chartId;
				ts.valid = 1u;
				wroteAnyTexel = true;
			}
		}
		// Sub-texel triangle fallback: stamp centroid into its nearest unoccupied texel so it never bakes black.
		if ( !wroteAnyTexel )
		{
			const float cu = ( uvPx[0][0] + uvPx[1][0] + uvPx[2][0] ) * ( 1.0f / 3.0f );
			const float cv = ( uvPx[0][1] + uvPx[1][1] + uvPx[2][1] ) * ( 1.0f / 3.0f );
			const int cx = std::clamp( static_cast<int>( std::floor( cu ) ), 0, static_cast<int>( pb.width ) - 1 );
			const int cy = std::clamp( static_cast<int>( std::floor( cv ) ), 0, static_cast<int>( pb.height ) - 1 );
			TexelSample &ts = pb.geom[static_cast<size_t>( cy ) * pb.width + static_cast<size_t>( cx )];
			if ( ts.valid == 0u )
			{
				ts.pos = ( p0 + p1 + p2 ) * ( 1.0f / 3.0f );
				ts.smoothN = Normalize( n0 + n1 + n2, geoN );
				ts.geoN = geoN;
				ts.albedo = albedo;
				ts.selfEmit = selfEmit;
				ts.triIdx = static_cast<uint32_t>( ti );
				ts.chartId = tri.chartId;
				ts.valid = 1u;
			}
		}
	}

	// Build flat list of active interior texels across all pages for balanced multithreading.
	struct WorkTexel {
		uint32_t pageIdx;
		uint32_t texelIdx;
		uint32_t x;
		uint32_t y;
	};
	std::vector<WorkTexel> activeTexels;
	for ( size_t p = 0; p < pages.size(); ++p )
	{
		const auto &pb = pages[p];
		for ( uint32_t y = 0; y < pb.height; ++y )
		{
			for ( uint32_t x = 0; x < pb.width; ++x )
			{
				const uint32_t tidx = y * pb.width + x;
				if ( pb.geom[tidx].valid == 1u )
					activeTexels.push_back( { static_cast<uint32_t>( p ), tidx, x, y } );
			}
		}
	}
	outStats.interiorTexels = activeTexels.size();

	// Prepare sun basis for soft angular penumbra.
	const Vec3 sunDir = Normalize( MakeVec3( scene.sun.dirToSun ), { 0.35f, 0.25f, 0.90f } );
	Vec3 sunT, sunB;
	BuildOnb( sunDir, sunT, sunB );
	const int sunSamples = scene.sun.enabled ? std::clamp( opts.sunSamples, 1, 64 ) : 0;
	const Vec3 sunRad = MakeVec3( scene.sun.colorLinear ) * scene.sun.intensity;
	const Vec3 baseAmbient = MakeVec3( scene.ambientLinear );

	// 4. Pass 1: Direct lighting (sun + point/spot + surface emitters) + Deluxe.
	ParallelFor( activeTexels.size(), opts.threads, [&]( size_t wi ) {
		const WorkTexel wt = activeTexels[wi];
		PageBuffer &pb = pages[wt.pageIdx];
		const TexelSample &g = pb.geom[wt.texelIdx];
		const Vec3 rayOrig = g.pos + g.geoN * rayBias;
		const float ro[3] = { rayOrig.x, rayOrig.y, rayOrig.z };
		const uint32_t seedBase = Hash32( wt.pageIdx * 73856093u ^ wt.x * 19349663u ^ wt.y * 83492791u );

		// Build 2x2 sub-texel ray origins clamped inside the owning triangle so diagonal
		// shadow boundaries are anti-aliased instead of snapping to texel centers.
		Vec3 subOrig[4] = { rayOrig, rayOrig, rayOrig, rayOrig };
		if ( g.triIdx < scene.triangles.size() )
		{
			const auto &tri = scene.triangles[g.triIdx];
			const float fw = static_cast<float>( pb.width );
			const float fh = static_cast<float>( pb.height );
			const float uvPx[3][2] = {
				{ tri.uv1[0][0] * fw, tri.uv1[0][1] * fh },
				{ tri.uv1[1][0] * fw, tri.uv1[1][1] * fh },
				{ tri.uv1[2][0] * fw, tri.uv1[2][1] * fh },
			};
			const Vec3 tp0 = MakeVec3( tri.p[0] );
			const Vec3 tp1 = MakeVec3( tri.p[1] );
			const Vec3 tp2 = MakeVec3( tri.p[2] );
			static constexpr float kSubOffsets[4][2] = {
				{ -0.25f, -0.25f },
				{  0.25f, -0.25f },
				{ -0.25f,  0.25f },
				{  0.25f,  0.25f },
			};
			for ( int q = 0; q < 4; ++q )
			{
				const float sx = static_cast<float>( wt.x ) + 0.5f + kSubOffsets[q][0];
				const float sy = static_cast<float>( wt.y ) + 0.5f + kSubOffsets[q][1];
				float w0 = 0.0f, w1 = 0.0f, w2 = 0.0f;
				if ( Barycentric2D( sx, sy, uvPx[0], uvPx[1], uvPx[2], w0, w1, w2 ) )
				{
					w0 = std::max( 0.0f, w0 );
					w1 = std::max( 0.0f, w1 );
					w2 = std::max( 0.0f, w2 );
					const float sum = w0 + w1 + w2;
					if ( sum > 1e-6f )
					{
						const float inv = 1.0f / sum;
						subOrig[q] = ( tp0 * ( w0 * inv ) + tp1 * ( w1 * inv ) + tp2 * ( w2 * inv ) ) + g.geoN * rayBias;
					}
				}
			}
		}

		Vec3 direct = g.selfEmit;
		Vec3 deluxeSum{};

		// 4a. Sun with soft angular disk + 2x2 sub-texel anti-aliasing.
		if ( scene.sun.enabled && Dot( g.smoothN, sunDir ) > -scene.sun.angularRadiusRad )
		{
			float visSum = 0.0f;
			float ndotlSum = 0.0f;
			for ( int s = 0; s < sunSamples; ++s )
			{
				Vec3 d = sunDir;
				if ( sunSamples > 1 && scene.sun.angularRadiusRad > 1e-4f )
				{
					const float u1 = ( static_cast<float>( s ) + HashFloat01( seedBase + static_cast<uint32_t>( s ) * 2u ) ) /
									 static_cast<float>( sunSamples );
					const float u2 = HashFloat01( seedBase + static_cast<uint32_t>( s ) * 2u + 1u );
					const float r = scene.sun.angularRadiusRad * std::sqrt( u1 );
					const float phi = kTwoPi * u2;
					d = Normalize( sunDir + sunT * ( r * std::cos( phi ) ) + sunB * ( r * std::sin( phi ) ), sunDir );
				}
				const float nd = Dot( g.smoothN, d );
				if ( nd <= 0.0f )
					continue;
				const Vec3 &so = ( sunSamples >= 4 ) ? subOrig[s & 3] : rayOrig;
				const float sro[3] = { so.x, so.y, so.z };
				const float rd[3] = { d.x, d.y, d.z };
				const RayHit h = bvh.Trace( sro, rd, 0.0f, 1e6f, static_cast<int32_t>( g.triIdx ) );
				if ( !h.hit || h.isSky )
				{
					visSum += 1.0f;
					ndotlSum += nd;
				}
			}
			if ( visSum > 0.0f )
			{
				const Vec3 c = sunRad * ( ndotlSum / static_cast<float>( sunSamples ) );
				direct = direct + c;
				deluxeSum = deluxeSum + sunDir * Luminance( c );
			}
		}

		// 4b. Point / spot lights (style 0 in primary lightmap) with finite-radius soft penumbra + 2x2 sub-texel AA.
		for ( size_t li = 0; li < scene.pointLights.size(); ++li )
		{
			const auto &L = scene.pointLights[li];
			if ( L.style != 0u )
				continue;

			Vec3 baseRad{};
			Vec3 dirToCenter{};
			float centerDist = 0.0f;
			if ( !EvalPointLightUnoccluded( L, rayOrig, g.smoothN, true, opts.lightScale, baseRad, dirToCenter, centerDist ) )
				continue;

			const float effRadius = ( L.sourceRadius > 1e-3f ) ? std::min( L.sourceRadius, centerDist * 0.45f ) : 0.0f;
			if ( effRadius <= 1e-3f )
			{
				Vec3 sumC{};
				Vec3 sumDir{};
				for ( int q = 0; q < 4; ++q )
				{
					Vec3 dirToL{};
					const Vec3 c = EvalPointLight( L, bvh, subOrig[q], g.smoothN, true, static_cast<int32_t>( g.triIdx ),
												   opts.lightScale, dirToL );
					if ( c.x > 0.0f || c.y > 0.0f || c.z > 0.0f )
					{
						sumC = sumC + c;
						sumDir = sumDir + dirToL * Luminance( c );
					}
				}
				sumC = sumC * 0.25f;
				if ( sumC.x > 0.0f || sumC.y > 0.0f || sumC.z > 0.0f )
				{
					direct = direct + sumC;
					deluxeSum = deluxeSum + sumDir * 0.25f;
				}
			}
			else
			{
				// Stratified disk sampling on the emitter sphere (8 samples) paired with 2x2 sub-texel origins
				// eliminates binary staircasing on indoor point/spot shadows (PBR-61).
				constexpr int kPointSamples = 8;
				const Vec3 lp = MakeVec3( L.pos );
				Vec3 lt, lb;
				BuildOnb( dirToCenter, lt, lb );
				const uint32_t lSeed = Hash32( seedBase ^ ( static_cast<uint32_t>( li + 1u ) * 0x9E3779B9u ) );
				const float rotPhi = kTwoPi * HashFloat01( lSeed );
				int visibleCount = 0;
				for ( int s = 0; s < kPointSamples; ++s )
				{
					const float u1 = ( static_cast<float>( s ) + HashFloat01( lSeed + static_cast<uint32_t>( s ) * 2u + 1u ) ) /
									 static_cast<float>( kPointSamples );
					const float r = effRadius * std::sqrt( u1 );
					const float phi = rotPhi + kGoldenAngle * static_cast<float>( s );
					const Vec3 target = lp + lt * ( r * std::cos( phi ) ) + lb * ( r * std::sin( phi ) );
					const Vec3 &so = subOrig[s & 3];
					const Vec3 toSample = target - so;
					const float dLen = Length( toSample );
					if ( dLen < 1e-4f )
						continue;
					const Vec3 dDir = toSample * ( 1.0f / dLen );
					if ( Dot( g.smoothN, dDir ) <= 0.0f )
						continue;
					const float sro[3] = { so.x, so.y, so.z };
					const float srd[3] = { dDir.x, dDir.y, dDir.z };
					if ( !bvh.Shadow( sro, srd, 0.0f, std::max( 0.0f, dLen - 0.5f ), static_cast<int32_t>( g.triIdx ) ) )
						++visibleCount;
				}
				if ( visibleCount > 0 )
				{
					const float vis = static_cast<float>( visibleCount ) / static_cast<float>( kPointSamples );
					const Vec3 c = baseRad * vis;
					direct = direct + c;
					deluxeSum = deluxeSum + dirToCenter * Luminance( c );
				}
			}
		}

		// 4c. Surface emitters (surfacelight triangles): locally filtered by hemisphere
		// and exact unoccluded form factor to prevent cross-room fireflies in interiors.
		if ( !surfEmitters.empty() )
		{
			struct LocalEmitCand {
				uint32_t idx;
				float w;
				float form;
				Vec3 dir;
				float dist;
			};
			thread_local std::vector<LocalEmitCand> localCands;
			localCands.clear();
			float wTotal = 0.0f;

			for ( uint32_t ei = 0; ei < static_cast<uint32_t>( surfEmitters.size() ); ++ei )
			{
				const auto &se = surfEmitters[ei];
				if ( se.triIdx == g.triIdx )
					continue;
				const Vec3 toE = se.center - rayOrig;
				const float d2 = LengthSq( toE );
				if ( d2 < 1.0f || d2 > se.maxDist2 )
					continue;
				const float dist = std::sqrt( d2 );
				const Vec3 dir = toE * ( 1.0f / dist );
				const float nd = Dot( g.smoothN, dir );
				if ( nd <= 0.0f )
					continue;
				const float ed = Dot( se.normal, dir * -1.0f );
				if ( ed <= 0.0f )
					continue;
				const float form = ( se.area * nd * ed ) / ( kPi * ( d2 + se.area * 0.25f ) );
				const float w = Luminance( se.radiance ) * form;
				if ( w < 0.0015f )
					continue;
				localCands.push_back( { ei, w, form, dir, dist } );
				wTotal += w;
			}

			if ( localCands.size() <= 48u )
			{
				// Exact deterministic visit of every contributing local emitter (zero noise).
				for ( const auto &lc : localCands )
				{
					const float rd[3] = { lc.dir.x, lc.dir.y, lc.dir.z };
					if ( bvh.Shadow( ro, rd, 0.0f, std::max( 0.0f, lc.dist - 1.0f ), static_cast<int32_t>( g.triIdx ) ) )
						continue;
					const Vec3 c = surfEmitters[lc.idx].radiance * lc.form;
					direct = direct + c;
					deluxeSum = deluxeSum + lc.dir * Luminance( c );
				}
			}
			else if ( wTotal > 0.0f )
			{
				// Stratified importance sampling weighted by local unoccluded contribution (constant sample weight).
				const int nSamples = 32;
				float run = 0.0f;
				for ( auto &lc : localCands )
				{
					run += lc.w;
					lc.w = run;
				}
				Vec3 emitAccum{};
				for ( int s = 0; s < nSamples; ++s )
				{
					const float xi = ( static_cast<float>( s ) +
									   HashFloat01( seedBase + 101u + static_cast<uint32_t>( s ) * 3u ) ) *
									 ( wTotal / static_cast<float>( nSamples ) );
					auto it = std::lower_bound( localCands.begin(), localCands.end(), xi,
												[]( const LocalEmitCand &a, float v ) { return a.w < v; } );
					if ( it == localCands.end() )
						--it;
					const auto &lc = *it;
					const auto &se = surfEmitters[lc.idx];
					const float rd[3] = { lc.dir.x, lc.dir.y, lc.dir.z };
					if ( bvh.Shadow( ro, rd, 0.0f, std::max( 0.0f, lc.dist - 1.0f ), static_cast<int32_t>( g.triIdx ) ) )
						continue;
					const float pdf = ( Luminance( se.radiance ) * lc.form ) / wTotal;
					const Vec3 c = se.radiance * ( lc.form / std::max( 1e-6f, pdf * static_cast<float>( nSamples ) ) );
					emitAccum = emitAccum + c;
					deluxeSum = deluxeSum + lc.dir * Luminance( c );
				}
				direct = direct + ClampFirefly( emitAccum, opts.fireflyClamp );
			}
		}

		// 4d. If bounces == 0 and sky is enabled, integrate direct sky hemisphere now.
		Vec3 directAndSky = direct;
		if ( opts.bounces == 0 && scene.sky.enabled && opts.giSamples > 0 )
		{
			const float rotU = HashFloat01( seedBase ^ 0x13579BDFu );
			const float rotV = HashFloat01( seedBase ^ 0x2468ACE1u );
			Vec3 skySum{};
			for ( int s = 0; s < opts.giSamples; ++s )
			{
				const Vec3 d = SampleCosineHemisphere( static_cast<uint32_t>( s ),
													   static_cast<uint32_t>( opts.giSamples ), rotU, rotV, g.smoothN );
				const float rd[3] = { d.x, d.y, d.z };
				const RayHit h = bvh.Trace( ro, rd, 0.0f, 1e6f, static_cast<int32_t>( g.triIdx ) );
				if ( !h.hit || h.isSky )
				{
					const Vec3 sk = EvalSkyRadiance( scene.sky, d );
					skySum = skySum + sk;
					deluxeSum = deluxeSum + d * ( Luminance( sk ) * 0.35f / static_cast<float>( opts.giSamples ) );
				}
			}
			directAndSky = directAndSky + skySum * ( 1.0f / static_cast<float>( opts.giSamples ) );
		}

		// Keep pb.direct strictly direct lights (sun/point/surface) so directFrac
		// accurately separates directional vs diffuse sky/GI illumination.
		pb.direct[wt.texelIdx] = direct;
		pb.delta[wt.texelIdx] = directAndSky;
		pb.total[wt.texelIdx] = directAndSky + baseAmbient;
		pb.deluxe[wt.texelIdx] = deluxeSum;
	} );

	// 5. Pass 2: Multi-bounce GI (progressive delta gather, sky counted on bounce 0 only).
	const int bounces = std::clamp( opts.bounces, 0, 8 );
	const int giSamples = std::clamp( opts.giSamples, 1, 512 );

	// Cache per-page base valid masks for dilation.
	std::vector<std::vector<uint8_t>> baseValid( pages.size() );
	for ( size_t p = 0; p < pages.size(); ++p )
	{
		baseValid[p].resize( pages[p].geom.size() );
		for ( size_t i = 0; i < pages[p].geom.size(); ++i )
			baseValid[p][i] = pages[p].geom[i].valid;
	}

	// Helper: estimate outgoing radiance on unlightmapped occluders (misc_model_static
	// trees, foliage canopies, boulders) so GI rays and lightgrid probes do not treat
	// 270 static props as pitch-black holes.
	auto evalUnlightmappedHit = [&]( const BakeTriangle &hitTri, const RayHit &h, const Vec3 &rayOrig,
									 const Vec3 &rayDir ) -> Vec3 {
		Vec3 hitAlbedo = { 0.45f, 0.45f, 0.45f };
		bool isTwoSided = false;
		if ( hitTri.materialIdx < scene.materials.size() )
		{
			const auto &m = scene.materials[hitTri.materialIdx];
			hitAlbedo = MakeVec3( m.albedoLinear );
			isTwoSided = m.isTwoSided;
		}
		const Vec3 skyFill = scene.sky.enabled ? EvalSkyRadiance( scene.sky, { 0.0f, 0.0f, 0.75f } ) : Vec3{};
		if ( isTwoSided )
		{
			// Foliage canopy translucency + diffused sunlight scatter.
			const Vec3 sunFill = scene.sun.enabled ? ( sunRad * 0.25f ) : Vec3{};
			return ( skyFill * 0.65f + sunFill ) * hitAlbedo + skyFill * 0.25f;
		}
		// Opaque static prop (boulder, trunk, riverbank): direct sun + sky hemisphere fill.
		const float w0 = 1.0f - h.u - h.v;
		Vec3 hitN = Normalize( MakeVec3( hitTri.n[0] ) * w0 + MakeVec3( hitTri.n[1] ) * h.u + MakeVec3( hitTri.n[2] ) * h.v,
							   { 0.0f, 0.0f, 1.0f } );
		if ( Dot( hitN, rayDir ) > 0.0f )
			hitN = hitN * -1.0f;
		Vec3 irr = skyFill * 0.65f;
		if ( scene.sun.enabled )
		{
			const float nd = Dot( hitN, sunDir );
			if ( nd > 0.0f )
			{
				const Vec3 hitPos = rayOrig + rayDir * h.t + hitN * rayBias;
				const float hp[3] = { hitPos.x, hitPos.y, hitPos.z };
				const float sd[3] = { sunDir.x, sunDir.y, sunDir.z };
				if ( !bvh.Shadow( hp, sd, 0.0f, 1e6f, static_cast<int32_t>( h.triIdx ) ) )
					irr = irr + sunRad * nd;
			}
		}
		return irr * hitAlbedo;
	};

	for ( int b = 0; b < bounces; ++b )
	{
		// Dilate delta before bounce sampling so rays hitting near chart borders read valid light.
		for ( size_t p = 0; p < pages.size(); ++p )
			DilatePageVec3( pages[p].width, pages[p].height, baseValid[p], pages[p].delta, nullptr, nullptr, 3 );

		ParallelFor( activeTexels.size(), opts.threads, [&]( size_t wi ) {
			const WorkTexel wt = activeTexels[wi];
			PageBuffer &pb = pages[wt.pageIdx];
			const TexelSample &g = pb.geom[wt.texelIdx];
			const Vec3 rayOrig = g.pos + g.geoN * rayBias;
			const float ro[3] = { rayOrig.x, rayOrig.y, rayOrig.z };
			const uint32_t seed = Hash32( wt.pageIdx * 73856093u ^ wt.x * 19349663u ^ wt.y * 83492791u ^
										  static_cast<uint32_t>( b + 1 ) * 2654435761u );
			const float rotU = HashFloat01( seed );
			const float rotV = HashFloat01( seed ^ 0x9E3779B9u );

			Vec3 accum{};
			Vec3 skyDel{};
			for ( int s = 0; s < giSamples; ++s )
			{
				const Vec3 d = SampleCosineHemisphere( static_cast<uint32_t>( s ), static_cast<uint32_t>( giSamples ),
													   rotU, rotV, g.smoothN );
				const float rd[3] = { d.x, d.y, d.z };
				const RayHit h = bvh.Trace( ro, rd, 0.0f, 1e6f, static_cast<int32_t>( g.triIdx ) );
				if ( !h.hit || h.isSky )
				{
					// Count sky emission ONLY on bounce 0 (prevents double-counting sky each bounce).
					if ( b == 0 && scene.sky.enabled )
					{
						const Vec3 sk = EvalSkyRadiance( scene.sky, d );
						accum = accum + sk;
						skyDel = skyDel + d * ( Luminance( sk ) * 0.35f );
					}
					continue;
				}

				const auto &hitTri = scene.triangles[h.triIdx];
				if ( hitTri.lmPage < 0 || static_cast<size_t>( hitTri.lmPage ) >= pages.size() )
				{
					if ( b == 0 )
						accum = accum + evalUnlightmappedHit( hitTri, h, rayOrig, d );
					continue;
				}

				const float w0 = 1.0f - h.u - h.v;
				const float hu = hitTri.uv1[0][0] * w0 + hitTri.uv1[1][0] * h.u + hitTri.uv1[2][0] * h.v;
				const float hv = hitTri.uv1[0][1] * w0 + hitTri.uv1[1][1] * h.u + hitTri.uv1[2][1] * h.v;
				const Vec3 hitRad = SamplePageTotal( pages[static_cast<size_t>( hitTri.lmPage )], hu, hv );

				Vec3 hitAlbedo = { 0.5f, 0.5f, 0.5f };
				if ( hitTri.materialIdx < scene.materials.size() )
					hitAlbedo = MakeVec3( scene.materials[hitTri.materialIdx].albedoLinear );

				// Cosine-weighted hemisphere sampling already divides out cos(theta)/pi.
				accum = accum + ( hitRad * hitAlbedo );
			}

			const float invN = 1.0f / static_cast<float>( giSamples );
			const Vec3 bounceLight = ClampFirefly( accum * invN, opts.fireflyClamp );
			pb.nextDelta[wt.texelIdx] = bounceLight;
			pb.total[wt.texelIdx] = pb.total[wt.texelIdx] + bounceLight;
			if ( b == 0 && scene.sky.enabled )
				pb.deluxe[wt.texelIdx] = pb.deluxe[wt.texelIdx] + skyDel * invN;
		} );

		for ( auto &pb : pages )
			pb.delta.swap( pb.nextDelta );
	}

	// Compute directional fraction (deluxe.a) and normalize deluxe vectors on active texels.
	for ( const auto &wt : activeTexels )
	{
		PageBuffer &pb = pages[wt.pageIdx];
		const TexelSample &g = pb.geom[wt.texelIdx];
		Vec3 d = pb.deluxe[wt.texelIdx];
		const float totalLuma = Luminance( pb.total[wt.texelIdx] );
		const float dirLuma = Luminance( pb.direct[wt.texelIdx] );
		// Allow a subtle sky-direction cue in shadow (up to 25%) so normal maps
		// remain softly legible under open sky without collapsing ambient GI.
		const float skyCue = std::min( Length( d ), totalLuma * 0.25f );
		const float effDir = std::max( dirLuma, skyCue );
		pb.directFrac[wt.texelIdx] =
			( totalLuma > 1e-6f ) ? std::clamp( effDir / totalLuma, 0.0f, 0.85f ) : 0.0f;

		if ( LengthSq( d ) < 1e-8f )
			d = g.smoothN;
		else
			d = Normalize( d, g.smoothN );
		pb.deluxe[wt.texelIdx] = d;
	}

	// 6. Pass 3: Edge-stopping A-Trous denoising strictly on indirect GI + sky (PBR-61).
	// Denoising only indirect bounces leaves anti-aliased direct sun/point soft penumbras
	// intact instead of edge-stopping staircase artifacts along direct shadow boundaries.
	if ( opts.denoise )
	{
		for ( auto &pb : pages )
		{
			const size_t n = pb.total.size();
			for ( size_t i = 0; i < n; ++i )
			{
				if ( pb.geom[i].valid == 1u )
				{
					const Vec3 ind = pb.total[i] - pb.direct[i] - baseAmbient;
					pb.total[i] = { std::max( 0.0f, ind.x ), std::max( 0.0f, ind.y ), std::max( 0.0f, ind.z ) };
				}
			}
			DenoisePageATrous( pb, scene.metresPerUnit, opts.threads );
			for ( size_t i = 0; i < n; ++i )
			{
				if ( pb.geom[i].valid == 1u )
					pb.total[i] = pb.direct[i] + pb.total[i] + baseAmbient;
			}
		}
	}

	// 7. Pass 4: Final dilation AFTER all bounces and denoising (fixes DF2's post-bounce gap & ASan OOB).
	for ( size_t p = 0; p < pages.size(); ++p )
	{
		DilatePageVec3( pages[p].width, pages[p].height, baseValid[p], pages[p].total,
						opts.bakeDeluxe ? &pages[p].deluxe : nullptr,
						opts.bakeDeluxe ? &pages[p].directFrac : nullptr, 6 );
	}

	// Pack lightmaps + linear deluxe into dfl::LightFile.
	outLight = dfl::LightFile{};
	outLight.bakerVersion = 1;
	outLight.geometryHash = scene.geometryHash;
	outLight.lightmapFormat = dfl::LightmapFormat::Rgba16fLinear;
	outLight.hasDeluxe = opts.bakeDeluxe;
	outLight.pages.resize( pages.size() );

	for ( size_t p = 0; p < pages.size(); ++p )
	{
		const auto &pb = pages[p];
		auto &dst = outLight.pages[p];
		dst.width = pb.width;
		dst.height = pb.height;
		const size_t n = static_cast<size_t>( pb.width ) * pb.height;
		dst.pixels.resize( n * 8u );
		if ( opts.bakeDeluxe )
			dst.deluxe.resize( n * 8u );

		for ( size_t i = 0; i < n; ++i )
		{
			const Vec3 &c = pb.total[i];
			WriteHalfLe( &dst.pixels[i * 8u + 0u], c.x );
			WriteHalfLe( &dst.pixels[i * 8u + 2u], c.y );
			WriteHalfLe( &dst.pixels[i * 8u + 4u], c.z );
			WriteHalfLe( &dst.pixels[i * 8u + 6u], 1.0f );
			outStats.peakLightmap = std::max( outStats.peakLightmap, std::max( c.x, std::max( c.y, c.z ) ) );

			if ( opts.bakeDeluxe )
			{
				const Vec3 d = Normalize( pb.deluxe[i], { 0.0f, 0.0f, 1.0f } );
				WriteHalfLe( &dst.deluxe[i * 8u + 0u], d.x * 0.5f + 0.5f );
				WriteHalfLe( &dst.deluxe[i * 8u + 2u], d.y * 0.5f + 0.5f );
				WriteHalfLe( &dst.deluxe[i * 8u + 4u], d.z * 0.5f + 0.5f );
				WriteHalfLe( &dst.deluxe[i * 8u + 6u], std::clamp( pb.directFrac[i], 0.0f, 1.0f ) );
			}
		}
	}

	// 8. Pass 5: Multithreaded 4-style HDR LightGrid (PBR-48, F16Hdr + uint32 palette indices).
	if ( opts.bakeGrid && scene.grid.enabled &&
		 scene.grid.bounds[0] > 0 && scene.grid.bounds[1] > 0 && scene.grid.bounds[2] > 0 )
	{
		const uint64_t totalCells =
			static_cast<uint64_t>( scene.grid.bounds[0] ) * scene.grid.bounds[1] * scene.grid.bounds[2];
		if ( totalCells > 16777216ull )
		{
			outError = "BakeFull: lightgrid exceeds 16M cells";
			return false;
		}

		const int gridSamples = std::clamp( opts.gridSamples, 8, 128 );
		std::vector<Vec3> sphereDirs( static_cast<size_t>( gridSamples ) );
		for ( int s = 0; s < gridSamples; ++s )
		{
			const float z = 1.0f - ( 2.0f * ( static_cast<float>( s ) + 0.5f ) ) / static_cast<float>( gridSamples );
			const float r = std::sqrt( std::max( 0.0f, 1.0f - z * z ) );
			const float phi = kGoldenAngle * static_cast<float>( s );
			sphereDirs[static_cast<size_t>( s )] = { r * std::cos( phi ), r * std::sin( phi ), z };
		}

		std::vector<dfl::LightGridCell> rawCells( static_cast<size_t>( totalCells ) );
		const uint32_t bx = scene.grid.bounds[0];
		const uint32_t by = scene.grid.bounds[1];
		const uint32_t bz = scene.grid.bounds[2];
		Vec3 gridSunT{}, gridSunB{};
		if ( scene.sun.enabled )
			BuildOnb( sunDir, gridSunT, gridSunB );
		const float gridSunConeRad = std::max( scene.sun.angularRadiusRad, 0.035f );

		ParallelFor( static_cast<size_t>( bz ) * by, opts.threads, [&]( size_t row ) {
			const uint32_t gz = static_cast<uint32_t>( row / by );
			const uint32_t gy = static_cast<uint32_t>( row % by );
			for ( uint32_t gx = 0; gx < bx; ++gx )
			{
				const size_t cellIdx = ( static_cast<size_t>( gz ) * by + gy ) * bx + gx;
				dfl::LightGridCell &cell = rawCells[cellIdx];
				cell.styles[0] = cell.styles[1] = cell.styles[2] = cell.styles[3] = 255u;

				Vec3 p = {
					scene.grid.origin[0] + static_cast<float>( gx ) * scene.grid.cellSize[0],
					scene.grid.origin[1] + static_cast<float>( gy ) * scene.grid.cellSize[1],
					scene.grid.origin[2] + static_cast<float>( gz ) * scene.grid.cellSize[2],
				};

				// Detect if cell is buried inside solid geometry or underneath one-sided terrain.
				auto probeInsideSolid = [&]( const Vec3 &pt ) -> bool {
					if ( bvh.Empty() )
						return false;
					const float o[3] = { pt.x, pt.y, pt.z };
					// A ray straight up hitting the backface of solid geometry (e.g. underside
					// of one-sided terrain above a bottom skybox) reliably flags underground cells.
					const float up[3] = { 0.0f, 0.0f, 1.0f };
					const RayHit hUp = bvh.Trace( o, up, 0.0f, 1e6f, -1 );
					if ( hUp.hit && !hUp.isSky && !hUp.isTwoSided && !hUp.frontFace )
						return true;

					int backHits = 0;
					int solidHits = 0;
					const int checkN = std::min( 12, gridSamples );
					for ( int s = 0; s < checkN; ++s )
					{
						const Vec3 &d = sphereDirs[static_cast<size_t>( ( s * gridSamples ) / checkN )];
						const float rd[3] = { d.x, d.y, d.z };
						const RayHit h = bvh.Trace( o, rd, 0.0f, 1e6f, -1 );
						if ( h.hit && !h.isSky && !h.isTwoSided )
						{
							++solidHits;
							if ( !h.frontFace )
								++backHits;
						}
					}
					return ( solidHits > 0 && backHits * 2 > solidHits );
				};

				if ( probeInsideSolid( p ) )
				{
					// Try gentle nudge out of wall along +/- cell axes before declaring LS_NONE.
					static constexpr float kNudge[6][3] = {
						{ 0.35f, 0.0f, 0.0f }, { -0.35f, 0.0f, 0.0f },
						{ 0.0f, 0.35f, 0.0f }, { 0.0f, -0.35f, 0.0f },
						{ 0.0f, 0.0f, 0.35f }, { 0.0f, 0.0f, -0.35f },
					};
					bool rescued = false;
					for ( int k = 0; k < 6; ++k )
					{
						const Vec3 cand = {
							p.x + kNudge[k][0] * scene.grid.cellSize[0],
							p.y + kNudge[k][1] * scene.grid.cellSize[1],
							p.z + kNudge[k][2] * scene.grid.cellSize[2],
						};
						if ( !probeInsideSolid( cand ) )
						{
							p = cand;
							rescued = true;
							break;
						}
					}
					if ( !rescued )
						continue; // stays LS_NONE
				}

				const float po[3] = { p.x, p.y, p.z };
				Vec3 styleAmb[4]{};
				Vec3 styleDir[4]{};
				bool styleUsed[4] = { true, false, false, false };
				Vec3 domDir{};

				// Direct sun contribution into style 0 (ENG-45 / BUG-13):
				// 16-ray Vogel solar-disk + wall-safe +/-0.35*cellSize spatial jitter bundle
				// prevents single-leaf binary 0%/100% swings on props & trees without leaking across walls.
				if ( scene.sun.enabled )
				{
					constexpr int kGridSunSamples = 16;
					const uint32_t cellSeed = Hash32( static_cast<uint32_t>( cellIdx ) * 0x9E3779B9u ^ 0x517CC1B7u );
					const float rotPhi = kTwoPi * HashFloat01( cellSeed );
					int sunVisible = 0;
					for ( int s = 0; s < kGridSunSamples; ++s )
					{
						const uint32_t sSeed = cellSeed + static_cast<uint32_t>( s ) * 4u + 1u;
						const float u1 = ( static_cast<float>( s ) + HashFloat01( sSeed ) ) /
										 static_cast<float>( kGridSunSamples );
						const float rAng = gridSunConeRad * std::sqrt( u1 );
						const float phi = rotPhi + kGoldenAngle * static_cast<float>( s );
						const Vec3 d = Normalize(
							sunDir + gridSunT * ( rAng * std::cos( phi ) ) + gridSunB * ( rAng * std::sin( phi ) ),
							sunDir );

						// ENG-52 (BUG-16): cap vertical jitter to 16 u (and horizontal to 24 u)
						// so tall 128 u lightgrid cells never jump over doorways/overhangs and
						// leak direct sunlight onto NPCs standing in building shadow.
						const float maxJx = std::min( 0.35f * scene.grid.cellSize[0], 24.0f );
						const float maxJy = std::min( 0.35f * scene.grid.cellSize[1], 24.0f );
						const float maxJz = std::min( 0.35f * scene.grid.cellSize[2], 16.0f );
						const Vec3 jVec = {
							( HashFloat01( sSeed + 1u ) * 2.0f - 1.0f ) * maxJx,
							( HashFloat01( sSeed + 2u ) * 2.0f - 1.0f ) * maxJy,
							( HashFloat01( sSeed + 3u ) * 2.0f - 1.0f ) * maxJz,
						};
						Vec3 sampleP = p;
						const float jLen = Length( jVec );
						if ( jLen > 1e-3f )
						{
							const float jDir[3] = { jVec.x / jLen, jVec.y / jLen, jVec.z / jLen };
							const RayHit hWall = bvh.Trace( po, jDir, 0.0f, jLen, -1 );
							if ( !hWall.hit || hWall.isSky )
								sampleP = p + jVec;
						}

						const float so[3] = { sampleP.x, sampleP.y, sampleP.z };
						const float rd[3] = { d.x, d.y, d.z };
						const RayHit h = bvh.Trace( so, rd, 0.0f, 1e6f, -1 );
						if ( !h.hit || h.isSky )
							++sunVisible;
					}
					if ( sunVisible > 0 )
					{
						const float sunVis = static_cast<float>( sunVisible ) / static_cast<float>( kGridSunSamples );
						const Vec3 directSun = sunRad * sunVis;
						styleDir[0] = styleDir[0] + directSun;
						domDir = domDir + sunDir * Luminance( directSun );
					}
				}

				// Point/spot lights across styles 0..3.
				for ( const auto &L : scene.pointLights )
				{
					const uint8_t st = ( L.style < 4u ) ? L.style : 0u;
					Vec3 dirToL{};
					const Vec3 c = EvalPointLight( L, bvh, p, { 0.0f, 0.0f, 1.0f }, false, -1, opts.lightScale, dirToL );
					if ( c.x > 0.0f || c.y > 0.0f || c.z > 0.0f )
					{
						styleUsed[st] = true;
						styleDir[st] = styleDir[st] + c * 0.55f;
						styleAmb[st] = styleAmb[st] + c * 0.45f;
						domDir = domDir + dirToL * Luminance( c );
					}
				}

				// Indirect environment + sky via Fibonacci sphere gather from baked lightmaps.
				Vec3 envSum{};
				Vec3 envDirSum{};
				Vec3 hemiUpSum{};
				int hemiUpCount = 0;
				for ( int s = 0; s < gridSamples; ++s )
				{
					const Vec3 &d = sphereDirs[static_cast<size_t>( s )];
					const float rd[3] = { d.x, d.y, d.z };
					const RayHit h = bvh.Trace( po, rd, 0.0f, 1e6f, -1 );
					Vec3 sampleRad{};
					if ( !h.hit || h.isSky )
					{
						if ( scene.sky.enabled )
							sampleRad = EvalSkyRadiance( scene.sky, d );
					}
					else
					{
						const auto &hitTri = scene.triangles[h.triIdx];
						if ( hitTri.lmPage >= 0 && static_cast<size_t>( hitTri.lmPage ) < pages.size() )
						{
							const float w0 = 1.0f - h.u - h.v;
							const float hu = hitTri.uv1[0][0] * w0 + hitTri.uv1[1][0] * h.u + hitTri.uv1[2][0] * h.v;
							const float hv = hitTri.uv1[0][1] * w0 + hitTri.uv1[1][1] * h.u + hitTri.uv1[2][1] * h.v;
							Vec3 hitAlbedo = { 0.5f, 0.5f, 0.5f };
							if ( hitTri.materialIdx < scene.materials.size() )
								hitAlbedo = MakeVec3( scene.materials[hitTri.materialIdx].albedoLinear );
							sampleRad = SamplePageFinal( pages[static_cast<size_t>( hitTri.lmPage )], hu, hv ) * hitAlbedo;
						}
						else
						{
							sampleRad = evalUnlightmappedHit( hitTri, h, p, d );
						}
					}
					envSum = envSum + sampleRad;
					envDirSum = envDirSum + d * Luminance( sampleRad );
					if ( d.z >= 0.0f )
					{
						hemiUpSum = hemiUpSum + sampleRad;
						++hemiUpCount;
					}
				}

				const float invS = 1.0f / static_cast<float>( gridSamples );
				const Vec3 envAvg = envSum * invS;
				const Vec3 hemiUpAvg = ( hemiUpCount > 0 ) ? ( hemiUpSum * ( 1.0f / static_cast<float>( hemiUpCount ) ) ) : envAvg;
				// Match lightmap hemisphere sky/GI fill: averaging over the full 4pi
				// sphere dilutes outdoor sky fill by dark ground below; taking the
				// max of full-sphere and 70% upper-hemisphere keeps outdoor shadowed
				// models aligned with adjacent shaded world lightmaps without inflating
				// indoor rooms lit from below or sides.
				const Vec3 ambEnv = {
					std::max( envAvg.x, hemiUpAvg.x * 0.70f ),
					std::max( envAvg.y, hemiUpAvg.y * 0.70f ),
					std::max( envAvg.z, hemiUpAvg.z * 0.70f ),
				};
				// In shadowed cells (no direct sun/point light), shift part of the
				// hemisphere sky fill into the directional sky component (energy-conserving
				// at mean N.L ~= 0.5) so normal-mapped props and characters in canyon shade
				// retain crisp directional sky relief instead of flat isotropic ambient.
				if ( Luminance( styleDir[0] ) > 0.05f )
				{
					styleAmb[0] = styleAmb[0] + baseAmbient + ambEnv;
					styleDir[0] = styleDir[0] + envAvg * 0.25f;
				}
				else
				{
					styleAmb[0] = styleAmb[0] + baseAmbient + ambEnv * 0.78f;
					styleDir[0] = styleDir[0] + ambEnv * 0.44f;
				}
				domDir = domDir + envDirSum * invS;

				const Vec3 finalDir = Normalize( domDir, { 0.0f, 0.0f, 1.0f } );
				const float fd[3] = { finalDir.x, finalDir.y, finalDir.z };
				EncodeLatLong( fd, cell.latLong );

				int slot = 0;
				for ( int st = 0; st < 4; ++st )
				{
					if ( !styleUsed[st] )
						continue;
					cell.styles[slot] = static_cast<uint8_t>( st );
					cell.ambient[slot][0] = styleAmb[st].x;
					cell.ambient[slot][1] = styleAmb[st].y;
					cell.ambient[slot][2] = styleAmb[st].z;
					cell.direct[slot][0] = styleDir[st].x;
					cell.direct[slot][1] = styleDir[st].y;
					cell.direct[slot][2] = styleDir[st].z;
					++slot;
				}
			}
		} );

		// Deduplicate raw cells into compact palette with uint32 indices.
		outLight.hasGrid = true;
		outLight.grid.format = dfl::LightGridFormat::F16Hdr;
		std::memcpy( outLight.grid.origin, scene.grid.origin, sizeof( scene.grid.origin ) );
		std::memcpy( outLight.grid.cellSize, scene.grid.cellSize, sizeof( scene.grid.cellSize ) );
		std::memcpy( outLight.grid.bounds, scene.grid.bounds, sizeof( scene.grid.bounds ) );
		outLight.grid.indices.resize( static_cast<size_t>( totalCells ) );
		outLight.grid.palette.clear();

		std::unordered_map<GridCellKey, uint32_t, GridCellKeyHash> palMap;
		palMap.reserve( std::min<size_t>( static_cast<size_t>( totalCells ), 65536u ) );

		for ( size_t i = 0; i < rawCells.size(); ++i )
		{
			const auto &c = rawCells[i];
			GridCellKey key{};
			std::memcpy( key.styles, c.styles, 4 );
			std::memcpy( key.latLong, c.latLong, 2 );
			for ( int s = 0; s < 4; ++s )
			{
				for ( int ch = 0; ch < 3; ++ch )
				{
					const float av = ( std::isfinite( c.ambient[s][ch] ) && c.ambient[s][ch] > 0.0f ) ? c.ambient[s][ch] : 0.0f;
					const float dv = ( std::isfinite( c.direct[s][ch] ) && c.direct[s][ch] > 0.0f ) ? c.direct[s][ch] : 0.0f;
					key.amb[s][ch] = dfl::FloatToHalf( av );
					key.dir[s][ch] = dfl::FloatToHalf( dv );
					outStats.peakGrid = std::max( outStats.peakGrid, std::max( av, dv ) );
				}
			}
			auto [it, inserted] = palMap.emplace( key, static_cast<uint32_t>( outLight.grid.palette.size() ) );
			if ( inserted )
				outLight.grid.palette.push_back( c );
			outLight.grid.indices[i] = it->second;
		}

		outStats.gridCells = static_cast<uint32_t>( totalCells );
		outStats.gridPalette = static_cast<uint32_t>( outLight.grid.palette.size() );
	}

	const auto t1 = std::chrono::steady_clock::now();
	outStats.elapsedMs = std::chrono::duration<double, std::milli>( t1 - t0 ).count();
	return true;
}

} // namespace df3::bake
