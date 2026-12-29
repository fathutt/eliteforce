/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/game/cgame/cg_dmg_cascade.h"
#include "src/game/sim/dmg_cascade.h"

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

struct MockSink
{
	int extinguishCalls = 0;
	int sparkCalls = 0;
	int gasJetCalls = 0;
	int decalCalls = 0;
	int dfoScorchCalls = 0;
	int breakableCalls = 0;
	int glassShatterCalls = 0;
	int hullSectionCalls = 0;
	int shakeCalls = 0;
	float lastExtinguishOrigin[3]{};
	float lastExtinguishRadius = 0.0f;
	bool lastSparksInVacuum = false;
};

void OnExtinguish( const float origin[3], float radius, void* user )
{
	auto* s = static_cast<MockSink*>( user );
	++s->extinguishCalls;
	s->lastExtinguishOrigin[0] = origin[0];
	s->lastExtinguishOrigin[1] = origin[1];
	s->lastExtinguishOrigin[2] = origin[2];
	s->lastExtinguishRadius = radius;
}

void OnSparks( const float[3], const float[3], int, bool inVacuum, void* user )
{
	auto* s = static_cast<MockSink*>( user );
	++s->sparkCalls;
	s->lastSparksInVacuum = inVacuum;
}

void OnGasJet( const float[3], const float[3], float, void* user )
{
	++static_cast<MockSink*>( user )->gasJetCalls;
}

void OnDecal( const float[3], const float[3], float, bool, void* user )
{
	++static_cast<MockSink*>( user )->decalCalls;
}

void OnDfoScorch( int, const float[3], const float[3], float, bool, void* user )
{
	++static_cast<MockSink*>( user )->dfoScorchCalls;
}

void OnBreakable( const float[3], const float[3], int, bool, void* user )
{
	++static_cast<MockSink*>( user )->breakableCalls;
}

void OnGlass( const float[3], const float[3], float, void* user )
{
	++static_cast<MockSink*>( user )->glassShatterCalls;
}

void OnHullSection( const float[3], const float[3], float, void* user )
{
	++static_cast<MockSink*>( user )->hullSectionCalls;
}

void OnShake( float, int, void* user )
{
	++static_cast<MockSink*>( user )->shakeCalls;
}

void TestCascadeSequence()
{
	auto& dmg = hz_sim::DmgCascadeManager::Get();
	dmg.Reset();

	const float org[3] = { 0.0f, 0.0f, 64.0f };
	const float dir[3] = { 1.0f, 0.0f, 0.0f };
	dmg.TriggerImpactCascade( org, dir, 3, 1000 );

	std::vector<hz_sim::DmgPanelEvent> evs;
	dmg.Tick( 1000 );
	dmg.PopPendingExtinguishEvents( evs );
	CHECK( evs.size() == 1 );

	dmg.Tick( 1500 );
	dmg.PopPendingExtinguishEvents( evs );
	CHECK( evs.size() == 2 );
}

void TestCgameThreeTierDamageCascade()
{
	MockSink sink;
	cg_dmg::DmgCascadeCallbacks cb;
	cb.extinguishScreenLight = OnExtinguish;
	cb.emitSparks = OnSparks;
	cb.emitGasJet = OnGasJet;
	cb.addWorldDecal = OnDecal;
	cb.addDfoScorch = OnDfoScorch;
	cb.spawnBreakableDebris = OnBreakable;
	cb.spawnGlassShatter = OnGlass;
	cb.spawnHullSectionDebris = OnHullSection;
	cb.screenShake = OnShake;
	cb.user = &sink;

	cg_dmg::CgDmgCascade ctrl;
	ctrl.SetCallbacks( cb );

	const float org[3] = { 100.0f, 200.0f, 48.0f };
	const float nrm[3] = { 0.0f, 1.0f, 0.0f };

	// Tier 1: world beam scorch + exterior .dfo crater with pressurized gas jet.
	ctrl.EmitBeamScorch( org, nrm, 0, 12.0f, false );
	CHECK( sink.decalCalls == 1 );
	CHECK( sink.sparkCalls == 1 );

	ctrl.EmitHullCrater( org, nrm, 42, 28.0f, 1000, 500 );
	CHECK( sink.dfoScorchCalls == 1 );
	CHECK( ctrl.ActiveJetCount() == 1 );
	ctrl.StepJets( 1000 );
	CHECK( sink.gasJetCalls == 1 );
	ctrl.StepJets( 1600 );
	CHECK( ctrl.ActiveJetCount() == 0 );

	// Tier 2: console/EPS explosion extinguishes screenLight and spawns breakable chunks.
	ctrl.TriggerPanelExplosion( org, nrm, 96.0f, true );
	CHECK( sink.extinguishCalls == 1 );
	CHECK( sink.lastExtinguishRadius == 96.0f );
	CHECK( sink.breakableCalls == 1 );
	CHECK( sink.lastSparksInVacuum );
	CHECK( sink.shakeCalls == 1 );

	// Tier 3: window shatter & detaching hero hull section.
	ctrl.SyncHullBreachStage( 7, 1, org, nrm, 48.0f, 2000 );
	CHECK( sink.decalCalls == 2 );
	ctrl.SyncHullBreachStage( 7, 2, org, nrm, 48.0f, 2100 );
	CHECK( sink.glassShatterCalls == 1 );
	CHECK( sink.gasJetCalls == 2 );

	const float vel[3] = { 40.0f, 10.0f, 80.0f };
	ctrl.DetachHullSection( 99, 5, org, vel, 1.5f );
	CHECK( ( ctrl.GetDetachedSurfaceMask( 99 ) & ( 1ULL << 5 ) ) != 0ULL );
	CHECK( sink.hullSectionCalls == 1 );
}

} // namespace

int main()
{
	TestCascadeSequence();
	TestCgameThreeTierDamageCascade();

	if ( g_failures )
	{
		std::fprintf( stderr, "dmg_cascade_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	std::printf( "dmg_cascade_test: %d checks passed\n", g_checks );
	return 0;
}
