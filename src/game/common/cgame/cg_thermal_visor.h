// ITM-03: Thermal Visor (3rd binoculars mode, cg.zoomMode == 4) target
// classification and heat-signature color helpers.
// Keeps Force Sense (FP_SEE) strictly separate: highlights only living beings,
// droids, active turrets, and explosives/mines within tactical range, without
// revealing stone Force-sight secrets or far wallhack.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

inline constexpr float DF3_THERMAL_MAX_RANGE = 1280.0f; // ~32 m tactical thermal range

enum class df3ThermalTarget_t : uint8_t {
	None = 0,
	Organic,   // Living beings / enemies (bright hot orange-red)
	Droid,     // Droids / mechanical units (warm amber-yellow)
	Explosive  // Thermal detonators, detpacks, tripmines, active turrets (hot crimson-white)
};

// Returns true for droid / mechanical NPC classes (class_t integer values).
// Caller passes ent->client->NPC_class.
static inline bool DF3_ThermalIsDroidClass( int npcClass,
                                            int clsProbe, int clsGonk, int clsR2D2, int clsR5D2,
                                            int clsProtocol, int clsMouse, int clsSeeker, int clsRemote,
                                            int clsMark1, int clsMark2, int clsInterrogator, int clsSentry,
                                            int clsAssassinDroid, int clsSaberDroid, int clsAtst )
{
	return npcClass == clsProbe || npcClass == clsGonk || npcClass == clsR2D2 || npcClass == clsR5D2 ||
	       npcClass == clsProtocol || npcClass == clsMouse || npcClass == clsSeeker || npcClass == clsRemote ||
	       npcClass == clsMark1 || npcClass == clsMark2 || npcClass == clsInterrogator || npcClass == clsSentry ||
	       npcClass == clsAssassinDroid || npcClass == clsSaberDroid || npcClass == clsAtst;
}

// Compute RGB heat tint (0..255) for a thermal target at distance `dist` (DF3 units).
// Returns false if out of tactical range or target == None.
static inline bool DF3_ThermalComputeRGBA( df3ThermalTarget_t target,
                                           float dist,
                                           float pulse01,
                                           uint8_t outRGBA[4] )
{
	if ( target == df3ThermalTarget_t::None || dist < 0.0f || dist > DF3_THERMAL_MAX_RANGE ) {
		return false;
	}
	// Full intensity up to 60% range, smoothly cools off toward DF3_THERMAL_MAX_RANGE.
	const float frac = dist / DF3_THERMAL_MAX_RANGE;
	const float falloff = ( frac <= 0.6f ) ? 1.0f : std::clamp( ( 1.0f - frac ) / 0.4f, 0.25f, 1.0f );
	const float p = std::clamp( pulse01, 0.0f, 1.0f );

	float r = 1.0f, g = 0.4f, b = 0.1f;
	if ( target == df3ThermalTarget_t::Organic ) {
		r = 1.0f;
		g = ( 0.34f + 0.16f * p ) * falloff;
		b = 0.08f * falloff;
	} else if ( target == df3ThermalTarget_t::Droid ) {
		r = 1.0f * ( 0.78f + 0.22f * falloff );
		g = ( 0.72f + 0.14f * p ) * falloff;
		b = 0.16f * falloff;
	} else { // Explosive / active turret
		r = 1.0f;
		g = ( 0.18f + 0.45f * p ) * falloff;
		b = ( 0.28f + 0.40f * p ) * falloff;
	}

	outRGBA[0] = static_cast<uint8_t>( std::clamp( r, 0.0f, 1.0f ) * 255.0f + 0.5f );
	outRGBA[1] = static_cast<uint8_t>( std::clamp( g, 0.0f, 1.0f ) * 255.0f + 0.5f );
	outRGBA[2] = static_cast<uint8_t>( std::clamp( b, 0.0f, 1.0f ) * 255.0f + 0.5f );
	outRGBA[3] = 255;
	return true;
}
