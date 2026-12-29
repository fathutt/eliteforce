/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "transporter_enhancer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "actor.h"
#include "ammo.h"
#include "archive.h"
#include "entity.h"
#include "player.h"
#include "scriptslave.h"
#include "squad_command.h"
#include "trigger.h"
#endif

namespace hz_sim
{
namespace
{

bool PointInZone( const float p[3], const InterferenceZoneInfo& z )
{
	return p[0] >= z.mins[0] && p[0] <= z.maxs[0] &&
		   p[1] >= z.mins[1] && p[1] <= z.maxs[1] &&
		   p[2] >= z.mins[2] && p[2] <= z.maxs[2];
}

template <typename T>
void WritePod( std::vector<uint8_t>& out, const T& val )
{
	const uint8_t* p = reinterpret_cast<const uint8_t*>( &val );
	out.insert( out.end(), p, p + sizeof( T ) );
}

template <typename T>
bool ReadPod( const std::vector<uint8_t>& in, size_t& offset, T& val )
{
	if ( offset + sizeof( T ) > in.size() )
	{
		return false;
	}
	std::memcpy( &val, in.data() + offset, sizeof( T ) );
	offset += sizeof( T );
	return true;
}

} // namespace

TransporterEnhancerManager& TransporterEnhancerManager::Get()
{
	static TransporterEnhancerManager instance;
	return instance;
}

void TransporterEnhancerManager::Reset()
{
	nodes_.clear();
	zones_.clear();
	supplyCratesBeamed_ = 0;
	reinforcementRequests_ = 0;
	evacuationsCompleted_ = 0;
}

int TransporterEnhancerManager::PlaceEnhancer( const float origin[3] )
{
	if ( nodes_.size() >= 3u )
	{
		return -1;
	}
	PatternEnhancerNode node;
	node.id = static_cast<int>( nodes_.size() ) + 1;
	if ( origin )
	{
		node.origin[0] = origin[0];
		node.origin[1] = origin[1];
		node.origin[2] = origin[2];
	}
	node.active = true;
	nodes_.push_back( node );
	return node.id;
}

void TransporterEnhancerManager::ClearEnhancers()
{
	nodes_.clear();
}

int TransporterEnhancerManager::GetPlacedCount() const
{
	return static_cast<int>( nodes_.size() );
}

const std::vector<PatternEnhancerNode>& TransporterEnhancerManager::GetNodes() const
{
	return nodes_;
}

bool TransporterEnhancerManager::GetCenterPoint( float out[3] ) const
{
	if ( !out || nodes_.empty() )
	{
		return false;
	}
	out[0] = out[1] = out[2] = 0.0f;
	for ( const PatternEnhancerNode& n : nodes_ )
	{
		out[0] += n.origin[0];
		out[1] += n.origin[1];
		out[2] += n.origin[2];
	}
	const float inv = 1.0f / static_cast<float>( nodes_.size() );
	out[0] *= inv;
	out[1] *= inv;
	out[2] *= inv;
	return true;
}

void TransporterEnhancerManager::RegisterInterferenceZone( int id, const float mins[3], const float maxs[3], bool active )
{
	for ( InterferenceZoneInfo& z : zones_ )
	{
		if ( z.id == id )
		{
			if ( mins && maxs )
			{
				for ( int k = 0; k < 3; ++k )
				{
					z.mins[k] = std::min( mins[k], maxs[k] );
					z.maxs[k] = std::max( mins[k], maxs[k] );
				}
			}
			z.active = active;
			return;
		}
	}
	InterferenceZoneInfo z;
	z.id = id;
	if ( mins && maxs )
	{
		for ( int k = 0; k < 3; ++k )
		{
			z.mins[k] = std::min( mins[k], maxs[k] );
			z.maxs[k] = std::max( mins[k], maxs[k] );
		}
	}
	z.active = active;
	zones_.push_back( z );
}

void TransporterEnhancerManager::SetInterferenceZoneActive( int id, bool active )
{
	for ( InterferenceZoneInfo& z : zones_ )
	{
		if ( z.id == id )
		{
			z.active = active;
			return;
		}
	}
}

bool TransporterEnhancerManager::IsPointInInterference( const float origin[3] ) const
{
	if ( !origin )
	{
		return false;
	}
	for ( const InterferenceZoneInfo& z : zones_ )
	{
		if ( z.active && PointInZone( origin, z ) )
		{
			return true;
		}
	}
	return false;
}

bool TransporterEnhancerManager::CanBeamAt( const float origin[3] ) const
{
	if ( !IsPointInInterference( origin ) )
	{
		return true;
	}
	return IsTriangleValid();
}

bool TransporterEnhancerManager::IsTriangleValid( float minDist, float maxDist ) const
{
	if ( nodes_.size() < 3u )
	{
		return false;
	}
	for ( size_t i = 0; i < 3u; ++i )
	{
		for ( int k = 0; k < 3; ++k )
		{
			if ( !std::isfinite( nodes_[i].origin[k] ) )
			{
				return false;
			}
		}
	}
	for ( size_t i = 0; i < 3u; ++i )
	{
		for ( size_t j = i + 1u; j < 3u; ++j )
		{
			const float dx = nodes_[i].origin[0] - nodes_[j].origin[0];
			const float dy = nodes_[i].origin[1] - nodes_[j].origin[1];
			const float dz = nodes_[i].origin[2] - nodes_[j].origin[2];
			const float d = std::sqrt( dx * dx + dy * dy + dz * dz );
			if ( !std::isfinite( d ) || d < minDist || d > maxDist )
			{
				return false;
			}
		}
	}
	const float abx = nodes_[1].origin[0] - nodes_[0].origin[0];
	const float aby = nodes_[1].origin[1] - nodes_[0].origin[1];
	const float abz = nodes_[1].origin[2] - nodes_[0].origin[2];
	const float acx = nodes_[2].origin[0] - nodes_[0].origin[0];
	const float acy = nodes_[2].origin[1] - nodes_[0].origin[1];
	const float acz = nodes_[2].origin[2] - nodes_[0].origin[2];
	const float cx = aby * acz - abz * acy;
	const float cy = abz * acx - abx * acz;
	const float cz = abx * acy - aby * acx;
	const float area2 = std::sqrt( cx * cx + cy * cy + cz * cz );
	if ( !std::isfinite( area2 ) || area2 < minDist * minDist * 0.1f )
	{
		return false;
	}
	return true;
}

bool TransporterEnhancerManager::ExecuteBeamAction( EnhancerBeamAction action )
{
	if ( !IsTriangleValid() )
	{
		return false;
	}
	switch ( action )
	{
	case EnhancerBeamAction::SupplyCrate:
		++supplyCratesBeamed_;
		break;
	case EnhancerBeamAction::Reinforcement:
		++reinforcementRequests_;
		break;
	case EnhancerBeamAction::EvacuateWounded:
		++evacuationsCompleted_;
		break;
	}

#ifdef HAZARD_SIM_MODULE
	float center[3]{};
	GetCenterPoint( center );
	const Vector beamOrigin( center[0], center[1], center[2] + 16.0f );

	if ( action == EnhancerBeamAction::SupplyCrate )
	{
		AmmoEntity* crate = new AmmoEntity;
		crate->setName( "Plasma" );
		crate->setAmount( 60.0f );
		crate->setSize( Vector( -16.0f, -16.0f, 0.0f ), Vector( 16.0f, 16.0f, 32.0f ) );
		crate->setOrigin( beamOrigin );
		crate->setCustomShader( "energy: transporter" );
		if ( g_entities && g_entities[0].inuse && g_entities[0].entity && g_entities[0].entity->isSubclassOf( Player ) )
		{
			Player* pl = static_cast<Player*>( g_entities[0].entity );
			pl->GiveAmmo( "Fed", 30, false );
			pl->GiveAmmo( "Plasma", 30, false );
			pl->GiveAmmo( "Idryll", 30, false );
		}
	}
	else if ( action == EnhancerBeamAction::Reinforcement )
	{
		SquadMemberTelemetry team[3];
		SquadCommandManager::Get().GetTelemetry( team );
		for ( int i = 0; i < 3; ++i )
		{
			if ( team[i].healthPct <= 0 )
			{
				team[i].healthPct = 100;
				team[i].shieldPct = 100;
				team[i].status = 0;
				SquadCommandManager::Get().SetMemberTelemetry( i, team[i] );
				break;
			}
		}
	}
	else if ( action == EnhancerBeamAction::EvacuateWounded )
	{
		for ( gentity_t* ed = active_edicts.next; ed != &active_edicts; ed = ed->next )
		{
			if ( !ed->inuse || !ed->entity || !ed->entity->isSubclassOf( Actor ) )
			{
				continue;
			}
			Actor* act = static_cast<Actor*>( ed->entity );
			if ( act->actortype == IS_FRIEND && ( act->health <= act->max_health * 0.5f || act->deadflag ) )
			{
				if ( act->DistanceTo( beamOrigin ) <= 640.0f )
				{
					act->setHealth( act->max_health );
					act->setCustomShader( "energy: transporter" );
					act->PostEvent( EV_Remove, 0.75f );
					break;
				}
			}
		}
	}
#endif
	return true;
}

int TransporterEnhancerManager::GetSupplyCrateCount() const
{
	return supplyCratesBeamed_;
}

int TransporterEnhancerManager::GetReinforcementRequests() const
{
	return reinforcementRequests_;
}

int TransporterEnhancerManager::GetEvacuationCount() const
{
	return evacuationsCompleted_;
}

void TransporterEnhancerManager::SerializeState( std::vector<uint8_t>& out ) const
{
	out.clear();
	WritePod( out, supplyCratesBeamed_ );
	WritePod( out, reinforcementRequests_ );
	WritePod( out, evacuationsCompleted_ );
	const uint32_t nCount = static_cast<uint32_t>( nodes_.size() );
	WritePod( out, nCount );
	for ( const PatternEnhancerNode& n : nodes_ )
	{
		WritePod( out, n );
	}
	const uint32_t zCount = static_cast<uint32_t>( zones_.size() );
	WritePod( out, zCount );
	for ( const InterferenceZoneInfo& z : zones_ )
	{
		WritePod( out, z );
	}
}

bool TransporterEnhancerManager::DeserializeState( const std::vector<uint8_t>& in )
{
	size_t off = 0;
	int crates = 0;
	int reinf = 0;
	int evac = 0;
	uint32_t nCount = 0;
	if ( !ReadPod( in, off, crates ) || !ReadPod( in, off, reinf ) || !ReadPod( in, off, evac ) ||
		 !ReadPod( in, off, nCount ) || nCount > 64u )
	{
		return false;
	}
	std::vector<PatternEnhancerNode> nodes;
	nodes.reserve( nCount );
	for ( uint32_t i = 0; i < nCount; ++i )
	{
		PatternEnhancerNode n;
		if ( !ReadPod( in, off, n ) )
		{
			return false;
		}
		nodes.push_back( n );
	}
	uint32_t zCount = 0;
	if ( !ReadPod( in, off, zCount ) || zCount > 4096u )
	{
		return false;
	}
	std::vector<InterferenceZoneInfo> zones;
	zones.reserve( zCount );
	for ( uint32_t i = 0; i < zCount; ++i )
	{
		InterferenceZoneInfo z;
		if ( !ReadPod( in, off, z ) )
		{
			return false;
		}
		zones.push_back( z );
	}
	supplyCratesBeamed_ = crates;
	reinforcementRequests_ = reinf;
	evacuationsCompleted_ = evac;
	nodes_ = std::move( nodes );
	zones_ = std::move( zones );
	return true;
}

void TransporterEnhancerManager::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	arc.ArchiveInteger( &supplyCratesBeamed_ );
	arc.ArchiveInteger( &reinforcementRequests_ );
	arc.ArchiveInteger( &evacuationsCompleted_ );
	int nCount = static_cast<int>( nodes_.size() );
	arc.ArchiveInteger( &nCount );
	if ( arc.Loading() )
	{
		nCount = std::clamp( nCount, 0, 16 );
		nodes_.resize( static_cast<size_t>( nCount ) );
	}
	for ( int i = 0; i < nCount; ++i )
	{
		PatternEnhancerNode& n = nodes_[static_cast<size_t>( i )];
		arc.ArchiveInteger( &n.id );
		arc.ArchiveInteger( &n.entNum );
		arc.ArchiveFloat( &n.origin[0] );
		arc.ArchiveFloat( &n.origin[1] );
		arc.ArchiveFloat( &n.origin[2] );
		arc.ArchiveBool( &n.active );
	}
	int zCount = static_cast<int>( zones_.size() );
	arc.ArchiveInteger( &zCount );
	if ( arc.Loading() )
	{
		zCount = std::clamp( zCount, 0, 4096 );
		zones_.resize( static_cast<size_t>( zCount ) );
	}
	for ( int i = 0; i < zCount; ++i )
	{
		InterferenceZoneInfo& z = zones_[static_cast<size_t>( i )];
		arc.ArchiveInteger( &z.id );
		for ( int k = 0; k < 3; ++k )
		{
			arc.ArchiveFloat( &z.mins[k] );
			arc.ArchiveFloat( &z.maxs[k] );
		}
		arc.ArchiveBool( &z.active );
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim

#ifdef HAZARD_SIM_MODULE

static Event EV_Trans_Enable
(
	"enable",
	EV_DEFAULT,
	NULL,
	NULL,
	"Enables transporter interference zone."
);
static Event EV_Trans_Disable
(
	"disable",
	EV_DEFAULT,
	NULL,
	NULL,
	"Disables transporter interference zone."
);
static Event EV_Trans_BeamAction
(
	"beamAction",
	EV_DEFAULT,
	"s",
	"action",
	"Executes pattern enhancer beam action (supply, reinforcement, evacuate)."
);
static Event EV_Trans_InterferencePostSpawn
(
	"interference_postspawn",
	EV_CODEONLY,
	NULL,
	NULL,
	"Registers interference zone bounds after spawnargs are applied."
);

class InterferenceZone : public Trigger
{
public:
	CLASS_PROTOTYPE( InterferenceZone );

	InterferenceZone();
	void PostSpawn( Event* ev );
	void OnEnable( Event* ev );
	void OnDisable( Event* ev );
	virtual void Archive( Archiver& arc );

private:
	bool active_ = true;
};

CLASS_DECLARATION( Trigger, InterferenceZone, "func_interference_zone" )
{
	{ &EV_Trans_InterferencePostSpawn, &InterferenceZone::PostSpawn },
	{ &EV_Trans_Enable,                &InterferenceZone::OnEnable },
	{ &EV_Trans_Disable,               &InterferenceZone::OnDisable },
	{ NULL, NULL }
};

InterferenceZone::InterferenceZone()
{
	if ( LoadingSavegame )
	{
		return;
	}
	setSolidType( SOLID_TRIGGER );
	PostEvent( EV_Trans_InterferencePostSpawn, EV_POSTSPAWN );
}

void InterferenceZone::PostSpawn( Event* )
{
	const float mn[3] = { absmin.x, absmin.y, absmin.z };
	const float mx[3] = { absmax.x, absmax.y, absmax.z };
	hz_sim::TransporterEnhancerManager::Get().RegisterInterferenceZone( entnum, mn, mx, active_ );
}

void InterferenceZone::OnEnable( Event* )
{
	active_ = true;
	hz_sim::TransporterEnhancerManager::Get().SetInterferenceZoneActive( entnum, true );
}

void InterferenceZone::OnDisable( Event* )
{
	active_ = false;
	hz_sim::TransporterEnhancerManager::Get().SetInterferenceZoneActive( entnum, false );
}

void InterferenceZone::Archive( Archiver& arc )
{
	Trigger::Archive( arc );
	arc.ArchiveBool( &active_ );
	if ( arc.Loading() )
	{
		const float mn[3] = { absmin.x, absmin.y, absmin.z };
		const float mx[3] = { absmax.x, absmax.y, absmax.z };
		hz_sim::TransporterEnhancerManager::Get().RegisterInterferenceZone( entnum, mn, mx, active_ );
	}
}

class PatternEnhancer : public ScriptSlave
{
public:
	CLASS_PROTOTYPE( PatternEnhancer );

	PatternEnhancer();
	void OnUse( Event* ev );
	void BeamActionEvent( Event* ev );
	virtual void Archive( Archiver& arc );

private:
	bool deployed_ = false;
};

CLASS_DECLARATION( ScriptSlave, PatternEnhancer, "func_pattern_enhancer" )
{
	{ &EV_Use,              &PatternEnhancer::OnUse },
	{ &EV_Trans_BeamAction, &PatternEnhancer::BeamActionEvent },
	{ NULL, NULL }
};

PatternEnhancer::PatternEnhancer()
{
	if ( LoadingSavegame )
	{
		return;
	}
	setContents( CONTENTS_SOLID | CONTENTS_USABLE );
}

void PatternEnhancer::OnUse( Event* )
{
	auto& tr = hz_sim::TransporterEnhancerManager::Get();
	if ( !deployed_ )
	{
		const float pos[3] = { origin.x, origin.y, origin.z };
		if ( tr.PlaceEnhancer( pos ) > 0 )
		{
			deployed_ = true;
			setCustomShader( "energy: transporter" );
		}
		return;
	}
	if ( tr.IsTriangleValid() )
	{
		tr.ExecuteBeamAction( hz_sim::EnhancerBeamAction::SupplyCrate );
	}
}

void PatternEnhancer::BeamActionEvent( Event* ev )
{
	if ( ev->NumArgs() < 1 )
	{
		return;
	}
	const str act = ev->GetString( 1 );
	hz_sim::EnhancerBeamAction kind = hz_sim::EnhancerBeamAction::SupplyCrate;
	if ( !stricmp( act.c_str(), "reinforcement" ) )
	{
		kind = hz_sim::EnhancerBeamAction::Reinforcement;
	}
	else if ( !stricmp( act.c_str(), "evacuate" ) )
	{
		kind = hz_sim::EnhancerBeamAction::EvacuateWounded;
	}
	hz_sim::TransporterEnhancerManager::Get().ExecuteBeamAction( kind );
}

void PatternEnhancer::Archive( Archiver& arc )
{
	ScriptSlave::Archive( arc );
	arc.ArchiveBool( &deployed_ );
}

#endif // HAZARD_SIM_MODULE
