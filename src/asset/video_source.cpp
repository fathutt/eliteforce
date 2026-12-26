/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "video_source.h"

#include <cmath>

namespace df3::video
{

const char* CodecName(Codec codec)
{
	switch (codec)
	{
	case Codec::Vp9: return "vp9";
	case Codec::Av1: return "av1";
	default:         return "none";
	}
}

std::unique_ptr<IFrameSource> OpenFromBytes(const SourceOpener* openers, size_t count,
											std::vector<uint8_t> bytes, std::string& outErr)
{
	outErr.clear();
	if (!openers || count == 0 || bytes.empty())
	{
		outErr = "video: empty input or no openers registered";
		return nullptr;
	}

	for (size_t i = 0; i < count; ++i)
	{
		if (!openers[i].open)
			continue;
		std::string err;
		std::vector<uint8_t> copy = (i + 1 < count) ? bytes : std::move(bytes);
		std::unique_ptr<IFrameSource> src = openers[i].open(std::move(copy), err);
		if (src)
			return src;
		if (!err.empty())
		{
			// Hard refusal from a matching container (e.g. AV1_NOT_BUILT, NO_CUES).
			outErr = std::move(err);
			return nullptr;
		}
	}

	outErr = "video: no registered codec recognized the stream";
	return nullptr;
}

void YuvToRgbRows(ColorMatrix matrix, bool limitedRange, float rows[3][4])
{
	// Kr, Kb coefficients (ITU-R BT.709 vs BT.601).
	const float kr = (matrix == ColorMatrix::Bt601) ? 0.2990f : 0.2126f;
	const float kb = (matrix == ColorMatrix::Bt601) ? 0.1140f : 0.0722f;
	const float kg = 1.0f - kr - kb;

	const float yScale = limitedRange ? (255.0f / 219.0f) : 1.0f;
	const float yBias = limitedRange ? (16.0f / 255.0f) : 0.0f;
	const float cScale = limitedRange ? (255.0f / 224.0f) : 1.0f;
	const float cMid = 128.0f / 255.0f;

	const float rv = 2.0f * (1.0f - kr) * cScale;
	const float gu = -2.0f * kb * (1.0f - kb) / kg * cScale;
	const float gv = -2.0f * kr * (1.0f - kr) / kg * cScale;
	const float bu = 2.0f * (1.0f - kb) * cScale;

	rows[0][0] = yScale; rows[0][1] = 0.0f; rows[0][2] = rv;   rows[0][3] = -yScale * yBias - rv * cMid;
	rows[1][0] = yScale; rows[1][1] = gu;   rows[1][2] = gv;   rows[1][3] = -yScale * yBias - (gu + gv) * cMid;
	rows[2][0] = yScale; rows[2][1] = bu;   rows[2][2] = 0.0f; rows[2][3] = -yScale * yBias - bu * cMid;
}

void ConvertYuv420ToRgba(const uint8_t* const planes[3], const int32_t stride[3],
						 uint32_t width, uint32_t height,
						 ColorMatrix matrix, bool limitedRange,
						 uint8_t* outRgba,
						 uint8_t xChromaShift,
						 uint8_t yChromaShift)
{
	if (!planes || !planes[0] || !planes[1] || !planes[2] || !outRgba || width == 0 || height == 0)
		return;

	// Fixed-point 14-bit coefficients for fast 1080p conversion.
	float frows[3][4];
	YuvToRgbRows(matrix, limitedRange, frows);

	constexpr int kShift = 14;
	constexpr float kScale = float(1 << kShift);
	const int32_t cy  = (int32_t)std::lround(frows[0][0] * kScale);
	const int32_t crv = (int32_t)std::lround(frows[0][2] * kScale);
	const int32_t cgu = (int32_t)std::lround(frows[1][1] * kScale);
	const int32_t cgv = (int32_t)std::lround(frows[1][2] * kScale);
	const int32_t cbu = (int32_t)std::lround(frows[2][1] * kScale);
	const int32_t rBias = (int32_t)std::lround(frows[0][3] * 255.0f * kScale) + (1 << (kShift - 1));
	const int32_t gBias = (int32_t)std::lround(frows[1][3] * 255.0f * kScale) + (1 << (kShift - 1));
	const int32_t bBias = (int32_t)std::lround(frows[2][3] * 255.0f * kScale) + (1 << (kShift - 1));

	auto clampByte = [](int32_t v) -> uint8_t {
		const int32_t s = v >> kShift;
		if (s <= 0) return 0u;
		if (s >= 255) return 255u;
		return (uint8_t)s;
	};

	const uint8_t* yPlane = planes[0];
	const uint8_t* uPlane = planes[1];
	const uint8_t* vPlane = planes[2];
	const int32_t yStride = stride[0];
	const int32_t uStride = stride[1];
	const int32_t vStride = stride[2];

	for (uint32_t y = 0; y < height; ++y)
	{
		const uint8_t* yRow = yPlane + (size_t)y * (size_t)yStride;
		const uint8_t* uRow = uPlane + (size_t)(y >> yChromaShift) * (size_t)uStride;
		const uint8_t* vRow = vPlane + (size_t)(y >> yChromaShift) * (size_t)vStride;
		uint8_t* dst = outRgba + (size_t)y * (size_t)width * 4u;

		for (uint32_t x = 0; x < width; ++x)
		{
			const int32_t Y = (int32_t)yRow[x];
			const int32_t U = (int32_t)uRow[x >> xChromaShift];
			const int32_t V = (int32_t)vRow[x >> xChromaShift];
			const int32_t yTerm = cy * Y;

			dst[0] = clampByte(yTerm + crv * V + rBias);
			dst[1] = clampByte(yTerm + cgu * U + cgv * V + gBias);
			dst[2] = clampByte(yTerm + cbu * U + bBias);
			dst[3] = 255u;
			dst += 4;
		}
	}
}

} // namespace df3::video
