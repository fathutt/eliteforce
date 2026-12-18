// ARC-97: Engine-owned single shared JoltPhysics world manager.
// Unifies DebrisPool, PropWorld, and RagdollSystem onto one JPH::PhysicsSystem,
// one TempAllocatorImpl (4 MiB instead of 12 MiB), and one .dfw collision BVH load.

#pragma once

namespace df3::physics {
class PhysicsWorld;
}

void DF3_Physics_SetMap( const char *mapname, bool forceReload = false );
df3::physics::PhysicsWorld *DF3_Physics_EnsureReady( void );
df3::physics::PhysicsWorld *DF3_Physics_GetWorld( void );

// Steps the shared Jolt world once if any dynamic body is active.
// Returns true if PhysicsWorld::Step() actually advanced the simulation.
bool DF3_Physics_Step( float dtSeconds );

// Returns true when server-side prop updates should drive stepping directly
// (during SS_LOADING settle frames or when no client is running).
bool DF3_Physics_ShouldServerStep( void );

void DF3_Physics_Shutdown( void );
