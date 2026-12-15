#version 450

// FX-08 / PBR-51: Single-tap composite of the 5-octave CoD:AW bloom pyramid
// (bloom_image[0], half-res) onto the HDR scene colour buffer.

layout(set = 0, binding = 0) uniform sampler2D texture0;

layout(location = 0) in vec2 tex_coord;
layout(location = 0) out vec4 out_color;

layout(constant_id = 4) const float factor = 0.5;

void main()
{
	vec3 bloom = max( texture( texture0, tex_coord ).rgb, vec3( 0.0 ) );
	if ( dot( bloom, bloom ) == 0.0 ) {
		discard;
	}
	out_color = vec4( bloom * factor, 0.0 );
}
