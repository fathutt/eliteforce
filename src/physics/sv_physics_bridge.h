// PHY-01: Engine-agnostic singleton PhysicsWorld bridge shared between engine
// (map load, shutdown) and client/ef2_cgame (per-frame step, ragdolls).
// Keeps src/physics/ free of engine headers (check_layering: physics -> asset only).

#pragma once

#include <cstdint>
#include <vector>

namespace df3::physics {

class PhysicsWorld;

// Engine-injected VFS reader for "level/<mapName>.dfw" -> raw bytes.
using ReadMapBytesFn = bool (*)(const char* relPath, std::vector<uint8_t>& outBytes);

} // namespace df3::physics

void DF3_Physics_SetReadMapBytesCallback(df3::physics::ReadMapBytesFn fn);
void DF3_Physics_SetMap(const char* mapName, bool forceReload = false);
df3::physics::PhysicsWorld* DF3_Physics_EnsureReady();
void DF3_Physics_SetZeroGravity(bool zeroG);
void DF3_Physics_Step(float dtSeconds);
void DF3_Physics_Shutdown();
