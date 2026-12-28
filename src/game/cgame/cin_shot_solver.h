/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_GAME_CIN_SHOT_SOLVER_H
#define DF3_GAME_CIN_SHOT_SOLVER_H

// P5 (ENG-37): Pure C++20 procedural cinematic direction math (Mass Effect x
// Quake 4 x Star Wars OT). Zero engine or renderer dependencies so every
// invariant (180-deg axis lock, wall-safety trace, 3-point PBR hero light rig,
// AutoDirector anti-monotony & 5s reaction cutaway, Open-V staging, and
// seamless gameplay<->cutscene pose blend) is verified under ASan/UBSan.

#include "cam_spline.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace df3_cam
{

enum class ShotPreset : uint8_t
{
	Invalid      = 0,
	Establishing = 1,
	TwoShot      = 2,
	Ots          = 3,
	McuDolly     = 4,
	Reaction     = 5,
	LowAngle     = 6,
	HighAngle    = 7,
	Holo         = 8
};

struct ShotPresetSpec
{
	ShotPreset preset;
	const char *name;
	float      fovDeg;      // 16:9 horizontal FOV
	float      minDist;     // DF3 units (~40 u = 1 m)
	float      maxDist;
	float      angleDeg;    // horizontal offset from speaker->listener axis
	float      zOffset;     // vertical camera offset from eye level (units)
	float      leadOffset;  // lateral look-target shift toward listener (units)
	float      dollySpeed;  // axial push-in speed (units/sec, 0 = static)
	float      dofAperture; // f-stop
	float      dofRange;    // sharp focal band (units)
	float      dofMaxBlur;  // bokeh radius (0 = off)
};

inline bool ShotStrIeq( const char *a, const char *b ) noexcept
{
	if ( !a || !b )
		return false;
	while ( *a && *b )
	{
		if ( std::tolower( static_cast<unsigned char>( *a ) ) !=
		     std::tolower( static_cast<unsigned char>( *b ) ) )
			return false;
		++a;
		++b;
	}
	return *a == '\0' && *b == '\0';
}

inline ShotPreset ParseShotPreset( const char *name ) noexcept
{
	if ( !name || !name[0] )
		return ShotPreset::Invalid;
	if ( ShotStrIeq( name, "establishing" ) || ShotStrIeq( name, "wide" ) )
		return ShotPreset::Establishing;
	if ( ShotStrIeq( name, "two_shot" ) || ShotStrIeq( name, "twoshot" ) || ShotStrIeq( name, "two" ) )
		return ShotPreset::TwoShot;
	if ( ShotStrIeq( name, "ots" ) || ShotStrIeq( name, "ots_tight" ) || ShotStrIeq( name, "over_the_shoulder" ) )
		return ShotPreset::Ots;
	if ( ShotStrIeq( name, "mcu_dolly" ) || ShotStrIeq( name, "mcu" ) || ShotStrIeq( name, "closeup" ) || ShotStrIeq( name, "dolly" ) )
		return ShotPreset::McuDolly;
	if ( ShotStrIeq( name, "reaction" ) || ShotStrIeq( name, "cutaway" ) )
		return ShotPreset::Reaction;
	if ( ShotStrIeq( name, "low_angle" ) || ShotStrIeq( name, "low" ) )
		return ShotPreset::LowAngle;
	if ( ShotStrIeq( name, "high_angle" ) || ShotStrIeq( name, "high" ) )
		return ShotPreset::HighAngle;
	if ( ShotStrIeq( name, "holo" ) || ShotStrIeq( name, "insert" ) )
		return ShotPreset::Holo;
	return ShotPreset::Invalid;
}

inline ShotPresetSpec GetShotPresetSpec( ShotPreset preset ) noexcept
{
	switch ( preset )
	{
	case ShotPreset::Establishing:
		return { preset, "establishing", 52.0f, 104.0f, 192.0f, 72.0f,  16.0f,  0.0f, 0.0f,  6.3f, 96.0f, 0.0f };
	case ShotPreset::TwoShot:
		return { preset, "two_shot",     42.0f,  72.0f, 128.0f, 66.0f,   0.0f,  0.0f, 0.0f,  4.0f, 48.0f, 3.0f };
	case ShotPreset::Ots:
		return { preset, "ots",          38.0f,  52.0f, 148.0f, 20.0f,   1.5f,  5.6f, 0.0f,  2.4f, 24.0f, 6.2f };
	case ShotPreset::McuDolly:
		return { preset, "mcu_dolly",    34.0f,  42.0f,  58.0f, 22.0f,   0.0f,  3.5f, 0.85f, 2.0f, 18.0f, 7.2f };
	case ShotPreset::Reaction:
		return { preset, "reaction",     35.0f,  44.0f,  62.0f, 24.0f,   0.0f,  3.5f, 0.45f, 2.0f, 18.0f, 7.0f };
	case ShotPreset::LowAngle:
		return { preset, "low_angle",    30.0f,  38.0f,  48.0f, 22.0f, -10.0f,  2.5f, 0.40f, 1.8f, 16.0f, 7.8f };
	case ShotPreset::HighAngle:
		return { preset, "high_angle",   38.0f,  38.0f,  48.0f, 24.0f,  10.0f,  2.5f, 0.0f,  2.4f, 22.0f, 6.0f };
	case ShotPreset::Holo:
		return { preset, "holo",         40.0f,  46.0f,  76.0f, 28.0f,   4.0f,  0.0f, 0.35f, 2.2f, 22.0f, 6.5f };
	case ShotPreset::Invalid:
	default:
		return { ShotPreset::TwoShot, "two_shot", 42.0f, 72.0f, 128.0f, 66.0f, 0.0f, 0.0f, 0.0f, 4.0f, 48.0f, 3.0f };
	}
}

// Persistent non-serialized 180-degree line-of-action hemisphere lock.
// Stores the world-space horizontal normal pointing into the active camera
// hemisphere so swapping speaker/listener or inserting a reaction cutaway
// can never cross the 180-degree line.
struct Axis180State
{
	bool  locked             = false;
	float worldSideNormal[3] = { 0.0f, 1.0f, 0.0f };
	float sideSign           = 1.0f;

	void Reset() noexcept
	{
		locked = false;
		worldSideNormal[0] = 0.0f;
		worldSideNormal[1] = 1.0f;
		worldSideNormal[2] = 0.0f;
		sideSign = 1.0f;
	}
};

struct ShotResult
{
	ShotPreset preset      = ShotPreset::TwoShot;
	float      origin[3]   = { 0.0f, 0.0f, 0.0f };
	float      endOrigin[3]= { 0.0f, 0.0f, 0.0f }; // axial dolly end position
	float      angles[3]   = { 0.0f, 0.0f, 0.0f };
	float      lookAt[3]   = { 0.0f, 0.0f, 0.0f };
	float      fovDeg      = 42.0f;
	float      durationSec = 0.0f;
	float      dofDist     = 64.0f;
	float      dofRange    = 32.0f;
	float      dofAperture = 2.8f;
	float      dofMaxBlur  = 0.0f;
	bool       wallClamped = false;
	bool       dollyActive = false;
};

// Solve a semantic cinematic shot from eye positions with 180-degree axis lock
// and trace-based wall/pillar collision avoidance.
// traceFn signature: void(const float start[3], const float end[3], float &outFrac, float outHit[3])
template <typename TraceFn>
inline bool SolveShotWithTrace(
	ShotPreset preset,
	const float speakerEye[3],
	const float listenerEye[3],
	bool hasListener,
	const float prevCamOrigin[3],
	float durationSec,
	Axis180State &axis,
	TraceFn &&traceFn,
	ShotResult &out ) noexcept
{
	if ( preset == ShotPreset::Invalid || !speakerEye )
		return false;

	const ShotPresetSpec spec = GetShotPresetSpec( preset );
	out = ShotResult{};
	out.preset = preset;
	out.fovDeg = spec.fovDeg;
	out.durationSec = std::max( 0.0f, durationSec );

	// Reaction inverts the pair so the listener is framed while keeping the
	// exact same 180-degree world hemisphere.
	float subj[3] = { speakerEye[0], speakerEye[1], speakerEye[2] };
	float part[3] = {
		hasListener && listenerEye ? listenerEye[0] : speakerEye[0] + 80.0f,
		hasListener && listenerEye ? listenerEye[1] : speakerEye[1],
		hasListener && listenerEye ? listenerEye[2] : speakerEye[2]
	};
	if ( preset == ShotPreset::Reaction && hasListener && listenerEye )
	{
		std::swap( subj[0], part[0] );
		std::swap( subj[1], part[1] );
		std::swap( subj[2], part[2] );
	}

	// Horizontal line-of-action from subject toward partner.
	float axX = part[0] - subj[0];
	float axY = part[1] - subj[1];
	float sep = std::hypot( axX, axY );
	if ( sep < 4.0f )
	{
		axX = 1.0f;
		axY = 0.0f;
		sep = 80.0f;
	}
	else
	{
		axX /= sep;
		axY /= sep;
	}

	// Candidate perpendicular in XY plane (left of subj->part).
	float perpX = -axY;
	float perpY = axX;

	const float mid[3] = {
		0.5f * ( subj[0] + part[0] ),
		0.5f * ( subj[1] + part[1] ),
		0.5f * ( subj[2] + part[2] )
	};

	if ( !axis.locked )
	{
		float sign = 1.0f;
		if ( prevCamOrigin )
		{
			const float toPrevX = prevCamOrigin[0] - mid[0];
			const float toPrevY = prevCamOrigin[1] - mid[1];
			if ( toPrevX * perpX + toPrevY * perpY < 0.0f )
				sign = -1.0f;
		}
		axis.sideSign = sign;
		axis.worldSideNormal[0] = perpX * sign;
		axis.worldSideNormal[1] = perpY * sign;
		axis.worldSideNormal[2] = 0.0f;
		axis.locked = true;
	}
	else
	{
		// Keep perpendicular aligned strictly with the locked world half-space.
		const float align = perpX * axis.worldSideNormal[0] + perpY * axis.worldSideNormal[1];
		if ( align < 0.0f )
		{
			perpX = -perpX;
			perpY = -perpY;
		}
	}

	// Anchor and look-at target (subtle eyeline & lead-room framing).
	float anchor[3];
	if ( ( preset == ShotPreset::Establishing || preset == ShotPreset::TwoShot ) && hasListener )
	{
		anchor[0] = mid[0];
		anchor[1] = mid[1];
		anchor[2] = mid[2];
		out.lookAt[0] = mid[0];
		out.lookAt[1] = mid[1];
		out.lookAt[2] = mid[2] - 2.0f;
	}
	else
	{
		anchor[0] = subj[0];
		anchor[1] = subj[1];
		anchor[2] = subj[2];
		// Lead room shifts frame center slightly toward the listener while keeping
		// eye level near the upper third (slight downward bias on lookAt Z).
		out.lookAt[0] = subj[0] + axX * spec.leadOffset;
		out.lookAt[1] = subj[1] + axY * spec.leadOffset;
		out.lookAt[2] = subj[2] - 2.5f;
	}

	float baseDist = spec.minDist;
	if ( preset == ShotPreset::Establishing )
		baseDist = std::clamp( sep * 1.85f, spec.minDist, spec.maxDist );
	else if ( preset == ShotPreset::TwoShot )
		baseDist = std::clamp( sep * 1.35f, spec.minDist, spec.maxDist );
	else if ( preset == ShotPreset::Ots && hasListener )
		baseDist = std::clamp( sep + 15.2f, spec.minDist, spec.maxDist );
	else
		baseDist = 0.5f * ( spec.minDist + spec.maxDist );

	constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;

	// Try ideal angle, then progressive same-hemisphere fallback offsets if a wall
	// blocks the line of sight too closely.
	const float angleTryOffsets[5] = { 0.0f, 14.0f, -10.0f, 26.0f, 38.0f };
	float bestCam[3] = {};
	float bestClearDist = -1.0f;
	bool bestClamped = false;

	for ( int attempt = 0; attempt < 5; ++attempt )
	{
		const float angDeg = std::clamp( spec.angleDeg + angleTryOffsets[attempt], 8.0f, 84.0f );
		const float rad = angDeg * kDegToRad;
		const float ca = std::cos( rad );
		const float sa = std::sin( rad );

		// Direction from anchor into the locked camera hemisphere.
		float dirX = axX * ca + perpX * sa;
		float dirY = axY * ca + perpY * sa;
		// Guarantee strict adherence to locked hemisphere even for near-axial shots.
		if ( dirX * axis.worldSideNormal[0] + dirY * axis.worldSideNormal[1] < 0.08f )
		{
			dirX = axX * 0.85f + perpX * 0.52f;
			dirY = axY * 0.85f + perpY * 0.52f;
		}
		const float dLen = std::hypot( dirX, dirY );
		if ( dLen > 1e-5f )
		{
			dirX /= dLen;
			dirY /= dLen;
		}

		float cand[3] = {
			anchor[0] + dirX * baseDist,
			anchor[1] + dirY * baseDist,
			anchor[2] + spec.zOffset
		};

		float frac = 1.0f;
		float hit[3] = { cand[0], cand[1], cand[2] };
		traceFn( anchor, cand, frac, hit );

		bool clamped = false;
		if ( frac < 0.995f )
		{
			clamped = true;
			const float dx = cand[0] - anchor[0];
			const float dy = cand[1] - anchor[1];
			const float dz = cand[2] - anchor[2];
			const float fullLen = std::sqrt( dx * dx + dy * dy + dz * dz );
			const float safeLen = std::max( 16.0f, fullLen * frac - 10.0f );
			const float scale = ( fullLen > 1e-4f ) ? ( safeLen / fullLen ) : 0.0f;
			cand[0] = anchor[0] + dx * scale;
			cand[1] = anchor[1] + dy * scale;
			cand[2] = anchor[2] + dz * scale;
		}

		const float clearDist = std::sqrt(
			( cand[0] - anchor[0] ) * ( cand[0] - anchor[0] ) +
			( cand[1] - anchor[1] ) * ( cand[1] - anchor[1] ) +
			( cand[2] - anchor[2] ) * ( cand[2] - anchor[2] ) );

		if ( !clamped )
		{
			std::memcpy( bestCam, cand, sizeof( bestCam ) );
			bestClearDist = clearDist;
			bestClamped = false;
			break;
		}
		if ( clearDist > bestClearDist )
		{
			std::memcpy( bestCam, cand, sizeof( bestCam ) );
			bestClearDist = clearDist;
			bestClamped = true;
		}
		if ( clearDist >= 26.0f && attempt == 0 )
		{
			// First clamped candidate still leaves comfortable framing room.
			break;
		}
	}

	std::memcpy( out.origin, bestCam, sizeof( out.origin ) );
	std::memcpy( out.endOrigin, bestCam, sizeof( out.endOrigin ) );
	out.wallClamped = bestClamped;

	ComputeLookAtAngles( out.origin, out.lookAt, out.angles );

	// Gentle axial dolly push-in along sightline for mcu_dolly / reaction / low_angle / holo.
	if ( spec.dollySpeed > 0.01f && out.durationSec > 0.25f )
	{
		float toSubj[3] = {
			out.lookAt[0] - out.origin[0],
			out.lookAt[1] - out.origin[1],
			out.lookAt[2] - out.origin[2]
		};
		const float len = std::sqrt( toSubj[0] * toSubj[0] + toSubj[1] * toSubj[1] + toSubj[2] * toSubj[2] );
		if ( len > 28.0f )
		{
			const float maxTravel = std::min( 8.0f, ( len - 24.0f ) * 0.4f );
			const float travel = std::min( spec.dollySpeed * out.durationSec, std::max( 0.0f, maxTravel ) );
			if ( travel > 0.25f )
			{
				const float inv = travel / len;
				out.endOrigin[0] = out.origin[0] + toSubj[0] * inv;
				out.endOrigin[1] = out.origin[1] + toSubj[1] * inv;
				out.endOrigin[2] = out.origin[2] + toSubj[2] * inv;
				out.dollyActive = true;
			}
		}
	}

	// Optical DoF focused directly onto the subject's eyes.
	const float dx = subj[0] - out.origin[0];
	const float dy = subj[1] - out.origin[1];
	const float dz = subj[2] - out.origin[2];
	out.dofDist = std::max( 8.0f, std::sqrt( dx * dx + dy * dy + dz * dz ) );
	out.dofRange = spec.dofRange;
	out.dofAperture = spec.dofAperture;
	out.dofMaxBlur = spec.dofMaxBlur;
	return true;
}

// -----------------------------------------------------------------------------
// P5-1: Camera-relative 3-Point PBR Cinema Hero Light Rig
// -----------------------------------------------------------------------------
struct HeroLight
{
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float color[3]  = { 0.0f, 0.0f, 0.0f };
	float radius    = 100.0f;
};

struct HeroLightRig
{
	HeroLight lights[3]; // [0]=Key (+35 deg warm), [1]=Fill (-50 deg cool), [2]=Rim (+148 deg cool)
};

// Compute camera-relative Key / Fill / Rim PBR lights around headEyePos.
// localRoomLuma (0..1+) smoothly dials down rig power in brightly lit rooms so
// daytime interiors stay natural while dark scenes get sculpted chiaroscuro.
inline void ComputeHeroLightRig(
	const float headEyePos[3],
	const float camOrigin[3],
	float localRoomLuma,
	float fadeWeight,
	HeroLightRig &out ) noexcept
{
	out = HeroLightRig{};
	const float w = std::clamp( fadeWeight, 0.0f, 1.0f );
	if ( w <= 1e-4f || !headEyePos || !camOrigin )
		return;

	// Horizontal unit vector from actor toward camera.
	float toCamX = camOrigin[0] - headEyePos[0];
	float toCamY = camOrigin[1] - headEyePos[1];
	float len = std::hypot( toCamX, toCamY );
	if ( len < 1e-4f )
	{
		toCamX = 1.0f;
		toCamY = 0.0f;
	}
	else
	{
		toCamX /= len;
		toCamY /= len;
	}
	// Camera-right in world XY plane (cross(toActor, up) == (-toCamY, toCamX)).
	const float rightX = -toCamY;
	const float rightY =  toCamX;

	// Smoothly attenuate in bright daylight rooms (1.0 in dark scenes -> 0.28 in bright rooms).
	const float brightT = std::clamp( ( localRoomLuma - 0.12f ) / ( 0.65f - 0.12f ), 0.0f, 1.0f );
	const float smoothBright = brightT * brightT * ( 3.0f - 2.0f * brightT );
	const float roomScale = 1.0f - smoothBright * 0.72f;
	const float masterGain = w * roomScale * 0.78f;

	constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
	auto placeLight = [&]( int idx, float azimDeg, float horizDist, float zOfs,
	                       float r, float g, float b, float gain, float radius ) {
		const float rad = azimDeg * kDegToRad;
		const float ca = std::cos( rad );
		const float sa = std::sin( rad );
		const float dx = toCamX * ca + rightX * sa;
		const float dy = toCamY * ca + rightY * sa;
		out.lights[idx].origin[0] = headEyePos[0] + dx * horizDist;
		out.lights[idx].origin[1] = headEyePos[1] + dy * horizDist;
		out.lights[idx].origin[2] = headEyePos[2] + zOfs;
		out.lights[idx].color[0] = r * gain;
		out.lights[idx].color[1] = g * gain;
		out.lights[idx].color[2] = b * gain;
		out.lights[idx].radius = radius;
	};

	// Key (+35 deg, +0.42 m Z): warm sculpted main + eye catchlight.
	placeLight( 0,   35.0f, 52.0f, 16.8f, 1.00f, 0.94f, 0.86f, masterGain * 1.00f, 118.0f );
	// Fill (-50 deg, +0.10 m Z): soft cool shadow lift (~0.45x of Key).
	placeLight( 1,  -50.0f, 56.0f,  4.0f, 0.78f, 0.87f, 1.00f, masterGain * 0.45f, 108.0f );
	// Rim (+148 deg behind actor, +0.55 m Z): cool silhouette edge separation.
	placeLight( 2,  148.0f, 54.0f, 22.0f, 0.82f, 0.90f, 1.00f, masterGain * 0.88f, 104.0f );
}

// -----------------------------------------------------------------------------
// P5-2: AutoDirector Montage State Machine (Anti-Monotony + 5s Reaction Cutaway)
// -----------------------------------------------------------------------------
struct AutoDirectorState
{
	int        shotIndex           = 0;
	int        lastSpeakerId       = -1;
	ShotPreset history[2]          = { ShotPreset::Invalid, ShotPreset::Invalid };
	bool       reactionFiredForLine = false;

	void Reset() noexcept
	{
		shotIndex = 0;
		lastSpeakerId = -1;
		history[0] = ShotPreset::Invalid;
		history[1] = ShotPreset::Invalid;
		reactionFiredForLine = false;
	}

	ShotPreset DecideShot( int speakerId, int listenerId, float estimatedDurationSec ) noexcept
	{
		(void)listenerId;
		ShotPreset chosen = ShotPreset::Ots;
		if ( shotIndex == 0 )
		{
			chosen = ( estimatedDurationSec >= 4.0f ) ? ShotPreset::Establishing : ShotPreset::TwoShot;
		}
		else if ( shotIndex % 5 == 4 )
		{
			chosen = ShotPreset::TwoShot;
		}
		else
		{
			chosen = ( ( shotIndex & 1 ) == 1 ) ? ShotPreset::Ots : ShotPreset::McuDolly;
		}

		// Anti-Monotony: never allow more than 2 identical presets consecutively.
		if ( chosen == history[0] && chosen == history[1] )
		{
			chosen = ( chosen == ShotPreset::Ots ) ? ShotPreset::McuDolly : ShotPreset::Ots;
		}

		history[1] = history[0];
		history[0] = chosen;
		lastSpeakerId = speakerId;
		reactionFiredForLine = false;
		++shotIndex;
		return chosen;
	}

	// Mid-monologue reaction cutaway onto listener at ~48% of any line >= 5.0s.
	bool ShouldTriggerReaction( float monologueElapsedSec, float estimatedDurationSec, float &outReactionDurSec ) noexcept
	{
		outReactionDurSec = 0.0f;
		if ( reactionFiredForLine )
			return false;
		if ( estimatedDurationSec < 5.0f )
			return false;
		if ( monologueElapsedSec < estimatedDurationSec * 0.48f )
			return false;
		reactionFiredForLine = true;
		outReactionDurSec = std::clamp( estimatedDurationSec * 0.28f, 1.4f, 2.2f );
		return true;
	}
};

// -----------------------------------------------------------------------------
// P5-2: Open-V Two-Actor Conversational Staging (+/-16 deg open to camera)
// -----------------------------------------------------------------------------
inline void ComputeOpenVStaging(
	const float posA[3],
	const float posB[3],
	float desiredDistUnits,
	float sideSign,
	float outPosA[3],
	float &outYawA,
	float outPosB[3],
	float &outYawB ) noexcept
{
	const float dist = std::clamp( desiredDistUnits > 1.0f ? desiredDistUnits : 80.0f, 64.0f, 96.0f );
	const float sgn = ( sideSign < 0.0f ) ? -1.0f : 1.0f;
	const float midX = 0.5f * ( posA[0] + posB[0] );
	const float midY = 0.5f * ( posA[1] + posB[1] );

	float dx = posB[0] - posA[0];
	float dy = posB[1] - posA[1];
	const float len = std::hypot( dx, dy );
	if ( len < 1e-4f )
	{
		dx = 1.0f;
		dy = 0.0f;
	}
	else
	{
		dx /= len;
		dy /= len;
	}

	const float half = dist * 0.5f;
	outPosA[0] = midX - dx * half;
	outPosA[1] = midY - dy * half;
	outPosA[2] = posA[2];

	outPosB[0] = midX + dx * half;
	outPosB[1] = midY + dy * half;
	outPosB[2] = posB[2];

	constexpr float kRadToDeg = 180.0f / 3.14159265358979323846f;
	const float baseYawA = std::atan2( dy, dx ) * kRadToDeg;
	const float baseYawB = std::atan2( -dy, -dx ) * kRadToDeg;

	// Open both shoulders by +/-16 degrees toward the camera's locked hemisphere.
	outYawA = NormalizeAngle180( baseYawA + 16.0f * sgn );
	outYawB = NormalizeAngle180( baseYawB - 16.0f * sgn );
}

// -----------------------------------------------------------------------------
// P5-4: Seamless Gameplay <-> Cutscene Pose Blend (EaseInOut + Quaternion Slerp)
// -----------------------------------------------------------------------------
inline void EvalBlendPose(
	const float fromOrg[3],
	const float fromAng[3],
	float fromFov,
	const float toOrg[3],
	const float toAng[3],
	float toFov,
	float rawT,
	float outOrg[3],
	float outAng[3],
	float &outFov ) noexcept
{
	const float u = EaseInOut( std::clamp( rawT, 0.0f, 1.0f ) );
	for ( int i = 0; i < 3; ++i )
		outOrg[i] = fromOrg[i] + ( toOrg[i] - fromOrg[i] ) * u;
	EvalQuatSlerpEuler( fromAng, toAng, u, outAng );
	outFov = fromFov + ( toFov - fromFov ) * u;
}

// Convert horizontal 16:9 FOV (degrees) to approximate 35mm full-frame focal length (mm).
inline float HorizontalFovTo35mmEq( float fovDeg ) noexcept
{
	const float clamped = std::clamp( fovDeg, 10.0f, 150.0f );
	constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
	const float t = std::tan( clamped * 0.5f * kDegToRad );
	return ( t > 1e-4f ) ? ( 36.0f / ( 2.0f * t ) ) : 50.0f;
}

} // namespace df3_cam

#endif // DF3_GAME_CIN_SHOT_SOLVER_H
