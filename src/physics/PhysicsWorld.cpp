// PHY-11: JoltPhysics-backed PhysicsWorld implementation.

#include "physics/PhysicsWorld.h"

#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <vector>

namespace df3::physics {

namespace {

// Process-wide ref-counted Jolt allocator/factory/type registration so multiple
// PhysicsWorld instances and unit tests can initialize/shut down cleanly.
std::mutex g_joltGlobalMutex;
int g_joltGlobalRefCount = 0;

void AcquireJoltGlobal() {
	std::lock_guard<std::mutex> lock(g_joltGlobalMutex);
	if (g_joltGlobalRefCount == 0) {
		JPH::RegisterDefaultAllocator();
		JPH::Factory::sInstance = new JPH::Factory();
		JPH::RegisterTypes();
	}
	++g_joltGlobalRefCount;
}

void ReleaseJoltGlobal() {
	std::lock_guard<std::mutex> lock(g_joltGlobalMutex);
	if (g_joltGlobalRefCount <= 0) {
		return;
	}
	--g_joltGlobalRefCount;
	if (g_joltGlobalRefCount == 0) {
		JPH::UnregisterTypes();
		delete JPH::Factory::sInstance;
		JPH::Factory::sInstance = nullptr;
	}
}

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
		// Debris shards collide with world and props, not with each other, so
		// burst spawns do not self-explode or burn broadphase budget.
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

class MaskObjectLayerFilter final : public JPH::ObjectLayerFilter {
public:
	explicit MaskObjectLayerFilter(uint16_t mask) : m_mask(mask) {}
	bool ShouldCollide(JPH::ObjectLayer inLayer) const override {
		if (inLayer >= static_cast<uint16_t>(Layer::Count)) {
			return false;
		}
		return (m_mask & static_cast<uint16_t>(1u << inLayer)) != 0;
	}
private:
	uint16_t m_mask;
};

} // namespace

struct PhysicsWorld::Impl {
	bool initialized = false;
	bool holdsGlobalRef = false;
	WorldConfig config{};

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
};

PhysicsWorld::PhysicsWorld() : m_impl(std::make_unique<Impl>()) {}

PhysicsWorld::~PhysicsWorld() {
	Shutdown();
}

PhysicsWorld::PhysicsWorld(PhysicsWorld&&) noexcept = default;
PhysicsWorld& PhysicsWorld::operator=(PhysicsWorld&&) noexcept = default;

bool PhysicsWorld::Init(const WorldConfig& config) {
	Shutdown();

	AcquireJoltGlobal();
	m_impl->holdsGlobalRef = true;
	m_impl->config = config;

	const uint32_t tempBytes = std::max<uint32_t>(config.tempAllocatorBytes, 512u * 1024u);
	m_impl->tempAllocator = std::make_unique<JPH::TempAllocatorImpl>(tempBytes);

	if (config.workerThreads > 0) {
		m_impl->jobSystem = std::make_unique<JPH::JobSystemThreadPool>(
			JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, static_cast<int>(config.workerThreads));
	} else {
		m_impl->jobSystem = std::make_unique<JPH::JobSystemSingleThreaded>(JPH::cMaxPhysicsJobs);
	}

	m_impl->physicsSystem = std::make_unique<JPH::PhysicsSystem>();
	const uint32_t maxBodies = std::max<uint32_t>(config.maxBodies, 64u);
	const uint32_t numBodyMutexes = 0; // auto
	const uint32_t maxPairs = std::max<uint32_t>(config.maxBodyPairs, 128u);
	const uint32_t maxConstraints = std::max<uint32_t>(config.maxContactConstraints, 128u);

	m_impl->physicsSystem->Init(
		maxBodies,
		numBodyMutexes,
		maxPairs,
		maxConstraints,
		m_impl->broadPhaseLayerInterface,
		m_impl->objectVsBroadPhaseFilter,
		m_impl->objectLayerPairFilter);

	m_impl->physicsSystem->SetGravity(JPH::Vec3(0.0f, 0.0f, config.gravityZ * kMetresPerUnit));
	m_impl->initialized = true;
	return true;
}

void PhysicsWorld::Shutdown() {
	if (!m_impl) {
		return;
	}
	if (m_impl->initialized) {
		ClearDynamicBodies();
		ClearStaticBodies();
		m_impl->physicsSystem.reset();
		m_impl->jobSystem.reset();
		m_impl->tempAllocator.reset();
		m_impl->initialized = false;
	}
	if (m_impl->holdsGlobalRef) {
		ReleaseJoltGlobal();
		m_impl->holdsGlobalRef = false;
	}
}

bool PhysicsWorld::IsInitialized() const {
	return m_impl && m_impl->initialized;
}

void PhysicsWorld::SetGravity(float gx, float gy, float gz) {
	if (!IsInitialized()) {
		return;
	}
	m_impl->physicsSystem->SetGravity(JPH::Vec3(
		gx * kMetresPerUnit, gy * kMetresPerUnit, gz * kMetresPerUnit));
}

void PhysicsWorld::Step(float dtSeconds) {
	if (!IsInitialized() || dtSeconds <= 0.0f) {
		return;
	}
	// Clamp large frame hitches and sub-step when > 1/60s for stable collisions.
	const float clampedDt = std::min(dtSeconds, 0.05f);
	const int collisionSteps = clampedDt > (1.0f / 55.0f) ? 2 : 1;
	m_impl->physicsSystem->Update(
		clampedDt,
		collisionSteps,
		m_impl->tempAllocator.get(),
		m_impl->jobSystem.get());
}

BodyId PhysicsWorld::CreateStaticBox(const float center[3],
                                     const float halfExtents[3],
                                     const float rotationXYZW[4],
                                     float friction,
                                     float restitution) {
	if (!IsInitialized() || !center || !halfExtents) {
		return kInvalidBodyId;
	}
	const float hx = std::max(halfExtents[0] * kMetresPerUnit, 0.01f);
	const float hy = std::max(halfExtents[1] * kMetresPerUnit, 0.01f);
	const float hz = std::max(halfExtents[2] * kMetresPerUnit, 0.01f);

	JPH::BoxShapeSettings shapeSettings(JPH::Vec3(hx, hy, hz));
	shapeSettings.mConvexRadius = std::min({0.02f, hx * 0.25f, hy * 0.25f, hz * 0.25f});
	JPH::ShapeSettings::ShapeResult result = shapeSettings.Create();
	if (result.HasError()) {
		return kInvalidBodyId;
	}

	JPH::BodyCreationSettings bcs(
		result.Get(),
		ToJoltRVec(center),
		ToJoltQuat(rotationXYZW),
		JPH::EMotionType::Static,
		ToObjectLayer(Layer::StaticWorld));
	bcs.mFriction = std::clamp(friction, 0.0f, 1.0f);
	bcs.mRestitution = std::clamp(restitution, 0.0f, 1.0f);

	JPH::BodyInterface& bi = m_impl->physicsSystem->GetBodyInterface();
	JPH::Body* body = bi.CreateBody(bcs);
	if (!body) {
		return kInvalidBodyId;
	}
	const JPH::BodyID id = body->GetID();
	bi.AddBody(id, JPH::EActivation::DontActivate);
	m_impl->staticBodies.push_back(id);
	return FromJoltBodyId(id);
}

BodyId PhysicsWorld::CreateDynamicBox(const float halfExtents[3], const BodyDesc& desc) {
	if (!IsInitialized() || !halfExtents) {
		return kInvalidBodyId;
	}
	const float hx = std::max(halfExtents[0] * kMetresPerUnit, 0.01f);
	const float hy = std::max(halfExtents[1] * kMetresPerUnit, 0.01f);
	const float hz = std::max(halfExtents[2] * kMetresPerUnit, 0.01f);

	JPH::BoxShapeSettings shapeSettings(JPH::Vec3(hx, hy, hz));
	shapeSettings.mDensity = std::max(desc.material.density, 10.0f);
	shapeSettings.mConvexRadius = std::min({0.015f, hx * 0.25f, hy * 0.25f, hz * 0.25f});
	JPH::ShapeSettings::ShapeResult result = shapeSettings.Create();
	if (result.HasError()) {
		return kInvalidBodyId;
	}
	return m_impl->CreateDynamicFromShape(result.Get().GetPtr(), desc);
}

BodyId PhysicsWorld::CreateDynamicSphere(float radius, const BodyDesc& desc) {
	if (!IsInitialized()) {
		return kInvalidBodyId;
	}
	const float r = std::max(radius * kMetresPerUnit, 0.01f);
	JPH::SphereShapeSettings shapeSettings(r);
	shapeSettings.mDensity = std::max(desc.material.density, 10.0f);
	JPH::ShapeSettings::ShapeResult result = shapeSettings.Create();
	if (result.HasError()) {
		return kInvalidBodyId;
	}
	return m_impl->CreateDynamicFromShape(result.Get().GetPtr(), desc);
}

BodyId PhysicsWorld::CreateDynamicConvexHull(const float* pointsXYZ, uint32_t pointCount, const BodyDesc& desc) {
	if (!IsInitialized() || !pointsXYZ || pointCount < 4) {
		return kInvalidBodyId;
	}
	JPH::Array<JPH::Vec3> pts;
	pts.reserve(pointCount);
	float minX = 1e30f, minY = 1e30f, minZ = 1e30f;
	float maxX = -1e30f, maxY = -1e30f, maxZ = -1e30f;
	for (uint32_t i = 0; i < pointCount; ++i) {
		const float x = pointsXYZ[i * 3 + 0] * kMetresPerUnit;
		const float y = pointsXYZ[i * 3 + 1] * kMetresPerUnit;
		const float z = pointsXYZ[i * 3 + 2] * kMetresPerUnit;
		minX = std::min(minX, x); maxX = std::max(maxX, x);
		minY = std::min(minY, y); maxY = std::max(maxY, y);
		minZ = std::min(minZ, z); maxZ = std::max(maxZ, z);
		pts.emplace_back(x, y, z);
	}
	const float minExtent = std::min({maxX - minX, maxY - minY, maxZ - minZ});
	JPH::ConvexHullShapeSettings shapeSettings(pts);
	shapeSettings.mDensity = std::max(desc.material.density, 10.0f);
	shapeSettings.mMaxConvexRadius = std::min(0.015f, std::max(0.001f, minExtent * 0.25f));
	JPH::ShapeSettings::ShapeResult result = shapeSettings.Create();
	if (result.HasError()) {
		// Degenerate hull fallback: small box matching bounds.
		const float fallbackHalf[3] = {
			std::max((maxX - minX) * 0.5f * kUnitsPerMetre, 0.5f),
			std::max((maxY - minY) * 0.5f * kUnitsPerMetre, 0.5f),
			std::max((maxZ - minZ) * 0.5f * kUnitsPerMetre, 0.5f),
		};
		return CreateDynamicBox(fallbackHalf, desc);
	}
	return m_impl->CreateDynamicFromShape(result.Get().GetPtr(), desc);
}

void PhysicsWorld::DestroyBody(BodyId id) {
	if (!IsInitialized() || id == kInvalidBodyId) {
		return;
	}
	const JPH::BodyID jid = ToJoltBodyId(id);
	JPH::BodyInterface& bi = m_impl->physicsSystem->GetBodyInterface();
	if (bi.IsAdded(jid)) {
		bi.RemoveBody(jid);
	}
	bi.DestroyBody(jid);

	auto eraseId = [jid](std::vector<JPH::BodyID>& list) {
		auto it = std::find(list.begin(), list.end(), jid);
		if (it != list.end()) {
			*it = list.back();
			list.pop_back();
		}
	};
	eraseId(m_impl->dynamicBodies);
	eraseId(m_impl->staticBodies);
}

void PhysicsWorld::ClearDynamicBodies() {
	if (!IsInitialized() || m_impl->dynamicBodies.empty()) {
		return;
	}
	JPH::BodyInterface& bi = m_impl->physicsSystem->GetBodyInterface();
	for (JPH::BodyID jid : m_impl->dynamicBodies) {
		if (bi.IsAdded(jid)) {
			bi.RemoveBody(jid);
		}
		bi.DestroyBody(jid);
	}
	m_impl->dynamicBodies.clear();
}

void PhysicsWorld::ClearStaticBodies() {
	if (!IsInitialized() || m_impl->staticBodies.empty()) {
		return;
	}
	JPH::BodyInterface& bi = m_impl->physicsSystem->GetBodyInterface();
	for (JPH::BodyID jid : m_impl->staticBodies) {
		if (bi.IsAdded(jid)) {
			bi.RemoveBody(jid);
		}
		bi.DestroyBody(jid);
	}
	m_impl->staticBodies.clear();
}

bool PhysicsWorld::GetBodyState(BodyId id, BodyState& outState) const {
	if (!IsInitialized() || id == kInvalidBodyId) {
		return false;
	}
	const JPH::BodyID jid = ToJoltBodyId(id);
	const JPH::BodyInterface& bi = m_impl->physicsSystem->GetBodyInterface();
	if (!bi.IsAdded(jid)) {
		return false;
	}
	JPH::RVec3 pos;
	JPH::Quat rot;
	bi.GetPositionAndRotation(jid, pos, rot);
	const JPH::Vec3 linVel = bi.GetLinearVelocity(jid);
	const JPH::Vec3 angVel = bi.GetAngularVelocity(jid);

	outState.position[0] = static_cast<float>(pos.GetX()) * kUnitsPerMetre;
	outState.position[1] = static_cast<float>(pos.GetY()) * kUnitsPerMetre;
	outState.position[2] = static_cast<float>(pos.GetZ()) * kUnitsPerMetre;
	outState.rotationXYZW[0] = rot.GetX();
	outState.rotationXYZW[1] = rot.GetY();
	outState.rotationXYZW[2] = rot.GetZ();
	outState.rotationXYZW[3] = rot.GetW();
	outState.linearVelocity[0] = linVel.GetX() * kUnitsPerMetre;
	outState.linearVelocity[1] = linVel.GetY() * kUnitsPerMetre;
	outState.linearVelocity[2] = linVel.GetZ() * kUnitsPerMetre;
	outState.angularVelocity[0] = angVel.GetX();
	outState.angularVelocity[1] = angVel.GetY();
	outState.angularVelocity[2] = angVel.GetZ();
	outState.active = bi.IsActive(jid);
	return true;
}

bool PhysicsWorld::IsBodyActive(BodyId id) const {
	if (!IsInitialized() || id == kInvalidBodyId) {
		return false;
	}
	const JPH::BodyID jid = ToJoltBodyId(id);
	const JPH::BodyInterface& bi = m_impl->physicsSystem->GetBodyInterface();
	return bi.IsAdded(jid) && bi.IsActive(jid);
}

bool PhysicsWorld::HasBody(BodyId id) const {
	if (!IsInitialized() || id == kInvalidBodyId) {
		return false;
	}
	return m_impl->physicsSystem->GetBodyInterface().IsAdded(ToJoltBodyId(id));
}

void PhysicsWorld::SetBodyVelocity(BodyId id, const float linearVel[3], const float angularVel[3]) {
	if (!IsInitialized() || id == kInvalidBodyId) {
		return;
	}
	const JPH::BodyID jid = ToJoltBodyId(id);
	JPH::BodyInterface& bi = m_impl->physicsSystem->GetBodyInterface();
	if (!bi.IsAdded(jid)) {
		return;
	}
	if (linearVel && angularVel) {
		bi.SetLinearAndAngularVelocity(
			jid,
			ToJoltVec(linearVel),
			JPH::Vec3(angularVel[0], angularVel[1], angularVel[2]));
	} else if (linearVel) {
		bi.SetLinearVelocity(jid, ToJoltVec(linearVel));
	} else if (angularVel) {
		bi.SetAngularVelocity(jid, JPH::Vec3(angularVel[0], angularVel[1], angularVel[2]));
	}
	bi.ActivateBody(jid);
}

void PhysicsWorld::ApplyImpulse(BodyId id, const float impulse[3]) {
	if (!IsInitialized() || id == kInvalidBodyId || !impulse) {
		return;
	}
	const JPH::BodyID jid = ToJoltBodyId(id);
	JPH::BodyInterface& bi = m_impl->physicsSystem->GetBodyInterface();
	if (bi.IsAdded(jid)) {
		bi.AddImpulse(jid, ToJoltVec(impulse));
	}
}

void PhysicsWorld::ApplyVelocityChange(BodyId id, const float deltaVel[3]) {
	if (!IsInitialized() || id == kInvalidBodyId || !deltaVel) {
		return;
	}
	const JPH::BodyID jid = ToJoltBodyId(id);
	JPH::BodyInterface& bi = m_impl->physicsSystem->GetBodyInterface();
	if (!bi.IsAdded(jid)) {
		return;
	}
	const JPH::Vec3 cur = bi.GetLinearVelocity(jid);
	bi.SetLinearVelocity(jid, cur + ToJoltVec(deltaVel));
	bi.ActivateBody(jid);
}

void PhysicsWorld::ApplyAngularVelocityChange(BodyId id, const float deltaAngVel[3]) {
	if (!IsInitialized() || id == kInvalidBodyId || !deltaAngVel) {
		return;
	}
	const JPH::BodyID jid = ToJoltBodyId(id);
	JPH::BodyInterface& bi = m_impl->physicsSystem->GetBodyInterface();
	if (!bi.IsAdded(jid)) {
		return;
	}
	const JPH::Vec3 cur = bi.GetAngularVelocity(jid);
	bi.SetAngularVelocity(jid, cur + JPH::Vec3(deltaAngVel[0], deltaAngVel[1], deltaAngVel[2]));
	bi.ActivateBody(jid);
}

void PhysicsWorld::OptimizeBroadPhase() {
	if (IsInitialized()) {
		m_impl->physicsSystem->OptimizeBroadPhase();
	}
}

bool PhysicsWorld::Raycast(const float origin[3],
                           const float direction[3],
                           float maxDistance,
                           RaycastHit& outHit,
                           uint16_t layerMask) const {
	outHit = RaycastHit{};
	if (!IsInitialized() || !origin || !direction || maxDistance <= 0.0f) {
		return false;
	}
	const float lenSq = direction[0] * direction[0] +
	                    direction[1] * direction[1] +
	                    direction[2] * direction[2];
	if (lenSq < 1e-10f) {
		return false;
	}
	const float invLen = 1.0f / std::sqrt(lenSq);
	const float distM = maxDistance * kMetresPerUnit;
	const JPH::RVec3 rayOrigin = ToJoltRVec(origin);
	const JPH::Vec3 rayDir(
		direction[0] * invLen * distM,
		direction[1] * invLen * distM,
		direction[2] * invLen * distM);

	const JPH::RRayCast ray(rayOrigin, rayDir);
	JPH::RayCastResult hit;
	const MaskObjectLayerFilter objFilter(layerMask);
	if (!m_impl->physicsSystem->GetNarrowPhaseQuery().CastRay(
			ray, hit, JPH::BroadPhaseLayerFilter{}, objFilter)) {
		return false;
	}

	const JPH::RVec3 hitPos = ray.GetPointOnRay(hit.mFraction);
	JPH::Vec3 normal(0.0f, 0.0f, 1.0f);
	{
		JPH::BodyLockRead lock(m_impl->physicsSystem->GetBodyLockInterface(), hit.mBodyID);
		if (lock.Succeeded()) {
			normal = lock.GetBody().GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, hitPos);
		}
	}

	outHit.hit = true;
	outHit.fraction = hit.mFraction;
	outHit.position[0] = static_cast<float>(hitPos.GetX()) * kUnitsPerMetre;
	outHit.position[1] = static_cast<float>(hitPos.GetY()) * kUnitsPerMetre;
	outHit.position[2] = static_cast<float>(hitPos.GetZ()) * kUnitsPerMetre;
	outHit.normal[0] = normal.GetX();
	outHit.normal[1] = normal.GetY();
	outHit.normal[2] = normal.GetZ();
	outHit.body = FromJoltBodyId(hit.mBodyID);
	return true;
}

WorldStats PhysicsWorld::GetStats() const {
	WorldStats stats{};
	if (!IsInitialized()) {
		return stats;
	}
	stats.staticBodies = static_cast<uint32_t>(m_impl->staticBodies.size());
	stats.dynamicBodies = static_cast<uint32_t>(m_impl->dynamicBodies.size());
	stats.activeDynamicBodies = m_impl->physicsSystem->GetNumActiveBodies(JPH::EBodyType::RigidBody);
	return stats;
}

} // namespace df3::physics
