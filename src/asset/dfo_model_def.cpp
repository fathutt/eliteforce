/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "src/asset/dfo_model_def.h"

#include "src/core/dfscript.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <set>

namespace dfo_model
{
namespace
{

std::string ToLower(std::string s)
{
	for (char& c : s)
		c = (c == '\\') ? '/' : (char)std::tolower((unsigned char)c);
	return s;
}

int HexDigit(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'A' && c <= 'F')
		return 10 + (c - 'A');
	if (c >= 'a' && c <= 'f')
		return 10 + (c - 'a');
	return -1;
}

bool MatchesPrefixDigits(const std::string& entryLower, const std::string& queryLower)
{
	if (entryLower.size() < queryLower.size())
		return false;
	if (entryLower.compare(0, queryLower.size(), queryLower) != 0)
		return false;
	for (size_t i = queryLower.size(); i < entryLower.size(); ++i)
	{
		if (!std::isdigit((unsigned char)entryLower[i]))
			return false;
	}
	return true;
}

uint32_t NextXorshift32(uint32_t& state)
{
	uint32_t x = state ? state : 0x9E3779B9u;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	state = x;
	return x;
}

float XorshiftUnit(uint32_t& state)
{
	return (float)(NextXorshift32(state) & 0x00FFFFFFu) / (float)0x01000000u;
}

void NormQuat(float q[4])
{
	const float len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
	if (len > 1e-8f)
	{
		const float inv = 1.0f / len;
		for (int i = 0; i < 4; ++i)
			q[i] *= inv;
	}
	else
	{
		q[0] = q[1] = q[2] = 0.0f;
		q[3] = 1.0f;
	}
}

void MulQuat(const float a[4], const float b[4], float out[4])
{
	const float ax = a[0], ay = a[1], az = a[2], aw = a[3];
	const float bx = b[0], by = b[1], bz = b[2], bw = b[3];
	out[0] = aw * bx + ax * bw + ay * bz - az * by;
	out[1] = aw * by - ax * bz + ay * bw + az * bx;
	out[2] = aw * bz + ax * by - ay * bx + az * bw;
	out[3] = aw * bw - ax * bx - ay * by - az * bz;
	NormQuat(out);
}

int ParseFrameToken(const std::string& tok, bool& outIsLast)
{
	outIsLast = false;
	const std::string low = ToLower(tok);
	if (low == "every")
		return kFrameEvery;
	if (low == "exit")
		return kFrameExit;
	if (low == "entry")
		return kFrameEntry;
	if (low == "end")
		return kFrameEnd;
	if (low == "first")
		return 0;
	if (low == "last")
	{
		outIsLast = true;
		return kFrameLastSpecial;
	}
	char* endp = nullptr;
	const long v = std::strtol(low.c_str(), &endp, 10);
	if (endp != low.c_str() && *endp == '\0')
		return (int)v;
	return 0;
}

uint32_t ParseAnimFlagToken(const std::string& tok)
{
	const std::string low = ToLower(tok);
	if (low == "deltadriven")
		return kAnimDeltaDriven;
	if (low == "default_angles")
		return kAnimDefaultAngles;
	if (low == "no_timecheck")
		return kAnimNoTimecheck;
	if (low == "crossblend")
		return kAnimCrossblend;
	return 0u;
}

uint32_t ParseSurfaceFlagToken(const std::string& tok)
{
	const std::string low = ToLower(tok);
	if (low == "nodraw")
		return kSurfNoDraw;
	if (low == "nocustomshader")
		return kSurfNoCustomShader;
	if (low == "crossfadeskins")
		return kSurfCrossfadeSkins;
	if (low == "nodamage")
		return kSurfNoDamage;
	return 0u;
}

std::vector<std::string> SplitWhitespace(const std::string& s)
{
	std::vector<std::string> out;
	size_t i = 0;
	while (i < s.size())
	{
		while (i < s.size() && std::isspace((unsigned char)s[i]))
			++i;
		if (i >= s.size())
			break;
		const size_t start = i;
		while (i < s.size() && !std::isspace((unsigned char)s[i]))
			++i;
		out.push_back(s.substr(start, i - start));
	}
	return out;
}

void ParseCommandBlock(const dfscript::Node& block, bool hasFramePrefix, std::vector<Command>& out)
{
	for (const dfscript::Node& kid : block.kids)
	{
		if (kid.bBlock || kid.items.empty())
			continue;
		Command cmd;
		size_t startIdx = 0;
		if (hasFramePrefix)
		{
			const std::string ftok = UnescapeDfscriptArg(kid.items[0].text);
			cmd.frameNum = ParseFrameToken(ftok, cmd.isLastFrame);
			startIdx = 1;
		}
		if (startIdx >= kid.items.size())
			continue;
		cmd.args.reserve(kid.items.size() - startIdx);
		for (size_t i = startIdx; i < kid.items.size(); ++i)
			cmd.args.push_back(UnescapeDfscriptArg(kid.items[i].text));
		out.push_back(std::move(cmd));
	}
}

void ComputeMeshRestBounds(const DfoAsset& dfo, float outMins[3], float outMaxs[3], bool& outValid)
{
	outValid = false;
	float mn[3] = { std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
					std::numeric_limits<float>::max() };
	float mx[3] = { std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
					std::numeric_limits<float>::lowest() };
	for (const auto& gs : dfo.geosets)
	{
		for (const auto& mesh : gs)
		{
			const size_t nv = mesh.positions.size() / 3u;
			for (size_t i = 0; i < nv; ++i)
			{
				for (int a = 0; a < 3; ++a)
				{
					const float v = mesh.positions[i * 3u + (size_t)a];
					if (v < mn[a])
						mn[a] = v;
					if (v > mx[a])
						mx[a] = v;
				}
				outValid = true;
			}
		}
	}
	if (outValid)
	{
		for (int a = 0; a < 3; ++a)
		{
			outMins[a] = mn[a];
			outMaxs[a] = mx[a];
		}
	}
}

} // namespace

// ---------------------------------------------------------------------------
// Utility functions

std::string UnescapeDfscriptArg(const std::string& s)
{
	if (s == "%00")
		return {};
	std::string out;
	out.reserve(s.size());
	for (size_t i = 0; i < s.size(); ++i)
	{
		if (s[i] == '%' && i + 2 < s.size())
		{
			const int hi = HexDigit(s[i + 1]);
			const int lo = HexDigit(s[i + 2]);
			if (hi >= 0 && lo >= 0)
			{
				const char ch = (char)((hi << 4) | lo);
				if (ch != '\0')
					out.push_back(ch);
				i += 2;
				continue;
			}
		}
		out.push_back(s[i]);
	}
	return out;
}

std::string CanonicalModelStem(const std::string& rawPath)
{
	std::string s = ToLower(rawPath);
	while (!s.empty() && std::isspace((unsigned char)s.front()))
		s.erase(s.begin());
	while (!s.empty() && std::isspace((unsigned char)s.back()))
		s.pop_back();
	if (s.empty() || s[0] == '*')
		return {};
	while (s.size() >= 2 && s[0] == '.' && s[1] == '/')
		s.erase(0, 2);
	while (!s.empty() && s[0] == '/')
		s.erase(0, 1);

	const size_t slash = s.rfind('/');
	const size_t dot = s.rfind('.');
	if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
	{
		const std::string ext = s.substr(dot);
		if (ext == ".tik" || ext == ".dfo" || ext == ".dfscript" || ext == ".ska" || ext == ".tan" || ext == ".skb" ||
			ext == ".md3" || ext == ".mdr")
			s.resize(dot);
	}
	if (s.rfind("models/", 0) == 0)
		s.replace(0, 7, "model/");
	else if (s.rfind("model/", 0) != 0)
		s = "model/" + s;
	return s;
}

