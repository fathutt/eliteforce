/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "combat_hit_pipeline.h"
#include "ai_unified.h"
#include "borg_adapt.h"
#include "cloak_system.h"
#include "dmg_cascade.h"
#include "ship_deck_graph.h"
#include "surfaceflags.h"

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "actor.h"
#include "archive.h"
#include "player.h"
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <sstream>

namespace hz_sim
{
namespace
{

// Exact Ritual surfaceflags.h & sim_shared.h constants (never Q3A flags).
constexpr int kSurfMetalMask      = SURF_TYPE_METAL | SURF_TYPE_METAL_DUCT | SURF_TYPE_GRILL | SURF_TYPE_METAL_HOLLOW;
constexpr int kSurfRockBit        = SURF_TYPE_ROCK;
constexpr int kModCrush           = 3;
constexpr int kModCrushEveryFrame = 4;
constexpr int kModExplosion       = 10;
constexpr int kModExplodeWall     = 11;
constexpr int kModRocket          = 16;
constexpr int kModSmallExplosion  = 58;

#ifdef HAZARD_SIM_MODULE
static_assert( kModCrush == MOD_CRUSH );
static_assert( kModCrushEveryFrame == MOD_CRUSH_EVERY_FRAME );
static_assert( kModExplosion == MOD_EXPLOSION );
static_assert( kModExplodeWall == MOD_EXPLODEWALL );
static_assert( kModRocket == MOD_ROCKET );
static_assert( kModSmallExplosion == MOD_SMALL_EXPLOSION );
#endif

bool ParseMaterialName( const std::string& name, SurfaceMaterialKind& out )
{
	if ( name == "metal" ) { out = SurfaceMaterialKind::Metal; return true; }
	if ( name == "glass" ) { out = SurfaceMaterialKind::Glass; return true; }
	if ( name == "console_lcars" || name == "lcars" ) { out = SurfaceMaterialKind::ConsoleLcars; return true; }
	if ( name == "borg_shield" ) { out = SurfaceMaterialKind::BorgShield; return true; }
	if ( name == "flesh" ) { out = SurfaceMaterialKind::Flesh; return true; }
	if ( name == "energy_field" ) { out = SurfaceMaterialKind::EnergyField; return true; }
	if ( name == "rock" ) { out = SurfaceMaterialKind::Rock; return true; }
	return false;
}

ScorchEffectKind ParseScorchName( const std::string& name )
{
	if ( name == "thermal_seam" ) return ScorchEffectKind::ThermalBeamSeam;
	if ( name == "blast_crater" ) return ScorchEffectKind::BlastCrater;
	if ( name == "glass_crack" ) return ScorchEffectKind::GlassCrack;
	if ( name == "shield_ripple" ) return ScorchEffectKind::ShieldRipple;
	if ( name == "skin_burn" ) return ScorchEffectKind::SkinBurn;
	return ScorchEffectKind::None;
}

std::string ToLowerAscii( const char* s )
{
	std::string out;
	if ( !s )
	{
		return out;
	}
	for ( const unsigned char* p = reinterpret_cast<const unsigned char*>( s ); *p; ++p )
	{
		out.push_back( static_cast<char>( std::tolower( *p ) ) );
	}
	return out;
}

bool IsReflectiveMaterialName( const char* materialName )
{
	const std::string low = ToLowerAscii( materialName );
	if ( low.empty() )
	{
		return false;
	}
	return low.find( "forcefield" ) != std::string::npos ||
		   low.find( "shield" ) != std::string::npos ||
		   low.find( "mirror" ) != std::string::npos ||
		   low.find( "energy" ) != std::string::npos;
}

} // namespace

CombatHitPipeline::CombatHitPipeline()
{
	LoadDefaults();
}

CombatHitPipeline& CombatHitPipeline::Get()
{
	static CombatHitPipeline instance;
	return instance;
}

void CombatHitPipeline::Reset()
{
	lastConsoleCascadeMs_ = -10000;
	ClearComboPrimers();
	LoadDefaults();
}

void CombatHitPipeline::LoadDefaults()
{
	// Metal hull: thermal beam seam + sparks, moderate 0g impulse.
	{
		MaterialResponse r;
		r.scorch = ScorchEffectKind::ThermalBeamSeam;
		r.damageScale = 1.0f;
		r.zeroGImpulseScale = 1.25f;
		r.spawnDebris = false;
		table_[static_cast<size_t>( SurfaceMaterialKind::Metal )] = r;
	}
	// Glass (PBR-60): stress crack -> breach multiplier + debris shards.
	{
		MaterialResponse r;
		r.scorch = ScorchEffectKind::GlassCrack;
		r.damageScale = 1.0f;
		r.breachDamageMult = 1.5f;
		r.zeroGImpulseScale = 1.0f;
		r.spawnDebris = true;
		table_[static_cast<size_t>( SurfaceMaterialKind::Glass )] = r;
	}
	// LCARS / EPS console: triggers overload cascade + Star Trek ceiling rocks.
	{
		MaterialResponse r;
		r.scorch = ScorchEffectKind::BlastCrater;
		r.damageScale = 1.25f;
		r.zeroGImpulseScale = 1.4f;
		r.triggerConsoleCascade = true;
		r.spawnDebris = true;
		table_[static_cast<size_t>( SurfaceMaterialKind::ConsoleLcars )] = r;
	}
	// Borg adaptive shield: adapts to energy/plasma/thermal, bypassed by kinetic/explosive/bypass.
	{
		MaterialResponse r;
		r.scorch = ScorchEffectKind::ShieldRipple;
		r.damageScale = 1.0f;
		r.zeroGImpulseScale = 0.6f;
		r.borgAdaptable = true;
		table_[static_cast<size_t>( SurfaceMaterialKind::BorgShield )] = r;
	}
	// Flesh / actors: skinned burn marks + strong 0g tumble impulse when unmagnetized.
	{
		MaterialResponse r;
		r.scorch = ScorchEffectKind::SkinBurn;
		r.damageScale = 1.0f;
		r.zeroGImpulseScale = 2.2f;
		r.decloakOnHit = true;
		table_[static_cast<size_t>( SurfaceMaterialKind::Flesh )] = r;
	}
	// Energy field: ripples and absorbs standard fire.
	{
		MaterialResponse r;
		r.scorch = ScorchEffectKind::ShieldRipple;
		r.damageScale = 0.5f;
		r.zeroGImpulseScale = 0.5f;
		table_[static_cast<size_t>( SurfaceMaterialKind::EnergyField )] = r;
	}
	// Rock / masonry: blast crater + debris.
	{
		MaterialResponse r;
		r.scorch = ScorchEffectKind::BlastCrater;
		r.damageScale = 1.0f;
		r.zeroGImpulseScale = 1.0f;
		r.spawnDebris = true;
		table_[static_cast<size_t>( SurfaceMaterialKind::Rock )] = r;
	}
}

bool CombatHitPipeline::LoadMaterialTableFromText( const char* text )
{
	if ( !text )
	{
		return false;
	}
	std::istringstream iss( text );
	std::string line;
	bool parsedAny = false;
	SurfaceMaterialKind currentMat = SurfaceMaterialKind::Metal;
	bool inBlock = false;

	while ( std::getline( iss, line ) )
	{
		const size_t commentPos = line.find( "//" );
		if ( commentPos != std::string::npos )
		{
			line.erase( commentPos );
		}
		std::istringstream ls( line );
		std::string key;
		if ( !( ls >> key ) )
		{
			continue;
		}
		if ( key == "material" )
		{
			std::string name;
			if ( ls >> name && ParseMaterialName( name, currentMat ) )
			{
				inBlock = true;
				parsedAny = true;
			}
			continue;
		}
		if ( key == "}" )
		{
			inBlock = false;
			continue;
		}
		if ( !inBlock )
		{
			continue;
		}
		MaterialResponse& r = table_[static_cast<size_t>( currentMat )];
		if ( key == "scorch" )
		{
			std::string v;
			if ( ls >> v ) r.scorch = ParseScorchName( v );
		}
		else if ( key == "damage_scale" )
		{
			float v = 1.0f;
			if ( ls >> v ) r.damageScale = std::clamp( v, 0.0f, 10.0f );
		}
		else if ( key == "breach_mult" )
		{
			float v = 1.0f;
			if ( ls >> v ) r.breachDamageMult = std::clamp( v, 0.0f, 10.0f );
		}
		else if ( key == "zerog_impulse" )
		{
			float v = 1.0f;
			if ( ls >> v ) r.zeroGImpulseScale = std::clamp( v, 0.0f, 10.0f );
		}
		else if ( key == "borg_adaptable" )
		{
			int v = 0;
			if ( ls >> v ) r.borgAdaptable = ( v != 0 );
		}
		else if ( key == "console_cascade" )
		{
			int v = 0;
			if ( ls >> v ) r.triggerConsoleCascade = ( v != 0 );
		}
		else if ( key == "spawn_debris" )
		{
			int v = 0;
			if ( ls >> v ) r.spawnDebris = ( v != 0 );
		}
	}
	return parsedAny;
}

const MaterialResponse& CombatHitPipeline::GetResponse( SurfaceMaterialKind mat ) const
{
	const size_t idx = static_cast<size_t>( mat );
	if ( idx < table_.size() )
	{
		return table_[idx];
	}
	return table_[0];
}

void CombatHitPipeline::SetResponse( SurfaceMaterialKind mat, const MaterialResponse& resp )
{
	const size_t idx = static_cast<size_t>( mat );
	if ( idx < table_.size() )
	{
		table_[idx] = resp;
	}
}

SurfaceMaterialKind CombatHitPipeline::ClassifySurfaceFlags( int surfaceFlags,
															 bool isGlass,
															 bool isLcars,
															 bool isBorg,
															 bool isFlesh )
{
	if ( isBorg ) return SurfaceMaterialKind::BorgShield;
	if ( isLcars ) return SurfaceMaterialKind::ConsoleLcars;
	if ( isGlass ) return SurfaceMaterialKind::Glass;
	if ( isFlesh ) return SurfaceMaterialKind::Flesh;
	if ( surfaceFlags & kSurfRockBit ) return SurfaceMaterialKind::Rock;
	if ( surfaceFlags & kSurfMetalMask ) return SurfaceMaterialKind::Metal;
	return SurfaceMaterialKind::Metal;
}

DamageChannel CombatHitPipeline::ClassifyDamageChannel( int meansOfDeath,
														bool isStun,
														bool isWideBeam,
														bool isKinetic )
{
	if ( isStun ) return DamageChannel::Stun;
	if ( isWideBeam ) return DamageChannel::WideBeam;
	if ( isKinetic ) return DamageChannel::Kinetic;
	// Ritual sim_shared.h explosive / rocket / crush MODs bypass Borg energy frequency adaptation.
	if ( meansOfDeath == kModCrush || meansOfDeath == kModCrushEveryFrame ||
		 meansOfDeath == kModExplosion || meansOfDeath == kModExplodeWall ||
		 meansOfDeath == kModRocket || meansOfDeath == kModSmallExplosion )
	{
		return DamageChannel::Explosive;
	}
	return DamageChannel::Energy;
}

bool CombatHitPipeline::EvaluateBeamRicochet( const float start[3],
											  const float dir[3],
											  const float hitPos[3],
											  const float hitNormal[3],
											  uint32_t surfaceFlags,
											  const char* materialName,
											  int bounceIndex,
											  float baseDamage,
											  BeamRicochetResult& out )
{
	out = BeamRicochetResult{};
	if ( !start || !dir || !hitPos || !hitNormal )
	{
		return false;
	}
	if ( bounceIndex < 0 || bounceIndex >= kMaxBeamRicochetBounces || !( baseDamage > 0.0f ) )
	{
		return false;
	}
	const bool isReflective = ( ( surfaceFlags & kSurfForceField ) != 0u ) ||
							  IsReflectiveMaterialName( materialName );
	if ( !isReflective )
	{
		return false;
	}

	const float dLen = std::sqrt( dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2] );
	const float nLen = std::sqrt( hitNormal[0] * hitNormal[0] + hitNormal[1] * hitNormal[1] + hitNormal[2] * hitNormal[2] );
	if ( !( dLen > 1e-5f ) || !( nLen > 1e-5f ) )
	{
		return false;
	}
	const float d[3] = { dir[0] / dLen, dir[1] / dLen, dir[2] / dLen };
	const float n[3] = { hitNormal[0] / nLen, hitNormal[1] / nLen, hitNormal[2] / nLen };

