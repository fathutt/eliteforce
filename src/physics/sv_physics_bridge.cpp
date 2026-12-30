// PHY-01: Shared JoltPhysics PhysicsWorld lifecycle and .dfw ColMesh loader.

#include "physics/sv_physics_bridge.h"

#include "asset/dfw.h"
#include "physics/physics_colmesh.h"
#include "physics/physics_world.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace {

df3::physics::PhysicsWorld g_physicsWorld;
df3::physics::ReadMapBytesFn g_readMapBytes = nullptr;
std::string g_loadedMapStem;

std::string NormalizeMapStem(const char* rawName) {
	if (!rawName || !*rawName) {
		return {};
	}
	std::string s(rawName);
	for (char& c : s) {
		if (c == '\\') {
			c = '/';
		}
	}
	while (!s.empty() && s.front() == '/') {
		s.erase(s.begin());
	}
	if (const size_t dollar = s.find('$'); dollar != std::string::npos) {
		s.resize(dollar);
	}
	auto startsWithNoCase = [](const std::string& str, const char* prefix, size_t len) -> bool {
		if (str.size() < len) {
			return false;
		}
		for (size_t i = 0; i < len; ++i) {
			if (std::tolower(static_cast<unsigned char>(str[i])) != prefix[i]) {
				return false;
			}
		}
		return true;
	};
	if (startsWithNoCase(s, "level/", 6)) {
		s.erase(0, 6);
	} else if (startsWithNoCase(s, "maps/", 5)) {
		s.erase(0, 5);
	}
	const size_t slash = s.rfind('/');
	const size_t dot = s.rfind('.');
	if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) {
		std::string ext = s.substr(dot);
		for (char& c : ext) {
			c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		}
		if (ext == ".dfw" || ext == ".bsp") {
			s.resize(dot);
		}
	}
	return s;
}

} // namespace

void DF3_Physics_SetReadMapBytesCallback(df3::physics::ReadMapBytesFn fn) {
	g_readMapBytes = fn;
}

df3::physics::PhysicsWorld* DF3_Physics_EnsureReady() {
	if (!g_physicsWorld.IsInitialized()) {
		df3::physics::WorldConfig cfg;
		cfg.maxBodies = 2048;
		cfg.maxBodyPairs = 4096;
		cfg.maxContactConstraints = 2048;
		cfg.tempAllocatorBytes = 4u * 1024u * 1024u;
		cfg.workerThreads = 0;
		cfg.gravityZ = df3::physics::kDefaultGravityUnits;
		if (!g_physicsWorld.Init(cfg)) {
			return nullptr;
		}
	}
	return &g_physicsWorld;
}

void DF3_Physics_SetMap(const char* mapName, bool forceReload) {
	const std::string stem = NormalizeMapStem(mapName);
	if (stem.empty()) {
		if (g_physicsWorld.IsInitialized()) {
			g_physicsWorld.ClearDynamicBodies();
			g_physicsWorld.ClearStaticBodies();
		}
		g_loadedMapStem.clear();
		return;
	}

	if (!forceReload && g_physicsWorld.IsInitialized() && g_loadedMapStem == stem) {
		return;
	}

	df3::physics::PhysicsWorld* world = DF3_Physics_EnsureReady();
	if (!world) {
		return;
	}

	world->ClearDynamicBodies();
	world->ClearStaticBodies();
	g_loadedMapStem = stem;

	if (!g_readMapBytes) {
		return;
	}

	std::vector<uint8_t> dfwBytes;
	const std::string relPath = "level/" + stem + ".dfw";
	if (!g_readMapBytes(relPath.c_str(), dfwBytes) || dfwBytes.empty()) {
		return;
	}

	std::string err;
	const std::shared_ptr<const dfw::World> worldPtr = dfw::ReadCached(dfwBytes.data(), dfwBytes.size(), err);
	if (!worldPtr) {
		return;
	}

	df3::physics::ColMeshLoadStats stats{};
	if (!df3::physics::LoadWorldCollision(*world, worldPtr->models, worldPtr->collision, &stats, 0.7f, 0.12f) &&
	    !worldPtr->collision.meshes.empty()) {
		df3::physics::LoadColMeshes(*world, worldPtr->collision.meshes, &stats, 0.7f, 0.12f);
	}
}

void DF3_Physics_SetZeroGravity(bool zeroG) {
	df3::physics::PhysicsWorld* world = DF3_Physics_EnsureReady();
	if (!world) {
		return;
	}
	world->SetGravity(0.0f, 0.0f, zeroG ? 0.0f : df3::physics::kDefaultGravityUnits);
}

void DF3_Physics_Step(float dtSeconds) {
	if (!g_physicsWorld.IsInitialized() || dtSeconds <= 0.0f) {
		return;
	}
	g_physicsWorld.Step(std::clamp(dtSeconds, 0.0f, 0.05f));
}

void DF3_Physics_Shutdown() {
	g_physicsWorld.Shutdown();
	g_loadedMapStem.clear();
	dfw::ClearWorldCache();
}
