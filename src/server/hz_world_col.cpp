/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "src/server/hz_world_col.h"

#include "DetourNavMesh.h"
#include "DetourNavMeshQuery.h"
#include "src/asset/dfnav.h"
#include "src/asset/dfw.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <queue>
#include <sstream>

namespace hz_sv
{
namespace
{

constexpr float kClipEps = 0.125f;
constexpr float kPi = 3.14159265358979323846f;

inline uint8_t PlaneSignbits(const float n[3])
{
	uint8_t bits = 0;
	if (n[0] < 0.0f) bits |= 1u;
	if (n[1] < 0.0f) bits |= 2u;
	if (n[2] < 0.0f) bits |= 4u;
	return bits;
}

inline uint8_t PlaneType(const float n[3])
{
	// Match BoxOnPlaneSide: axial fast-path applies only to +1 normals.
	if (n[0] == 1.0f) return 0;
	if (n[1] == 1.0f) return 1;
	if (n[2] == 1.0f) return 2;
	return 3;
}

inline bool PointInAabb(const float p[3], const float mn[3], const float mx[3])
{
	return p[0] >= mn[0] && p[0] <= mx[0] && p[1] >= mn[1] && p[1] <= mx[1] && p[2] >= mn[2] && p[2] <= mx[2];
}

inline bool AabbOverlap(const float aMin[3], const float aMax[3], const float bMin[3], const float bMax[3])
{
	return aMin[0] <= bMax[0] && aMax[0] >= bMin[0] && aMin[1] <= bMax[1] && aMax[1] >= bMin[1] &&
		   aMin[2] <= bMax[2] && aMax[2] >= bMin[2];
}

// Quake/EF2 Euler angles (pitch, yaw, roll in degrees) -> 3x3 basis rows (forward, left, up).
void AnglesToAxisRows(const float angles[3], float axis[3][3])
{
	const float p = angles[0] * (kPi / 180.0f);
	const float y = angles[1] * (kPi / 180.0f);
	const float r = angles[2] * (kPi / 180.0f);
	const float sp = std::sin(p), cp = std::cos(p);
	const float sy = std::sin(y), cy = std::cos(y);
	const float sr = std::sin(r), cr = std::cos(r);

	// Forward
	axis[0][0] = cp * cy;
	axis[0][1] = cp * sy;
	axis[0][2] = -sp;
	// Left (= -Right)
	axis[1][0] = -(sr * sp * cy - cr * sy);
	axis[1][1] = -(sr * sp * sy + cr * cy);
	axis[1][2] = -(sr * cp);
	// Up
	axis[2][0] = cr * sp * cy + sr * sy;
	axis[2][1] = cr * sp * sy - sr * cy;
	axis[2][2] = cr * cp;
}

bool HasNonZeroAngles(const float* angles)
{
	return angles && (std::fabs(angles[0]) > 1e-5f || std::fabs(angles[1]) > 1e-5f || std::fabs(angles[2]) > 1e-5f);
}

void WorldToLocalPoint(const float p[3], const float origin[3], const float axis[3][3], bool rotated, float out[3])
{
	const float dx = p[0] - origin[0];
	const float dy = p[1] - origin[1];
	const float dz = p[2] - origin[2];
	if (!rotated)
	{
		out[0] = dx;
		out[1] = dy;
		out[2] = dz;
		return;
	}
	out[0] = dx * axis[0][0] + dy * axis[0][1] + dz * axis[0][2];
	out[1] = dx * axis[1][0] + dy * axis[1][1] + dz * axis[1][2];
	out[2] = dx * axis[2][0] + dy * axis[2][1] + dz * axis[2][2];
}

void LocalToWorldDir(const float v[3], const float axis[3][3], float out[3])
{
	out[0] = v[0] * axis[0][0] + v[1] * axis[1][0] + v[2] * axis[2][0];
	out[1] = v[0] * axis[0][1] + v[1] * axis[1][1] + v[2] * axis[2][1];
	out[2] = v[0] * axis[0][2] + v[1] * axis[1][2] + v[2] * axis[2][2];
}

bool SweepAabbHitsBox(const float start[3],
					  const float end[3],
					  const float mins[3],
					  const float maxs[3],
					  const float bMin[3],
					  const float bMax[3],
					  float maxFrac)
{
	float t0 = 0.0f;
	float t1 = maxFrac;
	for (int a = 0; a < 3; ++a)
	{
		const float mn = bMin[a] - maxs[a] - kClipEps;
		const float mx = bMax[a] - mins[a] + kClipEps;
		const float d = end[a] - start[a];
		if (std::fabs(d) < 1e-8f)
		{
			if (start[a] < mn || start[a] > mx)
				return false;
		}
		else
		{
			float ta = (mn - start[a]) / d;
			float tb = (mx - start[a]) / d;
			if (ta > tb)
				std::swap(ta, tb);
			if (ta > t0) t0 = ta;
			if (tb < t1) t1 = tb;
			if (t0 > t1)
				return false;
		}
	}
	return true;
}

// Translate DF3 RBSP content bits (src/core/surfaceflags.h) into EF2 fgame bits
// (src/game/ef2/game/surfaceflags.h). Only bit 0 (SOLID) and bit 27 (DETAIL) match;
// leaving DF3 PLAYERCLIP (1<<4) untranslated made it EF2 CONTENTS_SLIME and broke floors.
uint32_t TranslateDf3ContentsToEf2(uint32_t df3)
{
	uint32_t out = 0;
	if (df3 & (1u << 0))  out |= (1u << 0);  // CONTENTS_SOLID
	if (df3 & (1u << 1))  out |= (1u << 3);  // CONTENTS_LAVA
	if (df3 & (1u << 17)) out |= (1u << 4);  // CONTENTS_SLIME
	if (df3 & (1u << 2))  out |= (1u << 5);  // CONTENTS_WATER
	if (df3 & (1u << 3))  out |= (1u << 6);  // CONTENTS_FOG
	if (df3 & (1u << 13)) out |= (1u << 7);  // CONTENTS_LADDER
	if (df3 & (1u << 19)) out |= (1u << 11); // CONTENTS_TELEPORTER
	if (df3 & (1u << 4))  out |= (1u << 16); // CONTENTS_PLAYERCLIP
	if (df3 & (1u << 5))  out |= (1u << 17); // CONTENTS_MONSTERCLIP
	if (df3 & (1u << 7))  out |= (1u << 19); // CONTENTS_WEAPONCLIP (DF3 SHOTCLIP)
	if (df3 & (1u << 6))  out |= (1u << 22); // CONTENTS_BOTCLIP
	if (df3 & (1u << 27)) out |= (1u << 27); // CONTENTS_DETAIL
	if (df3 & (1u << 31)) out |= (1u << 29); // CONTENTS_TRANSLUCENT
	if (df3 & (1u << 11)) out |= (1u << 31); // CONTENTS_NODROP
	return out;
}

uint32_t TranslateDf3SurfaceFlagsToEf2(uint32_t df3)
{
	// DF3 RBSP SURF_* bits (src/core/surfaceflags.h) -> EF2 fgame SURF_* bits (src/game/ef2/game/surfaceflags.h).
	uint32_t out = 0;
	if (df3 & (1u << 18)) out |= (1u << 0);  // DF3 SURF_NODAMAGE -> EF2 SURF_NODAMAGE
	if (df3 & (1u << 14)) out |= (1u << 1);  // DF3 SURF_SLICK -> EF2 SURF_SLICK
	if (df3 & (1u << 13)) out |= (1u << 2);  // DF3 SURF_SKY -> EF2 SURF_SKY
	if (df3 & (1u << 19)) out |= (1u << 4);  // DF3 SURF_NOIMPACT -> EF2 SURF_NOIMPACT
	if (df3 & (1u << 20)) out |= (1u << 5);  // DF3 SURF_NOMARKS -> EF2 SURF_NOMARKS
	if (df3 & (1u << 21)) out |= (1u << 7);  // DF3 SURF_NODRAW -> EF2 SURF_NODRAW
	if (df3 & (1u << 22)) out |= (1u << 13); // DF3 SURF_NOSTEPS -> EF2 SURF_NOSTEPS
	if (df3 & (1u << 15)) out |= (1u << 17); // DF3 SURF_METALSTEPS -> EF2 SURF_TYPE_METAL
	if (df3 & (1u << 23)) out |= (1u << 23); // DF3 SURF_NODLIGHT -> EF2 SURF_NODLIGHT
	return out;
}

// Reconstruct Q3/EF2 entity lump text from typed dfw::World::entityList with "*N" bmodels.
// Promotes pre-AI-01 script_models carrying a statefile to combat Actors and station
// props (_health/_ammo) to interactive Dispensers without hardcoding game names.
std::string BuildEf2EntitiesText(const dfw::World& world)
{
	if (world.entityList.empty())
		return world.entities;

	auto findProp = [](const dfw::Entity& e, const char* key) -> std::string {
		for (const dfw::EntityProp& p : e.props)
			if (p.key == key)
				return dfw::FormatEntityPropValue(p);
		return {};
	};
	auto lowerStr = [](std::string s) {
		for (char& c : s)
			c = (char)std::tolower((unsigned char)c);
		return s;
	};

	std::ostringstream os;
	for (const dfw::Entity& e : world.entityList)
	{
		std::string cn = e.classname;
		std::string upgradeState;
		bool upgradeHealthDispenser = false;
		bool upgradeAmmoDispenser = false;

		if (cn == "script_model" && e.submodelIdx < 1)
		{
			const std::string mdl = lowerStr(findProp(e, "model"));
			const std::string sf = findProp(e, "statefile");
			if (!sf.empty())
			{
				cn = "monster_generic";
				upgradeState = sf;
			}
			else if (mdl.find("_health.md3") != std::string::npos)
			{
				cn = "Dispenser";
				upgradeHealthDispenser = true;
			}
			else if (mdl.find("_ammo.md3") != std::string::npos || mdl.find("crys_term.md3") != std::string::npos)
			{
				cn = "Dispenser";
				upgradeAmmoDispenser = true;
			}
		}

		os << "{\n";
		os << "\"classname\" \"" << cn << "\"\n";
		if (e.submodelIdx >= 1)
			os << "\"model\" \"*" << e.submodelIdx << "\"\n";
		for (const dfw::EntityProp& p : e.props)
		{
			if (p.key == "classname" || (e.submodelIdx >= 1 && (p.key == "model" || p.key == "submodel")))
				continue;
			if (!upgradeState.empty() && p.key == "statefile")
				continue;
			os << "\"" << p.key << "\" \"" << dfw::FormatEntityPropValue(p) << "\"\n";
		}
		if (!upgradeState.empty())
		{
			os << "\"actortype\" \"enemy\"\n";
			os << "\"aggressive\" \"1\"\n";
			os << "\"masterstatemap\" \"" << upgradeState << "\"\n";
		}
		if (upgradeHealthDispenser || upgradeAmmoDispenser)
		{
			os << "\"dispenser_type\" \"" << (upgradeHealthDispenser ? "health" : "ammo") << "\"\n";
			if (upgradeAmmoDispenser)
				os << "\"dispenser_subtype\" \"Plasma\"\n";
			os << "\"dispenser_maxamount\" \"100\"\n";
			os << "\"dispenser_rate\" \"25\"\n";
			os << "\"dispenser_regenrate\" \"5\"\n";
		}
		os << "}\n";
	}
	return os.str();
}

bool RayTriangleIntersect(const float orig[3],
						  const float dir[3],
						  const float v0[3],
						  const float v1[3],
						  const float v2[3],
						  float maxT,
						  float& outT,
						  float outNormal[3])
{
	const float e1[3] = { v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2] };
	const float e2[3] = { v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2] };
	const float p[3] = {
		dir[1] * e2[2] - dir[2] * e2[1],
		dir[2] * e2[0] - dir[0] * e2[2],
		dir[0] * e2[1] - dir[1] * e2[0],
	};
	const float det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
	if (std::fabs(det) < 1e-8f)
		return false;
	const float invDet = 1.0f / det;
	const float tvec[3] = { orig[0] - v0[0], orig[1] - v0[1], orig[2] - v0[2] };
	const float u = (tvec[0] * p[0] + tvec[1] * p[1] + tvec[2] * p[2]) * invDet;
	if (u < -1e-4f || u > 1.0f + 1e-4f)
		return false;
	const float q[3] = {
		tvec[1] * e1[2] - tvec[2] * e1[1],
		tvec[2] * e1[0] - tvec[0] * e1[2],
		tvec[0] * e1[1] - tvec[1] * e1[0],
	};
	const float v = (dir[0] * q[0] + dir[1] * q[1] + dir[2] * q[2]) * invDet;
	if (v < -1e-4f || u + v > 1.0f + 1e-4f)
		return false;
	const float t = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) * invDet;
	if (t < 0.0f || t >= maxT)
		return false;

	float n[3] = {
		e1[1] * e2[2] - e1[2] * e2[1],
		e1[2] * e2[0] - e1[0] * e2[2],
		e1[0] * e2[1] - e1[1] * e2[0],
	};
	const float nlen = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
	if (nlen < 1e-8f)
		return false;
	n[0] /= nlen;
	n[1] /= nlen;
	n[2] /= nlen;
	// Orient normal against trace direction so surface bounces push outward.
	if (n[0] * dir[0] + n[1] * dir[1] + n[2] * dir[2] > 0.0f)
	{
		n[0] = -n[0];
		n[1] = -n[1];
		n[2] = -n[2];
	}
	outT = t;
	outNormal[0] = n[0];
	outNormal[1] = n[1];
	outNormal[2] = n[2];
	return true;
}

