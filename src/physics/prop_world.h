// PHY-05: Opt-in decorative JoltPhysics prop simulation (Force Push/Pull & explosion
// impulses, zero pmove/NPC/script/combat G_Throw interference).

#pragma once

#include "asset/dfw.h"
#include "physics/physics_colmesh.h"
#include "physics/physics_world.h"

#include <cstdint>
#include <vector>

namespace df3::physics {

struct PropDesc {
	uint32_t entityNum = 0;
	float origin[3] = {0.0f, 0.0f, 0.0f};       // DF3 units
	float anglesDeg[3] = {0.0f, 0.0f, 0.0f};    // Quake Euler (pitch, yaw, roll) deg
	float halfExtents[3] = {12.0f, 12.0f, 12.0f}; // DF3 units
	float density = 1200.0f;                    // kg/m^3
	float friction = 0.6f;
	float restitution = 0.25f;
};

struct PropPose {
	uint32_t entityNum = 0;
	float origin[3] = {0.0f, 0.0f, 0.0f};
	float anglesDeg[3] = {0.0f, 0.0f, 0.0f};
	bool active = false;
};

// Quake Euler (pitch, yaw, roll in degrees) <-> unit quaternion (x, y, z, w).
void QuakeAnglesToQuat(const float anglesDeg[3], float outQuatXYZW[4]);
void QuatToQuakeAngles(const float quatXYZW[4], float outAnglesDeg[3]);

class PropWorld {
public:
	static constexpr uint32_t kMaxEntityIndex = 4096;

	PropWorld() = default;
	~PropWorld();

	PropWorld(const PropWorld&) = delete;
	PropWorld& operator=(const PropWorld&) = delete;

	bool Init(uint32_t maxProps = 256);
	// Attach to an externally owned shared PhysicsWorld (caller manages world lifetime & Step).
	bool InitShared(PhysicsWorld& world, uint32_t maxProps = 256);
	void Shutdown();
	bool IsInitialized() const { return m_world != nullptr && m_world->IsInitialized(); }

	bool LoadLevelCollision(const std::vector<dfw::Model>& models,
	                        const dfw::CollisionData& collision,
	                        ColMeshLoadStats* outStats = nullptr);
	bool LoadLevelColMeshes(const std::vector<dfw::ColMesh>& meshes,
	                        ColMeshLoadStats* outStats = nullptr);

	bool RegisterProp(const PropDesc& desc);
	void UnregisterProp(uint32_t entityNum);
	void ClearProps();

	bool IsOwned(uint32_t entityNum) const;
	uint32_t PropCount() const { return static_cast<uint32_t>(m_activeEntities.size()); }

	// Apply Force Push or Force Pull velocity + tumble to decorative props in a forward cone/radius.
	uint32_t ApplyForcePushPull(const float casterOrigin[3],
	                            const float forwardDir[3],
	                            float radius,
	                            float coneCosMin,
	                            float pushSpeed,
	                            bool isPull);

	// Apply radial explosion velocity + upward lift + tumble to decorative props within radius.
	uint32_t ApplyExplosion(const float origin[3], float radius, float strength);

	void Step(float dtSeconds);
	bool ReadPose(uint32_t entityNum, PropPose& outPose) const;
	const std::vector<uint32_t>& ActiveEntities() const { return m_activeEntities; }

private:
	uint32_t NextRand();
	float RandRange(float lo, float hi);

	std::unique_ptr<PhysicsWorld> m_ownedWorld;
	PhysicsWorld* m_world = nullptr;
	bool m_ownsWorld = false;
	std::vector<BodyId> m_bodyByEntity; // size kMaxEntityIndex
	std::vector<uint32_t> m_activeEntities;
	uint32_t m_maxProps = 256;
	uint32_t m_rngState = 0x50726F70u;
};

} // namespace df3::physics
