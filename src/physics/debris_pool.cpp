// PHY-12 / MIG-11: Client-side JoltPhysics 3D debris and breaking-glass shard pool.

#include "physics/debris_pool.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace df3::physics {

namespace {

inline float VecLenSq(const float v[3]) {
	return v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
}

inline float VecLen(const float v[3]) {
	return std::sqrt(VecLenSq(v));
}

inline void VecNormalizeOrDefault(float v[3], float dx, float dy, float dz) {
	const float len = VecLen(v);
	if (len > 1e-6f) {
		v[0] /= len;
		v[1] /= len;
		v[2] /= len;
	} else {
		v[0] = dx;
		v[1] = dy;
		v[2] = dz;
	}
}

inline void Cross3(const float a[3], const float b[3], float out[3]) {
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

inline float Dot3(const float a[3], const float b[3]) {
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// Convert orthonormal 3x3 basis columns (right, forward, up) to unit quaternion (x,y,z,w).
void BasisToQuat(const float rx[3], const float ry[3], const float rz[3], float q[4]) {
	const float m00 = rx[0], m01 = ry[0], m02 = rz[0];
	const float m10 = rx[1], m11 = ry[1], m12 = rz[1];
	const float m20 = rx[2], m21 = ry[2], m22 = rz[2];

	const float trace = m00 + m11 + m22;
	if (trace > 0.0f) {
		const float s = std::sqrt(trace + 1.0f) * 2.0f;
		q[3] = 0.25f * s;
		q[0] = (m21 - m12) / s;
		q[1] = (m02 - m20) / s;
		q[2] = (m10 - m01) / s;
	} else if (m00 > m11 && m00 > m22) {
		const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
		q[3] = (m21 - m12) / s;
		q[0] = 0.25f * s;
		q[1] = (m01 + m10) / s;
		q[2] = (m02 + m20) / s;
	} else if (m11 > m22) {
		const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
		q[3] = (m02 - m20) / s;
		q[0] = (m01 + m10) / s;
		q[1] = 0.25f * s;
		q[2] = (m12 + m21) / s;
	} else {
		const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
		q[3] = (m10 - m01) / s;
		q[0] = (m02 + m20) / s;
		q[1] = (m12 + m21) / s;
		q[2] = 0.25f * s;
	}
	const float len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
	if (len > 1e-6f) {
		q[0] /= len; q[1] /= len; q[2] /= len; q[3] /= len;
	} else {
		q[0] = q[1] = q[2] = 0.0f; q[3] = 1.0f;
	}
}

BodyMaterial MaterialForKind(DebrisKind kind) {
	BodyMaterial m{};
	switch (kind) {
	case DebrisKind::Metal:
		m.friction = 0.45f;
		m.restitution = 0.42f;
		m.linearDamping = 0.04f;
		m.angularDamping = 0.07f;
		m.density = 7600.0f;
		break;
	case DebrisKind::GlassShard:
		m.friction = 0.35f;
		m.restitution = 0.28f;
		m.linearDamping = 0.06f;
		m.angularDamping = 0.05f;
		m.density = 2500.0f;
		break;
	case DebrisKind::Wood:
		m.friction = 0.62f;
		m.restitution = 0.30f;
		m.linearDamping = 0.08f;
		m.angularDamping = 0.12f;
		m.density = 700.0f;
		break;
	case DebrisKind::Concrete:
	case DebrisKind::Rock:
	default:
		m.friction = 0.68f;
		m.restitution = 0.26f;
		m.linearDamping = 0.05f;
		m.angularDamping = 0.10f;
		m.density = 2400.0f;
		break;
	}
	return m;
}

void BilerpPane(const float verts[4][3], float u, float v, float out[3]) {
	const float w00 = (1.0f - u) * (1.0f - v);
	const float w10 = u * (1.0f - v);
	const float w11 = u * v;
	const float w01 = (1.0f - u) * v;
	for (int k = 0; k < 3; ++k) {
		out[k] = w00 * verts[0][k] + w10 * verts[1][k] + w11 * verts[2][k] + w01 * verts[3][k];
	}
}

} // namespace

DebrisPool::~DebrisPool() {
	Shutdown();
}

bool DebrisPool::Init(uint32_t maxPieces, uint32_t maxParticles) {
	Shutdown();
	m_maxPieces = std::clamp<uint32_t>(maxPieces, 16u, 1024u);
	m_maxParticles = std::clamp<uint32_t>(maxParticles, 64u, 4096u);
	m_rngState = 0xDF30BEEFu;

	WorldConfig cfg;
	cfg.maxBodies = m_maxPieces + 128u;
	cfg.maxBodyPairs = (m_maxPieces + 128u) * 2u;
	cfg.maxContactConstraints = m_maxPieces + 256u;
	cfg.tempAllocatorBytes = 4u * 1024u * 1024u;
	cfg.workerThreads = 0; // Single-threaded deterministic cosmetic sim
	cfg.gravityZ = kDefaultGravityUnits;

	auto world = std::make_unique<PhysicsWorld>();
	if (!world->Init(cfg)) {
		return false;
	}
	m_ownedWorld = std::move(world);
	m_world = m_ownedWorld.get();
	m_ownsWorld = true;
	m_gravityScale = 1.0f;
	m_pieces.assign(m_maxPieces, DebrisPiece{});
	m_particles.clear();
	m_particles.reserve(m_maxParticles);
	return true;
}

bool DebrisPool::InitShared(PhysicsWorld& world, uint32_t maxPieces, uint32_t maxParticles) {
	Shutdown();
	if (!world.IsInitialized()) {
		return false;
	}
	m_maxPieces = std::clamp<uint32_t>(maxPieces, 16u, 1024u);
	m_maxParticles = std::clamp<uint32_t>(maxParticles, 64u, 4096u);
	m_rngState = 0xDF30BEEFu;
	m_world = &world;
	m_ownsWorld = false;
	m_gravityScale = 1.0f;
	m_pieces.assign(m_maxPieces, DebrisPiece{});
	m_particles.clear();
	m_particles.reserve(m_maxParticles);
	return true;
}

void DebrisPool::Shutdown() {
	if (IsInitialized()) {
		for (uint32_t i = 0; i < m_pieces.size(); ++i) {
			DestroySlot(i);
		}
	}
	m_pieces.clear();
	m_particles.clear();
	if (m_ownsWorld && m_ownedWorld) {
		m_ownedWorld->Shutdown();
	}
	m_ownedWorld.reset();
	m_world = nullptr;
	m_ownsWorld = false;
}

void DebrisPool::ClearDynamic() {
	if (!IsInitialized()) {
		return;
	}
	for (uint32_t i = 0; i < m_pieces.size(); ++i) {
		DestroySlot(i);
		m_pieces[i] = DebrisPiece{};
	}
	m_particles.clear();
}

void DebrisPool::SetGravityScale(float scale) {
	const float clamped = std::clamp(scale, 0.0f, 4.0f);
	const bool enteringZeroG = (m_gravityScale > 0.01f && clamped <= 0.01f);
	m_gravityScale = clamped;
	if (m_ownsWorld && IsInitialized()) {
		m_world->SetGravity(0.0f, 0.0f, kDefaultGravityUnits * m_gravityScale);
		if (enteringZeroG) {
			m_world->WakeDynamicBodies(14.0f, 0.45f);
		}
	}
}

bool DebrisPool::LoadLevelCollision(const std::vector<dfw::Model>& models,
                                    const dfw::CollisionData& collision,
                                    ColMeshLoadStats* outStats) {
	if (!IsInitialized()) {
		return false;
	}
	return LoadWorldCollision(*m_world, models, collision, outStats, 0.65f, 0.25f);
}

bool DebrisPool::LoadLevelColMeshes(const std::vector<dfw::ColMesh>& meshes,
                                    ColMeshLoadStats* outStats) {
	if (!IsInitialized()) {
		return false;
	}
	return LoadColMeshes(*m_world, meshes, outStats, 0.65f, 0.25f);
}

uint32_t DebrisPool::NextRand() {
	uint32_t x = m_rngState;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	m_rngState = x ? x : 0x9E3779B9u;
	return m_rngState;
}

float DebrisPool::Rand01() {
	return static_cast<float>(NextRand() & 0x00FFFFFFu) * (1.0f / 16777216.0f);
}

float DebrisPool::RandRange(float lo, float hi) {
	return lo + (hi - lo) * Rand01();
}

uint32_t DebrisPool::AllocateSlot() {
	uint32_t oldestIdx = 0;
	float oldestScore = -1.0f;
	for (uint32_t i = 0; i < m_pieces.size(); ++i) {
		if (!m_pieces[i].active) {
			return i;
		}
		const float frac = (m_pieces[i].lifetimeSec > 1e-4f)
			? (m_pieces[i].ageSec / m_pieces[i].lifetimeSec)
			: 1.0f;
		if (frac > oldestScore) {
			oldestScore = frac;
			oldestIdx = i;
		}
	}
	DestroySlot(oldestIdx);
	return oldestIdx;
}

void DebrisPool::DestroySlot(uint32_t idx) {
	DebrisPiece& p = m_pieces[idx];
	if (p.body != kInvalidBodyId) {
		if (IsInitialized()) {
			m_world->DestroyBody(p.body);
		}
		p.body = kInvalidBodyId;
	}
	p.active = false;
	p.bodySpawned = false;
}

void DebrisPool::ActivatePieceBody(DebrisPiece& p) {
	if (p.bodySpawned) {
		return;
	}
	BodyDesc desc;
	std::memcpy(desc.position, p.position, sizeof(desc.position));
	std::memcpy(desc.rotationXYZW, p.rotationXYZW, sizeof(desc.rotationXYZW));
	std::memcpy(desc.linearVelocity, p.pendingLinearVel, sizeof(desc.linearVelocity));
	std::memcpy(desc.angularVelocity, p.pendingAngularVel, sizeof(desc.angularVelocity));
	desc.layer = Layer::Debris;
	desc.material = MaterialForKind(p.kind);
	const float effGrav = std::min(p.gravityScale, m_gravityScale);
	if (effGrav <= 0.01f) {
		desc.allowSleeping = false;
		desc.material.linearDamping = 0.01f;
		desc.material.angularDamping = 0.01f;
	} else {
		desc.allowSleeping = true;
	}

	const float sx = std::max(p.scale[0], 0.8f);
	const float sy = std::max(p.scale[1], 0.8f);
	const float sz = std::max(p.scale[2], 0.4f);

	if (p.shape == DebrisShape::ShardTri) {
		// 3D triangular glass prism convex hull matching builtin/debris/shard_tri.
		const float pts[6 * 3] = {
			-sx, -sy * 0.7f, -sz,
			 sx, -sy * 0.6f, -sz,
			 0.0f, sy,       -sz,
			-sx, -sy * 0.7f,  sz,
			 sx, -sy * 0.6f,  sz,
			 0.0f, sy,        sz,
		};
		p.body = m_world->CreateDynamicConvexHull(pts, 6, desc);
	} else if (p.shape == DebrisShape::RockChunk) {
		// Faceted 3D rock octo-hull matching builtin/debris/rock.
		const float pts[8 * 3] = {
			 sx,  0.0f,  0.2f * sz,
			-sx,  0.1f * sy, -0.1f * sz,
			 0.1f * sx,  sy,  0.1f * sz,
			-0.2f * sx, -sy, -0.2f * sz,
			 0.2f * sx,  0.2f * sy,  sz,
			-0.2f * sx, -0.1f * sy, -sz,
			 0.6f * sx, -0.6f * sy,  0.5f * sz,
			-0.6f * sx,  0.5f * sy, -0.5f * sz,
		};
		p.body = m_world->CreateDynamicConvexHull(pts, 8, desc);
	} else {
		const float half[3] = {sx, sy, sz};
		p.body = m_world->CreateDynamicBox(half, desc);
	}

	std::memcpy(p.linearVelocity, p.pendingLinearVel, sizeof(p.linearVelocity));
	std::memcpy(p.prevVelocity, p.pendingLinearVel, sizeof(p.prevVelocity));
	p.bodySpawned = (p.body != kInvalidBodyId);
}

bool DebrisPool::SpawnPiece(const DebrisSpawnDesc& desc) {
	if (!IsInitialized() || m_pieces.empty()) {
		return false;
	}
	const uint32_t slot = AllocateSlot();
	DebrisPiece& p = m_pieces[slot];
	p = DebrisPiece{};
	std::memcpy(p.position, desc.position, sizeof(p.position));
	std::memcpy(p.rotationXYZW, desc.rotationXYZW, sizeof(p.rotationXYZW));
	std::memcpy(p.pendingLinearVel, desc.linearVelocity, sizeof(p.pendingLinearVel));
	std::memcpy(p.pendingAngularVel, desc.angularVelocity, sizeof(p.pendingAngularVel));
	p.scale[0] = std::max(desc.scale[0], 0.5f);
	p.scale[1] = std::max(desc.scale[1], 0.5f);
	p.scale[2] = std::max(desc.scale[2], 0.35f);
	std::memcpy(p.tintRGBA, desc.tintRGBA, sizeof(p.tintRGBA));
	p.kind = desc.kind;
	p.shape = desc.shape;
	p.lifetimeSec = std::max(desc.lifetimeSec, 0.25f);
	p.delaySec = std::max(desc.delaySec, 0.0f);
	p.heat = std::clamp(desc.heat, 0.0f, 1.0f);
	p.gravityScale = std::clamp(desc.gravityScale, 0.0f, 4.0f);
	p.alpha = desc.tintRGBA[3];
	p.scaleFade = 1.0f;
	p.customModel = desc.customModel;
	p.materialTag = desc.materialTag;
	p.active = true;

	if (p.delaySec <= 0.0f) {
		ActivatePieceBody(p);
		if (!p.bodySpawned) {
			p.active = false;
			return false;
		}
	}
	return true;
}

void DebrisPool::PushParticle(const DebrisParticle& pt) {
	if (m_particles.size() >= m_maxParticles) {
		// Overwrite a pseudo-random older slot to keep bursts fresh without reallocating.
		const uint32_t idx = NextRand() % m_maxParticles;
		m_particles[idx] = pt;
	} else {
		m_particles.push_back(pt);
	}
}

void DebrisPool::SpawnBreakableChunks(const float origin[3],
                                      const float normal[3],
                                      const float mins[3],
                                      const float maxs[3],
                                      float speed,
                                      int count,
                                      DebrisKind kind,
                                      float baseScale,
                                      int32_t customModel,
                                      int32_t materialTag,
                                      const float tintRGBA[4]) {
	if (!IsInitialized() || count <= 0) {
		return;
	}
	const int clampedCount = std::min(count, 48);
	const float s = (baseScale > 0.05f) ? baseScale : 1.0f;

	float nrm[3] = {0.0f, 0.0f, 1.0f};
	if (normal) {
		nrm[0] = normal[0]; nrm[1] = normal[1]; nrm[2] = normal[2];
		VecNormalizeOrDefault(nrm, 0.0f, 0.0f, 1.0f);
	}

	const float defaultTint[4] = {1.0f, 1.0f, 1.0f, 1.0f};
	const float* tint = tintRGBA ? tintRGBA : defaultTint;

	for (int i = 0; i < clampedCount; ++i) {
		DebrisSpawnDesc d;
		for (int k = 0; k < 3; ++k) {
			const float r = RandRange(0.12f, 0.88f);
			d.position[k] = mins[k] * r + maxs[k] * (1.0f - r);
		}

		// Random unit quaternion for initial tumble.
		float q[4] = {RandRange(-1.0f, 1.0f), RandRange(-1.0f, 1.0f),
		              RandRange(-1.0f, 1.0f), RandRange(-1.0f, 1.0f)};
		const float qlen = std::sqrt(q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3]);
		if (qlen > 1e-5f) {
			for (int k = 0; k < 4; ++k) d.rotationXYZW[k] = q[k] / qlen;
		}

		float dir[3] = {
			d.position[0] - origin[0] + nrm[0] * 12.0f + RandRange(-6.0f, 6.0f),
			d.position[1] - origin[1] + nrm[1] * 12.0f + RandRange(-6.0f, 6.0f),
			d.position[2] - origin[2] + nrm[2] * 12.0f + RandRange(2.0f, 18.0f),
		};
		VecNormalizeOrDefault(dir, 0.0f, 0.0f, 1.0f);

		const float spd = std::max(speed, 80.0f) * RandRange(0.55f, 1.35f);
		d.linearVelocity[0] = dir[0] * spd;
		d.linearVelocity[1] = dir[1] * spd;
		d.linearVelocity[2] = dir[2] * spd + RandRange(30.0f, 110.0f);

		// True 3-axis angular velocity (rad/s).
		d.angularVelocity[0] = RandRange(-14.0f, 14.0f);
		d.angularVelocity[1] = RandRange(-14.0f, 14.0f);
		d.angularVelocity[2] = RandRange(-14.0f, 14.0f);

		d.kind = kind;
		d.customModel = customModel;
		d.materialTag = materialTag;
		std::memcpy(d.tintRGBA, tint, sizeof(d.tintRGBA));

		const float sizeJitter = RandRange(0.65f, 1.35f) * s;
		if (kind == DebrisKind::Metal) {
			d.shape = (i & 1) ? DebrisShape::MetalPlate : DebrisShape::ShardWedge;
			d.scale[0] = 4.5f * sizeJitter;
			d.scale[1] = 3.2f * sizeJitter;
			d.scale[2] = 1.1f * sizeJitter;
		} else if (kind == DebrisKind::Wood) {
			d.shape = DebrisShape::WoodSplinter;
			d.scale[0] = 6.5f * sizeJitter;
			d.scale[1] = 1.8f * sizeJitter;
			d.scale[2] = 0.9f * sizeJitter;
		} else if (kind == DebrisKind::GlassShard) {
			d.shape = (i & 1) ? DebrisShape::ShardTri : DebrisShape::ShardQuad;
			d.scale[0] = 4.2f * sizeJitter;
			d.scale[1] = 3.6f * sizeJitter;
			d.scale[2] = 0.65f * sizeJitter;
		} else {
			d.shape = DebrisShape::RockChunk;
			d.scale[0] = 3.6f * sizeJitter;
			d.scale[1] = 3.0f * sizeJitter;
			d.scale[2] = 2.6f * sizeJitter;
		}

		d.lifetimeSec = RandRange(2.4f, 4.2f);
		SpawnPiece(d);
	}

	// Emit a crisp cloud of material dust/sparks at the break center.
	const int dustCount = std::min(clampedCount * 2, 24);
	for (int i = 0; i < dustCount; ++i) {
		DebrisParticle pt;
		pt.position[0] = origin[0] + RandRange(-10.0f, 10.0f);
		pt.position[1] = origin[1] + RandRange(-10.0f, 10.0f);
		pt.position[2] = origin[2] + RandRange(-10.0f, 10.0f);
		std::memcpy(pt.prevPosition, pt.position, sizeof(pt.prevPosition));

		if (kind == DebrisKind::Metal) {
			pt.kind = (i % 3 == 0) ? ParticleKind::Dust : ParticleKind::Spark;
		} else if (kind == DebrisKind::GlassShard) {
			pt.kind = (i % 2 == 0) ? ParticleKind::Glint : ParticleKind::Dust;
		} else {
			pt.kind = ParticleKind::Dust;
		}

		if (pt.kind == ParticleKind::Spark) {
			pt.velocity[0] = nrm[0] * RandRange(80.0f, 220.0f) + RandRange(-140.0f, 140.0f);
			pt.velocity[1] = nrm[1] * RandRange(80.0f, 220.0f) + RandRange(-140.0f, 140.0f);
			pt.velocity[2] = nrm[2] * RandRange(80.0f, 220.0f) + RandRange(20.0f, 160.0f);
			pt.color[0] = 1.0f; pt.color[1] = RandRange(0.68f, 0.90f); pt.color[2] = 0.25f; pt.color[3] = 0.95f;
			pt.radius = RandRange(1.2f, 2.2f);
			pt.endRadius = 0.3f;
			pt.lifetimeSec = RandRange(0.25f, 0.55f);
			pt.gravityScale = 0.9f;
			pt.drag = 1.2f;
		} else if (pt.kind == ParticleKind::Glint) {
			pt.velocity[0] = RandRange(-120.0f, 120.0f);
			pt.velocity[1] = RandRange(-120.0f, 120.0f);
			pt.velocity[2] = RandRange(-40.0f, 120.0f);
			pt.color[0] = 0.85f; pt.color[1] = 0.95f; pt.color[2] = 1.0f; pt.color[3] = 0.95f;
			pt.radius = RandRange(2.0f, 4.5f);
			pt.endRadius = 0.5f;
			pt.lifetimeSec = RandRange(0.35f, 0.85f);
			pt.gravityScale = 0.65f;
			pt.drag = 0.8f;
		} else {
			pt.velocity[0] = nrm[0] * RandRange(20.0f, 70.0f) + RandRange(-45.0f, 45.0f);
			pt.velocity[1] = nrm[1] * RandRange(20.0f, 70.0f) + RandRange(-45.0f, 45.0f);
			pt.velocity[2] = nrm[2] * RandRange(20.0f, 70.0f) + RandRange(10.0f, 55.0f);
			pt.color[0] = tint[0] * 0.75f;
			pt.color[1] = tint[1] * 0.75f;
			pt.color[2] = tint[2] * 0.75f;
			pt.color[3] = 0.42f;
			pt.radius = RandRange(6.0f, 14.0f) * s;
			pt.endRadius = pt.radius * 2.2f;
			pt.lifetimeSec = RandRange(0.55f, 1.15f);
			pt.gravityScale = -0.04f;
			pt.drag = 2.6f;
			pt.rotationRad = RandRange(0.0f, 6.283185f);
			pt.spinRadPerSec = RandRange(-1.8f, 1.8f);
		}
		PushParticle(pt);
	}
}

void DebrisPool::SpawnBreakableChunks(const float origin[3],
                                      const float dir[3],
                                      DebrisKind kind,
                                      int count,
                                      float speed,
                                      float baseScale) {
	if (!IsInitialized() || !origin || count <= 0) {
		return;
	}
	const float extent = 14.0f * std::max(baseScale, 0.5f);
	const float mins[3] = { origin[0] - extent, origin[1] - extent, origin[2] - extent };
	const float maxs[3] = { origin[0] + extent, origin[1] + extent, origin[2] + extent };
	const float defaultDir[3] = { 0.0f, 0.0f, 1.0f };
	const float metalTint[4] = { 0.36f, 0.42f, 0.48f, 1.0f };
	SpawnBreakableChunks(origin, dir ? dir : defaultDir, mins, maxs, speed, count, kind,
	                     baseScale, 0, 0, (kind == DebrisKind::Metal) ? metalTint : nullptr);
}

bool DebrisPool::SpawnHullSectionPiece(const float origin[3],
                                       const float velocity[3],
                                       float scale,
                                       int32_t customModel,
                                       float lifetimeSec) {
	if (!IsInitialized() || !origin) {
		return false;
	}
	const float s = std::clamp(scale, 0.25f, 8.0f);
	DebrisSpawnDesc d;
	std::memcpy(d.position, origin, sizeof(d.position));
	if (velocity) {
		std::memcpy(d.linearVelocity, velocity, sizeof(d.linearVelocity));
	} else {
		d.linearVelocity[0] = RandRange(-80.0f, 80.0f);
		d.linearVelocity[1] = RandRange(-80.0f, 80.0f);
		d.linearVelocity[2] = RandRange(30.0f, 110.0f);
	}
	d.angularVelocity[0] = RandRange(-4.5f, 4.5f);
	d.angularVelocity[1] = RandRange(-4.5f, 4.5f);
	d.angularVelocity[2] = RandRange(-4.5f, 4.5f);
	d.scale[0] = 18.0f * s;
	d.scale[1] = 14.0f * s;
	d.scale[2] = 4.0f * s;
	d.tintRGBA[0] = 0.45f;
	d.tintRGBA[1] = 0.48f;
	d.tintRGBA[2] = 0.52f;
	d.tintRGBA[3] = 1.0f;
	d.kind = DebrisKind::Metal;
	d.shape = DebrisShape::MetalPlate;
	d.heat = 0.65f;
	d.gravityScale = m_gravityScale;
	d.customModel = customModel;
	d.lifetimeSec = std::max(lifetimeSec, 1.0f);
	return SpawnPiece(d);
}

void DebrisPool::SpawnExplosionBurst(const float origin[3],
                                     const float normal[3],
                                     float radius,
                                     float intensity,
                                     DebrisKind primaryKind,
                                     bool hotEmbers,
                                     int pieceCount,
                                     int32_t materialTag) {
	if (!IsInitialized()) {
		return;
	}
	float nrm[3] = {0.0f, 0.0f, 1.0f};
	if (normal) {
		nrm[0] = normal[0]; nrm[1] = normal[1]; nrm[2] = normal[2];
		VecNormalizeOrDefault(nrm, 0.0f, 0.0f, 1.0f);
	}

	const float rad = std::clamp(radius, 8.0f, 200.0f);
	const float power = std::clamp(intensity, 0.35f, 2.5f);
	const int chunks = std::clamp(pieceCount, 4, 36);

	for (int i = 0; i < chunks; ++i) {
		// Hemisphere / cone biased along impact normal so debris flies out of walls & floors.
		float dir[3] = {
			RandRange(-1.0f, 1.0f) + nrm[0] * 0.95f,
			RandRange(-1.0f, 1.0f) + nrm[1] * 0.95f,
			RandRange(-0.2f, 1.0f) + nrm[2] * 0.95f,
		};
		VecNormalizeOrDefault(dir, nrm[0], nrm[1], nrm[2]);

		DebrisSpawnDesc d;
		d.position[0] = origin[0] + nrm[0] * 6.0f + dir[0] * RandRange(2.0f, rad * 0.25f);
		d.position[1] = origin[1] + nrm[1] * 6.0f + dir[1] * RandRange(2.0f, rad * 0.25f);
		d.position[2] = origin[2] + nrm[2] * 6.0f + dir[2] * RandRange(2.0f, rad * 0.25f);

		float q[4] = {RandRange(-1.0f, 1.0f), RandRange(-1.0f, 1.0f),
		              RandRange(-1.0f, 1.0f), RandRange(-1.0f, 1.0f)};
		const float qlen = std::sqrt(q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3]);
		if (qlen > 1e-5f) {
			for (int k = 0; k < 4; ++k) d.rotationXYZW[k] = q[k] / qlen;
		}

		const float speed = RandRange(190.0f, 460.0f) * power;
		d.linearVelocity[0] = dir[0] * speed;
		d.linearVelocity[1] = dir[1] * speed;
		d.linearVelocity[2] = dir[2] * speed + RandRange(60.0f, 170.0f) * power;

		d.angularVelocity[0] = RandRange(-18.0f, 18.0f);
		d.angularVelocity[1] = RandRange(-18.0f, 18.0f);
		d.angularVelocity[2] = RandRange(-18.0f, 18.0f);

		const bool isMetalShrapnel = (primaryKind == DebrisKind::Metal) || (i % 3 == 0);
		d.kind = isMetalShrapnel ? DebrisKind::Metal : primaryKind;
		d.shape = isMetalShrapnel
			? ((i & 1) ? DebrisShape::MetalPlate : DebrisShape::ShardWedge)
			: DebrisShape::RockChunk;

		const float sz = RandRange(0.75f, 1.65f) * std::sqrt(power);
		if (isMetalShrapnel) {
			d.scale[0] = 3.8f * sz;
			d.scale[1] = 2.4f * sz;
			d.scale[2] = 0.85f * sz;
			d.tintRGBA[0] = 0.34f; d.tintRGBA[1] = 0.36f; d.tintRGBA[2] = 0.40f; d.tintRGBA[3] = 1.0f;
		} else {
			d.scale[0] = 3.2f * sz;
			d.scale[1] = 2.6f * sz;
			d.scale[2] = 2.1f * sz;
			d.tintRGBA[0] = 0.42f; d.tintRGBA[1] = 0.39f; d.tintRGBA[2] = 0.36f; d.tintRGBA[3] = 1.0f;
		}

		// Roughly half of explosion debris starts glowing hot and cools with smoke/spark trails.
		d.heat = (hotEmbers && (i % 2 == 0)) ? RandRange(0.75f, 1.0f) : 0.0f;
		d.lifetimeSec = RandRange(2.6f, 4.8f);
		d.materialTag = materialTag;
		SpawnPiece(d);
	}

