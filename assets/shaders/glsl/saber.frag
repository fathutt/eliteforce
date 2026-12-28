#version 450
#extension GL_GOOGLE_include_directive : enable

#define IS_SKY_GLSL
#include "global.h"

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_GLOBAL_BINDING) uniform Global {
	vkUniformGlobal_t u_global;
};
layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_SCENE_DEPTH_BINDING) uniform sampler2D scene_depth_texture;

// MIG-19 + ENG-31 + ENG-56 + ENG-58 + ENG-59:
// Monolithic 3D volumetric plasma & cone fragment shader:
//   Layer 0 (saber_core_pipeline, opaque): solid white-hot 3D lightsaber core
//   Layer 1 (saber_pipeline, additive):    saturated inner lightsaber sheath
//   Layer 2 (saber_pipeline, additive):    soft outer lightsaber HDR halo
//   Layer 3 (saber_pipeline, additive):    ion thruster inner plume + Mach shock diamonds (ENG-58)
//   Layer 4 (saber_pipeline, additive):    ion thruster soft outer HDR bloom plume (ENG-58)
//   Layer 5 (saber_pipeline, additive):    volumetric lamp/projector light cone + dust (ENG-59)
layout(location = 0) in vec4 frag_color;
layout(location = 1) in vec2 frag_uv;
layout(location = 2) in vec4 frag_normal;
layout(location = 3) in vec3 frag_view_dir;

layout(location = 0) out vec4 out_color;

float saberHash( vec2 p ) {
	p = fract( p * vec2( 127.1, 311.7 ) );
	p += dot( p, p + 34.53 );
	return fract( p.x * p.y );
}

