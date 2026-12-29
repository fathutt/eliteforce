/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_CGAME_DMG_CASCADE_H
#define HZ_CGAME_DMG_CASCADE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace df3::physics
{
class DebrisPool;
}

namespace cg_dmg
{

struct DmgCascadeCallbacks
{
	void (*extinguishScreenLight)(const float origin[3], float radius, void* user) = nullptr;
	void (*emitSparks)(const float origin[3], const float normal[3], int count, bool inVacuum, void* user) = nullptr;
	void (*emitGasJet)(const float origin[3], const float normal[3], float intensity, void* user) = nullptr;
	void (*addWorldDecal)(const float origin[3], const float normal[3], float radius, bool coolingEmber, void* user) = nullptr;
	void (*addGlassCrackDecal)(const float origin[3], const float normal[3], float radius, void* user) = nullptr;
	void (*addDfoScorch)(int entityKey, const float hitPos[3], const float rayDir[3], float size, bool coolingEmber, void* user) = nullptr;
	void (*addDfoHullCrater)(int entityKey, const float hitPos[3], const float rayDir[3], float size, void* user) = nullptr;
	void (*spawnBreakableDebris)(const float origin[3], const float dir[3], int count, bool inVacuum, void* user) = nullptr;
	void (*spawnGlassShatter)(const float origin[3], const float normal[3], float radius, void* user) = nullptr;
	void (*spawnHullSectionDebris)(const float origin[3], const float velocity[3], float scale, void* user) = nullptr;
	void (*screenShake)(float intensity, int durationMs, void* user) = nullptr;
	void* user = nullptr;
};

struct GasJetState
{
	float origin[3]{};
	float normal[3]{ 0.0f, 0.0f, 1.0f };
	float intensity = 1.0f;
	int expireTimeMs = 0;
	int nextEmitTimeMs = 0;
};

// Client-side 3-tier ship damage cascade coordinator (DMG-01 + ZEROG-01 Stage 2).
class CgDmgCascade
{
public:
	void Reset()
	{
		jets_.clear();
		detachedMasks_.clear();
		breachStages_.clear();
		lastVacuum_ = false;
	}

	void SetCallbacks(const DmgCascadeCallbacks& cb) { cb_ = cb; }
	const DmgCascadeCallbacks& Callbacks() const { return cb_; }

	// Tier 1: continuous cooling EnergyBeam scorch on world geometry or .dfo model.
	void EmitBeamScorch(const float origin[3], const float normal[3], int entityKey, float size, bool inVacuum)
	{
		if (!origin || size <= 0.5f)
			return;
		const float n[3] = {
			normal ? normal[0] : 0.0f,
			normal ? normal[1] : 0.0f,
			normal ? normal[2] : 1.0f
		};
		if (entityKey > 0 && cb_.addDfoScorch)
		{
			const float rayDir[3] = { -n[0], -n[1], -n[2] };
			cb_.addDfoScorch(entityKey, origin, rayDir, size, true, cb_.user);
		}
		else if (cb_.addWorldDecal)
		{
			cb_.addWorldDecal(origin, n, size, true, cb_.user);
		}
		if (cb_.emitSparks)
		{
			cb_.emitSparks(origin, n, 4, inVacuum, cb_.user);
		}
	}

	// Tier 1: parallax hull crater + persistent pressurized gas/spark jet in space.
	void EmitHullCrater(const float origin[3],
						const float normal[3],
						int entityKey,
						float radius,
						int currentTimeMs,
						int jetDurationMs = 8000)
	{
		if (!origin || radius <= 1.0f)
			return;
		const float n[3] = {
			normal ? normal[0] : 0.0f,
			normal ? normal[1] : 0.0f,
			normal ? normal[2] : 1.0f
		};
		if (entityKey > 0 && cb_.addDfoHullCrater)
		{
			const float rayDir[3] = { -n[0], -n[1], -n[2] };
			cb_.addDfoHullCrater(entityKey, origin, rayDir, radius, cb_.user);
		}
		else if (entityKey > 0 && cb_.addDfoScorch)
		{
			const float rayDir[3] = { -n[0], -n[1], -n[2] };
			cb_.addDfoScorch(entityKey, origin, rayDir, radius, true, cb_.user);
		}
		else if (cb_.addWorldDecal)
		{
			cb_.addWorldDecal(origin, n, radius, true, cb_.user);
		}

		if (jetDurationMs > 0)
		{
			if (jets_.size() >= 32)
			{
				jets_.erase(jets_.begin());
			}
			GasJetState jet;
			jet.origin[0] = origin[0];
			jet.origin[1] = origin[1];
			jet.origin[2] = origin[2];
			jet.normal[0] = n[0];
			jet.normal[1] = n[1];
			jet.normal[2] = n[2];
			jet.intensity = std::clamp(radius / 24.0f, 0.5f, 2.5f);
			jet.expireTimeMs = currentTimeMs + jetDurationMs;
			jet.nextEmitTimeMs = currentTimeMs;
			jets_.push_back(jet);
		}
	}

