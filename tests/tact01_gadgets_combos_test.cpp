/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/game/cgame/cg_diegetic.h"
#include "src/game/sim/ai_unified.h"
#include "src/game/sim/borg_adapt.h"
#include "src/game/sim/cloak_system.h"
#include "src/game/sim/combat_hit_pipeline.h"
#include "src/game/sim/squad_command.h"
#include "src/game/sim/transporter_enhancer.h"

#include <cmath>
#include <cstdio>

namespace
{

int g_checks = 0;
int g_failures = 0;

#define CHECK( cond ) \
	do { \
		++g_checks; \
		if ( !( cond ) ) { \
			std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond ); \
			++g_failures; \
		} \
	} while ( 0 )

bool ApproxEq( float a, float b, float eps = 1e-3f )
{
	return std::fabs( a - b ) <= eps;
}

void TestHoloDecoyAggroAndCooldown()
{
	auto& ai = hz_sim::UnifiedAiSystem::Get();
	auto& cloak = hz_sim::CloakSystemManager::Get();
	ai.Reset();
	cloak.Reset();

	ai.Tick( 10.0f );

	const float decoyPos[3] = { 200.0f, 50.0f, 0.0f };
	CHECK( ai.DeployHoloDecoy( decoyPos, 90.0f, 10.0f ) );
	const hz_sim::ActiveHoloDecoy& dec = ai.GetActiveHoloDecoy();
	CHECK( dec.active );
	CHECK( ApproxEq( dec.pos[0], 200.0f ) );
	CHECK( ApproxEq( dec.pos[1], 50.0f ) );
	CHECK( ApproxEq( dec.yawDeg, 90.0f ) );
	CHECK( ApproxEq( dec.remainingSec, 10.0f ) );
	CHECK( ApproxEq( dec.cooldownSec, 18.0f ) );
	CHECK( ApproxEq( dec.aggroRadius, 560.0f ) );

	// Only 1 active decoy at a time (and blocked while on cooldown).
	CHECK( !ai.DeployHoloDecoy( decoyPos, 0.0f, 10.0f ) );

	// Cloaked Romulan within 560u prioritizes firing at the Holo-Decoy and reveals itself.
	cloak.SetCloaked( 31, true );
	CHECK( cloak.GetState( 31 ) == hz_sim::CloakState::Cloaked );

	hz_sim::AiDecisionContext romCtx{};
	romCtx.entNum = 31;
	romCtx.groupId = 2;
	romCtx.faction = hz_sim::AiFaction::Romulan;
	romCtx.origin[0] = 400.0f;
	romCtx.origin[1] = 50.0f;
	romCtx.origin[2] = 0.0f;
	romCtx.hasThreat = true;
	romCtx.threatEntNum = 0;
	romCtx.threatPos[0] = 0.0f;
	romCtx.threatPos[1] = -300.0f;
	romCtx.threatPos[2] = 0.0f;
	romCtx.nowSec = 10.5f;

	const hz_sim::AiActorIntent romIntent = ai.EvaluateActorIntent( romCtx );
	CHECK( romIntent.action == hz_sim::AiActionKind::SuppressFire );
	CHECK( romIntent.fireWeapon );
	CHECK( romIntent.hasLookTarget );
	CHECK( ApproxEq( romIntent.lookTarget[0], decoyPos[0] ) );
	CHECK( ApproxEq( romIntent.lookTarget[1], decoyPos[1] ) );
	CHECK( !romIntent.requestCloak );
	CHECK( cloak.GetState( 31 ) == hz_sim::CloakState::Revealed );

	// Hostile outside aggroRadius (>560u) ignores decoy and targets real threat.
	hz_sim::AiDecisionContext farCtx = romCtx;
	farCtx.entNum = 32;
	farCtx.origin[0] = 900.0f; // 700u from decoy
	const hz_sim::AiActorIntent farIntent = ai.EvaluateActorIntent( farCtx );
	CHECK( farIntent.hasLookTarget );
	CHECK( ApproxEq( farIntent.lookTarget[1], -300.0f ) );

	// Advance 6s -> decoy still active (4s left), cooldown 12s left.
	ai.Tick( 16.0f );
	CHECK( ai.GetActiveHoloDecoy().active );
	CHECK( ApproxEq( ai.GetActiveHoloDecoy().remainingSec, 4.0f ) );
	CHECK( ApproxEq( ai.GetActiveHoloDecoy().cooldownSec, 12.0f ) );

	// Advance another 4.5s (t = 20.5s) -> decoy expires, but 18s cooldown still blocks redeploy.
	ai.Tick( 20.5f );
	CHECK( !ai.GetActiveHoloDecoy().active );
	CHECK( ApproxEq( ai.GetActiveHoloDecoy().remainingSec, 0.0f ) );
	CHECK( ApproxEq( ai.GetActiveHoloDecoy().cooldownSec, 7.5f ) );
	CHECK( !ai.DeployHoloDecoy( decoyPos, 0.0f, 10.0f ) );

	// Advance past 18s cooldown (t = 28.1s) -> redeploy succeeds; ClearHoloDecoy stops active decoy.
	ai.Tick( 28.1f );
	CHECK( ApproxEq( ai.GetActiveHoloDecoy().cooldownSec, 0.0f ) );
	CHECK( ai.DeployHoloDecoy( decoyPos, 45.0f, 10.0f ) );
	CHECK( ai.GetActiveHoloDecoy().active );
	ai.ClearHoloDecoy();
	CHECK( !ai.GetActiveHoloDecoy().active );
}