	const float dDotN = d[0] * n[0] + d[1] * n[1] + d[2] * n[2];
	const float absDot = std::fabs( dDotN );
	if ( absDot > kBeamRicochetMaxAbsDot || absDot <= kBeamRicochetMinAbsDot )
	{
		return false;
	}

	float r[3] = {
		d[0] - 2.0f * dDotN * n[0],
		d[1] - 2.0f * dDotN * n[1],
		d[2] - 2.0f * dDotN * n[2],
	};
	const float rLen = std::sqrt( r[0] * r[0] + r[1] * r[1] + r[2] * r[2] );
	if ( !( rLen > 1e-5f ) )
	{
		return false;
	}
	r[0] /= rLen;
	r[1] /= rLen;
	r[2] /= rLen;

	out.reflected = true;
	out.nextOrigin[0] = hitPos[0] + n[0] * kBeamRicochetNormalOffset;
	out.nextOrigin[1] = hitPos[1] + n[1] * kBeamRicochetNormalOffset;
	out.nextOrigin[2] = hitPos[2] + n[2] * kBeamRicochetNormalOffset;
	out.nextDir[0] = r[0];
	out.nextDir[1] = r[1];
	out.nextDir[2] = r[2];
	out.nextDamage = baseDamage * kBeamRicochetDamageRetention;
	out.nextBounceIndex = bounceIndex + 1;

