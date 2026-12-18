/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for native .dfw BVH collision loader & tracer (src/core/cm_dfw.cpp, WLD-07):
//   - colMesh-only maps (0 hulls, collision.glb) + submodels + Moller-Trumbore rays
//   - exact 13-axis SAT swept & stationary AABB vs triangle (zero fake 0.5u prism!)
//   - per-side hull surfaceFlags + non-axial 4-plane tetrahedron hull (no i=6 assumption)
//   - EVO-01 trace invariance across radical scene.glb + weld edits
//   - near-child-first ray-slab BVH pruning on diagonal rays (real c_brush_traces)
//   - direct TempBox AABB queries (replaces CM_InitBoxHull)

#include "src/asset/dfw.h"
#include "src/core/cm_dfw.h"
#include "tools/convert/level_compile.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace
{

std::vector<uint8_t> gMockDfwBytes;
std::string gMockDfwPath;

} // namespace

vec3_t vec3_origin = { 0.0f, 0.0f, 0.0f };
int c_pointcontents = 0;
int c_traces = 0;
int c_brush_traces = 0;
int c_patch_traces = 0;

void Q_strncpyz( char *dest, const char *src, int destsize )
{
	if ( !dest || destsize < 1 )
		return;
	if ( !src )
	{
		dest[0] = '\0';
		return;
	}
	int i = 0;
	for ( ; i < destsize - 1 && src[i] != '\0'; ++i )
		dest[i] = src[i];
	dest[i] = '\0';
}

int QDECL Com_sprintf( char *dest, int size, const char *fmt, ... )
{
	va_list ap;
	va_start( ap, fmt );
	const int n = std::vsnprintf( dest, (size_t)size, fmt, ap );
	va_end( ap );
	return n;
}

void QDECL Com_Printf( const char * /*fmt*/, ... ) {}

void NORETURN QDECL Com_Error( int /*code*/, const char *fmt, ... )
{
	va_list ap;
	va_start( ap, fmt );
	std::vfprintf( stderr, fmt, ap );
	std::fprintf( stderr, "\n" );
	va_end( ap );
	std::abort();
}

long FS_ReadFile( const char *qpath, void **buffer )
{
	if ( !qpath || gMockDfwPath != qpath || gMockDfwBytes.empty() )
	{
		if ( buffer )
			*buffer = nullptr;
		return -1;
	}
	if ( buffer )
	{
		void *copy = std::malloc( gMockDfwBytes.size() );
		std::memcpy( copy, gMockDfwBytes.data(), gMockDfwBytes.size() );
		*buffer = copy;
	}
	return (long)gMockDfwBytes.size();
}

void FS_FreeFile( void *buffer )
{
	std::free( buffer );
}

extern "C" {
void VectorCopy( const vec3_t vecIn, vec3_t vecOut )
{
	vecOut[0] = vecIn[0];
	vecOut[1] = vecIn[1];
	vecOut[2] = vecIn[2];
}
}

