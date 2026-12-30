/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "focus_interactable.h"
#include "ai_unified.h"
#include "ship_deck_graph.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "actor.h"
#include "archive.h"
#include "doors.h"
#include "level.h"
#endif

namespace hz_sim
{
namespace
{

void CopyLabel( char dst[64], const char* src )
{
	if ( !dst )
	{
		return;
	}
	if ( !src || !src[0] )
	{
		dst[0] = '\0';
		return;
	}
	std::snprintf( dst, 64, "%s", src );
}

const char* FormatSquadContextLabel( FocusInteractKind kind )
{
	switch ( kind )
	{
	case FocusInteractKind::SquadRevive:        return "REVIVE ALLY";
	case FocusInteractKind::SquadHackRepair:    return "REPAIR CONSOLE";
	case FocusInteractKind::SquadSealBreach:    return "SEAL BREACH";
	case FocusInteractKind::SquadEngage:        return "ENGAGE TARGET";
	case FocusInteractKind::SquadHold:          return "HOLD POSITION";
	case FocusInteractKind::SquadBreachDoor:    return "BREACH DOOR";
	case FocusInteractKind::SquadPlaceEnhancer: return "PLACE ENHANCER";
	default:                                    return "";
	}
}

void FormatDeckNodeDetailLabel( const DeckInteractiveNode& node, char out[64] )
{
	const auto& deck = ShipDeckGraph::Get();
	switch ( node.kind )
	{
	case DeckInteractiveKind::LcarsForcefield:
		CopyLabel( out, node.activeState ? "LCARS FORCEFIELD (LOWER)" : "LCARS FORCEFIELD" );
		return;
	case DeckInteractiveKind::LcarsLighting:
		CopyLabel( out, node.activeState ? "LCARS LIGHTING (RESTORE)" : "LCARS LIGHTING (BLACKOUT)" );
		return;
	case DeckInteractiveKind::LcarsGravity:
	{
		const ShipSectorState* sec = deck.FindSector( node.sectorId );
		const bool gravOn = !sec || sec->gravityEnabled;
		CopyLabel( out, gravOn ? "LCARS GRAVITY (ZERO-G)" : "LCARS GRAVITY (ONLINE)" );
		return;
	}
	case DeckInteractiveKind::LcarsAlertTerminal:
		CopyLabel( out, "ALERT TERMINAL" );
		return;
	case DeckInteractiveKind::Replicator:
	{
		const DeckAlertEffects fx = deck.GetSectorAlertEffects( node.sectorId );
		CopyLabel( out, fx.replicatorsCombatMode ? "REPLICATOR (HYPOSPRAY)" : "REPLICATOR (EARL GREY)" );
		return;
	}
	case DeckInteractiveKind::CryoPipe:
		CopyLabel( out, "CRYO COOLANT PIPE" );
		return;
	case DeckInteractiveKind::PlasmaCoil:
		CopyLabel( out, "PLASMA COIL" );
		return;
	case DeckInteractiveKind::None:
		break;
	}
	CopyLabel( out, "" );
}

#ifdef HAZARD_SIM_MODULE
bool ContainsIgnoreCase( const char* hay, const char* needle )
{
	if ( !hay || !needle || !*needle )
	{
		return false;
	}
	for ( const char* p = hay; *p; ++p )
	{
		const char* a = p;
		const char* b = needle;
		while ( *a && *b &&
				std::tolower( static_cast<unsigned char>( *a ) ) ==
				std::tolower( static_cast<unsigned char>( *b ) ) )
		{
			++a;
			++b;
		}
		if ( *b == '\0' )
		{
			return true;
		}
	}
	return false;
}

bool IsEnemyTurretEntity( Entity* ent )
{
	if ( !ent || ent->deadflag || ent->hidden() )
	{
		return false;
	}
	const char* tname = ent->TargetName();
	const char* mdl = ent->model.c_str();
	const char* cls = ent->getClassname();
	const bool nameMatches =
		ContainsIgnoreCase( mdl, "turret" ) || ContainsIgnoreCase( mdl, "sentry" ) ||
		ContainsIgnoreCase( mdl, "autogun" ) || ContainsIgnoreCase( mdl, "auto_gun" ) ||
		ContainsIgnoreCase( tname, "turret" ) || ContainsIgnoreCase( tname, "sentry" ) ||
		ContainsIgnoreCase( cls, "turret" ) || ent->inheritsFrom( "StationaryVehicle" );
	if ( !nameMatches )
	{
		return false;
	}
	if ( ent->isSubclassOf( Actor ) )
	{
		const Actor* act = static_cast<const Actor*>( ent );
		return act->actortype == IS_ENEMY;
	}
	return !ent->isSubclassOf( Door );
}
#endif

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

void FocusInteractableManager::AutoPopulateFromWorld()
{
#ifdef HAZARD_SIM_MODULE
	// Matches DOOR_AUTO_OPEN (64) and DOOR_TARGETED (128) in doors.cpp.
	constexpr int kDoorAutoOpenFlag = 64;
	constexpr int kDoorTargetedFlag = 128;
	constexpr size_t kMaxAutoEntries = 512;

	entries_.clear();
	current_ = FocusedTargetState{};

	for ( int i = 1; i < globals.num_entities && entries_.size() < kMaxAutoEntries; ++i )
	{
		const gentity_t* ge = &g_entities[i];
		if ( !ge->inuse || !ge->entity )
		{
			continue;
		}
		Entity* ent = ge->entity;
		if ( ent->deadflag || ent->hidden() )
		{
			continue;
		}

		FocusInteractableEntry entry{};
		entry.entNum = ent->entnum;
		entry.active = true;

		bool matched = false;
		bool useCrewEyeHeight = false;

		if ( ent->inheritsFrom( "AmbientCrew" ) )
		{
			entry.primaryKind = FocusInteractKind::Talk;
			entry.actionMask = FOCUS_ACT_USE_TALK | FOCUS_ACT_TRICORDER_SCAN;
			entry.maxRange = 160.0f;
			CopyLabel( entry.detailLabel, "CREW" );
			useCrewEyeHeight = true;
			matched = true;
		}
		else if ( IsEnemyTurretEntity( ent ) )
		{
			entry.primaryKind = FocusInteractKind::TricorderHack;
			entry.actionMask = FOCUS_ACT_TRICORDER_HACK | FOCUS_ACT_TRICORDER_SCAN;
			entry.maxRange = 384.0f;
			entry.isHackableTurret = true;
			CopyLabel( entry.detailLabel, "HACK TURRET" );
			matched = true;
		}
		else if ( ent->inheritsFrom( "EpsTerminal" ) )
		{
			entry.primaryKind = FocusInteractKind::TricorderHack;
			entry.actionMask = FOCUS_ACT_TRICORDER_HACK | FOCUS_ACT_USE_TALK | FOCUS_ACT_TRICORDER_SCAN;
			entry.maxRange = 192.0f;
			CopyLabel( entry.detailLabel, "EPS TERMINAL" );
			matched = true;
		}
		else if ( ent->inheritsFrom( "HolodeckTerminal" ) )
		{
			entry.primaryKind = FocusInteractKind::Use;
			entry.actionMask = FOCUS_ACT_USE_TALK | FOCUS_ACT_TRICORDER_HACK | FOCUS_ACT_TRICORDER_SCAN;
			entry.maxRange = 192.0f;
			CopyLabel( entry.detailLabel, "HOLODECK TERMINAL" );
			matched = true;
		}
		else if ( ent->inheritsFrom( "BorgAlcove" ) )
		{
			entry.primaryKind = FocusInteractKind::PhaserCut;
			entry.actionMask = FOCUS_ACT_PHASER_CUT | FOCUS_ACT_TRICORDER_SCAN;
			entry.maxRange = 256.0f;
			CopyLabel( entry.detailLabel, "BORG ALCOVE" );
			matched = true;
		}
		else if ( ent->inheritsFrom( "HullBreachWindow" ) )
		{
			entry.primaryKind = FocusInteractKind::TricorderRepair;
			entry.actionMask = FOCUS_ACT_TRICORDER_REPAIR | FOCUS_ACT_PHASER_WELD;
			entry.maxRange = 256.0f;
			CopyLabel( entry.detailLabel, "HULL BREACH" );
			matched = true;
		}
		else if ( ent->inheritsFrom( "Dispenser" ) ||
				  ( ent->inheritsFrom( "TriggerUse" ) && !ent->inheritsFrom( "TriggerHurt" ) ) )
		{
			entry.primaryKind = FocusInteractKind::Use;
			entry.actionMask = FOCUS_ACT_USE_TALK;
			entry.maxRange = 160.0f;
			CopyLabel( entry.detailLabel, ent->inheritsFrom( "Dispenser" ) ? "DISPENSER" : "CONSOLE" );
			matched = true;
		}
		else if ( ent->isSubclassOf( Door ) &&
				  ( ent->spawnflags & kDoorTargetedFlag ) == 0 &&
				  ( ent->spawnflags & kDoorAutoOpenFlag ) == 0 )
		{
			entry.primaryKind = FocusInteractKind::Use;
			entry.actionMask = FOCUS_ACT_USE_TALK | FOCUS_ACT_TRICORDER_HACK;
			entry.maxRange = 160.0f;
			CopyLabel( entry.detailLabel, "DOOR" );
			matched = true;
		}

		if ( !matched )
		{
			continue;
		}

		Vector pos = ent->centroid;
		if ( useCrewEyeHeight )
		{
			pos = ent->origin + Vector( 0.0f, 0.0f, 52.0f );
		}
		else if ( pos.lengthSquared() < 1.0f )
		{
			const Vector mid = ( ent->absmin + ent->absmax ) * 0.5f;
			pos = ( mid.lengthSquared() >= 1.0f ) ? mid : ent->origin;
		}
		entry.worldPos[0] = pos.x;
		entry.worldPos[1] = pos.y;
		entry.worldPos[2] = pos.z;
		RegisterInteractable( entry );
	}
#endif
	SyncFromShipDeckGraph();
}

void FocusInteractableManager::SyncFromShipDeckGraph()
{
	// Replace any prior ShipDeckGraph node focus entries while preserving world entity entries.
	entries_.erase(
		std::remove_if( entries_.begin(), entries_.end(),
						[]( const FocusInteractableEntry& e ) { return e.deckNodeId > 0; } ),
		entries_.end() );

	const auto& nodes = ShipDeckGraph::Get().GetInteractiveNodes();
	for ( const DeckInteractiveNode& node : nodes )
	{
		FocusInteractableEntry entry{};
		entry.entNum = node.entNum;
		entry.deckNodeId = node.nodeId;
		entry.worldPos[0] = node.origin[0];
		entry.worldPos[1] = node.origin[1];
		entry.worldPos[2] = node.origin[2];
		entry.active = true;

		switch ( node.kind )
		{
		case DeckInteractiveKind::LcarsForcefield:
		case DeckInteractiveKind::LcarsLighting:
		case DeckInteractiveKind::LcarsGravity:
			entry.primaryKind = FocusInteractKind::Use;
			entry.actionMask = FOCUS_ACT_USE_TALK | FOCUS_ACT_TRICORDER_HACK | FOCUS_ACT_TRICORDER_SCAN;
			entry.maxRange = 176.0f;
			break;
		case DeckInteractiveKind::LcarsAlertTerminal:
			entry.primaryKind = FocusInteractKind::Use;
			entry.actionMask = FOCUS_ACT_USE_TALK | FOCUS_ACT_TRICORDER_HACK | FOCUS_ACT_TRICORDER_SCAN;
			entry.maxRange = 192.0f;
			break;
		case DeckInteractiveKind::Replicator:
			entry.primaryKind = FocusInteractKind::Use;
			entry.actionMask = FOCUS_ACT_USE_TALK | FOCUS_ACT_TRICORDER_SCAN;
			entry.maxRange = 160.0f;
			break;
		case DeckInteractiveKind::CryoPipe:
		case DeckInteractiveKind::PlasmaCoil:
			entry.primaryKind = FocusInteractKind::PhaserCut;
			entry.actionMask = FOCUS_ACT_PHASER_CUT | FOCUS_ACT_TRICORDER_SCAN;
			entry.maxRange = 256.0f;
			entry.active = !node.ruptured;
			break;
		case DeckInteractiveKind::None:
			continue;
		}
		FormatDeckNodeDetailLabel( node, entry.detailLabel );
		RegisterInteractable( entry );
	}

	for ( const DeckTurretNode& turret : ShipDeckGraph::Get().GetTurretNodes() )
	{
		RegisterHackableTurret( turret.entNum, turret.origin );
	}
}

void FocusInteractableManager::RegisterInteractable( const FocusInteractableEntry& entry )
{
	for ( FocusInteractableEntry& e : entries_ )
	{
		if ( ( e.entNum == entry.entNum && entry.entNum >= 0 ) ||
			 ( entry.deckNodeId > 0 && e.deckNodeId == entry.deckNodeId ) )
		{
			e = entry;
			return;
		}
	}
	entries_.push_back( entry );
}

void FocusInteractableManager::RegisterHackableTurret( int entNum, const float origin[3], float maxRange )
{
	if ( entNum < 0 || !origin )
	{
		return;
	}
	FocusInteractableEntry entry{};
	entry.entNum = entNum;
	entry.deckNodeId = 0;
	entry.worldPos[0] = origin[0];
	entry.worldPos[1] = origin[1];
	entry.worldPos[2] = origin[2];
	entry.maxRange = std::max( 64.0f, maxRange );
	entry.actionMask = FOCUS_ACT_TRICORDER_HACK | FOCUS_ACT_TRICORDER_SCAN;
	entry.primaryKind = FocusInteractKind::TricorderHack;
	entry.active = true;
	entry.isHackableTurret = true;
	CopyLabel( entry.detailLabel, "HACK TURRET" );
	RegisterInteractable( entry );
}

void FocusInteractableManager::ClearHackableTurrets()
{
	entries_.erase(
		std::remove_if( entries_.begin(), entries_.end(),
						[]( const FocusInteractableEntry& e ) { return e.isHackableTurret; } ),
		entries_.end() );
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
														   bool inZeroG,
														   float nowSec ) const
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
		CopyLabel( best.detailLabel, FormatSquadContextLabel( best.kind ) );
		return best;
	}

