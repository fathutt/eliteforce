// PHY-04: Client-side cosmetic JoltPhysics ragdoll bridge (engine layer).

#include "../server/exe_headers.h"
#include "client/client.h"
#include "client/cl_ragdoll.h"
#include "asset/dfo_anim.h"
#include "asset/dfw.h"
#include "physics/ragdoll_system.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace {

df3::physics::RagdollSystem g_ragdollSys;
std::string g_ragdollMapName;
bool g_ragdollCollisionLoaded = false;
int64_t g_lastRagdollStepTimeUs = -1;
cvar_t *cl_ragdoll = nullptr;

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
	return g_ragdollSys.LoadLevelCollision( models, coll );
}

bool EnsureRagdollSystemReady() {
	if ( !cl_ragdoll ) {
		cl_ragdoll = Cvar_Get( "cl_ragdoll", "1", CVAR_ARCHIVE );
	}
	if ( !cl_ragdoll || !cl_ragdoll->integer ) {
		return false;
	}
	if ( !g_ragdollSys.IsInitialized() ) {
		if ( !g_ragdollSys.Init( 16 ) ) {
			return false;
		}
	}
	if ( !g_ragdollCollisionLoaded && !g_ragdollMapName.empty() ) {
		g_ragdollCollisionLoaded = true;
		const std::string stem = ExtractMapStem( g_ragdollMapName.c_str() );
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

void BuildEntityAxisFromAngles( const vec3_t angles, float outAxis[9] ) {
	vec3_t axis[3];
	AnglesToAxis( angles, axis );
	std::memcpy( outAxis, axis, 9 * sizeof( float ) );
}

} // namespace

void CL_Ragdoll_SetMap( const char *mapname ) {
	g_ragdollSys.Shutdown();
	g_ragdollCollisionLoaded = false;
	g_lastRagdollStepTimeUs = -1;
	g_ragdollMapName = mapname ? mapname : "";
}

void CL_Ragdoll_Clear( void ) {
	if ( g_ragdollSys.IsInitialized() ) {
		g_ragdollSys.ClearRagdolls();
	}
	g_lastRagdollStepTimeUs = -1;
}

void CL_Ragdoll_Shutdown( void ) {
	g_ragdollSys.Shutdown();
	g_ragdollCollisionLoaded = false;
	g_lastRagdollStepTimeUs = -1;
	g_ragdollMapName.clear();
}

void CL_Ragdoll_Set( CGhoul2Info_v &ghoul2, CRagDollParams *parms ) {
	if ( !parms ) {
		return;
	}
	parms->CallRagDollBegin = false;

	if ( parms->RagPhase == CRagDollParams::RP_DISABLE_EFFECTORS ) {
		if ( g_ragdollSys.IsInitialized() ) {
			g_ragdollSys.DestroyRagdoll( parms->me );
		}
		if ( re.DFO_RagdollClear ) {
			re.DFO_RagdollClear( ghoul2 );
		}
		return;
	}

	if ( parms->RagPhase != CRagDollParams::RP_DEATH_COLLISION ) {
		if ( re.G2API_SetRagDoll ) {
			re.G2API_SetRagDoll( ghoul2, parms );
		}
		return;
	}

	if ( !EnsureRagdollSystemReady() || !re.DFO_RagdollGetPose ) {
		return;
	}

	const void *skelVoid = nullptr;
	const void *worldVoid = nullptr;
	if ( !re.DFO_RagdollGetPose( ghoul2, &skelVoid, &worldVoid ) || !skelVoid || !worldVoid ) {
		return;
	}
	const auto *skel = static_cast<const dfo_anim::Skeleton *>( skelVoid );
	const auto *worldMats = static_cast<const std::vector<dfo_anim::Mat3x4> *>( worldVoid );

	df3::physics::RagdollSpawnDesc desc;
	desc.entityNum = parms->me;
	VectorCopy( parms->position, desc.entityOrigin );
	BuildEntityAxisFromAngles( parms->angles, desc.entityAxis );
	// pelvisPositionOffset carries initial/death velocity from cgame; pelvisAnglesOffset carries hit point.
	VectorCopy( parms->pelvisPositionOffset, desc.initialVelocity );
	const float impScale = std::clamp( parms->fImpactStrength, 0.0f, 3.0f );
	desc.deathImpulse[0] = parms->pelvisPositionOffset[0] * ( 0.45f + 0.35f * impScale );
	desc.deathImpulse[1] = parms->pelvisPositionOffset[1] * ( 0.45f + 0.35f * impScale );
	desc.deathImpulse[2] = parms->pelvisPositionOffset[2] * 0.35f + 35.0f * impScale;
	if ( VectorLengthSquared( parms->pelvisAnglesOffset ) > 1.0f ) {
		VectorCopy( parms->pelvisAnglesOffset, desc.hitPointWorld );
		desc.hasHitPoint = true;
	}

	if ( g_ragdollSys.SpawnRagdoll( desc, *skel, *worldMats ) ) {
		parms->CallRagDollBegin = true;
	}
}

bool CL_Ragdoll_Update( CGhoul2Info_v &ghoul2, int64_t currentTimeUs, CRagDollUpdateParams *params ) {
	if ( !params || !g_ragdollSys.IsInitialized() || !g_ragdollSys.HasRagdoll( params->me ) ) {
		return false;
	}
	if ( !cl_ragdoll || !cl_ragdoll->integer ) {
		g_ragdollSys.DestroyRagdoll( params->me );
		if ( re.DFO_RagdollClear ) {
			re.DFO_RagdollClear( ghoul2 );
		}
		return false;
	}

	// Step physics once per unique client frame timestamp across all active ragdolls.
	if ( g_lastRagdollStepTimeUs < 0 || currentTimeUs < g_lastRagdollStepTimeUs ) {
		g_lastRagdollStepTimeUs = currentTimeUs;
	} else if ( currentTimeUs > g_lastRagdollStepTimeUs ) {
		const float dt = std::min( DF3_UsToSecF( currentTimeUs - g_lastRagdollStepTimeUs ), 0.05f );
		g_lastRagdollStepTimeUs = currentTimeUs;
		if ( dt > 0.0f ) {
			g_ragdollSys.Step( dt );
		}
	}

	if ( !re.DFO_RagdollGetPose || !re.DFO_RagdollApplyPose ) {
		return false;
	}
	const void *skelVoid = nullptr;
	const void *worldVoid = nullptr;
	if ( !re.DFO_RagdollGetPose( ghoul2, &skelVoid, &worldVoid ) || !skelVoid ) {
		return false;
	}
	const auto *skel = static_cast<const dfo_anim::Skeleton *>( skelVoid );

	float entAxis[9];
	BuildEntityAxisFromAngles( params->angles, entAxis );

	static std::vector<dfo_anim::Mat3x4> scratchWorld;
	if ( !g_ragdollSys.ReadModelBoneMatrices( params->me, params->position, entAxis, *skel, scratchWorld ) ) {
		return false;
	}
	re.DFO_RagdollApplyPose( ghoul2, scratchWorld.data(), scratchWorld.size() );
	return true;
}
