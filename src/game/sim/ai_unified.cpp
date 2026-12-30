/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "ai_unified.h"
#include "cloak_system.h"
#include "eps_grid.h"
#include "ship_deck_graph.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <sstream>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "actor.h"
#include "archive.h"
#include "helper_node.h"
#include "navigate.h"
#include "player.h"

extern Container<HelperNode*> HelperNodes;
#endif

namespace hz_sim
{
namespace
{

std::string ToLowerStr( const char* s )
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

bool ParseFactionName( const std::string& name, AiFaction& out )
{
	if ( name == "generic" ) { out = AiFaction::Generic; return true; }
	if ( name == "borg" ) { out = AiFaction::Borg; return true; }
	if ( name == "romulan" ) { out = AiFaction::Romulan; return true; }
	if ( name == "klingon" ) { out = AiFaction::Klingon; return true; }
	if ( name == "hirogen" ) { out = AiFaction::Hirogen; return true; }
	if ( name == "swarm" || name == "exomorph" ) { out = AiFaction::Swarm; return true; }
	if ( name == "hazard_team" || name == "starfleet_hazard" ) { out = AiFaction::HazardTeam; return true; }
	if ( name == "ambient_crew" || name == "starfleet_crew" ) { out = AiFaction::AmbientCrew; return true; }
	return false;
}

float DistSq3( const float a[3], const float b[3] )
{
	const float dx = a[0] - b[0];
	const float dy = a[1] - b[1];
	const float dz = a[2] - b[2];
	return dx * dx + dy * dy + dz * dz;
}

} // namespace

UnifiedAiSystem::UnifiedAiSystem()
{
	lastEvalTimeSec_.fill( -1.0f );
	LoadDefaultFactionProfiles();
}

UnifiedAiSystem& UnifiedAiSystem::Get()
{
	static UnifiedAiSystem instance;
	return instance;
}

void UnifiedAiSystem::Reset()
{
	hazards_.clear();
	coverSlots_.clear();
	sounds_.clear();
	groups_.clear();
	blindBerserkTurrets_.clear();
	hackedTurrets_.clear();
	holoDecoy_ = ActiveHoloDecoy{};
	globalVisionRangeMult_ = 1.0f;
	lastEvalTimeSec_.fill( -1.0f );
	lastTickTimeSec_ = 0.0f;
	hasTicked_ = false;
	LoadDefaultFactionProfiles();
}

void UnifiedAiSystem::LoadDefaultFactionProfiles()
{
	for ( size_t i = 0; i < profiles_.size(); ++i )
	{
		profiles_[i] = FactionAiProfile{};
		profiles_[i].faction = static_cast<AiFaction>( i );
	}

	// Borg Collective: relentless mag-boot advance, never hides, shares targets across sector.
	{
		auto& p = profiles_[static_cast<size_t>( AiFaction::Borg )];
		p.coverPreference = 0.0f;
		p.flankPreference = 0.25f;
		p.hazardAvoidance = 0.20f;
		p.blackoutVisionScale = 0.90f;
		p.hasMagBoots = true;
		p.collectiveThreatShare = true;
		p.neverTakesCover = true;
	}
	// Romulan Tal Shiar: pair suppression + cloaked flanking, falls back to cover on decloak.
	{
		auto& p = profiles_[static_cast<size_t>( AiFaction::Romulan )];
		p.coverPreference = 0.80f;
		p.flankPreference = 0.90f;
		p.cloakFlankWeight = 0.95f;
		p.hazardAvoidance = 0.90f;
		p.blackoutVisionScale = 0.45f;
		p.flushCoverDelaySec = 4.0f;
	}
	// Klingons: aggressive push, flush grenades, melee charge when shields collapse.
	{
		auto& p = profiles_[static_cast<size_t>( AiFaction::Klingon )];
		p.coverPreference = 0.35f;
		p.flankPreference = 0.65f;
		p.meleeOnShieldBreak = 0.95f;
		p.hazardAvoidance = 0.55f;
		p.flushCoverDelaySec = 3.2f;
	}
	// Hirogen hunters: sniper reposition + cloak ambush.
	{
		auto& p = profiles_[static_cast<size_t>( AiFaction::Hirogen )];
		p.coverPreference = 0.75f;
		p.flankPreference = 0.80f;
		p.cloakFlankWeight = 0.60f;
		p.usesSniperReposition = true;
		p.blackoutVisionScale = 0.70f;
	}
	// Exomorph / Attrexian swarm: fast wave pressure, bypasses cover.
	{
		auto& p = profiles_[static_cast<size_t>( AiFaction::Swarm )];
		p.coverPreference = 0.05f;
		p.flankPreference = 0.85f;
		p.meleeOnShieldBreak = 0.80f;
		p.neverTakesCover = true;
	}
	// Hazard Team allies: smart cover, mag-boots, rear guard, line-of-fire awareness.
	{
		auto& p = profiles_[static_cast<size_t>( AiFaction::HazardTeam )];
		p.coverPreference = 0.85f;
		p.flankPreference = 0.55f;
		p.hazardAvoidance = 0.95f;
		p.blackoutVisionScale = 0.75f;
		p.hasMagBoots = true;
		p.collectiveThreatShare = true;
	}
	// AmbientCrew: non-combat smart-object routines & fast hazard evacuation.
	{
		auto& p = profiles_[static_cast<size_t>( AiFaction::AmbientCrew )];
		p.coverPreference = 0.90f;
		p.flankPreference = 0.0f;
		p.hazardAvoidance = 1.0f;
	}
}

bool UnifiedAiSystem::LoadFactionProfilesFromText( const char* text )
{
	if ( !text )
	{
		return false;
	}
	std::istringstream iss( text );
	std::string line;
	AiFaction cur = AiFaction::Generic;
	bool inBlock = false;
	bool parsedAny = false;

	while ( std::getline( iss, line ) )
	{
		const size_t c = line.find( "//" );
		if ( c != std::string::npos ) line.erase( c );
		std::istringstream ls( line );
		std::string key;
		if ( !( ls >> key ) ) continue;

		if ( key == "faction" )
		{
			std::string name;
			if ( ls >> name && ParseFactionName( name, cur ) )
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
		if ( !inBlock ) continue;

		FactionAiProfile& p = profiles_[static_cast<size_t>( cur )];
		if ( key == "cover_preference" ) ls >> p.coverPreference;
		else if ( key == "flank_preference" ) ls >> p.flankPreference;
		else if ( key == "cloak_flank_weight" ) ls >> p.cloakFlankWeight;
		else if ( key == "melee_on_shield_break" ) ls >> p.meleeOnShieldBreak;
		else if ( key == "hazard_avoidance" ) ls >> p.hazardAvoidance;
		else if ( key == "blackout_vision_scale" ) ls >> p.blackoutVisionScale;
		else if ( key == "flush_cover_delay" ) ls >> p.flushCoverDelaySec;
		else if ( key == "mag_boots" ) { int v = 0; if ( ls >> v ) p.hasMagBoots = ( v != 0 ); }
		else if ( key == "collective_share" ) { int v = 0; if ( ls >> v ) p.collectiveThreatShare = ( v != 0 ); }
		else if ( key == "never_cover" ) { int v = 0; if ( ls >> v ) p.neverTakesCover = ( v != 0 ); }
	}
	return parsedAny;
}

const FactionAiProfile& UnifiedAiSystem::GetFactionProfile( AiFaction faction ) const
{
	const size_t idx = static_cast<size_t>( faction );
	return ( idx < profiles_.size() ) ? profiles_[idx] : profiles_[0];
}

AiFaction UnifiedAiSystem::InferFactionFromName( const char* nameOrArchetype, bool isAlly )
{
	const std::string low = ToLowerStr( nameOrArchetype );
	if ( low.find( "borg" ) != std::string::npos ) return AiFaction::Borg;
	if ( low.find( "romulan" ) != std::string::npos ) return AiFaction::Romulan;
	if ( low.find( "klingon" ) != std::string::npos || low.find( "korban" ) != std::string::npos )
	{
		return isAlly ? AiFaction::HazardTeam : AiFaction::Klingon;
	}
	if ( low.find( "hirogen" ) != std::string::npos ) return AiFaction::Hirogen;
	if ( low.find( "exo" ) != std::string::npos || low.find( "bug" ) != std::string::npos ||
		 low.find( "swarm" ) != std::string::npos || low.find( "stalker" ) != std::string::npos )
	{
		return AiFaction::Swarm;
	}
	if ( isAlly )
	{
		if ( low.find( "crew" ) != std::string::npos || low.find( "ambient" ) != std::string::npos )
		{
			return AiFaction::AmbientCrew;
		}
		return AiFaction::HazardTeam;
	}
	return AiFaction::Generic;
}

AiFaction UnifiedAiSystem::InferFactionForActor( const char* targetName,
												 const char* archetype,
												 const char* modelName,
												 bool isAlly )
{
	const char* candidates[3] = { modelName, archetype, targetName };
	for ( const char* s : candidates )
	{
		if ( !s || !s[0] ) continue;
		const AiFaction f = InferFactionFromName( s, false );
		if ( f != AiFaction::Generic )
		{
			return ( isAlly && f == AiFaction::Klingon ) ? AiFaction::HazardTeam : f;
		}
	}
	if ( isAlly )
	{
		for ( const char* s : candidates )
		{
			if ( !s || !s[0] ) continue;
			const std::string low = ToLowerStr( s );
			if ( low.find( "crew" ) != std::string::npos || low.find( "ambient" ) != std::string::npos )
			{
				return AiFaction::AmbientCrew;
			}
		}
		return AiFaction::HazardTeam;
	}
	return AiFaction::Generic;
}

bool UnifiedAiSystem::ShouldEvaluateActorTick( int entNum, float nowSec )
{
	if ( entNum < 0 || entNum >= static_cast<int>( lastEvalTimeSec_.size() ) )
	{
		return true;
	}
	const float prev = lastEvalTimeSec_[static_cast<size_t>( entNum )];
	if ( prev >= 0.0f && std::fabs( nowSec - prev ) < 1e-4f )
	{
		return false;
	}
	lastEvalTimeSec_[static_cast<size_t>( entNum )] = nowSec;
	return true;
}

void UnifiedAiSystem::AutoPopulateFromWorld()
{
#ifdef HAZARD_SIM_MODULE
	constexpr int kMaxAutoCoverSlots = 256;
	constexpr float kMinNodeSpacingSq = 192.0f * 192.0f;

	ClearCoverSlots();
	int nextId = 1;

	auto isSpacedEnough = [&]( const float pos[3] ) -> bool {
		for ( const CoverSlot& existing : coverSlots_ )
		{
			if ( DistSq3( existing.origin, pos ) < kMinNodeSpacingSq )
			{
				return false;
			}
		}
		return true;
	};

	// 1. Prefer authored Ritual cover/combat/sniper HelperNodes.
	for ( int i = 1; i <= HelperNodes.NumObjects() && static_cast<int>( coverSlots_.size() ) < kMaxAutoCoverSlots; ++i )
	{
		HelperNode* node = HelperNodes.ObjectAt( i );
		if ( !node ) continue;
		const bool isCover = node->isOfType( NODETYPE_COVER | NODETYPE_COMBAT | NODETYPE_SNIPER ) ||
							 node->isCoverActive();
		if ( !isCover ) continue;

		const float pos[3] = { node->origin.x, node->origin.y, node->origin.z };
		Vector fwd;
		node->angles.AngleVectors( &fwd );
		float nrm[3] = { fwd.x, fwd.y, 0.0f };
		const float len = std::sqrt( nrm[0] * nrm[0] + nrm[1] * nrm[1] );
		if ( len > 1e-3f )
		{
			nrm[0] /= len;
			nrm[1] /= len;
		}
		else
		{
			nrm[0] = 1.0f;
			nrm[1] = 0.0f;
		}
		RegisterCoverSlot( nextId++, pos, nrm );
	}

	// 2. Backfill from world PathNodes adjacent to solid cover geometry (covers EF1 & sparse EF2 maps).
	const int pathCount = thePathManager.NumNodes();
	static const float kDirs[4][2] = { { 1.0f, 0.0f }, { -1.0f, 0.0f }, { 0.0f, 1.0f }, { 0.0f, -1.0f } };
	for ( int i = 0; i < pathCount && static_cast<int>( coverSlots_.size() ) < kMaxAutoCoverSlots; ++i )
	{
		PathNode* pn = thePathManager.GetNode( i );
		if ( !pn ) continue;
		const float pos[3] = { pn->origin.x, pn->origin.y, pn->origin.z };
		if ( !isSpacedEnough( pos ) ) continue;

		// Probe 4 cardinal directions at waist height to find a real shielding wall/crate normal.
		bool foundWall = false;
		float bestFrac = 1.0f;
		float coverNrm[3] = { 1.0f, 0.0f, 0.0f };
		vec3_t start = { pos[0], pos[1], pos[2] + 32.0f };
		for ( int d = 0; d < 4; ++d )
		{
			vec3_t end = { pos[0] + kDirs[d][0] * 144.0f, pos[1] + kDirs[d][1] * 144.0f, pos[2] + 32.0f };
			trace_t tr{};
			gi.trace( &tr, start, vec3_origin, vec3_origin, end, ENTITYNUM_NONE, MASK_SOLID, qfalse );
			if ( tr.fraction < bestFrac && !tr.startsolid && !tr.allsolid )
			{
				bestFrac = tr.fraction;
				// coverNormal points from the slot toward the blocking cover/threat.
				coverNrm[0] = kDirs[d][0];
				coverNrm[1] = kDirs[d][1];
				coverNrm[2] = 0.0f;
				foundWall = true;
			}
		}
		if ( foundWall )
		{
			RegisterCoverSlot( nextId++, pos, coverNrm );
		}
	}

	// 3. Fallback for sparse/stitched worlds: derive tactical cover points near combat Actors/Doors.
	if ( static_cast<int>( coverSlots_.size() ) < 32 )
	{
		for ( int e = 1; e < globals.num_entities && static_cast<int>( coverSlots_.size() ) < kMaxAutoCoverSlots; ++e )
		{
			const gentity_t* ge = &g_entities[e];
			if ( !ge->inuse || !ge->entity ) continue;
			Entity* ent = ge->entity;
			if ( !ent->isSubclassOf( Actor ) && !ent->isSubclassOf( Door ) ) continue;
			const float pos[3] = { ent->origin.x, ent->origin.y, ent->origin.z };
			if ( !isSpacedEnough( pos ) ) continue;
			vec3_t start = { pos[0], pos[1], pos[2] + 32.0f };
			for ( int d = 0; d < 4; ++d )
			{
				vec3_t end = { pos[0] + kDirs[d][0] * 160.0f, pos[1] + kDirs[d][1] * 160.0f, pos[2] + 32.0f };
				trace_t tr{};
				gi.trace( &tr, start, vec3_origin, vec3_origin, end, e, MASK_SOLID, qfalse );
				if ( tr.fraction < 1.0f && tr.fraction > 0.15f && !tr.startsolid && !tr.allsolid )
				{
					const float standPos[3] = {
						pos[0] + kDirs[d][0] * ( 160.0f * tr.fraction - 24.0f ),
						pos[1] + kDirs[d][1] * ( 160.0f * tr.fraction - 24.0f ),
						pos[2]
					};
					const float coverNrm[3] = { kDirs[d][0], kDirs[d][1], 0.0f };
					RegisterCoverSlot( nextId++, standPos, coverNrm );
					break;
				}
			}
		}
	}
#endif
}

void UnifiedAiSystem::RegisterHazard( const NavHazardVolume& hazard )
{
	for ( NavHazardVolume& h : hazards_ )
	{
		if ( h.id == hazard.id )
		{
			h = hazard;
			return;
		}
	}
	hazards_.push_back( hazard );
}

void UnifiedAiSystem::ClearHazard( int id )
{
	hazards_.erase(
		std::remove_if( hazards_.begin(), hazards_.end(),
						[id]( const NavHazardVolume& h ) { return h.id == id; } ),
		hazards_.end() );
}

void UnifiedAiSystem::RegisterThermalCoreHazard( int coreId, const float pos[3], float radius )
{
	if ( !pos )
	{
		return;
	}
	NavHazardVolume h;
	h.id = kThermalCoreHazardIdOffset + coreId;
	h.kind = NavHazardKind::PlasmaFire;
	std::memcpy( h.origin, pos, sizeof( h.origin ) );
	h.radius = std::max( 1.0f, radius );
	// High flee cost (>= 12.0f) forces enemies to evacuate cover around an unstable thermal core.
	h.costMultiplier = 16.0f;
	h.active = true;
	RegisterHazard( h );
}

void UnifiedAiSystem::ClearThermalCoreHazard( int coreId )
{
	ClearHazard( kThermalCoreHazardIdOffset + coreId );
}

const std::vector<NavHazardVolume>& UnifiedAiSystem::GetHazards() const
{
	return hazards_;
}

float UnifiedAiSystem::EvaluatePointHazardCost( const float pos[3], AiFaction faction ) const
{
	if ( !pos ) return 0.0f;
	const FactionAiProfile& prof = GetFactionProfile( faction );
	float penalty = 0.0f;
	for ( const NavHazardVolume& h : hazards_ )
	{
		if ( !h.active || h.radius <= 1e-3f ) continue;
		if ( h.kind == NavHazardKind::VacuumBreach && prof.hasMagBoots )
		{
			// Borg & Hazard Team in mag-boots resist vacuum pull.
			continue;
		}
		const float d2 = DistSq3( pos, h.origin );
		if ( d2 < h.radius * h.radius )
		{
			const float d = std::sqrt( d2 );
			const float falloff = 1.0f - ( d / h.radius );
			penalty += h.costMultiplier * falloff * prof.hazardAvoidance;
		}
	}
	if ( ShipDeckGraph::Get().IsPointInCryoCloud( pos ) )
	{
		penalty += 4.0f * prof.hazardAvoidance;
	}
	return penalty;
}

float UnifiedAiSystem::EvaluateSegmentCost( const float a[3], const float b[3], AiFaction faction ) const
{
	if ( !a || !b ) return 0.0f;
	const float baseLen = std::sqrt( DistSq3( a, b ) );
	const float mid[3] = { 0.5f * ( a[0] + b[0] ), 0.5f * ( a[1] + b[1] ), 0.5f * ( a[2] + b[2] ) };
	const float hCost = EvaluatePointHazardCost( mid, faction ) + 0.5f * EvaluatePointHazardCost( b, faction );
	return baseLen * ( 1.0f + hCost );
}

bool UnifiedAiSystem::ComputeHazardDetourPoint( const float from[3], const float to[3], AiFaction faction, float outPoint[3] ) const
{
	if ( !from || !to || !outPoint ) return false;
	const FactionAiProfile& prof = GetFactionProfile( faction );
	const float mid[3] = { 0.5f * ( from[0] + to[0] ), 0.5f * ( from[1] + to[1] ), 0.5f * ( from[2] + to[2] ) };
	for ( const NavHazardVolume& h : hazards_ )
	{
		if ( !h.active || h.radius <= 1e-3f ) continue;
		if ( h.kind == NavHazardKind::VacuumBreach && prof.hasMagBoots ) continue;
		const float d2 = DistSq3( mid, h.origin );
		if ( d2 < h.radius * h.radius )
		{
			// Sidestep perpendicular to segment outside the hazard radius.
			float dx = to[0] - from[0];
			float dy = to[1] - from[1];
			const float len = std::sqrt( dx * dx + dy * dy );
			float px = 0.0f, py = 1.0f;
			if ( len > 1e-3f )
			{
				px = -dy / len;
				py = dx / len;
			}
			const float push = h.radius + 48.0f;
			outPoint[0] = h.origin[0] + px * push;
			outPoint[1] = h.origin[1] + py * push;
			outPoint[2] = mid[2];
			return true;
		}
	}
	for ( const DeckInteractiveNode& n : ShipDeckGraph::Get().GetInteractiveNodes() )
	{
		if ( n.kind != DeckInteractiveKind::CryoPipe || !n.ruptured || n.effectRemainingSec <= 0.0f )
		{
			continue;
		}
		const float r = std::max( 1.0f, n.effectRadius );
		if ( DistSq3( from, n.origin ) < r * r )
		{
			float dx = from[0] - n.origin[0];
			float dy = from[1] - n.origin[1];
			const float len = std::sqrt( dx * dx + dy * dy );
			const float ux = ( len > 1e-3f ) ? ( dx / len ) : 1.0f;
			const float uy = ( len > 1e-3f ) ? ( dy / len ) : 0.0f;
			const float push = r + 48.0f;
			outPoint[0] = n.origin[0] + ux * push;
			outPoint[1] = n.origin[1] + uy * push;
			outPoint[2] = from[2];
			return true;
		}
	}
	return false;
}

void UnifiedAiSystem::RegisterCoverSlot( int id, const float origin[3], const float coverNormal[3] )
{
	for ( CoverSlot& c : coverSlots_ )
	{
		if ( c.id == id )
		{
			if ( origin ) std::memcpy( c.origin, origin, sizeof( c.origin ) );
			if ( coverNormal ) std::memcpy( c.coverNormal, coverNormal, sizeof( c.coverNormal ) );
			c.active = true;
			return;
		}
	}
	CoverSlot slot;
	slot.id = id;
	if ( origin ) std::memcpy( slot.origin, origin, sizeof( slot.origin ) );
	if ( coverNormal ) std::memcpy( slot.coverNormal, coverNormal, sizeof( slot.coverNormal ) );
	coverSlots_.push_back( slot );
}

void UnifiedAiSystem::ClearCoverSlots()
{
	coverSlots_.clear();
}

int UnifiedAiSystem::ReserveBestCover( int entNum, const float actorPos[3], const float threatPos[3], float maxRange, float outPos[3] )
{
	if ( !actorPos || !threatPos ) return -1;
	int bestIdx = -1;
	float bestScore = -1e9f;
	const float maxRangeSq = maxRange * maxRange;

	for ( size_t i = 0; i < coverSlots_.size(); ++i )
	{
		const CoverSlot& c = coverSlots_[i];
		if ( !c.active ) continue;
		if ( c.reservedByEntNum >= 0 && c.reservedByEntNum != entNum ) continue;
		const float d2 = DistSq3( actorPos, c.origin );
		if ( d2 > maxRangeSq ) continue;

		// Directional cover check: coverNormal should face toward threat (shielding actor behind it).
		float tx = threatPos[0] - c.origin[0];
		float ty = threatPos[1] - c.origin[1];
		const float tLen = std::sqrt( tx * tx + ty * ty );
		float align = 0.0f;
		if ( tLen > 1e-3f )
		{
			align = ( tx * c.coverNormal[0] + ty * c.coverNormal[1] ) / tLen;
		}
		if ( align < 0.25f ) continue;

		const float hazPen = EvaluatePointHazardCost( c.origin, AiFaction::Generic ) * 60.0f;
		const float score = align * 200.0f - std::sqrt( d2 ) * 0.4f - hazPen;
		if ( score > bestScore )
		{
			bestScore = score;
			bestIdx = static_cast<int>( i );
		}
	}

	if ( bestIdx >= 0 )
	{
		ReleaseCoverForEntity( entNum );
		coverSlots_[static_cast<size_t>( bestIdx )].reservedByEntNum = entNum;
		if ( outPos )
		{
			std::memcpy( outPos, coverSlots_[static_cast<size_t>( bestIdx )].origin, sizeof( float ) * 3 );
		}
		return coverSlots_[static_cast<size_t>( bestIdx )].id;
	}
	return -1;
}

void UnifiedAiSystem::ReleaseCoverForEntity( int entNum )
{
	for ( CoverSlot& c : coverSlots_ )
	{
		if ( c.reservedByEntNum == entNum )
		{
			c.reservedByEntNum = -1;
		}
	}
}

void UnifiedAiSystem::ReportSoundStimulus( const float origin[3], float radius, int sourceEntNum, float nowSec, float durationSec )
{
	if ( !origin || radius <= 0.0f ) return;
	SoundStimulus st;
	std::memcpy( st.origin, origin, sizeof( st.origin ) );
	st.radius = radius;
	st.sourceEntNum = sourceEntNum;
	st.expireTimeSec = nowSec + std::max( 0.25f, durationSec );
	if ( sounds_.size() >= 64 )
	{
		sounds_.erase( sounds_.begin() );
	}
	sounds_.push_back( st );
}

bool UnifiedAiSystem::QueryAudibleThreat( const float listenerPos[3], float nowSec, float outPos[3], int* outSourceEnt ) const
{
	if ( !listenerPos ) return false;
	for ( auto it = sounds_.rbegin(); it != sounds_.rend(); ++it )
	{
		if ( it->expireTimeSec < nowSec ) continue;
		if ( DistSq3( listenerPos, it->origin ) <= it->radius * it->radius )
		{
			if ( outPos ) std::memcpy( outPos, it->origin, sizeof( float ) * 3 );
			if ( outSourceEnt ) *outSourceEnt = it->sourceEntNum;
			return true;
		}
	}
	return false;
}

float UnifiedAiSystem::ComputeEffectiveVisionRange( float baseRange,
													const float observerPos[3],
													const float targetPos[3],
													int targetEntNum,
													AiFaction observerFaction ) const
{
	float range = std::max( 0.0f, baseRange ) * globalVisionRangeMult_;
	const FactionAiProfile& prof = GetFactionProfile( observerFaction );

	// Deck Blackout cuts visual detection based on faction sensor capability.
	const DeckAlertLevel alert = ShipDeckGraph::Get().GetAlertAtPoint( targetPos ? targetPos : observerPos );
	if ( alert == DeckAlertLevel::Blackout || EpsGridManager::Get().IsBlackout() )
	{
		range *= prof.blackoutVisionScale;
	}

	// CloakSystemManager visibility gate (tachyon-tagged targets bypass stealth).
	if ( targetEntNum >= 0 )
	{
		const auto& cloak = CloakSystemManager::Get();
		const CloakState cs = cloak.GetState( targetEntNum );
		if ( cs == CloakState::Cloaked && !cloak.IsTachyonTagged( targetEntNum ) )
		{
			range = std::min( range, 96.0f );
		}
		else if ( cs == CloakState::Flickering && !cloak.IsTachyonTagged( targetEntNum ) )
		{
			range *= 0.65f;
		}
	}
	return range;
}

AiGroupBlackboard& UnifiedAiSystem::FindOrCreateGroup( int groupId )
{
	for ( AiGroupBlackboard& g : groups_ )
	{
		if ( g.groupId == groupId ) return g;
	}
	AiGroupBlackboard g;
	g.groupId = groupId;
	groups_.push_back( std::move( g ) );
	return groups_.back();
}

const AiGroupBlackboard* UnifiedAiSystem::FindGroupConst( int groupId ) const
{
	for ( const AiGroupBlackboard& g : groups_ )
	{
		if ( g.groupId == groupId ) return &g;
	}
	return nullptr;
}

void UnifiedAiSystem::UpsertGroupMember( int groupId, int entNum, AiFaction faction, const float origin[3] )
{
	AiGroupBlackboard& g = FindOrCreateGroup( groupId );
	for ( AiGroupMemberState& m : g.members )
	{
		if ( m.entNum == entNum )
		{
			m.faction = faction;
			if ( origin ) std::memcpy( m.origin, origin, sizeof( m.origin ) );
			return;
		}
	}
	AiGroupMemberState m;
	m.entNum = entNum;
	m.faction = faction;
	if ( origin ) std::memcpy( m.origin, origin, sizeof( m.origin ) );
	g.members.push_back( m );
}

void UnifiedAiSystem::RemoveGroupMember( int entNum )
{
	ReleaseCoverForEntity( entNum );
	for ( AiGroupBlackboard& g : groups_ )
	{
		g.members.erase(
			std::remove_if( g.members.begin(), g.members.end(),
							[entNum]( const AiGroupMemberState& m ) { return m.entNum == entNum; } ),
			g.members.end() );
	}
}

void UnifiedAiSystem::ShareThreatWithGroup( int groupId, int threatEntNum, const float threatPos[3], float nowSec )
{
	if ( !threatPos ) return;
	AiGroupBlackboard& g = FindOrCreateGroup( groupId );
	g.hasSharedThreat = true;
	g.sharedThreatEntNum = threatEntNum;
	std::memcpy( g.sharedThreatPos, threatPos, sizeof( g.sharedThreatPos ) );
	g.sharedThreatTimeSec = nowSec;
}

bool UnifiedAiSystem::GetSharedGroupThreat( int groupId, float nowSec, float outPos[3], int* outEntNum ) const
{
	const AiGroupBlackboard* g = FindGroupConst( groupId );
	if ( !g || !g->hasSharedThreat || ( nowSec - g->sharedThreatTimeSec ) > 8.0f )
	{
		return false;
	}
	if ( outPos ) std::memcpy( outPos, g->sharedThreatPos, sizeof( float ) * 3 );
	if ( outEntNum ) *outEntNum = g->sharedThreatEntNum;
	return true;
}

AiGroupRole UnifiedAiSystem::AssignTacticalRole( int groupId, int entNum, AiFaction faction )
{
	if ( faction == AiFaction::AmbientCrew )
	{
		return AiGroupRole::AmbientWork;
	}
	AiGroupBlackboard& g = FindOrCreateGroup( groupId );
	int suppressors = 0;
	int flankers = 0;
	AiGroupMemberState* self = nullptr;
	for ( AiGroupMemberState& m : g.members )
	{
		if ( m.entNum == entNum )
		{
			self = &m;
		}
		else if ( m.role == AiGroupRole::Suppress || m.role == AiGroupRole::HoldCover )
		{
			++suppressors;
		}
		else if ( m.role == AiGroupRole::Flank )
		{
			++flankers;
		}
	}
	const FactionAiProfile& prof = GetFactionProfile( faction );
	AiGroupRole role = AiGroupRole::Suppress;
	if ( suppressors > 0 && flankers <= suppressors && prof.flankPreference >= 0.5f )
	{
		role = AiGroupRole::Flank;
	}
	else if ( !prof.neverTakesCover && prof.coverPreference >= 0.7f )
	{
		role = AiGroupRole::HoldCover;
	}
	if ( self )
	{
		self->role = role;
	}
	return role;
}

AiCalloutKind UnifiedAiSystem::RequestGroupCallout( int groupId, AiCalloutKind desired, float nowSec )
{
	if ( desired == AiCalloutKind::None ) return AiCalloutKind::None;
	AiGroupBlackboard& g = FindOrCreateGroup( groupId );
	if ( nowSec < g.nextCalloutTimeSec )
	{
		return AiCalloutKind::None;
	}
	g.nextCalloutTimeSec = nowSec + 3.5f;
	return desired;
}

bool UnifiedAiSystem::ComputeLineOfFireSidestep( const float playerPos[3],
												 const float playerAimDir[3],
												 const float allyPos[3],
												 float outTargetPos[3] )
{
	if ( !playerPos || !playerAimDir || !allyPos || !outTargetPos ) return false;
	const float rx = allyPos[0] - playerPos[0];
	const float ry = allyPos[1] - playerPos[1];
	const float aLen = std::sqrt( playerAimDir[0] * playerAimDir[0] + playerAimDir[1] * playerAimDir[1] );
	if ( aLen < 1e-4f ) return false;
	const float ax = playerAimDir[0] / aLen;
	const float ay = playerAimDir[1] / aLen;
	const float along = rx * ax + ry * ay;
	if ( along < 24.0f || along > 384.0f ) return false;

	const float perpX = -ay;
	const float perpY = ax;
	const float lateral = rx * perpX + ry * perpY;
	if ( std::fabs( lateral ) > 36.0f ) return false;

	const float sideSign = ( lateral >= 0.0f ) ? 1.0f : -1.0f;
	outTargetPos[0] = allyPos[0] + perpX * sideSign * 64.0f;
	outTargetPos[1] = allyPos[1] + perpY * sideSign * 64.0f;
	outTargetPos[2] = allyPos[2];
	return true;
}

void UnifiedAiSystem::TriggerTurretBlindBerserk( int entityNum, float durationSec )
{
	if ( entityNum < 0 || !( durationSec > 0.0f ) )
	{
		return;
	}
	const float expire = lastTickTimeSec_ + durationSec;
	for ( TurretBlindBerserkState& st : blindBerserkTurrets_ )
	{
		if ( st.entityNum == entityNum )
		{
			st.expireTimeSec = std::max( st.expireTimeSec, expire );
			return;
		}
	}
	blindBerserkTurrets_.push_back( TurretBlindBerserkState{ entityNum, expire } );
}

bool UnifiedAiSystem::IsTurretBlindBerserk( int entityNum ) const
{
	if ( entityNum < 0 )
	{
		return false;
	}
	for ( const TurretBlindBerserkState& st : blindBerserkTurrets_ )
	{
		if ( st.entityNum == entityNum )
		{
			return lastTickTimeSec_ < st.expireTimeSec;
		}
	}
	return false;
}

bool UnifiedAiSystem::DeployHoloDecoy( const float pos[3], float yawDeg, float durationSec )
{
	if ( !pos || !( durationSec > 0.0f ) )
	{
		return false;
	}
	if ( holoDecoy_.active || holoDecoy_.cooldownSec > 0.0f )
	{
		return false;
	}
	holoDecoy_.active = true;
	std::memcpy( holoDecoy_.pos, pos, sizeof( holoDecoy_.pos ) );
	holoDecoy_.yawDeg = yawDeg;
	holoDecoy_.remainingSec = durationSec;
	holoDecoy_.cooldownSec = kHoloDecoyCooldownSec;
	holoDecoy_.aggroRadius = kHoloDecoyAggroRadius;
	return true;
}

void UnifiedAiSystem::ClearHoloDecoy()
{
	holoDecoy_.active = false;
	holoDecoy_.remainingSec = 0.0f;
}

const ActiveHoloDecoy& UnifiedAiSystem::GetActiveHoloDecoy() const
{
	return holoDecoy_;
}

bool UnifiedAiSystem::HackTurretToFriendly( int turretEntNum, float durationSec )
{
	if ( turretEntNum < 0 || !( durationSec > 0.0f ) )
	{
		return false;
	}
	const float expire = lastTickTimeSec_ + durationSec;
	bool found = false;
	for ( HackedTurretState& st : hackedTurrets_ )
	{
		if ( st.entityNum == turretEntNum )
		{
			st.expireTimeSec = std::max( st.expireTimeSec, expire );
			found = true;
			break;
		}
	}
	if ( !found )
	{
		hackedTurrets_.push_back( HackedTurretState{ turretEntNum, expire, -1, false } );
	}
	ApplyHackedTurretStateToActor( turretEntNum, true );
	return true;
}

bool UnifiedAiSystem::IsTurretHackedFriendly( int turretEntNum ) const
{
	return IsTurretHackedFriendly( turretEntNum, lastTickTimeSec_ );
}

bool UnifiedAiSystem::IsTurretHackedFriendly( int turretEntNum, float nowSec ) const
{
	if ( turretEntNum < 0 )
	{
		return false;
	}
	for ( const HackedTurretState& st : hackedTurrets_ )
	{
		if ( st.entityNum == turretEntNum )
		{
			return nowSec < st.expireTimeSec;
		}
	}
	return false;
}

void UnifiedAiSystem::ApplyHackedTurretStateToActor( int entNum, bool hacked )
{
#ifdef HAZARD_SIM_MODULE
	if ( entNum <= 0 || entNum >= MAX_GENTITIES || !g_entities )
	{
		return;
	}
	const gentity_t* ge = &g_entities[entNum];
	if ( !ge->inuse || !ge->entity || !ge->entity->isSubclassOf( Actor ) )
	{
		return;
	}
	Actor* actor = static_cast<Actor*>( ge->entity );
	HackedTurretState* entry = nullptr;
	for ( HackedTurretState& st : hackedTurrets_ )
	{
		if ( st.entityNum == entNum )
		{
			entry = &st;
			break;
		}
	}
	if ( hacked )
	{
		if ( entry && !entry->allianceApplied )
		{
			if ( entry->originalActorType < 0 )
			{
				entry->originalActorType = static_cast<int>( actor->actortype );
			}
			actor->actortype = IS_TEAMMATE;
			entry->allianceApplied = true;
		}
		if ( actor->enemyManager )
		{
			Entity* cur = actor->enemyManager->GetCurrentEnemy();
			if ( cur && ( cur->isSubclassOf( Player ) ||
				 ( cur->isSubclassOf( Actor ) && static_cast<Actor*>( cur )->actortype == IS_TEAMMATE ) ) )
			{
				actor->enemyManager->ClearCurrentEnemy();
				actor->enemyManager->ClearHateList();
			}
		}
	}
	else if ( entry && entry->allianceApplied )
	{
		const int restored = ( entry->originalActorType >= 0 && entry->originalActorType < NUM_ACTORTYPES )
			? entry->originalActorType
			: static_cast<int>( IS_ENEMY );
		actor->actortype = static_cast<actortype_t>( restored );
		entry->allianceApplied = false;
		if ( actor->enemyManager )
		{
			actor->enemyManager->ClearCurrentEnemy();
			actor->enemyManager->ClearHateList();
		}
	}
#else
	(void)entNum;
	(void)hacked;
#endif
}

AiFaction UnifiedAiSystem::GetEffectiveFaction( int entNum, AiFaction baseFaction ) const
{
	return IsTurretHackedFriendly( entNum ) ? AiFaction::HazardTeam : baseFaction;
}

void UnifiedAiSystem::SetGlobalVisionRangeMult( float mult )
{
	if ( std::isnan( mult ) )
	{
		return;
	}
	globalVisionRangeMult_ = std::clamp( mult, 0.25f, 1.5f );
}

float UnifiedAiSystem::GetGlobalVisionRangeMult() const
{
	return globalVisionRangeMult_;
}

AiActorIntent UnifiedAiSystem::EvaluateActorIntent( const AiDecisionContext& ctx )
{
	AiActorIntent intent;
	// Invariant: SCRIPTED scenes and dialogues always keep strict priority.
	if ( ctx.scriptedLocked )
	{
		intent.action = AiActionKind::ScriptedOverride;
		return intent;
	}

	const bool hackedFriendly = IsTurretHackedFriendly( ctx.entNum );
	const AiFaction effectiveFaction = hackedFriendly ? AiFaction::HazardTeam : ctx.faction;
	const bool effectiveIsAlly = hackedFriendly || ctx.isPlayerAlly;
	const FactionAiProfile& prof = GetFactionProfile( effectiveFaction );
	UpsertGroupMember( ctx.groupId, ctx.entNum, effectiveFaction, ctx.origin );

	// 0. Blinded berserk turret/drone fires wildly at nearest actor regardless of faction.
	if ( IsTurretBlindBerserk( ctx.entNum ) )
	{
		intent.action = AiActionKind::SuppressFire;
		intent.role = AiGroupRole::Suppress;
		intent.fireWeapon = true;
		intent.emotionTag = 3;
		if ( ctx.hasThreat )
		{
			intent.hasLookTarget = true;
			std::memcpy( intent.lookTarget, ctx.threatPos, sizeof( intent.lookTarget ) );
		}
		return intent;
	}

	// 1. Hazard evasion (fires, thermal cores, breaches for non-mag-boot actors).
	const float curHazard = EvaluatePointHazardCost( ctx.origin, effectiveFaction );
	if ( curHazard >= 1.5f )
	{
		ReleaseCoverForEntity( ctx.entNum );
		intent.action = AiActionKind::ReactHazard;
		intent.role = ( effectiveFaction == AiFaction::AmbientCrew ) ? AiGroupRole::Evacuate : AiGroupRole::HoldCover;
		intent.hasMoveTarget = true;
		float escape[3]{ ctx.origin[0] + 160.0f, ctx.origin[1], ctx.origin[2] };
		ComputeHazardDetourPoint( ctx.origin, escape, effectiveFaction, escape );
		std::memcpy( intent.moveTarget, escape, sizeof( intent.moveTarget ) );
		intent.moveSpeed = 260.0f;
		intent.emotionTag = 4; // Fear / Alert
		intent.callout = RequestGroupCallout( ctx.groupId, AiCalloutKind::HazardWarning, ctx.nowSec );
		return intent;
	}

	// 2. AmbientCrew non-combat smart-object loop (evacuates on Red Alert).
	if ( effectiveFaction == AiFaction::AmbientCrew )
	{
		const DeckAlertLevel alert = ShipDeckGraph::Get().GetAlertAtPoint( ctx.origin );
		if ( alert == DeckAlertLevel::RedAlert || alert == DeckAlertLevel::Blackout )
		{
			intent.action = AiActionKind::ReactHazard;
			intent.role = AiGroupRole::Evacuate;
			intent.emotionTag = 4;
			return intent;
		}
		if ( ctx.hasSmartObject )
		{
			intent.action = AiActionKind::OperateSmartObject;
			intent.role = AiGroupRole::AmbientWork;
			intent.hasMoveTarget = true;
			std::memcpy( intent.moveTarget, ctx.smartObjectPos, sizeof( intent.moveTarget ) );
			intent.hasLookTarget = true;
			std::memcpy( intent.lookTarget, ctx.smartObjectPos, sizeof( intent.lookTarget ) );
			intent.moveSpeed = 120.0f;
			intent.actingPose = ActingPoseKind::ConsoleWork;
		}
		return intent;
	}

	// 2b. TACT-01: Active Holo-Decoy draws fire from nearby hostiles and reveals cloaked Romulans.
	const bool isHostile = !effectiveIsAlly && effectiveFaction != AiFaction::HazardTeam;
	if ( isHostile && holoDecoy_.active )
	{
		const float r = holoDecoy_.aggroRadius;
		if ( DistSq3( ctx.origin, holoDecoy_.pos ) <= r * r )
		{
			intent.action = AiActionKind::SuppressFire;
			intent.role = AiGroupRole::Suppress;
			intent.hasLookTarget = true;
			std::memcpy( intent.lookTarget, holoDecoy_.pos, sizeof( intent.lookTarget ) );
			intent.fireWeapon = true;
			intent.requestCloak = false;
			if ( ctx.entNum >= 0 && CloakSystemManager::Get().GetState( ctx.entNum ) == CloakState::Cloaked )
			{
				CloakSystemManager::Get().TriggerWideBeamDecloak( ctx.entNum, 3.0f );
			}
			return intent;
		}
	}

	// 3. Friendly ally line-of-fire avoidance (never block player's aim).
	if ( effectiveIsAlly && ctx.playerAimingThroughMe )
	{
		const float* aimOrigin = ctx.hasPlayerPos ? ctx.playerPos : ctx.threatPos;
		float sidestep[3]{};
		if ( ComputeLineOfFireSidestep( aimOrigin, ctx.playerAimDir, ctx.origin, sidestep ) )
		{
			intent.action = AiActionKind::AvoidLineOfFire;
			intent.avoidingLineOfFire = true;
			intent.hasMoveTarget = true;
			std::memcpy( intent.moveTarget, sidestep, sizeof( intent.moveTarget ) );
			intent.moveSpeed = 240.0f;
			return intent;
		}
	}

	// 4. Explicit player squad tactical order (SQUAD-01 unified into GroupCoordinator).
	if ( effectiveIsAlly && ctx.hasSquadOrder )
	{
		intent.action = AiActionKind::ExecuteSquadTask;
		intent.role = AiGroupRole::Engineer;
		intent.hasMoveTarget = true;
		std::memcpy( intent.moveTarget, ctx.squadOrderPos, sizeof( intent.moveTarget ) );
		intent.moveSpeed = 235.0f;
		intent.actingPose = ActingPoseKind::TricorderScan;
		return intent;
	}

	// 5. Combat decision tree driven by faction profile + GroupBlackboard.
	float threatPos[3]{};
	bool haveThreat = ctx.hasThreat;
	// Hacked friendly turrets ignore player threats and only engage hostile actors.
	if ( hackedFriendly && haveThreat )
	{
		const bool threatIsPlayer = ( ctx.threatEntNum == 0 ) ||
			( ctx.threatEntNum < 0 && ctx.hasPlayerPos && DistSq3( ctx.threatPos, ctx.playerPos ) < 1.0f );
		if ( threatIsPlayer )
		{
			haveThreat = false;
		}
	}
	if ( haveThreat )
	{
		std::memcpy( threatPos, ctx.threatPos, sizeof( threatPos ) );
		if ( prof.collectiveThreatShare )
		{
			ShareThreatWithGroup( ctx.groupId, ctx.threatEntNum, threatPos, ctx.nowSec );
		}
	}
	else if ( !hackedFriendly )
	{
		haveThreat = GetSharedGroupThreat( ctx.groupId, ctx.nowSec, threatPos ) ||
					 QueryAudibleThreat( ctx.origin, ctx.nowSec, threatPos );
	}

	if ( !haveThreat )
	{
		return intent;
	}

	intent.hasLookTarget = true;
	std::memcpy( intent.lookTarget, threatPos, sizeof( intent.lookTarget ) );
	const AiGroupRole role = AssignTacticalRole( ctx.groupId, ctx.entNum, effectiveFaction );
	intent.role = role;

	// Klingon / Swarm melee charge on shield break.
	if ( prof.meleeOnShieldBreak >= 0.7f && ctx.shieldPct <= 15.0f )
	{
		intent.action = AiActionKind::MeleeCharge;
		intent.role = AiGroupRole::MeleeCharge;
		intent.hasMoveTarget = true;
		std::memcpy( intent.moveTarget, threatPos, sizeof( intent.moveTarget ) );
		intent.moveSpeed = 290.0f;
		intent.fireWeapon = true;
		intent.emotionTag = 3; // Angry
		intent.callout = RequestGroupCallout( ctx.groupId, AiCalloutKind::ShieldsDown, ctx.nowSec );
		return intent;
	}

	// Flush entrenched player with grenade / disruptor.
	if ( !prof.neverTakesCover && ctx.threatBehindCoverSec >= prof.flushCoverDelaySec )
	{
		intent.action = AiActionKind::FlushGrenade;
		intent.role = AiGroupRole::FlushGrenade;
		intent.requestGrenade = true;
		intent.fireWeapon = true;
		intent.callout = RequestGroupCallout( ctx.groupId, AiCalloutKind::FlushCover, ctx.nowSec );
		return intent;
	}

	// Romulan / Hirogen cloaked flank.
	if ( role == AiGroupRole::Flank && prof.cloakFlankWeight >= 0.5f )
	{
		intent.action = AiActionKind::FlankCloaked;
		intent.requestCloak = true;
		float dx = threatPos[0] - ctx.origin[0];
		float dy = threatPos[1] - ctx.origin[1];
		const float len = std::max( 1.0f, std::sqrt( dx * dx + dy * dy ) );
		intent.hasMoveTarget = true;
		intent.moveTarget[0] = threatPos[0] - ( dy / len ) * 180.0f;
		intent.moveTarget[1] = threatPos[1] + ( dx / len ) * 180.0f;
		intent.moveTarget[2] = threatPos[2];
		intent.moveSpeed = 250.0f;
		intent.callout = RequestGroupCallout( ctx.groupId, AiCalloutKind::Flanking, ctx.nowSec );
		return intent;
	}

	// Cover reservation when shields are low or faction favors cover.
	if ( !prof.neverTakesCover && ( ctx.shieldPct < 40.0f || role == AiGroupRole::HoldCover ) )
	{
		float coverPos[3]{};
		if ( ReserveBestCover( ctx.entNum, ctx.origin, threatPos, 640.0f, coverPos ) >= 0 )
		{
			intent.action = AiActionKind::UseCover;
			intent.hasMoveTarget = true;
			std::memcpy( intent.moveTarget, coverPos, sizeof( intent.moveTarget ) );
			intent.moveSpeed = 230.0f;
			intent.fireWeapon = ( ctx.shieldPct >= 25.0f );
			return intent;
		}
	}

	// Default: Borg relentless advance or squad suppression fire.
	intent.action = prof.neverTakesCover ? AiActionKind::MoveTactical : AiActionKind::SuppressFire;
	intent.hasMoveTarget = prof.neverTakesCover;
	if ( intent.hasMoveTarget )
	{
		std::memcpy( intent.moveTarget, threatPos, sizeof( intent.moveTarget ) );
		intent.moveSpeed = ( effectiveFaction == AiFaction::Borg ) ? 150.0f : 240.0f;
	}
	intent.fireWeapon = true;
	return intent;
}

void UnifiedAiSystem::Tick( float nowSec )
{
	float dt = 0.0f;
	if ( !std::isnan( nowSec ) )
	{
		if ( hasTicked_ && nowSec >= lastTickTimeSec_ )
		{
			dt = nowSec - lastTickTimeSec_;
		}
		else if ( !hasTicked_ && nowSec > 0.0f )
		{
			dt = nowSec;
		}
		lastTickTimeSec_ = nowSec;
		hasTicked_ = true;
	}
	if ( dt > 0.0f )
	{
		if ( holoDecoy_.active )
		{
			holoDecoy_.remainingSec = std::max( 0.0f, holoDecoy_.remainingSec - dt );
			if ( holoDecoy_.remainingSec <= 0.0f )
			{
				holoDecoy_.active = false;
			}
		}
		if ( holoDecoy_.cooldownSec > 0.0f )
		{
			holoDecoy_.cooldownSec = std::max( 0.0f, holoDecoy_.cooldownSec - dt );
		}
	}
	sounds_.erase(
		std::remove_if( sounds_.begin(), sounds_.end(),
						[nowSec]( const SoundStimulus& s ) { return s.expireTimeSec < nowSec; } ),
		sounds_.end() );
	blindBerserkTurrets_.erase(
		std::remove_if( blindBerserkTurrets_.begin(), blindBerserkTurrets_.end(),
						[nowSec]( const TurretBlindBerserkState& st ) { return nowSec >= st.expireTimeSec; } ),
		blindBerserkTurrets_.end() );
	for ( const HackedTurretState& st : hackedTurrets_ )
	{
		if ( nowSec >= st.expireTimeSec )
		{
			ApplyHackedTurretStateToActor( st.entityNum, false );
		}
	}
	hackedTurrets_.erase(
		std::remove_if( hackedTurrets_.begin(), hackedTurrets_.end(),
						[nowSec]( const HackedTurretState& st ) { return nowSec >= st.expireTimeSec; } ),
		hackedTurrets_.end() );
}

void UnifiedAiSystem::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	int hCount = static_cast<int>( hazards_.size() );
	arc.ArchiveInteger( &hCount );
	if ( arc.Loading() )
	{
		hCount = std::clamp( hCount, 0, 512 );
		hazards_.resize( static_cast<size_t>( hCount ) );
		groups_.clear();
		coverSlots_.clear();
		sounds_.clear();
		blindBerserkTurrets_.clear();
		hackedTurrets_.clear();
		holoDecoy_ = ActiveHoloDecoy{};
		globalVisionRangeMult_ = 1.0f;
		lastEvalTimeSec_.fill( -1.0f );
		lastTickTimeSec_ = 0.0f;
		hasTicked_ = false;
	}
	for ( int i = 0; i < hCount; ++i )
	{
		NavHazardVolume& h = hazards_[static_cast<size_t>( i )];
		arc.ArchiveInteger( &h.id );
		int k = static_cast<int>( h.kind );
		arc.ArchiveInteger( &k );
		if ( arc.Loading() ) h.kind = static_cast<NavHazardKind>( std::clamp( k, 0, 3 ) );
		for ( int c = 0; c < 3; ++c ) arc.ArchiveFloat( &h.origin[c] );
		arc.ArchiveFloat( &h.radius );
		arc.ArchiveFloat( &h.costMultiplier );
		arc.ArchiveBool( &h.active );
	}
	if ( arc.Saving() || level.loadingSavegameVersion >= 13 )
	{
		arc.ArchiveFloat( &lastTickTimeSec_ );
		arc.ArchiveBool( &hasTicked_ );
		arc.ArchiveFloat( &globalVisionRangeMult_ );

		arc.ArchiveBool( &holoDecoy_.active );
		for ( int c = 0; c < 3; ++c ) arc.ArchiveFloat( &holoDecoy_.pos[c] );
		arc.ArchiveFloat( &holoDecoy_.yawDeg );
		arc.ArchiveFloat( &holoDecoy_.remainingSec );
		arc.ArchiveFloat( &holoDecoy_.cooldownSec );
		arc.ArchiveFloat( &holoDecoy_.aggroRadius );

		int htCount = static_cast<int>( hackedTurrets_.size() );
		arc.ArchiveInteger( &htCount );
		if ( arc.Loading() )
		{
			htCount = std::clamp( htCount, 0, 256 );
			hackedTurrets_.resize( static_cast<size_t>( htCount ) );
		}
		for ( int i = 0; i < htCount; ++i )
		{
			HackedTurretState& st = hackedTurrets_[static_cast<size_t>( i )];
			arc.ArchiveInteger( &st.entityNum );
			arc.ArchiveFloat( &st.expireTimeSec );
			arc.ArchiveInteger( &st.originalActorType );
			arc.ArchiveBool( &st.allianceApplied );
		}

		int bbCount = static_cast<int>( blindBerserkTurrets_.size() );
		arc.ArchiveInteger( &bbCount );
		if ( arc.Loading() )
		{
			bbCount = std::clamp( bbCount, 0, 256 );
			blindBerserkTurrets_.resize( static_cast<size_t>( bbCount ) );
		}
		for ( int i = 0; i < bbCount; ++i )
		{
			TurretBlindBerserkState& st = blindBerserkTurrets_[static_cast<size_t>( i )];
			arc.ArchiveInteger( &st.entityNum );
			arc.ArchiveFloat( &st.expireTimeSec );
		}
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim
