#version 450
#extension GL_GOOGLE_include_directive : enable

#include "global.h"

// MIG-19: Procedural HDR lightsaber capsule billboard vertex shader.
layout(push_constant) uniform Transform {
	mat4 mvp;
};

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec4 in_color;
layout(location = 2) in vec2 in_tex_coord0;
// x = coreRatio, y = segLenNorm, z = flicker, w = hiltFlare
layout(location = 5) in vec4 in_saber_params;

layout(location = 0) out vec4 frag_color;
layout(location = 1) out vec2 frag_uv;
layout(location = 2) out vec4 frag_params;

out gl_PerVertex {
	vec4 gl_Position;
};

void main() {
	gl_Position = mvp * vec4( in_position, 1.0 );
	frag_color  = in_color;
	frag_uv     = in_tex_coord0;
	frag_params = in_saber_params;
}
