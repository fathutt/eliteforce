// PHY-10: Unit tests for client-side spring/Verlet secondary bone solver
// (ltail/rtail auto-discovery, multi-bone cloak chains, entity inertia lag,
// capsule push-out, teleport guard, and framerate independence).

#include "asset/dfo_anim.h"
#include "asset/dfo_spring.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace dfo_anim;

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

static Skeleton BuildTestHumanoidWithCloak() {
	Df2Dfo dfo;
	dfo.nodes.push_back(MakeNode("model_root", -1, 0.0f, 0.0f, 0.0f));     // 0
	dfo.nodes.push_back(MakeNode("Hips",        0, 0.0f, 0.0f, 36.0f));    // 1
	dfo.nodes.push_back(MakeNode("Spine2",      1, 0.0f, 0.0f, 16.0f));    // 2
	dfo.nodes.push_back(MakeNode("Head",        2, 0.0f, 0.0f, 12.0f));    // 3
	dfo.nodes.push_back(MakeNode("LeftUpLeg",   1, 0.0f, 4.5f, -2.0f));    // 4
	dfo.nodes.push_back(MakeNode("LeftLeg",     4, 0.0f, 0.0f, -16.0f));   // 5
	dfo.nodes.push_back(MakeNode("RightUpLeg",  1, 0.0f, -4.5f, -2.0f));   // 6
	dfo.nodes.push_back(MakeNode("RightLeg",    6, 0.0f, 0.0f, -16.0f));   // 7
	dfo.nodes.push_back(MakeNode("ltail",       4, -2.0f, 2.0f, -6.0f));   // 8
	dfo.nodes.push_back(MakeNode("rtail",       6, -2.0f, -2.0f, -6.0f));  // 9
	dfo.nodes.push_back(MakeNode("cloak_01",    2, -8.0f, 0.0f, -2.0f));   // 10
	dfo.nodes.push_back(MakeNode("cloak_02",   10, -2.0f, 0.0f, -10.0f));  // 11
	dfo.nodes.push_back(MakeNode("cloak_03",   11, -2.0f, 0.0f, -10.0f));  // 12

	Skeleton skel;
	dfo_df3::Extension ext;
	std::string err;
	CHECK(Skeleton::FromDfo(dfo, ext, skel, err));
	return skel;
}

static void TestDiscoveryInertiaAndTeleportGuard() {
	Skeleton skel = BuildTestHumanoidWithCloak();
	SpringBoneSolver solver;
	solver.Init(skel);

	// 3 chains: ltail, rtail, cloak_01..03; 4 body colliders: torso, L/R thighs, head.
	CHECK(solver.HasChains());
	CHECK(solver.ChainCount() == 3);
	CHECK(solver.ColliderCount() == 4);

	std::vector<BonePose> local;
	std::vector<Mat3x4> world;
	FillRestPose(skel, local);
	ComputeWorldMatrices(skel, local, world);

	const float identityAxis[9] = { 1, 0, 0,  0, 1, 0,  0, 0, 1 };
	float origin[3] = { 0.0f, 0.0f, 0.0f };

	// Initial snap establishes rest positions.
	solver.Step(skel, world, 1.0f / 60.0f, origin, identityAxis, true);
	const float restCloak3X = world[12].m[3];
	const float restCloak3Z = world[12].m[11];

	// Move character forward (+X) at 240 u/s for 0.35s: cloak should trail backward (-X).
	for (int i = 0; i < 21; ++i) {
		ComputeWorldMatrices(skel, local, world);
		origin[0] += 4.0f;
		solver.Step(skel, world, 1.0f / 60.0f, origin, identityAxis, false);
	}
	const float movingCloak3X = world[12].m[3];
	CHECK(movingCloak3X < restCloak3X - 1.5f);

	// Segment lengths between cloak_01 -> cloak_02 -> cloak_03 must stay intact.
	auto distBones = [&](size_t a, size_t b) {
		const float dx = world[b].m[3] - world[a].m[3];
		const float dy = world[b].m[7] - world[a].m[7];
		const float dz = world[b].m[11] - world[a].m[11];
		return std::sqrt(dx * dx + dy * dy + dz * dz);
	};
	const float expectedSeg = std::sqrt(2.0f * 2.0f + 10.0f * 10.0f);
	CHECK(std::fabs(distBones(10, 11) - expectedSeg) < 0.25f);
	CHECK(std::fabs(distBones(11, 12) - expectedSeg) < 0.25f);

	// Teleport 500 units: teleport guard must snap cleanly back to rest pose.
	ComputeWorldMatrices(skel, local, world);
	origin[0] += 500.0f;
	solver.Step(skel, world, 1.0f / 60.0f, origin, identityAxis, false);
	CHECK(std::fabs(world[12].m[3] - restCloak3X) < 0.1f);
	CHECK(std::fabs(world[12].m[11] - restCloak3Z) < 0.1f);
}

static void TestFramerateIndependence() {
	Skeleton skel = BuildTestHumanoidWithCloak();
	std::vector<BonePose> local;
	FillRestPose(skel, local);
	const float axis[9] = { 1, 0, 0,  0, 1, 0,  0, 0, 1 };

	auto runAtHz = [&](int hz) -> float {
		SpringBoneSolver s;
		s.Init(skel);
		std::vector<Mat3x4> w;
		float org[3] = { 0.0f, 0.0f, 0.0f };
		ComputeWorldMatrices(skel, local, w);
		s.Step(skel, w, 1.0f / hz, org, axis, true);
		const int steps = hz / 2; // 0.5 seconds
		for (int i = 0; i < steps; ++i) {
			ComputeWorldMatrices(skel, local, w);
			org[0] += 240.0f / static_cast<float>(hz);
			s.Step(skel, w, 1.0f / static_cast<float>(hz), org, axis, false);
		}
		return w[12].m[3];
	};

	const float x60 = runAtHz(60);
	const float x120 = runAtHz(120);
	CHECK(std::fabs(x60 - x120) < 0.35f);
}

int main() {
	TestDiscoveryInertiaAndTeleportGuard();
	TestFramerateIndependence();
	std::printf("dfo_spring_test: PASS\n");
	return 0;
}
