// PHY-07: Unit tests for loading dfw::ColMesh and dfw::CollisionData into JoltPhysics.

#include "asset/dfw.h"
#include "physics/physics_colmesh.h"
#include "physics/physics_world.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace df3::physics;

#define CHECK(cond)                                                             \
	do {                                                                        \
		if (!(cond)) {                                                          \
			std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
			std::exit(1);                                                       \
		}                                                                       \
	} while (0)

// Append a quad in Q3 CW winding (viewed from the outward normal side).
static void PushQuadCW(dfw::ColMesh& cm,
                       const float p0[3],
                       const float p1[3],
                       const float p2[3],
                       const float p3[3]) {
	const uint32_t base = static_cast<uint32_t>(cm.vertices.size() / 3);
	const float* pts[4] = {p0, p1, p2, p3};
	for (const float* p : pts) {
		cm.vertices.push_back(p[0]);
		cm.vertices.push_back(p[1]);
		cm.vertices.push_back(p[2]);
	}
	// Q3 CW winding: (0, 2, 1) and (0, 3, 2) when p0->p1->p2->p3 is CCW from outside.
	cm.indices.push_back(base + 0);
	cm.indices.push_back(base + 2);
	cm.indices.push_back(base + 1);
	cm.indices.push_back(base + 0);
	cm.indices.push_back(base + 3);
	cm.indices.push_back(base + 2);
}

static dfw::ColMesh MakeFloorAndWallColMesh() {
	dfw::ColMesh cm;
	cm.contentFlags = dfw::kContentSolid;
	cm.surfaceFlags = 0;
	cm.materialIdx = 0;
	cm.mins[0] = -256.0f; cm.mins[1] = -256.0f; cm.mins[2] = 0.0f;
	cm.maxs[0] =  256.0f; cm.maxs[1] =  256.0f; cm.maxs[2] = 256.0f;

	// Floor at z = 0, outward normal +Z: CCW from +Z is (-x,-y)->(+x,-y)->(+x,+y)->(-x,+y).
	const float f0[3] = {-256.0f, -256.0f, 0.0f};
	const float f1[3] = { 256.0f, -256.0f, 0.0f};
	const float f2[3] = { 256.0f,  256.0f, 0.0f};
	const float f3[3] = {-256.0f,  256.0f, 0.0f};
	PushQuadCW(cm, f0, f1, f2, f3);

	// Wall at x = +128, outward normal -X (facing into room):
	// CCW from -X is (128,+256,0)->(128,-256,0)->(128,-256,256)->(128,+256,256).
	const float w0[3] = {128.0f,  256.0f,   0.0f};
	const float w1[3] = {128.0f, -256.0f,   0.0f};
	const float w2[3] = {128.0f, -256.0f, 256.0f};
	const float w3[3] = {128.0f,  256.0f, 256.0f};
	PushQuadCW(cm, w0, w1, w2, w3);

	return cm;
}

