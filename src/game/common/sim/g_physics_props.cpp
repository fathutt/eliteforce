// PHY-05: Opt-in decorative JoltPhysics props (single-owner invariant + g_physics cvar).

#include "sim/g_physics_props.h"
#include "sim/g_functions.h"
#include "asset/dfw.h"
#include "physics/prop_world.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <string>
#include <vector>

cvar_t *g_physics = nullptr;

namespace {

df3::physics::PropWorld g_propWorld;
std::string g_propMapName;
bool g_propWorldCollisionLoaded = false;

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
	fileHandle_t fh = 0;
	const int len = gi.FS_FOpenFile( vfsPath, &fh, FS_READ );
	if ( len <= 0 || !fh ) {
		if ( fh ) {
			gi.FS_FCloseFile( fh );
		}
		return false;
	}
	std::vector<uint8_t> buf( static_cast<size_t>( len ) );
	const int got = gi.FS_Read( buf.data(), len, fh );
	gi.FS_FCloseFile( fh );
	if ( got != len ) {
		return false;
	}
	std::vector<dfw::Model> models;
	dfw::CollisionData coll;
	std::string err;
	if ( !dfw::ReadCollisionBytes( buf.data(), buf.size(), models, coll, err ) ) {
		return false;
	}
	return g_propWorld.LoadLevelCollision( models, coll );
}

bool EnsurePropWorldReady() {
	if ( !g_propWorld.IsInitialized() ) {
		if ( !g_propWorld.Init( 256 ) ) {
			return false;
		}
	}
	if ( !g_propWorldCollisionLoaded && !g_propMapName.empty() ) {
		g_propWorldCollisionLoaded = true;
		const std::string stem = ExtractMapStem( g_propMapName.c_str() );
		if ( !stem.empty() ) {
			const std::string levelPath = "level/" + stem + ".dfw";
			if ( !TryLoadDfwCollision( levelPath.c_str() ) ) {
				const std::string mapPath = "maps/" + stem + ".dfw";
				TryLoadDfwCollision( mapPath.c_str() );
			}
		}
	}
	return true;
}

bool RegisterEntityInPropWorld( gentity_t *ent ) {
	if ( !ent || !ent->inuse ) {
		return false;
	}
	// Single-owner invariant: never attach Jolt prop physics to clients, movers, or G_RunObject entities.
	if ( ent->client || ent->s.eType == ET_MOVER || ent->e_ThinkFunc == thinkF_G_RunObject ) {
		return false;
	}
	if ( !EnsurePropWorldReady() ) {
		return false;
	}

	df3::physics::PropDesc desc;
	desc.entityNum = static_cast<uint32_t>( ent->s.number );
	VectorCopy( ent->currentOrigin, desc.origin );
	VectorCopy( ent->currentAngles, desc.anglesDeg );

	for ( int k = 0; k < 3; ++k ) {
		const float ext = ( ent->maxs[k] - ent->mins[k] ) * 0.5f;
		desc.halfExtents[k] = ( ext >= 2.0f ) ? ext : 12.0f;
	}

	if ( !g_propWorld.RegisterProp( desc ) ) {
		return false;
	}
	ent->flags |= FL_JOLT_PROP;
	ent->s.pos.trType = TR_STATIONARY;
	ent->s.apos.trType = TR_STATIONARY;
	return true;
}

} // namespace

void G_PhysicsProps_Init( const char *mapname ) {
	g_propWorld.Shutdown();
	g_propWorldCollisionLoaded = false;
	g_propMapName = mapname ? mapname : "";
}

void G_PhysicsProps_Shutdown( void ) {
	g_propWorld.Shutdown();
	g_propWorldCollisionLoaded = false;
	g_propMapName.clear();
}

bool G_PhysicsProps_TryOptIn( gentity_t *ent ) {
	if ( !ent || !ent->inuse ) {
		return false;
	}
	int physOptIn = 0;
	G_SpawnInt( "physics", "0", &physOptIn );
	if ( !physOptIn ) {
		return false;
	}
	return RegisterEntityInPropWorld( ent );
}

