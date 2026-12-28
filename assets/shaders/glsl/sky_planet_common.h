// ENG-57 / SKY-15: Shared procedural orbital planet, detached cloud shell with
// surface shadow projection, two-layer Rayleigh/Mie atmosphere & exterior halo,
// and planetary ring solver. Included by both skyorbital.frag (deep space) and
// skycube.frag (ground-level skybox overlay with daytime aerial blending).

#ifndef SKY_PLANET_COMMON_H
#define SKY_PLANET_COMMON_H

// Bit-exact 3D integer hashes avoid floating-point fract() 1-ULP wrap seams under GPU FMA.
uint skyPlanetMix( uvec3 q ) {
	q = q * uvec3( 1597334673u, 3812015801u, 2798796415u );
	uint h = ( q.x ^ q.y ^ q.z ) * 1597334673u;
	h ^= h >> 15u;
	h *= 2246822519u;
	h ^= h >> 13u;
	return h;
}

float skyPlanetHash31( ivec3 p ) {
	uint h = skyPlanetMix( uvec3( p ) );
	return float( h >> 8u ) * ( 1.0 / 16777216.0 );
}

vec3 skyPlanetHash33( ivec3 p ) {
	uvec3 u = uvec3( p );
	uint h1 = skyPlanetMix( u );
	uint h2 = skyPlanetMix( u ^ uvec3( 0x9E3779B9u, 0x85EBCA6Bu, 0xC2B2AE35u ) );
	uint h3 = skyPlanetMix( u ^ uvec3( 0x27D4EB2Du, 0x165667B1u, 0x94D049BBu ) );
	return vec3( h1 >> 8u, h2 >> 8u, h3 >> 8u ) * ( 1.0 / 16777216.0 );
}

float skyPlanetNoise3D( vec3 p ) {
	vec3 fl = floor( p );
	ivec3 i = ivec3( fl );
	vec3 f = p - fl;
	vec3 u = f * f * ( 3.0 - 2.0 * f );

	float n000 = skyPlanetHash31( i + ivec3( 0, 0, 0 ) );
	float n100 = skyPlanetHash31( i + ivec3( 1, 0, 0 ) );
	float n010 = skyPlanetHash31( i + ivec3( 0, 1, 0 ) );
	float n110 = skyPlanetHash31( i + ivec3( 1, 1, 0 ) );
	float n001 = skyPlanetHash31( i + ivec3( 0, 0, 1 ) );
	float n101 = skyPlanetHash31( i + ivec3( 1, 0, 1 ) );
	float n011 = skyPlanetHash31( i + ivec3( 0, 1, 1 ) );
	float n111 = skyPlanetHash31( i + ivec3( 1, 1, 1 ) );

	float nx00 = mix( n000, n100, u.x );
	float nx10 = mix( n010, n110, u.x );
	float nx01 = mix( n001, n101, u.x );
	float nx11 = mix( n011, n111, u.x );
	float nxy0 = mix( nx00, nx10, u.y );
	float nxy1 = mix( nx01, nx11, u.y );
	return mix( nxy0, nxy1, u.z );
}

float skyPlanetFbm3D( vec3 p ) {
	float v = 0.0;
	float amp = 0.5;
	for ( int i = 0; i < 5; ++i ) {
		v += amp * skyPlanetNoise3D( p );
		p = p * 2.04 + vec3( 13.7, 7.1, 19.3 );
		amp *= 0.5;
	}
	return v;
}

bool skyPlanetSolveRaySphere( vec3 origin, vec3 dir, vec3 center, float radius, out float tNear, out float tFar ) {
	vec3 oc = origin - center;
	float b = dot( oc, dir );
	float c = dot( oc, oc ) - radius * radius;
	float disc = b * b - c;
	if ( disc < 0.0 ) {
		tNear = 0.0;
		tFar = 0.0;
		return false;
	}
	float sq = sqrt( disc );
	tNear = -b - sq;
	tFar = -b + sq;
	return tFar > 0.0;
}

vec3 skyPlanetRotateZ( vec3 v, float angle ) {
	float cs = cos( angle );
	float sn = sin( angle );
	return vec3( v.x * cs - v.y * sn, v.x * sn + v.y * cs, v.z );
}

