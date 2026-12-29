// PHY-01: ef2_cgame cosmetic JoltPhysics ragdoll implementation.

#include "src/game/cgame/cg_ragdoll.h"

#include "core/q_shared.h"
#include "core/qcommon.h"
#include "physics/debris_pool.h"
#include "physics/ragdoll_system.h"
#include "physics/sv_physics_bridge.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{

constexpr uint32_t kMaxCgameRagdolls = 32;
constexpr uint32_t kMaxCgameDebrisPieces = 192;
constexpr uint32_t kMaxCgameDebrisParticles = 768;
constexpr size_t kMaxDebrisBurstsPerSec = 4;
constexpr double kStaleEntityTimeSec = 5.0;
constexpr int kEf2AnimMask = 0x1FF;

// Procedural FX mode flags matching assets/shaders/glsl/fx_particle.frag.
constexpr float kDebrisModeSparkStreak = static_cast<float>( RFX_MODE_VELOCITY_STREAK | ( 4 << 3 ) );
constexpr float kDebrisModeSmokePuff   = static_cast<float>( RFX_MODE_BILLBOARD | ( 4 << 3 ) );
constexpr float kDebrisModeEmberMote   = static_cast<float>( RFX_MODE_BILLBOARD | ( 8 << 3 ) );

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

df3::physics::RagdollSystem g_ragdollSys;
df3::physics::DebrisPool g_debrisPool;
std::unordered_map<int, EntRagdollTrack> g_entTracks;
std::deque<std::vector<float>> g_skinArena;
std::deque<double> g_debrisBurstTimes;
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

bool EnsureRagdollReady()
{
	if ( !IsRagdollEnabled() )
		return false;
	if ( !g_ragdollSys.IsInitialized() )
	{
		df3::physics::PhysicsWorld *world = DF3_Physics_EnsureReady();
		if ( !world || !g_ragdollSys.InitShared( *world, kMaxCgameRagdolls ) )
			return false;
	}
	return true;
}

bool EnsureDebrisReady()
{
	if ( !IsDebrisEnabled() )
		return false;
	if ( !g_debrisPool.IsInitialized() )
	{
		df3::physics::PhysicsWorld *world = DF3_Physics_EnsureReady();
		if ( !world || !g_debrisPool.InitShared( *world, kMaxCgameDebrisPieces, kMaxCgameDebrisParticles ) )
			return false;
	}
	return true;
}

std::string LowerStr( const char *s )
{
	if ( !s )
		return {};
	std::string out( s );
	for ( char &c : out )
		c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
	return out;
}

bool StartsWith( const std::string &s, const char *prefix )
{
	const size_t n = std::strlen( prefix );
	return s.size() >= n && s.compare( 0, n, prefix ) == 0;
}

// Combat death anims that always trigger ragdoll even if the actor died on its first visible frame.
bool IsImmediateCombatDeathAnim( const std::string &low )
{
	if ( low.empty() )
		return false;
	if ( low == "long_death" || low == "m6_death" || low == "injured-death" || low == "informantdeath" )
		return true;
	if ( !StartsWith( low, "death" ) )
		return false;
	if ( low == "death_spawn" || low == "death_alcove" || low == "death-window" ||
		 StartsWith( low, "death-hanging" ) || StartsWith( low, "death_gib" ) ||
		 low == "death_a_idle" || low == "death_b_idle" )
	{
		return false;
	}
	return true;
}

// Any dead-state anim (includes post-death idle loops so an active ragdoll stays active).
bool IsDeadStateAnim( const std::string &low )
{
	if ( IsImmediateCombatDeathAnim( low ) )
		return true;
	return low == "dead" || low == "death_a_idle" || low == "death_b_idle" ||
		   StartsWith( low, "dead_ground" );
}

void BuildEntityAxisFromAngles( const float angles[3], float outAxis[9] )
{
	vec3_t ang = { angles[0], angles[1], angles[2] };
	vec3_t axis[3];
	AnglesToAxis( ang, axis );
	std::memcpy( outAxis, axis, 9 * sizeof( float ) );
}

