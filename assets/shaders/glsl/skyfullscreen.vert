#version 450
#extension GL_GOOGLE_include_directive : enable

#include "global.h"

// 68 bytes. Matches pushConst in vk_local.h.
// For TYPE_SKY_FULLSCREEN, mvp stores the ray-basis columns built by
// SkyBuildFullscreenRayMatrix():
//   mvp[0].xyz = world-space ray at NDC (0, 0)
//   mvp[1].xyz = world-space dRay / d(ndc.x)
//   mvp[2].xyz = world-space dRay / d(ndc.y)
layout(push_constant) uniform Transform {
	mat4 mvp;
	float renderMode;
};

layout(location = 0) out vec3 frag_dir;

out gl_PerVertex {
	vec4 gl_Position;
};

void main() {
	vec2 ndc = vec2( float( ( gl_VertexIndex & 1 ) << 2 ) - 1.0,
	                 float( ( gl_VertexIndex & 2 ) << 1 ) - 1.0 );
	gl_Position = vec4( ndc, 0.0, 1.0 );
	frag_dir = mvp[0].xyz + ndc.x * mvp[1].xyz + ndc.y * mvp[2].xyz;
}
