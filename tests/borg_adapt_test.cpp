/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/game/sim/borg_adapt.h"
#include "src/game/sim/borg_alcove.h"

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

void TestAdaptationRemodulationAndSyncPulse()
{
	auto& alcoves = hz_sim::BorgAlcoveRegistry::Get();
	auto& mgr = hz_sim::BorgAdaptationManager::Get();
	alcoves.Reset();
	mgr.Reset();

	const float origin[3] = { 0.0f, 0.0f, 0.0f };
	CHECK( !mgr.IsAdapted( "Phaser", 0 ) );
	for ( int i = 0; i < 3; ++i )
	{
		CHECK( !mgr.RecordHit( "Phaser", 0, 35.0f, false, origin ) );
	}
	// 4th hit (140 total >= 120 and 4 hits) adapts band 0 and emits Collective sync pulse.
	CHECK( mgr.RecordHit( "Phaser", 0, 35.0f, false, origin ) );
	CHECK( mgr.IsAdapted( "Phaser", 0 ) );

	hz_sim::BorgSyncPulse pulse{};
	CHECK( mgr.ConsumeLastSyncPulse( pulse ) );
	CHECK( pulse.freqBand == 0 );
	CHECK( pulse.weaponClass == "Phaser" );
	CHECK( std::fabs( pulse.radius - 1024.0f ) < 1e-3f );
	CHECK( !mgr.ConsumeLastSyncPulse( pulse ) );

	// Nearby drone inside 1024u shares adapted band; distant drone at 1500u is not adapted.
	const float nearDrone[3] = { 600.0f, 0.0f, 0.0f };
	const float farDrone[3] = { 1500.0f, 0.0f, 0.0f };
	CHECK( mgr.IsAdaptedAt( "Phaser", 0, nearDrone ) );
	CHECK( !mgr.IsAdaptedAt( "Phaser", 0, farDrone ) );

	const int nextBand = mgr.NextUnadaptedBand( "Phaser", 0 );
	CHECK( nextBand != 0 && !mgr.IsAdapted( "Phaser", nextBand ) );

	// Adapted hit sets shield warning flag.
	mgr.RecordHit( "Phaser", 0, 35.0f, false, nearDrone );
	CHECK( mgr.HasShieldAdaptedWarn() );
	CHECK( mgr.ConsumeShieldAdaptedWarn() );
	CHECK( !mgr.HasShieldAdaptedWarn() );
}

void TestAlcoveDestructionShrinksSyncRadius()
{
	auto& alcoves = hz_sim::BorgAlcoveRegistry::Get();
	auto& mgr = hz_sim::BorgAdaptationManager::Get();
	alcoves.Reset();
	mgr.Reset();

	const float alcovePos[3] = { 10.0f, 20.0f, 0.0f };
	alcoves.Register( 42, alcovePos );
	CHECK( alcoves.ActiveCount() == 1 );
	CHECK( alcoves.GetSyncRadiusScale() == 1.0f );
	CHECK( std::fabs( mgr.GetSyncRadius() - 1024.0f ) < 1e-3f );

	const float sectorA[3] = { 0.0f, 0.0f, 0.0f };
	mgr.RecordHit( "CompressionRifle", 2, 130.0f, false, sectorA );
	const float midDrone[3] = { 700.0f, 0.0f, 0.0f };
	CHECK( mgr.IsAdaptedAt( "CompressionRifle", 2, midDrone ) );

	// Destroying alcove (150 HP) cuts sync radius in half (512u).
	CHECK( !alcoves.ApplyDamage( 42, 75.0f ) );
	CHECK( alcoves.ActiveCount() == 1 );
	CHECK( alcoves.ApplyDamage( 42, 80.0f ) );
	CHECK( alcoves.ActiveCount() == 0 );
	CHECK( alcoves.GetSyncRadiusScale() == 0.5f );
	CHECK( std::fabs( mgr.GetSyncRadius() - 512.0f ) < 1e-3f );
	CHECK( !mgr.IsAdaptedAt( "CompressionRifle", 2, midDrone ) );
}

