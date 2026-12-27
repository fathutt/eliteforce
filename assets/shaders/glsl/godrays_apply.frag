#version 450

// VOL-27 / P4-3 (ENG-36): Full-res HDR volumetric atmosphere composite onto
// sceneColor (runs before Bloom and Tonemap with premultiplied-alpha blending:
// src = ONE, dst = SRC_ALPHA -> scene * transmittance + inScatter).

layout(set = 0, binding = 0) uniform sampler2D godrays_blur;

layout(location = 0) in vec2 frag_tex_coord;
layout(location = 0) out vec4 out_color;

void main() {
	vec4 vol = texture( godrays_blur, frag_tex_coord );
	vec3 scatter = max( vol.rgb, vec3( 0.0 ) );
	float transmittance = clamp( vol.a, 0.0, 1.0 );
	out_color = vec4( scatter, transmittance );
}
