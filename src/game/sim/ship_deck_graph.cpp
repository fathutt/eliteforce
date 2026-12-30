/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "ship_deck_graph.h"
#include "dmg_cascade.h"
#include "eps_grid.h"
#include "hull_breach.h"
#include "zerog_system.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "archive.h"
#include "doors.h"
#include "entity.h"
#include "sim_utils.h"
#include "vector.h"
#endif

namespace hz_sim
{
namespace
{

bool PointInBounds( const float p[3], const float mins[3], const float maxs[3] )
{
	return p[0] >= mins[0] && p[0] <= maxs[0] &&
		   p[1] >= mins[1] && p[1] <= maxs[1] &&
		   p[2] >= mins[2] && p[2] <= maxs[2];
}

void AppendUniqueInt( std::vector<int>& vec, int v )
{
	if ( std::find( vec.begin(), vec.end(), v ) == vec.end() )
	{
		vec.push_back( v );
	}
}

template <typename T>
void WritePod( std::vector<uint8_t>& out, const T& val )
{
	const uint8_t* p = reinterpret_cast<const uint8_t*>( &val );
	out.insert( out.end(), p, p + sizeof( T ) );
}

template <typename T>
bool ReadPod( const std::vector<uint8_t>& in, size_t& off, T& val )
{
	if ( off + sizeof( T ) > in.size() )
	{
		return false;
	}
	std::memcpy( &val, in.data() + off, sizeof( T ) );
	off += sizeof( T );
	return true;
}

void WriteIntVec( std::vector<uint8_t>& out, const std::vector<int>& vec )
{
	const uint32_t n = static_cast<uint32_t>( vec.size() );
	WritePod( out, n );
	for ( int v : vec )
	{
		WritePod( out, v );
	}
}

bool ReadIntVec( const std::vector<uint8_t>& in, size_t& off, std::vector<int>& vec )
{
	uint32_t n = 0;
	if ( !ReadPod( in, off, n ) || n > 1024u )
	{
		return false;
	}
	vec.resize( n );
	for ( uint32_t i = 0; i < n; ++i )
	{
		if ( !ReadPod( in, off, vec[i] ) )
		{
			return false;
		}
	}
	return true;
}

bool IsUsableInteractiveKind( DeckInteractiveKind kind )
{
	return kind == DeckInteractiveKind::LcarsForcefield ||
		   kind == DeckInteractiveKind::LcarsLighting ||
		   kind == DeckInteractiveKind::LcarsGravity ||
		   kind == DeckInteractiveKind::LcarsAlertTerminal ||
		   kind == DeckInteractiveKind::Replicator;
}

bool IsDestructibleInteractiveKind( DeckInteractiveKind kind )
{
	return kind == DeckInteractiveKind::CryoPipe ||
		   kind == DeckInteractiveKind::PlasmaCoil;
}

float DistSq3( const float a[3], const float b[3] )
{
	const float dx = a[0] - b[0];
	const float dy = a[1] - b[1];
	const float dz = a[2] - b[2];
	return dx * dx + dy * dy + dz * dz;
}

const char* AlertModeLabel( DeckAlertLevel level )
{
	switch ( level )
	{
	case DeckAlertLevel::Normal:      return "Alert: NORMAL";
	case DeckAlertLevel::YellowAlert: return "Alert: YELLOW ALERT";
	case DeckAlertLevel::RedAlert:    return "Alert: RED ALERT";
	case DeckAlertLevel::Blackout:    return "Alert: BLACKOUT";
	case DeckAlertLevel::BlueAlert:   return "Alert: BLUE ALERT";
	}
	return "Alert: NORMAL";
}

} // namespace

ShipDeckGraph& ShipDeckGraph::Get()
{
	static ShipDeckGraph instance;
	return instance;
}

DeckAlertEffects ShipDeckGraph::ComputeAlertEffects( DeckAlertLevel level )
{
	DeckAlertEffects fx{};
	fx.level = level;
	switch ( level )
	{
	case DeckAlertLevel::Normal:
		fx.crewPosture = CrewAlertPosture::Routine;
		break;
	case DeckAlertLevel::YellowAlert:
		fx.shieldRegenMult = 1.15f;
		fx.crewPosture = CrewAlertPosture::Ready;
		break;
	case DeckAlertLevel::RedAlert:
		fx.shieldRegenMult = 1.20f;
		fx.weaponBonusMult = 1.15f;
		fx.autoEmergencyForcefields = true;
		fx.replicatorsCombatMode = true;
		fx.crewPosture = CrewAlertPosture::BattleStations;
		break;
	case DeckAlertLevel::BlueAlert:
		fx.o2EvaMult = 1.25f;
		fx.autoEmergencyForcefields = true;
		fx.autoSealAirlocks = true;
		fx.crewPosture = CrewAlertPosture::EvacSeal;
		break;
	case DeckAlertLevel::Blackout:
		fx.aiVisionRangeMult = 0.50f;
		fx.shieldRegenMult = 0.70f;
		fx.powerTurretsAndFields = false;
		fx.crewPosture = CrewAlertPosture::Emergency;
		break;
	}
	return fx;
}

void ShipDeckGraph::Reset()
{
	sectors_.clear();
	shipAlertMode_ = DeckAlertLevel::Normal;
	interactiveNodes_.clear();
	turretNodes_.clear();
	nextNodeId_ = 1;
	replicatorBuffUntilSec_ = -1.0f;
}

void ShipDeckGraph::SetForcefieldToggleCallback( ForcefieldToggleCallback cb )
{
	forcefieldToggleCallback_ = cb;
}

ShipSectorState& ShipDeckGraph::EnsureDefaultSector()
{
	if ( ShipSectorState* s = FindSector( 0 ) )
	{
		return *s;
	}
	ShipSectorState sec;
	sec.sectorId = 0;
	sec.hasBounds = false;
	sectors_.push_back( sec );
	return sectors_.back();
}

void ShipDeckGraph::RegisterSector( int sectorId,
									const float mins[3],
									const float maxs[3],
									int stitchSection,
									bool crisisExempt )
{
	ShipSectorState* existing = FindSector( sectorId );
	const bool isNew = ( existing == nullptr );
	ShipSectorState& sec = existing ? *existing : sectors_.emplace_back();
	sec.sectorId = sectorId;
	sec.stitchSection = stitchSection;
	sec.crisisExempt = crisisExempt;
	if ( isNew )
	{
		sec.alertLevel = EpsGridManager::Get().IsBlackout() ? DeckAlertLevel::Blackout : shipAlertMode_;
	}
	sec.hasBounds = ( mins != nullptr && maxs != nullptr );
	if ( sec.hasBounds )
	{
		for ( int i = 0; i < 3; ++i )
		{
			sec.mins[i] = std::min( mins[i], maxs[i] );
			sec.maxs[i] = std::max( mins[i], maxs[i] );
		}
	}
}

void ShipDeckGraph::ConnectSectors( int sectorA, int sectorB )
{
	if ( sectorA == sectorB )
	{
		return;
	}
	ShipSectorState* a = FindSector( sectorA );
	ShipSectorState* b = FindSector( sectorB );
	if ( a && b )
	{
		AppendUniqueInt( a->adjacentSectors, sectorB );
		AppendUniqueInt( b->adjacentSectors, sectorA );
	}
}

void ShipDeckGraph::SetSectorCrisisExempt( int sectorId, bool exempt )
{
	if ( ShipSectorState* s = FindSector( sectorId ) )
	{
		s->crisisExempt = exempt;
	}
}

void ShipDeckGraph::AttachBreach( int sectorId, int breachId )
{
	ShipSectorState* s = FindSector( sectorId );
	if ( !s )
	{
		RegisterSector( sectorId, nullptr, nullptr );
		s = FindSector( sectorId );
	}
	if ( s )
	{
		AppendUniqueInt( s->breachIds, breachId );
	}
}

void ShipDeckGraph::AttachGravityGenerator( int sectorId, int genId )
{
	ShipSectorState* s = FindSector( sectorId );
	if ( !s )
	{
		RegisterSector( sectorId, nullptr, nullptr );
		s = FindSector( sectorId );
	}
	if ( s )
	{
		AppendUniqueInt( s->generatorIds, genId );
	}
}

void ShipDeckGraph::AttachEpsTerminal( int sectorId, int termId )
{
	ShipSectorState* s = FindSector( sectorId );
	if ( !s )
	{
		RegisterSector( sectorId, nullptr, nullptr );
		s = FindSector( sectorId );
	}
	if ( s )
	{
		AppendUniqueInt( s->terminalIds, termId );
	}
}

int ShipDeckGraph::FindSectorAtPoint( const float pos[3] ) const
{
	if ( pos )
	{
		for ( const ShipSectorState& s : sectors_ )
		{
			if ( s.hasBounds && PointInBounds( pos, s.mins, s.maxs ) )
			{
				return s.sectorId;
			}
		}
	}
	return 0;
}

ShipSectorState* ShipDeckGraph::FindSector( int sectorId )
{
	for ( ShipSectorState& s : sectors_ )
	{
		if ( s.sectorId == sectorId )
		{
			return &s;
		}
	}
	return nullptr;
}

const ShipSectorState* ShipDeckGraph::FindSector( int sectorId ) const
{
	for ( const ShipSectorState& s : sectors_ )
	{
		if ( s.sectorId == sectorId )
		{
			return &s;
		}
	}
	return nullptr;
}

const std::vector<ShipSectorState>& ShipDeckGraph::GetSectors() const
{
	return sectors_;
}

void ShipDeckGraph::RecomputeSectorAlert( ShipSectorState& sec )
{
	if ( sec.epsAlloc[static_cast<size_t>( EpsChannel::LightingSensors )] < EpsGridManager::kMinPoweredMW )
	{
		sec.alertLevel = DeckAlertLevel::Blackout;
	}
	else if ( sec.inVacuum || sec.hullIntegrity < 60.0f || sec.hazardLevel >= 0.5f )
	{
		sec.alertLevel = DeckAlertLevel::RedAlert;
	}
	else if ( shipAlertMode_ == DeckAlertLevel::BlueAlert || shipAlertMode_ == DeckAlertLevel::RedAlert )
	{
		sec.alertLevel = shipAlertMode_;
	}
	else if ( !sec.gravityEnabled || sec.hullIntegrity < 90.0f || sec.hazardLevel > 0.1f ||
			  shipAlertMode_ == DeckAlertLevel::YellowAlert )
	{
		sec.alertLevel = DeckAlertLevel::YellowAlert;
	}
	else
	{
		sec.alertLevel = DeckAlertLevel::Normal;
	}
}

void ShipDeckGraph::ApplyHullImpact( int sectorId, float damage, const float hitPos[3], int currentTimeMs )
{
	ShipSectorState* sec = FindSector( sectorId );
	if ( !sec )
	{
		sec = &EnsureDefaultSector();
	}
	sec->hullIntegrity = std::max( 0.0f, sec->hullIntegrity - std::max( 0.0f, damage ) );
	sec->hazardLevel = std::min( 1.0f, sec->hazardLevel + damage * 0.01f );
	RecomputeSectorAlert( *sec );

	// Chain reaction: deck impact triggers staggered LCARS/EPS panel cascade.
	if ( damage >= 15.0f && hitPos )
	{
		const float dir[3] = { 1.0f, 0.0f, 0.0f };
		const int count = ( damage >= 35.0f ) ? 3 : 2;
		DmgCascadeManager::Get().TriggerImpactCascade( hitPos, dir, count, currentTimeMs );
	}
}

void ShipDeckGraph::SetSectorPressure( int sectorId, float pressure, bool inVacuum )
{
	ShipSectorState* sec = FindSector( sectorId );
	if ( !sec )
	{
		RegisterSector( sectorId, nullptr, nullptr );
		sec = FindSector( sectorId );
	}
	if ( !sec )
	{
		return;
	}
	sec->pressure = std::clamp( pressure, 0.0f, 1.0f );
	sec->inVacuum = inVacuum;
	if ( inVacuum )
	{
		// Vacuum suppresses plasma fires and toxic fumes.
		sec->hazardLevel = std::min( sec->hazardLevel, 0.25f );
	}
	RecomputeSectorAlert( *sec );
	if ( inVacuum && forcefieldToggleCallback_ &&
		 ComputeAlertEffects( sec->alertLevel ).autoEmergencyForcefields )
	{
		float center[3] = { 0.0f, 0.0f, 0.0f };
		float rad = 1024.0f;
		if ( sec->hasBounds )
		{
			const float dx = sec->maxs[0] - sec->mins[0];
			const float dy = sec->maxs[1] - sec->mins[1];
			const float dz = sec->maxs[2] - sec->mins[2];
			center[0] = 0.5f * ( sec->mins[0] + sec->maxs[0] );
			center[1] = 0.5f * ( sec->mins[1] + sec->maxs[1] );
			center[2] = 0.5f * ( sec->mins[2] + sec->maxs[2] );
			rad = std::max( 512.0f, 0.5f * std::sqrt( dx * dx + dy * dy + dz * dz ) );
		}
		forcefieldToggleCallback_( center, rad, true );
	}
}

void ShipDeckGraph::SetSectorGravity( int sectorId, bool enabled )
{
	ShipSectorState* sec = FindSector( sectorId );
	if ( !sec )
	{
		RegisterSector( sectorId, nullptr, nullptr );
		sec = FindSector( sectorId );
	}
	if ( !sec )
	{
		return;
	}
	sec->gravityEnabled = enabled;
	RecomputeSectorAlert( *sec );
}

void ShipDeckGraph::SetSectorEpsAlloc( int sectorId, const std::array<int, 4>& alloc )
{
	ShipSectorState* sec = FindSector( sectorId );
	if ( !sec )
	{
		sec = &EnsureDefaultSector();
	}
	sec->epsAlloc = alloc;
	sec->gravityEnabled = ( alloc[static_cast<size_t>( EpsChannel::Gravity )] >= EpsGridManager::kMinPoweredMW );
	RecomputeSectorAlert( *sec );
}

void ShipDeckGraph::SetSectorAlert( int sectorId, DeckAlertLevel alert )
{
	ShipSectorState* sec = FindSector( sectorId );
	if ( !sec )
	{
		sec = &EnsureDefaultSector();
	}
	sec->alertLevel = alert;
}

void ShipDeckGraph::SyncGlobalEpsToSectors( const std::array<int, 4>& alloc, bool blackout )
{
	if ( sectors_.empty() )
	{
		EnsureDefaultSector();
	}
	for ( ShipSectorState& sec : sectors_ )
	{
		sec.epsAlloc = alloc;
		if ( blackout )
		{
			sec.alertLevel = DeckAlertLevel::Blackout;
		}
		else
		{
			RecomputeSectorAlert( sec );
		}
	}
}

void ShipDeckGraph::SetShipAlertMode( DeckAlertLevel level )
{
	shipAlertMode_ = level;
	auto& eps = EpsGridManager::Get();
	eps.ApplyAlertRoutingBias( level );
	const std::array<int, 4> alloc = eps.GetAllocations();
	const DeckAlertEffects fx = ComputeAlertEffects( level );

	if ( sectors_.empty() )
	{
		EnsureDefaultSector();
	}
	for ( ShipSectorState& sec : sectors_ )
	{
		sec.epsAlloc = alloc;
		if ( !sec.inVacuum )
		{
			sec.alertLevel = level;
		}
	}
	for ( DeckInteractiveNode& node : interactiveNodes_ )
	{
		if ( node.kind == DeckInteractiveKind::LcarsForcefield )
		{
			if ( !fx.powerTurretsAndFields )
			{
				node.activeState = false;
				if ( forcefieldToggleCallback_ )
				{
					const float* pos = node.hasTargetOrigin ? node.targetOrigin : node.origin;
					forcefieldToggleCallback_( pos, 384.0f, false );
				}
			}
			else if ( fx.autoEmergencyForcefields )
			{
				node.activeState = true;
				if ( forcefieldToggleCallback_ )
				{
					const float* pos = node.hasTargetOrigin ? node.targetOrigin : node.origin;
					forcefieldToggleCallback_( pos, 384.0f, true );
				}
			}
		}
		else if ( node.kind == DeckInteractiveKind::LcarsLighting )
		{
			const ShipSectorState* sec = FindSector( node.sectorId );
			if ( !sec || !sec->inVacuum )
			{
				node.activeState = ( level == DeckAlertLevel::Blackout );
			}
		}
	}

	if ( forcefieldToggleCallback_ && ( fx.autoSealAirlocks || fx.autoEmergencyForcefields ) )
	{
		for ( const ShipSectorState& sec : sectors_ )
		{
			float center[3] = { 0.0f, 0.0f, 0.0f };
			float rad = 1024.0f;
			if ( sec.hasBounds )
			{
				const float dx = sec.maxs[0] - sec.mins[0];
				const float dy = sec.maxs[1] - sec.mins[1];
				const float dz = sec.maxs[2] - sec.mins[2];
				center[0] = 0.5f * ( sec.mins[0] + sec.maxs[0] );
				center[1] = 0.5f * ( sec.mins[1] + sec.maxs[1] );
				center[2] = 0.5f * ( sec.mins[2] + sec.maxs[2] );
				rad = std::max( 512.0f, 0.5f * std::sqrt( dx * dx + dy * dy + dz * dz ) );
			}
			forcefieldToggleCallback_( center, rad, true );
		}
	}
}

DeckAlertLevel ShipDeckGraph::CycleShipAlertMode()
{
	DeckAlertLevel next = DeckAlertLevel::Normal;
	switch ( shipAlertMode_ )
	{
	case DeckAlertLevel::Normal:      next = DeckAlertLevel::Yellow; break;
	case DeckAlertLevel::YellowAlert: next = DeckAlertLevel::Red; break;
	case DeckAlertLevel::RedAlert:    next = DeckAlertLevel::BlueAlert; break;
	case DeckAlertLevel::BlueAlert:   next = DeckAlertLevel::Blackout; break;
	case DeckAlertLevel::Blackout:    next = DeckAlertLevel::Normal; break;
	}
	SetShipAlertMode( next );
	return shipAlertMode_;
}

DeckAlertLevel ShipDeckGraph::GetShipAlertMode() const
{
	return shipAlertMode_;
}

DeckAlertEffects ShipDeckGraph::GetSectorAlertEffects( int sectorId ) const
{
	if ( const ShipSectorState* sec = FindSector( sectorId ) )
	{
		return ComputeAlertEffects( sec->alertLevel );
	}
	return ComputeAlertEffects( shipAlertMode_ );
}

DeckAlertLevel ShipDeckGraph::GetAlertAtPoint( const float pos[3] ) const
{
	const int sid = FindSectorAtPoint( pos );
	if ( const ShipSectorState* sec = FindSector( sid ) )
	{
		return sec->alertLevel;
	}
	if ( EpsGridManager::Get().IsBlackout() )
	{
		return DeckAlertLevel::Blackout;
	}
	if ( ZeroGSystem::Get().IsPointInVacuum( pos ) )
	{
		return DeckAlertLevel::RedAlert;
	}
	if ( shipAlertMode_ != DeckAlertLevel::Normal )
	{
		return shipAlertMode_;
	}
	if ( ZeroGSystem::Get().IsPointInZeroG( pos ) )
	{
		return DeckAlertLevel::YellowAlert;
	}
	return DeckAlertLevel::Normal;
}

float ShipDeckGraph::GetPressureAtPoint( const float pos[3] ) const
{
	if ( ZeroGSystem::Get().IsPointInVacuum( pos ) )
	{
		return 0.0f;
	}
	const int sid = FindSectorAtPoint( pos );
	if ( const ShipSectorState* sec = FindSector( sid ) )
	{
		return sec->pressure;
	}
	return 1.0f;
}

DeckInteractiveNode* ShipDeckGraph::FindInteractiveNodeMutable( int nodeId )
{
	for ( DeckInteractiveNode& n : interactiveNodes_ )
	{
		if ( n.nodeId == nodeId )
		{
			return &n;
		}
	}
	return nullptr;
}

const DeckInteractiveNode* ShipDeckGraph::FindInteractiveNode( int nodeId ) const
{
	for ( const DeckInteractiveNode& n : interactiveNodes_ )
	{
		if ( n.nodeId == nodeId )
		{
			return &n;
		}
	}
	return nullptr;
}

const std::vector<DeckInteractiveNode>& ShipDeckGraph::GetInteractiveNodes() const
{
	return interactiveNodes_;
}

void ShipDeckGraph::RegisterTurretNode( int entNum, const float origin[3], int sectorId )
{
	if ( entNum < 0 || !origin )
	{
		return;
	}
	const int sid = ( sectorId >= 0 ) ? sectorId : FindSectorAtPoint( origin );
	for ( DeckTurretNode& t : turretNodes_ )
	{
		if ( t.entNum == entNum )
		{
			t.sectorId = sid;
			t.origin[0] = origin[0];
			t.origin[1] = origin[1];
			t.origin[2] = origin[2];
			return;
		}
	}
	DeckTurretNode node{};
	node.entNum = entNum;
	node.sectorId = sid;
	node.origin[0] = origin[0];
	node.origin[1] = origin[1];
	node.origin[2] = origin[2];
	turretNodes_.push_back( node );
}

void ShipDeckGraph::ClearTurretNodes()
{
	turretNodes_.clear();
}

const std::vector<DeckTurretNode>& ShipDeckGraph::GetTurretNodes() const
{
	return turretNodes_;
}

int ShipDeckGraph::RegisterInteractiveNode( const DeckInteractiveNode& node )
{
	DeckInteractiveNode copy = node;
	if ( copy.nodeId <= 0 )
	{
		copy.nodeId = nextNodeId_++;
	}
	else
	{
		nextNodeId_ = std::max( nextNodeId_, copy.nodeId + 1 );
	}
	if ( copy.sectorId < 0 )
	{
		copy.sectorId = FindSectorAtPoint( copy.origin );
	}
	if ( copy.maxHealth <= 0.0f )
	{
		copy.maxHealth = 60.0f;
	}
	if ( copy.health <= 0.0f && !copy.ruptured )
	{
		copy.health = copy.maxHealth;
	}
	copy.maxHealth = std::max( copy.maxHealth, copy.health );

	if ( DeckInteractiveNode* existing = FindInteractiveNodeMutable( copy.nodeId ) )
	{
		*existing = copy;
		return copy.nodeId;
	}
	interactiveNodes_.push_back( copy );
	return copy.nodeId;
}

bool ShipDeckGraph::UseInteractiveNode( int nodeId, float nowSec, DeckInteractResult& out )
{
	out = DeckInteractResult{};
	DeckInteractiveNode* node = FindInteractiveNodeMutable( nodeId );
	if ( !node || !IsUsableInteractiveKind( node->kind ) )
	{
		return false;
	}
	out.nodeId = node->nodeId;
	out.kind = node->kind;
	out.sectorId = node->sectorId;

	switch ( node->kind )
	{
	case DeckInteractiveKind::LcarsForcefield:
		node->activeState = !node->activeState;
		if ( forcefieldToggleCallback_ )
		{
			const float* targetPos = node->hasTargetOrigin ? node->targetOrigin : node->origin;
			forcefieldToggleCallback_( targetPos, 384.0f, node->activeState );
		}
		out.success = true;
		out.newToggleState = node->activeState;
		out.label = node->activeState ? "Emergency Forcefield: ACTIVE" : "Emergency Forcefield: LOWERED";
		return true;

	case DeckInteractiveKind::LcarsLighting:
	{
		ShipSectorState* sec = FindSector( node->sectorId );
		if ( !sec )
		{
			RegisterSector( node->sectorId, nullptr, nullptr );
			sec = FindSector( node->sectorId );
		}
		if ( !sec )
		{
			return false;
		}
		const bool turnBlackoutOn = ( sec->alertLevel != DeckAlertLevel::Blackout );
		if ( turnBlackoutOn )
		{
			sec->alertLevel = DeckAlertLevel::Blackout;
			sec->epsAlloc[static_cast<size_t>( EpsChannel::LightingSensors )] = 0;
			node->activeState = true;
			out.newToggleState = true;
			out.newAlertLevel = DeckAlertLevel::Blackout;
			out.label = "Deck Lighting: BLACKOUT";
		}
		else
		{
			sec->alertLevel = DeckAlertLevel::Normal;
			sec->epsAlloc[static_cast<size_t>( EpsChannel::LightingSensors )] =
				std::max( sec->epsAlloc[static_cast<size_t>( EpsChannel::LightingSensors )], 25 );
			node->activeState = false;
			out.newToggleState = false;
			out.newAlertLevel = DeckAlertLevel::Normal;
			out.label = "Deck Lighting: NORMAL";
		}
		out.success = true;
		return true;
	}

	case DeckInteractiveKind::LcarsGravity:
	{
		ShipSectorState* sec = FindSector( node->sectorId );
		if ( !sec )
		{
			RegisterSector( node->sectorId, nullptr, nullptr );
			sec = FindSector( node->sectorId );
		}
		if ( !sec )
		{
			return false;
		}
		const bool newGrav = !sec->gravityEnabled;
		SetSectorGravity( sec->sectorId, newGrav );
		if ( sec->hasBounds )
		{
			ZeroGSystem::Get().RegisterZone(
				kLcarsGravityZoneBase + sec->sectorId,
				sec->mins,
				sec->maxs,
				newGrav,
				sec->inVacuum,
				!newGrav );
		}
		node->activeState = newGrav;
		out.success = true;
		out.newToggleState = newGrav;
		out.newAlertLevel = sec->alertLevel;
		out.label = newGrav ? "Gravity Plating: ONLINE" : "Gravity Plating: ZERO-G";
		return true;
	}

	case DeckInteractiveKind::LcarsAlertTerminal:
	{
		const DeckAlertLevel next = CycleShipAlertMode();
		out.success = true;
		out.newAlertLevel = next;
		out.label = AlertModeLabel( next );
		return true;
	}

	case DeckInteractiveKind::Replicator:
	{
		if ( node->cooldownUntilSec > 0.0f && nowSec < node->cooldownUntilSec )
		{
			out.success = false;
			out.onCooldown = true;
			out.cooldownRemainingSec = node->cooldownUntilSec - nowSec;
			out.label = "Replicator Recharging";
			return false;
		}
		const DeckAlertEffects fx = GetSectorAlertEffects( node->sectorId );
		node->cooldownUntilSec = nowSec + kReplicatorCooldownSec;
		out.success = true;
		out.newAlertLevel = fx.level;
		if ( fx.replicatorsCombatMode )
		{
			out.combatMode = true;
			out.healthGain = 25;
			out.armorGain = 15;
			out.coolBuffMult = 1.0f;
			out.coolBuffDurationSec = 0.0f;
			out.label = "Combat Hypospray (+25 HP / +15 Armor)";
		}
		else
		{
			out.combatMode = false;
			out.healthGain = 10;
			out.armorGain = 0;
			out.coolBuffMult = kReplicatorCoolBuffMult;
			out.coolBuffDurationSec = kReplicatorCoolBuffSec;
			replicatorBuffUntilSec_ = std::max( replicatorBuffUntilSec_, nowSec + kReplicatorCoolBuffSec );
			out.label = "Tea. Earl Grey. Hot.";
		}
		return true;
	}

	case DeckInteractiveKind::None:
	case DeckInteractiveKind::CryoPipe:
	case DeckInteractiveKind::PlasmaCoil:
		break;
	}
	return false;
}

bool ShipDeckGraph::UseNearestInteractiveNode( const float pos[3], float maxDist, float nowSec, DeckInteractResult& out )
{
	out = DeckInteractResult{};
	if ( !pos || maxDist <= 0.0f )
	{
		return false;
	}
	int bestId = -1;
	float bestDistSq = maxDist * maxDist;
	for ( const DeckInteractiveNode& n : interactiveNodes_ )
	{
		if ( !IsUsableInteractiveKind( n.kind ) )
		{
			continue;
		}
		const float d2 = DistSq3( pos, n.origin );
		if ( d2 <= bestDistSq )
		{
			bestDistSq = d2;
			bestId = n.nodeId;
		}
	}
	return ( bestId > 0 ) ? UseInteractiveNode( bestId, nowSec, out ) : false;
}

bool ShipDeckGraph::DamageInteractiveNode( int nodeId, float damage, bool isWideOrStun, float nowSec, DeckNodeDamageResult& out )
{
	out = DeckNodeDamageResult{};
	DeckInteractiveNode* node = FindInteractiveNodeMutable( nodeId );
	if ( !node || !IsDestructibleInteractiveKind( node->kind ) || node->ruptured || damage <= 0.0f )
	{
		return false;
	}

	out.nodeId = node->nodeId;
	out.kind = node->kind;
	out.sectorId = node->sectorId;
	out.origin[0] = node->origin[0];
	out.origin[1] = node->origin[1];
	out.origin[2] = node->origin[2];
	out.hit = true;

	node->health = std::max( 0.0f, node->health - damage );
	if ( node->health > 0.0f )
	{
		return true;
	}

	node->ruptured = true;
	out.ruptured = true;

	if ( node->kind == DeckInteractiveKind::CryoPipe )
	{
		node->effectRemainingSec = kCryoCloudDurationSec;
		node->effectRadius = kCryoCloudRadius;
		out.effectRadius = kCryoCloudRadius;
		out.effectDurationSec = kCryoCloudDurationSec;
		out.coolsPlayerWeaponToZero = true;
		out.enemySlowMult = kCryoSlowMult;

		if ( ShipSectorState* sec = FindSector( node->sectorId ) )
		{
			if ( sec->hazardLevel > 0.0f )
			{
				sec->hazardLevel = 0.0f;
				RecomputeSectorAlert( *sec );
			}
			out.extinguishedSectorFire = true;
		}
	}
	else if ( node->kind == DeckInteractiveKind::PlasmaCoil )
	{
		const float rad = isWideOrStun ? kPlasmaEmpWideStunRadius : kPlasmaEmpRadius;
		node->effectRadius = rad;
		node->effectRemainingSec = kPlasmaEmpStunSec;
		out.effectRadius = rad;
		out.effectDurationSec = kPlasmaEmpStunSec;
		out.stripsBorgAdaptation = true;
		out.stunsTargets = true;
		DmgCascadeManager::Get().TriggerExplosion(
			node->origin,
			rad * 0.5f,
			static_cast<int>( std::max( 0.0f, nowSec ) * 1000.0f ) );
	}
	return true;
}

bool ShipDeckGraph::DamageInteractiveNodesNear( const float pos[3],
												float radius,
												float damage,
												bool isWideOrStun,
												float nowSec,
												std::vector<DeckNodeDamageResult>& out )
{
	if ( !pos || radius <= 0.0f || damage <= 0.0f )
	{
		return false;
	}
	const float r2 = radius * radius;
	bool anyHit = false;
	for ( const DeckInteractiveNode& n : interactiveNodes_ )
	{
		if ( !IsDestructibleInteractiveKind( n.kind ) || n.ruptured )
		{
			continue;
		}
		if ( DistSq3( pos, n.origin ) <= r2 )
		{
			DeckNodeDamageResult res{};
			if ( DamageInteractiveNode( n.nodeId, damage, isWideOrStun, nowSec, res ) )
			{
				out.push_back( res );
				anyHit = true;
			}
		}
	}
	return anyHit;
}

void ShipDeckGraph::TickInteractiveNodes( float dtSec, float nowSec )
{
	(void)nowSec;
	if ( dtSec <= 0.0f )
	{
		return;
	}
	for ( DeckInteractiveNode& n : interactiveNodes_ )
	{
		if ( n.effectRemainingSec > 0.0f )
		{
			n.effectRemainingSec = std::max( 0.0f, n.effectRemainingSec - dtSec );
		}
	}
}

bool ShipDeckGraph::IsPointInCryoCloud( const float pos[3] ) const
{
	if ( !pos )
	{
		return false;
	}
	for ( const DeckInteractiveNode& n : interactiveNodes_ )
	{
		if ( n.kind == DeckInteractiveKind::CryoPipe && n.ruptured && n.effectRemainingSec > 0.0f )
		{
			const float rad = ( n.effectRadius > 0.0f ) ? n.effectRadius : kCryoCloudRadius;
			if ( DistSq3( pos, n.origin ) <= rad * rad )
			{
				return true;
			}
		}
	}
	return false;
}

float ShipDeckGraph::GetCryoSlowMultAtPoint( const float pos[3] ) const
{
	return IsPointInCryoCloud( pos ) ? kCryoSlowMult : 1.0f;
}

bool ShipDeckGraph::IsNearCryoOrReplicator( const float pos[3], float radius ) const
{
	if ( !pos || radius <= 0.0f )
	{
		return false;
	}
	const float r2 = radius * radius;
	for ( const DeckInteractiveNode& n : interactiveNodes_ )
	{
		if ( n.kind == DeckInteractiveKind::Replicator )
		{
			if ( DistSq3( pos, n.origin ) <= r2 )
			{
				return true;
			}
		}
		else if ( n.kind == DeckInteractiveKind::CryoPipe )
		{
			if ( ( !n.ruptured || n.effectRemainingSec > 0.0f ) && DistSq3( pos, n.origin ) <= r2 )
			{
				return true;
			}
		}
	}
	return false;
}

float ShipDeckGraph::GetReplicatorCoolBuffMult( float nowSec ) const
{
	return ( replicatorBuffUntilSec_ > 0.0f && nowSec < replicatorBuffUntilSec_ )
		? kReplicatorCoolBuffMult
		: 1.0f;
}

void ShipDeckGraph::ExportEpsConduitLinks( std::vector<EpsConduitLink>& out ) const
{
	out.clear();
	const auto& eps = EpsGridManager::Get();
	const bool ffPowered = eps.AreForcefieldsPowered();
	const bool gravPowered = eps.IsGravityPowered();
	const bool lightPowered = !eps.IsBlackout();
	const bool tacPowered = eps.AreTurretsPowered();

	for ( const DeckInteractiveNode& n : interactiveNodes_ )
	{
		const ShipSectorState* sec = FindSector( n.sectorId );
		bool powered = lightPowered;
		switch ( n.kind )
		{
		case DeckInteractiveKind::LcarsForcefield:
			powered = ffPowered;
			break;
		case DeckInteractiveKind::LcarsLighting:
			powered = lightPowered && ( !sec || sec->alertLevel != DeckAlertLevel::Blackout );
			break;
		case DeckInteractiveKind::LcarsGravity:
			powered = gravPowered && ( !sec || sec->gravityEnabled );
			break;
		case DeckInteractiveKind::LcarsAlertTerminal:
		case DeckInteractiveKind::Replicator:
			powered = lightPowered;
			break;
		case DeckInteractiveKind::CryoPipe:
			powered = !n.ruptured;
			break;
		case DeckInteractiveKind::PlasmaCoil:
			powered = !n.ruptured && tacPowered;
			break;
		case DeckInteractiveKind::None:
			continue;
		}

		EpsConduitLink link{};
		link.from[0] = n.origin[0];
		link.from[1] = n.origin[1];
		link.from[2] = n.origin[2];
		if ( n.hasTargetOrigin )
		{
			link.to[0] = n.targetOrigin[0];
			link.to[1] = n.targetOrigin[1];
			link.to[2] = n.targetOrigin[2];
		}
		else if ( sec && sec->hasBounds )
		{
			link.to[0] = 0.5f * ( sec->mins[0] + sec->maxs[0] );
			link.to[1] = 0.5f * ( sec->mins[1] + sec->maxs[1] );
			link.to[2] = n.origin[2] + 64.0f;
		}
		else
		{
			link.to[0] = n.origin[0] + 64.0f;
			link.to[1] = n.origin[1];
			link.to[2] = n.origin[2] + 48.0f;
		}
		link.powered = powered;
		switch ( n.kind )
		{
		case DeckInteractiveKind::LcarsForcefield: link.kind = kConduitKindForcefield; break;
		case DeckInteractiveKind::LcarsLighting:   link.kind = kConduitKindLighting; break;
		case DeckInteractiveKind::LcarsGravity:    link.kind = kConduitKindGravity; break;
		default:                                   link.kind = kConduitKindPower; break;
		}
		out.push_back( link );
	}

	// Connect registered EPS junction terminals to the nearest interactive node in range.
	for ( const EpsTerminalState& term : eps.GetTerminals() )
	{
		const DeckInteractiveNode* nearest = nullptr;
		float bestDistSq = 1024.0f * 1024.0f;
		for ( const DeckInteractiveNode& n : interactiveNodes_ )
		{
			const float d2 = DistSq3( term.origin, n.origin );
			if ( d2 > 1.0f && d2 < bestDistSq )
			{
				bestDistSq = d2;
				nearest = &n;
			}
		}
		if ( nearest )
		{
			EpsConduitLink link{};
			link.from[0] = term.origin[0];
			link.from[1] = term.origin[1];
			link.from[2] = term.origin[2];
			link.to[0] = nearest->origin[0];
			link.to[1] = nearest->origin[1];
			link.to[2] = nearest->origin[2];
			link.powered = !term.damaged && lightPowered;
			link.kind = kConduitKindPower;
			out.push_back( link );
		}
	}

	// Export dedicated conduit links (kind = kConduitKindTurret) for registered turret/security nodes.
	for ( const DeckTurretNode& t : turretNodes_ )
	{
		const EpsTerminalState* nearestTerm = nullptr;
		float bestDistSq = 1024.0f * 1024.0f;
		for ( const EpsTerminalState& term : eps.GetTerminals() )
		{
			const float d2 = DistSq3( term.origin, t.origin );
			if ( d2 > 1.0f && d2 < bestDistSq )
			{
				bestDistSq = d2;
				nearestTerm = &term;
			}
		}
		EpsConduitLink link{};
		if ( nearestTerm )
		{
			link.from[0] = nearestTerm->origin[0];
			link.from[1] = nearestTerm->origin[1];
			link.from[2] = nearestTerm->origin[2];
			link.powered = !nearestTerm->damaged && tacPowered;
		}
		else
		{
			link.from[0] = t.origin[0];
			link.from[1] = t.origin[1];
			link.from[2] = t.origin[2] + 64.0f;
			link.powered = tacPowered;
		}
		link.to[0] = t.origin[0];
		link.to[1] = t.origin[1];
		link.to[2] = t.origin[2];
		link.kind = kConduitKindTurret;
		out.push_back( link );
	}
}

void ShipDeckGraph::SerializeState( std::vector<uint8_t>& out ) const
{
	out.clear();
	const uint32_t count = static_cast<uint32_t>( sectors_.size() );
	WritePod( out, count );
	for ( const ShipSectorState& s : sectors_ )
	{
		WritePod( out, s.sectorId );
		WritePod( out, s.stitchSection );
		WritePod( out, s.mins );
		WritePod( out, s.maxs );
		WritePod( out, s.hasBounds );
		WritePod( out, s.epsAlloc );
		WritePod( out, s.hullIntegrity );
		WritePod( out, s.pressure );
		WritePod( out, s.inVacuum );
		WritePod( out, s.gravityEnabled );
		WritePod( out, s.alertLevel );
		WritePod( out, s.hazardLevel );
		WritePod( out, s.crisisExempt );
		WriteIntVec( out, s.breachIds );
		WriteIntVec( out, s.generatorIds );
		WriteIntVec( out, s.terminalIds );
		WriteIntVec( out, s.adjacentSectors );
	}
	WritePod( out, shipAlertMode_ );
	WritePod( out, nextNodeId_ );
	WritePod( out, replicatorBuffUntilSec_ );
	const uint32_t nodeCount = static_cast<uint32_t>( interactiveNodes_.size() );
	WritePod( out, nodeCount );
	for ( const DeckInteractiveNode& n : interactiveNodes_ )
	{
		WritePod( out, n );
	}
	const uint32_t turretCount = static_cast<uint32_t>( turretNodes_.size() );
	WritePod( out, turretCount );
	for ( const DeckTurretNode& t : turretNodes_ )
	{
		WritePod( out, t );
	}
}

bool ShipDeckGraph::DeserializeState( const std::vector<uint8_t>& in )
{
	size_t off = 0;
	uint32_t count = 0;
	if ( !ReadPod( in, off, count ) || count > 1024u )
	{
		return false;
	}
	std::vector<ShipSectorState> loaded;
	loaded.reserve( count );
	for ( uint32_t i = 0; i < count; ++i )
	{
		ShipSectorState s;
		if ( !ReadPod( in, off, s.sectorId ) ||
			 !ReadPod( in, off, s.stitchSection ) ||
			 !ReadPod( in, off, s.mins ) ||
			 !ReadPod( in, off, s.maxs ) ||
			 !ReadPod( in, off, s.hasBounds ) ||
			 !ReadPod( in, off, s.epsAlloc ) ||
			 !ReadPod( in, off, s.hullIntegrity ) ||
			 !ReadPod( in, off, s.pressure ) ||
			 !ReadPod( in, off, s.inVacuum ) ||
			 !ReadPod( in, off, s.gravityEnabled ) ||
			 !ReadPod( in, off, s.alertLevel ) ||
			 !ReadPod( in, off, s.hazardLevel ) ||
			 !ReadPod( in, off, s.crisisExempt ) ||
			 !ReadIntVec( in, off, s.breachIds ) ||
			 !ReadIntVec( in, off, s.generatorIds ) ||
			 !ReadIntVec( in, off, s.terminalIds ) ||
			 !ReadIntVec( in, off, s.adjacentSectors ) )
		{
			return false;
		}
		loaded.push_back( std::move( s ) );
	}
	DeckAlertLevel loadedAlert = DeckAlertLevel::Normal;
	int loadedNextNodeId = 1;
	float loadedRepBuff = -1.0f;
	std::vector<DeckInteractiveNode> loadedNodes;
	std::vector<DeckTurretNode> loadedTurrets;
	if ( off < in.size() )
	{
		uint32_t nodeCount = 0;
		if ( !ReadPod( in, off, loadedAlert ) ||
			 !ReadPod( in, off, loadedNextNodeId ) ||
			 !ReadPod( in, off, loadedRepBuff ) ||
			 !ReadPod( in, off, nodeCount ) ||
			 nodeCount > 2048u )
		{
			return false;
		}
		loadedNodes.reserve( nodeCount );
		for ( uint32_t i = 0; i < nodeCount; ++i )
		{
			DeckInteractiveNode n{};
			if ( !ReadPod( in, off, n ) )
			{
				return false;
			}
			loadedNodes.push_back( n );
		}
		if ( off < in.size() )
		{
			uint32_t turretCount = 0;
			if ( !ReadPod( in, off, turretCount ) || turretCount > 512u )
			{
				return false;
			}
			loadedTurrets.reserve( turretCount );
			for ( uint32_t i = 0; i < turretCount; ++i )
			{
				DeckTurretNode t{};
				if ( !ReadPod( in, off, t ) )
				{
					return false;
				}
				loadedTurrets.push_back( t );
			}
		}
	}
	sectors_ = std::move( loaded );
	shipAlertMode_ = loadedAlert;
	nextNodeId_ = std::max( 1, loadedNextNodeId );
	replicatorBuffUntilSec_ = loadedRepBuff;
	interactiveNodes_ = std::move( loadedNodes );
	turretNodes_ = std::move( loadedTurrets );
	return true;
}

void ShipDeckGraph::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	std::vector<uint8_t> blob;
	int blobSize = 0;
	if ( arc.Saving() )
	{
		SerializeState( blob );
		blobSize = static_cast<int>( blob.size() );
	}
	arc.ArchiveInteger( &blobSize );
	if ( arc.Loading() )
	{
		blobSize = std::clamp( blobSize, 0, 1 << 20 );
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
		DeserializeState( blob );
	}
#else
	(void)arc;
#endif
}

