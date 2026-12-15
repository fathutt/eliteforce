#version 450

// FX-03: 24-tap Vogel-spiral half-res disc bokeh gather with depth-aware
// foreground/background bleed rejection.

layout(set = 0, binding = 0) uniform sampler2D coc_color;

layout(push_constant) uniform Push {
	vec2  invHalfSize;
	float maxBlur;
	float pad;
};

layout(location = 0) in vec2 tex_coord;
layout(location = 0) out vec4 out_color;

const float GOLDEN_ANGLE = 2.39996323;
const int NUM_TAPS = 24;

void main()
{
	vec4 center = texture( coc_color, tex_coord );
	float centerCoc = center.a;
	float centerAbs = abs( centerCoc );

	// Keep search radius large enough for nearby defocused foreground to bleed
	// softly over an in-focus background, while skipping work when sharp.
	float gatherRadius = maxBlur * max( centerAbs, 0.25 );

	vec3 accumRgb = center.rgb;
	float accumW = 1.0;
	float nearBlur = 0.0;

	for ( int i = 0; i < NUM_TAPS; ++i )
	{
		float fi = float( i );
		float r = sqrt( ( fi + 0.5 ) / float( NUM_TAPS ) ) * gatherRadius;
		float theta = fi * GOLDEN_ANGLE;
		vec2 off = vec2( cos( theta ), sin( theta ) ) * ( r * invHalfSize );

		vec4 s = texture( coc_color, tex_coord + off );
		float sCoc = s.a;
		float sAbs = abs( sCoc );

		float w = 0.0;
		if ( sCoc < -0.02 ) {
			// Defocused foreground sample can bleed softly over background.
			float reach = sAbs * maxBlur;
			w = smoothstep( reach + 0.5, max( reach - 0.5, 0.0 ), r ) * sAbs;
			nearBlur = max( nearBlur, w );
		} else if ( centerCoc > 0.02 ) {
			// Background bokeh: reject sharp foreground taps so in-focus silhouettes stay crisp.
			float bgReach = centerAbs * maxBlur;
			float inDisc = smoothstep( bgReach + 0.5, max( bgReach - 0.5, 0.0 ), r );
			float depthOk = smoothstep( centerCoc * 0.25, centerCoc * 0.85, sCoc );
			w = inDisc * depthOk;
		} else if ( centerCoc < -0.02 ) {
			float fgReach = centerAbs * maxBlur;
			w = smoothstep( fgReach + 0.5, max( fgReach - 0.5, 0.0 ), r );
		}

		// Slight highlight weighting produces clean optical bokeh discs on HDR speculars.
		float lumaBoost = 1.0 + min( dot( s.rgb, vec3( 0.2126, 0.7152, 0.0722 ) ), 4.0 ) * 0.15;
		float wt = w * lumaBoost;
		accumRgb += s.rgb * wt;
		accumW += wt;
	}

	vec3 blurred = accumRgb / max( accumW, 1e-4 );
	float outAlpha = clamp( max( centerAbs, nearBlur * 0.85 ), 0.0, 1.0 );
	out_color = vec4( blurred, outAlpha );
}
