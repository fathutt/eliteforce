#version 450

layout(set = 0, binding = 0) uniform sampler2D texture0;
layout(set = 1, binding = 0) uniform sampler2D texture1; // CoD:AW bloom mip 0 when hasBloom > 0.5
layout(set = 2, binding = 0) uniform sampler3D u_lutA;   // ENG-55: primary 3D .cube LUT (identity fallback)
layout(set = 3, binding = 0) uniform sampler3D u_lutB;   // ENG-55: target 3D .cube LUT during zone crossfade

layout(location = 0) in vec2 frag_tex_coord;

layout(location = 0) out vec4 out_color;

// 0 - copy the pixel through unchanged, 1 - Hable (Uncharted 2), 2 - PBR Neutral
// Eleven and twelve, not zero and one. Every pipeline built by
// vk_create_post_process_pipeline shares one block of specialization data, so a
// constant id here means the same slot it means in gamma.frag and bloom.frag -
// and zero over there is a float called gamma.
layout(constant_id = 11) const int toneMap = 0;

// 80-byte push constant block matching df3::film::TonemapPushConstants.
// tonemap: x=exposure, y=laGoggles, z=laTime, w=hasBloom
// filmA:   x=halation, y=grain, z=grade, w=vignette
// filmB:   x=chromatic, y=vigXScale, z=invW, w=invH
// filmC:   x=filmMaster, y=grainFrame, z=aspect, w=lutIntensity
// filmD:   x=lutBlend, y=lutSizeA, z=lutSizeB, w=reserved
layout(push_constant) uniform Push {
	vec4 tonemap;
	vec4 filmA;
	vec4 filmB;
	vec4 filmC;
	vec4 filmD;
} push;

vec3 sampleLut3D( sampler3D lutTex, vec3 srgb, float lutSize ) {
	float sz = max( lutSize, 2.0 );
	float scale = ( sz - 1.0 ) / sz;
	float offset = 0.5 / sz;
	return texture( lutTex, clamp( srgb, 0.0, 1.0 ) * scale + offset ).rgb;
}

vec3 hablePartial( vec3 x ) {
	const float A = 0.15, B = 0.50, C = 0.10, D = 0.20, E = 0.02, F = 0.30;
	return ( ( x * ( A * x + C * B ) + D * E ) / ( x * ( A * x + B ) + D * F ) ) - E / F;
}

vec3 toneMapHable( vec3 x ) {
	const float W = 11.2;
	return hablePartial( x ) / hablePartial( vec3( W ) );
}

// Balanced Khronos PBR Neutral: gentle shadow toe (power 1.12 ONLY below 0.18
// middle grey) keeps blacks deep without crushing detail, midtones 0.18..0.45
// pass strictly 1:1 (never boosting skin/walls), and early highlight shoulder
// from 0.45 smoothly compresses bright lamps/sun without white blowout.
vec3 toneMapPBRNeutral( vec3 color ) {
	color = max( color, vec3( 0.0 ) );
	const float pivot = 0.18;
	const float toeContrast = 1.12;
	vec3 toe = mix( vec3( 0.0 ),
		pivot * pow( max( color, vec3( 1e-6 ) ) / pivot, vec3( toeContrast ) ),
		step( vec3( 1e-6 ), color ) );
	color = mix( toe, color, step( vec3( pivot ), color ) );

	const float startCompression = 0.45;
	const float desaturation = 0.18;
	float peak = max( color.r, max( color.g, color.b ) );
	if ( peak < startCompression ) {
		return color;
	}
	const float d = 1.0 - startCompression;
	float newPeak = 1.0 - d * d / ( peak + d - startCompression );
	color *= newPeak / peak;
	float g = 1.0 - 1.0 / ( desaturation * ( peak - newPeak ) + 1.0 );
	return mix( color, vec3( newPeak ), g );
}

// Exact IEC 61966-2-1 sRGB transfer matching gamma.frag so film grading,
// vignette, screen-blend halation, and 35mm grain operate in perceptual space
// instead of being amplified 6-12x in shadows by gamma.frag's final encode.
vec3 filmLinearToSrgb( vec3 c ) {
	c = max( c, vec3( 0.0 ) );
	return mix( c * 12.92,
	            1.055 * pow( max( c, vec3( 1e-6 ) ), vec3( 1.0 / 2.4 ) ) - 0.055,
	            step( vec3( 0.0031308 ), c ) );
}