void TestBypassWeaponsAndMods()
{
	auto& mgr = hz_sim::BorgAdaptationManager::Get();
	mgr.Reset();

	CHECK( hz_sim::IsAdaptationBypassWeapon( "KlingonBatleth", 0 ) );
	CHECK( hz_sim::IsAdaptationBypassWeapon( "Batleth", 0 ) );
	CHECK( hz_sim::IsAdaptationBypassWeapon( "FederationSniperRifle", 0 ) );
	CHECK( hz_sim::IsAdaptationBypassWeapon( "Phaser", 64 ) ); // MOD_MELEE
	CHECK( hz_sim::IsAdaptationBypassWeapon( "Phaser", 66 ) ); // MOD_KLINGON_MELEE
	CHECK( hz_sim::IsAdaptationBypassWeapon( "Phaser", 28 ) ); // MOD_BULLET
	CHECK( hz_sim::IsAdaptationBypassWeapon( "Phaser", 29 ) ); // MOD_FAST_BULLET
	CHECK( hz_sim::IsAdaptationBypassWeapon( "Phaser", 10 ) ); // MOD_EXPLOSION
	CHECK( hz_sim::IsAdaptationBypassWeapon( "Phaser", 58 ) ); // MOD_SMALL_EXPLOSION
	CHECK( hz_sim::IsAdaptationBypassWeapon( "Phaser", 8 ) );  // MOD_FALLING
	CHECK( hz_sim::IsAdaptationBypassWeapon( "Phaser", 33 ) ); // MOD_VORTEX
	CHECK( hz_sim::IsAdaptationBypassWeapon( "Phaser", 2 ) );  // MOD_SUICIDE
	CHECK( !hz_sim::IsAdaptationBypassWeapon( "Phaser", 52 ) ); // MOD_PHASER

	const float origin[3] = { 0.0f, 0.0f, 0.0f };
	for ( int i = 0; i < 6; ++i )
	{
		CHECK( !mgr.RecordHit( "KlingonBatleth", 0, 100.0f,
							   hz_sim::IsAdaptationBypassWeapon( "KlingonBatleth", 66 ), origin ) );
	}
	CHECK( !mgr.IsAdapted( "KlingonBatleth", 0 ) );
}

void TestSerializationRoundTrip()
{
	auto& alcoves = hz_sim::BorgAlcoveRegistry::Get();
	auto& mgr = hz_sim::BorgAdaptationManager::Get();
	alcoves.Reset();
	mgr.Reset();

	const float aPos[3] = { 50.0f, 60.0f, 70.0f };
	alcoves.Register( 99, aPos );
	alcoves.ApplyDamage( 99, 160.0f );

	const float hitPos[3] = { 100.0f, 0.0f, 0.0f };
	mgr.RecordHit( "FieldAssaultRifle", 3, 140.0f, false, hitPos );

	std::vector<uint8_t> alcBytes;
	std::vector<uint8_t> mgrBytes;
	CHECK( alcoves.Serialize( alcBytes ) );
	CHECK( mgr.Serialize( mgrBytes ) );

	alcoves.Reset();
	mgr.Reset();
	CHECK( !mgr.IsAdapted( "FieldAssaultRifle", 3 ) );
	CHECK( alcoves.GetSyncRadiusScale() == 1.0f );

	CHECK( alcoves.Deserialize( alcBytes.data(), alcBytes.size() ) );
	CHECK( mgr.Deserialize( mgrBytes.data(), mgrBytes.size() ) );
	CHECK( alcoves.IsDestroyed( 99 ) );
	CHECK( alcoves.GetSyncRadiusScale() == 0.5f );
	CHECK( mgr.IsAdapted( "FieldAssaultRifle", 3 ) );
	CHECK( mgr.IsAdaptedAt( "FieldAssaultRifle", 3, hitPos ) );
}

void TestAlcoveNanGuard()
{
	auto& alcoves = hz_sim::BorgAlcoveRegistry::Get();
	alcoves.Reset();
	const float pos[3] = { 0.0f, 0.0f, 0.0f };
	alcoves.Register( 77, pos );
	const float nanVal = std::numeric_limits<float>::quiet_NaN();
	CHECK( !alcoves.ApplyDamage( 77, nanVal ) );
	CHECK( !alcoves.IsDestroyed( 77 ) );
	CHECK( alcoves.ActiveCount() == 1 );
	CHECK( alcoves.ApplyDamage( 77, 160.0f ) );
	CHECK( alcoves.IsDestroyed( 77 ) );
	CHECK( alcoves.ActiveCount() == 0 );
}

} // namespace

int main()
{
	TestAdaptationRemodulationAndSyncPulse();
	TestAlcoveDestructionShrinksSyncRadius();
	TestBypassWeaponsAndMods();
	TestSerializationRoundTrip();
	TestAlcoveNanGuard();

	if ( g_failures )
	{
		std::fprintf( stderr, "borg_adapt_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	std::printf( "borg_adapt_test: %d checks passed\n", g_checks );
	return 0;
}
