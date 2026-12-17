// PHY-11: Unit tests for df3::physics::PhysicsWorld (JoltPhysics wrapper).

#include "physics/physics_world.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace df3::physics;

#define CHECK(cond)                                                             \
	do {                                                                        \
		if (!(cond)) {                                                          \
			std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
			std::exit(1);                                                       \
		}                                                                       \
	} while (0)

static void TestLifecycleAndMultipleWorlds() {
	PhysicsWorld w1;
	CHECK(!w1.IsInitialized());
	CHECK(w1.Init());
	CHECK(w1.IsInitialized());

	{
		PhysicsWorld w2;
		CHECK(w2.Init());
		const float center[3] = {0.0f, 0.0f, -10.0f};
		const float half[3] = {100.0f, 100.0f, 10.0f};
		CHECK(w2.CreateStaticBox(center, half) != kInvalidBodyId);
		w2.Step(1.0f / 60.0f);
		w2.Shutdown();
		CHECK(!w2.IsInitialized());
	}

	// w1 must remain valid after w2 shut down.
	const float c[3] = {0.0f, 0.0f, 0.0f};
	const float h[3] = {50.0f, 50.0f, 5.0f};
	BodyId b = w1.CreateStaticBox(c, h);
	CHECK(b != kInvalidBodyId);
	w1.Step(1.0f / 60.0f);
	w1.Shutdown();
	CHECK(!w1.IsInitialized());

	// Re-init after full global teardown.
	CHECK(w1.Init());
	CHECK(w1.IsInitialized());
	w1.Shutdown();
}

static void TestGravityFloorCollisionAndRaycast() {
	PhysicsWorld world;
	WorldConfig cfg;
	cfg.gravityZ = -800.0f;
	CHECK(world.Init(cfg));

	// Static floor top surface at z = 0 (center z = -10, halfZ = 10).
	const float floorCenter[3] = {0.0f, 0.0f, -10.0f};
	const float floorHalf[3] = {512.0f, 512.0f, 10.0f};
	BodyId floorId = world.CreateStaticBox(floorCenter, floorHalf, nullptr, 0.7f, 0.2f);
	CHECK(floorId != kInvalidBodyId);
	world.OptimizeBroadPhase();

	// Raycast straight down onto the floor.
	const float rayOrigin[3] = {0.0f, 0.0f, 100.0f};
	const float rayDir[3] = {0.0f, 0.0f, -1.0f};
	RaycastHit hit;
	CHECK(world.Raycast(rayOrigin, rayDir, 200.0f, hit, LayerMaskBit(Layer::StaticWorld)));
	CHECK(hit.hit);
	CHECK(hit.body == floorId);
	CHECK(std::fabs(hit.position[2] - 0.0f) < 0.5f);
	CHECK(hit.normal[2] > 0.99f);

	// Layer mask excluding StaticWorld should miss.
	RaycastHit missHit;
	CHECK(!world.Raycast(rayOrigin, rayDir, 200.0f, missHit, LayerMaskBit(Layer::Debris)));
	CHECK(!missHit.hit);

	// Drop a 8x8x8 DF3-unit box from z = 120.
	BodyDesc boxDesc;
	boxDesc.position[2] = 120.0f;
	boxDesc.layer = Layer::Debris;
	boxDesc.material.restitution = 0.25f;
	boxDesc.material.friction = 0.6f;
	const float boxHalf[3] = {4.0f, 4.0f, 4.0f};
	BodyId boxId = world.CreateDynamicBox(boxHalf, boxDesc);
	CHECK(boxId != kInvalidBodyId);

	for (int i = 0; i < 180; ++i) {
		world.Step(1.0f / 60.0f);
	}

	BodyState state{};
	CHECK(world.GetBodyState(boxId, state));
	// Resting center should be near z = +4.0 (half-extent above floor z = 0).
	CHECK(state.position[2] > 2.5f && state.position[2] < 6.0f);

	// Apply upward impulse / velocity change and confirm it lifts off.
	const float kick[3] = {50.0f, 0.0f, 300.0f};
	world.ApplyVelocityChange(boxId, kick);
	const float spin[3] = {0.0f, 8.0f, 0.0f};
	world.ApplyAngularVelocityChange(boxId, spin);
	for (int i = 0; i < 10; ++i) {
		world.Step(1.0f / 60.0f);
	}
	BodyState kicked{};
	CHECK(world.GetBodyState(boxId, kicked));
	CHECK(kicked.position[2] > state.position[2] + 10.0f);
	CHECK(kicked.position[0] > 2.0f);
}

static void TestConvexHullAndLayers() {
	PhysicsWorld world;
	CHECK(world.Init());

	const float floorCenter[3] = {0.0f, 0.0f, -8.0f};
	const float floorHalf[3] = {256.0f, 256.0f, 8.0f};
	CHECK(world.CreateStaticBox(floorCenter, floorHalf) != kInvalidBodyId);
	world.OptimizeBroadPhase();

	// 3D triangular glass-like prism shard (6 vertices).
	const float shardPts[6 * 3] = {
		-5.0f, -3.0f, -0.5f,
		 6.0f, -2.0f, -0.5f,
		 0.0f,  5.0f, -0.5f,
		-5.0f, -3.0f,  0.5f,
		 6.0f, -2.0f,  0.5f,
		 0.0f,  5.0f,  0.5f,
	};

	BodyDesc descA;
	descA.position[0] = 0.0f;
	descA.position[2] = 64.0f;
	descA.linearVelocity[0] = 60.0f;
	descA.angularVelocity[0] = 5.0f;
	descA.angularVelocity[1] = 7.0f;
	descA.layer = Layer::Debris;
	BodyId shardA = world.CreateDynamicConvexHull(shardPts, 6, descA);
	CHECK(shardA != kInvalidBodyId);

	// Overlapping Debris shard on same layer should pass through without exploding.
	BodyDesc descB = descA;
	descB.linearVelocity[0] = -60.0f;
	BodyId shardB = world.CreateDynamicConvexHull(shardPts, 6, descB);
	CHECK(shardB != kInvalidBodyId);

	for (int i = 0; i < 90; ++i) {
		world.Step(1.0f / 60.0f);
	}

	BodyState stA{}, stB{};
	CHECK(world.GetBodyState(shardA, stA));
	CHECK(world.GetBodyState(shardB, stB));
	CHECK(stA.position[0] > 10.0f);
	CHECK(stB.position[0] < -10.0f);
	CHECK(stA.position[2] >= -1.0f && stA.position[2] < 20.0f);
	CHECK(stB.position[2] >= -1.0f && stB.position[2] < 20.0f);

	WorldStats stats = world.GetStats();
	CHECK(stats.staticBodies == 1);
	CHECK(stats.dynamicBodies == 2);

	world.DestroyBody(shardA);
	CHECK(!world.HasBody(shardA));
	CHECK(world.GetStats().dynamicBodies == 1);

	world.ClearDynamicBodies();
	CHECK(world.GetStats().dynamicBodies == 0);
	CHECK(world.GetStats().staticBodies == 1);

	world.ClearStaticBodies();
	CHECK(world.GetStats().staticBodies == 0);
}

int main() {
	TestLifecycleAndMultipleWorlds();
	TestGravityFloorCollisionAndRaycast();
	TestConvexHullAndLayers();
	std::printf("physics_world_test: PASS\n");
	return 0;
}
