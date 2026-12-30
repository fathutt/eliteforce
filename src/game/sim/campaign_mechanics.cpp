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
#include "squad_command.h"
#include "transporter_enhancer.h"
#include "zerog_system.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "actor.h"
#include "sim_utils.h"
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
	auto& deck = ShipDeckGraph::Get();
	deck.Reset();
	const float sec0Min[3] = { -16384.0f, -16384.0f, -4096.0f };
	const float sec0Max[3] = {  16384.0f,  16384.0f,  4096.0f };
	deck.RegisterSector( 0, sec0Min, sec0Max, 0, activeSpec_.isHub || activeSpec_.crisisMode == CrisisMode::Off );
	if ( activeSpec_.crisisMode != CrisisMode::Off )
	{
		const float sec1Min[3] = { -16384.0f, -16384.0f, -4096.0f };
		const float sec1Max[3] = {  16384.0f,  16384.0f,  4096.0f };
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

	// 3. Borg adaptation baseline & alcove registry (BORG-01).
	if ( activeSpec_.enableBorgAdaptation )
	{
		BorgAdaptationManager::Get().Reset();
		const float alcoveA[3] = { 256.0f, 0.0f, 0.0f };
		BorgAlcoveRegistry::Get().Register( 9001, alcoveA );
	}

	// 4. Hub schedule & Holodeck readiness on USS Voyager / USS Enterprise-E.
	if ( activeSpec_.isHub )
	{
		HubScheduleManager::Get().LoadDefaultScript();
	}

	return activeSpec_;
}

void CampaignMechanicsManager::BindSpawnedWorldEntities()
{
#ifdef HAZARD_SIM_MODULE
	auto& acting = ActorActingManager::Get();
	auto& cloak = CloakSystemManager::Get();
	auto& squad = SquadCommandManager::Get();
	int assignedSquadSlots = 0;

	for ( int i = 1; i < globals.num_entities; ++i )
	{
		gentity_t* ge = &g_entities[i];
		if ( !ge->inuse || !ge->entity )
			continue;
		if ( !ge->entity->isSubclassOf( Actor ) )
			continue;
		Actor* actor = static_cast<Actor*>( ge->entity );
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
			const std::string lowM = NormalizeMapId( modelName );
			if ( ContainsAny( lowM, { "romulan", "infiltrator", "stalker", "sniper" } ) )
			{
				cloak.SetCloaked( actor->entnum, true );
			}
		}
	}
#endif
}

} // namespace hz_sim