// ---------------------------------------------------------------------------
// AliasList

float AliasList::NextUnit() const
{
	return XorshiftUnit(rngState_);
}

bool AliasList::Add(const std::string& alias, const std::string& realName, const std::string& params)
{
	if (alias.empty() || realName.empty())
		return false;

	const std::string aliasLow = ToLower(alias);
	AliasEntry* target = nullptr;
	for (auto& e : entries_)
	{
		if (ToLower(e.alias) == aliasLow)
		{
			target = &e;
			break;
		}
	}
	if (!target)
	{
		entries_.push_back(AliasEntry{});
		target = &entries_.back();
	}

	target->alias = alias;
	target->realName = realName;
	target->animName.clear();
	target->weight = 1.0f;
	target->loopAnim = false;
	target->globalFlag = false;
	target->stopFlag = false;
	target->timeoutSec = 0.0f;
	target->maxUse = 0;

	const auto toks = SplitWhitespace(params);
	for (size_t i = 0; i < toks.size(); ++i)
	{
		const std::string k = ToLower(toks[i]);
		if (k == "weight" && i + 1 < toks.size())
		{
			const float w = std::strtof(toks[++i].c_str(), nullptr);
			if (std::isfinite(w) && w > 0.0f)
				target->weight = w;
		}
		else if (k == "stop")
		{
			target->stopFlag = true;
		}
		else if (k == "global")
		{
			target->globalFlag = true;
		}
		else if (k == "timeout" && i + 1 < toks.size())
		{
			const float t = std::strtof(toks[++i].c_str(), nullptr);
			if (std::isfinite(t) && t >= 0.0f)
				target->timeoutSec = t;
		}
		else if ((k == "maxuse" || k == "maximum_use") && i + 1 < toks.size())
		{
			target->maxUse = std::max(0, (int)std::strtol(toks[++i].c_str(), nullptr, 10));
		}
		else if (k == "anim" && i + 1 < toks.size())
		{
			target->animName = toks[++i];
		}
		else if (k == "loop")
		{
			target->loopAnim = true;
		}
	}
	return true;
}

const char* AliasList::Find(const std::string& alias) const
{
	if (alias.empty())
		return nullptr;
	const std::string q = ToLower(alias);
	for (const auto& e : entries_)
	{
		if (ToLower(e.alias) == q)
			return e.realName.c_str();
	}
	return nullptr;
}

const char* AliasList::FindRandom(const std::string& alias, float u01) const
{
	if (alias.empty())
		return nullptr;
	const std::string q = ToLower(alias);
	std::vector<const AliasEntry*> matches;
	float totalWeight = 0.0f;
	for (const auto& e : entries_)
	{
		if (MatchesPrefixDigits(ToLower(e.alias), q))
		{
			matches.push_back(&e);
			totalWeight += (e.weight > 0.0f) ? e.weight : 1.0f;
		}
	}
	if (matches.empty())
		return nullptr;
	if (matches.size() == 1 || totalWeight <= 0.0f)
		return matches[0]->realName.c_str();

	const float r = std::clamp((u01 >= 0.0f) ? u01 : NextUnit(), 0.0f, 0.999999f) * totalWeight;
	float acc = 0.0f;
	for (const AliasEntry* e : matches)
	{
		acc += (e->weight > 0.0f) ? e->weight : 1.0f;
		if (r < acc)
			return e->realName.c_str();
	}
	return matches.back()->realName.c_str();
}

const char* AliasList::FindDialog(const std::string& alias, bool random, int actorNumber, int nowMs, float u01)
{
	if (alias.empty())
		return nullptr;
	const std::string q = ToLower(alias);
	std::vector<AliasEntry*> all;
	for (auto& e : entries_)
	{
		if (MatchesPrefixDigits(ToLower(e.alias), q))
			all.push_back(&e);
	}
	if (all.empty())
		return nullptr;

	auto getActorState = [&](AliasEntry& e) -> AliasActorState* {
		for (auto& a : e.actors)
			if (a.actorNumber == actorNumber)
				return &a;
		return nullptr;
	};
	auto isEligible = [&](AliasEntry& e, bool ignoreLoopFlag) -> bool {
		const bool useGlobal = e.globalFlag || actorNumber < 0;
		const AliasActorState* st = useGlobal ? nullptr : getActorState(e);
		const int times = useGlobal ? e.timesPlayed : (st ? st->timesPlayed : 0);
		const bool playedLoop = useGlobal ? e.playedThisLoop : (st ? st->playedThisLoop : false);
		const int lastMs = useGlobal ? e.lastTimePlayedMs : (st ? st->lastTimePlayedMs : 0);
		if (e.maxUse > 0 && times >= e.maxUse)
			return false;
		if (e.stopFlag && times > 0)
			return false;
		if (e.timeoutSec > 0.0f && times > 0 && nowMs > 0 && (nowMs - lastMs) < (int)(e.timeoutSec * 1000.0f))
			return false;
		if (!ignoreLoopFlag && playedLoop)
			return false;
		return true;
	};

	std::vector<AliasEntry*> pool;
	for (AliasEntry* e : all)
		if (isEligible(*e, false))
			pool.push_back(e);

	// Reset loop flags when all non-exhausted candidates have played once this cycle.
	if (pool.empty())
	{
		for (AliasEntry* e : all)
		{
			if (e->globalFlag || actorNumber < 0)
				e->playedThisLoop = false;
			else if (AliasActorState* st = getActorState(*e))
				st->playedThisLoop = false;
		}
		for (AliasEntry* e : all)
			if (isEligible(*e, true))
				pool.push_back(e);
	}
	if (pool.empty())
		return nullptr;

	AliasEntry* chosen = pool[0];
	if (random && pool.size() > 1)
	{
		float totalWeight = 0.0f;
		for (AliasEntry* e : pool)
			totalWeight += (e->weight > 0.0f) ? e->weight : 1.0f;
		const float r = std::clamp((u01 >= 0.0f) ? u01 : NextUnit(), 0.0f, 0.999999f) * totalWeight;
		float acc = 0.0f;
		chosen = pool.back();
		for (AliasEntry* e : pool)
		{
			acc += (e->weight > 0.0f) ? e->weight : 1.0f;
			if (r < acc)
			{
				chosen = e;
				break;
			}
		}
	}

	if (chosen->globalFlag || actorNumber < 0)
	{
		++chosen->timesPlayed;
		chosen->playedThisLoop = true;
		chosen->lastTimePlayedMs = nowMs;
	}
	else
	{
		AliasActorState* st = getActorState(*chosen);
		if (!st)
		{
			chosen->actors.push_back(AliasActorState{ actorNumber, 0, false, 0 });
			st = &chosen->actors.back();
		}
		++st->timesPlayed;
		st->playedThisLoop = true;
		st->lastTimePlayedMs = nowMs;
	}
	return chosen->realName.c_str();
}

const char* AliasList::FindSpecificAnim(const std::string& realName) const
{
	if (realName.empty())
		return nullptr;
	const std::string q = ToLower(realName);
	for (const auto& e : entries_)
	{
		if (ToLower(e.realName) == q && !e.animName.empty())
			return e.animName.c_str();
	}
	return nullptr;
}

