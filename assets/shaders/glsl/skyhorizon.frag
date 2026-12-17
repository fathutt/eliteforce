#version 450
#extension GL_GOOGLE_include_directive : enable

#define IS_SKY_GLSL
#include "global.h"

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_GLOBAL_BINDING) uniform Global {
	vkUniformGlobal_t u_global;
};

layout(set = VK_DESC_TEXTURE0, binding = 0) uniform sampler2D horizonTex;
layout(set = VK_DESC_TEXTURE1, binding = 0) uniform sampler2D emissiveTex;

layout(location = 0) in vec3 frag_dir;

layout(location = 0) out vec4 out_color;

// SKY-10: Analytic 2.5D distant horizon cylinder with Scaled Parallax (zero zFar
// inflation), seam-free cylindrical mip derivatives, aerial perspective haze,
// Henyey-Greenstein Mie rim from the sun, ground-skirt fade, and HDR emissive.
void main() {
	float radius = u_global.skyHorizonOrigin.w;
	float bandHeight = u_global.skyHorizonParams.y;
	if ( radius <= 0.0 || bandHeight <= 1e-4 ) {
		discard;
	}

	vec3 dir = normalize( frag_dir );
	vec2 dxy = dir.xy;
	float a = dot( dxy, dxy );
	if ( a < 1e-6 ) {
		discard;
	}

	vec3 org = u_global.skyHorizonOrigin.xyz;
	float b = dot( org.xy, dxy );
	float c = dot( org.xy, org.xy ) - radius * radius;
	float disc = b * b - a * c;
	if ( disc <= 0.0 ) {
		discard;
	}

	float t = ( -b + sqrt( disc ) ) / a;
	if ( t <= 0.0 ) {
		discard;
	}

	vec3 hitP = org + t * dir;
	float heightOffset = u_global.skyHorizonParams.x;
	float v = 0.5 - ( hitP.z - heightOffset ) / bandHeight;
	if ( v < 0.0 || v > 1.0 ) {
		discard;
	}

	float u = fract( atan( hitP.y, hitP.x ) * ( 1.0 / ( 2.0 * M_PI ) ) + 0.5 );

	// Unwrap horizontal atan derivative across the u = 0 / 1 seam so hardware
	// mipmap selection never spikes to the coarsest mip along -X.
	vec2 du = vec2( dFdx( u ), dFdy( u ) );
	du -= round( du );
	vec2 dv = vec2( dFdx( v ), dFdy( v ) );
	vec2 gradX = vec2( du.x, dv.x );
	vec2 gradY = vec2( du.y, dv.y );

	vec2 uv = vec2( u, clamp( v, 0.0005, 0.9995 ) );
	vec4 tex = textureGrad( horizonTex, uv, gradX, gradY );

	// Ground skirt feathering near the lower rim so distant rings blend cleanly
	// into the terrain/ocean skirt without a sharp cut line.
	float skirtFade = smoothstep( 1.0, 0.88, v );
	float alpha = clamp( tex.a * skirtFade, 0.0, 1.0 );

	vec3 emissive = vec3( 0.0 );
	if ( u_global.skyHorizonParams.w > 0.5 ) {
		emissive = textureGrad( emissiveTex, uv, gradX, gradY ).rgb;
	}

	if ( alpha < 0.002 && max( emissive.r, max( emissive.g, emissive.b ) ) < 0.002 ) {
		discard;
	}

	// Aerial perspective toward the biome's horizon sky color.
	float fogScale = max( u_global.skyHorizonParams.z, 0.0 );
	float aerial = 1.0 - exp( -t * 0.00018 * fogScale );
	vec3 hazeColor = max( u_global.skyHorizonFog.rgb, vec3( 0.0 ) );

	// Henyey-Greenstein forward-scattering Mie rim illuminated by the map sun.
	vec3 sunDir = normalize( u_global.skySunDir.xyz + vec3( 0.0, 0.0, 1e-6 ) );
	vec3 sunTint = max( u_global.skySunColor.rgb, vec3( 0.0 ) );
	float cosSun = dot( dir, sunDir );
	const float g = 0.72;
	float g2 = g * g;
	float hg = ( 1.0 - g2 ) / pow( max( 1.0 + g2 - 2.0 * g * cosSun, 0.08 ), 1.5 );
	float mie = clamp( hg * 0.085 * max( u_global.skyHorizonFog.w, 0.0 ), 0.0, 1.8 );
	vec3 mieGlow = sunTint * ( mie * ( 0.35 + 0.65 * aerial ) * ( 1.0 - 0.5 * v ) );

	vec3 lit = mix( tex.rgb, hazeColor, clamp( aerial, 0.0, 0.92 ) ) + mieGlow;

	// City/base emissive lights attenuate only softly through atmospheric haze
	// and output HDR radiance (> 1.0) so CoD:AW bloom picks them up.
	vec3 emissiveOut = emissive * mix( 1.0, 0.35, clamp( aerial, 0.0, 1.0 ) ) * skirtFade;

	// Premultiplied-alpha output (pipeline uses ONE / ONE_MINUS_SRC_ALPHA) so
	// both opaque silhouettes and additive emissive highlights composite cleanly.
	out_color = vec4( lit * alpha + emissiveOut, alpha );
}
