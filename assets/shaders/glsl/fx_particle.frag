#version 450
#extension GL_GOOGLE_include_directive : enable

#define IS_SKY_GLSL
#include "global.h"

// FX-17 / VOL-12: Vulkan instanced billboard/ribbon particle fragment shader
// with soft particles (scene_depth_texture far/near fade) and sprite HDR fire
// (flipbook frame blending, procedural UV heat distortion, alpha erosion with
// HDR glowing ember rim feeding CoD:AW bloom).

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_GLOBAL_BINDING) uniform Global {
	vkUniformGlobal_t u_global;
};

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_SCENE_DEPTH_BINDING) uniform sampler2D scene_depth_texture;
layout(set = VK_DESC_TEXTURE0, binding = 0) uniform sampler2D texture0;

layout(location = 0) in vec2 frag_uv;
layout(location = 1) in vec4 frag_color;
layout(location = 2) in vec4 frag_fxParams;   // x=mode, y=softDist, z=stScale, w=time/seed
layout(location = 3) in vec4 frag_fireParams; // x=cols+rows*256, y=frame, z=erosion, w=uvDistortion

layout(location = 0) out vec4 out_color;

float fx_hash21( vec2 p ) {
	p = fract( p * vec2( 123.34, 456.21 ) );
	p += dot( p, p + 45.32 );
	return fract( p.x * p.y );
}

float fx_noise2( vec2 p ) {
	vec2 i = floor( p );
	vec2 f = fract( p );
	f = f * f * ( 3.0 - 2.0 * f );
	float a = fx_hash21( i );
	float b = fx_hash21( i + vec2( 1.0, 0.0 ) );
	float c = fx_hash21( i + vec2( 0.0, 1.0 ) );
	float d = fx_hash21( i + vec2( 1.0, 1.0 ) );
	return mix( mix( a, b, f.x ), mix( c, d, f.x ), f.y );
}

vec4 fx_sample_flipbook( vec2 uv, float packedGrid, float frameFloat ) {
	float cols = mod( floor( packedGrid + 0.5 ), 256.0 );
	float rows = floor( ( packedGrid + 0.5 ) / 256.0 );
	if ( cols <= 1.0 && rows <= 1.0 ) {
		return texture( texture0, uv );
	}
	cols = max( cols, 1.0 );
	rows = max( rows, 1.0 );
	float totalFrames = cols * rows;
	float f = max( frameFloat, 0.0 );
	float f0 = mod( floor( f ), totalFrames );
	float f1 = mod( f0 + 1.0, totalFrames );
	float blend = fract( f );

	vec2 clampedUv = clamp( uv, vec2( 0.002 ), vec2( 0.998 ) );
	vec2 invGrid = vec2( 1.0 / cols, 1.0 / rows );
	vec2 cell0 = vec2( mod( f0, cols ), floor( f0 / cols ) );
	vec2 cell1 = vec2( mod( f1, cols ), floor( f1 / cols ) );
	vec4 s0 = texture( texture0, ( cell0 + clampedUv ) * invGrid );
	vec4 s1 = texture( texture0, ( cell1 + clampedUv ) * invGrid );
	return mix( s0, s1, blend );
}

void main() {
	vec2 uv = frag_uv;

	// VOL-12: Procedural upward-scrolling heat/turbulence UV distortion (zero extra textures).
	float distort = frag_fireParams.w;
	if ( distort > 0.0001 ) {
		float t = frag_fxParams.w;
		vec2 nUv = uv * 4.0 + vec2( 0.0, t * 2.5 );
		float nx = fx_noise2( nUv ) - 0.5;
		float ny = fx_noise2( nUv + vec2( 17.3, 9.7 ) ) - 0.5;
		// Damp distortion near quad border so fire flames stay inside the sprite frame.
		vec2 edge = min( uv, 1.0 - uv );
		float edgeMask = smoothstep( 0.0, 0.2, min( edge.x, edge.y ) );
		uv += vec2( nx, ny ) * ( distort * edgeMask );
	}

	vec4 tex = fx_sample_flipbook( uv, frag_fireParams.x, frag_fireParams.y );
	vec4 col = tex * frag_color;

	// VOL-12: Alpha erosion with hot HDR glowing ember rim (>1.0 feeds CoD:AW bloom).
	float erosion = frag_fireParams.z;
	if ( erosion > 0.0001 ) {
		float luma = dot( tex.rgb, vec3( 0.299, 0.587, 0.114 ) );
		float mask = max( tex.a, luma );
		float softness = 0.14;
		float lo = clamp( erosion - softness, 0.0, 1.0 );
		float hi = clamp( erosion + softness, lo + 0.001, 1.0 );
		float eroded = smoothstep( lo, hi, mask );
		float rim = smoothstep( 0.0, 0.5, eroded ) * ( 1.0 - smoothstep( 0.5, 1.0, eroded ) );
		col.rgb += col.rgb * ( rim * 1.5 );
		if ( u_global.softParticle.w > 0.5 ) {
			col.rgb *= eroded;
		} else {
			col.a *= eroded;
		}
	}

	// Soft particles (FX-17 / CIN-11): fade smoothly near solid geometry and
	// the near camera plane using the resolved Reversed-Z scene_depth_texture.
	float softDist = ( frag_fxParams.y > 0.0 ) ? frag_fxParams.y : u_global.softParticle.x;
	if ( frag_fxParams.y >= 0.0 && ( softDist > 0.0 || u_global.softParticleNear.x > 0.0 ) ) {
		float fragZ = u_global.viewDepth.y / ( gl_FragCoord.z + u_global.viewDepth.x );
		float soft = 1.0;

		if ( softDist > 0.0 ) {
			float sceneD = texelFetch( scene_depth_texture, ivec2( gl_FragCoord.xy ), 0 ).r;
			float sceneZ = u_global.viewDepth.y / ( sceneD + u_global.viewDepth.x );
			soft = clamp( ( sceneZ - fragZ ) / softDist, 0.0, 1.0 );
		}
		if ( u_global.softParticleNear.x > 0.0 ) {
			soft *= clamp( fragZ / u_global.softParticleNear.x, 0.0, 1.0 );
		}

		if ( u_global.softParticle.w > 0.5 ) {
			col.rgb *= soft;
		} else {
			col.a *= soft;
		}
	}

	if ( col.a <= 0.001 && max( col.r, max( col.g, col.b ) ) <= 0.001 ) {
		discard;
	}

	out_color = col;
}