	std::memcpy( out.incomingSegment.start, start, sizeof( out.incomingSegment.start ) );
	std::memcpy( out.incomingSegment.end, hitPos, sizeof( out.incomingSegment.end ) );
	std::memcpy( out.incomingSegment.dir, d, sizeof( out.incomingSegment.dir ) );
	out.incomingSegment.damage = baseDamage;
	out.incomingSegment.bounceIndex = bounceIndex;
	return true;
}

bool CombatHitPipeline::EvaluateEnemyWeakModule( const char* enemyClassOrModel,
												 float hitRelHeight01,
												 bool frontHit,
												 EnemyWeakModule& outModule,
												 float& outBonusDamageMult )
{
	outModule = EnemyWeakModule::None;
	outBonusDamageMult = 1.0f;
	if ( !enemyClassOrModel || std::isnan( hitRelHeight01 ) )
	{
		return false;
	}
	const std::string low = ToLowerAscii( enemyClassOrModel );
	if ( low.empty() )
	{
		return false;
	}

	// Check Borg before generic "drone" so "borg_drone" maps to BorgShieldNode.
	if ( low.find( "borg" ) != std::string::npos )
	{
		if ( frontHit && hitRelHeight01 >= 0.56f && hitRelHeight01 <= 0.80f )
		{
			outModule = EnemyWeakModule::BorgShieldNode;
			outBonusDamageMult = 1.35f;
			return true;
		}
		return false;
	}
	if ( low.find( "romulan" ) != std::string::npos || low.find( "attrex" ) != std::string::npos )
	{
		if ( hitRelHeight01 >= 0.36f && hitRelHeight01 <= 0.56f )
		{
			outModule = EnemyWeakModule::RomulanCloakGenerator;
			outBonusDamageMult = 1.25f;
			return true;
		}
		return false;
	}
	if ( low.find( "turret" ) != std::string::npos ||
		 low.find( "sentry" ) != std::string::npos ||
		 low.find( "drone" ) != std::string::npos )
	{
		if ( hitRelHeight01 >= 0.62f )
		{
			outModule = EnemyWeakModule::TurretOpticalSensor;
			outBonusDamageMult = 1.40f;
			return true;
		}
		return false;
	}
	return false;
}

