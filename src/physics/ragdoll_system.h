// PHY-04: Client-side cosmetic JoltPhysics ragdoll system on .dfo skeletons.
// Strictly client-side visual simulation: excluded from server sim, savegames, and replays.

#pragma once

#include "asset/dfo_anim.h"
#include "asset/dfw.h"
#include "physics/physics_colmesh.h"
#include "physics/physics_world.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace df3::physics {

struct RagdollSpawnDesc {
	int entityNum = -1;
	float entityOrigin[3] = {0.0f, 0.0f, 0.0f}; // DF3 units
	float entityAxis[9] = {1, 0, 0,  0, 1, 0,  0, 0, 1}; // 3x3 row-major DF3 entity axis
	float entityScale[3] = {1.0f, 1.0f, 1.0f};  // Optional non-unit entity modelScale
	float initialVelocity[3] = {0.0f, 0.0f, 0.0f}; // DF3 units/s
	float deathImpulse[3] = {0.0f, 0.0f, 0.0f};    // DF3 units/s delta-V kick on hit limb
	float hitPointWorld[3] = {0.0f, 0.0f, 0.0f};   // Optional world impact point
	bool hasHitPoint = false;
};

class RagdollSystem {
public:
	RagdollSystem();
	~RagdollSystem();

	RagdollSystem(const RagdollSystem&) = delete;
	RagdollSystem& operator=(const RagdollSystem&) = delete;

	bool Init(uint32_t maxRagdolls = 16);
	// Attach to an externally owned shared PhysicsWorld (caller manages world lifetime & Step).
	bool InitShared(PhysicsWorld& world, uint32_t maxRagdolls = 16);
	void Shutdown();
	bool IsInitialized() const;

	bool LoadLevelCollision(const std::vector<dfw::Model>& models,
	                        const dfw::CollisionData& collision,
	                        ColMeshLoadStats* outStats = nullptr);
	bool LoadLevelColMeshes(const std::vector<dfw::ColMesh>& meshes,
	                        ColMeshLoadStats* outStats = nullptr);

	// Spawns a humanoid Jolt ragdoll from the current model-space bone world matrices.
	// Returns false cleanly for non-humanoid skeletons (< 5 resolved limb bones).
	bool SpawnRagdoll(const RagdollSpawnDesc& desc,
	                  const dfo_anim::Skeleton& skel,
	                  const std::vector<dfo_anim::Mat3x4>& modelWorldMatrices);

	// Spawns a single dynamic Jolt capsule for non-skeletal MD3-tag models (e.g. EF1 NPCs)
	// so corpses tumble and settle onto .dfw collision geometry.
	bool SpawnRigidCapsuleFallback(const RagdollSpawnDesc& desc,
	                               float heightUnits = 68.0f,
	                               float radiusUnits = 14.0f);

	void DestroyRagdoll(int entityNum);
	void ClearRagdolls();
	bool HasRagdoll(int entityNum) const;
	bool HasFallbackBody(int entityNum) const;
	uint32_t ActiveCount() const;

	void Step(float dtSeconds);

	// Reads simulated bone transforms into model-space Mat3x4 array (skel.BoneCount()),
	// smoothly bridging intermediate chain bones (spine/neck/twist) and propagating
	// all unsimulated descendant bones (hands, feet, face, tails) cleanly.
	bool ReadModelBoneMatrices(int entityNum,
	                           const float entityOrigin[3],
	                           const float entityAxis[9],
	                           const dfo_anim::Skeleton& skel,
	                           std::vector<dfo_anim::Mat3x4>& outModelWorld,
	                           const float entityScale[3] = nullptr) const;

	// Reads simulated world-space entity origin and 3x3 row-major DF3 axis for a
	// rigid-capsule fallback body.
	bool ReadFallbackTransform(int entityNum,
	                           float outOrigin[3],
	                           float outAxis[9]) const;

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};

} // namespace df3::physics