	void StepJets(int currentTimeMs)
	{
		for (size_t i = 0; i < jets_.size(); )
		{
			GasJetState& jet = jets_[i];
			if (currentTimeMs >= jet.expireTimeMs)
			{
				jets_[i] = jets_.back();
				jets_.pop_back();
				continue;
			}
			if (currentTimeMs >= jet.nextEmitTimeMs)
			{
				jet.nextEmitTimeMs = currentTimeMs + 120;
				if (cb_.emitGasJet)
				{
					cb_.emitGasJet(jet.origin, jet.normal, jet.intensity, cb_.user);
				}
			}
			++i;
		}
	}

	// Tier 2: exploding LCARS/EPS/ceiling panel (extinguishes console screenLight,
	// emits sparks, spawns DebrisPool breakable chunks, and shakes camera).
	void TriggerPanelExplosion(const float origin[3],
							   const float normal[3],
							   float extinguishRadius,
							   bool inVacuum)
	{
		if (!origin)
			return;
		const float n[3] = {
			normal ? normal[0] : 0.0f,
			normal ? normal[1] : 0.0f,
			normal ? normal[2] : 1.0f
		};
		if (cb_.extinguishScreenLight && extinguishRadius > 0.0f)
		{
			cb_.extinguishScreenLight(origin, extinguishRadius, cb_.user);
		}
		if (cb_.emitSparks)
		{
			cb_.emitSparks(origin, n, 16, inVacuum, cb_.user);
		}
		if (cb_.spawnBreakableDebris)
		{
			cb_.spawnBreakableDebris(origin, n, 10, inVacuum, cb_.user);
		}
		if (cb_.screenShake)
		{
			cb_.screenShake(0.35f, 350, cb_.user);
		}
	}

	// Tier 3: detach a hero ship hull section (sets dfoHiddenSurfaceMask bit + spawns piece).
	void DetachHullSection(int entityKey,
						   int surfaceBit,
						   const float origin[3],
						   const float velocity[3],
						   float scale,
						   bool inVacuum = true)
	{
		if (entityKey > 0 && surfaceBit >= 0 && surfaceBit < 64)
		{
			detachedMasks_[entityKey] |= (1ULL << surfaceBit);
		}
		if (origin)
		{
			if (cb_.spawnHullSectionDebris)
			{
				cb_.spawnHullSectionDebris(origin, velocity, scale, cb_.user);
			}
			if (cb_.emitSparks)
			{
				const float n[3] = { 0.0f, 0.0f, 1.0f };
				cb_.emitSparks(origin, n, 20, inVacuum, cb_.user);
			}
			if (cb_.screenShake)
			{
				cb_.screenShake(0.60f, 500, cb_.user);
			}
		}
	}

	// Track ZEROG-01 Stage 1/2 window damage transitions.
	void SyncHullBreachStage(int breachId,
							 int newStage,
							 const float origin[3],
							 const float normal[3],
							 float radius,
							 int currentTimeMs)
	{
		auto it = breachStages_.find(breachId);
		const int prevStage = (it != breachStages_.end()) ? it->second : 0;
		if (newStage == prevStage)
			return;
		breachStages_[breachId] = newStage;

		if (!origin)
			return;
		const float n[3] = {
			normal ? normal[0] : 0.0f,
			normal ? normal[1] : 1.0f,
			normal ? normal[2] : 0.0f
		};
		if (newStage == 1)
		{
			if (cb_.addGlassCrackDecal)
			{
				cb_.addGlassCrackDecal(origin, n, radius * 0.75f, cb_.user);
			}
			else if (cb_.addWorldDecal)
			{
				cb_.addWorldDecal(origin, n, radius * 0.75f, false, cb_.user);
			}
		}
		else if (newStage == 2)
		{
			if (cb_.spawnGlassShatter)
			{
				cb_.spawnGlassShatter(origin, n, radius, cb_.user);
			}
			if (cb_.emitGasJet)
			{
				cb_.emitGasJet(origin, n, 1.6f, cb_.user);
			}
			if (cb_.screenShake)
			{
				cb_.screenShake(0.45f, 400, cb_.user);
			}
			EmitHullCrater(origin, n, 0, radius * 0.35f, currentTimeMs, 6500);
		}
	}

	uint64_t GetDetachedSurfaceMask(int entityKey) const
	{
		auto it = detachedMasks_.find(entityKey);
		return (it != detachedMasks_.end()) ? it->second : 0ULL;
	}

	size_t ActiveJetCount() const { return jets_.size(); }

	bool UpdateVacuumState(bool inVacuum)
	{
		const bool changed = (inVacuum != lastVacuum_);
		lastVacuum_ = inVacuum;
		return changed;
	}

private:
	DmgCascadeCallbacks cb_{};
	std::vector<GasJetState> jets_;
	std::unordered_map<int, uint64_t> detachedMasks_;
	std::unordered_map<int, int> breachStages_;
	bool lastVacuum_ = false;
};

// Concrete Jolt DebrisPool helpers compiled in cg_dmg_cascade.cpp for HazardCGame.
void BindDebrisPoolCallbacks(DmgCascadeCallbacks& cb, df3::physics::DebrisPool* pool);
void SyncDebrisPoolZeroG(df3::physics::DebrisPool* pool, bool inZeroG);

} // namespace cg_dmg

#endif // HZ_CGAME_DMG_CASCADE_H
