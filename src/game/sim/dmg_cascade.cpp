/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dmg_cascade.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "archive.h"
#include "trigger.h"
#endif

namespace hz_sim
{
namespace
{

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

DmgCascadeManager& DmgCascadeManager::Get()
{
	static DmgCascadeManager instance;
	return instance;
}

void DmgCascadeManager::Reset()
{
	events_.clear();
	ready_.clear();
}

void DmgCascadeManager::TriggerImpactCascade( const float origin[3], const float dir[3], int count, int startTimeMs )
{
	if ( !origin || count <= 0 )
	{
		return;
	}
	const int clampedCount = std::min( count, 16 );
	float dx = dir ? dir[0] : 1.0f;
	float dy = dir ? dir[1] : 0.0f;
	float dz = dir ? dir[2] : 0.0f;
	const float len = std::sqrt( dx * dx + dy * dy + dz * dz );
	if ( len > 1e-4f )
	{
		dx /= len;
		dy /= len;
		dz /= len;
	}
	else
	{
		dx = 1.0f;
		dy = 0.0f;
		dz = 0.0f;
	}
	for ( int i = 0; i < clampedCount; ++i )
	{
		DmgPanelEvent ev;
		ev.origin[0] = origin[0] + dx * ( 128.0f * static_cast<float>( i ) );
		ev.origin[1] = origin[1] + dy * ( 128.0f * static_cast<float>( i ) );
		ev.origin[2] = origin[2] + dz * ( 128.0f * static_cast<float>( i ) );
		ev.radius = 96.0f;
		ev.triggerTimeMs = startTimeMs + i * 250;
		ev.triggered = false;
		events_.push_back( ev );
	}
}

void DmgCascadeManager::TriggerExplosion( const float origin[3], float radius, int triggerTimeMs )
{
	if ( !origin )
	{
		return;
	}
	const float useRadius = ( radius > 1.0f ) ? radius : 96.0f;
	DmgPanelEvent primary;
	primary.origin[0] = origin[0];
	primary.origin[1] = origin[1];
	primary.origin[2] = origin[2];
	primary.radius = useRadius;
	primary.triggerTimeMs = triggerTimeMs;
	primary.triggered = true;
	events_.push_back( primary );
	ready_.push_back( primary );

	// Follow-up console spark blast along the corridor so crises feel systemic.
	DmgPanelEvent secondary;
	secondary.origin[0] = origin[0] + 72.0f;
	secondary.origin[1] = origin[1] - 48.0f;
	secondary.origin[2] = origin[2] + 16.0f;
	secondary.radius = useRadius * 0.85f;
	secondary.triggerTimeMs = triggerTimeMs + 280;
	secondary.triggered = false;
	events_.push_back( secondary );
}

void DmgCascadeManager::Tick( int currentTimeMs )
{
	for ( DmgPanelEvent& ev : events_ )
	{
		if ( !ev.triggered && currentTimeMs >= ev.triggerTimeMs )
		{
			ev.triggered = true;
			ready_.push_back( ev );
		}
	}
}

void DmgCascadeManager::PopPendingExtinguishEvents( std::vector<DmgPanelEvent>& out )
{
	out.swap( ready_ );
	ready_.clear();
}

int DmgCascadeManager::GetPendingCount() const
{
	int pending = 0;
	for ( const DmgPanelEvent& ev : events_ )
	{
		if ( !ev.triggered )
		{
			++pending;
		}
	}
	return pending;
}

int DmgCascadeManager::GetTriggeredCount() const
{
	int triggered = 0;
	for ( const DmgPanelEvent& ev : events_ )
	{
		if ( ev.triggered )
		{
			++triggered;
		}
	}
	return triggered;
}

void DmgCascadeManager::SerializeState( std::vector<uint8_t>& out ) const
{
	out.clear();
	const uint32_t eCount = static_cast<uint32_t>( events_.size() );
	WritePod( out, eCount );
	for ( const DmgPanelEvent& ev : events_ )
	{
		WritePod( out, ev );
	}
	const uint32_t rCount = static_cast<uint32_t>( ready_.size() );
	WritePod( out, rCount );
	for ( const DmgPanelEvent& ev : ready_ )
	{
		WritePod( out, ev );
	}
}

bool DmgCascadeManager::DeserializeState( const std::vector<uint8_t>& in )
{
	size_t off = 0;
	uint32_t eCount = 0;
	if ( !ReadPod( in, off, eCount ) || eCount > 4096u )
	{
		return false;
	}
	std::vector<DmgPanelEvent> evs;
	evs.reserve( eCount );
	for ( uint32_t i = 0; i < eCount; ++i )
	{
		DmgPanelEvent ev;
		if ( !ReadPod( in, off, ev ) )
		{
			return false;
		}
		evs.push_back( ev );
	}
	uint32_t rCount = 0;
	if ( !ReadPod( in, off, rCount ) || rCount > 4096u )
	{
		return false;
	}
	std::vector<DmgPanelEvent> rdy;
	rdy.reserve( rCount );
	for ( uint32_t i = 0; i < rCount; ++i )
	{
		DmgPanelEvent ev;
		if ( !ReadPod( in, off, ev ) )
		{
			return false;
		}
		rdy.push_back( ev );
	}
	events_ = std::move( evs );
	ready_ = std::move( rdy );
	return true;
}

void DmgCascadeManager::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	int eCount = static_cast<int>( events_.size() );
	arc.ArchiveInteger( &eCount );
	if ( arc.Loading() )
	{
		eCount = std::clamp( eCount, 0, 4096 );
		events_.resize( static_cast<size_t>( eCount ) );
	}
	for ( int i = 0; i < eCount; ++i )
	{
		DmgPanelEvent& ev = events_[static_cast<size_t>( i )];
		arc.ArchiveFloat( &ev.origin[0] );
		arc.ArchiveFloat( &ev.origin[1] );
		arc.ArchiveFloat( &ev.origin[2] );
		arc.ArchiveFloat( &ev.radius );
		arc.ArchiveInteger( &ev.triggerTimeMs );
		arc.ArchiveBool( &ev.triggered );
	}