// ============================================================================
// ShipCrisisDirector (L4D/FTL-style pacing director inside Pillar 3)
// ============================================================================

ShipCrisisDirector& ShipCrisisDirector::Get()
{
	static ShipCrisisDirector instance;
	return instance;
}

void ShipCrisisDirector::Reset( uint64_t seed )
{
	mode_ = CrisisMode::Off;
	phase_ = CrisisPhase::Idle;
	pausedForScripted_ = false;
	intensity_ = 0.0f;
	phaseTimerSec_ = 0.0f;
	rngState_ = ( seed != 0 ) ? seed : 0x517cc1b727220a95ULL;
	telegraph_ = CrisisTelegraphState{};
	dispatched_.clear();
	totalDispatched_ = 0;
}

void ShipCrisisDirector::SetMode( CrisisMode mode )
{
	mode_ = mode;
	if ( mode_ == CrisisMode::Off )
	{
		phase_ = CrisisPhase::Idle;
		telegraph_ = CrisisTelegraphState{};
		phaseTimerSec_ = 0.0f;
	}
	else if ( phase_ == CrisisPhase::Idle )
	{
		phase_ = CrisisPhase::BuildUp;
		phaseTimerSec_ = ( mode_ == CrisisMode::Siege ) ? 4.0f : 7.0f;
	}
}

