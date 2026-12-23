/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "cgame/cam_spline.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace df3_cam
{
namespace
{

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;

void NormalizeQuat( float q[4] )
{
	const float len = std::sqrt( q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] );
	if ( len > 1e-7f )
	{
		const float inv = 1.0f / len;
		q[0] *= inv;
		q[1] *= inv;
		q[2] *= inv;
		q[3] *= inv;
	}
	else
	{
		q[0] = q[1] = q[2] = 0.0f;
		q[3] = 1.0f;
	}
}

void EvalCatmullRomDerivVec3( const float p0[3], const float p1[3], const float p2[3], const float p3[3],
                              float u, float out[3] )
{
	const float u2 = u * u;
	for ( int i = 0; i < 3; ++i )
	{
		const float a = -p0[i] + p2[i];
		const float b = 2.0f * ( 2.0f * p0[i] - 5.0f * p1[i] + 4.0f * p2[i] - p3[i] );
		const float c = 3.0f * ( -p0[i] + 3.0f * p1[i] - 3.0f * p2[i] + p3[i] );
		out[i] = 0.5f * ( a + b * u + c * u2 );
	}
}

std::string Trim( const std::string& s )
{
	size_t a = 0;
	while ( a < s.size() && std::isspace( static_cast<unsigned char>( s[a] ) ) )
		++a;
	size_t b = s.size();
	while ( b > a && std::isspace( static_cast<unsigned char>( s[b - 1] ) ) )
		--b;
	return s.substr( a, b - a );
}

std::string ToLowerAscii( const std::string& s )
{
	std::string out = s;
	for ( char& c : out )
		c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
	return out;
}

std::string SpeakerFromAudioPath( const char* audioPath )
{
	if ( !audioPath || !audioPath[0] )
		return {};
	std::string p( audioPath );
	for ( char& c : p )
		if ( c == '\\' )
			c = '/';
	const std::string low = ToLowerAscii( p );

	// Look for "chars/<folder>/" convention used across JO & JA dialogue.
	const std::string marker = "chars/";
	const size_t pos = low.find( marker );
	if ( pos == std::string::npos )
		return {};
	const size_t start = pos + marker.size();
	const size_t slash = low.find( '/', start );
	if ( slash == std::string::npos || slash <= start )
		return {};
	const std::string tag = low.substr( start, slash - start );

	struct KnownSpeaker { const char* key; const char* display; };
	static const KnownSpeaker kKnown[] = {
		{ "kyle",       "Kyle Katarn" },
		{ "jan",        "Jan Ors" },
		{ "mothma",     "Mon Mothma" },
		{ "monmothma",  "Mon Mothma" },
		{ "luke",       "Luke Skywalker" },
		{ "jaden",      "Jaden Korr" },
		{ "rosh",       "Rosh Penin" },
		{ "lando",      "Lando Calrissian" },
		{ "desann",     "Desann" },
		{ "tavion",     "Tavion" },
		{ "galak",      "Galak Fyyar" },
		{ "chewie",     "Chewbacca" },
		{ "chewbacca",  "Chewbacca" },
		{ "boba",       "Boba Fett" },
		{ "fett",       "Boba Fett" },
		{ "alora",      "Alora" },
		{ "morgan",     "Morgan Katarn" },
		{ "reelo",      "Reelo Baruk" },
		{ "chiss",      "Bartender" },
		{ "stormtrooper","Stormtrooper" },
		{ "imperial",   "Imperial Officer" },
		{ "officer",    "Imperial Officer" },
		{ "rebel",      "New Republic Trooper" },
		{ "protocol",   "Protocol Droid" },
		{ "r2d2",       "R2-D2" },
	};
	for ( const auto& k : kKnown )
	{
		if ( tag == k.key )
			return k.display;
	}

	// Fallback: convert folder name ("jedi_trainer" -> "Jedi Trainer").
	std::string out;
	bool capNext = true;
	for ( char c : tag )
	{
		if ( c == '_' || c == '-' )
		{
			if ( !out.empty() && out.back() != ' ' )
				out.push_back( ' ' );
			capNext = true;
		}
		else if ( std::isalpha( static_cast<unsigned char>( c ) ) )
		{
			out.push_back( capNext
				? static_cast<char>( std::toupper( static_cast<unsigned char>( c ) ) )
				: c );
			capNext = false;
		}
	}
	return Trim( out );
}

} // namespace

