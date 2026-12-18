// PHY-05: Opt-in decorative JoltPhysics prop world implementation.

#include "physics/prop_world.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace df3::physics {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;

} // namespace

void QuakeAnglesToQuat(const float anglesDeg[3], float outQuatXYZW[4]) {
	// Quake convention: yaw around +Z, pitch around +Y (positive pitch pitches nose down),
	// roll around +X; composed as Rz(yaw) * Ry(pitch) * Rx(roll).
	const float hp = anglesDeg[0] * 0.5f * kDegToRad;
	const float hy = anglesDeg[1] * 0.5f * kDegToRad;
	const float hr = anglesDeg[2] * 0.5f * kDegToRad;

	const float cp = std::cos(hp), sp = std::sin(hp);
	const float cy = std::cos(hy), sy = std::sin(hy);
	const float cr = std::cos(hr), sr = std::sin(hr);

	outQuatXYZW[0] = sr * cp * cy - cr * sp * sy;
	outQuatXYZW[1] = cr * sp * cy + sr * cp * sy;
	outQuatXYZW[2] = cr * cp * sy - sr * sp * cy;
	outQuatXYZW[3] = cr * cp * cy + sr * sp * sy;
}

void QuatToQuakeAngles(const float q[4], float outAnglesDeg[3]) {
	const float x = q[0], y = q[1], z = q[2], w = q[3];
	// Forward (local +X) and Right (local -Y) / Up (local +Z) from quaternion.
	const float fx = 1.0f - 2.0f * (y * y + z * z);
	const float fy = 2.0f * (x * y + w * z);
	const float fz = 2.0f * (x * z - w * y);

	const float sinPitch = std::clamp(-fz, -1.0f, 1.0f);
	const float pitch = std::asin(sinPitch);
	const float yaw = std::atan2(fy, fx);

	const float m21 = 2.0f * (y * z + w * x);
	const float m22 = 1.0f - 2.0f * (x * x + y * y);
	const float roll = std::atan2(m21, m22);

	outAnglesDeg[0] = pitch * kRadToDeg;
	outAnglesDeg[1] = yaw * kRadToDeg;
	outAnglesDeg[2] = roll * kRadToDeg;
}

PropWorld::~PropWorld() {
	Shutdown();
}

bool PropWorld::Init(uint32_t maxProps) {
	Shutdown();
	m_maxProps = std::clamp<uint32_t>(maxProps, 16u, 1024u);
	m_rngState = 0x50726F70u;

	WorldConfig cfg;
	cfg.maxBodies = m_maxProps + 128u;
	cfg.maxBodyPairs = (m_maxProps + 128u) * 2u;
	cfg.maxContactConstraints = m_maxProps * 2u + 256u;
	cfg.tempAllocatorBytes = 4u * 1024u * 1024u;
	cfg.workerThreads = 0;
	cfg.gravityZ = kDefaultGravityUnits;

	auto world = std::make_unique<PhysicsWorld>();
	if (!world->Init(cfg)) {
		return false;
	}
	m_ownedWorld = std::move(world);
	m_world = m_ownedWorld.get();
	m_ownsWorld = true;
	m_bodyByEntity.assign(kMaxEntityIndex, kInvalidBodyId);
	m_activeEntities.clear();
	m_activeEntities.reserve(m_maxProps);
	return true;
}

bool PropWorld::InitShared(PhysicsWorld& world, uint32_t maxProps) {
	Shutdown();
	if (!world.IsInitialized()) {
		return false;
	}
	m_maxProps = std::clamp<uint32_t>(maxProps, 16u, 1024u);
	m_rngState = 0x50726F70u;
	m_world = &world;
	m_ownsWorld = false;
	m_bodyByEntity.assign(kMaxEntityIndex, kInvalidBodyId);
	m_activeEntities.clear();
	m_activeEntities.reserve(m_maxProps);
	return true;
}

void PropWorld::Shutdown() {
	ClearProps();
	m_activeEntities.clear();
	m_bodyByEntity.clear();
	if (m_ownsWorld && m_ownedWorld) {
		m_ownedWorld->Shutdown();
	}
	m_ownedWorld.reset();
	m_world = nullptr;
	m_ownsWorld = false;
}