struct DtNavMeshDeleter
{
	void operator()(dtNavMesh* p) const
	{
		if (p)
			dtFreeNavMesh(p);
	}
};

struct DtNavMeshQueryDeleter
{
	void operator()(dtNavMeshQuery* p) const
	{
		if (p)
			dtFreeNavMeshQuery(p);
	}
};

} // namespace

struct WorldCollision::Impl
{
	dfw::World world;
	std::string ef2EntityString;
	std::vector<WorldLightDesc> lights;
	bool loaded = false;

	int numAreas = 0;
	std::vector<int> areaPortals;
	std::vector<uint8_t> areaManaged;
	std::vector<int> areaFlood;
	struct SkyBox
	{
		float mins[3];
		float maxs[3];
	};
	std::vector<SkyBox> skyBoxes;
	struct SectionBox
	{
		int partIndex = -1;
		float mins[3];
		float maxs[3];
	};
	std::vector<SectionBox> sectionBoxes;

	std::unique_ptr<dtNavMesh, DtNavMeshDeleter> navMesh;
	mutable std::unique_ptr<dtNavMeshQuery, DtNavMeshQueryDeleter> navQuery;
	bool hasNav = false;

	void RebuildAreaFlood();
	void TraceBrush(const dfw::ColBrush& brush,
					const float start[3],
					const float end[3],
					const float mins[3],
					const float maxs[3],
					int contentMask,
					int entityNum,
					TraceHit& ioHit) const;
	void TraceColMesh(const dfw::ColMesh& mesh,
					  const float start[3],
					  const float end[3],
					  const float mins[3],
					  const float maxs[3],
					  int contentMask,
					  int entityNum,
					  TraceHit& ioHit) const;
};

WorldCollision::WorldCollision() : impl_(std::make_unique<Impl>()) {}
WorldCollision::~WorldCollision() = default;

bool WorldCollision::IsLoaded() const { return impl_->loaded; }
int WorldCollision::NumSubModels() const { return (int)impl_->world.models.size(); }
const std::string& WorldCollision::EntityString() const { return impl_->ef2EntityString; }
const std::vector<WorldLightDesc>& WorldCollision::Lights() const { return impl_->lights; }
bool WorldCollision::HasNavMesh() const { return impl_->hasNav; }

