// WHICH CLUSTER A FRAGMENT IS IN - the half of tr_cluster.h that runs on the
// card, and it has to agree with the other half exactly.
//
// The processor decides once a frame which lights reach which box; the fragment
// decides which box it is standing in. If the two disagree by one the fragment
// reads a neighbour's mask, and a light that reaches here but not there
// switches off along a straight line across the floor that moves when the
// player turns. That is the failure this file exists to avoid, so every step
// below is the same step tr_cluster.h takes, in the same order, and the
// comments say which function it is mirroring rather than restating the
// arithmetic.

// The slice, mirroring ClusterSliceFromDepth. Logarithmic, because the same
// screen tile covers twice as much world at twice the distance; see the note
// above that function for why even slicing stops separating anything.
int clusterSliceFromDepth( float depth, float zNear, float zFar )
{
	if ( depth <= zNear ) {
		return 0;
	}
	if ( depth >= zFar ) {
		return CLUSTER_SLICES - 1;
	}

	float k = log( depth / zNear ) / log( zFar / zNear ) * float( CLUSTER_SLICES );

	return clamp( int( k ), 0, CLUSTER_SLICES - 1 );
}


// The flat index, mirroring ClusterIndex - or -1 when there is no grid to
// index, which is what the caller uses to fall back to every light.
//
// THE POINT IS PROJECTED RATHER THAN MEASURED. gl_FragCoord would give the
// screen fraction more cheaply, but it would give it in the CURRENT viewport,
// and the fill passes leave viewports of their own behind; worldViewProjection
// is the scene's own matrix and carries the y flip with it, so x and y come out
// in the frame the grid was built for whatever else has been drawn since.
//
// clip.w is the view depth along forward, which is what the slicing wants and
// what the processor sliced with - no separate view matrix is needed for it.
//
// y is NOT flipped here. The projection this engine builds already negates the
// second row, so clip y runs DOWN the framebuffer, and down is the direction
// ClusterCorners numbers its tile rows in: row zero is the top of the frame.
// Flipping again would mirror the light list vertically, which reads as lights
// leaking through floors.
int clusterIndexAt( vec3 position, mat4 worldViewProjection, vec4 cluster )
{
	if ( cluster.x <= 0.0 ) {
		return -1;
	}

	vec4 clip = worldViewProjection * vec4( position, 1.0 );

	// Behind the eye. Nothing was drawn there, so this is a rounding error at
	// the near plane rather than a real fragment, and the honest answer is the
	// one that lights it with everything rather than with nothing.
	if ( clip.w <= 0.0 ) {
		return -1;
	}

	vec2 ndc = clip.xy / clip.w;

	int ix = clamp( int( ( ndc.x * 0.5 + 0.5 ) * float( CLUSTER_TILES_X ) ),
		0, CLUSTER_TILES_X - 1 );
	int iy = clamp( int( ( ndc.y * 0.5 + 0.5 ) * float( CLUSTER_TILES_Y ) ),
		0, CLUSTER_TILES_Y - 1 );
	int iz = clusterSliceFromDepth( clip.w, cluster.x, cluster.y );

	return ( iz * CLUSTER_TILES_Y + iy ) * CLUSTER_TILES_X + ix;
}


// The word for that cluster, unpacked from the uvec4 array std140 forces the
// mask to be stored as - see the note on clusterMask in global.h.
//
// All ones when there is no grid: the loop then runs over every light, which is
// what it did before any of this existed, and the fallback is a value rather
// than a second code path for the same reason the sun's switch is a number.
uint clusterMaskAt( int index )
{
	if ( index < 0 ) {
		return 0xFFFFFFFFu;
	}

	return u_lights.clusterMask[index >> 2][index & 3];
}
