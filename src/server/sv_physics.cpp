// ARC-97: Engine-owned single shared JoltPhysics world manager.

#include "server/exe_headers.h"
#include "server/server.h"
#include "server/sv_physics.h"
#include "asset/dfw.h"
#include "core/zero_g_rules.h"
#include "physics/physics_colmesh.h"
#include "physics/physics_world.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

df3::physics::PhysicsWorld g_sharedPhysicsWorld;
std::string g_physicsMapStem;
bool g_physicsCollisionLoaded = false;
float g_physicsLastGravity = 800.0f;
float g_physicsAccum = 0.0f;
constexpr float kPhysicsFixedDt = 1.0f / 60.0f;
constexpr int kPhysicsMaxSubSteps = 4;

std::string ExtractMapStem( const char *mapname ) {
	if ( !mapname || !mapname[0] ) {
		return {};
	}
	std::string s( mapname );
	std::replace( s.begin(), s.end(), '\\', '/' );
	const size_t slash = s.find_last_of( '/' );
	if ( slash != std::string::npos ) {
		s = s.substr( slash + 1 );
	}
	const size_t dot = s.find_last_of( '.' );
	if ( dot != std::string::npos ) {
		s = s.substr( 0, dot );
	}
	return s;
}

bool TryLoadDfwCollision( const char *vfsPath ) {
	void *buf = nullptr;
	const int len = FS_ReadFile( vfsPath, &buf );
	if ( len <= 0 || !buf ) {
		if ( buf ) {
			FS_FreeFile( buf );
		}
		return false;
	}
	std::vector<dfw::Model> models;
	dfw::CollisionData coll;
	std::string err;
	const bool parsed = dfw::ReadCollisionBytes(
		static_cast<const uint8_t *>( buf ), static_cast<size_t>( len ), models, coll, err );
	FS_FreeFile( buf );
	if ( !parsed ) {
		return false;
	}
	return df3::physics::LoadWorldCollision( g_sharedPhysicsWorld, models, coll, nullptr, 0.65f, 0.2f );
}

} // namespace

void DF3_Physics_SetMap( const char *mapname, bool forceReload ) {
	const std::string stem = ExtractMapStem( mapname );
	if ( !forceReload && stem == g_physicsMapStem ) {
		return;
	}
	g_physicsMapStem = stem;
	g_physicsCollisionLoaded = false;
	g_physicsLastGravity = 800.0f;
	g_physicsAccum = 0.0f;
	if ( g_sharedPhysicsWorld.IsInitialized() ) {
		g_sharedPhysicsWorld.ClearStaticBodies();
		g_sharedPhysicsWorld.SetGravity( 0.0f, 0.0f, df3::physics::kDefaultGravityUnits );
	}
}

df3::physics::PhysicsWorld *DF3_Physics_EnsureReady( void ) {
	if ( !g_sharedPhysicsWorld.IsInitialized() ) {
		df3::physics::WorldConfig cfg;
		cfg.maxBodies = 1024u;
		cfg.maxBodyPairs = 4096u;
		cfg.maxContactConstraints = 4096u;
		cfg.tempAllocatorBytes = 4u * 1024u * 1024u;
		cfg.workerThreads = 0; // Single-threaded deterministic sim
		cfg.gravityZ = df3::physics::kDefaultGravityUnits;
		if ( !g_sharedPhysicsWorld.Init( cfg ) ) {
			return nullptr;
		}
		g_physicsCollisionLoaded = false;
	}

	if ( !g_physicsCollisionLoaded && !g_physicsMapStem.empty() ) {
		g_physicsCollisionLoaded = true;
		const std::string levelPath = "level/" + g_physicsMapStem + ".dfw";
		if ( !TryLoadDfwCollision( levelPath.c_str() ) ) {
			const std::string mapPath = "maps/" + g_physicsMapStem + ".dfw";
			TryLoadDfwCollision( mapPath.c_str() );
		}
	}

	return &g_sharedPhysicsWorld;
}

df3::physics::PhysicsWorld *DF3_Physics_GetWorld( void ) {
	return g_sharedPhysicsWorld.IsInitialized() ? &g_sharedPhysicsWorld : nullptr;
}

bool DF3_Physics_Step( float dtSeconds ) {
	if ( !g_sharedPhysicsWorld.IsInitialized() || dtSeconds <= 0.0f ) {
		return false;
	}
	// Sync Jolt gravity with g_gravity cvar (e.g. Doomgiver zero-G episode).
	const float curGravity = Cvar_VariableValue( "g_gravity" );
	if ( std::fabs( curGravity - g_physicsLastGravity ) > 0.5f ) {
		const float prevGravity = g_physicsLastGravity;
		g_physicsLastGravity = curGravity;
		g_sharedPhysicsWorld.SetGravity( 0.0f, 0.0f, DF3_ZeroGJoltGravityZ( curGravity ) );
		if ( prevGravity > 10.0f && curGravity <= 10.0f ) {
			g_sharedPhysicsWorld.WakeDynamicBodies( DF3_ZEROG_JOLT_LIFT_Z, DF3_ZEROG_JOLT_TUMBLE_RAD );
		} else if ( prevGravity <= 10.0f && curGravity > 10.0f ) {
			g_sharedPhysicsWorld.WakeDynamicBodies( 0.0f, 0.0f );
		}
	}
	if ( g_sharedPhysicsWorld.GetStats().activeDynamicBodies == 0 ) {
		g_physicsAccum = 0.0f;
		return false;
	}
	// PRF-05: fixed-timestep 60 Hz accumulator for deterministic physics across 30/60/144/240 FPS.
	g_physicsAccum += std::min( dtSeconds, 0.05f );
	int steps = 0;
	while ( g_physicsAccum >= kPhysicsFixedDt && steps < kPhysicsMaxSubSteps ) {
		g_sharedPhysicsWorld.Step( kPhysicsFixedDt );
		g_physicsAccum -= kPhysicsFixedDt;
		++steps;
	}
	if ( steps == kPhysicsMaxSubSteps && g_physicsAccum > kPhysicsFixedDt ) {
		g_physicsAccum = 0.0f;
	}
	return steps > 0;
}

bool DF3_Physics_ShouldServerStep( void ) {
	if ( sv.state == SS_LOADING ) {
		return true;
	}
	if ( !com_cl_running || !com_cl_running->integer ) {
		return true;
	}
	return false;
}

void DF3_Physics_Shutdown( void ) {
	g_sharedPhysicsWorld.Shutdown();
	g_physicsMapStem.clear();
	g_physicsCollisionLoaded = false;
	g_physicsAccum = 0.0f;
}
