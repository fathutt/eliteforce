#version 450
#extension GL_GOOGLE_include_directive : enable

#include "global.h"

// MIG-19 (+ FX-14): Procedural HDR lightsaber blade shader (white-hot core +
// saturated plasma sheath + soft HDR bloom halo + hilt ignition flare).
// Retail-free: requires zero blade/glow textures.
layout(location = 0) in vec4 frag_color;
layout(location = 1) in vec2 frag_uv;
layout(location = 2) in vec4 frag_params;

layout(location = 0) out vec4 out_color;

void main() {
	float coreR     = frag_params.x;
	float segLen    = frag_params.y;
	float flicker   = frag_params.z;
	float hiltFlare = frag_params.w;

	// Exact capsule SDF distance to the [0, segLen] blade axis.
	float clampedY = clamp( frag_uv.y, 0.0, segLen );
	float dist = length( vec2( frag_uv.x, frag_uv.y - clampedY ) );
	if ( dist >= 1.0 ) {
		discard;
	}

	// Smooth outer envelope reaches zero cleanly at quad boundary dist = 1.0.
	float edgeFade = smoothstep( 1.0, 0.25, dist );

	// Subtle axial taper at blade tip for a sharp rounded lightsaber point.
	float tipT = smoothstep( max( segLen - 0.8, 0.0 ), segLen + 0.15, frag_uv.y );
	float localCoreR = coreR * mix( 1.0, 0.62, tipT ) * flicker;

	// White-hot core + saturated inner plasma sheath + wide HDR outer halo.
	float core   = smoothstep( localCoreR * 1.55, localCoreR * 0.40, dist );
	float sheath = exp( -dist * 3.4 ) * 1.45 * edgeFade;
	float halo   = exp( -dist * 1.55 ) * 0.52 * edgeFade;

	// Concentrated energy flare where the beam exits the emitter hilt (uv = 0,0).
	float hiltDist = length( frag_uv );
	float flare = exp( -hiltDist * 2.5 ) * 0.65 * hiltFlare * smoothstep( 1.0, 0.2, hiltDist );

	vec3 auraRgb = frag_color.rgb;
	vec3 coreRgb = mix( auraRgb, vec3( 1.0 ), 0.90 );

	// HDR emissive energy (> 1.0) so CoD:AW 5-mip bloom catches the blade cleanly.
	vec3 hdr = auraRgb * ( sheath + halo + flare ) * ( 1.85 * flicker )
	         + coreRgb * core * ( 5.20 * flicker );

	out_color = vec4( hdr, 1.0 );
}