static void TestColMeshFloorWallAndFiltering() {
	std::vector<dfw::ColMesh> meshes;
	meshes.push_back(MakeFloorAndWallColMesh());

	// Add a sky ColMesh at z = 60 that MUST be ignored.
	dfw::ColMesh sky = MakeFloorAndWallColMesh();
	sky.surfaceFlags = dfw::kSurfSky;
	for (size_t i = 2; i < sky.vertices.size(); i += 3) {
		sky.vertices[i] += 60.0f;
	}
	meshes.push_back(sky);

	// Add a non-solid trigger ColMesh at z = 80 that MUST be ignored.
	dfw::ColMesh nonsolid = MakeFloorAndWallColMesh();
	nonsolid.contentFlags = dfw::kContentTrigger;
	for (size_t i = 2; i < nonsolid.vertices.size(); i += 3) {
		nonsolid.vertices[i] += 80.0f;
	}
	meshes.push_back(nonsolid);

	PhysicsWorld world;
	CHECK(world.Init());

	ColMeshLoadStats stats{};
	CHECK(LoadColMeshes(world, meshes, &stats));
	CHECK(stats.colMeshCount == 1);
	CHECK(stats.triangleCount == 4);
	CHECK(stats.staticBodyCount == 1);

	// Raycast downward from z = 120 should pass right through sky/trigger and hit z = 0.
	const float rOrg[3] = {0.0f, 0.0f, 120.0f};
	const float rDir[3] = {0.0f, 0.0f, -1.0f};
	RaycastHit hit{};
	CHECK(world.Raycast(rOrg, rDir, 200.0f, hit));
	CHECK(std::fabs(hit.position[2] - 0.0f) < 0.5f);
	CHECK(hit.normal[2] > 0.99f);

	// Shoot a dynamic box horizontally toward the +X wall at x = 128; it must bounce back and land on floor z = 0.
	BodyDesc desc;
	desc.position[0] = 64.0f;
	desc.position[1] = 0.0f;
	desc.position[2] = 64.0f;
	desc.linearVelocity[0] = 450.0f;
	desc.layer = Layer::Debris;
	desc.material.restitution = 0.5f;
	const float half[3] = {4.0f, 4.0f, 4.0f};
	BodyId box = world.CreateDynamicBox(half, desc);
	CHECK(box != kInvalidBodyId);

	bool bouncedOffWall = false;
	for (int i = 0; i < 180; ++i) {
		world.Step(1.0f / 60.0f);
		BodyState st{};
		CHECK(world.GetBodyState(box, st));
		CHECK(st.position[0] < 130.0f);
		if (st.linearVelocity[0] < -20.0f) {
			bouncedOffWall = true;
		}
	}
	CHECK(bouncedOffWall);

	BodyState finalState{};
	CHECK(world.GetBodyState(box, finalState));
	CHECK(finalState.position[2] > 2.5f && finalState.position[2] < 6.5f);
}

