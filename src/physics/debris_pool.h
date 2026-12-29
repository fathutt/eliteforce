// PHY-12 / MIG-11: Client-side cosmetic JoltPhysics 3D debris and breaking-glass
// shard pool with secondary spark/smoke/dust/glint particles (zero server/save impact).

#pragma once

#include "asset/dfw.h"
#include "physics/physics_colmesh.h"
#include "physics/physics_world.h"

#include <cstdint>
#include <vector>

namespace df3::physics {

enum class DebrisKind : uint8_t {
	Rock = 0,
	Metal,
	Wood,
	Concrete,
	GlassShard
};

enum class DebrisShape : uint8_t {
	RockChunk = 0,
	MetalPlate,
	WoodSplinter,
	ShardTri,
	ShardQuad,
	ShardWedge
};

enum class ParticleKind : uint8_t {
	Spark = 0,  // Fast hot streak (FX-17 mode 3)
	Smoke,      // Rising soft smoke puff (FX-17 mode 0)
	Dust,       // Stone/glass dust cloud (FX-17 mode 0)
	Glint       // Crisp glass/metal specular sparkle (FX-17 mode 0)
};

struct DebrisSpawnDesc {
	float position[3] = {0.0f, 0.0f, 0.0f};
	float rotationXYZW[4] = {0.0f, 0.0f, 0.0f, 1.0f};
	float linearVelocity[3] = {0.0f, 0.0f, 0.0f};
	float angularVelocity[3] = {0.0f, 0.0f, 0.0f};
	float scale[3] = {4.0f, 4.0f, 4.0f}; // Half-extents / render scale in DF3 units
	float tintRGBA[4] = {1.0f, 1.0f, 1.0f, 1.0f};
	DebrisKind kind = DebrisKind::Rock;
	DebrisShape shape = DebrisShape::RockChunk;
	float lifetimeSec = 3.0f;
	float delaySec = 0.0f; // > 0 holds shard in place briefly (glass crack propagation)
	float heat = 0.0f;     // [0..1] glowing hot explosion shrapnel (emits smoke/sparks)
	float gravityScale = 1.0f; // 0 = zero-G drift (ZEROG-01 / DMG-01 Tier 3)
	int32_t customModel = 0;
	int32_t materialTag = 0;
};

struct DebrisPiece {
	BodyId body = kInvalidBodyId;
	float position[3] = {0.0f, 0.0f, 0.0f};
	float rotationXYZW[4] = {0.0f, 0.0f, 0.0f, 1.0f};
	float linearVelocity[3] = {0.0f, 0.0f, 0.0f};
	float prevVelocity[3] = {0.0f, 0.0f, 0.0f};
	float pendingLinearVel[3] = {0.0f, 0.0f, 0.0f};
	float pendingAngularVel[3] = {0.0f, 0.0f, 0.0f};
	float scale[3] = {4.0f, 4.0f, 4.0f};
	float tintRGBA[4] = {1.0f, 1.0f, 1.0f, 1.0f};
	DebrisKind kind = DebrisKind::Rock;
	DebrisShape shape = DebrisShape::RockChunk;
	float ageSec = 0.0f;
	float lifetimeSec = 3.0f;
	float delaySec = 0.0f;
	float heat = 0.0f;
	float gravityScale = 1.0f;
	float alpha = 1.0f;
	float scaleFade = 1.0f;
	float trailAccum = 0.0f;
	int32_t customModel = 0;
	int32_t materialTag = 0;
	uint8_t bounceCount = 0;
	bool active = false;
	bool bodySpawned = false;
};

struct DebrisBounceEvent {
	float position[3] = {0.0f, 0.0f, 0.0f};
	float impactSpeed = 0.0f; // DF3 units/s
	DebrisKind kind = DebrisKind::Rock;
	int32_t materialTag = 0;
};

struct DebrisParticle {
	float position[3] = {0.0f, 0.0f, 0.0f};
	float prevPosition[3] = {0.0f, 0.0f, 0.0f};
	float velocity[3] = {0.0f, 0.0f, 0.0f};
	float color[4] = {1.0f, 1.0f, 1.0f, 1.0f};
	float radius = 2.0f;
	float endRadius = 2.0f;
	float ageSec = 0.0f;
	float lifetimeSec = 0.5f;
	float gravityScale = 0.0f;
	float drag = 0.0f;
	float rotationRad = 0.0f;
	float spinRadPerSec = 0.0f;
	ParticleKind kind = ParticleKind::Spark;
};

class DebrisPool {
public:
	DebrisPool() = default;
	~DebrisPool();

	DebrisPool(const DebrisPool&) = delete;
	DebrisPool& operator=(const DebrisPool&) = delete;

	bool Init(uint32_t maxPieces = 256, uint32_t maxParticles = 1024);
	// Attach to an externally owned shared PhysicsWorld (caller manages world lifetime & Step).
	bool InitShared(PhysicsWorld& world, uint32_t maxPieces = 256, uint32_t maxParticles = 1024);
	void Shutdown();
	bool IsInitialized() const { return m_world != nullptr && m_world->IsInitialized(); }

