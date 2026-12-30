/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "focus_interactable.h"

#include <algorithm>
#include <cmath>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "archive.h"
#endif

namespace hz_sim
{
namespace
{

FocusInteractKind ChooseKindForTool( const FocusInteractableEntry& e,
									 bool holdingTricorder,
									 bool holdingPhaser,
									 bool inZeroG )
{
	if ( holdingTricorder )
	{
		if ( e.actionMask & FOCUS_ACT_TRICORDER_REPAIR ) return FocusInteractKind::TricorderRepair;
		if ( e.actionMask & FOCUS_ACT_TRICORDER_HACK ) return FocusInteractKind::TricorderHack;
		if ( e.actionMask & FOCUS_ACT_TRICORDER_SCAN ) return FocusInteractKind::TricorderScan;
	}
	if ( holdingPhaser )
	{
		if ( e.actionMask & FOCUS_ACT_PHASER_WELD ) return FocusInteractKind::PhaserWeld;
		if ( e.actionMask & FOCUS_ACT_PHASER_CUT ) return FocusInteractKind::PhaserCut;
	}
	if ( inZeroG && ( e.actionMask & FOCUS_ACT_MAG_LEAP ) )
	{
		return FocusInteractKind::MagLeap;
	}
	if ( e.primaryKind != FocusInteractKind::None )
	{
		return e.primaryKind;
	}
	if ( e.actionMask & FOCUS_ACT_USE_TALK ) return FocusInteractKind::Use;
	return FocusInteractKind::None;
}

} // namespace

FocusInteractableManager& FocusInteractableManager::Get()
{
	static FocusInteractableManager instance;
	return instance;
}

void FocusInteractableManager::Reset()
{
	entries_.clear();
	current_ = FocusedTargetState{};
}

void FocusInteractableManager::RegisterInteractable( const FocusInteractableEntry& entry )
{
	for ( FocusInteractableEntry& e : entries_ )
	{
		if ( e.entNum == entry.entNum && entry.entNum >= 0 )
		{
			e = entry;
			return;
		}
	}
	entries_.push_back( entry );
}

void FocusInteractableManager::RemoveInteractable( int entNum )
{
	entries_.erase(
		std::remove_if( entries_.begin(), entries_.end(),
						[entNum]( const FocusInteractableEntry& e ) { return e.entNum == entNum; } ),
		entries_.end() );
}

void FocusInteractableManager::SetProgress( int entNum, int progressPct )
{
	const int clamped = std::clamp( progressPct, 0, 100 );
	for ( FocusInteractableEntry& e : entries_ )
	{
		if ( e.entNum == entNum )
		{
			e.progressPct = clamped;
			return;
		}
	}
}

FocusedTargetState FocusInteractableManager::ResolveFocus( const float eyePos[3],
														   const float viewFwd[3],
														   bool holdingTricorder,
														   bool holdingPhaser,
														   bool inZeroG ) const
{
	FocusedTargetState best;

	// 1. Check squad priority context target first (Revive / Seal / Hack / Breach).
	const auto& sq = SquadCommandManager::Get();
	if ( sq.HasPriorityContextTarget() )
	{
		best.valid = true;
		best.kind = static_cast<FocusInteractKind>( static_cast<uint8_t>( sq.GetContextKind() ) );
		best.entNum = sq.GetContextTargetEntNum();
		sq.GetContextTargetPos( best.worldPos );
		best.actionMask = FOCUS_ACT_SQUAD_ORDER;
		return best;
	}

	if ( !eyePos || !viewFwd )
	{
		return best;
	}

	const float fLen = std::sqrt( viewFwd[0] * viewFwd[0] + viewFwd[1] * viewFwd[1] + viewFwd[2] * viewFwd[2] );
	if ( fLen < 1e-4f )
	{
		return best;
	}
	const float fx = viewFwd[0] / fLen;
	const float fy = viewFwd[1] / fLen;
	const float fz = viewFwd[2] / fLen;

	// 2. Score registered Triad interactables inside reticle cone (cos >= 0.88 ~ 28 deg).
	float bestScore = -1.0f;
	for ( const FocusInteractableEntry& e : entries_ )
	{
		if ( !e.active )
		{
			continue;
		}
		const float dx = e.worldPos[0] - eyePos[0];
		const float dy = e.worldPos[1] - eyePos[1];
		const float dz = e.worldPos[2] - eyePos[2];
		const float dist = std::sqrt( dx * dx + dy * dy + dz * dz );
		if ( dist < 1.0f || dist > e.maxRange )
		{
			continue;
		}
		const float dot = ( dx * fx + dy * fy + dz * fz ) / dist;
		if ( dot < 0.88f )
		{
			continue;
		}
		const FocusInteractKind kind = ChooseKindForTool( e, holdingTricorder, holdingPhaser, inZeroG );
		if ( kind == FocusInteractKind::None )
		{
			continue;
		}
		const float score = dot * 2.0f - ( dist / std::max( 1.0f, e.maxRange ) );
		if ( score > bestScore )
		{
			bestScore = score;
			best.valid = true;
			best.kind = kind;
			best.entNum = e.entNum;
			best.worldPos[0] = e.worldPos[0];
			best.worldPos[1] = e.worldPos[1];
			best.worldPos[2] = e.worldPos[2];
			best.actionMask = e.actionMask;
			best.progressPct = e.progressPct;
		}
	}
	return best;
}

void FocusInteractableManager::SetCurrentFocus( const FocusedTargetState& state )
{
	current_ = state;
}

const FocusedTargetState& FocusInteractableManager::GetCurrentFocus() const
{
	return current_;
}

void FocusInteractableManager::Archive( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	int count = static_cast<int>( entries_.size() );
	arc.ArchiveInteger( &count );
	if ( arc.Loading() )
	{
		count = std::clamp( count, 0, 1024 );
		entries_.clear();
		entries_.resize( static_cast<size_t>( count ) );
		current_ = FocusedTargetState{};
	}
	for ( int i = 0; i < count; ++i )
	{
		FocusInteractableEntry& e = entries_[static_cast<size_t>( i )];
		arc.ArchiveInteger( &e.entNum );
		for ( int c = 0; c < 3; ++c )
		{
			arc.ArchiveFloat( &e.worldPos[c] );
		}
		arc.ArchiveFloat( &e.maxRange );
		unsigned mask = static_cast<unsigned>( e.actionMask );
		arc.ArchiveUnsigned( &mask );
		if ( arc.Loading() )
		{
			e.actionMask = static_cast<uint32_t>( mask );
		}
		int kindInt = static_cast<int>( e.primaryKind );
		arc.ArchiveInteger( &kindInt );
		if ( arc.Loading() )
		{
			e.primaryKind = static_cast<FocusInteractKind>( std::clamp( kindInt, 0, 15 ) );
		}
		arc.ArchiveInteger( &e.progressPct );
		arc.ArchiveBool( &e.active );
	}
#else
	(void)arc;
#endif
}

} // namespace hz_sim
