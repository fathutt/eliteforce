/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/game/sim/zerog_system.h"
#include "src/game/sim/hull_breach.h"
#include "src/game/sim/eps_grid.h"
#include "src/game/sim/transporter_enhancer.h"

#include <climits>
#include <cmath>
#include <cstdio>
#include <limits>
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

bool Near( float a, float b, float eps = 1e-2f )
{
	return std::fabs( a - b ) <= eps;
}

void TestZeroGMagLockAndEva()
{
	auto& zg = hz_sim::ZeroGSystem::Get();
	auto& eps = hz_sim::EpsGridManager::Get();
	zg.Reset();
	eps.Reset();

	const float mins[3] = { -100.0f, -100.0f, 0.0f };
	const float maxs[3] = { 100.0f, 100.0f, 200.0f };
	zg.RegisterZone( 10, mins, maxs, false, true, true );

	const float inside[3] = { 0.0f, 0.0f, 64.0f };
	const float outside[3] = { 500.0f, 0.0f, 64.0f };
	CHECK( zg.IsPointInZeroG( inside ) );
	CHECK( zg.IsPointInVacuum( inside ) );
	CHECK( !zg.IsPointInZeroG( outside ) );
	CHECK( !zg.IsPointInVacuum( outside ) );

	// Borg mag-boots stay floor-bound in 0-G; unbooted actors float.
	CHECK( !zg.ShouldEntityFloat( inside, true ) );
	CHECK( zg.ShouldEntityFloat( inside, false ) );
	CHECK( zg.ShouldSuppressFireOrSmokeAt( inside ) );

	// Gravity generator restore & damage/repair.
	zg.RegisterGravityGenerator( 20, inside, 10, true, 100.0f );
	CHECK( !zg.IsPointInZeroG( inside ) );
	CHECK( zg.DamageGravityGenerator( 20, 120.0f ) );
	CHECK( zg.IsPointInZeroG( inside ) );
	CHECK( zg.TryFieldRepairAt( inside, 60.0f ) );
	CHECK( !zg.IsPointInZeroG( inside ) );

	// Mag-Lock preference toggle.
	CHECK( zg.IsMagLockPreferred() );
	zg.ToggleMagLock();
	CHECK( !zg.IsMagLockPreferred() );
	zg.ToggleMagLock();
	CHECK( zg.IsMagLockPreferred() );

	// Mag-Leap velocity & gyro stabilizer (+25%) + max range (768u).
	const float leapStart[3] = { 0.0f, 0.0f, 0.0f };
	const float leapTarget[3] = { 400.0f, 0.0f, 0.0f };
	const float leapTooFar[3] = { 900.0f, 0.0f, 0.0f };
	float vel[3]{};
	CHECK( zg.ComputeMagLeapVelocity( leapStart, leapTarget, false, vel ) );
	CHECK( Near( vel[0], 850.0f ) && Near( vel[1], 0.0f ) && Near( vel[2], 0.0f ) );
	CHECK( zg.ComputeMagLeapVelocity( leapStart, leapTarget, true, vel ) );
	CHECK( Near( vel[0], 850.0f * 1.25f ) );
	CHECK( !zg.ComputeMagLeapVelocity( leapStart, leapTooFar, false, vel ) );
}