void ComputeFallbackCapsuleDims( const dfo_model::ModelDef &md,
								 const ef2_sv::EntitySnapshot &e,
								 float &outHeight,
								 float &outRadius )
{
	float mins[3] = { 0.0f, 0.0f, 0.0f };
	float maxs[3] = { 0.0f, 0.0f, 0.0f };
	const float entScale = ( e.scale > 0.0f ) ? e.scale : 1.0f;
	md.CalculateBounds( entScale, mins, maxs );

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
	g_elapsedTimeSec = 0.0;
	g_lastDtSec = 0.016f;
	g_ragdollSys.Shutdown();
	g_debrisPool.Shutdown();

	if ( mapName && *mapName )
		DF3_Physics_SetMap( mapName, false );

	EnsureRagdollReady();
	EnsureDebrisReady();
}

void CG_Ragdoll_Shutdown()
{
	g_entTracks.clear();
	g_skinArena.clear();
	g_debrisBurstTimes.clear();
	g_ragdollSys.Shutdown();
	g_debrisPool.Shutdown();
}

void CG_Ragdoll_Step( float dtSec )
{
	g_skinArena.clear();
	g_lastDtSec = std::clamp( dtSec, 0.001f, 0.1f );
	g_elapsedTimeSec += g_lastDtSec;

	const bool ragdollOn = IsRagdollEnabled();
	const bool debrisOn = IsDebrisEnabled();

	if ( !ragdollOn )
	{
		if ( g_ragdollSys.IsInitialized() && g_ragdollSys.ActiveCount() > 0 )
			g_ragdollSys.ClearRagdolls();
		for ( auto &kv : g_entTracks )
			kv.second.deadHandled = false;
	}
	else
	{
		for ( auto it = g_entTracks.begin(); it != g_entTracks.end(); )
		{
			if ( g_elapsedTimeSec - it->second.lastSeenTimeSec > kStaleEntityTimeSec )
			{
				if ( g_ragdollSys.IsInitialized() )
					g_ragdollSys.DestroyRagdoll( it->first );
				it = g_entTracks.erase( it );
			}
			else
			{
				++it;
			}
		}
	}

	if ( !debrisOn && g_debrisPool.IsInitialized() &&
		 ( g_debrisPool.ActivePieceCount() > 0 || g_debrisPool.ActiveParticleCount() > 0 ) )
	{
		g_debrisPool.ClearDynamic();
	}

	if ( !ragdollOn && !debrisOn )
		return;

	const bool stepDebris = debrisOn && g_debrisPool.IsInitialized() &&
		( g_debrisPool.ActivePieceCount() > 0 || g_debrisPool.ActiveParticleCount() > 0 );
	const bool stepRagdoll = ragdollOn && g_ragdollSys.IsInitialized() && g_ragdollSys.ActiveCount() > 0;
	if ( !stepDebris && !stepRagdoll )
		return;

	if ( stepDebris )
		g_debrisPool.PreStep( g_lastDtSec );

	const float physDt = std::clamp( g_lastDtSec, 0.0f, 0.05f );
	DF3_Physics_Step( physDt );

	if ( stepDebris )
		g_debrisPool.PostStep( g_lastDtSec, physDt, nullptr );
}

