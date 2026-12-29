#version 450
#extension GL_GOOGLE_include_directive : enable

#define IS_SKY_GLSL
#include "global.h"

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_GLOBAL_BINDING) uniform Global {
	vkUniformGlobal_t u_global;
};

#include "sky_planet_common.h"

layout(location = 0) in vec3 frag_dir;

layout(location = 0) out vec4 out_color;

// SKY-15 + ENG-57 + ENV-01: Procedural deep-space starfield, galactic nebula,
// TNG/Voyager cylindrical GPU warp starfield streaks, analytical HDR sun,
// detached rotating cloud deck with surface shadows, two-layer Rayleigh/Mie
// atmosphere + exterior limb halo, and planetary rings.

vec3 evalStarLayer( vec3 dir, float scale, float threshold, float timeSec ) {
	vec3 p = dir * scale;
	vec3 fl = floor( p );
	vec3 frac = ( p - fl ) - 0.5;
	vec3 rnd = skyPlanetHash33( ivec3( fl ) );
	if ( rnd.x < threshold ) {
		return vec3( 0.0 );
	}
	vec3 starPos = ( rnd - 0.5 ) * 0.65;
	float d = length( frac - starPos );
	float core = exp( -d * d * 98.0 );
	float halo = exp( -d * d * 18.0 ) * 0.14;
	float mag = pow( ( rnd.x - threshold ) / ( 1.0 - threshold ), 2.2 );
	float twinkle = 0.90 + 0.10 * sin( timeSec * ( 1.8 + rnd.z * 4.5 ) + rnd.y * 62.8318 );
	// O/B/A/F/G/K/M blackbody star spectrum: warm amber -> crisp white -> sapphire blue-white.
	vec3 tint = mix( vec3( 1.00, 0.74, 0.50 ), vec3( 0.68, 0.85, 1.00 ), rnd.y );
	return tint * ( ( core + halo * mag ) * ( 0.32 + 2.15 * mag ) * twinkle );
}

vec3 evalSpaceBackground( vec3 dir, float starDensity, vec3 nebulaTint, float timeSec, float staticFade ) {
	vec3 col = vec3( 0.0010, 0.0014, 0.0024 );
	if ( starDensity <= 0.001 ) {
		return col;
	}
	// Galactic dust band & volumetric deep-space nebula.
	float band = exp( -pow( ( dir.z * 0.85 + dir.y * 0.52 ) * 3.4, 2.0 ) );
	float nebA = skyPlanetFbm3D( dir * 3.2 + vec3( 2.1, -1.4, 0.7 ) );
	float nebB = skyPlanetFbm3D( dir * 6.5 + vec3( -1.8, 3.1, -0.9 ) );
	vec3 nebColor = ( dot( nebulaTint, nebulaTint ) > 1e-6 )
		? nebulaTint
		: vec3( 0.011, 0.016, 0.032 );
	col += nebColor * band * smoothstep( 0.32, 0.86, nebA ) * min( starDensity, 1.6 );
	col += nebColor * 0.45 * smoothstep( 0.45, 0.92, nebB ) * min( starDensity, 1.6 );

	if ( staticFade > 0.001 ) {
		vec3 stars = evalStarLayer( dir, 90.0, 0.83, timeSec )
		           + evalStarLayer( dir, 175.0, 0.88, timeSec ) * 0.78
		           + evalStarLayer( dir, 290.0, 0.92, timeSec ) * 0.50
		           + evalStarLayer( dir, 440.0, 0.95, timeSec ) * 0.28;
		col += stars * ( starDensity * staticFade );
	}
	return col;
}

