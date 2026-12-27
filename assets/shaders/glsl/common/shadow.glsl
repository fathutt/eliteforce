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
// Vulkan's clip space puts z in 0..1, and depth in this renderer runs backwards
// (vk_local.h): R_SetupShadowMatrices gives ONE at the near plane and nought at
// the far one. So this is the reversed Vulkan form - not the forward one, and
// not the OpenGL one with the 2d-1 remap in it. All three agree somewhere and
// disagree everywhere else, which is the sort of wrong that looks like a bias
// problem.
//
// What comes out is the distance ALONG THE FACE'S AXIS, not the distance to the
// light, because that is what a ninety-degree perspective projection measures.
// The comparison below uses the same quantity on both sides, so the two agree
// without anyone taking a square root.
float shadowLinear( float d, float zNear, float zFar ) {
	return ( zNear * zFar ) / ( zNear + d * ( zFar - zNear ) );
}

// Interleaved Gradient Noise (Jimenez 2014) -> deterministic per-pixel rotation
// angle [0, 2*pi) for Vogel-disk PCF. Eliminates both 3x3 box ghost-banding at
// larger r_shadowMapPCF values and diagonal sawtooth stair-stepping.
float shadowIgnAngle( vec2 fragXY ) {
	float ign = fract( 52.9829189 * fract( dot( fragXY, vec2( 0.06711056, 0.00583715 ) ) ) );
	return ign * 6.2831853;
}

vec2 shadowVogelOffset( int idx, int count, float phi ) {
	float r = sqrt( ( float( idx ) + 0.5 ) / float( count ) );
	float theta = float( idx ) * 2.39996323 + phi;
	return vec2( cos( theta ), sin( theta ) ) * r;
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
	float inset = ( pcf * 1.35 + 1.5 ) * invAtlas.x * float(SHADOW_TILE_COLS);
	uv = clamp( uv, vec2(inset), vec2(1.0 - inset) );

	vec2 at = ( tile + uv ) * scale;
	float here = axisDist - bias;

	// One tap, and the edge is a staircase of atlas texels blown up to whatever
	// size it covers on screen.
	if ( pcf <= 0.0 ) {
		float there = shadowLinear( texture( atlas, at ).r, zNear, zFar );
		return ( here > there ) ? 0.0 : 1.0;
	}

	// 16-tap rotated Vogel-disk PCF: averages depth comparisons smoothly across
	// a disk without the parallel ghost bands or diagonal sawtooth of a 3x3 box.
	const int kTaps = 16;
	vec2 radius = ( pcf * 1.25 ) * invAtlas;
	float phi = shadowIgnAngle( gl_FragCoord.xy );
	float sum = 0.0;

	for ( int i = 0; i < kTaps; i++ ) {
		vec2 tap = at + shadowVogelOffset( i, kTaps, phi ) * radius;
		float there = shadowLinear( texture( atlas, tap ).r, zNear, zFar );

		sum += ( here > there ) ? 0.0 : 1.0;
	}

	return sum * ( 1.0 / float( kTaps ) );
}


