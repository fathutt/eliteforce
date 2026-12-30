/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/game/sim/combat_hit_pipeline.h"
#include "src/game/sim/transporter_enhancer.h"
#include "src/game/sim/weapon_overheat.h"

#include <cmath>
#include <cstdint>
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

// Mock solid vertical wall at x = 100 facing -X (normal = {-1, 0, 0}).
float g_mockWallX = 100.0f;

void MockThermalCoreWallTrace( const float start[3],
							   const float end[3],
							   float radius,
							   hz_sim::ThermalCoreTraceHit& out )
{
	out = hz_sim::ThermalCoreTraceHit{};
	out.endPos[0] = end[0];
	out.endPos[1] = end[1];
	out.endPos[2] = end[2];

	const float planeX = g_mockWallX - radius;
	if ( start[0] <= planeX && end[0] > planeX )
	{
		const float dx = end[0] - start[0];
		const float frac = ( dx > 1e-5f ) ? ( ( planeX - start[0] ) / dx ) : 0.0f;
		out.hit = true;
		out.fraction = std::fmax( 0.0f, std::fmin( 1.0f, frac ) );
		out.endPos[0] = start[0] + ( end[0] - start[0] ) * out.fraction;
		out.endPos[1] = start[1] + ( end[1] - start[1] ) * out.fraction;
		out.endPos[2] = start[2] + ( end[2] - start[2] ) * out.fraction;
		out.normal[0] = -1.0f;
		out.normal[1] = 0.0f;
		out.normal[2] = 0.0f;
	}
}

void MockTransporterWallTrace( const float start[3],
							   const float end[3],
							   const float mins[3],
							   const float maxs[3],
							   hz_sim::TransporterTraceHit& out )
{
	out = hz_sim::TransporterTraceHit{};
	out.endPos[0] = end[0];
	out.endPos[1] = end[1];
	out.endPos[2] = end[2];

	const float halfX = maxs ? maxs[0] : 18.0f;
	(void)mins;
	const float planeX = g_mockWallX - halfX;
	if ( start[0] > planeX )
	{
		out.hit = true;
		out.startSolid = true;
		out.fraction = 0.0f;
		out.endPos[0] = start[0];
		out.endPos[1] = start[1];
		out.endPos[2] = start[2];
		out.normal[0] = -1.0f;
		out.normal[1] = 0.0f;
		out.normal[2] = 0.0f;
		return;
	}
	if ( end[0] > planeX )
	{
		const float dx = end[0] - start[0];
		const float frac = ( dx > 1e-5f ) ? ( ( planeX - start[0] ) / dx ) : 0.0f;
		out.hit = true;
		out.fraction = std::fmax( 0.0f, std::fmin( 1.0f, frac ) );
		out.endPos[0] = start[0] + ( end[0] - start[0] ) * out.fraction;
		out.endPos[1] = start[1] + ( end[1] - start[1] ) * out.fraction;
		out.endPos[2] = start[2] + ( end[2] - start[2] ) * out.fraction;
		out.normal[0] = -1.0f;
		out.normal[1] = 0.0f;
		out.normal[2] = 0.0f;
	}
}

