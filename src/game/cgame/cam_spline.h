/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_GAME_CAM_SPLINE_H
#define DF3_GAME_CAM_SPLINE_H

// Standalone cinematic camera, continuous ROFF evaluation, viewport framing,
// and subtitle formatting utilities for DF3 (MDL-07, CAM-01, CAM-03, CIN-02, UI-08).
//
// Zero engine or renderer dependencies so every math primitive can be verified
// under ASan/UBSan in headless C++ unit tests.

#include "asset/dfo_anim.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace df3_cam
{

// Smooth cubic/quintic ease-in-out in [0, 1] with zero velocity at endpoints.
float EaseInOut( float t );

// Normalize angle in degrees to [-180, 180).
float NormalizeAngle180( float deg );

// Shortest signed angular difference (to - from) in [-180, 180).
float AngleDeltaDeg( float fromDeg, float toDeg );

// Quake Euler (pitch, yaw, roll in degrees; Rz(yaw) * Ry(pitch) * Rx(roll)) <-> unit quaternion (x, y, z, w).
void QuakeEulerDegToQuat( const float eulerDeg[3], float outQuat[4] );
void QuatToQuakeEulerDeg( const float q[4], float outEulerDeg[3] );

// Shortest-path spherical linear interpolation between unit quaternions.
void QuatSlerp( const float a[4], const float b[4], float t, float out[4] );

// Quaternion multiply out = a * b (xyzw).
void QuatMultiply( const float a[4], const float b[4], float out[4] );

// Quaternion conjugate (inverse for unit quaternion).
void QuatConjugate( const float q[4], float out[4] );

// Evaluate shortest-path quaternion slerp directly between Quake Euler angles (degrees).
void EvalQuatSlerpEuler( const float startDeg[3], const float endDeg[3], float t, float outDeg[3] );

// Evaluate uniform Catmull-Rom spline segment between p1 and p2 given neighbors p0, p3 for u in [0, 1].
void EvalCatmullRomVec3( const float p0[3], const float p1[3], const float p2[3], const float p3[3],
                         float u, float out[3] );

// Continuous evaluation result of a single-node .dfo kClipRoff animation clip (MDL-07).
struct RoffSample
{
	float posDelta[3] = { 0.0f, 0.0f, 0.0f };     // displacement from key 0 (DF3 units)
	float vel[3]      = { 0.0f, 0.0f, 0.0f };     // instantaneous velocity (units/sec)
	float rotDelta[3] = { 0.0f, 0.0f, 0.0f };     // relative Euler delta from key 0 (degrees)
	float angVel[3]   = { 0.0f, 0.0f, 0.0f };     // instantaneous angular velocity (deg/sec)
	float quat[4]     = { 0.0f, 0.0f, 0.0f, 1.0f };
	float durationSec = 0.0f;
	bool  finished    = false;
};

// Sample a kClipRoff clip continuously at timeSec using Catmull-Rom translation & slerp rotation.
bool SampleRoffClip( const dfo_anim::Clip& clip, float timeSec, RoffSample& out );

// Collect note track strings whose timestamps lie in (prevTimeSec, curTimeSec].
// When prevTimeSec < 0, notes at time == 0 are also included.
void CollectRoffNotesInWindow( const dfo_anim::Clip& clip, float prevTimeSec, float curTimeSec,
                               std::vector<const char*>& outNotes );

// Deterministic dt-independent camera shake layer (CAM-03).
// Evaluates smooth multi-frequency trauma decay from elapsed time only (identical at any FPS).
void EvalShakeOffset( float elapsedSec, float durationSec, float intensity, float fovDeg,
                      float outPosOffset[3], float outAngOffset[3] );

// Subtle low-frequency tripod/handheld breathing layer (CAM-03).
// Scales gently with telephoto focal length (zero on wide architectural shots >= 65 deg FOV).
void EvalBreathOffset( float timeSec, float fovDeg, float strength,
                       float outPosOffset[3], float outAngOffset[3] );

// dt-independent exponentially damped look-at step: moves curDeg toward targetDeg using 1 - exp(-speed * dt).
void EvalLookAtDamped( const float curDeg[3], const float targetDeg[3],
                       float speed, float dtSec, float outDeg[3] );

// Compute desired pitch/yaw (roll=0) looking from eyePos to targetPos.
void ComputeLookAtAngles( const float eyePos[3], const float targetPos[3], float outDeg[3] );

// 16:9 widescreen viewport narrowing (CIN-02).
struct ViewportRect
{
	int   x = 0;
	int   y = 0;
	int   width = 0;
	int   height = 0;
	bool  sideBars = false;
	int   barPixels = 0; // width of each side bar when sideBars==true, else height of top/bottom bar
};

// Compute narrowed refdef viewport when window aspect exceeds targetAspect (16:9).
// progress in [0, 1] animates bar entry/exit cleanly.
ViewportRect ComputeLetterboxViewport( int vidWidth, int vidHeight, float progress,
                                       float targetAspect = 16.0f / 9.0f );

// Virtual-space (SPACE2D_SCREEN) clear rectangle outside a narrowed 3D refdef.
struct ViewportMarginRect
{
	float x = 0.0f;
	float y = 0.0f;
	float width = 0.0f;
	float height = 0.0f;
};

// Map pixel-space refdef margins inside (vidWidth x vidHeight) into SPACE2D_SCREEN
// virtual coordinates (screenWidth x screenHeight). Returns at most 4 non-overlapping
// rectangles (top, bottom, left, right) strictly outside the 3D viewport.
std::vector<ViewportMarginRect> ComputeViewportMarginRects(
	int vidWidth, int vidHeight,
	int refX, int refY, int refWidth, int refHeight,
	float screenWidth, float screenHeight );

// Subtitle formatting with speaker extraction and word wrapping (UI-08).
struct FormattedSubtitle
{
	std::string speaker;
	std::string text;
	std::vector<std::string> lines;
};

// Extract speaker name from explicit "Speaker: ..." prefix or audio path ("sound/chars/<char>/..."),
// clean whitespace, and word-wrap text to at most maxLineChars per line (0 = no forced wrap).
FormattedSubtitle FormatSubtitle( const char* rawText, const char* audioPath, int maxLineChars = 56 );

// Optical thin-lens Circle of Confusion matching assets/shaders/glsl/dof_coc.frag (CAM-04).
// Returns signed CoC in [-1, +1] (<0 near, 0 inside sharp focal band, >0 far).
inline float EvalOpticalCoC( float dist, float focusDist, float focusRange, float aperture )
{
	const float range = ( focusRange > 1.0f ) ? focusRange : 1.0f;
	const float invAperture = 2.8f / ( ( aperture > 0.5f ) ? aperture : 0.5f );
	const float delta = dist - focusDist;
	const float halfBand = range * 0.5f;
	const float absDelta = ( delta < 0.0f ) ? -delta : delta;
	const float excess = ( absDelta > halfBand ) ? ( absDelta - halfBand ) : 0.0f;
	const float signDir = ( delta >= 0.0f ) ? 1.0f : -1.0f;
	const float minDist = focusDist * 0.35f;
	const float denom = ( ( dist > minDist ) ? dist : minDist ) + range;
	float cocMag = ( excess / ( ( denom > 1.0f ) ? denom : 1.0f ) ) * invAperture * 2.2f;
	if ( cocMag > 1.0f ) cocMag = 1.0f;
	return signDir * cocMag;
}

// CAM-05: dt-independent exponentially damped rack-focus distance step.
// Reaches ~95% of targetDist over lerpMs (lerpMs <= 0 snaps immediately).
inline float EvalFocusDistanceDamped( float curDist, float targetDist, float lerpMs, float dtSec )
{
	const float clampedTarget = ( targetDist > 1.0f ) ? targetDist : 1.0f;
	if ( lerpMs <= 0.0f || dtSec <= 0.0f || curDist <= 0.0f )
	{
		return clampedTarget;
	}
	const float tauSec = ( lerpMs * 0.001f ) * 0.3333333f;
	if ( tauSec <= 1e-5f )
	{
		return clampedTarget;
	}
	const float ratio = dtSec / tauSec;
	const float alpha = ( ratio >= 20.0f ) ? 1.0f : ( 1.0f - std::exp( -ratio ) );
	const float nextDist = curDist + ( clampedTarget - curDist ) * alpha;
	return ( nextDist > 1.0f ) ? nextDist : 1.0f;
}

} // namespace df3_cam

#endif // DF3_GAME_CAM_SPLINE_H