CrisisMode ShipCrisisDirector::GetMode() const
{
	return mode_;
}

void ShipCrisisDirector::SetPausedForScripted( bool paused )
{
	pausedForScripted_ = paused;
	if ( paused )
	{
		telegraph_ = CrisisTelegraphState{};
		if ( phase_ == CrisisPhase::Telegraph )
		{
			phase_ = CrisisPhase::BuildUp;
			phaseTimerSec_ = 2.0f;
		}
	}
}

bool ShipCrisisDirector::IsPausedForScripted() const
{
	return pausedForScripted_;
}

void ShipCrisisDirector::ReportCombatIntensity( float delta )
{
	intensity_ = std::clamp( intensity_ + delta, 0.0f, 1.0f );
}

float ShipCrisisDirector::GetIntensity() const
{
	return intensity_;
}

CrisisPhase ShipCrisisDirector::GetPhase() const
{
	return phase_;
}

const CrisisTelegraphState& ShipCrisisDirector::GetTelegraph() const
{
	return telegraph_;
}

uint32_t ShipCrisisDirector::NextRandom()
{
	// Deterministic PCG32-XSH-RR step (matches Level::rng conventions).
	const uint64_t old = rngState_;
	rngState_ = old * 6364136223846793005ULL + 1442695040888963407ULL;
	const uint32_t xorshifted = static_cast<uint32_t>( ( ( old >> 18u ) ^ old ) >> 27u );
	const uint32_t rot = static_cast<uint32_t>( old >> 59u );
	return ( xorshifted >> rot ) | ( xorshifted << ( ( 0u - rot ) & 31u ) );
}

