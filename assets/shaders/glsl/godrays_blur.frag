#version 450

// VOL-27 / P4-3 (ENG-36): Half-res 5x5 depth-aware bilateral blur for unified
// volumetric height fog + sun/local light shafts. Reads (inScatter.rgb, transmittance)
// from set 0 and full-res Reversed-Z scene_depth_texture from set 1 so both scatter
// and transmittance preserve crisp silhouette edges without bleeding fog across depth.

layout(set = 0, binding = 0) uniform sampler2D godrays_raw;
layout(set = 1, binding = 0) uniform sampler2D scene_depth_texture;

layout(location = 0) in vec2 frag_tex_coord;
layout(location = 0) out vec4 out_color;

layout(push_constant) uniform GodraysBlurPush {
	vec4 metrics; // x=invHalfW, y=invHalfH, z=projB, w=projC
} push;

float sampleLinearDepth( vec2 uv ) {
	float d = texture( scene_depth_texture, uv ).r;
	float denom = d + push.metrics.z;
	if ( d <= 0.00001 || abs( denom ) <= 1e-5 ) {
		return 8192.0;
	}
	return clamp( push.metrics.w / denom, 0.0, 8192.0 );
}

void main() {
	vec2 uv = frag_tex_coord;
	vec2 px = push.metrics.xy;

	vec4 center = texture( godrays_raw, uv );
	float centerZ = sampleLinearDepth( uv );
	float depthScale = max( centerZ * 0.075, 10.0 );

	vec4 sum = center;
	float wSum = 1.0;

	// 5x5 bilateral kernel (24 neighbors + center) filtering both inScatter.rgb and transmittance.a.
	for ( int dy = -2; dy <= 2; ++dy ) {
		for ( int dx = -2; dx <= 2; ++dx ) {
			if ( dx == 0 && dy == 0 ) {
				continue;
			}
			vec2 tapUV = clamp( uv + vec2( float( dx ), float( dy ) ) * px, vec2( 0.001 ), vec2( 0.999 ) );
			vec4 tap = texture( godrays_raw, tapUV );
			float tapZ = sampleLinearDepth( tapUV );
			float spatialW = exp( -float( dx * dx + dy * dy ) * 0.18 );
			float dz = abs( tapZ - centerZ ) / depthScale;
			float depthW = exp( -dz * dz );
			float w = spatialW * depthW;
			sum += tap * w;
			wSum += w;
		}
	}

	vec4 filtered = sum / max( wSum, 1e-4 );
	out_color = vec4( max( filtered.rgb, vec3( 0.0 ) ), clamp( filtered.a, 0.0, 1.0 ) );
}