bool WorldCollision::Load(const std::vector<uint8_t>& dfwBytes,
						  const std::vector<uint8_t>* dfnavBytes,
						  std::string& err)
{
	Clear();
	std::vector<std::string> warnings;
	const std::shared_ptr<const dfw::World> cached =
		dfw::ReadCached(dfwBytes.data(), dfwBytes.size(), err, &warnings);
	if (!cached)
		return false;

	// Retain only collision/models/areas/vis (not render GEOM) and translate flags to EF2 layout.
	impl_->world.models = cached->models;
	impl_->world.collision = cached->collision;
	impl_->world.areas = cached->areas;
	impl_->world.vis = cached->vis;

	impl_->ef2EntityString = BuildEf2EntitiesText(*cached);
	impl_->lights.reserve(cached->lights.size());
	for (const auto& l : cached->lights)
	{
		WorldLightDesc d{};
		std::memcpy(d.position, l.position, sizeof(d.position));
		std::memcpy(d.color, l.color, sizeof(d.color));
		d.intensity = l.intensity;
		d.range = l.range;
		impl_->lights.push_back(d);
	}

	// Remap DF3 RBSP collision flags in-place to EF2 fgame surfaceflags.h layout.
	for (auto& b : impl_->world.collision.brushes)
		b.contentFlags = TranslateDf3ContentsToEf2(b.contentFlags);
	for (auto& bs : impl_->world.collision.brushSides)
		bs.surfaceFlags = TranslateDf3SurfaceFlagsToEf2(bs.surfaceFlags);
	for (auto& cm : impl_->world.collision.meshes)
	{
		cm.contentFlags = TranslateDf3ContentsToEf2(cm.contentFlags);
		cm.surfaceFlags = TranslateDf3SurfaceFlagsToEf2(cm.surfaceFlags);
	}
	for (auto& mod : impl_->world.models)
		mod.contents = TranslateDf3ContentsToEf2(mod.contents);

	impl_->numAreas = (int)impl_->world.areas.areaCount;
	for (const auto& c : impl_->world.areas.cells)
		if (c.area + 1 > impl_->numAreas)
			impl_->numAreas = c.area + 1;
	if (impl_->numAreas < 1)
		impl_->numAreas = 1;
	impl_->areaPortals.assign((size_t)impl_->numAreas * (size_t)impl_->numAreas, 0);
	impl_->areaManaged.assign((size_t)impl_->numAreas, 0);
	impl_->areaFlood.assign((size_t)impl_->numAreas, 0);
	impl_->RebuildAreaFlood();

	// Cache sky-surface cluster bounds so cgame skips the 3D skybox pass indoors (FIX-06).
	impl_->skyBoxes.clear();
	for (const auto& cl : cached->clusters)
	{
		bool isSky = (cl.surfaceFlags & dfw::kSurfSky) != 0;
		if (!isSky && cl.materialIdx < cached->materials.size())
		{
			const auto& mat = cached->materials[cl.materialIdx];
			isSky = (mat.surfaceFlags & dfw::kSurfSky) != 0 ||
					mat.name.find("skyportal") != std::string::npos;
		}
		if (!isSky)
			continue;
		if (cl.maxs[0] < cl.mins[0] || cl.maxs[1] < cl.mins[1] || cl.maxs[2] < cl.mins[2])
			continue;
		Impl::SkyBox sb;
		std::memcpy(sb.mins, cl.mins, sizeof(sb.mins));
		std::memcpy(sb.maxs, cl.maxs, sizeof(sb.maxs));
		impl_->skyBoxes.push_back(sb);
	}

	// Cache stitched section AABBs emitted on stitch_map_* markers so cgame picks
	// the section-local RF_SKYORIGIN even on huge exterior maps (FIX-06).
	impl_->sectionBoxes.clear();
	for (const dfw::Entity& ent : cached->entityList)
	{
		int partIdx = -1;
		bool hasMin = false, hasMax = false;
		Impl::SectionBox sb{};
		for (const dfw::EntityProp& prop : ent.props)
		{
			if (prop.key == "stitch_part")
			{
				const std::string v = dfw::FormatEntityPropValue(prop);
				partIdx = std::atoi(v.c_str());
			}
			else if (prop.key == "stitch_mins")
			{
				const std::string v = dfw::FormatEntityPropValue(prop);
				double x = 0, y = 0, z = 0;
				if (std::sscanf(v.c_str(), "%lf %lf %lf", &x, &y, &z) == 3)
				{
					sb.mins[0] = (float)x; sb.mins[1] = (float)y; sb.mins[2] = (float)z;
					hasMin = true;
				}
			}
			else if (prop.key == "stitch_maxs")
			{
				const std::string v = dfw::FormatEntityPropValue(prop);
				double x = 0, y = 0, z = 0;
				if (std::sscanf(v.c_str(), "%lf %lf %lf", &x, &y, &z) == 3)
				{
					sb.maxs[0] = (float)x; sb.maxs[1] = (float)y; sb.maxs[2] = (float)z;
					hasMax = true;
				}
			}
		}
		if (partIdx >= 0 && hasMin && hasMax)
		{
			sb.partIndex = partIdx;
			impl_->sectionBoxes.push_back(sb);
		}
	}

	impl_->navQuery.reset();
	impl_->navMesh.reset();
	impl_->hasNav = false;
	if (dfnavBytes && !dfnavBytes->empty())
	{
		std::unique_ptr<dtNavMesh, DtNavMeshDeleter> mesh(dtAllocNavMesh());
		std::unique_ptr<dtNavMeshQuery, DtNavMeshQueryDeleter> query(dtAllocNavMeshQuery());
		std::string navErr;
		if (mesh && query && dfnav::Read(dfnavBytes->data(), dfnavBytes->size(), *mesh, navErr) &&
			dtStatusSucceed(query->init(mesh.get(), 2048)))
		{
			impl_->navMesh = std::move(mesh);
			impl_->navQuery = std::move(query);
			impl_->hasNav = true;
		}
	}

	impl_->loaded = true;
	return true;
}

void WorldCollision::Clear()
{
	impl_->world = dfw::World{};
	impl_->ef2EntityString.clear();
	impl_->lights.clear();
	impl_->loaded = false;
	impl_->numAreas = 0;
	impl_->areaPortals.clear();
	impl_->areaManaged.clear();
	impl_->areaFlood.clear();
	impl_->skyBoxes.clear();
	impl_->sectionBoxes.clear();
	impl_->navQuery.reset();
	impl_->navMesh.reset();
	impl_->hasNav = false;
}

bool WorldCollision::SubModelBounds(int subModelIdx, float outMins[3], float outMaxs[3]) const
{
	if (!impl_->loaded || subModelIdx < 0 || subModelIdx >= (int)impl_->world.models.size())
	{
		outMins[0] = outMins[1] = outMins[2] = 0.0f;
		outMaxs[0] = outMaxs[1] = outMaxs[2] = 0.0f;
		return false;
	}
	const auto& m = impl_->world.models[(size_t)subModelIdx];
	for (int a = 0; a < 3; ++a)
	{
		outMins[a] = m.mins[a];
		outMaxs[a] = m.maxs[a];
	}
	return true;
}

int WorldCollision::SubModelContents(int subModelIdx) const
{
	if (!impl_->loaded || subModelIdx < 0 || subModelIdx >= (int)impl_->world.models.size())
		return 0;
	const auto& m = impl_->world.models[(size_t)subModelIdx];
	int mask = (int)m.contents;
	for (uint32_t i = 0; i < m.brushCount; ++i)
	{
		const uint32_t bi = m.firstBrush + i;
		if (bi < impl_->world.collision.brushes.size())
			mask |= (int)impl_->world.collision.brushes[bi].contentFlags;
	}
	for (uint32_t i = 0; i < m.colMeshCount; ++i)
	{
		const uint32_t mi = m.firstColMesh + i;
		if (mi < impl_->world.collision.meshes.size())
			mask |= (int)impl_->world.collision.meshes[mi].contentFlags;
	}
	return mask;
}

int WorldCollision::PointContents(const float p[3], int subModelIdx, const float* origin, const float* angles) const
{
	if (!impl_->loaded || subModelIdx < 0 || subModelIdx >= (int)impl_->world.models.size())
		return 0;

	float pt[3] = { p[0], p[1], p[2] };
	if (origin)
	{
		const bool rot = HasNonZeroAngles(angles);
		float axis[3][3];
		if (rot)
			AnglesToAxisRows(angles, axis);
		WorldToLocalPoint(p, origin, axis, rot, pt);
	}

	auto testBrush = [&](const dfw::ColBrush& b) -> bool {
		if (!PointInAabb(pt, b.mins, b.maxs))
			return false;
		for (uint32_t s = 0; s < b.sideCount; ++s)
		{
			const uint32_t si = b.firstSide + s;
			if (si >= impl_->world.collision.brushSides.size())
				return false;
			const auto& side = impl_->world.collision.brushSides[si];
			if (side.planeNum >= impl_->world.collision.planes.size())
				return false;
			const auto& pl = impl_->world.collision.planes[side.planeNum];
			if (pt[0] * pl.normal[0] + pt[1] * pl.normal[1] + pt[2] * pl.normal[2] > pl.dist)
				return false;
		}
		return true;
	};

	int mask = 0;
	if (subModelIdx == 0 && !impl_->world.collision.brushBvh.empty())
	{
		int stack[64];
		int sp = 0;
		stack[sp++] = 0;
		while (sp > 0)
		{
			const int nodeIdx = stack[--sp];
			if (nodeIdx < 0 || (size_t)nodeIdx >= impl_->world.collision.brushBvh.size())
				continue;
			const auto& node = impl_->world.collision.brushBvh[(size_t)nodeIdx];
			if (!PointInAabb(pt, node.mins, node.maxs))
				continue;
			if (node.left < 0)
			{
				const uint32_t first = (uint32_t)(~node.left);
				const uint32_t count = (uint32_t)node.right;
				for (uint32_t i = 0; i < count; ++i)
				{
					const uint32_t oi = first + i;
					if (oi >= impl_->world.collision.brushOrder.size())
						break;
					const uint32_t bi = impl_->world.collision.brushOrder[oi];
					if (bi >= impl_->world.collision.brushes.size())
						continue;
					const auto& b = impl_->world.collision.brushes[bi];
					if (testBrush(b))
						mask |= (int)b.contentFlags;
				}
			}
			else
			{
				if (sp + 2 <= 64)
				{
					stack[sp++] = node.right;
					stack[sp++] = node.left;
				}
			}
		}
		return mask;
	}

	const auto& m = impl_->world.models[(size_t)subModelIdx];
	for (uint32_t i = 0; i < m.brushCount; ++i)
	{
		const uint32_t bi = m.firstBrush + i;
		if (bi < impl_->world.collision.brushes.size() && testBrush(impl_->world.collision.brushes[bi]))
			mask |= (int)impl_->world.collision.brushes[bi].contentFlags;
	}
	return mask;
}

