#ifndef SHADER_COOKIE_GLSL
#define SHADER_COOKIE_GLSL

// Procedural Light Cookie / Gobo attenuation (ENG-34, shared by PBR surface
// lighting in common/pbr.glsl and volumetric light shafts in godrays_march.frag).
// Mirrors df3::light_cookie::EvalCookieCpu() in src/render/vulkan/tr_light_cookie.h.
float CalcLightCookieFactor( vec3 fromLightDir, vec4 cookieDir, vec4 cookieRight, vec4 cookieParams ) {
	int cType = int( cookieDir.w + 0.5 );
	if ( cType <= 0 ) {
		return 1.0;
	}

	vec3 fwd = cookieDir.xyz;
	vec3 rgt = cookieRight.xyz;
	vec3 up  = cross( fwd, rgt );

	float cosAngle = dot( fromLightDir, fwd );
	float outerCos = cookieParams.x;
	float innerCos = cookieParams.y;
	float phase    = cookieParams.z;
	float contrast = clamp( cookieParams.w, 0.0, 1.0 );
	float scale    = cookieRight.w;

	float cone = 1.0;
	float denom = max( abs( cosAngle ) + 0.25, 0.25 );
	if ( outerCos > -1.5 ) {
		cone = smoothstep( outerCos, innerCos, cosAngle );
		if ( cone <= 0.0005 ) {
			return 0.0;
		}
		denom = max( cosAngle, 0.15 );
	}

	vec2 p = vec2( dot( fromLightDir, rgt ), dot( fromLightDir, up ) ) / denom;
	vec2 uv = p * scale;

	float pattern = 1.0;
	if ( cType == 1 ) {
		// Grate: industrial crossed ventilation/floor bars.
		vec2 g = abs( fract( uv ) - 0.5 );
		float barX = smoothstep( 0.34, 0.42, g.x );
		float barY = smoothstep( 0.34, 0.42, g.y );
		pattern = ( 1.0 - barX ) * ( 1.0 - barY );
	} else if ( cType == 2 ) {
		// Blinds: horizontal architectural louvers.
		float gy = abs( fract( uv.y + phase * 0.05 ) - 0.5 );
		pattern = 1.0 - smoothstep( 0.26, 0.36, gy );
	} else if ( cType == 3 ) {
		// Fan: 4-blade rotating exhaust turbine + central hub + outer duct.
		float rad = length( p ) * ( scale * 0.45 );
		float ang = atan( p.y, p.x ) + phase;
		float blades = smoothstep( -0.15, 0.20, sin( ang * 4.0 ) );
		float hub    = smoothstep( 0.16, 0.24, rad );
		float duct   = 1.0 - smoothstep( 0.88, 1.02, rad );
		pattern = blades * hub * duct;
	} else if ( cType == 4 ) {
		// Caustics: animated dual-layer water caustic filaments.
		float w1 = sin( uv.x * 2.1 + phase + cos( uv.y * 1.9 - phase * 0.7 ) );
		float w2 = sin( uv.y * 2.4 - phase * 0.85 + cos( ( uv.x - uv.y ) * 1.7 + phase * 0.55 ) );
		float ridge = clamp( 1.0 - abs( 0.5 * ( w1 + w2 ) ), 0.0, 1.0 );
		float caustic = ridge * ridge * ridge;
		return cone * mix( 1.0, 0.40 + 1.15 * caustic, contrast );
	} else if ( cType == 5 ) {
		// Imperial: slotted wall light panels with horizontal ribs.
		float cx = abs( fract( uv.x * 1.35 ) - 0.5 );
		float cy = abs( fract( uv.y * 0.55 ) - 0.5 );
		float slitX = 1.0 - smoothstep( 0.18, 0.28, cx );
		float slitY = 1.0 - smoothstep( 0.34, 0.43, cy );
		pattern = slitX * slitY;
	} else if ( cType == 6 ) {
		// Spot: soft theatrical spotlight / flashlight beam.
		float r2 = dot( p, p );
		float beam = 1.0 - smoothstep( 0.10, 0.85, r2 * ( scale * 0.35 ) );
		float ring = 0.90 + 0.10 * cos( sqrt( r2 ) * scale * 3.0 );
		pattern = beam * ring;
	}

	return cone * mix( 1.0, pattern, contrast );
}

#endif
