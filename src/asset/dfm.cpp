/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dfm.h"

#include <cctype>

namespace df3::dfm
{
namespace
{

std::string ToLower(std::string_view s)
{
	std::string r;
	r.reserve(s.size());
	for (char c : s)
	{
		r.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
	}
	return r;
}

} // namespace

std::string SingularDataPath(std::string_view relPath)
{
	std::string s = ToLower(relPath);
	for (char& c : s)
	{
		if (c == '\\')
		{
			c = '/';
		}
	}
	const size_t slash = s.find('/');
	if (slash == std::string::npos)
	{
		return s;
	}
	const std::string_view top(s.data(), slash);
	const std::string_view rest(s.data() + slash, s.size() - slash);

	static constexpr struct
	{
		const char* plural;
		const char* singular;
	} kMap[] = {
		{"models", "model"},
		{"textures", "texture"},
		{"effects", "effect"},
		{"scripts", "script"},
		{"powerups", "powerup"},
		{"sprites", "sprite"},
		{"maps", "level"},
		{"shaders", "material"},
		{"strings", "text"},
		{"strip", "text"},
		{"ext_data", "template"},
		{"sounds", "sound"},
		{"fonts", "font"},
	};

	for (const auto& entry : kMap)
	{
		if (top == entry.plural)
		{
			std::string out(entry.singular);
			out.append(rest);
			return out;
		}
	}
	return s;
}

std::string NormalizeStem(std::string_view path)
{
	std::string s = ToLower(path);
	for (char& c : s)
	{
		if (c == '\\')
		{
			c = '/';
		}
	}
	const size_t slash = s.rfind('/');
	const size_t dot = s.rfind('.');
	if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
	{
		const std::string_view ext(s.data() + dot, s.size() - dot);
		if (ext == ".tga" || ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".ktx2" || ext == ".roq" || ext == ".dfm")
		{
			s.resize(dot);
		}
	}
	return s;
}

std::string MaterialPath(std::string_view materialName)
{
	std::string stem = NormalizeStem(materialName);
	if (stem.empty() || stem[0] == '/' || stem.find("..") != std::string::npos)
	{
		return {};
	}
	for (char c : stem)
	{
		const unsigned char uc = static_cast<unsigned char>(c);
		if (!(std::isalnum(uc) || c == '_' || c == '-' || c == '/' || c == '.' || c == '+'))
		{
			return {};
		}
	}
	return SingularDataPath(stem + ".dfm");
}

LiquidParams DefaultLiquidParams(LiquidKind kind)
{
	LiquidParams p = {};
	p.kind = kind;
	p.waveScale = 96.0f;
	p.waveSpeed = 1.0f;
	p.normalScale = 1.0f;
	p.fresnel = 1.0f;
	p.clarity = 192.0f;
	p.foam = 24.0f;
	p.refract = 24.0f;
	p.blur = 40.0f;
	p.edgeFade = 12.0f;
	p.specExp = 320.0f;
	p.deepColor[0] = 0.02f; p.deepColor[1] = 0.09f; p.deepColor[2] = 0.14f;
	p.absorb[0] = 3.0f;     p.absorb[1] = 1.2f;     p.absorb[2] = 0.7f;
	p.foamColor[0] = 0.92f; p.foamColor[1] = 0.95f; p.foamColor[2] = 0.98f;
	switch (kind)
	{
		case LiquidKind::Water:
			break;
		case LiquidKind::Swamp:
			p.waveScale = 88.0f;
			p.waveSpeed = 0.45f;
			p.normalScale = 0.65f;
			p.fresnel = 0.70f;
			p.clarity = 36.0f;
			p.foam = 10.0f;
			p.refract = 10.0f;
			p.blur = 20.0f;
			p.edgeFade = 10.0f;
			p.specExp = 120.0f;
			p.deepColor[0] = 0.035f; p.deepColor[1] = 0.055f; p.deepColor[2] = 0.022f;
			p.absorb[0] = 2.6f;      p.absorb[1] = 1.5f;      p.absorb[2] = 4.2f;
			p.foamColor[0] = 0.42f;  p.foamColor[1] = 0.48f;  p.foamColor[2] = 0.30f;
			break;
		case LiquidKind::Slime:
			p.waveScale = 76.0f;
			p.waveSpeed = 0.35f;
			p.normalScale = 0.75f;
			p.fresnel = 0.55f;
			p.clarity = 22.0f;
			p.foam = 6.0f;
			p.refract = 6.0f;
			p.blur = 24.0f;
			p.edgeFade = 6.0f;
			p.specExp = 96.0f;
			p.deepColor[0] = 0.03f; p.deepColor[1] = 0.14f; p.deepColor[2] = 0.02f;
			p.absorb[0] = 4.5f;     p.absorb[1] = 1.0f;     p.absorb[2] = 5.0f;
			p.foamColor[0] = 0.35f; p.foamColor[1] = 0.80f; p.foamColor[2] = 0.20f;
			p.emissive[0] = 0.08f;  p.emissive[1] = 0.48f;  p.emissive[2] = 0.05f;
			p.emissiveContrast = 0.35f;
			break;
		case LiquidKind::Lava:
			p.waveScale = 96.0f;
			p.waveSpeed = 0.25f;
			p.normalScale = 1.15f;
			p.fresnel = 0.20f;
			p.clarity = 8.0f;
			p.foam = 0.0f;
			p.refract = 0.0f;
			p.blur = 0.0f;
			p.edgeFade = 0.0f;
			p.specExp = 48.0f;
			p.deepColor[0] = 0.05f; p.deepColor[1] = 0.015f; p.deepColor[2] = 0.008f;
			p.absorb[0] = 6.0f;     p.absorb[1] = 8.0f;      p.absorb[2] = 10.0f;
			p.foamColor[0] = 0.0f;  p.foamColor[1] = 0.0f;   p.foamColor[2] = 0.0f;
			p.emissive[0] = 2.8f;   p.emissive[1] = 0.68f;   p.emissive[2] = 0.08f;
			p.emissiveContrast = 1.0f;
			break;
		case LiquidKind::Fall:
			p.waveScale = 64.0f;
			p.waveSpeed = 1.0f;
			p.normalScale = 1.0f;
			p.fresnel = 0.90f;
			p.clarity = 120.0f;
			p.foam = 0.0f;
			p.refract = 18.0f;
			p.blur = 14.0f;
			p.edgeFade = 0.0f;
			p.specExp = 256.0f;
			p.deepColor[0] = 0.04f; p.deepColor[1] = 0.12f; p.deepColor[2] = 0.18f;
			p.absorb[0] = 2.5f;     p.absorb[1] = 1.1f;     p.absorb[2] = 0.7f;
			p.foamColor[0] = 0.92f; p.foamColor[1] = 0.95f; p.foamColor[2] = 0.98f;
			break;
		case LiquidKind::None:
		default:
			break;
	}
	return p;
}

bool ParseLiquidKind(std::string_view token, LiquidKind& out)
{
	const std::string k = ToLower(token);
	if (k == "none")  { out = LiquidKind::None;  return true; }
	if (k == "water") { out = LiquidKind::Water; return true; }
	if (k == "slime") { out = LiquidKind::Slime; return true; }
	if (k == "lava")  { out = LiquidKind::Lava;  return true; }
	if (k == "fall")  { out = LiquidKind::Fall;  return true; }
	if (k == "swamp") { out = LiquidKind::Swamp; return true; }
	return false;
}

GlassParams DefaultGlassParams()
{
	GlassParams g{};
	g.ior       = 1.50f;
	g.thickness = 2.0f;
	g.roughness = 0.04f;
	g.fresnel   = 1.0f;
	g.opacity   = 0.12f;
	g.specular  = 1.0f;
	g.tint[0]   = 0.90f;
	g.tint[1]   = 0.96f;
	g.tint[2]   = 1.00f;
	return g;
}

EnergyParams DefaultEnergyParams(EnergyKind kind)
{
	EnergyParams e{};
	e.kind = kind;
	switch (kind)
	{
		case EnergyKind::Shield:
			e.color[0] = 0.22f; e.color[1] = 0.78f; e.color[2] = 1.00f;
			e.accent[0] = 0.82f; e.accent[1] = 0.96f; e.accent[2] = 1.00f;
			e.scale = 16.0f;
			e.speed = 1.6f;
			e.fresnel = 2.6f;
			e.intensity = 2.6f;
			e.edgeFade = 10.0f;
			e.distortion = 0.8f;
			e.opacity = 0.14f;
			break;
		case EnergyKind::Transporter:
			e.color[0] = 0.55f; e.color[1] = 0.82f; e.color[2] = 1.00f;
			e.accent[0] = 1.00f; e.accent[1] = 0.88f; e.accent[2] = 0.56f;
			e.scale = 22.0f;
			e.speed = 2.4f;
			e.fresnel = 1.8f;
			e.intensity = 3.2f;
			e.edgeFade = 14.0f;
			e.distortion = 1.5f;
			e.opacity = 0.45f;
			break;
		case EnergyKind::Forcefield:
		case EnergyKind::None:
		default:
			e.color[0] = 0.16f; e.color[1] = 0.65f; e.color[2] = 1.00f;
			e.accent[0] = 0.72f; e.accent[1] = 0.92f; e.accent[2] = 1.00f;
			e.scale = 10.0f;
			e.speed = 1.1f;
			e.fresnel = 2.2f;
			e.intensity = 2.1f;
			e.edgeFade = 20.0f;
			e.distortion = 1.1f;
			e.opacity = 0.22f;
			break;
	}
	return e;
}

bool ParseEnergyKind(std::string_view token, EnergyKind& out)
{
	const std::string k = ToLower(token);
	if (k == "none")        { out = EnergyKind::None;        return true; }
	if (k == "forcefield" || k == "barrier") { out = EnergyKind::Forcefield; return true; }
	if (k == "shield")      { out = EnergyKind::Shield;      return true; }
	if (k == "transporter" || k == "transport") { out = EnergyKind::Transporter; return true; }
	return false;
}

SssParams DefaultSssParams()
{
	SssParams s{};
	s.strength = 0.0f;
	s.color[0] = 0.85f;
	s.color[1] = 0.25f;
	s.color[2] = 0.15f;
	return s;
}

} // namespace df3::dfm
