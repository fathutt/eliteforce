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
#include "src/core/cm_dfw.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace hz_sv
{
namespace
{

inline bool PointInAabb(const float p[3], const float mn[3], const float mx[3])
{
	return p[0] >= mn[0] && p[0] <= mx[0] && p[1] >= mn[1] && p[1] <= mx[1] && p[2] >= mn[2] && p[2] <= mx[2];
}

// Bijective DF3 RBSP content bits (src/core/surfaceflags.h) <-> EF2 fgame bits
// (src/game/sim/surfaceflags.h). Keeping the mapping invertible lets WorldCollision
// share immutable DF3 DfwGeometry with engine CM_* without cloning or mutating it.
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

uint32_t TranslateEf2ContentsToDf3(uint32_t ef2)
{
	uint32_t out = 0;
	if (ef2 & (1u << 0))  out |= (1u << 0);  // CONTENTS_SOLID
	if (ef2 & (1u << 3))  out |= (1u << 1);  // CONTENTS_LAVA
	if (ef2 & (1u << 4))  out |= (1u << 17); // CONTENTS_SLIME
	if (ef2 & (1u << 5))  out |= (1u << 2);  // CONTENTS_WATER
	if (ef2 & (1u << 6))  out |= (1u << 3);  // CONTENTS_FOG
	if (ef2 & (1u << 7))  out |= (1u << 13); // CONTENTS_LADDER
	if (ef2 & (1u << 11)) out |= (1u << 19); // CONTENTS_TELEPORTER
	if (ef2 & (1u << 16)) out |= (1u << 4);  // CONTENTS_PLAYERCLIP
	if (ef2 & (1u << 17)) out |= (1u << 5);  // CONTENTS_MONSTERCLIP
	if (ef2 & (1u << 19)) out |= (1u << 7);  // CONTENTS_WEAPONCLIP
	if (ef2 & (1u << 22)) out |= (1u << 6);  // CONTENTS_BOTCLIP
	if (ef2 & (1u << 27)) out |= (1u << 27); // CONTENTS_DETAIL
	if (ef2 & (1u << 29)) out |= (1u << 31); // CONTENTS_TRANSLUCENT
	if (ef2 & (1u << 31)) out |= (1u << 11); // CONTENTS_NODROP
	return out;
}

uint32_t TranslateDf3SurfaceFlagsToEf2(uint32_t df3)
{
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
			c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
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
	df3::cm::DfwClipInstance clip;
	std::string ef2EntityString;
	std::vector<WorldLightDesc> lights;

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
};

WorldCollision::WorldCollision() : impl_(std::make_unique<Impl>()) {}
WorldCollision::~WorldCollision() = default;

bool WorldCollision::IsLoaded() const { return impl_->clip.IsLoaded(); }
int WorldCollision::NumSubModels() const { return impl_->clip.NumSubModels(); }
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

	if (!impl_->clip.LoadFromWorld(cached))
		return false;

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

	// Cache sky-surface cluster bounds so cgame skips the 3D skybox pass indoors (FIX-06).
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
	for (const dfw::Entity& ent : cached->entityList)
	{
		int partIdx = -1;
		bool hasMin = false, hasMax = false;
		Impl::SectionBox sb{};
		for (const dfw::EntityProp& prop : ent.props)
		{
			if (prop.key == "stitch_part")
			{
				partIdx = std::atoi(dfw::FormatEntityPropValue(prop).c_str());
			}
			else if (prop.key == "stitch_mins")
			{
				double x = 0, y = 0, z = 0;
				if (std::sscanf(dfw::FormatEntityPropValue(prop).c_str(), "%lf %lf %lf", &x, &y, &z) == 3)
				{
					sb.mins[0] = static_cast<float>(x);
					sb.mins[1] = static_cast<float>(y);
					sb.mins[2] = static_cast<float>(z);
					hasMin = true;
				}
			}
			else if (prop.key == "stitch_maxs")
			{
				double x = 0, y = 0, z = 0;
				if (std::sscanf(dfw::FormatEntityPropValue(prop).c_str(), "%lf %lf %lf", &x, &y, &z) == 3)
				{
					sb.maxs[0] = static_cast<float>(x);
					sb.maxs[1] = static_cast<float>(y);
					sb.maxs[2] = static_cast<float>(z);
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

	return true;
}

void WorldCollision::Clear()
{
	impl_->clip.Clear();
	impl_->ef2EntityString.clear();
	impl_->lights.clear();
	impl_->skyBoxes.clear();
	impl_->sectionBoxes.clear();
	impl_->navQuery.reset();
	impl_->navMesh.reset();
	impl_->hasNav = false;
}

bool WorldCollision::SubModelBounds(int subModelIdx, float outMins[3], float outMaxs[3]) const
{
	return impl_->clip.SubModelBounds(subModelIdx, outMins, outMaxs);
}

int WorldCollision::SubModelContents(int subModelIdx) const
{
	const uint32_t df3 = static_cast<uint32_t>(impl_->clip.SubModelContents(subModelIdx));
	return static_cast<int>(TranslateDf3ContentsToEf2(df3));
}

int WorldCollision::PointContents(const float p[3], int subModelIdx, const float* origin, const float* angles) const
{
	const uint32_t df3 = static_cast<uint32_t>(impl_->clip.PointContents(p, subModelIdx, origin, angles));
	return static_cast<int>(TranslateDf3ContentsToEf2(df3));
}

int WorldCollision::PointBrushNum(const float p[3]) const
{
	return impl_->clip.PointBrushNum(p);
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
	const uint32_t df3Mask = TranslateEf2ContentsToDf3(static_cast<uint32_t>(contentMask));
	if (df3Mask == 0u || !impl_->clip.IsLoaded())
		return;

	const float prevFrac = ioHit.fraction;
	const int entNum = (subModelIdx == 0) ? kEntityNumWorld : ioHit.entityNum;

	df3::cm::TraceResult res;
	res.fraction = prevFrac;
	const bool hit = impl_->clip.TraceSubModel(start, mins, maxs, end, subModelIdx,
											   static_cast<int>(df3Mask), origin, angles, res);
	if (res.startsolid)
		ioHit.startsolid = true;
	if (!hit)
		return;

	if (res.allsolid)
	{
		ioHit.startsolid = true;
		ioHit.allsolid = true;
		ioHit.fraction = 0.0f;
		ioHit.contents = static_cast<int>(TranslateDf3ContentsToEf2(static_cast<uint32_t>(res.contents)));
		ioHit.entityNum = entNum;
		return;
	}

	ioHit.fraction = res.fraction;
	ioHit.planeNormal[0] = res.planeNormal[0];
	ioHit.planeNormal[1] = res.planeNormal[1];
	ioHit.planeNormal[2] = res.planeNormal[2];
	ioHit.planeDist = res.planeDist;
	ioHit.planeType = res.planeType;
	ioHit.planeSignbits = res.planeSignbits;
	ioHit.surfaceFlags = static_cast<int>(TranslateDf3SurfaceFlagsToEf2(res.surfaceFlags));
	ioHit.contents = static_cast<int>(TranslateDf3ContentsToEf2(static_cast<uint32_t>(res.contents)));
	ioHit.entityNum = entNum;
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
	df3::cm::TraceResult res;
	res.fraction = ioHit.fraction;
	const bool hit = df3::cm::TraceBox(start, mins, maxs, end, boxMins, boxMaxs, boxOrigin, boxAngles, boxContents, res);
	if (res.startsolid)
		ioHit.startsolid = true;
	if (!hit)
		return;

	if (res.allsolid)
	{
		ioHit.startsolid = true;
		ioHit.allsolid = true;
		ioHit.fraction = 0.0f;
		ioHit.contents = boxContents;
		ioHit.entityNum = entityNum;
		return;
	}

	ioHit.fraction = res.fraction;
	ioHit.planeNormal[0] = res.planeNormal[0];
	ioHit.planeNormal[1] = res.planeNormal[1];
	ioHit.planeNormal[2] = res.planeNormal[2];
	ioHit.planeDist = res.planeDist;
	ioHit.planeType = res.planeType;
	ioHit.planeSignbits = res.planeSignbits;
	ioHit.surfaceFlags = 0;
	ioHit.contents = boxContents;
	ioHit.entityNum = entityNum;
}

void WorldCollision::PointAreaCluster(const float p[3], int& outArea, int& outCluster) const
{
	impl_->clip.PointAreaCluster(p, outArea, outCluster);
}

void WorldCollision::BoxAreas(const float mins[3], const float maxs[3], int& outArea1, int& outArea2) const
{
	impl_->clip.BoxAreas(mins, maxs, outArea1, outArea2);
}

bool WorldCollision::InPVS(const float p1[3], const float p2[3], bool ignorePortals) const
{
	return impl_->clip.InPVS(p1, p2, ignorePortals);
}

bool WorldCollision::BoxInPVS(const float viewOrg[3], const float mins[3], const float maxs[3]) const
{
	return impl_->clip.BoxInPVS(viewOrg, mins, maxs);
}

bool WorldCollision::HasVisibleSky(const float viewOrg[3]) const
{
	if (!impl_->clip.IsLoaded() || impl_->skyBoxes.empty())
		return false;
	const auto& geom = impl_->clip.Geometry();
	if (!geom || !geom->sourceWorld)
		return false;
	const auto& areas = geom->sourceWorld->areas;
	const auto& vis = geom->sourceWorld->vis;
	if (areas.cells.empty() || vis.bits.empty() || vis.rowBytes == 0 || vis.numClusters == 0)
		return true;
	int viewArea = 0, viewCluster = -1;
	PointAreaCluster(viewOrg, viewArea, viewCluster);
	if (viewCluster < 0 || static_cast<uint32_t>(viewCluster) >= vis.numClusters)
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
	if (!impl_->clip.IsLoaded() || impl_->sectionBoxes.empty())
		return -1;
	for (const auto& sb : impl_->sectionBoxes)
	{
		if (PointInAabb(p, sb.mins, sb.maxs))
			return sb.partIndex;
	}
	return -1;
}

bool WorldCollision::AreasConnected(int area1, int area2) const
{
	return impl_->clip.AreasConnected(area1, area2);
}

void WorldCollision::WriteAreaMask(const float viewOrg[3], uint8_t outMask[32]) const
{
	impl_->clip.WriteAreaMask(viewOrg, outMask);
}

void WorldCollision::AdjustAreaPortalState(int area1, int area2, bool open)
{
	impl_->clip.AdjustAreaPortalState(area1, area2, open);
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
		outPts.reserve(static_cast<size_t>(nstraight));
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
					hz.origin[0] + perpX * offset * static_cast<float>(side),
					hz.origin[1] + perpY * offset * static_cast<float>(side),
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
