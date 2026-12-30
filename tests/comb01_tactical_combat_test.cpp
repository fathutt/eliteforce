/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/game/sim/ai_unified.h"
#include "src/game/sim/borg_adapt.h"
#include "src/game/sim/cloak_system.h"
#include "src/game/sim/combat_hit_pipeline.h"
#include "src/game/sim/weapon_overheat.h"

#include <cmath>
#include <cstdio>
#include <vector>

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

void ForwardThermalCoreHazardToAi( int coreId, const float pos[3], float radius, bool active )
{
	if ( active )
	{
		hz_sim::UnifiedAiSystem::Get().RegisterThermalCoreHazard( coreId, pos, radius );
	}
	else
	{
		hz_sim::UnifiedAiSystem::Get().ClearThermalCoreHazard( coreId );
	}
}

void TestThermalCoreEjectionAndAiPanic()
{
	auto& overheat = hz_sim::WeaponOverheatSystem::Get();
	auto& ai = hz_sim::UnifiedAiSystem::Get();
	overheat.Reset();
	ai.Reset();
	overheat.SetHazardCallback( &ForwardThermalCoreHazardToAi );

	const float origin[3] = { 0.0f, 0.0f, 64.0f };
	const float throwDir[3] = { 1.0f, 0.0f, 0.25f };
	hz_sim::ThermalCoreEvent ev{};

	// Non-overheat weapon rejected even at high heat.
	overheat.SetWeaponThermalState( 0.90f, false );
	CHECK( !overheat.CanEjectThermalCore( "PhotonBurst" ) );
	CHECK( !overheat.TryEjectThermalCore( "PhotonBurst", origin, throwDir, 360.0f, false, ev ) );

	// Rejected below minimum heat 0.65 when not overheated.
	overheat.SetWeaponThermalState( 0.64f, false );
	CHECK( !overheat.CanEjectThermalCore( "Phaser" ) );
	CHECK( !overheat.TryEjectThermalCore( "Phaser", origin, throwDir, 360.0f, false, ev ) );

	// Accepted at >= 0.65 heat, immediately resets heat to 0.0 and starts 14s cooldown.
	overheat.SetWeaponThermalState( 0.65f, false );
	CHECK( overheat.CanEjectThermalCore( "Phaser" ) );
	CHECK( overheat.TryEjectThermalCore( "Phaser", origin, throwDir, 300.0f, false, ev ) );
	CHECK( ev.coreId > 0 );
	CHECK( ApproxEq( ev.fuseSec, 1.8f ) );
	CHECK( ApproxEq( ev.blastRadius, 220.0f ) );
	CHECK( ApproxEq( ev.blastDamage, 135.0f ) );
	CHECK( ApproxEq( ev.panicRadius, 260.0f ) );
	CHECK( ApproxEq( overheat.GetWeaponThermalState().heat, 0.0f ) );
	CHECK( overheat.GetWeaponThermalState().phase == hz_sim::ThermalPhase::Nominal );
	CHECK( ApproxEq( overheat.GetThermalCoreCooldownSec(), 14.0f ) );
	CHECK( overheat.GetActiveThermalCores().size() == 1u );

	// Cooldown blocks immediate second ejection even if overheated.
	overheat.SetWeaponThermalState( 1.0f, true );
	CHECK( !overheat.CanEjectThermalCore( "Phaser" ) );
	CHECK( !overheat.TryEjectThermalCore( "Phaser", origin, throwDir, 300.0f, false, ev ) );

	// Active core registers AI NavCostField hazard (>= 12.0 cost) so enemies flee cover.
	CHECK( !ai.GetHazards().empty() );
	CHECK( ai.GetHazards().back().costMultiplier >= 12.0f );

	std::vector<hz_sim::ThermalCoreDetonation> dets;
	overheat.TickThermalCores( 0.5f, false, dets );
	CHECK( dets.empty() );
	CHECK( overheat.GetActiveThermalCores().size() == 1u );
	CHECK( ApproxEq( overheat.GetThermalCoreCooldownSec(), 13.5f ) );

	const float corePos[3] = {
		overheat.GetActiveThermalCores()[0].pos[0],
		overheat.GetActiveThermalCores()[0].pos[1],
		overheat.GetActiveThermalCores()[0].pos[2],
	};
	const float coverNormal[3] = { -1.0f, 0.0f, 0.0f };
	ai.RegisterCoverSlot( 1, corePos, coverNormal );
	const float threatPos[3] = { corePos[0] - 200.0f, corePos[1], corePos[2] };
	hz_sim::AiDecisionContext ctx{};
	ctx.entNum = 25;
	ctx.groupId = 1;
	ctx.faction = hz_sim::AiFaction::Romulan;
	ctx.origin[0] = corePos[0] + 40.0f;
	ctx.origin[1] = corePos[1];
	ctx.origin[2] = corePos[2];
	ctx.hasThreat = true;
	ctx.threatPos[0] = threatPos[0];
	ctx.threatPos[1] = threatPos[1];
	ctx.threatPos[2] = threatPos[2];
	ctx.nowSec = 1.0f;
	const hz_sim::AiActorIntent panicIntent = ai.EvaluateActorIntent( ctx );
	CHECK( panicIntent.action == hz_sim::AiActionKind::ReactHazard );
	CHECK( panicIntent.hasMoveTarget );

	// Advance remaining 1.3s -> detonation at 1.8s total with Borg adaptation break + console detonation.
	overheat.TickThermalCores( 1.35f, false, dets );
	CHECK( dets.size() == 1u );
	CHECK( ApproxEq( dets[0].radius, 220.0f ) );
	CHECK( ApproxEq( dets[0].damage, 135.0f ) );
	CHECK( dets[0].breaksBorgAdaptation );
	CHECK( dets[0].detonatesConsoles );
	CHECK( overheat.GetActiveThermalCores().empty() );
	CHECK( ai.GetHazards().empty() );

	// Cooldown ticks 1.0x normally and 2.0x near cryo/replicator.
	const float cdBeforeNormal = overheat.GetThermalCoreCooldownSec();
	overheat.TickThermalCores( 2.0f, false, dets );
	CHECK( ApproxEq( overheat.GetThermalCoreCooldownSec(), cdBeforeNormal - 2.0f ) );

	const float cdBeforeCryo = overheat.GetThermalCoreCooldownSec();
	overheat.TickThermalCores( 3.0f, true, dets );
	CHECK( ApproxEq( overheat.GetThermalCoreCooldownSec(), cdBeforeCryo - 6.0f ) );

	// Drain remainder of cooldown near cryo and verify ejection allowed when overheated even with heat < 0.65.
	overheat.TickThermalCores( 5.0f, true, dets );
	CHECK( ApproxEq( overheat.GetThermalCoreCooldownSec(), 0.0f ) );
	overheat.SetWeaponThermalState( 0.40f, true );
	CHECK( overheat.CanEjectThermalCore( "CompressionRifle" ) );
	const float vacDir[3] = { 0.0f, 1.0f, 0.0f };
	CHECK( overheat.TryEjectThermalCore( "CompressionRifle", origin, vacDir, 200.0f, true, ev ) );
	CHECK( ApproxEq( overheat.GetWeaponThermalState().heat, 0.0f ) );
	CHECK( overheat.GetWeaponThermalState().phase == hz_sim::ThermalPhase::Nominal );

	// Vacuum toss has zero gravity (Z remains constant).
	overheat.TickThermalCores( 0.5f, false, dets );
	CHECK( overheat.GetActiveThermalCores().size() == 1u );
	CHECK( ApproxEq( overheat.GetActiveThermalCores()[0].pos[2], origin[2] ) );
	CHECK( ApproxEq( overheat.GetActiveThermalCores()[0].pos[1], origin[1] + 100.0f ) );
}

