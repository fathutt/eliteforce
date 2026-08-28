// THE SHADOW ATLAS, ASKED A QUESTION - and the same question from two places.
//
// This was inside light_frag.tmpl, where it had exactly one caller: the pass
// that draws one light at a time. The path this renderer actually runs sums
// every light in one fragment shader instead, and it needs the same lookup with
// none of the same uniforms - so the lookup moved here and takes what it needs
// as arguments.
//
// EVERY INPUT IS AN ARGUMENT, deliberately, including the sampler. A version
// that read the uniform block would still be one caller's function with the
// other caller reaching around it, and the two would drift the first time
// somebody changed a tile layout in one of them. What is left here is the
// arithmetic, and the arithmetic is the part that must not differ: a shadow
// that is right in one pass and half a face out in the other is the hardest
// kind of wrong to see, because both pictures look like shadows.
//
// The atlas holds several lights, stacked downwards: light s owns rows
// s*SHADOW_TILE_ROWS and the one under it. So a face index is not a tile index
// and the scale down the image is not one over two - both are passed in.

// A perspective depth buffer back into world units.
//
// Vulkan's clip space puts z in 0..1 and this renderer's projection matrix is
// already written for it - R_SetupProjectionZ gives zero at the near plane and
// one at the far one - so this is the Vulkan form and not the OpenGL one with
// the 2d-1 remap in it. The two agree at both ends and disagree everywhere
// between, which is the sort of wrong that looks like a bias problem.
//
// What comes out is the distance ALONG THE FACE'S AXIS, not the distance to the
// light, because that is what a ninety-degree perspective projection measures.
// The comparison below uses the same quantity on both sides, so the two agree
// without anyone taking a square root.
float shadowLinear( float d, float zNear, float zFar ) {
	return ( zNear * zFar ) / ( zFar - d * ( zFar - zNear ) );
}

// A direction from the light into one of six tiles, and where in that tile.
//
// The face's right and up axes are the same table R_ShadowFaceBasis holds, in
// the same order, and the two are meant to be read side by side. A cube map's
// conventions are a famous place to be off by a sign and the failure is not an
// error anywhere: the shadow is present, plausible, and reflected.
//
// Returns the face index; writes the coordinate inside the face into uv, in
// 0..1, and the distance along the face's axis into axisDist.
int shadowFaceUV( vec3 d, out vec2 uv, out float axisDist ) {
	vec3 a = abs(d);
	int face;
	vec2 ru;	// right and up components, still to be divided

	if ( a.x >= a.y && a.x >= a.z ) {
		axisDist = a.x;
		if ( d.x > 0.0 ) { face = 0; ru = vec2(  d.y, d.z ); }
		else             { face = 1; ru = vec2( -d.y, d.z ); }
	} else if ( a.y >= a.z ) {
		axisDist = a.y;
		if ( d.y > 0.0 ) { face = 2; ru = vec2( -d.x, d.z ); }
		else             { face = 3; ru = vec2(  d.x, d.z ); }
	} else {
		axisDist = a.z;
		if ( d.z > 0.0 ) { face = 4; ru = vec2( d.y, -d.x ); }
		else             { face = 5; ru = vec2( d.y,  d.x ); }
	}

	ru /= max( axisDist, 0.0001 );

	// The vertical half is SUBTRACTED, and that is the Y flip every draw in this
	// renderer carries: Vulkan's framebuffer y runs down, the projection
	// matrices here are written the other way, and get_mvp_transform negates row
	// five on the way to the vertex shader - including for the draws that filled
	// this atlas. Adding here instead reads every face upside down.
	uv = vec2( ru.x * 0.5 + 0.5, 0.5 - ru.y * 0.5 );

	return face;
}

// How much of this light reaches here: one, or a fraction of it.
//
// The comparison is in WORLD UNITS on purpose. A bias in clip depth is a bias
// whose meaning changes with distance - the same number is millimetres near the
// light and metres at the far plane - so the value that stops acne on the floor
// under a lamp lets a wall across the room self-shadow. Undoing the projection
// costs two divides and makes r_shadowMapBias a distance somebody can picture.
float shadowFactorAt( sampler2D atlas, vec3 dir, float slot, float invRows,
	vec2 invAtlas, float pcf, float bias, float zNear, float zFar )
{
	vec2 uv;
	float axisDist;
	int face = shadowFaceUV( dir, uv, axisDist );

	// Inside the near plane, or past the far one. Nothing was recorded in either
	// place, and the attenuation term has already thrown away most of the second.
	if ( axisDist <= zNear || axisDist >= zFar )
		return 1.0;

	// THE TILE, AND WHICH LIGHT'S SIX IT IS ONE OF.
	//
	// The atlas held one light and a face index WAS a tile index. It holds
	// r_shadowMapLights of them now, stacked downwards - light s owns rows s*2
	// and s*2+1 - so the row is the face's row plus the slot's offset, and the
	// scale down the image is one over the whole grid's rows rather than over
	// the two a single light has. Both numbers come from the renderer for that
	// reason: the second is no longer a constant this file can know.
	vec2 tile = vec2( float( face % SHADOW_TILE_COLS ),
		float( face / SHADOW_TILE_COLS ) + slot * float(SHADOW_TILE_ROWS) );
	vec2 scale = vec2( 1.0 / float(SHADOW_TILE_COLS), invRows );

	// One texel of a tile, measured in that tile's own 0..1 coordinates. The
	// filter steps in ATLAS coordinates below, so this is only used to keep the
	// taps inside their own face: a tap that runs off the edge of a tile lands
	// in the NEIGHBOURING FACE, which is a completely different part of the
	// world, and shows up as a bright or dark line along every cube seam.
	float inset = ( pcf + 1.0 ) * invAtlas.x * float(SHADOW_TILE_COLS);
	uv = clamp( uv, vec2(inset), vec2(1.0 - inset) );

	vec2 at = ( tile + uv ) * scale;
	float here = axisDist - bias;

	// One tap, and the edge is a staircase of atlas texels blown up to whatever
	// size it covers on screen.
	if ( pcf <= 0.0 ) {
		float there = shadowLinear( texture( atlas, at ).r, zNear, zFar );
		return ( here > there ) ? 0.0 : 1.0;
	}

	// Nine, and the answer is how many of them agree.
	//
	// Averaging the COMPARISONS and not the depths, which is the whole of
	// percentage-closer filtering and the reason it is not just a blur. Blurring
	// the depths first would average a wall at two metres with the floor at ten
	// and ask about a surface at six that is not there; comparing first and
	// averaging after asks nine separate yes-or-no questions, which is a
	// meaningful fraction.
	vec2 step_ = pcf * invAtlas;
	float sum = 0.0;

	for ( int y = -1; y <= 1; y++ ) {
		for ( int x = -1; x <= 1; x++ ) {
			vec2 tap = at + vec2( float(x), float(y) ) * step_;
			float there = shadowLinear( texture( atlas, tap ).r, zNear, zFar );

			sum += ( here > there ) ? 0.0 : 1.0;
		}
	}

	return sum * ( 1.0 / 9.0 );
}