bool AliasList::CheckLoopAnim(const std::string& realName) const
{
	if (realName.empty())
		return false;
	const std::string q = ToLower(realName);
	for (const auto& e : entries_)
	{
		if (ToLower(e.realName) == q)
			return e.loopAnim;
	}
	return false;
}

void AliasList::UpdateDialog(const std::string& alias, int timesPlayed, bool playedThisLoop, int lastTimePlayedMs)
{
	const std::string q = ToLower(alias);
	for (auto& e : entries_)
	{
		if (ToLower(e.alias) == q)
		{
			e.timesPlayed = timesPlayed;
			e.playedThisLoop = playedThisLoop;
			e.lastTimePlayedMs = lastTimePlayedMs;
			return;
		}
	}
}

void AliasList::AddActorDialog(const std::string& alias,
							   int actorNumber,
							   int timesPlayed,
							   bool playedThisLoop,
							   int lastTimePlayedMs)
{
	const std::string q = ToLower(alias);
	for (auto& e : entries_)
	{
		if (ToLower(e.alias) == q)
		{
			for (auto& a : e.actors)
			{
				if (a.actorNumber == actorNumber)
				{
					a.timesPlayed = timesPlayed;
					a.playedThisLoop = playedThisLoop;
					a.lastTimePlayedMs = lastTimePlayedMs;
					return;
				}
			}
			e.actors.push_back(AliasActorState{ actorNumber, timesPlayed, playedThisLoop, lastTimePlayedMs });
			return;
		}
	}
}

void AliasList::Clear()
{
	entries_.clear();
}

// ---------------------------------------------------------------------------
// ModelDef

void ModelDef::RebuildIndices()
{
	surfIndex_.clear();
	for (size_t i = 0; i < surfaces.size(); ++i)
		surfIndex_.emplace(ToLower(surfaces[i].name), (int)i);

	morphIndex_.clear();
	for (size_t i = 0; i < morphNames.size(); ++i)
		morphIndex_.emplace(ToLower(morphNames[i]), (int)i);

	exprIndex_.clear();
	for (size_t i = 0; i < expressions.size(); ++i)
		exprIndex_.emplace(ToLower(expressions[i].name), (int)i);

	tagIndex_.clear();
	extraPoints_.clear();
	for (size_t i = 0; i < skeleton.nodes.size(); ++i)
		tagIndex_.emplace(ToLower(skeleton.nodes[i].name), (int)i);
	for (size_t i = 0; i < points.size(); ++i)
	{
		const std::string key = ToLower(points[i].name);
		if (tagIndex_.find(key) == tagIndex_.end())
		{
			const int idx = (int)skeleton.nodes.size() + (int)extraPoints_.size();
			tagIndex_.emplace(key, idx);
			extraPoints_.push_back((int)i);
		}
	}

	// Build upper-body torso mask for layered Tag_OrientationEx (Bip01 Spine / Mixamo / Raven).
	torsoMask.assign(skeleton.nodes.size(), 0u);
	std::set<int> torsoRoots;
	for (size_t i = 0; i < skeleton.nodes.size(); ++i)
	{
		const std::string low = ToLower(skeleton.nodes[i].name);
		if (low == "bip01 spine" || low == "bip01 spine1" || low == "bip01 spine2" ||
			low == "spine" || low == "spine1" || low == "spine2" ||
			low == "mixamorig:spine" || low == "upper_lumbar" || low == "thoracic" || low == "torso")
			torsoRoots.insert((int)i);
	}
	if (!torsoRoots.empty())
	{
		for (int bi : skeleton.topoOrder)
		{
			if (torsoRoots.count(bi))
				torsoMask[(size_t)bi] = 1u;
			else
			{
				const int par = skeleton.nodes[(size_t)bi].parent;
				if (par >= 0 && (size_t)par < torsoMask.size() && torsoMask[(size_t)par])
					torsoMask[(size_t)bi] = 1u;
			}
		}
	}
}

int ModelDef::NumTags() const
{
	return (int)skeleton.nodes.size() + (int)extraPoints_.size();
}

void ModelDef::CalculateBounds(float entScale, float outMins[3], float outMaxs[3]) const
{
	const float s = ((entScale > 0.0f) ? entScale : 1.0f) * ((scale > 0.0f) ? scale : 1.0f);
	if (hasExplicitBounds)
	{
		for (int a = 0; a < 3; ++a)
		{
			outMins[a] = boundsMin[a] * s;
			outMaxs[a] = boundsMax[a] * s;
		}
		return;
	}
	// Fall back to first loaded clip's frame 0 bounds if available, else rest mesh bounds.
	for (const auto& a : anims)
	{
		if (a.clip && !a.clip->frameMeta.empty())
		{
			const auto& fm = a.clip->frameMeta[0];
			for (int k = 0; k < 3; ++k)
			{
				outMins[k] = fm.boundsMin[k] * s;
				outMaxs[k] = fm.boundsMax[k] * s;
			}
			return;
		}
	}
	for (int a = 0; a < 3; ++a)
	{
		outMins[a] = boundsMin[a] * s;
		outMaxs[a] = boundsMax[a] * s;
	}
}

const char* ModelDef::AnimNameForNum(int animNum) const
{
	if (animNum < 0 || animNum >= (int)anims.size())
		return nullptr;
	return anims[(size_t)animNum].alias.c_str();
}

int ModelDef::AnimNumForName(const std::string& name) const
{
	if (name.empty())
		return -1;
	const std::string q = ToLower(name);
	for (size_t i = 0; i < anims.size(); ++i)
	{
		if (ToLower(anims[i].alias) == q)
			return (int)i;
	}
	return -1;
}

int ModelDef::AnimRandom(const std::string& name, float u01) const
{
	if (name.empty())
		return -1;
	const std::string q = ToLower(name);
	std::vector<int> matches;
	float totalWeight = 0.0f;
	for (size_t i = 0; i < anims.size(); ++i)
	{
		if (MatchesPrefixDigits(ToLower(anims[i].alias), q))
		{
			matches.push_back((int)i);
			totalWeight += (anims[i].weight > 0.0f) ? anims[i].weight : 1.0f;
		}
	}
	if (matches.empty())
		return -1;
	if (matches.size() == 1 || totalWeight <= 0.0f)
		return matches[0];

	const float r = std::clamp((u01 >= 0.0f) ? u01 : XorshiftUnit(rngState_), 0.0f, 0.999999f) * totalWeight;
	float acc = 0.0f;
	for (int idx : matches)
	{
		const float w = (anims[(size_t)idx].weight > 0.0f) ? anims[(size_t)idx].weight : 1.0f;
		acc += w;
		if (r < acc)
			return idx;
	}
	return matches.back();
}

int ModelDef::AnimNumFrames(int animNum) const
{
	if (animNum < 0 || animNum >= (int)anims.size())
		return 0;
	const AnimDef& a = anims[(size_t)animNum];
	if (a.clip && a.clip->frames > 0)
		return (int)a.clip->frames;
	return std::max(1, a.fallbackNumFrames);
}

