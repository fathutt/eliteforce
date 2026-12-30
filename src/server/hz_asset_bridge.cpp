/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "src/server/hz_asset_bridge.h"

#include "src/asset/dfls.h"
#include "src/asset/dfmap.h"
#include "src/asset/dfo_anim.h"
#include "src/asset/dfo_model_def.h"
#include "src/core/dfscript.h"
#include "src/physics/debris_pool.h"
#include "src/physics/ragdoll_system.h"
#include "src/physics/sv_physics_bridge.h"
#include "src/server/hz_anim_core.h"
#include "src/server/hz_anim_runtime.h"
#include "src/server/hz_diag.h"
#include "src/server/hz_server.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace hz_sv
{
namespace
{

void ConvertDfNode(const dfscript::Node& src, DataNode& dst)
{
	dst.name = src.name;
	dst.isBlock = src.bBlock;
	dst.items.clear();
	dst.items.reserve(src.items.size());
	for (const dfscript::Item& it : src.items)
	{
		DataItem di;
		di.isVector = it.bVector;
		di.text = it.text;
		di.vec = it.vec;
		dst.items.push_back(std::move(di));
	}
	dst.kids.clear();
	dst.kids.resize(src.kids.size());
	for (size_t i = 0; i < src.kids.size(); ++i)
	{
		ConvertDfNode(src.kids[i], dst.kids[i]);
	}
}

std::string LowerAscii(std::string_view s)
{
	std::string out(s);
	for (char& c : out)
	{
		c = (c == '\\') ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	return out;
}

std::string ResolveLipsyncPath(const char* soundPath)
{
	if (!soundPath || !*soundPath)
	{
		return {};
	}
	std::string low = LowerAscii(soundPath);
	const size_t pos = low.find("dialog/");
	if (pos != std::string::npos)
	{
		std::string rel = low.substr(pos);
		const size_t dot = rel.find_last_of('.');
		if (dot != std::string::npos)
		{
			rel.resize(dot);
		}
		return "lipsync/" + rel + ".dfls";
	}
	return df3::dfls::SoundPathToLipsyncPath(low.c_str());
}

struct ActiveLipsync
{
	df3::dfls::Track track;
	int64_t startTimeUs = 0;
	float fallbackDurationSec = 0.0f;
};

std::unordered_map<int, ActiveLipsync> g_activeLipsync;

df3::physics::RagdollSystem g_ragdollSys;
df3::physics::DebrisPool g_debrisPool;
constexpr uint32_t kMinUnifiedDebrisPieces = 320;
constexpr uint32_t kMinUnifiedDebrisParticles = 1280;
uint32_t g_maxRagdolls = 32;
uint32_t g_maxDebrisPieces = kMinUnifiedDebrisPieces;
uint32_t g_maxDebrisParticles = kMinUnifiedDebrisParticles;
bool g_debrisInVacuum = false;

constexpr int kRfxModeBillboard = 0;
constexpr int kRfxModeOrientedQuad = 1;
constexpr int kRfxModeVelocityStreak = 3;
constexpr float kDebrisModeSparkStreak = static_cast<float>(kRfxModeVelocityStreak | (4 << 3));
constexpr float kDebrisModeSmokePuff = static_cast<float>(kRfxModeBillboard | (4 << 3));
constexpr float kDebrisModeEmberMote = static_cast<float>(kRfxModeBillboard | (8 << 3));

bool EnsureRagdollReady()
{
	if (!g_ragdollSys.IsInitialized())
	{
		df3::physics::PhysicsWorld* world = DF3_Physics_EnsureReady();
		if (!world || !g_ragdollSys.InitShared(*world, g_maxRagdolls))
		{
			return false;
		}
	}
	return true;
}

bool EnsureDebrisReady()
{
	if (!g_debrisPool.IsInitialized())
	{
		df3::physics::PhysicsWorld* world = DF3_Physics_EnsureReady();
		if (!world || !g_debrisPool.InitShared(*world, g_maxDebrisPieces, g_maxDebrisParticles))
		{
			return false;
		}
	}
	return true;
}

} // namespace

const DataNode* DataNode::Kid(std::string_view key) const
{
	for (const DataNode& k : kids)
	{
		if (k.name == key)
		{
			return &k;
		}
	}
	return nullptr;
}

ScriptHeaderInfo ParseScriptHeader(const char* data, size_t len, const char* filename)
{
	ScriptHeaderInfo info;
	if (!data || len < 8 || std::strncmp(data, "@version", 8) != 0)
	{
		return info;
	}
	info.hasHeader = true;
	dfscript::File hdr;
	std::string err;
	if (!dfscript::Parse(data, len, filename ? filename : "<script>", hdr, err))
	{
		info.ok = false;
		info.error = std::move(err);
		return info;
	}
	info.isScript = (hdr.kind == dfscript::Kind::Script);
	info.bodyOffset = hdr.bodyOffset;
	info.bodyLine = hdr.bodyLine > 0 ? hdr.bodyLine : 1;
	return info;
}

bool ParseDataTree(const char* data, size_t len, const char* filename, DataTree& out)
{
	out = DataTree{};
	if (!data || len == 0)
	{
		return false;
	}
	dfscript::File doc;
	std::string err;
	if (!dfscript::Parse(data, len, filename ? filename : "<data>", doc, err))
	{
		out.error = std::move(err);
		return false;
	}
	out.ok = true;
	out.isData = (doc.kind == dfscript::Kind::Data);
	if (!out.isData)
	{
		return false;
	}
	out.sections.resize(doc.sections.size());
	for (size_t i = 0; i < doc.sections.size(); ++i)
	{
		ConvertDfNode(doc.sections[i], out.sections[i]);
	}
	return true;
}

int FloorplanView::FloorForZ(float z) const
{
	if (floors.empty())
	{
		return 0;
	}
	int best = 0;
	float bestDist = 1e30f;
	for (size_t i = 0; i < floors.size(); ++i)
	{
		const FloorplanFloor& f = floors[i];
		float d = 0.0f;
		if (z < f.minZ)
		{
			d = f.minZ - z;
		}
		else if (z > f.maxZ)
		{
			d = z - f.maxZ;
		}
		else
		{
			d = std::fabs(z - f.meanZ) * 0.01f;
		}
		if (d < bestDist)
		{
			bestDist = d;
			best = static_cast<int>(i);
		}
	}
	return best;
}

bool LoadFloorplanView(HazardServer& sv, const std::string& mapName, FloorplanView& out)
{
	out = FloorplanView{};
	if (!sv.IsMapLoaded() || mapName.empty())
	{
		return false;
	}
	std::vector<uint8_t> bytes;
	const std::string vfsPath = "level/" + LowerAscii(mapName) + ".dfmap";
	if (!sv.ReadVfsFile(vfsPath, bytes) || bytes.empty())
	{
		return false;
	}
	dfmap::Floorplan fp;
	std::string err;
	if (!dfmap::Read(bytes.data(), bytes.size(), fp, err) || fp.verts.empty())
	{
		return false;
	}
	out.floors.reserve(fp.floors.size());
	for (const auto& f : fp.floors)
	{
		out.floors.push_back({ f.minZ, f.maxZ, f.meanZ });
	}
	out.verts.reserve(fp.verts.size());
	for (const auto& v : fp.verts)
	{
		out.verts.push_back({ v.x, v.y });
	}
	out.edges.reserve(fp.edges.size());
	for (const auto& e : fp.edges)
	{
		out.edges.push_back({ e.floorIdx, e.v0, e.v1 });
	}
	out.markers.reserve(fp.markers.size());
	for (const auto& m : fp.markers)
	{
		out.markers.push_back({ m.floorIdx, m.x, m.y, m.kind == dfmap::MarkerKind::Exit });
	}
	return true;
}

void Lipsync_Start(HazardServer& sv, int entityNum, const char* soundPath, int64_t nowUs)
{
	if (entityNum < 0 || !soundPath || !*soundPath)
	{
		return;
	}
	const std::string lsPath = ResolveLipsyncPath(soundPath);
	if (!lsPath.empty())
	{
		std::vector<uint8_t> bytes;
		if (sv.ReadVfsFile(lsPath, bytes) && !bytes.empty())
		{
			df3::dfls::Track trk;
			std::string err;
			if (df3::dfls::Decode(bytes.data(), bytes.size(), trk, err) && !trk.cues.empty())
			{
				if (hz_diag::Enabled())
				{
					hz_diag::Get().lipsyncDfls++;
				}
				g_activeLipsync[entityNum] = ActiveLipsync{ std::move(trk), nowUs, 0.0f };
				return;
			}
		}
	}
	if (hz_diag::Enabled())
	{
		hz_diag::Get().lipsyncProcedural++;
	}
	const float dur = std::clamp(sv.MeasureSoundLength(soundPath), 0.4f, 15.0f);
	g_activeLipsync[entityNum] = ActiveLipsync{ df3::dfls::Track{}, nowUs, dur };
}

void Lipsync_Stop(int entityNum)
{
	if (entityNum >= 0)
	{
		g_activeLipsync.erase(entityNum);
	}
}

bool Lipsync_Sample(int entityNum, int64_t nowUs, LipsyncSample& outSample)
{
	outSample = LipsyncSample{};
	auto it = g_activeLipsync.find(entityNum);
	if (it == g_activeLipsync.end())
	{
		return false;
	}
	const float elapsedSec = static_cast<float>(nowUs - it->second.startTimeUs) * 1e-6f;
	const bool hasTrack = !it->second.track.cues.empty();
	const float durSec = hasTrack ? (static_cast<float>(it->second.track.durationMs) * 0.001f)
								  : it->second.fallbackDurationSec;
	if (elapsedSec < 0.0f || (durSec > 0.0f && elapsedSec > durSec + 0.1f))
	{
		g_activeLipsync.erase(it);
		return false;
	}
	const df3::dfls::Sample s = hasTrack
		? df3::dfls::SampleViseme(it->second.track, elapsedSec)
		: df3::dfls::FallbackFromRung(2 + (static_cast<int>(elapsedSec * 9.0f) % 3), entityNum,
									  static_cast<int>(elapsedSec * 1000.0f));
	if (s.viseme == df3::dfls::Viseme::X && s.openness <= 0.01f)
	{
		return false;
	}
	outSample.viseme = static_cast<int>(s.viseme);
	outSample.prevViseme = static_cast<int>(s.prevViseme);
	outSample.weight = std::clamp(s.weight, 0.0f, 1.0f);
	outSample.openness = std::clamp(s.openness, 0.0f, 1.0f);
	return true;
}

void Lipsync_Clear()
{
	g_activeLipsync.clear();
}

const char* ModelName(const HazardServer& sv, int modelIndex)
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	return md ? md->name.c_str() : "";
}

float ModelScale(const HazardServer& sv, int modelIndex)
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	return md ? md->scale : 1.0f;
}

