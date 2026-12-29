// PHY-01: ef2_cgame cosmetic JoltPhysics ragdoll adapter.
// Bridges EF2 EntitySnapshot death transitions to shared PhysicsWorld / RagdollSystem,
// writing GPU skin matrices (skeletal .dfo) or simulated world transform (EF1 capsule fallback).

#pragma once

#include "core/q_shared.h"
#include "render/common/tr_types.h"
#include "src/asset/dfo_anim.h"
#include "src/asset/dfo_model_def.h"
#include "src/server/hz_server.h"

#include <vector>

void CG_Ragdoll_Init( const char *mapName );
void CG_Ragdoll_Shutdown();
void CG_Ragdoll_Step( float dtSec );

// Evaluates an active ragdoll or spawns one when `e` transitions into a death state.
// Returns true when ragdoll output was applied to `outRe` (`outAppliedTransform` is true
// when `outRe.origin` and `outRe.axis` were populated by a rigid-capsule fallback).
bool CG_Ragdoll_ApplyOrSpawn( int entNum,
							  const dfo_model::ModelDef &md,
							  const ef2_sv::EntitySnapshot &e,
							  const std::vector<dfo_anim::Mat3x4> &animWorldBones,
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
