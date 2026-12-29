/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "src/server/hz_fx_bridge.h"

#include "dffx/dffx_curve.h"
#include "src/asset/dfo_model_def.h"
#include "src/server/hz_server.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace hz_sv
{
namespace
{

std::string LowerAscii(std::string_view s)
{
	std::string out;
	out.reserve(s.size());
	for (char ch : s)
	{
		out.push_back(ch == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
	}
	return out;
}

bool IsParenTok(const std::string& s)
{
	return s == "(" || s == ")" || s == "%28" || s == "%29";
}

float ParseFloatTok(const std::vector<std::string>& args, size_t& idx, float defVal, dffx::Rng& rng)
{
	if (idx >= args.size())
		return defVal;
	const std::string low = LowerAscii(args[idx]);
	if (low == "random" && idx + 1 < args.size())
	{
		++idx;
		return rng.NextUnit() * std::strtof(args[idx++].c_str(), nullptr);
	}
	if (low == "crandom" && idx + 1 < args.size())
	{
		++idx;
		return (rng.NextUnit() * 2.0f - 1.0f) * std::strtof(args[idx++].c_str(), nullptr);
	}
	if ((low == "range" || low == "randomrange") && idx + 2 < args.size())
	{
		++idx;
		const float a = std::strtof(args[idx++].c_str(), nullptr);
		const float b = std::strtof(args[idx++].c_str(), nullptr);
		return a + rng.NextUnit() * (b - a);
	}
	if (low == "crandomrange" && idx + 2 < args.size())
	{
		++idx;
		const float a = std::strtof(args[idx++].c_str(), nullptr);
		const float b = std::strtof(args[idx++].c_str(), nullptr);
		const float m = a + rng.NextUnit() * (b - a);
		return (rng.NextUnit() < 0.5f) ? -m : m;
	}
	if (low == "grandom" && idx + 2 < args.size())
	{
		++idx;
		const float mean = std::strtof(args[idx++].c_str(), nullptr);
		const float spread = std::strtof(args[idx++].c_str(), nullptr);
		return mean + (rng.NextUnit() - rng.NextUnit()) * spread;
	}
	return std::strtof(args[idx++].c_str(), nullptr);
}

void ParseRangeTok(const std::vector<std::string>& args, size_t& idx, float defVal, float& lo, float& hi)
{
	if (idx >= args.size() || IsParenTok(args[idx]))
	{
		lo = hi = defVal;
		return;
	}
	const std::string low = LowerAscii(args[idx]);
	if (low == "random" && idx + 1 < args.size())
	{
		++idx;
		const float r = std::strtof(args[idx++].c_str(), nullptr);
		lo = std::min(0.0f, r);
		hi = std::max(0.0f, r);
	}
	else if (low == "crandom" && idx + 1 < args.size())
	{
		++idx;
		const float r = std::fabs(std::strtof(args[idx++].c_str(), nullptr));
		lo = -r;
		hi = r;
	}
	else if ((low == "range" || low == "randomrange") && idx + 2 < args.size())
	{
		++idx;
		const float a = std::strtof(args[idx++].c_str(), nullptr);
		const float b = std::strtof(args[idx++].c_str(), nullptr);
		lo = std::min(a, b);
		hi = std::max(a, b);
	}
	else if (low == "crandomrange" && idx + 2 < args.size())
	{
		++idx;
		const float a = std::strtof(args[idx++].c_str(), nullptr);
		const float b = std::strtof(args[idx++].c_str(), nullptr);
		const float r = std::max(std::fabs(a), std::fabs(b));
		lo = -r;
		hi = r;
	}
	else if (low == "grandom" && idx + 2 < args.size())
	{
		++idx;
		const float m = std::strtof(args[idx++].c_str(), nullptr);
		const float s = std::fabs(std::strtof(args[idx++].c_str(), nullptr)) * 2.0f;
		lo = m - s;
		hi = m + s;
	}
	else
	{
		lo = hi = std::strtof(args[idx++].c_str(), nullptr);
	}
}

void BuildPrimitiveFromTikiArgs(const std::vector<std::string>& args,
								size_t startIdx,
								const std::string& metaName,
								dffx::PrimType primType,
								bool isBeam,
								bool isTraceImpact,
								dffx::IHost& host,
								std::vector<dffx::PrimitiveDesc>& outList)
{
	dffx::PrimitiveDesc d;
	d.name = metaName;
	d.type = primType;
	d.lifeNamed = true;
	d.chaos = (primType == dffx::PrimType::Electricity) ? 0.0f : 1.0f;
	d.flags |= dffx::prim_flags::kUseAlpha;
	if (isTraceImpact)
	{
		d.spawnFlags |= dffx::spawn_flags::kOrg2FromTrace | dffx::spawn_flags::kTraceImpactFx;
	}

	float scaleLo = 1.0f, scaleHi = 1.0f, scaleRate = 0.0f;
	float lifeLo = 0.25f, lifeHi = 0.25f;
	float speedLo = 0.0f, speedHi = 0.0f;
	float rvLo[3] = {}, rvHi[3] = {};
	bool hasRv = false, hasModel = false, fade = false, hasDlight = false;
	float dlColor[3] = { 1, 1, 1 }, dlRad = 128.0f;
	float beamLen = 1500.0f;
	float spread[2] = { 0, 0 };
	int numSegs = 1;
	float minOff = 0.0f, maxOff = 0.0f;
	std::vector<std::string> assets;

	dffx::Rng localRng(12345);
	size_t i = startIdx;
	while (i < args.size())
	{
		if (IsParenTok(args[i]))
		{
			++i;
			continue;
		}
		const std::string key = LowerAscii(args[i++]);
		if (key == "beamshader" || key == "model" || key == "shader" || key == "sprite")
		{
			if (i < args.size() && !IsParenTok(args[i]))
			{
				const std::string first = args[i++];
				assets.push_back(first);
				const std::string low = LowerAscii(first);
				if (low.size() > 4 && (low.compare(low.size() - 4, 4, ".tik") == 0 ||
									   low.compare(low.size() - 4, 4, ".dfo") == 0))
				{
					hasModel = true;
				}
				while (key == "model" && i < args.size() && !IsParenTok(args[i]))
				{
					const std::string c = LowerAscii(args[i]);
					if (c.find(".spr") != std::string::npos || c.find(".tik") != std::string::npos ||
						c.find(".dfo") != std::string::npos || c.find('/') != std::string::npos)
					{
						assets.push_back(args[i++]);
					}
					else
					{
						break;
					}
				}
			}
		}
		else if (key == "scale")
		{
			ParseRangeTok(args, i, 1.0f, scaleLo, scaleHi);
			scaleLo = std::max(0.02f, scaleLo);
			scaleHi = std::max(scaleLo, scaleHi);
		}
		else if (key == "scalerate")
		{
			scaleRate = ParseFloatTok(args, i, 0.0f, localRng);
		}
		else if (key == "life")
		{
			ParseRangeTok(args, i, 0.25f, lifeLo, lifeHi);
			lifeLo = std::clamp(lifeLo, 0.02f, 12.0f);
			lifeHi = std::clamp(lifeHi, lifeLo, 12.0f);
		}
		else if (key == "spawnrate")
		{
			d.density.Set(std::clamp(ParseFloatTok(args, i, 20.0f, localRng), 0.5f, 120.0f));
		}
		else if (key == "tbc_spawnrate")
		{
			const float r = std::clamp(ParseFloatTok(args, i, 20.0f, localRng), 0.5f, 120.0f);
			for (int k = 0; k < 3; ++k)
				ParseFloatTok(args, i, 0.0f, localRng);
			d.density.Set(std::max(d.density.minVal, r));
		}
		else if (key == "beamlength" || key == "tracelength")
		{
			beamLen = std::clamp(ParseFloatTok(args, i, 1500.0f, localRng), 16.0f, 8000.0f);
		}
		else if (key == "spread")
		{
			spread[0] = ParseFloatTok(args, i, 0.0f, localRng);
			spread[1] = ParseFloatTok(args, i, 0.0f, localRng);
		}
		else if (key == "count")
		{
			float lo = 1.0f, hi = 1.0f;
			ParseRangeTok(args, i, 1.0f, lo, hi);
			d.spawnCount.Set(std::clamp(static_cast<int>(lo), 1, 64),
							 std::clamp(static_cast<int>(hi), 1, 64));
		}
		else if (key == "alpha")
		{
			const float a = std::clamp(ParseFloatTok(args, i, 1.0f, localRng), 0.0f, 1.0f);
			d.alphaStart.Set(a);
			d.alphaEnd.Set(a);
		}
		else if (key == "color")
		{
			dffx::Vec3 col{
				std::clamp(ParseFloatTok(args, i, 1.0f, localRng), 0.0f, 1.0f),
				std::clamp(ParseFloatTok(args, i, 1.0f, localRng), 0.0f, 1.0f),
				std::clamp(ParseFloatTok(args, i, 1.0f, localRng), 0.0f, 1.0f)
			};
			d.rgbStart.Set(col);
			d.rgbEnd.Set(col);
		}
		else if (key == "colorrange")
		{
			dffx::Vec3 c0{
				std::clamp(ParseFloatTok(args, i, 1.0f, localRng), 0.0f, 1.0f),
				std::clamp(ParseFloatTok(args, i, 1.0f, localRng), 0.0f, 1.0f),
				std::clamp(ParseFloatTok(args, i, 1.0f, localRng), 0.0f, 1.0f)
			};
			dffx::Vec3 c1{
				std::clamp(ParseFloatTok(args, i, c0.x, localRng), 0.0f, 1.0f),
				std::clamp(ParseFloatTok(args, i, c0.y, localRng), 0.0f, 1.0f),
				std::clamp(ParseFloatTok(args, i, c0.z, localRng), 0.0f, 1.0f)
			};
			d.rgbStart.Set(c0, c1);
			d.rgbEnd.Set(c0, c1);
		}
		else if (key == "velocity")
		{
			ParseRangeTok(args, i, 0.0f, speedLo, speedHi);
		}
		else if (key == "offset" || key == "offsetalongaxis")
		{
			float mn[3], mx[3];
			for (int a = 0; a < 3; ++a)
				ParseRangeTok(args, i, 0.0f, mn[a], mx[a]);
			d.origin1.Set(dffx::Vec3(mn), dffx::Vec3(mx));
		}
		else if (key == "randvel" || key == "randvelaxis")
		{
			hasRv = true;
			if (key == "randvel")
				d.spawnFlags |= dffx::spawn_flags::kVelIsAbsolute;
			for (int a = 0; a < 3; ++a)
				ParseRangeTok(args, i, 0.0f, rvLo[a], rvHi[a]);
		}
		else if (key == "accel")
		{
			dffx::Vec3 ac{
				ParseFloatTok(args, i, 0.0f, localRng),
				ParseFloatTok(args, i, 0.0f, localRng),
				ParseFloatTok(args, i, 0.0f, localRng)
			};
			d.accel.Set(ac);
		}
		else if (key == "avelocity" || key == "setspinrate")
		{
			float mn[3], mx[3];
			for (int a = 0; a < 3; ++a)
				ParseRangeTok(args, i, 0.0f, mn[a], mx[a]);
			d.angleDelta.Set(dffx::Vec3(mn), dffx::Vec3(mx));
			d.rotationDelta.Set(mn[2], mx[2]);
		}
		else if (key == "particlespin")
		{
			float lo = 0, hi = 0;
			ParseRangeTok(args, i, 0.0f, lo, hi);
			d.rotationDelta.Set(lo, hi);
		}
		else if (key == "dofade")
		{
			fade = true;
			for (int k = 0; k < 3; ++k)
				ParseFloatTok(args, i, 0.0f, localRng);
		}
		else if (key == "fade")
		{
			fade = true;
		}
		else if (key == "randomchance")
		{
			d.chaos = std::clamp(ParseFloatTok(args, i, 1.0f, localRng), 0.0f, 1.0f);
		}
		else if (key == "bouncefactor")
		{
			d.bounce.Set(std::clamp(ParseFloatTok(args, i, 0.0f, localRng), 0.0f, 1.0f));
			d.flags |= dffx::prim_flags::kApplyPhysics;
		}
		else if (key == "collision")
		{
			d.flags |= dffx::prim_flags::kApplyPhysics;
		}
		else if (key == "numsegments")
		{
			numSegs = std::clamp(static_cast<int>(ParseFloatTok(args, i, 1.0f, localRng)), 1, 16);
		}
		else if (key == "minoffset")
		{
			minOff = std::fabs(ParseFloatTok(args, i, 0.0f, localRng));
		}
		else if (key == "maxoffset")
		{
			maxOff = std::fabs(ParseFloatTok(args, i, 0.0f, localRng));
		}
		else if (key == "dlight")
		{
			for (int c = 0; c < 3; ++c)
				dlColor[c] = std::clamp(ParseFloatTok(args, i, 1.0f, localRng), 0.0f, 1.0f);
			dlRad = std::clamp(ParseFloatTok(args, i, 128.0f, localRng), 16.0f, 768.0f);
			hasDlight = true;
		}
		else if (key == "inwardsphere")
		{
			d.radius.Set(std::fabs(ParseFloatTok(args, i, 32.0f, localRng)));
			d.spawnFlags |= dffx::spawn_flags::kOrgOnSphere;
		}
		else if (key == "drag")
		{
			d.stScale = std::clamp(ParseFloatTok(args, i, 0.0f, localRng), 0.0f, 20.0f);
		}
		else if (key == "wavy")
		{
			const float amp = std::fabs(ParseFloatTok(args, i, 2.0f, localRng));
			if (numSegs < 4)
				numSegs = 6;
			maxOff = std::max(maxOff, amp * 3.0f);
		}
		else if (key == "startoff")
		{
			d.name += "|startoff";
		}
		else if (key == "angles" || key == "direction")
		{
			float mn[3], mx[3];
			for (int a = 0; a < 3; ++a)
				ParseRangeTok(args, i, 0.0f, mn[a], mx[a]);
			d.angle.Set(dffx::Vec3(mn), dffx::Vec3(mx));
		}
		else if (key == "tbc_direction")
		{
			float lo, hi;
			for (int a = 0; a < 3; ++a)
				ParseRangeTok(args, i, 0.0f, lo, hi);
			ParseFloatTok(args, i, 0.0f, localRng);
			ParseFloatTok(args, i, 0.0f, localRng);
		}
		else if (key == "scaledelay" || key == "fadedelay" || key == "scalemax" || key == "scalemin")
		{
			ParseFloatTok(args, i, 0.0f, localRng);
		}
		else if (key == "fadein" || key == "fadeout")
		{
			if (i < args.size() && !IsParenTok(args[i]) &&
				(std::isdigit(static_cast<unsigned char>(args[i][0])) || args[i][0] == '.' || args[i][0] == '-'))
			{
				ParseFloatTok(args, i, 0.0f, localRng);
			}
		}
		else if (key == "anim")
		{
			if (i < args.size() && !IsParenTok(args[i]))
				++i;
		}
	}

	d.lifeUs.Set(static_cast<int32_t>(lifeLo * 1000000.0f), static_cast<int32_t>(lifeHi * 1000000.0f));
	if (hasRv || std::fabs(speedLo) > 1e-4f || std::fabs(speedHi) > 1e-4f)
	{
		d.velocity.Set({ speedLo + rvLo[0], rvLo[1], rvLo[2] }, { speedHi + rvHi[0], rvHi[1], rvHi[2] });
	}

	const float mul = isBeam ? 0.5f : (hasModel ? 1.0f : 24.0f);
	const float avgLife = 0.5f * (lifeLo + lifeHi);
	const float s0 = std::max(isBeam ? 0.5f : (hasModel ? 0.05f : 1.5f), scaleLo * mul);
	const float s1 = std::max(s0, scaleHi * mul);
	const float e0 = std::max(isBeam ? 0.5f : (hasModel ? 0.05f : 0.5f), s0 + scaleRate * mul * avgLife);
	const float e1 = std::max(e0, s1 + scaleRate * mul * avgLife);
	d.sizeStart.Set(s0, s1);
	d.sizeEnd.Set(e0, e1);
	if (std::fabs(scaleRate) > 1e-4f)
	{
		d.sizeFlags |= dffx::curve_flags::kLinear;
		d.flags |= (dffx::curve_flags::kLinear << dffx::prim_flags::kSizeShift);
	}

	d.lengthStart.Set(beamLen);
	d.lengthEnd.Set(beamLen);
	if (isTraceImpact && (spread[0] > 0.0f || spread[1] > 0.0f))
	{
		d.variance.Set(spread[0], spread[1]);
	}
	else if (isBeam)
	{
		d.variance.Set(static_cast<float>(numSegs));
		d.density.Set(minOff);
		if (maxOff > 1e-4f)
			d.chaos = maxOff;
	}

	if (fade || (!isBeam && d.alphaStart.minVal < 0.999f))
	{
		d.alphaEnd.Set(fade ? 0.0f : d.alphaStart.minVal);
		d.alphaFlags |= dffx::curve_flags::kLinear;
		d.flags |= (dffx::curve_flags::kLinear << dffx::prim_flags::kAlphaShift);
	}

	if (hasModel)
	{
		d.flags |= dffx::prim_flags::kUseModel;
		for (const auto& a : assets)
			d.models.Add(host.RegisterModel(a));
	}
	else if (!assets.empty())
	{
		for (const auto& a : assets)
			d.materials.Add(host.RegisterMaterial(a));
	}
	else if (isBeam)
	{
		d.materials.Add(host.RegisterMaterial("phaserbeam01"));
	}

	outList.push_back(std::move(d));

	if (hasDlight)
	{
		dffx::PrimitiveDesc dl;
		dl.type = dffx::PrimType::Light;
		dl.name = "companion_dlight|" + metaName;
		dl.lifeUs = outList.back().lifeUs;
		dl.sizeStart.Set(dlRad);
		dl.sizeEnd.Set(0.0f);
		dl.sizeFlags = dffx::curve_flags::kLinear;
		dl.flags |= (dffx::curve_flags::kLinear << dffx::prim_flags::kSizeShift);
		dl.rgbStart.Set(dffx::Vec3(dlColor));
		dl.rgbEnd.Set(dffx::Vec3(dlColor));
		outList.push_back(std::move(dl));
	}
}

} // namespace

dffx::EffectId BuildModelInitEffect(const HazardServer& sv,
									int modelIndex,
									dffx::IHost& host,
									dffx::EffectLibrary& library)
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	if (!md)
		return 0;

	std::vector<const dfo_model::Command*> initCmds;
	md->CollectInitCommands(true, initCmds);
	if (initCmds.empty())
		return 0;

	dffx::EffectDesc* fx = nullptr;
	const std::string key = "__inline_init:" + md->name;
	const dffx::EffectId id = library.Allocate(key, &fx);
	if (!fx)
		return 0;

	for (const dfo_model::Command* cmd : initCmds)
	{
		if (!cmd || cmd->args.size() < 2)
			continue;
		const std::string verb = LowerAscii(cmd->args[0]);
		if (verb == "tagbeamemitter" && cmd->args.size() >= 3)
		{
			std::string endTag;
			size_t blockStart = 3;
			if (cmd->args.size() >= 4 && LowerAscii(cmd->args[3]).rfind("tag_", 0) == 0)
			{
				endTag = cmd->args[3];
				blockStart = 4;
			}
			const std::string meta = "init|" + verb + "|" + cmd->args[1] + "|" + cmd->args[2] + "|" + endTag;
			BuildPrimitiveFromTikiArgs(cmd->args, blockStart, meta, dffx::PrimType::Electricity, true, false, host,
									   fx->primitives);
		}
		else if (verb == "originbeamemitter" && cmd->args.size() >= 2)
		{
			const std::string meta = "init|" + verb + "||" + cmd->args[1] + "|";
			BuildPrimitiveFromTikiArgs(cmd->args, 2, meta, dffx::PrimType::Electricity, true, false, host,
									   fx->primitives);
		}
		else if (verb == "tagemitter" && cmd->args.size() >= 3)
		{
			const std::string meta = "init|" + verb + "|" + cmd->args[1] + "|" + cmd->args[2] + "|";
			BuildPrimitiveFromTikiArgs(cmd->args, 3, meta, dffx::PrimType::Emitter, false, false, host,
									   fx->primitives);
		}
		else if (verb == "originemitter" && cmd->args.size() >= 2)
		{
			const std::string meta = "init|" + verb + "||" + cmd->args[1] + "|";
			BuildPrimitiveFromTikiArgs(cmd->args, 2, meta, dffx::PrimType::Emitter, false, false, host,
									   fx->primitives);
		}
		else if ((verb == "sound" || verb == "loopsound") && cmd->args.size() >= 2)
		{
			dffx::PrimitiveDesc sd;
			sd.type = dffx::PrimType::Sound;
			sd.name = "init|" + verb + "|" + cmd->args[1];
			sd.sounds.Add(host.RegisterSound(cmd->args[1]));
			fx->primitives.push_back(std::move(sd));
		}
	}
	return id;
}

dffx::EffectId BuildModelAnimEffect(const HazardServer& sv,
									int modelIndex,
									int animIdx,
									dffx::IHost& host,
									dffx::EffectLibrary& library)
{
	const dfo_model::ModelDef* md = sv.Models().GetModel(modelIndex);
	if (!md || animIdx < 0 || animIdx >= static_cast<int>(md->anims.size()))
		return 0;

	const auto& cmds = md->anims[static_cast<size_t>(animIdx)].clientCmds;
	if (cmds.empty())
		return 0;

	dffx::EffectDesc* fx = nullptr;
	const std::string key = "__inline_anim:" + md->name + ":" + std::to_string(animIdx);
	const dffx::EffectId id = library.Allocate(key, &fx);
	if (!fx)
		return 0;

	for (const dfo_model::Command& cmd : cmds)
	{
		if (cmd.args.size() < 2)
			continue;
		const std::string frameSpec = LowerAscii(cmd.args[0]);
		const std::string verb = LowerAscii(cmd.args[1]);
		if ((verb == "tagspawn" || verb == "sfx") && cmd.args.size() >= 3)
		{
			BuildPrimitiveFromTikiArgs(cmd.args, 3, frameSpec + "|tagspawn|" + cmd.args[2],
									   dffx::PrimType::Particle, false, false, host, fx->primitives);
		}
		else if (verb == "originspawn" || verb == "spawn")
		{
			BuildPrimitiveFromTikiArgs(cmd.args, 2, frameSpec + "|originspawn|",
									   dffx::PrimType::Particle, false, false, host, fx->primitives);
		}
		else if (verb == "tagbeamspawn" && cmd.args.size() >= 3)
		{
			BuildPrimitiveFromTikiArgs(cmd.args, 3, frameSpec + "|tagbeamspawn|" + cmd.args[2],
									   dffx::PrimType::Electricity, true, false, host, fx->primitives);
		}
		else if (verb == "originbeamspawn")
		{
			BuildPrimitiveFromTikiArgs(cmd.args, 2, frameSpec + "|originbeamspawn|",
									   dffx::PrimType::Electricity, true, false, host, fx->primitives);
		}
		else if (verb == "tagtraceimpactspawn" && cmd.args.size() >= 3)
		{
			BuildPrimitiveFromTikiArgs(cmd.args, 3, frameSpec + "|tagtraceimpactspawn|" + cmd.args[2],
									   dffx::PrimType::Particle, false, true, host, fx->primitives);
		}
		else if (verb == "tagdlight" && cmd.args.size() >= 7)
		{
			dffx::PrimitiveDesc dl;
			dl.type = dffx::PrimType::Light;
			dl.name = frameSpec + "|tagdlight|" + cmd.args[2];
			dffx::Vec3 col{
				std::clamp(std::strtof(cmd.args[3].c_str(), nullptr), 0.0f, 1.0f),
				std::clamp(std::strtof(cmd.args[4].c_str(), nullptr), 0.0f, 1.0f),
				std::clamp(std::strtof(cmd.args[5].c_str(), nullptr), 0.0f, 1.0f)
			};
			const float rad = std::clamp(std::strtof(cmd.args[6].c_str(), nullptr), 32.0f, 768.0f);
			const float lifeSec = (cmd.args.size() >= 8)
				? std::clamp(std::strtof(cmd.args[7].c_str(), nullptr), 0.04f, 2.0f)
				: 0.08f;
			dl.lifeUs.Set(static_cast<int32_t>(lifeSec * 1000000.0f));
			dl.sizeStart.Set(rad);
			dl.sizeEnd.Set(0.0f);
			dl.sizeFlags = dffx::curve_flags::kLinear;
			dl.flags = dffx::curve_flags::kLinear << dffx::prim_flags::kSizeShift;
			dl.rgbStart.Set(col);
			dl.rgbEnd.Set(col);
			fx->primitives.push_back(std::move(dl));
		}
		else if ((verb == "sound" || verb == "loopsound") && cmd.args.size() >= 3)
		{
			dffx::PrimitiveDesc sd;
			sd.type = dffx::PrimType::Sound;
			sd.name = frameSpec + "|" + verb + "|" + cmd.args[2];
			sd.sounds.Add(host.RegisterSound(cmd.args[2]));
			fx->primitives.push_back(std::move(sd));
		}
		else if (verb == "stoploopsound")
		{
			dffx::PrimitiveDesc sd;
			sd.type = dffx::PrimType::Emitter;
			sd.name = frameSpec + "|stoploopsound|";
			fx->primitives.push_back(std::move(sd));
		}
		else if ((verb == "emitteron" || verb == "emitteroff") && cmd.args.size() >= 3)
		{
			dffx::PrimitiveDesc ed;
			ed.type = dffx::PrimType::Emitter;
			ed.name = frameSpec + "|" + verb + "|" + cmd.args[2];
			fx->primitives.push_back(std::move(ed));
		}
		else if (verb == "footstepsound" || verb == "footstep")
		{
			dffx::PrimitiveDesc sd;
			sd.type = dffx::PrimType::Sound;
			sd.name = frameSpec + "|footstepsound|snd_step_metal";
			sd.sounds.Add(host.RegisterSound("snd_step_metal"));
			fx->primitives.push_back(std::move(sd));
		}
		else if (verb.find('/') != std::string::npos || verb.rfind("snd_", 0) == 0)
		{
			dffx::PrimitiveDesc sd;
			sd.type = dffx::PrimType::Sound;
			sd.name = frameSpec + "|sound|" + cmd.args[1];
			sd.sounds.Add(host.RegisterSound(cmd.args[1]));
			fx->primitives.push_back(std::move(sd));
		}
	}
	return id;
}

} // namespace hz_sv