	// Fast streak sparks bursting from the explosion core.
	const int sparkCount = hotEmbers ? std::clamp(chunks * 2, 16, 48) : 10;
	for (int i = 0; i < sparkCount; ++i) {
		float dir[3] = {
			RandRange(-1.0f, 1.0f) + nrm[0] * 0.8f,
			RandRange(-1.0f, 1.0f) + nrm[1] * 0.8f,
			RandRange(-0.25f, 1.0f) + nrm[2] * 0.8f,
		};
		VecNormalizeOrDefault(dir, nrm[0], nrm[1], nrm[2]);

		DebrisParticle sp;
		sp.kind = ParticleKind::Spark;
		sp.position[0] = origin[0] + nrm[0] * 5.0f;
		sp.position[1] = origin[1] + nrm[1] * 5.0f;
		sp.position[2] = origin[2] + nrm[2] * 5.0f;
		std::memcpy(sp.prevPosition, sp.position, sizeof(sp.prevPosition));

		const float spd = RandRange(260.0f, 680.0f) * power;
		sp.velocity[0] = dir[0] * spd;
		sp.velocity[1] = dir[1] * spd;
		sp.velocity[2] = dir[2] * spd + RandRange(40.0f, 160.0f);

		sp.color[0] = 1.0f;
		sp.color[1] = RandRange(0.55f, 0.92f);
		sp.color[2] = RandRange(0.12f, 0.35f);
		sp.color[3] = 1.0f;
		sp.radius = RandRange(1.4f, 2.8f);
		sp.endRadius = 0.25f;
		sp.lifetimeSec = RandRange(0.28f, 0.78f);
		sp.gravityScale = 0.95f;
		sp.drag = 1.1f;
		PushParticle(sp);
	}

