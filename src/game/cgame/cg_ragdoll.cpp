// PHY-01: ef2_cgame cosmetic JoltPhysics ragdoll implementation.

#include "src/game/cgame/cg_ragdoll.h"

#include "core/q_shared.h"
#include "core/qcommon.h"
#include "src/server/hz_asset_bridge.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

const hz_sv::PlayerSnapshot &CG_GetFramePlayerSnapshot();

namespace
{

constexpr uint32_t kMaxCgameRagdolls = 32;
constexpr uint32_t kMaxCgameDebrisPieces = 192;
constexpr uint32_t kMaxCgameDebrisParticles = 768;
constexpr size_t kMaxDebrisBurstsPerSec = 4;
constexpr double kStaleEntityTimeSec = 5.0;
constexpr int kHzAnimMask = 0x1FF;

struct EntRagdollTrack
{
	int modelIndex = -1;
	float lastOrigin[3] = { 0.0f, 0.0f, 0.0f };
	float lastVelocity[3] = { 0.0f, 0.0f, 0.0f };
	double lastMoveTimeSec = 0.0;
	bool hasLastOrigin = false;
	bool wasAlive = false;
	bool deadHandled = false;
	double lastSeenTimeSec = 0.0;
};

std::unordered_map<int, EntRagdollTrack> g_entTracks;
std::deque<std::vector<float>> g_skinArena;
std::deque<double> g_debrisBurstTimes;
bool g_hasSpawnedDebris = false;
float g_lastDebrisOrigin[3] = { 0.0f, 0.0f, 0.0f };
float g_lastDtSec = 0.016f;
double g_elapsedTimeSec = 0.0;
cvar_t *g_clRagdoll = nullptr;
cvar_t *g_clDebris = nullptr;

bool IsRagdollEnabled()
{
	if ( !g_clRagdoll )
		g_clRagdoll = Cvar_Get( "cl_ragdoll", "1", CVAR_ARCHIVE );
	return g_clRagdoll && g_clRagdoll->integer != 0;
}

bool IsDebrisEnabled()
{
	if ( !g_clDebris )
		g_clDebris = Cvar_Get( "cl_debris", "1", CVAR_ARCHIVE );
	return g_clDebris && g_clDebris->integer != 0;
}

inline char LowerAsciiChar( char c )
{
	return ( c >= 'A' && c <= 'Z' ) ? static_cast<char>( c + ( 'a' - 'A' ) ) : c;
}

bool EqualsIcaseAscii( const char *a, const char *b )
{
	if ( !a || !b )
		return false;
	while ( *a && *b )
	{
		if ( LowerAsciiChar( *a++ ) != LowerAsciiChar( *b++ ) )
			return false;
	}
	return *a == '\0' && *b == '\0';
}

bool StartsWithIcaseAscii( const char *hay, const char *prefix )
{
	if ( !hay || !prefix )
		return false;
	while ( *prefix )
	{
		if ( LowerAsciiChar( *hay++ ) != LowerAsciiChar( *prefix++ ) )
			return false;
	}
	return true;
}

bool ContainsIcaseAscii( const char *hay, const char *needle )
{
	if ( !hay || !needle )
		return false;
	if ( !*needle )
		return true;
	for ( const char *p = hay; *p; ++p )
	{
		const char *h = p;
		const char *n = needle;
		while ( *h && *n && LowerAsciiChar( *h ) == LowerAsciiChar( *n ) )
		{
			++h;
			++n;
		}
		if ( !*n )
			return true;
	}
	return false;
}

// Combat death anims that always trigger ragdoll even if the actor died on its first visible frame.
bool IsImmediateCombatDeathAnim( const char *name )
{
	if ( !name || !*name )
		return false;
	if ( EqualsIcaseAscii( name, "long_death" ) || EqualsIcaseAscii( name, "m6_death" ) ||
		 EqualsIcaseAscii( name, "injured-death" ) || EqualsIcaseAscii( name, "informantdeath" ) )
	{
		return true;
	}
	if ( !StartsWithIcaseAscii( name, "death" ) )
		return false;
	if ( EqualsIcaseAscii( name, "death_spawn" ) || EqualsIcaseAscii( name, "death_alcove" ) ||
		 EqualsIcaseAscii( name, "death-window" ) || StartsWithIcaseAscii( name, "death-hanging" ) ||
		 StartsWithIcaseAscii( name, "death_gib" ) || EqualsIcaseAscii( name, "death_a_idle" ) ||
		 EqualsIcaseAscii( name, "death_b_idle" ) )
	{
		return false;
	}
	return true;
}

// Any dead-state anim (includes post-death idle loops so an active ragdoll stays active).
bool IsDeadStateAnim( const char *name )
{
	if ( IsImmediateCombatDeathAnim( name ) )
		return true;
	return EqualsIcaseAscii( name, "dead" ) || EqualsIcaseAscii( name, "death_a_idle" ) ||
		   EqualsIcaseAscii( name, "death_b_idle" ) || StartsWithIcaseAscii( name, "dead_ground" );
}

void BuildEntityAxisFromAngles( const float angles[3], float outAxis[9] )
{
	vec3_t ang = { angles[0], angles[1], angles[2] };
	vec3_t axis[3];
	AnglesToAxis( ang, axis );
	std::memcpy( outAxis, axis, 9 * sizeof( float ) );
}

void ComputeFallbackCapsuleDims( const hz_sv::HazardServer &sv,
								 const hz_sv::EntitySnapshot &e,
								 float &outHeight,
								 float &outRadius )
{
	float mins[3] = { 0.0f, 0.0f, 0.0f };
	float maxs[3] = { 0.0f, 0.0f, 0.0f };
	const float entScale = ( e.scale > 0.0f ) ? e.scale : 1.0f;
	hz_sv::ModelBoundsForScale( sv, e.modelIndex, entScale, mins, maxs );

	float h = maxs[2] - mins[2];
	float r = 0.5f * std::max( maxs[0] - mins[0], maxs[1] - mins[1] );
	if ( h < 24.0f && ( e.maxs[2] - e.mins[2] ) > h )
	{
		h = e.maxs[2] - e.mins[2];
		r = 0.5f * std::max( e.maxs[0] - e.mins[0], e.maxs[1] - e.mins[1] );
	}
	outHeight = std::clamp( h > 24.0f ? h : 68.0f, 44.0f, 88.0f );
	outRadius = std::clamp( r > 6.0f ? r : 14.0f, 10.0f, 18.0f );
}

} // namespace

