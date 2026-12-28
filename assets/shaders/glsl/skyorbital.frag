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

// SKY-15 + ENG-57: Procedural orbital planet sky (deep space starfield,
// analytical HDR sun, detached rotating cloud deck with surface shadows,
// two-layer Rayleigh/Mie atmosphere + exterior limb halo, and planetary rings).

vec3 evalStarLayer( vec3 dir, float scale, float threshold ) {
	vec3 p = dir * scale;
	vec3 fl = floor( p );
	vec3 frac = ( p - fl ) - 0.5;
	vec3 rnd = skyPlanetHash33( ivec3( fl ) );
	if ( rnd.x < threshold ) {
		return vec3( 0.0 );
	}
	vec3 starPos = ( rnd - 0.5 ) * 0.65;
	float d = length( frac - starPos );
	float core = exp( -d * d * 95.0 );
	float mag = pow( ( rnd.x - threshold ) / ( 1.0 - threshold ), 2.2 );
	// Blackbody star tint: warm amber -> crisp white -> blue-white
	vec3 tint = mix( vec3( 1.0, 0.78, 0.58 ), vec3( 0.72, 0.86, 1.0 ), rnd.y );
	return tint * ( core * ( 0.35 + 1.9 * mag ) );
}

vec3 evalSpaceBackground( vec3 dir, float starDensity ) {
	vec3 col = vec3( 0.0012, 0.0016, 0.0028 );
	if ( starDensity <= 0.001 ) {
		return col;
	}
	// Subtle galactic dust band along tilted plane.
	float band = exp( -pow( ( dir.z * 0.85 + dir.y * 0.52 ) * 3.8, 2.0 ) );
	float neb = skyPlanetFbm3D( dir * 3.5 + vec3( 2.1, -1.4, 0.7 ) );
	col += vec3( 0.010, 0.014, 0.026 ) * band * smoothstep( 0.35, 0.85, neb ) * min( starDensity, 1.5 );

	vec3 stars = evalStarLayer( dir, 95.0, 0.84 )
	           + evalStarLayer( dir, 185.0, 0.89 ) * 0.75
	           + evalStarLayer( dir, 310.0, 0.93 ) * 0.45;
	return col + stars * starDensity;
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
	vec3 sunDir = normalize( u_global.skySunDir.xyz + vec3( 0.0, 0.0, 1e-6 ) );
	vec3 sunColor = max( u_global.skySunColor.rgb, vec3( 0.0 ) );

	// 1. Deep space starfield + solar disc/corona (occluded behind planet sphere).
	vec3 col = evalSpaceBackground( dir, starDensity );
	float tP0 = 0.0, tP1 = 0.0;
	bool hitPlanet = ( dot( planetCenter, planetCenter ) > 1.01 )
	              && skyPlanetSolveRaySphere( vec3( 0.0 ), dir, planetCenter, 1.0, tP0, tP1 )
	              && ( tP0 > 0.0 );
	if ( !hitPlanet ) {
		col += evalSunDisc( dir, sunDir, sunColor, u_global.skySunDir.w, u_global.skySunColor.w );
	}

	// 2. Orbital planet, detached clouds with surface shadows, two-layer atmosphere & rings.
	col = skyPlanetComposite( col, dir, sunDir, sunColor, false, 0.0 );

	out_color = vec4( max( col, vec3( 0.0 ) ), 1.0 );
}
