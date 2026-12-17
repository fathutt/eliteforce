#version 450

// UI-69: Dual Kawase 5-tap downsample (Marius Bjorge, SIGGRAPH 2015).
// Samples center (weight 4) plus four half-pixel diagonals (weight 1 each).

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
	vec2 halfpixel = invSrcSize * ( 0.5 * offset );
	vec3 sum = texture( texture0, tex_coord0 ).rgb * 4.0;
	sum += texture( texture0, tex_coord0 - halfpixel ).rgb;
	sum += texture( texture0, tex_coord0 + halfpixel ).rgb;
	sum += texture( texture0, tex_coord0 + vec2( halfpixel.x, -halfpixel.y ) ).rgb;
	sum += texture( texture0, tex_coord0 - vec2( halfpixel.x, -halfpixel.y ) ).rgb;
	out_color = vec4( sum * ( 1.0 / 8.0 ), 1.0 );
}
