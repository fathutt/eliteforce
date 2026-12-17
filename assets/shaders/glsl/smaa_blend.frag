#version 450

// FX-06: Spatial SMAA 1x Pass 3 - Neighborhood blending.
// Reads post-tonemap scene color (linear sampler) + weights texture and
// blends along the dominant edge axis directly into the scene color target.

layout(set = 0, binding = 0) uniform sampler2D color_tex;
layout(set = 1, binding = 0) uniform sampler2D weights_tex;

layout(location = 0) in vec2 frag_tex_coord;
layout(location = 0) out vec4 out_color;

layout(push_constant) uniform SmaaBlendPush {
	vec4 metrics; // x=invW, y=invH, z=0, w=0
} push;

void main() {
	vec2 uv = frag_tex_coord;
	vec2 px = push.metrics.xy;

	vec4 centerW = texture( weights_tex, uv );
	float rightW  = texture( weights_tex, uv + vec2( px.x, 0.0  ) ).a;
	float bottomW = texture( weights_tex, uv + vec2( 0.0,  px.y ) ).g;

	// a = (right, bottom, left, top)
	vec4 a = vec4( rightW, bottomW, centerW.b, centerW.r );

	if ( dot( a, vec4( 1.0 ) ) < 1e-5 ) {
		out_color = vec4( texture( color_tex, uv ).rgb, 1.0 );
		return;
	}

	bool horiz = max( a.x, a.z ) > max( a.y, a.w );
	vec2 blendingOffset;
	vec2 blendingWeight;

	if ( horiz ) {
		blendingOffset = vec2( a.x, -a.z );
		blendingWeight = vec2( a.x,  a.z );
	} else {
		blendingOffset = vec2( a.y, -a.w );
		blendingWeight = vec2( a.y,  a.w );
	}

	float wSum = blendingWeight.x + blendingWeight.y;
	blendingWeight /= max( wSum, 1e-5 );

	vec2 uv0 = uv + ( horiz ? vec2( blendingOffset.x * px.x, 0.0 ) : vec2( 0.0, blendingOffset.x * px.y ) );
	vec2 uv1 = uv + ( horiz ? vec2( blendingOffset.y * px.x, 0.0 ) : vec2( 0.0, blendingOffset.y * px.y ) );

	vec3 c0 = texture( color_tex, clamp( uv0, vec2( 0.0 ), vec2( 1.0 ) ) ).rgb;
	vec3 c1 = texture( color_tex, clamp( uv1, vec2( 0.0 ), vec2( 1.0 ) ) ).rgb;

	out_color = vec4( c0 * blendingWeight.x + c1 * blendingWeight.y, 1.0 );
}
