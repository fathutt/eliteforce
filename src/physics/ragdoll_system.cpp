// PHY-04: Client-side cosmetic JoltPhysics humanoid ragdoll on dfo_anim::Skeleton.

#include "physics/ragdoll_system.h"
#include "physics/physics_world_internal.h"

#include <Jolt/Physics/Collision/GroupFilterTable.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/Ragdoll/Ragdoll.h>
#include <Jolt/Skeleton/Skeleton.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace df3::physics {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

// Canonical 11-limb humanoid ragdoll topology (Mixamo, Raven, and EF2 Bip01 aliases).
struct LimbTemplate {
	const char* names[4];
	const char* childHints[4];
	int parentLimb; // -1 for root pelvis
	float radiusUnits;
	float defaultLenUnits;
	float massKg;
	float normalHalfConeDeg;
	float planeHalfConeDeg;
	float twistDeg;
};

constexpr int kNumLimbs = 11;
constexpr LimbTemplate kLimbs[kNumLimbs] = {
	// 0: Root pelvis
	{ { "Hips", "pelvis", "Bip01 Pelvis", nullptr },
	  { "Spine2", "thoracic", "Bip01 Spine2", "Bip01 Spine1" },
	  -1, 5.5f, 10.0f, 18.0f,  0.0f,  0.0f,  0.0f },
	// 1: Chest / upper torso
	{ { "Spine2", "thoracic", "Bip01 Spine2", "Bip01 Spine1" },
	  { "Head", "cranium", "Bip01 Head", nullptr },
	   0, 6.2f, 14.0f, 22.0f, 28.0f, 24.0f, 20.0f },
	// 2: Head
	{ { "Head", "cranium", "Bip01 Head", nullptr },
	  { nullptr, nullptr, nullptr, nullptr },
	   1, 4.6f,  7.5f,  5.5f, 34.0f, 28.0f, 35.0f },
	// 3: Left upper arm
	{ { "LeftArm", "lhumerus", "Bip01 L UpperArm", nullptr },
	  { "LeftForeArm", "lradius", "Bip01 L Forearm", nullptr },
	   1, 3.0f, 11.0f,  4.0f, 65.0f, 55.0f, 35.0f },
	// 4: Left forearm (elbow hinge)
	{ { "LeftForeArm", "lradius", "Bip01 L Forearm", nullptr },
	  { "LeftHand", "lhand", "Bip01 L Hand", nullptr },
	   3, 2.5f, 10.0f,  2.8f, 18.0f, 58.0f, 16.0f },
	// 5: Right upper arm
	{ { "RightArm", "rhumerus", "Bip01 R UpperArm", nullptr },
	  { "RightForeArm", "rradius", "Bip01 R Forearm", nullptr },
	   1, 3.0f, 11.0f,  4.0f, 65.0f, 55.0f, 35.0f },
	// 6: Right forearm (elbow hinge)
	{ { "RightForeArm", "rradius", "Bip01 R Forearm", nullptr },
	  { "RightHand", "rhand", "Bip01 R Hand", nullptr },
	   5, 2.5f, 10.0f,  2.8f, 18.0f, 58.0f, 16.0f },
	// 7: Left thigh
	{ { "LeftUpLeg", "lfemuryz", "Bip01 L Thigh", nullptr },
	  { "LeftLeg", "ltibia", "Bip01 L Calf", nullptr },
	   0, 4.0f, 15.0f,  9.0f, 52.0f, 36.0f, 20.0f },
	// 8: Left shin (knee hinge)
	{ { "LeftLeg", "ltibia", "Bip01 L Calf", nullptr },
	  { "LeftFoot", "ltalus", "Bip01 L Foot", nullptr },
	   7, 3.2f, 15.0f,  5.5f, 18.0f, 58.0f, 12.0f },
	// 9: Right thigh
	{ { "RightUpLeg", "rfemuryz", "Bip01 R Thigh", nullptr },
	  { "RightLeg", "rtibia", "Bip01 R Calf", nullptr },
	   0, 4.0f, 15.0f,  9.0f, 52.0f, 36.0f, 20.0f },
	// 10: Right shin (knee hinge)
	{ { "RightLeg", "rtibia", "Bip01 R Calf", nullptr },
	  { "RightFoot", "rtalus", "Bip01 R Foot", nullptr },
	   9, 3.2f, 15.0f,  5.5f, 18.0f, 58.0f, 12.0f },
};

int FindBoneAny(const dfo_anim::Skeleton& skel, const char* const aliases[4]) {
	for (int i = 0; i < 4; ++i) {
		if (!aliases[i]) {
			continue;
		}
		const int idx = skel.FindBone(aliases[i]);
		if (idx >= 0) {
			return idx;
		}
	}
	return -1;
}

dfo_anim::Mat3x4 Mul3x4(const dfo_anim::Mat3x4& a, const dfo_anim::Mat3x4& b) {
	dfo_anim::Mat3x4 r{};
	for (int row = 0; row < 3; ++row) {
		const float a0 = a.m[row * 4 + 0];
		const float a1 = a.m[row * 4 + 1];
		const float a2 = a.m[row * 4 + 2];
		const float a3 = a.m[row * 4 + 3];
		r.m[row * 4 + 0] = a0 * b.m[0] + a1 * b.m[4] + a2 * b.m[8];
		r.m[row * 4 + 1] = a0 * b.m[1] + a1 * b.m[5] + a2 * b.m[9];
		r.m[row * 4 + 2] = a0 * b.m[2] + a1 * b.m[6] + a2 * b.m[10];
		r.m[row * 4 + 3] = a0 * b.m[3] + a1 * b.m[7] + a2 * b.m[11] + a3;
	}
	return r;
}

