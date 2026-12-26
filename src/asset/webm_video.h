/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_WEBM_VIDEO_H
#define DF3_ASSET_WEBM_VIDEO_H

// WebM container demux (nestegg, ISC) + VP9 profile 0 decoder (libvpx, BSD-3).
// Ported from DF1/DF2 per DF-Shared-AV-Spec section 1 (CIN-07).
// AV1 codec ID is explicitly recognized and refused with Av1NotBuilt (spec 1.8).

#include "video_source.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace df3::video
{

enum class WebmVideoResult : uint8_t
{
	Ok = 0,
	End,
	NotWebm,
	Broken,
	BadTracks,
	NotVp9,
	Av1NotBuilt, // AV1 reserved by DF-Shared-AV-Spec 1.8, decoder not built
	NoCues,
	OddSize,
	DecodeFailed,
	NotProfile0,
	BadColour,
	NotVorbis,
};

struct WebmVideoInfo
{
	uint32_t width = 0;
	uint32_t height = 0;
	double frameSeconds = 0.0;
	double durationSeconds = 0.0;
	bool hasAudio = false;
	uint32_t audioRate = 0;
	uint32_t audioChannels = 0;
};

struct WebmAudioPacket
{
	std::vector<uint8_t> data;
	double seconds = 0.0;
};

struct WebmVideoFrame
{
	const uint8_t* plane[3] = {};
	int32_t stride[3] = {};
	uint32_t width = 0;
	uint32_t height = 0;
	double seconds = 0.0;
	bool limitedRange = true;
	ColorMatrix matrix = ColorMatrix::Bt709;
	uint8_t xChromaShift = 1;
	uint8_t yChromaShift = 1;
};

class WebmVideo
{
public:
	WebmVideo();
	~WebmVideo();
	WebmVideo(const WebmVideo&) = delete;
	WebmVideo& operator=(const WebmVideo&) = delete;

	WebmVideoResult Open(std::vector<uint8_t> bytes, int32_t threads = 1);
	WebmVideoResult OpenFile(const char* path, int32_t threads = 1);
	const WebmVideoInfo& GetInfo() const;
	WebmVideoResult NextFrame(WebmVideoFrame* out);
	const std::vector<std::vector<uint8_t>>& AudioHeaders() const;
	WebmVideoResult NextAudio(WebmAudioPacket* out);
	void Close();

private:
	struct State;
	WebmVideoResult Start(std::unique_ptr<State> state, int32_t threads);
	std::unique_ptr<State> m_state;
};

const char* WebmVideoResultText(WebmVideoResult result);

} // namespace df3::video

#endif // DF3_ASSET_WEBM_VIDEO_H
