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

#include "cloak_system.h"

#include <algorithm>
#include <cmath>

#ifdef HAZARD_SIM_MODULE
#include "archive.h"
#endif

namespace hz_sim
{

namespace
{
constexpr int kRfForceAlphaBit = ( 1 << 29 );
constexpr float kAcousticPulseIntervalSec = 0.45f;
} // namespace

CloakSystemManager& CloakSystemManager::Get()
{
	static CloakSystemManager instance;
	return instance;
}

void CloakSystemManager::Reset()
{
	actors_.clear();
}

CloakActorState& CloakSystemManager::FindOrCreate( int entNum )
{
	for ( CloakActorState& a : actors_ )
	{
		if ( a.entNum == entNum )
		{
			return a;
		}
	}
	CloakActorState st;
	st.entNum = entNum;
	actors_.push_back( st );
	return actors_.back();
}

const CloakActorState* CloakSystemManager::FindConst( int entNum ) const
{
	for ( const CloakActorState& a : actors_ )
	{
		if ( a.entNum == entNum )
		{
			return &a;
		}
	}
	return nullptr;
}

void CloakSystemManager::SetCloaked( int entNum, bool cloaked )
{
	if ( entNum < 0 )
	{
		return;
	}
	CloakActorState& a = FindOrCreate( entNum );
	if ( a.cloakDestroyed )
	{
		a.baseCloakCapable = false;
		a.state = CloakState::Revealed;
		a.revealTimer = 0.0f;
		a.acousticTimer = 0.0f;
		return;
	}
	a.baseCloakCapable = cloaked || a.baseCloakCapable;
	a.state = cloaked ? CloakState::Cloaked : CloakState::Revealed;
	a.revealTimer = 0.0f;
	if ( !cloaked )
	{
		a.acousticTimer = 0.0f;
	}
}

void CloakSystemManager::TriggerFlicker( int entNum, float durationSec )
{
	if ( entNum < 0 || durationSec <= 0.0f )
	{
		return;
	}
	CloakActorState& a = FindOrCreate( entNum );
	if ( a.cloakDestroyed )
	{
		return;
	}
	if ( a.state == CloakState::Revealed && a.revealTimer > 0.0f )
	{
		return;
	}
	if ( a.state == CloakState::Cloaked || a.state == CloakState::Flickering || a.baseCloakCapable )
	{
		a.state = CloakState::Flickering;
		a.revealTimer = std::max( a.revealTimer, durationSec );
	}
}

void CloakSystemManager::TriggerWideBeamDecloak( int entNum, float durationSec )
{
	if ( entNum < 0 )
	{
		return;
	}
	CloakActorState& a = FindOrCreate( entNum );
	a.state = CloakState::Revealed;
	a.revealTimer = a.cloakDestroyed ? 0.0f : std::max( a.revealTimer, std::max( 0.0f, durationSec ) );
}

void CloakSystemManager::DisableCloakPermanently( int entityNum )
{
	if ( entityNum < 0 )
	{
		return;
	}
	CloakActorState& a = FindOrCreate( entityNum );
	a.cloakDestroyed = true;
	a.baseCloakCapable = false;
	a.state = CloakState::Revealed;
	a.revealTimer = 0.0f;
	a.acousticTimer = 0.0f;
}

bool CloakSystemManager::IsCloakDestroyed( int entityNum ) const
{
	const CloakActorState* a = FindConst( entityNum );
	return a ? a->cloakDestroyed : false;
}

void CloakSystemManager::SetTachyonTagged( int entNum, bool tagged )
{
	if ( entNum < 0 )
	{
		return;
	}
	CloakActorState& a = FindOrCreate( entNum );
	a.tachyonTagged = tagged;
	a.tachyonTimer = 0.0f;
}

void CloakSystemManager::TriggerTachyonTag( int entNum, float durationSec )
{
	if ( entNum < 0 )
	{
		return;
	}
	CloakActorState& a = FindOrCreate( entNum );
	a.tachyonTagged = true;
	a.tachyonTimer = std::max( a.tachyonTimer, std::max( 0.1f, durationSec ) );
}

CloakState CloakSystemManager::GetState( int entNum ) const
{
	const CloakActorState* a = FindConst( entNum );
	return a ? a->state : CloakState::Revealed;
}

bool CloakSystemManager::IsTachyonTagged( int entNum ) const
{
	const CloakActorState* a = FindConst( entNum );
	return a ? a->tachyonTagged : false;
}

bool CloakSystemManager::IsCloakCapable( int entNum ) const
{
	const CloakActorState* a = FindConst( entNum );
	return a ? a->baseCloakCapable : false;
}

int CloakSystemManager::GetTachyonTaggedCount() const
{
	int count = 0;
	for ( const CloakActorState& a : actors_ )
	{
		if ( a.tachyonTagged )
		{
			++count;
		}
	}
	return count;
}

bool CloakSystemManager::StepAcousticTrail( int entNum, float dt, bool isMoving )
{
	if ( entNum < 0 || dt <= 0.0f )
	{
		return false;
	}
	const CloakActorState* c = FindConst( entNum );
	if ( !c || c->state == CloakState::Revealed )
	{
		return false;
	}
	CloakActorState& a = FindOrCreate( entNum );
	if ( !isMoving )
	{
		a.acousticTimer = std::min( a.acousticTimer, kAcousticPulseIntervalSec * 0.5f );
		return false;
	}
	a.acousticTimer += dt;
	if ( a.acousticTimer >= kAcousticPulseIntervalSec )
	{
		a.acousticTimer = std::fmod( a.acousticTimer, kAcousticPulseIntervalSec );
		return true;
	}
	return false;
}

void CloakSystemManager::SyncEntityFlags( int entNum, int& eFlags, int& renderfx, float& alpha ) const
{
	eFlags &= ~( kEfCloakActive | kEfCloakFlicker | kEfTachyonTagged );
	const CloakActorState* a = FindConst( entNum );
	if ( !a )
	{
		return;
	}
	if ( a->tachyonTagged )
	{
		eFlags |= kEfTachyonTagged;
	}
	if ( a->state == CloakState::Cloaked )
	{
		eFlags |= kEfCloakActive;
		renderfx |= kRfForceAlphaBit;
		alpha = a->tachyonTagged ? 0.35f : 0.12f;
	}
	else if ( a->state == CloakState::Flickering )
	{
		eFlags |= ( kEfCloakActive | kEfCloakFlicker );
		renderfx |= kRfForceAlphaBit;
		alpha = 0.45f;
	}
	else if ( a->baseCloakCapable || a->cloakDestroyed )
	{
		renderfx &= ~kRfForceAlphaBit;
		alpha = 1.0f;
	}
}

void CloakSystemManager::RemoveActor( int entNum )
{
	for ( size_t i = 0; i < actors_.size(); ++i )
	{
		if ( actors_[i].entNum == entNum )
		{
			actors_.erase( actors_.begin() + static_cast<ptrdiff_t>( i ) );
			return;
		}
	}
}

void CloakSystemManager::Tick( float dt )
{
	if ( dt <= 0.0f )
	{
		return;
	}
	for ( CloakActorState& a : actors_ )
	{
		if ( a.cloakDestroyed )
		{
			a.state = CloakState::Revealed;
			a.revealTimer = 0.0f;
			a.baseCloakCapable = false;
		}
		else if ( a.revealTimer > 0.0f )
		{
			a.revealTimer = std::max( 0.0f, a.revealTimer - dt );
			if ( a.revealTimer == 0.0f && a.baseCloakCapable )
			{
				a.state = CloakState::Cloaked;
			}
		}
		if ( a.tachyonTagged && a.tachyonTimer > 0.0f )
		{
			a.tachyonTimer = std::max( 0.0f, a.tachyonTimer - dt );
			if ( a.tachyonTimer == 0.0f )
			{
				a.tachyonTagged = false;
			}
		}
	}
}

void CloakSystemManager::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	int count = static_cast<int>( actors_.size() );
	arc.ArchiveInteger( &count );
	if ( arc.Loading() )
	{
		actors_.clear();
		if ( !arc.NoErrors() || count < 0 || count > 4096 )
		{
			if ( arc.NoErrors() )
			{
				arc.FileError( "CloakSystemManager::Archive: invalid actor count %d", count );
			}
			return;
		}
		actors_.resize( static_cast<size_t>( count ) );
	}
	for ( int i = 0; i < count; ++i )
	{
		CloakActorState& a = actors_[static_cast<size_t>( i )];
		int stInt = static_cast<int>( a.state );
		arc.ArchiveInteger( &a.entNum );
		arc.ArchiveInteger( &stInt );
		arc.ArchiveFloat( &a.revealTimer );
		arc.ArchiveFloat( &a.tachyonTimer );
		arc.ArchiveFloat( &a.acousticTimer );
		arc.ArchiveBool( &a.tachyonTagged );
		arc.ArchiveBool( &a.baseCloakCapable );
		arc.ArchiveBool( &a.cloakDestroyed );
		if ( arc.Loading() )
		{
			a.state = static_cast<CloakState>( std::clamp( stInt, 0, 2 ) );
		}
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim
