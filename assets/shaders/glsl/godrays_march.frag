#version 450
#extension GL_GOOGLE_include_directive : enable

#include "global.h"

// VOL-27: Half-res screen-space sun godrays raymarch using Reversed-Z
// scene_depth_texture, sun shadow cascades in shadow_atlas, and 64x64 tiled
// blue-noise jitter. Packs (scatteredHDR.rgb, linearDepth) for bilateral blur.

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_LIGHT_BINDING, std430) readonly buffer LightBuffer {
	vkUniformLight_t u_light;
};
layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_SCENE_DEPTH_BINDING) uniform sampler2D scene_depth_texture;
layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_SHADOW_BINDING) uniform sampler2D shadow_atlas;
layout(set = 1, binding = 0) uniform sampler2D blue_noise_tex;

layout(location = 0) in vec2 frag_tex_coord;
layout(location = 0) out vec4 out_godrays;

layout(push_constant) uniform GodraysPush {
	mat4 invViewProj;
	vec4 camOrgIntensity; // xyz=camOrigin, w=intensity
	vec4 sunDirScatter;   // xyz=unit sunDir, w=HG g
	vec4 sunColorMaxDist; // rgb=sunColor, w=maxMarchDist
	vec4 depthStepParams; // x=projB, y=projC, z=stepCount, w=ambientFloor
} push;

// Sample sun shadow cascade visibility (1.0 = lit by sun, 0.0 = occluded).
float sampleSunLit( vec3 worldPos ) {
	if ( u_light.sunShadow.x <= 0.0 || u_light.sunShadow.y <= 0.0 ) {
		return 0.0;
	}

	int count = min( int( u_light.sunShadow.y + 0.5 ), MAX_SUN_CASCADES );
	int baseTile = int( u_light.sunShadow.x + 0.5 ) - 1;
	float invRows = u_light.shadowAtlas.w;

	for ( int c = 0; c < MAX_SUN_CASCADES; ++c ) {
		if ( c >= count ) {
			break;
		}
		vec4 clip = u_light.sunCascade[c] * vec4( worldPos, 1.0 );
		if ( abs( clip.w ) < 1e-5 ) {
			continue;
		}
		vec3 ndc = clip.xyz / clip.w;
		if ( abs( ndc.x ) <= 0.96 && abs( ndc.y ) <= 0.96 && ndc.z >= 0.0 && ndc.z <= 1.0 ) {
			int tile = baseTile + c;
			int col = tile % SHADOW_TILE_COLS;
			int row = tile / SHADOW_TILE_COLS;
			vec2 localUV = clamp( ndc.xy * 0.5 + 0.5, vec2( 0.002 ), vec2( 0.998 ) );
			vec2 atlasUV = vec2(
				( float( col ) + localUV.x ) / float( SHADOW_TILE_COLS ),
				( float( row ) + localUV.y ) * invRows
			);
			float mapDepth = texture( shadow_atlas, atlasUV ).r;
			float bias = max( u_light.sunCascadeBias[c], 0.0008 );
			// Reversed-Z: larger depth is closer to sun.
			return ( ndc.z + bias >= mapDepth ) ? 1.0 : 0.0;
		}
	}
	return 0.0;
}

void main() {
	vec2 uv = frag_tex_coord;
	float depth = texture( scene_depth_texture, uv ).r;

	float linearDepth = push.sunColorMaxDist.w;
	float denom = depth + push.depthStepParams.x;
	if ( depth > 0.00001 && abs( denom ) > 1e-5 ) {
		linearDepth = clamp( push.depthStepParams.y / denom, 0.0, push.sunColorMaxDist.w );
	}

	// Reconstruct world-space ray from camera through this pixel.
	// Use a small positive depth (0.01) for sky pixels so invViewProj stays finite.
	float projDepth = max( depth, 0.0005 );
	vec4 worldH = push.invViewProj * vec4( uv * 2.0 - 1.0, projDepth, 1.0 );
	vec3 camPos = push.camOrgIntensity.xyz;
	vec3 worldTarget = worldH.xyz / max( abs( worldH.w ), 1e-5 ) * sign( worldH.w );
	vec3 rayVec = worldTarget - camPos;
	float rayLen = length( rayVec );
	if ( rayLen < 1.0 ) {
		out_godrays = vec4( 0.0, 0.0, 0.0, linearDepth );
		return;
	}

	vec3 rayDir = rayVec / rayLen;
	float marchDist = min( linearDepth, push.sunColorMaxDist.w );

	// Henyey-Greenstein Mie forward scattering gated by a smooth directional cone
	// so looking away from the sun into shadows never produces a white haze.
	float cosTheta = dot( rayDir, push.sunDirScatter.xyz );
	float cone = smoothstep( -0.10, 0.65, cosTheta );
	if ( cone <= 0.001 ) {
		out_godrays = vec4( 0.0, 0.0, 0.0, linearDepth );
		return;
	}
	float g = push.sunDirScatter.w;
	float g2 = g * g;
	float phaseDenom = max( 1.0 + g2 - 2.0 * g * cosTheta, 0.05 );
	float hg = ( 1.0 - g2 ) / ( 12.5663706 * phaseDenom * sqrt( phaseDenom ) );
	float phase = clamp( ( push.depthStepParams.w + hg * 1.05 ) * cone, 0.0, 2.2 );

	// Deterministic spatial 64x64 blue-noise jitter eliminates step banding without temporal flicker.
	ivec2 noisePx = ivec2( gl_FragCoord.xy ) & 63;
	float jitter = texelFetch( blue_noise_tex, noisePx, 0 ).r;

	int steps = clamp( int( push.depthStepParams.z ), 8, 32 );
	float stepSize = marchDist / float( steps );
	float accumLit = 0.0;
	float weightTotal = 0.0;

	for ( int i = 0; i < steps; ++i ) {
		float t = ( float( i ) + jitter ) * stepSize;
		vec3 samplePos = camPos + rayDir * t;
		float lit = sampleSunLit( samplePos );
		// Mild exponential transmittance decay along the view ray.
		float ext = exp( -t * 0.00055 );
		accumLit += lit * ext;
		weightTotal += 1.0;
	}

	// Suppress near-camera fogging and prevent sky pixels from whitening out.
	float distFactor = smoothstep( 64.0, 1024.0, marchDist );
	if ( depth <= 0.00001 ) {
		distFactor *= 0.35;
	}
	float shaft = ( accumLit / max( weightTotal, 1.0 ) ) * distFactor;
	vec3 scattered = push.sunColorMaxDist.rgb * ( shaft * phase * push.camOrgIntensity.w * 0.16 );

	out_godrays = vec4( scattered, linearDepth );
}
