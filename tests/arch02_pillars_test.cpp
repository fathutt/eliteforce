/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/game/sim/ship_deck_graph.h"
#include "src/game/sim/combat_hit_pipeline.h"
#include "src/game/sim/focus_interactable.h"
#include "src/game/sim/borg_adapt.h"
#include "src/game/sim/squad_command.h"
#include "src/ui/rml/rml_hud_logic.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace
{

int gFails = 0;

void Check( bool cond, const char* msg )
{
	if ( !cond )
	{
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++gFails;
	}
}

void TestShipDeckGraphAndCrisisDirector()
{
	auto& deck = hz_sim::ShipDeckGraph::Get();
	deck.Reset();

	const float s1Min[3] = { 0.0f, 0.0f, 0.0f };
	const float s1Max[3] = { 512.0f, 512.0f, 256.0f };
	const float s2Min[3] = { 512.0f, 0.0f, 0.0f };
	const float s2Max[3] = { 1024.0f, 512.0f, 256.0f };
	deck.RegisterSector( 1, s1Min, s1Max, 0, false );
	deck.RegisterSector( 2, s2Min, s2Max, 1, true ); // CRISIS_EXEMPT
	deck.ConnectSectors( 1, 2 );

	const float pIn1[3] = { 256.0f, 256.0f, 64.0f };
	const float pIn2[3] = { 768.0f, 256.0f, 64.0f };
	Check( deck.FindSectorAtPoint( pIn1 ) == 1, "Sector 1 point lookup" );
	Check( deck.FindSectorAtPoint( pIn2 ) == 2, "Sector 2 point lookup" );

	// Hull impact drops integrity, pressure, and escalates alert.
	deck.ApplyHullImpact( 1, 65.0f, pIn1, 1000 );
	const auto* sec1 = deck.FindSector( 1 );
	Check( sec1 != nullptr && sec1->hullIntegrity < 40.0f, "Hull impact reduces integrity" );
	Check( sec1 != nullptr && sec1->alertLevel == hz_sim::DeckAlertLevel::RedAlert, "Hull impact triggers RedAlert" );

	// Global EPS blackout syncs to sectors.
	deck.SyncGlobalEpsToSectors( { 25, 25, 25, 25 }, true );
	Check( deck.GetAlertAtPoint( pIn1 ) == hz_sim::DeckAlertLevel::Blackout, "EPS blackout escalates deck alert" );
	deck.SyncGlobalEpsToSectors( { 25, 25, 25, 25 }, false );

	// Serialize/Deserialize deck roundtrip.
	std::vector<uint8_t> deckBlob;
	deck.SerializeState( deckBlob );
	deck.Reset();
	Check( deck.DeserializeState( deckBlob ), "ShipDeckGraph deserialize succeeds" );
	Check( deck.FindSector( 1 ) != nullptr && deck.FindSector( 1 )->hullIntegrity < 40.0f, "ShipDeckGraph integrity persisted" );
	Check( deck.FindSector( 2 ) != nullptr && deck.FindSector( 2 )->crisisExempt, "ShipDeckGraph crisisExempt persisted" );

	// CrisisDirector Off -> never dispatches.
	auto& dir = hz_sim::ShipCrisisDirector::Get();
	dir.Reset( 12345ULL );
	dir.SetMode( hz_sim::CrisisMode::Off );
	for ( int i = 0; i < 60; ++i )
		dir.Tick( 0.25f, i * 250, pIn1, false );
	Check( dir.GetTotalDispatchedCount() == 0, "CrisisMode::Off dispatches zero events" );

	// CrisisDirector Siege + scripted pause holds back crises until unpaused.
	dir.Reset( 77777ULL );
	dir.SetMode( hz_sim::CrisisMode::Siege );
	dir.SetPausedForScripted( true );
	for ( int i = 0; i < 40; ++i )
		dir.Tick( 0.25f, i * 250, pIn1, false );
	Check( dir.GetTotalDispatchedCount() == 0, "Scripted pause suppresses procedural crises" );

	// Unpause -> enters Telegraph [1.2..2.0s] -> dispatches crisis ONLY in non-exempt sector 1.
	dir.SetPausedForScripted( false );
	bool sawTelegraph = false;
	float seenTeleSec = 0.0f;
	for ( int i = 0; i < 120; ++i )
	{
		dir.Tick( 0.1f, i * 100, pIn1, true ); // forcefieldsBlockingMain = true
		if ( dir.GetPhase() == hz_sim::CrisisPhase::Telegraph && !sawTelegraph )
		{
			sawTelegraph = true;
			seenTeleSec = dir.GetTelegraph().remainingSec;
		}
	}
	Check( sawTelegraph, "CrisisDirector entered Telegraph phase" );
	Check( seenTeleSec >= 1.1f && seenTeleSec <= 2.1f, "Telegraph duration within 1.2..2.0s window" );
	std::vector<hz_sim::CrisisDispatchedEvent> evs;
	dir.PopDispatchedEvents( evs );
	Check( !evs.empty(), "CrisisDirector dispatched procedural crisis" );
	for ( const auto& ev : evs )
		Check( ev.sectorId == 1, "CRISIS_EXEMPT sector 2 never targeted" );

	// CrisisDirector deterministic replay + save/reload.
	std::vector<uint8_t> dirBlob;
	dir.SerializeState( dirBlob );
	const int prevCount = dir.GetTotalDispatchedCount();
	dir.Reset( 1ULL );
	Check( dir.DeserializeState( dirBlob ), "ShipCrisisDirector deserialize succeeds" );
	Check( dir.GetTotalDispatchedCount() == prevCount, "ShipCrisisDirector count persisted" );
}

void TestCombatHitPipeline()
{
	hz_sim::BorgAdaptationManager::Get().Reset();
	auto& pipe = hz_sim::CombatHitPipeline::Get();
	pipe.Reset();

	// Declarative .dfscript table override.
	const char* customScript =
		"material console_lcars {\n"
		"  damage_scale 1.5\n"
		"  console_cascade 1\n"
		"  spawn_debris 1\n"
		"}\n";
	Check( pipe.LoadMaterialTableFromText( customScript ), "LoadMaterialTableFromText parses .dfscript block" );
	Check( std::fabs( pipe.GetResponse( hz_sim::SurfaceMaterialKind::ConsoleLcars ).damageScale - 1.5f ) < 1e-3f,
		   "Custom console_lcars damage_scale applied" );

	// 1. LCARS console hit triggers console cascade & debris.
	hz_sim::DamageImpulse imp{};
	imp.baseDamage = 40.0f;
	imp.dir[0] = 1.0f;
	imp.channel = hz_sim::DamageChannel::Energy;
	imp.material = hz_sim::SurfaceMaterialKind::ConsoleLcars;
	const auto resConsole = pipe.Resolve( imp, 100 );
	Check( resConsole.triggeredConsoleCascade && resConsole.spawnDebris, "LCARS console triggers cascade and debris" );
	Check( std::fabs( resConsole.finalDamage - 60.0f ) < 0.1f, "LCARS damage scaled by table" );

	// 2. Cloaked target hit triggers decloak; 0g scales knockback unless mag-boots active.
	hz_sim::DamageImpulse impCloak{};
	impCloak.targetEntNum = 10;
	impCloak.baseDamage = 30.0f;
	impCloak.knockback = 100.0f;
	impCloak.dir[0] = 1.0f;
	impCloak.material = hz_sim::SurfaceMaterialKind::Flesh;
	impCloak.targetIsCloaked = true;
	impCloak.inZeroG = true;
	impCloak.targetHasMagBoots = false;
	const auto resFree = pipe.Resolve( impCloak, 200 );
	Check( resFree.triggeredDecloak, "Hit triggers decloak" );

	impCloak.targetHasMagBoots = true;
	const auto resMag = pipe.Resolve( impCloak, 250 );
	Check( resFree.knockbackVec[0] > resMag.knockbackVec[0] * 2.0f, "Zero-G free knockback >> mag-boot anchored knockback" );

	// 3. Stun / Holodeck non-lethal path.
	hz_sim::DamageImpulse impStun{};
	impStun.baseDamage = 25.0f;
	impStun.channel = hz_sim::DamageChannel::Stun;
	impStun.material = hz_sim::SurfaceMaterialKind::Flesh;
	const auto resStun = pipe.Resolve( impStun, 300 );
	Check( resStun.triggeredStun, "Stun channel flags triggeredStun" );

	// 4. Borg adaptation blocks repeated shots on same frequency band, bypasses on rotated band.
	hz_sim::DamageImpulse impBorg{};
	impBorg.baseDamage = 50.0f;
	impBorg.channel = hz_sim::DamageChannel::Energy;
	impBorg.material = hz_sim::SurfaceMaterialKind::BorgShield;
	impBorg.targetIsBorg = true;
	impBorg.weaponClass = "CompressionRifle";
	impBorg.freqBand = 0;
	bool sawAdaptBlock = false;
	for ( int shot = 0; shot < 8; ++shot )
	{
		const auto r = pipe.Resolve( impBorg, 400 + shot * 100 );
		if ( r.blockedByBorgAdaptation )
		{
			sawAdaptBlock = true;
			break;
		}
	}
	Check( sawAdaptBlock, "Borg adapts to repeated shots on same frequency band" );
	impBorg.freqBand = 2;
	const auto resRotated = pipe.Resolve( impBorg, 1500 );
	Check( !resRotated.blockedByBorgAdaptation && resRotated.finalDamage > 10.0f,
		   "Rotated frequency band penetrates Borg shield" );
}

void TestFocusInteractableTriadAndHud()
{
	auto& sq = hz_sim::SquadCommandManager::Get();
	sq.Reset();
	auto& focus = hz_sim::FocusInteractableManager::Get();
	focus.Reset();

	hz_sim::FocusInteractableEntry panel{};
	panel.entNum = 42;
	panel.worldPos[0] = 96.0f;
	panel.worldPos[1] = 0.0f;
	panel.worldPos[2] = 64.0f;
	panel.maxRange = 192.0f;
	panel.actionMask = hz_sim::FOCUS_ACT_USE_TALK | hz_sim::FOCUS_ACT_TRICORDER_SCAN | hz_sim::FOCUS_ACT_PHASER_CUT;
	panel.primaryKind = hz_sim::FocusInteractKind::Use;
	panel.progressPct = 35;
	focus.RegisterInteractable( panel );

	const float eye[3] = { 0.0f, 0.0f, 64.0f };
	const float fwd[3] = { 1.0f, 0.0f, 0.0f };

	const auto rUse = focus.ResolveFocus( eye, fwd, false, false, false );
	Check( rUse.valid && rUse.kind == hz_sim::FocusInteractKind::Use && rUse.progressPct == 35,
		   "Default focus selects Use with progress" );

	const auto rScan = focus.ResolveFocus( eye, fwd, true, false, false );
	Check( rScan.valid && rScan.kind == hz_sim::FocusInteractKind::TricorderScan,
		   "Holding Tricorder shifts focus to TricorderScan" );

	const auto rCut = focus.ResolveFocus( eye, fwd, false, true, false );
	Check( rCut.valid && rCut.kind == hz_sim::FocusInteractKind::PhaserCut,
		   "Holding Phaser shifts focus to PhaserCut" );

	// Verify HUD labels & keys cover unified kinds 1..15 cleanly.
	for ( int k = 1; k <= 15; ++k )
	{
		Check( DF3_HudContextMarkerLabel( k ) != nullptr, "HUD label exists for FocusInteractKind 1..15" );
		Check( DF3_HudContextMarkerKey( k ) != nullptr, "HUD key exists for FocusInteractKind 1..15" );
	}
	Check( std::strcmp( DF3_HudContextMarkerLabel( 15 ), "MAG-LEAP" ) == 0, "Kind 15 label is MAG-LEAP" );
	Check( std::strcmp( DF3_HudContextMarkerKey( 10 ), "LMB" ) == 0, "Tricorder Scan uses LMB key" );
}

} // namespace

int main()
{
	TestShipDeckGraphAndCrisisDirector();
	TestCombatHitPipeline();
	TestFocusInteractableTriadAndHud();
	if ( gFails > 0 )
	{
		std::fprintf( stderr, "arch02_pillars_test: %d failures\n", gFails );
		return 1;
	}
	std::printf( "arch02_pillars_test: PASS\n" );
	return 0;
}