	// Billowing dark explosion smoke puffs.
	const int smokeCount = std::clamp(chunks / 2 + 4, 6, 16);
	for (int i = 0; i < smokeCount; ++i) {
		DebrisParticle sm;
		sm.kind = ParticleKind::Smoke;
		sm.position[0] = origin[0] + nrm[0] * 8.0f + RandRange(-rad * 0.22f, rad * 0.22f);
		sm.position[1] = origin[1] + nrm[1] * 8.0f + RandRange(-rad * 0.22f, rad * 0.22f);
		sm.position[2] = origin[2] + nrm[2] * 8.0f + RandRange(-rad * 0.15f, rad * 0.22f);
		std::memcpy(sm.prevPosition, sm.position, sizeof(sm.prevPosition));

		sm.velocity[0] = nrm[0] * RandRange(30.0f, 110.0f) + RandRange(-65.0f, 65.0f);
		sm.velocity[1] = nrm[1] * RandRange(30.0f, 110.0f) + RandRange(-65.0f, 65.0f);
		sm.velocity[2] = nrm[2] * RandRange(30.0f, 110.0f) + RandRange(25.0f, 95.0f);

		const float shade = RandRange(0.16f, 0.32f);
		sm.color[0] = shade; sm.color[1] = shade * 0.96f; sm.color[2] = shade * 0.92f;
		sm.color[3] = 0.58f;
		sm.radius = RandRange(10.0f, 20.0f) * power;
		sm.endRadius = sm.radius * RandRange(2.4f, 3.6f);
		sm.lifetimeSec = RandRange(0.9f, 1.9f);
		sm.gravityScale = -0.06f; // Buoyant rise
		sm.drag = 2.2f;
		sm.rotationRad = RandRange(0.0f, 6.283185f);
		sm.spinRadPerSec = RandRange(-1.4f, 1.4f);
		PushParticle(sm);
	}
}

