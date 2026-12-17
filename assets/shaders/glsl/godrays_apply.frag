#version 450

// VOL-27: Full-res additive HDR composite of blurred half-res sun godrays onto
// sceneColor (runs before Bloom and Tonemap with ONE + ONE additive blending).

layout(set = 0, binding = 0) uniform sampler2D godrays_blur;

layout(location = 0) in vec2 frag_tex_coord;
layout(location = 0) out vec4 out_color;

void main() {
	vec3 rays = max( texture( godrays_blur, frag_tex_coord ).rgb, vec3( 0.0 ) );
	out_color = vec4( rays, 1.0 );
}
