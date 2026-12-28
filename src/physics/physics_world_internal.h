// Internal JoltPhysics implementation details shared only among src/physics/*.cpp.
// Never include this header outside src/physics/.

#pragma once

#include "physics/physics_world.h"

#include <Jolt/Jolt.h>
#include <Jolt/Core/JobSystem.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/PhysicsSystem.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace df3::physics {

inline JPH::Vec3 ToJoltVec(const float v[3]) {
	return JPH::Vec3(v[0] * kMetresPerUnit, v[1] * kMetresPerUnit, v[2] * kMetresPerUnit);
}

inline JPH::RVec3 ToJoltRVec(const float v[3]) {
	return JPH::RVec3(v[0] * kMetresPerUnit, v[1] * kMetresPerUnit, v[2] * kMetresPerUnit);
}

inline JPH::Quat ToJoltQuat(const float q[4]) {
	if (!q) {
		return JPH::Quat::sIdentity();
	}
	const float lenSq = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
	if (lenSq < 1e-8f) {
		return JPH::Quat::sIdentity();
	}
	const float invLen = 1.0f / std::sqrt(lenSq);
	return JPH::Quat(q[0] * invLen, q[1] * invLen, q[2] * invLen, q[3] * invLen);
}

inline JPH::ObjectLayer ToObjectLayer(Layer layer) {
	return static_cast<JPH::ObjectLayer>(layer);
}

inline JPH::BodyID ToJoltBodyId(BodyId id) {
	return JPH::BodyID(id);
}

inline BodyId FromJoltBodyId(JPH::BodyID id) {
	return id.IsInvalid() ? kInvalidBodyId : id.GetIndexAndSequenceNumber();
}

namespace BroadPhaseLayers {
	static constexpr JPH::BroadPhaseLayer kNonMoving(0);
	static constexpr JPH::BroadPhaseLayer kMoving(1);
	static constexpr uint32_t kNumLayers = 2;
}

class Df3BroadPhaseLayerInterface final : public JPH::BroadPhaseLayerInterface {
public:
	uint32_t GetNumBroadPhaseLayers() const override {
		return BroadPhaseLayers::kNumLayers;
	}

	JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer inLayer) const override {
		if (inLayer == ToObjectLayer(Layer::StaticWorld)) {
			return BroadPhaseLayers::kNonMoving;
		}
		return BroadPhaseLayers::kMoving;
	}

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
	const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer inLayer) const override {
		switch (static_cast<JPH::BroadPhaseLayer::Type>(inLayer)) {
		case 0: return "NON_MOVING";
		case 1: return "MOVING";
		default: return "UNKNOWN";
		}
	}
#endif
};

class Df3ObjectVsBroadPhaseLayerFilter final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
	bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::BroadPhaseLayer inLayer2) const override {
		if (inLayer1 == ToObjectLayer(Layer::StaticWorld)) {
			return inLayer2 == BroadPhaseLayers::kMoving;
		}
		return true;
	}
};

class Df3ObjectLayerPairFilter final : public JPH::ObjectLayerPairFilter {
public:
	bool ShouldCollide(JPH::ObjectLayer inObject1, JPH::ObjectLayer inObject2) const override {
		const auto l1 = static_cast<Layer>(inObject1);
		const auto l2 = static_cast<Layer>(inObject2);
		if (l1 == Layer::StaticWorld && l2 == Layer::StaticWorld) {
			return false;
		}
		if (l1 == Layer::Debris && l2 == Layer::Debris) {
			return false;
		}
		if ((l1 == Layer::Debris && l2 == Layer::Ragdoll) ||
		    (l1 == Layer::Ragdoll && l2 == Layer::Debris)) {
			return false;
		}
		if (l1 == Layer::Ragdoll && l2 == Layer::Ragdoll) {
			return false;
		}
		return true;
	}
};

struct PhysicsWorld::Impl {
	bool initialized = false;
	bool holdsGlobalRef = false;
	WorldConfig config{};
	float stepAccum = 0.0f;

	std::unique_ptr<JPH::TempAllocatorImpl> tempAllocator;
	std::unique_ptr<JPH::JobSystem> jobSystem;
	Df3BroadPhaseLayerInterface broadPhaseLayerInterface;
	Df3ObjectVsBroadPhaseLayerFilter objectVsBroadPhaseFilter;
	Df3ObjectLayerPairFilter objectLayerPairFilter;
	std::unique_ptr<JPH::PhysicsSystem> physicsSystem;

	std::vector<JPH::BodyID> staticBodies;
	std::vector<JPH::BodyID> dynamicBodies;

	BodyId CreateDynamicFromShape(const JPH::Shape* shape, const BodyDesc& desc) {
		if (!initialized || !shape) {
			return kInvalidBodyId;
		}
		const JPH::RVec3 pos = ToJoltRVec(desc.position);
		const JPH::Quat rot = ToJoltQuat(desc.rotationXYZW);
		JPH::BodyCreationSettings bcs(shape, pos, rot, JPH::EMotionType::Dynamic, ToObjectLayer(desc.layer));
		bcs.mFriction = std::clamp(desc.material.friction, 0.0f, 1.0f);
		bcs.mRestitution = std::clamp(desc.material.restitution, 0.0f, 1.0f);
		bcs.mLinearDamping = std::max(0.0f, desc.material.linearDamping);
		bcs.mAngularDamping = std::max(0.0f, desc.material.angularDamping);
		bcs.mAllowSleeping = desc.allowSleeping;
		bcs.mLinearVelocity = ToJoltVec(desc.linearVelocity);
		bcs.mAngularVelocity = JPH::Vec3(desc.angularVelocity[0], desc.angularVelocity[1], desc.angularVelocity[2]);
		// Fast thin debris & glass shards use LinearCast CCD so they never tunnel through floors/walls.
		if (desc.layer == Layer::Debris) {
			bcs.mMotionQuality = JPH::EMotionQuality::LinearCast;
		}

		JPH::BodyInterface& bi = physicsSystem->GetBodyInterface();
		JPH::Body* body = bi.CreateBody(bcs);
		if (!body) {
			return kInvalidBodyId;
		}
		const JPH::BodyID id = body->GetID();
		bi.AddBody(id, JPH::EActivation::Activate);
		dynamicBodies.push_back(id);
		return FromJoltBodyId(id);
	}

	BodyId AddStaticShape(const JPH::Shape* shape, float friction, float restitution) {
		if (!initialized || !shape) {
			return kInvalidBodyId;
		}
		JPH::BodyCreationSettings bcs(
			shape,
			JPH::RVec3::sZero(),
			JPH::Quat::sIdentity(),
			JPH::EMotionType::Static,
			ToObjectLayer(Layer::StaticWorld));
		bcs.mFriction = std::clamp(friction, 0.0f, 1.0f);
		bcs.mRestitution = std::clamp(restitution, 0.0f, 1.0f);

		JPH::BodyInterface& bi = physicsSystem->GetBodyInterface();
		JPH::Body* body = bi.CreateBody(bcs);
		if (!body) {
			return kInvalidBodyId;
		}
		const JPH::BodyID id = body->GetID();
		bi.AddBody(id, JPH::EActivation::DontActivate);
		staticBodies.push_back(id);
		return FromJoltBodyId(id);
	}
};

} // namespace df3::physics
