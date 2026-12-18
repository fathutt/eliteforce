/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// CIN-16: Standalone, engine-agnostic cinematic audio-stem & cue timeline
// parser and runner (@version 1, @kind data .dfscript).
// Designed for direct reuse across DF1, DF2, and DF3 (DF-Shared-AV-Spec 1.3-1.4).

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace df3::cin
{

enum class CueChannel : uint8_t
{
	Auto  = 0,
	Voice = 1,
	Sfx   = 2,
};

struct AudioStems
{
	std::string music; // Routed to s_musicvolume
	std::string sfx;   // Routed to s_volume
	std::string voice; // Routed to s_volumeVoice (localized via s_language)

	bool Empty() const { return music.empty() && sfx.empty() && voice.empty(); }
};

struct Cue
{
	std::string id;
	int64_t     atMs       = 0;
	std::string sound;
	CueChannel  channel    = CueChannel::Auto;
	std::string speaker;
	std::string text;       // StringEd key or literal text for UI-08 subtitles
	int64_t     durationMs = 0;
};

struct Timeline
{
	AudioStems       audio;
	std::vector<Cue> cues; // Sorted stably by atMs ascending
};

// Default subtitle display duration when a cue sets `text` without `duration_ms`.
inline constexpr int64_t kDefaultSubtitleDurationMs = 3500;

// Parse a cinematic timeline `.dfscript` (@version 1, @kind data).
// On error returns false and writes a diagnostic into `err`.
bool ParseTimeline( const char *text, const char *path, Timeline &out, std::string &err );

// Resolve a localized audio stem path (preferring language-specific variant when
// `language` is non-empty and not "english", probing `.ogg` and `.wav` if extensionless).
std::string ResolveStemPath( const std::string &rawPath,
                             const std::string &language,
                             bool tryLocalized,
                             const std::function<bool( const char * )> &existsFn );

// Deterministic playback runner driven by `movieTimeUs` (audio master clock or wall clock).
class TimelineRunner
{
public:
	using SoundCallback    = std::function<void( const Cue &cue )>;
	using SubtitleCallback = std::function<void( const std::string &speaker, const std::string &text )>;

	void Load( Timeline tl );
	void Clear();
	void Reset();

	bool HasTimeline() const { return loaded_; }
	bool HasActiveSubtitle() const { return activeSubIndex_ >= 0; }
	const Timeline &GetTimeline() const { return timeline_; }

	// Advance playback to `movieTimeUs`, firing each sound cue at most once and
	// emitting subtitle transitions (including empty speaker/text when expired).
	void Advance( int64_t movieTimeUs,
	              const SoundCallback &onSound,
	              const SubtitleCallback &onSubtitle );

private:
	Timeline          timeline_;
	std::vector<bool> soundFired_;
	int               activeSubIndex_ = -1;
	bool              loaded_         = false;
};

} // namespace df3::cin