int WorldCollision::PointBrushNum(const float p[3]) const
{
	if (!impl_->loaded || impl_->world.models.empty())
		return -1;
	const auto& m = impl_->world.models[0];
	for (uint32_t i = 0; i < m.brushCount; ++i)
	{
		const uint32_t bi = m.firstBrush + i;
		if (bi >= impl_->world.collision.brushes.size())
			break;
		const auto& b = impl_->world.collision.brushes[bi];
		if (!PointInAabb(p, b.mins, b.maxs))
			continue;
		bool inside = true;
		for (uint32_t s = 0; s < b.sideCount; ++s)
		{
			const uint32_t si = b.firstSide + s;
			if (si >= impl_->world.collision.brushSides.size())
			{
				inside = false;
				break;
			}
			const auto& side = impl_->world.collision.brushSides[si];
			if (side.planeNum >= impl_->world.collision.planes.size())
			{
				inside = false;
				break;
			}
			const auto& pl = impl_->world.collision.planes[side.planeNum];
			if (p[0] * pl.normal[0] + p[1] * pl.normal[1] + p[2] * pl.normal[2] > pl.dist)
			{
				inside = false;
				break;
			}
		}
		if (inside)
			return (int)bi;
	}
	return -1;
}

void WorldCollision::Impl::TraceBrush(const dfw::ColBrush& b,
									  const float start[3],
									  const float end[3],
									  const float mins[3],
									  const float maxs[3],
									  int contentMask,
									  int entityNum,
									  TraceHit& ioHit) const
{
	if ((b.contentFlags & (uint32_t)contentMask) == 0)
		return;
	if (!SweepAabbHitsBox(start, end, mins, maxs, b.mins, b.maxs, ioHit.fraction))
		return;

	float enterFrac = -1.0f;
	float leaveFrac = 1.0f;
	bool startout = false;
	bool getout = false;
	const dfw::ColPlane* clipPlane = nullptr;
	uint32_t clipSurfFlags = 0;

	for (uint32_t s = 0; s < b.sideCount; ++s)
	{
		const uint32_t si = b.firstSide + s;
		if (si >= world.collision.brushSides.size())
			return;
		const auto& side = world.collision.brushSides[si];
		if (side.planeNum >= world.collision.planes.size())
			return;
		const auto& pl = world.collision.planes[side.planeNum];

		// Most negative corner along plane normal gives Minkowski expansion offset.
		const float ox = (pl.normal[0] < 0.0f) ? maxs[0] : mins[0];
		const float oy = (pl.normal[1] < 0.0f) ? maxs[1] : mins[1];
		const float oz = (pl.normal[2] < 0.0f) ? maxs[2] : mins[2];
		const float dist = pl.dist - (ox * pl.normal[0] + oy * pl.normal[1] + oz * pl.normal[2]);

		const float d1 = start[0] * pl.normal[0] + start[1] * pl.normal[1] + start[2] * pl.normal[2] - dist;
		const float d2 = end[0] * pl.normal[0] + end[1] * pl.normal[1] + end[2] * pl.normal[2] - dist;

		if (d2 > 0.0f)
			getout = true;
		if (d1 > 0.0f)
			startout = true;

		if (d1 > 0.0f && (d2 >= kClipEps || d2 >= d1))
			return;
		if (d1 <= 0.0f && d2 <= 0.0f)
			continue;

		if (d1 > d2)
		{
			float f = (d1 - kClipEps) / (d1 - d2);
			if (f < 0.0f)
				f = 0.0f;
			if (f > enterFrac)
			{
				enterFrac = f;
				clipPlane = &pl;
				clipSurfFlags = side.surfaceFlags;
			}
		}
		else
		{
			const float f = (d1 + kClipEps) / (d1 - d2);
			if (f < leaveFrac)
				leaveFrac = f;
		}
	}

	if (!startout)
	{
		ioHit.startsolid = true;
		if (!getout)
		{
			ioHit.allsolid = true;
			ioHit.fraction = 0.0f;
			ioHit.contents = (int)b.contentFlags;
			ioHit.entityNum = entityNum;
		}
		return;
	}

	if (enterFrac < leaveFrac && enterFrac > -1.0f && enterFrac < ioHit.fraction)
	{
		if (enterFrac < 0.0f)
			enterFrac = 0.0f;
		ioHit.fraction = enterFrac;
		if (clipPlane)
		{
			ioHit.planeNormal[0] = clipPlane->normal[0];
			ioHit.planeNormal[1] = clipPlane->normal[1];
			ioHit.planeNormal[2] = clipPlane->normal[2];
			ioHit.planeDist = clipPlane->dist;
			ioHit.planeType = PlaneType(clipPlane->normal);
			ioHit.planeSignbits = PlaneSignbits(clipPlane->normal);
		}
		ioHit.surfaceFlags = (int)clipSurfFlags;
		ioHit.contents = (int)b.contentFlags;
		ioHit.entityNum = entityNum;
	}
}