void TestBeamRicochetMath()
{
	const float start[3] = { 0.0f, 100.0f, 50.0f };
	const float dir45[3] = { 0.70710678f, -0.70710678f, 0.0f };
	const float hitPos[3] = { 100.0f, 0.0f, 50.0f };
	const float normalY[3] = { 0.0f, 1.0f, 0.0f };
	hz_sim::BeamRicochetResult res{};

	// Valid bounce 0 off kSurfForceField: r = d - 2(d.n)n = (+0.707, +0.707, 0), 0.85x dmg, +1.5u normal offset.
	CHECK( hz_sim::CombatHitPipeline::EvaluateBeamRicochet(
		start, dir45, hitPos, normalY, hz_sim::kSurfForceField, "", 0, 100.0f, res ) );
	CHECK( res.reflected );
	CHECK( ApproxEq( res.nextDir[0], 0.70710678f ) );
	CHECK( ApproxEq( res.nextDir[1], 0.70710678f ) );
	CHECK( ApproxEq( res.nextDir[2], 0.0f ) );
	CHECK( ApproxEq( res.nextOrigin[0], 100.0f ) );
	CHECK( ApproxEq( res.nextOrigin[1], 1.5f ) );
	CHECK( ApproxEq( res.nextOrigin[2], 50.0f ) );
	CHECK( ApproxEq( res.nextDamage, 85.0f ) );
	CHECK( res.nextBounceIndex == 1 );

	// Valid bounce 1 off material name "Deck_ForceField_01" -> 0.85x again (72.25).
	hz_sim::BeamRicochetResult res2{};
	CHECK( hz_sim::CombatHitPipeline::EvaluateBeamRicochet(
		res.nextOrigin, dir45, hitPos, normalY, 0u, "Deck_ForceField_01", res.nextBounceIndex, res.nextDamage, res2 ) );
	CHECK( res2.reflected );
	CHECK( ApproxEq( res2.nextDamage, 72.25f ) );
	CHECK( res2.nextBounceIndex == 2 );

	// Bounce 2 rejected (max 2 bounces: indices 0 and 1 only).
	hz_sim::BeamRicochetResult res3{};
	CHECK( !hz_sim::CombatHitPipeline::EvaluateBeamRicochet(
		res2.nextOrigin, dir45, hitPos, normalY, hz_sim::kSurfForceField, "shield_wall", res2.nextBounceIndex, res2.nextDamage, res3 ) );
	CHECK( !res3.reflected );

	// Rejected on normal non-reflective wall.
	CHECK( !hz_sim::CombatHitPipeline::EvaluateBeamRicochet(
		start, dir45, hitPos, normalY, 0u, "hull_bulkhead_metal", 0, 100.0f, res ) );

	// Rejected on head-on hit (|dot(d, n)| = 1.0 > 0.88).
	const float headOn[3] = { 0.0f, -1.0f, 0.0f };
	CHECK( !hz_sim::CombatHitPipeline::EvaluateBeamRicochet(
		start, headOn, hitPos, normalY, hz_sim::kSurfForceField, "mirror", 0, 100.0f, res ) );

	// Rejected on near-parallel grazing hit (|dot(d, n)| <= 0.05).
	const float grazing[3] = { 0.9995f, -0.0316f, 0.0f };
	CHECK( !hz_sim::CombatHitPipeline::EvaluateBeamRicochet(
		start, grazing, hitPos, normalY, hz_sim::kSurfForceField, "energy_barrier", 0, 100.0f, res ) );
}

