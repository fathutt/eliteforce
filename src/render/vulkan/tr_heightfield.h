/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef TR_HEIGHTFIELD_H
#define TR_HEIGHTFIELD_H

/*
WHAT IS THE GROUND AT (x, y), AND HOW STEEP IS IT - answered from the map's own
geometry, with the map untouched.

WHY. Ground cover is a hundred thousand questions of exactly that shape: put a
tuft of grass here, a rock there, a puddle where it is flat. Asked of the BSP
tree each one is a trace; asked of a raster each one is a read. And the answer
has to come from the map rather than from an artist, because the maps here
shipped in 2002 and are not ours to edit.

This is the arithmetic and nothing else - no BSP, no renderer, no allocator, so
tests/heightfield_test.cpp drives it on triangles it writes down and checks the
answer against the plane equation. What fills it from the world is a separate
piece and belongs where the world surfaces are.

WHAT IT IS NOT. It is not a step towards bigger maps and saying so is worth a
line: MAX_WORLD_COORD is 64*1024 and that is the format, and an open area's
visibility is one PVS cluster that answers "all of it". This is DENSITY - what
to put in the space - and the space is somebody else's problem. See
DF3-MAP01-Derived-Maps.md.

THE TOP SURFACE, NOT THE FIRST ONE. Every cell keeps the HIGHEST z any triangle
put there, so a room under a roof reports the roof and a floor under nothing
reports the floor. Which is right depends on the question, and the question here
is "where would something standing outdoors be" - so: highest wins, and the
slope stored is the slope OF THE WINNER rather than of whatever was written
last.
*/

#include <float.h>
#include <math.h>

/* Nothing was ever written to this cell. Not zero: zero is a height. */
#define DF3_HF_EMPTY	(-FLT_MAX)

typedef struct {
	int		size;			/* cells per side; the grid is square */
	float	mins[2];		/* world x,y of the low corner */
	float	maxs[2];		/* world x,y of the high corner */
	float	*height;		/* size * size, DF3_HF_EMPTY where nothing */
	float	*slope;			/* size * size, the winner's normal z, 1 = flat */
} df3HeightField_t;

static void DF3_HF_Clear( df3HeightField_t *hf )
{
	int		i, n;

	if ( hf == 0 || hf->size <= 0 || hf->height == 0 ) {
		return;
	}
	n = hf->size * hf->size;
	for ( i = 0; i < n; i++ ) {
		hf->height[i] = DF3_HF_EMPTY;
		if ( hf->slope != 0 ) {
			hf->slope[i] = 0.0f;
		}
	}
}

/*
The world position of a cell's CENTRE.

The centre and not the corner, and the difference is the whole of the test's
tolerance: a sample taken at the corner of a cell answers about a point on the
boundary between two of them, and on a ramp that is half a cell of error in a
fixed direction rather than a rounding.
*/
static float DF3_HF_CellCentre( const df3HeightField_t *hf, int axis, int i )
{
	const float span = hf->maxs[axis] - hf->mins[axis];

	return hf->mins[axis] + span * ( (float)i + 0.5f ) / (float)hf->size;
}

/* The cell a world coordinate falls in, or -1 when it falls outside. */
static int DF3_HF_CellOf( const df3HeightField_t *hf, int axis, float v )
{
	const float span = hf->maxs[axis] - hf->mins[axis];
	int			i;

	if ( !( span > 0.0f ) ) {
		return -1;
	}
	i = (int)floorf( ( v - hf->mins[axis] ) * (float)hf->size / span );
	if ( i < 0 || i >= hf->size ) {
		return -1;
	}
	return i;
}

/* The cell a world coordinate falls in, CLAMPED into the field rather than
   refused. For bounds, where "past the edge" means "the edge". */
static int DF3_HF_ClampCell( const df3HeightField_t *hf, int axis, float v )
{
	const float span = hf->maxs[axis] - hf->mins[axis];
	int			i;

	if ( !( span > 0.0f ) ) {
		return 0;
	}
	i = (int)floorf( ( v - hf->mins[axis] ) * (float)hf->size / span );
	if ( i < 0 ) {
		return 0;
	}
	if ( i > hf->size - 1 ) {
		return hf->size - 1;
	}
	return i;
}


