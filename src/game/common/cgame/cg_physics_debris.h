// PHY-12 / MIG-11: Client-side JoltPhysics 3D debris and glass shard bridge.
// Strictly cosmetic: zero server simulation, pmove, replay, or save impact.

#pragma once

#include "cgame/cg_local.h"

void CG_PhysicsDebris_Init( const char *mapname );
void CG_PhysicsDebris_Shutdown( void );
void CG_PhysicsDebris_Reset( void );
// ARC-97: Single per-frame step for the shared Jolt PhysicsWorld (debris + props + ragdolls).
void CG_PhysicsDebris_StepSharedPhysics( float dtSeconds );
void CG_PhysicsDebris_UpdateAndRender( void );

void CG_PhysicsDebris_SpawnChunks( const vec3_t origin,
                                   const vec3_t normal,
                                   const vec3_t mins,
                                   const vec3_t maxs,
                                   float speed,
                                   int numChunks,
                                   material_t chunkType,
                                   int customChunk,
                                   float baseScale );

void CG_PhysicsDebris_SpawnExplosion( const vec3_t origin,
                                      const vec3_t normal,
                                      float radius,
                                      float intensity,
                                      material_t matType,
                                      bool hotEmbers,
                                      int pieceCount );

void CG_PhysicsDebris_SpawnGlassShatter( const vec3_t verts[4],
                                         const vec3_t normal,
                                         const vec3_t dmgPt,
                                         const vec3_t dmgDir,
                                         float dmgRadius );