void CombatHitPipeline::PrimeTargetForCombo( int entityNum, ComboPrimerKind primer, float durationSec, float nowSec )
{
	detail::PrimeComboTargetShared( entityNum, primer, durationSec, nowSec );
}

ComboPrimerKind CombatHitPipeline::GetActivePrimer( int entityNum, float nowSec ) const
{
	if ( entityNum < 0 )
	{
		return ComboPrimerKind::None;
	}
	const auto& entries = detail::SharedComboPrimers();
	for ( const ComboPrimerEntry& e : entries )
	{
		if ( e.entityNum == entityNum )
		{
			return ( nowSec < e.expireTimeSec ) ? e.primer : ComboPrimerKind::None;
		}
	}
	return ComboPrimerKind::None;
}

bool CombatHitPipeline::TryDetonateCombo( int entityNum,
										  DamageChannel triggerChannel,
										  float nowSec,
										  ComboDetonationResult& out )
{
	out = ComboDetonationResult{};
	if ( entityNum < 0 )
	{
		return false;
	}
	auto& entries = detail::SharedComboPrimers();
	for ( auto it = entries.begin(); it != entries.end(); ++it )
	{
		if ( it->entityNum != entityNum )
		{
			continue;
		}
		if ( nowSec >= it->expireTimeSec || it->primer == ComboPrimerKind::None )
		{
			entries.erase( it );
			return false;
		}

		const ComboPrimerKind primer = it->primer;
		const bool isPhaserLike =
			( triggerChannel == DamageChannel::Energy ||
			  triggerChannel == DamageChannel::Thermal ||
			  triggerChannel == DamageChannel::WideBeam );

		bool matches = false;
		if ( primer == ComboPrimerKind::EpsOverload )
		{
			matches = isPhaserLike ||
					  triggerChannel == DamageChannel::Plasma ||
					  triggerChannel == DamageChannel::Explosive;
			if ( matches )
			{
				out.detonated = true;
				out.primer = primer;
				out.bonusDamage = 90.0f;
				out.blastRadius = 190.0f;
				out.breaksBorgAdaptation = true;
				out.stripsCloak = false;
				out.shieldDamageMult = 1.0f;
				BorgAdaptationManager::Get().BreakDroneAdaptation( entityNum, 12.0f, nowSec );
			}
		}
		else if ( primer == ComboPrimerKind::TachyonExpose )
		{
			matches = isPhaserLike ||
					  triggerChannel == DamageChannel::Kinetic ||
					  triggerChannel == DamageChannel::Plasma;
			if ( matches )
			{
				out.detonated = true;
				out.primer = primer;
				out.bonusDamage = 55.0f;
				out.blastRadius = 150.0f;
				out.breaksBorgAdaptation = false;
				out.stripsCloak = true;
				out.shieldDamageMult = 1.40f;
				CloakSystemManager::Get().TriggerWideBeamDecloak( entityNum, 6.0f );
				CloakSystemManager::Get().TriggerTachyonTag( entityNum, 8.0f );
			}
		}
		else if ( primer == ComboPrimerKind::SuppressPin )
		{
			matches = ( triggerChannel == DamageChannel::Kinetic ||
						triggerChannel == DamageChannel::Explosive );
			if ( matches )
			{
				out.detonated = true;
				out.primer = primer;
				out.bonusDamage = 45.0f;
				out.blastRadius = 110.0f;
				out.breaksBorgAdaptation = false;
				out.stripsCloak = false;
				out.shieldDamageMult = 1.0f;
			}
		}

		if ( matches )
		{
			entries.erase( it );
			return true;
		}
		return false;
	}
	return false;
}

