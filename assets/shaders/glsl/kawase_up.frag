#version 450

// UI-69: Dual Kawase 8-tap upsample (Marius Bjorge, SIGGRAPH 2015).
// Four axial taps (weight 1 each) + four diagonal taps (weight 2 each) / 12.

layout(set = 0, binding = 0) uniform sampler2D texture0;

layout(push_constant) uniform Push {
	vec2  invSrcSize;
	float offset;
	float pad;
};

layout(location = 0) in vec2 tex_coord0;
layout(location = 0) out vec4 out_color;

void main()
{
	vec2 hp = invSrcSize * ( 0.5 * offset );
	vec3 sum = vec3( 0.0 );
	sum += texture( texture0, tex_coord0 + vec2( -hp.x * 2.0, 0.0 ) ).rgb;
	sum += texture( texture0, tex_coord0 + vec2( -hp.x,  hp.y ) ).rgb * 2.0;
	sum += texture( texture0, tex_coord0 + vec2(  0.0,   hp.y * 2.0 ) ).rgb;
	sum += texture( texture0, tex_coord0 + vec2(  hp.x,  hp.y ) ).rgb * 2.0;
	sum += texture( texture0, tex_coord0 + vec2(  hp.x * 2.0, 0.0 ) ).rgb;
	sum += texture( texture0, tex_coord0 + vec2(  hp.x, -hp.y ) ).rgb * 2.0;
	sum += texture( texture0, tex_coord0 + vec2(  0.0,  -hp.y * 2.0 ) ).rgb;
	sum += texture( texture0, tex_coord0 + vec2( -hp.x, -hp.y ) ).rgb * 2.0;
	out_color = vec4( sum * ( 1.0 / 12.0 ), 1.0 );
}