void TestTurretHackingAndBlackoutVision()
{
	auto& ai = hz_sim::UnifiedAiSystem::Get();
	ai.Reset();
	ai.Tick( 5.0f );

	// Hack enemy turret 50 to friendly for 45s.
	CHECK( !ai.IsTurretHackedFriendly( 50 ) );
	CHECK( ai.GetEffectiveFaction( 50, hz_sim::AiFaction::Generic ) == hz_sim::AiFaction::Generic );
	CHECK( ai.HackTurretToFriendly( 50, 45.0f ) );
	CHECK( ai.IsTurretHackedFriendly( 50 ) );
	CHECK( ai.GetEffectiveFaction( 50, hz_sim::AiFaction::Generic ) == hz_sim::AiFaction::HazardTeam );

	// While hacked, turret ignores player threat (entNum 0).
	hz_sim::AiDecisionContext playerThreatCtx{};
	playerThreatCtx.entNum = 50;
	playerThreatCtx.groupId = 7;
	playerThreatCtx.faction = hz_sim::AiFaction::Generic;
	playerThreatCtx.origin[0] = 100.0f;
	playerThreatCtx.hasThreat = true;
	playerThreatCtx.threatEntNum = 0;
	playerThreatCtx.hasPlayerPos = true;
	playerThreatCtx.playerPos[0] = 200.0f;
	playerThreatCtx.threatPos[0] = 200.0f;
	playerThreatCtx.nowSec = 6.0f;
	const hz_sim::AiActorIntent vsPlayer = ai.EvaluateActorIntent( playerThreatCtx );
	CHECK( !vsPlayer.fireWeapon );

	// While hacked, turret engages hostile enemies (entNum 77).
	hz_sim::AiDecisionContext enemyThreatCtx = playerThreatCtx;
	enemyThreatCtx.threatEntNum = 77;
	enemyThreatCtx.threatPos[0] = 400.0f;
	enemyThreatCtx.threatPos[1] = 120.0f;
	const hz_sim::AiActorIntent vsEnemy = ai.EvaluateActorIntent( enemyThreatCtx );
	CHECK( vsEnemy.fireWeapon );
	CHECK( vsEnemy.hasLookTarget );
	CHECK( ApproxEq( vsEnemy.lookTarget[0], 400.0f ) );

	// Remains friendly at t = 49.5s (44.5s elapsed), expires at t = 50.1s.
	ai.Tick( 49.5f );
	CHECK( ai.IsTurretHackedFriendly( 50 ) );
	ai.Tick( 50.1f );
	CHECK( !ai.IsTurretHackedFriendly( 50 ) );
	CHECK( ai.GetEffectiveFaction( 50, hz_sim::AiFaction::Generic ) == hz_sim::AiFaction::Generic );

	// Global vision range multiplier for INT-01 Blackout (0.50x) + clamping [0.25, 1.5].
	const float obs[3] = { 0.0f, 0.0f, 0.0f };
	const float tgt[3] = { 300.0f, 0.0f, 0.0f };
	CHECK( ApproxEq( ai.ComputeEffectiveVisionRange( 1000.0f, obs, tgt, -1, hz_sim::AiFaction::Generic ), 1000.0f ) );

	ai.SetGlobalVisionRangeMult( 0.50f );
	CHECK( ApproxEq( ai.GetGlobalVisionRangeMult(), 0.50f ) );
	CHECK( ApproxEq( ai.ComputeEffectiveVisionRange( 1000.0f, obs, tgt, -1, hz_sim::AiFaction::Generic ), 500.0f ) );

	ai.SetGlobalVisionRangeMult( 0.05f );
	CHECK( ApproxEq( ai.GetGlobalVisionRangeMult(), 0.25f ) );
	ai.SetGlobalVisionRangeMult( 3.00f );
	CHECK( ApproxEq( ai.GetGlobalVisionRangeMult(), 1.50f ) );
	ai.SetGlobalVisionRangeMult( 1.00f );
}