bool ModelStaticBounds(const HazardServer& sv, int modelIndex, float outMins[3], float outMaxs[3])
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	if (!md)
	{
		return false;
	}
	std::memcpy(outMins, md->boundsMin, sizeof(float) * 3);
	std::memcpy(outMaxs, md->boundsMax, sizeof(float) * 3);
	return true;
}

bool ModelBoundsForScale(const HazardServer& sv, int modelIndex, float scale, float outMins[3], float outMaxs[3])
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	if (!md)
	{
		return false;
	}
	md->CalculateBounds(scale, outMins, outMaxs);
	return true;
}

int ModelBoneCount(const HazardServer& sv, int modelIndex)
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	return md ? static_cast<int>(md->skeleton.BoneCount()) : 0;
}

int ModelNumAnims(const HazardServer& sv, int modelIndex)
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	return md ? md->NumAnims() : 0;
}

int ModelAnimNumFrames(const HazardServer& sv, int modelIndex, int animIdx)
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	return md ? md->AnimNumFrames(animIdx) : 0;
}

float ModelFrameTime(const HazardServer& sv, int modelIndex, int animIdx, int frame)
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	return md ? md->FrameTime(animIdx, frame) : 0.05f;
}

const char* ModelAnimName(const HazardServer& sv, int modelIndex, int animIdx)
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	return md ? md->AnimNameForNum(animIdx) : nullptr;
}

const char* ModelAnimAlias(const HazardServer& sv, int modelIndex, int animIdx)
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	if (!md || animIdx < 0 || animIdx >= static_cast<int>(md->anims.size()))
	{
		return "";
	}
	return md->anims[static_cast<size_t>(animIdx)].alias.c_str();
}

int ModelMorphCount(const HazardServer& sv, int modelIndex)
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	return md ? md->NumMorphs() : 0;
}

uint64_t ModelNoCustomShaderMask(const HazardServer& sv, int modelIndex)
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	if (!md)
	{
		return 0;
	}
	uint64_t mask = 0;
	const int nSurf = std::min(static_cast<int>(md->surfaces.size()), 64);
	for (int s = 0; s < nSurf; ++s)
	{
		if (md->surfaces[static_cast<size_t>(s)].flags & dfo_model::kSurfNoCustomShader)
		{
			mask |= (1ULL << s);
		}
	}
	return mask;
}

const char* ResolveModelSoundAlias(const HazardServer& sv, int modelIndex, const char* alias)
{
	if (!alias || !*alias)
	{
		return nullptr;
	}
	if (const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex))
	{
		if (const char* hit = md->aliases.FindRandom(alias))
		{
			return hit;
		}
	}
	return sv.Models().GlobalAliases().FindRandom(alias);
}

const char* ResolveGlobalSoundAlias(const HazardServer& sv, const char* alias)
{
	if (!alias || !*alias)
	{
		return nullptr;
	}
	return sv.Models().GlobalAliases().FindRandom(alias);
}

bool EvaluateModelTagAny(const HazardServer& sv,
						 int modelIndex,
						 int anim,
						 int frame,
						 const char* const* tagNames,
						 int numTagNames,
						 float outOrigin[3],
						 float outAxis[3][3])
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	if (!md || !tagNames || numTagNames <= 0)
	{
		return false;
	}
	int tagIdx = -1;
	for (int i = 0; i < numTagNames; ++i)
	{
		if (tagNames[i])
		{
			tagIdx = md->TagNumForName(tagNames[i]);
			if (tagIdx >= 0)
			{
				break;
			}
		}
	}
	if (tagIdx < 0)
	{
		return false;
	}
	const auto tagOr = md->EvaluateTagOrientation(
		anim & 0x1FF, frame, tagIdx, 1.0f, nullptr, 0, -1, 0, 0.0f, true, false, 0, 0);
	std::memcpy(outOrigin, tagOr.origin, sizeof(float) * 3);
	for (int r = 0; r < 3; ++r)
	{
		for (int c = 0; c < 3; ++c)
		{
			outAxis[r][c] = tagOr.axis[r][c];
		}
	}
	return true;
}

