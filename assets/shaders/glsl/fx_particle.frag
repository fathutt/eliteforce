#version 450
#extension GL_GOOGLE_include_directive : enable

#define IS_SKY_GLSL
#include "global.h"

// FX-17: Vulkan instanced billboard/ribbon particle fragment shader with soft
// particles (scene_depth_texture far/near fade for smoke, explosions, CIN-11).

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_GLOBAL_BINDING) uniform Global {
	vkUniformGlobal_t u_global;
};

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_SCENE_DEPTH_BINDING) uniform sampler2D scene_depth_texture;
layout(set = VK_DESC_TEXTURE0, binding = 0) uniform sampler2D texture0;

layout(location = 0) in vec2 frag_uv;
layout(location = 1) in vec4 frag_color;
layout(location = 2) in vec4 frag_fxParams;   // x=mode, y=softDist, z=isAdditive, w=seed
layout(location = 3) in vec4 frag_fireParams; // reserved for VOL-12 sprite HDR fire

layout(location = 0) out vec4 out_color;

void main() {
	vec4 tex = texture( texture0, frag_uv );
	vec4 col = tex * frag_color;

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
