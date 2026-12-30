// PHY-01: ef2_cgame cosmetic JoltPhysics ragdoll adapter.
// Bridges EF2 EntitySnapshot death transitions to game_host RagdollHost / DebrisHost,
// writing GPU skin matrices (skeletal .dfo) or simulated world transform (EF1 capsule fallback).

#pragma once

#include "core/q_shared.h"
#include "core/render_types.h"
#include "src/server/hz_server.h"

void CG_Ragdoll_Init( const char *mapName );
void CG_Ragdoll_Shutdown();
// Steps cosmetic ragdolls/debris; returns true when shared Jolt physics was stepped.
bool CG_Ragdoll_Step( float dtSec );

// Evaluates an active ragdoll or spawns one when `e` transitions into a death state.
// `animWorldBones` is flattened row-major 3x4 bone matrices (numWorldBones * 12 floats).
// Returns true when ragdoll output was applied to `outRe` (`outAppliedTransform` is true
// when `outRe.origin` and `outRe.axis` were populated by a rigid-capsule fallback).
bool CG_Ragdoll_ApplyOrSpawn( int entNum,
							  const hz_sv::EntitySnapshot &e,
							  const float *animWorldBones,
							  int numWorldBones,
							  refEntity_t &outRe,
							  bool &outAppliedTransform );

// ENV-01: Client-side JoltPhysics 3D explosion shrapnel + spark/smoke pool
// sharing the same PhysicsWorld and .dfw collision mesh as ragdolls.
using DebrisResolveShaderFn = int32_t (*)( const char *name );
using DebrisSubmitFxFn = void (*)( int32_t shader, const void *instances, int32_t count, int32_t flags );

void CG_Debris_SpawnExplosion( const float origin[3],
							   const float normal[3],
							   float radius,
							   float intensity,
							   bool metal,
							   bool hotEmbers,
							   int pieceCount );

void CG_Debris_Render( const float viewOrg[3],
					   DebrisResolveShaderFn resolveShader,
					   DebrisSubmitFxFn submitFx );