float ModelDef::AnimTime(int animNum) const
{
	if (animNum < 0 || animNum >= (int)anims.size())
		return 0.0f;
	const AnimDef& a = anims[(size_t)animNum];
	if (a.clip)
	{
		const float ft = (a.clip->fps > 0.0f) ? (1.0f / a.clip->fps) : 0.05f;
		return (float)a.clip->frames * ft;
	}
	return (float)std::max(1, a.fallbackNumFrames) * a.fallbackFrameTime;
}

uint32_t ModelDef::AnimFlags(int animNum) const
{
	if (animNum < 0 || animNum >= (int)anims.size())
		return 0u;
	return anims[(size_t)animNum].flags;
}

bool ModelDef::AnimHasCommands(int animNum, bool client) const
{
	if (animNum < 0 || animNum >= (int)anims.size())
		return false;
	const AnimDef& a = anims[(size_t)animNum];
	return client ? !a.clientCmds.empty() : !a.serverCmds.empty();
}

void ModelDef::AnimDelta(int animNum, float outDelta[3]) const
{
	outDelta[0] = outDelta[1] = outDelta[2] = 0.0f;
	if (animNum < 0 || animNum >= (int)anims.size())
		return;
	const AnimDef& a = anims[(size_t)animNum];
	if (a.clip && a.clip->hasTotalDelta)
	{
		const float s = (scale > 0.0f) ? scale : 1.0f;
		outDelta[0] = a.clip->totalDelta[0] * s;
		outDelta[1] = a.clip->totalDelta[1] * s;
		outDelta[2] = a.clip->totalDelta[2] * s;
	}
}

void ModelDef::AnimAbsoluteDelta(int animNum, float outDelta[3]) const
{
	outDelta[0] = outDelta[1] = outDelta[2] = 0.0f;
	if (animNum < 0 || animNum >= (int)anims.size())
		return;
	const AnimDef& a = anims[(size_t)animNum];
	if (!a.clip)
		return;
	const float s = (scale > 0.0f) ? scale : 1.0f;
	if (!a.clip->frameMeta.empty())
	{
		for (const auto& fm : a.clip->frameMeta)
		{
			outDelta[0] += std::fabs(fm.delta[0]) * s;
			outDelta[1] += std::fabs(fm.delta[1]) * s;
			outDelta[2] += std::fabs(fm.delta[2]) * s;
		}
		return;
	}
	if (a.clip->hasTotalDelta)
	{
		outDelta[0] = std::fabs(a.clip->totalDelta[0]) * s;
		outDelta[1] = std::fabs(a.clip->totalDelta[1]) * s;
		outDelta[2] = std::fabs(a.clip->totalDelta[2]) * s;
	}
}

void ModelDef::CollectInitCommands(bool client, std::vector<const Command*>& out) const
{
	out.clear();
	const auto& src = client ? initClientCmds : initServerCmds;
	out.reserve(src.size());
	for (const auto& c : src)
		out.push_back(&c);
}

void ModelDef::CollectFrameCommands(int animNum, int frameNum, bool client, std::vector<const Command*>& out) const
{
	out.clear();
	if (animNum < 0 || animNum >= (int)anims.size())
		return;
	const AnimDef& a = anims[(size_t)animNum];
	const auto& src = client ? a.clientCmds : a.serverCmds;
	const int lastFrame = std::max(0, AnimNumFrames(animNum) - 1);
	for (const auto& c : src)
	{
		const int resolved = c.isLastFrame ? lastFrame : c.frameNum;
		if (frameNum >= 0)
		{
			if (resolved == frameNum || resolved == kFrameEvery)
				out.push_back(&c);
		}
		else if (resolved == frameNum)
		{
			out.push_back(&c);
		}
	}
}

void ModelDef::FrameDelta(int animNum, int frameNum, float outDelta[3]) const
{
	outDelta[0] = outDelta[1] = outDelta[2] = 0.0f;
	if (animNum < 0 || animNum >= (int)anims.size())
		return;
	const AnimDef& a = anims[(size_t)animNum];
	if (!a.clip || a.clip->frameMeta.empty())
		return;
	const int idx = std::clamp(frameNum, 0, (int)a.clip->frameMeta.size() - 1);
	const float s = (scale > 0.0f) ? scale : 1.0f;
	outDelta[0] = a.clip->frameMeta[(size_t)idx].delta[0] * s;
	outDelta[1] = a.clip->frameMeta[(size_t)idx].delta[1] * s;
	outDelta[2] = a.clip->frameMeta[(size_t)idx].delta[2] * s;
}

float ModelDef::FrameTime(int animNum, int /*frameNum*/) const
{
	if (animNum < 0 || animNum >= (int)anims.size())
		return 0.05f;
	const AnimDef& a = anims[(size_t)animNum];
	if (a.clip && a.clip->fps > 0.0f)
		return 1.0f / a.clip->fps;
	return a.fallbackFrameTime;
}

void ModelDef::FrameBounds(int animNum, int frameNum, float entScale, float outMins[3], float outMaxs[3]) const
{
	const float s = ((entScale > 0.0f) ? entScale : 1.0f) * ((scale > 0.0f) ? scale : 1.0f);
	if (animNum >= 0 && animNum < (int)anims.size())
	{
		const AnimDef& a = anims[(size_t)animNum];
		if (a.clip && !a.clip->frameMeta.empty())
		{
			const int idx = std::clamp(frameNum, 0, (int)a.clip->frameMeta.size() - 1);
			const auto& fm = a.clip->frameMeta[(size_t)idx];
			for (int k = 0; k < 3; ++k)
			{
				outMins[k] = fm.boundsMin[k] * s;
				outMaxs[k] = fm.boundsMax[k] * s;
			}
			return;
		}
	}
	CalculateBounds(entScale, outMins, outMaxs);
}

int ModelDef::SurfaceNameToNum(const std::string& name) const
{
	auto it = surfIndex_.find(ToLower(name));
	return (it != surfIndex_.end()) ? it->second : -1;
}

const char* ModelDef::SurfaceNumToName(int surfNum) const
{
	if (surfNum < 0 || surfNum >= (int)surfaces.size())
		return nullptr;
	return surfaces[(size_t)surfNum].name.c_str();
}

uint32_t ModelDef::SurfaceFlags(int surfNum) const
{
	if (surfNum < 0 || surfNum >= (int)surfaces.size())
		return 0u;
	return surfaces[(size_t)surfNum].flags;
}

int ModelDef::SurfaceNumSkins(int surfNum) const
{
	if (surfNum < 0 || surfNum >= (int)surfaces.size())
		return 0;
	return surfaces[(size_t)surfNum].numSkins;
}

int ModelDef::MorphNumForName(const std::string& name) const
{
	auto it = morphIndex_.find(ToLower(name));
	return (it != morphIndex_.end()) ? it->second : -1;
}

const char* ModelDef::MorphNameForNum(int morphNum) const
{
	if (morphNum < 0 || morphNum >= (int)morphNames.size())
		return nullptr;
	return morphNames[(size_t)morphNum].c_str();
}

const ExpressionDef* ModelDef::FindExpression(const std::string& name) const
{
	auto it = exprIndex_.find(ToLower(name));
	return (it != exprIndex_.end()) ? &expressions[(size_t)it->second] : nullptr;
}

int ModelDef::TagNumForName(const std::string& name) const
{
	auto it = tagIndex_.find(ToLower(name));
	return (it != tagIndex_.end()) ? it->second : -1;
}