void TestTacticalTransporterBeacon()
{
	auto& tr = hz_sim::TransporterEnhancerManager::Get();
	tr.Reset();

	const float playerPos[3] = { 0.0f, 0.0f, 0.0f };
	const float farAim[3] = { 1200.0f, 0.0f, 0.0f };
	hz_sim::TacticalTransportResult res{};

	// 1. BeamAutoTurret: clamped <= 420u, lasts 30s, 35s cooldown.
	CHECK( tr.TriggerTacticalTransport( hz_sim::TacticalTransportAction::BeamAutoTurret, playerPos, farAim, 30.0f, 10.0f, res ) );
	CHECK( res.succeeded );
	CHECK( res.action == hz_sim::TacticalTransportAction::BeamAutoTurret );
	CHECK( ApproxEq( res.targetPos[0], 420.0f ) );
	CHECK( ApproxEq( res.cooldownSec, 35.0f ) );
	CHECK( tr.GetTacticalTurret().active );
	CHECK( ApproxEq( tr.GetTacticalTurret().remainingSec, 30.0f ) );
	CHECK( ApproxEq( tr.GetTacticalCooldownRemaining( hz_sim::TacticalTransportAction::BeamAutoTurret, 20.0f ), 25.0f ) );
	CHECK( !tr.TriggerTacticalTransport( hz_sim::TacticalTransportAction::BeamAutoTurret, playerPos, farAim, 30.0f, 20.0f, res ) );

	// Tick turret duration down to expiry.
	tr.TickTacticalTransports( 15.0f, 25.0f );
	CHECK( tr.GetTacticalTurret().active );
	CHECK( ApproxEq( tr.GetTacticalTurret().remainingSec, 15.0f ) );
	tr.TickTacticalTransports( 16.0f, 41.0f );
	CHECK( !tr.GetTacticalTurret().active );

	// Cooldown clears at t = 45.0s.
	CHECK( ApproxEq( tr.GetTacticalCooldownRemaining( hz_sim::TacticalTransportAction::BeamAutoTurret, 45.0f ), 0.0f ) );

	// 2. BeamSupplyCrate: clamped <= 320u, +35 health, 50% ammo refill, 30s cooldown.
	CHECK( tr.TriggerTacticalTransport( hz_sim::TacticalTransportAction::BeamSupplyCrate, playerPos, farAim, 0.0f, 10.0f, res ) );
	CHECK( res.succeeded );
	CHECK( ApproxEq( res.targetPos[0], 320.0f ) );
	CHECK( ApproxEq( res.healthRestored, 35.0f ) );
	CHECK( ApproxEq( res.ammoRefillFrac, 0.50f ) );
	CHECK( ApproxEq( res.cooldownSec, 30.0f ) );
	CHECK( ApproxEq( tr.GetTacticalCooldownRemaining( hz_sim::TacticalTransportAction::BeamSupplyCrate, 25.0f ), 15.0f ) );
	CHECK( !tr.TriggerTacticalTransport( hz_sim::TacticalTransportAction::BeamSupplyCrate, playerPos, farAim, 0.0f, 25.0f, res ) );

	// 3. SiteToSiteBlink: clamped <= 640u when no enhancer is placed, 20s cooldown.
	CHECK( tr.TriggerTacticalTransport( hz_sim::TacticalTransportAction::SiteToSiteBlink, playerPos, farAim, 0.0f, 10.0f, res ) );
	CHECK( res.succeeded );
	CHECK( ApproxEq( res.targetPos[0], hz_sim::TransporterEnhancerManager::kMaxSiteToSiteBlinkDist ) );
	CHECK( ApproxEq( res.cooldownSec, 20.0f ) );
	CHECK( !tr.TriggerTacticalTransport( hz_sim::TacticalTransportAction::SiteToSiteBlink, playerPos, farAim, 0.0f, 29.0f, res ) );

	// With a placed Pattern Enhancer within 960u, SiteToSiteBlink snaps to that enhancer.
	const float enhPos[3] = { 0.0f, 820.0f, 16.0f };
	CHECK( tr.PlaceEnhancer( enhPos ) > 0 );
	CHECK( tr.TriggerTacticalTransport( hz_sim::TacticalTransportAction::SiteToSiteBlink, playerPos, farAim, 0.0f, 31.0f, res ) );
	CHECK( res.succeeded );
	CHECK( ApproxEq( res.targetPos[0], 0.0f ) );
	CHECK( ApproxEq( res.targetPos[1], 820.0f ) );
	CHECK( ApproxEq( res.targetPos[2], 16.0f ) );
}