bool EvaluateModelTagByIndex(const HazardServer& sv,
							 int modelIndex,
							 int anim,
							 int frame,
							 int tagIdx,
							 float scale,
							 const BoneOverrideDesc* overrides,
							 int numOverrides,
							 bool useTorso,
							 int torsoAnim,
							 int torsoFrame,
							 const float* worldBones,
							 int numWorldBones,
							 float outOrigin[3],
							 float outAxis[3][3])
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	if (!md || tagIdx < 0)
	{
		return false;
	}

	dfo_model::TagOrientation tagOr;
	const size_t skelCount = md->skeleton.BoneCount();
	if (worldBones && numWorldBones > 0 && static_cast<size_t>(numWorldBones) >= skelCount && skelCount > 0)
	{
		std::vector<dfo_anim::Mat3x4> mats(static_cast<size_t>(numWorldBones));
		for (int i = 0; i < numWorldBones; ++i)
		{
			std::memcpy(mats[static_cast<size_t>(i)].m, worldBones + i * 12, sizeof(float) * 12);
		}
		tagOr = md->EvaluateTagFromWorld(tagIdx, scale, mats);
	}
	else
	{
		std::vector<dfo_model::BoneOverride> ov;
		if (overrides && numOverrides > 0)
		{
			ov.resize(static_cast<size_t>(numOverrides));
			for (int i = 0; i < numOverrides; ++i)
			{
				ov[static_cast<size_t>(i)].boneIndex = overrides[i].boneIndex;
				std::memcpy(ov[static_cast<size_t>(i)].quat, overrides[i].quat, sizeof(float) * 4);
				std::memcpy(ov[static_cast<size_t>(i)].anglesDeg, overrides[i].anglesDeg, sizeof(float) * 3);
				ov[static_cast<size_t>(i)].hasAngles = overrides[i].hasAngles;
			}
		}
		tagOr = md->EvaluateTagOrientation(
			anim & 0x1FF, frame, tagIdx, scale,
			ov.empty() ? nullptr : ov.data(), static_cast<int>(ov.size()),
			-1, 0, 0.0f, true, useTorso, torsoAnim & 0x1FF, torsoFrame);
	}

	std::memcpy(outOrigin, tagOr.origin, sizeof(float) * 3);
	for (int r = 0; r < 3; ++r)
	{
		for (int c = 0; c < 3; ++c)
		{
			outAxis[r][c] = tagOr.axis[r][c];
		}
	}
	return true;
}

bool EvaluateModelTagByName(const HazardServer& sv,
							int modelIndex,
							int anim,
							int frame,
							const char* tagName,
							float scale,
							bool useTorso,
							int torsoAnim,
							int torsoFrame,
							float outOrigin[3],
							float outAxis[3][3])
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	if (!md || !tagName || !*tagName)
	{
		return false;
	}
	const int tagIdx = md->TagNumForName(tagName);
	if (tagIdx < 0)
	{
		hz_diag::RecordTagMiss(md->name, tagName);
		return false;
	}
	const auto tagOr = md->EvaluateTagOrientation(
		anim & 0x1FF, frame & 0x1FFF, tagIdx, scale, nullptr, 0,
		-1, 0, 0.0f, true, useTorso, torsoAnim & 0x1FF, torsoFrame & 0x1FFF);
	std::memcpy(outOrigin, tagOr.origin, sizeof(float) * 3);
	for (int r = 0; r < 3; ++r)
	{
		for (int c = 0; c < 3; ++c)
		{
			outAxis[r][c] = tagOr.axis[r][c];
		}
	}
	return true;
}

void RagdollHost_Init(const char* mapName, uint32_t maxRagdolls, uint32_t maxDebrisPieces, uint32_t maxDebrisParticles)
{
	g_maxRagdolls = maxRagdolls;
	// Keep at least 320 pieces so explosions and panel/console cascades share one pool (ARCH-04).
	g_maxDebrisPieces = std::max(maxDebrisPieces, kMinUnifiedDebrisPieces);
	g_maxDebrisParticles = std::max(maxDebrisParticles, kMinUnifiedDebrisParticles);
	g_debrisInVacuum = false;
	g_ragdollSys.Shutdown();
	g_debrisPool.Shutdown();

	if (mapName && *mapName)
	{
		DF3_Physics_SetMap(mapName, false);
	}

	EnsureRagdollReady();
	EnsureDebrisReady();
}

void RagdollHost_Shutdown()
{
	g_debrisInVacuum = false;
	g_ragdollSys.Shutdown();
	g_debrisPool.Shutdown();
}

void Physics_StepWorld(float dtSec, bool ragdollEnabled, bool debrisEnabled)
{
	if (ragdollEnabled)
	{
		EnsureRagdollReady();
	}
	if (debrisEnabled)
	{
		EnsureDebrisReady();
	}

	if (!ragdollEnabled && g_ragdollSys.IsInitialized() && g_ragdollSys.ActiveCount() > 0)
	{
		g_ragdollSys.ClearRagdolls();
	}
	if (!debrisEnabled && g_debrisPool.IsInitialized() &&
		(g_debrisPool.ActivePieceCount() > 0 || g_debrisPool.ActiveParticleCount() > 0))
	{
		g_debrisPool.ClearDynamic();
	}
	if (dtSec <= 0.0f)
	{
		return;
	}

	const bool stepDebris = debrisEnabled && g_debrisPool.IsInitialized() &&
		(g_debrisPool.ActivePieceCount() > 0 || g_debrisPool.ActiveParticleCount() > 0);
	const bool stepRagdoll = ragdollEnabled && g_ragdollSys.IsInitialized() && g_ragdollSys.ActiveCount() > 0;
	df3::physics::PhysicsWorld* world = DF3_Physics_EnsureReady();
	const bool hasDynamicBodies = world && world->GetStats().dynamicBodies > 0;
	if (!stepDebris && !stepRagdoll && !hasDynamicBodies)
	{
		return;
	}

	if (stepDebris)
	{
		g_debrisPool.PreStep(dtSec);
	}
	const float physDt = std::clamp(dtSec, 0.0f, 0.05f);
	DF3_Physics_Step(physDt);
	if (stepDebris)
	{
		g_debrisPool.PostStep(dtSec, physDt, nullptr);
	}
}

void RagdollHost_Step(float dtSec, bool ragdollEnabled, bool debrisEnabled)
{
	Physics_StepWorld(dtSec, ragdollEnabled, debrisEnabled);
}

bool StepSharedPhysics(float dtSec)
{
	if (dtSec <= 0.0f || !DF3_Physics_EnsureReady())
	{
		return false;
	}
	const float physDt = std::clamp(dtSec, 0.0f, 0.05f);
	DF3_Physics_Step(physDt);
	return true;
}

void RagdollHost_ClearRagdolls()
{
	if (g_ragdollSys.IsInitialized())
	{
		g_ragdollSys.ClearRagdolls();
	}
}

void RagdollHost_DestroyRagdoll(int entityNum)
{
	if (g_ragdollSys.IsInitialized())
	{
		g_ragdollSys.DestroyRagdoll(entityNum);
	}
}