float volumetricSoftDepth( float softDist ) {
	if ( softDist <= 0.001 || u_global.viewDepth.z < 0.5 || u_global.viewDepth.y <= 0.001 ) {
		return 1.0;
	}
	float fragZ = u_global.viewDepth.y / max( gl_FragCoord.z + u_global.viewDepth.x, 1e-6 );
	float sceneD = texelFetch( scene_depth_texture, ivec2( gl_FragCoord.xy ), 0 ).r;
	float sceneZ = u_global.viewDepth.y / max( sceneD + u_global.viewDepth.x, 1e-6 );
	return clamp( ( sceneZ - fragZ ) / softDist, 0.0, 1.0 );
}
void main() {
	vec3  N          = normalize( frag_normal.xyz );
	vec3  V          = normalize( frag_view_dir );
	float flicker    = max( frag_normal.w, 0.05 );
	float axialT     = clamp( frag_uv.x, 0.0, 1.0 );
	float shellLayer = frag_uv.y;

	// ENG-58 (Variant 1): Monolithic volumetric ion exhaust plume (Layer 3 = continuous
	// hot plasma stream with longitudinal flow streaks, Layer 4 = soft outer bloom halo).
	if ( shellLayer > 2.5 && shellLayer < 4.5 ) {
		float nv = dot( N, V );
		if ( nv <= 0.0 ) {
			discard;
		}
		int retroTier = int( floor( clamp( frag_color.a, 0.0, 1.0 ) * 3.0 + 0.5 ) );
		float tFlow = u_global.deform.time;

		// ENG-58 / ENG-64: Soft, feathery ion exhaust plume (wide airy
		// outer bloom halo + smooth Gaussian-tapered plasma throat, zero sharp rim).
		float s1 = sin( dot( N, vec3( 4.8, 3.3, 3.9 ) ) + axialT * 5.8 - tFlow * 15.0 );
		float s2 = cos( dot( N, vec3( -3.9, 5.4, 2.7 ) ) + axialT * 9.2 - tFlow * 21.0 );
		float wisp = 0.6 * s1 + 0.4 * s2;
		float flowStreak = 1.0 + 0.14 * wisp * smoothstep( 0.06, 0.42, axialT );

		// Subtle retro shimmer only (never quantize nv or chop axial bands).
		float texelGrain = 1.0;
		if ( retroTier > 0 && shellLayer < 3.5 ) {
			float cells = ( retroTier >= 3 ) ? 24.0 : ( ( retroTier == 2 ) ? 36.0 : 52.0 );
			float qa = floor( axialT * cells - tFlow * 16.0 );
			float qn = floor( ( N.x * 0.7 + N.y * 0.5 + N.z * 0.5 ) * 6.0 );
			float n = saberHash( vec2( qa, qn ) );
			float amp = ( retroTier >= 3 ) ? 0.09 : ( ( retroTier == 2 ) ? 0.06 : 0.035 );
			texelGrain = 1.0 + ( n - 0.5 ) * 2.0 * amp;
		}

		float nozzleRamp = smoothstep( 0.0, 0.18, axialT );
		float soft = volumetricSoftDepth( 28.0 );
		vec3 baseRgb = frag_color.rgb;
		vec3 coreWhite = mix( baseRgb, vec3( 1.0 ), 0.84 );

		if ( shellLayer < 3.5 ) {
			// Feathery hot throat melting smoothly into saturated ion plasma stream.
			float radialCore = pow( smoothstep( 0.16, 0.99, nv ), 2.75 );
			float tailFade = pow( max( 1.0 - axialT, 0.0 ), 2.25 );
			float nozzleHot = exp( -axialT * 4.6 );
			float throatGlow = 0.10 * exp( -pow( ( axialT - 0.20 ) * 5.2, 2.0 ) );
			float energy = radialCore * nozzleRamp * tailFade * soft * flicker * flowStreak * texelGrain;
			float hotMix = clamp( nozzleHot * 0.72 + radialCore * 0.22 * ( 1.0 - axialT * 0.75 ) + throatGlow, 0.0, 1.0 );
			vec3 plasma = mix( baseRgb * 1.18, coreWhite * 1.90, hotMix );
			out_color = vec4( plasma * ( energy * ( 0.78 + nozzleHot * 0.48 ) ), 1.0 );
		} else {
			// Wide, fluffy HDR outer bloom plume enveloping the nozzle and tail softly.
			float outerEdge = pow( smoothstep( 0.06, 0.98, nv ), 3.25 );
			float haloRamp = smoothstep( 0.0, 0.22, axialT );
			float tailFade = pow( max( 1.0 - axialT, 0.0 ), 2.15 );
			float profile = outerEdge * haloRamp * tailFade * soft * flicker * ( 0.88 + 0.12 * wisp );
			out_color = vec4( baseRgb * ( profile * 0.56 ), 1.0 );
		}
		return;
	}

	// ENG-59: Cheap volumetric 3D lamp / projector light cone (Layer 5).
	if ( shellLayer >= 4.5 ) {
		float nv = abs( dot( N, V ) );
		float edgeFade = pow( smoothstep( 0.08, 0.92, nv ), 1.75 );
		float topFade = smoothstep( 0.0, 0.10, axialT );
		float bottomFade = pow( max( 1.0 - axialT, 0.0 ), 1.45 );
		float soft = volumetricSoftDepth( 32.0 );
		// Subtle drifting dust motes inside the light shaft.
		float dustAmt = clamp( frag_color.a, 0.0, 1.0 );
		float dust = 1.0;
		if ( dustAmt > 0.01 ) {
			float az = atan( N.y, N.x ) * 2.5;
			float m1 = sin( axialT * 26.0 - u_global.deform.time * 0.65 + az * 1.7 );
			float m2 = cos( axialT * 41.0 + u_global.deform.time * 0.42 - az * 2.3 );
			dust = 1.0 + dustAmt * 0.28 * ( m1 * m2 );
		}
		float alpha = edgeFade * topFade * bottomFade * soft * flicker * dust;
		out_color = vec4( frag_color.rgb * alpha, 1.0 );
		return;
	}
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
