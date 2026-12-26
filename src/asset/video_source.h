/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_VIDEO_SOURCE_H
#define DF3_ASSET_VIDEO_SOURCE_H

// Codec-agnostic frame-source interface decoupling the cinematic player from
// container/codec internals (CIN-06, DF-Shared-AV-Spec section 1).
// Zero engine runtime dependencies so playback logic and codecs can be unit
// tested in isolation with mock sources.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace df3::video
{

enum class Codec : uint8_t
{
	None = 0,
	Vp9 = 2, // WebM + VP9 profile 0 (DF-Shared-AV-Spec 1.2)
	Av1 = 3, // Reserved codec ID (DF-Shared-AV-Spec 1.8), no decoder built yet
};

enum class ColorMatrix : uint8_t
{
	Bt709 = 0,
	Bt601 = 1,
};

enum class StepResult : int8_t
{
	Error = -1,
	Ok = 0,
	End = 1,
};

struct Info
{
	Codec codec = Codec::None;
	uint32_t width = 0;
	uint32_t height = 0;
	double frameSeconds = 0.0;
	double durationSeconds = 0.0;
	bool hasAudio = false;
	uint32_t audioRate = 0;
	uint32_t audioChannels = 0;
};

struct Frame
{
	const uint8_t* rgba = nullptr;         // width * height * 4 (RGBA8, straight)
	const uint8_t* yuvPlanes[3] = {};      // optional raw Y/U/V planes (spec 1.6)
	int32_t yuvStride[3] = {};
	uint32_t width = 0;
	uint32_t height = 0;
	int64_t ptsUs = 0;
	ColorMatrix matrix = ColorMatrix::Bt709;
	bool limitedRange = true;
};

// Streaming audio callback: interleaved s16 PCM frames.
using AudioCallback = void (*)(const int16_t* samples, int numFrames,
							   int sampleRate, int channels, void* user);

class IFrameSource
{
public:
	virtual ~IFrameSource() = default;

	virtual const Info& GetInfo() const = 0;

	// Advance playback to movieTimeUs (microseconds since start).
	// Delivers decoded audio up to movieTimeUs via onAudio (if non-null).
	// Sets *outFrameUpdated to true if a new video frame became current.
	virtual StepResult Step(int64_t movieTimeUs, AudioCallback onAudio, void* user,
							bool* outFrameUpdated) = 0;

	// Returns true and fills *out if a current decoded frame is available.
	virtual bool GetCurrentFrame(Frame* out) const = 0;

	// Rewinds to frame 0 (used for CIN_loop).
	virtual bool Reset() = 0;
};

struct SourceOpener
{
	const char* name = nullptr;
	Codec codec = Codec::None;
	// Returns nullptr and leaves outErr empty if bytes are not this container.
	// Returns nullptr with non-empty outErr on a hard refusal (e.g. AV1, missing Cues).
	std::unique_ptr<IFrameSource> (*open)(std::vector<uint8_t> bytes, std::string& outErr) = nullptr;
};

// Probes openers in order until one accepts the stream or issues a hard refusal.
std::unique_ptr<IFrameSource> OpenFromBytes(const SourceOpener* openers, size_t count,
											std::vector<uint8_t> bytes, std::string& outErr);

// Computes the 3x4 YUV -> RGB rows (y, u, v in [0..1]) for matrix + range
// matching DF-Shared-AV-Spec 1.2 (limited 16..235 / 16..240 vs full 0..255).
void YuvToRgbRows(ColorMatrix matrix, bool limitedRange, float rows[3][4]);

// Converts 8-bit 4:2:0 YUV planes into packed RGBA8 (alpha = 255).
void ConvertYuv420ToRgba(const uint8_t* const planes[3], const int32_t stride[3],
						 uint32_t width, uint32_t height,
						 ColorMatrix matrix, bool limitedRange,
						 uint8_t* outRgba,
						 uint8_t xChromaShift = 1,
						 uint8_t yChromaShift = 1);

const char* CodecName(Codec codec);

} // namespace df3::video

#endif // DF3_ASSET_VIDEO_SOURCE_H