float EaseInOut( float t )
{
	const float x = std::clamp( t, 0.0f, 1.0f );
	// Quintic smootherstep: C2-continuous with zero 1st & 2nd derivatives at endpoints.
	return x * x * x * ( x * ( x * 6.0f - 15.0f ) + 10.0f );
}

float NormalizeAngle180( float deg )
{
	float a = std::fmod( deg + 180.0f, 360.0f );
	if ( a < 0.0f )
		a += 360.0f;
	return a - 180.0f;
}

float AngleDeltaDeg( float fromDeg, float toDeg )
{
	return NormalizeAngle180( toDeg - fromDeg );
}

void QuakeEulerDegToQuat( const float eulerDeg[3], float outQuat[4] )
{
	// Matches AnglesToAxis / QuatToQuakeEulerDeg: R = Rz(yaw) * Ry(pitch) * Rx(roll).
	const float hp = eulerDeg[0] * 0.5f * kDegToRad;
	const float hy = eulerDeg[1] * 0.5f * kDegToRad;
	const float hr = eulerDeg[2] * 0.5f * kDegToRad;

	const float cp = std::cos( hp ), sp = std::sin( hp );
	const float cy = std::cos( hy ), sy = std::sin( hy );
	const float cr = std::cos( hr ), sr = std::sin( hr );

	outQuat[0] = sr * cp * cy - cr * sp * sy;
	outQuat[1] = cr * sp * cy + sr * cp * sy;
	outQuat[2] = cr * cp * sy - sr * sp * cy;
	outQuat[3] = cr * cp * cy + sr * sp * sy;
	NormalizeQuat( outQuat );
}

void QuatToQuakeEulerDeg( const float q[4], float outEulerDeg[3] )
{
	const float x = q[0], y = q[1], z = q[2], w = q[3];
	const float r00 = 1.0f - 2.0f * ( y * y + z * z );
	const float r01 = 2.0f * ( x * y - w * z );
	const float r10 = 2.0f * ( x * y + w * z );
	const float r11 = 1.0f - 2.0f * ( x * x + z * z );
	const float r20 = 2.0f * ( x * z - w * y );
	const float r21 = 2.0f * ( y * z + w * x );
	const float r22 = 1.0f - 2.0f * ( x * x + y * y );

	const float sp = std::clamp( -r20, -1.0f, 1.0f );
	const float pitch = std::asin( sp );
	if ( std::fabs( std::cos( pitch ) ) > 1e-5f )
	{
		outEulerDeg[0] = pitch * kRadToDeg;
		outEulerDeg[1] = std::atan2( r10, r00 ) * kRadToDeg;
		outEulerDeg[2] = std::atan2( r21, r22 ) * kRadToDeg;
	}
	else
	{
		outEulerDeg[0] = pitch * kRadToDeg;
		outEulerDeg[1] = std::atan2( -r01, r11 ) * kRadToDeg;
		outEulerDeg[2] = 0.0f;
	}
}

void QuatSlerp( const float a[4], const float b[4], float t, float out[4] )
{
	const float u = std::clamp( t, 0.0f, 1.0f );
	float bx = b[0], by = b[1], bz = b[2], bw = b[3];
	float dot = a[0] * bx + a[1] * by + a[2] * bz + a[3] * bw;
	if ( dot < 0.0f )
	{
		dot = -dot;
		bx = -bx; by = -by; bz = -bz; bw = -bw;
	}
	if ( dot > 0.9995f )
	{
		out[0] = a[0] + ( bx - a[0] ) * u;
		out[1] = a[1] + ( by - a[1] ) * u;
		out[2] = a[2] + ( bz - a[2] ) * u;
		out[3] = a[3] + ( bw - a[3] ) * u;
		NormalizeQuat( out );
		return;
	}
	const float theta = std::acos( std::clamp( dot, -1.0f, 1.0f ) );
	const float sinTheta = std::sin( theta );
	const float w0 = std::sin( ( 1.0f - u ) * theta ) / sinTheta;
	const float w1 = std::sin( u * theta ) / sinTheta;
	out[0] = a[0] * w0 + bx * w1;
	out[1] = a[1] * w0 + by * w1;
	out[2] = a[2] * w0 + bz * w1;
	out[3] = a[3] * w0 + bw * w1;
	NormalizeQuat( out );
}