void DebrisPool::SpawnGlassShatter(const float verts[4][3],
                                   const float normal[3],
                                   const float dmgPt[3],
                                   const float dmgDir[3],
                                   float dmgRadius) {
	if (!IsInitialized()) {
		return;
	}

	// Measure glass pane axes and physical dimensions.
	float edgeU[3] = {
		verts[1][0] - verts[0][0],
		verts[1][1] - verts[0][1],
		verts[1][2] - verts[0][2],
	};
	float edgeV[3] = {
		verts[3][0] - verts[0][0],
		verts[3][1] - verts[0][1],
		verts[3][2] - verts[0][2],
	};
	const float width = std::max(VecLen(edgeU), 4.0f);
	const float height = std::max(VecLen(edgeV), 4.0f);

	float axisU[3] = {edgeU[0], edgeU[1], edgeU[2]};
	float axisV[3] = {edgeV[0], edgeV[1], edgeV[2]};
	VecNormalizeOrDefault(axisU, 1.0f, 0.0f, 0.0f);
	VecNormalizeOrDefault(axisV, 0.0f, 0.0f, 1.0f);

	float axisN[3] = {normal[0], normal[1], normal[2]};
	if (VecLenSq(axisN) < 1e-4f) {
		Cross3(axisU, axisV, axisN);
	}
	VecNormalizeOrDefault(axisN, 0.0f, 1.0f, 0.0f);
	// Re-orthogonalize V so (axisU, axisV, axisN) is right-handed orthonormal.
	Cross3(axisN, axisU, axisV);
	VecNormalizeOrDefault(axisV, 0.0f, 0.0f, 1.0f);

	float paneQuat[4] = {0.0f, 0.0f, 0.0f, 1.0f};
	BasisToQuat(axisU, axisV, axisN, paneQuat);

	// Adaptive irregular grid: each cell splits into 2 sharp triangular 3D glass prisms.
	const int cols = std::clamp(static_cast<int>(width / 24.0f) + 2, 3, 7);
	const int rows = std::clamp(static_cast<int>(height / 24.0f) + 2, 3, 7);

	// Pre-jitter internal grid vertices so cracks look organic rather than checkerboards.
	std::vector<float> gridU(static_cast<size_t>((rows + 1) * (cols + 1)));
	std::vector<float> gridV(static_cast<size_t>((rows + 1) * (cols + 1)));
	const float invCols = 1.0f / static_cast<float>(cols);
	const float invRows = 1.0f / static_cast<float>(rows);
	for (int r = 0; r <= rows; ++r) {
		for (int c = 0; c <= cols; ++c) {
			float u = static_cast<float>(c) * invCols;
			float v = static_cast<float>(r) * invRows;
			if (c > 0 && c < cols) {
				u += RandRange(-0.28f, 0.28f) * invCols;
			}
			if (r > 0 && r < rows) {
				v += RandRange(-0.28f, 0.28f) * invRows;
			}
			gridU[static_cast<size_t>(r * (cols + 1) + c)] = std::clamp(u, 0.0f, 1.0f);
			gridV[static_cast<size_t>(r * (cols + 1) + c)] = std::clamp(v, 0.0f, 1.0f);
		}
	}

	float blastDir[3] = {dmgDir[0], dmgDir[1], dmgDir[2]};
	const float dmgSpeed = VecLen(blastDir);
	if (dmgSpeed > 1e-3f) {
		blastDir[0] /= dmgSpeed; blastDir[1] /= dmgSpeed; blastDir[2] /= dmgSpeed;
	} else {
		blastDir[0] = axisN[0]; blastDir[1] = axisN[1]; blastDir[2] = axisN[2];
	}
	const float pushSpeed = std::clamp(dmgSpeed * 0.42f, 90.0f, 340.0f);
	const float effRadius = std::max(dmgRadius, 28.0f);

	for (int r = 0; r < rows; ++r) {
		for (int c = 0; c < cols; ++c) {
			const size_t i00 = static_cast<size_t>(r * (cols + 1) + c);
			const size_t i10 = static_cast<size_t>(r * (cols + 1) + (c + 1));
			const size_t i11 = static_cast<size_t>((r + 1) * (cols + 1) + (c + 1));
			const size_t i01 = static_cast<size_t>((r + 1) * (cols + 1) + c);

			float corners[4][3];
			BilerpPane(verts, gridU[i00], gridV[i00], corners[0]);
			BilerpPane(verts, gridU[i10], gridV[i10], corners[1]);
			BilerpPane(verts, gridU[i11], gridV[i11], corners[2]);
			BilerpPane(verts, gridU[i01], gridV[i01], corners[3]);

			// Split quad along a random diagonal into 2 sharp 3D triangular glass shards.
			const bool diagFlip = (NextRand() & 1u) != 0u;
			const int triIdx[2][3] = {
				{0, 1, diagFlip ? 2 : 3},
				{diagFlip ? 0 : 1, 2, 3},
			};

			for (int t = 0; t < 2; ++t) {
				const float* a = corners[triIdx[t][0]];
				const float* b = corners[triIdx[t][1]];
				const float* p2 = corners[triIdx[t][2]];

				float center[3] = {
					(a[0] + b[0] + p2[0]) / 3.0f,
					(a[1] + b[1] + p2[1]) / 3.0f,
					(a[2] + b[2] + p2[2]) / 3.0f,
				};

				// Measure triangle half-extents in pane plane.
				float maxDu = 1.5f, maxDv = 1.5f;
				const float* triPts[3] = {a, b, p2};
				for (int m = 0; m < 3; ++m) {
					const float rel[3] = {triPts[m][0] - center[0], triPts[m][1] - center[1], triPts[m][2] - center[2]};
					maxDu = std::max(maxDu, std::fabs(Dot3(rel, axisU)));
					maxDv = std::max(maxDv, std::fabs(Dot3(rel, axisV)));
				}

				const float fromDmg[3] = {center[0] - dmgPt[0], center[1] - dmgPt[1], center[2] - dmgPt[2]};
				const float dist = VecLen(fromDmg);
				const float nearFactor = std::clamp(1.25f - dist / (effRadius * 2.4f), 0.15f, 1.0f);

				float radial[3] = {fromDmg[0], fromDmg[1], fromDmg[2]};
				VecNormalizeOrDefault(radial, axisU[0], axisU[1], axisU[2]);

				DebrisSpawnDesc d;
				std::memcpy(d.position, center, sizeof(d.position));
				std::memcpy(d.rotationXYZW, paneQuat, sizeof(d.rotationXYZW));

				// Shards near impact burst outward immediately; outer shards crack loose a beat later.
				const float spd = pushSpeed * nearFactor * RandRange(0.65f, 1.35f);
				const float radialKick = spd * 0.32f;
				d.linearVelocity[0] = blastDir[0] * spd + radial[0] * radialKick + RandRange(-22.0f, 22.0f);
				d.linearVelocity[1] = blastDir[1] * spd + radial[1] * radialKick + RandRange(-22.0f, 22.0f);
				d.linearVelocity[2] = blastDir[2] * spd + radial[2] * radialKick + RandRange(-10.0f, 45.0f);

				d.angularVelocity[0] = RandRange(-13.0f, 13.0f) * (0.4f + nearFactor);
				d.angularVelocity[1] = RandRange(-13.0f, 13.0f) * (0.4f + nearFactor);
				d.angularVelocity[2] = RandRange(-13.0f, 13.0f) * (0.4f + nearFactor);

				// Real 3D shard prism thickness (~0.65..1.15 half-extent => 1.3..2.3 u thick).
				d.scale[0] = std::clamp(maxDu * RandRange(0.75f, 1.0f), 1.8f, 14.0f);
				d.scale[1] = std::clamp(maxDv * RandRange(0.75f, 1.0f), 1.8f, 14.0f);
				d.scale[2] = RandRange(0.65f, 1.15f);

				// Cool crystalline glass tint with crisp semi-transparency.
				d.tintRGBA[0] = RandRange(0.74f, 0.88f);
				d.tintRGBA[1] = RandRange(0.88f, 0.96f);
				d.tintRGBA[2] = RandRange(0.95f, 1.00f);
				d.tintRGBA[3] = RandRange(0.58f, 0.78f);

				d.kind = DebrisKind::GlassShard;
				d.shape = (t == 0) ? DebrisShape::ShardTri : DebrisShape::ShardWedge;
				d.delaySec = (dist > effRadius) ? std::min((dist - effRadius) * 0.0014f, 0.14f) : 0.0f;
				d.lifetimeSec = RandRange(3.2f, 5.0f);
				SpawnPiece(d);
			}
		}
	}

	// Emit a burst of fine glass dust and glittering micro-shards (rendered via FX-17 instancing).
	const int microCount = std::clamp(rows * cols * 2, 18, 48);
	for (int i = 0; i < microCount; ++i) {
		float pos[3];
		BilerpPane(verts, Rand01(), Rand01(), pos);

		DebrisParticle pt;
		std::memcpy(pt.position, pos, sizeof(pt.position));
		std::memcpy(pt.prevPosition, pos, sizeof(pt.prevPosition));

		const bool isGlint = (i % 3 != 0);
		pt.kind = isGlint ? ParticleKind::Glint : ParticleKind::Dust;
		if (isGlint) {
			const float spd = pushSpeed * RandRange(0.35f, 1.25f);
			pt.velocity[0] = blastDir[0] * spd + RandRange(-90.0f, 90.0f);
			pt.velocity[1] = blastDir[1] * spd + RandRange(-90.0f, 90.0f);
			pt.velocity[2] = blastDir[2] * spd + RandRange(-30.0f, 110.0f);
			pt.color[0] = 0.88f; pt.color[1] = 0.96f; pt.color[2] = 1.0f; pt.color[3] = 0.95f;
			pt.radius = RandRange(1.4f, 3.6f);
			pt.endRadius = 0.4f;
			pt.lifetimeSec = RandRange(0.45f, 1.15f);
			pt.gravityScale = 0.78f;
			pt.drag = 0.75f;
			pt.rotationRad = RandRange(0.0f, 6.283185f);
			pt.spinRadPerSec = RandRange(-8.0f, 8.0f);
		} else {
			const float spd = pushSpeed * RandRange(0.15f, 0.45f);
			pt.velocity[0] = blastDir[0] * spd + RandRange(-40.0f, 40.0f);
			pt.velocity[1] = blastDir[1] * spd + RandRange(-40.0f, 40.0f);
			pt.velocity[2] = blastDir[2] * spd + RandRange(-15.0f, 35.0f);
			pt.color[0] = 0.84f; pt.color[1] = 0.91f; pt.color[2] = 0.96f; pt.color[3] = 0.34f;
			pt.radius = RandRange(5.0f, 12.0f);
			pt.endRadius = pt.radius * 2.4f;
			pt.lifetimeSec = RandRange(0.55f, 1.25f);
			pt.gravityScale = 0.08f;
			pt.drag = 2.8f;
			pt.rotationRad = RandRange(0.0f, 6.283185f);
			pt.spinRadPerSec = RandRange(-1.5f, 1.5f);
		}
		PushParticle(pt);
	}
}