namespace
{

int gFailures = 0;

void Check( bool cond, const char *msg )
{
	if ( !cond )
	{
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++gFailures;
	}
}

void FillTraceWork( traceWork_t &tw,
					const float start[3],
					const float end[3],
					const float mins[3],
					const float maxs[3],
					int mask )
{
	std::memset( static_cast<void *>( &tw ), 0, sizeof( tw ) );
	tw.trace.fraction = 1.0f;
	tw.contents = mask;

	float offset[3];
	for ( int i = 0; i < 3; ++i )
	{
		offset[i] = ( mins[i] + maxs[i] ) * 0.5f;
		tw.size[0][i] = mins[i] - offset[i];
		tw.size[1][i] = maxs[i] - offset[i];
		tw.start[i] = start[i] + offset[i];
		tw.end[i] = end[i] + offset[i];
	}
	tw.offsets[0][0] = tw.size[0][0]; tw.offsets[0][1] = tw.size[0][1]; tw.offsets[0][2] = tw.size[0][2];
	tw.offsets[1][0] = tw.size[1][0]; tw.offsets[1][1] = tw.size[0][1]; tw.offsets[1][2] = tw.size[0][2];
	tw.offsets[2][0] = tw.size[0][0]; tw.offsets[2][1] = tw.size[1][1]; tw.offsets[2][2] = tw.size[0][2];
	tw.offsets[3][0] = tw.size[1][0]; tw.offsets[3][1] = tw.size[1][1]; tw.offsets[3][2] = tw.size[0][2];
	tw.offsets[4][0] = tw.size[0][0]; tw.offsets[4][1] = tw.size[0][1]; tw.offsets[4][2] = tw.size[1][2];
	tw.offsets[5][0] = tw.size[1][0]; tw.offsets[5][1] = tw.size[0][1]; tw.offsets[5][2] = tw.size[1][2];
	tw.offsets[6][0] = tw.size[0][0]; tw.offsets[6][1] = tw.size[1][1]; tw.offsets[6][2] = tw.size[1][2];
	tw.offsets[7][0] = tw.size[1][0]; tw.offsets[7][1] = tw.size[1][1]; tw.offsets[7][2] = tw.size[1][2];

	for ( int i = 0; i < 3; ++i )
	{
		tw.bounds[0][i] = std::min( tw.start[i], tw.end[i] ) + tw.size[0][i];
		tw.bounds[1][i] = std::max( tw.start[i], tw.end[i] ) + tw.size[1][i];
	}
	if ( tw.size[0][0] == 0.0f && tw.size[0][1] == 0.0f && tw.size[0][2] == 0.0f )
	{
		tw.isPoint = qtrue;
		tw.extents[0] = tw.extents[1] = tw.extents[2] = 0.0f;
	}
	else
	{
		tw.isPoint = qfalse;
		tw.extents[0] = tw.size[1][0];
		tw.extents[1] = tw.size[1][1];
		tw.extents[2] = tw.size[1][2];
	}
}

void RunDfwTrace( const DfwClipWorld &cm,
				  trace_t &out,
				  const float start[3],
				  const float end[3],
				  const float mins[3],
				  const float maxs[3],
				  int localSubModel,
				  int mask )
{
	traceWork_t tw;
	FillTraceWork( tw, start, end, mins, maxs, mask );

	if ( start[0] == end[0] && start[1] == end[1] && start[2] == end[2] )
		CM_DfwPositionTest( cm, &tw, localSubModel );
	else
		CM_DfwTrace( cm, &tw, localSubModel );

	for ( int i = 0; i < 3; ++i )
		tw.trace.endpos[i] = start[i] + tw.trace.fraction * ( end[i] - start[i] );
	out = tw.trace;
}

df3convert::SceneMesh MakeQuad( const std::string &name,
								const std::string &mat,
								const float p0[3],
								const float p1[3],
								const float p2[3],
								const float p3[3],
								const float n[3],
								uint32_t modelIdx = 0 )
{
	df3convert::SceneMesh m;
	m.name = name;
	m.material = mat;
	m.modelIdx = modelIdx;
	const float *pts[4] = { p0, p1, p2, p3 };
	for ( int i = 0; i < 4; ++i )
	{
		m.positions.insert( m.positions.end(), { pts[i][0], pts[i][1], pts[i][2] } );
		m.normals.insert( m.normals.end(), { n[0], n[1], n[2] } );
		m.uv0.insert( m.uv0.end(), { (float)( i & 1 ), (float)( ( i >> 1 ) & 1 ) } );
	}
	m.indices = { 0, 1, 2, 0, 2, 3 };
	return m;
}

bool LoadWorldIntoClipWorld( const dfw::World &world, DfwClipWorld &cm )
{
	std::string err;
	if ( !dfw::WriteBytes( world, gMockDfwBytes, err ) )
		return false;
	gMockDfwPath = "level/testgeo.dfw";
	cm.Reset();
	unsigned int checksum = 0;
	return CM_TryLoadDfwMap( "maps/testgeo.bsp", cm, &checksum ) == qtrue;
}

void TestColMeshOnlyMapAndSubmodels()
{
	df3convert::LevelSource src;
	src.materials.push_back( { "texture/stone", 0x10u, 1u } );

	// World wall at x = 100 (normal -X, CW facing -X).
	const float w0[3] = { 100, -128, 0 };
	const float w1[3] = { 100, -128, 128 };
	const float w2[3] = { 100, 128, 128 };
	const float w3[3] = { 100, 128, 0 };
	const float wn[3] = { -1, 0, 0 };
	auto colWall = MakeQuad( "col_wall", "texture/stone", w0, w1, w2, w3, wn, 0 );
	colWall.surfaceFlags = dfw::kSurfMetalSteps;

	// Submodel *1 door panel at x = 40.
	const float d0[3] = { 40, -64, 0 };
	const float d1[3] = { 40, -64, 96 };
	const float d2[3] = { 40, 64, 96 };
	const float d3[3] = { 40, 64, 0 };
	auto colDoor = MakeQuad( "col_door", "texture/stone", d0, d1, d2, d3, wn, 1 );
	colDoor.contentFlags = dfw::kContentSolid;
	colDoor.surfaceFlags = dfw::kSurfSlick;

	src.collisionMeshes = { colWall, colDoor };

	// Visual-only wall at x = 20 (NOT in COLL!).
	const float v0[3] = { 20, -128, 0 };
	const float v1[3] = { 20, -128, 128 };
	const float v2[3] = { 20, 128, 128 };
	const float v3[3] = { 20, 128, 0 };
	src.meshes = { MakeQuad( "visual_only_wall", "texture/stone", v0, v1, v2, v3, wn, 0 ) };

	dfw::World world;
	df3convert::CompileOptions opt;
	std::string err;
	Check( df3convert::CompileLevel( src, 42u, opt, world, nullptr, err ), "CompileLevel colMesh-only map" );

	DfwClipWorld cm;
	Check( LoadWorldIntoClipWorld( world, cm ), "CM_TryLoadDfwMap loads colMesh-only map" );
	Check( cm.hulls.empty(), "map really has 0 hulls" );
	Check( ( CM_DfwOrContents( cm ) & CONTENTS_SOLID ) != 0,
		   "CM_DfwOrContents includes colMeshes on 0-hull map" );
	Check( cm.submodels.size() >= 2 && ( CM_DfwSubModelContents( cm, cm.submodels[1] ) & CONTENTS_SOLID ) != 0,
		   "CM_DfwSubModelContents returns submodel colMesh contents" );

	// Swept player box trace along +X: passes visual wall at x=20 and stops at x=100-15-0.125 = 84.875.
	const float start[3] = { -20, 0, 40 };
	const float end[3] = { 160, 0, 40 };
	const float mins[3] = { -15, -15, -24 };
	const float maxs[3] = { 15, 15, 32 };
	trace_t tr;
	RunDfwTrace( cm, tr, start, end, mins, maxs, 0, CONTENTS_SOLID );
	Check( tr.fraction < 1.0f, "world box trace hits collision.glb wall" );
	Check( std::fabs( tr.endpos[0] - 84.875f ) < 0.05f, "world box trace stops at exact 100 - 15 - 0.125" );
	Check( tr.plane.normal[0] < -0.99f, "world box trace normal faces -X" );
	Check( ( tr.surfaceFlags & (int)dfw::kSurfMetalSteps ) != 0, "world ColMesh trace returns surfaceFlags" );

	// Point ray (Moller-Trumbore) from front (+X) and from back (-X):
	// Must stop at 100 - 0.125 = 99.875 from front, and at 100 + 0.125 = 100.125 from back (NO 0.5u prism!).
	const float zero[3] = { 0, 0, 0 };
	const float rFront0[3] = { 0, 0, 64 };
	const float rFront1[3] = { 200, 0, 64 };
	trace_t trRayF;
	RunDfwTrace( cm, trRayF, rFront0, rFront1, zero, zero, 0, CONTENTS_SOLID );
	Check( trRayF.fraction < 1.0f && std::fabs( trRayF.endpos[0] - 99.875f ) < 0.05f,
		   "Moller-Trumbore front ray stops at exact 99.875" );
	Check( trRayF.plane.normal[0] < -0.99f, "Moller-Trumbore front ray normal faces -X" );

	trace_t trRayB;
	RunDfwTrace( cm, trRayB, rFront1, rFront0, zero, zero, 0, CONTENTS_SOLID );
	Check( trRayB.fraction < 1.0f && std::fabs( trRayB.endpos[0] - 100.125f ) < 0.05f,
		   "Moller-Trumbore back ray stops at exact 100.125 (zero 0.5u slab distortion)" );
	Check( trRayB.plane.normal[0] > 0.99f, "Moller-Trumbore back ray normal faces +X" );

	// Stationary box standing 0.25u behind the thin wall (x = [100.25..130.25]):
	// Old 0.5u prism falsely flagged startsolid/allsolid here; exact 13-axis SAT must NOT!
	const float behindPos[3] = { 115.25f, 0, 40 };
	trace_t trBehind;
	RunDfwTrace( cm, trBehind, behindPos, behindPos, mins, maxs, 0, CONTENTS_SOLID );
	Check( !trBehind.startsolid && !trBehind.allsolid && trBehind.fraction == 1.0f,
		   "exact 13-axis SAT has zero fake 0.5u back-slab behind thin wall" );

	// Stationary box straddling the wall at x = 100 MUST report startsolid + allsolid.
	const float onWallPos[3] = { 100.0f, 0, 40 };
	trace_t trOnWall;
	RunDfwTrace( cm, trOnWall, onWallPos, onWallPos, mins, maxs, 0, CONTENTS_SOLID );
	Check( trOnWall.startsolid && trOnWall.allsolid && trOnWall.fraction == 0.0f,
		   "exact 13-axis SAT detects stationary AABB straddling thin wall" );

	// Non-matching content mask passes through cleanly.
	trace_t trMiss;
	RunDfwTrace( cm, trMiss, start, end, mins, maxs, 0, CONTENTS_WATER );
	Check( trMiss.fraction == 1.0f, "trace ignores ColMesh with non-matching contents mask" );

	// Submodel *1 trace hits door at x = 40 - 15 - 0.125 = 24.875.
	trace_t trDoor;
	RunDfwTrace( cm, trDoor, start, end, mins, maxs, 1, CONTENTS_SOLID );
	Check( trDoor.fraction < 1.0f && std::fabs( trDoor.endpos[0] - 24.875f ) < 0.05f,
		   "submodel *1 ColMesh trace hits x=40 door" );
	Check( ( trDoor.surfaceFlags & (int)dfw::kSurfSlick ) != 0, "submodel ColMesh returns its surfaceFlags" );

	CM_FreeDfwData( cm );
}

void TestSlopedTriangle13AxisSAT()
{
	// 45-degree sloped ramp from (0, -64, 0) to (100, -64, 100), normal (-invSqrt2, 0, +invSqrt2).
	df3convert::LevelSource src;
	src.materials.push_back( { "texture/ramp", 0x0040u, 1u } );

	const float p0[3] = { 0, -64, 0 };
	const float p1[3] = { 100, -64, 100 };
	const float p2[3] = { 100, 64, 100 };
	const float p3[3] = { 0, 64, 0 };
	const float invS2 = 0.70710678f;
	const float n[3] = { -invS2, 0, invS2 };
	auto ramp = MakeQuad( "col_ramp", "texture/ramp", p0, p1, p2, p3, n, 0 );
	ramp.surfaceFlags = dfw::kSurfNoMarks;
	src.collisionMeshes = { ramp };
	src.meshes = { ramp };

	dfw::World world;
	df3convert::CompileOptions opt;
	std::string err;
	Check( df3convert::CompileLevel( src, 77u, opt, world, nullptr, err ), "CompileLevel sloped ramp" );

	DfwClipWorld cm;
	Check( LoadWorldIntoClipWorld( world, cm ), "load sloped ramp" );

	// Drop symmetric box [-10..10]^3 straight down at x=50 from z=120 to z=0.
	// Triangle plane: -x + z = 0 (z = x). Lowest corner hitting the plane is (x+10, z-10) -> (60, z-10) on z=x -> z = 70.
	// With 0.125u pullback along normal (-1/sqrt2, 0, 1/sqrt2): vertical pullback = 0.125 * sqrt(2) ~= 0.1768 -> z ~= 70.177.
	const float mins[3] = { -10, -10, -10 };
	const float maxs[3] = { 10, 10, 10 };
	const float start[3] = { 50, 0, 120 };
	const float end[3] = { 50, 0, 0 };
	trace_t tr;
	RunDfwTrace( cm, tr, start, end, mins, maxs, 0, CONTENTS_SOLID );
	Check( tr.fraction < 1.0f && !tr.startsolid, "box drop hits 45-degree ramp" );
	Check( std::fabs( tr.endpos[2] - 70.1768f ) < 0.05f, "box drop stops at exact 70 + 0.125*sqrt(2)" );
	Check( std::fabs( tr.plane.normal[0] + invS2 ) < 0.01f && std::fabs( tr.plane.normal[2] - invS2 ) < 0.01f,
		   "box drop returns exact 45-degree ramp normal" );

	// Grazing edge test: box passing above the top ridge (x=100, z=100) by 1u should NOT hit;
	// box grazing diagonally at z=105 moving from (60, 0, 105) to (130, 0, 105) hits top ridge at x = 100 - 10 or ramp face.
	const float hi0[3] = { 50, 0, 111.5f };
	const float hi1[3] = { 150, 0, 111.5f };
	trace_t trOver;
	RunDfwTrace( cm, trOver, hi0, hi1, mins, maxs, 0, CONTENTS_SOLID );
	Check( trOver.fraction == 1.0f, "box 1.5u above ramp ridge clears cleanly" );

	// Stationary box standing 0.25u behind the 45-degree ramp back face (inside its AABB!):
	// Ramp plane: (-x + z)/sqrt2 = 0. Nearest box corner to plane is (c.x - 10, c.z + 10).
	// Put corner at signed distance -0.25u behind ramp: (-(c.x-10) + (c.z+10))/sqrt2 = -0.25
	// => c.x - c.z = 20 + 0.25*sqrt2 ~= 20.3536. Pick c = (60.3536, 0, 40) -> strictly inside ramp AABB [0..100, -64..64, 0..100].
	// Legacy 0.5u back-slab falsely flagged startsolid here; exact 13-axis SAT must NOT.
	const float behindRamp[3] = { 60.3536f, 0.0f, 40.0f };
	trace_t trBehindRamp;
	RunDfwTrace( cm, trBehindRamp, behindRamp, behindRamp, mins, maxs, 0, CONTENTS_SOLID );
	Check( !trBehindRamp.startsolid && !trBehindRamp.allsolid && trBehindRamp.fraction == 1.0f,
		   "exact 13-axis SAT has zero fake 0.5u back-slab behind 45-degree ramp" );

	CM_FreeDfwData( cm );
}

void TestPerSideBrushSurfaceFlagsNonAxialHullAndTraceInvariance()
{
	df3convert::LevelSource src;
	src.materials.push_back( { "texture/wall", 0x0010u, 1u } );

	// Brush 0: box [60..100, -64..64, 0..128] with per-side surfaceFlags override on -X face.
	const uint32_t kFaceOverride = dfw::kSurfMetalSteps | dfw::kSurfNoMarks;
	src.planes = {
		{ { -1, 0, 0 }, -60.0f },
		{ {  1, 0, 0 }, 100.0f },
		{ { 0, -1, 0 },  64.0f },
		{ { 0,  1, 0 },  64.0f },
		{ { 0, 0, -1 },   0.0f },
		{ { 0, 0,  1 }, 128.0f },
	};
	src.brushSides = {
		{ 0, kFaceOverride, 0 },
		{ 1, 0x0010u, 0 },
		{ 2, 0x0010u, 0 },
		{ 3, 0x0010u, 0 },
		{ 4, 0x0010u, 0 },
		{ 5, 0x0010u, 0 },
	};
	dfw::ColBrush b;
	b.firstSide = 0;
	b.sideCount = 6;
	b.contentFlags = CONTENTS_SOLID;
	b.mins[0] = 60; b.mins[1] = -64; b.mins[2] = 0;
	b.maxs[0] = 100; b.maxs[1] = 64; b.maxs[2] = 128;
	src.brushes.push_back( b );

	// Brush 1: 4-plane tetrahedron (planeCount = 4 < 6!) at x in [-100..-60], y in [-20..20], z in [0..40].
	// Legacy CM_TestBoxInBrush started its loop at i = 6 and broke arbitrary <6-plane hulls!
	const float invS3 = 0.57735027f;
	const uint32_t pBase = (uint32_t)src.planes.size();
	src.planes.push_back( { { -1, 0, 0 }, 100.0f } );          // x >= -100
	src.planes.push_back( { { 0, -1, 0 },  20.0f } );          // y >= -20
	src.planes.push_back( { { 0, 0, -1 },   0.0f } );          // z >= 0
	src.planes.push_back( { { invS3, invS3, invS3 }, (-60.0f - 20.0f + 0.0f) * invS3 } ); // (x+100)+(y+20)+z <= 40
	const uint32_t sBase = (uint32_t)src.brushSides.size();
	for ( uint32_t k = 0; k < 4; ++k )
		src.brushSides.push_back( { pBase + k, 0x0020u, 0 } );
	dfw::ColBrush tet;
	tet.firstSide = sBase;
	tet.sideCount = 4;
	tet.contentFlags = CONTENTS_SOLID;
	tet.mins[0] = -100; tet.mins[1] = -20; tet.mins[2] = 0;
	tet.maxs[0] = -60; tet.maxs[1] = 20; tet.maxs[2] = 40;
	src.brushes.push_back( tet );

	df3convert::ModelBrushRange m0;
	m0.firstBrush = 0;
	m0.brushCount = 2;
	m0.contents = CONTENTS_SOLID;
	m0.mins[0] = -128; m0.mins[1] = -128; m0.mins[2] = 0;
	m0.maxs[0] = 128; m0.maxs[1] = 128; m0.maxs[2] = 128;
	src.models.push_back( m0 );

	const float p0[3] = { -128, -128, 0 };
	const float p1[3] = { 128, -128, 0 };
	const float p2[3] = { 128, 128, 0 };
	const float p3[3] = { -128, 128, 0 };
	const float up[3] = { 0, 0, 1 };
	src.meshes = { MakeQuad( "floor", "texture/wall", p0, p1, p2, p3, up, 0 ) };

	dfw::World worldA;
	df3convert::CompileOptions optA;
	optA.normalWeldAngle = 0.0f;
	std::string err;
	Check( df3convert::CompileLevel( src, 1u, optA, worldA, nullptr, err ), "CompileLevel brush variant A" );

	df3convert::LevelSource srcB = src;
	const float v0[3] = { 10, -128, 0 };
	const float v1[3] = { 10, -128, 128 };
	const float v2[3] = { 10, 128, 128 };
	const float v3[3] = { 10, 128, 0 };
	const float vn[3] = { -1, 0, 0 };
	srcB.meshes.push_back( MakeQuad( "visual_wall", "texture/wall", v0, v1, v2, v3, vn, 0 ) );

	dfw::World worldB;
	df3convert::CompileOptions optB;
	optB.normalWeldAngle = 45.0f;
	Check( df3convert::CompileLevel( srcB, 2u, optB, worldB, nullptr, err ), "CompileLevel brush variant B" );

	DfwClipWorld cmA, cmB;
	Check( LoadWorldIntoClipWorld( worldA, cmA ), "load variant A" );
	const float start[3] = { -20, 0, 40 };
	const float end[3] = { 120, 0, 40 };
	const float mins[3] = { -15, -15, -24 };
	const float maxs[3] = { 15, 15, 32 };
	trace_t trA;
	RunDfwTrace( cmA, trA, start, end, mins, maxs, 0, CONTENTS_SOLID );
	Check( trA.fraction < 1.0f && std::fabs( trA.endpos[0] - 44.875f ) < 0.05f, "hull trace hits x=60 face" );
	Check( trA.surfaceFlags == (int)kFaceOverride, "per-side hull surfaceFlags override preserved natively" );

	// Test 4-plane tetrahedron stationary position test:
	// Point (-65, 15, 35) is inside tetrahedron's AABB [-100..-60, -20..20, 0..40]
	// but OUTSIDE the diagonal plane (x+100)+(y+20)+z = 35+35+35 = 105 > 40!
	const float zero[3] = { 0, 0, 0 };
	const float tetOut[3] = { -65, 15, 35 };
	trace_t trTetOut;
	RunDfwTrace( cmA, trTetOut, tetOut, tetOut, zero, zero, 0, CONTENTS_SOLID );
	Check( !trTetOut.startsolid && !trTetOut.allsolid, "4-plane hull position test respects plane 3 (no i=6 skip)" );
	const float tetIn[3] = { -95, -15, 5 };
	trace_t trTetIn;
	RunDfwTrace( cmA, trTetIn, tetIn, tetIn, zero, zero, 0, CONTENTS_SOLID );
	Check( trTetIn.startsolid && trTetIn.allsolid, "4-plane hull position test detects interior point" );
	CM_FreeDfwData( cmA );

	Check( LoadWorldIntoClipWorld( worldB, cmB ), "load variant B" );
	trace_t trB;
	RunDfwTrace( cmB, trB, start, end, mins, maxs, 0, CONTENTS_SOLID );
	Check( trA.fraction == trB.fraction && trA.endpos[0] == trB.endpos[0] && trA.endpos[1] == trB.endpos[1] &&
			   trA.endpos[2] == trB.endpos[2] && trA.surfaceFlags == trB.surfaceFlags &&
			   trA.contents == trB.contents,
		   "EVO-01 trace result is bit-identical after scene.glb + weld edits" );
	CM_FreeDfwData( cmB );
}

void TestDiagonalRaySlabPruning()
{
	df3convert::LevelSource src;
	src.materials.push_back( { "texture/wall", 0x0010u, 1u } );

	auto addBoxBrush = [&]( float x0, float y0, float z0, float x1, float y1, float z1 ) {
		const uint32_t pBase = (uint32_t)src.planes.size();
		src.planes.push_back( { { -1, 0, 0 }, -x0 } );
		src.planes.push_back( { {  1, 0, 0 },  x1 } );
		src.planes.push_back( { { 0, -1, 0 }, -y0 } );
		src.planes.push_back( { { 0,  1, 0 },  y1 } );
		src.planes.push_back( { { 0, 0, -1 }, -z0 } );
		src.planes.push_back( { { 0, 0,  1 },  z1 } );
		const uint32_t sBase = (uint32_t)src.brushSides.size();
		for ( uint32_t k = 0; k < 6; ++k )
			src.brushSides.push_back( { pBase + k, 0x0010u, 0 } );
		dfw::ColBrush b;
		b.firstSide = sBase;
		b.sideCount = 6;
		b.contentFlags = CONTENTS_SOLID;
		b.mins[0] = x0; b.mins[1] = y0; b.mins[2] = z0;
		b.maxs[0] = x1; b.maxs[1] = y1; b.maxs[2] = z1;
		src.brushes.push_back( b );
	};

	for ( int gx = 0; gx < 16; ++gx )
	{
		for ( int gy = 0; gy < 16; ++gy )
		{
			if ( gx == gy && gx != 1 )
				continue;
			const float x0 = gx * 128.0f + 16.0f;
			const float y0 = gy * 128.0f + 16.0f;
			addBoxBrush( x0, y0, 0.0f, x0 + 32.0f, y0 + 32.0f, 128.0f );
		}
	}
	addBoxBrush( 1984.0f, 0.0f, 0.0f, 2016.0f, 2048.0f, 128.0f );

	df3convert::ModelBrushRange m0;
	m0.firstBrush = 0;
	m0.brushCount = (uint32_t)src.brushes.size();
	m0.contents = CONTENTS_SOLID;
	m0.mins[0] = 0; m0.mins[1] = 0; m0.mins[2] = 0;
	m0.maxs[0] = 2048; m0.maxs[1] = 2048; m0.maxs[2] = 128;
	src.models.push_back( m0 );

	const float p0[3] = { 0, 0, 0 }, p1[3] = { 2048, 0, 0 }, p2[3] = { 2048, 2048, 0 }, p3[3] = { 0, 2048, 0 };
	const float up[3] = { 0, 0, 1 };
	src.meshes = { MakeQuad( "floor", "texture/wall", p0, p1, p2, p3, up, 0 ) };

	dfw::World world;
	df3convert::CompileOptions opt;
	std::string err;
	Check( df3convert::CompileLevel( src, 99u, opt, world, nullptr, err ), "CompileLevel diagonal pruning grid" );

	DfwClipWorld cm;
	Check( LoadWorldIntoClipWorld( world, cm ), "load diagonal pruning grid" );

	const float start1[3] = { 32, 32, 64 };
	const float end1[3] = { 2040, 2040, 64 };
	const float zero[3] = { 0, 0, 0 };
	trace_t tr1;
	c_brush_traces = 0;
	RunDfwTrace( cm, tr1, start1, end1, zero, zero, 0, CONTENTS_SOLID );
	Check( tr1.fraction < 0.1f && std::fabs( tr1.endpos[0] - 144.0f ) < 1.0f,
		   "diagonal point ray hits near pillar at x=144" );
	Check( c_brush_traces <= 24,
		   "near-first ray-slab BVH prunes far hulls on diagonal ray" );

	const float start2[3] = { 220, 220, 64 };
	trace_t tr2;
	c_brush_traces = 0;
	RunDfwTrace( cm, tr2, start2, end1, zero, zero, 0, CONTENTS_SOLID );
	Check( tr2.fraction < 1.0f && std::fabs( tr2.endpos[0] - 1984.0f ) < 1.0f,
		   "diagonal ray down open corridor hits far wall x=1984" );
	Check( c_brush_traces <= 40,
		   "ray-slab BVH prunes off-diagonal hulls on long open diagonal ray" );

	const float start3[3] = { 32, 56, 64 };
	const float end3[3] = { 256, 56, 64 };
	const float mins[3] = { -15, -15, -24 };
	const float maxs[3] = { 15, 15, 32 };
	trace_t tr3;
	RunDfwTrace( cm, tr3, start3, end3, mins, maxs, 0, CONTENTS_SOLID );
	Check( tr3.fraction < 1.0f && std::fabs( tr3.endpos[0] - 129.0f ) < 1.0f,
		   "swept-AABB Minkowski padding catches grazing box-vs-hull hit at x=144-15=129" );

	CM_FreeDfwData( cm );
}

void TestTempBoxModelNative()
{
	DfwTempBox box = { { -16.0f, -16.0f, 0.0f }, { 16.0f, 16.0f, 64.0f } };
	const vec3_t inside = { 0.0f, 0.0f, 32.0f };
	const vec3_t outside = { 32.0f, 0.0f, 32.0f };
	Check( CM_DfwPointContentsTempBox( box, inside ) == CONTENTS_BODY, "TempBox PointContents inside" );
	Check( CM_DfwPointContentsTempBox( box, outside ) == 0, "TempBox PointContents outside" );

	traceWork_t tw;
	const float s[3] = { -64.0f, 0.0f, 32.0f };
	const float e[3] = { 64.0f, 0.0f, 32.0f };
	const float mins[3] = { -8.0f, -8.0f, -8.0f };
	const float maxs[3] = { 8.0f, 8.0f, 8.0f };
	FillTraceWork( tw, s, e, mins, maxs, CONTENTS_BODY );
	CM_DfwTraceTempBox( box, &tw );
	const float endX = s[0] + tw.trace.fraction * ( e[0] - s[0] );
	Check( tw.trace.fraction < 1.0f && std::fabs( endX - ( -24.125f ) ) < 0.05f,
		   "TempBox swept trace stops at exact -16 - 8 - 0.125 = -24.125" );
	Check( tw.trace.plane.normal[0] < -0.99f && tw.trace.contents == CONTENTS_BODY,
		   "TempBox swept trace returns -X normal and CONTENTS_BODY" );

	FillTraceWork( tw, inside, inside, mins, maxs, CONTENTS_BODY );
	CM_DfwPositionTestTempBox( box, &tw );
	Check( tw.trace.startsolid && tw.trace.allsolid && tw.trace.contents == CONTENTS_BODY,
		   "TempBox position test detects overlap" );
}

void TestVisibleBoundsAndPortalCacheInvalidation()
{
	DfwClipWorld cm;
	cm.Reset();
	cm.loaded = qtrue;
	cm.numAreas = 2;
	cm.areas.resize( 2 );
	cm.areas[0] = { 1, 1 }; // area 0 -> floodnum 1
	cm.areas[1] = { 2, 1 }; // area 1 -> floodnum 2 (portal closed)
	cm.floodvalid = 1;
	cm.numClusters = 2;
	cm.clusterBytes = 1;
	cm.vised = qtrue;
	// cluster 0 sees only cluster 0 (bit 0); cluster 1 sees both (bits 0, 1).
	cm.visibility = { 0x01, 0x03 };

	dfw::AreaCell c0{};
	c0.area = 0; c0.cluster = 0;
	c0.mins[0] = 0; c0.mins[1] = 0; c0.mins[2] = 0;
	c0.maxs[0] = 100; c0.maxs[1] = 100; c0.maxs[2] = 100;
	dfw::AreaCell c1{};
	c1.area = 1; c1.cluster = 1;
	c1.mins[0] = 500; c1.mins[1] = 0; c1.mins[2] = 0;
	c1.maxs[0] = 600; c1.maxs[1] = 100; c1.maxs[2] = 100;
	cm.areaCells = { c0, c1 };

	cmVisBounds_t vb{};
	CM_DfwVisibleBounds( cm, 0, 0, qfalse, &vb );
	Check( vb.hasPvs && !vb.pvsEmpty && vb.pvsMaxs[0] == 100.0f,
		   "ARC-98 PVS bounds restrict cluster 0 to cell 0 [0..100]" );
	Check( vb.hasArea && !vb.areaEmpty && vb.areaMaxs[0] == 100.0f,
		   "ARC-98 closed portal restricts area 0 bounds to [0..100]" );

	// Open portal between area 0 and area 1 (bump floodvalid -> cache invalidates).
	cm.floodvalid = 2;
	cm.areas[0] = { 1, 2 };
	cm.areas[1] = { 1, 2 };
	CM_DfwVisibleBounds( cm, 0, 0, qfalse, &vb );
	Check( vb.hasArea && !vb.areaEmpty && vb.areaMaxs[0] == 600.0f,
		   "ARC-98 opening portal invalidates cache and expands area bounds to [0..600]" );
	Check( vb.hasPvs && vb.pvsMaxs[0] == 100.0f,
		   "ARC-98 PVS bounds remain tight at [0..100] independently of area bounds" );

	// noAreas bypasses area bounds while preserving PVS bounds.
	CM_DfwVisibleBounds( cm, 0, 1, qtrue, &vb );
	Check( !vb.hasArea && vb.hasPvs && vb.pvsMaxs[0] == 600.0f,
		   "ARC-98 noAreas disables area bounds and cluster 1 PVS covers [0..600]" );
}

} // namespace

int main()
{
	TestColMeshOnlyMapAndSubmodels();
	TestSlopedTriangle13AxisSAT();
	TestPerSideBrushSurfaceFlagsNonAxialHullAndTraceInvariance();
	TestDiagonalRaySlabPruning();
	TestTempBoxModelNative();
	TestVisibleBoundsAndPortalCacheInvalidation();

	if ( gFailures != 0 )
	{
		std::fprintf( stderr, "cm_dfw_test: %d failure(s)\n", gFailures );
		return 1;
	}
	std::printf( "cm_dfw_test: ok\n" );
	return 0;
}
