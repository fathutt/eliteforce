/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

#include <cstdint>

// ITM-02: Unified binoculars / night-vision self-recharging power cell using
// exact Dark Forces II timings:
//   - Day/binoculars drain (zoomMode == 1): 30s full -> empty
//   - Night vision drain   (zoomMode == 3): 15s full -> empty (2x drain)
//   - Recharge cooldown pause after use:     4s
//   - Full recharge (0% -> 100%):           20s
//   - Activation threshold:                 20% (500 / 2500)
//
// Exact integer microsecond scaling (zero float drift, framerate-independent):
//   MAX_BATTERIES = 2500, SUB_SCALE = 24000 -> FULL_UNITS = 60,000,000
//   - Day drain:  2 units/us -> 60,000,000 / 2 = 30,000,000 us (30.0s)
//   - Night:      4 units/us -> 60,000,000 / 4 = 15,000,000 us (15.0s)
//   - Recharge:   3 units/us -> 60,000,000 / 3 = 20,000,000 us (20.0s)

constexpr int32_t DF3_BATTERY_MAX           = 2500;
constexpr int32_t DF3_BATTERY_SUB_SCALE     = 24000;
constexpr int64_t DF3_BATTERY_FULL_UNITS    = static_cast<int64_t>( DF3_BATTERY_MAX ) * DF3_BATTERY_SUB_SCALE;
constexpr int32_t DF3_BATTERY_MIN_ENABLE    = DF3_BATTERY_MAX / 5; // 20% = 500
constexpr int64_t DF3_BATTERY_COOLDOWN_US   = 4000000LL;           // 4.0s
constexpr int64_t DF3_BATTERY_DAY_RATE      = 2LL;                 // 30.0s drain
constexpr int64_t DF3_BATTERY_NIGHT_RATE    = 4LL;                 // 15.0s drain (2x)
constexpr int64_t DF3_BATTERY_RECHARGE_RATE = 3LL;                 // 20.0s recharge

static inline bool DF3_BatteryCanActivate( int32_t batteryCharge )
{
	return batteryCharge >= DF3_BATTERY_MIN_ENABLE;
}

// Advances unified optics charge by dtUs at current timestamp nowUs.
// zoomMode: 1 = binoculars (day), 3 = night vision, 4 = thermal visor (ITM-03),
// anything else = inactive (or disruptor zoomMode==2).
// Returns true if the device was active (zoomMode 1, 3, or 4) and just depleted to 0 (caller should turn it off).
static inline bool DF3_BatteryTick(
	int32_t &batteryCharge,
	int32_t &batteryChargeSub,
	int64_t &batteryRechargeTime,
	int zoomMode,
	int64_t nowUs,
	int64_t dtUs )
{
	if ( batteryCharge < 0 ) {
		batteryCharge = 0;
		batteryChargeSub = 0;
	} else if ( batteryCharge >= DF3_BATTERY_MAX ) {
		batteryCharge = DF3_BATTERY_MAX;
		batteryChargeSub = 0;
	} else if ( batteryChargeSub < 0 ) {
		batteryChargeSub = 0;
	} else if ( batteryChargeSub >= DF3_BATTERY_SUB_SCALE ) {
		batteryChargeSub = DF3_BATTERY_SUB_SCALE - 1;
	}

	if ( dtUs <= 0 ) {
		return false;
	}

	int64_t units = static_cast<int64_t>( batteryCharge ) * DF3_BATTERY_SUB_SCALE + batteryChargeSub;

	if ( zoomMode == 1 || zoomMode == 3 || zoomMode == 4 ) {
		const int64_t rate = ( zoomMode == 3 || zoomMode == 4 ) ? DF3_BATTERY_NIGHT_RATE : DF3_BATTERY_DAY_RATE;
		units -= dtUs * rate;
		batteryRechargeTime = nowUs + DF3_BATTERY_COOLDOWN_US;

		if ( units <= 0 ) {
			batteryCharge = 0;
			batteryChargeSub = 0;
			return true;
		}
		batteryCharge = static_cast<int32_t>( units / DF3_BATTERY_SUB_SCALE );
		batteryChargeSub = static_cast<int32_t>( units % DF3_BATTERY_SUB_SCALE );
		return false;
	}

	// Inactive: wait out the 4s cooldown before recharging.
	if ( units >= DF3_BATTERY_FULL_UNITS ) {
		batteryCharge = DF3_BATTERY_MAX;
		batteryChargeSub = 0;
		batteryRechargeTime = 0;
		return false;
	}

	if ( nowUs < batteryRechargeTime ) {
		return false;
	}

	// Only recharge for the portion of this tick after batteryRechargeTime.
	const int64_t prevUs = nowUs - dtUs;
	const int64_t rechargeDt = ( prevUs < batteryRechargeTime ) ? ( nowUs - batteryRechargeTime ) : dtUs;
	if ( rechargeDt > 0 ) {
		units += rechargeDt * DF3_BATTERY_RECHARGE_RATE;
		if ( units >= DF3_BATTERY_FULL_UNITS ) {
			units = DF3_BATTERY_FULL_UNITS;
			batteryRechargeTime = 0;
		}
		batteryCharge = static_cast<int32_t>( units / DF3_BATTERY_SUB_SCALE );
		batteryChargeSub = static_cast<int32_t>( units % DF3_BATTERY_SUB_SCALE );
	}
	return false;
}
