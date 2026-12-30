/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-16: Cache-friendly 8k-16k SoA particle pool in dffx (zero per-primitive
// new/delete, no MAX_EFFECTS=1200 ceiling, unified EvalCurve, BoltCache).

#ifndef DFFX_POOL_H
#define DFFX_POOL_H

#include "dffx/dffx_bolt_cache.h"
#include "dffx/dffx_host.h"
#include "dffx/dffx_types.h"

#include <cstdint>
#include <vector>

namespace dffx {

inline constexpr uint32_t kDefaultParticleCapacity = 8192u;
inline constexpr uint32_t kMaxParticleCapacity     = 16384u;

struct ParticleSpawn {
	PrimType type = PrimType::Particle;
	uint32_t flags = 0;
	EffectId fxId = 0;
	bool portal = false;
	MaterialHandle material = 0;

	int64_t startTimeUs = 0;
	int64_t lifeUs = 1000000;

	Vec3 origin{};
	Vec3 velocity{};
	Vec3 accel{};
	Vec3 endOrNormal{}; // end pos (Line), normal (OrientedParticle), axis (Cylinder)
	float gravity = 0.0f;
	float elasticity = 0.0f;
	float rotationDeg = 0.0f;
	float rotationDeltaDegPerSec = 0.0f;
	float stScale = 1.0f;

	float sizeStart = 1.0f;
	float sizeEnd = 1.0f;
	double sizeParm = 0.0;

	float size2Start = 1.0f;
	float size2End = 1.0f;
	double size2Parm = 0.0;

	float lengthStart = 1.0f;
	float lengthEnd = 1.0f;
	double lengthParm = 0.0;

	float alphaStart = 1.0f;
	float alphaEnd = 0.0f;
	double alphaParm = 0.0;

	Vec3 rgbStart{ 1.0f, 1.0f, 1.0f };
	Vec3 rgbEnd{ 1.0f, 1.0f, 1.0f };
	double rgbParm = 0.0;

	// Optional skeleton socket attachment (cached once per frame via BoltCache).
	int32_t entityId = -1;
	int32_t modelSlot = -1;
	int32_t socketId = -1;

	EffectId deathFxId = 0;
	EffectId impactFxId = 0;

	// VOL-12 sprite HDR fire / flipbook parameters.
	uint16_t flipbookCols = 1;
	uint16_t flipbookRows = 1;
	float flipbookFps = 0.0f;
	float erosionStart = 0.0f;
	float erosionEnd = 0.0f;
	float distortion = 0.0f;
	float emissive = 1.0f;
	float softDistance = 0.0f;
	float blackbody = 0.0f;
	float innerGlowStart = 0.0f;
	float innerGlowEnd = 0.0f;
};

// Structure-of-Arrays pool for active particles (8,192 initial, growable to 16,384).
// Steady-state spawn/update/swap-remove performs zero heap allocations.
class ParticlePool {
public:
	explicit ParticlePool( uint32_t initialCapacity = kDefaultParticleCapacity,
		uint32_t maxCapacity = kMaxParticleCapacity );

	void Clear() noexcept;
	void Reserve( uint32_t capacity );

	uint32_t Count() const noexcept { return count_; }
	uint32_t Capacity() const noexcept { return capacity_; }
	uint32_t MaxCapacity() const noexcept { return maxCapacity_; }
	uint32_t HighWatermark() const noexcept { return highWatermark_; }

	// Returns index of spawned particle (or UINT32_MAX if pool is disabled/invalid).
	uint32_t Spawn( const ParticleSpawn &desc );

	// Steps active particles for the given portal view and emits draw commands
	// to `host` using unified EvalCurve() and per-frame BoltCache.
	// Returns number of primitives submitted.
	uint32_t StepAndEmit(
		int64_t nowUs,
		int64_t dtUs,
		bool portal,
		IHost &host,
		BoltCache &boltCache,
		Rng &rng );

	// Fills counts[fxId] for live primitives (matching fx_census contract).
	int Census( int *counts, int maxId ) const noexcept;

private:
	void SwapRemove( uint32_t idx ) noexcept;
	void ResizeStorage( uint32_t newCap );

	uint32_t count_ = 0;
	uint32_t capacity_ = 0;
	uint32_t maxCapacity_ = kMaxParticleCapacity;
	uint32_t highWatermark_ = 0;
	uint32_t evictCursor_ = 0;

	// Hot lifecycle & classification arrays
	std::vector<PrimType>       primType_;
	std::vector<uint32_t>       flags_;
	std::vector<EffectId>       fxId_;
	std::vector<uint8_t>        portal_;
	std::vector<MaterialHandle> material_;
	std::vector<int64_t>        startUs_;
	std::vector<int64_t>        endUs_;

	// Kinematics SoA
	std::vector<float> posX_, posY_, posZ_;
	std::vector<float> oldX_, oldY_, oldZ_;
	std::vector<float> velX_, velY_, velZ_;
	std::vector<float> accX_, accY_, accZ_;
	std::vector<float> endX_, endY_, endZ_;
	std::vector<float> gravity_, elasticity_;
	std::vector<float> rot_, rotDelta_, stScale_;

	// Curve parameters SoA
	std::vector<float>  sizeStart_, sizeEnd_;
	std::vector<double> sizeParm_;
	std::vector<float>  size2Start_, size2End_;
	std::vector<double> size2Parm_;
	std::vector<float>  lenStart_, lenEnd_;
	std::vector<double> lenParm_;
	std::vector<float>  alphaStart_, alphaEnd_;
	std::vector<double> alphaParm_;
	std::vector<float>  rgbStartR_, rgbStartG_, rgbStartB_;
	std::vector<float>  rgbEndR_, rgbEndG_, rgbEndB_;
	std::vector<double> rgbParm_;

	// Socket attachment & child FX IDs
	std::vector<int32_t>  entityId_, modelSlot_, socketId_;
	std::vector<EffectId> deathFxId_, impactFxId_;

	// VOL-12 / FX-19 sprite HDR fire / flipbook / blackbody / inner-glow parameters
	std::vector<uint16_t> fbCols_, fbRows_;
	std::vector<float>    fbFps_, erosionStart_, erosionEnd_, distortion_, emissive_, softDist_;
	std::vector<float>    blackbody_, innerGlowStart_, innerGlowEnd_;
};

} // namespace dffx

#endif // DFFX_POOL_H
