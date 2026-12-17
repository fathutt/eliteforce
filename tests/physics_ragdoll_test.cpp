// PHY-04: Unit tests for client-side cosmetic JoltPhysics RagdollSystem on .dfo skeletons
// (humanoid limb resolution, floor collision, death impulse, joint integrity, unsimulated
// child bone propagation, cap eviction, and non-humanoid safe rejection).

#include "asset/dfo_anim.h"
#include "asset/dfw.h"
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
	dfo.nodes.push_back(MakeNode("model_root",   -1,  0.0f,  0.0f,   0.0f)); // 0
	dfo.nodes.push_back(MakeNode("Hips",          0,  0.0f,  0.0f,  36.0f)); // 1
	dfo.nodes.push_back(MakeNode("Spine",         1,  0.0f,  0.0f,   6.0f)); // 2
	dfo.nodes.push_back(MakeNode("Spine2",        2,  0.0f,  0.0f,  10.0f)); // 3
	dfo.nodes.push_back(MakeNode("Neck",          3,  0.0f,  0.0f,   8.0f)); // 4
	dfo.nodes.push_back(MakeNode("Head",          4,  0.0f,  0.0f,   5.0f)); // 5
	dfo.nodes.push_back(MakeNode("LeftArm",       3,  0.0f,  8.0f,   6.0f)); // 6
	dfo.nodes.push_back(MakeNode("LeftForeArm",   6,  0.0f, 11.0f,   0.0f)); // 7
	dfo.nodes.push_back(MakeNode("LeftHand",      7,  0.0f, 10.0f,   0.0f)); // 8
	dfo.nodes.push_back(MakeNode("RightArm",      3,  0.0f, -8.0f,   6.0f)); // 9
	dfo.nodes.push_back(MakeNode("RightForeArm",  9,  0.0f,-11.0f,   0.0f)); // 10
	dfo.nodes.push_back(MakeNode("RightHand",    10,  0.0f,-10.0f,   0.0f)); // 11
	dfo.nodes.push_back(MakeNode("LeftUpLeg",     1,  0.0f,  4.5f,  -2.0f)); // 12
	dfo.nodes.push_back(MakeNode("LeftLeg",      12,  0.0f,  0.0f, -16.0f)); // 13
	dfo.nodes.push_back(MakeNode("LeftFoot",     13,  0.0f,  0.0f, -15.0f)); // 14
	dfo.nodes.push_back(MakeNode("RightUpLeg",    1,  0.0f, -4.5f,  -2.0f)); // 15
	dfo.nodes.push_back(MakeNode("RightLeg",     15,  0.0f,  0.0f, -16.0f)); // 16
	dfo.nodes.push_back(MakeNode("RightFoot",    16,  0.0f,  0.0f, -15.0f)); // 17
	dfo.nodes.push_back(MakeNode("ltail",        12, -1.0f,  2.0f,  -8.0f)); // 18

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

static float BoneDist(const std::vector<dfo_anim::Mat3x4>& mats, size_t a, size_t b) {
	const float dx = mats[b].m[3] - mats[a].m[3];
	const float dy = mats[b].m[7] - mats[a].m[7];
	const float dz = mats[b].m[11] - mats[a].m[11];
	return std::sqrt(dx * dx + dy * dy + dz * dz);
}

static void TestHumanoidRagdollCollapseAndPropagation() {
	dfo_anim::Skeleton skel = BuildHumanoidSkeleton();
	std::vector<dfo_anim::BonePose> local;
	std::vector<dfo_anim::Mat3x4> restWorld;
	dfo_anim::FillRestPose(skel, local);
	dfo_anim::ComputeWorldMatrices(skel, local, restWorld);

	RagdollSystem sys;
	CHECK(sys.Init(4));
	CHECK(sys.LoadLevelColMeshes({MakeFloorMesh()}));

	RagdollSpawnDesc desc;
	desc.entityNum = 7;
	desc.entityOrigin[2] = 24.0f;
	desc.deathImpulse[0] = 180.0f;
	desc.deathImpulse[2] = 40.0f;
	desc.hitPointWorld[0] = 0.0f;
	desc.hitPointWorld[1] = 0.0f;
	desc.hitPointWorld[2] = 76.0f; // chest hit
	desc.hasHitPoint = true;

	CHECK(sys.SpawnRagdoll(desc, skel, restWorld));
	CHECK(sys.HasRagdoll(7));
	CHECK(sys.ActiveCount() == 1);

	const float restArmLen = BoneDist(restWorld, 6, 7);
	const float restHandLen = BoneDist(restWorld, 7, 8);
	const float restLegLen = BoneDist(restWorld, 12, 13);

	std::vector<dfo_anim::Mat3x4> posed;
	for (int i = 0; i < 180; ++i) {
		sys.Step(1.0f / 60.0f);
	}

	CHECK(sys.ReadModelBoneMatrices(7, desc.entityOrigin, desc.entityAxis, skel, posed));
	CHECK(posed.size() == skel.BoneCount());

	// Hips dropped from z = 36 (world 60) down toward floor z = -24 (world 0), without tunneling below floor.
	const float hipsWorldZ = desc.entityOrigin[2] + posed[1].m[11];
	CHECK(hipsWorldZ > -2.0f && hipsWorldZ < 24.0f);
	// Knockback impulse pushed body along +X.
	CHECK(posed[3].m[3] > 8.0f);
	// Joints stayed intact (no exploded limbs) and unsimulated LeftHand stayed attached to LeftForeArm.
	CHECK(std::fabs(BoneDist(posed, 6, 7) - restArmLen) < 3.5f);
	CHECK(std::fabs(BoneDist(posed, 7, 8) - restHandLen) < 0.25f);
	CHECK(std::fabs(BoneDist(posed, 12, 13) - restLegLen) < 3.5f);

	// Cap eviction test: spawn 4 more ragdolls with maxRagdolls = 4.
	for (int id = 10; id < 14; ++id) {
		RagdollSpawnDesc d2 = desc;
		d2.entityNum = id;
		d2.entityOrigin[0] = static_cast<float>((id - 10) * 64);
		CHECK(sys.SpawnRagdoll(d2, skel, restWorld));
	}
	CHECK(sys.ActiveCount() == 4);
	CHECK(!sys.HasRagdoll(7)); // Oldest evicted

	sys.ClearRagdolls();
	CHECK(sys.ActiveCount() == 0);
}

static void TestNonHumanoidRejectedCleanly() {
	Df2Dfo dfo;
	dfo.nodes.push_back(MakeNode("droid_root", -1, 0, 0, 0));
	dfo.nodes.push_back(MakeNode("droid_eye",   0, 0, 0, 8));
	dfo_anim::Skeleton skel;
	dfo_df3::Extension ext;
	std::string err;
	CHECK(dfo_anim::Skeleton::FromDfo(dfo, ext, skel, err));

	std::vector<dfo_anim::BonePose> local;
	std::vector<dfo_anim::Mat3x4> restWorld;
	dfo_anim::FillRestPose(skel, local);
	dfo_anim::ComputeWorldMatrices(skel, local, restWorld);

	RagdollSystem sys;
	CHECK(sys.Init(4));
	RagdollSpawnDesc desc;
	desc.entityNum = 99;
	CHECK(!sys.SpawnRagdoll(desc, skel, restWorld));
	CHECK(sys.ActiveCount() == 0);
}

int main() {
	TestHumanoidRagdollCollapseAndPropagation();
	TestNonHumanoidRejectedCleanly();
	std::printf("physics_ragdoll_test: PASS\n");
	return 0;
}
