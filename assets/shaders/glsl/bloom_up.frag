#version 450

// FX-08: 3x3 tent filter upsample (Jimenez 2014 CoD:AW bloom), accumulated
// additively (ONE + ONE) onto the next finer bloom mip.

layout(set = 0, binding = 0) uniform sampler2D texture0;

layout(push_constant) uniform Push {
	vec2  invSrcSize;
	float filterRadius;
	float pad;
};

layout(location = 0) in vec2 tex_coord0;
layout(location = 0) out vec4 out_color;

void main()
{
	vec2 r = invSrcSize * max( filterRadius, 0.5 );

	vec3 s = vec3( 0.0 );
	s += texture( texture0, tex_coord0 + vec2( -r.x,  r.y ) ).rgb * 1.0;
	s += texture( texture0, tex_coord0 + vec2(  0.0,  r.y ) ).rgb * 2.0;
	s += texture( texture0, tex_coord0 + vec2(  r.x,  r.y ) ).rgb * 1.0;

	s += texture( texture0, tex_coord0 + vec2( -r.x,  0.0 ) ).rgb * 2.0;
	s += texture( texture0, tex_coord0                      ).rgb * 4.0;
	s += texture( texture0, tex_coord0 + vec2(  r.x,  0.0 ) ).rgb * 2.0;

	s += texture( texture0, tex_coord0 + vec2( -r.x, -r.y ) ).rgb * 1.0;
	s += texture( texture0, tex_coord0 + vec2(  0.0, -r.y ) ).rgb * 2.0;
	s += texture( texture0, tex_coord0 + vec2(  r.x, -r.y ) ).rgb * 1.0;

	out_color = vec4( s * ( 1.0 / 16.0 ), 1.0 );
}
