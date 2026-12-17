#version 450

// VOL-27: Half-res 5x5 depth-aware bilateral blur for sun godrays.
// Reads (scatteredHDR.rgb, linearDepth) and preserves hard silhouette edges
// while smoothing out blue-noise raymarch jitter.

layout(set = 0, binding = 0) uniform sampler2D godrays_raw;

layout(location = 0) in vec2 frag_tex_coord;
layout(location = 0) out vec4 out_color;

layout(push_constant) uniform GodraysBlurPush {
	vec4 metrics; // x=invHalfW, y=invHalfH, z=depthSigma, w=0
} push;

void main() {
	vec2 uv = frag_tex_coord;
	vec2 px = push.metrics.xy;

	vec4 center = texture( godrays_raw, uv );
	float centerZ = center.a;
	float depthScale = max( centerZ * 0.08, 12.0 );

	vec3 sum = center.rgb;
	float wSum = 1.0;

	// 5x5 bilateral kernel (24 neighbors + center).
	for ( int dy = -2; dy <= 2; ++dy ) {
		for ( int dx = -2; dx <= 2; ++dx ) {
			if ( dx == 0 && dy == 0 ) {
				continue;
			}
			vec2 off = vec2( float( dx ), float( dy ) ) * px;
			vec4 tap = texture( godrays_raw, clamp( uv + off, vec2( 0.001 ), vec2( 0.999 ) ) );
			float spatialW = exp( -float( dx * dx + dy * dy ) * 0.18 );
			float dz = abs( tap.a - centerZ ) / depthScale;
			float depthW = exp( -dz * dz );
			float w = spatialW * depthW;
			sum += tap.rgb * w;
			wSum += w;
		}
	}

	out_color = vec4( sum / max( wSum, 1e-4 ), centerZ );
}