void TestThermalCoreWallBounceAndSerialization()
{
	auto& overheat = hz_sim::WeaponOverheatSystem::Get();
	overheat.Reset();
	g_mockWallX = 100.0f;
	overheat.SetTraceCallback( &MockThermalCoreWallTrace );

	const float origin[3] = { 50.0f, 0.0f, 64.0f };
	const float dir[3] = { 1.0f, 0.2f, 0.0f };
	overheat.SetWeaponThermalState( 0.85f, false );

	hz_sim::ThermalCoreEvent ev{};
	CHECK( overheat.TryEjectThermalCore( "Phaser", origin, dir, 400.0f, true, ev ) );
	CHECK( overheat.GetActiveThermalCores().size() == 1u );
	const float initVx = overheat.GetActiveThermalCores()[0].vel[0];
	const float initVy = overheat.GetActiveThermalCores()[0].vel[1];
	CHECK( initVx > 300.0f );

	// Tick 0.25s: unblocked X would reach ~148, well past wall at x=100.
	std::vector<hz_sim::ThermalCoreDetonation> dets;
	overheat.TickThermalCores( 0.25f, false, dets );
	CHECK( dets.empty() );
	CHECK( overheat.GetActiveThermalCores().size() == 1u );

	const auto& core = overheat.GetActiveThermalCores()[0];
	// Must clamp before the wall (endPos = 94, normal = -1, +normal*6.5 = 87.5) and bounce back (-X).
	CHECK( core.pos[0] < g_mockWallX );
	CHECK( ApproxEq( core.pos[0], 87.5f, 0.1f ) );
	CHECK( core.vel[0] < 0.0f );
	CHECK( ApproxEq( core.vel[0], -initVx * 0.45f, 0.5f ) );
	CHECK( ApproxEq( core.vel[1], initVy * 0.80f, 0.5f ) );

	// Serialize and restore state cleanly.
	overheat.SetWeaponThermalState( 0.42f, false );
	std::vector<uint8_t> blob;
	overheat.SerializeState( blob );
	CHECK( !blob.empty() );

	overheat.Reset();
	CHECK( overheat.GetActiveThermalCores().empty() );
	CHECK( ApproxEq( overheat.GetThermalCoreCooldownSec(), 0.0f ) );

	CHECK( overheat.DeserializeState( blob ) );
	CHECK( overheat.GetActiveThermalCores().size() == 1u );
	CHECK( ApproxEq( overheat.GetActiveThermalCores()[0].pos[0], 87.5f, 0.1f ) );
	CHECK( ApproxEq( overheat.GetActiveThermalCores()[0].vel[0], -initVx * 0.45f, 0.5f ) );
	CHECK( ApproxEq( overheat.GetWeaponThermalState().heat, 0.42f, 1e-3f ) );
	CHECK( overheat.GetThermalCoreCooldownSec() > 13.0f );

	// Truncated buffer rejected without corrupting state.
	std::vector<uint8_t> bad( blob.begin(), blob.begin() + 4 );
	CHECK( !overheat.DeserializeState( bad ) );
	CHECK( overheat.GetActiveThermalCores().size() == 1u );

	overheat.SetTraceCallback( nullptr );
	overheat.Reset();
}

void TestSiteToSiteBlinkWallClampAndSupplyCrate()
{
	auto& tr = hz_sim::TransporterEnhancerManager::Get();
	tr.Reset();
	g_mockWallX = 200.0f;
	tr.SetTraceCallback( &MockTransporterWallTrace );

	// Player at x=0 aiming through wall at x=200 toward x=500 -> clamped cleanly before wall.
	const float playerPos[3] = { 0.0f, 0.0f, 0.0f };
	const float aimThroughWall[3] = { 500.0f, 0.0f, 0.0f };
	hz_sim::TacticalTransportResult res{};
	CHECK( tr.TriggerTacticalTransport(
		hz_sim::TacticalTransportAction::SiteToSiteBlink, playerPos, aimThroughWall, 0.0f, 10.0f, res ) );
	CHECK( res.succeeded );
	// Plane at 200 - 18 = 182, + normal(-1)*2 = 180. Never teleports past x=200!
	CHECK( res.targetPos[0] < g_mockWallX );
	CHECK( ApproxEq( res.targetPos[0], 180.0f, 0.1f ) );

	// Player pressed right against wall (x=179): clamped dest is 180 (moved 1u < 8u) -> blink fails safely.
	const float againstWallPos[3] = { 179.0f, 0.0f, 0.0f };
	CHECK( !tr.TriggerTacticalTransport(
		hz_sim::TacticalTransportAction::SiteToSiteBlink, againstWallPos, aimThroughWall, 0.0f, 40.0f, res ) );
	CHECK( !res.succeeded );

	// BeamSupplyCrate creates a grounded ActiveSupplyCrate clamped before wall, pickable by player.
	CHECK( tr.TriggerTacticalTransport(
		hz_sim::TacticalTransportAction::BeamSupplyCrate, playerPos, aimThroughWall, 0.0f, 50.0f, res ) );
	CHECK( res.succeeded );
	CHECK( tr.GetActiveSupplyCrate().active );
	CHECK( tr.GetActiveSupplyCrate().pos[0] < g_mockWallX );
	CHECK( ApproxEq( tr.GetActiveSupplyCrate().healthBonus, 35.0f ) );
	CHECK( ApproxEq( tr.GetActiveSupplyCrate().armorBonus, 20.0f ) );
	CHECK( ApproxEq( tr.GetActiveSupplyCrate().ammoRefillFrac, 0.50f ) );

	// Out-of-range pickup fails; in-range pickup succeeds and consumes crate.
	hz_sim::SupplyCratePickupResult pickup{};
	CHECK( !tr.TryPickupSupplyCrate( playerPos, 48.0f, pickup ) );
	CHECK( !pickup.pickedUp );
	CHECK( tr.GetActiveSupplyCrate().active );

	const float nearCrate[3] = { tr.GetActiveSupplyCrate().pos[0] - 20.0f, 0.0f, 0.0f };
	CHECK( tr.TryPickupSupplyCrate( nearCrate, 64.0f, pickup ) );
	CHECK( pickup.pickedUp );
	CHECK( ApproxEq( pickup.healthBonus, 35.0f ) );
	CHECK( ApproxEq( pickup.armorBonus, 20.0f ) );
	CHECK( ApproxEq( pickup.ammoRefillFrac, 0.50f ) );
	CHECK( !tr.GetActiveSupplyCrate().active );

	tr.SetTraceCallback( nullptr );
	tr.Reset();
}

