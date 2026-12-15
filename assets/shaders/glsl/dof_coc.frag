#version 450

// FX-03: Half-res Circle of Confusion + HDR scene colour downsample.
// Outputs RGB = HDR scene colour, A = signed CoC in [-1..+1] (<0 near, >0 far).

layout(set = 0, binding = 0) uniform sampler2D scene_color;
layout(set = 1, binding = 0) uniform sampler2D scene_depth;

layout(push_constant) uniform Push {
	float depthB;
	float depthC;
	float focusDist;
	float focusRange;
	float invAperture;
	float maxBlur;
	float invW;
	float invH;
	float pad;
};

layout(location = 0) in vec2 tex_coord;
layout(location = 0) out vec4 out_color;

float LinearDepth( float rawD )
{
	if ( rawD >= 0.99995 || depthC == 0.0 ) {
		return 100000.0;
	}
	return abs( depthC / max( abs( rawD + depthB ), 1e-6 ) );
}

void main()
{
	vec3 col = max( texture( scene_color, tex_coord ).rgb, vec3( 0.0 ) );

	// 4-tap depth sample at the half-res texel footprint; take the nearest depth
	// so foreground edges do not lose their near-field CoC silhouette.
	vec2 h = vec2( invW, invH ) * 0.5;
	float d0 = texture( scene_depth, tex_coord + vec2( -h.x, -h.y ) ).r;
	float d1 = texture( scene_depth, tex_coord + vec2(  h.x, -h.y ) ).r;
	float d2 = texture( scene_depth, tex_coord + vec2( -h.x,  h.y ) ).r;
	float d3 = texture( scene_depth, tex_coord + vec2(  h.x,  h.y ) ).r;
	float dMin = min( min( d0, d1 ), min( d2, d3 ) );

	float dist = LinearDepth( dMin );
	float coc = clamp( ( dist - focusDist ) / max( focusRange, 1.0 ) * invAperture, -1.0, 1.0 );

	out_color = vec4( col, coc );
}
