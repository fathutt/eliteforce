/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_RENDER_VULKAN_TR_DECAL_POOL_H
#define DF3_RENDER_VULKAN_TR_DECAL_POOL_H

// MIG-02 / FX-21: Renderer-side ring pools for projected world mesh decals.
// Supports both persistent level-lifetime marks (durationMs == kPersistentDecalDuration,
// evicted only FIFO at capacity) and short-lived transient overlays (saber glow, footsteps)
// in separate pools so short-lived overlays never pin slots behind persistent marks.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace df3::decals
{

constexpr int32_t  kPersistentDecalDuration = -1;
constexpr uint32_t kMaxRenderDecals         = 4096;
constexpr uint32_t kMaxDecalVerts           = 131072;
constexpr uint32_t kMaxDecalIndices         = 262144;
constexpr uint32_t kMaxTransientDecals      = 512;
constexpr uint32_t kMaxTransientVerts       = 16384;
constexpr uint32_t kMaxTransientIndices     = 32768;

// ENG-50: Small outward normal offset (units) for projected world decals so oblique
// rock/metal surfaces never z-fight or drop fragments under MSAA + D32F reversed-Z.
constexpr float    kDecalNormalOffset       = 0.15f;

// ENG-50: Alpha-blended decals (non-depth-writing SS_DECAL) must skip the unmasked
// Q3 FP_EQUAL fog pass; otherwise fog volumes (e.g. kejim_cold) paint a solid fog
// rectangle over the entire decal quad, washing out black scorch marks.
inline constexpr bool DecalNeedsFogPass(bool isDecalSort, bool writesDepth)
{
	return !isDecalSort || writesDepth;
}

struct DecalVert
{
	float xyz[3];
	float st[2];
};

struct DecalMeta
{
	int32_t shaderHandle = 0;
	int32_t fogIndex = 0;
	int32_t spawnTimeMs = 0;
	int32_t durationMs = 10000;
	int32_t fadeMs = 1000;
	uint8_t baseColor[4] = { 255, 255, 255, 255 };
	bool alphaFade = true;
	float bounds[2][3] = { { 0, 0, 0 }, { 0, 0, 0 } };
};

struct DecalSlot
{
	DecalMeta meta;
	uint32_t firstVert = 0;
	uint32_t numVerts = 0;
	uint32_t vertConsumed = 0; // includes wrap padding before firstVert
	uint32_t firstIndex = 0;
	uint32_t numIndices = 0;
	uint32_t indexConsumed = 0; // includes wrap padding before firstIndex
	bool active = false;
	bool expired = false;
};

class DecalPool
{
public:
	explicit DecalPool(uint32_t maxSlots = kMaxRenderDecals,
					   uint32_t maxVerts = kMaxDecalVerts,
					   uint32_t maxIndices = kMaxDecalIndices)
		: m_maxSlots(maxSlots > 0u ? maxSlots : 1u)
		, m_maxVerts(maxVerts > 0u ? maxVerts : 3u)
		, m_maxIndices(maxIndices > 0u ? maxIndices : 3u)
		, m_slots(m_maxSlots)
		, m_verts(m_maxVerts)
		, m_indices(m_maxIndices)
	{
	}

	void Clear()
	{
		for (DecalSlot& s : m_slots)
		{
			s.active = false;
			s.expired = false;
			s.numVerts = 0;
			s.numIndices = 0;
			s.vertConsumed = 0;
			s.indexConsumed = 0;
		}
		m_head = 0;
		m_tail = 0;
		m_count = 0;
		m_vertHead = 0;
		m_vertUsed = 0;
		m_idxHead = 0;
		m_idxUsed = 0;
	}

	// Inserts a pre-triangulated decal into the ring pool, evicting oldest
	// entries FIFO when slot or vertex/index arena capacity is reached.
	// Returns the allocated slot index, or UINT32_MAX if the input is empty or
	// exceeds the entire arena capacity.
	uint32_t Allocate(const DecalMeta& meta,
					  const DecalVert* verts,
					  uint32_t numVerts,
					  const uint32_t* indices,
					  uint32_t numIndices)
	{
		if (!verts || !indices || numVerts < 3 || numIndices < 3 || meta.durationMs == 0)
			return UINT32_MAX;
		if (numVerts > m_maxVerts || numIndices > m_maxIndices)
			return UINT32_MAX;

		// Evict oldest FIFO slots until slot, vertex, and index headroom exist.
		for (;;)
		{
			const uint32_t vertGap = (m_vertHead + numVerts > m_maxVerts) ? (m_maxVerts - m_vertHead) : 0u;
			const uint32_t idxGap = (m_idxHead + numIndices > m_maxIndices) ? (m_maxIndices - m_idxHead) : 0u;
			const uint32_t vertNeed = vertGap + numVerts;
			const uint32_t idxNeed = idxGap + numIndices;

			const bool needEvict = (m_count >= m_maxSlots) || (m_vertUsed + vertNeed > m_maxVerts) ||
								   (m_idxUsed + idxNeed > m_maxIndices);
			if (!needEvict)
			{
				const uint32_t vertStart = (vertGap > 0u) ? 0u : m_vertHead;
				const uint32_t idxStart = (idxGap > 0u) ? 0u : m_idxHead;

				std::memcpy(&m_verts[vertStart], verts, sizeof(DecalVert) * numVerts);
				std::memcpy(&m_indices[idxStart], indices, sizeof(uint32_t) * numIndices);

				const uint32_t slotIdx = m_head;
				DecalSlot& s = m_slots[slotIdx];
				s.meta = meta;
				s.firstVert = vertStart;
				s.numVerts = numVerts;
				s.vertConsumed = vertNeed;
				s.firstIndex = idxStart;
				s.numIndices = numIndices;
				s.indexConsumed = idxNeed;
				s.active = true;
				s.expired = false;

				m_head = (m_head + 1u) % m_maxSlots;
				++m_count;
				m_vertHead = (vertStart + numVerts) % m_maxVerts;
				m_vertUsed += vertNeed;
				m_idxHead = (idxStart + numIndices) % m_maxIndices;
				m_idxUsed += idxNeed;
				return slotIdx;
			}

			if (m_count == 0)
				return UINT32_MAX;
			PopOldest();
		}
	}

	// Marks expired decals (handling out-of-order short lifetimes such as saber
	// glow overlays) and reclaims all contiguous expired slots at the FIFO tail.
	// Persistent decals (durationMs < 0) never expire by age; they are evicted only
	// FIFO at pool capacity or on backward time jump across map/save reloads.
	void Expire(int32_t nowMs)
	{
		for (uint32_t i = 0; i < m_count; ++i)
		{
			DecalSlot& s = m_slots[(m_tail + i) % m_maxSlots];
			if (!s.active || s.expired)
				continue;
			// Handle time jumping backwards across map/save reloads cleanly.
			if (nowMs + 1000 < s.meta.spawnTimeMs)
			{
				s.expired = true;
				continue;
			}
			if (s.meta.durationMs < 0)
				continue;
			const int32_t age = nowMs - s.meta.spawnTimeMs;
			if (age >= s.meta.durationMs)
				s.expired = true;
		}

		while (m_count > 0 && m_slots[m_tail].expired)
			PopOldest();
	}

	// Computes faded RGBA8 color for an active decal at nowMs.
	// Returns false if the decal is inactive or expired.
	static bool ComputeModulate(const DecalSlot& s, int32_t nowMs, uint8_t outRgba[4])
	{
		if (!s.active || s.expired || s.meta.durationMs == 0)
			return false;
		if (s.meta.durationMs < 0)
		{
			std::memcpy(outRgba, s.meta.baseColor, 4);
			return true;
		}
		const int32_t age = std::max<int32_t>(0, nowMs - s.meta.spawnTimeMs);
		if (age >= s.meta.durationMs)
			return false;

		const int32_t remaining = s.meta.durationMs - age;
		std::memcpy(outRgba, s.meta.baseColor, 4);
		if (s.meta.fadeMs > 0 && remaining < s.meta.fadeMs)
		{
			const float f = std::clamp(static_cast<float>(remaining) / static_cast<float>(s.meta.fadeMs), 0.0f, 1.0f);
			if (s.meta.alphaFade)
			{
				outRgba[3] = static_cast<uint8_t>(static_cast<float>(s.meta.baseColor[3]) * f);
			}
			else
			{
				outRgba[0] = static_cast<uint8_t>(static_cast<float>(s.meta.baseColor[0]) * f);
				outRgba[1] = static_cast<uint8_t>(static_cast<float>(s.meta.baseColor[1]) * f);
				outRgba[2] = static_cast<uint8_t>(static_cast<float>(s.meta.baseColor[2]) * f);
			}
		}
		return true;
	}

	uint32_t Capacity() const { return m_maxSlots; }
	uint32_t ActiveCount() const { return m_count; }
	uint32_t LiveCount() const
	{
		uint32_t n = 0;
		for (uint32_t i = 0; i < m_count; ++i)
		{
			const DecalSlot& s = m_slots[(m_tail + i) % m_maxSlots];
			if (s.active && !s.expired)
				++n;
		}
		return n;
	}
	uint32_t VertUsed() const { return m_vertUsed; }
	uint32_t IndexUsed() const { return m_idxUsed; }
	uint32_t Tail() const { return m_tail; }

	const DecalSlot& Slot(uint32_t idx) const { return m_slots[idx]; }
	const DecalVert* Verts() const { return m_verts.data(); }
	const uint32_t* Indices() const { return m_indices.data(); }

private:
	void PopOldest()
	{
		if (m_count == 0)
			return;
		DecalSlot& s = m_slots[m_tail];
		m_vertUsed -= s.vertConsumed;
		m_idxUsed -= s.indexConsumed;
		s.active = false;
		s.expired = false;
		s.numVerts = 0;
		s.numIndices = 0;
		s.vertConsumed = 0;
		s.indexConsumed = 0;
		m_tail = (m_tail + 1u) % m_maxSlots;
		--m_count;
		if (m_count == 0)
		{
			m_vertHead = 0;
			m_vertUsed = 0;
			m_idxHead = 0;
			m_idxUsed = 0;
		}
	}

	uint32_t m_maxSlots = kMaxRenderDecals;
	uint32_t m_maxVerts = kMaxDecalVerts;
	uint32_t m_maxIndices = kMaxDecalIndices;
	std::vector<DecalSlot> m_slots;
	std::vector<DecalVert> m_verts;
	std::vector<uint32_t> m_indices;
	uint32_t m_head = 0;
	uint32_t m_tail = 0;
	uint32_t m_count = 0;
	uint32_t m_vertHead = 0;
	uint32_t m_vertUsed = 0;
	uint32_t m_idxHead = 0;
	uint32_t m_idxUsed = 0;
};

} // namespace df3::decals

#endif // DF3_RENDER_VULKAN_TR_DECAL_POOL_H
