#version 450

// PRF-04: Single-pass 4x4 Lanczos2 (a=2) reconstruction upscaler + linear->sRGB
// gamma encode, greyscale, and 8x8 Bayer ordered dither (matching gamma.frag).

layout(set = 0, binding = 0) uniform sampler2D texture0;

layout(location = 0) in vec2 frag_tex_coord;

layout(location = 0) out vec4 out_color;

layout(constant_id = 0) const float gamma = 1.0;
layout(constant_id = 2) const float greyscale = 0.0;
layout(constant_id = 7) const int ditherMode = 0; // 0 - disabled, 1 - ordered
layout(constant_id = 8) const int depth_r = 255;
layout(constant_id = 9) const int depth_g = 255;
layout(constant_id = 10) const int depth_b = 255;

layout(push_constant) uniform Push {
	vec4 srcDstSize; // xy = srcW, srcH; zw = dstW, dstH
	vec4 params;     // x = obScale, y = blitX0, z = blitY0, w = unused
} push;

const vec3 sRGB = { 0.2126, 0.7152, 0.0722 };
const float PI = 3.14159265358979323846;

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
	return (bayerSample + 0.5) / float(bayerSize * bayerSize);
}

vec3 dither(vec3 color) {
	ivec3 depth = ivec3(depth_r, depth_g, depth_b);
	vec3 cDenormalized = color * depth;
	vec3 cLow = floor(cDenormalized);
	vec3 cFractional = cDenormalized - cLow;
	vec3 cDithered = cLow + step(threshold(), cFractional);
	return cDithered / depth;
}

float lanczos2(float x) {
	float ax = abs(x);
	if (ax < 1e-5) {
		return 1.0;
	}
	if (ax >= 2.0) {
		return 0.0;
	}
	float pix = PI * ax;
	float pixHalf = 0.5 * pix;
	return (sin(pix) / pix) * (sin(pixHalf) / pixHalf);
}

vec3 linearToSrgb(vec3 c) {
	c = max(c, vec3(0.0));
	return mix(
		c * 12.92,
		1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055,
		step(vec3(0.0031308), c)
	);
}

void main() {
	ivec2 srcMax = ivec2(push.srcDstSize.xy) - ivec2(1);
	vec2 dstLocal = floor(gl_FragCoord.xy) - push.params.yz;
	vec2 pp = (dstLocal + vec2(0.5)) * (push.srcDstSize.xy / push.srcDstSize.zw) - vec2(0.5);
	vec2 fp = floor(pp);
	vec2 f = pp - fp;
	ivec2 base = ivec2(fp);

	float wx[4];
	float wy[4];
	wx[0] = lanczos2(f.x + 1.0);
	wx[1] = lanczos2(f.x);
	wx[2] = lanczos2(1.0 - f.x);
	wx[3] = lanczos2(2.0 - f.x);

	wy[0] = lanczos2(f.y + 1.0);
	wy[1] = lanczos2(f.y);
	wy[2] = lanczos2(1.0 - f.y);
	wy[3] = lanczos2(2.0 - f.y);

	vec3 accum = vec3(0.0);
	float wSum = 0.0;
	vec3 min4 = vec3(1e9);
	vec3 max4 = vec3(-1e9);

	for (int j = 0; j < 4; ++j) {
		int sy = clamp(base.y + j - 1, 0, srcMax.y);
		float rowW = wy[j];
		for (int i = 0; i < 4; ++i) {
			int sx = clamp(base.x + i - 1, 0, srcMax.x);
			vec3 c = texelFetch(texture0, ivec2(sx, sy), 0).rgb;
			float w = wx[i] * rowW;
			accum += c * w;
			wSum += w;
			if ((i == 1 || i == 2) && (j == 1 || j == 2)) {
				min4 = min(min4, c);
				max4 = max(max4, c);
			}
		}
	}

	vec3 color = (abs(wSum) > 1e-5) ? (accum / wSum) : texelFetch(texture0, clamp(base, ivec2(0), srcMax), 0).rgb;
	// Anti-ringing clamp to inner 2x2 neighborhood bounds.
	color = clamp(color, min4, max4);

	if (greyscale == 1.0) {
		color = vec3(dot(color, sRGB));
	} else if (greyscale != 0.0) {
		vec3 luma = vec3(dot(color, sRGB));
		color = mix(color, luma, greyscale);
	}

	color *= push.params.x;
	color = linearToSrgb(color);

	if (gamma != 1.0) {
		color = pow(max(color, vec3(0.0)), vec3(gamma));
	}

	out_color = vec4(color, 1.0);

	if (ditherMode == 1) {
		out_color.rgb = dither(out_color.rgb);
	}
}
