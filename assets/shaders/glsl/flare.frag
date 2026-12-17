#version 450
#extension GL_GOOGLE_include_directive : enable

#include "global.h"

// VOL-32: GPU depth-sampled billboard flare fragment shader.
// Samples resolved Reversed-Z scene_depth_texture with a 5-tap cross centered on
// the flare origin for smooth partial occlusion behind pillars/corners (zero CPU readback).
layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_SCENE_DEPTH_BINDING) uniform sampler2D scene_depth_texture;
layout(set = VK_DESC_TEXTURE0, binding = 0) uniform sampler2D texture0;

layout(location = 0) in vec4 frag_color;
layout(location = 1) in vec2 frag_uv;
layout(location = 2) in vec4 frag_probe;

layout(location = 0) out vec4 out_color;

void main() {
	float vis = 1.0;

	if ( frag_probe.w > 0.0 ) {
		vec2 centerUV = frag_probe.xy;
		float flareDepth = frag_probe.z;
		float r = frag_probe.w;

		const vec2 offsets[5] = vec2[5](
			vec2(  0.0,  0.0 ),
			vec2(  1.0,  0.0 ),
			vec2( -1.0,  0.0 ),
			vec2(  0.0,  1.0 ),
			vec2(  0.0, -1.0 )
		);

		float visibleTaps = 0.0;
		for ( int i = 0; i < 5; ++i ) {
			vec2 uv = clamp( centerUV + offsets[i] * r, vec2( 0.001 ), vec2( 0.999 ) );
			float sceneD = texture( scene_depth_texture, uv ).r;
			// Reversed-Z: larger depth is closer to camera (near=1, far=0).
			if ( flareDepth >= sceneD - 0.00005 ) {
				visibleTaps += 1.0;
			}
		}

		vis = visibleTaps * 0.2;
		if ( vis <= 0.0 ) {
			discard;
		}
	}

	vec4 tex = texture( texture0, frag_uv );
	out_color = tex * frag_color * vis;
}