void TestSquadTechCombos()
{
	auto& sq = hz_sim::SquadCommandManager::Get();
	auto& pipe = hz_sim::CombatHitPipeline::Get();
	auto& borg = hz_sim::BorgAdaptationManager::Get();
	auto& cloak = hz_sim::CloakSystemManager::Get();
	sq.Reset();
	pipe.Reset();
	borg.Reset();
	cloak.Reset();

	sq.AssignRosterMember( 0, 10, "Chell" );
	sq.AssignRosterMember( 1, 11, "Jurot" );
	sq.AssignRosterMember( 2, 12, "Korban" );

	const float targetPos[3] = { 300.0f, 100.0f, 0.0f };

	// 1. Chell EpsOverload (14s CD) + Phaser (Energy) -> resonant EMP (+90 dmg, 190u blast, breaks Borg adaptation).
	for ( int i = 0; i < 4; ++i )
	{
		borg.RecordHit( "Phaser", 0, 40.0f, false, targetPos );
	}
	CHECK( borg.IsAdaptedAt( "Phaser", 0, targetPos ) );

	CHECK( sq.OrderSquadComboAbility( hz_sim::SquadComboAbility::ChellEpsOverload, 61, targetPos, 10.0f ) );
	CHECK( ApproxEq( sq.GetComboCooldownRemaining( hz_sim::SquadComboAbility::ChellEpsOverload, 10.0f ), 14.0f ) );
	CHECK( !sq.OrderSquadComboAbility( hz_sim::SquadComboAbility::ChellEpsOverload, 61, targetPos, 20.0f ) );
	CHECK( pipe.GetActivePrimer( 61, 11.0f ) == hz_sim::ComboPrimerKind::EpsOverload );

	// Kinetic does NOT detonate EpsOverload.
	hz_sim::ComboDetonationResult det{};
	CHECK( !pipe.TryDetonateCombo( 61, hz_sim::DamageChannel::Kinetic, 11.0f, det ) );
	CHECK( !det.detonated );
	CHECK( pipe.GetActivePrimer( 61, 11.0f ) == hz_sim::ComboPrimerKind::EpsOverload );

	// Phaser (Energy) detonates EpsOverload, breaks Borg adaptation, and consumes primer.
	CHECK( pipe.TryDetonateCombo( 61, hz_sim::DamageChannel::Energy, 11.5f, det ) );
	CHECK( det.detonated );
	CHECK( det.primer == hz_sim::ComboPrimerKind::EpsOverload );
	CHECK( ApproxEq( det.bonusDamage, 90.0f ) );
	CHECK( ApproxEq( det.blastRadius, 190.0f ) );
	CHECK( det.breaksBorgAdaptation );
	CHECK( borg.IsDroneAdaptationBroken( 61, 12.0f ) );
	CHECK( pipe.GetActivePrimer( 61, 11.6f ) == hz_sim::ComboPrimerKind::None );

	// 2. Jurot TachyonWave (16s CD) + Plasma -> tachyon burst (+55 dmg, 150u, strips cloak, 1.4x shield mult).
	cloak.SetCloaked( 62, true );
	CHECK( sq.OrderSquadComboAbility( hz_sim::SquadComboAbility::JurotTachyonWave, 62, targetPos, 10.0f ) );
	CHECK( ApproxEq( sq.GetComboCooldownRemaining( hz_sim::SquadComboAbility::JurotTachyonWave, 10.0f ), 16.0f ) );
	CHECK( pipe.GetActivePrimer( 62, 11.0f ) == hz_sim::ComboPrimerKind::TachyonExpose );

	CHECK( pipe.TryDetonateCombo( 62, hz_sim::DamageChannel::Plasma, 12.0f, det ) );
	CHECK( det.detonated );
	CHECK( det.primer == hz_sim::ComboPrimerKind::TachyonExpose );
	CHECK( ApproxEq( det.bonusDamage, 55.0f ) );
	CHECK( ApproxEq( det.blastRadius, 150.0f ) );
	CHECK( det.stripsCloak );
	CHECK( ApproxEq( det.shieldDamageMult, 1.40f ) );
	CHECK( cloak.GetState( 62 ) == hz_sim::CloakState::Revealed );
	CHECK( pipe.GetActivePrimer( 62, 12.1f ) == hz_sim::ComboPrimerKind::None );

	// 3. Korban SuppressFire (12s CD) -> 0.45x enemy fire rate while pinned + Explosive +45 stagger detonation.
	CHECK( ApproxEq( pipe.GetSuppressionFireRateMult( 63, 10.0f ), 1.0f ) );
	CHECK( sq.OrderSquadComboAbility( hz_sim::SquadComboAbility::KorbanSuppressFire, 63, targetPos, 10.0f ) );
	CHECK( ApproxEq( sq.GetComboCooldownRemaining( hz_sim::SquadComboAbility::KorbanSuppressFire, 10.0f ), 12.0f ) );
	CHECK( pipe.GetActivePrimer( 63, 12.0f ) == hz_sim::ComboPrimerKind::SuppressPin );
	CHECK( ApproxEq( pipe.GetSuppressionFireRateMult( 63, 12.0f ), 0.45f ) );

	CHECK( pipe.TryDetonateCombo( 63, hz_sim::DamageChannel::Explosive, 13.0f, det ) );
	CHECK( det.detonated );
	CHECK( det.primer == hz_sim::ComboPrimerKind::SuppressPin );
	CHECK( ApproxEq( det.bonusDamage, 45.0f ) );
	CHECK( ApproxEq( pipe.GetSuppressionFireRateMult( 63, 13.1f ), 1.0f ) );

	// Primer expiry via TickComboPrimers & cooldown expiry.
	CHECK( sq.OrderSquadComboAbility( hz_sim::SquadComboAbility::KorbanSuppressFire, 64, targetPos, 22.5f ) );
	CHECK( pipe.GetActivePrimer( 64, 25.0f ) == hz_sim::ComboPrimerKind::SuppressPin );
	pipe.TickComboPrimers( 30.0f );
	CHECK( pipe.GetActivePrimer( 64, 30.0f ) == hz_sim::ComboPrimerKind::None );
}