void CG_Ragdoll_Init( const char *mapName )
{
	g_entTracks.clear();
	g_skinArena.clear();
	g_debrisBurstTimes.clear();
	g_hasSpawnedDebris = false;
	g_elapsedTimeSec = 0.0;
	g_lastDtSec = 0.016f;
	hz_sv::RagdollHost_Init( mapName, kMaxCgameRagdolls, kMaxCgameDebrisPieces, kMaxCgameDebrisParticles );
}

void CG_Ragdoll_Shutdown()
{
	g_entTracks.clear();
	g_skinArena.clear();
	g_debrisBurstTimes.clear();
	g_hasSpawnedDebris = false;
	hz_sv::RagdollHost_Shutdown();
}

bool CG_Ragdoll_Step( float dtSec )
{
	g_skinArena.clear();
	if ( dtSec <= 0.0f )
		return false;

	g_lastDtSec = std::clamp( dtSec, 0.001f, 0.1f );
	g_elapsedTimeSec += g_lastDtSec;

	const bool ragdollOn = IsRagdollEnabled();
	const bool debrisOn = IsDebrisEnabled();

	bool willStepRagdoll = false;
	if ( !ragdollOn )
	{
		for ( auto &kv : g_entTracks )
			kv.second.deadHandled = false;
	}
	else
	{
		for ( auto it = g_entTracks.begin(); it != g_entTracks.end(); )
		{
			if ( g_elapsedTimeSec - it->second.lastSeenTimeSec > kStaleEntityTimeSec )
			{
				hz_sv::RagdollHost_DestroyRagdoll( it->first );
				it = g_entTracks.erase( it );
			}
			else
			{
				if ( it->second.deadHandled && hz_sv::RagdollHost_HasRagdoll( it->first ) )
					willStepRagdoll = true;
				++it;
			}
		}
	}

	bool willStepDebris = false;
	if ( debrisOn && !willStepRagdoll && g_hasSpawnedDebris )
	{
		static std::vector<hz_sv::DebrisRenderQuad> probeAlpha;
		static std::vector<hz_sv::DebrisRenderQuad> probeAdd;
		hz_sv::DebrisHost_CollectRenderQuads( g_lastDebrisOrigin, probeAlpha, probeAdd );
		willStepDebris = !probeAlpha.empty() || !probeAdd.empty();
		if ( !willStepDebris )
			g_hasSpawnedDebris = false;
	}

	hz_sv::RagdollHost_Step( g_lastDtSec, ragdollOn, debrisOn );
	return willStepRagdoll || willStepDebris;
}

