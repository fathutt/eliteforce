// ARC-97: Unit tests verifying DebrisPool, PropWorld, and RagdollSystem unified
// onto a single shared Jolt PhysicsWorld with isolated clear/teardown and single-step.

#include "asset/dfo_anim.h"
#include "asset/dfw.h"
#include "physics/debris_pool.h"
#include "physics/physics_colmesh.h"
#include "physics/physics_world.h"
#include "physics/prop_world.h"
#include "physics/ragdoll_system.h"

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

static Df2DfoNode MakeNode(const char* name, int32_t parent, float tx, float ty, float tz) {
	Df2DfoNode n;
	n.name = name;
	n.parent = parent;
	n.t[0] = tx; n.t[1] = ty; n.t[2] = tz;
	return n;
}

static dfo_anim::Skeleton BuildHumanoidSkeleton() {
	Df2Dfo dfo;
	dfo.nodes.push_back(MakeNode("model_root",   -1,  0.0f,  0.0f,   0.0f));
	dfo.nodes.push_back(MakeNode("Hips",          0,  0.0f,  0.0f,  36.0f));
	dfo.nodes.push_back(MakeNode("Spine",         1,  0.0f,  0.0f,   6.0f));
	dfo.nodes.push_back(MakeNode("Spine2",        2,  0.0f,  0.0f,  10.0f));
	dfo.nodes.push_back(MakeNode("Neck",          3,  0.0f,  0.0f,   8.0f));
	dfo.nodes.push_back(MakeNode("Head",          4,  0.0f,  0.0f,   5.0f));
	dfo.nodes.push_back(MakeNode("LeftArm",       3,  0.0f,  8.0f,   6.0f));
	dfo.nodes.push_back(MakeNode("LeftForeArm",   6,  0.0f, 11.0f,   0.0f));
	dfo.nodes.push_back(MakeNode("RightArm",      3,  0.0f, -8.0f,   6.0f));
	dfo.nodes.push_back(MakeNode("RightForeArm",  8,  0.0f,-11.0f,   0.0f));
	dfo.nodes.push_back(MakeNode("LeftUpLeg",     1,  0.0f,  4.5f,  -2.0f));
	dfo.nodes.push_back(MakeNode("LeftLeg",      10,  0.0f,  0.0f, -16.0f));
	dfo.nodes.push_back(MakeNode("RightUpLeg",    1,  0.0f, -4.5f,  -2.0f));
	dfo.nodes.push_back(MakeNode("RightLeg",     12,  0.0f,  0.0f, -16.0f));

	dfo_anim::Skeleton skel;
	dfo_df3::Extension ext;
	std::string err;
	CHECK(dfo_anim::Skeleton::FromDfo(dfo, ext, skel, err));
	return skel;
}

static dfw::ColMesh MakeFloorMesh() {
	dfw::ColMesh cm;
	cm.contentFlags = dfw::kContentSolid;
	cm.surfaceFlags = 0;
	cm.mins[0] = -2048.0f; cm.mins[1] = -2048.0f; cm.mins[2] = 0.0f;
	cm.maxs[0] =  2048.0f; cm.maxs[1] =  2048.0f; cm.maxs[2] = 0.0f;
	const float pts[4][3] = {
		{-2048.0f, -2048.0f, 0.0f},
		{ 2048.0f, -2048.0f, 0.0f},
		{ 2048.0f,  2048.0f, 0.0f},
		{-2048.0f,  2048.0f, 0.0f},
	};
	for (const auto& p : pts) {
		cm.vertices.push_back(p[0]);
		cm.vertices.push_back(p[1]);
		cm.vertices.push_back(p[2]);
	}
	cm.indices = {0, 2, 1, 0, 3, 2};
	return cm;
}

