#version 450

// FX-08: Call of Duty: Advanced Warfare 13-tap bilinear downsample (Jimenez 2014)
// with optional Karis-weighted average on mip 0 -> 1 to suppress subpixel HDR fireflies.
// Exact 5-box weights: center 0.50 + four corners 4 * 0.125 = 1.00.

layout(set = 0, binding = 0) uniform sampler2D texture0;

layout(push_constant) uniform Push {
	vec2  invSrcSize;
	float useKaris;
	float pad;
};

layout(location = 0) in vec2 tex_coord0;
layout(location = 0) out vec4 out_color;

float Luma( vec3 c )
{
	return dot( c, vec3( 0.2126, 0.7152, 0.0722 ) );
}

void main()
{
	vec2 dx = vec2( invSrcSize.x, 0.0 );
	vec2 dy = vec2( 0.0, invSrcSize.y );

	vec3 a = max( texture( texture0, tex_coord0 - 2.0 * dx + 2.0 * dy ).rgb, vec3( 0.0 ) );
	vec3 b = max( texture( texture0, tex_coord0            + 2.0 * dy ).rgb, vec3( 0.0 ) );
	vec3 c = max( texture( texture0, tex_coord0 + 2.0 * dx + 2.0 * dy ).rgb, vec3( 0.0 ) );

	vec3 d = max( texture( texture0, tex_coord0 -       dx +       dy ).rgb, vec3( 0.0 ) );
	vec3 e = max( texture( texture0, tex_coord0 +       dx +       dy ).rgb, vec3( 0.0 ) );

	vec3 f = max( texture( texture0, tex_coord0 - 2.0 * dx            ).rgb, vec3( 0.0 ) );
	vec3 g = max( texture( texture0, tex_coord0                       ).rgb, vec3( 0.0 ) );
	vec3 h = max( texture( texture0, tex_coord0 + 2.0 * dx            ).rgb, vec3( 0.0 ) );

	vec3 i = max( texture( texture0, tex_coord0 -       dx -       dy ).rgb, vec3( 0.0 ) );
	vec3 j = max( texture( texture0, tex_coord0 +       dx -       dy ).rgb, vec3( 0.0 ) );

	vec3 k = max( texture( texture0, tex_coord0 - 2.0 * dx - 2.0 * dy ).rgb, vec3( 0.0 ) );
	vec3 l = max( texture( texture0, tex_coord0            - 2.0 * dy ).rgb, vec3( 0.0 ) );
	vec3 m = max( texture( texture0, tex_coord0 + 2.0 * dx - 2.0 * dy ).rgb, vec3( 0.0 ) );

	vec3 g0 = ( d + e + i + j ) * 0.25;
	vec3 g1 = ( a + b + f + g ) * 0.25;
	vec3 g2 = ( b + c + g + h ) * 0.25;
	vec3 g3 = ( f + g + k + l ) * 0.25;
	vec3 g4 = ( g + h + l + m ) * 0.25;

	vec3 res;
	if ( useKaris > 0.5 ) {
		float w0 = 0.500 / ( 1.0 + Luma( g0 ) );
		float w1 = 0.125 / ( 1.0 + Luma( g1 ) );
		float w2 = 0.125 / ( 1.0 + Luma( g2 ) );
		float w3 = 0.125 / ( 1.0 + Luma( g3 ) );
		float w4 = 0.125 / ( 1.0 + Luma( g4 ) );
		res = ( g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3 + g4 * w4 ) / max( w0 + w1 + w2 + w3 + w4, 1e-5 );
	} else {
		res = g0 * 0.500 + ( g1 + g2 + g3 + g4 ) * 0.125;
	}

	out_color = vec4( res, 1.0 );
}
