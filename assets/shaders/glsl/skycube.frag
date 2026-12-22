#version 450
#extension GL_GOOGLE_include_directive : enable

#define IS_SKY_GLSL
#include "global.h"

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_GLOBAL_BINDING) uniform Global {
	vkUniformGlobal_t u_global;
};

layout(set = VK_DESC_TEXTURE0, binding = 0) uniform samplerCube skybox;

layout(location = 0) in vec3 frag_dir;

layout(location = 0) out vec4 out_color;

// Fast bit-exact integer 2D hash + value noise for zero-texture 2.5D drifting clouds (SKY-11).
// Integer hashing avoids floating-point fract() 1-ULP wrap seams under GPU FMA contraction.
float skyHash21( ivec2 p ) {
	uvec2 q = uvec2( p ) * uvec2( 1597334673u, 3812015801u );
	uint h = ( q.x ^ q.y ) * 1597334673u;
	h ^= h >> 15u;
	h *= 2246822519u;
	h ^= h >> 13u;
	return float( h >> 8u ) * ( 1.0 / 16777216.0 );
}

float skyValueNoise( vec2 p ) {
	vec2 fl = floor( p );
	ivec2 i = ivec2( fl );
	vec2 f = p - fl;
	vec2 u = f * f * ( 3.0 - 2.0 * f );
	float a = skyHash21( i );
	float b = skyHash21( i + ivec2( 1, 0 ) );
	float c = skyHash21( i + ivec2( 0, 1 ) );
	float d = skyHash21( i + ivec2( 1, 1 ) );
	return mix( mix( a, b, u.x ), mix( c, d, u.x ), u.y );
}

float skyFbm4( vec2 p ) {
	const mat2 rot = mat2( 0.80, 0.60, -0.60, 0.80 );
	float v = 0.0;
	float a = 0.50;
	for ( int i = 0; i < 4; ++i ) {
		v += a * skyValueNoise( p );
		p = rot * p * 2.04 + vec2( 17.3, 9.7 );
		a *= 0.50;
	}
	return v;
}

// The whole point of the cubemap: one sample, by direction, and the hardware
// picks the face and filters across the edges between them. SKY-11 overlays
// 1-2 drifting 2.5D cloud layers and PBR-51 adds an analytical HDR sun disc
// and Mie corona directly into the HDR scene buffer (feeding CoD:AW bloom).
void main() {
	vec3 col = texture( skybox, frag_dir ).rgb;

	float cloudCoverage = u_global.skyCloudParams.x;
	float sunRadius = u_global.skySunDir.w;

	if ( cloudCoverage <= 0.001 && sunRadius <= 0.0 ) {
		out_color = vec4( col, 1.0 );
		return;
	}

	vec3 dir = normalize( frag_dir );
	vec3 sunDir = normalize( u_global.skySunDir.xyz + vec3( 0.0, 0.0, 1e-6 ) );
	vec3 sunTint = max( u_global.skySunColor.rgb, vec3( 0.0 ) );
	float cosSun = dot( dir, sunDir );

	// SKY-11: 2.5D drifting cumulus + high wispy cirrus layers on curved dome.
	float cloudAlpha = 0.0;
	if ( cloudCoverage > 0.001 && dir.z > 0.005 ) {
		float t = u_global.skyCloudParams.y;
		float uvScale = max( u_global.skyCloudParams.z, 0.1 );
		// Curved dome projection avoids UV stretch explosion near the horizon.
		vec2 domeUv = dir.xy / ( dir.z + 0.18 ) * uvScale;

		vec2 uv1 = domeUv + vec2( 0.011, 0.006 ) * t;
		vec2 uv2 = domeUv * 2.15 + vec2( -0.005, 0.009 ) * t + vec2( 4.2, 1.9 );

		float n1 = skyFbm4( uv1 );
		float n2 = skyFbm4( uv2 );
		float threshold = 1.0 - clamp( cloudCoverage, 0.05, 0.90 );
		float cumulus = smoothstep( threshold - 0.12, threshold + 0.24, n1 );
		float cirrus = smoothstep( 0.56, 0.88, n2 ) * 0.42;

		float horizonFade = smoothstep( 0.015, 0.24, dir.z );
		cloudAlpha = clamp( ( cumulus * 0.72 + cirrus * ( 1.0 - cumulus * 0.5 ) ) * horizonFade, 0.0, 0.82 );

		// Henyey-Greenstein forward scattering silver-lining around sun direction.
		const float g = 0.72;
		float g2 = g * g;
		float hg = ( 1.0 - g2 ) / pow( max( 1.0 + g2 - 2.0 * g * cosSun, 0.08 ), 1.5 );
		float silver = clamp( hg * 0.085 * u_global.skyCloudParams.w, 0.0, 1.8 );

		// Cloud body blends sky luminance with sun-facing rim lighting.
		vec3 skyBase = max( col, vec3( 0.22, 0.26, 0.34 ) );
		vec3 cloudLit = mix( skyBase * 1.18, vec3( 0.95, 0.97, 1.00 ), 0.45 )
			+ sunTint * ( 0.24 + silver * ( 1.0 - 0.45 * cumulus ) );
		// Subtle darker underside in dense cloud cores.
		cloudLit *= mix( 1.0, 0.86, smoothstep( 0.35, 0.85, cumulus ) * ( 1.0 - 0.5 * max( cosSun, 0.0 ) ) );

		col = mix( col, cloudLit, cloudAlpha );
	}

	// PBR-51: analytical soft-edged HDR sun disc + limb glow + Mie corona.
	if ( sunRadius > 0.0 && cosSun > 0.0 ) {
		// Chord distance ~ angular separation with full float32 precision near cosSun = 1.
		float ang = length( dir - sunDir );
		float discT = smoothstep( sunRadius * 1.55, sunRadius * 0.35, ang );
		float disc = discT * discT;

		float coronaScale = max( u_global.skySunColor.w, 0.0 );
		float innerGlow = exp( -pow( ang / max( sunRadius * 2.4, 1e-4 ), 2.0 ) ) * 2.4 * coronaScale;
		float aureole = pow( max( cosSun, 0.0 ), 384.0 ) * 1.25 * coronaScale;
		float corona = pow( max( cosSun, 0.0 ), 36.0 ) * 0.16 * coronaScale;

		float horizonMask = smoothstep( -0.04, 0.06, dir.z );
		float cloudTrans = 1.0 - 0.78 * cloudAlpha;

		// HDR radiance (> 1.0) feeds CoD:AW bloom (FX-08) for natural solar glare.
		vec3 sunHdr = sunTint * ( disc * 10.0 + innerGlow + aureole + corona ) * horizonMask * cloudTrans;
		col += sunHdr;
	}

	out_color = vec4( col, 1.0 );
}