void DebrisPool::SpawnGlassShatter(const float origin[3],
                                   const float normal[3],
                                   float radius,
                                   int count) {
	(void)count;
	if (!IsInitialized() || !origin || radius <= 1.0f) {
		return;
	}
	float n[3] = {
		normal ? normal[0] : 0.0f,
		normal ? normal[1] : 1.0f,
		normal ? normal[2] : 0.0f
	};
	VecNormalizeOrDefault(n, 0.0f, 1.0f, 0.0f);
	float up[3] = { 0.0f, 0.0f, 1.0f };
	if (std::fabs(n[2]) > 0.92f) {
		up[0] = 1.0f; up[1] = 0.0f; up[2] = 0.0f;
	}
	float u[3], v[3];
	Cross3(up, n, u);
	VecNormalizeOrDefault(u, 1.0f, 0.0f, 0.0f);
	Cross3(n, u, v);
	VecNormalizeOrDefault(v, 0.0f, 0.0f, 1.0f);

	const float r = std::clamp(radius, 8.0f, 256.0f);
	float verts[4][3];
	for (int k = 0; k < 3; ++k) {
		verts[0][k] = origin[k] - u[k] * r - v[k] * r;
		verts[1][k] = origin[k] + u[k] * r - v[k] * r;
		verts[2][k] = origin[k] + u[k] * r + v[k] * r;
		verts[3][k] = origin[k] - u[k] * r + v[k] * r;
	}
	const float dmgDir[3] = { n[0] * 240.0f, n[1] * 240.0f, n[2] * 240.0f };
	SpawnGlassShatter(verts, n, origin, dmgDir, r);
}