void TestTacticalTurretFiringAndSerialization()
{
	auto& tr = hz_sim::TransporterEnhancerManager::Get();
	tr.Reset();
	tr.SetTraceCallback( nullptr );

	const float playerPos[3] = { 0.0f, 0.0f, 0.0f };
	const float aimPos[3] = { 100.0f, 0.0f, 0.0f };
	hz_sim::TacticalTransportResult deployRes{};
	CHECK( tr.TriggerTacticalTransport(
		hz_sim::TacticalTransportAction::BeamAutoTurret, playerPos, aimPos, 0.0f, 10.0f, deployRes ) );
	CHECK( deployRes.succeeded );
	CHECK( tr.GetTacticalTurret().active );

	// Target beyond 640u range rejected.
	const float farEnemy[3] = { 800.0f, 0.0f, 32.0f };
	hz_sim::TacticalTurretShot shot{};
	CHECK( !tr.TryFireTacticalTurret( 10.1f, 42, farEnemy, shot ) );

	// Target within 640u range fires cleanly.
	const float nearEnemy[3] = { 400.0f, 0.0f, 32.0f };
	CHECK( tr.TryFireTacticalTurret( 10.1f, 42, nearEnemy, shot ) );
	CHECK( shot.targetEntNum == 42 );
	CHECK( ApproxEq( shot.damage, 18.0f ) );
	CHECK( ApproxEq( shot.from[0], 100.0f ) );
	CHECK( ApproxEq( shot.to[0], 400.0f ) );

	// Cadence guard (0.45s) rejects immediate refire at +0.20s.
	tr.TickTacticalTransports( 0.20f, 10.3f );
	CHECK( !tr.TryFireTacticalTurret( 10.3f, 42, nearEnemy, shot ) );

	// Serialize tactical turret + supply crate + cooldowns, reset, and deserialize.
	CHECK( tr.TriggerTacticalTransport(
		hz_sim::TacticalTransportAction::BeamSupplyCrate, playerPos, aimPos, 0.0f, 10.3f, deployRes ) );
	CHECK( tr.GetActiveSupplyCrate().active );

	std::vector<uint8_t> blob;
	tr.SerializeState( blob );
	CHECK( !blob.empty() );

	tr.Reset();
	CHECK( !tr.GetTacticalTurret().active );
	CHECK( !tr.GetActiveSupplyCrate().active );

	CHECK( tr.DeserializeState( blob ) );
	CHECK( tr.GetTacticalTurret().active );
	CHECK( ApproxEq( tr.GetTacticalTurret().pos[0], 100.0f ) );
	CHECK( tr.GetActiveSupplyCrate().active );
	CHECK( ApproxEq( tr.GetActiveSupplyCrate().pos[0], 100.0f ) );
	CHECK( tr.GetTacticalCooldownRemaining( hz_sim::TacticalTransportAction::BeamAutoTurret, 10.3f ) > 34.0f );

	// Still on fire interval right after restore, then fires once >= 0.45s has elapsed.
	CHECK( !tr.TryFireTacticalTurret( 10.3f, 42, nearEnemy, shot ) );
	tr.TickTacticalTransports( 0.30f, 10.6f );
	CHECK( tr.TryFireTacticalTurret( 10.6f, 42, nearEnemy, shot ) );

	// Expire turret after 30s -> cannot fire anymore.
	tr.TickTacticalTransports( 31.0f, 41.6f );
	CHECK( !tr.GetTacticalTurret().active );
	CHECK( !tr.TryFireTacticalTurret( 42.2f, 42, nearEnemy, shot ) );
}