void TestEpsConduitColors()
{
	float power[4]{};
	df3::diegetic::ComputeEpsConduitColor( true, df3::diegetic::EPS_CONDUIT_POWER, power );
	// Amber-gold power trunk: high R, warm G, low B.
	CHECK( power[0] > 0.85f && power[1] > 0.55f && power[2] < 0.30f && power[3] > 0.5f );

	float unpowered[4]{};
	df3::diegetic::ComputeEpsConduitColor( false, df3::diegetic::EPS_CONDUIT_POWER, unpowered );
	// Unpowered dims cleanly relative to powered.
	CHECK( unpowered[0] < power[0] && unpowered[3] <= power[3] );

	float forcefield[4]{};
	df3::diegetic::ComputeEpsConduitColor( true, df3::diegetic::EPS_CONDUIT_FORCEFIELD, forcefield );
	// Cyan-blue forcefield conduit.
	CHECK( forcefield[2] > 0.85f && forcefield[1] > 0.65f && forcefield[0] < 0.30f && forcefield[3] > 0.5f );

	float lighting[4]{};
	df3::diegetic::ComputeEpsConduitColor( true, df3::diegetic::EPS_CONDUIT_LIGHTING, lighting );
	float gravity[4]{};
	df3::diegetic::ComputeEpsConduitColor( true, df3::diegetic::EPS_CONDUIT_GRAVITY, gravity );
	float turret[4]{};
	df3::diegetic::ComputeEpsConduitColor( true, df3::diegetic::EPS_CONDUIT_TURRET, turret );
	// Lighting (2) and Turret (4) must remain distinct (SIM-01 non-colliding kinds).
	CHECK( turret[0] > 0.85f && turret[2] < 0.30f && turret[3] > 0.5f );
	CHECK( !ApproxEq( lighting[1], turret[1] ) || !ApproxEq( lighting[2], turret[2] ) );
	CHECK( gravity[2] > 0.80f && gravity[0] > 0.35f && gravity[3] > 0.5f );
}

} // namespace

int main()
{
	TestHoloDecoyAggroAndCooldown();
	TestTurretHackingAndBlackoutVision();
	TestTacticalTransporterBeacon();
	TestSquadTechCombos();
	TestEpsConduitColors();

	if ( g_failures )
	{
		std::fprintf( stderr, "tact01_gadgets_combos_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	std::printf( "tact01_gadgets_combos_test: %d checks passed\n", g_checks );
	return 0;
}