void DebrisPool::EmitBounceEffects(const DebrisPiece& p, float impactSpeed) {
	if (p.kind == DebrisKind::GlassShard) {
		const int count = (impactSpeed > 140.0f) ? 3 : 1;
		for (int i = 0; i < count; ++i) {
			DebrisParticle gl;
			gl.kind = ParticleKind::Glint;
			std::memcpy(gl.position, p.position, sizeof(gl.position));
			std::memcpy(gl.prevPosition, p.position, sizeof(gl.prevPosition));
			gl.velocity[0] = RandRange(-75.0f, 75.0f);
			gl.velocity[1] = RandRange(-75.0f, 75.0f);
			gl.velocity[2] = RandRange(25.0f, 105.0f);
			gl.color[0] = 0.88f; gl.color[1] = 0.96f; gl.color[2] = 1.0f; gl.color[3] = 0.9f;
			gl.radius = RandRange(1.2f, 2.6f);
			gl.endRadius = 0.3f;
			gl.lifetimeSec = RandRange(0.25f, 0.55f);
			gl.gravityScale = 0.85f;
			gl.drag = 0.9f;
			PushParticle(gl);
		}
	} else if (p.kind == DebrisKind::Metal && impactSpeed > 130.0f) {
		for (int i = 0; i < 3; ++i) {
			DebrisParticle sp;
			sp.kind = ParticleKind::Spark;
			std::memcpy(sp.position, p.position, sizeof(sp.position));
			std::memcpy(sp.prevPosition, p.position, sizeof(sp.prevPosition));
			sp.velocity[0] = RandRange(-110.0f, 110.0f);
			sp.velocity[1] = RandRange(-110.0f, 110.0f);
			sp.velocity[2] = RandRange(30.0f, 130.0f);
			sp.color[0] = 1.0f; sp.color[1] = 0.78f; sp.color[2] = 0.30f; sp.color[3] = 0.95f;
			sp.radius = 1.3f;
			sp.endRadius = 0.2f;
			sp.lifetimeSec = RandRange(0.18f, 0.42f);
			sp.gravityScale = 0.95f;
			sp.drag = 1.2f;
			PushParticle(sp);
		}
	} else if ((p.kind == DebrisKind::Rock || p.kind == DebrisKind::Concrete) && impactSpeed > 150.0f) {
		DebrisParticle du;
		du.kind = ParticleKind::Dust;
		std::memcpy(du.position, p.position, sizeof(du.position));
		std::memcpy(du.prevPosition, p.position, sizeof(du.prevPosition));
		du.velocity[0] = RandRange(-25.0f, 25.0f);
		du.velocity[1] = RandRange(-25.0f, 25.0f);
		du.velocity[2] = RandRange(12.0f, 40.0f);
		du.color[0] = 0.52f; du.color[1] = 0.50f; du.color[2] = 0.46f; du.color[3] = 0.32f;
		du.radius = 4.5f;
		du.endRadius = 12.0f;
		du.lifetimeSec = 0.55f;
		du.gravityScale = -0.02f;
		du.drag = 2.8f;
		PushParticle(du);
	}
}

