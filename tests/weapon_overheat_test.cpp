/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/game/sim/weapon_overheat.h"
#include "src/game/sim/phaser_modes.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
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

bool ApproxEq( float a, float b, float eps = 1e-4f )
{
	return std::fabs( a - b ) <= eps;
}

void TestClassification()
{
	CHECK( hz_sim::IsThermalFedWeaponName( "Phaser" ) );
	CHECK( hz_sim::IsThermalFedWeaponName( "phaser-stx" ) );
	CHECK( hz_sim::IsThermalFedWeaponName( "CompressionRifle" ) );
	CHECK( hz_sim::IsThermalFedWeaponName( "burstrifle" ) );
	CHECK( hz_sim::IsThermalFedWeaponName( "FieldAssaultRifle" ) );
	CHECK( hz_sim::IsThermalFedWeaponName( "I-Mod" ) );
	CHECK( !hz_sim::IsThermalFedWeaponName( "PhotonBurst" ) );
	CHECK( !hz_sim::IsThermalFedWeaponName( "FederationSniperRifle" ) );
	CHECK( !hz_sim::IsThermalFedWeaponName( "KlingonBatleth" ) );

	CHECK( hz_sim::IsSpecialChargeWeaponName( "PhotonBurst" ) );
	CHECK( hz_sim::IsSpecialChargeWeaponName( "GrenadeLauncher" ) );
	CHECK( hz_sim::IsSpecialChargeWeaponName( "FederationSniperRifle" ) );
	CHECK( hz_sim::IsSpecialChargeWeaponName( "TetryonGatlingGun" ) );
	CHECK( hz_sim::IsSpecialChargeWeaponName( "RomulanDisruptor" ) );
	CHECK( hz_sim::IsSpecialChargeWeaponName( "RomulanRadGun" ) );
	CHECK( hz_sim::IsSpecialChargeWeaponName( "DrullStaff" ) );
	CHECK( hz_sim::IsSpecialChargeWeaponName( "IdryllGauntlet" ) );
	CHECK( hz_sim::IsSpecialChargeWeaponName( "AttrexianRifle" ) );
	CHECK( hz_sim::IsSpecialChargeWeaponName( "AttrexianPistol" ) );
	CHECK( !hz_sim::IsSpecialChargeWeaponName( "KlingonBatleth" ) );
	CHECK( !hz_sim::IsSpecialChargeWeaponName( "Batleth" ) );
	CHECK( !hz_sim::IsSpecialChargeWeaponName( "Phaser" ) );
}

void TestThermalGraceAndVacuumRates()
{
	hz_sim::WeaponThermalState atm{};
	hz_sim::WeaponThermalState vac{};
	hz_sim::UpdateThermalState( atm, 1.0f, true, false );
	hz_sim::UpdateThermalState( vac, 1.0f, true, true );
	CHECK( ApproxEq( atm.heat, 0.35f ) );
	CHECK( ApproxEq( vac.heat, 0.35f * 1.35f ) );
	CHECK( vac.heat > atm.heat );

	// 0.25s firing grace prevents cooling right after stopping fire.
	const float preGraceAtm = atm.heat;
	hz_sim::UpdateThermalState( atm, 0.20f, false, false );
	CHECK( ApproxEq( atm.heat, preGraceAtm ) );
	hz_sim::UpdateThermalState( atm, 0.05f, false, false );
	CHECK( ApproxEq( atm.heat, preGraceAtm ) );

	// After grace, atmosphere cools at 0.28/s while vacuum cools at 0.28*0.40/s.
	hz_sim::WeaponThermalState coolAtm{};
	coolAtm.heat = 0.8f;
	hz_sim::WeaponThermalState coolVac{};
	coolVac.heat = 0.8f;
	hz_sim::UpdateThermalState( coolAtm, 1.0f, false, false );
	hz_sim::UpdateThermalState( coolVac, 1.0f, false, true );
	CHECK( ApproxEq( coolAtm.heat, 0.8f - 0.28f ) );
	CHECK( ApproxEq( coolVac.heat, 0.8f - 0.28f * 0.40f ) );
	CHECK( coolAtm.heat < coolVac.heat );
}

void TestCryoHeatSinkModule()
{
	hz_sim::WeaponThermalState base{};
	hz_sim::WeaponThermalState cryo{};
	hz_sim::UpdateThermalState( base, 1.0f, true, false, 1.0f, 1.0f );
	hz_sim::UpdateThermalState( cryo, 1.0f, true, false, 0.75f, 1.30f );
	CHECK( ApproxEq( cryo.heat, base.heat * 0.75f ) );
	CHECK( ( cryo.coolWinMax - cryo.coolWinMin ) > ( base.coolWinMax - base.coolWinMin ) );
	CHECK( ApproxEq( ( cryo.coolWinMax - cryo.coolWinMin ), ( base.coolWinMax - base.coolWinMin ) * 1.30f ) );
}

