// PHY-11: JoltPhysics-backed PhysicsWorld implementation.

#include "physics/physics_world_internal.h"

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace df3::physics {

namespace {

void Df3JoltTrace(const char* fmt, ...) {
	(void)fmt;
}

#ifdef JPH_ENABLE_ASSERTS
bool Df3JoltAssertFailed(const char* expr, const char* msg, const char* file, JPH::uint line) {
	std::fprintf(stderr, "Jolt assert failed %s:%u: (%s) %s\n",
	             file ? file : "?", static_cast<unsigned>(line),
	             expr ? expr : "", msg ? msg : "");
	return true;
}
#endif

// Process-wide ref-counted Jolt allocator/factory/type registration so multiple
// PhysicsWorld instances and unit tests can initialize/shut down cleanly.
std::mutex g_joltGlobalMutex;
int g_joltGlobalRefCount = 0;

void AcquireJoltGlobal() {
	std::lock_guard<std::mutex> lock(g_joltGlobalMutex);
	if (g_joltGlobalRefCount == 0) {
		JPH::RegisterDefaultAllocator();
		JPH::Trace = Df3JoltTrace;
#ifdef JPH_ENABLE_ASSERTS
		JPH::AssertFailed = Df3JoltAssertFailed;
#endif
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

float PhysicsWorld::GetGravityZ() const {
	if (!IsInitialized()) {
		return kDefaultGravityUnits;
	}
	return m_impl->physicsSystem->GetGravity().GetZ() * kUnitsPerMetre;
}

void PhysicsWorld::WakeDynamicBodies(float liftVelUnitsZ, float tumbleRadPerSec) {
	if (!IsInitialized() || m_impl->dynamicBodies.empty()) {
		return;
	}
	JPH::BodyInterface& bi = m_impl->physicsSystem->GetBodyInterface();
	const bool addImpulse = (std::fabs(liftVelUnitsZ) > 1e-4f) || (std::fabs(tumbleRadPerSec) > 1e-4f);
	for (size_t i = 0; i < m_impl->dynamicBodies.size(); ++i) {
		const JPH::BodyID jid = m_impl->dynamicBodies[i];
		if (!bi.IsAdded(jid)) {
			continue;
		}
		bi.ActivateBody(jid);
		if (addImpulse) {
			// Deterministic per-body variation so bodies lift off organically.
			const uint32_t h = static_cast<uint32_t>(jid.GetIndexAndSequenceNumber()) * 2654435761u;
			const float u0 = static_cast<float>(h & 0xFFu) / 255.0f;         // [0, 1]
			const float u1 = static_cast<float>((h >> 8) & 0xFFu) / 127.5f - 1.0f;  // [-1, 1]
			const float u2 = static_cast<float>((h >> 16) & 0xFFu) / 127.5f - 1.0f; // [-1, 1]
			const float u3 = static_cast<float>((h >> 24) & 0xFFu) / 127.5f - 1.0f; // [-1, 1]
			JPH::Vec3 vel = bi.GetLinearVelocity(jid);
			vel.SetZ(vel.GetZ() + (liftVelUnitsZ * (0.7f + 0.6f * u0)) * kMetresPerUnit);
			bi.SetLinearVelocity(jid, vel);
			if (tumbleRadPerSec > 1e-4f) {
				JPH::Vec3 ang = bi.GetAngularVelocity(jid);
				ang += JPH::Vec3(u1 * tumbleRadPerSec, u2 * tumbleRadPerSec, u3 * tumbleRadPerSec);
				bi.SetAngularVelocity(jid, ang);
			}
		}
	}
}

void PhysicsWorld::Step(float dtSeconds) {
	if (!IsInitialized() || dtSeconds <= 0.0f) {
		return;
	}
	// Fixed 60 Hz accumulator for framerate-invariant Jolt ragdolls/constraints (REF-01).
	constexpr float kFixedStep = 1.0f / 60.0f;
	constexpr int kMaxSubsteps = 4;
	const float clampedDt = std::min(dtSeconds, 0.10f);
	m_impl->stepAccum += clampedDt;
	int steps = 0;
	while (m_impl->stepAccum >= kFixedStep && steps < kMaxSubsteps) {
		m_impl->physicsSystem->Update(
			kFixedStep,
			1,
			m_impl->tempAllocator.get(),
			m_impl->jobSystem.get());
		m_impl->stepAccum -= kFixedStep;
		++steps;
	}
	if (steps == kMaxSubsteps && m_impl->stepAccum > kFixedStep) {
		m_impl->stepAccum = 0.0f;
	}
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
	auto eraseId = [jid](std::vector<JPH::BodyID>& list) -> bool {
		auto it = std::find(list.begin(), list.end(), jid);
		if (it != list.end()) {
			*it = list.back();
			list.pop_back();
			return true;
		}
		return false;
	};
	const bool tracked = eraseId(m_impl->dynamicBodies) || eraseId(m_impl->staticBodies);
	if (!tracked) {
		return;
	}
	JPH::BodyInterface& bi = m_impl->physicsSystem->GetBodyInterface();
	if (bi.IsAdded(jid)) {
		bi.RemoveBody(jid);
		bi.DestroyBody(jid);
	}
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