bool RagdollHost_SpawnOrFallback(const HazardServer& sv, const RagdollSpawnRequest& req)
{
	if (!EnsureRagdollReady())
	{
		return false;
	}
	const dfo_model::ModelDef* md = sv.Models().GetModel(req.modelIndex);
	if (!md)
	{
		return false;
	}

	df3::physics::RagdollSpawnDesc desc;
	desc.entityNum = req.entityNum;
	std::memcpy(desc.entityOrigin, req.entityOrigin, sizeof(desc.entityOrigin));
	std::memcpy(desc.entityAxis, req.entityAxis, sizeof(desc.entityAxis));
	std::memcpy(desc.entityScale, req.entityScale, sizeof(desc.entityScale));
	std::memcpy(desc.initialVelocity, req.initialVelocity, sizeof(desc.initialVelocity));
	std::memcpy(desc.deathImpulse, req.deathImpulse, sizeof(desc.deathImpulse));

	bool spawned = false;
	const size_t boneCount = md->skeleton.BoneCount();
	if (!md->skeleton.nodes.empty() && req.animWorldBones && req.numWorldBones > 0 &&
		static_cast<size_t>(req.numWorldBones) >= boneCount)
	{
		std::vector<dfo_anim::Mat3x4> mats(static_cast<size_t>(req.numWorldBones));
		for (int i = 0; i < req.numWorldBones; ++i)
		{
			std::memcpy(mats[static_cast<size_t>(i)].m, req.animWorldBones + i * 12, sizeof(float) * 12);
		}
		spawned = g_ragdollSys.SpawnRagdoll(desc, md->skeleton, mats);
	}

	if (!spawned && boneCount >= 8 && req.fallbackHeight >= 36.0f)
	{
		spawned = g_ragdollSys.SpawnRigidCapsuleFallback(desc, req.fallbackHeight, req.fallbackRadius);
	}
	return spawned;
}

bool RagdollHost_HasRagdoll(int entityNum)
{
	return g_ragdollSys.IsInitialized() && g_ragdollSys.HasRagdoll(entityNum);
}

bool RagdollHost_HasFallbackBody(int entityNum)
{
	return g_ragdollSys.IsInitialized() && g_ragdollSys.HasFallbackBody(entityNum);
}

bool RagdollHost_ReadFallbackTransform(int entityNum, float outOrigin[3], float outAxis[9])
{
	return g_ragdollSys.IsInitialized() && g_ragdollSys.ReadFallbackTransform(entityNum, outOrigin, outAxis);
}

bool RagdollHost_ReadSkinMatrices(const HazardServer& sv,
								  int entityNum,
								  int modelIndex,
								  const float entityOrigin[3],
								  const float entityAxis[9],
								  float entityScale,
								  std::vector<float>& outSkinMatrices,
								  int& outNumBones)
{
	outSkinMatrices.clear();
	outNumBones = 0;
	if (!g_ragdollSys.IsInitialized())
	{
		return false;
	}
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	if (!md || md->skeleton.nodes.empty())
	{
		return false;
	}
	const float entS = (entityScale > 0.05f && entityScale < 20.0f) ? entityScale : 1.0f;
	const float scaleVec[3] = { entS, entS, entS };
	std::vector<dfo_anim::Mat3x4> ragdollWorld;
	if (!g_ragdollSys.ReadModelBoneMatrices(entityNum, entityOrigin, entityAxis, md->skeleton, ragdollWorld, scaleVec))
	{
		return false;
	}
	std::vector<dfo_anim::Mat3x4> skinMats;
	dfo_anim::ComputeSkinMatrices(md->skeleton, ragdollWorld, skinMats);
	if (skinMats.empty())
	{
		return false;
	}
	outNumBones = static_cast<int>(skinMats.size());
	outSkinMatrices.resize(skinMats.size() * 12u);
	for (size_t b = 0; b < skinMats.size(); ++b)
	{
		std::memcpy(outSkinMatrices.data() + b * 12u, skinMats[b].m, sizeof(float) * 12u);
	}
	return true;
}

void Physics_SpawnPanelCascadeDebris(const float origin[3], const float normal[3], float radius, bool inVacuum)
{
	if (!origin || !EnsureDebrisReady())
	{
		return;
	}
	const float defaultNormal[3] = { 0.0f, 0.0f, 1.0f };
	const float* nrm = (normal && std::isfinite(normal[0]) && std::isfinite(normal[1]) && std::isfinite(normal[2]))
		? normal : defaultNormal;
	const float clampedRadius = std::clamp(radius, 12.0f, 160.0f);
	const int count = std::clamp(static_cast<int>(clampedRadius * 0.25f), 6, 16);
	const float speed = std::clamp(160.0f + clampedRadius * 1.5f, 180.0f, 320.0f);
	const float scale = std::clamp(clampedRadius / 32.0f, 0.7f, 1.6f);

	const float prevScale = g_debrisPool.GravityScale();
	if (inVacuum && prevScale > 0.01f)
	{
		g_debrisPool.SetGravityScale(0.0f);
	}
	g_debrisPool.SpawnBreakableChunks(origin, nrm, df3::physics::DebrisKind::Metal, count, speed, scale);
	if (inVacuum && prevScale > 0.01f)
	{
		g_debrisPool.SetGravityScale(prevScale);
	}
}

void DebrisHost_SpawnExplosion(const float origin[3],
							   const float normal[3],
							   float radius,
							   float intensity,
							   bool metal,
							   bool hotEmbers,
							   int pieceCount)
{
	if (!EnsureDebrisReady())
	{
		return;
	}
	g_debrisPool.SpawnExplosionBurst(
		origin,
		normal,
		radius,
		intensity,
		metal ? df3::physics::DebrisKind::Metal : df3::physics::DebrisKind::Rock,
		hotEmbers,
		pieceCount,
		0);
}

void DebrisHost_SpawnBreakableChunks(const float origin[3], const float dir[3], int count, bool inVacuum)
{
	if (!origin || !EnsureDebrisReady())
	{
		return;
	}
	const float defaultDir[3] = { 0.0f, 0.0f, 1.0f };
	const float* d = dir ? dir : defaultDir;
	const float prevScale = g_debrisPool.GravityScale();
	if (inVacuum && prevScale > 0.01f)
	{
		g_debrisPool.SetGravityScale(0.0f);
	}
	g_debrisPool.SpawnBreakableChunks(origin, d, df3::physics::DebrisKind::Metal, count, 240.0f, 1.0f);
	if (inVacuum && prevScale > 0.01f)
	{
		g_debrisPool.SetGravityScale(prevScale);
	}
}

void DebrisHost_SpawnGlassShatter(const float origin[3], const float normal[3], float radius)
{
	if (!origin || !EnsureDebrisReady())
	{
		return;
	}
	const float defaultNormal[3] = { 0.0f, 0.0f, 1.0f };
	g_debrisPool.SpawnGlassShatter(origin, normal ? normal : defaultNormal, radius);
}

void DebrisHost_SpawnHullSectionPiece(const float origin[3], const float velocity[3], float scale)
{
	if (!origin || !velocity || !EnsureDebrisReady())
	{
		return;
	}
	g_debrisPool.SpawnHullSectionPiece(origin, velocity, scale);
}