void QuatMultiply( const float a[4], const float b[4], float out[4] )
{
	const float ax = a[0], ay = a[1], az = a[2], aw = a[3];
	const float bx = b[0], by = b[1], bz = b[2], bw = b[3];
	out[0] = aw * bx + ax * bw + ay * bz - az * by;
	out[1] = aw * by - ax * bz + ay * bw + az * bx;
	out[2] = aw * bz + ax * by - ay * bx + az * bw;
	out[3] = aw * bw - ax * bx - ay * by - az * bz;
}

void QuatConjugate( const float q[4], float out[4] )
{
	out[0] = -q[0];
	out[1] = -q[1];
	out[2] = -q[2];
	out[3] =  q[3];
}

void EvalQuatSlerpEuler( const float startDeg[3], const float endDeg[3], float t, float outDeg[3] )
{
	float qa[4], qb[4], qm[4];
	QuakeEulerDegToQuat( startDeg, qa );
	QuakeEulerDegToQuat( endDeg, qb );
	QuatSlerp( qa, qb, t, qm );
	QuatToQuakeEulerDeg( qm, outDeg );
}

void EvalCatmullRomVec3( const float p0[3], const float p1[3], const float p2[3], const float p3[3],
                         float u, float out[3] )
{
	const float x = std::clamp( u, 0.0f, 1.0f );
	const float x2 = x * x;
	const float x3 = x2 * x;
	for ( int i = 0; i < 3; ++i )
	{
		out[i] = 0.5f * (
			( 2.0f * p1[i] ) +
			( -p0[i] + p2[i] ) * x +
			( 2.0f * p0[i] - 5.0f * p1[i] + 4.0f * p2[i] - p3[i] ) * x2 +
			( -p0[i] + 3.0f * p1[i] - 3.0f * p2[i] + p3[i] ) * x3
		);
	}
}