float ShipCrisisDirector::NextRandomFloat()
{
	return static_cast<float>( NextRandom() >> 8 ) * ( 1.0f / 16777216.0f );
}

int ShipCrisisDirector::PickTargetSector( const float playerPos[3] )
{
	const auto& graph = ShipDeckGraph::Get();
	const int playerSector = graph.FindSectorAtPoint( playerPos );
	std::vector<int> candidates;
	if ( const ShipSectorState* ps = graph.FindSector( playerSector ) )
	{
		if ( !ps->crisisExempt )
		{
			candidates.push_back( ps->sectorId );
		}
		for ( int adj : ps->adjacentSectors )
		{
			if ( const ShipSectorState* as = graph.FindSector( adj ) )
			{
				if ( !as->crisisExempt )
				{
					candidates.push_back( as->sectorId );
				}
			}
		}
	}
	if ( candidates.empty() )
	{
		for ( const ShipSectorState& s : graph.GetSectors() )
		{
			if ( !s.crisisExempt )
			{
				candidates.push_back( s.sectorId );
			}
		}
	}
	if ( candidates.empty() )
	{
		return -1;
	}
	return candidates[NextRandom() % candidates.size()];
}

CrisisEventKind ShipCrisisDirector::PickCrisisKind( const ShipSectorState& sec, bool forcefieldsBlockingMain )
{
	if ( forcefieldsBlockingMain )
	{
		return CrisisEventKind::BoardingDetour;
	}
	std::vector<CrisisEventKind> options;
	if ( !sec.inVacuum && ( !sec.breachIds.empty() || mode_ == CrisisMode::Siege ) )
	{
		options.push_back( CrisisEventKind::HullBreach );
	}
	if ( sec.gravityEnabled &&
		 ( !sec.generatorIds.empty() || mode_ == CrisisMode::Siege || mode_ == CrisisMode::Derelict ) )
	{
		options.push_back( CrisisEventKind::GravityFailure );
	}
	if ( !sec.terminalIds.empty() || EpsGridManager::Get().IsEpsGridEnabled() )
	{
		options.push_back( CrisisEventKind::EpsOverload );
	}
	options.push_back( CrisisEventKind::ConsoleCascade );
	return options[NextRandom() % options.size()];
}

