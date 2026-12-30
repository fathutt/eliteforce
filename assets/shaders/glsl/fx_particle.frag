#version 450
#extension GL_GOOGLE_include_directive : enable

#define IS_SKY_GLSL
#include "global.h"

// FX-17 / VOL-12: Vulkan instanced billboard/ribbon particle fragment shader
// with soft particles (scene_depth_texture far/near fade) and sprite HDR fire
// (flipbook frame blending, procedural UV heat distortion, alpha erosion with
// HDR glowing ember rim feeding CoD:AW bloom).

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_GLOBAL_BINDING) uniform Global {
	vkUniformGlobal_t u_global;
};

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_SCENE_DEPTH_BINDING) uniform sampler2D scene_depth_texture;
layout(set = VK_DESC_TEXTURE0, binding = 0) uniform sampler2D texture0;

layout(location = 0) in vec2 frag_uv;
layout(location = 1) in vec4 frag_color;
layout(location = 2) in vec4 frag_fxParams;   // x=mode, y=softDist, z=stScale, w=time/seed
layout(location = 3) in vec4 frag_fireParams; // x=cols+rows*256, y=frame, z=erosion, w=uvDistortion

layout(location = 0) out vec4 out_color;

float fx_hash21( vec2 p ) {
	p = fract( p * vec2( 123.34, 456.21 ) );
	p += dot( p, p + 45.32 );
	return fract( p.x * p.y );
}

float fx_noise2( vec2 p ) {
	vec2 i = floor( p );
	vec2 f = fract( p );
	f = f * f * ( 3.0 - 2.0 * f );
	float a = fx_hash21( i );
	float b = fx_hash21( i + vec2( 1.0, 0.0 ) );
	float c = fx_hash21( i + vec2( 0.0, 1.0 ) );
	float d = fx_hash21( i + vec2( 1.0, 1.0 ) );
	return mix( mix( a, b, f.x ), mix( c, d, f.x ), f.y );
}

vec4 fx_sample_flipbook( vec2 uv, float packedGrid, float frameFloat, float retroGrid ) {
	float cols = mod( floor( packedGrid + 0.5 ), 256.0 );
	float rows = floor( ( packedGrid + 0.5 ) / 256.0 );
	if ( cols <= 1.0 && rows <= 1.0 ) {
		return texture( texture0, uv );
	}
	cols = max( cols, 1.0 );
	rows = max( rows, 1.0 );
	float totalFrames = cols * rows;
	float f = max( frameFloat, 0.0 );
	float f0 = mod( floor( f ), totalFrames );
	float f1 = mod( f0 + 1.0, totalFrames );
	float blend = fract( f );

	vec2 clampedUv = clamp( uv, vec2( 0.002 ), vec2( 0.998 ) );
	vec2 invGrid = vec2( 1.0 / cols, 1.0 / rows );
	vec2 cell0 = vec2( mod( f0, cols ), floor( f0 / cols ) );
	vec4 s0 = texture( texture0, ( cell0 + clampedUv ) * invGrid );
	// ENG-56: On chunky DF1/DF2 retro tiers (grid <= 40), snap frames crisply without crossfade blur.
	if ( retroGrid > 0.5 && retroGrid <= 40.0 ) {
		return s0;
	}
	vec2 cell1 = vec2( mod( f1, cols ), floor( f1 / cols ) );
	vec4 s1 = texture( texture0, ( cell1 + clampedUv ) * invGrid );
	return mix( s0, s1, blend );
}

vec3 fx_blackbody_ramp( float temp ) {
	// FX-19: Calibrated OT / DF3 thermal cooling ramp (embers -> orange fire -> hot yellow-white core).
	float t = clamp( temp, 0.0, 1.0 );
	vec3 cEmber  = vec3( 0.14, 0.025, 0.008 );
	vec3 cRed    = vec3( 0.65, 0.12, 0.02 );
	vec3 cOrange = vec3( 1.15, 0.44, 0.07 );
	vec3 cCore   = vec3( 1.55, 1.28, 0.82 );
	if ( t < 0.30 ) {
		return mix( cEmber, cRed, t / 0.30 );
	}
	if ( t < 0.68 ) {
		return mix( cRed, cOrange, ( t - 0.30 ) / 0.38 );
	}
	return mix( cOrange, cCore, ( t - 0.68 ) / 0.32 );
}

