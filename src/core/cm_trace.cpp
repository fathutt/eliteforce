/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 Engine contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// cm_trace.cpp -- CM_BoxTrace / CM_TransformedBoxTrace dispatch to native .dfw BVH tracer (WLD-07)

#include "cm_local.h"
#include "cm_dfw.h"

void CM_BoxTrace( trace_t *results, const vec3_t start, const vec3_t end,
				  const vec3_t mins, const vec3_t maxs,
				  clipHandle_t model, int brushmask )
{
	traceWork_t tw;
	vec3_t offset;

	DfwClipWorld *local = &cmg;
	int localIdx = 0;
	if ( model != BOX_MODEL_HANDLE )
		CM_ClipHandleToSubModel( model, &local, &localIdx );
	else
		localIdx = BOX_MODEL_HANDLE;

	c_traces++;

	// Fill in default trace (preserve G2CollisionMap zero-skip layout).
	memset( static_cast<void *>( &tw ), 0, sizeof( tw ) - sizeof( tw.trace.G2CollisionMap ) );
	tw.trace.fraction = 1.0f;

	if ( model != BOX_MODEL_HANDLE && !local->loaded )
	{
		VectorCopy( end, tw.trace.endpos );
		*results = tw.trace;
		return;
	}

	if ( !mins )
		mins = vec3_origin;
	if ( !maxs )
		maxs = vec3_origin;

	tw.contents = brushmask;

	// Center asymmetric mins/maxs into symmetric half-extents.
	for ( int i = 0; i < 3; i++ )
	{
		offset[i] = ( mins[i] + maxs[i] ) * 0.5f;
		tw.size[0][i] = mins[i] - offset[i];
		tw.size[1][i] = maxs[i] - offset[i];
		tw.start[i] = start[i] + offset[i];
		tw.end[i] = end[i] + offset[i];
	}

	tw.offsets[0][0] = tw.size[0][0]; tw.offsets[0][1] = tw.size[0][1]; tw.offsets[0][2] = tw.size[0][2];
	tw.offsets[1][0] = tw.size[1][0]; tw.offsets[1][1] = tw.size[0][1]; tw.offsets[1][2] = tw.size[0][2];
	tw.offsets[2][0] = tw.size[0][0]; tw.offsets[2][1] = tw.size[1][1]; tw.offsets[2][2] = tw.size[0][2];
	tw.offsets[3][0] = tw.size[1][0]; tw.offsets[3][1] = tw.size[1][1]; tw.offsets[3][2] = tw.size[0][2];
	tw.offsets[4][0] = tw.size[0][0]; tw.offsets[4][1] = tw.size[0][1]; tw.offsets[4][2] = tw.size[1][2];
	tw.offsets[5][0] = tw.size[1][0]; tw.offsets[5][1] = tw.size[0][1]; tw.offsets[5][2] = tw.size[1][2];
	tw.offsets[6][0] = tw.size[0][0]; tw.offsets[6][1] = tw.size[1][1]; tw.offsets[6][2] = tw.size[1][2];
	tw.offsets[7][0] = tw.size[1][0]; tw.offsets[7][1] = tw.size[1][1]; tw.offsets[7][2] = tw.size[1][2];

	for ( int i = 0; i < 3; i++ )
	{
		if ( tw.start[i] < tw.end[i] )
		{
			tw.bounds[0][i] = tw.start[i] + tw.size[0][i];
			tw.bounds[1][i] = tw.end[i] + tw.size[1][i];
		}
		else
		{
			tw.bounds[0][i] = tw.end[i] + tw.size[0][i];
			tw.bounds[1][i] = tw.start[i] + tw.size[1][i];
		}
	}

	const bool isPositionTest = ( start[0] == end[0] && start[1] == end[1] && start[2] == end[2] );
	if ( tw.size[0][0] == 0.0f && tw.size[0][1] == 0.0f && tw.size[0][2] == 0.0f )
	{
		tw.isPoint = qtrue;
		VectorClear( tw.extents );
	}
	else
	{
		tw.isPoint = qfalse;
		tw.extents[0] = tw.size[1][0];
		tw.extents[1] = tw.size[1][1];
		tw.extents[2] = tw.size[1][2];
	}

	if ( model == BOX_MODEL_HANDLE )
	{
		if ( isPositionTest )
			CM_DfwPositionTestTempBox( gTempBox, &tw );
		else
			CM_DfwTraceTempBox( gTempBox, &tw );
	}
	else
	{
		if ( isPositionTest )
			CM_DfwPositionTest( *local, &tw, localIdx );
		else
			CM_DfwTrace( *local, &tw, localIdx );
	}

	if ( tw.trace.fraction == 1.0f )
	{
		VectorCopy( end, tw.trace.endpos );
	}
	else
	{
		for ( int i = 0; i < 3; i++ )
			tw.trace.endpos[i] = start[i] + tw.trace.fraction * ( end[i] - start[i] );
	}

	*results = tw.trace;
}