void ShipCrisisDirector::ExecutePendingCrisis( int currentTimeMs )
{
	auto& graph = ShipDeckGraph::Get();
	ShipSectorState* sec = graph.FindSector( telegraph_.targetSectorId );
	if ( !sec || sec->crisisExempt )
	{
		telegraph_ = CrisisTelegraphState{};
		return;
	}

	const CrisisEventKind kind = telegraph_.pendingKind;
	switch ( kind )
	{
	case CrisisEventKind::HullBreach:
		if ( !sec->breachIds.empty() )
		{
			const int bid = sec->breachIds[NextRandom() % sec->breachIds.size()];
			HullBreachManager::Get().ApplyDamage( bid, 100.0f );
			graph.SetSectorPressure( sec->sectorId, 0.0f, true );
		}
		break;
	case CrisisEventKind::GravityFailure:
		if ( !sec->generatorIds.empty() )
		{
			const int gid = sec->generatorIds[NextRandom() % sec->generatorIds.size()];
			ZeroGSystem::Get().DamageGravityGenerator( gid, 100.0f );
			graph.SetSectorGravity( sec->sectorId, false );
		}
		break;
	case CrisisEventKind::EpsOverload:
		if ( !sec->terminalIds.empty() )
		{
			const int tid = sec->terminalIds[NextRandom() % sec->terminalIds.size()];
			EpsGridManager::Get().DamageTerminal( tid, 100.0f );
		}
		graph.ApplyHullImpact( sec->sectorId, 25.0f, telegraph_.origin, currentTimeMs );
		break;
	case CrisisEventKind::ConsoleCascade:
		graph.ApplyHullImpact( sec->sectorId, 35.0f, telegraph_.origin, currentTimeMs );
		break;
	case CrisisEventKind::BoardingDetour:
		graph.SetSectorAlert( sec->sectorId, DeckAlertLevel::RedAlert );
		break;
	case CrisisEventKind::None:
		break;
	}

	CrisisDispatchedEvent ev;
	ev.kind = kind;
	ev.sectorId = sec->sectorId;
	ev.origin[0] = telegraph_.origin[0];
	ev.origin[1] = telegraph_.origin[1];
	ev.origin[2] = telegraph_.origin[2];
	ev.timeMs = currentTimeMs;
	dispatched_.push_back( ev );
	++totalDispatched_;
	telegraph_ = CrisisTelegraphState{};
}

