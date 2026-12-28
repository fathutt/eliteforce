// PHY-04 / ARC-97: Client-side cosmetic JoltPhysics ragdoll bridge on shared PhysicsWorld.

#include "../server/exe_headers.h"
#include "client/client.h"
#include "client/cl_ragdoll.h"
#include "physics/sv_physics_bridge.h"
#include "asset/dfo_anim.h"
#include "physics/ragdoll_system.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace {

df3::physics::RagdollSystem g_ragdollSys;
cvar_t *cl_ragdoll = nullptr;

bool EnsureRagdollSystemReady() {
	if ( !cl_ragdoll ) {
		cl_ragdoll = Cvar_Get( "cl_ragdoll", "1", CVAR_ARCHIVE );
	}
	if ( !cl_ragdoll || !cl_ragdoll->integer ) {
		return false;
	}
	if ( !g_ragdollSys.IsInitialized() ) {
		df3::physics::PhysicsWorld *world = DF3_Physics_EnsureReady();
		// ENG-51: raise cap to 32 (settled Jolt ragdolls sleep at ~0 CPU cost).
		if ( !world || !g_ragdollSys.InitShared( *world, 32 ) ) {
			return false;
		}
	}
	return true;
}

void BuildEntityAxisFromAngles( const vec3_t angles, float outAxis[9] ) {
	vec3_t axis[3];
	AnglesToAxis( angles, axis );
	std::memcpy( outAxis, axis, 9 * sizeof( float ) );
}

void SanitizeEntityScale( const vec3_t inScale, float outScale[3] ) {
	for ( int i = 0; i < 3; ++i ) {
		const float s = inScale[i];
		outScale[i] = ( std::isfinite( s ) && s > 0.05f && s < 20.0f ) ? s : 1.0f;
	}
}

void ClampFiniteVec3( const vec3_t inVec, float maxLen, float outVec[3] ) {
	for ( int i = 0; i < 3; ++i ) {
		outVec[i] = std::isfinite( inVec[i] ) ? inVec[i] : 0.0f;
	}
	const float lenSq = outVec[0] * outVec[0] + outVec[1] * outVec[1] + outVec[2] * outVec[2];
	if ( lenSq > maxLen * maxLen ) {
		const float inv = maxLen / std::sqrt( lenSq );
		outVec[0] *= inv;
		outVec[1] *= inv;
		outVec[2] *= inv;
	}
}

} // namespace

void CL_Ragdoll_SetMap( const char *mapname ) {
	g_ragdollSys.Shutdown();
	DF3_Physics_SetMap( mapname );
}

void CL_Ragdoll_Clear( void ) {
	if ( g_ragdollSys.IsInitialized() ) {
		g_ragdollSys.ClearRagdolls();
	}
}

void CL_Ragdoll_Shutdown( void ) {
	g_ragdollSys.Shutdown();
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

	// ENG-51 (BUG-19): G_RunFrame calls G2API_SetRagDoll(RP_DEATH_COLLISION) on every
	// server tick while ent->client->isRagging is true. Never destroy and respawn an
	// already-active ragdoll from its own mutated pose!
	if ( g_ragdollSys.HasRagdoll( parms->me ) ) {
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
	SanitizeEntityScale( parms->scale, desc.entityScale );

	// pelvisPositionOffset carries initial/death velocity from game; clamp against garbage/NaN.
	ClampFiniteVec3( parms->pelvisPositionOffset, 280.0f, desc.initialVelocity );
	const float rawStrength = std::isfinite( parms->fImpactStrength ) ? parms->fImpactStrength : 0.0f;
	const float impScale = std::clamp( rawStrength, 0.0f, 2.0f );
	vec3_t rawImp = {
		desc.initialVelocity[0] * ( 0.35f + 0.25f * impScale ),
		desc.initialVelocity[1] * ( 0.35f + 0.25f * impScale ),
		desc.initialVelocity[2] * 0.25f + 20.0f * impScale
	};
	ClampFiniteVec3( rawImp, 220.0f, desc.deathImpulse );

	if ( std::isfinite( parms->pelvisAnglesOffset[0] ) &&
		 std::isfinite( parms->pelvisAnglesOffset[1] ) &&
		 std::isfinite( parms->pelvisAnglesOffset[2] ) &&
		 VectorLengthSquared( parms->pelvisAnglesOffset ) > 1.0f &&
		 VectorLengthSquared( parms->pelvisAnglesOffset ) < ( 1e6f * 1e6f ) ) {
		VectorCopy( parms->pelvisAnglesOffset, desc.hitPointWorld );
		desc.hasHitPoint = true;
	}

	if ( g_ragdollSys.SpawnRagdoll( desc, *skel, *worldMats ) ) {
		parms->CallRagDollBegin = true;
	}
}

bool CL_Ragdoll_Update( CGhoul2Info_v &ghoul2, int64_t /*currentTimeUs*/, CRagDollUpdateParams *params ) {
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

	// Shared PhysicsWorld is stepped once per client frame in CG_DrawActiveFrame.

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
	float entScale[3];
	BuildEntityAxisFromAngles( params->angles, entAxis );
	SanitizeEntityScale( params->scale, entScale );

	static std::vector<dfo_anim::Mat3x4> scratchWorld;
	if ( !g_ragdollSys.ReadModelBoneMatrices( params->me, params->position, entAxis, *skel, scratchWorld, entScale ) ) {
		return false;
	}
	re.DFO_RagdollApplyPose( ghoul2, scratchWorld.data(), scratchWorld.size() );
	return true;
}
