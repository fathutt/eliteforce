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

static DfoNode MakeNode(const char* name, int32_t parent, float tx, float ty, float tz) {
	DfoNode n;
	n.name = name;
	n.parent = parent;
	n.t[0] = tx; n.t[1] = ty; n.t[2] = tz;
	return n;
}

static dfo_anim::Skeleton BuildHumanoidSkeleton() {
	DfoAsset dfo;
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

static void TestScaledCharacterAndBridgeBones() {
	dfo_anim::Skeleton skel = BuildHumanoidSkeleton();
	std::vector<dfo_anim::BonePose> local;
	std::vector<dfo_anim::Mat3x4> restWorld;
	dfo_anim::FillRestPose(skel, local);
	dfo_anim::ComputeWorldMatrices(skel, local, restWorld);

	RagdollSystem sys;
	CHECK(sys.Init(4));
	CHECK(sys.LoadLevelColMeshes({MakeFloorMesh()}));

	RagdollSpawnDesc desc;
	desc.entityNum = 12;
	desc.entityOrigin[2] = 24.0f;
	desc.entityScale[0] = 0.64f;
	desc.entityScale[1] = 0.64f;
	desc.entityScale[2] = 0.64f;
	desc.deathImpulse[0] = 120.0f;

	CHECK(sys.SpawnRagdoll(desc, skel, restWorld));

	const float restHipsToChest = BoneDist(restWorld, 1, 3);
	const float restSpineToChest = BoneDist(restWorld, 2, 3);

	for (int i = 0; i < 120; ++i) {
		sys.Step(1.0f / 60.0f);
	}

	std::vector<dfo_anim::Mat3x4> posed;
	CHECK(sys.ReadModelBoneMatrices(12, desc.entityOrigin, desc.entityAxis, skel, posed, desc.entityScale));

	// Model-space limb lengths must remain intact (not shrunk or crumpled to 0.64x or 1.56x).
	const float posedHipsToChest = BoneDist(posed, 1, 3);
	CHECK(std::fabs(posedHipsToChest - restHipsToChest) < 4.0f);

	// Intermediate bridge bone Spine (2) must remain smoothly between Hips (1) and Spine2 (3)
	// rather than detaching/pinching at the waist.
	const float posedSpineToChest = BoneDist(posed, 2, 3);
	CHECK(std::fabs(posedSpineToChest - restSpineToChest) < 3.0f);

	// Scaled floor height: Hips at 36 * 0.64 = 23 u above origin drops cleanly onto floor z=0.
	const float hipsWorldZ = desc.entityOrigin[2] + posed[1].m[11] * desc.entityScale[2];
	CHECK(hipsWorldZ > -2.0f && hipsWorldZ < 20.0f);
}

static void TestNonHumanoidRejectedCleanly() {
	DfoAsset dfo;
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

static dfo_anim::Skeleton BuildEf2Bip01Skeleton(bool includeSpine2) {
	DfoAsset dfo;
	dfo.nodes.push_back(MakeNode("origin",           -1,  0.0f,  0.0f,   0.0f)); // 0
	dfo.nodes.push_back(MakeNode("Bip01",             0,  0.0f,  0.0f,   0.0f)); // 1
	dfo.nodes.push_back(MakeNode("Bip01 Pelvis",      1,  0.0f,  0.0f,  36.0f)); // 2
	dfo.nodes.push_back(MakeNode("Bip01 Spine",       2,  0.0f,  0.0f,   5.0f)); // 3
	dfo.nodes.push_back(MakeNode("Bip01 Spine1",      3,  0.0f,  0.0f,   5.0f)); // 4
	int chestIdx = 4;
	if (includeSpine2) {
		dfo.nodes.push_back(MakeNode("Bip01 Spine2",  4,  0.0f,  0.0f,   6.0f)); // 5
		chestIdx = 5;
	}
	const int neckIdx = static_cast<int>(dfo.nodes.size());
	dfo.nodes.push_back(MakeNode("Bip01 Neck",   chestIdx, 0.0f,  0.0f,   6.0f));
	dfo.nodes.push_back(MakeNode("Bip01 Head",    neckIdx, 0.0f,  0.0f,   5.0f));
	const int lClav = static_cast<int>(dfo.nodes.size());
	dfo.nodes.push_back(MakeNode("Bip01 L Clavicle", chestIdx, 0.0f,  3.0f,  4.0f));
	dfo.nodes.push_back(MakeNode("Bip01 L UpperArm", lClav,    0.0f,  5.0f,  0.0f));
	dfo.nodes.push_back(MakeNode("Bip01 L Forearm",  lClav+1,  0.0f, 11.0f,  0.0f));
	dfo.nodes.push_back(MakeNode("Bip01 L Hand",     lClav+2,  0.0f, 10.0f,  0.0f));
	const int rClav = static_cast<int>(dfo.nodes.size());
	dfo.nodes.push_back(MakeNode("Bip01 R Clavicle", chestIdx, 0.0f, -3.0f,  4.0f));
	dfo.nodes.push_back(MakeNode("Bip01 R UpperArm", rClav,    0.0f, -5.0f,  0.0f));
	dfo.nodes.push_back(MakeNode("Bip01 R Forearm",  rClav+1,  0.0f,-11.0f,  0.0f));
	dfo.nodes.push_back(MakeNode("Bip01 R Hand",     rClav+2,  0.0f,-10.0f,  0.0f));
	const int lThigh = static_cast<int>(dfo.nodes.size());
	dfo.nodes.push_back(MakeNode("Bip01 L Thigh",    2,        0.0f,  4.5f, -2.0f));
	dfo.nodes.push_back(MakeNode("Bip01 L Calf",     lThigh,   0.0f,  0.0f,-16.0f));
	dfo.nodes.push_back(MakeNode("Bip01 L Foot",     lThigh+1, 0.0f,  0.0f,-15.0f));
	const int rThigh = static_cast<int>(dfo.nodes.size());
	dfo.nodes.push_back(MakeNode("Bip01 R Thigh",    2,        0.0f, -4.5f, -2.0f));
	dfo.nodes.push_back(MakeNode("Bip01 R Calf",     rThigh,   0.0f,  0.0f,-16.0f));
	dfo.nodes.push_back(MakeNode("Bip01 R Foot",     rThigh+1, 0.0f,  0.0f,-15.0f));

	dfo_anim::Skeleton skel;
	dfo_df3::Extension ext;
	std::string err;
	CHECK(dfo_anim::Skeleton::FromDfo(dfo, ext, skel, err));

	// Populate column-major inverse bind matrices from rest world matrices.
	std::vector<dfo_anim::BonePose> local;
	std::vector<dfo_anim::Mat3x4> restWorld;
	dfo_anim::FillRestPose(skel, local);
	dfo_anim::ComputeWorldMatrices(skel, local, restWorld);
	skel.inverseBindMatrices.resize(skel.BoneCount() * 16u, 0.0f);
	for (size_t i = 0; i < skel.BoneCount(); ++i) {
		const dfo_anim::Mat3x4& w = restWorld[i];
		float* ibm = &skel.inverseBindMatrices[i * 16u];
		// Transpose of rotation (pure translation rest bones have identity rotation).
		ibm[0] = w.m[0]; ibm[1] = w.m[1]; ibm[2]  = w.m[2];  ibm[3]  = 0.0f;
		ibm[4] = w.m[4]; ibm[5] = w.m[5]; ibm[6]  = w.m[6];  ibm[7]  = 0.0f;
		ibm[8] = w.m[8]; ibm[9] = w.m[9]; ibm[10] = w.m[10]; ibm[11] = 0.0f;
		const float tx = w.m[3], ty = w.m[7], tz = w.m[11];
		ibm[12] = -(ibm[0] * tx + ibm[4] * ty + ibm[8]  * tz);
		ibm[13] = -(ibm[1] * tx + ibm[5] * ty + ibm[9]  * tz);
		ibm[14] = -(ibm[2] * tx + ibm[6] * ty + ibm[10] * tz);
		ibm[15] = 1.0f;
	}
	return skel;
}

static void TestEf2Bip01RagdollCollapseAndSkinning() {
	dfo_anim::Skeleton skel = BuildEf2Bip01Skeleton(true);
	std::vector<dfo_anim::BonePose> local;
	std::vector<dfo_anim::Mat3x4> restWorld;
	dfo_anim::FillRestPose(skel, local);
	dfo_anim::ComputeWorldMatrices(skel, local, restWorld);

	std::vector<dfo_anim::Mat3x4> restSkin;
	dfo_anim::ComputeSkinMatrices(skel, restWorld, restSkin);
	CHECK(restSkin.size() == skel.BoneCount());
	const int pelvisIdx = skel.FindBone("Bip01 Pelvis");
	const int lArmIdx = skel.FindBone("Bip01 L UpperArm");
	const int lForearmIdx = skel.FindBone("Bip01 L Forearm");
	const int lHandIdx = skel.FindBone("Bip01 L Hand");
	CHECK(pelvisIdx >= 0 && lArmIdx >= 0 && lForearmIdx >= 0 && lHandIdx >= 0);
	CHECK(std::fabs(restSkin[static_cast<size_t>(pelvisIdx)].m[0] - 1.0f) < 1e-4f);
	CHECK(std::fabs(restSkin[static_cast<size_t>(pelvisIdx)].m[11]) < 1e-4f);

	RagdollSystem sys;
	CHECK(sys.Init(4));
	CHECK(sys.LoadLevelColMeshes({MakeFloorMesh()}));

	RagdollSpawnDesc desc;
	desc.entityNum = 12;
	desc.entityOrigin[2] = 24.0f;
	desc.deathImpulse[0] = 160.0f;
	desc.deathImpulse[2] = 30.0f;
	desc.hasHitPoint = false;

	CHECK(sys.SpawnRagdoll(desc, skel, restWorld));
	CHECK(sys.HasRagdoll(12));
	CHECK(!sys.HasFallbackBody(12));

	const float restArmLen = BoneDist(restWorld, static_cast<size_t>(lArmIdx), static_cast<size_t>(lForearmIdx));
	const float restHandLen = BoneDist(restWorld, static_cast<size_t>(lForearmIdx), static_cast<size_t>(lHandIdx));

	for (int i = 0; i < 180; ++i) {
		sys.Step(1.0f / 60.0f);
	}

	std::vector<dfo_anim::Mat3x4> posed;
	CHECK(sys.ReadModelBoneMatrices(12, desc.entityOrigin, desc.entityAxis, skel, posed));
	const float pelvisWorldZ = desc.entityOrigin[2] + posed[static_cast<size_t>(pelvisIdx)].m[11];
	CHECK(pelvisWorldZ > -2.0f && pelvisWorldZ < 24.0f);
	CHECK(posed[static_cast<size_t>(pelvisIdx)].m[3] > 6.0f);
	CHECK(std::fabs(BoneDist(posed, static_cast<size_t>(lArmIdx), static_cast<size_t>(lForearmIdx)) - restArmLen) < 3.5f);
	CHECK(std::fabs(BoneDist(posed, static_cast<size_t>(lForearmIdx), static_cast<size_t>(lHandIdx)) - restHandLen) < 0.25f);

	std::vector<dfo_anim::Mat3x4> skinMats;
	dfo_anim::ComputeSkinMatrices(skel, posed, skinMats);
	CHECK(skinMats.size() == skel.BoneCount());
	for (const dfo_anim::Mat3x4& sm : skinMats) {
		for (float v : sm.m) {
			CHECK(std::isfinite(v));
		}
	}
	// Pelvis skin matrix moved significantly from rest identity.
	const float pelvisSkinShift = std::fabs(skinMats[static_cast<size_t>(pelvisIdx)].m[3]) +
	                              std::fabs(skinMats[static_cast<size_t>(pelvisIdx)].m[11]);
	CHECK(pelvisSkinShift > 10.0f);
}

static void TestEf2CommanderSpine1Alias() {
	dfo_anim::Skeleton skel = BuildEf2Bip01Skeleton(false);
	std::vector<dfo_anim::BonePose> local;
	std::vector<dfo_anim::Mat3x4> restWorld;
	dfo_anim::FillRestPose(skel, local);
	dfo_anim::ComputeWorldMatrices(skel, local, restWorld);

	RagdollSystem sys;
	CHECK(sys.Init(4));
	CHECK(sys.LoadLevelColMeshes({MakeFloorMesh()}));

	RagdollSpawnDesc desc;
	desc.entityNum = 15;
	desc.entityOrigin[2] = 16.0f;
	CHECK(sys.SpawnRagdoll(desc, skel, restWorld));
	CHECK(sys.HasRagdoll(15));
}

static void TestEf1TagOnlyRigidCapsuleFallback() {
	DfoAsset dfo;
	dfo.nodes.push_back(MakeNode("l_0",       -1, 0, 0, 0));
	dfo.nodes.push_back(MakeNode("l_1",        0, 0, 0, 8));
	dfo.nodes.push_back(MakeNode("l_2",        1, 0, 0, 8));
	dfo.nodes.push_back(MakeNode("l_3",        2, 0, 0, 8));
	dfo.nodes.push_back(MakeNode("u_0",        3, 0, 0, 8));
	dfo.nodes.push_back(MakeNode("u_1",        4, 0, 0, 8));
	dfo.nodes.push_back(MakeNode("u_2",        5, 0, 0, 8));
	dfo.nodes.push_back(MakeNode("u_3",        6, 0, 0, 8));
	dfo.nodes.push_back(MakeNode("head_root",  7, 0, 0, 8));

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
	CHECK(sys.LoadLevelColMeshes({MakeFloorMesh()}));

	RagdollSpawnDesc desc;
	desc.entityNum = 21;
	desc.entityOrigin[2] = 24.0f;
	desc.deathImpulse[0] = 120.0f;

	// Tag-only EF1 model (< 5 humanoid limb bones) must reject skeletal ragdoll cleanly.
	CHECK(!sys.SpawnRagdoll(desc, skel, restWorld));
	CHECK(sys.ActiveCount() == 0);

	// Rigid capsule fallback spawns, tumbles onto the floor, and returns valid transform.
	CHECK(sys.SpawnRigidCapsuleFallback(desc, 68.0f, 14.0f));
	CHECK(sys.HasRagdoll(21));
	CHECK(sys.HasFallbackBody(21));
	CHECK(sys.ActiveCount() == 1);

	for (int i = 0; i < 180; ++i) {
		sys.Step(1.0f / 60.0f);
	}

	float outOrg[3] = { 0.0f, 0.0f, 0.0f };
	float outAxis[9] = { 0 };
	CHECK(sys.ReadFallbackTransform(21, outOrg, outAxis));
	for (float v : outOrg) {
		CHECK(std::isfinite(v));
	}
	for (float v : outAxis) {
		CHECK(std::isfinite(v));
	}
	// Capsule moved forward from impulse, settled near floor, and tipped over from upright.
	CHECK(outOrg[0] > 6.0f);
	CHECK(outOrg[2] > -24.0f && outOrg[2] < 24.0f);
	CHECK(std::fabs(outAxis[8]) < 0.5f); // entity +Z tilted away from vertical (0,0,1)
	const float fwdLenSq = outAxis[0] * outAxis[0] + outAxis[1] * outAxis[1] + outAxis[2] * outAxis[2];
	const float upLenSq  = outAxis[6] * outAxis[6] + outAxis[7] * outAxis[7] + outAxis[8] * outAxis[8];
	CHECK(std::fabs(fwdLenSq - 1.0f) < 1e-3f);
	CHECK(std::fabs(upLenSq - 1.0f) < 1e-3f);

	sys.DestroyRagdoll(21);
	CHECK(!sys.HasRagdoll(21));
	CHECK(!sys.HasFallbackBody(21));
	CHECK(sys.ActiveCount() == 0);
}

int main() {
	TestHumanoidRagdollCollapseAndPropagation();
	TestScaledCharacterAndBridgeBones();
	TestNonHumanoidRejectedCleanly();
	TestEf2Bip01RagdollCollapseAndSkinning();
	TestEf2CommanderSpine1Alias();
	TestEf1TagOnlyRigidCapsuleFallback();
	std::printf("physics_ragdoll_test: PASS\n");
	return 0;
}