bool PropWorld::LoadLevelCollision(const std::vector<dfw::Model>& models,
                                   const dfw::CollisionData& collision,
                                   ColMeshLoadStats* outStats) {
	if (!IsInitialized()) {
		return false;
	}
	return LoadWorldCollision(*m_world, models, collision, outStats, 0.65f, 0.2f);
}

bool PropWorld::LoadLevelColMeshes(const std::vector<dfw::ColMesh>& meshes,
                                   ColMeshLoadStats* outStats) {
	if (!IsInitialized()) {
		return false;
	}
	return LoadColMeshes(*m_world, meshes, outStats, 0.65f, 0.2f);
}

uint32_t PropWorld::NextRand() {
	uint32_t x = m_rngState;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	m_rngState = x ? x : 0x50726F70u;
	return m_rngState;
}

float PropWorld::RandRange(float lo, float hi) {
	const float u = static_cast<float>(NextRand() & 0x00FFFFFFu) * (1.0f / 16777216.0f);
	return lo + (hi - lo) * u;
}

bool PropWorld::RegisterProp(const PropDesc& desc) {
	if (!IsInitialized() || desc.entityNum >= kMaxEntityIndex) {
		return false;
	}
	if (m_bodyByEntity[desc.entityNum] != kInvalidBodyId) {
		return true; // already registered
	}
	if (m_activeEntities.size() >= m_maxProps) {
		return false;
	}

	BodyDesc bdesc;
	std::memcpy(bdesc.position, desc.origin, sizeof(bdesc.position));
	QuakeAnglesToQuat(desc.anglesDeg, bdesc.rotationXYZW);
	bdesc.layer = Layer::Prop;
	bdesc.material.density = std::max(desc.density, 50.0f);
	bdesc.material.friction = std::clamp(desc.friction, 0.05f, 1.0f);
	bdesc.material.restitution = std::clamp(desc.restitution, 0.0f, 0.9f);
	bdesc.material.linearDamping = 0.08f;
	bdesc.material.angularDamping = 0.14f;
	bdesc.allowSleeping = true;

	const float half[3] = {
		std::max(desc.halfExtents[0], 2.0f),
		std::max(desc.halfExtents[1], 2.0f),
		std::max(desc.halfExtents[2], 2.0f),
	};
	const BodyId id = m_world->CreateDynamicBox(half, bdesc);
	if (id == kInvalidBodyId) {
		return false;
	}
	m_bodyByEntity[desc.entityNum] = id;
	m_activeEntities.push_back(desc.entityNum);
	return true;
}

void PropWorld::UnregisterProp(uint32_t entityNum) {
	if (!IsInitialized() || entityNum >= kMaxEntityIndex) {
		return;
	}
	const BodyId id = m_bodyByEntity[entityNum];
	if (id == kInvalidBodyId) {
		return;
	}
	m_world->DestroyBody(id);
	m_bodyByEntity[entityNum] = kInvalidBodyId;
	auto it = std::find(m_activeEntities.begin(), m_activeEntities.end(), entityNum);
	if (it != m_activeEntities.end()) {
		*it = m_activeEntities.back();
		m_activeEntities.pop_back();
	}
}

void PropWorld::ClearProps() {
	if (IsInitialized()) {
		for (uint32_t entNum : m_activeEntities) {
			if (entNum < m_bodyByEntity.size() && m_bodyByEntity[entNum] != kInvalidBodyId) {
				m_world->DestroyBody(m_bodyByEntity[entNum]);
			}
		}
	}
	std::fill(m_bodyByEntity.begin(), m_bodyByEntity.end(), kInvalidBodyId);
	m_activeEntities.clear();
}

bool PropWorld::IsOwned(uint32_t entityNum) const {
	if (entityNum >= m_bodyByEntity.size()) {
		return false;
	}
	return m_bodyByEntity[entityNum] != kInvalidBodyId;
}

