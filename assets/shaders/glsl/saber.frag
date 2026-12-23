#version 450
#extension GL_GOOGLE_include_directive : enable

#include "global.h"

// MIG-19 + ENG-31: Monolithic 3D capsule lightsaber fragment shader.
// Layer 0 (saber_core_pipeline, opaque + depthWrite): solid white-hot 3D plasma
//   core with subtle saturated plasma rim -- never translucent and round end-on.
// Layer 1 (saber_pipeline, additive): tight saturated inner plasma sheath.
// Layer 2 (saber_pipeline, additive): slim soft outer HDR bloom halo.
layout(location = 0) in vec4 frag_color;
layout(location = 1) in vec2 frag_uv;
layout(location = 2) in vec4 frag_normal;
layout(location = 3) in vec3 frag_view_dir;

layout(location = 0) out vec4 out_color;

void main() {
	vec3  N          = normalize( frag_normal.xyz );
	vec3  V          = normalize( frag_view_dir );
	float flicker    = max( frag_normal.w, 0.5 );
	float axialT     = clamp( frag_uv.x, 0.0, 1.0 );
	float shellLayer = frag_uv.y;

	vec3 auraRgb = frag_color.rgb;
	vec3 coreRgb = mix( auraRgb, vec3( 1.0 ), 0.94 );

	// Subtle emitter ignition concentration near the hilt (axialT == 0).
	float hiltBoost = exp( -axialT * 11.0 );

	if ( shellLayer < 0.5 ) {
		// Layer 0: Opaque 3D core (depthTest ON, depthWrite ON).
		float nv = clamp( abs( dot( N, V ) ), 0.0, 1.0 );
		float hotCore = smoothstep( 0.12, 0.55, nv );
		vec3 rimCol  = auraRgb * 2.10;
		vec3 ctrCol  = coreRgb * ( 3.70 + 0.50 * hiltBoost );
		vec3 hdr     = mix( rimCol, ctrCol, hotCore ) * flicker;
		out_color    = vec4( hdr, 1.0 );
		return;
	}

	// Layers 1 & 2: Additive 3D plasma shells -- front-facing hemisphere only so
	// backface never doubles energy and silhouette fades cleanly to zero.
	float nv = dot( N, V );
	if ( nv <= 0.0 ) {
		discard;
	}

	if ( shellLayer < 1.5 ) {
		// Layer 1: Tight saturated inner plasma sheath.
		float profile = pow( nv, 2.25 ) * ( 1.08 + 0.32 * hiltBoost );
		vec3 hdr = auraRgb * profile * flicker;
		out_color = vec4( hdr, 1.0 );
	} else {
		// Layer 2: Slim soft outer HDR halo (feeds CoD:AW bloom cleanly).
		float profile = pow( nv, 3.40 ) * ( 0.40 + 0.16 * hiltBoost );
		vec3 hdr = auraRgb * profile * flicker;
		out_color = vec4( hdr, 1.0 );
	}
}
