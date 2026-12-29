/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "tools/migrate/ef_stitch.h"

#include "src/core/surfaceflags.h"
#include "tools/migrate/bsp_level.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace df3migrate
{
namespace
{

constexpr float kPartPad = 512.0f;

std::string Lower(std::string s)
{
	for (char& c : s)
		c = (c == '\\') ? '/' : (char)std::tolower((unsigned char)c);
	return s;
}

std::string CleanMapKey(const std::string& raw)
{
	std::string s = Lower(raw);
	if (s.rfind("maps/", 0) == 0) s.erase(0, 5);
	if (s.rfind("level/", 0) == 0) s.erase(0, 6);
	const size_t dollar = s.find('$');
	if (dollar != std::string::npos) s.erase(dollar);
	if (s.size() > 4 && (s.substr(s.size() - 4) == ".bsp" || s.substr(s.size() - 4) == ".dfw"))
		s.erase(s.size() - 4);
	return s;
}

// Targetname-safe map identifier matching TriggerChangeLevel::ChangeLevel ("tour/deck05" -> "tour_deck05").
std::string StitchMapId(const std::string& raw)
{
	std::string s = CleanMapKey(raw);
	for (char& c : s)
	{
		if (c == '/' || c == '\\' || c == '-' || c == ' ')
			c = '_';
	}
	return s;
}

struct EntKV
{
	std::vector<std::pair<std::string, std::string>> pairs;

	std::string Get(const std::string& k) const
	{
		const std::string lk = Lower(k);
		for (const auto& kv : pairs)
			if (Lower(kv.first) == lk) return kv.second;
		return {};
	}
	bool Has(const std::string& k) const
	{
		const std::string lk = Lower(k);
		for (const auto& kv : pairs)
			if (Lower(kv.first) == lk) return true;
		return false;
	}
	void Set(const std::string& k, const std::string& v)
	{
		const std::string lk = Lower(k);
		for (auto& kv : pairs)
		{
			if (Lower(kv.first) == lk)
			{
				kv.second = v;
				return;
			}
		}
		pairs.emplace_back(k, v);
	}
	void Erase(const std::string& k)
	{
		const std::string lk = Lower(k);
		pairs.erase(std::remove_if(pairs.begin(), pairs.end(),
								   [&](const auto& kv) { return Lower(kv.first) == lk; }),
					pairs.end());
	}
};

std::vector<EntKV> ParseEnts(const std::string& src)
{
	std::vector<EntKV> out;
	size_t p = 0;
	const size_t n = src.size();
	auto readTok = [&](std::string& tok) -> bool {
		while (p < n && (src[p] == ' ' || src[p] == '\t' || src[p] == '\r' || src[p] == '\n')) ++p;
		if (p >= n) return false;
		if (src[p] == '"')
		{
			++p;
			const size_t s = p;
			while (p < n && src[p] != '"') ++p;
			tok.assign(src.data() + s, p - s);
			if (p < n) ++p;
			return true;
		}
		const size_t s = p;
		while (p < n && src[p] != ' ' && src[p] != '\t' && src[p] != '\r' && src[p] != '\n') ++p;
		tok.assign(src.data() + s, p - s);
		return true;
	};
	std::string tok;
	while (readTok(tok))
	{
		if (tok != "{") continue;
		EntKV e;
		while (readTok(tok) && tok != "}")
		{
			std::string val;
			if (!readTok(val)) break;
			e.pairs.emplace_back(tok, val);
		}
		out.push_back(std::move(e));
	}
	return out;
}

void EmitEnt(std::ostringstream& os, const EntKV& e)
{
	os << "{\n";
	for (const auto& kv : e.pairs)
		os << "\"" << kv.first << "\" \"" << kv.second << "\"\n";
	os << "}\n";
}

bool ParseVec3(const std::string& s, float out[3])
{
	double x = 0, y = 0, z = 0;
	if (std::sscanf(s.c_str(), "%lf %lf %lf", &x, &y, &z) != 3)
		return false;
	out[0] = (float)x;
	out[1] = (float)y;
	out[2] = (float)z;
	return true;
}

std::string FmtVec3(const float v[3])
{
	char buf[128];
	std::snprintf(buf, sizeof(buf), "%.6g %.6g %.6g", v[0], v[1], v[2]);
	return buf;
}

std::string ShiftVec3Str(const std::string& s, const float off[3])
{
	float v[3];
	if (!ParseVec3(s, v))
		return s;
	v[0] += off[0];
	v[1] += off[1];
	v[2] += off[2];
	return FmtVec3(v);
}

bool IsOuterSkyOrUtilityMat(const std::string& raw, uint32_t sflags)
{
	if ((sflags & (SURF_SKY | SURF_NODRAW)) != 0)
		return true;
	const std::string l = Lower(raw);
	return l.find("skyportal") != std::string::npos ||
		   l.find("/sky/") != std::string::npos ||
		   l.find("skies/") != std::string::npos ||
		   l.find("common/caulk") != std::string::npos ||
		   l.find("common/nodraw") != std::string::npos ||
		   l.find("common/clip") != std::string::npos;
}

// Compute tight interior bounds excluding giant outer skyportal shells so
// stitched ship decks and campaign episodes pack cleanly inside +/-65536.
void ComputePlayableBounds(const df3convert::LevelSource& src, float mins[3], float maxs[3])
{
	for (int a = 0; a < 3; ++a)
	{
		mins[a] = std::numeric_limits<float>::max();
		maxs[a] = -std::numeric_limits<float>::max();
	}
	bool found = false;
	for (const auto& m : src.meshes)
	{
		if (IsOuterSkyOrUtilityMat(m.material, m.surfaceFlags))
			continue;
		for (size_t i = 0; i + 2 < m.positions.size(); i += 3)
		{
			for (int a = 0; a < 3; ++a)
			{
				mins[a] = std::min(mins[a], m.positions[i + a]);
				maxs[a] = std::max(maxs[a], m.positions[i + a]);
			}
			found = true;
		}
	}
	if (found && maxs[0] > mins[0])
		return;
	if (!src.models.empty() && src.models[0].maxs[0] > src.models[0].mins[0])
	{
		for (int a = 0; a < 3; ++a)
		{
			mins[a] = src.models[0].mins[a];
			maxs[a] = src.models[0].maxs[a];
		}
		return;
	}
	for (int a = 0; a < 3; ++a) { mins[a] = -128.0f; maxs[a] = 128.0f; }
}

bool StartsWithLower(const std::string& raw, const std::string& prefixLower)
{
	if (raw.size() < prefixLower.size())
		return false;
	for (size_t i = 0; i < prefixLower.size(); ++i)
	{
		if (std::tolower(static_cast<unsigned char>(raw[i])) != prefixLower[i])
			return false;
	}
	return true;
}

bool IsGlobalUtilityThread(const std::string& name, const std::unordered_set<std::string>& extraAllowlist)
{
	const std::string l = Lower(name);
	if (l.empty())
		return true;
	if (extraAllowlist.count(l) != 0)
		return true;
	static const char* const kExact[] = {
		"null", "none", "default", "levelcomplete", "setmodelvelocity", "threadlockeddoor",
		"tricorderbasecancel", "tricorderbasesetpuzzletype", "tricordermodsolve",
		"justloadeddeckthread", "endturboliftride", "entturboliftcheck", "entturboliftsetup",
		"turboliftdeckchangego", "turboliftdeckchangewait", "turboliftleave",
		"workuntilused", "workusethread", "talkuntildone", "setupbutton", "setupfollowai",
		"followaion", "followaioff", "setupprimarydoor", "setupswitchdoor", "setupswitchlever",
		"setuplockedlight", "setupunlockedlight", "handlelocked", "checklocked",
		"changedoorlock", "closedoors", "movedoors", "moveswitch", "moveswitchdoor",
		"resetbutton", "resetallbuttons", "resetmanualdoor", "resetswitchlever",
		"initdrullshuttle", "closeshuttledoor", "openshuttledoor", "cycleshuttledoor",
		"closedrullshuttledoor", "opendrullshuttledoor", "cycledrullshuttledoor",
		"gotodeck1", "gotodeck7a", "gotodeck7b", "gotodeck7c", "gotodeck8", "gotodeck11", "gotodeck16"
	};
	for (const char* ex : kExact)
	{
		if (l == ex)
			return true;
	}
	static const char* const kPrefixes[] = {
		"global", "ef1_common_", "tricorder", "followai", "drullturret",
		"flyingmodeldamagethread", "cinematicent", "cinematicshuttle",
		"checkfordeckchangeigm", "trirte", "doornormal", "doormanual",
		"doorbarrier", "switchdoor", "switchlever", "shuttleintdoor"
	};
	for (const char* pfx : kPrefixes)
	{
		if (l.rfind(pfx, 0) == 0)
			return true;
	}
	return false;
}

void PrefixIfLocal(EntKV& e, const std::string& key, const std::string& prefix,
				   const std::unordered_set<std::string>& extraAllowlist, bool checkAllowlist)
{
	if (prefix.empty() || !e.Has(key))
		return;
	const std::string val = e.Get(key);
	if (val.empty() || StartsWithLower(val, prefix))
		return;
	if (checkAllowlist && IsGlobalUtilityThread(val, extraAllowlist))
		return;
	e.Set(key, prefix + val);
}

// Compute complete 3D bounds including outer SURF_SKY/skyportal geometry, models
// (evaluating origin-brush submodels at ent.origin + local mins/maxs), areaCells,
// and entity origins so stitched parts never overlap in world or PVS space.
void ComputeFullBounds(const df3convert::LevelSource& src,
					   const std::vector<EntKV>& ents,
					   const std::vector<bool>& submodelHasOrigin,
					   const std::vector<std::array<float, 3>>& submodelOrigins,
					   float mins[3],
					   float maxs[3])
{
	for (int a = 0; a < 3; ++a)
	{
		mins[a] = std::numeric_limits<float>::max();
		maxs[a] = -std::numeric_limits<float>::max();
	}
	bool found = false;
	auto expandPt = [&](float x, float y, float z) {
		mins[0] = std::min(mins[0], x); maxs[0] = std::max(maxs[0], x);
		mins[1] = std::min(mins[1], y); maxs[1] = std::max(maxs[1], y);
		mins[2] = std::min(mins[2], z); maxs[2] = std::max(maxs[2], z);
		found = true;
	};
	auto expandBox = [&](const float bmin[3], const float bmax[3]) {
		if (bmax[0] < bmin[0] || bmax[1] < bmin[1] || bmax[2] < bmin[2])
			return;
		expandPt(bmin[0], bmin[1], bmin[2]);
		expandPt(bmax[0], bmax[1], bmax[2]);
	};

	for (const auto& m : src.meshes)
	{
		const bool addOrig = (m.modelIdx > 0 && m.modelIdx < submodelHasOrigin.size() && submodelHasOrigin[m.modelIdx]);
		const float ox = addOrig ? submodelOrigins[m.modelIdx][0] : 0.0f;
		const float oy = addOrig ? submodelOrigins[m.modelIdx][1] : 0.0f;
		const float oz = addOrig ? submodelOrigins[m.modelIdx][2] : 0.0f;
		for (size_t i = 0; i + 2 < m.positions.size(); i += 3)
			expandPt(m.positions[i] + ox, m.positions[i + 1] + oy, m.positions[i + 2] + oz);
	}
	for (size_t mi = 0; mi < src.models.size(); ++mi)
	{
		const auto& md = src.models[mi];
		if (mi > 0 && mi < submodelHasOrigin.size() && submodelHasOrigin[mi])
		{
			const float emin[3] = { md.mins[0] + submodelOrigins[mi][0], md.mins[1] + submodelOrigins[mi][1], md.mins[2] + submodelOrigins[mi][2] };
			const float emax[3] = { md.maxs[0] + submodelOrigins[mi][0], md.maxs[1] + submodelOrigins[mi][1], md.maxs[2] + submodelOrigins[mi][2] };
			expandBox(emin, emax);
		}
		else
		{
			expandBox(md.mins, md.maxs);
		}
	}
	for (const auto& ac : src.areaCells)
		expandBox(ac.mins, ac.maxs);
	for (const auto& e : ents)
	{
		float org[3];
		if (e.Has("origin") && ParseVec3(e.Get("origin"), org))
		{
			const float emin[3] = { org[0] - 64.0f, org[1] - 64.0f, org[2] - 64.0f };
			const float emax[3] = { org[0] + 64.0f, org[1] + 64.0f, org[2] + 64.0f };
			expandBox(emin, emax);
		}
	}

	if (!found || maxs[0] < mins[0])
		ComputePlayableBounds(src, mins, maxs);
}

struct PlacedBox
{
	float mins[3];
	float maxs[3];
};

bool BoxesOverlapPadded(const float aMin[3], const float aMax[3],
						const float bMin[3], const float bMax[3],
						float pad)
{
	return aMin[0] < (bMax[0] + pad) && (aMax[0] + pad) > bMin[0] &&
		   aMin[1] < (bMax[1] + pad) && (aMax[1] + pad) > bMin[1] &&
		   aMin[2] < (bMax[2] + pad) && (aMax[2] + pad) > bMin[2];
}

bool FitsWorldCoordLimits(const float bMin[3], const float bMax[3], float limit = 65500.0f)
{
	for (int a = 0; a < 3; ++a)
	{
		const float effLimit = std::max(limit, 0.5f * (bMax[a] - bMin[a]) + 256.0f);
		if (bMin[a] < -effLimit || bMax[a] > effLimit)
			return false;
	}
	return true;
}

bool CandidateValid(const float fmin[3], const float fmax[3],
					const std::array<float, 3>& off,
					const std::vector<PlacedBox>& placed,
					float pad)
{
	const float bmin[3] = { fmin[0] + off[0], fmin[1] + off[1], fmin[2] + off[2] };
	const float bmax[3] = { fmax[0] + off[0], fmax[1] + off[1], fmax[2] + off[2] };
	if (!FitsWorldCoordLimits(bmin, bmax))
		return false;
	for (const auto& pb : placed)
	{
		if (BoxesOverlapPadded(bmin, bmax, pb.mins, pb.maxs, pad))
			return false;
	}
	return true;
}

float ClampOffsetForAxis(float lo, float hi, float desiredOff, float limit = 65400.0f)
{
	const float minOff = -limit - lo;
	const float maxOff = limit - hi;
	if (minOff > maxOff)
		return 0.5f * (minOff + maxOff);
	return std::clamp(desiredOff, minOff, maxOff);
}

// Find a guaranteed non-overlapping 3D offset inside +/-63500, checking preferred first
// then trying Z-layers (handles giant skybox shells cleanly) and X/Y columns.
bool FindNonOverlappingOffset(const float fmin[3], const float fmax[3],
							  const std::array<float, 3>& preferred,
							  const std::vector<PlacedBox>& placed,
							  float pad,
							  std::array<float, 3>& outOff)
{
	if (CandidateValid(fmin, fmax, preferred, placed, pad))
	{
		outOff = preferred;
		return true;
	}

	float uMin[3] = { 0, 0, 0 }, uMax[3] = { 0, 0, 0 };
	if (!placed.empty())
	{
		for (int a = 0; a < 3; ++a) { uMin[a] = placed[0].mins[a]; uMax[a] = placed[0].maxs[a]; }
		for (size_t i = 1; i < placed.size(); ++i)
		{
			for (int a = 0; a < 3; ++a)
			{
				uMin[a] = std::min(uMin[a], placed[i].mins[a]);
				uMax[a] = std::max(uMax[a], placed[i].maxs[a]);
			}
		}
	}
	const float cx = 0.5f * (fmin[0] + fmax[0]);
	const float cy = 0.5f * (fmin[1] + fmax[1]);
	const float cz = 0.5f * (fmin[2] + fmax[2]);
	const float uCx = 0.5f * (uMin[0] + uMax[0]);
	const float uCy = 0.5f * (uMin[1] + uMax[1]);
	const float uCz = 0.5f * (uMin[2] + uMax[2]);

	const float baseX = ClampOffsetForAxis(fmin[0], fmax[0], uCx - cx);
	const float baseY = ClampOffsetForAxis(fmin[1], fmax[1], uCy - cy);
	const float baseZ = ClampOffsetForAxis(fmin[2], fmax[2], uCz - cz);

	std::vector<std::array<float, 3>> cands = {
		// 1. Clean Z-slabs below/above union (packs wide exterior/skybox maps effortlessly).
		{ baseX, baseY, (uMin[2] - pad) - fmax[2] },
		{ baseX, baseY, (uMax[2] + pad) - fmin[2] },
		// 2. Clean X/Y non-overlapping shelves aligned to placed union.
		{ (uMax[0] + pad) - fmin[0], baseY, baseZ },
		{ (uMin[0] - pad) - fmax[0], baseY, baseZ },
		{ baseX, (uMax[1] + pad) - fmin[1], baseZ },
		{ baseX, (uMin[1] - pad) - fmax[1], baseZ },
	};
	// 3. Per-placed-box adjacent faces (packs tightly around uneven footprints).
	for (const auto& pb : placed)
	{
		const float px = ClampOffsetForAxis(fmin[0], fmax[0], 0.5f * (pb.mins[0] + pb.maxs[0]) - cx);
		const float py = ClampOffsetForAxis(fmin[1], fmax[1], 0.5f * (pb.mins[1] + pb.maxs[1]) - cy);
		const float pz = ClampOffsetForAxis(fmin[2], fmax[2], pb.mins[2] - fmin[2]);
		cands.push_back({ px, py, (pb.mins[2] - pad) - fmax[2] });
		cands.push_back({ px, py, (pb.maxs[2] + pad) - fmin[2] });
		cands.push_back({ (pb.maxs[0] + pad) - fmin[0], py, pz });
		cands.push_back({ (pb.mins[0] - pad) - fmax[0], py, pz });
		cands.push_back({ px, (pb.maxs[1] + pad) - fmin[1], pz });
		cands.push_back({ px, (pb.mins[1] - pad) - fmax[1], pz });
	}

	bool foundBest = false;
	double bestScore = std::numeric_limits<double>::max();
	for (const auto& c : cands)
	{
		if (!CandidateValid(fmin, fmax, c, placed, pad))
			continue;
		const double ex = std::max(std::fabs(fmin[0] + c[0]), std::fabs(fmax[0] + c[0]));
		const double ey = std::max(std::fabs(fmin[1] + c[1]), std::fabs(fmax[1] + c[1]));
		const double ez = std::max(std::fabs(fmin[2] + c[2]), std::fabs(fmax[2] + c[2]));
		const double score = std::max({ ex, ey, ez }) + 0.1 * (ex + ey + ez);
		if (score < bestScore)
		{
			bestScore = score;
			outOff = c;
			foundBest = true;
		}
	}
	if (foundBest)
		return true;

	// 4. Exact 3D extreme-point search over placed-box faces + world boundary faces.
	// Needed for multi-deck hubs (e.g. uss_enterprise_e) where several decks have wide skyboxes.
	std::vector<float> xs = { baseX, ClampOffsetForAxis(fmin[0], fmax[0], -65400.0f - fmin[0]), ClampOffsetForAxis(fmin[0], fmax[0], 65400.0f - fmax[0]) };
	std::vector<float> ys = { baseY, ClampOffsetForAxis(fmin[1], fmax[1], -65400.0f - fmin[1]), ClampOffsetForAxis(fmin[1], fmax[1], 65400.0f - fmax[1]) };
	std::vector<float> zs = { baseZ, ClampOffsetForAxis(fmin[2], fmax[2], -65400.0f - fmin[2]), ClampOffsetForAxis(fmin[2], fmax[2], 65400.0f - fmax[2]) };
	for (const auto& pb : placed)
	{
		xs.push_back((pb.maxs[0] + pad) - fmin[0]);
		xs.push_back((pb.mins[0] - pad) - fmax[0]);
		xs.push_back(pb.mins[0] - fmin[0]);
		ys.push_back((pb.maxs[1] + pad) - fmin[1]);
		ys.push_back((pb.mins[1] - pad) - fmax[1]);
		ys.push_back(pb.mins[1] - fmin[1]);
		zs.push_back((pb.maxs[2] + pad) - fmin[2]);
		zs.push_back((pb.mins[2] - pad) - fmax[2]);
		zs.push_back(pb.mins[2] - fmin[2]);
	}
	auto dedup = [](std::vector<float>& v) {
		std::sort(v.begin(), v.end());
		std::vector<float> out;
		for (float x : v)
		{
			if (out.empty() || std::fabs(x - out.back()) > 1.0f)
				out.push_back(x);
		}
		v.swap(out);
	};
	dedup(xs);
	dedup(ys);
	dedup(zs);
	const float limX = std::max(65500.0f, 0.5f * (fmax[0] - fmin[0]) + 256.0f);
	const float limY = std::max(65500.0f, 0.5f * (fmax[1] - fmin[1]) + 256.0f);
	for (float ox : xs)
	{
		if (fmin[0] + ox < -limX || fmax[0] + ox > limX)
			continue;
		for (float oy : ys)
		{
			if (fmin[1] + oy < -limY || fmax[1] + oy > limY)
				continue;
			for (float oz : zs)
			{
				const std::array<float, 3> c = { ox, oy, oz };
				if (!CandidateValid(fmin, fmax, c, placed, pad))
					continue;
				const double ex = std::max(std::fabs(fmin[0] + ox), std::fabs(fmax[0] + ox));
				const double ey = std::max(std::fabs(fmin[1] + oy), std::fabs(fmax[1] + oy));
				const double ez = std::max(std::fabs(fmin[2] + oz), std::fabs(fmax[2] + oz));
				const double score = std::max({ ex, ey, ez }) + 0.1 * (ex + ey + ez);
				if (score < bestScore)
				{
					bestScore = score;
					outOff = c;
					foundBest = true;
				}
			}
		}
	}
	return foundBest;
}

bool FindPartSpawn(const std::vector<EntKV>& ents, const float pmin[3], const float pmax[3],
				   float outOrigin[3], float& outAngle)
{
	// Prefer un-named info_player_start, then any info_player_start, then deathmatch, then bbox center.
	const EntKV* best = nullptr;
	for (const auto& e : ents)
	{
		const std::string cn = Lower(e.Get("classname"));
		if (cn == "info_player_start")
		{
			if (!e.Has("targetname"))
			{
				best = &e;
				break;
			}
			if (!best) best = &e;
		}
	}
	if (!best)
	{
		for (const auto& e : ents)
		{
			const std::string cn = Lower(e.Get("classname"));
			if (cn == "info_player_deathmatch" || cn == "info_player_intermission")
			{
				best = &e;
				break;
			}
		}
	}
	if (best && ParseVec3(best->Get("origin"), outOrigin))
	{
		float parsedAngle = best->Has("angle") ? std::strtof(best->Get("angle").c_str(), nullptr) : 0.0f;
		outAngle = std::isfinite(parsedAngle) ? parsedAngle : 0.0f;
		return true;
	}
	outOrigin[0] = 0.5f * (pmin[0] + pmax[0]);
	outOrigin[1] = 0.5f * (pmin[1] + pmax[1]);
	outOrigin[2] = pmin[2] + 64.0f;
	outAngle = 0.0f;
	return false;
}

} // namespace

bool StitchLevelSources(const std::vector<StitchPart>& parts,
						df3convert::LevelSource& out,
						StitchStats* stats,
						std::string& err,
						const StitchOptions& opt)
{
	out = df3convert::LevelSource{};
	if (stats) *stats = StitchStats{};
	err.clear();

	if (parts.empty())
	{
		err = "StitchLevelSources: no input parts";
		return false;
	}

	std::unordered_map<std::string, size_t> partByMap;
	for (size_t i = 0; i < parts.size(); ++i)
		partByMap[CleanMapKey(parts[i].mapName)] = i;

	std::unordered_set<std::string> extraAllowlist;
	for (const auto& s : opt.globalThreadAllowlist)
		extraAllowlist.insert(Lower(s));

	std::unordered_map<std::string, std::string> externalRedirects;
	for (const auto& kv : opt.externalMapRedirects)
		externalRedirects[CleanMapKey(kv.first)] = kv.second;

	// Apply per-part scaling cleanly before computing bounds or scanning submodels.
	std::vector<df3convert::LevelSource> scaledStorage;
	std::vector<const df3convert::LevelSource*> partSrcs(parts.size(), nullptr);
	scaledStorage.reserve(parts.size());
	for (size_t i = 0; i < parts.size(); ++i)
	{
		const float sc = parts[i].scale;
		if (!std::isfinite(sc) || sc <= 0.0f)
		{
			err = "StitchLevelSources: invalid scale on part '" + parts[i].mapName + "'";
			return false;
		}
		if (std::fabs(sc - 1.0f) > 1e-6f)
		{
			scaledStorage.push_back(parts[i].src);
			if (!ScaleLevelSource(scaledStorage.back(), sc))
			{
				err = "StitchLevelSources: failed to scale part '" + parts[i].mapName + "'";
				return false;
			}
			partSrcs[i] = &scaledStorage.back();
		}
		else
		{
			partSrcs[i] = &parts[i].src;
		}
	}

	// Pre-scan entities to identify origin-brush submodels (*k with entity "origin").
	std::vector<std::vector<EntKV>> partEnts(parts.size());
	std::vector<std::vector<bool>> submodelHasOrigin(parts.size());
	std::vector<std::vector<std::array<float, 3>>> submodelOrigins(parts.size());
	for (size_t i = 0; i < parts.size(); ++i)
	{
		const auto& src = *partSrcs[i];
		partEnts[i] = ParseEnts(src.entities);
		submodelHasOrigin[i].assign(src.models.size(), false);
		submodelOrigins[i].assign(src.models.size(), { 0.0f, 0.0f, 0.0f });
		for (const auto& e : partEnts[i])
		{
			if (!e.Has("origin"))
				continue;
			const std::string mdl = e.Get("model");
			if (mdl.size() >= 2 && mdl[0] == '*')
			{
				char* endPtr = nullptr;
				const long idx = std::strtol(mdl.c_str() + 1, &endPtr, 10);
				if (endPtr != mdl.c_str() + 1 && idx >= 1 && (size_t)idx < src.models.size())
				{
					float org[3] = { 0.0f, 0.0f, 0.0f };
					if (ParseVec3(e.Get("origin"), org))
					{
						submodelHasOrigin[i][(size_t)idx] = true;
						submodelOrigins[i][(size_t)idx] = { org[0], org[1], org[2] };
					}
				}
			}
		}
	}

	// Compute both playable bounds (for spawn/manifest) and full 3D bounds (including
	// SURF_SKY, skyportal, models, areaCells, entities) so stitched parts never overlap.
	// Part 0 stays at (0,0,0) so its retail script/camera coordinates stay exact.
	std::vector<std::array<float, 3>> pmins(parts.size()), pmaxs(parts.size());
	std::vector<std::array<float, 3>> fmins(parts.size()), fmaxs(parts.size());
	for (size_t i = 0; i < parts.size(); ++i)
	{
		ComputePlayableBounds(*partSrcs[i], pmins[i].data(), pmaxs[i].data());
		ComputeFullBounds(*partSrcs[i], partEnts[i], submodelHasOrigin[i], submodelOrigins[i],
						  fmins[i].data(), fmaxs[i].data());
	}

	std::vector<std::array<float, 3>> offsets(parts.size(), { 0.0f, 0.0f, 0.0f });
	if (parts[0].hasExplicitOffset)
		offsets[0] = { parts[0].offset[0], parts[0].offset[1], parts[0].offset[2] };

	std::vector<PlacedBox> placed;
	placed.reserve(parts.size());
	auto recordPlaced = [&](size_t i) {
		PlacedBox pb;
		for (int a = 0; a < 3; ++a)
		{
			pb.mins[a] = fmins[i][a] + offsets[i][a];
			pb.maxs[a] = fmaxs[i][a] + offsets[i][a];
		}
		placed.push_back(pb);
	};
	recordPlaced(0);

	const float p0Cx = 0.5f * (fmins[0][0] + fmaxs[0][0]) + offsets[0][0];
	const float p0Cy = 0.5f * (fmins[0][1] + fmaxs[0][1]) + offsets[0][1];
	float colMinZ = fmins[0][2] + offsets[0][2];
	float shipMaxX = fmaxs[0][0] + offsets[0][0];
	float shipMinY = fmins[0][1] + offsets[0][1];

	const size_t deckCount = opt.isHub
		? std::min(parts.size(), opt.hubDeckCount > 0 ? opt.hubDeckCount : parts.size())
		: parts.size();

	// Vertical Z-stack for ship decks / campaign parts with full-bounds non-overlap guarantee.
	float colCenterX = p0Cx;
	float colCenterY = p0Cy;
	float colMaxX = shipMaxX;
	for (size_t i = 1; i < deckCount; ++i)
	{
		if (parts[i].hasExplicitOffset)
		{
			offsets[i] = { parts[i].offset[0], parts[i].offset[1], parts[i].offset[2] };
		}
		else
		{
			const float h = fmaxs[i][2] - fmins[i][2];
			const float cx = 0.5f * (fmins[i][0] + fmaxs[i][0]);
			const float cy = 0.5f * (fmins[i][1] + fmaxs[i][1]);

			std::array<float, 3> preferred;
			if (colMinZ - kPartPad - h < -24000.0f)
			{
				const float startX = colMaxX + kPartPad;
				preferred = {
					startX - fmins[i][0],
					ClampOffsetForAxis(fmins[i][1], fmaxs[i][1], colCenterY - cy),
					(fmaxs[0][2] + offsets[0][2]) - fmaxs[i][2]
				};
			}
			else
			{
				preferred = {
					ClampOffsetForAxis(fmins[i][0], fmaxs[i][0], colCenterX - cx),
					ClampOffsetForAxis(fmins[i][1], fmaxs[i][1], colCenterY - cy),
					(colMinZ - kPartPad) - fmaxs[i][2]
				};
			}

			if (!FindNonOverlappingOffset(fmins[i].data(), fmaxs[i].data(), preferred, placed, kPartPad, offsets[i]))
			{
				err = "StitchLevelSources: failed to place part '" + parts[i].mapName +
					  "' without 3D overlap inside +/-63500";
				return false;
			}
			colMinZ = std::min(colMinZ, fmins[i][2] + offsets[i][2]);
			colMaxX = std::max(colMaxX, fmaxs[i][0] + offsets[i][0]);
			shipMaxX = std::max(shipMaxX, fmaxs[i][0] + offsets[i][0]);
			shipMinY = std::min(shipMinY, fmins[i][1] + offsets[i][1]);
		}
		recordPlaced(i);
	}

	// Remaining hub annexes (holodecks, brig, training rooms): pack in a compact 2D XY grid beside the ship.
	if (opt.isHub && deckCount < parts.size())
	{
		const size_t extraCount = parts.size() - deckCount;
		const size_t cols = std::max<size_t>(1, (size_t)std::ceil(std::sqrt((double)extraCount)));
		float curX = shipMaxX + kPartPad * 2.0f;
		float curY = shipMinY;
		float rowMaxY = curY;
		const float startX = curX;
		const float baseZ = fmins[0][2] + offsets[0][2];

		for (size_t k = 0; k < extraCount; ++k)
		{
			const size_t i = deckCount + k;
			if (parts[i].hasExplicitOffset)
			{
				offsets[i] = { parts[i].offset[0], parts[i].offset[1], parts[i].offset[2] };
			}
			else
			{
				if (k > 0 && (k % cols) == 0)
				{
					curX = startX;
					curY = rowMaxY + kPartPad;
					rowMaxY = curY;
				}
				const std::array<float, 3> preferred = {
					curX - fmins[i][0],
					curY - fmins[i][1],
					baseZ - fmins[i][2]
				};
				if (!FindNonOverlappingOffset(fmins[i].data(), fmaxs[i].data(), preferred, placed, kPartPad, offsets[i]))
				{
					err = "StitchLevelSources: failed to place hub annex '" + parts[i].mapName +
						  "' without 3D overlap inside +/-63500";
					return false;
				}
				curX = fmaxs[i][0] + offsets[i][0] + kPartPad;
				rowMaxY = std::max(rowMaxY, fmaxs[i][1] + offsets[i][1]);
			}
			recordPlaced(i);
		}
	}

	out.info = partSrcs[0]->info;
	df3convert::ModelBrushRange worldModel;
	for (int a = 0; a < 3; ++a)
	{
		worldModel.mins[a] = std::numeric_limits<float>::max();
		worldModel.maxs[a] = -std::numeric_limits<float>::max();
	}
	out.models.push_back(worldModel);

	// Key materials on (lowercase name, isNoDraw) so SURF_NODRAW brushes never hide visible meshes (PLAY-02).
	std::map<std::pair<std::string, bool>, uint32_t> matLookup;
	std::ostringstream entOut;
	uint32_t areaBase = 0;
	uint32_t clusterBase = 0;

	std::vector<std::vector<uint32_t>> matRemap(parts.size());
	std::vector<std::vector<uint32_t>> shiftedPlaneMap(parts.size());
	std::vector<std::vector<uint32_t>> unshiftedPlaneMap(parts.size());

	constexpr uint32_t kInvalidPlane = std::numeric_limits<uint32_t>::max();
	auto getMappedPlane = [&](size_t pi, uint32_t localIdx, bool unshifted) -> uint32_t {
		const auto& src = *partSrcs[pi];
		if (localIdx >= src.planes.size())
			return localIdx;
		auto& pmap = unshifted ? unshiftedPlaneMap[pi] : shiftedPlaneMap[pi];
		if (pmap[localIdx] != kInvalidPlane)
			return pmap[localIdx];
		auto pl = src.planes[localIdx];
		if (!unshifted)
		{
			const float* off = offsets[pi].data();
			pl.dist += pl.normal[0] * off[0] + pl.normal[1] * off[1] + pl.normal[2] * off[2];
		}
		const uint32_t outIdx = (uint32_t)out.planes.size();
		out.planes.push_back(pl);
		pmap[localIdx] = outIdx;
		return outIdx;
	};

	auto emitBrushWithSides = [&](size_t pi, dfw::ColBrush b, bool unshifted) {
		const auto& src = *partSrcs[pi];
		const float* off = offsets[pi].data();
		const uint32_t newFirstSide = (uint32_t)out.brushSides.size();
		for (uint32_t si = 0; si < b.sideCount && (b.firstSide + si) < src.brushSides.size(); ++si)
		{
			auto bs = src.brushSides[b.firstSide + si];
			bs.planeNum = getMappedPlane(pi, bs.planeNum, unshifted);
			if (bs.materialIdx < matRemap[pi].size())
				bs.materialIdx = matRemap[pi][bs.materialIdx];
			out.brushSides.push_back(bs);
		}
		b.firstSide = newFirstSide;
		if (!unshifted)
		{
			for (int a = 0; a < 3; ++a)
			{
				b.mins[a] += off[a];
				b.maxs[a] += off[a];
			}
		}
		out.brushes.push_back(b);
	};

	// Pass 1: accumulate world brushes first so model 0's [firstBrush, brushCount) is contiguous.
	for (size_t pi = 0; pi < parts.size(); ++pi)
	{
		const auto& src = *partSrcs[pi];
		const float* off = offsets[pi].data();

		matRemap[pi].resize(src.materials.size());
		for (size_t mi = 0; mi < src.materials.size(); ++mi)
		{
			const bool isNoDraw = (src.materials[mi].surfaceFlags & SURF_NODRAW) != 0;
			const auto key = std::make_pair(Lower(src.materials[mi].name), isNoDraw);
			auto it = matLookup.find(key);
			if (it == matLookup.end())
			{
				const uint32_t idx = (uint32_t)out.materials.size();
				matLookup[key] = idx;
				out.materials.push_back(src.materials[mi]);
				matRemap[pi][mi] = idx;
			}
			else
			{
				matRemap[pi][mi] = it->second;
			}
		}

		shiftedPlaneMap[pi].assign(src.planes.size(), kInvalidPlane);
		unshiftedPlaneMap[pi].assign(src.planes.size(), kInvalidPlane);

		if (!src.models.empty())
		{
			const auto& wm = src.models[0];
			for (uint32_t bi = 0; bi < wm.brushCount && (wm.firstBrush + bi) < src.brushes.size(); ++bi)
				emitBrushWithSides(pi, src.brushes[wm.firstBrush + bi], false);
			out.models[0].contents |= wm.contents;
			for (int a = 0; a < 3; ++a)
			{
				out.models[0].mins[a] = std::min(out.models[0].mins[a], wm.mins[a] + off[a]);
				out.models[0].maxs[a] = std::max(out.models[0].maxs[a], wm.maxs[a] + off[a]);
			}
		}
	}
	out.models[0].firstBrush = 0;
	out.models[0].brushCount = (uint32_t)out.brushes.size();

	// Pass 2: inline submodels (*1..*N), meshes, lights, fogs, areas, and entities.
	uint32_t seamlessLinks = 0;
	std::vector<StitchPartPlacement> placements;
	placements.reserve(parts.size());
	std::vector<uint32_t> partClusterBases(parts.size(), 0);
	std::vector<uint32_t> partClusterCounts(parts.size(), 0);

	for (size_t pi = 0; pi < parts.size(); ++pi)
	{
		const auto& src = *partSrcs[pi];
		const float* off = offsets[pi].data();
		const uint32_t subModelOffset = (uint32_t)out.models.size() - 1u;
		const uint32_t fogBase = (uint32_t)out.fogs.size();

		if (!out.hasSky && src.hasSky)
		{
			out.hasSky = true;
			out.sky = src.sky;
		}

		for (size_t mi = 1; mi < src.models.size(); ++mi)
		{
			const bool hasOrig = submodelHasOrigin[pi][mi];
			auto m = src.models[mi];
			const uint32_t newFirstBrush = (uint32_t)out.brushes.size();
			for (uint32_t bi = 0; bi < m.brushCount && (m.firstBrush + bi) < src.brushes.size(); ++bi)
				emitBrushWithSides(pi, src.brushes[m.firstBrush + bi], hasOrig);
			m.firstBrush = newFirstBrush;
			if (!hasOrig)
			{
				for (int a = 0; a < 3; ++a)
				{
					m.mins[a] += off[a];
					m.maxs[a] += off[a];
				}
			}
			out.models.push_back(m);
		}

		// Coalesce retail per-lightmap-page mesh fragments by (modelIdx, material, flags, fog, attrMask)
		// so Blender welds real seams between adjacent surfaces and unwraps ~10x faster with cleaner UV1.
		using MergeKey = std::tuple<uint32_t, uint32_t, std::string, uint32_t, uint32_t, int32_t, uint32_t>;
		std::map<MergeKey, size_t> mergedIdx;
		for (auto mesh : src.meshes)
		{
			if (mesh.positions.empty() || mesh.indices.empty())
				continue;
			const uint32_t origModelIdx = mesh.modelIdx;
			const bool meshHasOrig = (origModelIdx > 0 && origModelIdx < submodelHasOrigin[pi].size() &&
									  submodelHasOrigin[pi][origModelIdx]);
			if (mesh.modelIdx > 0)
				mesh.modelIdx += subModelOffset;
			if (mesh.fogNum >= 0)
				mesh.fogNum += (int32_t)fogBase;
			// Clear retail lightmap pages & stale tangents so Blender UV1 + df3convert rebuild clean data.
			mesh.lightmapNum = dfw::kLightmapNone;
			mesh.uv1.clear();
			mesh.tangents.clear();
			mesh.attrBits &= ~(dfw::kAttrUv1 | dfw::kAttrTangent);

			const size_t nv = mesh.positions.size() / 3;
			const bool hasN = (mesh.normals.size() == nv * 3);
			const bool hasU0 = (mesh.uv0.size() == nv * 2);
			const bool hasU2 = (mesh.uv2.size() == nv * 2);
			const bool hasC = (mesh.colors.size() == nv * 4);
			const uint32_t mask = (hasN ? 1u : 0u) | (hasU0 ? 2u : 0u) | (hasU2 ? 4u : 0u) | (hasC ? 8u : 0u);
			const MergeKey key{ mesh.modelIdx, mesh.regionIdx, Lower(mesh.material),
								mesh.surfaceFlags, mesh.contentFlags, mesh.fogNum, mask };

			auto it = mergedIdx.find(key);
			if (it == mergedIdx.end())
			{
				mesh.name = "p" + std::to_string(pi) + "_m" + std::to_string(mesh.modelIdx) + "_" + std::to_string(mergedIdx.size());
				if (!meshHasOrig)
				{
					for (size_t vi = 0; vi + 2 < mesh.positions.size(); vi += 3)
					{
						mesh.positions[vi + 0] += off[0];
						mesh.positions[vi + 1] += off[1];
						mesh.positions[vi + 2] += off[2];
					}
				}
				mergedIdx.emplace(key, out.meshes.size());
				out.meshes.push_back(std::move(mesh));
			}
			else
			{
				auto& dst = out.meshes[it->second];
				const uint32_t baseV = (uint32_t)(dst.positions.size() / 3);
				dst.positions.reserve(dst.positions.size() + mesh.positions.size());
				for (size_t vi = 0; vi + 2 < mesh.positions.size(); vi += 3)
				{
					dst.positions.push_back(mesh.positions[vi + 0] + (meshHasOrig ? 0.0f : off[0]));
					dst.positions.push_back(mesh.positions[vi + 1] + (meshHasOrig ? 0.0f : off[1]));
					dst.positions.push_back(mesh.positions[vi + 2] + (meshHasOrig ? 0.0f : off[2]));
				}
				if (hasN) dst.normals.insert(dst.normals.end(), mesh.normals.begin(), mesh.normals.end());
				if (hasU0) dst.uv0.insert(dst.uv0.end(), mesh.uv0.begin(), mesh.uv0.end());
				if (hasU2) dst.uv2.insert(dst.uv2.end(), mesh.uv2.begin(), mesh.uv2.end());
				if (hasC) dst.colors.insert(dst.colors.end(), mesh.colors.begin(), mesh.colors.end());
				dst.indices.reserve(dst.indices.size() + mesh.indices.size());
				for (uint32_t idx : mesh.indices)
					dst.indices.push_back(baseV + idx);
			}
		}

		for (auto cm : src.extraColMeshes)
		{
			const uint32_t origModelIdx = cm.modelIdx;
			const bool cmHasOrig = (origModelIdx > 0 && origModelIdx < submodelHasOrigin[pi].size() &&
									submodelHasOrigin[pi][origModelIdx]);
			if (cm.modelIdx > 0) cm.modelIdx += subModelOffset;
			if (cm.materialIdx < matRemap[pi].size()) cm.materialIdx = matRemap[pi][cm.materialIdx];
			if (!cmHasOrig)
			{
				for (size_t vi = 0; vi + 2 < cm.vertices.size(); vi += 3)
				{
					cm.vertices[vi + 0] += off[0];
					cm.vertices[vi + 1] += off[1];
					cm.vertices[vi + 2] += off[2];
				}
			}
			out.extraColMeshes.push_back(std::move(cm));
		}

		for (auto l : src.lights)
		{
			if (l.type == dfw::LightType::Directional)
			{
				const bool dupSun = std::any_of(out.lights.begin(), out.lights.end(), [&](const dfw::Light& cur) {
					return cur.type == dfw::LightType::Directional &&
						   std::fabs(cur.direction[0] - l.direction[0]) < 1e-3f &&
						   std::fabs(cur.direction[1] - l.direction[1]) < 1e-3f &&
						   std::fabs(cur.direction[2] - l.direction[2]) < 1e-3f &&
						   std::fabs(cur.intensity - l.intensity) < 1e-2f;
				});
				if (dupSun)
					continue;
			}
			else
			{
				l.position[0] += off[0];
				l.position[1] += off[1];
				l.position[2] += off[2];
			}
			out.lights.push_back(std::move(l));
		}

		for (auto f : src.fogs)
		{
			for (int a = 0; a < 3; ++a)
			{
				f.mins[a] += off[a];
				f.maxs[a] += off[a];
			}
			if (f.hasSurface)
				f.surfacePlane[3] += f.surfacePlane[0] * off[0] + f.surfacePlane[1] * off[1] + f.surfacePlane[2] * off[2];
			out.fogs.push_back(std::move(f));
		}

		for (auto fl : src.flares)
		{
			for (int a = 0; a < 3; ++a)
				fl.origin[a] += off[a];
			out.flares.push_back(std::move(fl));
		}

		uint32_t maxArea = 0;
		uint32_t maxCluster = 0;
		bool hasCluster = false;
		for (auto ac : src.areaCells)
		{
			for (int a = 0; a < 3; ++a)
			{
				ac.mins[a] += off[a];
				ac.maxs[a] += off[a];
			}
			if (ac.area >= 0)
			{
				maxArea = std::max(maxArea, (uint32_t)ac.area);
				ac.area += (int32_t)areaBase;
			}
			if (ac.cluster >= 0)
			{
				hasCluster = true;
				maxCluster = std::max(maxCluster, (uint32_t)ac.cluster);
				ac.cluster += (int32_t)clusterBase;
			}
			out.areaCells.push_back(ac);
		}
		partClusterBases[pi] = clusterBase;
		const uint32_t partClusters = std::max(src.vis.numClusters, hasCluster ? (maxCluster + 1u) : 1u);
		partClusterCounts[pi] = partClusters;
		areaBase += maxArea + 1u;
		clusterBase += partClusters;

		const std::string prefix = (pi == 0) ? "" : ("s" + std::to_string(pi) + "_");
		const std::string mapId = StitchMapId(parts[pi].mapName);
		const auto& ents = partEnts[pi];

		float localSpawn[3] = { 0.0f, 0.0f, 0.0f };
		float spawnAngle = 0.0f;
		FindPartSpawn(ents, pmins[pi].data(), pmaxs[pi].data(), localSpawn, spawnAngle);
		const float worldSpawn[3] = { localSpawn[0] + off[0], localSpawn[1] + off[1], localSpawn[2] + off[2] };

		StitchPartPlacement place;
		place.index = (uint32_t)pi;
		place.mapName = parts[pi].mapName;
		place.cleanName = mapId;
		place.prefix = prefix;
		place.scale = parts[pi].scale;
		for (int a = 0; a < 3; ++a)
		{
			place.offset[a] = off[a];
			place.playableMins[a] = pmins[pi][a] + off[a];
			place.playableMaxs[a] = pmaxs[pi][a] + off[a];
			place.entryOrigin[a] = worldSpawn[a];
		}
		place.entryAngle = spawnAngle;
		placements.push_back(place);

		char angBuf[32];
		std::snprintf(angBuf, sizeof(angBuf), "%.6g", spawnAngle);

		// Entity #0 MUST be worldspawn (G_SpawnEntities rejects any entity before worldspawn).
		if (pi == 0)
		{
			for (const auto& e : ents)
			{
				if (Lower(e.Get("classname")) == "worldspawn")
				{
					EmitEnt(entOut, e);
					break;
				}
			}
		}

		// Emit seamless arrival markers for every part:
		//   stitch_map_<mapId>  (resolved directly by TriggerChangeLevel::ChangeLevel)
		//   s<pi>_entry_spawn   (resolved by Turbolift / stitch_goto_s<pi>)
		//   s<pi>_spawn         (named info_player_start for "map <world>$s<pi>_spawn")
		{
			const float partFullMin[3] = { fmins[pi][0] + off[0], fmins[pi][1] + off[1], fmins[pi][2] + off[2] };
			const float partFullMax[3] = { fmaxs[pi][0] + off[0], fmaxs[pi][1] + off[1], fmaxs[pi][2] + off[2] };

			EntKV destMap;
			destMap.Set("classname", "func_teleportdest");
			destMap.Set("targetname", "stitch_map_" + mapId);
			destMap.Set("origin", FmtVec3(worldSpawn));
			destMap.Set("angle", angBuf);
			destMap.Set("stitch_part", std::to_string(pi));
			destMap.Set("stitch_mins", FmtVec3(partFullMin));
			destMap.Set("stitch_maxs", FmtVec3(partFullMax));
			EmitEnt(entOut, destMap);

			EntKV destIdx;
			destIdx.Set("classname", "func_teleportdest");
			destIdx.Set("targetname", "s" + std::to_string(pi) + "_entry_spawn");
			destIdx.Set("origin", FmtVec3(worldSpawn));
			destIdx.Set("angle", angBuf);
			EmitEnt(entOut, destIdx);

			EntKV namedStart;
			namedStart.Set("classname", "info_player_start");
			namedStart.Set("targetname", "s" + std::to_string(pi) + "_spawn");
			namedStart.Set("origin", FmtVec3(worldSpawn));
			namedStart.Set("angle", angBuf);
			EmitEnt(entOut, namedStart);
		}

		for (auto e : ents)
		{
			const std::string cn = Lower(e.Get("classname"));
			if (cn.empty() || cn == "worldspawn") continue;
			if (e.Has("origin"))
				e.Set("origin", ShiftVec3Str(e.Get("origin"), off));
			const std::string mdl = e.Get("model");
			if (mdl.size() >= 2 && mdl[0] == '*')
			{
				const long idx = std::strtol(mdl.c_str() + 1, nullptr, 10);
				if (idx > 0)
					e.Set("model", "*" + std::to_string(idx + (long)subModelOffset));
			}
			if (!prefix.empty())
			{
				PrefixIfLocal(e, "targetname", prefix, extraAllowlist, false);
				PrefixIfLocal(e, "target", prefix, extraAllowlist, false);
				PrefixIfLocal(e, "killtarget", prefix, extraAllowlist, false);
				PrefixIfLocal(e, "thread", prefix, extraAllowlist, true);
				PrefixIfLocal(e, "killthread", prefix, extraAllowlist, true);
				PrefixIfLocal(e, "usethread", prefix, extraAllowlist, true);
				PrefixIfLocal(e, "spawnthread", prefix, extraAllowlist, true);
				PrefixIfLocal(e, "changethread", prefix, extraAllowlist, true);
				PrefixIfLocal(e, "pickup_thread", prefix, extraAllowlist, true);
				PrefixIfLocal(e, "endthread", prefix, extraAllowlist, true);
				PrefixIfLocal(e, "skipthread", prefix, extraAllowlist, true);
			}
			if (cn == "info_player_start" && pi > 0)
			{
				// Secondary starts always carry a targetname so default load uses part 0.
				if (!e.Has("targetname"))
					e.Set("targetname", prefix + "player_start");
				EmitEnt(entOut, e);
				continue;
			}
			if (cn == "trigger_changelevel" || cn == "target_level_change")
			{
				std::string dest = CleanMapKey(e.Has("map") ? e.Get("map") : e.Get("mapname"));
				if (dest == "brig" && partByMap.count("_brig"))
					dest = "_brig";
				if (cn == "target_level_change")
					e.Set("classname", "trigger_changelevel");
				auto it = partByMap.find(dest);
				if (it != partByMap.end())
				{
					if (!dest.empty())
						e.Set("map", dest);
					if (it->second != pi)
						seamlessLinks++;
				}
				else
				{
					auto rIt = externalRedirects.find(dest);
					if (rIt != externalRedirects.end() && !rIt->second.empty())
						e.Set("map", rIt->second);
					else if (!dest.empty())
						e.Set("map", dest);
				}
			}
			EmitEnt(entOut, e);
		}
	}

	out.areaCount = std::max<uint32_t>(1u, areaBase);
	out.entities = entOut.str();

	// Build block-diagonal PVS matrix so each stitched part retains its native room culling
	// and never leaks geometry or entities into other decks/sections across windows.
	out.vis = dfw::VisData{};
	const uint32_t totalClusters = clusterBase;
	const uint32_t rowBytes = (totalClusters + 7u) / 8u;
	if (totalClusters > 0 && totalClusters <= dfw::kMaxVisClusters &&
		(uint64_t)totalClusters * (uint64_t)rowBytes <= dfw::kMaxVisBytes)
	{
		out.vis.numClusters = totalClusters;
		out.vis.rowBytes = rowBytes;
		out.vis.bits.assign((size_t)totalClusters * (size_t)rowBytes, 0u);
		auto setBit = [&](uint32_t row, uint32_t col) {
			out.vis.bits[(size_t)row * (size_t)rowBytes + (col >> 3)] |= (uint8_t)(1u << (col & 7u));
		};
		for (size_t pi = 0; pi < parts.size(); ++pi)
		{
			const auto& srcVis = parts[pi].src.vis;
			const uint32_t base = partClusterBases[pi];
			const uint32_t cnt = partClusterCounts[pi];
			const bool hasSrcVis = (srcVis.numClusters > 0 && srcVis.rowBytes > 0 &&
									srcVis.bits.size() >= (size_t)srcVis.numClusters * (size_t)srcVis.rowBytes);
			for (uint32_t c = 0; c < cnt; ++c)
			{
				const uint32_t dstRow = base + c;
				setBit(dstRow, dstRow);
				if (hasSrcVis && c < srcVis.numClusters)
				{
					const uint32_t lim = std::min(cnt, srcVis.numClusters);
					const uint8_t* srcRow = srcVis.bits.data() + (size_t)c * (size_t)srcVis.rowBytes;
					for (uint32_t d = 0; d < lim; ++d)
					{
						if (srcRow[d >> 3] & (1u << (d & 7u)))
							setBit(dstRow, base + d);
					}
				}
				else
				{
					for (uint32_t d = 0; d < cnt; ++d)
						setBit(dstRow, base + d);
				}
			}
		}
	}

	if (stats)
	{
		stats->partsMerged = (uint32_t)parts.size();
		stats->totalMeshes = (uint32_t)out.meshes.size();
		stats->totalModels = (uint32_t)out.models.size();
		stats->totalBrushes = (uint32_t)out.brushes.size();
		stats->seamlessLinks = seamlessLinks;
		stats->placements = std::move(placements);
	}
	return true;
}

} // namespace df3migrate
