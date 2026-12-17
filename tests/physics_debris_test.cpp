// PHY-12 / MIG-11: Unit tests for client-side JoltPhysics DebrisPool
// (3D breakable chunks, explosion bursts, bounce detection, hot trails, fade-out,
// ring-buffer eviction, and 3D glass prism shattering).

#include "asset/dfw.h"
#include "physics/debris_pool.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace df3::physics;

#define CHECK(cond)                                                             \
	do {                                                                        \
		if (!(cond)) {                                                          \
			std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
			std::exit(1);                                                       \
		}                                                                       \
	} while (0)

static dfw::ColMesh MakeFloorMesh(float zLevel) {
	dfw::ColMesh cm;
	cm.contentFlags = dfw::kContentSolid;
	cm.surfaceFlags = 0;
	cm.mins[0] = -4096.0f; cm.mins[1] = -4096.0f; cm.mins[2] = zLevel;
	cm.maxs[0] =  4096.0f; cm.maxs[1] =  4096.0f; cm.maxs[2] = zLevel;

	const float pts[4][3] = {
		{-4096.0f, -4096.0f, zLevel},
		{ 4096.0f, -4096.0f, zLevel},
		{ 4096.0f,  4096.0f, zLevel},
		{-4096.0f,  4096.0f, zLevel},
	};
	for (const auto& p : pts) {
		cm.vertices.push_back(p[0]);
		cm.vertices.push_back(p[1]);
		cm.vertices.push_back(p[2]);
	}
	// Q3 CW winding from +Z outward normal.
	cm.indices = {0, 2, 1, 0, 3, 2};
	return cm;
}

static void TestExplosionDebrisBouncesTrailsAndFadeOut() {
	DebrisPool pool;
	CHECK(pool.Init(64, 512));

	std::vector<dfw::ColMesh> meshes = {MakeFloorMesh(0.0f)};
	CHECK(pool.LoadLevelColMeshes(meshes));
	CHECK(pool.HasLevelCollision());

	const float origin[3] = {0.0f, 0.0f, 48.0f};
	const float normal[3] = {0.0f, 0.0f, 1.0f};
	pool.SpawnExplosionBurst(origin, normal, 36.0f, 1.2f, DebrisKind::Rock, true, 16);

	CHECK(pool.ActivePieceCount() == 16);
	CHECK(pool.ActiveParticleCount() > 20); // Initial sparks + smoke burst

	bool sawBounce = false;
	bool sawFade = false;
	bool sawHotPiece = false;
	bool sawRotated = false;
	std::vector<DebrisBounceEvent> bounces;

	for (int step = 0; step < 360; ++step) { // 6 seconds at 60 Hz
		pool.Step(1.0f / 60.0f, &bounces);
		if (!bounces.empty()) {
			sawBounce = true;
		}
		for (const DebrisPiece& p : pool.Pieces()) {
			if (!p.active) continue;
			if (p.heat > 0.2f) sawHotPiece = true;
			if (p.alpha < 0.9f && p.alpha > 0.05f && p.scaleFade < 0.95f) sawFade = true;
			if (std::fabs(p.rotationXYZW[0]) > 0.1f || std::fabs(p.rotationXYZW[1]) > 0.1f) {
				sawRotated = true;
			}
			// Floor at z = 0 must hold pieces above -10 units.
			CHECK(p.position[2] > -12.0f);
		}
	}

	CHECK(sawHotPiece);
	CHECK(sawBounce);
	CHECK(sawFade);
	CHECK(sawRotated);
	// After 6 seconds all pieces (max lifetime 4.8s) and particles must have expired cleanly.
	CHECK(pool.ActivePieceCount() == 0);
	CHECK(pool.ActiveParticleCount() == 0);
}

static void TestRingBufferCapEviction() {
	DebrisPool pool;
	CHECK(pool.Init(24, 128));
	std::vector<dfw::ColMesh> meshes = {MakeFloorMesh(0.0f)};
	CHECK(pool.LoadLevelColMeshes(meshes));

	const float origin[3] = {0.0f, 0.0f, 40.0f};
	const float normal[3] = {0.0f, 0.0f, 1.0f};
	const float mins[3] = {-16.0f, -16.0f, 24.0f};
	const float maxs[3] = { 16.0f,  16.0f, 56.0f};

	for (int burst = 0; burst < 4; ++burst) {
		pool.SpawnBreakableChunks(origin, normal, mins, maxs, 200.0f, 16, DebrisKind::Metal, 1.0f, 0, 0);
		pool.Step(1.0f / 60.0f);
		CHECK(pool.ActivePieceCount() <= 24);
		CHECK(pool.ActiveParticleCount() <= 128);
	}
	CHECK(pool.World().GetStats().dynamicBodies <= 24);

	pool.ClearDynamic();
	CHECK(pool.ActivePieceCount() == 0);
	CHECK(pool.ActiveParticleCount() == 0);
	CHECK(pool.HasLevelCollision());
}

static void TestGlassShatter3DShards() {
	DebrisPool pool;
	CHECK(pool.Init(128, 512));
	std::vector<dfw::ColMesh> meshes = {MakeFloorMesh(0.0f)};
	CHECK(pool.LoadLevelColMeshes(meshes));

	// Vertical glass window pane standing at y = 0, x in [-48..48], z in [16..112].
	const float verts[4][3] = {
		{-48.0f, 0.0f,  16.0f},
		{ 48.0f, 0.0f,  16.0f},
		{ 48.0f, 0.0f, 112.0f},
		{-48.0f, 0.0f, 112.0f},
	};
	const float normal[3] = {0.0f, 1.0f, 0.0f};
	const float dmgPt[3] = {0.0f, 0.0f, 64.0f};
	const float dmgDir[3] = {0.0f, 350.0f, 20.0f};

	pool.SpawnGlassShatter(verts, normal, dmgPt, dmgDir, 32.0f);
	const uint32_t spawned = pool.ActivePieceCount();
	CHECK(spawned >= 18); // At least 3x3*2 triangular 3D shards
	CHECK(pool.ActiveParticleCount() >= 18); // Glass dust + glints

	bool sawDelayedShard = false;
	for (const DebrisPiece& p : pool.Pieces()) {
		if (!p.active) continue;
		CHECK(p.kind == DebrisKind::GlassShard);
		CHECK(p.scale[2] >= 0.5f); // Real 3D thickness, never flat 0-thickness 2D quad
		if (!p.bodySpawned && p.delaySec > 0.0f) {
			sawDelayedShard = true;
		}
	}
	CHECK(sawDelayedShard);

	std::vector<DebrisBounceEvent> bounces;
	bool sawGlassBounce = false;
	for (int i = 0; i < 180; ++i) {
		pool.Step(1.0f / 60.0f, &bounces);
		for (const auto& b : bounces) {
			if (b.kind == DebrisKind::GlassShard) {
				sawGlassBounce = true;
			}
		}
	}
	CHECK(sawGlassBounce);

	// Shards must have moved forward along +Y dmgDir and settled near z = 0 floor.
	int movedForward = 0;
	for (const DebrisPiece& p : pool.Pieces()) {
		if (!p.active) continue;
		CHECK(p.bodySpawned); // All crack-delays expired long ago
		if (p.position[1] > 10.0f && p.position[2] >= -6.0f && p.position[2] < 30.0f) {
			++movedForward;
		}
	}
	CHECK(movedForward >= 8);
}

int main() {
	TestExplosionDebrisBouncesTrailsAndFadeOut();
	TestRingBufferCapEviction();
	TestGlassShatter3DShards();
	std::printf("physics_debris_test: PASS\n");
	return 0;
}