// ENV-01: Analytical 3D cylindrical tunnel warp starfield streaks (TNG / Voyager).
// Zero pole singularity: streaks attenuate smoothly near the forward/aft vanishing poles
// while an optical warp-field blue flash blooms at the forward vanishing point during engage.
vec3 evalWarpStreaks( vec3 dir, vec3 warpDir, float warpSpeed, float warpTime ) {
	if ( warpSpeed <= 0.001 ) {
		return vec3( 0.0 );
	}
	vec3 wFwd = normalize( warpDir + vec3( 0.0, 0.0, 1e-6 ) );
	vec3 refUp = ( abs( wFwd.z ) < 0.92 ) ? vec3( 0.0, 0.0, 1.0 ) : vec3( 0.0, 1.0, 0.0 );
	vec3 wRight = normalize( cross( wFwd, refUp ) );
	vec3 wUp = cross( wRight, wFwd );

	float cosT = dot( dir, wFwd );
	float x = dot( dir, wRight );
	float y = dot( dir, wUp );
	float sinT = sqrt( max( 1.0 - cosT * cosT, 1e-5 ) );

	// Smooth pole guard avoids angular aliasing right at the vanishing point.
	float poleMask = smoothstep( 0.035, 0.24, sinT );
	float phi = atan( y, x ); // [-pi, pi]
	float uAngle = ( phi / ( 2.0 * 3.14159265359 ) ) + 0.5;
	// Perspective cylinder coordinate along ship flight axis: z = cot(theta).
	float zCyl = cosT / max( sinT, 0.06 );

	vec3 accum = vec3( 0.0 );
	float streakStretch = mix( 0.12, 1.0, smoothstep( 0.02, 0.85, warpSpeed ) );

	for ( int layer = 0; layer < 3; ++layer ) {
		float fLayer = float( layer );
		float angCells = 64.0 + fLayer * 44.0;
		float zScale = 0.65 + fLayer * 0.45;
		float speedMul = ( 3.2 + fLayer * 2.6 ) * ( 0.35 + warpSpeed * 2.6 );

		float u = uAngle * angCells;
		float z = zCyl * zScale + warpTime * speedMul;

		float cellU = floor( u );
		float cellZ = floor( z );
		float fracU = fract( u ) - 0.5;
		float fracZ = fract( z );

		vec3 rnd = skyPlanetHash33( ivec3( int( cellU ), int( cellZ ), layer * 37 + 11 ) );
		float thresh = 0.72 + fLayer * 0.06;
		if ( rnd.x < thresh ) {
			continue;
		}

		// Lateral needle sharpness (Gaussian across azimuth).
		float starU = ( rnd.y - 0.5 ) * 0.58;
		float du = abs( fracU - starU );
		float width = mix( 0.095, 0.045, fLayer * 0.5 );
		float crossProfile = exp( -( du * du ) / ( width * width ) );

		// Longitudinal streak envelope: bright Doppler head at trailing edge of cell,
		// soft fading tail stretching backward with warpSpeed.
		float headPos = 0.18 + rnd.z * 0.35;
		float tailLen = clamp( ( 0.22 + rnd.z * 0.55 ) * streakStretch, 0.06, 0.82 );
		float dz = fracZ - headPos;
		float along = 0.0;
		if ( dz >= 0.0 && dz <= tailLen ) {
			float normT = dz / tailLen;
			along = pow( 1.0 - normT, 1.85 );
		} else if ( dz < 0.0 && dz > -0.06 ) {
			along = smoothstep( -0.06, 0.0, dz );
		}

		// Doppler color shift: crisp cyan-white star head -> warm pale tail.
		float headGlow = exp( -max( dz, 0.0 ) * 16.0 );
		vec3 baseTint = mix( vec3( 0.96, 0.84, 0.68 ), vec3( 0.62, 0.86, 1.00 ), rnd.y );
		vec3 streakCol = mix( baseTint, vec3( 0.78, 0.94, 1.00 ), 0.35 + 0.55 * headGlow );
		float layerBright = ( 1.35 - fLayer * 0.28 ) * ( 0.55 + 1.45 * warpSpeed );
		accum += streakCol * ( crossProfile * along * layerBright );
	}

	// Subtle TNG blue-white warp-field vanish bloom ahead of the bow during high warp / engage.
	float bowAlign = max( cosT, 0.0 );
	float warpFlash = pow( bowAlign, 22.0 ) * smoothstep( 0.35, 1.0, warpSpeed ) * 0.55;
	vec3 bowGlow = vec3( 0.42, 0.74, 1.00 ) * warpFlash;

	return accum * poleMask + bowGlow;
}

vec3 evalSunDisc( vec3 dir, vec3 sunDir, vec3 sunColor, float discRad, float coronaScale ) {
	if ( discRad <= 0.0 ) {
		return vec3( 0.0 );
	}
	float cosAng = dot( dir, sunDir );
	float ang = acos( clamp( cosAng, -1.0, 1.0 ) );
	float disc = smoothstep( discRad * 1.15, discRad * 0.75, ang );
	float corona = exp( -ang * 14.0 ) * 0.55 + exp( -ang * 4.5 ) * 0.08;
	return sunColor * ( disc * 2.4 + corona * max( coronaScale, 0.0 ) );
}

void main() {
	vec3 dir = normalize( frag_dir );
	vec3 planetCenter = u_global.skyOrbitalPlanet.xyz;
	float starDensity = max( u_global.skyOrbitalExtra.y, 0.0 );
	float warpSpeed = clamp( u_global.skyWarpParams.w, 0.0, 1.0 );
	float warpTime = u_global.skyNebulaTint.w;
	vec3 nebulaTint = max( u_global.skyNebulaTint.rgb, vec3( 0.0 ) );
	vec3 sunDir = normalize( u_global.skySunDir.xyz + vec3( 0.0, 0.0, 1e-6 ) );
	vec3 sunColor = max( u_global.skySunColor.rgb, vec3( 0.0 ) );

	// 1. Deep space starfield + nebula + GPU warp starfield streaks.
	float staticFade = mix( 1.0, 0.18, smoothstep( 0.10, 0.75, warpSpeed ) );
	vec3 col = evalSpaceBackground( dir, starDensity, nebulaTint, warpTime, staticFade );
	col += evalWarpStreaks( dir, u_global.skyWarpParams.xyz, warpSpeed, warpTime ) * max( starDensity, 0.75 );

	// 2. Solar disc/corona & orbital planet (skipped cleanly in planetless deep_space / warp modes).
	bool hasPlanet = ( dot( planetCenter, planetCenter ) > 1.01 );
	float tP0 = 0.0, tP1 = 0.0;
	bool hitPlanet = hasPlanet
	              && skyPlanetSolveRaySphere( vec3( 0.0 ), dir, planetCenter, 1.0, tP0, tP1 )
	              && ( tP0 > 0.0 );
	if ( !hitPlanet && warpSpeed < 0.85 ) {
		col += evalSunDisc( dir, sunDir, sunColor, u_global.skySunDir.w, u_global.skySunColor.w )
		     * ( 1.0 - smoothstep( 0.35, 0.85, warpSpeed ) );
	}
	if ( hasPlanet ) {
		col = skyPlanetComposite( col, dir, sunDir, sunColor, false, 0.0 );
	}

	out_color = vec4( max( col, vec3( 0.0 ) ), 1.0 );
}