bool SampleRoffClip( const dfo_anim::Clip& clip, float timeSec, RoffSample& out )
{
	if ( clip.tracks.empty() )
		return false;
	const Df2DfoTrack& tr = clip.tracks[0];
	const size_t nKeys = tr.times.size();
	if ( nKeys < 2 )
		return false;

	const float tStart = tr.times.front();
	const float tEnd = tr.times.back();
	const float duration = std::max( 0.0f, ( clip.duration > 0.0f ) ? clip.duration : ( tEnd - tStart ) );
	out.durationSec = duration;
	out.finished = ( timeSec >= duration );

	const float clampedRel = std::clamp( timeSec, 0.0f, std::max( 0.0f, tEnd - tStart ) );
	const float sampleT = tStart + clampedRel;

	// Binary search segment [k1, k2] with times[k1] <= sampleT <= times[k2].
	size_t k1 = 0;
	if ( sampleT >= tEnd )
	{
		k1 = nKeys - 2;
	}
	else if ( sampleT > tStart )
	{
		auto it = std::upper_bound( tr.times.begin(), tr.times.end(), sampleT );
		k1 = ( it == tr.times.begin() ) ? 0 : static_cast<size_t>( ( it - tr.times.begin() ) - 1 );
		if ( k1 >= nKeys - 1 )
			k1 = nKeys - 2;
	}
	const size_t k2 = k1 + 1;
	const size_t k0 = ( k1 > 0 ) ? ( k1 - 1 ) : 0;
	const size_t k3 = ( k2 + 1 < nKeys ) ? ( k2 + 1 ) : ( nKeys - 1 );

	const float segDt = tr.times[k2] - tr.times[k1];
	const float u = ( segDt > 1e-6f ) ? std::clamp( ( sampleT - tr.times[k1] ) / segDt, 0.0f, 1.0f ) : 0.0f;

	const bool hasT = ( tr.t.size() >= nKeys * 3 );
	const bool hasQ = ( tr.q.size() >= nKeys * 4 );

	if ( hasT )
	{
		const float* baseT = &tr.t[0];
		float pos[3] = {};
		float deriv[3] = {};
		if ( nKeys >= 3 )
		{
			// Extrapolate natural boundary control points (2*p1 - p2 / 2*p2 - p1) so ends don't pinch!
			float p0[3], p3[3];
			for ( int i = 0; i < 3; ++i )
			{
				p0[i] = ( k1 > 0 ) ? tr.t[k0 * 3 + i] : ( 2.0f * tr.t[k1 * 3 + i] - tr.t[k2 * 3 + i] );
				p3[i] = ( k2 + 1 < nKeys ) ? tr.t[k3 * 3 + i] : ( 2.0f * tr.t[k2 * 3 + i] - tr.t[k1 * 3 + i] );
			}
			EvalCatmullRomVec3( p0, &tr.t[k1 * 3], &tr.t[k2 * 3], p3, u, pos );
			EvalCatmullRomDerivVec3( p0, &tr.t[k1 * 3], &tr.t[k2 * 3], p3, u, deriv );
		}
		else
		{
			for ( int i = 0; i < 3; ++i )
			{
				pos[i] = tr.t[k1 * 3 + i] + ( tr.t[k2 * 3 + i] - tr.t[k1 * 3 + i] ) * u;
				deriv[i] = tr.t[k2 * 3 + i] - tr.t[k1 * 3 + i];
			}
		}
		const float invDt = ( segDt > 1e-6f ) ? ( 1.0f / segDt ) : 0.0f;
		for ( int i = 0; i < 3; ++i )
		{
			out.posDelta[i] = pos[i] - baseT[i];
			out.vel[i] = out.finished ? 0.0f : ( deriv[i] * invDt );
		}
	}
	else
	{
		out.posDelta[0] = out.posDelta[1] = out.posDelta[2] = 0.0f;
		out.vel[0] = out.vel[1] = out.vel[2] = 0.0f;
	}

	if ( hasQ )
	{
		const float* qBase = &tr.q[0];
		float qCur[4] = {};
		QuatSlerp( &tr.q[k1 * 4], &tr.q[k2 * 4], u, qCur );

		// Relative quaternion from key 0: qRel = qCur * conj(qBase)
		float qBaseInv[4] = {};
		QuatConjugate( qBase, qBaseInv );
		float qRel[4] = {};
		QuatMultiply( qCur, qBaseInv, qRel );
		NormalizeQuat( qRel );

		for ( int i = 0; i < 4; ++i )
			out.quat[i] = qRel[i];

		float eBase[3] = {}, eCur[3] = {}, eK1[3] = {}, eK2[3] = {};
		QuatToQuakeEulerDeg( qBase, eBase );
		QuatToQuakeEulerDeg( qCur, eCur );
		QuatToQuakeEulerDeg( &tr.q[k1 * 4], eK1 );
		QuatToQuakeEulerDeg( &tr.q[k2 * 4], eK2 );
		const float invDt = ( segDt > 1e-6f ) ? ( 1.0f / segDt ) : 0.0f;
		for ( int i = 0; i < 3; ++i )
		{
			out.rotDelta[i] = AngleDeltaDeg( eBase[i], eCur[i] );
			out.angVel[i] = out.finished ? 0.0f : ( AngleDeltaDeg( eK1[i], eK2[i] ) * invDt );
		}
	}
	else
	{
		out.quat[0] = out.quat[1] = out.quat[2] = 0.0f;
		out.quat[3] = 1.0f;
		out.rotDelta[0] = out.rotDelta[1] = out.rotDelta[2] = 0.0f;
		out.angVel[0] = out.angVel[1] = out.angVel[2] = 0.0f;
	}

	return true;
}