void WorldCollision::Impl::TraceColMesh(const dfw::ColMesh& mesh,
										const float start[3],
										const float end[3],
										const float mins[3],
										const float maxs[3],
										int contentMask,
										int entityNum,
										TraceHit& ioHit) const
{
	if ((mesh.contentFlags & (uint32_t)contentMask) == 0 || mesh.indices.empty())
		return;
	if (!SweepAabbHitsBox(start, end, mins, maxs, mesh.mins, mesh.maxs, ioHit.fraction))
		return;

	const bool isPoint = (maxs[0] - mins[0] < 1e-4f) && (maxs[1] - mins[1] < 1e-4f) && (maxs[2] - mins[2] < 1e-4f);
	const float dir[3] = { end[0] - start[0], end[1] - start[1], end[2] - start[2] };

	// Swept AABB vs beveled triangle polytope (matches Quake 3 patch facet collision).
	auto testTri = [&](uint32_t triIdx) {
		const uint32_t i0 = mesh.indices[triIdx * 3u + 0];
		const uint32_t i1 = mesh.indices[triIdx * 3u + 1];
		const uint32_t i2 = mesh.indices[triIdx * 3u + 2];
		const float* v0 = &mesh.vertices[i0 * 3u];
		const float* v1 = &mesh.vertices[i1 * 3u];
		const float* v2 = &mesh.vertices[i2 * 3u];

		constexpr float kSlabHalf = 0.25f;
		float tMin[3], tMax[3];
		for (int a = 0; a < 3; ++a)
		{
			tMin[a] = std::min({ v0[a], v1[a], v2[a] });
			tMax[a] = std::max({ v0[a], v1[a], v2[a] });
		}
		const float padMin[3] = { tMin[0] - kSlabHalf, tMin[1] - kSlabHalf, tMin[2] - kSlabHalf };
		const float padMax[3] = { tMax[0] + kSlabHalf, tMax[1] + kSlabHalf, tMax[2] + kSlabHalf };
		if (!SweepAabbHitsBox(start, end, mins, maxs, padMin, padMax, ioHit.fraction))
			return;

		if (isPoint)
		{
			float t = 1.0f;
			float n[3];
			if (RayTriangleIntersect(start, dir, v0, v1, v2, ioHit.fraction, t, n))
			{
				const float len = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
				if (len > 1e-5f)
					t = std::max(0.0f, t - kClipEps / len);
				if (t < ioHit.fraction)
				{
					ioHit.fraction = t;
					ioHit.planeNormal[0] = n[0];
					ioHit.planeNormal[1] = n[1];
					ioHit.planeNormal[2] = n[2];
					ioHit.planeDist = v0[0] * n[0] + v0[1] * n[1] + v0[2] * n[2];
					ioHit.planeType = PlaneType(n);
					ioHit.planeSignbits = PlaneSignbits(n);
					ioHit.surfaceFlags = (int)mesh.surfaceFlags;
					ioHit.contents = (int)mesh.contentFlags;
					ioHit.entityNum = entityNum;
				}
			}
			return;
		}

		const float e0[3] = { v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2] };
		const float e1[3] = { v2[0] - v1[0], v2[1] - v1[1], v2[2] - v1[2] };
		const float e2[3] = { v0[0] - v2[0], v0[1] - v2[1], v0[2] - v2[2] };
		float n[3] = {
			e0[1] * (v2[2] - v0[2]) - e0[2] * (v2[1] - v0[1]),
			e0[2] * (v2[0] - v0[0]) - e0[0] * (v2[2] - v0[2]),
			e0[0] * (v2[1] - v0[1]) - e0[1] * (v2[0] - v0[0]),
		};
		const float nlen = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
		if (nlen < 1e-6f)
			return;
		n[0] /= nlen;
		n[1] /= nlen;
		n[2] /= nlen;

		float enterFrac = -1.0f;
		float leaveFrac = 1.0f;
		bool startout = false;
		bool getout = false;
		float hitN[3] = { n[0], n[1], n[2] };
		float hitDist = 0.0f;
		bool hasHit = false;

		auto clipPlane = [&](const float pn[3], float pd) -> bool {
			const float ox = (pn[0] < 0.0f) ? maxs[0] : mins[0];
			const float oy = (pn[1] < 0.0f) ? maxs[1] : mins[1];
			const float oz = (pn[2] < 0.0f) ? maxs[2] : mins[2];
			const float dist = pd - (ox * pn[0] + oy * pn[1] + oz * pn[2]);
			const float d1 = start[0] * pn[0] + start[1] * pn[1] + start[2] * pn[2] - dist;
			const float d2 = end[0] * pn[0] + end[1] * pn[1] + end[2] * pn[2] - dist;
			if (d2 > 0.0f) getout = true;
			if (d1 > 0.0f) startout = true;
			if (d1 > 0.0f && (d2 >= kClipEps || d2 >= d1))
				return false;
			if (d1 <= 0.0f && d2 <= 0.0f)
				return true;
			if (d1 > d2)
			{
				float f = (d1 - kClipEps) / (d1 - d2);
				if (f < 0.0f) f = 0.0f;
				if (f > enterFrac)
				{
					enterFrac = f;
					hitN[0] = pn[0];
					hitN[1] = pn[1];
					hitN[2] = pn[2];
					hitDist = pd;
					hasHit = true;
				}
			}
			else
			{
				const float f = (d1 + kClipEps) / (d1 - d2);
				if (f < leaveFrac)
					leaveFrac = f;
			}
			return true;
		};

		// 1. Symmetric thin slab (+/-0.25u along n) so curved/patch floors are solid from
		//    both winding orders and axial bounding planes never collapse thickness to zero.
		const float fd = v0[0] * n[0] + v0[1] * n[1] + v0[2] * n[2];
		if (!clipPlane(n, fd + kSlabHalf))
			return;
		const float negN[3] = { -n[0], -n[1], -n[2] };
		if (!clipPlane(negN, -fd + kSlabHalf))
			return;

		// 2. Axial bounding planes of the slabbed triangle.
		for (int a = 0; a < 3; ++a)
		{
			const float axPad = kSlabHalf * std::fabs(n[a]);
			float posAx[3] = { 0, 0, 0 };
			float negAx[3] = { 0, 0, 0 };
			posAx[a] = 1.0f;
			negAx[a] = -1.0f;
			if (!clipPlane(posAx, tMax[a] + axPad))
				return;
			if (!clipPlane(negAx, -(tMin[a] - axPad)))
				return;
		}

		// 3. In-plane outward edge planes.
		const float* verts[3] = { v0, v1, v2 };
		const float* edges[3] = { e0, e1, e2 };
		for (int i = 0; i < 3; ++i)
		{
			const float* e = edges[i];
			float en[3] = {
				e[1] * n[2] - e[2] * n[1],
				e[2] * n[0] - e[0] * n[2],
				e[0] * n[1] - e[1] * n[0],
			};
			const float elen = std::sqrt(en[0] * en[0] + en[1] * en[1] + en[2] * en[2]);
			if (elen < 1e-6f)
				continue;
			en[0] /= elen;
			en[1] /= elen;
			en[2] /= elen;
			// Ensure normal points away from the opposite vertex.
			const float* va = verts[i];
			const float* vOpp = verts[(i + 2) % 3];
			if ((vOpp[0] - va[0]) * en[0] + (vOpp[1] - va[1]) * en[1] + (vOpp[2] - va[2]) * en[2] > 0.0f)
			{
				en[0] = -en[0];
				en[1] = -en[1];
				en[2] = -en[2];
			}
			const float ed = va[0] * en[0] + va[1] * en[1] + va[2] * en[2];
			if (!clipPlane(en, ed))
				return;
		}

		// 4. Edge-vs-AABB-axis bevel planes for accurate sloped/curved grazing collisions.
		for (int i = 0; i < 3; ++i)
		{
			const float* e = edges[i];
			const float* va = verts[i];
			const float* vOpp = verts[(i + 2) % 3];
			for (int a = 0; a < 3; ++a)
			{
				float bn[3] = { 0, 0, 0 };
				if (a == 0)      { bn[1] =  e[2]; bn[2] = -e[1]; }
				else if (a == 1) { bn[0] = -e[2]; bn[2] =  e[0]; }
				else             { bn[0] =  e[1]; bn[1] = -e[0]; }
				const float blen = std::sqrt(bn[0] * bn[0] + bn[1] * bn[1] + bn[2] * bn[2]);
				if (blen < 1e-6f)
					continue;
				bn[0] /= blen;
				bn[1] /= blen;
				bn[2] /= blen;
				const float oppDot = (vOpp[0] - va[0]) * bn[0] + (vOpp[1] - va[1]) * bn[1] + (vOpp[2] - va[2]) * bn[2];
				if (std::fabs(oppDot) < 1e-5f)
					continue;
				if (oppDot > 0.0f)
				{
					bn[0] = -bn[0];
					bn[1] = -bn[1];
					bn[2] = -bn[2];
				}
				const float bevelPad = kSlabHalf * std::fabs(bn[0] * n[0] + bn[1] * n[1] + bn[2] * n[2]);
				const float bd = va[0] * bn[0] + va[1] * bn[1] + va[2] * bn[2] + bevelPad;
				if (!clipPlane(bn, bd))
					return;
			}
		}

		if (!startout)
		{
			ioHit.startsolid = true;
			if (!getout)
			{
				ioHit.allsolid = true;
				ioHit.fraction = 0.0f;
				ioHit.contents = (int)mesh.contentFlags;
				ioHit.entityNum = entityNum;
			}
			return;
		}

		if (enterFrac < leaveFrac && enterFrac > -1.0f && enterFrac < ioHit.fraction && hasHit)
		{
			if (enterFrac < 0.0f)
				enterFrac = 0.0f;
			ioHit.fraction = enterFrac;
			ioHit.planeNormal[0] = hitN[0];
			ioHit.planeNormal[1] = hitN[1];
			ioHit.planeNormal[2] = hitN[2];
			ioHit.planeDist = hitDist;
			ioHit.planeType = PlaneType(hitN);
			ioHit.planeSignbits = PlaneSignbits(hitN);
			ioHit.surfaceFlags = (int)mesh.surfaceFlags;
			ioHit.contents = (int)mesh.contentFlags;
			ioHit.entityNum = entityNum;
		}
	};

	if (!mesh.triBvh.empty())
	{
		int stack[64];
		int sp = 0;
		stack[sp++] = 0;
		while (sp > 0)
		{
			const auto& node = mesh.triBvh[(size_t)stack[--sp]];
			if (!SweepAabbHitsBox(start, end, mins, maxs, node.mins, node.maxs, ioHit.fraction))
				continue;
			if (node.left < 0)
			{
				const uint32_t first = (uint32_t)(~node.left);
				const uint32_t count = (uint32_t)node.right;
				for (uint32_t i = 0; i < count; ++i)
					testTri(mesh.triOrder[first + i]);
			}
			else if (sp + 2 <= 64)
			{
				stack[sp++] = node.right;
				stack[sp++] = node.left;
			}
		}
	}
	else
	{
		const uint32_t nTris = (uint32_t)(mesh.indices.size() / 3u);
		for (uint32_t ti = 0; ti < nTris; ++ti)
			testTri(ti);
	}
}

