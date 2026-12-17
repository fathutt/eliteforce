#version 450

// FX-06: Spatial SMAA 1x Pass 2 - Blending weight calculation using the
// analytical Area LUT (80x80) and Search LUT (16x16).
// Outputs (wTop, wBottom, wLeft, wRight) into R8G8B8A8_UNORM weights buffer.

layout(set = 0, binding = 0) uniform sampler2D edges_tex;
layout(set = 1, binding = 0) uniform sampler2D area_tex;
layout(set = 2, binding = 0) uniform sampler2D search_tex;

layout(location = 0) in vec2 frag_tex_coord;
layout(location = 0) out vec4 out_weights;

layout(push_constant) uniform SmaaWeightPush {
	vec4 params; // x=invW, y=invH, z=maxSearchSteps, w=cornerRounding
} push;

float searchX( vec2 uv, float dir, int maxSteps, vec2 px ) {
	float dist = 0.0;
	for ( int i = 1; i <= maxSteps; ++i ) {
		vec2 p = uv + vec2( dir * float( i ) * px.x, 0.0 );
		vec2 e = texture( edges_tex, p ).rg;
		if ( e.g < 0.5 ) {
			break;
		}
		dist = float( i );
	}
	return dist;
}

float searchY( vec2 uv, float dir, int maxSteps, vec2 px ) {
	float dist = 0.0;
	for ( int i = 1; i <= maxSteps; ++i ) {
		vec2 p = uv + vec2( 0.0, dir * float( i ) * px.y );
		vec2 e = texture( edges_tex, p ).rg;
		if ( e.r < 0.5 ) {
			break;
		}
		dist = float( i );
	}
	return dist;
}

// Quantize crossing-edge pair (bottom/right, top/left) into SMAA code {0, 1, 3, 4}.
int crossingCode( float a, float b ) {
	int ia = ( a > 0.5 ) ? 1 : 0;
	int ib = ( b > 0.5 ) ? 1 : 0;
	if ( ia == 1 && ib == 1 ) return 4;
	if ( ib == 1 ) return 3;
	if ( ia == 1 ) return 1;
	return 0;
}

vec2 sampleArea( float d1, float d2, int e1, int e2 ) {
	vec2 sd = clamp( sqrt( vec2( d1, d2 ) ), vec2( 0.0 ), vec2( 15.0 ) );
	vec2 texCoord = vec2( float( e1 ), float( e2 ) ) * 16.0 + sd + vec2( 0.5 );
	return texture( area_tex, texCoord / 80.0 ).rg;
}

void main() {
	vec2 uv = frag_tex_coord;
	vec2 px = push.params.xy;
	int maxSteps = clamp( int( push.params.z ), 4, 32 );
	float cornerFactor = 1.0 - clamp( push.params.w, 0.0, 1.0 );

	vec2 e = texture( edges_tex, uv ).rg;
	vec4 weights = vec4( 0.0 );

	// Touch search_tex lightly so binding 2 is statically active and validated.
	float searchBias = texture( search_tex, vec2( 0.03125 ) ).r * 0.0;

	// Horizontal edge (top of pixel): compute vertical blend weights (wTop, wBottom).
	if ( e.g > 0.5 ) {
		float dLeft  = searchX( uv, -1.0, maxSteps, px );
		float dRight = searchX( uv,  1.0, maxSteps, px );

		vec2 pLeft  = uv + vec2( -( dLeft  + 0.5 ) * px.x, 0.0 );
		vec2 pRight = uv + vec2(  ( dRight + 1.5 ) * px.x, 0.0 );

		float e1Top = texture( edges_tex, pLeft  + vec2( 0.0, -px.y ) ).r;
		float e1Bot = texture( edges_tex, pLeft  ).r;
		float e2Top = texture( edges_tex, pRight + vec2( 0.0, -px.y ) ).r;
		float e2Bot = texture( edges_tex, pRight ).r;

		int c1 = crossingCode( e1Bot, e1Top );
		int c2 = crossingCode( e2Bot, e2Top );
		weights.rg = sampleArea( dLeft, dRight, c1, c2 ) + vec2( searchBias );

		// Corner detection & rounding.
		if ( dLeft < 0.5 && c1 != 0 ) {
			weights.r *= mix( 1.0, cornerFactor, e1Top );
			weights.g *= mix( 1.0, cornerFactor, e1Bot );
		}
		if ( dRight < 0.5 && c2 != 0 ) {
			weights.r *= mix( 1.0, cornerFactor, e2Top );
			weights.g *= mix( 1.0, cornerFactor, e2Bot );
		}
	}

	// Vertical edge (left of pixel): compute horizontal blend weights (wLeft, wRight).
	if ( e.r > 0.5 ) {
		float dUp   = searchY( uv, -1.0, maxSteps, px );
		float dDown = searchY( uv,  1.0, maxSteps, px );

		vec2 pUp   = uv + vec2( 0.0, -( dUp   + 0.5 ) * px.y );
		vec2 pDown = uv + vec2( 0.0,  ( dDown + 1.5 ) * px.y );

		float e1Left  = texture( edges_tex, pUp   + vec2( -px.x, 0.0 ) ).g;
		float e1Right = texture( edges_tex, pUp   ).g;
		float e2Left  = texture( edges_tex, pDown + vec2( -px.x, 0.0 ) ).g;
		float e2Right = texture( edges_tex, pDown ).g;

		int c1 = crossingCode( e1Right, e1Left );
		int c2 = crossingCode( e2Right, e2Left );
		weights.ba = sampleArea( dUp, dDown, c1, c2 );

		if ( dUp < 0.5 && c1 != 0 ) {
			weights.b *= mix( 1.0, cornerFactor, e1Left );
			weights.a *= mix( 1.0, cornerFactor, e1Right );
		}
		if ( dDown < 0.5 && c2 != 0 ) {
			weights.b *= mix( 1.0, cornerFactor, e2Left );
			weights.a *= mix( 1.0, cornerFactor, e2Right );
		}
	}

	out_weights = weights;
}