void CollectRoffNotesInWindow( const dfo_anim::Clip& clip, float prevTimeSec, float curTimeSec,
                               std::vector<const char*>& outNotes )
{
	for ( const auto& ev : clip.notes )
	{
		if ( ev.text.empty() )
			continue;
		const bool afterPrev = ( prevTimeSec < 0.0f ) ? ( ev.time >= 0.0f ) : ( ev.time > prevTimeSec );
		if ( afterPrev && ev.time <= curTimeSec )
			outNotes.push_back( ev.text.c_str() );
	}
}

void EvalShakeOffset( float elapsedSec, float durationSec, float intensity, float fovDeg,
                      float outPosOffset[3], float outAngOffset[3] )
{
	outPosOffset[0] = outPosOffset[1] = outPosOffset[2] = 0.0f;
	outAngOffset[0] = outAngOffset[1] = outAngOffset[2] = 0.0f;

	if ( durationSec <= 0.0f || intensity <= 0.0f || elapsedSec < 0.0f || elapsedSec >= durationSec )
		return;

	const float u = std::clamp( elapsedSec / durationSec, 0.0f, 1.0f );
	const float decay = ( 1.0f - u ) * ( 1.0f - u ); // smooth quadratic trauma falloff
	const float fovScale = std::clamp( fovDeg / 90.0f, 0.35f, 1.35f );
	const float amp = intensity * decay * fovScale;

	// Deterministic incommensurate-frequency organic tremor (identical at 30/60/144/240 FPS).
	const float t = elapsedSec;
	const float nx = 0.55f * std::sin( t * 37.7f + 0.3f ) + 0.45f * std::sin( t * 61.3f + 1.9f );
	const float ny = 0.55f * std::sin( t * 43.1f + 2.1f ) + 0.45f * std::sin( t * 67.9f + 0.7f );
	const float nz = 0.55f * std::sin( t * 31.4f + 4.2f ) + 0.45f * std::sin( t * 53.6f + 3.1f );

	outPosOffset[0] = nx * amp * 0.65f;
	outPosOffset[1] = ny * amp * 0.65f;
	outPosOffset[2] = nz * amp * 0.65f;

	const float ap = 0.60f * std::sin( t * 29.3f + 1.1f ) + 0.40f * std::sin( t * 51.7f + 2.7f );
	const float ay = 0.60f * std::sin( t * 33.9f + 3.5f ) + 0.40f * std::sin( t * 57.1f + 0.4f );
	outAngOffset[0] = ap * amp * 0.55f;
	outAngOffset[1] = ay * amp * 0.55f;
	outAngOffset[2] = 0.0f;
}

void EvalBreathOffset( float timeSec, float fovDeg, float strength,
                       float outPosOffset[3], float outAngOffset[3] )
{
	outPosOffset[0] = outPosOffset[1] = outPosOffset[2] = 0.0f;
	outAngOffset[0] = outAngOffset[1] = outAngOffset[2] = 0.0f;

	if ( strength <= 0.0f || fovDeg >= 65.0f )
		return;

	// Scale gently from 0 at FOV=65 deg (architectural wide) up to full subtle tripod life at FOV<=34 deg.
	const float lensWeight = std::clamp( ( 65.0f - fovDeg ) / 31.0f, 0.0f, 1.0f ) * strength;
	const float t = timeSec;

	// Low-frequency 0.16..0.28 Hz breathing (Star Wars OT tripod/dolly discipline).
	const float pitchWave = 0.65f * std::sin( t * ( 2.0f * kPi * 0.21f ) ) +
	                        0.35f * std::sin( t * ( 2.0f * kPi * 0.13f ) + 1.4f );
	const float yawWave   = 0.65f * std::sin( t * ( 2.0f * kPi * 0.17f ) + 0.8f ) +
	                        0.35f * std::sin( t * ( 2.0f * kPi * 0.27f ) + 2.3f );
	const float zWave     = std::sin( t * ( 2.0f * kPi * 0.19f ) + 0.5f );

	outPosOffset[2] = zWave * 0.18f * lensWeight;
	outAngOffset[0] = pitchWave * 0.09f * lensWeight;
	outAngOffset[1] = yawWave * 0.07f * lensWeight;
	outAngOffset[2] = 0.0f;
}

