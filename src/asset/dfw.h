/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_DFW_H
#define DF3_ASSET_DFW_H

// Standalone binary codec for DF3 compiled maps (.dfw v2.0, FMT-03/04/06/15).
// Zero engine dependencies: shared by df3 runtime, df3convert, df3migrate,
// future standalone light baker (PBR-45/48), and C++ unit tests.
//
// Container ABI (matches DF2 .dfo 2.0, DF-Shared-Formats 06.12.2026):
//   Header (16 bytes, little-endian):
//     bytes  0..3   "DFW\0"
//     bytes  4..5   u16 major (2; v1 upgraded in-memory on read)
//     bytes  6..7   u16 minor (0)
//     bytes  8..11  u32 chunkCount
//     bytes 12..15  char profile[3] + u8 profileRev ("DF3\x01")
//   Chunk table (12 * chunkCount bytes):
//     { u32 fourcc, u32 offset, u32 size }
//   Chunk payloads:
//     Each aligned to a 4-byte boundary. Unknown chunks are preserved verbatim
//     on write and reported via warnings on read. Unknown major version, wrong
//     profile/rev, or unknown attribute/flag bits are refused loudly.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace dfw
{

constexpr uint32_t FourCC(char a, char b, char c, char d)
{
	return (uint32_t)(uint8_t)a | ((uint32_t)(uint8_t)b << 8) | ((uint32_t)(uint8_t)c << 16) |
		   ((uint32_t)(uint8_t)d << 24);
}

std::string FourCCToString(uint32_t id);

constexpr uint32_t kMagic = FourCC('D', 'F', 'W', '\0');
constexpr uint16_t kMajorV1 = 1;
constexpr uint16_t kMajor = 2;
constexpr uint16_t kMinor = 0;
constexpr char kProfileTag[4] = "DF3";
constexpr uint8_t kProfileRev = 1;
constexpr uint32_t kCompilerVersion = 2;

// Chunk IDs
constexpr uint32_t kChunkInfo = FourCC('I', 'N', 'F', 'O');
constexpr uint32_t kChunkMats = FourCC('M', 'A', 'T', 'S');
constexpr uint32_t kChunkModl = FourCC('M', 'O', 'D', 'L');
constexpr uint32_t kChunkRegn = FourCC('R', 'E', 'G', 'N');
constexpr uint32_t kChunkArea = FourCC('A', 'R', 'E', 'A');
constexpr uint32_t kChunkVis  = FourCC('V', 'I', 'S', '_');
constexpr uint32_t kChunkClst = FourCC('C', 'L', 'S', 'T');
constexpr uint32_t kChunkGeom = FourCC('G', 'E', 'O', 'M');
constexpr uint32_t kChunkColl = FourCC('C', 'O', 'L', 'L');
constexpr uint32_t kChunkSky  = FourCC('S', 'K', 'Y', '_');
constexpr uint32_t kChunkFogs = FourCC('F', 'O', 'G', 'S');
constexpr uint32_t kChunkEnts = FourCC('E', 'N', 'T', 'S');
constexpr uint32_t kChunkFlar = FourCC('F', 'L', 'A', 'R');
constexpr uint32_t kChunkLits = FourCC('L', 'I', 'T', 'S');
constexpr uint32_t kChunkIblp = FourCC('I', 'B', 'L', 'P');
constexpr uint32_t kChunkInst = FourCC('I', 'N', 'S', 'T');
constexpr uint32_t kChunkRoof = FourCC('R', 'O', 'O', 'F');

// Vertex attribute bits on Cluster::attrBits
constexpr uint32_t kAttrUv1      = 1u << 0; // lightmap atlas UV (f32[2])
constexpr uint32_t kAttrUv2      = 1u << 1; // unique TILE-01 layer UV (f32[2], FMT-06)
constexpr uint32_t kAttrColor    = 1u << 2; // RGBA8 vertex colour (u8[4])
constexpr uint32_t kAttrTangent  = 1u << 3; // MikkTSpace tangent + sign (f32[4])
constexpr uint32_t kAttrKnownMask =
	kAttrUv1 | kAttrUv2 | kAttrColor | kAttrTangent;

// DF3 surface flags (FMT-15: active DF3 bits only, no unused Q3 flag bits).
constexpr uint32_t kSurfMaterialMask = 0x0000001Fu; // 5-bit surface material ID (0..31)
constexpr uint32_t kSurfSky          = 0x00002000u;
constexpr uint32_t kSurfSlick        = 0x00004000u;
constexpr uint32_t kSurfMetalSteps   = 0x00008000u;
constexpr uint32_t kSurfForceField   = 0x00010000u;
constexpr uint32_t kSurfNoDamage     = 0x00040000u;
constexpr uint32_t kSurfNoImpact     = 0x00080000u;
constexpr uint32_t kSurfNoMarks      = 0x00100000u;
constexpr uint32_t kSurfNoDraw       = 0x00200000u;
constexpr uint32_t kSurfNoSteps      = 0x00400000u;
constexpr uint32_t kSurfNoDlight     = 0x00800000u;
constexpr uint32_t kSurfNoMiscEnts   = 0x01000000u;
constexpr uint32_t kSurfForceSight   = 0x02000000u;
constexpr uint32_t kSurfKnownMask =
	kSurfMaterialMask | kSurfSky | kSurfSlick | kSurfMetalSteps | kSurfForceField |
	kSurfNoDamage | kSurfNoImpact | kSurfNoMarks | kSurfNoDraw | kSurfNoSteps |
	kSurfNoDlight | kSurfNoMiscEnts | kSurfForceSight;

// DF3 content flags (FMT-15: active DF3 bits only, no unused Q3 content bits).
constexpr uint32_t kContentSolid       = 0x00000001u;
constexpr uint32_t kContentLava        = 0x00000002u;
constexpr uint32_t kContentWater       = 0x00000004u;
constexpr uint32_t kContentFog         = 0x00000008u;
constexpr uint32_t kContentPlayerClip  = 0x00000010u;
constexpr uint32_t kContentMonsterClip = 0x00000020u;
constexpr uint32_t kContentBotClip     = 0x00000040u;
constexpr uint32_t kContentShotClip    = 0x00000080u;
constexpr uint32_t kContentBody        = 0x00000100u;
constexpr uint32_t kContentCorpse      = 0x00000200u;
constexpr uint32_t kContentTrigger     = 0x00000400u;
constexpr uint32_t kContentNoDrop      = 0x00000800u;
constexpr uint32_t kContentTerrain     = 0x00001000u;
constexpr uint32_t kContentLadder      = 0x00002000u;
constexpr uint32_t kContentAbseil      = 0x00004000u;
constexpr uint32_t kContentOpaque      = 0x00008000u;
constexpr uint32_t kContentOutside     = 0x00010000u;
constexpr uint32_t kContentSlime       = 0x00020000u;
constexpr uint32_t kContentLightsaber  = 0x00040000u;
constexpr uint32_t kContentTeleporter  = 0x00080000u;
constexpr uint32_t kContentItem        = 0x00100000u;
constexpr uint32_t kContentDetail      = 0x08000000u;
constexpr uint32_t kContentInside      = 0x10000000u;
constexpr uint32_t kContentTranslucent = 0x80000000u;
constexpr uint32_t kContentKnownMask =
	kContentSolid | kContentLava | kContentWater | kContentFog |
	kContentPlayerClip | kContentMonsterClip | kContentBotClip | kContentShotClip |
	kContentBody | kContentCorpse | kContentTrigger | kContentNoDrop |
	kContentTerrain | kContentLadder | kContentAbseil | kContentOpaque |
	kContentOutside | kContentSlime | kContentLightsaber | kContentTeleporter |
	kContentItem | kContentDetail | kContentInside | kContentTranslucent;

constexpr uint32_t SanitizeSurfaceFlags(uint32_t raw) { return raw & kSurfKnownMask; }
constexpr uint32_t SanitizeContentFlags(uint32_t raw) { return raw & kContentKnownMask; }

// Lightmap page sentinel (matches Q3/JKA LIGHTMAP_NONE)
constexpr int16_t kLightmapNone = -3;

// Generous modern ceilings (NO-95) to guard against malformed inputs / OOM.
constexpr uint32_t kMaxChunks         = 256;
constexpr uint32_t kMaxMaterials      = 65536;
constexpr uint32_t kMaxModels         = 65536;
constexpr uint32_t kMaxRegions        = 4096;
constexpr uint32_t kMaxAreas          = 4096;
constexpr uint32_t kMaxCells          = 1u << 20;
constexpr uint32_t kMaxVisClusters    = 65536;
constexpr uint32_t kMaxVisBytes       = 64u << 20;
constexpr uint32_t kMaxClusters       = 262144;
constexpr uint32_t kMaxClusterVerts   = 1u << 22;
constexpr uint32_t kMaxClusterIndices = 1u << 24;
constexpr uint32_t kMaxLods           = 8;
constexpr uint32_t kMaxBvhNodes       = 1u << 22;
constexpr uint32_t kMaxPlanes         = 1u << 21;
constexpr uint32_t kMaxBrushes        = 1u << 20;
constexpr uint32_t kMaxBrushSides     = 1u << 22;
constexpr uint32_t kMaxColMeshes      = 262144;
constexpr uint32_t kMaxFogs           = 4096;
constexpr uint32_t kMaxFlares         = 65536;
constexpr uint32_t kMaxLights         = 65536;
constexpr uint32_t kMaxIblProbes      = 256;
constexpr uint32_t kMaxInstanceModels = 4096;
constexpr uint32_t kMaxInstances      = 1u << 18;
constexpr uint32_t kMaxHorizonLayers  = 32;
constexpr uint32_t kMaxRoofDim        = 2048;
constexpr uint32_t kMaxEntities       = 65536;
constexpr uint32_t kMaxEntityProps    = 256;
constexpr uint32_t kMaxEntitiesBytes  = 32u << 20;
constexpr uint32_t kMaxStringBytes    = 4096;

struct Info
{
	float metresPerUnit = 0.0254f;
	uint8_t upAxis = 2;      // 0=X, 1=Y, 2=Z (DF3 engine frame: Z up)
	uint8_t forwardAxis = 0; // X forward
	uint8_t rightAxis = 1;   // Y left/right
	uint8_t flags = 0;
	uint32_t compilerVersion = kCompilerVersion;
	uint32_t navChecksum = 0; // optional transitional checksum for retail .navNEW on D1
	uint64_t sourceHash = 0;
	uint64_t geometryHash = 0;
	float boundsMin[3] = { 0.0f, 0.0f, 0.0f };
	float boundsMax[3] = { 0.0f, 0.0f, 0.0f };
	float distanceCull = 0.0f;
	float gridSize[3] = { 64.0f, 64.0f, 128.0f };
};

struct Material
{
	std::string name; // lowercase stem without extension
	uint32_t surfaceFlags = 0;
	uint32_t contentFlags = 0;
};

struct Model
{
	float mins[3] = { 0.0f, 0.0f, 0.0f };
	float maxs[3] = { 0.0f, 0.0f, 0.0f };
	uint32_t firstCluster = 0;
	uint32_t clusterCount = 0;
	uint32_t firstBrush = 0;
	uint32_t brushCount = 0;
	uint32_t firstColMesh = 0;
	uint32_t colMeshCount = 0;
	uint32_t contents = 0;
};

struct Region
{
	std::string name;
	float mins[3] = { 0.0f, 0.0f, 0.0f };
	float maxs[3] = { 0.0f, 0.0f, 0.0f };
	uint32_t firstCluster = 0;
	uint32_t clusterCount = 0;
	uint32_t firstArea = 0;
	uint32_t areaCount = 0;
	uint32_t flags = 0;
};

// Generic AABB-BVH node used by AREA, CLST, COLL, and ColMesh.
// Internal node: left >= 0, right >= 0 (child node indices).
// Leaf node:     left < 0 -> firstItem = (uint32_t)(~left), itemCount = (uint32_t)right.
struct BvhNode
{
	float mins[3] = { 0.0f, 0.0f, 0.0f };
	float maxs[3] = { 0.0f, 0.0f, 0.0f };
	int32_t left = 0;
	int32_t right = 0;
};

struct AreaCell
{
	float mins[3] = { 0.0f, 0.0f, 0.0f };
	float maxs[3] = { 0.0f, 0.0f, 0.0f };
	int32_t area = -1;
	int32_t cluster = -1;
};

struct AreaData
{
	uint32_t areaCount = 0;
	std::vector<AreaCell> cells;
	std::vector<BvhNode> bvh;
	std::vector<uint32_t> cellOrder; // indices into cells, indexed by bvh leaves
};

struct VisData
{
	uint32_t numClusters = 0;
	uint32_t rowBytes = 0;
	std::vector<uint8_t> bits; // numClusters * rowBytes
};

struct Lod
{
	float maxError = 0.0f;
	std::vector<uint32_t> indices; // 3 * triCount
};

struct Cluster
{
	uint32_t regionIdx = 0;
	uint32_t modelIdx = 0;
	uint32_t materialIdx = 0;
	uint32_t attrBits = 0;
	uint32_t surfaceFlags = 0;
	int32_t fogNum = -1;
	int16_t lightmapNum = kLightmapNone; // -3 = LIGHTMAP_NONE, >= 0 = lightmap page index
	float mins[3] = { 0.0f, 0.0f, 0.0f };
	float maxs[3] = { 0.0f, 0.0f, 0.0f };

	// Required streams (vertexCount = positions.size() / 3):
	std::vector<float> positions; // 3 * V
	std::vector<float> normals;   // 3 * V
	std::vector<float> uv0;       // 2 * V

	// Optional streams (present iff matching attrBits bit is set):
	std::vector<float> uv1;       // 2 * V (kAttrUv1)
	std::vector<float> uv2;       // 2 * V (kAttrUv2, TILE-01 / FMT-06)
	std::vector<uint8_t> colors;  // 4 * V (kAttrColor)
	std::vector<float> tangents;  // 4 * V (kAttrTangent)

	// Discrete LOD levels (LOD 0 = base optimized mesh; LOD 1+ = simplified).
	std::vector<Lod> lods;

	uint32_t VertexCount() const { return (uint32_t)(positions.size() / 3); }
};

struct ColPlane
{
	float normal[3] = { 0.0f, 0.0f, 0.0f };
	float dist = 0.0f;
};

struct ColBrushSide
{
	uint32_t planeNum = 0;
	uint32_t surfaceFlags = 0;
	uint32_t materialIdx = 0;
};

struct ColBrush
{
	uint32_t firstSide = 0;
	uint32_t sideCount = 0;
	uint32_t contentFlags = 0;
	float mins[3] = { 0.0f, 0.0f, 0.0f };
	float maxs[3] = { 0.0f, 0.0f, 0.0f };
};

struct ColMesh
{
	float mins[3] = { 0.0f, 0.0f, 0.0f };
	float maxs[3] = { 0.0f, 0.0f, 0.0f };
	uint32_t contentFlags = 0;
	uint32_t surfaceFlags = 0;
	uint32_t materialIdx = 0;
	std::vector<float> vertices;    // 3 * V
	std::vector<uint32_t> indices;  // 3 * T
	std::vector<BvhNode> triBvh;
	std::vector<uint32_t> triOrder; // indices into triangles (0..T-1)
};

struct CollisionData
{
	std::vector<ColPlane> planes;
	std::vector<ColBrush> brushes;
	std::vector<ColBrushSide> brushSides;
	std::vector<ColMesh> meshes;

	// World-model (model 0) spatial BVHs for fast CM_BoxTrace / CM_PointContents.
	std::vector<BvhNode> brushBvh;
	std::vector<uint32_t> brushOrder; // brush indices within world model
	std::vector<BvhNode> meshBvh;
	std::vector<uint32_t> meshOrder;  // colMesh indices within world model
};

struct HorizonLayer
{
	std::string texture;
	std::string emissive;
	float radius = 0.0f;
	float heightOffset = 0.0f;
	float parallaxFactor = 0.0f;
	float fogDensityScale = 1.0f;
};

constexpr uint32_t kSkyFlagOrbitalPlanet = 1u << 0;

struct OrbitalPlanetData
{
	float dir[3]           = { 0.70f, -0.35f, -0.25f };
	float angularRadiusDeg = 28.0f;
	float atmoRatio        = 1.06f;
	float atmoColor[3]     = { 0.95f, 0.48f, 0.20f };
	float atmoThickness    = 1.0f;
	float surfaceColorA[3] = { 0.82f, 0.42f, 0.16f };
	float surfaceColorB[3] = { 0.48f, 0.18f, 0.08f };
	float nightColor[3]    = { 0.0f, 0.0f, 0.0f };
	float cloudCoverage    = 0.35f;
	float spinSpeed        = 0.015f;
	float starDensity      = 1.0f;
	float ringNormal[3]    = { 0.0f, 0.0f, 0.0f };
	float ringInner        = 1.35f;
	float ringOuter        = 0.0f;
	uint32_t style         = 0; // 0 = gas giant, 1 = terrestrial, 2 = arid/rocky
	// P5-8: Optional dedicated planet lighting direction (0,0,0 = inherit sky.sunDir).
	float sunDir[3]        = { 0.0f, 0.0f, 0.0f };
};

struct SkyData
{
	uint32_t flags = 0;
	std::string skyMaterial;
	std::string cubemap;
	float sunDir[3] = { 0.0f, 0.0f, 1.0f };
	float sunColor[3] = { 1.0f, 1.0f, 1.0f };
	float zenithColor[3] = { 0.1f, 0.25f, 0.55f };
	float horizonColor[3] = { 0.6f, 0.7f, 0.85f };
	float cloudHeight = 512.0f;

	// SKY-10 3D skirt & 2.5D horizon rings (optional/empty on D1).
	uint32_t skirtType = 0;
	float skirtBaseZ = 0.0f;
	float skirtInnerRadius = 0.0f;
	float skirtOuterRadius = 0.0f;
	std::vector<HorizonLayer> horizonLayers;

	// SKY-15 procedural orbital planet sky (serialized only when kSkyFlagOrbitalPlanet is set).
	OrbitalPlanetData orbital;
};

struct FogVolume
{
	std::string material;
	float mins[3] = { 0.0f, 0.0f, 0.0f };
	float maxs[3] = { 0.0f, 0.0f, 0.0f };
	bool hasSurface = false;
	float surfacePlane[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	float color[3] = { 0.0f, 0.0f, 0.0f };
	float depthForOpaque = 0.0f;
};

// VOL-28: Resolve effective fog color and depthForOpaque from a native DFW
// FogVolume without requiring legacy shader fogParms. Returns true when native
// FogVolume parameters were used directly, false when falling back to shader.
inline bool ResolveFogVolumeParams(const FogVolume& src,
								   const float fallbackColor[3],
								   float fallbackDepth,
								   float outColor[3],
								   float& outDepth)
{
	if (src.depthForOpaque > 0.0f)
	{
		for (int c = 0; c < 3; ++c)
		{
			const float v = src.color[c];
			outColor[c] = (v < 0.0f) ? 0.0f : (v > 1.0f ? 1.0f : v);
		}
		outDepth = src.depthForOpaque;
		return true;
	}
	outColor[0] = fallbackColor ? fallbackColor[0] : 0.0f;
	outColor[1] = fallbackColor ? fallbackColor[1] : 0.0f;
	outColor[2] = fallbackColor ? fallbackColor[2] : 0.0f;
	outDepth = fallbackDepth;
	return false;
}

struct Flare
{
	uint32_t materialIdx = 0;
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float normal[3] = { 0.0f, 0.0f, 1.0f };
	float color[3] = { 1.0f, 1.0f, 1.0f };
	int32_t fogNum = -1;
};

enum class LightType : uint8_t
{
	Point = 0,
	Directional = 1,
	Spot = 2
};

// Scene light source (imported from Blender / glTF KHR_lights_punctual).
struct Light
{
	std::string name;
	LightType type = LightType::Point;
	float position[3] = { 0.0f, 0.0f, 0.0f };    // DF3 units
	float direction[3] = { 0.0f, 0.0f, -1.0f };  // unit vector (direction light travels)
	float color[3] = { 1.0f, 1.0f, 1.0f };       // linear RGB
	float intensity = 1.0f;
	float range = 0.0f;                          // DF3 units (0 = unbounded)
	float innerConeCos = 1.0f;                   // cos(innerConeAngle) for Spot
	float outerConeCos = 0.70710678f;            // cos(outerConeAngle) for Spot
};

// IBL-02: Local IBL reflection probe (origin + parallax radius).
// Offline prefiltered/irradiance cubemaps live alongside .dfl as
// light/<map>_ibl_<idx>_{prefilter,irradiance}.ktx2.
struct IblProbe
{
	std::string name;
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float radius = 512.0f;
};

// MAP-01c: 3D vegetation & static prop instancing palette and placements
// authored in Blender and rendered via Vulkan SSBO instancing.
struct InstanceModel
{
	std::string path; // VFS path to static .dfo model
	float lodDistances[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; // switch distances (0 = unused)
	float boundsMin[3] = { 0.0f, 0.0f, 0.0f };
	float boundsMax[3] = { 0.0f, 0.0f, 0.0f };
};

struct Instance
{
	uint32_t modelIdx = 0;
	// Row-major 3x4 affine object-to-world transform:
	// row0 = [0..3], row1 = [4..7], row2 = [8..11] (tx=3, ty=7, tz=11).
	float transform[12] = {
		1.0f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f
	};
	float color[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	float cullRadius = 0.0f; // world-space bounding sphere radius
	float maxDist = 0.0f;    // per-instance max draw distance (0 = unlimited)
	uint32_t flags = 0;
};

struct InstanceData
{
	std::vector<InstanceModel> models;
	std::vector<Instance> instances;
	std::vector<BvhNode> bvh;
	std::vector<uint32_t> instanceOrder; // indices into instances, indexed by bvh leaves
};

// VOL-07 / VOL-08: Static top-down roof height/depth map baked from solid
// non-sky world geometry so precipitation renders with 0 particles under roofs.
constexpr float kRoofNoOccluderZ = -1.0e9f;

struct RoofDepthData
{
	uint32_t width = 0;
	uint32_t height = 0;
	float minX = 0.0f;
	float minY = 0.0f;
	float maxX = 0.0f;
	float maxY = 0.0f;
	std::vector<float> roofZ; // width * height, max solid non-sky Z per cell
};

// FMT-15: Typed binary entity representation (v2 ENTS chunk).
// Replaces legacy Q3 text lump, "*N" brush-model strings, and G_Spawn key aliases.
enum class EntityPropType : uint8_t
{
	String = 0,
	Int    = 1,
	Float  = 2,
	Vec3   = 3,
	Vec4   = 4,
	Bool   = 5
};

struct EntityProp
{
	std::string key;
	EntityPropType type = EntityPropType::String;
	std::string strVal;
	int32_t intVal = 0;
	float vecVal[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; // [0]=Float, [0..2]=Vec3, [0..3]=Vec4
	bool boolVal = false;
};

struct Entity
{
	std::string classname;
	int32_t submodelIdx = -1; // >= 1 for inline brush/collision submodels (no "*N"); -1 if none
	std::vector<EntityProp> props;
};

struct UnknownChunk
{
	uint32_t id = 0;
	std::vector<uint8_t> bytes;
};

struct World
{
	Info info;
	std::vector<Material> materials;
	std::vector<Model> models;
	std::vector<Region> regions;
	AreaData areas;
	VisData vis;
	std::vector<Cluster> clusters;
	std::vector<BvhNode> clusterBvh;
	std::vector<uint32_t> clusterOrder; // indices into clusters (world model 0)
	CollisionData collision;
	bool hasSky = false;
	SkyData sky;
	std::vector<FogVolume> fogs;
	int32_t globalFog = -1;
	std::vector<Entity> entityList; // v2 typed entities (authoritative)
	std::string entities;           // legacy text mirror (parsed on v2 write if entityList empty)
	std::vector<Flare> flares;
	std::vector<Light> lights;
	std::vector<IblProbe> probes;
	InstanceData instances;
	RoofDepthData roof;
	std::vector<UnknownChunk> unknown;
};

// FMT-15: Canonicalize a DF3 VFS path (lowercase, forward slashes, singular top-level folders).
std::string CanonicalizePath(const std::string& raw);

// FMT-15: Legacy Q3 entity key filtering (Radiant-only strip; EF1/EF2 keys preserved verbatim).
bool IsEditorOnlyEntityKey(const std::string& rawKey);
std::string CanonicalizeEntityKey(const std::string& rawKey);

// FMT-15: Parse legacy Q3 entity text into typed dfw::Entity records (extracting "*N" ->
// submodelIdx, stripping Radiant-only keys, inferring types).
bool ParseLegacyEntitiesText(const std::string& text, std::vector<Entity>& outEntities);

// Format typed dfw::Entity records to text (using "submodel" "<N>", never "*N").
std::string FormatEntitiesToText(const std::vector<Entity>& entities);

// Format a single typed property value as a string (for spawn-var lookup compatibility).
std::string FormatEntityPropValue(const EntityProp& prop);

// VOL-07 / VOL-08: Rasterize solid non-sky world triangles top-down into a
// static XY roof-height grid. When requireSky is true, sky-less closed indoor
// test maps leave out empty so callers can treat them as open arenas.
void BuildRoofDepthMap(const World& world,
					   RoofDepthData& out,
					   uint32_t maxDim = 256,
					   bool requireSky = true);

// Deterministic FNV-1a 64 hash over world geometry & UV1 (key for .dfl validation).
uint64_t ComputeGeometryHash(const World& world);

// Generic deterministic midpoint AABB-BVH builder.
struct BvhItemBounds
{
	float mins[3];
	float maxs[3];
	uint32_t itemIndex;
};

void BuildBvh(const std::vector<BvhItemBounds>& items,
			  std::vector<BvhNode>& outNodes,
			  std::vector<uint32_t>& outOrder,
			  uint32_t maxLeafItems = 4);

// Query all item indices whose AABB overlaps [qMins, qMaxs].
void QueryBvhBox(const std::vector<BvhNode>& nodes,
				 const std::vector<uint32_t>& order,
				 const float qMins[3],
				 const float qMaxs[3],
				 std::vector<uint32_t>& outItems);

bool WriteBytes(const World& world, std::vector<uint8_t>& out, std::string& err);
bool WriteFile(const std::string& path, const World& world, std::string& err);

struct ReadOptions
{
	// Skip GEOM vertex/index stream allocation & decoding while keeping CLST headers
	// (materialIdx, bounds, surfaceFlags), VIS_, COLL, ENTS, and LITS intact (FIX-08).
	bool skipGeometry = false;
	// Skip COLL collision planes/brushes/meshes/BVHs for renderer-only map loads (REF-01).
	bool skipCollision = false;
};

bool ReadBytes(const uint8_t* data,
			   size_t size,
			   World& out,
			   std::string& err,
			   std::vector<std::string>* warnings = nullptr,
			   const ReadOptions& options = ReadOptions{});
bool ReadFile(const std::string& path,
			  World& out,
			  std::string& err,
			  std::vector<std::string>* warnings = nullptr);

// Single-slot thread-safe cache keyed by full content hash + byte size so
// CM_LoadMap, JoltPhysics, HazardServer::WorldCollision, and Vulkan tr_dfw
// share one parsed immutable dfw::World instead of parsing the same .dfw 4x.
std::shared_ptr<const World> ReadCached(const uint8_t* data,
										size_t size,
										std::string& err,
										std::vector<std::string>* warnings = nullptr);
void ClearWorldCache();

// PHY-07: Lightweight reader that parses only the DFW header, MODL, and COLL
// chunks, skipping heavy render/lightmap/PVS/prop payloads.
bool ReadCollisionBytes(const uint8_t* data,
						size_t size,
						std::vector<Model>& outModels,
						CollisionData& outCollision,
						std::string& err);
bool ReadCollisionFile(const std::string& path,
					   std::vector<Model>& outModels,
					   CollisionData& outCollision,
					   std::string& err);

} // namespace dfw

#endif // DF3_ASSET_DFW_H