void CM_TransformedBoxTrace( trace_t *results, const vec3_t start, const vec3_t end,
							 const vec3_t mins, const vec3_t maxs,
							 clipHandle_t model, int brushmask,
							 const vec3_t origin, const vec3_t angles )
{
	trace_t trace;
	vec3_t start_l, end_l;
	vec3_t a;
	vec3_t forward, right, up;
	vec3_t temp;
	qboolean rotated;
	vec3_t offset;
	vec3_t symetricSize[2];

	if ( !mins )
		mins = vec3_origin;
	if ( !maxs )
		maxs = vec3_origin;

	for ( int i = 0; i < 3; i++ )
	{
		offset[i] = ( mins[i] + maxs[i] ) * 0.5f;
		symetricSize[0][i] = mins[i] - offset[i];
		symetricSize[1][i] = maxs[i] - offset[i];
		start_l[i] = start[i] + offset[i];
		end_l[i] = end[i] + offset[i];
	}

	VectorSubtract( start_l, origin, start_l );
	VectorSubtract( end_l, origin, end_l );

	if ( model != BOX_MODEL_HANDLE && ( angles[0] || angles[1] || angles[2] ) )
		rotated = qtrue;
	else
		rotated = qfalse;

	if ( rotated )
	{
		AngleVectors( angles, forward, right, up );

		VectorCopy( start_l, temp );
		start_l[0] = DotProduct( temp, forward );
		start_l[1] = -DotProduct( temp, right );
		start_l[2] = DotProduct( temp, up );

		VectorCopy( end_l, temp );
		end_l[0] = DotProduct( temp, forward );
		end_l[1] = -DotProduct( temp, right );
		end_l[2] = DotProduct( temp, up );
	}

	CM_BoxTrace( &trace, start_l, end_l, symetricSize[0], symetricSize[1], model, brushmask );

	if ( rotated && trace.fraction != 1.0f )
	{
		VectorNegate( angles, a );
		AngleVectors( a, forward, right, up );

		VectorCopy( trace.plane.normal, temp );
		trace.plane.normal[0] = DotProduct( temp, forward );
		trace.plane.normal[1] = -DotProduct( temp, right );
		trace.plane.normal[2] = DotProduct( temp, up );
	}

	trace.endpos[0] = start[0] + trace.fraction * ( end[0] - start[0] );
	trace.endpos[1] = start[1] + trace.fraction * ( end[1] - start[1] );
	trace.endpos[2] = start[2] + trace.fraction * ( end[2] - start[2] );

	*results = trace;
}

bool CM_CullBox( const cplane_t *frustum, const vec3_t transformed[8] )
{
	for ( int i = 0; i < 4; i++ )
	{
		const cplane_t *frust = &frustum[i];
		int j;
		for ( j = 0; j < 8; j++ )
		{
			if ( DotProduct( transformed[j], frust->normal ) > frust->dist )
				break;
		}
		if ( j == 8 )
			return true;
	}
	return false;
}

bool CM_CullWorldBox( const cplane_t *frustum, const vec3pair_t bounds )
{
	vec3_t transformed[8];
	for ( int i = 0; i < 8; i++ )
	{
		transformed[i][0] = bounds[i & 1][0];
		transformed[i][1] = bounds[( i >> 1 ) & 1][1];
		transformed[i][2] = bounds[( i >> 2 ) & 1][2];
	}
	return !CM_CullBox( frustum, transformed );
}