static void TestDfwRoundtripWithColBrushAndColMesh() {
	dfw::World w;
	dfw::Material mat;
	mat.name = "textures/common/caulk";
	mat.contentFlags = dfw::kContentSolid;
	w.materials.push_back(mat);

	// Model 0: static world containing 1 ColBrush (slab [-200..200, -200..200, -16..0]) and 1 ColMesh.
	dfw::ColPlane planes[6] = {
		{{ 1.0f,  0.0f,  0.0f}, 200.0f},
		{{-1.0f,  0.0f,  0.0f}, 200.0f},
		{{ 0.0f,  1.0f,  0.0f}, 200.0f},
		{{ 0.0f, -1.0f,  0.0f}, 200.0f},
		{{ 0.0f,  0.0f,  1.0f},   0.0f},
		{{ 0.0f,  0.0f, -1.0f},  16.0f},
	};
	for (const auto& p : planes) {
		w.collision.planes.push_back(p);
	}
	for (uint32_t i = 0; i < 6; ++i) {
		dfw::ColBrushSide s;
		s.planeNum = i;
		s.surfaceFlags = 0;
		s.materialIdx = 0;
		w.collision.brushSides.push_back(s);
	}
	dfw::ColBrush brush;
	brush.firstSide = 0;
	brush.sideCount = 6;
	brush.contentFlags = dfw::kContentSolid;
	brush.mins[0] = -200.0f; brush.mins[1] = -200.0f; brush.mins[2] = -16.0f;
	brush.maxs[0] =  200.0f; brush.maxs[1] =  200.0f; brush.maxs[2] =   0.0f;
	w.collision.brushes.push_back(brush);

	// Also add a submodel (Model 1) brush at z = 40 that must NOT be baked into static world.
	dfw::ColPlane subPlanes[6] = {
		{{ 1.0f,  0.0f,  0.0f},  64.0f},
		{{-1.0f,  0.0f,  0.0f},  64.0f},
		{{ 0.0f,  1.0f,  0.0f},  64.0f},
		{{ 0.0f, -1.0f,  0.0f},  64.0f},
		{{ 0.0f,  0.0f,  1.0f},  40.0f},
		{{ 0.0f,  0.0f, -1.0f}, -30.0f},
	};
	const uint32_t subPlaneBase = static_cast<uint32_t>(w.collision.planes.size());
	for (const auto& p : subPlanes) {
		w.collision.planes.push_back(p);
	}
	const uint32_t subSideBase = static_cast<uint32_t>(w.collision.brushSides.size());
	for (uint32_t i = 0; i < 6; ++i) {
		dfw::ColBrushSide s;
		s.planeNum = subPlaneBase + i;
		s.surfaceFlags = 0;
		s.materialIdx = 0;
		w.collision.brushSides.push_back(s);
	}
	dfw::ColBrush subBrush;
	subBrush.firstSide = subSideBase;
	subBrush.sideCount = 6;
	subBrush.contentFlags = dfw::kContentSolid;
	subBrush.mins[0] = -64.0f; subBrush.mins[1] = -64.0f; subBrush.mins[2] = 30.0f;
	subBrush.maxs[0] =  64.0f; subBrush.maxs[1] =  64.0f; subBrush.maxs[2] = 40.0f;
	w.collision.brushes.push_back(subBrush);

	dfw::Model m0;
	m0.firstBrush = 0;
	m0.brushCount = 1;
	m0.firstColMesh = 0;
	m0.colMeshCount = 0;
	m0.contents = dfw::kContentSolid;
	w.models.push_back(m0);

	dfw::Model m1;
	m1.firstBrush = 1;
	m1.brushCount = 1;
	m1.firstColMesh = 0;
	m1.colMeshCount = 0;
	m1.contents = dfw::kContentSolid;
	w.models.push_back(m1);

	std::vector<uint8_t> bytes;
	std::string err;
	CHECK(dfw::WriteBytes(w, bytes, err));

	std::vector<dfw::Model> loadedModels;
	dfw::CollisionData loadedColl;
	CHECK(dfw::ReadCollisionBytes(bytes.data(), bytes.size(), loadedModels, loadedColl, err));
	CHECK(loadedModels.size() == 2);
	CHECK(loadedColl.brushes.size() == 2);

	PhysicsWorld world;
	CHECK(world.Init());
	ColMeshLoadStats stats{};
	CHECK(LoadWorldCollision(world, loadedModels, loadedColl, &stats));
	CHECK(stats.colBrushCount == 1);
	CHECK(stats.triangleCount == 12);

	// Sphere dropped at z = 90 must pass through ignored submodel at z = 40 and land on z = 0.
	BodyDesc desc;
	desc.position[2] = 90.0f;
	desc.layer = Layer::Debris;
	BodyId ball = world.CreateDynamicSphere(6.0f, desc);
	CHECK(ball != kInvalidBodyId);

	for (int i = 0; i < 180; ++i) {
		world.Step(1.0f / 60.0f);
	}
	BodyState st{};
	CHECK(world.GetBodyState(ball, st));
	CHECK(st.position[2] > 4.5f && st.position[2] < 8.5f);
}

int main(int argc, char** argv) {
	TestColMeshFloorWallAndFiltering();
	TestDfwRoundtripWithColBrushAndColMesh();
	for (int i = 1; i < argc; ++i) {
		std::vector<dfw::Model> models;
		dfw::CollisionData coll;
		std::string err;
		CHECK(dfw::ReadCollisionFile(argv[i], models, coll, err));
		PhysicsWorld world;
		CHECK(world.Init());
		ColMeshLoadStats stats{};
		CHECK(LoadWorldCollision(world, models, coll, &stats));
		CHECK(stats.triangleCount > 0);
		world.Step(1.0f / 60.0f);
		std::printf("loaded %s: colMeshes=%u colBrushes=%u verts=%u tris=%u\n",
		            argv[i], stats.colMeshCount, stats.colBrushCount,
		            stats.vertexCount, stats.triangleCount);
	}
	std::printf("physics_colmesh_test: PASS\n");
	return 0;
}