void WorldCollision::TraceSubModel(const float start[3],
								   const float mins[3],
								   const float maxs[3],
								   const float end[3],
								   int subModelIdx,
								   int contentMask,
								   const float* origin,
								   const float* angles,
								   TraceHit& ioHit) const
{
	if (!impl_->loaded || subModelIdx < 0 || subModelIdx >= (int)impl_->world.models.size())
		return;

	// Center asymmetric sweep boxes before rotating into local submodel space.
	float symMins[3], symMaxs[3], sAdj[3], eAdj[3];
	for (int a = 0; a < 3; ++a)
	{
		const float offset = 0.5f * (mins[a] + maxs[a]);
		symMins[a] = mins[a] - offset;
		symMaxs[a] = maxs[a] - offset;
		sAdj[a] = start[a] + offset;
		eAdj[a] = end[a] + offset;
	}

	const bool hasOrigin = origin != nullptr;
	const bool rot = hasOrigin && HasNonZeroAngles(angles);
	float axis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	float sLoc[3] = { sAdj[0], sAdj[1], sAdj[2] };
	float eLoc[3] = { eAdj[0], eAdj[1], eAdj[2] };
	if (hasOrigin)
	{
		if (rot)
			AnglesToAxisRows(angles, axis);
		WorldToLocalPoint(sAdj, origin, axis, rot, sLoc);
		WorldToLocalPoint(eAdj, origin, axis, rot, eLoc);
	}

	const float prevFrac = ioHit.fraction;
	const int entNum = (subModelIdx == 0) ? kEntityNumWorld : ioHit.entityNum;

	if (subModelIdx == 0 && !impl_->world.collision.brushBvh.empty())
	{
		int stack[64];
		int sp = 0;
		stack[sp++] = 0;
		while (sp > 0)
		{
			const int nodeIdx = stack[--sp];
			if (nodeIdx < 0 || (size_t)nodeIdx >= impl_->world.collision.brushBvh.size())
				continue;
			const auto& node = impl_->world.collision.brushBvh[(size_t)nodeIdx];
			if (!SweepAabbHitsBox(sLoc, eLoc, symMins, symMaxs, node.mins, node.maxs, ioHit.fraction))
				continue;
			if (node.left < 0)
			{
				const uint32_t first = (uint32_t)(~node.left);
				const uint32_t count = (uint32_t)node.right;
				for (uint32_t i = 0; i < count; ++i)
				{
					const uint32_t oi = first + i;
					if (oi >= impl_->world.collision.brushOrder.size())
						break;
					const uint32_t bi = impl_->world.collision.brushOrder[oi];
					if (bi < impl_->world.collision.brushes.size())
						impl_->TraceBrush(impl_->world.collision.brushes[bi],
										  sLoc, eLoc, symMins, symMaxs, contentMask, entNum, ioHit);
				}
			}
			else if (sp + 2 <= 64)
			{
				stack[sp++] = node.right;
				stack[sp++] = node.left;
			}
		}
		if (!impl_->world.collision.meshBvh.empty())
		{
			sp = 0;
			stack[sp++] = 0;
			while (sp > 0)
			{
				const int nodeIdx = stack[--sp];
				if (nodeIdx < 0 || (size_t)nodeIdx >= impl_->world.collision.meshBvh.size())
					continue;
				const auto& node = impl_->world.collision.meshBvh[(size_t)nodeIdx];
				if (!SweepAabbHitsBox(sLoc, eLoc, symMins, symMaxs, node.mins, node.maxs, ioHit.fraction))
					continue;
				if (node.left < 0)
				{
					const uint32_t first = (uint32_t)(~node.left);
					const uint32_t count = (uint32_t)node.right;
					for (uint32_t i = 0; i < count; ++i)
					{
						const uint32_t oi = first + i;
						if (oi >= impl_->world.collision.meshOrder.size())
							break;
						const uint32_t mi = impl_->world.collision.meshOrder[oi];
						if (mi < impl_->world.collision.meshes.size())
							impl_->TraceColMesh(impl_->world.collision.meshes[mi],
												sLoc, eLoc, symMins, symMaxs, contentMask, entNum, ioHit);
					}
				}
				else if (sp + 2 <= 64)
				{
					stack[sp++] = node.right;
					stack[sp++] = node.left;
				}
			}
		}
	}
	else
	{
		const auto& m = impl_->world.models[(size_t)subModelIdx];
		for (uint32_t i = 0; i < m.brushCount; ++i)
		{
			const uint32_t bi = m.firstBrush + i;
			if (bi < impl_->world.collision.brushes.size())
				impl_->TraceBrush(impl_->world.collision.brushes[bi], sLoc, eLoc, symMins, symMaxs, contentMask, entNum, ioHit);
		}
		for (uint32_t i = 0; i < m.colMeshCount; ++i)
		{
			const uint32_t mi = m.firstColMesh + i;
			if (mi < impl_->world.collision.meshes.size())
				impl_->TraceColMesh(impl_->world.collision.meshes[mi], sLoc, eLoc, symMins, symMaxs, contentMask, entNum, ioHit);
		}
	}

	if (ioHit.fraction < prevFrac)
	{
		if (rot)
		{
			float wn[3];
			LocalToWorldDir(ioHit.planeNormal, axis, wn);
			ioHit.planeNormal[0] = wn[0];
			ioHit.planeNormal[1] = wn[1];
			ioHit.planeNormal[2] = wn[2];
			ioHit.planeType = PlaneType(wn);
			ioHit.planeSignbits = PlaneSignbits(wn);
		}
		if (hasOrigin)
		{
			ioHit.planeDist += ioHit.planeNormal[0] * origin[0] +
							   ioHit.planeNormal[1] * origin[1] +
							   ioHit.planeNormal[2] * origin[2];
		}
	}
}

void WorldCollision::TraceBox(const float start[3],
							  const float mins[3],
							  const float maxs[3],
							  const float end[3],
							  const float boxMins[3],
							  const float boxMaxs[3],
							  const float boxOrigin[3],
							  const float* boxAngles,
							  int boxContents,
							  int entityNum,
							  TraceHit& ioHit)
{
	float symMins[3], symMaxs[3], sAdj[3], eAdj[3];
	for (int a = 0; a < 3; ++a)
	{
		const float offset = 0.5f * (mins[a] + maxs[a]);
		symMins[a] = mins[a] - offset;
		symMaxs[a] = maxs[a] - offset;
		sAdj[a] = start[a] + offset;
		eAdj[a] = end[a] + offset;
	}

	const bool rot = HasNonZeroAngles(boxAngles);
	float axis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	if (rot)
		AnglesToAxisRows(boxAngles, axis);

	float sLoc[3], eLoc[3];
	WorldToLocalPoint(sAdj, boxOrigin, axis, rot, sLoc);
	WorldToLocalPoint(eAdj, boxOrigin, axis, rot, eLoc);

	float enterFrac = -1.0f;
	float leaveFrac = 1.0f;
	bool startout = false;
	bool getout = false;
	float hitN[3] = { 0.0f, 0.0f, 1.0f };
	float hitDist = 0.0f;
	bool hasHit = false;

	auto testPlane = [&](float nx, float ny, float nz, float dist, float d1, float d2) -> bool {
		if (d2 > 0.0f) getout = true;
		if (d1 > 0.0f) startout = true;
		if (d1 > 0.0f && (d2 >= kClipEps || d2 >= d1))
			return false;
		if (d1 <= 0.0f && d2 <= 0.0f)
			return true;
		if (d1 > d2)
		{
			float f = (d1 - kClipEps) / (d1 - d2);
			if (f < 0.0f) f = 0.0f;
			if (f > enterFrac)
			{
				enterFrac = f;
				hitN[0] = nx;
				hitN[1] = ny;
				hitN[2] = nz;
				hitDist = dist;
				hasHit = true;
			}
		}
		else
		{
			const float f = (d1 + kClipEps) / (d1 - d2);
			if (f < leaveFrac)
				leaveFrac = f;
		}
		return true;
	};

	for (int a = 0; a < 3; ++a)
	{
		const float nx = (a == 0) ? 1.0f : 0.0f;
		const float ny = (a == 1) ? 1.0f : 0.0f;
		const float nz = (a == 2) ? 1.0f : 0.0f;
		if (!testPlane(nx, ny, nz, boxMaxs[a], sLoc[a] - (boxMaxs[a] - symMins[a]), eLoc[a] - (boxMaxs[a] - symMins[a])))
			return;
		if (!testPlane(-nx, -ny, -nz, -boxMins[a], (boxMins[a] - symMaxs[a]) - sLoc[a], (boxMins[a] - symMaxs[a]) - eLoc[a]))
			return;
	}

	if (!startout)
	{
		ioHit.startsolid = true;
		if (!getout)
		{
			ioHit.allsolid = true;
			ioHit.fraction = 0.0f;
			ioHit.contents = boxContents;
			ioHit.entityNum = entityNum;
		}
		return;
	}

	if (enterFrac < leaveFrac && enterFrac > -1.0f && enterFrac < ioHit.fraction)
	{
		if (enterFrac < 0.0f)
			enterFrac = 0.0f;
		ioHit.fraction = enterFrac;
		if (hasHit)
		{
			float wn[3] = { hitN[0], hitN[1], hitN[2] };
			if (rot)
				LocalToWorldDir(hitN, axis, wn);
			ioHit.planeNormal[0] = wn[0];
			ioHit.planeNormal[1] = wn[1];
			ioHit.planeNormal[2] = wn[2];
			ioHit.planeDist = hitDist + wn[0] * boxOrigin[0] + wn[1] * boxOrigin[1] + wn[2] * boxOrigin[2];
			ioHit.planeType = PlaneType(wn);
			ioHit.planeSignbits = PlaneSignbits(wn);
		}
		ioHit.surfaceFlags = 0;
		ioHit.contents = boxContents;
		ioHit.entityNum = entityNum;
	}
}

