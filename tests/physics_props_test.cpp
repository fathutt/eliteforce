// PHY-05: Unit tests for opt-in decorative JoltPhysics PropWorld
// (Force Push/Pull impulses, radial explosions, Euler<->quat roundtrip, single-owner tracking).

#include "asset/dfw.h"
#include "physics/prop_world.h"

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

static void TestQuakeAnglesRoundtrip() {
	const float inAng[3] = {15.0f, 45.0f, -20.0f};
	float q[4] = {};
	QuakeAnglesToQuat(inAng, q);
	float outAng[3] = {};
	QuatToQuakeAngles(q, outAng);
	CHECK(std::fabs(outAng[0] - inAng[0]) < 0.25f);
	CHECK(std::fabs(outAng[1] - inAng[1]) < 0.25f);
	CHECK(std::fabs(outAng[2] - inAng[2]) < 0.25f);
}

static void TestForcePushPullAndExplosion() {
	PropWorld pw;
	CHECK(pw.Init(64));
	CHECK(pw.LoadLevelColMeshes({MakeFloorMesh()}));

	PropDesc d;
	d.entityNum = 42;
	d.origin[0] = 120.0f;
	d.origin[1] = 0.0f;
	d.origin[2] = 14.0f;
	d.halfExtents[0] = 12.0f;
	d.halfExtents[1] = 12.0f;
	d.halfExtents[2] = 12.0f;
	CHECK(pw.RegisterProp(d));
	CHECK(pw.IsOwned(42));
	CHECK(!pw.IsOwned(43));
	CHECK(pw.PropCount() == 1);

	// Settle on floor first.
	for (int i = 0; i < 30; ++i) {
		pw.Step(1.0f / 60.0f);
	}
	PropPose before{};
	CHECK(pw.ReadPose(42, before));

	// Force Push along +X from origin (0,0,16).
	const float caster[3] = {0.0f, 0.0f, 16.0f};
	const float fwd[3] = {1.0f, 0.0f, 0.0f};
	CHECK(pw.ApplyForcePushPull(caster, fwd, 400.0f, 0.4f, 420.0f, false) == 1);
	for (int i = 0; i < 45; ++i) {
		pw.Step(1.0f / 60.0f);
	}
	PropPose afterPush{};
	CHECK(pw.ReadPose(42, afterPush));
	CHECK(afterPush.origin[0] > before.origin[0] + 60.0f);
	CHECK(afterPush.origin[2] >= 6.0f);

	// Force Pull back toward caster.
	const float pushedX = afterPush.origin[0];
	CHECK(pw.ApplyForcePushPull(caster, fwd, 600.0f, 0.4f, 520.0f, true) == 1);
	for (int i = 0; i < 35; ++i) {
		pw.Step(1.0f / 60.0f);
	}
	PropPose afterPull{};
	CHECK(pw.ReadPose(42, afterPull));
	CHECK(afterPull.origin[0] < pushedX - 40.0f);

	// Explosion slightly behind prop pushes it away and lifts it off the floor.
	const float blast[3] = {afterPull.origin[0] - 24.0f, afterPull.origin[1], 4.0f};
	const float preBlastZ = afterPull.origin[2];
	CHECK(pw.ApplyExplosion(blast, 200.0f, 100.0f) == 1);
	for (int i = 0; i < 12; ++i) {
		pw.Step(1.0f / 60.0f);
	}
	PropPose afterBlast{};
	CHECK(pw.ReadPose(42, afterBlast));
	CHECK(afterBlast.origin[2] > preBlastZ + 8.0f);

	// Unregister releases single-owner tracking.
	pw.UnregisterProp(42);
	CHECK(!pw.IsOwned(42));
	CHECK(pw.PropCount() == 0);
}

int main() {
	TestQuakeAnglesRoundtrip();
	TestForcePushPullAndExplosion();
	std::printf("physics_props_test: PASS\n");
	return 0;
}
