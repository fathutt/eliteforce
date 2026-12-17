#version 450

// MIG-01: Fullscreen underwater post-pass (UV warp + Beer-Lambert spectral
// depth absorption driven by refdef_t::viewContents, scene_depth_texture, and
// .dfm LiquidParams). Replaces cgame CG_FillRect and +/-1 deg FOV sine warp.

layout(set = 0, binding = 0) uniform sampler2D scene_color;
layout(set = 1, binding = 0) uniform sampler2D scene_depth;

layout(location = 0) in vec2 frag_tex_coord;
layout(location = 0) out vec4 out_color;

layout(push_constant) uniform UnderwaterPush {
	vec4 projTimeWarp; // x=projB, y=projC, z=timeSec, w=warpAmp
	vec4 absorbDepth;  // xyz=absorb/clarity, w=hasDepth (>0.5)
	vec4 deepEmisStr;  // xyz=deepColor, w=emissiveStrength
	vec4 emissivePad;  // xyz=emissive, w=unused
} push;

void main() {
	vec2 uv = frag_tex_coord;
	float t = push.projTimeWarp.z;
	float amp = push.projTimeWarp.w;

	// Taper UV warp smoothly to zero at screen borders so we never sample outside [0,1].
	vec2 edge = smoothstep( vec2( 0.0 ), vec2( 0.06 ), uv ) * smoothstep( vec2( 1.0 ), vec2( 0.94 ), uv );
	float edgeMask = edge.x * edge.y;

	vec2 offset;
	offset.x = sin( uv.y * 16.0 + t * 2.3 ) * 0.65 + sin( uv.y * 29.0 - t * 1.7 ) * 0.35;
	offset.y = cos( uv.x * 14.0 + t * 1.9 ) * 0.65 + cos( uv.x * 25.0 + t * 1.4 ) * 0.35;
	vec2 warpedUV = clamp( uv + offset * amp * edgeMask, vec2( 0.001 ), vec2( 0.999 ) );

	vec3 col = texture( scene_color, warpedUV ).rgb;

	// Linear view-space distance from Reversed-Z scene_depth_texture.
	float dist = 96.0;
	if ( push.absorbDepth.w > 0.5 ) {
		float d = texture( scene_depth, warpedUV ).r;
		float denom = d + push.projTimeWarp.x;
		if ( abs( denom ) > 1e-5 ) {
			dist = clamp( push.projTimeWarp.y / denom, 0.0, 2048.0 );
		} else {
			dist = 2048.0;
		}
	}

	// Beer-Lambert spectral absorption + deep scattering + lava/slime emissive glow.
	vec3 absorb = push.absorbDepth.xyz;
	vec3 transmittance = exp( -absorb * dist );
	vec3 deepCol = push.deepEmisStr.xyz;
	vec3 emisCol = push.emissivePad.xyz * max( push.deepEmisStr.w, 1.0 );

	vec3 underwater = col * transmittance + ( deepCol + emisCol ) * ( vec3( 1.0 ) - transmittance );

	// Subtle peripheral vignette for immersion.
	vec2 d = uv - vec2( 0.5 );
	float vig = clamp( 1.0 - dot( d, d ) * 0.45, 0.78, 1.0 );
	out_color = vec4( underwater * vig, 1.0 );
}