void TestActiveCoolingSuccessAndPenalty()
{
	// Success inside [0.42, 0.66]
	hz_sim::WeaponThermalState st{};
	hz_sim::AddThermalHeat( st, 1.2f, false );
	CHECK( st.phase == hz_sim::ThermalPhase::Overheated );
	CHECK( hz_sim::IsThermalLocked( st ) );
	hz_sim::UpdateThermalState( st, 1.1f, false, false );
	CHECK( st.ventProgress >= st.coolWinMin && st.ventProgress <= st.coolWinMax );
	CHECK( hz_sim::TryActiveCool( st ) );
	CHECK( st.phase == hz_sim::ThermalPhase::VentSuccess );
	CHECK( !hz_sim::IsThermalLocked( st ) );
	CHECK( st.heat == 0.0f );
	hz_sim::UpdateThermalState( st, 0.05f, false, false );
	CHECK( st.phase == hz_sim::ThermalPhase::Nominal );

	// Miss outside window -> VentPenalty (+0.5s), blocks retry until vent finishes
	hz_sim::WeaponThermalState miss{};
	hz_sim::AddThermalHeat( miss, 1.2f, false );
	hz_sim::UpdateThermalState( miss, 0.2f, false, false );
	CHECK( miss.ventProgress < miss.coolWinMin );
	CHECK( !hz_sim::TryActiveCool( miss ) );
	CHECK( miss.phase == hz_sim::ThermalPhase::VentPenalty );
	CHECK( ApproxEq( miss.ventDurationSec, 2.7f ) );
	CHECK( hz_sim::IsThermalLocked( miss ) );

	// Advance into sweet spot: retry must still be blocked due to VentPenalty.
	hz_sim::UpdateThermalState( miss, 1.1f, false, false );
	CHECK( !hz_sim::TryActiveCool( miss ) );

	// Finish venting -> returns to Nominal.
	hz_sim::UpdateThermalState( miss, 2.0f, false, false );
	CHECK( miss.phase == hz_sim::ThermalPhase::Nominal );
	CHECK( !hz_sim::IsThermalLocked( miss ) );
	CHECK( miss.heat == 0.0f );
}

void TestPhaserModesAndOverload()
{
	CHECK( hz_sim::CyclePhaserMode( hz_sim::PhaserMode::Stun ) == hz_sim::PhaserMode::Kill );
	CHECK( hz_sim::CyclePhaserMode( hz_sim::PhaserMode::Kill ) == hz_sim::PhaserMode::WideBeam );
	CHECK( hz_sim::CyclePhaserMode( hz_sim::PhaserMode::WideBeam ) == hz_sim::PhaserMode::Overload );
	CHECK( hz_sim::CyclePhaserMode( hz_sim::PhaserMode::Overload ) == hz_sim::PhaserMode::Stun );

	CHECK( ApproxEq( hz_sim::PhaserModeHeatPerShot( hz_sim::PhaserMode::Stun ), 0.04f ) );
	CHECK( ApproxEq( hz_sim::PhaserModeHeatPerShot( hz_sim::PhaserMode::Kill ), 0.09f ) );
	CHECK( ApproxEq( hz_sim::PhaserModeHeatPerShot( hz_sim::PhaserMode::WideBeam ), 0.18f ) );
	CHECK( ApproxEq( hz_sim::PhaserModeHeatPerShot( hz_sim::PhaserMode::Overload ), 1.00f ) );

	const float origin[3] = { 0.0f, 0.0f, 0.0f };
	const float forward[3] = { 1.0f, 0.0f, 0.0f };
	const float inside[3] = { 200.0f, 30.0f, 0.0f };
	const float wideEdge[3] = { 200.0f, 80.0f, 0.0f };
	const float tooFar[3] = { 450.0f, 0.0f, 0.0f };
	const float baseHalfCone = hz_sim::PhaserModeConeDeg( hz_sim::PhaserMode::WideBeam, false ) * 0.5f;
	const float lensHalfCone = hz_sim::PhaserModeConeDeg( hz_sim::PhaserMode::WideBeam, true ) * 0.5f;
	CHECK( hz_sim::IsWithinWideBeamCone( origin, forward, inside, 320.0f, baseHalfCone ) );
	CHECK( !hz_sim::IsWithinWideBeamCone( origin, forward, wideEdge, 320.0f, baseHalfCone ) );
	CHECK( hz_sim::IsWithinWideBeamCone( origin, forward, wideEdge, 400.0f, lensHalfCone ) );
	CHECK( !hz_sim::IsWithinWideBeamCone( origin, forward, tooFar, 320.0f, baseHalfCone ) );

	// Overload forces instant overheat with 3.5s recovery and blocks active cool shortcut.
	hz_sim::WeaponThermalState ov{};
	hz_sim::TriggerOverloadThermal( ov );
	CHECK( ov.heat == 1.0f );
	CHECK( ov.phase == hz_sim::ThermalPhase::Overheated );
	CHECK( ApproxEq( ov.ventDurationSec, 3.5f ) );
	hz_sim::UpdateThermalState( ov, 1.8f, false, false );
	CHECK( !hz_sim::TryActiveCool( ov ) );
	CHECK( hz_sim::IsThermalLocked( ov ) );
	hz_sim::UpdateThermalState( ov, 2.0f, false, false );
	CHECK( ov.phase == hz_sim::ThermalPhase::Nominal );
	CHECK( !hz_sim::IsThermalLocked( ov ) );

	// Non-lethal stun flag & registry
	hz_sim::ResetStunnedActors();
	hz_sim::SetStunDamageActive( true );
	CHECK( hz_sim::IsStunDamageActive() );
	hz_sim::RegisterStunnedActor( 17, 25.0f );
	CHECK( hz_sim::IsActorStunned( 17, 20.0f ) );
	CHECK( !hz_sim::IsActorStunned( 17, 26.0f ) );
	hz_sim::ClearStunnedActor( 17 );
	CHECK( hz_sim::GetStunnedActorCount() == 0 );
	hz_sim::SetStunDamageActive( false );
}