// THE SUN'S CASCADES, WHICH ARE THE SAME QUESTION WITH A DIFFERENT PROJECTION.
//
// A lamp is six ninety-degree perspectives around a point, so the lookup above
// starts from a DIRECTION and works out which of six faces it lands in. The sun
// has no point to be around: each cascade is one orthographic box, so the
// lookup starts from a MATRIX and there is no face to choose - only which
// cascade, and that is chosen by which box the point is inside.
//
// WHICH BOX RATHER THAN WHICH DISTANCE. The obvious selection is the view
// depth against the split distances, and it is wrong at the edges of the
// screen: the splits are distances ALONG the view axis and a fragment in the
// corner of the frame is up to one over the cosine of half the field of view
// further away than that - forty per cent at ninety degrees. Selected by
// distance, such a fragment lands in a cascade whose box does not contain it,
// and the lookup then reads a texel belonging to somewhere else entirely. Asking
// the box is two more multiplies and cannot be wrong.
//
// DEPTH IS ALREADY LINEAR here, which is the one simplification an orthographic
// projection buys: no shadowLinear, and the bias arrives already divided by the
// box's depth so that r_shadowMapBias stays a distance in world units on this
// path as well as on the other.
float sunShadowFactorAt( sampler2D atlas, vec3 world,
	mat4 cascade[MAX_SUN_CASCADES], vec4 cascadeBias,
	int count, float baseTile, float invRows, vec2 invAtlas, float pcf )
{
	int   chosen = -1;
	vec3  ndc = vec3( 0.0 );
	float bias = 0.0;

	for ( int c = 0; c < count; c++ ) {
		vec4 clip = cascade[c] * vec4( world, 1.0 );

		// No divide: an orthographic projection leaves w at one, and dividing by
		// it anyway would hide the day somebody hands this a perspective matrix.
		vec3 p = clip.xyz;

		if ( p.x >= -1.0 && p.x <= 1.0 && p.y >= -1.0 && p.y <= 1.0
			&& p.z >= 0.0 && p.z <= 1.0 )
		{
			chosen = c;
			ndc = p;
			bias = cascadeBias[c];
			break;
		}
	}

	// Past the last cascade, or behind the sun. Nothing was recorded about this
	// point, and reporting it shadowed would put a hard black edge across the
	// world at whatever distance r_sunShadowRange happens to be.
	if ( chosen < 0 )
		return 1.0;

	// NO Y FLIP HERE, AND THE CUBE PATH ABOVE IS NOT THE PRECEDENT.
	//
	// shadowFaceUV subtracts, and it has to: what it holds is a component of a
	// DIRECTION, which never went through a projection matrix. What is held here
	// is already a clip coordinate out of the very matrix the fill drew with,
	// negated row and all - and Vulkan maps clip y of minus one to the TOP of
	// the viewport, which is texture v of nought. So the mapping is the plain
	// one, and copying the subtraction from next door flips the lookup upside
	// down.
	//
	// It was copied from next door. What that produced was not a mirrored
	// shadow: in a room whose floor and ceiling are at different distances from
	// the sun, every floor texel was compared against a ceiling texel and came
	// back occluded, so the sun reached nothing at all and neither a huge bias
	// nor a huge normal offset made any difference - which is what sent the
	// hunt towards acne, where it was not.
	vec2 uv = vec2( ndc.x * 0.5 + 0.5, ndc.y * 0.5 + 0.5 );

	float tileIndex = baseTile + float( chosen );
	vec2  tile = vec2( mod( tileIndex, float(SHADOW_TILE_COLS) ),
		floor( tileIndex / float(SHADOW_TILE_COLS) ) );
	vec2  scale = vec2( 1.0 / float(SHADOW_TILE_COLS), invRows );

	// Kept off the edge of this tile, because a tap that runs off it lands in
	// the NEXT CASCADE - a different volume at a different scale - and draws a
	// line along the tile seam that moves when the camera does.
	float inset = ( pcf * 1.35 + 1.5 ) * invAtlas.x * float(SHADOW_TILE_COLS);
	uv = clamp( uv, vec2(inset), vec2(1.0 - inset) );

	// Depth runs backwards (vk_local.h) and the cascades are built that way
	// (SunShadowFit, reversed): NEARER THE SUN IS LARGER. So the bias moves the
	// point towards the sun by adding, and a point is in shadow when something
	// in the map is nearer the sun than it is - when the map holds MORE.
	vec2  at = ( tile + uv ) * scale;
	float here = ndc.z + bias;

	if ( pcf <= 0.0 ) {
		return ( here < texture( atlas, at ).r ) ? 0.0 : 1.0;
	}

	// 16-tap rotated Vogel-disk PCF eliminates 3x3 ghost-banding and sawtooth edges.
	const int kTaps = 16;
	vec2  radius = ( pcf * 1.25 ) * invAtlas;
	float phi = shadowIgnAngle( gl_FragCoord.xy );
	float sum = 0.0;

	for ( int i = 0; i < kTaps; i++ ) {
		vec2 tap = at + shadowVogelOffset( i, kTaps, phi ) * radius;

		sum += ( here < texture( atlas, tap ).r ) ? 0.0 : 1.0;
	}

	return sum * ( 1.0 / float( kTaps ) );
}

// ENG-44 (BUG-12): Single-tile orthographic dynamic-caster shadow map lookup
// (used on baked HDR maps to project real animated character/prop shadows along
// the map's sun/moon direction without double-shadowing static world geometry).
float singleTileShadowFactorAt( sampler2D atlas, vec3 world,
	mat4 lightMvp, float bias, float tileIndex,
	float invRows, vec2 invAtlas, float pcf )
{
	vec4 clip = lightMvp * vec4( world, 1.0 );
	vec3 ndc  = clip.xyz;

	if ( ndc.x < -1.0 || ndc.x > 1.0 || ndc.y < -1.0 || ndc.y > 1.0
		|| ndc.z < 0.0 || ndc.z > 1.0 )
	{
		return 1.0;
	}

	// Smoothly fade shadow out near the outer 12% border of the 12 m dynamic box
	// so characters approaching the boundary never clip off abruptly.
	float edgeFade = smoothstep( 1.0, 0.86, max( abs( ndc.x ), abs( ndc.y ) ) );
	if ( edgeFade <= 0.001 ) {
		return 1.0;
	}

	vec2 uv = vec2( ndc.x * 0.5 + 0.5, ndc.y * 0.5 + 0.5 );
	vec2 tile = vec2( mod( tileIndex, float(SHADOW_TILE_COLS) ),
		floor( tileIndex / float(SHADOW_TILE_COLS) ) );
	vec2 scale = vec2( 1.0 / float(SHADOW_TILE_COLS), invRows );

	float inset = ( pcf * 1.35 + 1.5 ) * invAtlas.x * float(SHADOW_TILE_COLS);
	uv = clamp( uv, vec2(inset), vec2(1.0 - inset) );

	vec2  at   = ( tile + uv ) * scale;
	float here = ndc.z + bias;

	float lit = 1.0;
	if ( pcf <= 0.0 ) {
		lit = ( here < texture( atlas, at ).r ) ? 0.0 : 1.0;
	} else {
		const int kTaps = 16;
		vec2  radius = ( pcf * 1.35 ) * invAtlas;
		float phi = shadowIgnAngle( gl_FragCoord.xy );
		float sum = 0.0;
		for ( int i = 0; i < kTaps; i++ ) {
			vec2 tap = at + shadowVogelOffset( i, kTaps, phi ) * radius;
			sum += ( here < texture( atlas, tap ).r ) ? 0.0 : 1.0;
		}
		lit = sum * ( 1.0 / float( kTaps ) );
	}

	return mix( 1.0, lit, edgeFade );
}
