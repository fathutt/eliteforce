#version 450
#extension GL_GOOGLE_include_directive : enable

#define IS_SKY_GLSL
#include "global.h"

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_GLOBAL_BINDING) uniform Global {
	vkUniformGlobal_t u_global;
};

layout(location = 0) in vec3 frag_dir;

layout(location = 0) out vec4 out_color;

// SKY-15: Procedural orbital planet sky (inspired by Q2RTX physical_sky_space.comp).
// Renders deep-space starfield, analytical HDR sun, optional planetary rings with
// planet shadow, unit-sphere planet surface (gas giant / terrestrial / arid rocky),
// Rayleigh sunset terminator, Fresnel surface atmosphere, and exterior glowing limb.

// Bit-exact 3D integer hashes avoid floating-point fract() 1-ULP wrap seams under GPU FMA.
uint skyOrbitalMix( uvec3 q ) {
	q = q * uvec3( 1597334673u, 3812015801u, 2798796415u );
	uint h = ( q.x ^ q.y ^ q.z ) * 1597334673u;
	h ^= h >> 15u;
	h *= 2246822519u;
	h ^= h >> 13u;
	return h;
}

float hash31( ivec3 p ) {
	uint h = skyOrbitalMix( uvec3( p ) );
	return float( h >> 8u ) * ( 1.0 / 16777216.0 );
}

vec3 hash33( ivec3 p ) {
	uvec3 u = uvec3( p );
	uint h1 = skyOrbitalMix( u );
	uint h2 = skyOrbitalMix( u ^ uvec3( 0x9E3779B9u, 0x85EBCA6Bu, 0xC2B2AE35u ) );
	uint h3 = skyOrbitalMix( u ^ uvec3( 0x27D4EB2Du, 0x165667B1u, 0x94D049BBu ) );
	return vec3( h1 >> 8u, h2 >> 8u, h3 >> 8u ) * ( 1.0 / 16777216.0 );
}

float noise3D( vec3 p ) {
	vec3 fl = floor( p );
	ivec3 i = ivec3( fl );
	vec3 f = p - fl;
	vec3 u = f * f * ( 3.0 - 2.0 * f );

	float n000 = hash31( i + ivec3( 0, 0, 0 ) );
	float n100 = hash31( i + ivec3( 1, 0, 0 ) );
	float n010 = hash31( i + ivec3( 0, 1, 0 ) );
	float n110 = hash31( i + ivec3( 1, 1, 0 ) );
	float n001 = hash31( i + ivec3( 0, 0, 1 ) );
	float n101 = hash31( i + ivec3( 1, 0, 1 ) );
	float n011 = hash31( i + ivec3( 0, 1, 1 ) );
	float n111 = hash31( i + ivec3( 1, 1, 1 ) );

	float nx00 = mix( n000, n100, u.x );
	float nx10 = mix( n010, n110, u.x );
	float nx01 = mix( n001, n101, u.x );
	float nx11 = mix( n011, n111, u.x );
	float nxy0 = mix( nx00, nx10, u.y );
	float nxy1 = mix( nx01, nx11, u.y );
	return mix( nxy0, nxy1, u.z );
}

float fbm3D( vec3 p ) {
	float v = 0.0;
	float amp = 0.5;
	for ( int i = 0; i < 5; ++i ) {
		v += amp * noise3D( p );
		p = p * 2.04 + vec3( 13.7, 7.1, 19.3 );
		amp *= 0.5;
	}
	return v;
}

bool solveRaySphere( vec3 origin, vec3 dir, vec3 center, float radius, out float tNear, out float tFar ) {
	vec3 oc = origin - center;
	float b = dot( oc, dir );
	float c = dot( oc, oc ) - radius * radius;
	float disc = b * b - c;
	if ( disc < 0.0 ) {
		tNear = 0.0;
		tFar = 0.0;
		return false;
	}
	float sq = sqrt( disc );
	tNear = -b - sq;
	tFar = -b + sq;
	return tFar > 0.0;
}