	int rCount = static_cast<int>( ready_.size() );
	arc.ArchiveInteger( &rCount );
	if ( arc.Loading() )
	{
		rCount = std::clamp( rCount, 0, 4096 );
		ready_.resize( static_cast<size_t>( rCount ) );
	}
	for ( int i = 0; i < rCount; ++i )
	{
		DmgPanelEvent& ev = ready_[static_cast<size_t>( i )];
		arc.ArchiveFloat( &ev.origin[0] );
		arc.ArchiveFloat( &ev.origin[1] );
		arc.ArchiveFloat( &ev.origin[2] );
		arc.ArchiveFloat( &ev.radius );
		arc.ArchiveInteger( &ev.triggerTimeMs );
		arc.ArchiveBool( &ev.triggered );
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim

#ifdef HAZARD_SIM_MODULE

static Event EV_DmgCascade_Trigger
(
	"impactCascade",
	EV_DEFAULT,
	"VFI",
	"dir count startDelayMs",
	"Queues staggered panel damage cascade events along dir."
);

class ImpactCascadeTrigger : public Trigger
{
public:
	CLASS_PROTOTYPE( ImpactCascadeTrigger );

	ImpactCascadeTrigger();
	void OnActivate( Event* ev );
	void OnImpactCascade( Event* ev );
	virtual void Archive( Archiver& arc );

private:
	Vector dir_{ 1.0f, 0.0f, 0.0f };
	int count_ = 4;
};

CLASS_DECLARATION( Trigger, ImpactCascadeTrigger, "func_impact_cascade" )
{
	{ &EV_Activate,           &ImpactCascadeTrigger::OnActivate },
	{ &EV_DmgCascade_Trigger, &ImpactCascadeTrigger::OnImpactCascade },
	{ NULL, NULL }
};

ImpactCascadeTrigger::ImpactCascadeTrigger()
{
	if ( LoadingSavegame )
	{
		return;
	}
	setSolidType( SOLID_NOT );
}

void ImpactCascadeTrigger::OnActivate( Event* )
{
	const float org[3] = { origin.x, origin.y, origin.z };
	const float d[3] = { dir_.x, dir_.y, dir_.z };
	hz_sim::DmgCascadeManager::Get().TriggerImpactCascade( org, d, count_, level.inttime );
}

void ImpactCascadeTrigger::OnImpactCascade( Event* ev )
{
	Vector d = dir_;
	int c = count_;
	int delayMs = 0;
	if ( ev->NumArgs() >= 1 )
	{
		d = ev->GetVector( 1 );
	}
	if ( ev->NumArgs() >= 2 )
	{
		c = static_cast<int>( ev->GetFloat( 2 ) );
	}
	if ( ev->NumArgs() >= 3 )
	{
		delayMs = ev->GetInteger( 3 );
	}
	const float org[3] = { origin.x, origin.y, origin.z };
	const float dv[3] = { d.x, d.y, d.z };
	hz_sim::DmgCascadeManager::Get().TriggerImpactCascade( org, dv, c, level.inttime + delayMs );
}

void ImpactCascadeTrigger::Archive( Archiver& arc )
{
	Trigger::Archive( arc );
	arc.ArchiveVector( &dir_ );
	arc.ArchiveInteger( &count_ );
}

#endif // HAZARD_SIM_MODULE
