/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for runtime .dfw collision loader & queries (src/core/cm_dfw.cpp):
//   - CM_DfwOrContents on colMesh-only maps (0 brushes, collision.glb)
//   - per-side brush surfaceFlags preservation
//   - CM_DfwTrace / CM_DfwPositionTest against world & submodel ColMeshes
//   - EVO-01 trace invariance across radical scene.glb + patch-mode + weld edits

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

// Minimal standalone harness stubs for src/core/cm_dfw.cpp.
namespace
{

std::vector<uint8_t> gMockDfwBytes;
std::string gMockDfwPath;
std::vector<void*> gZoneAllocs;
clipMap_t* gActiveClipMap = nullptr;

} // namespace

// Defined in q_shared.h / qcommon.h / cm_local.h
vec3_t vec3_origin = { 0.0f, 0.0f, 0.0f };

void Q_strncpyz(char* dest, const char* src, int destsize)
{
	if (!dest || destsize < 1)
		return;
	if (!src)
	{
		dest[0] = '\0';
		return;
	}
	int i = 0;
	for (; i < destsize - 1 && src[i] != '\0'; ++i)
		dest[i] = src[i];
	dest[i] = '\0';
}

int QDECL Com_sprintf(char* dest, int size, const char* fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	const int n = std::vsnprintf(dest, (size_t)size, fmt, ap);
	va_end(ap);
	return n;
}

void QDECL Com_Printf(const char* /*fmt*/, ...) {}

void NORETURN QDECL Com_Error(int /*code*/, const char* fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	std::vfprintf(stderr, fmt, ap);
	std::fprintf(stderr, "\n");
	va_end(ap);
	std::abort();
}

void* Z_Malloc(int iSize, memtag_t /*eTag*/, qboolean bZeroit, int /*iAlign*/)
{
	const size_t sz = (iSize > 0) ? (size_t)iSize : 1u;
	void* p = bZeroit ? std::calloc(1, sz) : std::malloc(sz);
	gZoneAllocs.push_back(p);
	return p;
}

long FS_ReadFile(const char* qpath, void** buffer)
{
	if (!qpath || gMockDfwPath != qpath || gMockDfwBytes.empty())
	{
		if (buffer)
			*buffer = nullptr;
		return -1;
	}
	if (buffer)
	{
		void* copy = std::malloc(gMockDfwBytes.size());
		std::memcpy(copy, gMockDfwBytes.data(), gMockDfwBytes.size());
		*buffer = copy;
	}
	return (long)gMockDfwBytes.size();
}

void FS_FreeFile(void* buffer)
{
	std::free(buffer);
}

extern "C" {
void VectorSubtract(const vec3_t vec1, const vec3_t vec2, vec3_t vecOut)
{
	vecOut[0] = vec1[0] - vec2[0];
	vecOut[1] = vec1[1] - vec2[1];
	vecOut[2] = vec1[2] - vec2[2];
}
void VectorCopy(const vec3_t vecIn, vec3_t vecOut)
{
	vecOut[0] = vecIn[0];
	vecOut[1] = vecIn[1];
	vecOut[2] = vecIn[2];
}
void CrossProduct(const vec3_t v1, const vec3_t v2, vec3_t cross)
{
	cross[0] = v1[1] * v2[2] - v1[2] * v2[1];
	cross[1] = v1[2] * v2[0] - v1[0] * v2[2];
	cross[2] = v1[0] * v2[1] - v1[1] * v2[0];
}
float DotProduct(const vec3_t v1, const vec3_t v2)
{
	return v1[0] * v2[0] + v1[1] * v2[1] + v1[2] * v2[2];
}
}

int PlaneTypeForNormal(vec3_t normal)
{
	if (normal[0] == 1.0f || normal[0] == -1.0f)
		return PLANE_X;
	if (normal[1] == 1.0f || normal[1] == -1.0f)
		return PLANE_Y;
	if (normal[2] == 1.0f || normal[2] == -1.0f)
		return PLANE_Z;
	return PLANE_NON_AXIAL;
}

vec_t VectorNormalize(vec3_t v)
{
	const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	if (len > 0.0f)
	{
		const float inv = 1.0f / len;
		v[0] *= inv;
		v[1] *= inv;
		v[2] *= inv;
	}
	return len;
}

