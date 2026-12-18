#version 450

// PRF-04: AMD FidelityFX FSR 1.0 EASU (Edge-Adaptive Spatial Upsampling, MIT algorithm).
// 12-tap directional Lanczos2 reconstruction operating in perceptual sRGB space,
// writing into the intermediate R16G16B16A16_SFLOAT target for the RCAS pass.

layout(set = 0, binding = 0) uniform sampler2D texture0;

layout(location = 0) in vec2 frag_tex_coord;

layout(location = 0) out vec4 out_color;

layout(push_constant) uniform Push {
	vec4 con0;   // xy = srcSize / dstSize, zw = 0.5 * srcSize / dstSize - 0.5
	vec4 params; // x = obScale, y = srcW, z = srcH, w = unused
} push;

vec3 linearToSrgb(vec3 c) {
	c = clamp(c, vec3(0.0), vec3(1.0));
	return mix(
		c * 12.92,
		1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055,
		step(vec3(0.0031308), c)
	);
}

vec3 fetchPerceptual(ivec2 coord, ivec2 srcMax) {
	vec3 lin = texelFetch(texture0, clamp(coord, ivec2(0), srcMax), 0).rgb * push.params.x;
	return linearToSrgb(lin);
}

float fsrLuma(vec3 c) {
	return 0.5 * c.g + 0.25 * (c.r + c.b);
}

// Accumulates edge direction & anisotropy length for one 3x3 cross sub-tap.
void easuSet(inout vec2 dir, inout float len, vec2 pp,
             bool biS, bool biT, bool biU, bool biV,
             float lA, float lB, float lC, float lD, float lE) {
	float w = 0.0;
	if (biS) w = (1.0 - pp.x) * (1.0 - pp.y);
	if (biT) w = pp.x * (1.0 - pp.y);
	if (biU) w = (1.0 - pp.x) * pp.y;
	if (biV) w = pp.x * pp.y;

	float dc = lD - lC;
	float cb = lC - lB;
	float lenX = max(abs(dc), abs(cb));
	lenX = (lenX > 1e-5) ? (1.0 / lenX) : 0.0;
	float dirX = lD - lB;
	dir.x += dirX * w;
	lenX = clamp(abs(dirX) * lenX, 0.0, 1.0);
	lenX *= lenX;
	len += lenX * w;

	float ec = lE - lC;
	float ca = lC - lA;
	float lenY = max(abs(ec), abs(ca));
	lenY = (lenY > 1e-5) ? (1.0 / lenY) : 0.0;
	float dirY = lE - lA;
	dir.y += dirY * w;
	lenY = clamp(abs(dirY) * lenY, 0.0, 1.0);
	lenY *= lenY;
	len += lenY * w;
}

// Evaluates AMD FSR 1.0 fast 2-lobe elliptical Lanczos approximation for one tap.
void easuTap(inout vec3 aC, inout float aW, vec2 off, vec2 dir, vec2 len, float lob, float clp, vec3 c) {
	vec2 v;
	v.x = (off.x * dir.x) + (off.y * dir.y);
	v.y = (off.x * (-dir.y)) + (off.y * dir.x);
	v *= len;
	float d2 = min(dot(v, v), clp);
	float wB = (2.0 / 5.0) * d2 - 1.0;
	float wA = lob * d2 - 1.0;
	wB *= wB;
	wA *= wA;
	wB = (25.0 / 16.0) * wB - (25.0 / 16.0 - 1.0);
	float w = wB * wA;
	aC += c * w;
	aW += w;
}

