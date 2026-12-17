#version 450

// FX-06: Spatial SMAA 1x Pass 1 - Luma edge detection with local contrast
// adaptation. Reads post-tonemap scene color and writes (edgeLeft, edgeTop)
// into R8G8_UNORM edges buffer.

layout(set = 0, binding = 0) uniform sampler2D color_tex;

layout(location = 0) in vec2 frag_tex_coord;
layout(location = 0) out vec4 out_edges;

layout(push_constant) uniform SmaaEdgePush {
	vec4 metrics; // x=invW, y=invH, z=threshold, w=unused
} push;

float lumaOf( vec3 c ) {
	return dot( c, vec3( 0.2126, 0.7152, 0.0722 ) );
}

void main() {
	vec2 uv = frag_tex_coord;
	vec2 px = push.metrics.xy;
	float thr = push.metrics.z;

	float L      = lumaOf( texture( color_tex, uv ).rgb );
	float Lleft  = lumaOf( texture( color_tex, uv + vec2( -px.x,  0.0  ) ).rgb );
	float Ltop   = lumaOf( texture( color_tex, uv + vec2(  0.0,  -px.y ) ).rgb );

	vec2 delta = abs( vec2( L - Lleft, L - Ltop ) );
	vec2 edges = step( vec2( thr ), delta );

	if ( dot( edges, vec2( 1.0 ) ) == 0.0 ) {
		out_edges = vec4( 0.0 );
		return;
	}

	float Lright  = lumaOf( texture( color_tex, uv + vec2(  px.x,  0.0  ) ).rgb );
	float Lbottom = lumaOf( texture( color_tex, uv + vec2(  0.0,   px.y ) ).rgb );
	float Lleft2  = lumaOf( texture( color_tex, uv + vec2( -2.0 * px.x,  0.0 ) ).rgb );
	float Ltop2   = lumaOf( texture( color_tex, uv + vec2(  0.0, -2.0 * px.y ) ).rgb );

	float maxD = max( max( delta.x, delta.y ), max( abs( L - Lright ), abs( L - Lbottom ) ) );
	maxD = max( maxD, max( abs( Lleft - Lleft2 ), abs( Ltop - Ltop2 ) ) );

	// Local contrast adaptation (factor 2.0) suppresses false edges on smooth gradients.
	edges *= step( vec2( maxD * 0.5 ), delta );

	out_edges = vec4( edges.x, edges.y, 0.0, 1.0 );
}