bool CG_Ragdoll_ApplyOrSpawn( int entNum,
							  const hz_sv::EntitySnapshot &e,
							  const float *animWorldBones,
							  int numWorldBones,
							  refEntity_t &outRe,
							  bool &outAppliedTransform )
{
	outAppliedTransform = false;
	hz_sv::HazardServer *sv = hz_sv::ActiveServer();
	if ( !sv || entNum < 0 || e.bmodel || e.hidden || e.modelIndex <= 0 || !IsRagdollEnabled() )
		return false;

	EntRagdollTrack &track = g_entTracks[entNum];
	track.lastSeenTimeSec = g_elapsedTimeSec;
	if ( track.modelIndex != e.modelIndex )
	{
		if ( track.deadHandled )
			hz_sv::RagdollHost_DestroyRagdoll( entNum );
		track.modelIndex = e.modelIndex;
		track.hasLastOrigin = false;
		track.wasAlive = false;
		track.deadHandled = false;
		track.lastMoveTimeSec = g_elapsedTimeSec;
	}

	// Compute framerate-invariant entity velocity across 20 Hz server origin updates (REF-01).
	if ( track.hasLastOrigin )
	{
		const float dx = e.origin[0] - track.lastOrigin[0];
		const float dy = e.origin[1] - track.lastOrigin[1];
		const float dz = e.origin[2] - track.lastOrigin[2];
		const float distSq = dx * dx + dy * dy + dz * dz;
		if ( distSq >= 128.0f * 128.0f )
		{
			track.lastVelocity[0] = track.lastVelocity[1] = track.lastVelocity[2] = 0.0f;
			track.lastMoveTimeSec = g_elapsedTimeSec;
		}
		else if ( distSq > 1e-4f )
		{
			const float tickDt = std::clamp( static_cast<float>( g_elapsedTimeSec - track.lastMoveTimeSec ), 0.02f, 0.25f );
			const float invDt = 1.0f / tickDt;
			const float vx = std::clamp( dx * invDt, -500.0f, 500.0f );
			const float vy = std::clamp( dy * invDt, -500.0f, 500.0f );
			const float vz = std::clamp( dz * invDt, -500.0f, 500.0f );
			const float alpha = 1.0f - std::exp( -tickDt / 0.08f );
			track.lastVelocity[0] += ( vx - track.lastVelocity[0] ) * alpha;
			track.lastVelocity[1] += ( vy - track.lastVelocity[1] ) * alpha;
			track.lastVelocity[2] += ( vz - track.lastVelocity[2] ) * alpha;
			track.lastMoveTimeSec = g_elapsedTimeSec;
		}
		else if ( ( g_elapsedTimeSec - track.lastMoveTimeSec ) > 0.08 )
		{
			const float decay = std::exp( -g_lastDtSec / 0.12f );
			track.lastVelocity[0] *= decay;
			track.lastVelocity[1] *= decay;
			track.lastVelocity[2] *= decay;
		}
	}
	else
	{
		track.lastMoveTimeSec = g_elapsedTimeSec;
	}
	track.lastOrigin[0] = e.origin[0];
	track.lastOrigin[1] = e.origin[1];
	track.lastOrigin[2] = e.origin[2];
	track.hasLastOrigin = true;

	const char *animName = hz_sv::ModelAnimName( *sv, e.modelIndex, e.anim & kHzAnimMask );
	bool isDeadState = IsDeadStateAnim( animName );
	bool immediateDeath = IsImmediateCombatDeathAnim( animName );

	if ( e.number == 0 )
	{
		const hz_sv::PlayerSnapshot &ps = CG_GetFramePlayerSnapshot();
		if ( ps.valid && ps.health <= 0 )
		{
			isDeadState = true;
			immediateDeath = true;
		}
	}

	if ( !isDeadState )
	{
		track.wasAlive = true;
		if ( track.deadHandled )
		{
			hz_sv::RagdollHost_DestroyRagdoll( entNum );
			track.deadHandled = false;
		}
		return false;
	}

	// Do not ragdoll pre-posed static corpses unless they transitioned from a living anim
	// or entered an explicit combat death animation.
	if ( !track.deadHandled && !track.wasAlive && !immediateDeath )
		return false;

	float entAxis[9];
	BuildEntityAxisFromAngles( e.angles, entAxis );

	if ( !track.deadHandled )
	{
		hz_sv::RagdollSpawnRequest req;
		req.entityNum = entNum;
		req.modelIndex = e.modelIndex;
		req.entityOrigin[0] = e.origin[0];
		req.entityOrigin[1] = e.origin[1];
		req.entityOrigin[2] = e.origin[2];
		std::memcpy( req.entityAxis, entAxis, sizeof( req.entityAxis ) );
		const float entS = ( e.scale > 0.05f && e.scale < 20.0f ) ? e.scale : 1.0f;
		req.entityScale[0] = entS;
		req.entityScale[1] = entS;
		req.entityScale[2] = entS;
		req.initialVelocity[0] = track.lastVelocity[0];
		req.initialVelocity[1] = track.lastVelocity[1];
		req.initialVelocity[2] = track.lastVelocity[2];

		if ( ContainsIcaseAscii( animName, "knockback" ) )
		{
			req.deathImpulse[0] = -entAxis[0] * 140.0f;
			req.deathImpulse[1] = -entAxis[1] * 140.0f;
			req.deathImpulse[2] = -entAxis[2] * 140.0f + 45.0f;
		}
		else if ( ContainsIcaseAscii( animName, "knockforward" ) )
		{
			req.deathImpulse[0] = entAxis[0] * 140.0f;
			req.deathImpulse[1] = entAxis[1] * 140.0f;
			req.deathImpulse[2] = entAxis[2] * 140.0f + 35.0f;
		}
		else
		{
			req.deathImpulse[0] = track.lastVelocity[0] * 0.45f;
			req.deathImpulse[1] = track.lastVelocity[1] * 0.45f;
			req.deathImpulse[2] = track.lastVelocity[2] * 0.35f + 25.0f;
		}

		req.animWorldBones = animWorldBones;
		req.numWorldBones = numWorldBones;
		ComputeFallbackCapsuleDims( *sv, e, req.fallbackHeight, req.fallbackRadius );

		const bool spawned = hz_sv::RagdollHost_SpawnOrFallback( *sv, req );
		track.deadHandled = true;
		if ( !spawned )
			return false;
	}

	if ( !hz_sv::RagdollHost_HasRagdoll( entNum ) )
		return false;

	if ( hz_sv::RagdollHost_HasFallbackBody( entNum ) )
	{
		float simOrg[3];
		float simAxis[9];
		if ( !hz_sv::RagdollHost_ReadFallbackTransform( entNum, simOrg, simAxis ) )
			return false;

		outRe.origin[0] = simOrg[0];
		outRe.origin[1] = simOrg[1];
		outRe.origin[2] = simOrg[2];
		outRe.oldorigin[0] = simOrg[0];
		outRe.oldorigin[1] = simOrg[1];
		outRe.oldorigin[2] = simOrg[2];

		const float s = ( e.scale > 0.0f ) ? e.scale : 1.0f;
		for ( int r = 0; r < 3; ++r )
		{
			for ( int c = 0; c < 3; ++c )
				outRe.axis[r][c] = simAxis[r * 3 + c] * s;
		}
		if ( std::fabs( s - 1.0f ) > 1e-4f )
			outRe.nonNormalizedAxes = qtrue;
		outAppliedTransform = true;
		return true;
	}

	g_skinArena.emplace_back();
	std::vector<float> &buf = g_skinArena.back();
	int numBones = 0;
	if ( !hz_sv::RagdollHost_ReadSkinMatrices( *sv, entNum, e.modelIndex, e.origin, entAxis, e.scale, buf, numBones ) )
	{
		g_skinArena.pop_back();
		return false;
	}
	outRe.dfoSkinMatrices = buf.data();
	outRe.numDfoBones = numBones;
	outAppliedTransform = false;
	return true;
}