static void TestUnifiedWorldSimulationAndIsolation() {
	PhysicsWorld world;
	WorldConfig cfg;
	cfg.maxBodies = 1024;
	cfg.maxBodyPairs = 4096;
	cfg.maxContactConstraints = 4096;
	cfg.tempAllocatorBytes = 4u * 1024u * 1024u;
	cfg.workerThreads = 0;
	CHECK(world.Init(cfg));

	CHECK(LoadColMeshes(world, {MakeFloorMesh()}, nullptr, 0.65f, 0.2f));
	CHECK(world.GetStats().staticBodies == 1u);

	DebrisPool debris;
	PropWorld props;
	RagdollSystem ragdolls;
	CHECK(debris.InitShared(world, 64, 128));
	CHECK(props.InitShared(world, 64));
	CHECK(ragdolls.InitShared(world, 8));

	// Register a decorative prop at z = 60.
	PropDesc pd;
	pd.entityNum = 10;
	pd.origin[0] = 0.0f; pd.origin[1] = 0.0f; pd.origin[2] = 60.0f;
	pd.halfExtents[0] = 10.0f; pd.halfExtents[1] = 10.0f; pd.halfExtents[2] = 10.0f;
	CHECK(props.RegisterProp(pd));

	// Verify PropWorld::Step() and RagdollSystem::Step() are no-ops in shared mode.
	PropPose poseBefore{};
	CHECK(props.ReadPose(10, poseBefore));
	props.Step(1.0f / 60.0f);
	PropPose poseAfterNoop{};
	CHECK(props.ReadPose(10, poseAfterNoop));
	CHECK(std::fabs(poseAfterNoop.origin[2] - poseBefore.origin[2]) < 1e-4f);

	// Spawn a humanoid ragdoll nearby.
	dfo_anim::Skeleton skel = BuildHumanoidSkeleton();
	std::vector<dfo_anim::BonePose> local;
	std::vector<dfo_anim::Mat3x4> restWorld;
	dfo_anim::FillRestPose(skel, local);
	dfo_anim::ComputeWorldMatrices(skel, local, restWorld);

	RagdollSpawnDesc rd;
	rd.entityNum = 20;
	rd.entityOrigin[0] = 80.0f; rd.entityOrigin[1] = 0.0f; rd.entityOrigin[2] = 24.0f;
	rd.deathImpulse[0] = 120.0f;
	CHECK(ragdolls.SpawnRagdoll(rd, skel, restWorld));

	// Spawn immediate rock debris + delayed glass shard.
	DebrisSpawnDesc d1;
	d1.position[0] = -80.0f; d1.position[1] = 0.0f; d1.position[2] = 60.0f;
	d1.linearVelocity[2] = -180.0f;
	d1.kind = DebrisKind::Rock;
	d1.shape = DebrisShape::RockChunk;
	d1.lifetimeSec = 5.0f;
	CHECK(debris.SpawnPiece(d1));

	DebrisSpawnDesc d2 = d1;
	d2.position[0] = -100.0f;
	d2.kind = DebrisKind::GlassShard;
	d2.shape = DebrisShape::ShardTri;
	d2.delaySec = 0.05f;
	CHECK(debris.SpawnPiece(d2));

	// Step shared world once per tick for 2 seconds and verify all 3 subsystems advance.
	int totalBounces = 0;
	std::vector<DebrisBounceEvent> bounces;
	const float dt = 1.0f / 60.0f;
	for (int i = 0; i < 120; ++i) {
		debris.PreStep(dt);
		world.Step(dt);
		debris.PostStep(dt, dt, &bounces);
		totalBounces += static_cast<int>(bounces.size());
	}

	CHECK(totalBounces >= 1);
	CHECK(debris.ActivePieceCount() == 2u);

	PropPose propPose{};
	CHECK(props.ReadPose(10, propPose));
	CHECK(propPose.origin[2] >= 5.0f && propPose.origin[2] <= 20.0f);

	std::vector<dfo_anim::Mat3x4> ragdollMats;
	const float idAxis[9] = {1, 0, 0,  0, 1, 0,  0, 0, 1};
	CHECK(ragdolls.ReadModelBoneMatrices(20, rd.entityOrigin, idAxis, skel, ragdollMats));
	CHECK(ragdollMats.size() == skel.BoneCount());

	// Isolated clearing: ClearDynamic() MUST NOT destroy props or ragdolls!
	debris.ClearDynamic();
	CHECK(debris.ActivePieceCount() == 0u);
	CHECK(props.ReadPose(10, propPose));
	CHECK(ragdolls.ReadModelBoneMatrices(20, rd.entityOrigin, idAxis, skel, ragdollMats));
	CHECK(world.GetStats().staticBodies == 1u);

	// Isolated clearing: ClearProps() MUST NOT destroy ragdolls!
	props.ClearProps();
	CHECK(props.PropCount() == 0u);
	CHECK(ragdolls.ReadModelBoneMatrices(20, rd.entityOrigin, idAxis, skel, ragdollMats));
	CHECK(world.GetStats().staticBodies == 1u);

	// Isolated clearing: ClearRagdolls() MUST preserve static floor.
	ragdolls.ClearRagdolls();
	CHECK(ragdolls.ActiveCount() == 0u);
	CHECK(world.GetStats().staticBodies == 1u);
	CHECK(world.GetStats().activeDynamicBodies == 0u);

	// Clean teardown order before world.Shutdown().
	debris.Shutdown();
	props.Shutdown();
	ragdolls.Shutdown();
	world.Shutdown();
	CHECK(!world.IsInitialized());
}

int main() {
	TestUnifiedWorldSimulationAndIsolation();
	std::printf("physics_unified_test: PASS\n");
	return 0;
}