vec3 evalStarLayer( vec3 dir, float scale, float threshold ) {
	vec3 p = dir * scale;
	vec3 fl = floor( p );
	vec3 frac = ( p - fl ) - 0.5;
	vec3 rnd = hash33( ivec3( fl ) );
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
	float neb = fbm3D( dir * 3.5 + vec3( 2.1, -1.4, 0.7 ) );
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

vec4 evalRingHit( vec3 dir, vec3 center, vec3 sunDir, vec3 sunColor, vec3 atmoTint, out float tRing ) {
	tRing = 1e9;
	vec3 ringN = u_global.skyOrbitalRing.xyz;
	float outerR = u_global.skyOrbitalRing.w;
	float innerR = u_global.skyOrbitalExtra.x;
	if ( dot( ringN, ringN ) < 0.25 || outerR <= innerR + 0.01 ) {
		return vec4( 0.0 );
	}
	ringN = normalize( ringN );
	float denom = dot( dir, ringN );
	if ( abs( denom ) < 1e-5 ) {
		return vec4( 0.0 );
	}
	float t = dot( center, ringN ) / denom;
	if ( t <= 0.0 ) {
		return vec4( 0.0 );
	}
	vec3 hit = dir * t - center;
	float r = length( hit );
	if ( r < innerR || r > outerR ) {
		return vec4( 0.0 );
	}
	tRing = t;
	float radial = ( r - innerR ) / ( outerR - innerR );
	float edgeFade = smoothstep( 0.0, 0.08, radial ) * smoothstep( 1.0, 0.88, radial );
	float bands = 0.55 + 0.45 * sin( radial * 52.0 ) * cos( radial * 19.0 + 0.7 );
	float gap = smoothstep( 0.025, 0.06, abs( radial - 0.62 ) );
	float alpha = clamp( edgeFade * ( 0.22 + 0.52 * bands ) * gap, 0.0, 0.85 );

	// Analytical planet shadow cast onto ring plane.
	float s0, s1;
	bool inShadow = solveRaySphere( dir * t, sunDir, center, 1.0, s0, s1 ) && ( s1 > 0.0 && s0 > -0.001 );
	float shadow = inShadow ? 0.06 : 1.0;

	vec3 ringAlbedo = mix( vec3( 0.68, 0.62, 0.56 ), atmoTint, 0.25 );
	vec3 ringLit = ringAlbedo * sunColor * ( 0.45 * shadow + 0.02 );
	return vec4( ringLit, alpha );
}

void main() {
	vec3 dir = normalize( frag_dir );
	vec3 planetCenter = u_global.skyOrbitalPlanet.xyz;
	float atmoRadius = max( u_global.skyOrbitalPlanet.w, 1.01 );
	vec3 atmoColor = max( u_global.skyOrbitalAtmo.rgb, vec3( 0.0 ) );
	float atmoThickness = max( u_global.skyOrbitalAtmo.w, 0.0 );
	vec3 surfA = max( u_global.skyOrbitalSurfA.rgb, vec3( 0.0 ) );
	float style = u_global.skyOrbitalSurfA.w;
	vec3 surfB = max( u_global.skyOrbitalSurfB.rgb, vec3( 0.0 ) );
	float cloudCov = clamp( u_global.skyOrbitalSurfB.w, 0.0, 1.0 );
	vec3 nightGlow = max( u_global.skyOrbitalNight.rgb, vec3( 0.0 ) );
	float spinPhase = u_global.skyOrbitalNight.w;
	float starDensity = max( u_global.skyOrbitalExtra.y, 0.0 );
	float termSoft = clamp( u_global.skyOrbitalExtra.z, 0.02, 0.5 );

	vec3 sunDir = normalize( u_global.skySunDir.xyz + vec3( 0.0, 0.0, 1e-6 ) );
	vec3 sunColor = max( u_global.skySunColor.rgb, vec3( 0.0 ) );

	// 1. Deep space starfield + solar disc/corona.
	vec3 col = evalSpaceBackground( dir, starDensity );
	vec3 sunCol = evalSunDisc( dir, sunDir, sunColor, u_global.skySunDir.w, u_global.skySunColor.w );

	float tP0 = 0.0, tP1 = 0.0;
	bool hitPlanet = ( dot( planetCenter, planetCenter ) > 1.01 )
	              && solveRaySphere( vec3( 0.0 ), dir, planetCenter, 1.0, tP0, tP1 )
	              && ( tP0 > 0.0 );

	if ( !hitPlanet ) {
		col += sunCol;
	}

	// 2. Planetary ring intersection (split far half behind planet vs near half in front).
	float tRing = 1e9;
	vec4 ringSample = evalRingHit( dir, planetCenter, sunDir, sunColor, atmoColor, tRing );
	if ( ringSample.a > 0.001 && ( !hitPlanet || tRing > tP0 ) ) {
		col = mix( col, ringSample.rgb, ringSample.a );
	}

	// 3. Solid planet sphere shading (surface + terminator + Fresnel atmosphere).
	if ( hitPlanet ) {
		vec3 hitP = dir * tP0;
		vec3 N = normalize( hitP - planetCenter );

		// Rotate surface normal by axial spin around Z for seam-free 3D procedural textures.
		float cs = cos( spinPhase );
		float sn = sin( spinPhase );
		vec3 nRot = vec3( N.x * cs - N.y * sn, N.x * sn + N.y * cs, N.z );

		vec3 albedo = surfA;
		float oceanSpec = 0.0;
		float clouds = 0.0;

		if ( style < 0.5 ) {
			// Style 0: Gas giant zonal storm bands & turbulent eddies.
			float warp = fbm3D( nRot * 3.2 ) * 0.42 + fbm3D( nRot * 7.5 + vec3( 4.2 ) ) * 0.14;
			float lat = nRot.z * 6.5 + warp * 3.8;
			float band = 0.5 + 0.5 * sin( lat * M_PI );
			float storm = smoothstep( 0.58, 0.85, fbm3D( nRot * vec3( 4.0, 4.0, 9.0 ) + vec3( warp * 2.0 ) ) );
			albedo = mix( surfB, surfA, band );
			albedo = mix( albedo, surfA * 1.25 + vec3( 0.06 ), storm * cloudCov );
		} else if ( style < 1.5 ) {
			// Style 1: Terrestrial (ocean + continents + specular sun glint + clouds).
			float cont = fbm3D( nRot * 3.4 );
			float landMask = smoothstep( 0.48, 0.56, cont );
			float polarIce = smoothstep( 0.78, 0.92, abs( nRot.z ) + ( cont - 0.5 ) * 0.25 );
			vec3 landCol = mix( surfB, surfB * 1.35 + vec3( 0.10, 0.07, 0.04 ), smoothstep( 0.55, 0.82, cont ) );
			albedo = mix( surfA, landCol, landMask );
			albedo = mix( albedo, vec3( 0.82, 0.86, 0.90 ), polarIce );

			// Ocean specular reflection on water mask.
			vec3 H = normalize( sunDir - dir );
			float ndh = max( dot( N, H ), 0.0 );
			oceanSpec = ( 1.0 - landMask ) * ( 1.0 - polarIce ) * pow( ndh, 48.0 ) * 0.65;

			// Drifting white cloud layer.
			float cPhase = spinPhase * 1.18;
			vec3 cRot = vec3( N.x * cos( cPhase ) - N.y * sin( cPhase ),
			                  N.x * sin( cPhase ) + N.y * cos( cPhase ), N.z );
			float cn = fbm3D( cRot * 5.2 + vec3( 5.0 ) );
			clouds = smoothstep( 1.0 - cloudCov * 0.85, 1.0 - cloudCov * 0.25, cn );
			albedo = mix( albedo, vec3( 0.90, 0.92, 0.95 ), clouds * 0.88 );
			oceanSpec *= ( 1.0 - clouds * 0.85 );
		} else {
			// Style 2: Arid / rocky / ecumenopolis surface.
			float n1 = fbm3D( nRot * 4.5 );
			float n2 = fbm3D( nRot * 12.0 + vec3( 3.1 ) );
			float ridge = 1.0 - abs( n1 * 2.0 - 1.0 );
			albedo = mix( surfB, surfA, clamp( ridge * 0.75 + n2 * 0.35, 0.0, 1.0 ) );
			if ( cloudCov > 0.01 ) {
				float cn = fbm3D( nRot * 5.8 + vec3( 1.7 ) );
				clouds = smoothstep( 1.0 - cloudCov * 0.75, 1.0, cn );
				albedo = mix( albedo, vec3( 0.80, 0.82, 0.85 ), clouds * 0.55 );
			}
		}

		// Day/night terminator with warm Rayleigh twilight band.
		float ndl = dot( N, sunDir );
		float dayMask = smoothstep( -termSoft, termSoft + 0.15, ndl );
		float diffuse = max( ndl, 0.0 );
		float twilight = exp( -pow( ndl * 6.0, 2.0 ) ) * clamp( atmoThickness, 0.0, 1.0 );
		vec3 sunsetTint = vec3( 1.0, 0.36, 0.10 ) * ( twilight * 0.28 );

		vec3 surfaceLit = albedo * ( sunColor * ( diffuse * 0.85 + dayMask * 0.08 ) + sunsetTint + vec3( 0.008 ) );
		surfaceLit += sunColor * ( oceanSpec * dayMask );

		// Night-side emissive lights (city clusters / volcanic veins) strictly on dark side.
		if ( dot( nightGlow, nightGlow ) > 1e-5 ) {
			float nightMask = smoothstep( 0.05, -0.25, ndl );
			float cityMacro = smoothstep( 0.42, 0.72, fbm3D( nRot * 6.5 ) );
			float cityMicro = smoothstep( 0.55, 0.85, noise3D( nRot * 38.0 ) );
			surfaceLit += nightGlow * ( nightMask * cityMacro * ( 0.25 + 0.75 * cityMicro ) * ( 1.0 - clouds * 0.6 ) );
		}

		// Surface Fresnel atmosphere rim + forward-scattering sun glow.
		float ndv = max( dot( N, -dir ), 0.0 );
		float fresnel = pow( 1.0 - ndv, 3.5 );
		float sunWrap = smoothstep( -0.35, 0.45, ndl );
		float cosSun = max( dot( dir, sunDir ), 0.0 );
		float mieBoost = 1.0 + pow( cosSun, 6.0 ) * 0.85;
		vec3 atmoRim = atmoColor * ( fresnel * sunWrap * atmoThickness * mieBoost * 1.45 );

		col = surfaceLit + atmoRim;
	} else if ( atmoThickness > 0.001 && dot( planetCenter, planetCenter ) > 1.01 ) {
		// 4. Exterior atmosphere halo shell outside solid planet limb (Q2RTX-style glow).
		float tA0 = 0.0, tA1 = 0.0;
		if ( solveRaySphere( vec3( 0.0 ), dir, planetCenter, atmoRadius, tA0, tA1 ) ) {
			float tMid = max( 0.5 * ( max( tA0, 0.0 ) + tA1 ), 0.0 );
			vec3 pMid = dir * tMid - planetCenter;
			float dPerp = length( pMid );
			float h = clamp( ( dPerp - 1.0 ) / max( atmoRadius - 1.0, 1e-4 ), 0.0, 1.0 );
			float density = exp( -4.5 * h ) * ( 1.0 - h );
			vec3 limbN = normalize( pMid );
			float ndl = dot( limbN, sunDir );
			float sunWrap = smoothstep( -0.38, 0.42, ndl );
			float cosSun = max( dot( dir, sunDir ), 0.0 );
			float mie = 1.0 + pow( cosSun, 5.0 ) * 1.1;
			col += atmoColor * ( density * sunWrap * atmoThickness * mie * 1.85 );
		}
	}

	// 5. Near half of planetary rings composited over planet.
	if ( ringSample.a > 0.001 && hitPlanet && tRing <= tP0 ) {
		col = mix( col, ringSample.rgb, ringSample.a );
	}

	out_color = vec4( max( col, vec3( 0.0 ) ), 1.0 );
}