// Detached planetary cloud field (zonal wind swirl + fine wispy turbulence).
float skyPlanetEvalCloudDensity( vec3 nCloud, float cloudCov, float style ) {
	if ( cloudCov <= 0.005 ) {
		return 0.0;
	}
	// Slight zonal wind shear stretches clouds naturally along latitude bands.
	vec3 swirl = vec3(
		skyPlanetFbm3D( nCloud * 2.6 + vec3( 1.9, -2.3, 0.8 ) ) - 0.5,
		skyPlanetFbm3D( nCloud * 2.6 + vec3( -3.1, 1.4, 2.7 ) ) - 0.5,
		0.0 );
	vec3 samplePos = nCloud * vec3( 4.6, 4.6, ( style < 0.5 ) ? 8.2 : 5.4 ) + swirl * 0.95;
	float cMacro = skyPlanetFbm3D( samplePos + vec3( 5.0 ) );
	float cFine  = skyPlanetNoise3D( samplePos * 2.7 + vec3( -4.1, 7.3, 2.2 ) );
	float cn = cMacro * 0.78 + cFine * 0.22;
	float lo = 1.0 - cloudCov * 0.88;
	float hi = 1.0 - cloudCov * 0.22;
	return smoothstep( lo, max( hi, lo + 0.06 ), cn );
}

vec4 skyPlanetEvalRingHit( vec3 dir, vec3 center, vec3 sunDir, vec3 sunColor, vec3 atmoTint, out float tRing ) {
	tRing = 1e9;
	vec3 ringN = u_global.skyOrbitalRing.xyz;
	float outerR = u_global.skyOrbitalRing.w;
	float innerR = u_global.skyOrbitalExtra.x;
	if ( dot( ringN, ringN ) < 0.25 || outerR <= innerR + 0.01 ) {
		return vec4( 0.0 );
	}
	ringN = normalize( ringN );
	float denom = dot( dir, ringN );
	if ( abs( denom ) < 1e-5 ) {
		return vec4( 0.0 );
	}
	float t = dot( center, ringN ) / denom;
	if ( t <= 0.0 ) {
		return vec4( 0.0 );
	}
	vec3 hit = dir * t - center;
	float r = length( hit );
	if ( r < innerR || r > outerR ) {
		return vec4( 0.0 );
	}
	tRing = t;
	float radial = ( r - innerR ) / ( outerR - innerR );
	float edgeFade = smoothstep( 0.0, 0.08, radial ) * smoothstep( 1.0, 0.88, radial );
	float bands = 0.55 + 0.45 * sin( radial * 52.0 ) * cos( radial * 19.0 + 0.7 );
	float gap = smoothstep( 0.025, 0.06, abs( radial - 0.62 ) );
	float alpha = clamp( edgeFade * ( 0.22 + 0.52 * bands ) * gap, 0.0, 0.85 );

	// Analytical planet shadow cast onto ring plane.
	float s0, s1;
	bool inShadow = skyPlanetSolveRaySphere( dir * t, sunDir, center, 1.0, s0, s1 ) && ( s1 > 0.0 && s0 > -0.001 );
	float shadow = inShadow ? 0.06 : 1.0;

	vec3 ringAlbedo = mix( vec3( 0.68, 0.62, 0.56 ), atmoTint, 0.25 );
	vec3 ringLit = ringAlbedo * sunColor * ( 0.45 * shadow + 0.02 );
	return vec4( ringLit, alpha );
}

