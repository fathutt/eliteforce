// PHY-11: Engine-agnostic rigid-body physics world backed by JoltPhysics (MIT).
// Public API uses DF3 world units (inches, Z-up; 1 unit = 0.0254 m) and keeps
// all Jolt headers private to src/physics/*.cpp.

#pragma once

#include <cstdint>
#include <memory>

namespace df3::physics {

inline constexpr float kMetresPerUnit = 0.0254f;
inline constexpr float kUnitsPerMetre = 1.0f / kMetresPerUnit;
// Default Quake/DF3 gravity in units/s^2 (~20.32 m/s^2, feels crisp for debris).
inline constexpr float kDefaultGravityUnits = -800.0f;

using BodyId = uint32_t;
inline constexpr BodyId kInvalidBodyId = 0xFFFFFFFFu;

enum class Layer : uint16_t {
	StaticWorld = 0, // Level ColMesh / static world geometry
	Debris      = 1, // Client-side cosmetic debris & glass shards (collides with StaticWorld & Prop)
	Prop        = 2, // Opt-in decorative physics props (collides with StaticWorld, Prop, Debris, Ragdoll)
	Ragdoll     = 3, // Client-side cosmetic ragdoll limbs (collides with StaticWorld & Prop)
	Count       = 4
};

inline constexpr uint16_t LayerMaskBit(Layer layer) {
	return static_cast<uint16_t>(1u << static_cast<uint16_t>(layer));
}

inline constexpr uint16_t kLayerMaskAll =
	LayerMaskBit(Layer::StaticWorld) |
	LayerMaskBit(Layer::Debris) |
	LayerMaskBit(Layer::Prop) |
	LayerMaskBit(Layer::Ragdoll);

struct WorldConfig {
	uint32_t maxBodies = 2048;
	uint32_t maxBodyPairs = 4096;
	uint32_t maxContactConstraints = 2048;
	uint32_t tempAllocatorBytes = 4u * 1024u * 1024u;
	uint32_t workerThreads = 0; // 0 = single-threaded (deterministic, low overhead for cosmetic sims)
	float gravityZ = kDefaultGravityUnits; // DF3 units/s^2 (negative = downward)
};

struct BodyMaterial {
	float friction = 0.55f;
	float restitution = 0.25f;
	float linearDamping = 0.08f;
	float angularDamping = 0.12f;
	float density = 1500.0f; // kg/m^3 (concrete ~2400, glass ~2500, metal ~7800, wood ~700)
};

struct BodyDesc {
	float position[3] = {0.0f, 0.0f, 0.0f};        // DF3 units
	float rotationXYZW[4] = {0.0f, 0.0f, 0.0f, 1.0f}; // unit quaternion (x, y, z, w)
	float linearVelocity[3] = {0.0f, 0.0f, 0.0f};  // DF3 units/s
	float angularVelocity[3] = {0.0f, 0.0f, 0.0f}; // rad/s
	Layer layer = Layer::Debris;
	BodyMaterial material{};
	bool allowSleeping = true;
};

struct BodyState {
	float position[3] = {0.0f, 0.0f, 0.0f};        // DF3 units
	float rotationXYZW[4] = {0.0f, 0.0f, 0.0f, 1.0f};
	float linearVelocity[3] = {0.0f, 0.0f, 0.0f};  // DF3 units/s
	float angularVelocity[3] = {0.0f, 0.0f, 0.0f}; // rad/s
	bool active = false;
};

struct RaycastHit {
	bool hit = false;
	float fraction = 1.0f; // [0, 1] along ray
	float position[3] = {0.0f, 0.0f, 0.0f}; // DF3 units
	float normal[3] = {0.0f, 0.0f, 1.0f};   // unit surface normal
	BodyId body = kInvalidBodyId;
};

struct WorldStats {
	uint32_t staticBodies = 0;
	uint32_t dynamicBodies = 0;
	uint32_t activeDynamicBodies = 0;
};

class PhysicsWorld {
public:
	PhysicsWorld();
	~PhysicsWorld();

	PhysicsWorld(const PhysicsWorld&) = delete;
	PhysicsWorld& operator=(const PhysicsWorld&) = delete;
	PhysicsWorld(PhysicsWorld&&) noexcept;
	PhysicsWorld& operator=(PhysicsWorld&&) noexcept;

	bool Init(const WorldConfig& config = WorldConfig{});
	void Shutdown();
	bool IsInitialized() const;

	void SetGravity(float gx, float gy, float gz); // DF3 units/s^2
	float GetGravityZ() const; // DF3 units/s^2 (negative = downward)
	// Wakes all dynamic bodies (props, ragdolls, debris), optionally adding a
	// gentle upward drift and tumble when entering zero-G.
	void WakeDynamicBodies(float liftVelUnitsZ = 0.0f, float tumbleRadPerSec = 0.0f);
	void Step(float dtSeconds);

	// Static primitives (Layer::StaticWorld).
	BodyId CreateStaticBox(const float center[3],
	                       const float halfExtents[3],
	                       const float rotationXYZW[4] = nullptr,
	                       float friction = 0.6f,
	                       float restitution = 0.2f);

	// Dynamic primitives.
	BodyId CreateDynamicBox(const float halfExtents[3], const BodyDesc& desc);
	BodyId CreateDynamicSphere(float radius, const BodyDesc& desc);
	// Convex hull from flat XYZ array (pointCount >= 4) in local DF3 units.
	BodyId CreateDynamicConvexHull(const float* pointsXYZ, uint32_t pointCount, const BodyDesc& desc);

	void DestroyBody(BodyId id);
	void ClearDynamicBodies();
	void ClearStaticBodies();

	bool GetBodyState(BodyId id, BodyState& outState) const;
	bool IsBodyActive(BodyId id) const;
	bool HasBody(BodyId id) const;

	void SetBodyVelocity(BodyId id, const float linearVel[3], const float angularVel[3]);
	void ApplyImpulse(BodyId id, const float impulse[3]); // mass * deltaV in kg * DF3_units/s
	void ApplyVelocityChange(BodyId id, const float deltaVel[3]); // DF3 units/s, mass-independent
	void ApplyAngularVelocityChange(BodyId id, const float deltaAngVel[3]); // rad/s

	void OptimizeBroadPhase();

	bool Raycast(const float origin[3],
	             const float direction[3],
	             float maxDistance,
	             RaycastHit& outHit,
	             uint16_t layerMask = kLayerMaskAll) const;

	WorldStats GetStats() const;

	// Internal implementation handle for sibling translation units in src/physics/.
	struct Impl;
	Impl* InternalImpl() { return m_impl.get(); }
	const Impl* InternalImpl() const { return m_impl.get(); }

private:
	std::unique_ptr<Impl> m_impl;
};

} // namespace df3::physics
