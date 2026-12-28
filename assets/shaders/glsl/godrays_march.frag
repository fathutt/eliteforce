#version 450
#extension GL_GOOGLE_include_directive : enable

#include "global.h"
#include "common/attenuation.glsl"
#include "common/cookie.glsl"
#include "common/shadow.glsl"

// VOL-27 / P4-3 (ENG-36): Unified half-res linear HDR post-depth atmosphere pass:
//  1) Exponential Volumetric Height Fog illuminated by 3D lightgrid (u_lightVolume)
//     and sun shadow cascades, with exact analytical sub-segment extinction.
//  2) Sun volumetric godrays through shadow_atlas cascades.
//  3) Local volumetric light shafts from shadow-casting / cookie / volumetric
//     lights (analytic ray-sphere cull + shadow_atlas + CalcLightCookieFactor + HG).
// Works on both outdoor maps and enclosed interiors with no sun.
// Packs vec4( inScatterHDR.rgb, transmittance ) for depth-aware bilateral blur.

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_LIGHT_BINDING, std430) readonly buffer LightBuffer {
	vkUniformLight_t u_light;
};
layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_FOGS_BINDING) uniform FogBlock {
	vkUniformFog_t u_fogs;
};
layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_SCENE_DEPTH_BINDING) uniform sampler2D scene_depth_texture;
layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_SHADOW_BINDING) uniform sampler2D shadow_atlas;
layout(set = 1, binding = 0) uniform sampler2D blue_noise_tex;
layout(set = 2, binding = 0) uniform sampler3D u_lightVolume;
layout(set = 3, binding = 0) uniform samplerCube u_skyCube;

layout(location = 0) in vec2 frag_tex_coord;
layout(location = 0) out vec4 out_godrays;