cmodel_t* CM_ClipHandleToModel(clipHandle_t handle, clipMap_t** clipMap)
{
	if (clipMap)
		*clipMap = gActiveClipMap;
	if (!gActiveClipMap || handle < 0 || handle >= gActiveClipMap->numSubModels)
		return nullptr;
	return &gActiveClipMap->cmodels[handle];
}

int gBrushTraceCalls = 0;

void CM_TraceThroughBrush(traceWork_t* tw, cbrush_t* brush)
{
	++gBrushTraceCalls;
	float enterFrac = -1.0f;
	float leaveFrac = 1.0f;
	cplane_t* clipplane = nullptr;
	cbrushside_t* leadside = nullptr;
	qboolean getout = qfalse;
	qboolean startout = qfalse;

	for (int i = 0; i < brush->numsides; ++i)
	{
		cbrushside_t* side = &brush->sides[i];
		cplane_t* plane = side->plane;
		const float dist = plane->dist - DotProduct(tw->offsets[plane->signbits], plane->normal);
		const float d1 = DotProduct(tw->start, plane->normal) - dist;
		const float d2 = DotProduct(tw->end, plane->normal) - dist;
		if (d2 > 0.0f)
			getout = qtrue;
		if (d1 > 0.0f)
			startout = qtrue;
		if (d1 > 0.0f && (d2 >= SURFACE_CLIP_EPSILON || d2 >= d1))
			return;
		if (d1 <= 0.0f && d2 <= 0.0f)
			continue;
		if (d1 > d2)
		{
			float f = (d1 - (float)SURFACE_CLIP_EPSILON) / (d1 - d2);
			if (f < 0.0f)
				f = 0.0f;
			if (f > enterFrac)
			{
				enterFrac = f;
				clipplane = plane;
				leadside = side;
			}
		}
		else
		{
			const float f = (d1 + (float)SURFACE_CLIP_EPSILON) / (d1 - d2);
			if (f < leaveFrac)
				leaveFrac = f;
		}
	}

	if (!startout)
	{
		tw->trace.startsolid = qtrue;
		if (!getout)
		{
			tw->trace.allsolid = qtrue;
			tw->trace.fraction = 0.0f;
			tw->trace.contents = brush->contents;
		}
		return;
	}

	if (enterFrac < leaveFrac && enterFrac > -1.0f && enterFrac < tw->trace.fraction)
	{
		if (enterFrac < 0.0f)
			enterFrac = 0.0f;
		tw->trace.fraction = enterFrac;
		tw->trace.plane = *clipplane;
		if (leadside && gActiveClipMap && leadside->shaderNum >= 0 && leadside->shaderNum < gActiveClipMap->numShaders)
			tw->trace.surfaceFlags = gActiveClipMap->shaders[leadside->shaderNum].surfaceFlags;
		tw->trace.contents = brush->contents;
	}
}

void CM_TestBoxInBrush(traceWork_t* tw, cbrush_t* brush)
{
	for (int i = 0; i < brush->numsides; ++i)
	{
		cplane_t* plane = brush->sides[i].plane;
		const float dist = plane->dist - DotProduct(tw->offsets[plane->signbits], plane->normal);
		if (DotProduct(tw->start, plane->normal) - dist > 0.0f)
			return;
	}
	tw->trace.startsolid = tw->trace.allsolid = qtrue;
	tw->trace.fraction = 0.0f;
	tw->trace.contents = brush->contents;
}

