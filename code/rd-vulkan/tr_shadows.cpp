/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Foobar; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

#include "tr_local.h"

/*
=============================================================================

WHAT USED TO BE HERE

Three hundred and sixty-eight lines of stencil shadow volumes: R_AddEdgeDef and
R_CalcShadowEdges finding the silhouette of a mesh edge by edge on the CPU,
RB_ShadowTessEnd extruding it into a volume and drawing it twice to increment
and decrement the stencil buffer, and RB_ShadowFinish darkening the marked
pixels with a full-screen quad. cg_shadows 2 and cg_shadows 3 were the two ways
in, and both are gone.

They were removed rather than kept beside the shadow map, and the reason is in
one line of the code that is no longer here:

    // Oh well, just cast them straight down no matter what onto the ground plane.
    VectorSet( lightDir, entLight[0] * 0.3f, entLight[1] * 0.3f, 1.0f );

Even the "volume" technique projected almost straight down onto ONE horizontal
plane at ONE height per entity. It could not land on a wall, a staircase, a
crate or another character - which is the whole of what a shadow is for.

What they cost while they were here: a silhouette walk over every edge of every
skeletal surface on the CPU, two extra Ghoul2 renderable surfaces per surface
per frame, five pipelines with their own stencil state, the Vk_Shadow_Phase
field on EVERY pipeline definition, and a stencil buffer in the scene's depth
format.

cg_shadows 1 - the blob mark on the ground - is still here and is still the
default. It is one polygon, it costs nothing, and it is the only shadow a
character has where there is no dynamic light to cast one; removing it would
have been a regression in most of the game rather than a replacement. What
replaces it everywhere is a shadow aimed by the light grid, which is SHD-12 and
is not written yet.

=============================================================================
*/

/*
=================
RB_ProjectionShadowDeform

=================
*/
void RB_ProjectionShadowDeform(void)
{
	int		i;
	float	*xyz;
	vec3_t	ground;
	float	groundDist, d, h;
	vec3_t	light;
	vec3_t	lightDir;

	xyz = (float*)tess.xyz;

	ground[0] = backEnd.ori.axis[0][2];
	ground[1] = backEnd.ori.axis[1][2];
	ground[2] = backEnd.ori.axis[2][2];

	groundDist = backEnd.ori.origin[2] - backEnd.currentEntity->e.shadowPlane;

	// The entity's own light direction, which is what a projected shadow was
	// always aimed by. The stencil path used a second one summed over the
	// dynamic lights; it went with the technique.
	VectorCopy(backEnd.currentEntity->modelLightDir, lightDir);

	d = DotProduct(lightDir, ground);
	// don't let the shadows get too long or go negative
	if (d < 0.5)
	{
		VectorMA(lightDir, (0.5 - d), ground, lightDir);
		d = DotProduct(lightDir, ground);
	}
	d = 1.0 / d;

	light[0] = lightDir[0] * d;
	light[1] = lightDir[1] * d;
	light[2] = lightDir[2] * d;


	for (i = 0; i < tess.numVertexes; i++, xyz += 4)
	{
		h = DotProduct(xyz, ground) + groundDist;

		xyz[0] -= light[0] * h;
		xyz[1] -= light[1] * h;
		xyz[2] -= light[2] * h;
	}
}