void TestSpecialDropsAndSerialization()
{
	const auto fedSpec = hz_sim::SelectSpecialChargeDropSpec( "PhotonBurst", "Fed" );
	CHECK( std::string( fedSpec.ammoName ) == "Fed" );
	const auto idryllSpec = hz_sim::SelectSpecialChargeDropSpec( "DrullStaff", "Idryll" );
	CHECK( std::string( idryllSpec.ammoName ) == "Idryll" );
	const auto plasmaSpec = hz_sim::SelectSpecialChargeDropSpec( "TetryonGatlingGun", "Plasma" );
	CHECK( std::string( plasmaSpec.ammoName ) == "Plasma" );
	const float origin[3] = { 10.0f, 20.0f, 30.0f };
	CHECK( !hz_sim::TryDropSpecialChargeAmmo( nullptr, origin ) );

	hz_sim::WeaponThermalState src{};
	src.heat = 0.77f;
	src.phase = hz_sim::ThermalPhase::VentPenalty;
	src.ventProgress = 0.35f;
	src.ventDurationSec = 2.7f;
	src.graceTimer = 0.12f;
	src.coolWinMin = 0.384f;
	src.coolWinMax = 0.696f;
	src.overloadLocked = true;

	std::vector<uint8_t> bytes;
	CHECK( hz_sim::SerializeThermalState( src, bytes ) );
	hz_sim::WeaponThermalState dst{};
	CHECK( hz_sim::DeserializeThermalState( dst, bytes.data(), bytes.size() ) );
	CHECK( ApproxEq( dst.heat, src.heat ) );
	CHECK( dst.phase == src.phase );
	CHECK( ApproxEq( dst.ventProgress, src.ventProgress ) );
	CHECK( ApproxEq( dst.ventDurationSec, src.ventDurationSec ) );
	CHECK( ApproxEq( dst.graceTimer, src.graceTimer ) );
	CHECK( ApproxEq( dst.coolWinMin, src.coolWinMin ) );
	CHECK( ApproxEq( dst.coolWinMax, src.coolWinMax ) );
	CHECK( dst.overloadLocked == src.overloadLocked );
}

void TestGate2Regressions()
{
	// 1. Exact 0.42f boundary precision after UpdateThermalState.
	hz_sim::WeaponThermalState edge{};
	edge.phase = hz_sim::ThermalPhase::Overheated;
	edge.heat = 1.0f;
	edge.ventDurationSec = 2.2f;
	edge.ventProgress = 0.42f - ( 0.001f / 2.2f );
	hz_sim::UpdateThermalState( edge, 0.001f, false, false, 1.0f, 1.0f );
	edge.ventProgress = 0.42f;
	CHECK( hz_sim::TryActiveCool( edge ) );

	// 2. Large dt > graceTimer cools remainder instead of skipping cooling entirely.
	hz_sim::WeaponThermalState rem{};
	rem.heat = 0.8f;
	rem.graceTimer = 0.25f;
	hz_sim::UpdateThermalState( rem, 10.0f, false, false );
	CHECK( rem.graceTimer == 0.0f );
	CHECK( rem.heat == 0.0f );

	// 3. NaN dt / amount must not corrupt thermal state.
	const float nanVal = std::numeric_limits<float>::quiet_NaN();
	hz_sim::WeaponThermalState nanState{};
	nanState.heat = 0.5f;
	hz_sim::UpdateThermalState( nanState, nanVal, true, false );
	CHECK( !std::isnan( nanState.heat ) && ApproxEq( nanState.heat, 0.5f ) );
	hz_sim::AddThermalHeat( nanState, nanVal, false );
	CHECK( !std::isnan( nanState.heat ) && ApproxEq( nanState.heat, 0.5f ) );
}

} // namespace

int main()
{
	TestClassification();
	TestThermalGraceAndVacuumRates();
	TestCryoHeatSinkModule();
	TestActiveCoolingSuccessAndPenalty();
	TestPhaserModesAndOverload();
	TestSpecialDropsAndSerialization();
	TestGate2Regressions();

	if ( g_failures )
	{
		std::fprintf( stderr, "weapon_overheat_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	std::printf( "weapon_overheat_test: %d checks passed\n", g_checks );
	return 0;
}