layout(push_constant) uniform GodraysPush {
	mat4 invViewProj;
	vec4 camOrgIntensity; // xyz=camOrigin, w=sunShaftIntensity (0 when no sun)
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

// Analytical optical depth of rho(z) = D * exp(-F * max(0, z - planeZ))
// along a ray segment from zA to zB of Euclidean length segLen.
// Mirrors df3::godrays::EvalSegmentOpticalDepth() on the CPU.
float evalSegmentOpticalDepth( float zA, float zB, float segLen, float density, float falloff, float planeZ ) {
	if ( segLen <= 0.0 || density <= 0.0 ) {
		return 0.0;
	}
	if ( falloff <= 1e-6 ) {
		return density * segLen;
	}
	if ( zA <= planeZ && zB <= planeZ ) {
		return density * segLen;
	}
	if ( zA >= planeZ && zB >= planeZ ) {
		float hA = zA - planeZ;
		float hB = zB - planeZ;
		float fDz = falloff * ( hB - hA );
		if ( abs( fDz ) < 1e-4 ) {
			return density * exp( -falloff * 0.5 * ( hA + hB ) ) * segLen;
		}
		return density * segLen * ( exp( -falloff * hA ) - exp( -falloff * hB ) ) / fDz;
	}

	// Segment crosses planeZ: split into constant below-plane and exponential above-plane parts.
	float dz = zB - zA;
	float fCross = clamp( ( planeZ - zA ) / dz, 0.0, 1.0 );
	float belowFrac = ( zA < planeZ ) ? fCross : ( 1.0 - fCross );
	float aboveFrac = 1.0 - belowFrac;
	float hMax = max( zA, zB ) - planeZ;
	float fh = falloff * hMax;
	float aboveAvg = ( fh < 1e-4 ) ? exp( -0.5 * fh ) : ( ( 1.0 - exp( -fh ) ) / fh );
	return density * segLen * ( belowFrac + aboveFrac * aboveAvg );
}

float evalHG( float cosTheta, float g ) {
	float g2 = g * g;
	float denom = max( 1.0 + g2 - 2.0 * g * cosTheta, 0.05 );
	return ( 1.0 - g2 ) / ( 12.5663706 * denom * sqrt( denom ) );
}

void main() {
	vec2 uv = frag_tex_coord;
	float depth = texture( scene_depth_texture, uv ).r;
	bool isSky = ( depth <= 0.00001 );
	float maxDist = push.sunColorMaxDist.w;

	// Reconstruct exact world-space ray from camera through this pixel.
	// For sky pixels use a small positive depth (0.0005) so invViewProj stays finite.
	float projDepth = isSky ? 0.0005 : depth;
	vec4 worldH = push.invViewProj * vec4( uv * 2.0 - 1.0, projDepth, 1.0 );
	vec3 camPos = push.camOrgIntensity.xyz;
	vec3 worldTarget = worldH.xyz / max( abs( worldH.w ), 1e-5 ) * sign( worldH.w );
	vec3 rayVec = worldTarget - camPos;
	float rayLen = length( rayVec );
	if ( rayLen < 1.0 ) {
		out_godrays = vec4( 0.0, 0.0, 0.0, 1.0 );
		return;
	}

	vec3 rayDir = rayVec / rayLen;
	float worldHitDist = isSky ? maxDist : min( rayLen, maxDist );

	// Deterministic spatial 64x64 blue-noise jitter eliminates step banding without temporal flicker.
	ivec2 noisePx = ivec2( gl_FragCoord.xy ) & 63;
	float jitter = texelFetch( blue_noise_tex, noisePx, 0 ).r;

	vec3 totalScatter = vec3( 0.0 );
	float transmittance = 1.0;

	// Height fog and sun/local shaft parameters from uniform FogBlock.
	vec3 fogColor = u_fogs.heightFogColor.rgb;
	float fogDensity = u_fogs.heightFogColor.w;
	float fogFalloff = u_fogs.heightFogParams.x;
	float fogPlaneZ  = u_fogs.heightFogParams.y;
	float fogStart   = u_fogs.heightFogParams.z;
	float fogMaxOp   = clamp( u_fogs.heightFogParams.w, 0.0, 0.98 );

	float localShaftGain = u_fogs.volumetricParams.x;
	float localAnisoG    = u_fogs.volumetricParams.y;
	bool sunActive       = ( u_fogs.volumetricParams.z > 0.5 ) && ( push.camOrgIntensity.w > 0.001 );
	bool hasLightGrid    = ( u_fogs.volumetricParams.w > 0.5 );

	float skyAerialBlend   = clamp( u_fogs.atmosphereParams.x, 0.0, 1.0 );
	float skyOvercastGain  = clamp( u_fogs.atmosphereParams.y, 0.0, 1.0 );
	float dlightFogScatter = clamp( u_fogs.atmosphereParams.z, 0.0, 2.0 );
	bool hasSkyCube        = ( u_fogs.atmosphereParams.w > 0.5 );

	// P5-9 (ENG-53): Smooth sky-tinted Aerial Perspective radiance along the view ray.
	vec3 skyAerial = fogColor;
	if ( hasSkyCube ) {
		vec3 skyDir = normalize( vec3( rayDir.x, rayDir.y, max( rayDir.z, 0.04 ) ) );
		vec3 rawSky = max( textureLod( u_skyCube, skyDir, 3.0 ).rgb, vec3( 0.0 ) );
		// Soft roll-off prevents extreme HDR sun discs from blowing out the entire fog column.
		skyAerial = rawSky / ( vec3( 1.0 ) + rawSky * 0.35 );
	}

	float sunPhase = 0.0;
	if ( sunActive ) {
		float cosTheta = dot( rayDir, push.sunDirScatter.xyz );
		float cone = smoothstep( -0.10, 0.65, cosTheta );
		if ( cone > 0.001 ) {
			float hg = evalHG( cosTheta, push.sunDirScatter.w );
			sunPhase = clamp( ( push.depthStepParams.w + hg * 1.05 ) * cone, 0.0, 2.2 );
		}
	}

	// -------------------------------------------------------------------------
	// 1. Physical Exponential Volumetric Height Fog (linear HDR + 3D lightgrid)
	// -------------------------------------------------------------------------
	if ( fogDensity > 1e-6 && worldHitDist > fogStart ) {
		const int kFogSteps = 20;
		float span = worldHitDist - fogStart;
		float invN = 1.0 / float( kFogSteps );
		float fogBaseLuma = dot( fogColor, vec3( 0.2126, 0.7152, 0.0722 ) );
		float T = 1.0;
		vec3 fogAccum = vec3( 0.0 );

		float prevT = fogStart;
		for ( int i = 1; i <= kFogSteps; ++i ) {
			// Mild power distribution gives higher resolution near the player/trees
			// while still integrating cleanly out to distant terrain and horizon.
			float u1 = pow( float( i ) * invN, 1.35 );
			float nextT = fogStart + span * u1;
			float segLen = nextT - prevT;
			float z0 = camPos.z + rayDir.z * prevT;
			float z1 = camPos.z + rayDir.z * nextT;

			float dtau = evalSegmentOpticalDepth( z0, z1, segLen, fogDensity, fogFalloff, fogPlaneZ );
			float nextTrans = T * exp( -dtau );
			float dT = T - nextTrans;

			if ( dT > 1e-5 ) {
				float tSample = mix( prevT, nextT, jitter );
				vec3 samplePos = camPos + rayDir * tSample;

				vec3 stepRad = fogColor;
				bool inGrid = false;
				float outdoorMask = 1.0;
				if ( hasLightGrid ) {
					vec3 uvw = ( samplePos - u_fogs.lightGridOrigin.xyz ) * u_fogs.lightGridScale.xyz;
					inGrid = all( greaterThanEqual( uvw, vec3( 0.0 ) ) )
						&& all( lessThanEqual( uvw, vec3( 1.0 ) ) );
					if ( inGrid ) {
						vec3 gridRgb = texture( u_lightVolume, uvw ).rgb;
						float gridLuma = dot( gridRgb, vec3( 0.2126, 0.7152, 0.0722 ) );
						outdoorMask = clamp( gridLuma * 2.4, 0.0, 1.0 );
						// Dark canyons stay deep and moody; lit clearings and warm torches
						// cast colored pools into the surrounding mist.
						stepRad = fogColor * mix( 0.26, 1.05, clamp( gridLuma * 2.2, 0.0, 1.0 ) )
							+ gridRgb * ( fogBaseLuma * 1.15 + 0.012 );
					} else {
						// P5-9 (ENG-53): Outside the 3D lightgrid (distant mountains/towers),
						// replace flat vec3(0.35) with sky-tinted atmosphere instead of dull grey.
						stepRad = hasSkyCube
							? mix( fogColor, skyAerial, clamp( skyAerialBlend * 0.85, 0.0, 0.85 ) )
							: ( fogColor * 0.85 + vec3( 0.008 ) );
					}
				}

				if ( hasSkyCube && skyAerialBlend > 0.001 ) {
					float distAerial = smoothstep( 900.0, 4200.0, tSample );
					float aerialW = clamp(
						skyAerialBlend * ( inGrid ? ( distAerial * outdoorMask ) : ( 0.75 + 0.25 * distAerial ) ),
						0.0, 0.85 );
					stepRad = mix( stepRad, mix( fogColor, skyAerial, 0.72 ), aerialW );
				}

				if ( hasSkyCube && skyOvercastGain > 0.001 ) {
					// Subtle hemispheric overcast sky scatter across mid/far outdoor air.
					float skyDist = 0.25 + 0.75 * smoothstep( 600.0, 3200.0, tSample );
					stepRad += skyAerial * ( skyOvercastGain * 0.30 * skyDist * outdoorMask );
				}

				if ( sunActive && sunPhase > 0.001 && tSample <= 2560.0 ) {
					float lit = sampleSunLit( samplePos );
					stepRad += push.sunColorMaxDist.rgb * ( lit * sunPhase * 0.22 );
				}

				fogAccum += stepRad * dT;
			}

			T = nextTrans;
			prevT = nextT;
		}

		// Energy-conserving maxOpacity ceiling so starry skies and distant silhouettes
		// never collapse into a solid flat wall.
		float minT = 1.0 - fogMaxOp;
		if ( T < minT ) {
			float scale = ( 1.0 - minT ) / max( 1.0 - T, 1e-5 );
			fogAccum *= scale;
			T = minT;
		}

		totalScatter += fogAccum;
		transmittance = T;
	}

	// -------------------------------------------------------------------------
	// 2. Sun Volumetric Godrays through shadow_atlas cascades (VOL-27)
	// -------------------------------------------------------------------------
	if ( sunActive && sunPhase > 0.001 ) {
		float sunMarchDist = min( worldHitDist, 2560.0 );
		int steps = clamp( int( push.depthStepParams.z ), 8, 32 );
		float stepSize = sunMarchDist / float( steps );
		float accumLit = 0.0;
		float weightTotal = 0.0;

		for ( int i = 0; i < steps; ++i ) {
			float t = ( float( i ) + jitter ) * stepSize;
			vec3 samplePos = camPos + rayDir * t;
			float lit = sampleSunLit( samplePos );
			float ext = exp( -t * 0.00055 );
			accumLit += lit * ext;
			weightTotal += 1.0;
		}

		float distFactor = smoothstep( 64.0, 1024.0, sunMarchDist );
		if ( isSky ) {
			distFactor *= 0.35;
		}
		float shaft = ( accumLit / max( weightTotal, 1.0 ) ) * distFactor;
		vec3 sunScattered = push.sunColorMaxDist.rgb * ( shaft * sunPhase * push.camOrgIntensity.w * 0.16 );
		totalScatter += sunScattered * mix( 1.0, transmittance, 0.35 );
	}

	// -------------------------------------------------------------------------
	// 3. Local Volumetric Light Shafts + Unshadowed Dlight Fog Scatter (ENG-34 / P5-9)
	// -------------------------------------------------------------------------
	bool allowDlightFog = ( fogDensity > 1e-6 && dlightFogScatter > 0.001 );
	if ( ( localShaftGain > 0.001 || allowDlightFog ) && u_light.num_lights > 0u ) {
		uint numLights = min( u_light.num_lights, uint( CLUSTER_MAX_LIGHTS_MASK ) );

		for ( uint li = 0u; li < numLights; ++li ) {
			vkUniformLightEntry_t L = u_light.light[li];
			float explicitShaft = L.origin.w;
			bool hasShadow = ( L.shadow.x > 0.0 );
			bool isExplicit = ( explicitShaft > 0.001 );
			bool isUnshadowedFogDlight = false;
			float gainScale = localShaftGain;

			if ( !isExplicit ) {
				if ( fogDensity > 1e-6 && hasShadow && localShaftGain > 0.001 ) {
					explicitShaft = 0.45;
				} else if ( allowDlightFog ) {
					// P5-9 (ENG-53): Blaster bolts, lightsaber glow, and explosions
					// scatter softly through active height fog via a fast 6-step chord march.
					explicitShaft = dlightFogScatter * 0.28;
					gainScale = 1.0;
					isUnshadowedFogDlight = true;
				} else {
					continue;
				}
			} else if ( localShaftGain <= 0.001 ) {
				continue;
			}

			if ( L.radius <= 1.0 ) {
				continue;
			}

			// Analytic ray-sphere intersection to skip lights outside this pixel's ray.
			vec3 oc = camPos - L.origin.xyz;
			float b = dot( oc, rayDir );
			float r2 = L.radius * L.radius;
			float c = dot( oc, oc ) - r2;
			float disc = b * b - c;
			if ( disc <= 0.0 ) {
				continue;
			}

			float sqrtD = sqrt( disc );
			float t0 = max( -b - sqrtD, 4.0 );
			float t1 = min( -b + sqrtD, worldHitDist );
			if ( t1 <= t0 + 1.0 ) {
				continue;
			}

			int steps = isUnshadowedFogDlight ? 6 : 14;
			float ds = ( t1 - t0 ) / float( steps );
			float normStep = ds / max( L.radius, 64.0 );
			float lightAccum = 0.0;

			for ( int s = 0; s < steps; ++s ) {
				float t = t0 + ( float( s ) + jitter ) * ds;
				vec3 pos = camPos + rayDir * t;
				vec3 fromLight = pos - L.origin.xyz;
				float distSq = dot( fromLight, fromLight );
				if ( distSq >= r2 || distSq < 4.0 ) {
					continue;
				}

				float atten = lightFalloff( distSq, r2, u_light.dlight.x );
				if ( atten <= 0.001 ) {
					continue;
				}
				if ( isUnshadowedFogDlight ) {
					// Keep unshadowed dlight scatter tightly localized around bolts/sabers
					// and fade out near the camera lens so muzzle flashes never flood the viewport.
					atten *= atten * smoothstep( 48.0, 180.0, t );
					if ( atten <= 0.001 ) {
						continue;
					}
				}

				vec3 fromLightDir = fromLight * inversesqrt( distSq );
				float cookie = CalcLightCookieFactor( fromLightDir, L.cookieDir, L.cookieRight, L.cookieParams );
				if ( cookie <= 0.001 ) {
					continue;
				}

				float sh = 1.0;
				if ( hasShadow ) {
					// Fast single-tap lookup (pcf = 0.0) smoothed cleanly by the 5x5 bilateral blur.
					sh = shadowFactorAt( shadow_atlas, fromLight,
						L.shadow.x - 1.0, u_light.shadowAtlas.w,
						u_light.shadowAtlas.xy, 0.0,
						L.shadow.w, L.shadow.y, L.shadow.z );
					if ( sh <= 0.001 ) {
						continue;
					}
				}

				float cosTheta = dot( rayDir, -fromLightDir );
				float hg = evalHG( cosTheta, localAnisoG );
				// Retain clear side-on beam visibility while boosting forward glare.
				float phase = isUnshadowedFogDlight ? ( 0.35 + hg * 1.10 ) : ( 0.28 + hg * 1.45 );

				float mediumDensity = 1.0;
				if ( !isExplicit ) {
					float hFactor = exp( -fogFalloff * max( 0.0, pos.z - fogPlaneZ ) );
					float dScale = isUnshadowedFogDlight ? 520.0 : 450.0;
					mediumDensity = hFactor * clamp( fogDensity * dScale, 0.0, 1.6 );
				} else if ( fogDensity > 1e-6 ) {
					float hFactor = exp( -fogFalloff * max( 0.0, pos.z - fogPlaneZ ) );
					mediumDensity = 1.0 + 0.55 * hFactor;
				}

				lightAccum += normStep * atten * cookie * sh * phase * mediumDensity;
			}

			totalScatter += L.color * ( lightAccum * explicitShaft * gainScale * 0.48 );
		}
	}

	out_godrays = vec4( max( totalScatter, vec3( 0.0 ) ), clamp( transmittance, 0.0, 1.0 ) );
}