void DebrisHost_SetZeroG(bool inZeroG)
{
	g_debrisInVacuum = inZeroG;
	if (g_debrisPool.IsInitialized())
	{
		g_debrisPool.SetGravityScale(inZeroG ? 0.0f : 1.0f);
	}
	DF3_Physics_SetZeroGravity(inZeroG);
}

void DebrisHost_CollectRenderQuads(const float viewOrg[3],
								   std::vector<DebrisRenderQuad>& outAlpha,
								   std::vector<DebrisRenderQuad>& outAdditive)
{
	outAlpha.clear();
	outAdditive.clear();
	if (!viewOrg || !g_debrisPool.IsInitialized())
	{
		return;
	}
	if (g_debrisPool.ActivePieceCount() == 0 && g_debrisPool.ActiveParticleCount() == 0)
	{
		return;
	}

	constexpr float kMaxDrawDistSq = 3500.0f * 3500.0f;

	for (const df3::physics::DebrisPiece& p : g_debrisPool.Pieces())
	{
		if (!p.active || !p.bodySpawned || p.alpha <= 0.02f || p.scaleFade <= 0.05f)
		{
			continue;
		}
		const float dx = p.position[0] - viewOrg[0];
		const float dy = p.position[1] - viewOrg[1];
		const float dz = p.position[2] - viewOrg[2];
		if (dx * dx + dy * dy + dz * dz > kMaxDrawDistSq)
		{
			continue;
		}

		const float qx = p.rotationXYZW[0];
		const float qy = p.rotationXYZW[1];
		const float qz = p.rotationXYZW[2];
		const float qw = p.rotationXYZW[3];
		const float nzX = 2.0f * (qx * qz + qw * qy);
		const float nzY = 2.0f * (qy * qz - qw * qx);
		const float nzZ = 1.0f - 2.0f * (qx * qx + qy * qy);
		const float rxX = 1.0f - 2.0f * (qy * qy + qz * qz);
		const float rxY = 2.0f * (qx * qy + qw * qz);
		const float rollRad = std::atan2(rxY, rxX);

		const float rad = std::max(1.2f, std::max(p.scale[0], p.scale[1]) * p.scaleFade);
		const bool isGlass = (p.kind == df3::physics::DebrisKind::GlassShard);
		const bool isMetal = (p.kind == df3::physics::DebrisKind::Metal);
		const float baseR = isGlass ? 0.72f : (isMetal ? 0.34f : 0.30f);
		const float baseG = isGlass ? 0.90f : (isMetal ? 0.37f : 0.27f);
		const float baseB = isGlass ? 1.00f : (isMetal ? 0.42f : 0.24f);

		DebrisRenderQuad chunk{};
		chunk.posRadius[0] = p.position[0];
		chunk.posRadius[1] = p.position[1];
		chunk.posRadius[2] = p.position[2];
		chunk.posRadius[3] = rad;
		chunk.axisOrEnd[0] = nzX;
		chunk.axisOrEnd[1] = nzY;
		chunk.axisOrEnd[2] = nzZ;
		chunk.axisOrEnd[3] = rollRad;
		chunk.color[0] = baseR * p.tintRGBA[0] + p.heat * 1.15f;
		chunk.color[1] = baseG * p.tintRGBA[1] + p.heat * 0.42f;
		chunk.color[2] = baseB * p.tintRGBA[2] + p.heat * 0.08f;
		chunk.color[3] = std::clamp(p.alpha, 0.0f, 1.0f);
		chunk.fxParams[0] = static_cast<float>(kRfxModeOrientedQuad);
		chunk.fxParams[1] = -1.0f;
		chunk.fxParams[2] = 1.0f;
		chunk.fxParams[3] = p.ageSec;
		outAlpha.push_back(chunk);

		if (p.heat > 0.18f)
		{
			DebrisRenderQuad glow{};
			glow.posRadius[0] = p.position[0];
			glow.posRadius[1] = p.position[1];
			glow.posRadius[2] = p.position[2];
			glow.posRadius[3] = rad * (1.45f + p.heat * 0.8f);
			glow.color[0] = 1.45f * p.heat;
			glow.color[1] = 0.58f * p.heat;
			glow.color[2] = 0.14f * p.heat;
			glow.color[3] = std::clamp(p.heat * p.alpha * 0.85f, 0.0f, 1.0f);
			glow.fxParams[0] = kDebrisModeEmberMote;
			glow.fxParams[1] = 10.0f;
			glow.fxParams[2] = 1.0f;
			glow.fxParams[3] = p.ageSec;
			glow.fireParams[2] = 0.85f;
			outAdditive.push_back(glow);
		}
	}

	for (const df3::physics::DebrisParticle& pt : g_debrisPool.Particles())
	{
		if (pt.lifetimeSec <= 1e-4f || pt.ageSec >= pt.lifetimeSec)
		{
			continue;
		}
		if (g_debrisInVacuum && pt.kind == df3::physics::ParticleKind::Smoke)
		{
			continue;
		}
		const float dx = pt.position[0] - viewOrg[0];
		const float dy = pt.position[1] - viewOrg[1];
		const float dz = pt.position[2] - viewOrg[2];
		if (dx * dx + dy * dy + dz * dz > kMaxDrawDistSq)
		{
			continue;
		}

		const float t = std::clamp(pt.ageSec / pt.lifetimeSec, 0.0f, 1.0f);
		const float radius = std::max(0.4f, pt.radius + (pt.endRadius - pt.radius) * t);
		const float fade = std::clamp(pt.color[3] * (1.0f - t), 0.0f, 1.0f);
		if (fade <= 0.01f)
		{
			continue;
		}

		DebrisRenderQuad inst{};
		inst.posRadius[0] = pt.position[0];
		inst.posRadius[1] = pt.position[1];
		inst.posRadius[2] = pt.position[2];
		inst.posRadius[3] = radius;
		inst.fxParams[2] = 1.0f;
		inst.fxParams[3] = pt.ageSec;

		if (pt.kind == df3::physics::ParticleKind::Spark)
		{
			const float vx = pt.velocity[0];
			const float vy = pt.velocity[1];
			const float vz = pt.velocity[2];
			const float spd = std::sqrt(vx * vx + vy * vy + vz * vz);
			const float streakLen = std::clamp(spd * 0.032f, 3.0f, 34.0f);
			const float invSpd = (spd > 1e-3f) ? (streakLen / spd) : 0.0f;
			inst.posRadius[3] = std::max(0.55f, radius * 0.75f);
			inst.axisOrEnd[0] = pt.position[0] - vx * invSpd;
			inst.axisOrEnd[1] = pt.position[1] - vy * invSpd;
			inst.axisOrEnd[2] = pt.position[2] - vz * invSpd;
			inst.axisOrEnd[3] = inst.posRadius[3] * 0.35f;
			inst.color[0] = pt.color[0] * 1.45f;
			inst.color[1] = pt.color[1] * 1.35f;
			inst.color[2] = pt.color[2] * 1.25f;
			inst.color[3] = fade;
			inst.fxParams[0] = kDebrisModeSparkStreak;
			inst.fxParams[1] = 8.0f;
			outAdditive.push_back(inst);
		}
		else if (pt.kind == df3::physics::ParticleKind::Glint)
		{
			inst.color[0] = pt.color[0] * 1.35f;
			inst.color[1] = pt.color[1] * 1.35f;
			inst.color[2] = pt.color[2] * 1.45f;
			inst.color[3] = fade;
			inst.fxParams[0] = kDebrisModeEmberMote;
			inst.fxParams[1] = 6.0f;
			inst.fireParams[2] = 0.85f;
			outAdditive.push_back(inst);
		}
		else
		{
			inst.axisOrEnd[3] = pt.rotationRad;
			inst.color[0] = pt.color[0];
			inst.color[1] = pt.color[1];
			inst.color[2] = pt.color[2];
			inst.color[3] = fade * 0.65f;
			inst.fxParams[0] = kDebrisModeSmokePuff;
			inst.fxParams[1] = 16.0f;
			inst.fireParams[1] = pt.spinRadPerSec;
			inst.fireParams[2] = 0.85f;
			outAlpha.push_back(inst);
		}
	}
}

