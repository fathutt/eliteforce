/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#endif

#include "holodeck_sim.h"

#include <algorithm>

#ifdef HAZARD_SIM_MODULE
#include "actor.h"
#include "archive.h"
#include "borg_adapt.h"
#include "level.h"
#include "player.h"
#include "trigger.h"
#include "zerog_system.h"
#endif

namespace hz_sim
{

HolodeckSimManager& HolodeckSimManager::Get()
{
	static HolodeckSimManager instance;
	return instance;
}

void HolodeckSimManager::SyncZeroGZone()
{
#ifdef HAZARD_SIM_MODULE
	if ( mode_ == HolodeckMode::ZeroGRange )
	{
		float center[3] = { zoneOrigin_[0], zoneOrigin_[1], zoneOrigin_[2] };
		if ( !hasZoneOrigin_ )
		{
			if ( Player* pl = GetPlayer( 0 ) )
			{
				center[0] = pl->origin.x;
				center[1] = pl->origin.y;
				center[2] = pl->origin.z;
			}
		}
		const float mins[3] = {
			center[0] - kHolodeckZeroGHalfExtent,
			center[1] - kHolodeckZeroGHalfExtent,
			center[2] - kHolodeckZeroGHalfExtent
		};
		const float maxs[3] = {
			center[0] + kHolodeckZeroGHalfExtent,
			center[1] + kHolodeckZeroGHalfExtent,
			center[2] + kHolodeckZeroGHalfExtent
		};
		ZeroGSystem::Get().RegisterZone( kHolodeckZeroGZoneId, mins, maxs, false, false, true );
	}
	else
	{
		ZeroGSystem::Get().SetZoneActive( kHolodeckZeroGZoneId, false );
		ZeroGSystem::Get().SetZoneGravity( kHolodeckZeroGZoneId, true );
	}
#endif
}

void HolodeckSimManager::Reset()
{
	mode_ = HolodeckMode::Idle;
	malfunction_ = false;
	wave_ = 0;
	zoneOrigin_[0] = zoneOrigin_[1] = zoneOrigin_[2] = 0.0f;
	hasZoneOrigin_ = false;
	hadActiveEnemiesInWave_ = false;
	waveClearDelaySec_ = 0.0f;
	SyncZeroGZone();
}

void HolodeckSimManager::SetZoneOrigin( const float origin[3] )
{
	if ( !origin )
	{
		return;
	}
	zoneOrigin_[0] = origin[0];
	zoneOrigin_[1] = origin[1];
	zoneOrigin_[2] = origin[2];
	hasZoneOrigin_ = true;
}

void HolodeckSimManager::SetMode( HolodeckMode mode )
{
	mode_ = mode;
	wave_ = ( mode == HolodeckMode::Idle ) ? 0 : 1;
	hadActiveEnemiesInWave_ = false;
	waveClearDelaySec_ = 0.0f;
	SyncZeroGZone();
#ifdef HAZARD_SIM_MODULE
	if ( mode == HolodeckMode::BorgLab )
	{
		BorgAdaptationManager::Get().Reset();
	}
#endif
}

HolodeckMode HolodeckSimManager::GetMode() const
{
	return mode_;
}

HolodeckMode HolodeckSimManager::CycleMode()
{
	const uint8_t next = static_cast<uint8_t>( ( static_cast<uint8_t>( mode_ ) + 1u ) % 4u );
	SetMode( static_cast<HolodeckMode>( next ) );
	return mode_;
}

void HolodeckSimManager::SetMalfunction( bool malfunction )
{
	malfunction_ = malfunction;
}

bool HolodeckSimManager::IsMalfunction() const
{
	return malfunction_;
}

void HolodeckSimManager::AdvanceWave()
{
	if ( mode_ != HolodeckMode::Idle )
	{
		++wave_;
	}
}

int HolodeckSimManager::GetWave() const
{
	return wave_;
}

void HolodeckSimManager::Tick( float dt, float levelTime )
{
	(void)levelTime;
#ifdef HAZARD_SIM_MODULE
	if ( dt <= 0.0f || ( mode_ != HolodeckMode::CombatTraining && mode_ != HolodeckMode::BorgLab ) )
	{
		return;
	}
	int activeEnemies = 0;
	const float maxDistSq = ( kHolodeckZeroGHalfExtent * 2.0f ) * ( kHolodeckZeroGHalfExtent * 2.0f );
	for ( gentity_t* ed = active_edicts.next; ed != &active_edicts; ed = ed->next )
	{
		if ( !ed->inuse || !ed->entity || !ed->entity->isSubclassOf( Actor ) )
		{
			continue;
		}
		Actor* act = static_cast<Actor*>( ed->entity );
		if ( act->actortype != IS_ENEMY || act->deadflag || act->health <= 0.0f || act->IsActorDowned() )
		{
			continue;
		}
		if ( hasZoneOrigin_ )
		{
			const float dx = act->origin.x - zoneOrigin_[0];
			const float dy = act->origin.y - zoneOrigin_[1];
			const float dz = act->origin.z - zoneOrigin_[2];
			if ( dx * dx + dy * dy + dz * dz > maxDistSq )
			{
				continue;
			}
		}
		++activeEnemies;
	}

	if ( activeEnemies > 0 )
	{
		hadActiveEnemiesInWave_ = true;
		waveClearDelaySec_ = 0.0f;
	}
	else if ( hadActiveEnemiesInWave_ )
	{
		waveClearDelaySec_ += dt;
		if ( waveClearDelaySec_ >= 1.5f )
		{
			AdvanceWave();
			hadActiveEnemiesInWave_ = false;
			waveClearDelaySec_ = 0.0f;
			if ( mode_ == HolodeckMode::BorgLab )
			{
				BorgAdaptationManager::Get().Reset();
			}
			if ( Player* pl = GetPlayer( 0 ) )
			{
				pl->Sound( "snd_use", CHAN_ITEM );
			}
		}
	}
#else
	(void)dt;
#endif
}

bool HolodeckSimManager::IsZeroGLinkActive() const
{
	return mode_ == HolodeckMode::ZeroGRange;
}

bool HolodeckSimManager::IsBorgLabLinkActive() const
{
	return mode_ == HolodeckMode::BorgLab;
}

bool HolodeckSimManager::IsEnemyHolographicNonLethal() const
{
	return mode_ == HolodeckMode::CombatTraining && !malfunction_;
}

void HolodeckSimManager::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	int modeInt = static_cast<int>( mode_ );
	arc.ArchiveInteger( &modeInt );
	arc.ArchiveBool( &malfunction_ );
	arc.ArchiveInteger( &wave_ );
	if ( arc.Saving() || level.loadingSavegameVersion >= 12 )
	{
		arc.ArchiveBool( &hasZoneOrigin_ );
		for ( int c = 0; c < 3; ++c )
		{
			arc.ArchiveFloat( &zoneOrigin_[c] );
		}
	}
	else
	{
		hasZoneOrigin_ = false;
		zoneOrigin_[0] = zoneOrigin_[1] = zoneOrigin_[2] = 0.0f;
	}
	if ( arc.Loading() )
	{
		mode_ = static_cast<HolodeckMode>( std::clamp( modeInt, 0, 3 ) );
		SyncZeroGZone();
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim

#ifdef HAZARD_SIM_MODULE
namespace
{
Event EV_Holodeck_SetMode
(
	"holomode",
	EV_DEFAULT,
	"i",
	"mode",
	"Sets holodeck simulation mode (0=Idle, 1=CombatTraining, 2=ZeroGRange, 3=BorgLab)."
);
Event EV_Holodeck_SetMalfunction
(
	"holomalfunction",
	EV_DEFAULT,
	"b",
	"malfunction",
	"Toggles holodeck safety malfunction state."
);
} // namespace

CLASS_DECLARATION( Entity, HolodeckTerminal, "func_holodeck_terminal" )
{
	{ &EV_Use,                    &HolodeckTerminal::UseTerminal },
	{ &EV_Activate,               &HolodeckTerminal::UseTerminal },
	{ &EV_Holodeck_SetMode,       &HolodeckTerminal::SetModeEvent },
	{ &EV_Holodeck_SetMalfunction,&HolodeckTerminal::SetMalfunctionEvent },
	{ NULL, NULL }
};

HolodeckTerminal::HolodeckTerminal()
{
	if ( LoadingSavegame )
	{
		return;
	}
	setSolidType( SOLID_BBOX );
	setContents( CONTENTS_USABLE );
	setSize( Vector( -16.0f, -16.0f, 0.0f ), Vector( 16.0f, 16.0f, 48.0f ) );
}

void HolodeckTerminal::UseTerminal( Event* )
{
	const float org[3] = { origin.x, origin.y, origin.z };
	hz_sim::HolodeckSimManager::Get().SetZoneOrigin( org );
	if ( cycleOnUse_ )
	{
		hz_sim::HolodeckSimManager::Get().CycleMode();
	}
	else
	{
		hz_sim::HolodeckSimManager::Get().SetMode( targetMode_ );
	}
	Sound( "snd_use", CHAN_ITEM );
}

void HolodeckTerminal::SetModeEvent( Event* ev )
{
	if ( ev->NumArgs() > 0 )
	{
		const float org[3] = { origin.x, origin.y, origin.z };
		hz_sim::HolodeckSimManager::Get().SetZoneOrigin( org );
		const int m = std::clamp( ev->GetInteger( 1 ), 0, 3 );
		targetMode_ = static_cast<hz_sim::HolodeckMode>( m );
		cycleOnUse_ = false;
		hz_sim::HolodeckSimManager::Get().SetMode( targetMode_ );
	}
}

void HolodeckTerminal::SetMalfunctionEvent( Event* ev )
{
	if ( ev->NumArgs() > 0 )
	{
		hz_sim::HolodeckSimManager::Get().SetMalfunction( ev->GetBoolean( 1 ) != 0 );
	}
}

void HolodeckTerminal::Archive( Archiver& arc )
{
	Entity::Archive( arc );
	int modeInt = static_cast<int>( targetMode_ );
	arc.ArchiveInteger( &modeInt );
	arc.ArchiveBool( &cycleOnUse_ );
	if ( arc.Loading() )
	{
		targetMode_ = static_cast<hz_sim::HolodeckMode>( std::clamp( modeInt, 0, 3 ) );
	}
}
#endif
