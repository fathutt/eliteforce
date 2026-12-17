// PHY-07: Load dfw::ColMesh / dfw::CollisionData static level geometry into
// JoltPhysics without BSP brushes or Bezier patches.

#pragma once

#include "asset/dfw.h"
#include "physics/physics_world.h"

#include <cstdint>
#include <vector>

namespace df3::physics {

struct ColMeshLoadStats {
	uint32_t colMeshCount = 0;
	uint32_t colBrushCount = 0;
	uint32_t vertexCount = 0;
	uint32_t triangleCount = 0;
	uint32_t staticBodyCount = 0;
};

// Loads static world collision (model 0 when models is non-empty, otherwise all
// entries in collision) into world as Layer::StaticWorld MeshShape(s) and
// optimizes broadphase. Clears existing static bodies first.
bool LoadWorldCollision(PhysicsWorld& world,
                        const std::vector<dfw::Model>& models,
                        const dfw::CollisionData& collision,
                        ColMeshLoadStats* outStats = nullptr,
                        float friction = 0.65f,
                        float restitution = 0.2f);

// Loads a standalone list of dfw::ColMesh entries into world (Layer::StaticWorld).
bool LoadColMeshes(PhysicsWorld& world,
                   const std::vector<dfw::ColMesh>& meshes,
                   ColMeshLoadStats* outStats = nullptr,
                   float friction = 0.65f,
                   float restitution = 0.2f);

} // namespace df3::physics