vec3 filmSrgbToLinear( vec3 s ) {
	s = clamp( s, vec3( 0.0 ), vec3( 1.0 ) );
	return mix( s / 12.92,
	            pow( ( s + 0.055 ) / 1.055, vec3( 2.4 ) ),
	            step( vec3( 0.04045 ), s ) );
}

// Bit-exact integer hash for seamless, GPU-invariant 35mm film grain.
uint filmHashUint( uvec3 v ) {
	uint h = v.x * 374761393u + v.y * 668265263u + v.z * 2147483647u;
	h = ( h ^ ( h >> 13 ) ) * 1274126177u;
	return h ^ ( h >> 16 );
}

float filmHash01( uvec3 v ) {
	return float( filmHashUint( v ) & 0x00ffffffu ) * ( 1.0 / 16777216.0 );
}

// Zero-mean triangular noise in [-1, +1] so grain never shifts average brightness.
float filmTriNoise( ivec2 p, uint frameSeed, uint salt ) {
	uvec3 k = uvec3( uint( p.x ), uint( p.y ), frameSeed * 7u + salt );
	float u1 = filmHash01( k );
	float u2 = filmHash01( k + uvec3( 131u, 313u, 17u ) );
	return ( u1 + u2 ) - 1.0;
}

// ENG-59: 4x4 ordered Bayer threshold in [0, 1) for boomer-shooter retro dithering.
float filmBayer4x4( ivec2 p ) {
	int x = p.x & 3;
	int y = p.y & 3;
	const float kBayer[16] = float[16](
		 0.0,  8.0,  2.0, 10.0,
		12.0,  4.0, 14.0,  6.0,
		 3.0, 11.0,  1.0,  9.0,
		15.0,  7.0, 13.0,  5.0
	);
	return ( kBayer[y * 4 + x] + 0.5 ) * ( 1.0 / 16.0 );
}