void CG_Debris_SpawnExplosion( const float origin[3],
							   const float normal[3],
							   float radius,
							   float intensity,
							   bool metal,
							   bool hotEmbers,
							   int pieceCount )
{
	if ( !origin || !std::isfinite( origin[0] ) || !std::isfinite( origin[1] ) || !std::isfinite( origin[2] ) )
		return;
	if ( !IsDebrisEnabled() )
		return;

	while ( !g_debrisBurstTimes.empty() && ( g_elapsedTimeSec - g_debrisBurstTimes.front() ) > 1.0 )
		g_debrisBurstTimes.pop_front();
	if ( g_debrisBurstTimes.size() >= kMaxDebrisBurstsPerSec )
		return;
	g_debrisBurstTimes.push_back( g_elapsedTimeSec );
	g_hasSpawnedDebris = true;
	g_lastDebrisOrigin[0] = origin[0];
	g_lastDebrisOrigin[1] = origin[1];
	g_lastDebrisOrigin[2] = origin[2];

	const float defaultNormal[3] = { 0.0f, 0.0f, 1.0f };
	const float *nrm = ( normal && std::isfinite( normal[0] ) && std::isfinite( normal[1] ) && std::isfinite( normal[2] ) )
		? normal : defaultNormal;

	hz_sv::DebrisHost_SpawnExplosion(
		origin,
		nrm,
		std::clamp( radius, 16.0f, 160.0f ),
		std::clamp( intensity, 0.4f, 2.0f ),
		metal,
		hotEmbers,
		std::clamp( pieceCount, 4, 24 ) );
}