// Orthonormal rigid inverse of Mat3x4 (rot^T, -rot^T * t).
dfo_anim::Mat3x4 InvertRigid3x4(const dfo_anim::Mat3x4& a) {
	dfo_anim::Mat3x4 r{};
	// Normalize rows in case of tiny scale drift.
	float rows[3][3];
	for (int i = 0; i < 3; ++i) {
		const float len = std::sqrt(a.m[i * 4 + 0] * a.m[i * 4 + 0] +
		                            a.m[i * 4 + 1] * a.m[i * 4 + 1] +
		                            a.m[i * 4 + 2] * a.m[i * 4 + 2]);
		const float inv = (len > 1e-6f) ? (1.0f / len) : 1.0f;
		rows[i][0] = a.m[i * 4 + 0] * inv;
		rows[i][1] = a.m[i * 4 + 1] * inv;
		rows[i][2] = a.m[i * 4 + 2] * inv;
	}
	for (int i = 0; i < 3; ++i) {
		r.m[i * 4 + 0] = rows[0][i];
		r.m[i * 4 + 1] = rows[1][i];
		r.m[i * 4 + 2] = rows[2][i];
	}
	const float tx = a.m[3], ty = a.m[7], tz = a.m[11];
	r.m[3]  = -(r.m[0] * tx + r.m[1] * ty + r.m[2] * tz);
	r.m[7]  = -(r.m[4] * tx + r.m[5] * ty + r.m[6] * tz);
	r.m[11] = -(r.m[8] * tx + r.m[9] * ty + r.m[10] * tz);
	return r;
}

void SafeScaleVec(const float* inScale, float outScale[3]) {
	for (int i = 0; i < 3; ++i) {
		const float s = inScale ? inScale[i] : 1.0f;
		outScale[i] = (std::isfinite(s) && s > 0.05f && s < 20.0f) ? s : 1.0f;
	}
}

dfo_anim::Mat3x4 EntityTransform3x4(const float origin[3], const float axis[9]) {
	// DF3 entity axis[3][3] rows are world vectors of model local +X, +Y, +Z.
	// So worldPoint = origin + axis[0]*lx + axis[1]*ly + axis[2]*lz => columns are axis[0], axis[1], axis[2].
	dfo_anim::Mat3x4 m{};
	m.m[0] = axis[0]; m.m[1] = axis[3]; m.m[2]  = axis[6]; m.m[3]  = origin[0];
	m.m[4] = axis[1]; m.m[5] = axis[4]; m.m[6]  = axis[7]; m.m[7]  = origin[1];
	m.m[8] = axis[2]; m.m[9] = axis[5]; m.m[10] = axis[8]; m.m[11] = origin[2];
	return m;
}

dfo_anim::Mat3x4 MatFromPosQuat(const float pos[3], const float q[4]) {
	const float x = q[0], y = q[1], z = q[2], w = q[3];
	const float r00 = 1.0f - 2.0f * (y * y + z * z);
	const float r01 = 2.0f * (x * y - z * w);
	const float r02 = 2.0f * (x * z + y * w);
	const float r10 = 2.0f * (x * y + z * w);
	const float r11 = 1.0f - 2.0f * (x * x + z * z);
	const float r12 = 2.0f * (y * z - x * w);
	const float r20 = 2.0f * (x * z - y * w);
	const float r21 = 2.0f * (y * z + x * w);
	const float r22 = 1.0f - 2.0f * (x * x + y * y);
	dfo_anim::Mat3x4 m{};
	m.m[0] = r00; m.m[1] = r01; m.m[2]  = r02; m.m[3]  = pos[0];
	m.m[4] = r10; m.m[5] = r11; m.m[6]  = r12; m.m[7]  = pos[1];
	m.m[8] = r20; m.m[9] = r21; m.m[10] = r22; m.m[11] = pos[2];
	return m;
}

// Transform model-space bone matrix to rigid world-space bone matrix (positions scaled by
// entityScale, basis kept orthonormal so Jolt bodies and readback never distort rotation).
dfo_anim::Mat3x4 ModelBoneToWorldRigid(const dfo_anim::Mat3x4& entRigid,
                                       const float scale[3],
                                       const dfo_anim::Mat3x4& modelBone) {
	dfo_anim::Mat3x4 scaled = modelBone;
	scaled.m[3]  *= scale[0];
	scaled.m[7]  *= scale[1];
	scaled.m[11] *= scale[2];
	return Mul3x4(entRigid, scaled);
}

// Inverse of ModelBoneToWorldRigid: rigid world bone -> unscaled model-space bone.
dfo_anim::Mat3x4 WorldRigidToModelBone(const dfo_anim::Mat3x4& invEntRigid,
                                       const float scale[3],
                                       const dfo_anim::Mat3x4& worldBone) {
	dfo_anim::Mat3x4 m = Mul3x4(invEntRigid, worldBone);
	m.m[3]  /= scale[0];
	m.m[7]  /= scale[1];
	m.m[11] /= scale[2];
	return m;
}