float CombatHitPipeline::GetSuppressionFireRateMult( int entityNum, float nowSec ) const
{
	return ( GetActivePrimer( entityNum, nowSec ) == ComboPrimerKind::SuppressPin ) ? 0.45f : 1.0f;
}

void CombatHitPipeline::TickComboPrimers( float nowSec )
{
	auto& entries = detail::SharedComboPrimers();
	entries.erase(
		std::remove_if( entries.begin(), entries.end(),
						[nowSec]( const ComboPrimerEntry& e ) {
							return e.primer == ComboPrimerKind::None || nowSec >= e.expireTimeSec;
						} ),
		entries.end() );
}

void CombatHitPipeline::ClearComboPrimers()
{
	detail::SharedComboPrimers().clear();
}

void CombatHitPipeline::SerializeComboPrimers( std::vector<uint8_t>& out ) const
{
	out.clear();
	const auto& entries = detail::SharedComboPrimers();
	const auto writePod = [&out]( const auto& v ) {
		const uint8_t* p = reinterpret_cast<const uint8_t*>( &v );
		out.insert( out.end(), p, p + sizeof( v ) );
	};
	const uint32_t count = static_cast<uint32_t>( entries.size() );
	writePod( count );
	for ( const ComboPrimerEntry& e : entries )
	{
		const int32_t ent = static_cast<int32_t>( e.entityNum );
		const int32_t kind = static_cast<int32_t>( e.primer );
		writePod( ent );
		writePod( kind );
		writePod( e.expireTimeSec );
	}
}

