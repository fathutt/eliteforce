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

	// ENG-58: Volumetric 3D ion thruster plume (Layer 3 = Mach core, Layer 4 = outer bloom halo).
	if ( shellLayer > 2.5 && shellLayer < 4.5 ) {
		float nv = dot( N, V );
		if ( nv <= 0.0 ) {
			discard;
		}
		int retroTier = int( floor( clamp( frag_color.a, 0.0, 1.0 ) * 3.0 + 0.5 ) );
		float qAxial = axialT;
		float qNv = nv;
		float texelGrain = 1.0;
		if ( retroTier > 0 && shellLayer < 3.5 ) {
			float axialCells = ( retroTier >= 3 ) ? 18.0 : ( ( retroTier == 2 ) ? 28.0 : 44.0 );
			float ringCells  = ( retroTier >= 3 ) ? 6.0  : ( ( retroTier == 2 ) ? 8.0  : 12.0 );
			float radSteps   = ( retroTier >= 3 ) ? 3.0  : ( ( retroTier == 2 ) ? 4.0  : 6.0 );
			float qa = floor( axialT * axialCells );
			qAxial = ( qa + 0.5 ) / axialCells;
			qNv = floor( nv * radSteps + 0.5 ) / radSteps;
			float az = atan( N.y, N.x ) * 0.15915494 + 0.5;
			float qAz = floor( az * ringCells );
			float n = saberHash( vec2( qa, qAz + floor( u_global.deform.time * 24.0 ) ) );
			float amp = ( retroTier >= 3 ) ? 0.16 : ( ( retroTier == 2 ) ? 0.11 : 0.07 );
			texelGrain = 1.0 + ( n - 0.5 ) * 2.0 * amp;
		}

		float edgeFade = pow( smoothstep( 0.08, 0.86, nv ), 1.45 );
		// Keep nozzle exit ramp smooth in unquantized axialT so the plume never shows a sharp vertical chop.
		float nozzleRamp = smoothstep( 0.0, 0.14, axialT );
		float tailFade = pow( max( 1.0 - axialT, 0.0 ), ( shellLayer < 3.5 ) ? 1.65 : 2.10 );
		float soft = volumetricSoftDepth( 24.0 );
		vec3 baseRgb = frag_color.rgb;
		vec3 coreWhite = mix( baseRgb, vec3( 1.0 ), 0.85 );

		if ( shellLayer < 3.5 ) {
			// Standing Mach / Shock Diamonds pulsing cleanly down the exhaust axis.
			float wave = 0.5 + 0.5 * cos( qAxial * 26.0 - u_global.deform.time * 32.0 );
			float diamonds = pow( wave, 3.6 ) * exp( -qAxial * 1.65 );
			float nozzleHot = exp( -qAxial * 6.5 );
			float radialCore = pow( max( qNv, 0.0 ), 2.15 );
			float energy = edgeFade * radialCore * nozzleRamp * tailFade * soft * flicker * texelGrain;
			vec3 plasma = mix( baseRgb * 1.15, coreWhite * 2.25, clamp( nozzleHot * 0.65 + diamonds * 0.85, 0.0, 1.0 ) );
			out_color = vec4( plasma * energy * ( 0.48 + diamonds * 1.35 ), 1.0 );
		} else {
			// Soft wide HDR outer exhaust halo feeding CoD:AW bloom cleanly without washing out the core.
			float profile = edgeFade * pow( nv, 2.6 ) * nozzleRamp * tailFade * soft * flicker;
			out_color = vec4( baseRgb * ( profile * 0.34 ), 1.0 );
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