namespace
{

int gFailures = 0;

void Check(bool cond, const char* msg)
{
	if (!cond)
	{
		std::fprintf(stderr, "FAIL: %s\n", msg);
		++gFailures;
	}
}

void FreeZoneAllocs()
{
	for (void* p : gZoneAllocs)
		std::free(p);
	gZoneAllocs.clear();
}

void RunDfwTrace(clipMap_t& cm,
				 trace_t& out,
				 const float start[3],
				 const float end[3],
				 const float mins[3],
				 const float maxs[3],
				 clipHandle_t model,
				 int mask)
{
	gActiveClipMap = &cm;
	cm.checkcount++;

	traceWork_t tw{};
	tw.trace.fraction = 1.0f;
	tw.contents = mask;

	float offset[3];
	for (int i = 0; i < 3; ++i)
	{
		offset[i] = (mins[i] + maxs[i]) * 0.5f;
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

	for (int i = 0; i < 3; ++i)
	{
		tw.bounds[0][i] = std::min(tw.start[i], tw.end[i]) + tw.size[0][i] - 1.0f;
		tw.bounds[1][i] = std::max(tw.start[i], tw.end[i]) + tw.size[1][i] + 1.0f;
	}

	if (start[0] == end[0] && start[1] == end[1] && start[2] == end[2])
		CM_DfwPositionTest(&cm, &tw, model);
	else
		CM_DfwTrace(&cm, &tw, model);

	for (int i = 0; i < 3; ++i)
		tw.trace.endpos[i] = start[i] + tw.trace.fraction * (end[i] - start[i]);
	out = tw.trace;
}

df3convert::SceneMesh MakeQuad(const std::string& name,
							   const std::string& mat,
							   const float p0[3],
							   const float p1[3],
							   const float p2[3],
							   const float p3[3],
							   const float n[3],
							   uint32_t modelIdx = 0)
{
	df3convert::SceneMesh m;
	m.name = name;
	m.material = mat;
	m.modelIdx = modelIdx;
	const float* pts[4] = { p0, p1, p2, p3 };
	for (int i = 0; i < 4; ++i)
	{
		m.positions.insert(m.positions.end(), { pts[i][0], pts[i][1], pts[i][2] });
		m.normals.insert(m.normals.end(), { n[0], n[1], n[2] });
		m.uv0.insert(m.uv0.end(), { (float)(i & 1), (float)((i >> 1) & 1) });
	}
	m.indices = { 0, 1, 2, 0, 2, 3 };
	return m;
}

bool LoadWorldIntoClipMap(const dfw::World& world, clipMap_t& cm)
{
	std::string err;
	if (!dfw::WriteBytes(world, gMockDfwBytes, err))
		return false;
	gMockDfwPath = "level/testgeo.dfw";
	std::memset(&cm, 0, sizeof(cm));
	unsigned int checksum = 0;
	return CM_TryLoadDfwMap("maps/testgeo.bsp", cm, &checksum) == qtrue;
}

void TestColMeshOnlyMapAndSubmodels()
{
	// Zero brushes! Collision comes strictly from collision.glb ColMeshes (world + submodel *1).
	df3convert::LevelSource src;
	src.materials.push_back({ "texture/stone", 0x10u, 1u });

	// World wall at x = 100 (normal -X, CW facing -X).
	const float w0[3] = { 100, -128, 0 };
	const float w1[3] = { 100, -128, 128 };
	const float w2[3] = { 100, 128, 128 };
	const float w3[3] = { 100, 128, 0 };
	const float wn[3] = { -1, 0, 0 };
	auto colWall = MakeQuad("col_wall", "texture/stone", w0, w1, w2, w3, wn, 0);
	colWall.surfaceFlags = 0x200u;

	// Submodel *1 door panel at x = 40.
	const float d0[3] = { 40, -64, 0 };
	const float d1[3] = { 40, -64, 96 };
	const float d2[3] = { 40, 64, 96 };
	const float d3[3] = { 40, 64, 0 };
	auto colDoor = MakeQuad("col_door", "texture/stone", d0, d1, d2, d3, wn, 1);
	colDoor.contentFlags = 1u;
	colDoor.surfaceFlags = 0x400u;

	src.collisionMeshes = { colWall, colDoor };

	// Render mesh completely different: a visual wall at x = 20 (NOT in COLL!).
	const float v0[3] = { 20, -128, 0 };
	const float v1[3] = { 20, -128, 128 };
	const float v2[3] = { 20, 128, 128 };
	const float v3[3] = { 20, 128, 0 };
	src.meshes = { MakeQuad("visual_only_wall", "texture/stone", v0, v1, v2, v3, wn, 0) };

	dfw::World world;
	df3convert::CompileOptions opt;
	std::string err;
	Check(df3convert::CompileLevel(src, 42u, opt, world, nullptr, err), "CompileLevel colMesh-only map");

	clipMap_t cm;
	Check(LoadWorldIntoClipMap(world, cm), "CM_TryLoadDfwMap loads colMesh-only map");
	Check(cm.numBrushes == 0, "map really has 0 brushes");
	Check((CM_DfwOrContents(cm) & CONTENTS_SOLID) != 0,
		  "CM_DfwOrContents includes colMeshes on 0-brush map (GEO-09 bug fix)");
	Check((CM_DfwModelColMeshContents(cm, cm.cmodels[1].leaf) & CONTENTS_SOLID) != 0,
		  "CM_DfwModelColMeshContents returns submodel colMesh contents (PIL-06 crash fix)");
	// CM_InitBoxHull points BOX_SIDES at cm.shaders[cm.numShaders]; reading it under ASan proves +1 headroom exists.
	Check(cm.shaders[cm.numShaders].surfaceFlags == 0,
		  "cm.shaders[cm.numShaders] BOX_SIDES headroom slot is valid");

	// Player box trace along +X from x=-20 to x=160 against world (model 0):
	// Must pass straight through visual_only_wall (x=20) and stop at col_wall (x=100 - 15 = 85).
	const float start[3] = { -20, 0, 40 };
	const float end[3] = { 160, 0, 40 };
	const float mins[3] = { -15, -15, -24 };
	const float maxs[3] = { 15, 15, 32 };
	trace_t tr;
	RunDfwTrace(cm, tr, start, end, mins, maxs, 0, CONTENTS_SOLID);
	Check(tr.fraction < 1.0f, "world trace hits collision.glb wall");
	Check(std::fabs(tr.endpos[0] - 85.0f) < 0.5f, "world trace ignores x=20 visual wall and hits x=100 col wall");
	Check((tr.surfaceFlags & 0x200) != 0, "world ColMesh trace returns surfaceFlags");

	// Non-matching content mask passes through cleanly.
	trace_t trMiss;
	RunDfwTrace(cm, trMiss, start, end, mins, maxs, 0, CONTENTS_WATER);
	Check(trMiss.fraction == 1.0f, "trace ignores ColMesh with non-matching contents mask");

	// Submodel *1 trace hits door at x=40 - 15 = 25.
	trace_t trDoor;
	RunDfwTrace(cm, trDoor, start, end, mins, maxs, 1, CONTENTS_SOLID);
	Check(trDoor.fraction < 1.0f && std::fabs(trDoor.endpos[0] - 25.0f) < 0.5f,
		  "submodel *1 ColMesh trace hits x=40 door");
	Check((trDoor.surfaceFlags & 0x400) != 0, "submodel ColMesh returns its surfaceFlags");

	CM_FreeDfwData(cm);
	FreeZoneAllocs();
}

void TestPerSideBrushSurfaceFlagsAndTraceInvariance()
{
	// One brush box [60..100, -64..64, 0..128] where the -X face has a per-side
	// surfaceFlags override (0x8800) different from material 0 (0x0010).
	df3convert::LevelSource src;
	src.materials.push_back({ "texture/wall", 0x0010u, 1u });

	src.planes = {
		{ { -1, 0, 0 }, -60.0f },  // x >= 60  (facing -X)
		{ {  1, 0, 0 }, 100.0f },  // x <= 100
		{ { 0, -1, 0 },  64.0f },  // y >= -64
		{ { 0,  1, 0 },  64.0f },  // y <= 64
		{ { 0, 0, -1 },   0.0f },  // z >= 0
		{ { 0, 0,  1 }, 128.0f },  // z <= 128
	};
	src.brushSides = {
		{ 0, 0x8800u, 0 }, // per-side override!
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
	src.brushes.push_back(b);

	df3convert::ModelBrushRange m0;
	m0.firstBrush = 0;
	m0.brushCount = 1;
	m0.contents = CONTENTS_SOLID;
	m0.mins[0] = -128; m0.mins[1] = -128; m0.mins[2] = 0;
	m0.maxs[0] = 128; m0.maxs[1] = 128; m0.maxs[2] = 128;
	src.models.push_back(m0);

	// Variant A: clean scene.glb, compat patches, weld off.
	const float p0[3] = { -128, -128, 0 };
	const float p1[3] = { 128, -128, 0 };
	const float p2[3] = { 128, 128, 0 };
	const float p3[3] = { -128, 128, 0 };
	const float up[3] = { 0, 0, 1 };
	src.meshes = { MakeQuad("floor", "texture/wall", p0, p1, p2, p3, up, 0) };

	dfw::World worldA;
	df3convert::CompileOptions optA;
	optA.normalWeldAngle = 0.0f;
	std::string err;
	Check(df3convert::CompileLevel(src, 1u, optA, worldA, nullptr, err), "CompileLevel brush variant A");

	// Variant B: add visual blocker right at x=10 across the trace path + weld 45 deg.
	df3convert::LevelSource srcB = src;
	const float v0[3] = { 10, -128, 0 };
	const float v1[3] = { 10, -128, 128 };
	const float v2[3] = { 10, 128, 128 };
	const float v3[3] = { 10, 128, 0 };
	const float vn[3] = { -1, 0, 0 };
	srcB.meshes.push_back(MakeQuad("visual_wall", "texture/wall", v0, v1, v2, v3, vn, 0));

	dfw::World worldB;
	df3convert::CompileOptions optB;
	optB.normalWeldAngle = 45.0f;
	Check(df3convert::CompileLevel(srcB, 2u, optB, worldB, nullptr, err), "CompileLevel brush variant B");

	clipMap_t cmA, cmB;
	Check(LoadWorldIntoClipMap(worldA, cmA), "load variant A");
	const float start[3] = { -20, 0, 40 };
	const float end[3] = { 120, 0, 40 };
	const float mins[3] = { -15, -15, -24 };
	const float maxs[3] = { 15, 15, 32 };
	trace_t trA;
	RunDfwTrace(cmA, trA, start, end, mins, maxs, 0, CONTENTS_SOLID);
	Check(trA.fraction < 1.0f && std::fabs(trA.endpos[0] - 45.0f) < 0.5f, "brush trace hits x=60 face");
	Check(trA.surfaceFlags == 0x8800, "per-side brush surfaceFlags override preserved (GEO-09 bug fix)");
	CM_FreeDfwData(cmA);
	FreeZoneAllocs();

	Check(LoadWorldIntoClipMap(worldB, cmB), "load variant B");
	trace_t trB;
	RunDfwTrace(cmB, trB, start, end, mins, maxs, 0, CONTENTS_SOLID);
	Check(trA.fraction == trB.fraction && trA.endpos[0] == trB.endpos[0] && trA.endpos[1] == trB.endpos[1] &&
			  trA.endpos[2] == trB.endpos[2] && trA.surfaceFlags == trB.surfaceFlags &&
			  trA.contents == trB.contents,
		  "EVO-01 trace result is bit-identical after scene.glb + weld + patch-mode edits");
	CM_FreeDfwData(cmB);
	FreeZoneAllocs();
}

void TestDiagonalRaySlabPruning()
{
	// 16x16 grid of 32x32 pillars across [0..2048] x [0..2048], leaving a clean
	// diagonal corridor along y = x except for a near pillar at (128, 128) and
	// a far wall at x = 1984. A diagonal ray's raw AABB overlaps all 256 brushes,
	// so ray-slab + near-child-first BVH pruning must test only a tiny fraction.
	df3convert::LevelSource src;
	src.materials.push_back({ "texture/wall", 0x0010u, 1u });

	auto addBoxBrush = [&](float x0, float y0, float z0, float x1, float y1, float z1) {
		const uint32_t pBase = (uint32_t)src.planes.size();
		src.planes.push_back({ { -1, 0, 0 }, -x0 });
		src.planes.push_back({ {  1, 0, 0 },  x1 });
		src.planes.push_back({ { 0, -1, 0 }, -y0 });
		src.planes.push_back({ { 0,  1, 0 },  y1 });
		src.planes.push_back({ { 0, 0, -1 }, -z0 });
		src.planes.push_back({ { 0, 0,  1 },  z1 });
		const uint32_t sBase = (uint32_t)src.brushSides.size();
		for (uint32_t k = 0; k < 6; ++k)
			src.brushSides.push_back({ pBase + k, 0x0010u, 0 });
		dfw::ColBrush b;
		b.firstSide = sBase;
		b.sideCount = 6;
		b.contentFlags = CONTENTS_SOLID;
		b.mins[0] = x0; b.mins[1] = y0; b.mins[2] = z0;
		b.maxs[0] = x1; b.maxs[1] = y1; b.maxs[2] = z1;
		src.brushes.push_back(b);
	};

	for (int gx = 0; gx < 16; ++gx)
	{
		for (int gy = 0; gy < 16; ++gy)
		{
			if (gx == gy && gx != 1)
				continue; // keep diagonal lane open except near blocker at (1, 1)
			const float x0 = gx * 128.0f + 16.0f;
			const float y0 = gy * 128.0f + 16.0f;
			addBoxBrush(x0, y0, 0.0f, x0 + 32.0f, y0 + 32.0f, 128.0f);
		}
	}
	// Far wall at x = 1984 across the whole diagonal.
	addBoxBrush(1984.0f, 0.0f, 0.0f, 2016.0f, 2048.0f, 128.0f);

	df3convert::ModelBrushRange m0;
	m0.firstBrush = 0;
	m0.brushCount = (uint32_t)src.brushes.size();
	m0.contents = CONTENTS_SOLID;
	m0.mins[0] = 0; m0.mins[1] = 0; m0.mins[2] = 0;
	m0.maxs[0] = 2048; m0.maxs[1] = 2048; m0.maxs[2] = 128;
	src.models.push_back(m0);

	const float p0[3] = { 0, 0, 0 }, p1[3] = { 2048, 0, 0 }, p2[3] = { 2048, 2048, 0 }, p3[3] = { 0, 2048, 0 };
	const float up[3] = { 0, 0, 1 };
	src.meshes = { MakeQuad("floor", "texture/wall", p0, p1, p2, p3, up, 0) };

	dfw::World world;
	df3convert::CompileOptions opt;
	std::string err;
	Check(df3convert::CompileLevel(src, 99u, opt, world, nullptr, err), "CompileLevel diagonal pruning grid");

	clipMap_t cm;
	Check(LoadWorldIntoClipMap(world, cm), "load diagonal pruning grid");

	// 1. Diagonal point ray blocked by near pillar at [144..176, 144..176]:
	// must hit x=144 and test <= 24 brushes out of 242.
	const float start1[3] = { 32, 32, 64 };
	const float end1[3] = { 2040, 2040, 64 };
	const float zero[3] = { 0, 0, 0 };
	trace_t tr1;
	gBrushTraceCalls = 0;
	RunDfwTrace(cm, tr1, start1, end1, zero, zero, 0, CONTENTS_SOLID);
	Check(tr1.fraction < 0.1f && std::fabs(tr1.endpos[0] - 144.0f) < 1.0f,
		  "diagonal point ray hits near pillar at x=144");
	Check(gBrushTraceCalls <= 24,
		  "near-first ray-slab BVH prunes far brushes on diagonal ray");

	// 2. Diagonal ray starting PAST near pillar (220, 220) to (2040, 2040):
	// must travel all the way down the open diagonal corridor to far wall x=1984
	// while still pruning off-diagonal pillars (< 40 brushes out of 242).
	const float start2[3] = { 220, 220, 64 };
	trace_t tr2;
	gBrushTraceCalls = 0;
	RunDfwTrace(cm, tr2, start2, end1, zero, zero, 0, CONTENTS_SOLID);
	Check(tr2.fraction < 1.0f && std::fabs(tr2.endpos[0] - 1984.0f) < 1.0f,
		  "diagonal ray down open corridor hits far wall x=1984");
	Check(gBrushTraceCalls <= 40,
		  "ray-slab BVH prunes off-diagonal pillars on long open diagonal ray");

	// 3. Box trace (half-extent 15) grazing side of pillar at [144..176, 16..48] (gx=1, gy=0):
	// ray center passes at y=56 (outside pillar y<=48), but box edge y=56-15=41 clips it!
	const float start3[3] = { 32, 56, 64 };
	const float end3[3] = { 256, 56, 64 };
	const float mins[3] = { -15, -15, -24 };
	const float maxs[3] = { 15, 15, 32 };
	trace_t tr3;
	RunDfwTrace(cm, tr3, start3, end3, mins, maxs, 0, CONTENTS_SOLID);
	Check(tr3.fraction < 1.0f && std::fabs(tr3.endpos[0] - 129.0f) < 1.0f,
		  "swept-AABB Minkowski padding catches grazing box-vs-brush hit at x=144-15=129");

	CM_FreeDfwData(cm);
	FreeZoneAllocs();
}

} // namespace

int main()
{
	TestColMeshOnlyMapAndSubmodels();
	TestPerSideBrushSurfaceFlagsAndTraceInvariance();
	TestDiagonalRaySlabPruning();

	if (gFailures != 0)
	{
		std::fprintf(stderr, "cm_dfw_test: %d failure(s)\n", gFailures);
		return 1;
	}
	std::printf("cm_dfw_test: ok\n");
	return 0;
}