bool CombatHitPipeline::DeserializeComboPrimers( const std::vector<uint8_t>& in )
{
	size_t off = 0;
	const auto readPod = [&in, &off]( auto& v ) -> bool {
		if ( off + sizeof( v ) > in.size() )
		{
			return false;
		}
		std::memcpy( &v, in.data() + off, sizeof( v ) );
		off += sizeof( v );
		return true;
	};
	uint32_t count = 0;
	if ( !readPod( count ) || count > 4096u )
	{
		return false;
	}
	std::vector<ComboPrimerEntry> next;
	next.reserve( count );
	for ( uint32_t i = 0; i < count; ++i )
	{
		int32_t ent = -1;
		int32_t kind = 0;
		float expireSec = 0.0f;
		if ( !readPod( ent ) || !readPod( kind ) || !readPod( expireSec ) ||
			 kind < 0 || kind > static_cast<int32_t>( ComboPrimerKind::SuppressPin ) )
		{
			return false;
		}
		next.push_back( ComboPrimerEntry{ ent, static_cast<ComboPrimerKind>( kind ), expireSec } );
	}
	detail::SharedComboPrimers() = std::move( next );
	return true;
}

void CombatHitPipeline::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	arc.ArchiveInteger( &lastConsoleCascadeMs_ );
	std::vector<uint8_t> blob;
	int blobSize = 0;
	if ( arc.Saving() )
	{
		SerializeComboPrimers( blob );
		blobSize = static_cast<int>( blob.size() );
	}
	arc.ArchiveInteger( &blobSize );
	if ( arc.Loading() )
	{
		blobSize = std::clamp( blobSize, 0, 1 << 16 );
		blob.resize( static_cast<size_t>( blobSize ) );
	}
	for ( int i = 0; i < blobSize; ++i )
	{
		byte b = arc.Saving() ? blob[static_cast<size_t>( i )] : 0;
		arc.ArchiveByte( &b );
		if ( arc.Loading() )
		{
			blob[static_cast<size_t>( i )] = b;
		}
	}
	if ( arc.Loading() && blobSize > 0 )
	{
		DeserializeComboPrimers( blob );
	}
#else
	(void)arc;
#endif
}