void EvalLookAtDamped( const float curDeg[3], const float targetDeg[3],
                       float speed, float dtSec, float outDeg[3] )
{
	if ( dtSec <= 0.0f || speed <= 0.0f )
	{
		outDeg[0] = curDeg[0];
		outDeg[1] = curDeg[1];
		outDeg[2] = curDeg[2];
		return;
	}
	const float alpha = 1.0f - std::exp( -speed * dtSec );
	for ( int i = 0; i < 3; ++i )
	{
		const float delta = AngleDeltaDeg( curDeg[i], targetDeg[i] );
		outDeg[i] = curDeg[i] + delta * alpha;
	}
}

void ComputeLookAtAngles( const float eyePos[3], const float targetPos[3], float outDeg[3] )
{
	const float dx = targetPos[0] - eyePos[0];
	const float dy = targetPos[1] - eyePos[1];
	const float dz = targetPos[2] - eyePos[2];
	const float horiz = std::hypot( dx, dy );
	if ( horiz < 1e-5f && std::fabs( dz ) < 1e-5f )
	{
		outDeg[0] = outDeg[1] = outDeg[2] = 0.0f;
		return;
	}
	// Quake pitch: negative looks up (+Z), positive looks down (-Z).
	outDeg[0] = -std::atan2( dz, horiz ) * kRadToDeg;
	outDeg[1] =  std::atan2( dy, dx ) * kRadToDeg;
	outDeg[2] =  0.0f;
}

ViewportRect ComputeLetterboxViewport( int vidWidth, int vidHeight, float progress, float targetAspect )
{
	ViewportRect r{};
	if ( vidWidth <= 0 || vidHeight <= 0 )
		return r;

	const float p = std::clamp( progress, 0.0f, 1.0f );
	r.width = vidWidth & ~1;
	r.height = vidHeight & ~1;
	r.x = ( vidWidth - r.width ) / 2;
	r.y = ( vidHeight - r.height ) / 2;

	const float idealWidth = static_cast<float>( vidHeight ) * targetAspect;
	const float sideBarFull = ( static_cast<float>( vidWidth ) - idealWidth ) * 0.5f;
	if ( sideBarFull > 1.0f )
	{
		r.sideBars = true;
		const int bar = static_cast<int>( std::lround( sideBarFull * p ) );
		r.barPixels = std::max( 0, bar );
		int w = ( vidWidth - 2 * r.barPixels ) & ~1;
		w = std::max( 2, std::min( vidWidth, w ) );
		r.width = w;
		r.x = ( vidWidth - w ) / 2;
		r.height = vidHeight & ~1;
		r.y = ( vidHeight - r.height ) / 2;
	}
	else
	{
		r.sideBars = false;
		// Standard 16:9 / 4:3 cinematic top & bottom bars (10% of height each at full progress).
		r.barPixels = static_cast<int>( std::lround( static_cast<float>( vidHeight ) * 0.10f * p ) );
	}
	return r;
}