void ShipCrisisDirector::Tick( float dt, int currentTimeMs, const float playerPos[3], bool forcefieldsBlockingMain )
{
	if ( dt <= 0.0f || mode_ == CrisisMode::Off || pausedForScripted_ )
	{
		return;
	}

	// Natural intensity decay keeps pacing alternating between peaks and breathers.
	intensity_ = std::max( 0.0f, intensity_ - 0.05f * dt );

	switch ( phase_ )
	{
	case CrisisPhase::Idle:
		phase_ = CrisisPhase::BuildUp;
		phaseTimerSec_ = ( mode_ == CrisisMode::Siege ) ? 4.0f : 7.0f;
		break;

	case CrisisPhase::BuildUp:
		phaseTimerSec_ -= dt * ( 1.0f + 0.5f * intensity_ );
		if ( phaseTimerSec_ <= 0.0f )
		{
			const int targetSector = PickTargetSector( playerPos );
			const ShipSectorState* sec = ShipDeckGraph::Get().FindSector( targetSector );
			if ( !sec )
			{
				phaseTimerSec_ = 3.0f;
				break;
			}
			telegraph_.targetSectorId = targetSector;
			telegraph_.pendingKind = PickCrisisKind( *sec, forcefieldsBlockingMain );
			telegraph_.remainingSec = kMinTelegraphSec + NextRandomFloat() * ( kMaxTelegraphSec - kMinTelegraphSec );
			if ( sec->hasBounds )
			{
				for ( int i = 0; i < 3; ++i )
				{
					telegraph_.origin[i] = 0.5f * ( sec->mins[i] + sec->maxs[i] );
				}
			}
			else if ( playerPos )
			{
				telegraph_.origin[0] = playerPos[0];
				telegraph_.origin[1] = playerPos[1];
				telegraph_.origin[2] = playerPos[2];
			}
			phase_ = CrisisPhase::Telegraph;
		}
		break;

	case CrisisPhase::Telegraph:
		telegraph_.remainingSec -= dt;
		if ( telegraph_.remainingSec <= 0.0f )
		{
			ExecutePendingCrisis( currentTimeMs );
			intensity_ = std::min( 1.0f, intensity_ + 0.35f );
			phase_ = CrisisPhase::Peak;
			phaseTimerSec_ = ( mode_ == CrisisMode::Siege ) ? 3.5f : 5.0f;
		}
		break;

	case CrisisPhase::Peak:
		phaseTimerSec_ -= dt;
		if ( phaseTimerSec_ <= 0.0f )
		{
			phase_ = CrisisPhase::Relax;
			phaseTimerSec_ = ( mode_ == CrisisMode::Siege ) ? 6.0f : 10.0f;
		}
		break;

	case CrisisPhase::Relax:
		phaseTimerSec_ -= dt;
		if ( phaseTimerSec_ <= 0.0f )
		{
			phase_ = CrisisPhase::BuildUp;
			phaseTimerSec_ = ( mode_ == CrisisMode::Siege ) ? 4.5f : 8.0f;
		}
		break;
	}
}