void main() {
	ivec2 srcMax = ivec2(push.params.yz) - ivec2(1);
	vec2 ip = floor(gl_FragCoord.xy);
	vec2 pp = ip * push.con0.xy + push.con0.zw;
	vec2 fp = floor(pp);
	vec2 f = pp - fp;
	ivec2 base = ivec2(fp);

	// 12-tap EASU stencil:
	//     b c
	//   e f g h
	//   i j k l
	//     n o
	vec3 b = fetchPerceptual(base + ivec2( 0, -1), srcMax);
	vec3 c = fetchPerceptual(base + ivec2( 1, -1), srcMax);
	vec3 e = fetchPerceptual(base + ivec2(-1,  0), srcMax);
	vec3 fC = fetchPerceptual(base + ivec2( 0,  0), srcMax);
	vec3 g = fetchPerceptual(base + ivec2( 1,  0), srcMax);
	vec3 h = fetchPerceptual(base + ivec2( 2,  0), srcMax);
	vec3 i = fetchPerceptual(base + ivec2(-1,  1), srcMax);
	vec3 j = fetchPerceptual(base + ivec2( 0,  1), srcMax);
	vec3 k = fetchPerceptual(base + ivec2( 1,  1), srcMax);
	vec3 l = fetchPerceptual(base + ivec2( 2,  1), srcMax);
	vec3 n = fetchPerceptual(base + ivec2( 0,  2), srcMax);
	vec3 o = fetchPerceptual(base + ivec2( 1,  2), srcMax);

	float bL = fsrLuma(b), cL = fsrLuma(c);
	float eL = fsrLuma(e), fL = fsrLuma(fC), gL = fsrLuma(g), hL = fsrLuma(h);
	float iL = fsrLuma(i), jL = fsrLuma(j),  kL = fsrLuma(k), lL = fsrLuma(l);
	float nL = fsrLuma(n), oL = fsrLuma(o);

	vec2 dir = vec2(0.0);
	float len = 0.0;
	easuSet(dir, len, f, true,  false, false, false, bL, eL, fL, gL, jL);
	easuSet(dir, len, f, false, true,  false, false, cL, fL, gL, hL, kL);
	easuSet(dir, len, f, false, false, true,  false, fL, iL, jL, kL, nL);
	easuSet(dir, len, f, false, false, false, true,  gL, jL, kL, lL, oL);

	float dir2 = dot(dir, dir);
	if (dir2 < (1.0 / 32768.0)) {
		dir = vec2(1.0, 0.0);
	} else {
		dir *= inversesqrt(dir2);
	}

	len *= 0.5;
	len *= len;

	float stretch = (dir.x * dir.x + dir.y * dir.y) / max(abs(dir.x), abs(dir.y));
	vec2 len2 = vec2(1.0 + (stretch - 1.0) * len, 1.0 - 0.5 * len);
	float lob = 0.5 + ((1.0 / 4.0 - 0.04) - 0.5) * len;
	float clp = 1.0 / lob;

	vec3 min4 = min(min(fC, g), min(j, k));
	vec3 max4 = max(max(fC, g), max(j, k));

	vec3 aC = vec3(0.0);
	float aW = 0.0;
	easuTap(aC, aW, vec2( 0.0, -1.0) - f, dir, len2, lob, clp, b);
	easuTap(aC, aW, vec2( 1.0, -1.0) - f, dir, len2, lob, clp, c);
	easuTap(aC, aW, vec2(-1.0,  0.0) - f, dir, len2, lob, clp, e);
	easuTap(aC, aW, vec2( 0.0,  0.0) - f, dir, len2, lob, clp, fC);
	easuTap(aC, aW, vec2( 1.0,  0.0) - f, dir, len2, lob, clp, g);
	easuTap(aC, aW, vec2( 2.0,  0.0) - f, dir, len2, lob, clp, h);
	easuTap(aC, aW, vec2(-1.0,  1.0) - f, dir, len2, lob, clp, i);
	easuTap(aC, aW, vec2( 0.0,  1.0) - f, dir, len2, lob, clp, j);
	easuTap(aC, aW, vec2( 1.0,  1.0) - f, dir, len2, lob, clp, k);
	easuTap(aC, aW, vec2( 2.0,  1.0) - f, dir, len2, lob, clp, l);
	easuTap(aC, aW, vec2( 0.0,  2.0) - f, dir, len2, lob, clp, n);
	easuTap(aC, aW, vec2( 1.0,  2.0) - f, dir, len2, lob, clp, o);

	vec3 pix = (abs(aW) > 1e-5) ? (aC / aW) : fC;
	pix = clamp(pix, min4, max4);
	out_color = vec4(pix, 1.0);
}