void WorldCollision::PointAreaCluster(const float p[3], int& outArea, int& outCluster) const
{
	outArea = 0;
	outCluster = -1;
	if (!impl_->loaded || impl_->world.areas.cells.empty())
		return;
	// Skip solid/invalid leaf AABBs (area < 0 or cluster < 0) so overlapping solid
	// leaves never overwrite a valid room area with 0 and falsely split AreasConnected.
	if (!impl_->world.areas.bvh.empty())
	{
		int stack[64];
		int sp = 0;
		stack[sp++] = 0;
		while (sp > 0)
		{
			const auto& node = impl_->world.areas.bvh[(size_t)stack[--sp]];
			if (!PointInAabb(p, node.mins, node.maxs))
				continue;
			if (node.left < 0)
			{
				const uint32_t first = (uint32_t)(~node.left);
				const uint32_t count = (uint32_t)node.right;
				for (uint32_t i = 0; i < count; ++i)
				{
					const auto& c = impl_->world.areas.cells[impl_->world.areas.cellOrder[first + i]];
					if (c.area < 0 || c.cluster < 0)
						continue;
					if (PointInAabb(p, c.mins, c.maxs))
					{
						outArea = c.area;
						outCluster = c.cluster;
						return;
					}
				}
			}
			else if (sp + 2 <= 64)
			{
				stack[sp++] = node.right;
				stack[sp++] = node.left;
			}
		}
		return;
	}
	for (const auto& c : impl_->world.areas.cells)
	{
		if (c.area < 0 || c.cluster < 0)
			continue;
		if (PointInAabb(p, c.mins, c.maxs))
		{
			outArea = c.area;
			outCluster = c.cluster;
			return;
		}
	}
}

void WorldCollision::BoxAreas(const float mins[3], const float maxs[3], int& outArea1, int& outArea2) const
{
	outArea1 = -1;
	outArea2 = -1;
	if (!impl_->loaded || impl_->world.areas.cells.empty())
		return;
	for (const auto& c : impl_->world.areas.cells)
	{
		if (c.area < 0 || !AabbOverlap(mins, maxs, c.mins, c.maxs))
			continue;
		if (outArea1 < 0)
			outArea1 = c.area;
		else if (c.area != outArea1)
		{
			outArea2 = c.area;
			return;
		}
	}
}

bool WorldCollision::InPVS(const float p1[3], const float p2[3], bool ignorePortals) const
{
	if (!impl_->loaded)
		return true;
	int a1 = 0, c1 = -1, a2 = 0, c2 = -1;
	PointAreaCluster(p1, a1, c1);
	PointAreaCluster(p2, a2, c2);
	if (!ignorePortals && !AreasConnected(a1, a2))
		return false;
	if (impl_->world.vis.bits.empty() || impl_->world.vis.rowBytes == 0 || c1 < 0 || c2 < 0 ||
		(uint32_t)c1 >= impl_->world.vis.numClusters || (uint32_t)c2 >= impl_->world.vis.numClusters)
		return true;
	const uint8_t* row = impl_->world.vis.bits.data() + (size_t)c1 * (size_t)impl_->world.vis.rowBytes;
	return (row[c2 >> 3] & (1u << (c2 & 7))) != 0;
}

bool WorldCollision::BoxInPVS(const float viewOrg[3], const float mins[3], const float maxs[3]) const
{
	if (!impl_->loaded || impl_->world.areas.cells.empty() || impl_->world.vis.bits.empty() ||
		impl_->world.vis.rowBytes == 0 || impl_->world.vis.numClusters == 0)
		return true;
	int viewArea = 0, viewCluster = -1;
	PointAreaCluster(viewOrg, viewArea, viewCluster);
	if (viewCluster < 0 || (uint32_t)viewCluster >= impl_->world.vis.numClusters)
		return true;
	const uint8_t* row = impl_->world.vis.bits.data() + (size_t)viewCluster * (size_t)impl_->world.vis.rowBytes;
	constexpr float kPad = 4.0f;
	const float qMin[3] = { mins[0] - kPad, mins[1] - kPad, mins[2] - kPad };
	const float qMax[3] = { maxs[0] + kPad, maxs[1] + kPad, maxs[2] + kPad };

	bool anyValidCell = false;
	auto checkCell = [&](const dfw::AreaCell& c) -> bool {
		if (c.cluster < 0 || (uint32_t)c.cluster >= impl_->world.vis.numClusters)
			return false;
		if (!AabbOverlap(qMin, qMax, c.mins, c.maxs))
			return false;
		anyValidCell = true;
		return (row[c.cluster >> 3] & (1u << (c.cluster & 7))) != 0;
	};

	if (!impl_->world.areas.bvh.empty())
	{
		int stack[64];
		int sp = 0;
		stack[sp++] = 0;
		while (sp > 0)
		{
			const auto& node = impl_->world.areas.bvh[(size_t)stack[--sp]];
			if (!AabbOverlap(qMin, qMax, node.mins, node.maxs))
				continue;
			if (node.left < 0)
			{
				const uint32_t first = (uint32_t)(~node.left);
				const uint32_t count = (uint32_t)node.right;
				for (uint32_t i = 0; i < count; ++i)
				{
					if (checkCell(impl_->world.areas.cells[impl_->world.areas.cellOrder[first + i]]))
						return true;
				}
			}
			else if (sp + 2 <= 64)
			{
				stack[sp++] = node.right;
				stack[sp++] = node.left;
			}
		}
	}
	else
	{
		for (const auto& c : impl_->world.areas.cells)
		{
			if (checkCell(c))
				return true;
		}
	}
	// If the entity lies completely outside valid BSP leaves (e.g. void/skybox), stay conservative.
	return !anyValidCell;
}

bool WorldCollision::HasVisibleSky(const float viewOrg[3]) const
{
	if (!impl_->loaded || impl_->skyBoxes.empty())
		return false;
	if (impl_->world.areas.cells.empty() || impl_->world.vis.bits.empty() ||
		impl_->world.vis.rowBytes == 0 || impl_->world.vis.numClusters == 0)
		return true;
	int viewArea = 0, viewCluster = -1;
	PointAreaCluster(viewOrg, viewArea, viewCluster);
	if (viewCluster < 0 || (uint32_t)viewCluster >= impl_->world.vis.numClusters)
		return true;
	for (const auto& sb : impl_->skyBoxes)
	{
		if (BoxInPVS(viewOrg, sb.mins, sb.maxs))
			return true;
	}
	return false;
}

int WorldCollision::SectionIndexForPoint(const float p[3]) const
{
	if (!impl_->loaded || impl_->sectionBoxes.empty())
		return -1;
	for (const auto& sb : impl_->sectionBoxes)
	{
		if (PointInAabb(p, sb.mins, sb.maxs))
			return sb.partIndex;
	}
	return -1;
}

void WorldCollision::Impl::RebuildAreaFlood()
{
	std::fill(areaFlood.begin(), areaFlood.end(), 0);
	// Unmanaged areas (no portal registered yet) stay connected in flood group 1.
	int floodId = 1;
	for (int i = 0; i < numAreas; ++i)
	{
		if ((size_t)i < areaManaged.size() && areaManaged[(size_t)i] == 0)
			areaFlood[(size_t)i] = floodId;
	}
	for (int i = 0; i < numAreas; ++i)
	{
		if (areaFlood[(size_t)i] != 0)
			continue;
		++floodId;
		std::queue<int> q;
		areaFlood[(size_t)i] = floodId;
		q.push(i);
		while (!q.empty())
		{
			const int cur = q.front();
			q.pop();
			for (int j = 0; j < numAreas; ++j)
			{
				if (areaFlood[(size_t)j] == 0 && areaPortals[(size_t)cur * (size_t)numAreas + (size_t)j] > 0)
				{
					areaFlood[(size_t)j] = floodId;
					q.push(j);
				}
			}
		}
	}
}

