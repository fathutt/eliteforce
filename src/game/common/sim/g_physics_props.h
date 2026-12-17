// PHY-05: Strictly opt-in decorative JoltPhysics prop integration on server sim.
// Controlled by g_physics (0/1) and entity flag FL_JOLT_PROP; enforces single-owner
// invariant against movers, G_RunObject, pmove, and script transforms.

#pragma once

#include "sim/g_local.h"

extern cvar_t *g_physics;

void G_PhysicsProps_Init( const char *mapname );
void G_PhysicsProps_Shutdown( void );

// Opts a decorative prop entity into Jolt simulation only if map spawn key
// "physics" is non-zero and entity is neither a client nor ET_MOVER.
bool G_PhysicsProps_TryOptIn( gentity_t *ent );
void G_PhysicsProps_Remove( gentity_t *ent );
void G_PhysicsProps_RunFrame( void );

void G_PhysicsProps_ApplyForce( const vec3_t casterOrigin,
                                const vec3_t forwardDir,
                                float radius,
                                float pushSpeed,
                                qboolean pull );
void G_PhysicsProps_ApplyExplosion( const vec3_t origin, float radius, float damage );

bool G_PhysicsProps_IsOwned( const gentity_t *ent );
void G_PhysicsProps_AssertNotOwned( const gentity_t *ent, const char *caller );
