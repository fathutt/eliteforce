#version 450
#extension GL_GOOGLE_include_directive : enable

#include "global.h"

// MIG-19 + ENG-31: Monolithic 3D capsule lightsaber vertex shader.
// Renders opaque white-hot 3D core + concentric 3D plasma sheath/halo shells
// in world space with smooth analytical surface normals for view-angle shading.
layout(push_constant) uniform Transform {
	mat4 mvp;
};

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_CAMERA_BINDING) uniform Camera {
	vkUniformCamera_t u_camera;
};

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec4 in_color;
// x = axialT (0 at emitter .. 1 at tip), y = shellLayer (0=core, 1=sheath, 2=halo)
layout(location = 2) in vec2 in_tex_coord0;
// xyz = outward unit 3D surface normal, w = flicker scalar
layout(location = 5) in vec4 in_saber_normal;

layout(location = 0) out vec4 frag_color;
layout(location = 1) out vec2 frag_uv;
layout(location = 2) out vec4 frag_normal;
layout(location = 3) out vec3 frag_view_dir;

out gl_PerVertex {
	vec4 gl_Position;
};

void main() {
	gl_Position   = mvp * vec4( in_position, 1.0 );
	frag_color    = in_color;
	frag_uv       = in_tex_coord0;
	frag_normal   = in_saber_normal;
	frag_view_dir = u_camera.viewOrigin.xyz - in_position;
}