bool CG_Ragdoll_ApplyOrSpawn( int entNum,
							  const dfo_model::ModelDef &md,
							  const ef2_sv::EntitySnapshot &e,
							  const std::vector<dfo_anim::Mat3x4> &animWorldBones,
							  refEntity_t &outRe,
							  bool &outAppliedTransform )
{
	outAppliedTransform = false;
	if ( entNum < 0 || e.bmodel || e.hidden || !EnsureRagdollReady() )
		return false;

	EntRagdollTrack &track = g_entTracks[entNum];
	track.lastSeenTimeSec = g_elapsedTimeSec;
	if ( track.modelIndex != e.modelIndex )
	{
		if ( track.deadHandled )
			g_ragdollSys.DestroyRagdoll( entNum );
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

	const std::string animLow = LowerStr( md.AnimNameForNum( e.anim & kEf2AnimMask ) );
	bool isDeadState = IsDeadStateAnim( animLow );
	bool immediateDeath = IsImmediateCombatDeathAnim( animLow );

	if ( e.number == 0 )
	{
		if ( ef2_sv::Ef2Server *sv = ef2_sv::ActiveServer() )
		{
			ef2_sv::PlayerSnapshot ps;
			if ( sv->GetPlayerSnapshot( ps ) && ps.valid && ps.health <= 0 )
			{
				isDeadState = true;
				immediateDeath = true;
			}
		}
	}

	if ( !isDeadState )
	{
		track.wasAlive = true;
		if ( track.deadHandled )
		{
			g_ragdollSys.DestroyRagdoll( entNum );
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
		df3::physics::RagdollSpawnDesc desc;
		desc.entityNum = entNum;
		desc.entityOrigin[0] = e.origin[0];
		desc.entityOrigin[1] = e.origin[1];
		desc.entityOrigin[2] = e.origin[2];
		std::memcpy( desc.entityAxis, entAxis, sizeof( desc.entityAxis ) );
		const float entS = ( e.scale > 0.05f && e.scale < 20.0f ) ? e.scale : 1.0f;
		desc.entityScale[0] = entS;
		desc.entityScale[1] = entS;
		desc.entityScale[2] = entS;
		desc.initialVelocity[0] = track.lastVelocity[0];
		desc.initialVelocity[1] = track.lastVelocity[1];
		desc.initialVelocity[2] = track.lastVelocity[2];

		// Entity forward in DF3 world space is axis[0] (row 0 of entAxis).
		if ( animLow.find( "knockback" ) != std::string::npos )
		{
			desc.deathImpulse[0] = -entAxis[0] * 140.0f;
			desc.deathImpulse[1] = -entAxis[1] * 140.0f;
			desc.deathImpulse[2] = -entAxis[2] * 140.0f + 45.0f;
		}
		else if ( animLow.find( "knockforward" ) != std::string::npos )
		{
			desc.deathImpulse[0] = entAxis[0] * 140.0f;
			desc.deathImpulse[1] = entAxis[1] * 140.0f;
			desc.deathImpulse[2] = entAxis[2] * 140.0f + 35.0f;
		}
		else
		{
			desc.deathImpulse[0] = track.lastVelocity[0] * 0.45f;
			desc.deathImpulse[1] = track.lastVelocity[1] * 0.45f;
			desc.deathImpulse[2] = track.lastVelocity[2] * 0.35f + 25.0f;
		}

		bool spawned = false;
		if ( !md.skeleton.nodes.empty() && animWorldBones.size() >= md.skeleton.BoneCount() )
			spawned = g_ragdollSys.SpawnRagdoll( desc, md.skeleton, animWorldBones );

		if ( !spawned && md.skeleton.BoneCount() >= 8 )
		{
			float capHeight = 68.0f;
			float capRadius = 14.0f;
			ComputeFallbackCapsuleDims( md, e, capHeight, capRadius );
			if ( capHeight >= 36.0f )
				spawned = g_ragdollSys.SpawnRigidCapsuleFallback( desc, capHeight, capRadius );
		}

		track.deadHandled = true;
		if ( !spawned )
			return false;
	}

	if ( !g_ragdollSys.HasRagdoll( entNum ) )
		return false;

	if ( g_ragdollSys.HasFallbackBody( entNum ) )
	{
		float simOrg[3];
		float simAxis[9];
		if ( !g_ragdollSys.ReadFallbackTransform( entNum, simOrg, simAxis ) )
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

	if ( md.skeleton.nodes.empty() )
		return false;

	const float entS = ( e.scale > 0.05f && e.scale < 20.0f ) ? e.scale : 1.0f;
	const float scaleVec[3] = { entS, entS, entS };
	std::vector<dfo_anim::Mat3x4> ragdollWorld;
	if ( !g_ragdollSys.ReadModelBoneMatrices( entNum, e.origin, entAxis, md.skeleton, ragdollWorld, scaleVec ) )
		return false;

	std::vector<dfo_anim::Mat3x4> skinMats;
	dfo_anim::ComputeSkinMatrices( md.skeleton, ragdollWorld, skinMats );
	if ( skinMats.empty() )
		return false;

	g_skinArena.emplace_back( skinMats.size() * 12u );
	std::vector<float> &buf = g_skinArena.back();
	for ( size_t b = 0; b < skinMats.size(); ++b )
		std::memcpy( buf.data() + b * 12u, skinMats[b].m, sizeof( float ) * 12u );
	outRe.dfoSkinMatrices = buf.data();
	outRe.numDfoBones = static_cast<int>( skinMats.size() );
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
	if ( !EnsureDebrisReady() )
		return;

	while ( !g_debrisBurstTimes.empty() && ( g_elapsedTimeSec - g_debrisBurstTimes.front() ) > 1.0 )
		g_debrisBurstTimes.pop_front();
	if ( g_debrisBurstTimes.size() >= kMaxDebrisBurstsPerSec )
		return;
	g_debrisBurstTimes.push_back( g_elapsedTimeSec );

	const float defaultNormal[3] = { 0.0f, 0.0f, 1.0f };
	const float *nrm = ( normal && std::isfinite( normal[0] ) && std::isfinite( normal[1] ) && std::isfinite( normal[2] ) )
		? normal : defaultNormal;

	g_debrisPool.SpawnExplosionBurst(
		origin,
		nrm,
		std::clamp( radius, 16.0f, 160.0f ),
		std::clamp( intensity, 0.4f, 2.0f ),
		metal ? df3::physics::DebrisKind::Metal : df3::physics::DebrisKind::Rock,
		hotEmbers,
		std::clamp( pieceCount, 4, 24 ),
		0 );
}

void CG_Debris_Render( const float viewOrg[3],
					   DebrisResolveShaderFn resolveShader,
					   DebrisSubmitFxFn submitFx )
{
	if ( !viewOrg || !resolveShader || !submitFx || !g_debrisPool.IsInitialized() )
		return;
	if ( g_debrisPool.ActivePieceCount() == 0 && g_debrisPool.ActiveParticleCount() == 0 )
		return;

	const int32_t whiteShader = resolveShader( "white" );
	if ( whiteShader <= 0 )
		return;

	static std::vector<refFxInstance_t> alphaBatch;
	static std::vector<refFxInstance_t> addBatch;
	alphaBatch.clear();
	addBatch.clear();

	constexpr float kMaxDrawDistSq = 3500.0f * 3500.0f;

	for ( const df3::physics::DebrisPiece &p : g_debrisPool.Pieces() )
	{
		if ( !p.active || !p.bodySpawned || p.alpha <= 0.02f || p.scaleFade <= 0.05f )
			continue;
		const float dx = p.position[0] - viewOrg[0];
		const float dy = p.position[1] - viewOrg[1];
		const float dz = p.position[2] - viewOrg[2];
		if ( dx * dx + dy * dy + dz * dz > kMaxDrawDistSq )
			continue;

		// Extract tumbling quad normal (local +Z) and in-plane roll from unit quaternion.
		const float qx = p.rotationXYZW[0];
		const float qy = p.rotationXYZW[1];
		const float qz = p.rotationXYZW[2];
		const float qw = p.rotationXYZW[3];
		const float nzX = 2.0f * ( qx * qz + qw * qy );
		const float nzY = 2.0f * ( qy * qz - qw * qx );
		const float nzZ = 1.0f - 2.0f * ( qx * qx + qy * qy );
		const float rxX = 1.0f - 2.0f * ( qy * qy + qz * qz );
		const float rxY = 2.0f * ( qx * qy + qw * qz );
		const float rollRad = std::atan2( rxY, rxX );

		const float rad = std::max( 1.2f, std::max( p.scale[0], p.scale[1] ) * p.scaleFade );
		const bool isMetal = ( p.kind == df3::physics::DebrisKind::Metal );
		const float baseR = isMetal ? 0.34f : 0.30f;
		const float baseG = isMetal ? 0.37f : 0.27f;
		const float baseB = isMetal ? 0.42f : 0.24f;

		refFxInstance_t chunk{};
		chunk.posRadius[0] = p.position[0];
		chunk.posRadius[1] = p.position[1];
		chunk.posRadius[2] = p.position[2];
		chunk.posRadius[3] = rad;
		chunk.axisOrEnd[0] = nzX;
		chunk.axisOrEnd[1] = nzY;
		chunk.axisOrEnd[2] = nzZ;
		chunk.axisOrEnd[3] = rollRad;
		chunk.color[0] = baseR * p.tintRGBA[0] + p.heat * 1.15f;
		chunk.color[1] = baseG * p.tintRGBA[1] + p.heat * 0.42f;
		chunk.color[2] = baseB * p.tintRGBA[2] + p.heat * 0.08f;
		chunk.color[3] = std::clamp( p.alpha, 0.0f, 1.0f );
		chunk.fxParams[0] = static_cast<float>( RFX_MODE_ORIENTED_QUAD );
		chunk.fxParams[1] = -1.0f;
		chunk.fxParams[2] = 1.0f;
		chunk.fxParams[3] = p.ageSec;
		alphaBatch.push_back( chunk );

		if ( p.heat > 0.18f )
		{
			refFxInstance_t glow{};
			glow.posRadius[0] = p.position[0];
			glow.posRadius[1] = p.position[1];
			glow.posRadius[2] = p.position[2];
			glow.posRadius[3] = rad * ( 1.45f + p.heat * 0.8f );
			glow.color[0] = 1.45f * p.heat;
			glow.color[1] = 0.58f * p.heat;
			glow.color[2] = 0.14f * p.heat;
			glow.color[3] = std::clamp( p.heat * p.alpha * 0.85f, 0.0f, 1.0f );
			glow.fxParams[0] = kDebrisModeEmberMote;
			glow.fxParams[1] = 10.0f;
			glow.fxParams[2] = 1.0f;
			glow.fxParams[3] = p.ageSec;
			glow.fireParams[2] = 0.85f;
			addBatch.push_back( glow );
		}
	}

	for ( const df3::physics::DebrisParticle &pt : g_debrisPool.Particles() )
	{
		if ( pt.lifetimeSec <= 1e-4f || pt.ageSec >= pt.lifetimeSec )
			continue;
		const float dx = pt.position[0] - viewOrg[0];
		const float dy = pt.position[1] - viewOrg[1];
		const float dz = pt.position[2] - viewOrg[2];
		if ( dx * dx + dy * dy + dz * dz > kMaxDrawDistSq )
			continue;

		const float t = std::clamp( pt.ageSec / pt.lifetimeSec, 0.0f, 1.0f );
		const float radius = std::max( 0.4f, pt.radius + ( pt.endRadius - pt.radius ) * t );
		const float fade = std::clamp( pt.color[3] * ( 1.0f - t ), 0.0f, 1.0f );
		if ( fade <= 0.01f )
			continue;

		refFxInstance_t inst{};
		inst.posRadius[0] = pt.position[0];
		inst.posRadius[1] = pt.position[1];
		inst.posRadius[2] = pt.position[2];
		inst.posRadius[3] = radius;
		inst.fxParams[2] = 1.0f;
		inst.fxParams[3] = pt.ageSec;

		if ( pt.kind == df3::physics::ParticleKind::Spark )
		{
			float vx = pt.velocity[0];
			float vy = pt.velocity[1];
			float vz = pt.velocity[2];
			const float spd = std::sqrt( vx * vx + vy * vy + vz * vz );
			const float streakLen = std::clamp( spd * 0.032f, 3.0f, 34.0f );
			const float invSpd = ( spd > 1e-3f ) ? ( streakLen / spd ) : 0.0f;
			inst.posRadius[3] = std::max( 0.55f, radius * 0.75f );
			inst.axisOrEnd[0] = pt.position[0] - vx * invSpd;
			inst.axisOrEnd[1] = pt.position[1] - vy * invSpd;
			inst.axisOrEnd[2] = pt.position[2] - vz * invSpd;
			inst.axisOrEnd[3] = inst.posRadius[3] * 0.35f;
			inst.color[0] = pt.color[0] * 1.45f;
			inst.color[1] = pt.color[1] * 1.35f;
			inst.color[2] = pt.color[2] * 1.25f;
			inst.color[3] = fade;
			inst.fxParams[0] = kDebrisModeSparkStreak;
			inst.fxParams[1] = 8.0f;
			addBatch.push_back( inst );
		}
		else if ( pt.kind == df3::physics::ParticleKind::Glint )
		{
			inst.color[0] = pt.color[0] * 1.35f;
			inst.color[1] = pt.color[1] * 1.35f;
			inst.color[2] = pt.color[2] * 1.45f;
			inst.color[3] = fade;
			inst.fxParams[0] = kDebrisModeEmberMote;
			inst.fxParams[1] = 6.0f;
			inst.fireParams[2] = 0.85f;
			addBatch.push_back( inst );
		}
		else
		{
			inst.axisOrEnd[3] = pt.rotationRad;
			inst.color[0] = pt.color[0];
			inst.color[1] = pt.color[1];
			inst.color[2] = pt.color[2];
			inst.color[3] = fade * 0.65f;
			inst.fxParams[0] = kDebrisModeSmokePuff;
			inst.fxParams[1] = 16.0f;
			inst.fireParams[1] = pt.spinRadPerSec;
			inst.fireParams[2] = 0.85f;
			alphaBatch.push_back( inst );
		}
	}

	if ( !alphaBatch.empty() )
		submitFx( whiteShader, alphaBatch.data(), static_cast<int32_t>( alphaBatch.size() ), RFX_FLAG_BLEND_ALPHA );
	if ( !addBatch.empty() )
		submitFx( whiteShader, addBatch.data(), static_cast<int32_t>( addBatch.size() ), RFX_FLAG_BLEND_ADDITIVE );
}