	if ( !eyePos || !viewFwd )
	{
		return best;
	}

	float effectiveNowSec = nowSec;
#ifdef HAZARD_SIM_MODULE
	if ( effectiveNowSec < 0.0f )
	{
		effectiveNowSec = level.time;
	}
#endif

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
		if ( e.isHackableTurret && e.entNum >= 0 &&
			 UnifiedAiSystem::Get().IsTurretHackedFriendly( e.entNum ) )
		{
			continue;
		}
		const DeckInteractiveNode* dn = nullptr;
		if ( e.deckNodeId > 0 )
		{
			dn = ShipDeckGraph::Get().FindInteractiveNode( e.deckNodeId );
			if ( !dn || dn->ruptured )
			{
				continue;
			}
		}
		float entryPos[3] = { e.worldPos[0], e.worldPos[1], e.worldPos[2] };
#ifdef HAZARD_SIM_MODULE
		if ( e.entNum >= 0 && e.entNum < MAX_GENTITIES )
		{
			const gentity_t* ge = &g_entities[e.entNum];
			if ( !ge->inuse || !ge->entity || ge->entity->deadflag || ge->entity->hidden() )
			{
				continue;
			}
			const Entity* ent = ge->entity;
			if ( ent->inheritsFrom( "AmbientCrew" ) )
			{
				entryPos[0] = ent->origin.x;
				entryPos[1] = ent->origin.y;
				entryPos[2] = ent->origin.z + 52.0f;
			}
			else if ( ent->centroid.lengthSquared() > 1.0f )
			{
				entryPos[0] = ent->centroid.x;
				entryPos[1] = ent->centroid.y;
				entryPos[2] = ent->centroid.z;
			}
		}
#endif
		const float dx = entryPos[0] - eyePos[0];
		const float dy = entryPos[1] - eyePos[1];
		const float dz = entryPos[2] - eyePos[2];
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
			best.deckNodeId = e.deckNodeId;
			best.worldPos[0] = entryPos[0];
			best.worldPos[1] = entryPos[1];
			best.worldPos[2] = entryPos[2];
			best.actionMask = e.actionMask;
			best.progressPct = e.progressPct;
			best.cooldownRemainingSec = 0.0f;
			if ( dn )
			{
				FormatDeckNodeDetailLabel( *dn, best.detailLabel );
				if ( effectiveNowSec >= 0.0f && dn->cooldownUntilSec > effectiveNowSec )
				{
					best.cooldownRemainingSec = dn->cooldownUntilSec - effectiveNowSec;
				}
			}
			else if ( e.isHackableTurret )
			{
				CopyLabel( best.detailLabel, "HACK TURRET" );
			}
			else
			{
				CopyLabel( best.detailLabel, e.detailLabel );
			}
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
		arc.ArchiveInteger( &e.deckNodeId );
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