void TestHullBreachAndVacuumPull()
{
	auto& zg = hz_sim::ZeroGSystem::Get();
	auto& hb = hz_sim::HullBreachManager::Get();
	auto& eps = hz_sim::EpsGridManager::Get();
	zg.Reset();
	hb.Reset();
	eps.Reset();

	const float winPos[3] = { 100.0f, 0.0f, 0.0f };
	hb.RegisterWindow( 1, winPos, 100.0f );
	CHECK( hb.ApplyDamage( 1, 40.0f ) == hz_sim::HullBreachStage::Cracked );
	CHECK( hb.ApplyDamage( 1, 70.0f ) == hz_sim::HullBreachStage::Breached );
	CHECK( zg.IsPointInVacuum( winPos ) );

	std::vector<hz_sim::BreachHazardSphere> hazards;
	zg.GetActiveBreachHazards( hazards );
	CHECK( hazards.size() == 1u );
	CHECK( hazards[0].id == 1 && Near( hazards[0].radius, 512.0f ) );

	// Radial vacuum pull toward breach within 512u, zero outside.
	const float nearPos[3] = { 356.0f, 0.0f, 0.0f }; // 256u away -> half strength (325 u/s toward -X)
	const float farPos[3] = { 700.0f, 0.0f, 0.0f };
	float pull[3]{};
	CHECK( zg.ComputeBreachPull( nearPos, pull ) );
	CHECK( Near( pull[0], -325.0f ) && Near( pull[1], 0.0f ) && Near( pull[2], 0.0f ) );
	CHECK( !zg.ComputeBreachPull( farPos, pull ) );

	// O2 drain in vacuum & recharge in pressurized area.
	float o2 = 100.0f;
	zg.UpdatePlayerO2( o2, true, 2.0f );
	CHECK( Near( o2, 93.0f ) );
	zg.UpdatePlayerO2( o2, false, 1.0f );
	CHECK( Near( o2, 100.0f ) );

	// Forcefields offline (< 15 MW) prevents emergency seal until restored.
	CHECK( eps.SetChannelAllocation( hz_sim::EpsChannel::Forcefields, 10 ) );
	CHECK( !eps.AreForcefieldsPowered() );
	hb.Tick( 7.0f );
	const hz_sim::HullBreachState* st = hb.GetWindow( 1 );
	CHECK( st && st->stage == hz_sim::HullBreachStage::Breached );
	CHECK( zg.IsPointInVacuum( winPos ) );

	// Restore forcefields -> emergency seal completes and clears hazard.
	CHECK( eps.SetChannelAllocation( hz_sim::EpsChannel::Forcefields, 25 ) );
	hb.Tick( 0.1f );
	st = hb.GetWindow( 1 );
	CHECK( st && st->stage == hz_sim::HullBreachStage::Sealed );
	CHECK( !zg.IsPointInVacuum( winPos ) );
	zg.GetActiveBreachHazards( hazards );
	CHECK( hazards.empty() );

	// Exact 6.5s seal timer cadence without premature seal before 6.5s.
	const float win2Pos[3] = { 200.0f, 0.0f, 0.0f };
	hb.RegisterWindow( 2, win2Pos, 100.0f );
	CHECK( hb.ApplyDamage( 2, 100.0f ) == hz_sim::HullBreachStage::Breached );
	hb.Tick( 6.0f );
	st = hb.GetWindow( 2 );
	CHECK( st && st->stage == hz_sim::HullBreachStage::Breached );
	hb.Tick( 0.6f );
	st = hb.GetWindow( 2 );
	CHECK( st && st->stage == hz_sim::HullBreachStage::Sealed );
}

void TestEpsGridCoupling()
{
	auto& eps = hz_sim::EpsGridManager::Get();
	auto& zg = hz_sim::ZeroGSystem::Get();
	zg.Reset();
	eps.Reset();

	CHECK( eps.GetBudgetMW() == 100 );
	CHECK( eps.AreForcefieldsPowered() );
	CHECK( eps.IsGravityPowered() );
	CHECK( !eps.IsBlackout() );

	// Budget overflow rejected (including INT_MAX signed overflow guard).
	CHECK( !eps.SetChannelAllocation( hz_sim::EpsChannel::Forcefields, 50 ) );
	CHECK( !eps.SetChannelAllocation( hz_sim::EpsChannel::Forcefields, INT_MAX ) );
	CHECK( eps.GetChannelAllocation( hz_sim::EpsChannel::Forcefields ) == 25 );

	// LightingSensors < 15 MW triggers Blackout.
	CHECK( eps.SetChannelAllocation( hz_sim::EpsChannel::LightingSensors, 10 ) );
	CHECK( eps.IsBlackout() );
	CHECK( eps.SetChannelAllocation( hz_sim::EpsChannel::LightingSensors, 0 ) );
	CHECK( eps.IsBlackout() );
	CHECK( eps.SetChannelAllocation( hz_sim::EpsChannel::Forcefields, 50 ) );
	CHECK( eps.AreForcefieldsPowered() );

	// Gravity < 15 MW triggers Zero-G globally.
	const float deckPos[3] = { 0.0f, 0.0f, 0.0f };
	CHECK( !zg.IsPointInZeroG( deckPos ) );
	CHECK( eps.SetChannelAllocation( hz_sim::EpsChannel::Gravity, 10 ) );
	CHECK( !eps.IsGravityPowered() );
	CHECK( zg.IsPointInZeroG( deckPos ) );

	// Profile cycling & terminal repair.
	eps.Reset();
	CHECK( eps.CycleProfile() == hz_sim::EpsProfile::Combat );
	CHECK( eps.CycleProfile() == hz_sim::EpsProfile::LifeSupport );
	CHECK( eps.CycleProfile() == hz_sim::EpsProfile::StealthBlackout );
	CHECK( eps.IsBlackout() );

	eps.RegisterTerminal( 5, deckPos, 100.0f );
	CHECK( eps.DamageTerminal( 5, 100.0f ) );
	CHECK( zg.TryFieldRepairAt( deckPos, 60.0f ) );
	CHECK( !eps.GetTerminal( 5 )->damaged );
}