static_assert(static_cast<int>(AnimFacialEmotion::Neutral) == static_cast<int>(dfo_anim::FacialEmotion::Neutral));
static_assert(static_cast<int>(AnimFacialEmotion::Angry) == static_cast<int>(dfo_anim::FacialEmotion::Angry));
static_assert(static_cast<int>(AnimFacialEmotion::Focused) == static_cast<int>(dfo_anim::FacialEmotion::Focused));
static_assert(static_cast<int>(AnimFacialEmotion::Surprised) == static_cast<int>(dfo_anim::FacialEmotion::Surprised));
static_assert(static_cast<int>(AnimFacialEmotion::Pain) == static_cast<int>(dfo_anim::FacialEmotion::Pain));

namespace
{

AnimFacialMorphWeights ConvertMorphWeights(const df3::anim::FacialMorphWeights& src)
{
	AnimFacialMorphWeights dst;
	dst.blinkL = src.blinkL;
	dst.blinkR = src.blinkR;
	dst.eyeLookL = src.eyeLookL;
	dst.eyeLookR = src.eyeLookR;
	dst.eyeLookU = src.eyeLookU;
	dst.eyeLookD = src.eyeLookD;
	dst.browUp = src.browUp;
	dst.browDownL = src.browDownL;
	dst.browDownR = src.browDownR;
	dst.smile = src.smile;
	dst.frown = src.frown;
	dst.sneerL = src.sneerL;
	dst.sneerR = src.sneerR;
	dst.angry = src.angry;
	dst.pain = src.pain;
	dst.surprise = src.surprise;
	dst.jawWide = src.jawWide;
	return dst;
}

df3::anim::FacialMorphWeights ToCoreMorphWeights(const AnimFacialMorphWeights& src)
{
	df3::anim::FacialMorphWeights dst;
	dst.blinkL = src.blinkL;
	dst.blinkR = src.blinkR;
	dst.eyeLookL = src.eyeLookL;
	dst.eyeLookR = src.eyeLookR;
	dst.eyeLookU = src.eyeLookU;
	dst.eyeLookD = src.eyeLookD;
	dst.browUp = src.browUp;
	dst.browDownL = src.browDownL;
	dst.browDownR = src.browDownR;
	dst.smile = src.smile;
	dst.frown = src.frown;
	dst.sneerL = src.sneerL;
	dst.sneerR = src.sneerR;
	dst.angry = src.angry;
	dst.pain = src.pain;
	dst.surprise = src.surprise;
	dst.jawWide = src.jawWide;
	return dst;
}

} // namespace

void AnimRuntime_Init()
{
	df3::anim::SharedAnimSystem().Reset();
}

void AnimRuntime_Shutdown()
{
	df3::anim::SharedAnimSystem().Reset();
}

void AnimRuntime_BeginFrame(float dtSec, int64_t timeUs)
{
	df3::anim::SharedAnimSystem().BeginFrame(dtSec, timeUs);
}

void AnimRuntime_TriggerHitFlinch(int stateKey, float intensity, float dirSign)
{
	df3::anim::SharedAnimSystem().TriggerHitFlinch(stateKey, intensity, dirSign);
}

void AnimRuntime_TriggerViewmodelRecoil(float strength, bool altFire)
{
	df3::anim::SharedAnimSystem().TriggerViewmodelRecoil(strength, altFire);
}

bool AnimRuntime_GetFootProbeXY(const HazardServer& sv, int stateKey, int modelIndex, float outModelXY[2][2])
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	if (!md)
	{
		return false;
	}
	return df3::anim::SharedAnimSystem().GetFootProbeXY(stateKey, *md, outModelXY);
}

bool AnimRuntime_EvaluateEntity(const HazardServer& sv, const AnimEvalInput& in, AnimEvalOutput& out)
{
	out = AnimEvalOutput{};
	const dfo_model::ModelDef* md = sv.Models().GetModel(in.modelIndex);
	if (!md)
	{
		return false;
	}

	df3::anim::EntityAnimInput coreIn{};
	coreIn.stateKey = in.stateKey;
	coreIn.modelIndex = in.modelIndex;
	coreIn.isViewmodel = in.isViewmodel;
	coreIn.rawLegsAnim = in.rawLegsAnim;
	coreIn.rawLegsFrame = in.rawLegsFrame;
	coreIn.rawTorsoAnim = in.rawTorsoAnim;
	coreIn.rawTorsoFrame = in.rawTorsoFrame;
	coreIn.playbackRate = in.playbackRate;
	coreIn.entityScale = in.entityScale;
	std::memcpy(coreIn.origin, in.origin, sizeof(coreIn.origin));
	std::memcpy(coreIn.axis, in.axis, sizeof(coreIn.axis));
	coreIn.aimPitchDeg = in.aimPitchDeg;
	coreIn.applyAimPitch = in.applyAimPitch;
	coreIn.hasLookAt = in.hasLookAt;
	std::memcpy(coreIn.lookAtWorld, in.lookAtWorld, sizeof(coreIn.lookAtWorld));
	coreIn.health = in.health;
	coreIn.dead = in.dead;
	coreIn.facialViseme = in.facialViseme;
	coreIn.facialVisemeWeight = in.facialVisemeWeight;
	coreIn.facialEmotion = in.facialEmotion;
	coreIn.facialEmotionWeight = in.facialEmotionWeight;
	coreIn.facialVoiceEnergy = in.facialVoiceEnergy;
	coreIn.facialProfileFlags = in.facialProfileFlags;
	coreIn.actingPose = in.actingPose;
	coreIn.hasHandIk = in.hasHandIk;
	coreIn.handIkSide = in.handIkSide;
	std::memcpy(coreIn.handIkWorldPos, in.handIkWorldPos, sizeof(coreIn.handIkWorldPos));
	std::memcpy(coreIn.handIkWorldNormal, in.handIkWorldNormal, sizeof(coreIn.handIkWorldNormal));
	coreIn.lcarsTapRateHz = in.lcarsTapRateHz;
	coreIn.footIk.enabled = in.footIk.enabled;
	for (int i = 0; i < 2; ++i)
	{
		coreIn.footIk.hasGround[i] = in.footIk.hasGround[i];
		coreIn.footIk.groundOffsetZ[i] = in.footIk.groundOffsetZ[i];
		std::memcpy(coreIn.footIk.groundNormalModel[i], in.footIk.groundNormalModel[i], sizeof(float) * 3);
	}

	std::vector<dfo_model::BoneOverride> ov;
	if (in.overrides && in.numOverrides > 0)
	{
		ov.resize(static_cast<size_t>(in.numOverrides));
		for (int i = 0; i < in.numOverrides; ++i)
		{
			ov[static_cast<size_t>(i)].boneIndex = in.overrides[i].boneIndex;
			std::memcpy(ov[static_cast<size_t>(i)].quat, in.overrides[i].quat, sizeof(float) * 4);
			std::memcpy(ov[static_cast<size_t>(i)].anglesDeg, in.overrides[i].anglesDeg, sizeof(float) * 3);
			ov[static_cast<size_t>(i)].hasAngles = in.overrides[i].hasAngles;
		}
		coreIn.overrides = ov.data();
		coreIn.numOverrides = static_cast<int>(ov.size());
	}

	df3::anim::EntityAnimOutput coreOut;
	if (!df3::anim::SharedAnimSystem().EvaluateEntity(*md, coreIn, coreOut))
	{
		return false;
	}

	out.numBones = static_cast<int>(coreOut.worldBones.size());
	out.worldBones.resize(coreOut.worldBones.size() * 12u);
	for (size_t b = 0; b < coreOut.worldBones.size(); ++b)
	{
		std::memcpy(out.worldBones.data() + b * 12u, coreOut.worldBones[b].m, sizeof(float) * 12u);
	}
	out.skinMatrices.resize(coreOut.skinMatrices.size() * 12u);
	for (size_t b = 0; b < coreOut.skinMatrices.size(); ++b)
	{
		std::memcpy(out.skinMatrices.data() + b * 12u, coreOut.skinMatrices[b].m, sizeof(float) * 12u);
	}
	out.legsTimeSec = coreOut.legsTimeSec;
	out.torsoTimeSec = coreOut.torsoTimeSec;
	out.resolvedLegsFrame = coreOut.resolvedLegsFrame;
	out.resolvedTorsoFrame = coreOut.resolvedTorsoFrame;
	out.blinkWeight = coreOut.blinkWeight;
	out.lcarsTapFired = coreOut.lcarsTapFired;
	out.facialMorphs = ConvertMorphWeights(coreOut.facialMorphs);
	out.firedMarkers.reserve(coreOut.firedMarkers.size());
	for (const auto& mk : coreOut.firedMarkers)
	{
		out.firedMarkers.push_back({ mk.timeSec, mk.name, mk.isNote, mk.fromTorso });
	}
	return true;
}