void TestWeakPointModuleDestruction()
{
	auto& pipe = hz_sim::CombatHitPipeline::Get();
	auto& borg = hz_sim::BorgAdaptationManager::Get();
	auto& cloak = hz_sim::CloakSystemManager::Get();
	auto& ai = hz_sim::UnifiedAiSystem::Get();
	pipe.Reset();
	borg.Reset();
	cloak.Reset();
	ai.Reset();

	// 1. EvaluateEnemyWeakModule classification checks.
	hz_sim::EnemyWeakModule mod = hz_sim::EnemyWeakModule::None;
	float mult = 1.0f;

	CHECK( hz_sim::CombatHitPipeline::EvaluateEnemyWeakModule( "borg_drone", 0.68f, true, mod, mult ) );
	CHECK( mod == hz_sim::EnemyWeakModule::BorgShieldNode );
	CHECK( ApproxEq( mult, 1.35f ) );
	CHECK( !hz_sim::CombatHitPipeline::EvaluateEnemyWeakModule( "borg_drone", 0.68f, false, mod, mult ) );
	CHECK( !hz_sim::CombatHitPipeline::EvaluateEnemyWeakModule( "borg_drone", 0.40f, true, mod, mult ) );

	CHECK( hz_sim::CombatHitPipeline::EvaluateEnemyWeakModule( "romulan_commando", 0.46f, false, mod, mult ) );
	CHECK( mod == hz_sim::EnemyWeakModule::RomulanCloakGenerator );
	CHECK( ApproxEq( mult, 1.25f ) );
	CHECK( hz_sim::CombatHitPipeline::EvaluateEnemyWeakModule( "attrex_stealth", 0.50f, true, mod, mult ) );
	CHECK( mod == hz_sim::EnemyWeakModule::RomulanCloakGenerator );

	CHECK( hz_sim::CombatHitPipeline::EvaluateEnemyWeakModule( "sentry_turret", 0.72f, true, mod, mult ) );
	CHECK( mod == hz_sim::EnemyWeakModule::TurretOpticalSensor );
	CHECK( ApproxEq( mult, 1.40f ) );
	CHECK( !hz_sim::CombatHitPipeline::EvaluateEnemyWeakModule( "sentry_turret", 0.40f, true, mod, mult ) );

	// 2. Borg Shield Node shatters local drone adaptation for 12s while other drones stay adapted.
	const float borgPos[3] = { 100.0f, 100.0f, 0.0f };
	for ( int i = 0; i < 4; ++i )
	{
		borg.RecordHit( "Phaser", 0, 40.0f, false, borgPos );
	}
	CHECK( borg.IsAdaptedAt( "Phaser", 0, borgPos ) );

	// Drone 10 takes a chest Shield Node hit at t = 10.0s -> adaptation shattered for 12s (until 22.0s).
	hz_sim::DamageImpulse borgNodeHit{};
	borgNodeHit.targetEntNum = 10;
	borgNodeHit.origin[0] = borgPos[0];
	borgNodeHit.origin[1] = borgPos[1];
	borgNodeHit.origin[2] = borgPos[2];
	borgNodeHit.dir[0] = 1.0f;
	borgNodeHit.baseDamage = 50.0f;
	borgNodeHit.channel = hz_sim::DamageChannel::Energy;
	borgNodeHit.material = hz_sim::SurfaceMaterialKind::Flesh;
	borgNodeHit.targetIsBorg = true;
	borgNodeHit.weaponClass = "Phaser";
	borgNodeHit.freqBand = 0;
	borgNodeHit.targetClassOrModel = "char_borg_drone";
	borgNodeHit.hitRelHeight01 = 0.68f;
	borgNodeHit.frontHit = true;

	const hz_sim::HitResolutionResult resNode = pipe.Resolve( borgNodeHit, 10000 );
	CHECK( resNode.weakModule == hz_sim::EnemyWeakModule::BorgShieldNode );
	CHECK( !resNode.blockedByBorgAdaptation );
	CHECK( ApproxEq( resNode.finalDamage, 50.0f * 1.35f ) );
	CHECK( borg.IsDroneAdaptationBroken( 10, 15.0f ) );
	CHECK( !borg.IsDroneAdaptationBroken( 11, 15.0f ) );

	// Subsequent body hit on Drone 10 at t = 18.0s deals full damage.
	hz_sim::DamageImpulse bodyHit = borgNodeHit;
	bodyHit.hitRelHeight01 = 0.30f;
	const hz_sim::HitResolutionResult resDrone10 = pipe.Resolve( bodyHit, 18000 );
	CHECK( !resDrone10.blockedByBorgAdaptation );
	CHECK( ApproxEq( resDrone10.finalDamage, 50.0f ) );

	// Simultaneous body hit on Drone 11 at t = 18.0s is still blocked by Collective adaptation!
	bodyHit.targetEntNum = 11;
	const hz_sim::HitResolutionResult resDrone11 = pipe.Resolve( bodyHit, 18000 );
	CHECK( resDrone11.blockedByBorgAdaptation );
	CHECK( ApproxEq( resDrone11.finalDamage, 0.0f ) );

	// After 12s (t = 22.5s), Drone 10 adaptation is no longer broken and blocks again.
	CHECK( !borg.IsDroneAdaptationBroken( 10, 22.5f ) );
	bodyHit.targetEntNum = 10;
	const hz_sim::HitResolutionResult resDrone10Expired = pipe.Resolve( bodyHit, 22500 );
	CHECK( resDrone10Expired.blockedByBorgAdaptation );
	CHECK( ApproxEq( resDrone10Expired.finalDamage, 0.0f ) );

	// 3. Romulan Cloak Generator belt hit permanently breaks cloak.
	cloak.SetCloaked( 30, true );
	CHECK( cloak.GetState( 30 ) == hz_sim::CloakState::Cloaked );

	hz_sim::DamageImpulse romHit{};
	romHit.targetEntNum = 30;
	romHit.dir[0] = 1.0f;
	romHit.baseDamage = 40.0f;
	romHit.channel = hz_sim::DamageChannel::Energy;
	romHit.material = hz_sim::SurfaceMaterialKind::Flesh;
	romHit.targetIsCloaked = true;
	romHit.targetClassOrModel = "romulan_infiltrator";
	romHit.hitRelHeight01 = 0.45f;
	romHit.frontHit = true;

	const hz_sim::HitResolutionResult resRom = pipe.Resolve( romHit, 1000 );
	CHECK( resRom.weakModule == hz_sim::EnemyWeakModule::RomulanCloakGenerator );
	CHECK( ApproxEq( resRom.finalDamage, 40.0f * 1.25f ) );
	CHECK( cloak.IsCloakDestroyed( 30 ) );
	CHECK( cloak.GetState( 30 ) == hz_sim::CloakState::Revealed );

	// Attempting to re-cloak or ticking cloak system must NOT restore cloak.
	cloak.SetCloaked( 30, true );
	cloak.Tick( 10.0f );
	CHECK( cloak.GetState( 30 ) == hz_sim::CloakState::Revealed );
	CHECK( cloak.IsCloakDestroyed( 30 ) );

	// 4. Turret Optical Sensor hit triggers 8s blind berserk state.
	ai.Tick( 5.0f );
	hz_sim::DamageImpulse turretHit{};
	turretHit.targetEntNum = 40;
	turretHit.dir[0] = 1.0f;
	turretHit.baseDamage = 50.0f;
	turretHit.channel = hz_sim::DamageChannel::Energy;
	turretHit.material = hz_sim::SurfaceMaterialKind::Metal;
	turretHit.targetClassOrModel = "defense_turret";
	turretHit.hitRelHeight01 = 0.75f;
	turretHit.frontHit = true;

	const hz_sim::HitResolutionResult resTurret = pipe.Resolve( turretHit, 5000 );
	CHECK( resTurret.weakModule == hz_sim::EnemyWeakModule::TurretOpticalSensor );
	CHECK( ApproxEq( resTurret.finalDamage, 50.0f * 1.40f ) );
	CHECK( ai.IsTurretBlindBerserk( 40 ) );

	ai.Tick( 12.5f ); // 7.5s elapsed -> still blind berserk
	CHECK( ai.IsTurretBlindBerserk( 40 ) );
	ai.Tick( 13.1f ); // 8.1s elapsed -> expired
	CHECK( !ai.IsTurretBlindBerserk( 40 ) );
}

} // namespace

int main()
{
	TestThermalCoreEjectionAndAiPanic();
	TestBeamRicochetMath();
	TestWeakPointModuleDestruction();

	if ( g_failures )
	{
		std::fprintf( stderr, "comb01_tactical_combat_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	std::printf( "comb01_tactical_combat_test: %d checks passed\n", g_checks );
	return 0;
}