uint32_t PropWorld::ApplyForcePushPull(const float casterOrigin[3],
                                       const float forwardDir[3],
                                       float radius,
                                       float coneCosMin,
                                       float pushSpeed,
                                       bool isPull) {
	if (!IsInitialized() || m_activeEntities.empty() || radius <= 1.0f) {
		return 0;
	}
	float fwd[3] = {forwardDir[0], forwardDir[1], forwardDir[2]};
	const float flen = std::sqrt(fwd[0]*fwd[0] + fwd[1]*fwd[1] + fwd[2]*fwd[2]);
	if (flen < 1e-5f) {
		return 0;
	}
	fwd[0] /= flen; fwd[1] /= flen; fwd[2] /= flen;

	uint32_t affected = 0;
	for (uint32_t entNum : m_activeEntities) {
		const BodyId id = m_bodyByEntity[entNum];
		BodyState st{};
		if (!m_world->GetBodyState(id, st)) {
			continue;
		}
		float rel[3] = {
			st.position[0] - casterOrigin[0],
			st.position[1] - casterOrigin[1],
			st.position[2] - casterOrigin[2],
		};
		const float dist = std::sqrt(rel[0]*rel[0] + rel[1]*rel[1] + rel[2]*rel[2]);
		if (dist > radius || dist < 1e-3f) {
			continue;
		}
		const float dir[3] = {rel[0] / dist, rel[1] / dist, rel[2] / dist};
		const float cosAng = dir[0] * fwd[0] + dir[1] * fwd[1] + dir[2] * fwd[2];
		if (cosAng < coneCosMin) {
			continue;
		}

		const float falloff = std::clamp(1.0f - (dist / radius) * 0.65f, 0.35f, 1.0f);
		const float spd = pushSpeed * falloff;
		const float sign = isPull ? -1.0f : 1.0f;
		const float deltaV[3] = {
			dir[0] * spd * sign,
			dir[1] * spd * sign,
			dir[2] * spd * sign + (isPull ? 130.0f : 110.0f) * falloff,
		};
		const float spin[3] = {
			RandRange(-6.0f, 6.0f),
			RandRange(-6.0f, 6.0f),
			RandRange(-6.0f, 6.0f),
		};
		m_world->ApplyVelocityChange(id, deltaV);
		m_world->ApplyAngularVelocityChange(id, spin);
		++affected;
	}
	return affected;
}

uint32_t PropWorld::ApplyExplosion(const float origin[3], float radius, float strength) {
	if (!IsInitialized() || m_activeEntities.empty() || radius <= 1.0f || strength <= 0.0f) {
		return 0;
	}
	uint32_t affected = 0;
	for (uint32_t entNum : m_activeEntities) {
		const BodyId id = m_bodyByEntity[entNum];
		BodyState st{};
		if (!m_world->GetBodyState(id, st)) {
			continue;
		}
		float rel[3] = {
			st.position[0] - origin[0],
			st.position[1] - origin[1],
			st.position[2] - origin[2],
		};
		const float dist = std::sqrt(rel[0]*rel[0] + rel[1]*rel[1] + rel[2]*rel[2]);
		if (dist > radius) {
			continue;
		}
		float dir[3] = {0.0f, 0.0f, 1.0f};
		if (dist > 1e-3f) {
			dir[0] = rel[0] / dist;
			dir[1] = rel[1] / dist;
			dir[2] = rel[2] / dist;
		}
		const float falloff = std::clamp(1.0f - (dist / radius), 0.15f, 1.0f);
		const float spd = std::clamp(strength * 3.5f, 120.0f, 650.0f) * falloff;
		const float deltaV[3] = {
			dir[0] * spd,
			dir[1] * spd,
			dir[2] * spd + 150.0f * falloff,
		};
		const float spin[3] = {
			RandRange(-10.0f, 10.0f) * falloff,
			RandRange(-10.0f, 10.0f) * falloff,
			RandRange(-10.0f, 10.0f) * falloff,
		};
		m_world->ApplyVelocityChange(id, deltaV);
		m_world->ApplyAngularVelocityChange(id, spin);
		++affected;
	}
	return affected;
}

void PropWorld::Step(float dtSeconds) {
	if (!m_ownsWorld || !IsInitialized() || m_activeEntities.empty() || dtSeconds <= 0.0f) {
		return;
	}
	m_world->Step(dtSeconds);
}

bool PropWorld::ReadPose(uint32_t entityNum, PropPose& outPose) const {
	if (!IsInitialized() || !IsOwned(entityNum)) {
		return false;
	}
	BodyState st{};
	if (!m_world->GetBodyState(m_bodyByEntity[entityNum], st)) {
		return false;
	}
	outPose.entityNum = entityNum;
	std::memcpy(outPose.origin, st.position, sizeof(outPose.origin));
	QuatToQuakeAngles(st.rotationXYZW, outPose.anglesDeg);
	outPose.active = st.active;
	return true;
}

} // namespace df3::physics