std::vector<ViewportMarginRect> ComputeViewportMarginRects(
	int vidWidth, int vidHeight,
	int refX, int refY, int refWidth, int refHeight,
	float screenWidth, float screenHeight )
{
	std::vector<ViewportMarginRect> out;
	if ( vidWidth <= 0 || vidHeight <= 0 || screenWidth <= 0.0f || screenHeight <= 0.0f )
		return out;

	const int leftPx = std::clamp( refX, 0, vidWidth );
	const int topPx = std::clamp( refY, 0, vidHeight );
	const int rightPx = std::clamp( refX + std::max( 0, refWidth ), leftPx, vidWidth );
	const int bottomPx = std::clamp( refY + std::max( 0, refHeight ), topPx, vidHeight );

	if ( leftPx == 0 && topPx == 0 && rightPx == vidWidth && bottomPx == vidHeight )
		return out;

	const float sx = screenWidth / static_cast<float>( vidWidth );
	const float sy = screenHeight / static_cast<float>( vidHeight );

	const float vLeft = static_cast<float>( leftPx ) * sx;
	const float vTop = static_cast<float>( topPx ) * sy;
	const float vRight = static_cast<float>( rightPx ) * sx;
	const float vBottom = static_cast<float>( bottomPx ) * sy;
	const float vMidH = vBottom - vTop;

	if ( vTop > 0.0f )
		out.push_back( ViewportMarginRect{ 0.0f, 0.0f, screenWidth, vTop } );
	if ( vBottom < screenHeight )
		out.push_back( ViewportMarginRect{ 0.0f, vBottom, screenWidth, screenHeight - vBottom } );
	if ( vMidH > 0.0f )
	{
		if ( vLeft > 0.0f )
			out.push_back( ViewportMarginRect{ 0.0f, vTop, vLeft, vMidH } );
		if ( vRight < screenWidth )
			out.push_back( ViewportMarginRect{ vRight, vTop, screenWidth - vRight, vMidH } );
	}
	return out;
}

FormattedSubtitle FormatSubtitle( const char* rawText, const char* audioPath, int maxLineChars )
{
	FormattedSubtitle res{};
	if ( !rawText || !rawText[0] )
		return res;

	// Strip Quake color codes (^0..^9) and collapse runs of spaces/tabs.
	std::string clean;
	clean.reserve( std::strlen( rawText ) );
	for ( const char* p = rawText; *p; ++p )
	{
		if ( *p == '^' && p[1] && std::isdigit( static_cast<unsigned char>( p[1] ) ) )
		{
			++p;
			continue;
		}
		if ( *p == '\r' )
			continue;
		clean.push_back( *p );
	}
	clean = Trim( clean );
	if ( clean.empty() )
		return res;

	// Check for explicit speaker prefix ("Mon Mothma: ..." or "KYLE: ...").
	const size_t colon = clean.find( ':' );
	if ( colon != std::string::npos && colon >= 2 && colon <= 28 )
	{
		bool validName = true;
		for ( size_t i = 0; i < colon; ++i )
		{
			const unsigned char ch = static_cast<unsigned char>( clean[i] );
			if ( !std::isalnum( ch ) && ch != ' ' && ch != '-' && ch != '\'' && ch != '.' )
			{
				validName = false;
				break;
			}
		}
		if ( validName && colon + 1 < clean.size() && clean[colon + 1] == ' ' )
		{
			res.speaker = Trim( clean.substr( 0, colon ) );
			clean = Trim( clean.substr( colon + 1 ) );
		}
	}

	if ( res.speaker.empty() )
		res.speaker = SpeakerFromAudioPath( audioPath );

	res.text = clean;

	// Word-wrap into lines without splitting words (unless a single token exceeds maxLineChars).
	if ( maxLineChars <= 0 )
	{
		res.lines.push_back( res.text );
		return res;
	}

	std::string curLine;
	size_t i = 0;
	while ( i < clean.size() )
	{
		if ( clean[i] == '\n' )
		{
			if ( !curLine.empty() )
			{
				res.lines.push_back( curLine );
				curLine.clear();
			}
			++i;
			continue;
		}
		while ( i < clean.size() && ( clean[i] == ' ' || clean[i] == '\t' ) )
			++i;
		if ( i >= clean.size() )
			break;
		size_t j = i;
		while ( j < clean.size() && clean[j] != ' ' && clean[j] != '\t' && clean[j] != '\n' )
			++j;
		const std::string word = clean.substr( i, j - i );
		i = j;

		if ( curLine.empty() )
		{
			curLine = word;
		}
		else if ( static_cast<int>( curLine.size() + 1 + word.size() ) <= maxLineChars )
		{
			curLine.push_back( ' ' );
			curLine += word;
		}
		else
		{
			res.lines.push_back( curLine );
			curLine = word;
		}
	}
	if ( !curLine.empty() )
		res.lines.push_back( curLine );

	return res;
}

} // namespace df3_cam
