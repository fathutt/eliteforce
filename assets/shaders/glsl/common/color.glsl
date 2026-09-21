#ifndef SHADER_COLOR_GLSL
#define SHADER_COLOR_GLSL

#if defined(SHADER_FRAG) && defined(USE_VBO_MODEL)
	bool needsShading( in int rgbType ) {
		return ( rgbType >= 9 && rgbType != 11 && rgbType != 12 && rgbType != 13 ) ? true : false;
	}

	float CalcLightAttenuation(float point, float normDist)
	{
		// zero light at 1.0, approximating q3 style
		// also don't attenuate directional light
		float attenuation = ( 0.5 * normDist - 1.5 ) * point + 1.0;
		return clamp( attenuation, 0.0, 1.0 );
	}
#endif

#if defined(SHADER_VERT) && defined(USE_VBO_MODEL)
	// THE VERTEX COLOUR OF A MODEL IS WHITE, and it used to be black.
	//
	// vk_compute_colors splits every rgbGen and alphaGen into two numbers,
	// baseColor and vertColor, so that the shader can evaluate
	// vertColor * <the vertex colour> + baseColor and get the same answer the
	// fixed pipeline used to compute on the processor. On the world path the
	// vertex colour is a real attribute, in_color0.
	//
	// On this path it is not. Look at gen_vert.tmpl: under USE_VBO_MODEL the
	// in_color0 input is not declared at all, because neither MD3 nor the
	// Ghoul2 mesh format carries a colour per vertex - there is nothing in the
	// file to bind. The same #if that drops the attribute here is the one that
	// drops it for USE_CL0_IDENT, where the missing colour is IDENTITY: white.
	//
	// The line multiplied vertColor by zero instead, and the comment beside it
	// asked whether that was right. It was not, and it is not a cosmetic
	// difference:
	//
	//   rgbGen vertex        baseColor 0, vertColor identityLight -> BLACK
	//   rgbGen exactVertex   baseColor 0, vertColor 1             -> BLACK
	//   alphaGen vertex      baseColor.a 0, vertColor.a 1         -> ALPHA 0
	//
	// so a model stage written with any of the three came out black, and one
	// written with alphaGen vertex came out with an alpha of zero - invisible
	// through a blend, and discarded outright under an alphaFunc. rgbGen
	// oneMinusVertex went the other way and came out white where it should have
	// been black. This is not a rare corner: r_vbo defaults to 1 in this tree
	// and fans out to all three model paths (vk_init.cpp), so the defect is on
	// by default for everyone.
	//
	// With the vertex colour read as one, the arithmetic lands where the
	// processor put it. rgbGen vertex is identityLight scaled by
	// 1 << overbrightBits, which is exactly 1, so it agrees with rgbGen
	// identity - the invariant the two gens have always had on a surface whose
	// vertex colours are white. See RG-14.
	vec4 CalcColor( int index, in vec3 position, in vec3 normal ) {
		vec4 color = ( u_global.bundle[index].vertColor * vec4( 1.0 ) ) + u_global.bundle[index].baseColor;

		switch ( u_global.bundle[index].rgbGen ) {
			case 14:// CGEN_DISINTEGRATION_1
			{
				vec3 delta = u_global.disintegration.origin - position;
				float sqrDistance = dot( delta, delta );

				if ( sqrDistance < u_global.disintegration.threshold )
					color *= 0.0;
				else if ( sqrDistance < u_global.disintegration.threshold + 60.0 )
					color *= vec4( 0.0, 0.0, 0.0, 1.0 );
				else if ( sqrDistance < u_global.disintegration.threshold + 150.0 )
					color *= vec4( 0.435295, 0.435295, 0.435295, 1.0 );
				else if ( sqrDistance < u_global.disintegration.threshold + 180.0 )
					color *= vec4( 0.6862745, 0.6862745, 0.6862745, 1.0 );

				return color;
			}
			case 15:// CGEN_DISINTEGRATION_2
			{
				vec3 delta = u_global.disintegration.origin - position;
				float sqrDistance = dot( delta, delta );

				if ( sqrDistance < u_global.disintegration.threshold )
					return vec4(0.0);

				return color;
			}
		}

		switch ( u_global.bundle[index].alphaGen ) {
			case 6: // AGEN_LIGHTING_SPECULAR
			{
				vec3 viewer = normalize( u_entity.localViewOrigin.xyz - position );
				vec3 lightDirection = ( transpose(u_entity.modelMatrix) * vec4( u_entity.localLightOrigin.xyz, 0.0 ) ).xyz;
				vec3 reflected = -reflect( lightDirection, normal );
				color.a = clamp( dot( reflected, normalize( viewer ) ), 0.0, 1.0 );
				color.a *= color.a;
				color.a *= color.a;
				break;
			}
			case 8: // AGEN_PORTAL
			{
				vec3 viewer = normalize( u_entity.localViewOrigin.xyz - position );
				color.a = clamp( length( viewer ) / u_global.portalRange, 0.0, 1.0 );
				break;
			}
		}

		return color;
	}
#endif

#endif