const char* ModelDef::TagNameForNum(int tagNum) const
{
	if (tagNum < 0)
		return nullptr;
	if (tagNum < (int)skeleton.nodes.size())
		return skeleton.nodes[(size_t)tagNum].name.c_str();
	const int extra = tagNum - (int)skeleton.nodes.size();
	if (extra >= 0 && extra < (int)extraPoints_.size())
		return points[(size_t)extraPoints_[(size_t)extra]].name.c_str();
	return nullptr;
}

int ModelDef::BoneGetParentNum(int boneNum) const
{
	if (boneNum < 0)
		return -1;
	if (boneNum < (int)skeleton.nodes.size())
		return skeleton.nodes[(size_t)boneNum].parent;
	const int extra = boneNum - (int)skeleton.nodes.size();
	if (extra >= 0 && extra < (int)extraPoints_.size())
		return points[(size_t)extraPoints_[(size_t)extra]].node;
	return -1;
}

bool ModelDef::HasTorsoMask() const
{
	return !torsoMask.empty() &&
		   std::any_of(torsoMask.begin(), torsoMask.end(), [](uint8_t v) { return v != 0; });
}

bool ModelDef::EvaluateLocalPoseFractional(int animNum,
										   float timeSec,
										   std::vector<dfo_anim::BonePose>& outLocal,
										   bool loop,
										   bool useLegs,
										   bool useTorso,
										   int torsoAnim,
										   float torsoTimeSec,
										   bool torsoLoop,
										   const BoneOverride* overrides,
										   int numOverrides) const
{
	if (skeleton.nodes.empty())
		return false;

	dfo_anim::FillRestPose(skeleton, outLocal);

	if (useLegs && animNum >= 0 && animNum < (int)anims.size())
	{
		const AnimDef& a = anims[(size_t)animNum];
		if (a.clip)
			dfo_anim::SampleClip(*a.clip, a.binding, skeleton, timeSec, outLocal, loop, nullptr);
	}

	if (useTorso && torsoAnim >= 0 && torsoAnim < (int)anims.size())
	{
		const AnimDef& ta = anims[(size_t)torsoAnim];
		if (ta.clip)
		{
			const std::vector<uint8_t>* mask = (useLegs && HasTorsoMask()) ? &torsoMask : nullptr;
			dfo_anim::SampleClip(*ta.clip, ta.binding, skeleton, torsoTimeSec, outLocal, torsoLoop, mask);
		}
	}

	if (overrides && numOverrides > 0)
	{
		const size_t nb = skeleton.nodes.size();
		std::vector<float> worldQ(nb * 4u, 0.0f);
		auto recomputeWorldQ = [&]() {
			for (int idx : skeleton.topoOrder)
			{
				const size_t i = (size_t)idx;
				const int par = skeleton.nodes[i].parent;
				if (par >= 0 && (size_t)par < nb)
					MulQuat(&worldQ[(size_t)par * 4u], outLocal[i].q, &worldQ[i * 4u]);
				else
				{
					std::memcpy(&worldQ[i * 4u], outLocal[i].q, sizeof(float) * 4u);
					NormQuat(&worldQ[i * 4u]);
				}
			}
		};
		recomputeWorldQ();

		for (int i = 0; i < numOverrides; ++i)
		{
			const int bi = overrides[i].boneIndex;
			if (bi < 0 || bi >= (int)outLocal.size())
				continue;
			float qOver[4];
			if (overrides[i].hasAngles)
			{
				const float degToRad = 3.14159265358979323846f / 180.0f;
				const float hx = overrides[i].anglesDeg[2] * degToRad * 0.5f;
				const float hy = overrides[i].anglesDeg[0] * degToRad * 0.5f;
				const float hz = overrides[i].anglesDeg[1] * degToRad * 0.5f;
				const float cx = std::cos(hx), sx = std::sin(hx);
				const float cy = std::cos(hy), sy = std::sin(hy);
				const float cz = std::cos(hz), sz = std::sin(hz);
				qOver[0] = sx * cy * cz - cx * sy * sz;
				qOver[1] = cx * sy * cz + sx * cy * sz;
				qOver[2] = cx * cy * sz - sx * sy * cz;
				qOver[3] = cx * cy * cz + sx * sy * sz;
			}
			else
			{
				qOver[0] = overrides[i].quat[0];
				qOver[1] = overrides[i].quat[1];
				qOver[2] = overrides[i].quat[2];
				qOver[3] = overrides[i].quat[3];
			}
			NormQuat(qOver);
			if (std::fabs(qOver[3]) >= 0.99995f)
				continue;
			const int par = skeleton.nodes[(size_t)bi].parent;
			const float identity[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
			const float* qParent = (par >= 0 && (size_t)par < nb) ? &worldQ[(size_t)par * 4u] : identity;
			float qCurWorld[4], qNewWorld[4], qParentInv[4];
			MulQuat(qParent, outLocal[(size_t)bi].q, qCurWorld);
			MulQuat(qOver, qCurWorld, qNewWorld);
			qParentInv[0] = -qParent[0];
			qParentInv[1] = -qParent[1];
			qParentInv[2] = -qParent[2];
			qParentInv[3] = qParent[3];
			MulQuat(qParentInv, qNewWorld, outLocal[(size_t)bi].q);
			recomputeWorldQ();
		}
	}
	return true;
}

bool ModelDef::EvaluatePoseAndSkinFractional(int animNum,
											 float timeSec,
											 std::vector<dfo_anim::Mat3x4>* outWorld,
											 std::vector<dfo_anim::Mat3x4>* outSkin,
											 const BoneOverride* overrides,
											 int numOverrides,
											 bool useLegs,
											 bool useTorso,
											 int torsoAnim,
											 float torsoTimeSec,
											 bool loop,
											 bool torsoLoop) const
{
	std::vector<dfo_anim::BonePose> local;
	if (!EvaluateLocalPoseFractional(animNum, timeSec, local, loop, useLegs, useTorso, torsoAnim, torsoTimeSec,
									 torsoLoop, overrides, numOverrides))
	{
		return false;
	}

	std::vector<dfo_anim::Mat3x4> worldTmp;
	std::vector<dfo_anim::Mat3x4>& world = outWorld ? *outWorld : worldTmp;
	dfo_anim::ComputeWorldMatrices(skeleton, local, world);
	if (outSkin)
		dfo_anim::ComputeSkinMatrices(skeleton, world, *outSkin);
	return true;
}

bool ModelDef::EvaluatePoseAndSkin(int animNum,
								   int frameNum,
								   std::vector<dfo_anim::Mat3x4>* outWorld,
								   std::vector<dfo_anim::Mat3x4>* outSkin,
								   const BoneOverride* overrides,
								   int numOverrides,
								   bool useLegs,
								   bool useTorso,
								   int torsoAnim,
								   int torsoFrame) const
{
	auto frameToSec = [&](int aIdx, int fIdx) -> float {
		if (aIdx < 0 || aIdx >= (int)anims.size())
			return 0.0f;
		const AnimDef& a = anims[(size_t)aIdx];
		if (!a.clip)
			return 0.0f;
		const float ft = (a.clip->fps > 0.0f) ? (1.0f / a.clip->fps) : 0.05f;
		const int maxF = (a.clip->frames > 0) ? (int)a.clip->frames - 1 : 0;
		return (float)std::clamp(fIdx, 0, maxF) * ft;
	};
	return EvaluatePoseAndSkinFractional(animNum, frameToSec(animNum, frameNum), outWorld, outSkin, overrides,
										 numOverrides, useLegs, useTorso, torsoAnim,
										 frameToSec(torsoAnim, torsoFrame), false, false);
}

TagOrientation ModelDef::EvaluateTagFromWorld(int tagNum,
												float entScale,
												const std::vector<dfo_anim::Mat3x4>& worldBones) const
{
	TagOrientation out;
	if (tagNum < 0 || tagNum >= NumTags() || worldBones.empty())
		return out;

	const int numNodes = (int)skeleton.nodes.size();
	dfo_anim::Mat3x4 m;
	if (tagNum < numNodes)
	{
		if (tagNum < (int)worldBones.size())
			m = worldBones[(size_t)tagNum];
	}
	else
	{
		const int extra = tagNum - numNodes;
		if (extra >= 0 && extra < (int)extraPoints_.size())
			dfo_anim::EvaluatePoint(points[(size_t)extraPoints_[(size_t)extra]], worldBones, m);
	}

	// Match R_AddDfoSurfaces vertex space (entScale only; rendered DFO meshes are not
	// rescaled by md->scale, so applying md->scale here would float attached headgear).
	const float s = (entScale > 0.0f) ? entScale : 1.0f;
	out.origin[0] = m.m[3] * s;
	out.origin[1] = m.m[7] * s;
	out.origin[2] = m.m[11] * s;

	out.axis[0][0] = m.m[0];
	out.axis[0][1] = m.m[4];
	out.axis[0][2] = m.m[8];
	out.axis[1][0] = m.m[1];
	out.axis[1][1] = m.m[5];
	out.axis[1][2] = m.m[9];
	out.axis[2][0] = m.m[2];
	out.axis[2][1] = m.m[6];
	out.axis[2][2] = m.m[10];
	return out;
}

TagOrientation ModelDef::EvaluateTagOrientation(int animNum,
												int frameNum,
												int tagNum,
												float entScale,
												const BoneOverride* overrides,
												int numOverrides,
												int crossblendAnim,
												int crossblendFrame,
												float crossblendLerp,
												bool useLegs,
												bool useTorso,
												int torsoAnim,
												int torsoFrame,
												int torsoCbAnim,
												int torsoCbFrame,
												float torsoCbLerp) const
{
	TagOrientation out;
	if (tagNum < 0 || tagNum >= NumTags() || skeleton.nodes.empty())
		return out;

	auto sampleInto = [&](int aIdx, int fIdx, std::vector<dfo_anim::BonePose>& dst,
						  const std::vector<uint8_t>* mask) {
		if (aIdx < 0 || aIdx >= (int)anims.size())
			return;
		const AnimDef& a = anims[(size_t)aIdx];
		if (!a.clip)
			return;
		const float ft = (a.clip->fps > 0.0f) ? (1.0f / a.clip->fps) : 0.05f;
		const int maxF = (a.clip->frames > 0) ? (int)a.clip->frames - 1 : 0;
		const float tSec = (float)std::clamp(fIdx, 0, maxF) * ft;
		dfo_anim::SampleClip(*a.clip, a.binding, skeleton, tSec, dst, false, mask);
	};

	std::vector<dfo_anim::BonePose> local;
	dfo_anim::FillRestPose(skeleton, local);

	if (useLegs && animNum >= 0 && animNum < (int)anims.size() && anims[(size_t)animNum].clip)
	{
		sampleInto(animNum, frameNum, local, nullptr);
		if (crossblendLerp > 0.0f && crossblendAnim >= 0 && crossblendAnim < (int)anims.size() &&
			anims[(size_t)crossblendAnim].clip)
		{
			std::vector<dfo_anim::BonePose> cbLocal;
			dfo_anim::FillRestPose(skeleton, cbLocal);
			sampleInto(crossblendAnim, crossblendFrame, cbLocal, nullptr);
			std::vector<dfo_anim::BonePose> blended;
			dfo_anim::BlendPoses(local, cbLocal, std::clamp(crossblendLerp, 0.0f, 1.0f), blended, nullptr);
			local = std::move(blended);
		}
	}

	if (useTorso && torsoAnim >= 0 && torsoAnim < (int)anims.size() && anims[(size_t)torsoAnim].clip)
	{
		const std::vector<uint8_t>* mask =
			(useLegs && !torsoMask.empty() &&
			 std::any_of(torsoMask.begin(), torsoMask.end(), [](uint8_t v) { return v != 0; }))
				? &torsoMask
				: nullptr;
		std::vector<dfo_anim::BonePose> torsoLocal = local;
		sampleInto(torsoAnim, torsoFrame, torsoLocal, mask);
		if (torsoCbLerp > 0.0f && torsoCbAnim >= 0 && torsoCbAnim < (int)anims.size() &&
			anims[(size_t)torsoCbAnim].clip)
		{
			std::vector<dfo_anim::BonePose> torsoCb = local;
			sampleInto(torsoCbAnim, torsoCbFrame, torsoCb, mask);
			std::vector<dfo_anim::BonePose> blended = torsoLocal;
			dfo_anim::BlendPoses(torsoLocal, torsoCb, std::clamp(torsoCbLerp, 0.0f, 1.0f), blended, mask);
			torsoLocal = std::move(blended);
		}
		local = std::move(torsoLocal);
	}

	if (overrides && numOverrides > 0)
	{
		for (int i = 0; i < numOverrides; ++i)
		{
			const int bi = overrides[i].boneIndex;
			if (bi < 0 || bi >= (int)local.size())
				continue;
			float qOver[4] = { overrides[i].quat[0], overrides[i].quat[1], overrides[i].quat[2],
							   overrides[i].quat[3] };
			NormQuat(qOver);
			float combined[4];
			MulQuat(local[(size_t)bi].q, qOver, combined);
			std::memcpy(local[(size_t)bi].q, combined, sizeof(combined));
		}
	}

	std::vector<dfo_anim::Mat3x4> world;
	dfo_anim::ComputeWorldMatrices(skeleton, local, world);

	dfo_anim::Mat3x4 m;
	if (tagNum < (int)world.size())
	{
		m = world[(size_t)tagNum];
	}
	else
	{
		const int extra = tagNum - (int)world.size();
		if (extra >= 0 && extra < (int)extraPoints_.size())
			dfo_anim::EvaluatePoint(points[(size_t)extraPoints_[(size_t)extra]], world, m);
	}

	const float s = ((scale > 0.0f) ? scale : 1.0f) * ((entScale > 0.0f) ? entScale : 1.0f);
	out.origin[0] = m.m[3] * s;
	out.origin[1] = m.m[7] * s;
	out.origin[2] = m.m[11] * s;

	// Column 0/1/2 of Mat3x4 -> Quake/EF2 orientation_t axis[0..2] (forward/left/up).
	out.axis[0][0] = m.m[0];
	out.axis[0][1] = m.m[4];
	out.axis[0][2] = m.m[8];
	out.axis[1][0] = m.m[1];
	out.axis[1][1] = m.m[5];
	out.axis[1][2] = m.m[9];
	out.axis[2][0] = m.m[2];
	out.axis[2][1] = m.m[6];
	out.axis[2][2] = m.m[10];
	return out;
}

// ---------------------------------------------------------------------------
// ModelRegistry

ModelRegistry::ModelRegistry(ReadBytesFn reader) : reader_(std::move(reader)) {}

void ModelRegistry::SetReader(ReadBytesFn reader)
{
	reader_ = std::move(reader);
}

void ModelRegistry::ReserveBrushSlots(int numSubModels)
{
	if (numSubModels <= 1)
		return;
	const size_t reserved = static_cast<size_t>(numSubModels - 1);
	if (models_.size() < reserved)
		models_.resize(reserved);
}

std::shared_ptr<const dfo_anim::Clip> ModelRegistry::CacheAnim(const std::string& path, std::string* outErr)
{
	const std::string stem = CanonicalModelStem(path);
	if (stem.empty())
	{
		if (outErr)
			*outErr = "invalid clip path";
		return nullptr;
	}
	if (auto cached = clipCache_.Find(stem))
		return cached;
	if (!reader_)
	{
		if (outErr)
			*outErr = "ModelRegistry has no reader";
		return nullptr;
	}
	std::vector<uint8_t> bytes;
	std::string err;
	if (!reader_(stem + ".dfo", bytes, err))
	{
		if (outErr)
			*outErr = err;
		return nullptr;
	}
	dfo_anim::Clip clip;
	std::vector<std::string> warnings;
	if (!dfo_anim::Clip::FromBytes(bytes.data(), bytes.size(), clip, warnings, err, stem.c_str()))
	{
		if (outErr)
			*outErr = err;
		return nullptr;
	}
	return clipCache_.Store(stem, std::move(clip));
}

bool ModelRegistry::EnsureAnimClipLoaded(ModelDef& model, int animNum, std::string* outErr)
{
	if (animNum < 0 || animNum >= (int)model.anims.size())
		return false;
	AnimDef& a = model.anims[(size_t)animNum];
	if (a.clip)
		return true;
	if (a.clipAttempted || a.clipPath.empty())
		return false;
	a.clipAttempted = true;
	a.clip = CacheAnim(a.clipPath, outErr);
	if (!a.clip)
		return false;
	a.binding = dfo_anim::ClipBinding::Bind(*a.clip, model.skeleton);
	return true;
}

int ModelRegistry::RegisterModel(const std::string& path, std::string* outErr)
{
	const std::string stem = CanonicalModelStem(path);
	if (stem.empty())
		return 0;

	auto it = indexByStem_.find(stem);
	if (it != indexByStem_.end())
		return it->second;

	if (!reader_)
	{
		if (outErr)
			*outErr = "ModelRegistry has no reader";
		return 0;
	}

	auto model = std::make_unique<ModelDef>();
	model->name = stem;
	model->inputName = path;

	std::string meshStem = stem;
	int tanFrames = 1;
	float tanFrameTime = 0.05f;
	std::map<std::string, uint32_t> scriptSurfFlags;
	std::set<std::string> scriptHiddenSurfs;
	std::vector<std::pair<std::string, std::vector<std::pair<std::string, float>>>> rawExpressions;

	// 1. Read optional sidecar <stem>.dfscript (required for EF2 models; standalone .dfo works without it).
	std::vector<uint8_t> scriptBytes;
	std::string serr;
	const bool hasScript = reader_(stem + ".dfscript", scriptBytes, serr);
	if (hasScript)
	{
		dfscript::File file;
		std::string perr;
		if (!dfscript::Parse(reinterpret_cast<const char*>(scriptBytes.data()), scriptBytes.size(), stem + ".dfscript",
							 file, perr))
		{
			if (outErr)
				*outErr = perr;
			return 0;
		}
		const dfscript::Node* mnode = nullptr;
		for (const auto& s : file.sections)
		{
			if (s.name == "model")
			{
				mnode = &s;
				break;
			}
		}
		if (mnode)
		{
			if (const auto* n = mnode->Kid("mesh"))
			{
				if (!n->items.empty())
					meshStem = CanonicalModelStem(UnescapeDfscriptArg(n->items[0].text));
			}
			if (const auto* n = mnode->Kid("scale"))
			{
				double v = 1.0;
				std::string verr;
				if (dfscript::Float(*n, v, verr) && v > 0.0)
					model->scale = (float)v;
			}
			if (const auto* n = mnode->Kid("radius"))
			{
				double v = 0.0;
				std::string verr;
				if (dfscript::Float(*n, v, verr) && v >= 0.0)
					model->radius = (float)v;
			}
			if (const auto* n = mnode->Kid("frames"))
			{
				int v = 1;
				std::string verr;
				if (dfscript::Int(*n, v, verr) && v > 0)
					tanFrames = v;
			}
			if (const auto* n = mnode->Kid("frame_time"))
			{
				double v = 0.05;
				std::string verr;
				if (dfscript::Float(*n, v, verr) && v > 1e-6)
					tanFrameTime = (float)v;
			}
			if (const auto* nMin = mnode->Kid("bounds_min"))
			{
				if (const auto* nMax = mnode->Kid("bounds_max"))
				{
					double mn[3], mx[3];
					std::string verr;
					if (dfscript::Vector3(*nMin, mn, verr) && dfscript::Vector3(*nMax, mx, verr))
					{
						for (int a = 0; a < 3; ++a)
						{
							model->boundsMin[a] = (float)mn[a];
							model->boundsMax[a] = (float)mx[a];
						}
						model->hasExplicitBounds = true;
					}
				}
			}
			if (const auto* n = mnode->Kid("hidden_surfaces"))
			{
				for (const auto& item : n->items)
					scriptHiddenSurfs.insert(ToLower(UnescapeDfscriptArg(item.text)));
			}
			if (const auto* n = mnode->Kid("surface_flags"))
			{
				for (const auto& kid : n->kids)
				{
					uint32_t fl = 0u;
					for (const auto& item : kid.items)
						fl |= ParseSurfaceFlagToken(UnescapeDfscriptArg(item.text));
					scriptSurfFlags[ToLower(kid.name)] = fl;
				}
			}
			if (const auto* n = mnode->Kid("bonemapping"))
			{
				for (const auto& kid : n->kids)
				{
					if (kid.items.size() >= 3)
					{
						BoneMappingDef bm;
						bm.boneName = UnescapeDfscriptArg(kid.items[0].text);
						bm.surfaceName = UnescapeDfscriptArg(kid.items[1].text);
						bm.radius = std::strtof(kid.items[2].text.c_str(), nullptr);
						model->boneMappings.push_back(std::move(bm));
					}
				}
			}
			if (const auto* n = mnode->Kid("init_server"))
				ParseCommandBlock(*n, false, model->initServerCmds);
			if (const auto* n = mnode->Kid("init_client"))
				ParseCommandBlock(*n, false, model->initClientCmds);
			if (const auto* n = mnode->Kid("aliases"))
			{
				for (const auto& kid : n->kids)
				{
					if (!kid.bBlock)
						continue;
					const auto* na = kid.Kid("alias");
					const auto* nr = kid.Kid("real");
					if (!na || !nr || na->items.empty() || nr->items.empty())
						continue;
					std::string params;
					if (const auto* np = kid.Kid("params"))
						if (!np->items.empty())
							params = UnescapeDfscriptArg(np->items[0].text);
					model->aliases.Add(UnescapeDfscriptArg(na->items[0].text), UnescapeDfscriptArg(nr->items[0].text),
									   params);
				}
			}
			if (const auto* n = mnode->Kid("animations"))
			{
				for (const auto& kid : n->kids)
				{
					AnimDef a;
					a.fallbackNumFrames = tanFrames;
					a.fallbackFrameTime = tanFrameTime;
					if (!kid.bBlock)
					{
						// Backwards compatibility with compact `alias: clipStem` format.
						a.alias = kid.name;
						if (!kid.items.empty())
							a.clipPath = CanonicalModelStem(UnescapeDfscriptArg(kid.items[0].text));
						model->anims.push_back(std::move(a));
						continue;
					}
					if (const auto* na = kid.Kid("alias"))
						if (!na->items.empty())
							a.alias = UnescapeDfscriptArg(na->items[0].text);
					if (a.alias.empty())
						a.alias = kid.name;
					if (const auto* nc = kid.Kid("clip"))
						if (!nc->items.empty())
							a.clipPath = CanonicalModelStem(UnescapeDfscriptArg(nc->items[0].text));
					if (const auto* nw = kid.Kid("weight"))
					{
						double v = 1.0;
						std::string verr;
						if (dfscript::Float(*nw, v, verr) && v > 0.0)
							a.weight = (float)v;
					}
					if (const auto* nb = kid.Kid("blendtime"))
					{
						double v = 0.2;
						std::string verr;
						if (dfscript::Float(*nb, v, verr) && v >= 0.0)
							a.blendTime = (float)v;
					}
					if (const auto* nf = kid.Kid("flags"))
					{
						for (const auto& item : nf->items)
							a.flags |= ParseAnimFlagToken(UnescapeDfscriptArg(item.text));
					}
					if (const auto* ns = kid.Kid("server"))
						ParseCommandBlock(*ns, true, a.serverCmds);
					if (const auto* ncl = kid.Kid("client"))
						ParseCommandBlock(*ncl, true, a.clientCmds);
					model->anims.push_back(std::move(a));
				}
			}
			if (const auto* n = mnode->Kid("expressions"))
			{
				for (const auto& ekid : n->kids)
				{
					if (!ekid.bBlock)
						continue;
					std::vector<std::pair<std::string, float>> weights;
					for (const auto& mkid : ekid.kids)
					{
						double w = 0.0;
						std::string verr;
						if (dfscript::Float(mkid, w, verr) && w > 0.0)
							weights.push_back({ mkid.name, (float)w });
					}
					rawExpressions.push_back({ ekid.name, std::move(weights) });
				}
			}
		}
	}

	// 2. Read binary <meshStem>.dfo 2.0 (skeleton, tags, surfaces, morph targets).
	std::vector<uint8_t> dfoBytes;
	std::string derr;
	if (!reader_(meshStem + ".dfo", dfoBytes, derr))
	{
		if (outErr)
			*outErr = derr;
		return 0;
	}
	DfoAsset dfo;
	dfo_df3::Extension ext;
	std::vector<std::string> warnings;
	if (!dfo_df3::Read(dfoBytes.data(), dfoBytes.size(), dfo, ext, warnings, derr, meshStem.c_str()))
	{
		if (outErr)
			*outErr = derr;
		return 0;
	}

	if (!dfo_anim::Skeleton::FromDfo(dfo, ext, model->skeleton, derr))
	{
		if (outErr)
			*outErr = derr;
		return 0;
	}
	if (!hasScript)
	{
		if (ext.skeleton.scale > 0.0f)
			model->scale = ext.skeleton.scale;
		if (dfo.radius > 0.0f)
			model->radius = dfo.radius;
	}
	model->points = dfo.points;

	if (!model->hasExplicitBounds)
	{
		bool hasMeshBounds = false;
		ComputeMeshRestBounds(dfo, model->boundsMin, model->boundsMax, hasMeshBounds);
		(void)hasMeshBounds;
	}

	// Surfaces from SUBT (or geoset[0] meshes fallback).
	if (!ext.subtree.nodes.empty())
	{
		model->surfaces.reserve(ext.subtree.nodes.size());
		for (const auto& st : ext.subtree.nodes)
		{
			SurfaceDef sd;
			sd.name = st.name;
			if ((st.flags & dfo_df3::kSubtDefaultOff) != 0 || scriptHiddenSurfs.count(ToLower(st.name)))
				sd.flags |= kSurfNoDraw;
			auto fit = scriptSurfFlags.find(ToLower(st.name));
			if (fit != scriptSurfFlags.end())
				sd.flags |= fit->second;
			model->surfaces.push_back(std::move(sd));
		}
	}
	else if (!dfo.geosets.empty())
	{
		model->surfaces.reserve(dfo.geosets[0].size());
		for (const auto& m : dfo.geosets[0])
		{
			SurfaceDef sd;
			sd.name = m.name;
			if (scriptHiddenSurfs.count(ToLower(m.name)))
				sd.flags |= kSurfNoDraw;
			auto fit = scriptSurfFlags.find(ToLower(m.name));
			if (fit != scriptSurfFlags.end())
				sd.flags |= fit->second;
			model->surfaces.push_back(std::move(sd));
		}
	}

	// Unique morph target names across geosets (preserving first-seen order).
	std::set<std::string> seenMorphs;
	for (const auto& gs : ext.morphs.geosets)
	{
		for (const auto& mm : gs)
		{
			for (const auto& mt : mm.targets)
			{
				const std::string mlow = ToLower(mt.name);
				if (seenMorphs.insert(mlow).second)
					model->morphNames.push_back(mt.name);
			}
		}
	}

	// Resolve expression morph names -> morph indices.
	std::unordered_map<std::string, int> morphByLower;
	for (size_t i = 0; i < model->morphNames.size(); ++i)
		morphByLower.emplace(ToLower(model->morphNames[i]), (int)i);
	for (const auto& re : rawExpressions)
	{
		ExpressionDef ex;
		ex.name = re.first;
		for (const auto& mw : re.second)
		{
			auto mit = morphByLower.find(ToLower(mw.first));
			if (mit != morphByLower.end())
				ex.targets.push_back(MorphTargetWeight{ mit->second, mw.second });
		}
		if (!ex.targets.empty())
			model->expressions.push_back(std::move(ex));
	}

	model->RebuildIndices();

	// 3. Load and bind all referenced animation clips through shared ClipCache.
	for (int ai = 0; ai < (int)model->anims.size(); ++ai)
	{
		std::string cerr;
		EnsureAnimClipLoaded(*model, ai, &cerr);
	}

	const int modelIndex = (int)models_.size() + 1; // 1-based EF2 modelindex
	indexByStem_.emplace(stem, modelIndex);
	models_.push_back(std::move(model));
	return modelIndex;
}

bool ModelRegistry::IsModel(int modelIndex) const
{
	return modelIndex >= 1 && modelIndex <= (int)models_.size() && models_[(size_t)(modelIndex - 1)] != nullptr;
}

const char* ModelRegistry::NameForNum(int modelIndex) const
{
	const ModelDef* m = GetModel(modelIndex);
	return m ? m->name.c_str() : nullptr;
}

ModelDef* ModelRegistry::GetModel(int modelIndex)
{
	if (modelIndex < 1 || modelIndex > (int)models_.size())
		return nullptr;
	return models_[(size_t)(modelIndex - 1)].get();
}

const ModelDef* ModelRegistry::GetModel(int modelIndex) const
{
	if (modelIndex < 1 || modelIndex > (int)models_.size())
		return nullptr;
	return models_[(size_t)(modelIndex - 1)].get();
}

void ModelRegistry::Clear()
{
	models_.clear();
	indexByStem_.clear();
	clipCache_.Clear();
	globalAliases_.Clear();
}

} // namespace dfo_model