bool DebrisPool::PreStep(float dtSeconds) {
	if (!IsInitialized() || dtSeconds <= 0.0f) {
		return false;
	}
	const float dt = std::min(dtSeconds, 0.05f);

	// 1. Activate any delayed glass shards whose crack-delay elapsed.
	bool anyActiveBodies = false;
	for (uint32_t i = 0; i < m_pieces.size(); ++i) {
		DebrisPiece& p = m_pieces[i];
		if (!p.active) {
			continue;
		}
		if (!p.bodySpawned) {
			p.delaySec -= dt;
			if (p.delaySec <= 0.0f) {
				p.delaySec = 0.0f;
				ActivatePieceBody(p);
				if (!p.bodySpawned) {
					p.active = false;
					continue;
				}
			}
		}
		if (p.bodySpawned) {
			std::memcpy(p.prevVelocity, p.linearVelocity, sizeof(p.prevVelocity));
			const float effScale = std::min(p.gravityScale, m_gravityScale);
			if (effScale < 0.999f) {
				const float worldGravZ = m_world->GetGravityZ();
				if (std::fabs(worldGravZ) > 1e-3f) {
					const float dv[3] = { 0.0f, 0.0f, -worldGravZ * (1.0f - effScale) * dt };
					m_world->ApplyVelocityChange(p.body, dv);
				}
				if (effScale <= 0.01f && VecLenSq(p.linearVelocity) < 9.0f) {
					const float drift[3] = {
						RandRange(-6.0f, 6.0f) * dt,
						RandRange(-6.0f, 6.0f) * dt,
						RandRange(2.0f, 10.0f) * dt
					};
					m_world->ApplyVelocityChange(p.body, drift);
				}
			}
			anyActiveBodies = true;
		}
	}
	return anyActiveBodies;
}

