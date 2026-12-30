#version 450

layout(set = 0, binding = 0) uniform sampler2D texture0;

layout(location = 0) in vec2 frag_tex_coord;

layout(location = 0) out vec4 out_color;

layout(constant_id = 0) const float gamma = 1.0;
layout(constant_id = 2) const float greyscale = 0.0;

// A PUSH CONSTANT AND NOT A SPECIALIZATION CONSTANT, because whether this pass
// owns the overbright multiply is decided per frame rather than per pipeline.
//
// When a tone curve runs, the multiply belongs before it - see tonemap.frag -
// and this pass is handed one. When no curve runs there is nothing to be before,
// and this pass does it, exactly as it always did. r_toneMap can be changed
// without a restart, so the answer cannot be baked into a pipeline.
layout(push_constant) uniform Push {
	float obScale;
} push;

layout(constant_id = 7) const int ditherMode = 0; // 0 - disabled, 1 - ordered
layout(constant_id = 8) const int depth_r = 255;
layout(constant_id = 9) const int depth_g = 255;
layout(constant_id = 10) const int depth_b = 255;

const vec3 sRGB = { 0.2126, 0.7152, 0.0722 };

const int bayerSize = 8;
const float bayerMatrix[bayerSize * bayerSize] = {
	0,  32, 8,  40, 2,  34, 10, 42,
	48, 16, 56, 24, 50, 18, 58, 26,
	12, 44, 4,  36, 14, 46, 6,  38,
	60, 28, 52, 20, 62, 30, 54, 22,
	3,  35, 11, 43, 1,  33, 9,  41,
	51, 19, 59, 27, 49, 17, 57, 25,
	15, 47, 7,  39, 13, 45, 5,  37,
	63, 31, 55, 23, 61, 29, 53, 21
};

float threshold() {
	ivec2 coordDenormalized = ivec2(gl_FragCoord.xy);
	ivec2 bayerCoord = coordDenormalized % bayerSize;
	float bayerSample = bayerMatrix[bayerCoord.x + bayerCoord.y * bayerSize];
	float threshold = (bayerSample + 0.5) / float(bayerSize * bayerSize);
	return threshold;
}

vec3 dither(vec3 color) {
	ivec3 depth = ivec3(depth_r, depth_g, depth_b);
	vec3 cDenormalized = color * depth;
	vec3 cLow = floor(cDenormalized);
	vec3 cFractional = cDenormalized - cLow;
	vec3 cDithered = cLow + step(threshold(), cFractional);
	return cDithered / depth;
}

void main() {
	vec3 base = texture(texture0, frag_tex_coord).rgb;

	if ( greyscale == 1 )
	{
		base = vec3(dot(base, sRGB));
	}
	else if ( greyscale != 0 )
	{
		vec3 luma = vec3(dot(base, sRGB));
		base = mix(base, luma, greyscale);
	}

	// LINEAR LIGHT IN, sRGB OUT, and until now neither end of that happened.
	//
	// Colour art is decoded on the way in by the texture unit (see
	// IMGFLAG_LINEAR for the ones that must not be), the scene is lit and tone
	// mapped in linear light, and this is where it becomes a picture. The
	// surface's colour space is SRGB_NONLINEAR - the display has always
	// expected these values to be encoded - and nothing encoded them.
	//
	// The piecewise curve and not pow(1/2.2): they differ by up to two levels
	// in the darks, which is exactly the range this pipeline was already
	// crushing, and the piecewise one is what sRGB actually is.
	//
	// r_gamma stays what it was, a user adjustment, and now sits on top of a
	// real encode instead of standing in for one.
	base *= push.obScale;

	base = mix( base * 12.92,
	            1.055 * pow( max( base, vec3( 0.0 ) ), vec3( 1.0 / 2.4 ) ) - 0.055,
	            step( vec3( 0.0031308 ), base ) );

	if ( gamma != 1.0 )
	{
		base = pow( max( base, vec3( 0.0 ) ), vec3( gamma ) );
	}

	out_color = vec4( base, 1 );

	if ( ditherMode == 1 ) {
		out_color.rgb = dither(out_color.rgb);
	}
}
