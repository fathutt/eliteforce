// PRF-04: Pure C++20 upscaler math, config clamping, and CPU reference kernels
// for Lanczos2 and AMD FidelityFX FSR 1.0 (EASU + RCAS, MIT algorithm).
// Zero Vulkan or engine dependencies so tests/upscale_test.cpp links directly.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace df3::upscale {

enum class Mode : int {
	Off      = 0,
	Lanczos2 = 1,
	Fsr1     = 2,
};

struct RenderSize {
	uint32_t width = 0;
	uint32_t height = 0;
	bool scaled = false;
};

struct EasuConstants {
	float con0[4] = { 1.0f, 1.0f, 0.0f, 0.0f }; // src/dst scale (xy), 0.5*src/dst - 0.5 (zw)
	float srcSize[2] = { 1.0f, 1.0f };
	float dstSize[2] = { 1.0f, 1.0f };
};

inline constexpr float kMinScale = 0.50f;
inline constexpr float kMaxScale = 1.00f;
inline constexpr float kMinSharpnessStops = 0.0f;
inline constexpr float kMaxSharpnessStops = 2.0f;
inline constexpr float kDefaultSharpnessStops = 0.2f;
inline constexpr float kRcasLimit = 0.1875f; // 0.25 - 1/16 (AMD FSR 1.0 RCAS limit)
inline constexpr uint32_t kMinRenderDim = 64u;

inline Mode ClampMode(int rawMode) {
	if (rawMode <= 0) return Mode::Off;
	if (rawMode == 1) return Mode::Lanczos2;
	return Mode::Fsr1;
}

inline float ClampScale(float rawScale) {
	if (!std::isfinite(rawScale)) {
		return kMaxScale;
	}
	return std::clamp(rawScale, kMinScale, kMaxScale);
}

inline float ClampSharpnessStops(float rawStops) {
	if (!std::isfinite(rawStops)) {
		return kDefaultSharpnessStops;
	}
	return std::clamp(rawStops, kMinSharpnessStops, kMaxSharpnessStops);
}

// AMD FSR 1.0 RCAS sharpness conversion: 0.0 stops = max sharpening (1.0),
// 0.2 stops = recommended default (~0.87), 2.0 stops = softest (0.25).
inline float BuildRcasSharpness(float stops) {
	return std::exp2(-ClampSharpnessStops(stops));
}

// Computes internal render dimensions when r_upscale > 0 and neither custom
// r_renderScale nor r_ext_supersample is active. Rounds to even pixels (>= 64).
inline RenderSize ComputeRenderSize(uint32_t windowWidth,
                                    uint32_t windowHeight,
                                    Mode mode,
                                    float rawScale,
                                    bool customRenderScaleActive,
                                    bool supersampleActive) {
	RenderSize out{};
	out.width = windowWidth;
	out.height = windowHeight;
	out.scaled = false;

	if (windowWidth == 0 || windowHeight == 0 ||
	    mode == Mode::Off || customRenderScaleActive || supersampleActive) {
		return out;
	}

	const float scale = ClampScale(rawScale);
	if (scale >= 0.999f) {
		return out;
	}

	auto scaleDim = [](uint32_t dim, float s) -> uint32_t {
		const uint32_t minD = std::min(dim, kMinRenderDim);
		const float raw = static_cast<float>(dim) * s;
		uint32_t rounded = static_cast<uint32_t>(std::lround(raw * 0.5f) * 2.0f);
		return std::clamp(rounded, minD, dim);
	};

	out.width = scaleDim(windowWidth, scale);
	out.height = scaleDim(windowHeight, scale);
	out.scaled = (out.width != windowWidth || out.height != windowHeight);
	return out;
}

inline EasuConstants BuildEasuConstants(uint32_t srcWidth,
                                        uint32_t srcHeight,
                                        uint32_t dstWidth,
                                        uint32_t dstHeight) {
	EasuConstants c{};
	const float sw = static_cast<float>(std::max(srcWidth, 1u));
	const float sh = static_cast<float>(std::max(srcHeight, 1u));
	const float dw = static_cast<float>(std::max(dstWidth, 1u));
	const float dh = static_cast<float>(std::max(dstHeight, 1u));

	const float sx = sw / dw;
	const float sy = sh / dh;
	c.con0[0] = sx;
	c.con0[1] = sy;
	c.con0[2] = 0.5f * sx - 0.5f;
	c.con0[3] = 0.5f * sy - 0.5f;
	c.srcSize[0] = sw;
	c.srcSize[1] = sh;
	c.dstSize[0] = dw;
	c.dstSize[1] = dh;
	return c;
}

// CPU reference Lanczos2 (a = 2) weight for deterministic math testing.
inline float Lanczos2Weight(float x) {
	constexpr float kPi = 3.14159265358979323846f;
	const float ax = std::fabs(x);
	if (ax < 1e-5f) {
		return 1.0f;
	}
	if (ax >= 2.0f) {
		return 0.0f;
	}
	const float pix = kPi * ax;
	const float pixHalf = 0.5f * pix;
	return (std::sin(pix) / pix) * (std::sin(pixHalf) / pixHalf);
}

// Evaluates a normalized 4-tap Lanczos2 1D row at fractional offset frac in [0, 1).
inline float EvalLanczos2Row(const float taps[4], float frac) {
	const float w0 = Lanczos2Weight(frac + 1.0f);
	const float w1 = Lanczos2Weight(frac);
	const float w2 = Lanczos2Weight(1.0f - frac);
	const float w3 = Lanczos2Weight(2.0f - frac);
	const float sum = w0 + w1 + w2 + w3;
	if (std::fabs(sum) < 1e-6f) {
		return taps[1];
	}
	return (taps[0] * w0 + taps[1] * w1 + taps[2] * w2 + taps[3] * w3) / sum;
}

// CPU reference single-channel AMD FSR 1.0 RCAS 5-tap cross filter (b, d, e, f, h).
inline float EvalRcasSample(float b, float d, float e, float f, float h, float sharpnessLinear) {
	const float mn4 = std::min(std::min(b, d), std::min(f, h));
	const float mx4 = std::max(std::max(b, d), std::max(f, h));

	const float mn = std::min(mn4, e);
	const float mx = std::max(mx4, e);

	const float denomMin = std::max(4.0f * mx, 1e-5f);
	const float hitMin = mn / denomMin;
	const float denomMax = std::min(4.0f * mn - 4.0f, -1e-5f);
	const float hitMax = (1.0f - mx) / denomMax;

	const float lobeRaw = std::max(-hitMin, hitMax);
	const float lobe = std::max(-kRcasLimit, std::min(lobeRaw, 0.0f)) * std::clamp(sharpnessLinear, 0.0f, 1.0f);

	const float out = (lobe * (b + d + f + h) + e) / (4.0f * lobe + 1.0f);
	return std::clamp(out, 0.0f, 1.0f);
}

} // namespace df3::upscale
