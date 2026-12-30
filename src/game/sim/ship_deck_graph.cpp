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

} // namespace

ShipDeckGraph& ShipDeckGraph::Get()
{
	static ShipDeckGraph instance;
	return instance;
}

void ShipDeckGraph::Reset()
{
	sectors_.clear();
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
	ShipSectorState& sec = existing ? *existing : sectors_.emplace_back();
	sec.sectorId = sectorId;
	sec.stitchSection = stitchSection;
	sec.crisisExempt = crisisExempt;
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
	else if ( !sec.gravityEnabled || sec.hullIntegrity < 90.0f || sec.hazardLevel > 0.1f )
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

DeckAlertLevel ShipDeckGraph::GetAlertAtPoint( const float pos[3] ) const
{
	if ( EpsGridManager::Get().IsBlackout() )
	{
		return DeckAlertLevel::Blackout;
	}
	const int sid = FindSectorAtPoint( pos );
	if ( const ShipSectorState* sec = FindSector( sid ) )
	{
		return sec->alertLevel;
	}
	if ( ZeroGSystem::Get().IsPointInVacuum( pos ) )
	{
		return DeckAlertLevel::RedAlert;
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
	sectors_ = std::move( loaded );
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