void ShipCrisisDirector::PopDispatchedEvents( std::vector<CrisisDispatchedEvent>& out )
{
	out.insert( out.end(), dispatched_.begin(), dispatched_.end() );
	dispatched_.clear();
}

int ShipCrisisDirector::GetTotalDispatchedCount() const
{
	return totalDispatched_;
}

bool ShipCrisisDirector::HasBlockingForcefieldNearPlayer( const float playerPos[3] )
{
	if ( !playerPos || !EpsGridManager::Get().AreForcefieldsPowered() )
	{
		return false;
	}
#ifdef HAZARD_SIM_MODULE
	auto ContainsForcefield = []( const char* s ) -> bool {
		if ( !s || !s[0] )
		{
			return false;
		}
		for ( const char* p = s; *p; ++p )
		{
			if ( !Q_stricmpn( p, "forcefield", 10 ) )
			{
				return true;
			}
		}
		return false;
	};
	const Vector pVec( playerPos[0], playerPos[1], playerPos[2] );
	for ( gentity_t* ed = active_edicts.next; ed != &active_edicts; ed = ed->next )
	{
		if ( !ed->inuse || !ed->entity || !ed->entity->isSubclassOf( Door ) )
		{
			continue;
		}
		Door* door = static_cast<Door*>( ed->entity );
		if ( !door->isCompletelyClosed() && !door->locked )
		{
			continue;
		}
		if ( !ContainsForcefield( door->targetname.c_str() ) && !ContainsForcefield( door->model.c_str() ) )
		{
			continue;
		}
		const Vector center = ( door->origin.lengthSquared() >= 1e-2f ) ? door->origin : door->centroid;
		if ( ( center - pVec ).lengthSquared() <= 384.0f * 384.0f )
		{
			return true;
		}
	}
#endif
	return false;
}