bool AnimRuntime_MaskSkinMatrices(const HazardServer& sv,
								  int modelIndex,
								  AnimBoneSubset subset,
								  const float* fullSkinMatrices,
								  int numBones,
								  std::vector<float>& outMaskedSkin)
{
	if (!fullSkinMatrices || numBones <= 0)
	{
		outMaskedSkin.clear();
		return false;
	}
	const size_t totalFloats = static_cast<size_t>(numBones) * 12u;
	outMaskedSkin.assign(fullSkinMatrices, fullSkinMatrices + totalFloats);
	if (subset == AnimBoneSubset::All)
	{
		return true;
	}
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	if (!md || md->skeleton.nodes.empty())
	{
		return false;
	}

	const int jointCount = std::min(numBones, static_cast<int>(md->skeleton.nodes.size()));
	// 0 = torso/legs, 1 = head/neck, 2 = left arm, 3 = right arm
	std::vector<uint8_t> branch(static_cast<size_t>(jointCount), 0u);
	auto toLowerAscii = [](const std::string& s) {
		std::string out = s;
		for (char& ch : out)
		{
			if (ch >= 'A' && ch <= 'Z')
				ch = static_cast<char>(ch - 'A' + 'a');
		}
		return out;
	};

	for (int i = 0; i < jointCount; ++i)
	{
		const auto& j = md->skeleton.nodes[static_cast<size_t>(i)];
		const std::string low = toLowerAscii(j.name);
		if (low.find("neck") != std::string::npos || low.find("head") != std::string::npos ||
			low.find("jaw") != std::string::npos || low.find("eye") != std::string::npos ||
			low.find("brow") != std::string::npos || low.find("hair") != std::string::npos ||
			low.find("mouth") != std::string::npos || low.find("face") != std::string::npos ||
			low.find("helmet") != std::string::npos || low.find("visor") != std::string::npos ||
			low.find("monocle") != std::string::npos || low.find("cervical") != std::string::npos ||
			low.find("cranium") != std::string::npos)
		{
			branch[static_cast<size_t>(i)] = 1u;
		}
		else if (low.find(" l clavicle") != std::string::npos || low.find(" l upperarm") != std::string::npos ||
				 low.find(" l forearm") != std::string::npos || low.find(" l hand") != std::string::npos ||
				 low.find(" l finger") != std::string::npos || low.find("l_arm") != std::string::npos ||
				 low.find("l_hand") != std::string::npos || low.find("larm") != std::string::npos ||
				 low.find("lhand") != std::string::npos || low.find("lshoulder") != std::string::npos ||
				 low.find("tag_lhand") != std::string::npos || low.find("leftshoulder") != std::string::npos ||
				 low.find("leftarm") != std::string::npos || low.find("leftforearm") != std::string::npos ||
				 low.find("lhumerus") != std::string::npos || low.find("lradius") != std::string::npos ||
				 low.find("left_arm") != std::string::npos || low.find("left_hand") != std::string::npos ||
				 low.find("lefthand") != std::string::npos)
		{
			branch[static_cast<size_t>(i)] = 2u;
		}
		else if (low.find(" r clavicle") != std::string::npos || low.find(" r upperarm") != std::string::npos ||
				 low.find(" r forearm") != std::string::npos || low.find(" r hand") != std::string::npos ||
				 low.find(" r finger") != std::string::npos || low.find("r_arm") != std::string::npos ||
				 low.find("r_hand") != std::string::npos || low.find("rarm") != std::string::npos ||
				 low.find("rhand") != std::string::npos || low.find("rshoulder") != std::string::npos ||
				 low.find("tag_rhand") != std::string::npos || low.find("tag_weapon") != std::string::npos ||
				 low.find("rightshoulder") != std::string::npos || low.find("rightarm") != std::string::npos ||
				 low.find("rightforearm") != std::string::npos || low.find("rhumerus") != std::string::npos ||
				 low.find("rradius") != std::string::npos || low.find("right_arm") != std::string::npos ||
				 low.find("right_hand") != std::string::npos || low.find("righthand") != std::string::npos)
		{
			branch[static_cast<size_t>(i)] = 3u;
		}
	}

	// Propagate branch membership down the skeleton tree so custom child attachments inherit cleanly.
	for (int i = 0; i < jointCount; ++i)
	{
		if (branch[static_cast<size_t>(i)] != 0u)
			continue;
		int p = md->skeleton.nodes[static_cast<size_t>(i)].parent;
		int guard = 0;
		while (p >= 0 && p < jointCount && guard++ < jointCount)
		{
			if (branch[static_cast<size_t>(p)] != 0u)
			{
				branch[static_cast<size_t>(i)] = branch[static_cast<size_t>(p)];
				break;
			}
			p = md->skeleton.nodes[static_cast<size_t>(p)].parent;
		}
	}

	std::vector<uint8_t> keep(static_cast<size_t>(jointCount), 1u);
	bool anyKept = false;
	for (int i = 0; i < jointCount; ++i)
	{
		const uint8_t b = branch[static_cast<size_t>(i)];
		bool k = true;
		if (subset == AnimBoneSubset::FirstPersonBodyOnly)
		{
			k = (b == 0u);
		}
		else if (subset == AnimBoneSubset::FirstPersonBodyWithLeftArm)
		{
			k = (b == 0u || b == 2u);
		}
		else if (subset == AnimBoneSubset::FirstPersonLeftArmOnly)
		{
			k = (b == 2u);
		}
		keep[static_cast<size_t>(i)] = k ? 1u : 0u;
		if (k)
		{
			anyKept = true;
		}
	}
	if (!anyKept)
	{
		std::memset(outMaskedSkin.data(), 0, totalFloats * sizeof(float));
		return false;
	}

	// Find shallowest kept branch root as fallback anchor when masked joints have no kept ancestor
	// (e.g. FirstPersonLeftArmOnly masks torso/root so all masked joints collapse to L Clavicle).
	auto jointDepth = [&](int idx) {
		int d = 0;
		int p = md->skeleton.nodes[static_cast<size_t>(idx)].parent;
		while (p >= 0 && p < jointCount && d < jointCount)
		{
			++d;
			p = md->skeleton.nodes[static_cast<size_t>(p)].parent;
		}
		return d;
	};
	int fallbackAnchor = -1;
	int bestFallbackDepth = jointCount + 1;
	for (int i = 0; i < jointCount; ++i)
	{
		if (!keep[static_cast<size_t>(i)])
			continue;
		const int p = md->skeleton.nodes[static_cast<size_t>(i)].parent;
		const bool isKeptRoot = (p < 0 || p >= jointCount || !keep[static_cast<size_t>(p)]);
		const int d = jointDepth(i);
		if (isKeptRoot && (fallbackAnchor < 0 || d < bestFallbackDepth))
		{
			fallbackAnchor = i;
			bestFallbackDepth = d;
		}
	}
	if (fallbackAnchor < 0)
	{
		for (int i = 0; i < jointCount; ++i)
		{
			if (keep[static_cast<size_t>(i)])
			{
				fallbackAnchor = i;
				break;
			}
		}
	}

	// Collapse masked joints to their kept anchor's exact posed pivot (WorldPose_a * (0,0,0,1))
	// rather than zeroing to (0,0,0), preventing seam spikes toward entity origin (UX-01).
	const bool hasIbm = (md->skeleton.inverseBindMatrices.size() == md->skeleton.nodes.size() * 16u);
	std::vector<uint8_t> pivotValid(static_cast<size_t>(jointCount), 0u);
	std::vector<float> pivotPos(static_cast<size_t>(jointCount) * 3u, 0.0f);

	auto getAnchorPivot = [&](int anchor, float outP[3]) {
		if (anchor < 0 || anchor >= jointCount)
		{
			outP[0] = outP[1] = outP[2] = 0.0f;
			return;
		}
		if (pivotValid[static_cast<size_t>(anchor)])
		{
			outP[0] = pivotPos[static_cast<size_t>(anchor) * 3u + 0u];
			outP[1] = pivotPos[static_cast<size_t>(anchor) * 3u + 1u];
			outP[2] = pivotPos[static_cast<size_t>(anchor) * 3u + 2u];
			return;
		}
		const float* m = &fullSkinMatrices[static_cast<size_t>(anchor) * 12u];
		float bp[3] = { 0.0f, 0.0f, 0.0f };
		if (hasIbm)
		{
			// Column-major 4x4 InvBind: R * bindPos + t = 0 => bindPos = -R^-1 * t.
			const float* b = &md->skeleton.inverseBindMatrices[static_cast<size_t>(anchor) * 16u];
			const float r00 = b[0], r01 = b[4], r02 = b[8];
			const float r10 = b[1], r11 = b[5], r12 = b[9];
			const float r20 = b[2], r21 = b[6], r22 = b[10];
			const float tx = b[12], ty = b[13], tz = b[14];
			const float c00 = r11 * r22 - r12 * r21;
			const float c01 = -(r10 * r22 - r12 * r20);
			const float c02 = r10 * r21 - r11 * r20;
			const float c10 = -(r01 * r22 - r02 * r21);
			const float c11 = r00 * r22 - r02 * r20;
			const float c12 = -(r00 * r21 - r01 * r20);
			const float c20 = r01 * r12 - r02 * r11;
			const float c21 = -(r00 * r12 - r02 * r10);
			const float c22 = r00 * r11 - r01 * r10;
			const float det = r00 * c00 + r01 * c01 + r02 * c02;
			if (std::isfinite(det) && std::fabs(det) > 1e-8f)
			{
				const float invDet = -1.0f / det;
				bp[0] = (c00 * tx + c10 * ty + c20 * tz) * invDet;
				bp[1] = (c01 * tx + c11 * ty + c21 * tz) * invDet;
				bp[2] = (c02 * tx + c12 * ty + c22 * tz) * invDet;
			}
		}
		outP[0] = m[0] * bp[0] + m[1] * bp[1] + m[2] * bp[2] + m[3];
		outP[1] = m[4] * bp[0] + m[5] * bp[1] + m[6] * bp[2] + m[7];
		outP[2] = m[8] * bp[0] + m[9] * bp[1] + m[10] * bp[2] + m[11];
		if (!std::isfinite(outP[0]) || !std::isfinite(outP[1]) || !std::isfinite(outP[2]))
		{
			outP[0] = outP[1] = outP[2] = 0.0f;
		}
		pivotPos[static_cast<size_t>(anchor) * 3u + 0u] = outP[0];
		pivotPos[static_cast<size_t>(anchor) * 3u + 1u] = outP[1];
		pivotPos[static_cast<size_t>(anchor) * 3u + 2u] = outP[2];
		pivotValid[static_cast<size_t>(anchor)] = 1u;
	};

	for (int i = 0; i < jointCount; ++i)
	{
		if (keep[static_cast<size_t>(i)])
			continue;
		int anchor = -1;
		int p = md->skeleton.nodes[static_cast<size_t>(i)].parent;
		int guard = 0;
		while (p >= 0 && p < jointCount && guard++ < jointCount)
		{
			if (keep[static_cast<size_t>(p)])
			{
				anchor = p;
				break;
			}
			p = md->skeleton.nodes[static_cast<size_t>(p)].parent;
		}
		if (anchor < 0)
			anchor = fallbackAnchor;

		float pivot[3] = { 0.0f, 0.0f, 0.0f };
		getAnchorPivot(anchor, pivot);
		float* dst = &outMaskedSkin[static_cast<size_t>(i) * 12u];
		std::memset(dst, 0, sizeof(float) * 12u);
		dst[3] = pivot[0];
		dst[7] = pivot[1];
		dst[11] = pivot[2];
	}
	return anyKept;
}

void AnimRuntime_ApplyFacialAndLipsyncMorphs(const HazardServer& sv,
											 int modelIndex,
											 const AnimFacialMorphWeights& face,
											 int viseme,
											 float visemeWeight,
											 int prevViseme,
											 float prevVisemeWeight,
											 std::vector<float>& weights,
											 bool& anyNonZero)
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	if (!md)
	{
		anyNonZero = false;
		return;
	}
	const df3::anim::FacialMorphWeights coreFace = ToCoreMorphWeights(face);
	df3::anim::ApplyFacialStateToMorphs(*md, coreFace, viseme, visemeWeight, prevViseme, prevVisemeWeight,
										weights, anyNonZero);
}

} // namespace hz_sv
