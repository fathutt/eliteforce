#version 450
#extension GL_GOOGLE_include_directive : enable

#include "global.h"

// VOL-32: GPU depth-sampled billboard flare vertex shader.
// Uses main vk.pipeline_layout (no separate storage pipeline layout, no CPU readback).
layout(push_constant) uniform Transform {
	mat4 mvp;
};

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec4 in_color;
layout(location = 2) in vec2 in_tex_coord0;
// Packed per-flare depth-probe parameters:
//   xy = flare center screen UV [0..1]
//    z = flare Reversed-Z clip depth (near=1, far=0)
//    w = UV probe radius (>0 enables 5-tap scene_depth_texture visibility test)
layout(location = 5) in vec4 in_flare_probe;

layout(location = 0) out vec4 frag_color;
layout(location = 1) out vec2 frag_uv;
layout(location = 2) out vec4 frag_probe;

out gl_PerVertex {
	vec4 gl_Position;
};

void main() {
	gl_Position = mvp * vec4( in_position, 1.0 );
	frag_color  = in_color;
	frag_uv     = in_tex_coord0;
	frag_probe  = in_flare_probe;
}
