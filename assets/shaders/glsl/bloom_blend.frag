#version 450

// FX-08 / PBR-51: Composite of the 5-octave CoD:AW bloom pyramid
// (bloom_image[0], half-res) onto the HDR scene colour buffer, with a subtle
// wide veiling-glare tap so bright HDR sources (sun disc, sabers) gently veil
// adjacent darks.

layout(set = 0, binding = 0) uniform sampler2D texture0;

layout(location = 0) in vec2 tex_coord;
layout(location = 0) out vec4 out_color;

layout(constant_id = 4) const float factor = 0.5;

layout(push_constant) uniform Push {
	vec4 bloomScale; // x = zonal post_process_volume bloom scale (1.0 default)
} push;

void main()
{
	vec2 texel = 1.0 / max( vec2( textureSize( texture0, 0 ) ), vec2( 1.0 ) );
	vec3 core = max( texture( texture0, tex_coord ).rgb, vec3( 0.0 ) );
	vec3 veil = 0.25 * (
		max( texture( texture0, tex_coord + vec2( -3.0, -3.0 ) * texel ).rgb, vec3( 0.0 ) ) +
		max( texture( texture0, tex_coord + vec2(  3.0, -3.0 ) * texel ).rgb, vec3( 0.0 ) ) +
		max( texture( texture0, tex_coord + vec2( -3.0,  3.0 ) * texel ).rgb, vec3( 0.0 ) ) +
		max( texture( texture0, tex_coord + vec2(  3.0,  3.0 ) * texel ).rgb, vec3( 0.0 ) )
	);
	vec3 bloom = mix( core, veil, 0.14 );
	if ( dot( bloom, bloom ) == 0.0 ) {
		discard;
	}
	float scale = ( push.bloomScale.x > 0.001 ) ? push.bloomScale.x : 1.0;
	out_color = vec4( bloom * ( factor * scale ), 0.0 );
}