float fx_bayer4x4( ivec2 p ) {
	int x = p.x & 3;
	int y = p.y & 3;
	const float kB[16] = float[16](
		 0.0,  8.0,  2.0, 10.0,
		12.0,  4.0, 14.0,  6.0,
		 3.0, 11.0,  1.0,  9.0,
		15.0,  7.0, 13.0,  5.0
	);
	return ( kB[y * 4 + x] + 0.5 ) * ( 1.0 / 16.0 );
}

void main() {
	vec2 uv = frag_uv;
	int modeRaw = int( frag_fxParams.x + 0.5 );
	int fxMode = modeRaw & 7;
	int fxFlags = modeRaw >> 3;
	bool useBlackbody = ( ( fxFlags & 1 ) != 0 );
	bool useInnerGlow = ( ( fxFlags & 2 ) != 0 );
	bool useProceduralWeather = ( ( fxFlags & 4 ) != 0 );
	bool useProceduralAirMote = ( ( fxFlags & 8 ) != 0 );
	bool useColdVapor = ( ( fxFlags & 16 ) != 0 );

	// ENG-56: Quantize VFX sprite UVs to the active dffx profile pixel grid
	// (DF1=24, DF2=36, DF3=64, DF4=0 smooth). Keep EnergyBeam (mode 4) razor-smooth.
	float retroGrid = u_global.softParticleNear.w;
	if ( retroGrid > 0.5 && fxMode != 4 ) {
		uv = ( floor( uv * retroGrid ) + vec2( 0.5 ) ) / retroGrid;
	}

	vec4 col;
	float paramZ = frag_fireParams.z;

	if ( fxMode == 4 ) {
		// RND-01: Procedural Star Trek EnergyBeam (incandescent HDR core + plasma body +
		// soft energy halo + traveling pulse + optional electrical arc chaos + EF2 texture modulation).
		float stScale = max( frag_fireParams.x, 0.001 );
		float tLen = clamp( uv.x / stScale, 0.0, 1.0 );
		float coreBoost = ( frag_fireParams.y > 0.01 ) ? frag_fireParams.y : 2.0;
		float pulseSpeed = frag_fireParams.z;
		float chaos = clamp( frag_fireParams.w, 0.0, 2.0 );
		float tSec = frag_fxParams.w;

		float crossPos = ( uv.y - 0.5 ) * 2.0;
		if ( chaos > 0.001 ) {
			float arcEnv = sin( tLen * 3.14159265 );
			float n1 = fx_noise2( vec2( uv.x * 5.0 - tSec * 18.0, tSec * 7.0 ) ) - 0.5;
			float n2 = fx_noise2( vec2( uv.x * 13.0 + tSec * 29.0, 4.3 ) ) - 0.5;
			crossPos += ( n1 * 0.55 + n2 * 0.25 ) * chaos * arcEnv;
		}
		float d = abs( crossPos );

		float core = exp( -d * d * 72.0 );
		float body = exp( -d * d * 14.0 );
		float halo = exp( -d * d * 3.0 ) * smoothstep( 1.0, 0.15, d ) * 0.38;

		float wave = 0.88 + 0.18 * sin( uv.x * 16.0 - tSec * pulseSpeed );
		float turb = 0.86 + 0.28 * fx_noise2( vec2( uv.x * 4.5 - tSec * ( pulseSpeed * 0.35 ), uv.y * 2.5 ) );
		float pulse = wave * turb;

		float scrollU = uv.x - tSec * ( pulseSpeed * 0.08 );
		vec4 tex = texture( texture0, vec2( scrollU, uv.y ) );
		float texLuma = max( tex.a, dot( tex.rgb, vec3( 0.299, 0.587, 0.114 ) ) );
		float texMod = mix( 0.72, 1.18, clamp( texLuma, 0.0, 1.0 ) );

		float endFade = smoothstep( 0.0, 0.035, tLen ) * smoothstep( 1.0, 0.965, tLen );
		vec3 tint = frag_color.rgb;
		float tintSat = max( tint.r, max( tint.g, tint.b ) ) - min( tint.r, min( tint.g, tint.b ) );
		vec3 beamHue = tint;
		if ( tintSat < 0.08 ) {
			// Neutral vertex tint (e.g. EF2 Phaser ET_BEAM): pick the highest-chroma band
			// across the beam texture so white-hot painted cores never desaturate the plasma body.
			vec3 cMid = texture( texture0, vec2( scrollU, 0.50 ) ).rgb;
			vec3 cLo  = texture( texture0, vec2( scrollU, 0.22 ) ).rgb;
			vec3 cHi  = texture( texture0, vec2( scrollU, 0.78 ) ).rgb;
			float sMid = max( cMid.r, max( cMid.g, cMid.b ) ) - min( cMid.r, min( cMid.g, cMid.b ) );
			float sLo  = max( cLo.r,  max( cLo.g,  cLo.b  ) ) - min( cLo.r,  min( cLo.g,  cLo.b  ) );
			float sHi  = max( cHi.r,  max( cHi.g,  cHi.b  ) ) - min( cHi.r,  min( cHi.g,  cHi.b  ) );
			vec3 bandCol = ( sLo >= sMid && sLo >= sHi ) ? cLo : ( ( sHi >= sMid ) ? cHi : cMid );
			float bandPeak = max( bandCol.r, max( bandCol.g, bandCol.b ) );
			if ( bandPeak > 0.02 ) {
				vec3 normHue = bandCol / bandPeak;
				beamHue = tint * pow( clamp( normHue, 0.0, 1.0 ), vec3( 1.65 ) );
			}
		}
		vec3 coreHue = mix( beamHue, vec3( 1.0, 0.94, 0.85 ), 0.36 );

		vec3 hdrRgb = ( beamHue * ( body * 0.95 + halo ) * texMod + coreHue * ( core * coreBoost ) ) * pulse * endFade;
		float a = frag_color.a;
		col = vec4( hdrRgb * a, clamp( ( core + body * 0.7 + halo ) * endFade * a, 0.0, 1.0 ) );
	} else if ( useColdVapor ) {
		// ZEROG-01: Vacuum cold vapor / escaping air plume and cold electric spark suppression.
		if ( fxMode == 3 ) {
			float cx = ( uv.x - 0.5 ) * 2.0;
			float across = exp( -cx * cx * 6.0 );
			float tail = smoothstep( 0.0, 0.12, uv.y ) * pow( clamp( 1.0 - uv.y, 0.0, 1.0 ), 0.9 );
			float mask = across * tail;
			col = vec4( frag_color.rgb * mask, frag_color.a * mask );
		} else {
			vec2 p = ( uv - vec2( 0.5 ) ) * 2.0;
			float r = length( p );
			float n = fx_noise2( uv * 4.2 + vec2( frag_fxParams.w * 2.1, -frag_fireParams.y * 1.9 ) );
			float vaporMask = smoothstep( 1.0, 0.18, r ) * ( 0.45 + 0.55 * n );
			float rim = exp( -pow( ( r - 0.58 ) * 3.5, 2.0 ) ) * 0.25;
			col = vec4( frag_color.rgb * ( 0.85 + rim ), frag_color.a * vaporMask );
		}
	} else if ( useProceduralAirMote ) {
		// P5-10 (ENG-64): Soft circular atmospheric dust/mist/spore/ember/snow mote
		// (zero texture overhead; honestly lit RGB arrives in frag_color).
		vec2 p = ( uv - vec2( 0.5 ) ) * 2.0;
		float r = length( p );
		if ( paramZ >= 0.5 ) {
			// Emissive accent (jungle firefly / rising ember): warm hot core + airy halo.
			float core = exp( -r * r * 9.5 );
			float halo = exp( -r * r * 2.4 ) * 0.45;
			float mask = clamp( core + halo, 0.0, 1.0 ) * smoothstep( 1.0, 0.35, r );
			if ( u_global.softParticle.w > 0.5 ) {
				col = vec4( frag_color.rgb * mask, frag_color.a * mask );
			} else {
				col = vec4( frag_color.rgb, frag_color.a * mask );
			}
		} else {
			// Soft bokeh-like lit air mote: paramZ tunes edge softness (0.08 crisp snow .. 0.34 airy mist).
			float expK = mix( 5.2, 2.5, clamp( paramZ * 2.8, 0.0, 1.0 ) );
			float mask = exp( -r * r * expK ) * smoothstep( 1.0, 0.18, r );
			col = vec4( frag_color.rgb, frag_color.a * mask );
		}
	} else if ( useProceduralWeather ) {
		// ENG-31: Retail-free procedural smooth rain streaks, ground/water splash rings,
		// and saber evaporation steam / sizzle sparks (no texture artifacts).
		if ( fxMode == 3 ) {
			float cx = ( uv.x - 0.5 ) * 2.0;
			float across = exp( -cx * cx * 5.8 );
			float head = smoothstep( 0.0, 0.10, uv.y );
			float tail = pow( clamp( 1.0 - uv.y, 0.0, 1.0 ), 0.85 );
			float glint = 1.0 + 0.45 * exp( -pow( ( uv.y - 0.12 ) * 7.0, 2.0 ) );
			float mask = across * head * tail;
			col = vec4( frag_color.rgb * glint, frag_color.a * mask );
			if ( u_global.softParticle.w > 0.5 ) {
				col.rgb *= mask;
			}
		} else if ( fxMode == 1 ) {
			vec2 p = ( uv - vec2( 0.5 ) ) * 2.0;
			float r = length( p );
			float lifeT = clamp( paramZ, 0.0, 1.0 );
			float isWater = frag_fireParams.w;
			float ringR = mix( 0.18, 0.88, lifeT );
			float ringW = mix( 0.18, 0.09, lifeT );
			float ring = exp( -pow( ( r - ringR ) / ringW, 2.0 ) );
			float innerRing = isWater * 0.55 * exp( -pow( ( r - ringR * 0.55 ) / ( ringW * 1.1 ), 2.0 ) );
			float centerPop = ( 1.0 - smoothstep( 0.0, 0.35, lifeT ) ) * exp( -r * r * 14.0 ) * 0.85;
			float fade = ( 1.0 - lifeT ) * smoothstep( 1.0, 0.78, r );
			float mask = clamp( ( ring + innerRing + centerPop ) * fade, 0.0, 1.0 );
			col = vec4( frag_color.rgb, frag_color.a * mask );
		} else {
			vec2 p = ( uv - vec2( 0.5 ) ) * 2.0;
			float r = length( p );
			if ( paramZ >= 0.5 ) {
				// Soft rising saber evaporation steam puff.
				float n = fx_noise2( uv * 3.6 + vec2( frag_fxParams.w * 1.7, frag_fireParams.y * 2.4 ) );
				float puff = smoothstep( 1.0, 0.15, r ) * ( 0.55 + 0.45 * n );
				col = vec4( frag_color.rgb, frag_color.a * puff );
			} else {
				// Crisp additive saber sizzle spark.
				float core = exp( -r * r * 11.0 );
				float glow = exp( -r * r * 3.2 ) * 0.45;
				float mask = clamp( core + glow, 0.0, 1.0 ) * smoothstep( 1.0, 0.65, r );
				col = vec4( frag_color.rgb * mask, frag_color.a * mask );
			}
		}
	} else {
		// VOL-12: Procedural upward-scrolling heat/turbulence UV distortion (zero extra textures).
		float distort = frag_fireParams.w;
		if ( distort > 0.0001 ) {
			float t = frag_fxParams.w;
			vec2 nUv = uv * 4.0 + vec2( 0.0, t * 2.5 );
			float nx = fx_noise2( nUv ) - 0.5;
			float ny = fx_noise2( nUv + vec2( 17.3, 9.7 ) ) - 0.5;
			// Damp distortion near quad border so fire flames stay inside the sprite frame.
			vec2 edge = min( uv, 1.0 - uv );
			float edgeMask = smoothstep( 0.0, 0.2, min( edge.x, edge.y ) );
			uv += vec2( nx, ny ) * ( distort * edgeMask );
		}

		vec4 tex = fx_sample_flipbook( uv, frag_fireParams.x, frag_fireParams.y, retroGrid );
		col = tex * frag_color;

		if ( useBlackbody ) {
			// FX-19: Blackbody fireball cooling driven by tex.r intensity & erosion.
			float erosion = clamp( paramZ, 0.0, 1.0 );
			float mask = max( tex.a, tex.r );
			float softness = 0.16;
			float lo = clamp( erosion - softness, 0.0, 1.0 );
			float hi = clamp( erosion + softness, lo + 0.001, 1.0 );
			float eroded = smoothstep( lo, hi, mask );
			float temp = clamp( tex.r * ( 1.0 - erosion * 0.72 ), 0.0, 1.0 );
			vec3 fireRgb = fx_blackbody_ramp( temp ) * frag_color.rgb;
			// Subtle warm ember edge without excessive next-gen blowout.
			float rim = smoothstep( 0.0, 0.5, eroded ) * ( 1.0 - smoothstep( 0.5, 1.0, eroded ) );
			fireRgb += vec3( 0.9, 0.28, 0.05 ) * ( rim * 0.45 * frag_color.a );
			col.rgb = fireRgb * ( ( u_global.softParticle.w > 0.5 ) ? ( eroded * frag_color.a ) : 1.0 );
			col.a = tex.a * eroded * frag_color.a;
		} else if ( useInnerGlow ) {
			// FX-19: Volume-shaded neutral smoke plume with decaying warm internal scatter from the blast core.
			// Neutral RGB in tex keeps DF1/DF2 fallback clean while DF3 adds warm core crevices illumination.
			float glowAmt = max( paramZ, 0.0 );
			float radialCore = smoothstep( 0.58, 0.06, length( uv - vec2( 0.5 ) ) );
			float crevices = clamp( 1.15 - tex.r, 0.2, 1.0 );
			float coreMask = radialCore * crevices * tex.a;
			vec3 smokeRgb = tex.rgb * frag_color.rgb;
			vec3 coreGlow = vec3( 1.25, 0.42, 0.09 ) * ( coreMask * glowAmt );
			col.rgb = smokeRgb + coreGlow;
			col.a = tex.a * frag_color.a;
		} else if ( paramZ > 0.0001 ) {
			// VOL-12: Alpha erosion with hot HDR glowing ember rim (>1.0 feeds CoD:AW bloom).
			float luma = dot( tex.rgb, vec3( 0.299, 0.587, 0.114 ) );
			float mask = max( tex.a, luma );
			float softness = 0.14;
			float lo = clamp( paramZ - softness, 0.0, 1.0 );
			float hi = clamp( paramZ + softness, lo + 0.001, 1.0 );
			float eroded = smoothstep( lo, hi, mask );
			float rim = smoothstep( 0.0, 0.5, eroded ) * ( 1.0 - smoothstep( 0.5, 1.0, eroded ) );
			col.rgb += col.rgb * ( rim * 1.5 );
			if ( u_global.softParticle.w > 0.5 ) {
				col.rgb *= eroded;
			} else {
				col.a *= eroded;
			}
		} else if ( u_global.softParticle.z > 0.5 ) {
			// Hardware blend ignores src.a (ONE/ONE or ONE/1-SA): scale RGB by alpha for clean fade-out.
			col.rgb *= frag_color.a;
		}
	}

	// Soft particles (FX-17 / CIN-11): fade smoothly near solid geometry and
	// the near camera plane using the resolved Reversed-Z scene_depth_texture.
	float softDist = ( frag_fxParams.y > 0.0 ) ? frag_fxParams.y : u_global.softParticle.x;
	if ( frag_fxParams.y >= 0.0 && ( softDist > 0.0 || u_global.softParticleNear.x > 0.0 ) ) {
		float fragZ = u_global.viewDepth.y / ( gl_FragCoord.z + u_global.viewDepth.x );
		float soft = 1.0;

		if ( softDist > 0.0 ) {
			float sceneD = texelFetch( scene_depth_texture, ivec2( gl_FragCoord.xy ), 0 ).r;
			float sceneZ = u_global.viewDepth.y / ( sceneD + u_global.viewDepth.x );
			soft = clamp( ( sceneZ - fragZ ) / softDist, 0.0, 1.0 );
		}
		if ( u_global.softParticleNear.x > 0.0 ) {
			soft *= clamp( fragZ / u_global.softParticleNear.x, 0.0, 1.0 );
		}

		if ( u_global.softParticle.w > 0.5 ) {
			col.rgb *= soft;
		} else if ( u_global.softParticle.z > 0.5 ) {
			// Premultiplied alpha (ONE, 1-SA): fade RGB alongside alpha.
			col *= soft;
		} else {
			col.a *= soft;
		}
	}

	// ENG-59: Boomer-shooter alpha-dithered / contrast-eroded smoke & dust edges.
	// On chunky DF1/DF2 tiers (retroGrid <= 40), soft semi-transparent smoke sprites
	// use crisp 4x4 Bayer alpha-dithering; on DF3 they get tightened silhouette edges
	// so smoke never looks like smooth cotton blur against crisp retro texels.
	if ( retroGrid > 0.5 && fxMode != 4 && !useProceduralWeather && !useProceduralAirMote && !useBlackbody && u_global.softParticle.w < 0.5 ) {
		if ( retroGrid <= 40.0 ) {
			float bayer = fx_bayer4x4( ivec2( gl_FragCoord.xy ) );
			if ( col.a < bayer * 0.85 ) {
				discard;
			}
			col.a = smoothstep( 0.08, 0.45, col.a );
		} else if ( col.a < 0.92 ) {
			col.a = smoothstep( 0.05, 0.88, col.a ) * col.a;
		}
	}

	if ( col.a <= 0.001 && max( col.r, max( col.g, col.b ) ) <= 0.001 ) {
		discard;
	}

	out_color = col;
}
