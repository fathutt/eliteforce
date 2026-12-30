/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "campaign_mechanics.h"
#include "actor_acting.h"
#include "borg_adapt.h"
#include "borg_alcove.h"
#include "cloak_system.h"
#include "focus_interactable.h"
#include "holodeck_sim.h"
#include "hub_schedule.h"
#include "hull_breach.h"
#include "progression_system.h"
#include "squad_command.h"
#include "transporter_enhancer.h"
#include "zerog_system.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <vector>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "actor.h"
#include "beam.h"
#include "combat_hit_pipeline.h"
#include "dmg_cascade.h"
#include "doors.h"
#include "level.h"
#include "player.h"
#include "sim_utils.h"
#include "surfaceflags.h"
#include "weapon.h"
#include "weapon_overheat.h"
#endif

namespace hz_sim
{
namespace
{

std::string NormalizeMapId( const char* raw )
{
	if ( !raw || !raw[0] )
		return {};
	std::string s( raw );
	for ( char& c : s )
	{
		c = ( c == '\\' ) ? '/' : static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
	}
	const size_t slash = s.find_last_of( '/' );
	if ( slash != std::string::npos )
		s.erase( 0, slash + 1 );
	const size_t dot = s.find_last_of( '.' );
	if ( dot != std::string::npos )
		s.erase( dot );
	return s;
}

bool ContainsAny( const std::string& hay, const std::initializer_list<const char*>& needles )
{
	for ( const char* n : needles )
	{
		if ( n && hay.find( n ) != std::string::npos )
			return true;
	}
	return false;
}

uint64_t HashMapSeed( const std::string& s )
{
	uint64_t h = 14695981039346656037ULL;
	for ( unsigned char c : s )
	{
		h ^= static_cast<uint64_t>( c );
		h *= 1099511628211ULL;
	}
	return ( h != 0ULL ) ? h : 0x517cc1b727220a95ULL;
}

int DeriveInitialEpisode( const EpisodeMechanicsSpec& spec )
{
	const char* canon = spec.canonicalMap ? spec.canonicalMap : "";
	if ( std::strlen( canon ) >= 6 && canon[0] == 's' && canon[3] == 'e' &&
		 std::isdigit( static_cast<unsigned char>( canon[4] ) ) &&
		 std::isdigit( static_cast<unsigned char>( canon[5] ) ) )
	{
		return ( canon[4] - '0' ) * 10 + ( canon[5] - '0' );
	}
	if ( spec.isHub )
	{
		// Derive hub crew rotation from persistent campaign progress; fresh start stays at episode 0.
		const auto& prog = ProgressionSystem::Get();
		uint32_t mask = prog.GetSquadPerksMask() | prog.GetUnlockedModulesMask();
		int unlocked = 0;
		while ( mask != 0u )
		{
			unlocked += static_cast<int>( mask & 1u );
			mask >>= 1u;
		}
		return std::min( unlocked, 5 );
	}
	return 0;
}

#ifdef HAZARD_SIM_MODULE
void ForwardForcefieldToggleToDoors( const float origin[3], float radius, bool active )
{
	(void)G_ToggleSectorForcefieldDoors( origin, radius, active );
}
#endif

#ifndef HAZARD_SIM_MODULE
void RegisterStandardSectorNodes( ShipDeckGraph& deck,
								  int sectorId,
								  const float baseOrigin[3],
								  bool includeAlertTerminal,
								  bool includeReplicator )
{
	auto MakeNode = [&]( DeckInteractiveKind kind,
						 float ox, float oy, float oz,
						 float tx, float ty, float tz,
						 float hp ) {
		DeckInteractiveNode n{};
		n.kind = kind;
		n.sectorId = sectorId;
		n.origin[0] = baseOrigin[0] + ox;
		n.origin[1] = baseOrigin[1] + oy;
		n.origin[2] = baseOrigin[2] + oz;
		n.targetOrigin[0] = baseOrigin[0] + tx;
		n.targetOrigin[1] = baseOrigin[1] + ty;
		n.targetOrigin[2] = baseOrigin[2] + tz;
		n.hasTargetOrigin = true;
		n.health = hp;
		n.maxHealth = hp;
		deck.RegisterInteractiveNode( n );
	};

	if ( includeAlertTerminal )
	{
		MakeNode( DeckInteractiveKind::LcarsAlertTerminal, 48.0f, 0.0f, 44.0f, 48.0f, 0.0f, 120.0f, 100.0f );
	}
	if ( includeReplicator )
	{
		MakeNode( DeckInteractiveKind::Replicator, -64.0f, 48.0f, 44.0f, -64.0f, 48.0f, 112.0f, 100.0f );
	}
	MakeNode( DeckInteractiveKind::LcarsForcefield, 120.0f, -48.0f, 44.0f, 184.0f, -48.0f, 44.0f, 100.0f );
	MakeNode( DeckInteractiveKind::LcarsLighting, 120.0f, 48.0f, 44.0f, 120.0f, 48.0f, 128.0f, 100.0f );
	MakeNode( DeckInteractiveKind::LcarsGravity, -120.0f, -48.0f, 44.0f, -120.0f, -48.0f, 0.0f, 100.0f );
	MakeNode( DeckInteractiveKind::CryoPipe, 192.0f, 64.0f, 52.0f, 192.0f, 128.0f, 52.0f, 45.0f );
	MakeNode( DeckInteractiveKind::PlasmaCoil, -192.0f, 64.0f, 52.0f, -192.0f, 140.0f, 52.0f, 55.0f );
}
#endif

} // namespace

CampaignMechanicsManager& CampaignMechanicsManager::Get()
{
	static CampaignMechanicsManager instance;
	return instance;
}

void CampaignMechanicsManager::Reset()
{
	activeSpec_ = EpisodeMechanicsSpec{};
	activeMap_.clear();
}

EpisodeMechanicsSpec CampaignMechanicsManager::ResolveSpecForMap( const char* mapName )
{
	const std::string m = NormalizeMapId( mapName );
	EpisodeMechanicsSpec spec{};

	// 1. Peace-time Ship Hubs (Voyager & Enterprise-E): CRISIS_EXEMPT, live crew acting, holodeck.
	if ( ContainsAny( m, { "uss_voyager", "uss_enterprise_e", "tour/deck", "ent-deck", "ent-training", "_holodeck", "brig" } ) )
	{
		spec.canonicalMap = ContainsAny( m, { "voyager", "tour", "_holodeck", "brig" } ) ? "uss_voyager" : "uss_enterprise_e";
		spec.crisisMode = CrisisMode::Off;
		spec.defaultEpsProfile = EpsProfile::Balanced;
		spec.isHub = true;
		spec.bridgeCrisisExempt = true;
		return spec;
	}

	// 2. Borg Episodes (EF1 S01E01 Prologue, S01E05 Borg Cube, S01E09 Borg Sphere).
	if ( ContainsAny( m, { "s01e01", "borg_prologue", "borg1", "borg2" } ) )
	{
		spec.canonicalMap = "s01e01_borg_prologue";
		spec.crisisMode = CrisisMode::Off; // Holodeck training prologue
		spec.defaultEpsProfile = EpsProfile::Combat;
		spec.primaryEnemyFaction = AiFaction::Borg;
		spec.enableBorgAdaptation = true;
		spec.enableSquadRoster = true;
		return spec;
	}
	if ( ContainsAny( m, { "s01e05", "borg_cube", "borg3", "borg4", "borg5", "borg6" } ) )
	{
		spec.canonicalMap = "s01e05_borg_cube";
		spec.crisisMode = CrisisMode::Derelict;
		spec.defaultEpsProfile = EpsProfile::Combat;
		spec.primaryEnemyFaction = AiFaction::Borg;
		spec.enableBorgAdaptation = true;
		spec.enableSquadRoster = true;
		spec.enableTransporterSupport = true;
		return spec;
	}
	if ( ContainsAny( m, { "s01e09", "borg_sphere", "m1l1", "m1l2", "m1l3" } ) )
	{
		spec.canonicalMap = "s01e09_borg_sphere";
		spec.crisisMode = CrisisMode::Derelict;
		spec.defaultEpsProfile = EpsProfile::Combat;
		spec.primaryEnemyFaction = AiFaction::Borg;
		spec.enableBorgAdaptation = true;
		spec.enableZeroG = true;
		spec.enableSquadRoster = true;
		spec.enableTransporterSupport = true;
		return spec;
	}

	// 3. Starship Siege & Damaged Vessel Episodes (Enterprise-E Siege, Voyager Boarded, USS Dallas, Attrexian Station, Dreadnought, Cargo).
	if ( ContainsAny( m, { "s02e05", "enterprise_siege", "m6l0", "m6-deck", "m6-exterior" } ) )
	{
		spec.canonicalMap = "s02e05_enterprise_siege";
		spec.crisisMode = CrisisMode::Siege;
		spec.defaultEpsProfile = EpsProfile::Combat;
		spec.primaryEnemyFaction = AiFaction::Swarm;
		spec.enableZeroG = true;
		spec.enableSquadRoster = true;
		spec.enableTransporterSupport = true;
		spec.bridgeCrisisExempt = true;
		return spec;
	}
	if ( ContainsAny( m, { "s01e02", "voyager_boarded", "voy1", "voy2", "voy3", "voy4", "voy5" } ) )
	{
		spec.canonicalMap = "s01e02_voyager_boarded";
		spec.crisisMode = CrisisMode::Siege;
		spec.defaultEpsProfile = EpsProfile::Combat;
		spec.primaryEnemyFaction = AiFaction::Swarm;
		spec.enableZeroG = true;
		spec.enableSquadRoster = true;
		spec.bridgeCrisisExempt = true;
		return spec;
	}
	if ( ContainsAny( m, { "s02e02", "uss_dallas", "m3l1", "m3l2", "forever" } ) )
	{
		spec.canonicalMap = "s02e02_uss_dallas";
		spec.crisisMode = CrisisMode::Derelict;
		spec.defaultEpsProfile = EpsProfile::LifeSupport;
		spec.primaryEnemyFaction = AiFaction::Swarm;
		spec.enableZeroG = true;
		spec.enableSquadRoster = true;
		spec.enableTransporterSupport = true;
		return spec;
	}
	if ( ContainsAny( m, { "s02e03", "attrexian_station", "m4l1", "m4l2" } ) )
	{
		spec.canonicalMap = "s02e03_attrexian_station";
		spec.crisisMode = CrisisMode::Derelict;
		spec.defaultEpsProfile = EpsProfile::LifeSupport;
		spec.primaryEnemyFaction = AiFaction::Swarm;
		spec.enableZeroG = true;
		spec.enableSquadRoster = true;
		spec.enableTransporterSupport = true;
		return spec;
	}
	if ( ContainsAny( m, { "s01e06", "dreadnought", "dn1", "dn2", "dn3", "dn4", "dn5", "dn6", "dn8" } ) )
	{
		spec.canonicalMap = "s01e06_dreadnought";
		spec.crisisMode = CrisisMode::Derelict;
		spec.defaultEpsProfile = EpsProfile::Combat;
		spec.primaryEnemyFaction = AiFaction::Generic;
		spec.enableZeroG = true;
		spec.enableSquadRoster = true;
		return spec;
	}
	if ( ContainsAny( m, { "s01e07", "cargo_outbreak", "voy15", "voy16", "voy17" } ) )
	{
		spec.canonicalMap = "s01e07_cargo_outbreak";
		spec.crisisMode = CrisisMode::Derelict;
		spec.defaultEpsProfile = EpsProfile::Balanced;
		spec.primaryEnemyFaction = AiFaction::Swarm;
		spec.enableSquadRoster = true;
		return spec;
	}

	// 4. Faction Strongholds & Planetary Missions.
	if ( ContainsAny( m, { "s02e08", "klingon_outpost", "m9l1", "m9l2", "klingon_base" } ) )
	{
		spec.canonicalMap = "s02e08_klingon_outpost";
		spec.crisisMode = CrisisMode::Off;
		spec.defaultEpsProfile = EpsProfile::Combat;
		spec.primaryEnemyFaction = AiFaction::Klingon;
		spec.enableSquadRoster = true;
		spec.enableTransporterSupport = true;
		spec.hasEpsGrid = false;
		return spec;
	}
	if ( ContainsAny( m, { "s02e09", "romulan_finale", "m10l1", "m10l2", "m11l1", "m11l2", "m11l3" } ) )
	{
		spec.canonicalMap = "s02e09_romulan_finale";
		spec.crisisMode = CrisisMode::Derelict;
		spec.defaultEpsProfile = EpsProfile::StealthBlackout;
		spec.primaryEnemyFaction = AiFaction::Romulan;
		spec.enableRomulanCloak = true;
		spec.enableSquadRoster = true;
		spec.enableTransporterSupport = true;
		return spec;
	}
	if ( ContainsAny( m, { "s01e03", "stasis_vessel", "stasis1", "stasis2", "stasis3" } ) )
	{
		spec.canonicalMap = "s01e03_stasis_vessel";
		spec.crisisMode = CrisisMode::Derelict;
		spec.defaultEpsProfile = EpsProfile::LifeSupport;
		spec.primaryEnemyFaction = AiFaction::Hirogen;
		spec.enableSquadRoster = true;
		return spec;
	}
	if ( ContainsAny( m, { "s01e04", "scavenger_ship", "scav" } ) )
	{
		spec.canonicalMap = "s01e04_scavenger_ship";
		spec.crisisMode = CrisisMode::Derelict;
		spec.defaultEpsProfile = EpsProfile::Balanced;
		spec.primaryEnemyFaction = AiFaction::Hirogen;
		spec.enableSquadRoster = true;
		return spec;
	}
	if ( ContainsAny( m, { "s01e08", "the_forge", "forge" } ) )
	{
		spec.canonicalMap = "s01e08_the_forge";
		spec.crisisMode = CrisisMode::Derelict;
		spec.defaultEpsProfile = EpsProfile::Combat;
		spec.primaryEnemyFaction = AiFaction::Swarm;
		spec.enableSquadRoster = true;
		spec.enableTransporterSupport = true;
		return spec;
	}
	if ( ContainsAny( m, { "s02e01", "sfa", "m2l0", "m2l1", "m2l2" } ) )
	{
		spec.canonicalMap = "s02e01_sfa";
		spec.crisisMode = CrisisMode::Off;
		spec.defaultEpsProfile = EpsProfile::Balanced;
		spec.enableSquadRoster = false;
		spec.hasEpsGrid = false;
		return spec;
	}
	if ( ContainsAny( m, { "s02e04", "drull_ruins1", "m5l1", "m5l2" } ) )
	{
		spec.canonicalMap = "s02e04_drull_ruins1";
		spec.crisisMode = CrisisMode::Off;
		spec.defaultEpsProfile = EpsProfile::Balanced;
		spec.primaryEnemyFaction = AiFaction::Swarm;
		spec.enableSquadRoster = true;
		spec.enableTransporterSupport = true;
		spec.hasEpsGrid = false;
		return spec;
	}
	if ( ContainsAny( m, { "s02e06", "attrexian_colony", "m7l1", "m7l2" } ) )
	{
		spec.canonicalMap = "s02e06_attrexian_colony";
		spec.crisisMode = CrisisMode::Off;
		spec.defaultEpsProfile = EpsProfile::Combat;
		spec.primaryEnemyFaction = AiFaction::Swarm;
		spec.enableSquadRoster = true;
		spec.enableTransporterSupport = true;
		spec.hasEpsGrid = false;
		return spec;
	}
	if ( ContainsAny( m, { "s02e07", "drull_ruins2", "m8l1", "m8l2" } ) )
	{
		spec.canonicalMap = "s02e07_drull_ruins2";
		spec.crisisMode = CrisisMode::Off;
		spec.defaultEpsProfile = EpsProfile::Balanced;
		spec.primaryEnemyFaction = AiFaction::Swarm;
		spec.enableSquadRoster = true;
		spec.enableTransporterSupport = true;
		spec.hasEpsGrid = false;
		return spec;
	}

	spec.canonicalMap = "";
	spec.crisisMode = CrisisMode::Off;
	spec.defaultEpsProfile = EpsProfile::Balanced;
	return spec;
}

EpisodeMechanicsSpec CampaignMechanicsManager::ConfigureForMap( const char* mapName, uint64_t seed )
{
	activeMap_ = NormalizeMapId( mapName );
	activeSpec_ = ResolveSpecForMap( mapName );
	const uint64_t useSeed = ( seed != 0ULL ) ? seed : HashMapSeed( activeMap_ );

	// 1. ShipDeckGraph + ShipCrisisDirector setup (Pillar 3).
	// Standalone fallback uses non-overlapping wide-Z sectors; BindSpawnedWorldEntities()
	// replaces these with tight entity-derived deck bounds in full simulation builds.
	auto& deck = ShipDeckGraph::Get();
	deck.Reset();
	if ( activeSpec_.isHub || activeSpec_.crisisMode == CrisisMode::Off )
	{
		const float sec0Min[3] = { -32768.0f, -32768.0f, -32768.0f };
		const float sec0Max[3] = {  32768.0f,  32768.0f,  32768.0f };
		deck.RegisterSector( 0, sec0Min, sec0Max, 0, true );
	}
	else
	{
		const float sec0Min[3] = { -32768.0f, -32768.0f, -32768.0f };
		const float sec0Max[3] = {      0.0f,  32768.0f,  32768.0f };
		const float sec1Min[3] = {      0.0f, -32768.0f, -32768.0f };
		const float sec1Max[3] = {  32768.0f,  32768.0f,  32768.0f };
		deck.RegisterSector( 0, sec0Min, sec0Max, 0, activeSpec_.bridgeCrisisExempt );
		deck.RegisterSector( 1, sec1Min, sec1Max, 1, false );
		deck.ConnectSectors( 0, 1 );
	}

	auto& crisis = ShipCrisisDirector::Get();
	crisis.Reset( useSeed );
	crisis.SetMode( activeSpec_.crisisMode );

	// 2. EPS Power Grid setup (EPS-01).
	auto& eps = EpsGridManager::Get();
	eps.SetEpsGridEnabled( activeSpec_.hasEpsGrid );
	eps.SetBudgetMW( activeSpec_.epsBudgetMW );
	eps.ApplyProfile( activeSpec_.defaultEpsProfile );

	// 3. Borg adaptation baseline (real BorgAlcove entities spawn in BindSpawnedWorldEntities).
	if ( activeSpec_.enableBorgAdaptation )
	{
		BorgAdaptationManager::Get().Reset();
	}

	// 4. Hub schedule episode + single script load on USS Voyager / USS Enterprise-E.
	auto& hubSched = HubScheduleManager::Get();
	hubSched.SetEpisode( DeriveInitialEpisode( activeSpec_ ) );
	if ( activeSpec_.isHub )
	{
		hubSched.LoadDefaultScript();
	}

	// 5. INT-01: Headless unit tests populate baseline deck nodes here; live simulation
	// binds ONLY real world entities in BindSpawnedWorldEntities() (zero floating phantoms).
#ifdef HAZARD_SIM_MODULE
	deck.SetForcefieldToggleCallback( &ForwardForcefieldToggleToDoors );
#else
	const size_t secCount = deck.GetSectors().size();
	for ( size_t i = 0; i < secCount; ++i )
	{
		const ShipSectorState& sec = deck.GetSectors()[i];
		float anchor[3] = { static_cast<float>( i ) * 512.0f, 0.0f, 0.0f };
		if ( sec.hasBounds )
		{
			anchor[0] = std::clamp( 0.5f * ( sec.mins[0] + sec.maxs[0] ), -4096.0f, 4096.0f );
			anchor[1] = std::clamp( 0.5f * ( sec.mins[1] + sec.maxs[1] ), -4096.0f, 4096.0f );
			anchor[2] = std::clamp( 0.5f * ( sec.mins[2] + sec.maxs[2] ), -4096.0f, 4096.0f );
		}
		RegisterStandardSectorNodes( deck, sec.sectorId, anchor, ( i == 0 ), true );
	}
	FocusInteractableManager::Get().SyncFromShipDeckGraph();
#endif

	return activeSpec_;
}

void CampaignMechanicsManager::RestoreMapMetadataForLoad( const char* mapName )
{
	// Non-destructive metadata + world callback restore for savegame load.
	activeMap_ = NormalizeMapId( mapName );
	activeSpec_ = ResolveSpecForMap( mapName );
#ifdef HAZARD_SIM_MODULE
	ShipDeckGraph::Get().SetForcefieldToggleCallback( &ForwardForcefieldToggleToDoors );
#endif
}

void CampaignMechanicsManager::BindSpawnedWorldEntities()
{
#ifdef HAZARD_SIM_MODULE
	auto& acting = ActorActingManager::Get();
	auto& cloak = CloakSystemManager::Get();
	auto& squad = SquadCommandManager::Get();
	auto& deck = ShipDeckGraph::Get();
	auto& zg = ZeroGSystem::Get();
	auto& hb = HullBreachManager::Get();

	struct BoundsAccum
	{
		bool valid = false;
		float mins[3] = { 1e9f, 1e9f, 1e9f };
		float maxs[3] = { -1e9f, -1e9f, -1e9f };

		void ExpandPoint( const float p[3] )
		{
			if ( !std::isfinite( p[0] ) || !std::isfinite( p[1] ) || !std::isfinite( p[2] ) )
			{
				return;
			}
			for ( int k = 0; k < 3; ++k )
			{
				mins[k] = std::min( mins[k], p[k] );
				maxs[k] = std::max( maxs[k], p[k] );
			}
			valid = true;
		}
	};

	BoundsAccum worldBounds;
	std::map<int, BoundsAccum> stitchBounds;
	bool hasBridgeStart = false;
	float bridgePos[3]{};
	int bridgeStitchSec = 0;

	int assignedSquadSlots = 0;
	int existingAlcoveCount = 0;
	int existingZeroGZoneCount = 0;
	std::vector<Vector> borgPropPositions;
	std::vector<Vector> borgActorPositions;
	std::vector<Vector> exteriorCandidates;
	std::vector<std::pair<int, Vector>> windowCandidates;
	std::vector<Vector> forcefieldDoorPositions;
	std::vector<std::pair<int, Vector>> alertPropCandidates;
	std::vector<std::pair<int, Vector>> forcefieldSwitchCandidates;
	std::vector<std::pair<int, Vector>> lightSwitchCandidates;
	std::vector<std::pair<int, Vector>> gravSwitchCandidates;
	std::vector<std::pair<int, Vector>> lcarsPropCandidates;
	std::vector<std::pair<int, Vector>> replicatorPropCandidates;
	std::vector<std::pair<int, Vector>> cryoPropCandidates;
	std::vector<std::pair<int, Vector>> plasmaPropCandidates;
	std::vector<std::pair<int, Vector>> turretCandidates;

	auto EntityEffectivePos = []( const Entity* e ) -> Vector {
		if ( e->origin.lengthSquared() >= 1e-2f )
		{
			return e->origin;
		}
		if ( e->centroid.lengthSquared() >= 1e-2f )
		{
			return e->centroid;
		}
		return ( e->absmin + e->absmax ) * 0.5f;
	};

	// Pass 1: gather real world geometry bounds, stitch sections, actors, and anchors.
	for ( int i = 1; i < globals.num_entities; ++i )
	{
		gentity_t* ge = &g_entities[i];
		if ( !ge->inuse || !ge->entity )
		{
			continue;
		}
		Entity* ent = ge->entity;
		const Vector pos = EntityEffectivePos( ent );
		const bool hasExtents = ( ent->absmax - ent->absmin ).lengthSquared() > 1.0f;
		if ( pos.lengthSquared() > 1.0f || hasExtents )
		{
			const float mn[3] = {
				hasExtents ? ent->absmin.x : pos.x,
				hasExtents ? ent->absmin.y : pos.y,
				hasExtents ? ent->absmin.z : pos.z
			};
			const float mx[3] = {
				hasExtents ? ent->absmax.x : pos.x,
				hasExtents ? ent->absmax.y : pos.y,
				hasExtents ? ent->absmax.z : pos.z
			};
			worldBounds.ExpandPoint( mn );
			worldBounds.ExpandPoint( mx );
			const int secIdx = gi.GetStitchSectionForPoint ? gi.GetStitchSectionForPoint( pos ) : -1;
			if ( secIdx >= 0 )
			{
				stitchBounds[secIdx].ExpandPoint( mn );
				stitchBounds[secIdx].ExpandPoint( mx );
			}
		}

		const std::string lowTarget = NormalizeMapId( ent->TargetName() );
		const std::string lowModel = NormalizeMapId( ent->model.c_str() );
		const std::string lowClass = NormalizeMapId( ent->getClassname() );

		if ( !hasBridgeStart &&
			 ( lowClass == "info_player_start" || ContainsAny( lowTarget, { "bridge", "start" } ) ) )
		{
			hasBridgeStart = true;
			bridgePos[0] = pos.x;
			bridgePos[1] = pos.y;
			bridgePos[2] = pos.z;
			const int sIdx = gi.GetStitchSectionForPoint ? gi.GetStitchSectionForPoint( pos ) : -1;
			if ( sIdx >= 0 )
			{
				bridgeStitchSec = sIdx;
			}
		}

		if ( ent->isSubclassOf( BorgAlcove ) )
		{
			++existingAlcoveCount;
		}
		if ( lowClass == "func_zerog_zone" )
		{
			++existingZeroGZoneCount;
		}

		if ( activeSpec_.enableBorgAdaptation && !ent->isSubclassOf( Actor ) &&
			 ( ContainsAny( lowModel, { "alcove", "distnode" } ) || ContainsAny( lowTarget, { "alcove", "distnode" } ) ) )
		{
			borgPropPositions.push_back( pos );
		}

		if ( !ent->isSubclassOf( Actor ) && !ent->deadflag && !ent->hidden() )
		{
			const bool isForcefieldDoor =
				( ent->isSubclassOf( Door ) || lowClass == "script_object" ) &&
				( ContainsAny( lowTarget, { "forcefield", "ff_" } ) ||
				  ContainsAny( lowModel, { "forcefield", "ff_" } ) );
			if ( isForcefieldDoor )
			{
				forcefieldDoorPositions.push_back( pos );
			}

			// Skip scripted puzzle/holodeck/camera/non-physical utility entities so we never hijack them.
			const bool isExcludedUtility =
				ent->inheritsFrom( "PuzzleObject" ) ||
				ent->inheritsFrom( "HolodeckTerminal" ) ||
				ent->inheritsFrom( "TriggerHurt" ) ||
				ent->inheritsFrom( "TriggerOnce" ) ||
				ent->inheritsFrom( "TriggerMultiple" ) ||
				ent->inheritsFrom( "TriggerRelay" ) ||
				ent->inheritsFrom( "Camera" ) ||
				ent->inheritsFrom( "PathNode" ) ||
				ent->inheritsFrom( "SplinePath" ) ||
				ContainsAny( lowTarget, { "puzzle" } ) ||
				ContainsAny( lowModel, { "puzzle" } );
			const bool hasPhysicalBacking =
				ent->model.length() > 0 ||
				ent->inheritsFrom( "Dispenser" ) ||
				ent->inheritsFrom( "EpsTerminal" ) ||
				ent->inheritsFrom( "GravityGenerator" ) ||
				ent->inheritsFrom( "TriggerUse" ) ||
				ent->inheritsFrom( "UseObject" );

			if ( !isExcludedUtility && hasPhysicalBacking )
			{
				if ( ent->inheritsFrom( "Dispenser" ) ||
					 ContainsAny( lowTarget, { "replicator", "food", "dispenser" } ) ||
					 ContainsAny( lowModel, { "replicator", "dispenser" } ) )
				{
					replicatorPropCandidates.push_back( { ent->entnum, pos } );
				}
				else if ( !ent->isSubclassOf( Door ) &&
						  ( ContainsAny( lowTarget, { "alert", "redalert", "yellowalert", "bridge_console", "ops_console", "tac_console" } ) ||
							ContainsAny( lowModel, { "alert" } ) ) )
				{
					alertPropCandidates.push_back( { ent->entnum, pos } );
				}
				else if ( !ent->isSubclassOf( Door ) && !isForcefieldDoor &&
						  ( ContainsAny( lowTarget, { "forcefield", "ff_switch", "ff_panel", "ff_control", "field_panel", "sec_panel" } ) ||
							ContainsAny( lowModel, { "ff_panel", "forcefield_panel" } ) ) )
				{
					forcefieldSwitchCandidates.push_back( { ent->entnum, pos } );
				}
				else if ( ent->inheritsFrom( "GravityGenerator" ) ||
						  ( !ent->isSubclassOf( Door ) &&
							( ContainsAny( lowTarget, { "grav", "gravity" } ) ||
							  ContainsAny( lowModel, { "grav", "gravity" } ) ) ) )
				{
					gravSwitchCandidates.push_back( { ent->entnum, pos } );
				}
				else if ( !ent->isSubclassOf( Door ) &&
						  ( ContainsAny( lowTarget, { "lighting", "light_switch", "lightswitch", "blackout", "dimmer" } ) ||
							ContainsAny( lowModel, { "lightswitch", "light_panel" } ) ) )
				{
					lightSwitchCandidates.push_back( { ent->entnum, pos } );
				}
				else if ( !ent->isSubclassOf( Door ) &&
						  ( ent->inheritsFrom( "EpsTerminal" ) ||
							ContainsAny( lowTarget, { "lcars", "console", "panel", "terminal", "kiosk" } ) ||
							ContainsAny( lowModel, { "lcars", "console", "panel", "terminal", "kiosk" } ) ) )
				{
					lcarsPropCandidates.push_back( { ent->entnum, pos } );
				}
				else if ( !ent->isSubclassOf( Door ) && ent->model.length() > 0 &&
						  ( ContainsAny( lowTarget, { "cryo", "coolant", "pipe", "jefferies", "tank" } ) ||
							ContainsAny( lowModel, { "pipe", "coolant", "cryo", "tank", "canister" } ) ) )
				{
					cryoPropCandidates.push_back( { ent->entnum, pos } );
				}
				else if ( !ent->isSubclassOf( Door ) && ent->model.length() > 0 &&
						  ( ContainsAny( lowTarget, { "plasma", "coil", "relay", "conduit", "eps", "manifold" } ) ||
							ContainsAny( lowModel, { "plasma", "coil", "relay", "conduit", "manifold" } ) ) )
				{
					plasmaPropCandidates.push_back( { ent->entnum, pos } );
				}
			}

			if ( ent->inheritsFrom( "StationaryVehicle" ) ||
				 ContainsAny( lowTarget, { "turret", "sentry", "autogun", "auto_gun" } ) ||
				 ContainsAny( lowModel, { "turret", "sentry", "autogun", "auto_gun" } ) )
			{
				if ( !ent->isSubclassOf( Door ) && !isExcludedUtility )
				{
					turretCandidates.push_back( { ent->entnum, pos } );
				}
			}
		}

		if ( activeSpec_.enableZeroG )
		{
			if ( ContainsAny( lowTarget, { "exterior", "hull", "airlock", "zerog", "m6-exterior", "stitch_map_" } ) ||
				 ContainsAny( lowModel, { "exterior", "hull", "airlock" } ) ||
				 lowClass == "info_player_start" )
			{
				exteriorCandidates.push_back( pos );
			}
			if ( ContainsAny( lowTarget, { "window", "glass", "viewport", "hullbreach" } ) ||
				 ContainsAny( lowModel, { "window", "glass", "viewport" } ) )
			{
				windowCandidates.push_back( { ent->entnum, pos } );
			}
		}

		if ( !ent->isSubclassOf( Actor ) )
		{
			continue;
		}
		Actor* actor = static_cast<Actor*>( ent );
		const char* modelName = actor->model.c_str();
		const char* targetName = actor->TargetName();

		// ACT-01: infer canonical species facial profiles (e.g. Vulcan brow on Tuvok/Vorik).
		const uint32_t fFlags =
			ActorActingManager::InferFacialProfileFlags( modelName ) |
			ActorActingManager::InferFacialProfileFlags( targetName );
		if ( fFlags != FACIAL_PROFILE_NONE )
		{
			acting.SetFacialProfileFlags( actor->entnum, fFlags );
		}

		// Hub ambient Starfleet crew poses (ConsoleWork / PaddHold / AtEase).
		if ( activeSpec_.isHub && actor->actortype != IS_ENEMY )
		{
			const int phase = actor->entnum % 3;
			acting.SetActingPose( actor->entnum,
				( phase == 0 ) ? ActingPoseKind::ConsoleWork :
				( phase == 1 ) ? ActingPoseKind::PaddHold : ActingPoseKind::AtEase );
		}

		// SQUAD-01: bind up to 3 living Hazard Team teammates into the Republic Commando roster.
		if ( activeSpec_.enableSquadRoster && actor->actortype == IS_TEAMMATE &&
			 assignedSquadSlots < kMaxSquadMembers )
		{
			const char* label = ( targetName && targetName[0] ) ? targetName : modelName;
			squad.AssignRosterMember( assignedSquadSlots++, actor->entnum, label );
		}

		// CLOAK-01: register Romulan scouts / infiltrators on Romulan Finale.
		if ( activeSpec_.enableRomulanCloak && actor->actortype == IS_ENEMY )
		{
			if ( ContainsAny( lowModel, { "romulan", "infiltrator", "stalker", "sniper" } ) )
			{
				cloak.SetCloaked( actor->entnum, true );
			}
		}

		if ( activeSpec_.enableBorgAdaptation && actor->actortype == IS_ENEMY && actor->IsBorgActor() )
		{
			borgActorPositions.push_back( actor->origin );
		}

		if ( actor->actortype == IS_ENEMY && !actor->deadflag &&
			 ( ContainsAny( lowModel, { "turret", "sentry", "autogun", "auto_gun", "defense_gun" } ) ||
			   ContainsAny( lowTarget, { "turret", "sentry", "autogun", "auto_gun" } ) ||
			   ContainsAny( lowClass, { "turret" } ) ) )
		{
			turretCandidates.push_back( { actor->entnum, pos } );
		}
	}

	// Pass 2: build real non-overlapping ShipDeckGraph sectors from actual spawned bounds.
	const bool allExempt = activeSpec_.isHub || activeSpec_.crisisMode == CrisisMode::Off;
	if ( worldBounds.valid )
	{
		constexpr float kPad = 512.0f;
		deck.Reset();
		if ( stitchBounds.size() >= 2u )
		{
			int nextId = 0;
			int nonExemptCount = 0;
			for ( const auto& kv : stitchBounds )
			{
				if ( !kv.second.valid )
				{
					continue;
				}
				float mn[3], mx[3];
				for ( int k = 0; k < 3; ++k )
				{
					mn[k] = kv.second.mins[k] - kPad;
					mx[k] = kv.second.maxs[k] + kPad;
				}
				const bool isBridgeSec = ( kv.first == bridgeStitchSec );
				const bool exempt = allExempt || ( activeSpec_.bridgeCrisisExempt && isBridgeSec );
				deck.RegisterSector( nextId, mn, mx, kv.first, exempt );
				if ( !exempt )
				{
					++nonExemptCount;
				}
				if ( nextId > 0 )
				{
					deck.ConnectSectors( nextId - 1, nextId );
				}
				++nextId;
			}
			if ( !allExempt && nonExemptCount == 0 && nextId > 0 )
			{
				deck.SetSectorCrisisExempt( nextId - 1, false );
			}
		}
		else
		{
			float mn[3], mx[3];
			for ( int k = 0; k < 3; ++k )
			{
				mn[k] = worldBounds.mins[k] - kPad;
				mx[k] = worldBounds.maxs[k] + kPad;
			}
			const float spanX = mx[0] - mn[0];
			const float spanY = mx[1] - mn[1];
			const float spanZ = mx[2] - mn[2];
			const int splitAxis = ( spanZ >= 768.0f ) ? 2 : ( ( spanX >= spanY ) ? 0 : 1 );
			const int numBands = allExempt ? ( ( spanZ >= 768.0f ) ? 2 : 1 ) : 3;
			const float step = ( mx[splitAxis] - mn[splitAxis] ) / static_cast<float>( numBands );
			int bridgeBand = 0;
			if ( hasBridgeStart && step > 1.0f )
			{
				bridgeBand = std::clamp(
					static_cast<int>( ( bridgePos[splitAxis] - mn[splitAxis] ) / step ),
					0, numBands - 1 );
			}
			for ( int b = 0; b < numBands; ++b )
			{
				float bMin[3] = { mn[0], mn[1], mn[2] };
				float bMax[3] = { mx[0], mx[1], mx[2] };
				bMin[splitAxis] = mn[splitAxis] + step * static_cast<float>( b );
				bMax[splitAxis] = ( b + 1 == numBands ) ? mx[splitAxis] : ( mn[splitAxis] + step * static_cast<float>( b + 1 ) );
				const bool exempt = allExempt || ( activeSpec_.bridgeCrisisExempt && numBands >= 2 && b == bridgeBand );
				deck.RegisterSector( b, bMin, bMax, b, exempt );
				if ( b > 0 )
				{
					deck.ConnectSectors( b - 1, b );
				}
			}
		}

		for ( const HullBreachState& w : hb.GetWindows() )
		{
			deck.AttachBreach( deck.FindSectorAtPoint( w.origin ), w.id );
		}
	}

	// Pass 2B (INT-01): bind ONLY real spawned world entities (entNum >= 0) as interactive
	// deck nodes. Never register unbacked entNum = -1 floating phantom nodes in live worlds.
	deck.SetForcefieldToggleCallback( &ForwardForcefieldToggleToDoors );
	{
		std::vector<int> boundEnts;
		auto AlreadyBound = [&]( int entNum ) -> bool {
			return std::find( boundEnts.begin(), boundEnts.end(), entNum ) != boundEnts.end();
		};
		auto NearestForcefieldTarget = [&]( const Vector& p, Vector& outTarget ) -> bool {
			float bestDistSq = 768.0f * 768.0f;
			bool found = false;
			for ( const Vector& ffPos : forcefieldDoorPositions )
			{
				const float d2 = ( ffPos - p ).lengthSquared();
				if ( d2 > 4.0f && d2 < bestDistSq )
				{
					bestDistSq = d2;
					outTarget = ffPos;
					found = true;
				}
			}
			return found;
		};
		auto RegisterWorldNode = [&]( DeckInteractiveKind kind,
									  int sectorId,
									  int entNum,
									  const Vector& p,
									  const Vector& targetWorldPos,
									  float hp ) {
			if ( entNum < 0 || AlreadyBound( entNum ) )
			{
				return;
			}
			boundEnts.push_back( entNum );
			DeckInteractiveNode n{};
			n.kind = kind;
			n.sectorId = sectorId;
			n.entNum = entNum;
			n.origin[0] = p.x;
			n.origin[1] = p.y;
			n.origin[2] = p.z;
			n.targetOrigin[0] = targetWorldPos.x;
			n.targetOrigin[1] = targetWorldPos.y;
			n.targetOrigin[2] = targetWorldPos.z;
			n.hasTargetOrigin = true;
			n.health = hp;
			n.maxHealth = hp;
			deck.RegisterInteractiveNode( n );
		};

		int alertCount = 0;
		int repCount = 0;
		int ffCount = 0;
		int lightCount = 0;
		int gravCount = 0;
		int cryoCount = 0;
		int plasmaCount = 0;

		for ( const auto& item : replicatorPropCandidates )
		{
			if ( repCount >= 6 ) break;
			const float p[3] = { item.second.x, item.second.y, item.second.z };
			RegisterWorldNode( DeckInteractiveKind::Replicator, deck.FindSectorAtPoint( p ), item.first,
							   item.second, item.second + Vector( 0.0f, 0.0f, 64.0f ), 100.0f );
			++repCount;
		}
		for ( const auto& item : alertPropCandidates )
		{
			if ( alertCount >= 4 ) break;
			const float p[3] = { item.second.x, item.second.y, item.second.z };
			RegisterWorldNode( DeckInteractiveKind::LcarsAlertTerminal, deck.FindSectorAtPoint( p ), item.first,
							   item.second, item.second + Vector( 0.0f, 0.0f, 80.0f ), 100.0f );
			++alertCount;
		}
		for ( const auto& item : forcefieldSwitchCandidates )
		{
			if ( ffCount >= 6 ) break;
			const float p[3] = { item.second.x, item.second.y, item.second.z };
			Vector targetPos = item.second + Vector( 72.0f, 0.0f, 0.0f );
			NearestForcefieldTarget( item.second, targetPos );
			RegisterWorldNode( DeckInteractiveKind::LcarsForcefield, deck.FindSectorAtPoint( p ), item.first,
							   item.second, targetPos, 100.0f );
			++ffCount;
		}
		for ( const auto& item : lightSwitchCandidates )
		{
			if ( lightCount >= 6 ) break;
			const float p[3] = { item.second.x, item.second.y, item.second.z };
			RegisterWorldNode( DeckInteractiveKind::LcarsLighting, deck.FindSectorAtPoint( p ), item.first,
							   item.second, item.second + Vector( 0.0f, 0.0f, 96.0f ), 100.0f );
			++lightCount;
		}
		for ( const auto& item : gravSwitchCandidates )
		{
			if ( gravCount >= 6 ) break;
			const float p[3] = { item.second.x, item.second.y, item.second.z };
			RegisterWorldNode( DeckInteractiveKind::LcarsGravity, deck.FindSectorAtPoint( p ), item.first,
							   item.second, item.second + Vector( 0.0f, 0.0f, -48.0f ), 100.0f );
			++gravCount;
		}
		for ( const auto& item : lcarsPropCandidates )
		{
			const float p[3] = { item.second.x, item.second.y, item.second.z };
			const int sid = deck.FindSectorAtPoint( p );
			Vector nearFfTarget;
			if ( ffCount < 6 && NearestForcefieldTarget( item.second, nearFfTarget ) )
			{
				RegisterWorldNode( DeckInteractiveKind::LcarsForcefield, sid, item.first,
								   item.second, nearFfTarget, 100.0f );
				++ffCount;
			}
			else if ( alertCount < 2 )
			{
				RegisterWorldNode( DeckInteractiveKind::LcarsAlertTerminal, sid, item.first,
								   item.second, item.second + Vector( 0.0f, 0.0f, 80.0f ), 100.0f );
				++alertCount;
			}
			else if ( ffCount < 4 && !forcefieldDoorPositions.empty() )
			{
				RegisterWorldNode( DeckInteractiveKind::LcarsForcefield, sid, item.first,
								   item.second, item.second + Vector( 72.0f, 0.0f, 0.0f ), 100.0f );
				++ffCount;
			}
			else if ( lightCount < 4 )
			{
				RegisterWorldNode( DeckInteractiveKind::LcarsLighting, sid, item.first,
								   item.second, item.second + Vector( 0.0f, 0.0f, 96.0f ), 100.0f );
				++lightCount;
			}
			else if ( gravCount < 4 )
			{
				RegisterWorldNode( DeckInteractiveKind::LcarsGravity, sid, item.first,
								   item.second, item.second + Vector( 0.0f, 0.0f, -48.0f ), 100.0f );
				++gravCount;
			}
		}
		for ( const auto& item : cryoPropCandidates )
		{
			if ( cryoCount >= 6 ) break;
			const float p[3] = { item.second.x, item.second.y, item.second.z };
			RegisterWorldNode( DeckInteractiveKind::CryoPipe, deck.FindSectorAtPoint( p ), item.first,
							   item.second, item.second + Vector( 0.0f, 64.0f, 0.0f ), 45.0f );
			++cryoCount;
		}
		for ( const auto& item : plasmaPropCandidates )
		{
			if ( plasmaCount >= 6 ) break;
			const float p[3] = { item.second.x, item.second.y, item.second.z };
			RegisterWorldNode( DeckInteractiveKind::PlasmaCoil, deck.FindSectorAtPoint( p ), item.first,
							   item.second, item.second + Vector( 0.0f, 72.0f, 0.0f ), 55.0f );
			++plasmaCount;
		}
		for ( const auto& item : turretCandidates )
		{
			const float p[3] = { item.second.x, item.second.y, item.second.z };
			deck.RegisterTurretNode( item.first, p, deck.FindSectorAtPoint( p ) );
		}
	}

	// Pass 3: spawn up to 3 real shootable BorgAlcove entities near Borg clusters.
	if ( activeSpec_.enableBorgAdaptation && existingAlcoveCount < 3 )
	{
		static const char* kAlcoveModels[] = {
			"models/enviro/borg-sphere_alcove_alcove-sides.tik",
			"models/enviro/borg-sphere_distnode_distnode.tik"
		};
		const char* alcoveModel = nullptr;
		for ( const char* cand : kAlcoveModels )
		{
			if ( gi.FS_ReadFile( cand, nullptr, qtrue ) > 0 )
			{
				alcoveModel = cand;
				break;
			}
		}

		std::vector<Vector> placed;
		auto TrySpawnAlcoveAt = [&]( const Vector& rawPos, bool offsetFromActor ) {
			if ( existingAlcoveCount >= 3 )
			{
				return;
			}
			for ( const Vector& prev : placed )
			{
				if ( ( prev - rawPos ).lengthSquared() < 320.0f * 320.0f )
				{
					return;
				}
			}
			Vector spawnPos = rawPos;
			if ( offsetFromActor )
			{
				const Vector start = rawPos + Vector( 0.0f, 0.0f, 32.0f );
				const Vector dirs[4] = {
					Vector( 72.0f, 0.0f, 0.0f ), Vector( -72.0f, 0.0f, 0.0f ),
					Vector( 0.0f, 72.0f, 0.0f ), Vector( 0.0f, -72.0f, 0.0f )
				};
				for ( const Vector& d : dirs )
				{
					const trace_t tr = G_Trace( start, vec_zero, vec_zero, start + d, nullptr, MASK_SOLID, false, "Camp::BorgAlcove" );
					if ( tr.fraction > 0.75f )
					{
						const Vector dropStart( tr.endpos );
						const trace_t floorTr = G_Trace( dropStart, vec_zero, vec_zero, dropStart - Vector( 0.0f, 0.0f, 128.0f ), nullptr, MASK_SOLID, false, "Camp::BorgAlcoveFloor" );
						spawnPos = Vector( floorTr.endpos );
						break;
					}
				}
			}
			BorgAlcove* alcove = new BorgAlcove;
			if ( alcoveModel )
			{
				alcove->setModel( alcoveModel );
			}
			alcove->setOrigin( spawnPos );
			alcove->setSolidType( SOLID_BBOX );
			alcove->setContents( CONTENTS_SOLID | CONTENTS_BODY );
			alcove->setSize( Vector( -24.0f, -24.0f, 0.0f ), Vector( 24.0f, 24.0f, 96.0f ) );
			const float org[3] = { spawnPos.x, spawnPos.y, spawnPos.z };
			BorgAlcoveRegistry::Get().Register( alcove->entnum, org );
			placed.push_back( spawnPos );
			++existingAlcoveCount;
		};

		for ( const Vector& p : borgPropPositions )
		{
			TrySpawnAlcoveAt( p, false );
		}
		for ( const Vector& p : borgActorPositions )
		{
			TrySpawnAlcoveAt( p, true );
		}
	}

	// Pass 4: real bounded Zero-G exterior zones and intact HullBreach windows on Zero-G Siege maps.
	if ( activeSpec_.enableZeroG )
	{
		std::vector<Vector> zeroGAnchors;
		int addedZones = 0;
		for ( const Vector& cand : exteriorCandidates )
		{
			if ( addedZones >= 4 )
			{
				break;
			}
			const float cPos[3] = { cand.x, cand.y, cand.z };
			const ShipSectorState* sec = deck.FindSector( deck.FindSectorAtPoint( cPos ) );
			if ( sec && sec->crisisExempt )
			{
				continue;
			}
			bool tooClose = false;
			for ( const Vector& prev : zeroGAnchors )
			{
				if ( ( prev - cand ).lengthSquared() < 1024.0f * 1024.0f )
				{
					tooClose = true;
					break;
				}
			}
			if ( tooClose )
			{
				continue;
			}
			const Vector skyStart = cand + Vector( 0.0f, 0.0f, 32.0f );
			const trace_t skyTr = G_Trace( skyStart, vec_zero, vec_zero, skyStart + Vector( 0.0f, 0.0f, 2048.0f ), nullptr, MASK_SOLID, false, "Camp::ZeroGSky" );
			if ( ( skyTr.surfaceFlags & SURF_SKY ) == 0 )
			{
				continue;
			}
			const float zMin[3] = { cand.x - 768.0f, cand.y - 768.0f, cand.z - 512.0f };
			const float zMax[3] = { cand.x + 768.0f, cand.y + 768.0f, cand.z + 512.0f };
			zg.RegisterZone( 6000 + addedZones, zMin, zMax, false, true, true );
			zeroGAnchors.push_back( cand );
			++addedZones;
		}
		if ( addedZones == 0 && existingZeroGZoneCount == 0 )
		{
			for ( auto it = deck.GetSectors().rbegin(); it != deck.GetSectors().rend(); ++it )
			{
				if ( !it->crisisExempt && it->hasBounds )
				{
					zg.RegisterZone( 6000, it->mins, it->maxs, false, false, true );
					break;
				}
			}
		}

		int registeredWindows = static_cast<int>( hb.GetWindows().size() );
		for ( const auto& wc : windowCandidates )
		{
			if ( registeredWindows >= 6 )
			{
				break;
			}
			const float wPos[3] = { wc.second.x, wc.second.y, wc.second.z };
			const int sid = deck.FindSectorAtPoint( wPos );
			const ShipSectorState* sec = deck.FindSector( sid );
			if ( sec && sec->crisisExempt )
			{
				continue;
			}
			hb.RegisterWindow( wc.first, wPos, 100.0f );
			deck.AttachBreach( sid, wc.first );
			++registeredWindows;
		}
		if ( registeredWindows < 4 )
		{
			constexpr float kDirs[4][2] = { { 1.0f, 0.0f }, { -1.0f, 0.0f }, { 0.0f, 1.0f }, { 0.0f, -1.0f } };
			int synthIdx = 0;
			for ( const ShipSectorState& sec : deck.GetSectors() )
			{
				if ( registeredWindows >= 6 )
				{
					break;
				}
				if ( sec.crisisExempt || !sec.hasBounds )
				{
					continue;
				}
				const Vector center(
					0.5f * ( sec.mins[0] + sec.maxs[0] ),
					0.5f * ( sec.mins[1] + sec.maxs[1] ),
					0.5f * ( sec.mins[2] + sec.maxs[2] ) );
				for ( int d = 0; d < 4 && registeredWindows < 6; ++d )
				{
					const Vector end = center + Vector( kDirs[d][0] * 1024.0f, kDirs[d][1] * 1024.0f, 0.0f );
					const trace_t tr = G_Trace( center, vec_zero, vec_zero, end, nullptr, MASK_SOLID, false, "Camp::HullWindow" );
					if ( tr.fraction < 1.0f && tr.fraction > 0.1f && std::fabs( tr.plane.normal[2] ) < 0.5f )
					{
						const int winId = 7100 + synthIdx++;
						const float wPos[3] = {
							tr.endpos[0] + tr.plane.normal[0] * 8.0f,
							tr.endpos[1] + tr.plane.normal[1] * 8.0f,
							tr.endpos[2] + tr.plane.normal[2] * 8.0f
						};
						hb.RegisterWindow( winId, wPos, 100.0f );
						deck.AttachBreach( sec.sectorId, winId );
						++registeredWindows;
						break;
					}
				}
			}
		}
	}

	// Pass 5: Wave B2 world auto-population hooks (exact pinned zero-arg signatures).
	hz_sim::UnifiedAiSystem::Get().AutoPopulateFromWorld();
	hz_sim::FocusInteractableManager::Get().AutoPopulateFromWorld();
	hz_sim::ActorActingManager::Get().AutoBindHubHandIk();
	HookWorldTraceCallbacks();
#endif
}

void CampaignMechanicsManager::HookWorldTraceCallbacks()
{
#ifdef HAZARD_SIM_MODULE
	WeaponOverheatSystem::Get().SetTraceCallback(
		[]( const float start[3], const float end[3], float radius, ThermalCoreTraceHit& out )
		{
			const Vector mins( -radius, -radius, -radius );
			const Vector maxs( radius, radius, radius );
			const trace_t tr = G_Trace( Vector( start[0], start[1], start[2] ), mins, maxs,
										Vector( end[0], end[1], end[2] ), nullptr, MASK_SOLID, false, "Sim::ThermalCore" );
			out.hit = ( tr.fraction < 1.0f || tr.startsolid != qfalse );
			out.fraction = tr.fraction;
			out.endPos[0] = tr.endpos[0];
			out.endPos[1] = tr.endpos[1];
			out.endPos[2] = tr.endpos[2];
			out.normal[0] = tr.plane.normal[0];
			out.normal[1] = tr.plane.normal[1];
			out.normal[2] = tr.plane.normal[2];
		} );
	TransporterEnhancerManager::Get().SetTraceCallback(
		[]( const float start[3], const float end[3], const float mins[3], const float maxs[3], TransporterTraceHit& out )
		{
			const trace_t tr = G_Trace( Vector( start[0], start[1], start[2] ),
										Vector( mins[0], mins[1], mins[2] ),
										Vector( maxs[0], maxs[1], maxs[2] ),
										Vector( end[0], end[1], end[2] ),
										GetPlayer( 0 ), MASK_PLAYERSOLID, false, "Sim::Transporter" );
			out.hit = ( tr.fraction < 1.0f );
			out.startSolid = ( tr.startsolid != qfalse || tr.allsolid != qfalse );
			out.fraction = tr.fraction;
			out.endPos[0] = tr.endpos[0];
			out.endPos[1] = tr.endpos[1];
			out.endPos[2] = tr.endpos[2];
			out.normal[0] = tr.plane.normal[0];
			out.normal[1] = tr.plane.normal[1];
			out.normal[2] = tr.plane.normal[2];
		} );
#endif
}

void CampaignMechanicsManager::TickWorldPillarSystems( float dtSec, int levelTimeMs )
{
#ifdef HAZARD_SIM_MODULE
	const float nowSec = static_cast<float>( levelTimeMs ) * 0.001f;
	auto& deck = ShipDeckGraph::Get();
	deck.TickInteractiveNodes( dtSec, nowSec );
	auto& trans = TransporterEnhancerManager::Get();
	trans.TickTacticalTransports( dtSec, nowSec );
	CombatHitPipeline::Get().TickComboPrimers( nowSec );

	bool nearCryoOrRep = false;
	Player* pl = GetPlayer( 0 );
	if ( pl )
	{
		const float pOrg[3] = { pl->origin.x, pl->origin.y, pl->origin.z };
		const int secId = deck.FindSectorAtPoint( pOrg );
		const auto alertFx = deck.GetSectorAlertEffects( secId );
		UnifiedAiSystem::Get().SetGlobalVisionRangeMult( alertFx.aiVisionRangeMult );
		nearCryoOrRep = deck.IsNearCryoOrReplicator( pOrg );
		if ( deck.IsPointInCryoCloud( pOrg ) )
		{
			Weapon* w = pl->GetActiveWeapon( WEAPON_DUAL );
			if ( !w ) w = pl->GetActiveWeapon( WEAPON_RIGHT );
			if ( !w ) w = pl->GetActiveWeapon( WEAPON_LEFT );
			if ( w )
			{
				auto& ts = w->GetThermalStateMutable();
				ts.heat = 0.0f;
				ts.phase = ThermalPhase::Nominal;
				ts.ventProgress = 0.0f;
				ts.overloadLocked = false;
			}
		}

		// SIM-01: Active supply crate pickup in world space (health, armor, active cool / ammo refill).
		SupplyCratePickupResult crateRes{};
		if ( trans.TryPickupSupplyCrate( pOrg, TransporterEnhancerManager::kSupplyCratePickupRadius, crateRes ) && crateRes.pickedUp )
		{
			if ( crateRes.healthBonus > 0.0f )
				pl->health = std::min( pl->max_health, pl->health + crateRes.healthBonus );
			if ( crateRes.armorBonus > 0.0f )
				pl->SetArmorValue( std::min( 100, pl->GetArmorValue() + static_cast<int>( crateRes.armorBonus ) ) );
			if ( crateRes.ammoRefillFrac > 0.0f )
			{
				Weapon* w = pl->GetActiveWeapon( WEAPON_DUAL );
				if ( !w ) w = pl->GetActiveWeapon( WEAPON_RIGHT );
				if ( !w ) w = pl->GetActiveWeapon( WEAPON_LEFT );
				if ( w )
				{
					auto& ts = w->GetThermalStateMutable();
					ts.heat = std::max( 0.0f, ts.heat - crateRes.ammoRefillFrac );
					ts.phase = ThermalPhase::Nominal;
					ts.overloadLocked = false;
				}
			}
		}
	}

	// SIM-01: Tactical Auto-Turret live target acquisition, LOS trace, beam VFX, and real damage.
	if ( trans.GetTacticalTurret().active )
	{
		const auto& tur = trans.GetTacticalTurret();
		const Vector turEye( tur.pos[0], tur.pos[1], tur.pos[2] + 28.0f );
		Actor* bestEnemy = nullptr;
		float bestDistSq = 640.0f * 640.0f;
		for ( int i = 1; i < globals.num_entities; ++i )
		{
			gentity_t* ge = &g_entities[i];
			if ( !ge->inuse || !ge->entity || !ge->entity->isSubclassOf( Actor ) )
				continue;
			Actor* a = static_cast<Actor*>( ge->entity );
			if ( a->deadflag != DEAD_NO || a->health <= 0.0f || a->actortype != IS_ENEMY )
				continue;
			const Vector aimPt = a->origin + Vector( 0.0f, 0.0f, 36.0f );
			const float dSq = ( aimPt - turEye ).lengthSquared();
			if ( dSq >= bestDistSq )
				continue;
			const trace_t los = G_Trace( turEye, vec_zero, vec_zero, aimPt, nullptr, MASK_OPAQUE, false, "Sim::TactTurretLOS" );
			if ( los.fraction < 0.95f && los.ent != ge )
				continue;
			bestDistSq = dSq;
			bestEnemy = a;
		}
		if ( bestEnemy )
		{
			const float tPos[3] = { bestEnemy->origin.x, bestEnemy->origin.y, bestEnemy->origin.z + 36.0f };
			TacticalTurretShot shot{};
			if ( trans.TryFireTacticalTurret( nowSec, bestEnemy->entnum, tPos, shot ) )
			{
				Entity* attacker = pl ? static_cast<Entity*>( pl ) : static_cast<Entity*>( bestEnemy );
				Vector dir( shot.to[0] - shot.from[0], shot.to[1] - shot.from[1], shot.to[2] - shot.from[2] );
				if ( dir.lengthSquared() > 1e-4f )
					dir.normalize();
				bestEnemy->Damage( attacker, attacker, shot.damage, Vector( tPos[0], tPos[1], tPos[2] ), dir, dir, 40, 0, MOD_PHASER );
				FuncBeam* beam = CreateBeam( nullptr, "beamshader", Vector( shot.from[0], shot.from[1], shot.from[2] + 28.0f ),
											 Vector( tPos[0], tPos[1], tPos[2] ), 1, 1.0f, 0.16f, 0.0f );
				if ( beam )
				{
					Event* colorEv = new Event( "color" );
					colorEv->AddVector( Vector( 0.25f, 0.85f, 1.0f ) );
					beam->ProcessEvent( colorEv );
				}
			}
		}
	}

	// SIM-01 / COMB-01: Step active Thermal Cores with real G_Trace LOS & hostile-only blast.
	std::vector<ThermalCoreDetonation> coreDets;
	WeaponOverheatSystem::Get().TickThermalCores( dtSec, nearCryoOrRep, coreDets );
	for ( const auto& det : coreDets )
	{
		const float radSq = det.radius * det.radius;
		const Vector detOrg( det.pos[0], det.pos[1], det.pos[2] );
		for ( int i = 1; i < globals.num_entities; ++i )
		{
			gentity_t* ge = &g_entities[i];
			if ( !ge->inuse || !ge->entity )
				continue;
			if ( ge->entity->isSubclassOf( Actor ) )
			{
				const Actor* a = static_cast<const Actor*>( ge->entity );
				if ( a->actortype == IS_TEAMMATE || a->actortype == IS_FRIEND || a->actortype == IS_CIVILIAN )
					continue;
			}
			const float dx = ge->s.origin[0] - det.pos[0];
			const float dy = ge->s.origin[1] - det.pos[1];
			const float dz = ge->s.origin[2] - det.pos[2];
			const float dSq = dx * dx + dy * dy + dz * dz;
			if ( dSq > radSq )
				continue;
			const Vector tPt( ge->s.origin[0], ge->s.origin[1], ge->s.origin[2] + 24.0f );
			const trace_t los = G_Trace( detOrg, vec_zero, vec_zero, tPt, nullptr, MASK_OPAQUE, false, "Sim::CoreBlastLOS" );
			if ( los.fraction < 0.92f && los.ent != ge )
				continue;
			if ( det.breaksBorgAdaptation )
				BorgAdaptationManager::Get().BreakDroneAdaptation( i, 12.0f );
			const float dist = std::sqrt( dSq );
			const float falloff = 1.0f - std::clamp( dist / std::max( 1.0f, det.radius ), 0.0f, 1.0f );
			const float dmg = det.damage * ( 0.35f + 0.65f * falloff );
			Vector dir = ( dist > 1e-3f ) ? Vector( dx / dist, dy / dist, dz / dist ) : Vector( 0.0f, 0.0f, 1.0f );
			Entity* attacker = pl ? static_cast<Entity*>( pl ) : ge->entity;
			ge->entity->Damage( attacker, attacker, dmg, detOrg, dir, dir,
								static_cast<int>( 220.0f * falloff ), 0, MOD_EXPLOSION );
		}
		if ( det.detonatesConsoles )
		{
			DmgCascadeManager::Get().TriggerExplosion( det.pos, det.radius, levelTimeMs );
			std::vector<DeckNodeDamageResult> nodeDets;
			deck.DamageInteractiveNodesNear( det.pos, det.radius, det.damage, true, nowSec, nodeDets );
		}
	}
#else
	(void)dtSec;
	(void)levelTimeMs;
#endif
}

} // namespace hz_sim