/*
ONE TRIANGLE INTO THE FIELD.

Sampled at cell centres rather than by conservative coverage: a cell whose
centre is not in the triangle is not the triangle's cell. That is a decision and
not an oversight - conservative coverage would have two triangles meeting along
an edge both claim the cells the edge crosses, and the one that wins would be
whichever was walked last, which is not a property of the map.

DEGENERATE TRIANGLES CONTRIBUTE NOTHING. The barycentric denominator is twice
the signed area of the xy projection, so a triangle seen edge-on from above -
every wall in the map is one - has a denominator of nought. Walls are not ground
and dividing by that would write infinities into the field.
*/
static void DF3_HF_AddTriangle( df3HeightField_t *hf,
	const float a[3], const float b[3], const float c[3] )
{
	float	minx, maxx, miny, maxy, det, nx, ny, nz, len;
	int		x0, x1, y0, y1, x, y;

	if ( hf == 0 || hf->size <= 0 || hf->height == 0 ) {
		return;
	}

	det = ( b[1] - c[1] ) * ( a[0] - c[0] ) + ( c[0] - b[0] ) * ( a[1] - c[1] );
	if ( det == 0.0f ) {
		return;
	}

	/* The triangle's own normal, for the slope. Not normalised until the end,
	   because the cross product's length is twice the area and a triangle a
	   thousand units across would otherwise report a slope of a thousand. */
	nx = ( b[1] - a[1] ) * ( c[2] - a[2] ) - ( b[2] - a[2] ) * ( c[1] - a[1] );
	ny = ( b[2] - a[2] ) * ( c[0] - a[0] ) - ( b[0] - a[0] ) * ( c[2] - a[2] );
	nz = ( b[0] - a[0] ) * ( c[1] - a[1] ) - ( b[1] - a[1] ) * ( c[0] - a[0] );
	len = sqrtf( nx * nx + ny * ny + nz * nz );
	if ( !( len > 0.0f ) ) {
		return;
	}
	nz /= len;
	if ( nz < 0.0f ) {
		nz = -nz;		/* facing up or facing down is the same steepness */
	}

	minx = a[0] < b[0] ? a[0] : b[0]; if ( c[0] < minx ) minx = c[0];
	maxx = a[0] > b[0] ? a[0] : b[0]; if ( c[0] > maxx ) maxx = c[0];
	miny = a[1] < b[1] ? a[1] : b[1]; if ( c[1] < miny ) miny = c[1];
	maxy = a[1] > b[1] ? a[1] : b[1]; if ( c[1] > maxy ) maxy = c[1];

	/* Wholly outside is nothing to do; anything else is CLAMPED into the field,
	   and a triangle hanging off the edge is the ordinary case rather than the
	   exception - the field is usually smaller than the world.
	   
	   DF3_HF_CellOf is not used here and that was the first version's defect: it
	   answers -1 for a coordinate exactly on the high edge, which is right for a
	   QUERY on a half-open range and wrong for a BOUND. A quad spanning the
	   whole field has maxx exactly on the edge, so nothing was ever written and
	   every cell came back empty. */
	if ( maxx < hf->mins[0] || minx > hf->maxs[0]
		|| maxy < hf->mins[1] || miny > hf->maxs[1] ) {
		return;
	}
	x0 = DF3_HF_ClampCell( hf, 0, minx );
	x1 = DF3_HF_ClampCell( hf, 0, maxx );
	y0 = DF3_HF_ClampCell( hf, 1, miny );
	y1 = DF3_HF_ClampCell( hf, 1, maxy );

	for ( y = y0; y <= y1; y++ ) {
		const float py = DF3_HF_CellCentre( hf, 1, y );

		for ( x = x0; x <= x1; x++ ) {
			const float px = DF3_HF_CellCentre( hf, 0, x );
			float		l0, l1, l2, z;
			int			at;

			l0 = ( ( b[1] - c[1] ) * ( px - c[0] ) + ( c[0] - b[0] ) * ( py - c[1] ) ) / det;
			l1 = ( ( c[1] - a[1] ) * ( px - c[0] ) + ( a[0] - c[0] ) * ( py - c[1] ) ) / det;
			l2 = 1.0f - l0 - l1;

			if ( l0 < 0.0f || l1 < 0.0f || l2 < 0.0f ) {
				continue;
			}

			z = l0 * a[2] + l1 * b[2] + l2 * c[2];
			at = y * hf->size + x;

			if ( hf->height[at] == DF3_HF_EMPTY || z > hf->height[at] ) {
				hf->height[at] = z;
				if ( hf->slope != 0 ) {
					hf->slope[at] = nz;
				}
			}
		}
	}
}

/* The height at a world position, or DF3_HF_EMPTY. */
static float DF3_HF_Height( const df3HeightField_t *hf, float wx, float wy )
{
	int		x, y;

	if ( hf == 0 || hf->size <= 0 || hf->height == 0 ) {
		return DF3_HF_EMPTY;
	}
	x = DF3_HF_CellOf( hf, 0, wx );
	y = DF3_HF_CellOf( hf, 1, wy );
	if ( x < 0 || y < 0 ) {
		return DF3_HF_EMPTY;
	}
	return hf->height[y * hf->size + x];
}

static float DF3_HF_Slope( const df3HeightField_t *hf, float wx, float wy )
{
	int		x, y;

	if ( hf == 0 || hf->size <= 0 || hf->slope == 0 ) {
		return 0.0f;
	}
	x = DF3_HF_CellOf( hf, 0, wx );
	y = DF3_HF_CellOf( hf, 1, wy );
	if ( x < 0 || y < 0 ) {
		return 0.0f;
	}
	return hf->slope[y * hf->size + x];
}

#endif