void G_PhysicsProps_Remove( gentity_t *ent ) {
	if ( !ent ) {
		return;
	}
	if ( g_propWorld.IsInitialized() && g_propWorld.IsOwned( static_cast<uint32_t>( ent->s.number ) ) ) {
		g_propWorld.UnregisterProp( static_cast<uint32_t>( ent->s.number ) );
	}
	ent->flags &= ~FL_JOLT_PROP;
}

bool G_PhysicsProps_IsOwned( const gentity_t *ent ) {
	if ( !ent ) {
		return false;
	}
	return ( ent->flags & FL_JOLT_PROP ) != 0 ||
	       ( g_propWorld.IsInitialized() && g_propWorld.IsOwned( static_cast<uint32_t>( ent->s.number ) ) );
}

void G_PhysicsProps_AssertNotOwned( const gentity_t *ent, const char *caller ) {
	if ( !ent ) {
		return;
	}
	if ( G_PhysicsProps_IsOwned( ent ) ) {
		gi.Printf( S_COLOR_RED "PHY-05 single-owner violation: %s attempted to drive Jolt-owned prop ent #%d\n",
		           caller ? caller : "?", ent->s.number );
		assert( !G_PhysicsProps_IsOwned( ent ) && "Jolt-owned decorative prop must have a single transform owner" );
	}
}

void G_PhysicsProps_RunFrame( void ) {
	if ( !g_physics || !g_physics->integer ) {
		return;
	}

	// Lazily re-bind decorative props that arrived via savegame load (FL_JOLT_PROP preserved in flags).
	if ( !g_propWorld.IsInitialized() || g_propWorld.PropCount() == 0 ) {
		for ( int i = MAX_CLIENTS; i < globals.num_entities; ++i ) {
			gentity_t *ent = &g_entities[i];
			if ( ent->inuse && ( ent->flags & FL_JOLT_PROP ) && !g_propWorld.IsOwned( static_cast<uint32_t>( i ) ) ) {
				RegisterEntityInPropWorld( ent );
			}
		}
	}

	if ( !g_propWorld.IsInitialized() || g_propWorld.PropCount() == 0 ) {
		return;
	}

	const float dt = DF3_UsToSec( level.time - level.previousTime );
	if ( dt <= 0.0f ) {
		return;
	}

	g_propWorld.Step( dt );

	const std::vector<uint32_t> active = g_propWorld.ActiveEntities();
	for ( uint32_t entNum : active ) {
		if ( entNum >= static_cast<uint32_t>( MAX_GENTITIES ) ) {
			g_propWorld.UnregisterProp( entNum );
			continue;
		}
		gentity_t *ent = &g_entities[entNum];
		if ( !ent->inuse || !( ent->flags & FL_JOLT_PROP ) ) {
			g_propWorld.UnregisterProp( entNum );
			continue;
		}
		// Single-owner invariant check.
		assert( !ent->client && ent->s.eType != ET_MOVER && ent->e_ThinkFunc != thinkF_G_RunObject );

		df3::physics::PropPose pose{};
		if ( !g_propWorld.ReadPose( entNum, pose ) || !pose.active ) {
			continue;
		}
		VectorCopy( pose.origin, ent->currentOrigin );
		VectorCopy( pose.origin, ent->s.pos.trBase );
		ent->s.pos.trType = TR_STATIONARY;
		VectorCopy( pose.anglesDeg, ent->currentAngles );
		VectorCopy( pose.anglesDeg, ent->s.apos.trBase );
		ent->s.apos.trType = TR_STATIONARY;
		gi.linkentity( ent );
	}
}

void G_PhysicsProps_ApplyForce( const vec3_t casterOrigin,
                                const vec3_t forwardDir,
                                float radius,
                                float pushSpeed,
                                qboolean pull ) {
	if ( !g_physics || !g_physics->integer || !g_propWorld.IsInitialized() || g_propWorld.PropCount() == 0 ) {
		return;
	}
	g_propWorld.ApplyForcePushPull( casterOrigin, forwardDir, radius, 0.35f, pushSpeed, pull != qfalse );
}

void G_PhysicsProps_ApplyExplosion( const vec3_t origin, float radius, float damage ) {
	if ( !g_physics || !g_physics->integer || !g_propWorld.IsInitialized() || g_propWorld.PropCount() == 0 ) {
		return;
	}
	g_propWorld.ApplyExplosion( origin, radius, damage );
}