void main() {
	const bool filmOn = ( push.filmC.x > 0.5 );
	const vec2 centered = frag_tex_coord - vec2( 0.5 );
	const vec2 invRes = push.filmB.zw;

	// 1. Periphery-only lateral chromatic aberration (P4-2): zero offset in the
	//    central zone (rNorm <= 0.35) so crisp retro texels stay 100% sharp.
	vec3 base;
	if ( filmOn && push.filmB.x > 0.0001 ) {
		float rNorm = length( vec2( centered.x * push.filmB.y, centered.y ) ) * 2.0;
		float caMask = smoothstep( 0.35, 1.15, rNorm );
		if ( caMask > 0.0001 ) {
			float caPx = push.filmB.x * 8.5 * ( caMask * caMask );
			vec2 dir = normalize( centered + vec2( 1e-6, 0.0 ) );
			vec2 off = dir * caPx * invRes;
			float rCh = texture( texture0, clamp( frag_tex_coord + off, vec2( 0.001 ), vec2( 0.999 ) ) ).r;
			float gCh = texture( texture0, frag_tex_coord ).g;
			float bCh = texture( texture0, clamp( frag_tex_coord - off, vec2( 0.001 ), vec2( 0.999 ) ) ).b;
			base = vec3( rCh, gCh, bCh );
		} else {
			base = texture( texture0, frag_tex_coord ).rgb;
		}
	} else {
		base = texture( texture0, frag_tex_coord ).rgb;
	}

	// Pre-tonemap HDR halation + 1/4 Pro-Mist gather (P4-2).
	// Thresholded strictly to genuine bright/emissive HDR sources so ordinary
	// walls, skies, and midtones never pick up a grey veil.
	vec3 halGlowLin = vec3( 0.0 );
	if ( filmOn && push.filmA.x > 0.0001 ) {
		float halStr = push.filmA.x;
		vec3 scatter = vec3( 0.0 );
		if ( push.tonemap.w > 0.5 ) {
			// Read the ready 5-mip CoD:AW bloom buffer with a wide 4-tap cross
			// for smooth, ghost-free Kodak 5247 substrate scatter.
			vec2 bOff = invRes * 6.5;
			scatter  = texture( texture1, frag_tex_coord ).rgb * 0.40;
			scatter += texture( texture1, frag_tex_coord + vec2(  bOff.x,  bOff.y ) ).rgb * 0.15;
			scatter += texture( texture1, frag_tex_coord + vec2( -bOff.x,  bOff.y ) ).rgb * 0.15;
			scatter += texture( texture1, frag_tex_coord + vec2(  bOff.x, -bOff.y ) ).rgb * 0.15;
			scatter += texture( texture1, frag_tex_coord + vec2( -bOff.x, -bOff.y ) ).rgb * 0.15;
			scatter *= push.tonemap.x;
		} else {
			// Fallback when r_bloom is 0: 8-tap HDR bright-only scatter around hot sources.
			const vec2 kRing[8] = vec2[8](
				vec2(  1.0,  0.0 ), vec2( -1.0,  0.0 ), vec2( 0.0,  1.0 ), vec2(  0.0, -1.0 ),
				vec2(  0.707,  0.707 ), vec2( -0.707,  0.707 ), vec2( 0.707, -0.707 ), vec2( -0.707, -0.707 )
			);
			vec2 rOff = invRes * 5.0;
			for ( int i = 0; i < 8; ++i ) {
				vec3 s = texture( texture0, clamp( frag_tex_coord + kRing[i] * rOff, vec2( 0.001 ), vec2( 0.999 ) ) ).rgb * push.tonemap.x;
				float sl = dot( s, vec3( 0.2126, 0.7152, 0.0722 ) );
				float excess = max( sl - 0.95, 0.0 ) / max( sl, 1e-4 );
				scatter += s * excess;
			}
			scatter *= 0.125;
		}
		float bPeak = max( scatter.r, max( scatter.g, scatter.b ) );
		float bLuma = dot( scatter, vec3( 0.2126, 0.7152, 0.0722 ) );
		float veilMask = smoothstep( 0.60, 1.60, bPeak );
		float hotMask  = smoothstep( 0.85, 2.20, bPeak );
		// 1/4 Pro-Mist neutral veiling glare + warm red-orange Kodak 5247 halation on hot peaks.
		vec3 proMist  = scatter * ( 0.18 * veilMask * halStr );
		vec3 kodakHal = vec3( 1.0, 0.35, 0.12 ) * ( max( bLuma, bPeak * 0.75 ) * hotMask * 0.55 * halStr );
		halGlowLin = proMist + kodakHal;
	}

	// Fold linear HDR halation + Pro-Mist before the tone curve so bright lights
	// compress smoothly without clipping and midtones/skies keep exact luminance.
	vec3 hdrIn = max( base + halGlowLin, vec3( 0.0 ) ) * push.tonemap.x;
	if ( toneMap == 1 ) {
		base = toneMapHable( hdrIn );
	}
	else if ( toneMap == 2 ) {
		base = toneMapPBRNeutral( hdrIn );
	}

	const bool lutOn = ( toneMap != 0 && push.filmC.w > 0.0001 );
	const int ditherMode = ( toneMap != 0 ) ? int( floor( push.filmD.w + 0.5 ) ) : 0;
	if ( filmOn || lutOn || ditherMode > 0 ) {
		// Work in perceptual sRGB space matching gamma.frag, then return to linear.
		vec3 s = filmLinearToSrgb( clamp( base, 0.0, 1.0 ) );

		// ENG-55: Per-level / zonal 3D .cube LUT color grading with smooth A->B crossfade.
		if ( lutOn ) {
			vec3 graded = sampleLut3D( u_lutA, s, push.filmD.y );
			if ( push.filmD.x > 0.0001 ) {
				vec3 gradedB = sampleLut3D( u_lutB, s, push.filmD.z );
				graded = mix( graded, gradedB, clamp( push.filmD.x, 0.0, 1.0 ) );
			}
			s = mix( s, graded, clamp( push.filmC.w, 0.0, 1.0 ) );
		}

		// 3. Delicate film grade with soft highlight shoulder (above 0.65 only),
		//    tamed digital primaries, and strictly neutral black point.
		float gradeStr = filmOn ? push.filmA.z : 0.0;
		if ( gradeStr > 0.0001 ) {
			vec3 hiExcess = max( s - vec3( 0.65 ), vec3( 0.0 ) );
			vec3 sh = s - hiExcess * hiExcess * ( 0.45 * gradeStr );
			float luma = dot( sh, vec3( 0.2126, 0.7152, 0.0722 ) );
			vec3 gr = mix( vec3( luma ), sh, 1.0 - 0.18 * gradeStr );
			float midW = smoothstep( 0.06, 0.28, luma ) * ( 1.0 - smoothstep( 0.48, 0.85, luma ) );
			float hiW  = smoothstep( 0.42, 0.88, luma );
			vec3 splitTint = mix( vec3( 1.0 ), vec3( 0.975, 0.992, 1.022 ), midW * gradeStr );
			splitTint = mix( splitTint, vec3( 1.028, 1.008, 0.968 ), hiW * gradeStr );
			s = clamp( gr * splitTint, 0.0, 1.0 );
		}

		// 4. Ultrawide-safe elliptical anamorphic vignette (clean center, soft corners).
		float vigStr = filmOn ? push.filmA.w : 0.0;
		if ( vigStr > 0.0001 ) {
			float vigR = length( vec2( centered.x * 2.0 * push.filmB.y, centered.y * 2.0 ) );
			float vigMask = smoothstep( 0.82, 1.62, vigR );
			s *= 1.0 - vigMask * ( 0.78 * vigStr );
		}

		// 5. Organic 24Hz dual-scale 35mm film grain (1px + 2x2, 85% luma + 15% chroma),
		//    living in shadows/midtones [0.02..0.70] and fading out in black and highlights.
		float grainStr = filmOn ? push.filmA.y : 0.0;
		if ( grainStr > 0.0001 ) {
			float gLuma = dot( s, vec3( 0.2126, 0.7152, 0.0722 ) );
			float gWeight = smoothstep( 0.02, 0.12, gLuma ) * ( 1.0 - smoothstep( 0.50, 0.78, gLuma ) );
			if ( gWeight > 0.0001 ) {
				ivec2 pix = ivec2( gl_FragCoord.xy );
				uint fSeed = uint( max( push.filmC.y, 0.0 ) );
				float fineL = filmTriNoise( pix, fSeed, 1u );
				float clusL = filmTriNoise( pix >> 1, fSeed, 2u );
				float lumaN = fineL * 0.65 + clusL * 0.35;
				vec3 chromaN = vec3(
					filmTriNoise( pix >> 1, fSeed, 3u ),
					filmTriNoise( pix >> 1, fSeed, 4u ),
					filmTriNoise( pix >> 1, fSeed, 5u )
				);
				vec3 grainVec = vec3( lumaN ) * 0.85 + chromaN * 0.15;
				s = clamp( s + grainVec * ( 0.052 * grainStr * gWeight ), 0.0, 1.0 );
			}
		}

		// 6. ENG-59: Ordered Bayer 4x4 / anti-banding dithering matching dffx ladder
		//    (1 = subtle 8-bit anti-banding [DF3], 2 = Bayer 7-bit [DF2], 3 = Bayer 6-bit [DF1]).
		if ( ditherMode == 1 ) {
			ivec2 pix = ivec2( gl_FragCoord.xy );
			float tn = filmTriNoise( pix, 0u, 9u );
			s = clamp( s + vec3( tn * ( 0.55 / 255.0 ) ), 0.0, 1.0 );
		} else if ( ditherMode >= 2 ) {
			float levels = ( ditherMode >= 3 ) ? 47.0 : 95.0;
			float bayer = filmBayer4x4( ivec2( gl_FragCoord.xy ) ) - 0.5;
			s = clamp( floor( s * levels + bayer + 0.5 ) / levels, 0.0, 1.0 );
		}

		base = filmSrgbToLinear( s );
	}

	// MIG-07: LA Goggles post-process amber night-vision grade (runs before 2D HUD).
	if ( push.tonemap.y > 0.5 ) {
		float luma = dot( base, vec3( 0.2126, 0.7152, 0.0722 ) );
		float energy = max( base.r, max( luma, max( base.g, base.b ) * 0.65 ) );
		float darkLift = 0.06 * smoothstep( 0.25, 0.0, energy );
		float rOut = clamp( energy + darkLift, 0.0, 1.0 );
		float flicker = 0.012 * sin( push.tonemap.z * 19.0 );
		base = vec3(
			rOut,
			min( base.g + darkLift * 0.56, rOut * ( 0.560 + flicker ) ),
			min( base.b + darkLift * 0.093, rOut * 0.093 )
		);
	}

	out_color = vec4( base, 1.0 );
}
