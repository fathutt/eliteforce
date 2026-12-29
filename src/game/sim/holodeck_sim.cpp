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
#include "archive.h"
#include "borg_adapt.h"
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

void HolodeckSimManager::Reset()
{
#ifdef HAZARD_SIM_MODULE
	if ( mode_ == HolodeckMode::ZeroGRange )
	{
		ZeroGSystem::Get().SetZoneGravity( 0, true );
	}
#endif
	mode_ = HolodeckMode::Idle;
	malfunction_ = false;
	wave_ = 0;
}

void HolodeckSimManager::SetMode( HolodeckMode mode )
{
#ifdef HAZARD_SIM_MODULE
	if ( mode_ == HolodeckMode::ZeroGRange && mode != HolodeckMode::ZeroGRange )
	{
		ZeroGSystem::Get().SetZoneGravity( 0, true );
	}
	if ( mode == HolodeckMode::ZeroGRange )
	{
		ZeroGSystem::Get().SetZoneGravity( 0, false );
	}
	else if ( mode == HolodeckMode::BorgLab )
	{
		BorgAdaptationManager::Get().Reset();
	}
#endif
	mode_ = mode;
	wave_ = ( mode == HolodeckMode::Idle ) ? 0 : 1;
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
	if ( arc.Loading() )
	{
		mode_ = static_cast<HolodeckMode>( std::clamp( modeInt, 0, 3 ) );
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