JPH::Quat Mat3x4ToQuat(const dfo_anim::Mat3x4& m) {
	const JPH::Vec3 cx = JPH::Vec3(m.m[0], m.m[4], m.m[8]).NormalizedOr(JPH::Vec3::sAxisX());
	const JPH::Vec3 cy = JPH::Vec3(m.m[1], m.m[5], m.m[9]).NormalizedOr(JPH::Vec3::sAxisY());
	const JPH::Vec3 cz = cx.Cross(cy).NormalizedOr(JPH::Vec3::sAxisZ());
	const JPH::Vec3 cyOrtho = cz.Cross(cx).NormalizedOr(JPH::Vec3::sAxisY());
	const JPH::Mat44 rot(
		JPH::Vec4(cx, 0.0f),
		JPH::Vec4(cyOrtho, 0.0f),
		JPH::Vec4(cz, 0.0f),
		JPH::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
	return rot.GetQuaternion().Normalized();
}

dfo_anim::Mat3x4 QuatTransToMat3x4(const JPH::Quat& q, float tx, float ty, float tz) {
	const JPH::Mat44 r = JPH::Mat44::sRotation(q.Normalized());
	const JPH::Vec3 cx = r.GetAxisX();
	const JPH::Vec3 cy = r.GetAxisY();
	const JPH::Vec3 cz = r.GetAxisZ();
	dfo_anim::Mat3x4 m{};
	m.m[0] = cx.GetX(); m.m[1] = cy.GetX(); m.m[2]  = cz.GetX(); m.m[3]  = tx;
	m.m[4] = cx.GetY(); m.m[5] = cy.GetY(); m.m[6]  = cz.GetY(); m.m[7]  = ty;
	m.m[8] = cx.GetZ(); m.m[9] = cy.GetZ(); m.m[10] = cz.GetZ(); m.m[11] = tz;
	return m;
}

struct BridgeBone {
	int boneIdx = -1;
	int ancBone = -1;
	int descBone = -1;
	float frac = 0.5f;
	JPH::Quat relFromAnc = JPH::Quat::sIdentity();
	JPH::Quat relFromDesc = JPH::Quat::sIdentity();
};
dfo_anim::Mat3x4 JoltMetresToMat3x4(const JPH::RMat44& jm) {
	dfo_anim::Mat3x4 m{};
	const JPH::Vec3 cx = jm.GetAxisX();
	const JPH::Vec3 cy = jm.GetAxisY();
	const JPH::Vec3 cz = jm.GetAxisZ();
	const JPH::RVec3 t = jm.GetTranslation();
	m.m[0] = cx.GetX(); m.m[1] = cy.GetX(); m.m[2]  = cz.GetX(); m.m[3]  = static_cast<float>(t.GetX()) * kUnitsPerMetre;
	m.m[4] = cx.GetY(); m.m[5] = cy.GetY(); m.m[6]  = cz.GetY(); m.m[7]  = static_cast<float>(t.GetY()) * kUnitsPerMetre;
	m.m[8] = cx.GetZ(); m.m[9] = cy.GetZ(); m.m[10] = cz.GetZ(); m.m[11] = static_cast<float>(t.GetZ()) * kUnitsPerMetre;
	return m;
}

// Build an orthonormal orientation whose local +Y axis (Jolt CapsuleShape axis) aligns with `dir`.
JPH::Quat QuatAlignYToDir(const JPH::Vec3& dir) {
	const JPH::Vec3 y = dir.NormalizedOr(JPH::Vec3::sAxisZ());
	JPH::Vec3 ref = (std::fabs(y.GetX()) < 0.85f) ? JPH::Vec3::sAxisX() : JPH::Vec3::sAxisZ();
	const JPH::Vec3 z = ref.Cross(y).NormalizedOr(JPH::Vec3::sAxisZ());
	const JPH::Vec3 x = y.Cross(z).NormalizedOr(JPH::Vec3::sAxisX());
	const JPH::Mat44 rot(
		JPH::Vec4(x, 0.0f),
		JPH::Vec4(y, 0.0f),
		JPH::Vec4(z, 0.0f),
		JPH::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
	return rot.GetQuaternion().Normalized();
}

struct ActiveRagdoll {
	int entityNum = -1;
	uint64_t spawnOrder = 0;
	std::unique_ptr<JPH::Ragdoll> ragdoll;
	JPH::Ref<JPH::RagdollSettings> settings;
	// Mapping from Jolt limb index [0..limbCount) -> dfo skeleton bone index.
	std::vector<int> limbToBone;
	// Transform from Jolt capsule body frame back to the skeleton bone's frame (DF3 units).
	std::vector<dfo_anim::Mat3x4> boneFromBody;
	// Local transforms of all skeleton bones captured at death so unsimulated descendants
	// (hands, feet, fingers, eyes, tails) follow their parent smoothly.
	std::vector<dfo_anim::Mat3x4> capturedLocal;
	// Intermediate undriven bones along driven chains (Spine, Spine1, Neck, twist bones)
	// blended between their driven ancestor and driven descendant so the torso never pinches.
	std::vector<BridgeBone> bridgeBones;
};

struct ActiveFallbackBody {
	int entityNum = -1;
	uint64_t spawnOrder = 0;
	BodyId bodyId = kInvalidBodyId;
	dfo_anim::Mat3x4 entFromBody;
};

} // namespace

struct RagdollSystem::Impl {
	std::unique_ptr<PhysicsWorld> ownedWorld;
	PhysicsWorld* world = nullptr;
	bool ownsWorld = false;
	std::vector<ActiveRagdoll> ragdolls;
	std::vector<ActiveFallbackBody> fallbacks;
	uint32_t maxRagdolls = 16;
	uint32_t nextCollisionGroup = 1;
	uint64_t spawnSeq = 0;

	void DestroyIndex(size_t idx) {
		if (idx >= ragdolls.size()) return;
		ActiveRagdoll& r = ragdolls[idx];
		if (r.ragdoll) {
			if (world && world->IsInitialized() && r.ragdoll->GetBodyCount() > 0 &&
			    world->HasBody(FromJoltBodyId(r.ragdoll->GetBodyID(0)))) {
				r.ragdoll->RemoveFromPhysicsSystem();
			}
			r.ragdoll.reset();
		}
		r.settings = nullptr;
		if (idx + 1 < ragdolls.size()) {
			ragdolls[idx] = std::move(ragdolls.back());
		}
		ragdolls.pop_back();
	}

	void DestroyFallbackIndex(size_t idx) {
		if (idx >= fallbacks.size()) return;
		ActiveFallbackBody& f = fallbacks[idx];
		if (f.bodyId != kInvalidBodyId && world && world->IsInitialized() && world->HasBody(f.bodyId)) {
			world->DestroyBody(f.bodyId);
		}
		f.bodyId = kInvalidBodyId;
		if (idx + 1 < fallbacks.size()) {
			fallbacks[idx] = std::move(fallbacks.back());
		}
		fallbacks.pop_back();
	}

	int FindIndex(int entityNum) const {
		for (size_t i = 0; i < ragdolls.size(); ++i) {
			if (ragdolls[i].entityNum == entityNum) {
				return static_cast<int>(i);
			}
		}
		return -1;
	}

	int FindFallbackIndex(int entityNum) const {
		for (size_t i = 0; i < fallbacks.size(); ++i) {
			if (fallbacks[i].entityNum == entityNum) {
				return static_cast<int>(i);
			}
		}
		return -1;
	}

	void EvictOldestIfAtCap() {
		while (ragdolls.size() + fallbacks.size() >= maxRagdolls) {
			bool evictFallback = false;
			size_t oldestIdx = 0;
			uint64_t oldestOrder = UINT64_MAX;
			for (size_t i = 0; i < ragdolls.size(); ++i) {
				if (ragdolls[i].spawnOrder < oldestOrder) {
					oldestOrder = ragdolls[i].spawnOrder;
					oldestIdx = i;
					evictFallback = false;
				}
			}
			for (size_t i = 0; i < fallbacks.size(); ++i) {
				if (fallbacks[i].spawnOrder < oldestOrder) {
					oldestOrder = fallbacks[i].spawnOrder;
					oldestIdx = i;
					evictFallback = true;
				}
			}
			if (oldestOrder == UINT64_MAX) {
				break;
			}
			if (evictFallback) {
				DestroyFallbackIndex(oldestIdx);
			} else {
				DestroyIndex(oldestIdx);
			}
		}
	}
};

RagdollSystem::RagdollSystem() : m_impl(std::make_unique<Impl>()) {}
RagdollSystem::~RagdollSystem() { Shutdown(); }

bool RagdollSystem::Init(uint32_t maxRagdolls) {
	Shutdown();
	m_impl->maxRagdolls = std::clamp<uint32_t>(maxRagdolls, 2u, 32u);
	m_impl->nextCollisionGroup = 1;
	m_impl->spawnSeq = 0;

	WorldConfig cfg;
	cfg.maxBodies = m_impl->maxRagdolls * 16u + 128u;
	cfg.maxBodyPairs = cfg.maxBodies * 4u;
	cfg.maxContactConstraints = cfg.maxBodies * 4u;
	cfg.tempAllocatorBytes = 4u * 1024u * 1024u;
	cfg.workerThreads = 0;
	cfg.gravityZ = kDefaultGravityUnits;
	auto w = std::make_unique<PhysicsWorld>();
	if (!w->Init(cfg)) {
		return false;
	}
	m_impl->ownedWorld = std::move(w);
	m_impl->world = m_impl->ownedWorld.get();
	m_impl->ownsWorld = true;
	return true;
}

bool RagdollSystem::InitShared(PhysicsWorld& world, uint32_t maxRagdolls) {
	Shutdown();
	if (!world.IsInitialized()) {
		return false;
	}
	m_impl->maxRagdolls = std::clamp<uint32_t>(maxRagdolls, 2u, 32u);
	m_impl->nextCollisionGroup = 1;
	m_impl->spawnSeq = 0;
	m_impl->world = &world;
	m_impl->ownsWorld = false;
	return true;
}

void RagdollSystem::Shutdown() {
	if (!m_impl) return;
	ClearRagdolls();
	if (m_impl->ownsWorld && m_impl->ownedWorld) {
		m_impl->ownedWorld->Shutdown();
	}
	m_impl->ownedWorld.reset();
	m_impl->world = nullptr;
	m_impl->ownsWorld = false;
}

bool RagdollSystem::IsInitialized() const {
	return m_impl && m_impl->world != nullptr && m_impl->world->IsInitialized();
}

bool RagdollSystem::LoadLevelCollision(const std::vector<dfw::Model>& models,
                                       const dfw::CollisionData& collision,
                                       ColMeshLoadStats* outStats) {
	if (!IsInitialized()) return false;
	return LoadWorldCollision(*m_impl->world, models, collision, outStats, 0.7f, 0.12f);
}

bool RagdollSystem::LoadLevelColMeshes(const std::vector<dfw::ColMesh>& meshes,
                                       ColMeshLoadStats* outStats) {
	if (!IsInitialized()) return false;
	return LoadColMeshes(*m_impl->world, meshes, outStats, 0.7f, 0.12f);
}

bool RagdollSystem::SpawnRagdoll(const RagdollSpawnDesc& desc,
                                 const dfo_anim::Skeleton& skel,
                                 const std::vector<dfo_anim::Mat3x4>& modelWorldMatrices) {
	if (!IsInitialized() || desc.entityNum < 0) {
		return false;
	}
	const size_t boneCount = skel.BoneCount();
	if (boneCount == 0 || modelWorldMatrices.size() < boneCount) {
		return false;
	}

	// Replace existing ragdoll or fallback body for same entity if respawned.
	DestroyRagdoll(desc.entityNum);

	// Resolve canonical humanoid limbs; require pelvis + torso and >= 5 resolved limbs.
	int templateToBone[kNumLimbs];
	int templateToLimb[kNumLimbs];
	std::vector<int> limbToTemplate;
	std::vector<int> limbToBone;

	for (int i = 0; i < kNumLimbs; ++i) {
		templateToBone[i] = FindBoneAny(skel, kLimbs[i].names);
		templateToLimb[i] = -1;
	}
	// Must have Pelvis (0) and Spine (1) to be a valid humanoid ragdoll.
	if (templateToBone[0] < 0 || templateToBone[1] < 0) {
		return false;
	}

	for (int i = 0; i < kNumLimbs; ++i) {
		if (templateToBone[i] < 0) continue;
		const int pTmpl = kLimbs[i].parentLimb;
		if (pTmpl >= 0 && templateToLimb[pTmpl] < 0) continue;
		templateToLimb[i] = static_cast<int>(limbToBone.size());
		limbToTemplate.push_back(i);
		limbToBone.push_back(templateToBone[i]);
	}
	if (limbToBone.size() < 5) {
		return false;
	}

	// Evict oldest ragdoll/fallback when cap is reached.
	m_impl->EvictOldestIfAtCap();

	// Capture death-moment local transforms for all skeleton bones (so unsimulated children follow).
	std::vector<dfo_anim::Mat3x4> capturedLocal(boneCount);
	for (size_t i = 0; i < boneCount; ++i) {
		const int p = skel.nodes[i].parent;
		if (p >= 0 && static_cast<size_t>(p) < boneCount) {
			capturedLocal[i] = Mul3x4(InvertRigid3x4(modelWorldMatrices[static_cast<size_t>(p)]),
			                          modelWorldMatrices[i]);
		} else {
			capturedLocal[i] = modelWorldMatrices[i];
		}
	}

	const dfo_anim::Mat3x4 entWorld = EntityTransform3x4(desc.entityOrigin, desc.entityAxis);
	float entScale[3];
	SafeScaleVec(desc.entityScale, entScale);
	const float avgScale = (entScale[0] + entScale[1] + entScale[2]) * (1.0f / 3.0f);
	const JPH::Vec3 entLeftWorld = JPH::Vec3(desc.entityAxis[3], desc.entityAxis[4], desc.entityAxis[5])
		.NormalizedOr(JPH::Vec3::sAxisY());

	// Precompute bridge bones sitting on the skeleton chain between two driven limbs
	// (e.g. Hips -> Spine -> Spine1 -> Spine2, Spine2 -> Neck -> Head, twist bones).
	std::vector<uint8_t> isDrivenBone(boneCount, 0);
	for (int b : limbToBone) {
		if (b >= 0 && static_cast<size_t>(b) < boneCount) {
			isDrivenBone[static_cast<size_t>(b)] = 1;
		}
	}
	std::vector<BridgeBone> bridgeBones;
	for (size_t b = 0; b < boneCount; ++b) {
		if (isDrivenBone[b]) continue;
		// Nearest driven ancestor.
		int anc = skel.nodes[b].parent;
		while (anc >= 0 && static_cast<size_t>(anc) < boneCount && !isDrivenBone[static_cast<size_t>(anc)]) {
			anc = skel.nodes[static_cast<size_t>(anc)].parent;
		}
		if (anc < 0) continue;
		// Nearest driven descendant along this bone's subtree (prefer first driven child chain).
		int descBone = -1;
		int bestDepth = 10000;
		for (int lb : limbToBone) {
			if (lb < 0 || static_cast<size_t>(lb) >= boneCount) continue;
			int cur = skel.nodes[static_cast<size_t>(lb)].parent;
			int depth = 1;
			while (cur >= 0 && static_cast<size_t>(cur) < boneCount) {
				if (cur == static_cast<int>(b)) {
					if (depth < bestDepth) {
						bestDepth = depth;
						descBone = lb;
					}
					break;
				}
				if (isDrivenBone[static_cast<size_t>(cur)]) break;
				cur = skel.nodes[static_cast<size_t>(cur)].parent;
				++depth;
			}
		}
		if (descBone < 0) continue;

		const dfo_anim::Mat3x4& mA = modelWorldMatrices[static_cast<size_t>(anc)];
		const dfo_anim::Mat3x4& mB = modelWorldMatrices[b];
		const dfo_anim::Mat3x4& mD = modelWorldMatrices[static_cast<size_t>(descBone)];
		const float adx = mD.m[3] - mA.m[3], ady = mD.m[7] - mA.m[7], adz = mD.m[11] - mA.m[11];
		const float abx = mB.m[3] - mA.m[3], aby = mB.m[7] - mA.m[7], abz = mB.m[11] - mA.m[11];
		const float adLenSq = adx * adx + ady * ady + adz * adz;
		const float frac = (adLenSq > 1e-4f)
			? std::clamp((abx * adx + aby * ady + abz * adz) / adLenSq, 0.05f, 0.95f)
			: 0.5f;

		const JPH::Quat qA = Mat3x4ToQuat(mA);
		const JPH::Quat qB = Mat3x4ToQuat(mB);
		const JPH::Quat qD = Mat3x4ToQuat(mD);

		BridgeBone bb;
		bb.boneIdx = static_cast<int>(b);
		bb.ancBone = anc;
		bb.descBone = descBone;
		bb.frac = frac;
		bb.relFromAnc = (qA.Conjugated() * qB).Normalized();
		bb.relFromDesc = (qD.Conjugated() * qB).Normalized();
		bridgeBones.push_back(bb);
	}

	JPH::Ref<JPH::Skeleton> jSkel = new JPH::Skeleton();
	JPH::Ref<JPH::RagdollSettings> settings = new JPH::RagdollSettings();
	settings->mSkeleton = jSkel;
	settings->mParts.resize(limbToBone.size());

	std::vector<dfo_anim::Mat3x4> boneFromBody(limbToBone.size());
	std::vector<JPH::RVec3> limbJointWorldM(limbToBone.size());
	std::vector<JPH::Vec3> limbDirWorld(limbToBone.size());
	std::vector<JPH::Mat44> initMatrices(limbToBone.size());

	for (size_t li = 0; li < limbToBone.size(); ++li) {
		const int tmplIdx = limbToTemplate[li];
		const LimbTemplate& tmpl = kLimbs[tmplIdx];
		const int boneIdx = limbToBone[li];
		const int parentLimb = (tmpl.parentLimb >= 0) ? templateToLimb[tmpl.parentLimb] : -1;

		jSkel->AddJoint(tmpl.names[0], parentLimb);

		const dfo_anim::Mat3x4 boneWorld = ModelBoneToWorldRigid(entWorld, entScale, modelWorldMatrices[static_cast<size_t>(boneIdx)]);
		const JPH::RVec3 jointPosM(
			boneWorld.m[3] * kMetresPerUnit,
			boneWorld.m[7] * kMetresPerUnit,
			boneWorld.m[11] * kMetresPerUnit);
		limbJointWorldM[li] = jointPosM;

		// Determine capsule end point from child hint bone when available.
		JPH::Vec3 segDir(0.0f, 0.0f, (tmplIdx == 0 || tmplIdx == 1 || tmplIdx == 2) ? 1.0f : -1.0f);
		float segLenUnits = tmpl.defaultLenUnits * avgScale;
		const int childBone = FindBoneAny(skel, tmpl.childHints);
		if (childBone >= 0 && static_cast<size_t>(childBone) < boneCount) {
			const dfo_anim::Mat3x4 childWorld = ModelBoneToWorldRigid(entWorld, entScale, modelWorldMatrices[static_cast<size_t>(childBone)]);
			const JPH::Vec3 delta(
				childWorld.m[3] - boneWorld.m[3],
				childWorld.m[7] - boneWorld.m[7],
				childWorld.m[11] - boneWorld.m[11]);
			const float len = delta.Length();
			if (len > 1.5f * avgScale) {
				segDir = delta / len;
				segLenUnits = std::clamp(len, 3.0f * avgScale, 26.0f * avgScale);
			}
		}
		limbDirWorld[li] = segDir;

		const float radiusM = std::max(tmpl.radiusUnits * avgScale * kMetresPerUnit, 0.035f);
		const float halfHeightM = std::max((segLenUnits * kMetresPerUnit - 2.0f * radiusM) * 0.5f, 0.02f);

		// Place capsule center halfway along the limb segment from its joint pivot.
		const JPH::RVec3 centerM = jointPosM + JPH::RVec3(segDir * (segLenUnits * 0.5f * kMetresPerUnit));
		const JPH::Quat bodyRot = QuatAlignYToDir(segDir);

		JPH::RagdollSettings::Part& part = settings->mParts[li];
		part.SetShape(new JPH::CapsuleShape(halfHeightM, radiusM));
		part.mPosition = centerM;
		part.mRotation = bodyRot;
		part.mMotionType = JPH::EMotionType::Dynamic;
		part.mObjectLayer = ToObjectLayer(Layer::Ragdoll);
		part.mFriction = 0.78f;
		part.mRestitution = 0.04f;
		part.mLinearDamping = 0.35f;
		part.mAngularDamping = 0.85f;
		part.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
		part.mMassPropertiesOverride.mMass = tmpl.massKg;

		// Store body-to-bone rigid offset so we reconstruct exact bone pivots on readback.
		const JPH::RMat44 bodyWorldJolt = JPH::RMat44::sRotationTranslation(bodyRot, centerM);
		const dfo_anim::Mat3x4 bodyWorldDF3 = JoltMetresToMat3x4(bodyWorldJolt);
		boneFromBody[li] = Mul3x4(InvertRigid3x4(bodyWorldDF3), boneWorld);
		initMatrices[li] = JPH::Mat44::sRotationTranslation(bodyRot, JPH::Vec3(centerM));

		if (parentLimb >= 0) {
			JPH::SwingTwistConstraintSettings* c = new JPH::SwingTwistConstraintSettings();
			c->mSpace = JPH::EConstraintSpace::WorldSpace;
			c->mPosition1 = jointPosM;
			c->mPosition2 = jointPosM;
			const JPH::Vec3 twistAxis = segDir.NormalizedOr(JPH::Vec3::sAxisZ());
			// Align hinge plane axis to character left-right when perpendicular to limb
			// (natural knee/elbow bend plane instead of arbitrary world axis).
			JPH::Vec3 planeHint = entLeftWorld;
			if (std::fabs(twistAxis.Dot(planeHint)) > 0.85f) {
				planeHint = (std::fabs(twistAxis.GetX()) < 0.85f) ? JPH::Vec3::sAxisX() : JPH::Vec3::sAxisZ();
			}
			const JPH::Vec3 planeAxis = twistAxis.Cross(planeHint).NormalizedOr(JPH::Vec3::sAxisX());
			c->mTwistAxis1 = twistAxis;
			c->mTwistAxis2 = twistAxis;
			c->mPlaneAxis1 = planeAxis;
			c->mPlaneAxis2 = planeAxis;
			c->mNormalHalfConeAngle = tmpl.normalHalfConeDeg * kDegToRad;
			c->mPlaneHalfConeAngle = tmpl.planeHalfConeDeg * kDegToRad;
			c->mTwistMinAngle = -tmpl.twistDeg * kDegToRad;
			c->mTwistMaxAngle =  tmpl.twistDeg * kDegToRad;
			c->mMaxFrictionTorque = 5.0f;
			part.mToParent = c;
		}
	}

	settings->Stabilize();
	settings->CalculateConstraintPriorities();
	settings->DisableParentChildCollisions(initMatrices.data(), 0.01f);

	// Disable all intra-ragdoll self-collisions (while preserving full collision with
	// world floors/walls/stairs) so closely-spaced sibling capsules (thighs/pelvis/arms)
	// never explode or fold the corpse into a ball on spawn.
	const unsigned int numParts = static_cast<unsigned int>(limbToBone.size());
	JPH::Ref<JPH::GroupFilterTable> selfFilter = new JPH::GroupFilterTable(numParts);
	for (unsigned int a = 0; a < numParts; ++a) {
		for (unsigned int b = a + 1; b < numParts; ++b) {
			selfFilter->DisableCollision(a, b);
		}
	}
	for (size_t li = 0; li < limbToBone.size(); ++li) {
		settings->mParts[li].mCollisionGroup.SetGroupFilter(selfFilter);
		settings->mParts[li].mCollisionGroup.SetSubGroupID(static_cast<JPH::CollisionGroup::SubGroupID>(li));
	}

	const JPH::CollisionGroup::GroupID groupId = m_impl->nextCollisionGroup++;
	if (m_impl->nextCollisionGroup == 0) {
		m_impl->nextCollisionGroup = 1;
	}

	JPH::Ragdoll* rawRagdoll = settings->CreateRagdoll(
		groupId,
		static_cast<uint64_t>(desc.entityNum),
		m_impl->world->InternalImpl()->physicsSystem.get());
	if (!rawRagdoll) {
		return false;
	}
	rawRagdoll->AddToPhysicsSystem(JPH::EActivation::Activate);

	// Apply initial linear velocity across all limbs + targeted death impulse on nearest limb.
	const JPH::Vec3 baseVelM(
		desc.initialVelocity[0] * kMetresPerUnit,
		desc.initialVelocity[1] * kMetresPerUnit,
		desc.initialVelocity[2] * kMetresPerUnit);
	rawRagdoll->SetLinearVelocity(baseVelM);

	const JPH::Vec3 impVelM(
		desc.deathImpulse[0] * kMetresPerUnit,
		desc.deathImpulse[1] * kMetresPerUnit,
		desc.deathImpulse[2] * kMetresPerUnit);
	if (impVelM.LengthSq() > 1e-4f) {
		size_t targetLimb = 1; // Default to chest/Spine2 for dramatic knockback
		if (desc.hasHitPoint) {
			const JPH::RVec3 hitM(
				desc.hitPointWorld[0] * kMetresPerUnit,
				desc.hitPointWorld[1] * kMetresPerUnit,
				desc.hitPointWorld[2] * kMetresPerUnit);
			float bestDistSq = 1e30f;
			for (size_t li = 0; li < limbJointWorldM.size(); ++li) {
				const float d2 = static_cast<float>((limbJointWorldM[li] - hitM).LengthSq());
				if (d2 < bestDistSq) {
					bestDistSq = d2;
					targetLimb = li;
				}
			}
		}
		JPH::BodyInterface& bi = m_impl->world->InternalImpl()->physicsSystem->GetBodyInterface();
		const JPH::BodyID bid = rawRagdoll->GetBodyID(static_cast<int>(targetLimb));
		if (bi.IsAdded(bid)) {
			bi.SetLinearVelocity(bid, baseVelM + impVelM);
		}
	}

	ActiveRagdoll active;
	active.entityNum = desc.entityNum;
	active.spawnOrder = ++m_impl->spawnSeq;
	active.ragdoll.reset(rawRagdoll);
	active.settings = settings;
	active.limbToBone = std::move(limbToBone);
	active.boneFromBody = std::move(boneFromBody);
	active.capturedLocal = std::move(capturedLocal);
	active.bridgeBones = std::move(bridgeBones);
	m_impl->ragdolls.push_back(std::move(active));
	return true;
}

bool RagdollSystem::SpawnRigidCapsuleFallback(const RagdollSpawnDesc& desc,
                                                float heightUnits,
                                                float radiusUnits) {
	if (!IsInitialized() || desc.entityNum < 0) {
		return false;
	}

	DestroyRagdoll(desc.entityNum);
	m_impl->EvictOldestIfAtCap();

	const float radius = std::clamp(radiusUnits, 6.0f, 24.0f);
	const float height = std::max(heightUnits, radius * 2.0f + 4.0f);
	const float radiusM = radius * kMetresPerUnit;
	const float halfHeightM = std::max(((height - 2.0f * radius) * 0.5f) * kMetresPerUnit, 0.02f);

	const dfo_anim::Mat3x4 entWorld = EntityTransform3x4(desc.entityOrigin, desc.entityAxis);
	const JPH::Vec3 entFwd(entWorld.m[0], entWorld.m[4], entWorld.m[8]);
	const JPH::Vec3 entLeft(entWorld.m[1], entWorld.m[5], entWorld.m[9]);
	const JPH::Vec3 entUp = JPH::Vec3(entWorld.m[2], entWorld.m[6], entWorld.m[10]).NormalizedOr(JPH::Vec3::sAxisZ());

	const float centerZOffset = height * 0.5f;
	const float centerUnits[3] = {
		desc.entityOrigin[0] + entUp.GetX() * centerZOffset,
		desc.entityOrigin[1] + entUp.GetY() * centerZOffset,
		desc.entityOrigin[2] + entUp.GetZ() * centerZOffset,
	};
	const JPH::Quat bodyRot = QuatAlignYToDir(entUp);

	JPH::CapsuleShapeSettings shapeSettings(halfHeightM, radiusM);
	shapeSettings.mDensity = 950.0f;
	JPH::ShapeSettings::ShapeResult shapeResult = shapeSettings.Create();
	if (shapeResult.HasError()) {
		return false;
	}

	BodyDesc bdesc;
	bdesc.position[0] = centerUnits[0];
	bdesc.position[1] = centerUnits[1];
	bdesc.position[2] = centerUnits[2];
	bdesc.rotationXYZW[0] = bodyRot.GetX();
	bdesc.rotationXYZW[1] = bodyRot.GetY();
	bdesc.rotationXYZW[2] = bodyRot.GetZ();
	bdesc.rotationXYZW[3] = bodyRot.GetW();
	bdesc.linearVelocity[0] = desc.initialVelocity[0] + desc.deathImpulse[0];
	bdesc.linearVelocity[1] = desc.initialVelocity[1] + desc.deathImpulse[1];
	bdesc.linearVelocity[2] = desc.initialVelocity[2] + desc.deathImpulse[2];

	// Add a gentle tip-over angular velocity so an upright capsule topples naturally onto the floor.
	const JPH::Vec3 imp(desc.deathImpulse[0], desc.deathImpulse[1], 0.0f);
	JPH::Vec3 tumbleAxis;
	if (imp.LengthSq() > 1.0f) {
		tumbleAxis = entUp.Cross(imp.Normalized()).NormalizedOr(entLeft);
	} else {
		tumbleAxis = entLeft.NormalizedOr(JPH::Vec3::sAxisY());
	}
	const float tumbleSpeed = (imp.LengthSq() > 1.0f) ? 3.0f : 2.2f;
	bdesc.angularVelocity[0] = tumbleAxis.GetX() * tumbleSpeed;
	bdesc.angularVelocity[1] = tumbleAxis.GetY() * tumbleSpeed;
	bdesc.angularVelocity[2] = tumbleAxis.GetZ() * tumbleSpeed;
	// Forward axis hint keeps compiler happy; tumbleAxis falls back cleanly via entLeft.
	(void)entFwd;

	bdesc.layer = Layer::Ragdoll;
	bdesc.material.friction = 0.65f;
	bdesc.material.restitution = 0.10f;
	bdesc.material.linearDamping = 0.20f;
	bdesc.material.angularDamping = 0.35f;
	bdesc.allowSleeping = true;

	const BodyId bid = m_impl->world->InternalImpl()->CreateDynamicFromShape(shapeResult.Get().GetPtr(), bdesc);
	if (bid == kInvalidBodyId) {
		return false;
	}

	const dfo_anim::Mat3x4 bodyWorld0 = MatFromPosQuat(centerUnits, bdesc.rotationXYZW);
	ActiveFallbackBody active;
	active.entityNum = desc.entityNum;
	active.spawnOrder = ++m_impl->spawnSeq;
	active.bodyId = bid;
	active.entFromBody = Mul3x4(InvertRigid3x4(bodyWorld0), entWorld);
	m_impl->fallbacks.push_back(active);
	return true;
}

void RagdollSystem::DestroyRagdoll(int entityNum) {
	if (!m_impl) return;
	const int idx = m_impl->FindIndex(entityNum);
	if (idx >= 0) {
		m_impl->DestroyIndex(static_cast<size_t>(idx));
	}
	const int fidx = m_impl->FindFallbackIndex(entityNum);
	if (fidx >= 0) {
		m_impl->DestroyFallbackIndex(static_cast<size_t>(fidx));
	}
}

void RagdollSystem::ClearRagdolls() {
	if (!m_impl) return;
	while (!m_impl->ragdolls.empty()) {
		m_impl->DestroyIndex(m_impl->ragdolls.size() - 1);
	}
	while (!m_impl->fallbacks.empty()) {
		m_impl->DestroyFallbackIndex(m_impl->fallbacks.size() - 1);
	}
}

bool RagdollSystem::HasRagdoll(int entityNum) const {
	return m_impl && (m_impl->FindIndex(entityNum) >= 0 || m_impl->FindFallbackIndex(entityNum) >= 0);
}

bool RagdollSystem::HasFallbackBody(int entityNum) const {
	return m_impl && m_impl->FindFallbackIndex(entityNum) >= 0;
}

uint32_t RagdollSystem::ActiveCount() const {
	return m_impl ? static_cast<uint32_t>(m_impl->ragdolls.size() + m_impl->fallbacks.size()) : 0u;
}

void RagdollSystem::Step(float dtSeconds) {
	if (!IsInitialized() || !m_impl->ownsWorld ||
	    (m_impl->ragdolls.empty() && m_impl->fallbacks.empty()) || dtSeconds <= 0.0f) {
		return;
	}
	m_impl->world->Step(dtSeconds);
}

bool RagdollSystem::ReadModelBoneMatrices(int entityNum,
                                          const float entityOrigin[3],
                                          const float entityAxis[9],
                                          const dfo_anim::Skeleton& skel,
                                          std::vector<dfo_anim::Mat3x4>& outModelWorld,
                                          const float entityScale[3]) const {
	if (!IsInitialized()) return false;
	const int idx = m_impl->FindIndex(entityNum);
	if (idx < 0) return false;

	const ActiveRagdoll& r = m_impl->ragdolls[static_cast<size_t>(idx)];
	const size_t boneCount = skel.BoneCount();
	if (boneCount == 0 || r.capturedLocal.size() != boneCount) {
		return false;
	}

	const dfo_anim::Mat3x4 invEntWorld = InvertRigid3x4(EntityTransform3x4(entityOrigin, entityAxis));
	float entScale[3];
	SafeScaleVec(entityScale, entScale);
	const JPH::BodyInterface& bi = m_impl->world->InternalImpl()->physicsSystem->GetBodyInterface();

	std::vector<uint8_t> driven(boneCount, 0);
	outModelWorld.resize(boneCount);

	// 1. Read simulated Jolt limb bodies back into entity model-space.
	for (size_t li = 0; li < r.limbToBone.size(); ++li) {
		const int boneIdx = r.limbToBone[li];
		if (boneIdx < 0 || static_cast<size_t>(boneIdx) >= boneCount) continue;

		const JPH::BodyID bid = r.ragdoll->GetBodyID(static_cast<int>(li));
		if (!bi.IsAdded(bid)) continue;

		JPH::RVec3 pos;
		JPH::Quat rot;
		bi.GetPositionAndRotation(bid, pos, rot);
		const JPH::RMat44 bodyWorldJolt = JPH::RMat44::sRotationTranslation(rot, pos);
		const dfo_anim::Mat3x4 boneWorld = Mul3x4(JoltMetresToMat3x4(bodyWorldJolt), r.boneFromBody[li]);
		outModelWorld[static_cast<size_t>(boneIdx)] = WorldRigidToModelBone(invEntWorld, entScale, boneWorld);
		driven[static_cast<size_t>(boneIdx)] = 1;
	}

	// 1b. Smoothly interpolate intermediate chain bones (Spine, Spine1, Neck, twist bones)
	// between their driven ancestor and driven descendant so torso/shoulders never pinch.
	for (const BridgeBone& bb : r.bridgeBones) {
		if (bb.boneIdx < 0 || bb.ancBone < 0 || bb.descBone < 0) continue;
		const size_t b = static_cast<size_t>(bb.boneIdx);
		const size_t a = static_cast<size_t>(bb.ancBone);
		const size_t d = static_cast<size_t>(bb.descBone);
		if (b >= boneCount || a >= boneCount || d >= boneCount) continue;
		if (!driven[a] || !driven[d]) continue;

		const dfo_anim::Mat3x4& mA = outModelWorld[a];
		const dfo_anim::Mat3x4& mD = outModelWorld[d];
		const float tx = mA.m[3]  + (mD.m[3]  - mA.m[3])  * bb.frac;
		const float ty = mA.m[7]  + (mD.m[7]  - mA.m[7])  * bb.frac;
		const float tz = mA.m[11] + (mD.m[11] - mA.m[11]) * bb.frac;

		const JPH::Quat qFromA = (Mat3x4ToQuat(mA) * bb.relFromAnc).Normalized();
		JPH::Quat qFromD = (Mat3x4ToQuat(mD) * bb.relFromDesc).Normalized();
		if (qFromA.Dot(qFromD) < 0.0f) {
			qFromD = -qFromD;
		}
		const JPH::Quat qBlend = qFromA.SLERP(qFromD, bb.frac).Normalized();
		outModelWorld[b] = QuatTransToMat3x4(qBlend, tx, ty, tz);
		driven[b] = 1;
	}

	// 2. Propagate all remaining unsimulated bones (hands, fingers, feet, eyes, tails) in topo order.
	for (int boneIdx : skel.topoOrder) {
		if (boneIdx < 0 || static_cast<size_t>(boneIdx) >= boneCount) continue;
		if (driven[static_cast<size_t>(boneIdx)]) continue;

		const int p = skel.nodes[static_cast<size_t>(boneIdx)].parent;
		if (p >= 0 && static_cast<size_t>(p) < boneCount) {
			outModelWorld[static_cast<size_t>(boneIdx)] =
				Mul3x4(outModelWorld[static_cast<size_t>(p)], r.capturedLocal[static_cast<size_t>(boneIdx)]);
		} else {
			outModelWorld[static_cast<size_t>(boneIdx)] = r.capturedLocal[static_cast<size_t>(boneIdx)];
		}
	}

	return true;
}

bool RagdollSystem::ReadFallbackTransform(int entityNum,
                                          float outOrigin[3],
                                          float outAxis[9]) const {
	if (!IsInitialized() || !outOrigin || !outAxis) {
		return false;
	}
	const int idx = m_impl->FindFallbackIndex(entityNum);
	if (idx < 0) {
		return false;
	}
	const ActiveFallbackBody& fb = m_impl->fallbacks[static_cast<size_t>(idx)];
	BodyState st{};
	if (!m_impl->world->GetBodyState(fb.bodyId, st)) {
		return false;
	}
	const dfo_anim::Mat3x4 bodyWorld = MatFromPosQuat(st.position, st.rotationXYZW);
	const dfo_anim::Mat3x4 entWorld = Mul3x4(bodyWorld, fb.entFromBody);

	outOrigin[0] = entWorld.m[3];
	outOrigin[1] = entWorld.m[7];
	outOrigin[2] = entWorld.m[11];
	outAxis[0] = entWorld.m[0]; outAxis[1] = entWorld.m[4]; outAxis[2] = entWorld.m[8];
	outAxis[3] = entWorld.m[1]; outAxis[4] = entWorld.m[5]; outAxis[5] = entWorld.m[9];
	outAxis[6] = entWorld.m[2]; outAxis[7] = entWorld.m[6]; outAxis[8] = entWorld.m[10];
	return true;
}

} // namespace df3::physics