HitResolutionResult CombatHitPipeline::Resolve( const DamageImpulse& impulse, int currentTimeMs )
{
	HitResolutionResult res;
	const MaterialResponse& resp = GetResponse( impulse.material );

	res.scorch = resp.scorch;
	if ( impulse.channel == DamageChannel::Explosive && res.scorch == ScorchEffectKind::ThermalBeamSeam )
	{
		res.scorch = ScorchEffectKind::BlastCrater;
	}
	res.spawnDebris = resp.spawnDebris || ( impulse.channel == DamageChannel::Explosive );

	const bool bypassAdaptation =
		( impulse.channel == DamageChannel::Kinetic ||
		  impulse.channel == DamageChannel::Explosive ||
		  impulse.channel == DamageChannel::Bypass );

	float dmg = std::max( 0.0f, impulse.baseDamage ) * resp.damageScale;
	const float nowSec = static_cast<float>( currentTimeMs ) * 0.001f;

	// 0. Enemy weak-point module destruction (evaluated before Borg shield block so chest node shatters adaptation).
	if ( dmg > 0.0f && impulse.targetClassOrModel && impulse.targetClassOrModel[0] && impulse.hitRelHeight01 >= 0.0f )
	{
		if ( EvaluateEnemyWeakModule( impulse.targetClassOrModel,
									  impulse.hitRelHeight01,
									  impulse.frontHit,
									  res.weakModule,
									  res.weakModuleDamageMult ) )
		{
			dmg *= res.weakModuleDamageMult;
			if ( impulse.targetEntNum >= 0 )
			{
				if ( res.weakModule == EnemyWeakModule::BorgShieldNode )
				{
					BorgAdaptationManager::Get().BreakDroneAdaptation( impulse.targetEntNum, 12.0f, nowSec );
				}
				else if ( res.weakModule == EnemyWeakModule::RomulanCloakGenerator )
				{
					CloakSystemManager::Get().DisableCloakPermanently( impulse.targetEntNum );
					res.triggeredDecloak = true;
				}
				else if ( res.weakModule == EnemyWeakModule::TurretOpticalSensor )
				{
					UnifiedAiSystem::Get().TriggerTurretBlindBerserk( impulse.targetEntNum, 8.0f );
				}
			}
		}
	}

	// 0b. Squad tech combo detonation (evaluated before Borg shield block so EpsOverload shatters adaptation).
	if ( dmg > 0.0f && impulse.targetEntNum >= 0 && !inComboSplash_ )
	{
		if ( TryDetonateCombo( impulse.targetEntNum, impulse.channel, nowSec, res.comboDetonation ) )
		{
			dmg += res.comboDetonation.bonusDamage;
			if ( res.comboDetonation.shieldDamageMult > 1.0f &&
				 ( impulse.targetIsBorg ||
				   impulse.material == SurfaceMaterialKind::BorgShield ||
				   impulse.material == SurfaceMaterialKind::EnergyField ) )
			{
				dmg *= res.comboDetonation.shieldDamageMult;
			}
			if ( res.comboDetonation.stripsCloak )
			{
				res.triggeredDecloak = true;
			}
#ifdef HAZARD_SIM_MODULE
			// Radial AoE splash to nearby hostile Actors with LOS check (skipping player/teammates).
			if ( res.comboDetonation.blastRadius > 0.0f && res.comboDetonation.bonusDamage > 0.0f )
			{
				inComboSplash_ = true;
				const Vector blastOrigin( impulse.origin[0], impulse.origin[1], impulse.origin[2] );
				const float radius = res.comboDetonation.blastRadius;
				Entity* attacker = ( impulse.attackerEntNum >= 0 && impulse.attackerEntNum < globals.num_entities &&
									 g_entities[impulse.attackerEntNum].inuse )
					? g_entities[impulse.attackerEntNum].entity
					: nullptr;
				Entity* ent = findradius( NULL, blastOrigin, radius );
				while ( ent )
				{
					if ( ent->entnum != impulse.targetEntNum &&
						 ent->entnum != impulse.attackerEntNum &&
						 !ent->deadflag &&
						 ent->takedamage != DAMAGE_NO &&
						 ent->isSubclassOf( Actor ) &&
						 !ent->isSubclassOf( Player ) )
					{
						Actor* act = static_cast<Actor*>( ent );
						if ( act->actortype != IS_TEAMMATE &&
							 act->actortype != IS_FRIEND &&
							 act->actortype != IS_CIVILIAN )
						{
							const float dist = Vector( act->centroid - blastOrigin ).length();
							if ( dist <= radius )
							{
								const trace_t los = G_Trace( blastOrigin, vec_zero, vec_zero, act->centroid,
															 attacker, MASK_OPAQUE, false, "ComboDetonationLOS" );
								if ( los.fraction >= 0.99f || ( los.ent && los.ent->entity == act ) )
								{
									const float falloff = 1.0f - std::clamp( dist / std::max( 1.0f, radius ), 0.0f, 1.0f );
									float splashDmg = res.comboDetonation.bonusDamage * ( 0.35f + 0.65f * falloff );
									if ( res.comboDetonation.shieldDamageMult > 1.0f &&
										 ( act->IsBorgActor() || act->GetArmorValue() > 0 ) )
									{
										splashDmg *= res.comboDetonation.shieldDamageMult;
									}
									if ( res.comboDetonation.breaksBorgAdaptation )
									{
										BorgAdaptationManager::Get().BreakDroneAdaptation( act->entnum, 12.0f, nowSec );
									}
									if ( res.comboDetonation.stripsCloak )
									{
										auto& cloak = CloakSystemManager::Get();
										cloak.TriggerWideBeamDecloak( act->entnum, 6.0f );
										cloak.TriggerTachyonTag( act->entnum, 8.0f );
										cloak.SyncEntityFlags( act->entnum, act->edict->s.eFlags, act->edict->s.renderfx, act->edict->s.alpha );
									}
									Vector dir = act->centroid - blastOrigin;
									if ( dir.length() > 1e-3f )
									{
										dir.normalize();
									}
									else
									{
										dir = Vector( 0.0f, 0.0f, 1.0f );
									}
									Entity* inflictor = attacker ? attacker : act;
									act->Damage( inflictor, inflictor, splashDmg, act->centroid, dir, -dir,
												 static_cast<int>( 140.0f * falloff ), 0, MOD_EXPLOSION );
								}
							}
						}
					}
					ent = findradius( ent, blastOrigin, radius );
				}
				inComboSplash_ = false;
			}
#endif
		}
	}

	// 1. Borg adaptive shield check (typed channel + freqBand + per-drone broken shield bypass).
	if ( ( impulse.targetIsBorg || resp.borgAdaptable ) && dmg > 0.0f )
	{
		auto& borg = BorgAdaptationManager::Get();
		const char* wclass = ( impulse.weaponClass && impulse.weaponClass[0] ) ? impulse.weaponClass : "energy";
		const bool droneBroken = ( impulse.targetEntNum >= 0 ) &&
								 borg.IsDroneAdaptationBroken( impulse.targetEntNum, nowSec );
		if ( !bypassAdaptation && !droneBroken && borg.IsAdaptedAt( wclass, impulse.freqBand, impulse.origin ) )
		{
			borg.RecordShieldBlocked( impulse.origin, impulse.freqBand );
			res.blockedByBorgAdaptation = true;
			res.scorch = ScorchEffectKind::ShieldRipple;
			res.finalDamage = 0.0f;
			return res;
		}
		if ( !droneBroken && borg.RecordHit( wclass, impulse.freqBand, dmg, bypassAdaptation, impulse.origin ) )
		{
			res.triggeredBorgAdaptation = true;
		}
	}

	// 2. Cloak decloak / flicker on hit (especially Wide-Beam sweep).
	if ( impulse.targetIsCloaked && resp.decloakOnHit &&
		 res.weakModule != EnemyWeakModule::RomulanCloakGenerator )
	{
		if ( impulse.targetEntNum >= 0 )
		{
			auto& cloak = CloakSystemManager::Get();
			if ( impulse.channel == DamageChannel::WideBeam )
			{
				cloak.TriggerWideBeamDecloak( impulse.targetEntNum, 4.0f );
			}
			else
			{
				cloak.TriggerFlicker( impulse.targetEntNum, 2.5f );
			}
		}
		res.triggeredDecloak = true;
	}

	// 3. Stun / Holodeck non-lethal handling.
	if ( impulse.channel == DamageChannel::Stun || impulse.holodeckNonLethal )
	{
		res.triggeredStun = true;
	}

	// 4. Glass breach & LCARS console overload cascade integration with ShipDeckGraph.
	if ( impulse.material == SurfaceMaterialKind::Glass && dmg > 0.0f )
	{
		dmg *= resp.breachDamageMult;
		res.triggeredGlassBreach = true;
	}
	if ( resp.triggerConsoleCascade && dmg >= 10.0f )
	{
		res.triggeredConsoleCascade = true;
		// Rate-limit console cascade explosions so rapid fire does not flood panel events.
		if ( currentTimeMs < lastConsoleCascadeMs_ || ( currentTimeMs - lastConsoleCascadeMs_ ) >= 750 )
		{
			lastConsoleCascadeMs_ = currentTimeMs;
			DmgCascadeManager::Get().TriggerImpactCascade( impulse.origin, impulse.dir, 2, currentTimeMs );
			const int sid = ShipDeckGraph::Get().FindSectorAtPoint( impulse.origin );
			ShipDeckGraph::Get().ApplyHullImpact( sid, dmg * 0.5f, impulse.origin, currentTimeMs );
		}
	}

	// 5. Knockback impulse (amplified in Zero-G for unmagnetized targets).
	float kb = impulse.knockback;
	if ( impulse.inZeroG && !impulse.targetHasMagBoots )
	{
		kb *= resp.zeroGImpulseScale;
	}
	const float dLen = std::sqrt( impulse.dir[0] * impulse.dir[0] +
								  impulse.dir[1] * impulse.dir[1] +
								  impulse.dir[2] * impulse.dir[2] );
	if ( dLen > 1e-4f && kb > 0.0f )
	{
		res.knockbackVec[0] = ( impulse.dir[0] / dLen ) * kb;
		res.knockbackVec[1] = ( impulse.dir[1] / dLen ) * kb;
		res.knockbackVec[2] = ( impulse.dir[2] / dLen ) * kb;
	}

	res.finalDamage = dmg;
	return res;
}

} // namespace hz_sim