void TestComboPrimersSerializationAndClear()
{
	auto& pipe = hz_sim::CombatHitPipeline::Get();
	pipe.Reset();

	pipe.PrimeTargetForCombo( 17, hz_sim::ComboPrimerKind::EpsOverload, 7.0f, 10.0f );
	pipe.PrimeTargetForCombo( 23, hz_sim::ComboPrimerKind::TachyonExpose, 6.0f, 10.0f );
	pipe.PrimeTargetForCombo( 31, hz_sim::ComboPrimerKind::SuppressPin, 5.0f, 10.0f );

	CHECK( pipe.GetActivePrimer( 17, 12.0f ) == hz_sim::ComboPrimerKind::EpsOverload );
	CHECK( pipe.GetActivePrimer( 23, 12.0f ) == hz_sim::ComboPrimerKind::TachyonExpose );
	CHECK( pipe.GetActivePrimer( 31, 12.0f ) == hz_sim::ComboPrimerKind::SuppressPin );

	std::vector<uint8_t> blob;
	pipe.SerializeComboPrimers( blob );
	CHECK( !blob.empty() );

	pipe.ClearComboPrimers();
	CHECK( pipe.GetActivePrimer( 17, 12.0f ) == hz_sim::ComboPrimerKind::None );
	CHECK( pipe.GetActivePrimer( 23, 12.0f ) == hz_sim::ComboPrimerKind::None );
	CHECK( pipe.GetActivePrimer( 31, 12.0f ) == hz_sim::ComboPrimerKind::None );

	CHECK( pipe.DeserializeComboPrimers( blob ) );
	CHECK( pipe.GetActivePrimer( 17, 12.0f ) == hz_sim::ComboPrimerKind::EpsOverload );
	CHECK( pipe.GetActivePrimer( 23, 12.0f ) == hz_sim::ComboPrimerKind::TachyonExpose );
	CHECK( pipe.GetActivePrimer( 31, 12.0f ) == hz_sim::ComboPrimerKind::SuppressPin );
	CHECK( pipe.GetActivePrimer( 31, 15.5f ) == hz_sim::ComboPrimerKind::None );

	// Truncated buffer rejected without clobbering existing primers.
	std::vector<uint8_t> bad( blob.begin(), blob.begin() + 3 );
	CHECK( !pipe.DeserializeComboPrimers( bad ) );
	CHECK( pipe.GetActivePrimer( 17, 12.0f ) == hz_sim::ComboPrimerKind::EpsOverload );

	pipe.Reset();
	CHECK( pipe.GetActivePrimer( 17, 12.0f ) == hz_sim::ComboPrimerKind::None );
}

} // namespace

int main()
{
	TestThermalCoreWallBounceAndSerialization();
	TestSiteToSiteBlinkWallClampAndSupplyCrate();
	TestTacticalTurretFiringAndSerialization();
	TestComboPrimersSerializationAndClear();

	if ( g_failures )
	{
		std::fprintf( stderr, "sim01_reality_wiring_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	std::printf( "sim01_reality_wiring_test: %d checks passed\n", g_checks );
	return 0;
}
