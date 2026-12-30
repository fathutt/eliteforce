#ifndef SHADER_PBR_GLSL
#define SHADER_PBR_GLSL

#if defined(PER_PIXEL_LIGHTING)
	float WrapLambert( in float NL, in float w )
	{
		return clamp((NL + w) / pow(1.0 + w, 2.0), 0.0, 1.0);
	}

	vec3 Diffuse_Lambert(in vec3 DiffuseColor)
	{
		return DiffuseColor * (1.0 / M_PI);
	}

	float Pow5( in float x )
	{
		float x2 = x * x;
		return x2 * x2 * x;
	}

	// Disney 2012 Burley diffuse BRDF (PBR-09).
	// Energy-conserving retro-reflection on rough grazing surfaces; reduces to
	// Lambert at normal incidence. LH == VH for half-vector H = normalize(L + E).
	// Uses Pow5(max(1 - x, 0)) rather than pow() because NE = abs(dot(N,E)) + 1e-5
	// exceeds 1.0 when facing the camera directly, making pow(negative, 5.0) = NaN.
	vec3 Diffuse_Burley( in vec3 DiffuseColor, in float Roughness, in float NoV, in float NoL, in float VoH )
	{
		float FD90 = 0.5 + 2.0 * VoH * VoH * Roughness;
		float FdV = 1.0 + (FD90 - 1.0) * Pow5( max( 1.0 - NoV, 0.0 ) );
		float FdL = 1.0 + (FD90 - 1.0) * Pow5( max( 1.0 - NoL, 0.0 ) );
		return DiffuseColor * ( (1.0 / M_PI) * FdV * FdL );
	}

	// GEO-03: Parallax Occlusion Mapping (Steep Parallax + linear refinement)
	// reading height from normal_texture.r (PHYS_NORMALHEIGHT swizzle: A -> R).
	// Early-outs at zero cost whenever normalScale.w == 0 or no normal map is bound.
	vec2 CalcParallaxUV( in vec2 uv, in vec3 viewDirWS, in vec3 vertexNormal, in vec4 vertexTangent )
	{
		float depthScale = u_global.normalScale.w;
		if ( normal_texture_set <= -1 || depthScale <= 0.0 ) {
			return uv;
		}

		vec3 E = normalize( viewDirWS );
		vec3 N = normalize( vertexNormal );
		vec3 T = normalize( vertexTangent.xyz );
		vec3 B = vertexTangent.w * cross( N, T );

		float NdotE = abs( dot( N, E ) );
		vec3 Vts = vec3( dot( E, T ), dot( E, B ), max( NdotE, 0.20 ) );

		vec2 dUVdx = dFdx( uv );
		vec2 dUVdy = dFdy( uv );

		float numLayers = mix( 14.0, 6.0, clamp( NdotE, 0.0, 1.0 ) );
		float layerDepth = 1.0 / numLayers;
		vec2 P = ( Vts.xy / Vts.z ) * clamp( depthScale, 0.0, 0.15 );
		vec2 deltaUV = P * layerDepth;

		vec2 curUV = uv + P * u_global.normalScale.z;
		float curLayerDepth = 0.0;
		float curHeight = 1.0 - textureGrad( normal_texture, curUV, dUVdx, dUVdy ).r;

		for ( int i = 0; i < 14; ++i ) {
			if ( curLayerDepth >= curHeight ) {
				break;
			}
			curUV -= deltaUV;
			curHeight = 1.0 - textureGrad( normal_texture, curUV, dUVdx, dUVdy ).r;
			curLayerDepth += layerDepth;
		}

		vec2 prevUV = curUV + deltaUV;
		float afterDepth = curHeight - curLayerDepth;
		float beforeDepth = ( 1.0 - textureGrad( normal_texture, prevUV, dUVdx, dUVdy ).r ) - curLayerDepth + layerDepth;
		float weight = clamp( afterDepth / max( afterDepth - beforeDepth, 1e-4 ), 0.0, 1.0 );

		return mix( curUV, prevUV, weight );
	}

	vec3 CalcNormal( in vec3 vertexNormal, in vec4 vertexTangent, in vec2 frag_tex_coord )
	{
		vec3 N = normalize( vertexNormal );
		if ( normal_texture_set > -1 ) {
			vec3 T = normalize( vertexTangent.xyz );
			vec3 biTangent = vertexTangent.w * cross( N, T );
			vec3 n = texture( normal_texture, frag_tex_coord ).agb - vec3( 0.5 );

			n.xy *= u_global.normalScale.xy;
			n.z = sqrt( clamp( ( 0.25 - n.x * n.x ) - n.y * n.y, 0.0, 1.0 ) );
			n = n.x * T + n.y * biTangent + n.z * N;

			return normalize( n );
		}

		return N;
	}

	vec3 CalcDiffuse( in vec3 diffuse, in float NE, in float NL,
		in float LH, in float roughness )
	{
		return Diffuse_Burley( diffuse, roughness, NE, NL, LH );
	}

	// PBR-12 / RND-01: dual-lobe warm dermal wrap-diffuse + backlit translucency
	// for close-up skin & foliage across both baked and GPU dynamic lights.
	vec3 CalcSubsurface( in vec3 diffuse, in vec3 N, in vec3 L, in vec3 E )
	{
		float strength = u_global.sssParams.w;
		if ( strength <= 0.0 ) {
			return vec3( 0.0 );
		}
		float rawNL = dot( N, L );
		float clampedNL = max( rawNL, 0.0 );
		float narrowWrap = max( WrapLambert( rawNL, 0.35 ) - clampedNL, 0.0 );
		float wideWrap   = max( WrapLambert( rawNL, 0.78 ) - clampedNL, 0.0 );
		vec3 wideTint = mix( u_global.sssParams.rgb, u_global.sssParams.rgb * vec3( 1.0, 0.62, 0.42 ), 0.45 );
		float backLight = pow( clamp( dot( E, -L ), 0.0, 1.0 ), 3.0 ) * 0.42 * ( 1.0 - clampedNL * 0.55 );
		vec3 wrapScatter = u_global.sssParams.rgb * ( narrowWrap * 0.65 ) + wideTint * ( wideWrap * 0.45 );
		return diffuse * ( wrapScatter + u_global.sssParams.rgb * backLight ) * ( strength * ( 1.0 / M_PI ) );
	}

	vec3 F_Schlick( in vec3 SpecularColor, in float VH )
	{
		float Fc = Pow5( max( 1.0 - VH, 0.0 ) );
		return clamp(50.0 * SpecularColor.g, 0.0, 1.0) * Fc + (1 - Fc) * SpecularColor; //hacky way to decide if reflectivity is too low (< 2%)
	}

	float D_GGX( in float NH, in float a )
	{
		float a2 = a * a;
		float d = (NH * a2 - NH) * NH + 1;
		return a2 / (M_PI * d * d);
	}

	// Appoximation of joint Smith term for GGX
	// [Heitz 2014, "Understanding the Masking-Shadowing Function in Microfacet-Based BRDFs"]
	float V_SmithJointApprox( in float a, in float NV, in float NL )
	{
		float Vis_SmithV = NL * (NV * (1 - a) + a);
		float Vis_SmithL = NV * (NL * (1 - a) + a);

		// The denominator goes to zero, and the reciprocal of zero is what made
		// every physically-based world surface in this renderer BLACK.
		//
		// NL is zero on any surface facing away from the light, which on a
		// lightmapped world is most of them. Then Vis_SmithV is zero, Vis_SmithL
		// is NV*a, and when the roughness or the view term is small enough that
		// the sum underflows, this returned an infinity. CalcSpecular multiplies
		// it by D and F, and INFINITY TIMES ZERO IS NaN - the same arithmetic
		// that produced the overexposed menu models, one function further down.
		//
		// From there the poison travels: reflectance = Fd + Fs is NaN, the first
		// term of the lighting is NaN, and adding the ambient term to a NaN
		// leaves a NaN, which is written to an unsigned normalised target as
		// zero. Black.
		//
		// Measured on the fixture, and it is worth writing the numbers down
		// because four debug views appeared to contradict each other for a week:
		//
		//   Fd            (81, 81, 81)     the Lambert term, correct
		//   Fs            black            NOT zero - NaN, which writes as black
		//   reflectance   black            81 + NaN
		//   ambient*diff  (185, 63, 63)    the term that should have survived
		//   shaded        black            because NaN + anything is NaN
		//
		// isnan(Fs) confirmed it directly: the squares came back pure red on a
		// probe that painted NaN red, Inf green.
		//
		// The floor is on the denominator rather than on the result because the
		// quantity is a visibility term: at grazing angles it is legitimately
		// large, and clamping the answer would darken cases that are correct.
		return 0.5 / max( Vis_SmithV + Vis_SmithL, 1e-5 );
	}

	// Direct specular GGX with Fdez-Aguera (2019) / Turquin multiscatter
	// energy compensation (PBR-08), matching brdflut.frag (alpha = roughness^2).
	vec3 CalcSpecular( in vec3 specular, in float NH, in float NL,
		in float NE, float LH, in float VH, in float roughness, in float Ess )
	{
		float a = max( roughness * roughness, 0.001 );
		vec3  F = F_Schlick(specular, VH);
		float D = D_GGX(NH, a);
		float V = V_SmithJointApprox(a, NE, NL);
		vec3  energyComp = vec3(1.0) + specular * ( 1.0 / max( Ess, 1e-4 ) - 1.0 );

		return D * F * V * energyComp;
	}

	// P3-1 (ENG-28): bit-exact 32-bit integer 3D value noise for world-space
	// architectural macro variation (zero extra texture bindings, FMA-seam-free).
	float MacroHash31( ivec3 p )
	{
		uvec3 q = uvec3( p ) * uvec3( 1597334673u, 3812015801u, 2798796415u );
		uint h = ( q.x ^ q.y ^ q.z ) * 1597334673u;
		h ^= h >> 15u;
		h *= 2246822519u;
		h ^= h >> 13u;
		return float( h >> 8u ) * ( 1.0 / 16777216.0 );
	}

	float MacroValueNoise3D( vec3 p )
	{
		vec3 fl = floor( p );
		ivec3 i = ivec3( fl );
		vec3 f = p - fl;
		vec3 u = f * f * ( 3.0 - 2.0 * f );

		float n000 = MacroHash31( i + ivec3( 0, 0, 0 ) );
		float n100 = MacroHash31( i + ivec3( 1, 0, 0 ) );
		float n010 = MacroHash31( i + ivec3( 0, 1, 0 ) );
		float n110 = MacroHash31( i + ivec3( 1, 1, 0 ) );
		float n001 = MacroHash31( i + ivec3( 0, 0, 1 ) );
		float n101 = MacroHash31( i + ivec3( 1, 0, 1 ) );
		float n011 = MacroHash31( i + ivec3( 0, 1, 1 ) );
		float n111 = MacroHash31( i + ivec3( 1, 1, 1 ) );

		float nx00 = mix( n000, n100, u.x );
		float nx10 = mix( n010, n110, u.x );
		float nx01 = mix( n001, n101, u.x );
		float nx11 = mix( n011, n111, u.x );
		float nxy0 = mix( nx00, nx10, u.y );
		float nxy1 = mix( nx01, nx11, u.y );
		return mix( nxy0, nxy1, u.z );
	}

	// ENG-65: Octahedral decode for GTAO world-space bent normals (Cigolle 2014).
	vec3 OctDecodeNormal( vec2 f )
	{
		vec3 n = vec3( f.x, f.y, 1.0 - abs( f.x ) - abs( f.y ) );
		float t = max( -n.z, 0.0 );
		n.x += ( n.x >= 0.0 ) ? -t : t;
		n.y += ( n.y >= 0.0 ) ? -t : t;
		return normalize( n );
	}

	// ENG-65: Lagarde & de Rousiers (2014) rough-aware specular occlusion
	// modulated by Jimenez (2016) bent-normal reflection visibility cone.
	// Exact identity (1.0) on unoccluded surfaces (AO == 1.0).
	float ComputeSpecularOcclusion( float NE, float AO, float roughness, vec3 R_world, vec3 bentN )
	{
		float cAo = clamp( AO, 0.0, 1.0 );
		float cR  = clamp( roughness, 0.04, 1.0 );
		float lagarde = clamp( pow( max( NE + cAo, 1e-5 ), exp2( -16.0 * cR - 1.0 ) ) - 1.0 + cAo, 0.0, 1.0 );
		float bentVis = clamp( dot( R_world, bentN ) * 0.5 + 0.5, 0.0, 1.0 );
		float coneTight = mix( 1.0, smoothstep( 0.15, 0.72, bentVis ), ( 1.0 - cAo ) * ( 1.0 - cR * 0.65 ) );
		return clamp( lagarde * coneTight, 0.0, 1.0 );
	}

	// RND-01: Local-room sphere parallax correction for IBL reflections.
	vec3 ParallaxCorrectCubemapDir( in vec3 worldPos, in vec3 R, in vec4 probeSphere )
	{
		float rad = probeSphere.w;
		if ( rad <= 0.5 ) {
			return R;
		}
		vec3 p = worldPos - probeSphere.xyz;
		float b = dot( p, R );
		float c = dot( p, p ) - rad * rad;
		float disc = b * b - c;
		if ( disc < 0.0 ) {
			return R;
		}
		float t = -b + sqrt( disc );
		if ( t <= 0.0 ) {
			return R;
		}
		vec3 hit = p + R * t;
		float len = length( hit );
		return ( len > 1e-4 ) ? ( hit / len ) : R;
	}

	// Specular + multiscatter IBL (Fdez-Aguera 2019, PBR-08) and diffuse
	// irradiance sampling (IBL-01) with GTAO Bent Normals & Specular Occlusion (ENG-65)
	// plus per-room sphere parallax correction (RND-01).
	void CalcIBLContribution(
		in float roughness, in vec3 worldPos, in vec3 N, in vec3 bentN, in vec3 E, in float NE,
		in vec3 diffuse, in vec3 specular, in vec2 dfg, in float AO,
		in bool useDiffuseIBL, in vec3 gridAmbient,
		out vec3 outSpecIBL, out vec3 outDiffAmbient )
	{
		vec3 R_world = reflect( -E, N );
		// Keep mirror reflections crisp along R_world while gently steering wide
		// glossy lobes toward the unoccluded bent normal in occluded crevices.
		float lobeBend = roughness * roughness * ( 1.0 - clamp( AO, 0.0, 1.0 ) ) * 0.65;
		vec3 R_sample = normalize( mix( R_world, bentN, lobeBend ) );
		R_sample = ParallaxCorrectCubemapDir( worldPos, R_sample, u_global.cubemapParallax );
		vec3 R = vec3( R_sample.x, -R_sample.y, R_sample.z );
		vec3 N_cube = vec3( bentN.x, -bentN.y, bentN.z );

		vec3 prefilteredColor = textureLod( env_texture, R, roughness * 6.0 ).rgb;
		vec3 irradianceColor  = texture( irradiance_texture, N_cube ).rgb;

		// P3-2 (ENG-28): attenuate grazing IBL Fresnel for ultra-matte porous dielectrics
		// (F0 < 0.02, matching F_Schlick above; f90 == 1.0 for all F0 >= 0.02 materials).
		float f90    = clamp( 50.0 * specular.g, 0.0, 1.0 );
		vec3  FssEss = specular * dfg.x + f90 * dfg.y;
		float Ess    = dfg.x + dfg.y;
		float Ems    = max( 1.0 - Ess, 0.0 );
		vec3  Favg   = specular + ( vec3(1.0) - specular ) / 21.0;
		vec3  Fms    = FssEss * Favg / max( vec3(1.0) - Ems * Favg, vec3(1e-4) );
		vec3  FmsEms = Fms * Ems;

		float irradLuma = dot( irradianceColor, vec3( 0.2126, 0.7152, 0.0722 ) );
		vec3 msEnv = ( irradLuma > 1e-5 )
			? irradianceColor
			: textureLod( env_texture, N_cube, 6.0 ).rgb;

		float specAO = ComputeSpecularOcclusion( NE, AO, roughness, R_world, bentN );

		vec3 kD = diffuse * max( vec3(1.0) - FssEss - FmsEms, vec3(0.0) );
		if ( useDiffuseIBL ) {
			// Dynamic entities use local lightgrid RGB directly so characters in warm
			// torch-lit interiors stay in the room's colour space instead of inheriting
			// the outdoor sky cubemap tint; scale specular IBL by local lightgrid
			// luminance so indoor armour does not reflect bright outdoor sky.
			float gridLuma = dot( gridAmbient, vec3( 0.2126, 0.7152, 0.0722 ) );
			float specScale = ( irradLuma > 1e-5 )
				? clamp( gridLuma / irradLuma, 0.0, 1.5 )
				: clamp( gridLuma * 2.0, 0.0, 1.0 );
			outSpecIBL = ( prefilteredColor * FssEss + msEnv * FmsEms ) * specScale * specAO;
			outDiffAmbient = kD * gridAmbient * AO;
		} else {
			// World lightmapped surfaces: modulate specular IBL by local lightmap
			// luminance; local room probes (cubemapParallax.w > 0.5) keep a stronger
			// metallic floor so indoor bulkheads reflect local room fixtures crisply.
			float minWorldSpec = ( u_global.cubemapParallax.w > 0.5 ) ? 0.24 : 0.10;
			float gridLuma = dot( gridAmbient, vec3( 0.2126, 0.7152, 0.0722 ) );
			float specScale = ( irradLuma > 1e-5 )
				? clamp( gridLuma / irradLuma, minWorldSpec, 1.5 )
				: clamp( gridLuma * 2.0, minWorldSpec, 1.0 );
			outSpecIBL = ( prefilteredColor * FssEss + msEnv * FmsEms ) * specScale * specAO;
			outDiffAmbient = gridAmbient * diffuse * AO;
		}
	}

	#ifdef VK_DLIGHT_GPU

		#include "cookie.glsl"

		vec3 CalcDynamicLightContribution(
			in float roughness,
			in vec3 N,
			in vec3 E,
			in vec3 viewOrigin,
			in vec3 viewDir,
			in float NE,
			in vec3 diffuse,
			in vec3 specular,
			in vec3 vertexNormal,
			in float Ess )
		{
			vec3 outColor = vec3(0.0);
			vec3 position = viewOrigin - viewDir;

			// THE SUN, WHICH IS THE SAME ARITHMETIC WITH TWO TERMS TAKEN OUT.
			//
			// A light at infinity has no origin and no falloff, so the two
			// things the loop below spends most of its lines on - the distance
			// and the attenuation - simply are not there. What is left is the
			// direction, the BRDF and NdotL.
			//
			// Outside the loop and not an entry in it, because every entry is an
			// origin and a radius and the loop early-outs on distance: a sun
			// smuggled in as an entry would have to be excused from both tests,
			// in four places, and each of those is a place to get it wrong.
			//
			// BEFORE THE LOOP AND NOT AFTER IT, AND THAT IS NOT A PREFERENCE.
			//
			// This block sat after the loop for one commit and it crashed the
			// bench: SIGSEGV inside JIT-generated code on lavapipe's rasteriser
			// thread, every time, on the one lane that runs at four samples per
			// pixel. Four experiments narrowed it, and the answer is not any of
			// the things it looked like:
			//
			//   the sun switched off      still crashed - the branch is not taken
			//   CalcSpecular removed      still crashed - it is not the size
			//   old UBO members only      still crashed - it is not the layout
			//   the block moved up here   green
			//
			// spirv-val passes all 758 modules this build produces, so what is
			// being handed to the driver is well-formed; what miscompiles is a
			// conditional block placed after a dynamic loop that carries
			// "continue", in the multisampled fragment path of a software
			// rasteriser. Two additions into the same accumulator commute, so
			// moving one above the other changes no pixel - which is exactly
			// why this is an acceptable thing to do about a defect in somebody
			// else's compiler.
			//
			// Do not tidy it back down. smokemsaa is the check, and it has been
			// seen to fail: it is what found this.
			//
			// The multiply by pi is the same one the loop does and for the same
			// reason: this BRDF is normalised, so every light feeding it has to
			// be in the same units as the static light gen_frag multiplies by pi.
			//
			// THE SHADOW IS INSIDE, and it was not there for two commits. Until
			// it was, this lit the inside of a building through its roof.
			//
			// r_sunLightWorld stays a MULTIPLIER rather than becoming a switch
			// even now, because what this adds is on top of the shadows q3map2
			// already baked into the lightmap - two accounts of the same sun,
			// one static and one that moves with the geometry, and the map's
			// author balanced the first.
			if ( u_lights.sunDirection.w > 0.0 )
			{
				vec3  L  = normalize( u_lights.sunDirection.xyz );
				vec3  H  = normalize( L + E );
				float NL = clamp( dot( N, L ), 0.0, 1.0 );
				float LH = clamp( dot( L, H ), 0.0, 1.0 );
				float NH = clamp( dot( N, H ), 0.0, 1.0 );
				float VH = clamp( dot( E, H ), 0.0, 1.0 );

				// Light color is multiplied by M_PI below to cancel the 1/M_PI in
				// Diffuse_Burley; divide CalcSpecular by M_PI so specular is not
				// boosted 3.14x (matches gen_frag.tmpl).
				vec3 reflectance = CalcDiffuse( diffuse, NE, NL, LH, roughness )
					+ CalcSpecular( specular, NH, NL, NE, LH, VH, roughness, Ess ) * ( 1.0 / M_PI );

				// AND WHETHER ANYTHING IS BETWEEN HERE AND THE SUN.
				//
				// Off the surface along its own geometric normal first, exactly
				// as the lamp path does and for exactly the same reason: a point
				// compared against a depth map of itself loses half the
				// argument. The normal is the geometric one and not the mapped
				// one, because what is being stepped away from is the geometry.
				float sunShade = 1.0;

				if ( u_lights.sunShadow.x > 0.0 ) {
					vec3 at = position + vertexNormal * u_lights.shadowOffset.x;

					sunShade = sunShadowFactorAt( shadow_atlas, at,
						u_lights.sunCascade, u_lights.sunCascadeBias,
						int( u_lights.sunShadow.y ),
						u_lights.sunShadow.x - 1.0,
						u_lights.shadowAtlas.w, u_lights.shadowAtlas.xy,
						u_lights.shadowAtlas.z );
				}

				outColor += ( u_lights.sunColor.rgb * M_PI * reflectance * NL
					+ u_lights.sunColor.rgb * M_PI * CalcSubsurface( diffuse, N, L, E ) ) * sunShade;
			}

			// PBR-59: 256-bit clustered light bitmask in std430 SSBO.
			// Compute cluster index once outside the loop (see lavapipe MSAA note
			// above), then iterate only set bits via findLSB() so empty clusters
			// execute zero light iterations.
			int clusterIdx = clusterIndexAt( position,
				u_camera.worldViewProjection, u_lights.cluster );
			uint numLights = min( u_lights.num_lights, uint( CLUSTER_MAX_LIGHTS_MASK ) );
			int numWords = int( ( numLights + 31u ) >> 5 );

			for ( int w = 0; w < numWords; w++ )
			{
				uint bits = clusterMaskWord( clusterIdx, w );
				if ( w == numWords - 1 ) {
					uint rem = numLights & 31u;
					if ( rem != 0u ) {
						bits &= ( 1u << rem ) - 1u;
					}
				}

				int baseIdx = w << 5;
				while ( bits != 0u )
				{
					int bit = findLSB( bits );
					bits &= bits - 1u;
					int i = baseIdx + bit;

					vkUniformLightEntry_t light = u_lights.light[i];

					vec3  L  = light.origin.xyz - position;
					float sqrLightDist = dot(L, L);

					// sunny, skip if light is out of radius
					float radiusSqr = light.radius * light.radius;
					if (sqrLightDist > radiusSqr) {
						continue;
					}

					// THE SHARED CURVE, and it used to be a formula written here
					// that gave exactly one at every point nearer than 0.577 of the
					// radius - a lamp reaching a thousand units at full strength
					// over the first six hundred of them, which is half of "flat
					// and burnt out". See common/attenuation.glsl.
					float attenuation = lightFalloff( sqrLightDist, radiusSqr,
						u_lights.dlight.x );

					// sunny, skip lights with negligible intensity
					if (attenuation < 0.001) {
						continue;
					}

					L /= sqrt(sqrLightDist);

					float cookie = CalcLightCookieFactor( -L, light.cookieDir, light.cookieRight, light.cookieParams );
					if ( cookie <= 0.001 ) {
						continue;
					}

					vec3  H  = normalize(L + E);
					float NL = clamp(dot(N, L), 0.0, 1.0);
					float LH = clamp(dot(L, H), 0.0, 1.0);
					float NH = clamp(dot(N, H), 0.0, 1.0);
					float VH = clamp(dot(E, H), 0.0, 1.0);

					// Light color is multiplied by M_PI below to cancel the 1/M_PI in
					// Diffuse_Burley; divide CalcSpecular by M_PI so specular is not
					// boosted 3.14x (matches gen_frag.tmpl).
					vec3 reflectance = CalcDiffuse( diffuse, NE, NL, LH, roughness )
						+ CalcSpecular( specular, NH, NL, NE, LH, VH, roughness, Ess ) * ( 1.0 / M_PI );

					float shadow = 1.0;

					if ( light.shadow.x > 0.0 ) {
						vec3 at = position + vertexNormal * u_lights.shadowOffset.x;

						shadow = shadowFactorAt( shadow_atlas, at - light.origin.xyz,
							light.shadow.x - 1.0, u_lights.shadowAtlas.w,
							u_lights.shadowAtlas.xy, u_lights.shadowAtlas.z,
							light.shadow.w, light.shadow.y, light.shadow.z );
					}

					outColor += light.color * M_PI * ( reflectance * NL + CalcSubsurface( diffuse, N, L, E ) ) * attenuation * shadow * cookie;
				}
			}

			return outColor;
		}
	#endif
#endif

#endif