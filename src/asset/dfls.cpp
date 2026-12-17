/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dfls.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace df3::dfls
{

namespace
{

void WriteU32(std::vector<uint8_t>& out, uint32_t v)
{
	out.push_back((uint8_t)(v & 0xFFu));
	out.push_back((uint8_t)((v >> 8) & 0xFFu));
	out.push_back((uint8_t)((v >> 16) & 0xFFu));
	out.push_back((uint8_t)((v >> 24) & 0xFFu));
}

uint32_t ReadU32(const uint8_t* p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

float Smoothstep01(float t)
{
	const float c = std::clamp(t, 0.0f, 1.0f);
	return c * c * (3.0f - 2.0f * c);
}

void SkipWs(const char* s, size_t len, size_t& i)
{
	while (i < len && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n'))
		++i;
}

bool ParseJsonNumber(const char* s, size_t len, size_t& i, double& out)
{
	SkipWs(s, len, i);
	if (i >= len)
		return false;
	const size_t start = i;
	if (s[i] == '-' || s[i] == '+')
		++i;
	bool digits = false;
	while (i < len && std::isdigit((unsigned char)s[i]))
	{
		digits = true;
		++i;
	}
	if (i < len && s[i] == '.')
	{
		++i;
		while (i < len && std::isdigit((unsigned char)s[i]))
		{
			digits = true;
			++i;
		}
	}
	if (!digits)
		return false;
	if (i < len && (s[i] == 'e' || s[i] == 'E'))
	{
		++i;
		if (i < len && (s[i] == '-' || s[i] == '+'))
			++i;
		bool expDigits = false;
		while (i < len && std::isdigit((unsigned char)s[i]))
		{
			expDigits = true;
			++i;
		}
		if (!expDigits)
			return false;
	}
	std::string tmp(s + start, i - start);
	char* endPtr = nullptr;
	out = std::strtod(tmp.c_str(), &endPtr);
	return endPtr == tmp.c_str() + tmp.size() && std::isfinite(out);
}

bool ParseJsonString(const char* s, size_t len, size_t& i, std::string& out)
{
	SkipWs(s, len, i);
	if (i >= len || s[i] != '"')
		return false;
	++i;
	out.clear();
	while (i < len)
	{
		const char c = s[i++];
		if (c == '"')
			return true;
		if (c == '\\')
		{
			if (i >= len)
				return false;
			out.push_back(s[i++]);
		}
		else
		{
			out.push_back(c);
		}
	}
	return false;
}

} // namespace

bool ParseVisemeChar(char c, Viseme& out)
{
	switch ((char)std::toupper((unsigned char)c))
	{
		case 'X': out = Viseme::X; return true;
		case 'A': out = Viseme::A; return true;
		case 'B': out = Viseme::B; return true;
		case 'C': out = Viseme::C; return true;
		case 'D': out = Viseme::D; return true;
		case 'E': out = Viseme::E; return true;
		case 'F': out = Viseme::F; return true;
		case 'G': out = Viseme::G; return true;
		case 'H': out = Viseme::H; return true;
		default: return false;
	}
}

char VisemeToChar(Viseme v)
{
	static constexpr char kTable[9] = { 'X', 'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H' };
	const uint8_t idx = (uint8_t)v;
	return idx < 9u ? kTable[idx] : 'X';
}

float VisemeOpenness(Viseme v)
{
	static constexpr float kOpenness[9] = {
		0.00f, // X: closed idle
		0.06f, // A: M/B/P pressed lips
		0.28f, // B: K/S/T slightly open
		0.62f, // C: EH/AE open
		1.00f, // D: AA wide open
		0.55f, // E: AO/ER rounded medium
		0.22f, // F: F/V lip-teeth
		0.36f, // G: L tongue-roof
		0.34f, // H: OW/UW narrow round
	};
	const uint8_t idx = (uint8_t)v;
	return idx < 9u ? kOpenness[idx] : 0.0f;
}

bool Encode(const Track& track, std::vector<uint8_t>& out, std::string& err)
{
	if (track.cues.size() > kMaxCues)
	{
		err = "dfls: cue count exceeds kMaxCues";
		return false;
	}
	uint32_t prevTime = 0;
	for (size_t i = 0; i < track.cues.size(); ++i)
	{
		const Cue& c = track.cues[i];
		if ((uint8_t)c.viseme >= (uint8_t)Viseme::Count)
		{
			err = "dfls: invalid viseme id";
			return false;
		}
		if (i > 0 && c.timeMs < prevTime)
		{
			err = "dfls: cues must be non-decreasing in timeMs";
			return false;
		}
		prevTime = c.timeMs;
	}

	out.clear();
	out.reserve(16u + track.cues.size() * 8u);
	WriteU32(out, kMagic);
	WriteU32(out, kVersion);
	WriteU32(out, track.durationMs);
	WriteU32(out, (uint32_t)track.cues.size());
	for (const Cue& c : track.cues)
	{
		WriteU32(out, c.timeMs);
		out.push_back((uint8_t)c.viseme);
		out.push_back(0u);
		out.push_back(0u);
		out.push_back(0u);
	}
	return true;
}

bool Decode(const uint8_t* data, size_t size, Track& out, std::string& err)
{
	out = Track{};
	if (!data || size < 16u)
	{
		err = "dfls: truncated header";
		return false;
	}
	const uint32_t magic = ReadU32(data + 0);
	if (magic != kMagic)
	{
		err = "dfls: bad magic";
		return false;
	}
	const uint32_t version = ReadU32(data + 4);
	if (version != kVersion)
	{
		err = "dfls: unsupported version";
		return false;
	}
	const uint32_t durationMs = ReadU32(data + 8);
	const uint32_t cueCount = ReadU32(data + 12);
	if (cueCount > kMaxCues)
	{
		err = "dfls: cueCount exceeds kMaxCues";
		return false;
	}
	const size_t expectedSize = 16u + (size_t)cueCount * 8u;
	if (size != expectedSize)
	{
		err = "dfls: payload size mismatch";
		return false;
	}

	out.durationMs = durationMs;
	out.cues.resize(cueCount);
	uint32_t prevTime = 0;
	for (uint32_t i = 0; i < cueCount; ++i)
	{
		const uint8_t* rec = data + 16u + (size_t)i * 8u;
		const uint32_t tMs = ReadU32(rec);
		const uint8_t vis = rec[4];
		if (vis >= (uint8_t)Viseme::Count)
		{
			out = Track{};
			err = "dfls: invalid viseme id in payload";
			return false;
		}
		if (i > 0 && tMs < prevTime)
		{
			out = Track{};
			err = "dfls: cues are not sorted by timeMs";
			return false;
		}
		out.cues[i].timeMs = tMs;
		out.cues[i].viseme = (Viseme)vis;
		prevTime = tMs;
	}
	return true;
}

bool ParseRhubarbTsv(const char* text, size_t len, Track& out, std::string& err)
{
	out = Track{};
	if (!text)
	{
		err = "dfls: null TSV input";
		return false;
	}

	size_t i = 0;
	uint32_t maxTimeMs = 0;
	while (i < len)
	{
		while (i < len && (text[i] == '\r' || text[i] == '\n' || text[i] == ' ' || text[i] == '\t'))
			++i;
		if (i >= len)
			break;
		size_t lineEnd = i;
		while (lineEnd < len && text[lineEnd] != '\n' && text[lineEnd] != '\r')
			++lineEnd;
		if (text[i] == '#')
		{
			i = lineEnd;
			continue;
		}

		// Parse "<seconds><tab/space><visemeChar>".
		size_t tokEnd = i;
		while (tokEnd < lineEnd && text[tokEnd] != '\t' && text[tokEnd] != ' ')
			++tokEnd;
		std::string secStr(text + i, tokEnd - i);
		char* endPtr = nullptr;
		const double sec = std::strtod(secStr.c_str(), &endPtr);
		if (endPtr != secStr.c_str() + secStr.size() || !std::isfinite(sec) || sec < 0.0)
		{
			err = "dfls: invalid timestamp in Rhubarb TSV";
			return false;
		}

		size_t visPos = tokEnd;
		while (visPos < lineEnd && (text[visPos] == '\t' || text[visPos] == ' '))
			++visPos;
		if (visPos >= lineEnd)
		{
			err = "dfls: missing viseme in Rhubarb TSV";
			return false;
		}
		Viseme v = Viseme::X;
		if (!ParseVisemeChar(text[visPos], v))
		{
			err = "dfls: unknown viseme in Rhubarb TSV";
			return false;
		}
		if (out.cues.size() >= kMaxCues)
		{
			err = "dfls: TSV exceeds kMaxCues";
			return false;
		}
		const uint32_t tMs = (uint32_t)std::llround(sec * 1000.0);
		if (!out.cues.empty() && tMs < out.cues.back().timeMs)
		{
			err = "dfls: unsorted timestamps in Rhubarb TSV";
			return false;
		}
		out.cues.push_back(Cue{ tMs, v });
		maxTimeMs = std::max(maxTimeMs, tMs);
		i = lineEnd;
	}

	if (out.cues.empty())
	{
		err = "dfls: empty Rhubarb TSV";
		return false;
	}
	out.durationMs = maxTimeMs;
	return true;
}

bool ParseRhubarbJson(const char* text, size_t len, Track& out, std::string& err)
{
	out = Track{};
	if (!text || len == 0)
	{
		err = "dfls: empty JSON input";
		return false;
	}

	// Scan for optional "duration": <num> and required "mouthCues": [ ... ].
	const std::string src(text, len);
	double durationSec = 0.0;
	const size_t durPos = src.find("\"duration\"");
	if (durPos != std::string::npos)
	{
		size_t p = src.find(':', durPos + 10);
		if (p != std::string::npos)
		{
			++p;
			double d = 0.0;
			if (ParseJsonNumber(text, len, p, d) && d >= 0.0)
				durationSec = d;
		}
	}

	const size_t cuesKey = src.find("\"mouthCues\"");
	if (cuesKey == std::string::npos)
	{
		err = "dfls: missing mouthCues in Rhubarb JSON";
		return false;
	}
	size_t i = src.find('[', cuesKey + 11);
	if (i == std::string::npos)
	{
		err = "dfls: malformed mouthCues array in Rhubarb JSON";
		return false;
	}
	++i;

	uint32_t maxEndMs = 0;
	while (i < len)
	{
		SkipWs(text, len, i);
		if (i >= len)
			break;
		if (text[i] == ']')
			break;
		if (text[i] == ',')
		{
			++i;
			continue;
		}
		if (text[i] != '{')
		{
			err = "dfls: expected cue object in mouthCues";
			return false;
		}
		++i;

		bool hasStart = false;
		bool hasVal = false;
		double startSec = 0.0;
		double endSec = 0.0;
		Viseme vis = Viseme::X;

		while (i < len)
		{
			SkipWs(text, len, i);
			if (i < len && text[i] == '}')
			{
				++i;
				break;
			}
			if (i < len && text[i] == ',')
			{
				++i;
				continue;
			}
			std::string key;
			if (!ParseJsonString(text, len, i, key))
			{
				err = "dfls: malformed key in mouthCues object";
				return false;
			}
			SkipWs(text, len, i);
			if (i >= len || text[i] != ':')
			{
				err = "dfls: expected ':' in mouthCues object";
				return false;
			}
			++i;
			if (key == "start")
			{
				if (!ParseJsonNumber(text, len, i, startSec) || startSec < 0.0)
				{
					err = "dfls: invalid start time in mouthCues";
					return false;
				}
				hasStart = true;
			}
			else if (key == "end")
			{
				if (!ParseJsonNumber(text, len, i, endSec) || endSec < 0.0)
				{
					err = "dfls: invalid end time in mouthCues";
					return false;
				}
			}
			else if (key == "value")
			{
				std::string val;
				if (!ParseJsonString(text, len, i, val) || val.empty() || !ParseVisemeChar(val[0], vis))
				{
					err = "dfls: invalid viseme value in mouthCues";
					return false;
				}
				hasVal = true;
			}
			else
			{
				// Skip unknown scalar value cleanly.
				SkipWs(text, len, i);
				if (i < len && text[i] == '"')
				{
					std::string dummy;
					if (!ParseJsonString(text, len, i, dummy))
						return err = "dfls: unterminated string", false;
				}
				else
				{
					while (i < len && text[i] != ',' && text[i] != '}')
						++i;
				}
			}
		}

		if (!hasStart || !hasVal)
		{
			err = "dfls: mouthCue missing start or value";
			return false;
		}
		if (out.cues.size() >= kMaxCues)
		{
			err = "dfls: JSON exceeds kMaxCues";
			return false;
		}
		const uint32_t tMs = (uint32_t)std::llround(startSec * 1000.0);
		if (!out.cues.empty() && tMs < out.cues.back().timeMs)
		{
			err = "dfls: unsorted mouthCues in Rhubarb JSON";
			return false;
		}
		out.cues.push_back(Cue{ tMs, vis });
		maxEndMs = std::max(maxEndMs, (uint32_t)std::llround(std::max(startSec, endSec) * 1000.0));
	}

	if (out.cues.empty())
	{
		err = "dfls: mouthCues array is empty";
		return false;
	}
	const uint32_t durMs = (uint32_t)std::llround(durationSec * 1000.0);
	out.durationMs = std::max(durMs, maxEndMs);
	return true;
}

Sample SampleViseme(const Track& track, float elapsedSec, float blendWindowSec)
{
	Sample out{};
	if (track.cues.empty() || elapsedSec < 0.0f)
		return out;

	const float elapsedMsF = elapsedSec * 1000.0f;
	if (track.durationMs > 0u && elapsedMsF > (float)track.durationMs + 100.0f)
		return out;

	const uint32_t elapsedMs = (uint32_t)elapsedMsF;
	// Upper bound finds first cue with timeMs > elapsedMs.
	auto it = std::upper_bound(
		track.cues.begin(),
		track.cues.end(),
		elapsedMs,
		[](uint32_t t, const Cue& c) { return t < c.timeMs; });

	size_t idx = 0;
	if (it == track.cues.begin())
	{
		// Before first cue -> idle X blending into first cue if close.
		out.viseme = Viseme::X;
		out.prevViseme = Viseme::X;
		out.weight = 0.0f;
		out.openness = 0.0f;
		return out;
	}
	idx = (size_t)(it - track.cues.begin()) - 1u;

	const Cue& cur = track.cues[idx];
	out.viseme = cur.viseme;
	out.prevViseme = (idx > 0u) ? track.cues[idx - 1u].viseme : Viseme::X;

	const float windowMs = std::max(0.0f, blendWindowSec * 1000.0f);
	float blend = 1.0f;
	if (windowMs > 0.5f && idx > 0u)
	{
		const float dtSinceCue = elapsedMsF - (float)cur.timeMs;
		if (dtSinceCue < windowMs)
			blend = Smoothstep01(dtSinceCue / windowMs);
	}

	out.weight = (cur.viseme == Viseme::X) ? (1.0f - blend) : blend;
	if (cur.viseme == Viseme::X && out.prevViseme == Viseme::X)
		out.weight = 0.0f;
	else if (cur.viseme != Viseme::X)
		out.weight = std::clamp(blend, 0.0f, 1.0f);

	const float openPrev = VisemeOpenness(out.prevViseme);
	const float openCur = VisemeOpenness(out.viseme);
	out.openness = openPrev + (openCur - openPrev) * blend;
	return out;
}

std::string SoundPathToLipsyncPath(const char* soundPath)
{
	if (!soundPath || !*soundPath)
		return {};
	std::string p;
	p.reserve(std::strlen(soundPath) + 16);
	for (const char* s = soundPath; *s; ++s)
	{
		char c = (*s == '\\') ? '/' : (char)std::tolower((unsigned char)*s);
		if (c == '/' && p.empty())
			continue; // strip leading slash
		p.push_back(c);
	}
	if (p.rfind("sound/", 0) == 0)
		p.erase(0, 6);
	else if (p.rfind("lipsync/", 0) == 0)
		p.erase(0, 8);

	// Strip audio extension if present.
	const size_t slash = p.rfind('/');
	const size_t dot = p.rfind('.');
	if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
		p.erase(dot);
	if (p.empty())
		return {};
	return "lipsync/" + p + ".dfls";
}

Sample FallbackFromRung(int rung, int entityNum, int elapsedMs)
{
	Sample out{};
	if (rung <= 0)
	{
		// 0 = not talking, -1 = silent pause between syllables -> rest X.
		out.viseme = Viseme::X;
		out.prevViseme = Viseme::X;
		out.weight = 0.0f;
		out.openness = 0.0f;
		return out;
	}

	// Deterministic syllable-rate hash (~90 ms buckets) selects natural mouth shapes
	// matched to the loudness rung without touching any RNG or audio mixer state.
	const uint32_t bucket = (uint32_t)(std::max(0, elapsedMs) / 90);
	uint32_t h = (uint32_t)entityNum * 2654435761u ^ bucket * 2246822519u;
	h ^= h >> 15;
	h *= 2246822519u;
	h ^= h >> 13;

	switch (rung)
	{
		case 1:
			out.viseme = (h & 1u) ? Viseme::B : ((h & 2u) ? Viseme::F : Viseme::A);
			out.weight = 0.45f;
			break;
		case 2:
			out.viseme = (h & 1u) ? Viseme::G : ((h & 2u) ? Viseme::H : Viseme::B);
			out.weight = 0.68f;
			break;
		case 3:
			out.viseme = (h & 1u) ? Viseme::C : Viseme::E;
			out.weight = 0.85f;
			break;
		default:
			out.viseme = (h & 3u) == 0u ? Viseme::E : Viseme::D;
			out.weight = 1.0f;
			break;
	}
	out.prevViseme = out.viseme;
	out.openness = VisemeOpenness(out.viseme) * out.weight;
	return out;
}

} // namespace df3::dfls