	// Clear active pieces & particles without discarding static level collision.
	void ClearDynamic();

	// ZEROG-01: Control gravity scale (0 = zero-G drift & tumble).
	void SetGravityScale(float scale);
	float GravityScale() const { return m_gravityScale; }

	// Load static level collision from DFW MODL + COLL (PHY-07).
	bool LoadLevelCollision(const std::vector<dfw::Model>& models,
	                        const dfw::CollisionData& collision,
	                        ColMeshLoadStats* outStats = nullptr);
	bool LoadLevelColMeshes(const std::vector<dfw::ColMesh>& meshes,
	                        ColMeshLoadStats* outStats = nullptr);

	// Spawn a single 3D physical debris piece or glass shard.
	bool SpawnPiece(const DebrisSpawnDesc& desc);

	// Spawn a burst of 3D breakable chunks inside [mins, maxs] expanding from origin.
	void SpawnBreakableChunks(const float origin[3],
	                          const float normal[3],
	                          const float mins[3],
	                          const float maxs[3],
	                          float speed,
	                          int count,
	                          DebrisKind kind,
	                          float baseScale,
	                          int32_t customModel,
	                          int32_t materialTag,
	                          const float tintRGBA[4] = nullptr);

	// DMG-01 Tier 2: Convenience burst for exploding LCARS/EPS/ceiling panels.
	void SpawnBreakableChunks(const float origin[3],
	                          const float dir[3],
	                          DebrisKind kind,
	                          int count = 12,
	                          float speed = 220.0f,
	                          float baseScale = 1.0f);

	// DMG-01 Tier 3: Spawn a tumbling detached hero hull section piece.
	bool SpawnHullSectionPiece(const float origin[3],
	                           const float velocity[3],
	                           float scale,
	                           int32_t customModel = 0,
	                           float lifetimeSec = 6.0f);

	// Spawn a modern 3D explosion debris burst: tumbling shrapnel/rock, glowing hot
	// pieces trailing smoke/sparks, plus an immediate spark & smoke cloud.
	void SpawnExplosionBurst(const float origin[3],
	                         const float normal[3],
	                         float radius,
	                         float intensity,
	                         DebrisKind primaryKind,
	                         bool hotEmbers,
	                         int pieceCount,
	                         int32_t materialTag = 0);

	// MIG-11: Shatter a 4-corner glass pane into 3D triangular prism shards
	// simulated in Jolt, plus fine glass dust and specular glints.
	void SpawnGlassShatter(const float verts[4][3],
	                       const float normal[3],
	                       const float dmgPt[3],
	                       const float dmgDir[3],
	                       float dmgRadius);

	// ZEROG-01 Stage 2: Convenience pane shatter centered at origin along normal.
	void SpawnGlassShatter(const float origin[3],
	                       const float normal[3],
	                       float radius,
	                       int count = 16);

	// Split step for shared PhysicsWorld mode: PreStep activates delayed shards and snapshots
	// velocities before PhysicsWorld::Step(); PostStep reads back transforms, detects bounces,
	// cools glowing embers, fades expired pieces, and advances secondary FX particles.
	bool PreStep(float dtSeconds);
	void PostStep(float dtSeconds,
	              float physicsStepDt,
	              std::vector<DebrisBounceEvent>* outBounces = nullptr);

	// Convenience single-call step (steps internal world when owned; no-ops world step when shared).
	void Step(float dtSeconds, std::vector<DebrisBounceEvent>* outBounces = nullptr);

	const std::vector<DebrisPiece>& Pieces() const { return m_pieces; }
	const std::vector<DebrisParticle>& Particles() const { return m_particles; }
	uint32_t ActivePieceCount() const;
	uint32_t ActiveParticleCount() const { return static_cast<uint32_t>(m_particles.size()); }
	bool HasLevelCollision() const { return IsInitialized() && m_world->GetStats().staticBodies > 0; }
	PhysicsWorld& World() { return *m_world; }

private:
	uint32_t NextRand();
	float Rand01();
	float RandRange(float lo, float hi);

	uint32_t AllocateSlot();
	void DestroySlot(uint32_t idx);
	void ActivatePieceBody(DebrisPiece& p);
	void PushParticle(const DebrisParticle& pt);
	void EmitBounceEffects(const DebrisPiece& p, float impactSpeed);

	std::unique_ptr<PhysicsWorld> m_ownedWorld;
	PhysicsWorld* m_world = nullptr;
	bool m_ownsWorld = false;
	std::vector<DebrisPiece> m_pieces;
	std::vector<DebrisParticle> m_particles;
	uint32_t m_maxPieces = 256;
	uint32_t m_maxParticles = 1024;
	uint32_t m_rngState = 0xDF30BEEFu;
	float m_gravityScale = 1.0f;
};

} // namespace df3::physics
