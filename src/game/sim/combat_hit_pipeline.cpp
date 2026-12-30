/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "combat_hit_pipeline.h"
#include "borg_adapt.h"
#include "cloak_system.h"
#include "dmg_cascade.h"
#include "ship_deck_graph.h"
#include "surfaceflags.h"

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#endif

#include <algorithm>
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

	// 1. Borg adaptive shield check (typed channel + freqBand, zero string heuristics).
	if ( ( impulse.targetIsBorg || resp.borgAdaptable ) && dmg > 0.0f )
	{
		auto& borg = BorgAdaptationManager::Get();
		const char* wclass = ( impulse.weaponClass && impulse.weaponClass[0] ) ? impulse.weaponClass : "energy";
		if ( !bypassAdaptation && borg.IsAdaptedAt( wclass, impulse.freqBand, impulse.origin ) )
		{
			borg.RecordShieldBlocked( impulse.origin, impulse.freqBand );
			res.blockedByBorgAdaptation = true;
			res.scorch = ScorchEffectKind::ShieldRipple;
			res.finalDamage = 0.0f;
			return res;
		}
		if ( borg.RecordHit( wclass, impulse.freqBand, dmg, bypassAdaptation, impulse.origin ) )
		{
			res.triggeredBorgAdaptation = true;
		}
	}

	// 2. Cloak decloak / flicker on hit (especially Wide-Beam sweep).
	if ( impulse.targetIsCloaked && resp.decloakOnHit )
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