bool WorldCollision::AreasConnected(int area1, int area2) const
{
	if (impl_->numAreas <= 1 || area1 == area2)
		return true;
	if (area1 < 0 || area2 < 0 || area1 >= impl_->numAreas || area2 >= impl_->numAreas)
		return true;
	return impl_->areaFlood[(size_t)area1] == impl_->areaFlood[(size_t)area2];
}

void WorldCollision::WriteAreaMask(const float viewOrg[3], uint8_t outMask[32]) const
{
	// Quake3/DF3 renderer convention: bit == 0 means visible, bit == 1 means culled.
	std::memset(outMask, 0, 32);
	if (!impl_->loaded || impl_->numAreas <= 1 || !viewOrg)
		return;
	int area = -1, cluster = -1;
	PointAreaCluster(viewOrg, area, cluster);
	if (area < 0 || area >= impl_->numAreas)
		return;
	for (int a = 0; a < impl_->numAreas && a < 256; ++a)
	{
		if (!AreasConnected(area, a))
			outMask[a >> 3] |= (uint8_t)(1u << (a & 7));
	}
}

void WorldCollision::AdjustAreaPortalState(int area1, int area2, bool open)
{
	if (area1 < 0 || area2 < 0 || area1 >= impl_->numAreas || area2 >= impl_->numAreas || area1 == area2)
		return;
	impl_->areaManaged[(size_t)area1] = 1;
	impl_->areaManaged[(size_t)area2] = 1;
	int& c12 = impl_->areaPortals[(size_t)area1 * (size_t)impl_->numAreas + (size_t)area2];
	int& c21 = impl_->areaPortals[(size_t)area2 * (size_t)impl_->numAreas + (size_t)area1];
	if (open)
	{
		++c12;
		++c21;
	}
	else if (c12 > 0)
	{
		--c12;
		--c21;
	}
	impl_->RebuildAreaFlood();
}

bool WorldCollision::NearestNavPoint(const float posZUp[3], float outZUp[3]) const
{
	if (!impl_->hasNav || !impl_->navQuery)
		return false;
	float posR[3];
	dfnav::ZUpToRecast(posZUp, posR);
	const float ext[3] = { 96.0f, 128.0f, 96.0f };
	dtQueryFilter filter;
	dtPolyRef ref = 0;
	float nearestR[3] = { 0, 0, 0 };
	if (dtStatusFailed(impl_->navQuery->findNearestPoly(posR, ext, &filter, &ref, nearestR)) || ref == 0)
		return false;
	dfnav::RecastToZUp(nearestR, outZUp);
	return true;
}

bool WorldCollision::FindNavPath(const float startZUp[3],
								 const float endZUp[3],
								 std::vector<std::array<float, 3>>& outWaypoints,
								 const NavHazardZone* hazards,
								 int numHazards) const
{
	outWaypoints.clear();
	if (!impl_->hasNav || !impl_->navQuery)
		return false;

	float sR[3], eR[3];
	dfnav::ZUpToRecast(startZUp, sR);
	dfnav::ZUpToRecast(endZUp, eR);

	const float ext[3] = { 96.0f, 128.0f, 96.0f };
	dtQueryFilter filter;
	dtPolyRef sRef = 0, eRef = 0;
	float sNear[3], eNear[3];
	if (dtStatusFailed(impl_->navQuery->findNearestPoly(sR, ext, &filter, &sRef, sNear)) || sRef == 0)
		return false;
	if (dtStatusFailed(impl_->navQuery->findNearestPoly(eR, ext, &filter, &eRef, eNear)) || eRef == 0)
		return false;

	auto runStraight = [&](dtPolyRef refA, const float posA[3], dtPolyRef refB, const float posB[3],
						   std::vector<std::array<float, 3>>& outPts) -> bool {
		outPts.clear();
		dtPolyRef polys[256];
		int npolys = 0;
		if (dtStatusFailed(impl_->navQuery->findPath(refA, refB, posA, posB, &filter, polys, &npolys, 256)) || npolys <= 0)
			return false;
		float straight[256 * 3];
		int nstraight = 0;
		if (dtStatusFailed(impl_->navQuery->findStraightPath(posA, posB, polys, npolys, straight, nullptr, nullptr, &nstraight, 256)) ||
			nstraight <= 0)
			return false;
		outPts.reserve((size_t)nstraight);
		for (int i = 0; i < nstraight; ++i)
		{
			std::array<float, 3> wp;
			dfnav::RecastToZUp(&straight[i * 3], wp.data());
			outPts.push_back(wp);
		}
		return true;
	};

	if (!runStraight(sRef, sNear, eRef, eNear, outWaypoints))
		return false;

	// AI-02: evaluate navmesh-following 2-leg detour when the direct path crosses an active hazard zone.
	if (hazards && numHazards > 0 && outWaypoints.size() >= 2)
	{
		auto evalPathCost = [&](const std::vector<std::array<float, 3>>& pts, int& outWorstHazard) -> float {
			outWorstHazard = -1;
			float worstPen = 0.0f;
			float total = 0.0f;
			for (size_t i = 0; i + 1 < pts.size(); ++i)
			{
				const auto& a = pts[i];
				const auto& b = pts[i + 1];
				const float abx = b[0] - a[0], aby = b[1] - a[1], abz = b[2] - a[2];
				const float len2 = abx * abx + aby * aby + abz * abz;
				const float len = std::sqrt(len2);
				total += len;
				if (len2 < 1e-4f)
					continue;
				for (int h = 0; h < numHazards; ++h)
				{
					const auto& hz = hazards[h];
					if (hz.radius <= 1.0f || hz.costMultiplier <= 1.01f)
						continue;
					const float t = std::clamp(((hz.origin[0] - a[0]) * abx + (hz.origin[1] - a[1]) * aby + (hz.origin[2] - a[2]) * abz) / len2, 0.0f, 1.0f);
					const float dx = (a[0] + t * abx) - hz.origin[0];
					const float dy = (a[1] + t * aby) - hz.origin[1];
					const float dz = (a[2] + t * abz) - hz.origin[2];
					const float safeR = hz.radius + 32.0f;
					if (dx * dx + dy * dy + dz * dz < safeR * safeR)
					{
						const float pen = len * (hz.costMultiplier - 1.0f);
						total += pen;
						if (pen > worstPen)
						{
							worstPen = pen;
							outWorstHazard = h;
						}
					}
				}
			}
			return total;
		};

		int hitIdx = -1;
		float bestCost = evalPathCost(outWaypoints, hitIdx);
		if (hitIdx >= 0)
		{
			const auto& hz = hazards[hitIdx];
			float dirX = endZUp[0] - startZUp[0];
			float dirY = endZUp[1] - startZUp[1];
			const float dLen = std::sqrt(dirX * dirX + dirY * dirY);
			if (dLen > 1e-3f)
			{
				dirX /= dLen;
				dirY /= dLen;
			}
			else
			{
				dirX = 1.0f;
				dirY = 0.0f;
			}
			const float perpX = -dirY;
			const float perpY = dirX;
			const float offset = hz.radius + 72.0f;
			for (int side = -1; side <= 1; side += 2)
			{
				const float candZUp[3] = {
					hz.origin[0] + perpX * offset * (float)side,
					hz.origin[1] + perpY * offset * (float)side,
					hz.origin[2],
				};
				float candR[3], candNear[3];
				dfnav::ZUpToRecast(candZUp, candR);
				dtPolyRef midRef = 0;
				if (dtStatusFailed(impl_->navQuery->findNearestPoly(candR, ext, &filter, &midRef, candNear)) || midRef == 0)
					continue;
				std::vector<std::array<float, 3>> leg1, leg2;
				if (!runStraight(sRef, sNear, midRef, candNear, leg1) || !runStraight(midRef, candNear, eRef, eNear, leg2))
					continue;
				std::vector<std::array<float, 3>> combined = std::move(leg1);
				for (size_t k = 1; k < leg2.size(); ++k)
					combined.push_back(leg2[k]);
				int dummyHit = -1;
				const float candCost = evalPathCost(combined, dummyHit);
				if (candCost + 1.0f < bestCost)
				{
					bestCost = candCost;
					outWaypoints.swap(combined);
				}
			}
		}
	}
	return true;
}

} // namespace hz_sv
