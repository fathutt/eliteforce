/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "game/common/sim/g_battery_charge.h"
#include "game/common/cgame/cg_thermal_visor.h"

#include <cstdio>

namespace
{

int g_failures = 0;

void Check( bool cond, const char *msg )
{
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++g_failures;
	}
}

void TestActivationThreshold()
{
	Check( !DF3_BatteryCanActivate( 0 ), "0% cannot activate" );
	Check( !DF3_BatteryCanActivate( 499 ), "19.96% cannot activate" );
	Check( DF3_BatteryCanActivate( 500 ), "20% can activate" );
	Check( DF3_BatteryCanActivate( DF3_BATTERY_MAX ), "100% can activate" );
}

void TestDayAndNightDrainAndFramerateIndependence()
{
	// 30.0s day drain at 20Hz (50ms ticks) -> exact 0 at 30.0s.
	int32_t charge = DF3_BATTERY_MAX, sub = 0;
	int64_t rechargeTime = 0;
	int64_t now = 0;
	bool depleted = false;
	for ( int i = 0; i < 599; ++i ) {
		now += 50000;
		depleted = DF3_BatteryTick( charge, sub, rechargeTime, 1, now, 50000 );
		Check( !depleted && charge > 0, "day mode still has charge before 30s" );
	}
	now += 50000;
	depleted = DF3_BatteryTick( charge, sub, rechargeTime, 1, now, 50000 );
	Check( depleted && charge == 0 && sub == 0, "day mode depletes at exactly 30.0s" );

	// 15.0s night drain (2x) at 125Hz (8ms ticks) -> exact 0 at 15.0s.
	charge = DF3_BATTERY_MAX; sub = 0; rechargeTime = 0; now = 0;
	const int64_t dt8 = 8000;
	for ( int i = 0; i < 1874; ++i ) {
		now += dt8;
		depleted = DF3_BatteryTick( charge, sub, rechargeTime, 3, now, dt8 );
		Check( !depleted, "night mode still active before 15s" );
	}
	now += dt8;
	depleted = DF3_BatteryTick( charge, sub, rechargeTime, 3, now, dt8 );
	Check( depleted && charge == 0, "night mode depletes at exactly 15.0s (2x drain)" );
}

void TestCooldownAndSelfRecharge()
{
	int32_t charge = DF3_BATTERY_MAX, sub = 0;
	int64_t rechargeTime = 0;
	int64_t now = 0;

	// Drain completely in night mode (15s).
	for ( int i = 0; i < 300; ++i ) {
		now += 50000;
		DF3_BatteryTick( charge, sub, rechargeTime, 3, now, 50000 );
	}
	Check( charge == 0, "drained to 0" );
	Check( rechargeTime == now + DF3_BATTERY_COOLDOWN_US, "cooldown set to now + 4.0s" );

	// 4.0s pause (80 ticks of 50ms): zero recharge during cooldown.
	for ( int i = 0; i < 80; ++i ) {
		now += 50000;
		DF3_BatteryTick( charge, sub, rechargeTime, 0, now, 50000 );
	}
	Check( charge == 0 && sub == 0, "zero recharge during 4.0s pause" );

	// 4.0s of recharge (20% of 20.0s) -> reaches exact 20% threshold (500).
	for ( int i = 0; i < 80; ++i ) {
		now += 50000;
		DF3_BatteryTick( charge, sub, rechargeTime, 0, now, 50000 );
	}
	Check( charge == DF3_BATTERY_MIN_ENABLE, "reaches 20% activation threshold after 4.0s recharge" );
	Check( DF3_BatteryCanActivate( charge ), "can activate at 20%" );

	// Remaining 16.0s of recharge -> reaches exact 100% (2500).
	for ( int i = 0; i < 320; ++i ) {
		now += 50000;
		DF3_BatteryTick( charge, sub, rechargeTime, 0, now, 50000 );
	}
	Check( charge == DF3_BATTERY_MAX && sub == 0, "reaches 100% after 20.0s recharge" );
}

void TestThermalVisorMode4AndSignatures()
{
	// ITM-03: Thermal Visor (zoomMode == 4) drains at the same 15s rate as night vision.
	int32_t charge = DF3_BATTERY_MAX;
	int32_t sub = 0;
	int64_t rechargeTime = 0;
	int64_t now = 1000000;
	bool depleted = false;
	for ( int i = 0; i < 300; ++i ) {
		now += 50000;
		depleted = DF3_BatteryTick( charge, sub, rechargeTime, 4, now, 50000 );
	}
	Check( depleted && charge == 0, "thermal mode 4 depletes in exact 15.0s" );

	// Heat signature classification & tactical range cutoff (no far wallhack).
	uint8_t rgba[4] = {};
	Check( !DF3_ThermalComputeRGBA( df3ThermalTarget_t::None, 100.0f, 0.5f, rgba ), "None target returns false" );
	Check( !DF3_ThermalComputeRGBA( df3ThermalTarget_t::Organic, DF3_THERMAL_MAX_RANGE + 1.0f, 0.5f, rgba ),
		"out-of-range target excluded" );
	Check( DF3_ThermalComputeRGBA( df3ThermalTarget_t::Organic, 300.0f, 0.5f, rgba ), "near organic returns true" );
	Check( rgba[0] == 255 && rgba[1] > rgba[2], "organic has hot orange-red signature" );
	uint8_t droidRGBA[4] = {};
	Check( DF3_ThermalComputeRGBA( df3ThermalTarget_t::Droid, 300.0f, 0.5f, droidRGBA ), "near droid returns true" );
	Check( droidRGBA[1] > rgba[1], "droid signature is warmer amber-yellow than organic" );
	uint8_t expRGBA[4] = {};
	Check( DF3_ThermalComputeRGBA( df3ThermalTarget_t::Explosive, 300.0f, 1.0f, expRGBA ), "explosive returns true" );
	Check( expRGBA[0] == 255 && expRGBA[2] > rgba[2], "explosive has distinct hot crimson-white signature" );
}

} // namespace

int main()
{
	TestActivationThreshold();
	TestDayAndNightDrainAndFramerateIndependence();
	TestCooldownAndSelfRecharge();
	TestThermalVisorMode4AndSignatures();
	if ( g_failures != 0 ) {
		std::fprintf( stderr, "battery_charge_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "battery_charge_test: OK\n" );
	return 0;
}
