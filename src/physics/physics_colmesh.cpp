// PHY-07: Convert dfw::ColMesh (and dfw::ColBrush convex hulls when present in
// DFW COLL) into JoltPhysics static MeshShape geometry (no BSP / Bezier patches).

#include "physics/physics_colmesh.h"
#include "physics/physics_world_internal.h"

#include <Jolt/Physics/Collision/Shape/MeshShape.h>

#include <algorithm>
#include <cmath>

namespace df3::physics {

namespace {

// Chunk large stitched maps into multiple MeshShape bodies so no single Jolt
// MeshShape BVH buffer overflows (and broadphase can cull distant chunks).
constexpr size_t kMaxTrisPerStaticBody = 96000;
constexpr size_t kMaxVertsPerStaticBody = 200000;

struct Vec3f {
	float x, y, z;
};

inline Vec3f Sub(const Vec3f& a, const Vec3f& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3f Add(const Vec3f& a, const Vec3f& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3f Scale(const Vec3f& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float Dot(const Vec3f& a, const Vec3f& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3f Cross(const Vec3f& a, const Vec3f& b) {
	return {
		a.y * b.z - a.z * b.y,
		a.z * b.x - a.x * b.z,
		a.x * b.y - a.y * b.x,
	};
}
inline Vec3f Normalize(const Vec3f& v) {
	const float len = std::sqrt(Dot(v, v));
	return len > 1e-8f ? Scale(v, 1.0f / len) : Vec3f{0.0f, 0.0f, 0.0f};
}

inline bool IsFinitePoint(float x, float y, float z) {
	return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) &&
	       std::fabs(x) < 1e6f && std::fabs(y) < 1e6f && std::fabs(z) < 1e6f;
}

// Build a large CCW quad on plane dot(n, p) == d with outward normal n.
std::vector<Vec3f> BaseWindingForPlane(const Vec3f& n, float d) {
	Vec3f up{0.0f, 0.0f, 1.0f};
	if (std::fabs(Dot(n, up)) > 0.9f) {
		up = {1.0f, 0.0f, 0.0f};
	}
	const Vec3f right = Normalize(Cross(up, n));
	const Vec3f fwd = Cross(n, right);

	constexpr float kMaxExtent = 65536.0f;
	const Vec3f org = Scale(n, d);
	const Vec3f rx = Scale(right, kMaxExtent);
	const Vec3f ry = Scale(fwd, kMaxExtent);
	return {
		Sub(Sub(org, rx), ry),
		Sub(Add(org, rx), ry),
		Add(Add(org, rx), ry),
		Add(Sub(org, rx), ry),
	};
}

// Clip convex polygon against half-space dot(n, p) <= d.
void ClipPolygonByPlane(std::vector<Vec3f>& poly, const Vec3f& n, float d) {
	if (poly.size() < 3) {
		poly.clear();
		return;
	}
	constexpr float kEps = 0.01f;
	std::vector<Vec3f> out;
	out.reserve(poly.size() + 2);

	const size_t count = poly.size();
	for (size_t i = 0; i < count; ++i) {
		const Vec3f& a = poly[i];
		const Vec3f& b = poly[(i + 1) % count];
		const float da = Dot(n, a) - d;
		const float db = Dot(n, b) - d;
		const bool inA = da <= kEps;
		const bool inB = db <= kEps;
		if (inA) {
			out.push_back(a);
		}
		if (inA != inB) {
			const float denom = da - db;
			if (std::fabs(denom) > 1e-6f) {
				const float t = std::clamp(da / denom, 0.0f, 1.0f);
				out.push_back(Add(a, Scale(Sub(b, a), t)));
			}
		}
	}
	poly = std::move(out);
}

inline bool IsDegenerateTriangle(const JPH::Float3& a, const JPH::Float3& b, const JPH::Float3& c) {
	const float abx = b.x - a.x, aby = b.y - a.y, abz = b.z - a.z;
	const float acx = c.x - a.x, acy = c.y - a.y, acz = c.z - a.z;
	const float cx = aby * acz - abz * acy;
	const float cy = abz * acx - abx * acz;
	const float cz = abx * acy - aby * acx;
	return (cx * cx + cy * cy + cz * cz) < 1e-12f;
}

class StaticMeshBatcher {
public:
	StaticMeshBatcher(PhysicsWorld& world, float friction, float restitution, ColMeshLoadStats& stats)
		: m_world(world), m_friction(friction), m_restitution(restitution), m_stats(stats) {}

	void AppendColMesh(const dfw::ColMesh& cm) {
		if ((cm.contentFlags & dfw::kContentSolid) == 0) {
			return;
		}
		if ((cm.surfaceFlags & dfw::kSurfSky) != 0) {
			return;
		}
		const size_t vc = cm.vertices.size() / 3;
		const size_t tc = cm.indices.size() / 3;
		if (vc == 0 || tc == 0) {
			return;
		}

		if (!m_tris.empty() &&
		    (m_tris.size() + tc > kMaxTrisPerStaticBody || m_verts.size() + vc > kMaxVertsPerStaticBody)) {
			Flush();
		}

		const uint32_t base = static_cast<uint32_t>(m_verts.size());
		m_verts.reserve(m_verts.size() + vc);
		std::vector<uint8_t> validVert(vc, 1);
		for (size_t i = 0; i < vc; ++i) {
			const float x = cm.vertices[i * 3 + 0];
			const float y = cm.vertices[i * 3 + 1];
			const float z = cm.vertices[i * 3 + 2];
			if (!IsFinitePoint(x, y, z)) {
				validVert[i] = 0;
				m_verts.emplace_back(0.0f, 0.0f, 0.0f);
			} else {
				m_verts.emplace_back(x * kMetresPerUnit, y * kMetresPerUnit, z * kMetresPerUnit);
			}
		}

		// dfw::ColMesh uses Q3 CW winding; swap (i1, i2) for CCW outward normals in Jolt.
		uint32_t addedTris = 0;
		for (size_t i = 0; i + 2 < cm.indices.size(); i += 3) {
			const uint32_t i0 = cm.indices[i + 0];
			const uint32_t i1 = cm.indices[i + 1];
			const uint32_t i2 = cm.indices[i + 2];
			if (i0 >= vc || i1 >= vc || i2 >= vc || !validVert[i0] || !validVert[i1] || !validVert[i2]) {
				continue;
			}
			const uint32_t v0 = base + i0;
			const uint32_t v1 = base + i2;
			const uint32_t v2 = base + i1;
			if (IsDegenerateTriangle(m_verts[v0], m_verts[v1], m_verts[v2])) {
				continue;
			}
			m_tris.emplace_back(v0, v1, v2, 0);
			++addedTris;
		}
		if (addedTris > 0) {
			++m_stats.colMeshCount;
		}
	}

	void AppendColBrush(const dfw::CollisionData& collision, const dfw::ColBrush& brush) {
		if ((brush.contentFlags & dfw::kContentSolid) == 0 || brush.sideCount < 4) {
			return;
		}
		if (static_cast<size_t>(brush.firstSide) + brush.sideCount > collision.brushSides.size()) {
			return;
		}

		if (m_tris.size() >= kMaxTrisPerStaticBody || m_verts.size() >= kMaxVertsPerStaticBody) {
			Flush();
		}

		uint32_t addedTris = 0;
		for (uint32_t i = 0; i < brush.sideCount; ++i) {
			const dfw::ColBrushSide& side = collision.brushSides[brush.firstSide + i];
			if (side.planeNum >= collision.planes.size()) {
				continue;
			}
			if ((side.surfaceFlags & dfw::kSurfSky) != 0) {
				continue;
			}
			const dfw::ColPlane& pl = collision.planes[side.planeNum];
			const Vec3f n{pl.normal[0], pl.normal[1], pl.normal[2]};
			if (Dot(n, n) < 0.25f) {
				continue;
			}

			std::vector<Vec3f> poly = BaseWindingForPlane(n, pl.dist);
			for (uint32_t j = 0; j < brush.sideCount && poly.size() >= 3; ++j) {
				if (j == i) {
					continue;
				}
				const dfw::ColBrushSide& otherSide = collision.brushSides[brush.firstSide + j];
				if (otherSide.planeNum >= collision.planes.size()) {
					continue;
				}
				const dfw::ColPlane& opl = collision.planes[otherSide.planeNum];
				ClipPolygonByPlane(poly, {opl.normal[0], opl.normal[1], opl.normal[2]}, opl.dist);
			}
			if (poly.size() < 3) {
				continue;
			}

			bool allFinite = true;
			for (const Vec3f& p : poly) {
				if (!IsFinitePoint(p.x, p.y, p.z)) {
					allFinite = false;
					break;
				}
			}
			if (!allFinite) {
				continue;
			}

			const uint32_t base = static_cast<uint32_t>(m_verts.size());
			for (const Vec3f& p : poly) {
				m_verts.emplace_back(p.x * kMetresPerUnit, p.y * kMetresPerUnit, p.z * kMetresPerUnit);
			}
			for (size_t k = 1; k + 1 < poly.size(); ++k) {
				const uint32_t v0 = base;
				const uint32_t v1 = base + static_cast<uint32_t>(k);
				const uint32_t v2 = base + static_cast<uint32_t>(k + 1);
				if (IsDegenerateTriangle(m_verts[v0], m_verts[v1], m_verts[v2])) {
					continue;
				}
				m_tris.emplace_back(v0, v1, v2, 0);
				++addedTris;
			}
		}
		if (addedTris > 0) {
			++m_stats.colBrushCount;
		}
	}

	bool Finish() {
		Flush();
		if (m_stats.staticBodyCount > 0) {
			m_world.OptimizeBroadPhase();
			return true;
		}
		return false;
	}

private:
	void Flush() {
		if (m_tris.empty()) {
			m_verts.clear();
			return;
		}
		const uint32_t vc = static_cast<uint32_t>(m_verts.size());
		const uint32_t tc = static_cast<uint32_t>(m_tris.size());

		JPH::MeshShapeSettings meshSettings(std::move(m_verts), std::move(m_tris));
		meshSettings.mBuildQuality = JPH::MeshShapeSettings::EBuildQuality::FavorBuildSpeed;
		meshSettings.mMaxTrianglesPerLeaf = 8;

		m_verts.clear();
		m_tris.clear();

		JPH::ShapeSettings::ShapeResult result = meshSettings.Create();
		if (result.HasError()) {
			return;
		}

		BodyId id = m_world.InternalImpl()->AddStaticShape(result.Get().GetPtr(), m_friction, m_restitution);
		if (id != kInvalidBodyId) {
			m_stats.vertexCount += vc;
			m_stats.triangleCount += tc;
			++m_stats.staticBodyCount;
		}
	}

	PhysicsWorld& m_world;
	float m_friction;
	float m_restitution;
	ColMeshLoadStats& m_stats;
	JPH::VertexList m_verts;
	JPH::IndexedTriangleList m_tris;
};

} // namespace

bool LoadWorldCollision(PhysicsWorld& world,
                        const std::vector<dfw::Model>& models,
                        const dfw::CollisionData& collision,
                        ColMeshLoadStats* outStats,
                        float friction,
                        float restitution) {
	ColMeshLoadStats stats{};
	if (!world.IsInitialized()) {
		if (outStats) *outStats = stats;
		return false;
	}

	world.ClearStaticBodies();

	uint32_t firstMesh = 0;
	uint32_t meshCount = static_cast<uint32_t>(collision.meshes.size());
	uint32_t firstBrush = 0;
	uint32_t brushCount = static_cast<uint32_t>(collision.brushes.size());

	if (!models.empty()) {
		const dfw::Model& worldModel = models[0];
		if (worldModel.firstColMesh <= collision.meshes.size()) {
			firstMesh = worldModel.firstColMesh;
			meshCount = std::min<uint32_t>(
				worldModel.colMeshCount,
				static_cast<uint32_t>(collision.meshes.size() - firstMesh));
		} else {
			meshCount = 0;
		}
		if (worldModel.firstBrush <= collision.brushes.size()) {
			firstBrush = worldModel.firstBrush;
			brushCount = std::min<uint32_t>(
				worldModel.brushCount,
				static_cast<uint32_t>(collision.brushes.size() - firstBrush));
		} else {
			brushCount = 0;
		}
	}

	StaticMeshBatcher batcher(world, friction, restitution, stats);
	for (uint32_t i = 0; i < meshCount; ++i) {
		batcher.AppendColMesh(collision.meshes[firstMesh + i]);
	}
	for (uint32_t i = 0; i < brushCount; ++i) {
		batcher.AppendColBrush(collision, collision.brushes[firstBrush + i]);
	}

	const bool ok = batcher.Finish();
	if (outStats) {
		*outStats = stats;
	}
	return ok;
}

bool LoadColMeshes(PhysicsWorld& world,
                   const std::vector<dfw::ColMesh>& meshes,
                   ColMeshLoadStats* outStats,
                   float friction,
                   float restitution) {
	ColMeshLoadStats stats{};
	if (!world.IsInitialized()) {
		if (outStats) *outStats = stats;
		return false;
	}

	world.ClearStaticBodies();

	StaticMeshBatcher batcher(world, friction, restitution, stats);
	for (const dfw::ColMesh& cm : meshes) {
		batcher.AppendColMesh(cm);
	}

	const bool ok = batcher.Finish();
	if (outStats) {
		*outStats = stats;
	}
	return ok;
}

} // namespace df3::physics