// Evaluates the full orbital planet + detached cloud layer + surface cloud shadow +
// two-layer Rayleigh/Mie atmosphere + exterior limb halo + rings onto baseCol.
// When isGroundOverlay is true (skycube.frag), daytime host sky luminance softly
// blends the dark side of the planet into the blue sky (aerial perspective).
vec3 skyPlanetComposite( vec3 baseCol, vec3 dir, vec3 sunDir, vec3 sunColor,
                         bool isGroundOverlay, float hostDayFactor ) {
	vec3 planetCenter = u_global.skyOrbitalPlanet.xyz;
	if ( dot( planetCenter, planetCenter ) <= 1.01 ) {
		return baseCol;
	}

	float atmoRadius = max( u_global.skyOrbitalPlanet.w, 1.015 );
	vec3 atmoColor = max( u_global.skyOrbitalAtmo.rgb, vec3( 0.0 ) );
	float atmoThickness = max( u_global.skyOrbitalAtmo.w, 0.0 );
	vec3 surfA = max( u_global.skyOrbitalSurfA.rgb, vec3( 0.0 ) );
	float style = u_global.skyOrbitalSurfA.w;
	vec3 surfB = max( u_global.skyOrbitalSurfB.rgb, vec3( 0.0 ) );
	float cloudCov = clamp( u_global.skyOrbitalSurfB.w, 0.0, 1.0 );
	vec3 nightGlow = max( u_global.skyOrbitalNight.rgb, vec3( 0.0 ) );
	float spinPhase = u_global.skyOrbitalNight.w;
	float termSoft = clamp( u_global.skyOrbitalExtra.z, 0.02, 0.5 );

	float tP0 = 0.0, tP1 = 0.0;
	bool hitPlanet = skyPlanetSolveRaySphere( vec3( 0.0 ), dir, planetCenter, 1.0, tP0, tP1 )
	              && ( tP0 > 0.0 );

	// Ground overlay gently fades the planet right at the horizon so it never clips
	// harshly against flat horizon haze.
	float overlayFade = isGroundOverlay ? smoothstep( -0.02, 0.14, dir.z ) : 1.0;
	if ( overlayFade <= 0.001 ) {
		return baseCol;
	}

	vec3 col = baseCol;

	// 1. Far half of planetary rings (behind planet).
	float tRing = 1e9;
	vec4 ringSample = skyPlanetEvalRingHit( dir, planetCenter, sunDir, sunColor, atmoColor, tRing );
	if ( ringSample.a > 0.001 && ( !hitPlanet || tRing > tP0 ) ) {
		float ra = ringSample.a * overlayFade * mix( 1.0, 0.65, hostDayFactor );
		col = mix( col, ringSample.rgb + col * ( isGroundOverlay ? hostDayFactor * 0.45 : 0.0 ), ra );
	}

	// 2. Solid planet sphere + detached raised cloud shell (R = 1.016) + interior atmosphere.
	if ( hitPlanet ) {
		vec3 hitP = dir * tP0;
		vec3 N = normalize( hitP - planetCenter );
		vec3 nRot = skyPlanetRotateZ( N, spinPhase );

		vec3 albedo = surfA;
		float oceanSpec = 0.0;

		if ( style < 0.5 ) {
			// Style 0: Gas giant zonal storm bands & turbulent eddies.
			float warp = skyPlanetFbm3D( nRot * 3.2 ) * 0.42 + skyPlanetFbm3D( nRot * 7.5 + vec3( 4.2 ) ) * 0.14;
			float lat = nRot.z * 6.5 + warp * 3.8;
			float band = 0.5 + 0.5 * sin( lat * M_PI );
			float eddy = smoothstep( 0.55, 0.86, skyPlanetFbm3D( nRot * vec3( 4.0, 4.0, 9.0 ) + vec3( warp * 2.0 ) ) );
			albedo = mix( surfB, surfA, band );
			albedo = mix( albedo, surfA * 1.25 + vec3( 0.05 ), eddy * 0.45 );
		} else if ( style < 1.5 ) {
			// Style 1: Terrestrial (ocean + continents + polar caps + ocean specular glint).
			float cont = skyPlanetFbm3D( nRot * 3.4 );
			float landMask = smoothstep( 0.48, 0.56, cont );
			float polarIce = smoothstep( 0.78, 0.92, abs( nRot.z ) + ( cont - 0.5 ) * 0.25 );
			vec3 landCol = mix( surfB, surfB * 1.35 + vec3( 0.10, 0.07, 0.04 ), smoothstep( 0.55, 0.82, cont ) );
			albedo = mix( surfA, landCol, landMask );
			albedo = mix( albedo, vec3( 0.82, 0.86, 0.90 ), polarIce );

			vec3 H = normalize( sunDir - dir );
			float ndh = max( dot( N, H ), 0.0 );
			oceanSpec = ( 1.0 - landMask ) * ( 1.0 - polarIce ) * pow( ndh, 48.0 ) * 0.65;
		} else {
			// Style 2: Arid / rocky / ecumenopolis surface.
			float n1 = skyPlanetFbm3D( nRot * 4.5 );
			float n2 = skyPlanetFbm3D( nRot * 12.0 + vec3( 3.1 ) );
			float ridge = 1.0 - abs( n1 * 2.0 - 1.0 );
			albedo = mix( surfB, surfA, clamp( ridge * 0.75 + n2 * 0.35, 0.0, 1.0 ) );
		}

		// ENG-57: Detached raised cloud shell (R_cloud = 1.016) with independent
		// differential spin and analytical shadow projected onto the surface below.
		const float kCloudRadius = 1.016;
		float cloudAlpha = 0.0;
		float cloudShadow = 1.0;
		float cloudNdl = dot( N, sunDir );
		vec3 cloudTint = ( style < 0.5 )
			? mix( vec3( 0.96, 0.93, 0.88 ), surfA * 1.25 + vec3( 0.18 ), 0.35 )
			: vec3( 0.94, 0.96, 0.99 );
		if ( cloudCov > 0.005 ) {
			float cPhase = spinPhase * 1.24;
			float tC0 = 0.0, tC1 = 0.0;
			if ( skyPlanetSolveRaySphere( vec3( 0.0 ), dir, planetCenter, kCloudRadius, tC0, tC1 ) && tC0 > 0.0 ) {
				vec3 cN = normalize( dir * tC0 - planetCenter );
				cloudNdl = dot( cN, sunDir );
				vec3 cRot = skyPlanetRotateZ( cN, cPhase );
				cloudAlpha = skyPlanetEvalCloudDensity( cRot, cloudCov, style );
				// Thick cloud deck slightly softens specular ocean glint beneath.
				oceanSpec *= ( 1.0 - cloudAlpha * 0.90 );
			}
			// Project surface hit along sunDir up to the cloud shell to cast soft cloud shadows.
			float ndlSurf = dot( N, sunDir );
			if ( ndlSurf > -0.05 ) {
				vec3 shadowDir = normalize( N + sunDir * ( ( kCloudRadius - 1.0 ) / max( ndlSurf, 0.22 ) ) );
				vec3 sRot = skyPlanetRotateZ( shadowDir, cPhase );
				float sDens = skyPlanetEvalCloudDensity( sRot, cloudCov, style );
				cloudShadow = 1.0 - sDens * 0.58 * smoothstep( -0.05, 0.20, ndlSurf );
			}
		}

		// Day/night terminator with warm Rayleigh twilight band.
		float ndl = dot( N, sunDir );
		float dayMask = smoothstep( -termSoft, termSoft + 0.15, ndl );
		float diffuse = max( ndl, 0.0 );
		float twilight = exp( -pow( ndl * 5.8, 2.0 ) ) * clamp( atmoThickness, 0.0, 1.5 );
		vec3 sunsetTint = mix( vec3( 1.0, 0.36, 0.10 ), atmoColor * vec3( 1.25, 0.75, 0.55 ), 0.35 )
		                * ( twilight * 0.34 );

		vec3 surfaceLit = albedo * ( sunColor * ( diffuse * 0.88 * cloudShadow + dayMask * 0.08 )
		                             + sunsetTint * cloudShadow + vec3( 0.008 ) );
		surfaceLit += sunColor * ( oceanSpec * dayMask * cloudShadow );

		// Night-side emissive lights (city clusters / volcanic veins) attenuated by cloud cover.
		if ( dot( nightGlow, nightGlow ) > 1e-5 ) {
			float nightMask = smoothstep( 0.05, -0.25, ndl );
			float cityMacro = smoothstep( 0.42, 0.72, skyPlanetFbm3D( nRot * 6.5 ) );
			float cityMicro = smoothstep( 0.55, 0.85, skyPlanetNoise3D( nRot * 38.0 ) );
			surfaceLit += nightGlow * ( nightMask * cityMacro * ( 0.25 + 0.75 * cityMicro ) * ( 1.0 - cloudAlpha * 0.72 ) );
		}

		// Composite raised cloud deck over lit surface (clouds catch warmer twilight slightly
		// further past the terminator because they sit above the solid horizon).
		if ( cloudAlpha > 0.002 ) {
			float cDay = smoothstep( -termSoft - 0.06, termSoft + 0.12, cloudNdl );
			float cDiff = max( cloudNdl, 0.0 );
			float cTwil = exp( -pow( ( cloudNdl + 0.03 ) * 5.5, 2.0 ) ) * clamp( atmoThickness, 0.0, 1.5 );
			vec3 cloudLit = cloudTint * ( sunColor * ( cDiff * 0.96 + cDay * 0.10 )
			                              + vec3( 1.0, 0.42, 0.16 ) * ( cTwil * 0.32 ) + vec3( 0.008 ) );
			float cloudOp = clamp( cloudAlpha * ( ( style < 0.5 ) ? 0.68 : 0.90 ), 0.0, 0.95 );
			surfaceLit = mix( surfaceLit, cloudLit, cloudOp );
		}

		// Two-layer interior atmosphere: Rayleigh limb scattering + Mie forward glow.
		float ndv = max( dot( N, -dir ), 0.0 );
		float fresnel = pow( 1.0 - ndv, 3.2 );
		float innerHaze = pow( 1.0 - ndv, 1.4 ) * 0.18;
		float sunWrap = smoothstep( -0.38, 0.45, ndl );
		float cosSun = max( dot( dir, sunDir ), 0.0 );
		float mieBoost = 1.0 + pow( cosSun, 5.5 ) * 0.95;
		vec3 atmoRim = atmoColor * ( ( fresnel * 1.65 + innerHaze ) * sunWrap * atmoThickness * mieBoost );

		vec3 planetFinal = surfaceLit + atmoRim;

		if ( isGroundOverlay ) {
			// Aerial perspective: in daytime, host atmosphere sits in front of the orbital
			// planet so its shadowed side dissolves naturally into the blue sky (like the Moon
			// in daytime), while night skies show the full crisp silhouette + terminator.
			float dayFade = clamp( hostDayFactor * 0.88, 0.0, 0.88 );
			vec3 aerialPlanet = baseCol * dayFade + planetFinal * ( 1.0 - dayFade * 0.18 );
			col = mix( col, aerialPlanet, overlayFade );
		} else {
			col = planetFinal;
		}
	}

	// 3. Exterior glowing atmosphere halo shell outside solid planet limb (and
	//    soft detached cloud limb glimpse right at the silhouette edge).
	if ( !hitPlanet && atmoThickness > 0.001 ) {
		float tA0 = 0.0, tA1 = 0.0;
		if ( skyPlanetSolveRaySphere( vec3( 0.0 ), dir, planetCenter, atmoRadius, tA0, tA1 ) ) {
			float tMid = max( 0.5 * ( max( tA0, 0.0 ) + tA1 ), 0.0 );
			vec3 pMid = dir * tMid - planetCenter;
			float dPerp = length( pMid );
			float h = clamp( ( dPerp - 1.0 ) / max( atmoRadius - 1.0, 1e-4 ), 0.0, 1.0 );
			// Dual-exponential limb profile: bright crisp inner scale height + soft outer coronal halo.
			float innerBand = exp( -6.8 * h ) * ( 1.0 - h );
			float outerHalo = exp( -2.4 * h ) * ( 1.0 - h * h ) * 0.42;
			float density = innerBand + outerHalo;

			vec3 limbN = normalize( pMid );
			float ndl = dot( limbN, sunDir );
			float sunWrap = smoothstep( -0.42, 0.42, ndl );
			float cosSun = max( dot( dir, sunDir ), 0.0 );
			float mie = 1.0 + pow( cosSun, 5.0 ) * 1.25;
			float twilRim = exp( -pow( ndl * 4.5, 2.0 ) ) * 0.30;
			vec3 haloTint = mix( atmoColor, vec3( 1.0, 0.48, 0.22 ), twilRim );
			float haloScale = isGroundOverlay ? ( overlayFade * mix( 1.0, 0.62, hostDayFactor ) ) : 1.0;
			col += haloTint * ( density * sunWrap * atmoThickness * mie * 2.15 * haloScale );
		}
	}

	// 4. Near half of planetary rings composited over planet.
	if ( ringSample.a > 0.001 && hitPlanet && tRing <= tP0 ) {
		float ra = ringSample.a * overlayFade * mix( 1.0, 0.72, hostDayFactor );
		col = mix( col, ringSample.rgb + ( isGroundOverlay ? baseCol * hostDayFactor * 0.35 : vec3( 0.0 ) ), ra );
	}

	return col;
}

#endif // SKY_PLANET_COMMON_H
