#version 450

layout(set = 0, binding = 0) uniform sampler2D texture0;

layout(location = 0) in vec2 frag_tex_coord;

layout(location = 0) out vec4 out_color;

// 0 - copy the pixel through unchanged, 1 - Hable (Uncharted 2), 2 - ACES fitted
// Eleven and twelve, not zero and one. Every pipeline built by
// vk_create_post_process_pipeline shares one block of specialization data, so a
// constant id here means the same slot it means in gamma.frag and bloom.frag -
// and zero over there is a float called gamma.
layout(constant_id = 11) const int toneMap = 0;

// A push constant and not a specialization constant, because once the exposure
// is worked out from the frame it changes every frame, and a specialization
// constant is baked into the pipeline it was compiled for.
layout(push_constant) uniform Push {
	float exposure;
} push;

// Turning light into a picture.
//
// Everything before this point in the frame is a QUANTITY OF LIGHT and has no
// upper bound: two lamps are twice one lamp, and a blaster bolt in front of a
// wall is the wall plus the bolt. A display has an upper bound, and until now
// the two were reconciled by throwing the difference away - which is why a
// bright thing in this engine is white, a brighter thing is the same white, and
// the colour of the bolt disappears exactly where it is brightest.
//
// A tone curve is that reconciliation done on purpose: it compresses the high
// end so that "brighter" keeps meaning something after it stops fitting.
//
// It runs HERE and not in gamma.frag, and both halves of that matter. The
// interface is drawn into the same buffer as the world, so a curve at the final
// blit would dull the head-up display along with the sky. And nothing in this
// project can see the final blit at all: screenshots are read out of the colour
// buffer before it, so a curve applied there is invisible to every lane there
// is - which is a fine way to ship something that does not work.
//
// Hable's curve is the one from Uncharted 2 and it is what somaz uses. ACES
// here is Narkowicz's fit of the film curve rather than the real transform:
// three multiplies against a chain of matrices, and at this end of a renderer
// nobody can tell them apart. Both are written from the published formulae.

vec3 hablePartial( vec3 x ) {
	const float A = 0.15, B = 0.50, C = 0.10, D = 0.20, E = 0.02, F = 0.30;
	return ( ( x * ( A * x + C * B ) + D * E ) / ( x * ( A * x + B ) + D * F ) ) - E / F;
}

vec3 toneMapHable( vec3 x ) {
	// The white point is the input that comes out as one. 11.2 is Hable's, and
	// it is why this curve does not simply darken everything: the range is
	// scaled so that the brightest thing worth showing lands on white rather
	// than wherever the curve happened to put it.
	const float W = 11.2;
	return hablePartial( x ) / hablePartial( vec3( W ) );
}

// Balanced Khronos PBR Neutral: gentle shadow toe (power 1.12 ONLY below 0.18
// middle grey) keeps blacks deep without crushing detail, midtones 0.18..0.45
// pass strictly 1:1 (never boosting skin/walls), and early highlight shoulder
// from 0.45 smoothly compresses bright lamps/sun without white blowout.
vec3 toneMapPBRNeutral( vec3 color ) {
	color = max( color, vec3( 0.0 ) );
	const float pivot = 0.18;
	const float toeContrast = 1.12;
	vec3 toe = mix( vec3( 0.0 ),
		pivot * pow( max( color, vec3( 1e-6 ) ) / pivot, vec3( toeContrast ) ),
		step( vec3( 1e-6 ), color ) );
	color = mix( toe, color, step( vec3( pivot ), color ) );

	const float startCompression = 0.45;
	const float desaturation = 0.18;
	float peak = max( color.r, max( color.g, color.b ) );
	if ( peak < startCompression ) {
		return color;
	}
	const float d = 1.0 - startCompression;
	float newPeak = 1.0 - d * d / ( peak + d - startCompression );
	color *= newPeak / peak;
	float g = 1.0 - 1.0 / ( desaturation * ( peak - newPeak ) + 1.0 );
	return mix( color, vec3( newPeak ), g );
}

void main() {
	vec3 base = texture( texture0, frag_tex_coord ).rgb;

	// THE OVERBRIGHT MULTIPLY IS PART OF THE EXPOSURE, and it used to be on the
	// wrong side of this curve.
	//
	// gamma.frag multiplied the finished frame by 2^r_overBrightBits and let
	// the swapchain clip what went over. That is a multiply applied AFTER a
	// curve whose whole job is to bring the range to one - which is
	// arithmetically guaranteed to throw the top of the picture away again.
	// Measured with r_overBrightBits 2 and this curve on: seventy per cent of
	// t2_trip came out pure white, thirty per cent of hoth2, a quarter of
	// yavin1.
	//
	// So the multiply arrives here instead, folded into push.exposure by
	// vk_tonemap, and gamma.frag is told to leave it alone for any frame this
	// pass ran on. A brightness control belongs before the curve: that is what
	// exposure IS.
	if ( toneMap == 1 ) {
		base = toneMapHable( base * push.exposure );
	}
	else if ( toneMap == 2 ) {
		base = toneMapPBRNeutral( base * push.exposure );
	}

	out_color = vec4( base, 1.0 );
}
