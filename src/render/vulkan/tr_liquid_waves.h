/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_RENDER_VULKAN_TR_LIQUID_WAVES_H
#define DF3_RENDER_VULKAN_TR_LIQUID_WAVES_H

// VOL-04 + VOL-21: Pure C++ Gerstner wave evaluator (mirrors liquid.tmpl) and
// 16-slot analytical water-ripple ring buffer (mirrors liquid_frag.tmpl).
// Zero engine/Vulkan dependencies so liquid_waves_test runs standalone.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace df3::liquid
{

inline constexpr uint32_t kMaxWaterRipples = 16;
inline constexpr float kRippleLifetimeSec = 3.5f;
inline constexpr float kRippleSpeedUps = 96.0f;
inline constexpr float kRippleVerticalRange = 48.0f;
inline constexpr float kRippleDedupDistSq = 64.0f; // 8 units
inline constexpr float kRippleDedupTimeSec = 0.08f;

struct GerstnerWaveSpec
{
	float dirX;
	float dirY;
	float wavelength;
	float steepness;
	float amplitude;
};

// Keep in exact sync with assets/shaders/glsl/liquid.tmpl (VOL-04).
// Wavelengths stay well above the 64u VOL-06 mesh Nyquist (128u).
inline constexpr GerstnerWaveSpec kGerstnerWaves[4] = {
	{  0.86026f,  0.50985f, 420.0f, 0.22f, 1.2f },
	{ -0.36966f,  0.92917f, 311.0f, 0.18f, 0.8f },
	{  0.28918f, -0.95727f, 239.0f, 0.15f, 0.5f },
	{ -0.91167f, -0.41092f, 181.0f, 0.12f, 0.3f },
};

struct GerstnerResult
{
	float pos[3];
	float normal[3];
};

inline GerstnerResult EvalGerstner(const float inPos[3],
								   const float inNormal[3],
								   float timeSec,
								   float waveScale,
								   float waveSpeed,
								   float normalScale,
								   bool isExplicitFall,
								   bool isLava) noexcept
{
	GerstnerResult res{};
	res.pos[0] = inPos[0];
	res.pos[1] = inPos[1];
	res.pos[2] = inPos[2];

	const float nLen = std::sqrt(inNormal[0] * inNormal[0] + inNormal[1] * inNormal[1] + inNormal[2] * inNormal[2]);
	const float nx = (nLen > 1e-6f) ? (inNormal[0] / nLen) : 0.0f;
	const float ny = (nLen > 1e-6f) ? (inNormal[1] / nLen) : 0.0f;
	const float nz = (nLen > 1e-6f) ? (inNormal[2] / nLen) : 1.0f;
	res.normal[0] = nx;
	res.normal[1] = ny;
	res.normal[2] = nz;

	if (isExplicitFall || std::fabs(nz) <= 0.7f || normalScale <= 0.001f)
		return res;

	const float scale = 96.0f / std::max(waveScale, 1.0f);
	const float t = timeSec * waveSpeed;
	const float ampScale = std::clamp(normalScale, 0.0f, 2.0f) * (isLava ? 0.35f : 1.0f);
	constexpr float kTwoPi = 6.28318530718f;
	constexpr float kGravityUnits = 385.826f; // 9.8 m/s^2 in DF3 units (39.37 u/m)

	float dx = 0.0f, dy = 0.0f, dz = 0.0f;
	float tx = 1.0f, ty = 0.0f, tz = 0.0f;
	float bx = 0.0f, by = 1.0f, bz = 0.0f;

	for (int i = 0; i < 4; ++i)
	{
		const GerstnerWaveSpec& w = kGerstnerWaves[i];
		const float k = kTwoPi / w.wavelength;
		const float omega = std::sqrt(kGravityUnits * k);
		const float a = w.amplitude * ampScale;
		const float phi = k * (w.dirX * inPos[0] * scale + w.dirY * inPos[1] * scale) + omega * t;
		const float s = std::sin(phi);
		const float c = std::cos(phi);

		const float qa = w.steepness * a;
		dx += qa * w.dirX * c;
		dy += qa * w.dirY * c;
		dz += a * s;

		const float wa = k * a * scale;
		const float qwaS = w.steepness * wa * s;
		const float waC = wa * c;

		tx -= w.dirX * w.dirX * qwaS;
		ty -= w.dirX * w.dirY * qwaS;
		tz += w.dirX * waC;

		bx -= w.dirX * w.dirY * qwaS;
		by -= w.dirY * w.dirY * qwaS;
		bz += w.dirY * waC;
	}

	// Continuous Gram-Schmidt tangent frame so tilted pools preserve their base normal.
	float stx = 1.0f - nx * nx;
	float sty = -ny * nx;
	float stz = -nz * nx;
	const float stLen = std::sqrt(stx * stx + sty * sty + stz * stz);
	if (stLen > 1e-6f) { stx /= stLen; sty /= stLen; stz /= stLen; }
	const float sbx = ny * stz - nz * sty;
	const float sby = nz * stx - nx * stz;
	const float sbz = nx * sty - ny * stx;

	res.pos[0] = inPos[0] + stx * dx + sbx * dy + nx * dz;
	res.pos[1] = inPos[1] + sty * dx + sby * dy + ny * dz;
	res.pos[2] = inPos[2] + stz * dx + sbz * dy + nz * dz;

	// cross(T, B) in surface tangent frame (surfT, surfB, norm).
	float gx = ty * bz - tz * by;
	float gy = tz * bx - tx * bz;
	float gz = tx * by - ty * bx;
	const float gLen = std::sqrt(gx * gx + gy * gy + gz * gz);
	if (gLen > 1e-6f)
	{
		gx /= gLen; gy /= gLen; gz /= gLen;
		const float rx = stx * gx + sbx * gy + nx * gz;
		const float ry = sty * gx + sby * gy + ny * gz;
		const float rz = stz * gx + sbz * gy + nz * gz;
		const float rLen = std::sqrt(rx * rx + ry * ry + rz * rz);
		if (rLen > 1e-6f)
		{
			res.normal[0] = rx / rLen;
			res.normal[1] = ry / rLen;
			res.normal[2] = rz / rLen;
		}
	}
	return res;
}

struct WaterRipple
{
	float x = 0.0f;
	float y = 0.0f;
	float z = 0.0f;
	float startTimeSec = 0.0f; // <= 0 means inactive
};

class RippleRingBuffer
{
public:
	void Clear() noexcept
	{
		for (auto& s : m_slots)
			s = WaterRipple{};
		m_writeCursor = 0;
		m_count = 0;
	}

	// Returns true if inserted, false if deduplicated against a recent nearby ripple.
	bool Add(float x, float y, float z, float nowSec) noexcept
	{
		if (nowSec <= 0.0f)
			nowSec = 0.001f;

		for (uint32_t i = 0; i < kMaxWaterRipples; ++i)
		{
			const WaterRipple& r = m_slots[i];
			if (r.startTimeSec <= 0.0f)
				continue;
			const float age = nowSec - r.startTimeSec;
			if (age >= 0.0f && age < kRippleDedupTimeSec)
			{
				const float dx = x - r.x;
				const float dy = y - r.y;
				const float dz = z - r.z;
				if (dx * dx + dy * dy + dz * dz < kRippleDedupDistSq)
					return false;
			}
		}

		WaterRipple& dst = m_slots[m_writeCursor];
		dst.x = x;
		dst.y = y;
		dst.z = z;
		dst.startTimeSec = nowSec;
		m_writeCursor = (m_writeCursor + 1u) % kMaxWaterRipples;
		if (m_count < kMaxWaterRipples)
			++m_count;
		return true;
	}

	// Packs active (non-expired) ripples into a 16x4 uniform array (zeros for inactive).
	uint32_t FillUniform(float out[kMaxWaterRipples][4], float nowSec) const noexcept
	{
		uint32_t active = 0;
		for (uint32_t i = 0; i < kMaxWaterRipples; ++i)
		{
			const WaterRipple& r = m_slots[i];
			const float age = nowSec - r.startTimeSec;
			if (r.startTimeSec > 0.0f && age >= 0.0f && age <= kRippleLifetimeSec)
			{
				out[i][0] = r.x;
				out[i][1] = r.y;
				out[i][2] = r.z;
				out[i][3] = r.startTimeSec;
				++active;
			}
			else
			{
				out[i][0] = 0.0f;
				out[i][1] = 0.0f;
				out[i][2] = 0.0f;
				out[i][3] = 0.0f;
			}
		}
		return active;
	}

	// Analytical slope mirror of RippleSlope() in assets/shaders/glsl/liquid_frag.tmpl.
	void EvalSlope(float px, float py, float pz, float nowSec, float outSlope[2]) const noexcept
	{
		float sx = 0.0f;
		float sy = 0.0f;
		for (uint32_t i = 0; i < kMaxWaterRipples; ++i)
		{
			const WaterRipple& r = m_slots[i];
			if (r.startTimeSec <= 0.0f)
				continue;
			const float age = nowSec - r.startTimeSec;
			if (age <= 0.0f || age > kRippleLifetimeSec)
				continue;
			if (std::fabs(pz - r.z) > kRippleVerticalRange)
				continue;

			const float dx = px - r.x;
			const float dy = py - r.y;
			const float dist = std::sqrt(dx * dx + dy * dy);
			const float front = age * kRippleSpeedUps;
			const float band = 14.0f + age * 10.0f;
			const float delta = dist - front;
			const float env = std::exp(-age * 1.15f) * std::exp(-(delta * delta) / (2.0f * band * band));
			const float amp = std::cos(0.32f * delta) * env * 0.45f;
			const float invDist = 1.0f / std::max(dist, 0.001f);
			sx += dx * invDist * amp;
			sy += dy * invDist * amp;
		}
		outSlope[0] = sx;
		outSlope[1] = sy;
	}

	uint32_t SlotCount() const noexcept { return m_count; }

private:
	WaterRipple m_slots[kMaxWaterRipples]{};
	uint32_t m_writeCursor = 0;
	uint32_t m_count = 0;
};

} // namespace df3::liquid

#endif // DF3_RENDER_VULKAN_TR_LIQUID_WAVES_H
