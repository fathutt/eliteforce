#version 450

// FX-04: Cheap camera-only motion blur via Reversed-Z scene_depth_texture
// reprojection (prevViewProj * inverse(currViewProj)). Conservative clamp and
// depth-weighted directional gather prevent foreground silhouette bleeding.

layout(set = 0, binding = 0) uniform sampler2D scene_color;
layout(set = 1, binding = 0) uniform sampler2D scene_depth;

layout(location = 0) in vec2 frag_tex_coord;
layout(location = 0) out vec4 out_color;

layout(push_constant) uniform MotionBlurPush {
	mat4 currToPrev;
	vec4 params; // x=strength, y=maxRadiusUV, z=sampleCount, w=minVelUV
} push;

void main() {
	vec2 uv = frag_tex_coord;
	vec3 centerCol = texture( scene_color, uv ).rgb;
	float centerDepth = texture( scene_depth, uv ).r;

	// Reconstruct current clip-space point (Vulkan NDC Y is top-down matching UV).
	vec4 currClip = vec4( uv * 2.0 - 1.0, centerDepth, 1.0 );
	vec4 prevClip = push.currToPrev * currClip;
	if ( abs( prevClip.w ) < 1e-5 ) {
		out_color = vec4( centerCol, 1.0 );
		return;
	}

	vec2 prevUV = ( prevClip.xy / prevClip.w ) * 0.5 + 0.5;
	vec2 vel = ( uv - prevUV ) * push.params.x;
	float speed = length( vel );

	if ( speed < push.params.w ) {
		out_color = vec4( centerCol, 1.0 );
		return;
	}

	float maxRad = push.params.y;
	if ( speed > maxRad ) {
		vel *= ( maxRad / speed );
	}

	int taps = clamp( int( push.params.z ), 4, 12 );
	vec3 accum = centerCol;
	float weightSum = 1.0;

	// Depth-aware symmetric directional gather along camera velocity vector.
	// Reversed-Z: larger depth is closer to camera. Reject taps significantly
	// closer than center so moving backgrounds do not bleed across foreground edges.
	for ( int i = 0; i < taps; ++i ) {
		float t = ( ( float( i ) + 0.5 ) / float( taps ) ) - 0.5;
		vec2 sampleUV = clamp( uv + vel * t, vec2( 0.001 ), vec2( 0.999 ) );
		float tapDepth = texture( scene_depth, sampleUV ).r;
		float w = ( tapDepth <= centerDepth + 0.002 ) ? 1.0 : 0.15;
		accum += texture( scene_color, sampleUV ).rgb * w;
		weightSum += w;
	}

	out_color = vec4( accum / weightSum, 1.0 );
}