void CG_Debris_Render( const float viewOrg[3],
					   DebrisResolveShaderFn resolveShader,
					   DebrisSubmitFxFn submitFx )
{
	if ( !viewOrg || !resolveShader || !submitFx || !IsDebrisEnabled() )
		return;

	static std::vector<hz_sv::DebrisRenderQuad> rawAlpha;
	static std::vector<hz_sv::DebrisRenderQuad> rawAdd;
	hz_sv::DebrisHost_CollectRenderQuads( viewOrg, rawAlpha, rawAdd );
	if ( rawAlpha.empty() && rawAdd.empty() )
		return;

	const int32_t whiteShader = resolveShader( "white" );
	if ( whiteShader <= 0 )
		return;

	static std::vector<refFxInstance_t> alphaBatch;
	static std::vector<refFxInstance_t> addBatch;
	alphaBatch.resize( rawAlpha.size() );
	for ( size_t i = 0; i < rawAlpha.size(); ++i )
	{
		std::memcpy( alphaBatch[i].posRadius, rawAlpha[i].posRadius, sizeof( float ) * 4 );
		std::memcpy( alphaBatch[i].axisOrEnd, rawAlpha[i].axisOrEnd, sizeof( float ) * 4 );
		std::memcpy( alphaBatch[i].color, rawAlpha[i].color, sizeof( float ) * 4 );
		std::memcpy( alphaBatch[i].fxParams, rawAlpha[i].fxParams, sizeof( float ) * 4 );
		std::memcpy( alphaBatch[i].fireParams, rawAlpha[i].fireParams, sizeof( float ) * 4 );
	}
	addBatch.resize( rawAdd.size() );
	for ( size_t i = 0; i < rawAdd.size(); ++i )
	{
		std::memcpy( addBatch[i].posRadius, rawAdd[i].posRadius, sizeof( float ) * 4 );
		std::memcpy( addBatch[i].axisOrEnd, rawAdd[i].axisOrEnd, sizeof( float ) * 4 );
		std::memcpy( addBatch[i].color, rawAdd[i].color, sizeof( float ) * 4 );
		std::memcpy( addBatch[i].fxParams, rawAdd[i].fxParams, sizeof( float ) * 4 );
		std::memcpy( addBatch[i].fireParams, rawAdd[i].fireParams, sizeof( float ) * 4 );
	}

	if ( !alphaBatch.empty() )
		submitFx( whiteShader, alphaBatch.data(), static_cast<int32_t>( alphaBatch.size() ), RFX_FLAG_BLEND_ALPHA );
	if ( !addBatch.empty() )
		submitFx( whiteShader, addBatch.data(), static_cast<int32_t>( addBatch.size() ), RFX_FLAG_BLEND_ADDITIVE );
}