void TestTransporterEnhancers()
{
	auto& tr = hz_sim::TransporterEnhancerManager::Get();
	tr.Reset();

	const float zMin[3] = { -200.0f, -200.0f, -50.0f };
	const float zMax[3] = { 300.0f, 300.0f, 150.0f };
	tr.RegisterInterferenceZone( 1, zMin, zMax, true );
	const float p0[3] = { 0.0f, 0.0f, 0.0f };
	CHECK( tr.IsPointInInterference( p0 ) );
	CHECK( !tr.CanBeamAt( p0 ) );

	// Too-close tripods (< 64u) fail triangle validation.
	const float close1[3] = { 30.0f, 0.0f, 0.0f };
	const float close2[3] = { 15.0f, 25.0f, 0.0f };
	CHECK( tr.PlaceEnhancer( p0 ) == 1 );
	CHECK( tr.PlaceEnhancer( close1 ) == 2 );
	CHECK( tr.PlaceEnhancer( close2 ) == 3 );
	CHECK( !tr.IsTriangleValid() );
	CHECK( !tr.ExecuteBeamAction( hz_sim::EnhancerBeamAction::SupplyCrate ) );

	// Collinear points (zero-area) and NaN coordinates must fail triangle validation.
	tr.ClearEnhancers();
	const float col1[3] = { 100.0f, 0.0f, 0.0f };
	const float col2[3] = { 200.0f, 0.0f, 0.0f };
	CHECK( tr.PlaceEnhancer( p0 ) == 1 );
	CHECK( tr.PlaceEnhancer( col1 ) == 2 );
	CHECK( tr.PlaceEnhancer( col2 ) == 3 );
	CHECK( !tr.IsTriangleValid() );

	tr.ClearEnhancers();
	const float nanPt[3] = { std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f };
	CHECK( tr.PlaceEnhancer( p0 ) == 1 );
	CHECK( tr.PlaceEnhancer( col1 ) == 2 );
	CHECK( tr.PlaceEnhancer( nanPt ) == 3 );
	CHECK( !tr.IsTriangleValid() );

	// Valid triangle (64u..640u) allows beaming inside interference zone.
	tr.ClearEnhancers();
	const float p1[3] = { 128.0f, 0.0f, 0.0f };
	const float p2[3] = { 64.0f, 110.0f, 0.0f };
	CHECK( tr.PlaceEnhancer( p0 ) == 1 );
	CHECK( tr.PlaceEnhancer( p1 ) == 2 );
	CHECK( !tr.IsTriangleValid() );
	CHECK( tr.PlaceEnhancer( p2 ) == 3 );
	CHECK( tr.IsTriangleValid() );
	CHECK( tr.CanBeamAt( p0 ) );
	CHECK( tr.ExecuteBeamAction( hz_sim::EnhancerBeamAction::SupplyCrate ) );
	CHECK( tr.ExecuteBeamAction( hz_sim::EnhancerBeamAction::Reinforcement ) );
	CHECK( tr.ExecuteBeamAction( hz_sim::EnhancerBeamAction::EvacuateWounded ) );
	CHECK( tr.GetSupplyCrateCount() == 1 );
	CHECK( tr.GetReinforcementRequests() == 1 );
	CHECK( tr.GetEvacuationCount() == 1 );
}

void TestStateRoundTrip()
{
	auto& zg = hz_sim::ZeroGSystem::Get();
	auto& hb = hz_sim::HullBreachManager::Get();
	auto& eps = hz_sim::EpsGridManager::Get();
	auto& tr = hz_sim::TransporterEnhancerManager::Get();

	zg.Reset();
	hb.Reset();
	eps.Reset();
	tr.Reset();

	const float p[3] = { 50.0f, 60.0f, 70.0f };
	zg.SetZoneGravity( 0, false );
	zg.ToggleMagLock();
	hb.RegisterWindow( 7, p, 100.0f );
	hb.ApplyDamage( 7, 100.0f );
	eps.SetChannelAllocation( hz_sim::EpsChannel::LightingSensors, 5 );
	tr.PlaceEnhancer( p );

	std::vector<uint8_t> zgBuf, hbBuf, epsBuf, trBuf;
	zg.SerializeState( zgBuf );
	hb.SerializeState( hbBuf );
	eps.SerializeState( epsBuf );
	tr.SerializeState( trBuf );

	zg.Reset();
	hb.Reset();
	eps.Reset();
	tr.Reset();

	CHECK( zg.DeserializeState( zgBuf ) );
	CHECK( hb.DeserializeState( hbBuf ) );
	CHECK( eps.DeserializeState( epsBuf ) );
	CHECK( tr.DeserializeState( trBuf ) );

	CHECK( zg.IsPointInZeroG( p ) );
	CHECK( !zg.IsMagLockPreferred() );
	CHECK( hb.GetWindow( 7 ) && hb.GetWindow( 7 )->stage == hz_sim::HullBreachStage::Breached );
	CHECK( zg.IsPointInVacuum( p ) );
	CHECK( eps.IsBlackout() );
	CHECK( tr.GetPlacedCount() == 1 );
}

} // namespace

int main()
{
	TestZeroGMagLockAndEva();
	TestHullBreachAndVacuumPull();
	TestEpsGridCoupling();
	TestTransporterEnhancers();
	TestStateRoundTrip();

	if ( g_failures )
	{
		std::fprintf( stderr, "zerog_eps_trans_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	std::printf( "zerog_eps_trans_test: %d checks passed\n", g_checks );
	return 0;
}
