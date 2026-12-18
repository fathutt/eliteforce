#version 450

// PRF-04: AMD FidelityFX FSR 1.0 RCAS (Robust Contrast-Adaptive Sharpening, MIT algorithm)
// + final greyscale, user gamma adjustment, and 8x8 Bayer dither onto swapchain.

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
	vec4 params;   // x = sharpnessLinear (exp2(-stops)), y = blitX0, z = blitY0, w = unused
	vec4 sizeInfo; // xy = dstW, dstH; zw = unused
} push;

const vec3 sRGB = { 0.2126, 0.7152, 0.0722 };
const float FSR_RCAS_LIMIT = 0.1875; // 0.25 - 1/16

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

float fsrLuma(vec3 c) {
	return 0.5 * c.g + 0.25 * (c.r + c.b);
}

void main() {
	ivec2 maxCoord = ivec2(push.sizeInfo.xy) - ivec2(1);
	ivec2 sp = clamp(ivec2(floor(gl_FragCoord.xy)) - ivec2(push.params.yz), ivec2(0), maxCoord);

	// 5-tap cross:
	//     b
	//   d e f
	//     h
	vec3 b = texelFetch(texture0, clamp(sp + ivec2( 0, -1), ivec2(0), maxCoord), 0).rgb;
	vec3 d = texelFetch(texture0, clamp(sp + ivec2(-1,  0), ivec2(0), maxCoord), 0).rgb;
	vec3 e = texelFetch(texture0, sp, 0).rgb;
	vec3 f = texelFetch(texture0, clamp(sp + ivec2( 1,  0), ivec2(0), maxCoord), 0).rgb;
	vec3 h = texelFetch(texture0, clamp(sp + ivec2( 0,  1), ivec2(0), maxCoord), 0).rgb;

	float bL = fsrLuma(b);
	float dL = fsrLuma(d);
	float eL = fsrLuma(e);
	float fL = fsrLuma(f);
	float hL = fsrLuma(h);

	// Noise suppression (FSR 1.0 RCAS): attenuate sharpening on 1-pixel impulse noise.
	float nz = 0.25 * (bL + dL + fL + hL) - eL;
	float rangeL = max(max(max(bL, dL), max(fL, hL)), eL) - min(min(min(bL, dL), min(fL, hL)), eL);
	nz = clamp(abs(nz) / max(rangeL, 1e-5), 0.0, 1.0);
	nz = -0.5 * nz + 1.0;

	vec3 mn4 = min(min(b, d), min(f, h));
	vec3 mx4 = max(max(b, d), max(f, h));
	vec3 mn = min(mn4, e);
	vec3 mx = max(mx4, e);

	vec3 hitMin = mn / max(4.0 * mx, vec3(1e-5));
	vec3 hitMax = (vec3(1.0) - mx) / min(4.0 * mn - vec3(4.0), vec3(-1e-5));
	vec3 lobeRGB = max(-hitMin, hitMax);
	float lobeMax = max(lobeRGB.r, max(lobeRGB.g, lobeRGB.b));
	float lobe = max(-FSR_RCAS_LIMIT, min(lobeMax, 0.0)) * push.params.x * nz;

	vec3 color = clamp((lobe * (b + d + f + h) + e) / (4.0 * lobe + 1.0), vec3(0.0), vec3(1.0));

	if (greyscale == 1.0) {
		color = vec3(dot(color, sRGB));
	} else if (greyscale != 0.0) {
		vec3 luma = vec3(dot(color, sRGB));
		color = mix(color, luma, greyscale);
	}

	if (gamma != 1.0) {
		color = pow(max(color, vec3(0.0)), vec3(gamma));
	}

	out_color = vec4(color, 1.0);

	if (ditherMode == 1) {
		out_color.rgb = dither(out_color.rgb);
	}
}
