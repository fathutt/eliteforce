/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/game/sim/campaign_mechanics.h"
#include "src/game/sim/eps_grid.h"
#include "src/game/sim/focus_interactable.h"
#include "src/game/sim/ship_deck_graph.h"
#include "src/game/sim/zerog_system.h"
#include "src/render/vulkan/tr_pbr_specialty.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace
{

int gChecks = 0;
int gFailures = 0;

void Check( bool cond, const char* msg )
{
	++gChecks;
	if ( !cond )
	{
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++gFailures;
	}
}

bool Near( float a, float b, float eps = 1e-3f )
{
	return std::fabs( a - b ) <= eps;
}

void TestShipAlertModesAndEffects()
{
	auto& deck = hz_sim::ShipDeckGraph::Get();
	auto& eps = hz_sim::EpsGridManager::Get();
	auto& zg = hz_sim::ZeroGSystem::Get();
	deck.Reset();
	eps.Reset();
	zg.Reset();

	const float s0Min[3] = { 0.0f, 0.0f, 0.0f };
	const float s0Max[3] = { 500.0f, 500.0f, 256.0f };
	const float s1Min[3] = { 500.0f, 0.0f, 0.0f };
	const float s1Max[3] = { 1000.0f, 500.0f, 256.0f };
	deck.RegisterSector( 0, s0Min, s0Max, 0, false );
	deck.RegisterSector( 1, s1Min, s1Max, 1, false );
	deck.SetSectorPressure( 1, 0.0f, true ); // breached sector must keep RedAlert

	// Verify static effects table for all 5 modes.
	const auto fxNorm = hz_sim::ShipDeckGraph::ComputeAlertEffects( hz_sim::DeckAlertLevel::Normal );
	Check( Near( fxNorm.aiVisionRangeMult, 1.0f ) && Near( fxNorm.shieldRegenMult, 1.0f ) &&
		   Near( fxNorm.weaponBonusMult, 1.0f ) && Near( fxNorm.o2EvaMult, 1.0f ) &&
		   !fxNorm.autoEmergencyForcefields && !fxNorm.autoSealAirlocks &&
		   !fxNorm.replicatorsCombatMode && fxNorm.powerTurretsAndFields &&
		   fxNorm.crewPosture == hz_sim::CrewAlertPosture::Routine,
		   "Normal alert effects match spec" );

	const auto fxYel = hz_sim::ShipDeckGraph::ComputeAlertEffects( hz_sim::DeckAlertLevel::Yellow );
	Check( Near( fxYel.shieldRegenMult, 1.15f ) && Near( fxYel.aiVisionRangeMult, 1.0f ) &&
		   !fxYel.autoEmergencyForcefields && fxYel.crewPosture == hz_sim::CrewAlertPosture::Ready,
		   "Yellow alert effects boost shields 1.15x" );

	const auto fxRed = hz_sim::ShipDeckGraph::ComputeAlertEffects( hz_sim::DeckAlertLevel::Red );
	Check( Near( fxRed.shieldRegenMult, 1.20f ) && Near( fxRed.weaponBonusMult, 1.15f ) &&
		   fxRed.autoEmergencyForcefields && !fxRed.autoSealAirlocks &&
		   fxRed.replicatorsCombatMode && fxRed.powerTurretsAndFields &&
		   fxRed.crewPosture == hz_sim::CrewAlertPosture::BattleStations,
		   "Red alert effects enable combat replicators, forcefields, and +15% weapon bonus" );

	const auto fxBlue = hz_sim::ShipDeckGraph::ComputeAlertEffects( hz_sim::DeckAlertLevel::BlueAlert );
	Check( Near( fxBlue.o2EvaMult, 1.25f ) && fxBlue.autoEmergencyForcefields &&
		   fxBlue.autoSealAirlocks && !fxBlue.replicatorsCombatMode &&
		   fxBlue.crewPosture == hz_sim::CrewAlertPosture::EvacSeal,
		   "BlueAlert effects enable 1.25x O2/EVA, auto forcefields, and airlock seals" );

	const auto fxBlk = hz_sim::ShipDeckGraph::ComputeAlertEffects( hz_sim::DeckAlertLevel::Blackout );
	Check( Near( fxBlk.aiVisionRangeMult, 0.50f ) && Near( fxBlk.shieldRegenMult, 0.70f ) &&
		   !fxBlk.powerTurretsAndFields && !fxBlk.autoEmergencyForcefields &&
		   fxBlk.crewPosture == hz_sim::CrewAlertPosture::Emergency,
		   "Blackout effects halve AI vision range (0.50x) and power down turrets/fields" );

	// Verify exact 5-step cycle: Normal -> Yellow -> Red -> BlueAlert -> Blackout -> Normal.
	Check( deck.GetShipAlertMode() == hz_sim::DeckAlertLevel::Normal, "Initial ship alert is Normal" );
	Check( deck.CycleShipAlertMode() == hz_sim::DeckAlertLevel::Yellow, "Cycle 1 -> Yellow" );
	Check( deck.CycleShipAlertMode() == hz_sim::DeckAlertLevel::Red, "Cycle 2 -> Red" );
	Check( deck.CycleShipAlertMode() == hz_sim::DeckAlertLevel::BlueAlert, "Cycle 3 -> BlueAlert" );

	const auto sec0Blue = deck.GetSectorAlertEffects( 0 );
	const auto sec1Breached = deck.GetSectorAlertEffects( 1 );
	Check( sec0Blue.level == hz_sim::DeckAlertLevel::BlueAlert && Near( sec0Blue.o2EvaMult, 1.25f ),
		   "Non-breached sector 0 propagates BlueAlert" );
	Check( sec1Breached.level == hz_sim::DeckAlertLevel::RedAlert,
		   "Breached sector 1 preserves RedAlert during BlueAlert" );

	Check( deck.CycleShipAlertMode() == hz_sim::DeckAlertLevel::Blackout, "Cycle 4 -> Blackout" );
	Check( eps.IsBlackout() && !eps.AreForcefieldsPowered() && !eps.AreTurretsPowered(),
		   "Blackout syncs EPS routing bias (lighting, fields, turrets offline)" );
	Check( Near( deck.GetSectorAlertEffects( 0 ).aiVisionRangeMult, 0.50f ),
		   "Sector 0 gets 0.50x AI vision range in Blackout" );

	Check( deck.CycleShipAlertMode() == hz_sim::DeckAlertLevel::Normal, "Cycle 5 -> wraps back to Normal" );
	Check( !eps.IsBlackout() && eps.AreForcefieldsPowered(),
		   "Returning to Normal restores EPS lighting and forcefield power" );
}

void TestBlueAlertRenderingSpecialty()
{
	using namespace df3::pbr_specialty;

	float minBlueBeacon = 10.0f;
	float maxBlueBeacon = 0.0f;
	bool sawPeakRatio = false;
	for ( int i = 0; i < 60; ++i )
	{
		const DeckAlertEval ev = EvaluateDeckAlert( DeckAlertMode::BlueAlert, 1.0f, static_cast<float>( i ) * 0.05f );
		Check( ev.pulseLightRadius > 200.0f, "BlueAlert beacon has active radius" );
		Check( ev.pulseLightRgb[2] > ev.pulseLightRgb[1] && ev.pulseLightRgb[1] > ev.pulseLightRgb[0],
			   "BlueAlert beacon is sapphire-cyan dominant (B > G > R)" );
		Check( ev.washRgb[2] > ev.washRgb[1] && ev.washRgb[1] > ev.washRgb[0],
			   "BlueAlert ambient wash is sapphire-cyan" );
		Check( ev.crtTintRgb[2] > 1.0f && ev.crtTintRgb[0] < 1.0f,
			   "BlueAlert tints console bounce toward blue" );
		if ( ev.pulseLightRgb[2] > 0.01f )
		{
			const float rNorm = ev.pulseLightRgb[0] / ev.pulseLightRgb[2];
			const float gNorm = ev.pulseLightRgb[1] / ev.pulseLightRgb[2];
			if ( Near( rNorm, 0.18f, 1e-2f ) && Near( gNorm, 0.58f, 1e-2f ) )
			{
				sawPeakRatio = true;
			}
		}
		minBlueBeacon = ( ev.pulseLightRgb[2] < minBlueBeacon ) ? ev.pulseLightRgb[2] : minBlueBeacon;
		maxBlueBeacon = ( ev.pulseLightRgb[2] > maxBlueBeacon ) ? ev.pulseLightRgb[2] : maxBlueBeacon;
	}
	Check( maxBlueBeacon > minBlueBeacon + 0.15f, "BlueAlert beacon pulses smoothly over time" );
	Check( sawPeakRatio, "BlueAlert beacon matches (0.18, 0.58, 1.0) sapphire-cyan color ratio" );
}

void TestLcarsSwitchesAndReplicator()
{
	auto& deck = hz_sim::ShipDeckGraph::Get();
	auto& eps = hz_sim::EpsGridManager::Get();
	auto& zg = hz_sim::ZeroGSystem::Get();
	deck.Reset();
	eps.Reset();
	zg.Reset();

	const float sMin[3] = { -256.0f, -256.0f, 0.0f };
	const float sMax[3] = {  256.0f,  256.0f, 256.0f };
	deck.RegisterSector( 0, sMin, sMax, 0, false );

	hz_sim::DeckInteractiveNode ffNode{};
	ffNode.kind = hz_sim::DeckInteractiveKind::LcarsForcefield;
	ffNode.sectorId = 0;
	ffNode.origin[0] = 64.0f; ffNode.origin[1] = 0.0f; ffNode.origin[2] = 48.0f;
	ffNode.targetOrigin[0] = 128.0f; ffNode.targetOrigin[1] = 0.0f; ffNode.targetOrigin[2] = 48.0f;
	ffNode.hasTargetOrigin = true;
	const int ffId = deck.RegisterInteractiveNode( ffNode );

	hz_sim::DeckInteractiveNode lightNode{};
	lightNode.kind = hz_sim::DeckInteractiveKind::LcarsLighting;
	lightNode.sectorId = 0;
	lightNode.origin[0] = 64.0f; lightNode.origin[1] = 64.0f; lightNode.origin[2] = 48.0f;
	lightNode.targetOrigin[0] = 64.0f; lightNode.targetOrigin[1] = 64.0f; lightNode.targetOrigin[2] = 160.0f;
	lightNode.hasTargetOrigin = true;
	const int lightId = deck.RegisterInteractiveNode( lightNode );

	hz_sim::DeckInteractiveNode gravNode{};
	gravNode.kind = hz_sim::DeckInteractiveKind::LcarsGravity;
	gravNode.sectorId = 0;
	gravNode.origin[0] = -64.0f; gravNode.origin[1] = 0.0f; gravNode.origin[2] = 48.0f;
	gravNode.targetOrigin[0] = -64.0f; gravNode.targetOrigin[1] = 0.0f; gravNode.targetOrigin[2] = 0.0f;
	gravNode.hasTargetOrigin = true;
	const int gravId = deck.RegisterInteractiveNode( gravNode );

	hz_sim::DeckInteractiveNode alertNode{};
	alertNode.kind = hz_sim::DeckInteractiveKind::LcarsAlertTerminal;
	alertNode.sectorId = 0;
	alertNode.origin[0] = 0.0f; alertNode.origin[1] = -64.0f; alertNode.origin[2] = 48.0f;
	alertNode.targetOrigin[0] = 0.0f; alertNode.targetOrigin[1] = -64.0f; alertNode.targetOrigin[2] = 140.0f;
	alertNode.hasTargetOrigin = true;
	const int alertId = deck.RegisterInteractiveNode( alertNode );

	hz_sim::DeckInteractiveNode repNode{};
	repNode.kind = hz_sim::DeckInteractiveKind::Replicator;
	repNode.sectorId = 0;
	repNode.origin[0] = -128.0f; repNode.origin[1] = 64.0f; repNode.origin[2] = 48.0f;
	const int repId = deck.RegisterInteractiveNode( repNode );

	hz_sim::DeckInteractResult res{};

	// 1. LCARS Forcefield toggle.
	Check( deck.UseInteractiveNode( ffId, 1.0f, res ) && res.success && res.newToggleState,
		   "LCARS Forcefield activates on first +use" );
	Check( deck.UseInteractiveNode( ffId, 2.0f, res ) && res.success && !res.newToggleState,
		   "LCARS Forcefield lowers on second +use" );

	// 2. LCARS Lighting toggles sector Blackout <-> Normal.
	const float pCenter[3] = { 0.0f, 0.0f, 64.0f };
	Check( deck.UseInteractiveNode( lightId, 3.0f, res ) && res.success &&
		   res.newAlertLevel == hz_sim::DeckAlertLevel::Blackout,
		   "LCARS Lighting switches sector to Blackout for stealth" );
	Check( deck.GetAlertAtPoint( pCenter ) == hz_sim::DeckAlertLevel::Blackout,
		   "Point inside sector reports Blackout after lighting switch" );
	Check( deck.UseInteractiveNode( lightId, 4.0f, res ) && res.success &&
		   res.newAlertLevel == hz_sim::DeckAlertLevel::Normal,
		   "LCARS Lighting restores sector to Normal" );

	// 3. LCARS Gravity toggles gravity in sector + ZeroGSystem zone.
	Check( deck.UseInteractiveNode( gravId, 5.0f, res ) && res.success && !res.newToggleState,
		   "LCARS Gravity disables sector gravity" );
	Check( !deck.FindSector( 0 )->gravityEnabled && zg.IsPointInZeroG( pCenter ),
		   "Sector and ZeroGSystem reflect Zero-G after gravity toggle" );
	Check( deck.UseInteractiveNode( gravId, 6.0f, res ) && res.success && res.newToggleState,
		   "LCARS Gravity restores sector gravity" );
	Check( deck.FindSector( 0 )->gravityEnabled && !zg.IsPointInZeroG( pCenter ),
		   "Sector and ZeroGSystem restore normal gravity" );

	// 4. Replicator in Normal mode -> Earl Grey (+10 HP, 1.35x cool buff for 30s, 18s cooldown).
	Check( Near( deck.GetReplicatorCoolBuffMult( 10.0f ), 1.0f ),
		   "Cool buff defaults to 1.0x before using replicator" );
	Check( deck.UseInteractiveNode( repId, 10.0f, res ) && res.success && !res.combatMode &&
		   res.healthGain == 10 && res.armorGain == 0 && Near( res.coolBuffMult, 1.35f ) &&
		   Near( res.coolBuffDurationSec, 30.0f ) &&
		   std::strcmp( res.label, "Tea. Earl Grey. Hot." ) == 0,
		   "Replicator dispenses Earl Grey in Normal mode" );
	Check( Near( deck.GetReplicatorCoolBuffMult( 25.0f ), 1.35f ),
		   "Replicator 1.35x cooling buff active within 30s window" );
	Check( Near( deck.GetReplicatorCoolBuffMult( 41.0f ), 1.0f ),
		   "Replicator cooling buff expires after 30s" );

	// Cooldown rejection before 18s elapsed.
	Check( !deck.UseInteractiveNode( repId, 20.0f, res ) && res.onCooldown && res.cooldownRemainingSec > 7.5f,
		   "Replicator enforces 18s cooldown" );

	// 5. LCARS AlertTerminal cycles ship alert to Red (2 presses: Normal -> Yellow -> Red).
	Check( deck.UseNearestInteractiveNode( alertNode.origin, 64.0f, 25.0f, res ) &&
		   res.newAlertLevel == hz_sim::DeckAlertLevel::Yellow,
		   "UseNearestInteractiveNode cycles Alert Terminal to Yellow" );
	Check( deck.UseInteractiveNode( alertId, 26.0f, res ) &&
		   res.newAlertLevel == hz_sim::DeckAlertLevel::Red,
		   "Alert Terminal cycles ship to Red Alert" );

	// 6. Replicator in Red Alert after cooldown -> Combat Hypospray (+25 HP / +15 armor).
	Check( deck.UseInteractiveNode( repId, 30.0f, res ) && res.success && res.combatMode &&
		   res.healthGain == 25 && res.armorGain == 15,
		   "Replicator dispenses combat hypospray (+25 HP / +15 armor) in Red Alert" );

	// 7. IsNearCryoOrReplicator proximity check.
	const float nearRep[3] = { -100.0f, 64.0f, 48.0f };
	const float farAway[3] = { 900.0f, 900.0f, 48.0f };
	Check( deck.IsNearCryoOrReplicator( nearRep, 220.0f ), "Near replicator returns true" );
	Check( !deck.IsNearCryoOrReplicator( farAway, 220.0f ), "Far from cryo/replicator returns false" );
}

void TestCryoPipePlasmaCoilAndConduitLinks()
{
	auto& deck = hz_sim::ShipDeckGraph::Get();
	auto& eps = hz_sim::EpsGridManager::Get();
	deck.Reset();
	eps.Reset();

	const float sMin[3] = { -512.0f, -512.0f, 0.0f };
	const float sMax[3] = {  512.0f,  512.0f, 256.0f };
	deck.RegisterSector( 0, sMin, sMax, 0, false );
	const float fireHit[3] = { 0.0f, 0.0f, 32.0f };
	deck.ApplyHullImpact( 0, 55.0f, fireHit, 1000 );
	Check( deck.FindSector( 0 )->hazardLevel > 0.4f, "Sector starts with active fire/hazard" );

	hz_sim::DeckInteractiveNode cryo{};
	cryo.kind = hz_sim::DeckInteractiveKind::CryoPipe;
	cryo.sectorId = 0;
	cryo.origin[0] = 100.0f; cryo.origin[1] = 0.0f; cryo.origin[2] = 64.0f;
	cryo.targetOrigin[0] = 100.0f; cryo.targetOrigin[1] = 96.0f; cryo.targetOrigin[2] = 64.0f;
	cryo.hasTargetOrigin = true;
	cryo.health = 40.0f;
	cryo.maxHealth = 40.0f;
	const int cryoId = deck.RegisterInteractiveNode( cryo );

	hz_sim::DeckInteractiveNode coil1{};
	coil1.kind = hz_sim::DeckInteractiveKind::PlasmaCoil;
	coil1.sectorId = 0;
	coil1.origin[0] = -100.0f; coil1.origin[1] = 0.0f; coil1.origin[2] = 64.0f;
	coil1.targetOrigin[0] = -100.0f; coil1.targetOrigin[1] = 96.0f; coil1.targetOrigin[2] = 64.0f;
	coil1.hasTargetOrigin = true;
	coil1.health = 50.0f;
	coil1.maxHealth = 50.0f;
	const int coil1Id = deck.RegisterInteractiveNode( coil1 );

	hz_sim::DeckInteractiveNode coil2{};
	coil2.kind = hz_sim::DeckInteractiveKind::PlasmaCoil;
	coil2.sectorId = 0;
	coil2.origin[0] = -260.0f; coil2.origin[1] = 0.0f; coil2.origin[2] = 64.0f;
	coil2.health = 50.0f;
	coil2.maxHealth = 50.0f;
	const int coil2Id = deck.RegisterInteractiveNode( coil2 );

	// Register an EPS junction terminal to verify trunk links in ExportEpsConduitLinks.
	const float termOrg[3] = { 0.0f, 0.0f, 64.0f };
	eps.RegisterTerminal( 77, termOrg, 100.0f );

	// Partial damage does not rupture CryoPipe yet.
	hz_sim::DeckNodeDamageResult dmg{};
	Check( deck.DamageInteractiveNode( cryoId, 15.0f, false, 1.0f, dmg ) && dmg.hit && !dmg.ruptured,
		   "Partial damage hits CryoPipe without rupturing" );
	Check( !deck.IsPointInCryoCloud( cryo.origin ), "No cryo cloud before rupture" );

	// Lethal shot ruptures CryoPipe: 160u cloud, 10s duration, extinguishes fire, cools weapon, 0.55x enemy slow.
	Check( deck.DamageInteractiveNode( cryoId, 30.0f, false, 2.0f, dmg ) && dmg.ruptured &&
		   Near( dmg.effectRadius, 160.0f ) && Near( dmg.effectDurationSec, 10.0f ) &&
		   dmg.extinguishedSectorFire && dmg.coolsPlayerWeaponToZero && Near( dmg.enemySlowMult, 0.55f ),
		   "CryoPipe rupture creates 160u 10s cryo cloud, extinguishes fire, cools weapon, slows 0.55x" );
	Check( Near( deck.FindSector( 0 )->hazardLevel, 0.0f ), "Sector fire hazard extinguished to 0" );

	const float inCloud[3] = { 250.0f, 0.0f, 64.0f };  // 150u from cryo origin
	const float outCloud[3] = { 270.0f, 0.0f, 64.0f }; // 170u from cryo origin
	Check( deck.IsPointInCryoCloud( inCloud ) && Near( deck.GetCryoSlowMultAtPoint( inCloud ), 0.55f ),
		   "Point at 150u is inside 160u cryo cloud with 0.55x slow" );
	Check( !deck.IsPointInCryoCloud( outCloud ) && Near( deck.GetCryoSlowMultAtPoint( outCloud ), 1.0f ),
		   "Point at 170u is outside 160u cryo cloud" );

	// Decay over 10s clears the cloud cleanly.
	deck.TickInteractiveNodes( 5.0f, 7.0f );
	Check( deck.IsPointInCryoCloud( inCloud ), "Cryo cloud remains active at 5s" );
	deck.TickInteractiveNodes( 5.5f, 12.5f );
	Check( !deck.IsPointInCryoCloud( inCloud ), "Cryo cloud dissipates after 10s" );

	// PlasmaCoil EMP arc: 200u standard vs 280u WideBeam/Stun.
	Check( deck.DamageInteractiveNode( coil1Id, 60.0f, false, 13.0f, dmg ) && dmg.ruptured &&
		   Near( dmg.effectRadius, 200.0f ) && dmg.stripsBorgAdaptation && dmg.stunsTargets,
		   "Standard shot on PlasmaCoil produces 200u EMP arc stripping Borg adaptation" );

	std::vector<hz_sim::DeckNodeDamageResult> nearHits;
	Check( deck.DamageInteractiveNodesNear( coil2.origin, 32.0f, 60.0f, true, 14.0f, nearHits ) &&
		   nearHits.size() == 1u && nearHits[0].nodeId == coil2Id &&
		   nearHits[0].ruptured && Near( nearHits[0].effectRadius, 280.0f ) &&
		   nearHits[0].stripsBorgAdaptation && nearHits[0].stunsTargets,
		   "WideBeam/Stun on PlasmaCoil expands EMP arc to 280u" );

	// ExportEpsConduitLinks returns valid 3D links.
	std::vector<hz_sim::EpsConduitLink> links;
	deck.ExportEpsConduitLinks( links );
	Check( links.size() >= 4u, "ExportEpsConduitLinks exports node and EPS terminal links" );
	for ( const auto& lnk : links )
	{
		const float dx = lnk.to[0] - lnk.from[0];
		const float dy = lnk.to[1] - lnk.from[1];
		const float dz = lnk.to[2] - lnk.from[2];
		Check( dx * dx + dy * dy + dz * dz > 1.0f, "Every exported EPS conduit link has non-zero 3D span" );
	}
}

void TestPerWorldPopulationFocusAndSerialize()
{
	const char* kWorlds[] = {
		"uss_voyager", "uss_enterprise_e", "s01e05_borg_cube", "s02e05_enterprise_siege"
	};

	auto& camp = hz_sim::CampaignMechanicsManager::Get();
	auto& deck = hz_sim::ShipDeckGraph::Get();
	auto& focus = hz_sim::FocusInteractableManager::Get();

	for ( const char* w : kWorlds )
	{
		camp.ConfigureForMap( w, 123ULL );
		const auto& nodes = deck.GetInteractiveNodes();
		bool hasAlert = false, hasRep = false, hasFf = false, hasLight = false,
			 hasGrav = false, hasCryo = false, hasPlasma = false;
		for ( const auto& n : nodes )
		{
			switch ( n.kind )
			{
			case hz_sim::DeckInteractiveKind::LcarsAlertTerminal: hasAlert = true; break;
			case hz_sim::DeckInteractiveKind::Replicator:         hasRep = true; break;
			case hz_sim::DeckInteractiveKind::LcarsForcefield:    hasFf = true; break;
			case hz_sim::DeckInteractiveKind::LcarsLighting:      hasLight = true; break;
			case hz_sim::DeckInteractiveKind::LcarsGravity:       hasGrav = true; break;
			case hz_sim::DeckInteractiveKind::CryoPipe:           hasCryo = true; break;
			case hz_sim::DeckInteractiveKind::PlasmaCoil:         hasPlasma = true; break;
			case hz_sim::DeckInteractiveKind::None:               break;
			}
		}
		Check( hasAlert && hasRep && hasFf && hasLight && hasGrav && hasCryo && hasPlasma,
			   "World has all 7 INT-01 interactive node kinds populated" );
		Check( focus.InteractableCount() >= 7, "FocusInteractableManager synced with ShipDeckGraph nodes" );
	}

	// Verify reticle focus resolution selects a synced deck node with deckNodeId > 0.
	camp.ConfigureForMap( "uss_voyager", 42ULL );
	const auto& nodes = deck.GetInteractiveNodes();
	const auto& first = nodes[0];
	const float eye[3] = { first.origin[0] - 64.0f, first.origin[1], first.origin[2] };
	const float fwd[3] = { 1.0f, 0.0f, 0.0f };
	const auto focused = focus.ResolveFocus( eye, fwd, false, false, false );
	Check( focused.valid && focused.deckNodeId == first.nodeId,
		   "FocusInteractableManager resolves reticle focus to ShipDeckGraph node" );

	// Serialize/Deserialize roundtrip preserves ship alert mode and interactive nodes.
	deck.SetShipAlertMode( hz_sim::DeckAlertLevel::BlueAlert );
	std::vector<uint8_t> blob;
	deck.SerializeState( blob );
	const size_t savedNodeCount = deck.GetInteractiveNodes().size();
	deck.Reset();
	Check( deck.DeserializeState( blob ), "ShipDeckGraph INT-01 deserialize succeeds" );
	Check( deck.GetShipAlertMode() == hz_sim::DeckAlertLevel::BlueAlert,
		   "Ship alert mode BlueAlert persisted across serialize/deserialize" );
	Check( deck.GetInteractiveNodes().size() == savedNodeCount,
		   "Interactive deck node count persisted across serialize/deserialize" );
}

} // namespace

int main()
{
	TestShipAlertModesAndEffects();
	TestBlueAlertRenderingSpecialty();
	TestLcarsSwitchesAndReplicator();
	TestCryoPipePlasmaCoilAndConduitLinks();
	TestPerWorldPopulationFocusAndSerialize();

	if ( gFailures > 0 )
	{
		std::fprintf( stderr, "int01_ship_interact_test: %d of %d checks failed\n", gFailures, gChecks );
		return 1;
	}
	std::printf( "int01_ship_interact_test: %d checks passed\n", gChecks );
	return 0;
}