void DebrisPool::PostStep(float dtSeconds,
                          float physicsStepDt,
                          std::vector<DebrisBounceEvent>* outBounces) {
	if (outBounces) {
		outBounces->clear();
	}
	if (!IsInitialized() || dtSeconds <= 0.0f) {
		return;
	}
	const float dt = std::min(dtSeconds, 0.05f);

	// 3. Read back transforms, detect impacts, emit hot trails, and fade expired pieces.
	for (uint32_t i = 0; i < m_pieces.size(); ++i) {
		DebrisPiece& p = m_pieces[i];
		if (!p.active) {
			continue;
		}
		p.ageSec += dt;
		if (p.ageSec >= p.lifetimeSec) {
			DestroySlot(i);
			continue;
		}

		if (p.bodySpawned) {
			BodyState st{};
			if (m_world->GetBodyState(p.body, st)) {
				std::memcpy(p.position, st.position, sizeof(p.position));
				std::memcpy(p.rotationXYZW, st.rotationXYZW, sizeof(p.rotationXYZW));
				std::memcpy(p.linearVelocity, st.linearVelocity, sizeof(p.linearVelocity));

				// Detect collision impulse by comparing velocity jump against pure gravity change.
				if (physicsStepDt > 0.0f && st.active) {
					const float curGravZ = m_world->GetGravityZ();
					const float effScale = std::min(p.gravityScale, m_gravityScale);
					const float dvx = p.linearVelocity[0] - p.prevVelocity[0];
					const float dvy = p.linearVelocity[1] - p.prevVelocity[1];
					const float dvz = (p.linearVelocity[2] - p.prevVelocity[2]) - (curGravZ * effScale * physicsStepDt);
					const float deltaV = std::sqrt(dvx * dvx + dvy * dvy + dvz * dvz);
					if (deltaV > 85.0f && p.bounceCount < 4) {
						++p.bounceCount;
						EmitBounceEffects(p, deltaV);
						if (outBounces) {
							DebrisBounceEvent ev{};
							std::memcpy(ev.position, p.position, sizeof(ev.position));
							ev.impactSpeed = deltaV;
							ev.kind = p.kind;
							ev.materialTag = p.materialTag;
							outBounces->push_back(ev);
						}
					}
				}
			}
		}

		// Cool glowing explosion embers and emit smoke + trailing sparks while flying fast.
		if (p.heat > 0.0f) {
			p.heat = std::max(0.0f, p.heat - dt * 0.55f);
			p.trailAccum += dt;
			const float speedSq = VecLenSq(p.linearVelocity);
			if (p.trailAccum >= 0.055f && speedSq > 1600.0f) {
				p.trailAccum = 0.0f;
				DebrisParticle sm;
				sm.kind = ParticleKind::Smoke;
				std::memcpy(sm.position, p.position, sizeof(sm.position));
				std::memcpy(sm.prevPosition, p.position, sizeof(sm.prevPosition));
				sm.velocity[0] = p.linearVelocity[0] * 0.08f + RandRange(-14.0f, 14.0f);
				sm.velocity[1] = p.linearVelocity[1] * 0.08f + RandRange(-14.0f, 14.0f);
				sm.velocity[2] = p.linearVelocity[2] * 0.08f + RandRange(8.0f, 28.0f);
				const float shade = 0.22f + 0.14f * p.heat;
				sm.color[0] = shade; sm.color[1] = shade * 0.94f; sm.color[2] = shade * 0.88f;
				sm.color[3] = 0.34f * p.heat;
				sm.radius = 3.5f + 2.5f * p.heat;
				sm.endRadius = sm.radius * 2.5f;
				sm.lifetimeSec = RandRange(0.45f, 0.85f);
				sm.gravityScale = -0.05f;
				sm.drag = 2.4f;
				sm.rotationRad = RandRange(0.0f, 6.283185f);
				sm.spinRadPerSec = RandRange(-2.0f, 2.0f);
				PushParticle(sm);

				if (p.heat > 0.45f && (NextRand() & 3u) == 0u) {
					DebrisParticle sp;
					sp.kind = ParticleKind::Spark;
					std::memcpy(sp.position, p.position, sizeof(sp.position));
					std::memcpy(sp.prevPosition, p.position, sizeof(sp.prevPosition));
					sp.velocity[0] = p.linearVelocity[0] * 0.25f + RandRange(-45.0f, 45.0f);
					sp.velocity[1] = p.linearVelocity[1] * 0.25f + RandRange(-45.0f, 45.0f);
					sp.velocity[2] = p.linearVelocity[2] * 0.25f + RandRange(-20.0f, 45.0f);
					sp.color[0] = 1.0f; sp.color[1] = 0.72f; sp.color[2] = 0.20f; sp.color[3] = 0.9f;
					sp.radius = 1.2f;
					sp.endRadius = 0.2f;
					sp.lifetimeSec = 0.28f;
					sp.gravityScale = 0.9f;
					sp.drag = 1.4f;
					PushParticle(sp);
				}
			}
		}

		// Smooth fade-out over the last 25% of lifetime.
		const float lifeFrac = p.ageSec / p.lifetimeSec;
		if (lifeFrac > 0.75f) {
			const float t = std::clamp((1.0f - lifeFrac) * 4.0f, 0.0f, 1.0f);
			p.alpha = p.tintRGBA[3] * t;
			p.scaleFade = 0.35f + 0.65f * t;
		} else {
			p.alpha = p.tintRGBA[3];
			p.scaleFade = 1.0f;
		}
	}

	// 4. Advance secondary FX-17 particles (sparks, smoke, dust, glass glints).
	const float particleGravZ = (m_world ? m_world->GetGravityZ() : kDefaultGravityUnits) * m_gravityScale;
	const float dragScale = (m_gravityScale <= 0.01f) ? 0.25f : 1.0f;
	for (size_t i = 0; i < m_particles.size(); ) {
		DebrisParticle& pt = m_particles[i];
		pt.ageSec += dt;
		if (pt.ageSec >= pt.lifetimeSec) {
			m_particles[i] = m_particles.back();
			m_particles.pop_back();
			continue;
		}
		std::memcpy(pt.prevPosition, pt.position, sizeof(pt.prevPosition));
		const float damp = std::max(0.0f, 1.0f - pt.drag * dragScale * dt);
		pt.velocity[0] *= damp;
		pt.velocity[1] *= damp;
		pt.velocity[2] = pt.velocity[2] * damp + (particleGravZ * pt.gravityScale) * dt;
		pt.position[0] += pt.velocity[0] * dt;
		pt.position[1] += pt.velocity[1] * dt;
		pt.position[2] += pt.velocity[2] * dt;
		pt.rotationRad += pt.spinRadPerSec * dt;
		++i;
	}
}

void DebrisPool::Step(float dtSeconds, std::vector<DebrisBounceEvent>* outBounces) {
	if (outBounces) {
		outBounces->clear();
	}
	if (!IsInitialized() || dtSeconds <= 0.0f) {
		return;
	}
	const float dt = std::min(dtSeconds, 0.05f);
	const bool anyActiveBodies = PreStep(dt);
	float steppedDt = 0.0f;
	if (m_ownsWorld && anyActiveBodies) {
		m_world->Step(dt);
		steppedDt = dt;
	}
	PostStep(dt, steppedDt, outBounces);
}

uint32_t DebrisPool::ActivePieceCount() const {
	uint32_t count = 0;
	for (const DebrisPiece& p : m_pieces) {
		if (p.active) {
			++count;
		}
	}
	return count;
}

} // namespace df3::physics