void ShipCrisisDirector::ExecuteDispatchedCrisisInWorld( const CrisisDispatchedEvent& ev,
														 const float playerPos[3],
														 int currentTimeMs )
{
#ifdef HAZARD_SIM_MODULE
	const float refPos[3] = {
		playerPos ? playerPos[0] : ev.origin[0],
		playerPos ? playerPos[1] : ev.origin[1],
		playerPos ? playerPos[2] : ev.origin[2]
	};
	constexpr float kPi = 3.14159265358979323846f;

	if ( ev.kind == CrisisEventKind::ConsoleCascade || ev.kind == CrisisEventKind::EpsOverload )
	{
		const Vector start( refPos[0], refPos[1], refPos[2] + 40.0f );
		const int baseSlot = std::abs( ( currentTimeMs / 100 ) + ev.sectorId * 3 ) & 7;
		float blastPos[3] = { refPos[0] + 240.0f, refPos[1], refPos[2] + 32.0f };
		bool foundSafeSpot = false;
		for ( int attempt = 0; attempt < 8; ++attempt )
		{
			const float ang = static_cast<float>( ( baseSlot + attempt ) & 7 ) * ( 0.25f * kPi );
			const Vector dir( std::cos( ang ), std::sin( ang ), 0.0f );
			const float targetDist = 240.0f + static_cast<float>( ( ( currentTimeMs / 37 ) + attempt * 41 ) % 160 );
			const Vector end = start + dir * targetDist;
			const trace_t tr = G_Trace( start, vec_zero, vec_zero, end, nullptr, MASK_SOLID, false, "ShipCrisis::Blast" );
			const float hitDist = targetDist * tr.fraction;
			if ( hitDist >= 180.0f )
			{
				Vector spot = Vector( tr.endpos );
				if ( tr.fraction < 1.0f )
				{
					spot += Vector( tr.plane.normal ) * 18.0f;
				}
				blastPos[0] = spot.x;
				blastPos[1] = spot.y;
				blastPos[2] = spot.z;
				foundSafeSpot = true;
				break;
			}
		}
		if ( !foundSafeSpot )
		{
			const float dx = ev.origin[0] - refPos[0];
			const float dy = ev.origin[1] - refPos[1];
			const float d2 = dx * dx + dy * dy;
			if ( d2 >= 180.0f * 180.0f && d2 <= 420.0f * 420.0f )
			{
				blastPos[0] = ev.origin[0];
				blastPos[1] = ev.origin[1];
				blastPos[2] = ev.origin[2];
			}
		}
		DmgCascadeManager::Get().TriggerExplosion( blastPos, 112.0f, currentTimeMs );
	}
	else if ( ev.kind == CrisisEventKind::HullBreach )
	{
		auto& hb = HullBreachManager::Get();
		int bestId = -1;
		float bestDistSq = 1024.0f * 1024.0f;
		for ( const HullBreachState& w : hb.GetWindows() )
		{
			if ( w.stage == HullBreachStage::Breached || w.stage == HullBreachStage::Sealed )
			{
				continue;
			}
			const float dx = w.origin[0] - refPos[0];
			const float dy = w.origin[1] - refPos[1];
			const float dz = w.origin[2] - refPos[2];
			const float d2 = dx * dx + dy * dy + dz * dz;
			if ( d2 < bestDistSq )
			{
				bestDistSq = d2;
				bestId = w.id;
			}
		}
		if ( bestId >= 0 )
		{
			hb.ApplyDamage( bestId, 100.0f );
			ShipDeckGraph::Get().SetSectorPressure( ev.sectorId, 0.0f, true );
			return;
		}

		// No intact window in range: breach a nearby wall traced from the player's corridor.
		const Vector start( refPos[0], refPos[1], refPos[2] + 40.0f );
		const int baseSlot = std::abs( ( currentTimeMs / 100 ) + ev.sectorId * 5 ) & 7;
		for ( int attempt = 0; attempt < 8; ++attempt )
		{
			const float ang = static_cast<float>( ( baseSlot + attempt ) & 7 ) * ( 0.25f * kPi );
			const Vector end = start + Vector( std::cos( ang ) * 640.0f, std::sin( ang ) * 640.0f, 0.0f );
			const trace_t tr = G_Trace( start, vec_zero, vec_zero, end, nullptr, MASK_SOLID, false, "ShipCrisis::Breach" );
			if ( tr.fraction < 1.0f && tr.fraction > 0.12f && std::fabs( tr.plane.normal[2] ) < 0.55f )
			{
				static int sDynamicBreachSeq = 0;
				const int breachId = 7500 + ( sDynamicBreachSeq++ % 400 );
				const float bPos[3] = {
					tr.endpos[0] + tr.plane.normal[0] * 8.0f,
					tr.endpos[1] + tr.plane.normal[1] * 8.0f,
					tr.endpos[2] + tr.plane.normal[2] * 8.0f
				};
				hb.RegisterWindow( breachId, bPos, 100.0f );
				ShipDeckGraph::Get().AttachBreach( ev.sectorId, breachId );
				hb.ApplyDamage( breachId, 100.0f );
				ShipDeckGraph::Get().SetSectorPressure( ev.sectorId, 0.0f, true );
				break;
			}
		}
	}
	else if ( ev.kind == CrisisEventKind::GravityFailure )
	{
		auto& graph = ShipDeckGraph::Get();
		const ShipSectorState* sec = graph.FindSector( ev.sectorId );
		float mins[3];
		float maxs[3];
		if ( sec && sec->hasBounds )
		{
			for ( int k = 0; k < 3; ++k )
			{
				mins[k] = sec->mins[k];
				maxs[k] = sec->maxs[k];
			}
		}
		else
		{
			for ( int k = 0; k < 3; ++k )
			{
				mins[k] = refPos[k] - 768.0f;
				maxs[k] = refPos[k] + 768.0f;
			}
		}
		const float durationSec = 12.0f + static_cast<float>( std::abs( ( currentTimeMs / 137 ) + ev.sectorId * 5 ) % 7 );
		ZeroGSystem::Get().TriggerTemporaryGravityFailure( ev.sectorId, mins, maxs, durationSec );
		graph.SetSectorGravity( ev.sectorId, false );
	}
#else
	(void)ev;
	(void)playerPos;
	(void)currentTimeMs;
#endif
}

void ShipCrisisDirector::SerializeState( std::vector<uint8_t>& out ) const
{
	out.clear();
	WritePod( out, mode_ );
	WritePod( out, phase_ );
	WritePod( out, pausedForScripted_ );
	WritePod( out, intensity_ );
	WritePod( out, phaseTimerSec_ );
	WritePod( out, rngState_ );
	WritePod( out, telegraph_ );
	WritePod( out, totalDispatched_ );
}

bool ShipCrisisDirector::DeserializeState( const std::vector<uint8_t>& in )
{
	size_t off = 0;
	CrisisMode m = CrisisMode::Off;
	CrisisPhase p = CrisisPhase::Idle;
	bool paused = false;
	float inten = 0.0f;
	float timer = 0.0f;
	uint64_t rng = 0;
	CrisisTelegraphState tel{};
	int total = 0;
	if ( !ReadPod( in, off, m ) ||
		 !ReadPod( in, off, p ) ||
		 !ReadPod( in, off, paused ) ||
		 !ReadPod( in, off, inten ) ||
		 !ReadPod( in, off, timer ) ||
		 !ReadPod( in, off, rng ) ||
		 !ReadPod( in, off, tel ) ||
		 !ReadPod( in, off, total ) )
	{
		return false;
	}
	mode_ = m;
	phase_ = p;
	pausedForScripted_ = paused;
	intensity_ = inten;
	phaseTimerSec_ = timer;
	rngState_ = rng;
	telegraph_ = tel;
	totalDispatched_ = total;
	dispatched_.clear();
	return true;
}

void ShipCrisisDirector::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	std::vector<uint8_t> blob;
	int blobSize = 0;
	if ( arc.Saving() )
	{
		SerializeState( blob );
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
		DeserializeState( blob );
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim
