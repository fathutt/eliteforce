/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_DFLS_H
#define DF3_ASSET_DFLS_H

// Compact binary lip-sync viseme track (.dfls) and Rhubarb TSV/JSON importer
// (MDL-09). Zero engine dependencies: shared by src/audio, tools/, and tests/.
//
// Binary layout (little-endian):
//   [0..3]   magic     = "DF3L"
//   [4..7]   version   = 1 (uint32)
//   [8..11]  durationMs (uint32)
//   [12..15] cueCount   (uint32, <= kMaxCues)
//   [16..]   cueCount * 8 bytes: { uint32 timeMs; uint8 viseme; uint8 pad[3]; }
//            Cues are strictly monotonic in timeMs (non-decreasing).

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace df3::dfls
{

constexpr uint32_t kMagic = 0x4C334644u; // "DF3L" little-endian
constexpr uint32_t kVersion = 1u;
constexpr uint32_t kMaxCues = 65536u;

// Preston Blair / Rhubarb Lip Sync 9 mouth shapes.
enum class Viseme : uint8_t
{
	X = 0, // Idle / closed rest
	A = 1, // Closed lips (M, B, P)
	B = 2, // Slightly open / clenched teeth (K, S, T, EE)
	C = 3, // Open mouth (EH, AE)
	D = 4, // Wide open (AA)
	E = 5, // Rounded medium (AO, ER)
	F = 6, // Upper teeth on lower lip (F, V)
	G = 7, // Tongue against roof (L)
	H = 8, // Narrow rounded (OW, UW, W)
	Count = 9
};

struct Cue
{
	uint32_t timeMs = 0;
	Viseme viseme = Viseme::X;
};

struct Track
{
	uint32_t durationMs = 0;
	std::vector<Cue> cues;
};

struct Sample
{
	Viseme viseme = Viseme::X;
	Viseme prevViseme = Viseme::X;
	float weight = 0.0f;   // 0..1 blend weight for `viseme` (or speech intensity)
	float openness = 0.0f; // 0..1 scalar mouth openness derived from viseme blend
};

// Character/viseme conversion helpers.
bool ParseVisemeChar(char c, Viseme& out);
char VisemeToChar(Viseme v);
float VisemeOpenness(Viseme v);

// Binary .dfls codec.
bool Encode(const Track& track, std::vector<uint8_t>& out, std::string& err);
bool Decode(const uint8_t* data, size_t size, Track& out, std::string& err);

// Rhubarb Lip Sync output parsers (TSV default format and JSON format).
bool ParseRhubarbTsv(const char* text, size_t len, Track& out, std::string& err);
bool ParseRhubarbJson(const char* text, size_t len, Track& out, std::string& err);

// Smoothly sample active viseme at `elapsedSec` with cosine crossfade across
// `blendWindowSec` around cue transitions.
Sample SampleViseme(const Track& track, float elapsedSec, float blendWindowSec = 0.045f);

// Convert a VFS sound path (e.g. "sound/chars/kyle/01kyk001.mp3") to its
// companion lip-sync path ("lipsync/chars/kyle/01kyk001.dfls").
std::string SoundPathToLipsyncPath(const char* soundPath);

// Deterministic amplitude-rung fallback when a line has no precomputed .dfls.
// `rung` follows S_VoiceRung semantics: 0 = not talking, -1 = silent pause, 1..4 = loudness.
Sample FallbackFromRung(int rung, int entityNum, int elapsedMs);

} // namespace df3::dfls

#endif // DF3_ASSET_DFLS_H
