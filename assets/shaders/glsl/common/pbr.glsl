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
		if ( normal_texture_set > -1 ) {
			vec3 biTangent = vertexTangent.w * cross(vertexNormal, vertexTangent.xyz);
			vec3 n = texture(normal_texture, frag_tex_coord).agb - vec3(0.5);

			n.xy *= u_global.normalScale.xy;
			n.z = sqrt(clamp((0.25 - n.x * n.x) - n.y * n.y, 0.0, 1.0));
			n = n.x * vertexTangent.xyz + n.y * biTangent + n.z * vertexNormal;

			return normalize(n);
		}
	
		else
			return normalize(vertexNormal);
	}

	vec3 CalcDiffuse( in vec3 diffuse, in float NE, in float NL,
		in float LH, in float roughness )
	{
		return Diffuse_Burley( diffuse, roughness, NE, NL, LH );
	}

	// PBR-12 / PBR-56: per-pixel wrap-diffuse + backlit translucency for skin & foliage.
	// Uses WrapLambert() across the shadow terminator and adds view-aligned backlit scatter.
	vec3 CalcSubsurface( in vec3 diffuse, in vec3 N, in vec3 L, in vec3 E )
	{
		float strength = u_global.sssParams.w;
		if ( strength <= 0.0 ) {
			return vec3( 0.0 );
		}
		float rawNL = dot( N, L );
		float wrap = WrapLambert( rawNL, 0.55 );
		float wrapExtra = max( wrap - max( rawNL, 0.0 ), 0.0 );
		float backLight = pow( clamp( dot( E, -L ), 0.0, 1.0 ), 3.0 ) * 0.45 * ( 1.0 - max( rawNL, 0.0 ) * 0.5 );
		return diffuse * u_global.sssParams.rgb * ( ( wrapExtra + backLight ) * strength * ( 1.0 / M_PI ) );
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

	// Specular + multiscatter IBL (Fdez-Aguera 2019, PBR-08) and diffuse
	// irradiance sampling (IBL-01). When irradiance is non-zero and requested
	// (dynamic USE_LIGHT_VECTOR entities), modulates directional irradiance by
	// local lightgrid luminance so characters in shadows stay dark without
	// double-counting baked ambient GI.
	void CalcIBLContribution(
		in float roughness, in vec3 N, in vec3 E, in float NE,
		in vec3 diffuse, in vec3 specular, in vec2 dfg, in float AO,
		in bool useDiffuseIBL, in vec3 gridAmbient,
		out vec3 outSpecIBL, out vec3 outDiffAmbient )
	{
		vec3 R = reflect(-E, N);
		R.y *= -1.0f;
		vec3 N_cube = vec3( N.x, -N.y, N.z );

		vec3 prefilteredColor = textureLod( env_texture, R, roughness * 6.0 ).rgb;
		vec3 irradianceColor  = texture( irradiance_texture, N_cube ).rgb;

		vec3  FssEss = specular * dfg.x + dfg.y;
		float Ess    = dfg.x + dfg.y;
		float Ems    = max( 1.0 - Ess, 0.0 );
		vec3  Favg   = specular + ( vec3(1.0) - specular ) / 21.0;
		vec3  Fms    = FssEss * Favg / max( vec3(1.0) - Ems * Favg, vec3(1e-4) );
		vec3  FmsEms = Fms * Ems;

		float irradLuma = dot( irradianceColor, vec3( 0.2126, 0.7152, 0.0722 ) );
		vec3 msEnv = ( irradLuma > 1e-5 )
			? irradianceColor
			: textureLod( env_texture, N_cube, 6.0 ).rgb;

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
			outSpecIBL = ( prefilteredColor * FssEss + msEnv * FmsEms ) * specScale * AO;
			outDiffAmbient = kD * gridAmbient * AO;
		} else {
			// World lightmapped surfaces: modulate specular IBL by local lightmap
			// luminance so a global outdoor sky IBL fallback (SKY-12) does not
			// over-brighten shadowed indoor metal while staying ~1.0 in lit areas
			// and local probes.
			float gridLuma = dot( gridAmbient, vec3( 0.2126, 0.7152, 0.0722 ) );
			float specScale = ( irradLuma > 1e-5 )
				? clamp( gridLuma / irradLuma, 0.10, 1.5 )
				: clamp( gridLuma * 2.0, 0.10, 1.0 );
			outSpecIBL = ( prefilteredColor * FssEss + msEnv * FmsEms ) * specScale * AO;
			outDiffAmbient = gridAmbient * diffuse * AO;
		}
	}

	#ifdef VK_DLIGHT_GPU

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

			// WHICH LIGHTS CAN REACH WHERE THIS FRAGMENT IS STANDING.
			//
			// One word, read once, before the loop: bit i is light[i], and the
			// processor set it if that light's sphere touched this fragment's
			// cluster. All ones when clustering is off, so the loop below is
			// letter for letter the loop that ran before this existed.
			//
			// Read OUTSIDE the loop on purpose. The index depends only on
			// position, so pulling it in would repeat a matrix multiply and a
			// logarithm up to thirty-two times for one answer - and it would
			// put a dynamically indexed fetch inside a dynamic loop, which is
			// the shape that has already miscompiled once on lavapipe.
			uint clusterMask = clusterMaskAt( clusterIndexAt( position,
				u_camera.worldViewProjection, u_lights.cluster ) );

			for ( int i = 0; i < u_lights.num_lights; i++ )
			{
				if ( ( clusterMask & ( 1u << uint( i ) ) ) == 0u ) {
					continue;
				}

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

				// AND WHETHER ANYTHING IS IN THE WAY.
				//
				// The atlas holds a cube per light for as many lights as
				// r_shadowMapLights allows; light.shadow.x is the slot it was
				// written to plus one, and nought there means this light has
				// none - either the map is off, or it was not one of the ones
				// the atlas had room for. A light without a slot is drawn
				// exactly as it was before any of this existed.
				//
				// The direction is from the LIGHT to this point and in world
				// space, which is the space the atlas's six faces are aligned
				// in, so no matrix is needed: the light's origin and the
				// fragment's position are both already there.
				//
				// The same function the one-pass-per-light shader calls, with
				// its own numbers - see common/shadow.glsl for why that
				// arithmetic is shared rather than written twice.
				float shadow = 1.0;

				if ( light.shadow.x > 0.0 ) {
					// OFF THE SURFACE FIRST, along its own normal.
					//
					// A point compared against a depth map of itself loses half
					// the argument: every texel of the map is a step, and the
					// surface crosses it. Moving the sample a few units up the
					// normal puts it clear of its own quantisation without
					// moving the contact point, which is what a depth bias
					// would do instead. Measured with it at zero: two fifths of
					// the lit floor comes back self-shadowed.
					//
					// The geometric normal and not the mapped one: a normal map
					// turns this vector by whatever the texture says, and the
					// thing being stepped away from is the geometry.
					vec3 at = position + vertexNormal * u_lights.shadowOffset.x;

					shadow = shadowFactorAt( shadow_atlas, at - light.origin.xyz,
						light.shadow.x - 1.0, u_lights.shadowAtlas.w,
						u_lights.shadowAtlas.xy, u_lights.shadowAtlas.z,
						light.shadow.w, light.shadow.y, light.shadow.z );
				}

				// TIMES PI, which the static light two hundred lines up already
				// does and this one did not.
				//
				// reflectance carries Diffuse_Lambert, which is albedo over pi:
				// that is the correct BRDF and it means every light feeding it
				// has to be in the same units. gen_frag multiplies the static
				// light by pi for exactly this reason. Without it a dynamic
				// light is a third of the brightness of a static one of the
				// same colour, on the same surface, in the same frame.
				outColor += light.color * M_PI * reflectance * attenuation * NL * shadow;
			}

			return outColor;
		}
	#endif
#endif

#endif