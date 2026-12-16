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

// MIG-02: Renderer-side ring pool for up to 2048 projected world mesh decals.
// Replaces the legacy 256-mark CPU polygon list in cg_marks.cpp and stays
// independent of DEFAULT_MAX_POLYS (600). Pure C++ with zero Vulkan/engine
// dependencies so it is unit-tested directly under ASan/UBSan.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace df3::decals
{

constexpr uint32_t kMaxRenderDecals = 2048;
constexpr uint32_t kMaxDecalVerts = 65536;
constexpr uint32_t kMaxDecalIndices = 131072;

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
	DecalPool()
		: m_slots(kMaxRenderDecals)
		, m_verts(kMaxDecalVerts)
		, m_indices(kMaxDecalIndices)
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
		if (!verts || !indices || numVerts < 3 || numIndices < 3 || meta.durationMs <= 0)
			return UINT32_MAX;
		if (numVerts > kMaxDecalVerts || numIndices > kMaxDecalIndices)
			return UINT32_MAX;

		// Evict oldest FIFO slots until slot, vertex, and index headroom exist.
		for (;;)
		{
			const uint32_t vertGap = (m_vertHead + numVerts > kMaxDecalVerts) ? (kMaxDecalVerts - m_vertHead) : 0u;
			const uint32_t idxGap = (m_idxHead + numIndices > kMaxDecalIndices) ? (kMaxDecalIndices - m_idxHead) : 0u;
			const uint32_t vertNeed = vertGap + numVerts;
			const uint32_t idxNeed = idxGap + numIndices;

			const bool needEvict = (m_count >= kMaxRenderDecals) || (m_vertUsed + vertNeed > kMaxDecalVerts) ||
								   (m_idxUsed + idxNeed > kMaxDecalIndices);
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

				m_head = (m_head + 1u) % kMaxRenderDecals;
				++m_count;
				m_vertHead = (vertStart + numVerts) % kMaxDecalVerts;
				m_vertUsed += vertNeed;
				m_idxHead = (idxStart + numIndices) % kMaxDecalIndices;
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
	void Expire(int32_t nowMs)
	{
		for (uint32_t i = 0; i < m_count; ++i)
		{
			DecalSlot& s = m_slots[(m_tail + i) % kMaxRenderDecals];
			if (!s.active || s.expired)
				continue;
			// Handle time jumping backwards across map/save reloads cleanly.
			if (nowMs + 1000 < s.meta.spawnTimeMs)
			{
				s.expired = true;
				continue;
			}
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
		if (!s.active || s.expired || s.meta.durationMs <= 0)
			return false;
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

	uint32_t ActiveCount() const { return m_count; }
	uint32_t LiveCount() const
	{
		uint32_t n = 0;
		for (uint32_t i = 0; i < m_count; ++i)
		{
			const DecalSlot& s = m_slots[(m_tail + i) % kMaxRenderDecals];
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
		m_tail = (m_tail + 1u) % kMaxRenderDecals;
		--m_count;
		if (m_count == 0)
		{
			m_vertHead = 0;
			m_vertUsed = 0;
			m_idxHead = 0;
			m_idxUsed = 0;
		}
	}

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
