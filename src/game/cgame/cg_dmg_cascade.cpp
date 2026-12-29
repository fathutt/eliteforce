/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/game/cgame/cg_dmg_cascade.h"
#include "physics/debris_pool.h"

namespace cg_dmg
{

namespace
{

void DebrisSpawnBreakableCb(const float origin[3], const float dir[3], int count, bool inVacuum, void* user)
{
	auto* pool = static_cast<df3::physics::DebrisPool*>(user);
	if (!pool || !pool->IsInitialized())
		return;
	const float prevScale = pool->GravityScale();
	if (inVacuum && prevScale > 0.01f)
		pool->SetGravityScale(0.0f);
	pool->SpawnBreakableChunks(origin, dir, df3::physics::DebrisKind::Metal, count, 240.0f, 1.0f);
	if (inVacuum && prevScale > 0.01f)
		pool->SetGravityScale(prevScale);
}

void DebrisSpawnGlassCb(const float origin[3], const float normal[3], float radius, void* user)
{
	auto* pool = static_cast<df3::physics::DebrisPool*>(user);
	if (!pool || !pool->IsInitialized())
		return;
	pool->SpawnGlassShatter(origin, normal, radius);
}

void DebrisSpawnHullSectionCb(const float origin[3], const float velocity[3], float scale, void* user)
{
	auto* pool = static_cast<df3::physics::DebrisPool*>(user);
	if (!pool || !pool->IsInitialized())
		return;
	pool->SpawnHullSectionPiece(origin, velocity, scale);
}

} // namespace

void BindDebrisPoolCallbacks(DmgCascadeCallbacks& cb, df3::physics::DebrisPool* pool)
{
	cb.user = pool;
	cb.spawnBreakableDebris = DebrisSpawnBreakableCb;
	cb.spawnGlassShatter = DebrisSpawnGlassCb;
	cb.spawnHullSectionDebris = DebrisSpawnHullSectionCb;
}

void SyncDebrisPoolZeroG(df3::physics::DebrisPool* pool, bool inZeroG)
{
	if (!pool || !pool->IsInitialized())
		return;
	pool->SetGravityScale(inZeroG ? 0.0f : 1.0f);
}

} // namespace cg_dmg
