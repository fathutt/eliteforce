/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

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

// world.c -- world query functions

#include "../server/exe_headers.h"
#include "sv_entity_bvh.h"

 /*
Ghoul2 Insert Start
*/

#include "../core/dfo_g2_types.h"
#if !defined (MINIHEAP_H_INC)
	#include "../core/MiniHeap.h"
#endif

#ifdef _DEBUG
	#include <float.h>
#endif //_DEBUG
/*
Ghoul2 Insert End
*/


/*
================
SV_ClipHandleForEntity

Returns a headnode that can be used for testing or clipping to a
given entity.  If the entity is a bsp model, the headnode will
be returned, otherwise a custom box tree will be constructed.
================
*/
clipHandle_t SV_ClipHandleForEntity( const gentity_t *ent ) {
	if ( ent->bmodel ) {
		// explicit hulls in the BSP model
		return CM_InlineModel( ent->s.modelindex );
	}

	// create a temp tree from bounding box sizes
	return CM_TempBoxModel( ent->mins, ent->maxs );//, ent->contents );
}



/*
===============================================================================

ENTITY SPATIAL INDEX (ARC-95)

Linked server entities are indexed in a 3D dynamic AABB BVH (SvEntityBvh)
instead of the legacy 2D worldSector_t BSP sector array.

===============================================================================
*/

static_assert( MAX_ENT_CLUSTERS == CM_MAX_ENT_CLUSTERS, "MAX_ENT_CLUSTERS mismatch" );

static SvEntityBvh sv_entityBvh;
static int sv_globalEnts[MAX_GENTITIES];
static int sv_globalEntSlot[MAX_GENTITIES]; // 1-based index into sv_globalEnts, 0 = absent
static int sv_globalEntCount = 0;

static void SV_GlobalEntAdd( int entNum ) {
	if ( entNum < 0 || entNum >= MAX_GENTITIES || sv_globalEntSlot[entNum] != 0 ) {
		return;
	}
	sv_globalEnts[sv_globalEntCount] = entNum;
	sv_globalEntSlot[entNum] = ++sv_globalEntCount;
}

static void SV_GlobalEntRemove( int entNum ) {
	if ( entNum < 0 || entNum >= MAX_GENTITIES ) {
		return;
	}
	const int slot = sv_globalEntSlot[entNum];
	if ( slot == 0 ) {
		return;
	}
	const int idx = slot - 1;
	const int lastIdx = --sv_globalEntCount;
	if ( idx != lastIdx ) {
		const int moved = sv_globalEnts[lastIdx];
		sv_globalEnts[idx] = moved;
		sv_globalEntSlot[moved] = slot;
	}
	sv_globalEntSlot[entNum] = 0;
}

const SvEntityBvh &SV_GetEntityBvh( void ) {
	return sv_entityBvh;
}

const int *SV_GetGlobalVisEntities( int *outCount ) {
	if ( outCount ) {
		*outCount = sv_globalEntCount;
	}
	return sv_globalEnts;
}

/*
===============
SV_ClearWorld

===============
*/
void SV_ClearWorld( void ) {
	sv_entityBvh.Clear();
	sv_globalEntCount = 0;
	for ( int i = 0; i < MAX_GENTITIES; ++i ) {
		sv.svEntities[i].bvhHandle = 0;
		sv_globalEntSlot[i] = 0;
	}
}


/*
===============
SV_UnlinkEntity

===============
*/
void SV_UnlinkEntity( gentity_t *gEnt ) {
	svEntity_t *ent;

	// this should never be called with a freed entity
	if ( !gEnt->inuse ) {
		return;
	}

	ent = SV_SvEntityForGentity( gEnt );

	gEnt->linked = qfalse;
	SV_GlobalEntRemove( gEnt->s.number );

	if ( !ent->bvhHandle ) {
		return;		// not linked in anywhere
	}
	sv_entityBvh.Remove( ent->bvhHandle );
	ent->bvhHandle = 0;
}


/*
===============
SV_LinkEntity

===============
*/
void SV_LinkEntity( gentity_t *gEnt ) {
	int			i, j, k;
	float		*origin, *angles;
	svEntity_t	*ent;

	// this should never be called with a freed entity
	if ( !gEnt->inuse ) {
		return;
	}

	ent = SV_SvEntityForGentity( gEnt );

	if ( ent->bvhHandle ) {
		SV_UnlinkEntity( gEnt );	// unlink from old position
	}

	// encode the size into the entityState_t for client prediction
	if ( gEnt->bmodel ) {
		gEnt->s.solid = SOLID_BMODEL;		// a solid_box will never create this value
	} else if ( gEnt->contents & ( CONTENTS_SOLID | CONTENTS_BODY ) ) {
		// assume that x/y are equal and symetric
		i = gEnt->maxs[0];
		if (i<1)
			i = 1;
		if (i>255)
			i = 255;

		// z is not symetric
		j = (-gEnt->mins[2]);
		if (j<1)
			j = 1;
		if (j>255)
			j = 255;

		// and z maxs can be negative...
		k = (gEnt->maxs[2]+32);
		if (k<1)
			k = 1;
		if (k>255)
			k = 255;

		gEnt->s.solid = (k<<16) | (j<<8) | i;
	} else {
		gEnt->s.solid = 0;
	}

	// get the position
	origin = gEnt->currentOrigin;
	angles = gEnt->currentAngles;

	// set the abs box
	if ( gEnt->bmodel && (angles[0] || angles[1] || angles[2]) )
	{	// expand for rotation
		float		max;
		int			i;

		max = RadiusFromBounds( gEnt->mins, gEnt->maxs );
		for (i=0 ; i<3 ; i++) {
			gEnt->absmin[i] = origin[i] - max;
			gEnt->absmax[i] = origin[i] + max;
		}
	} else {
		// normal
		VectorAdd (origin, gEnt->mins, gEnt->absmin);
		VectorAdd (origin, gEnt->maxs, gEnt->absmax);
	}

	// because movement is clipped an epsilon away from an actual edge,
	// we must fully check even when bounding boxes don't quite touch
	gEnt->absmin[0] -= 1;
	gEnt->absmin[1] -= 1;
	gEnt->absmin[2] -= 1;
	gEnt->absmax[0] += 1;
	gEnt->absmax[1] += 1;
	gEnt->absmax[2] += 1;

	// link to native BVH area/cluster visibility cells
	cmBoxVis_t vis;
	if ( !CM_BoxAreaClusters( gEnt->absmin, gEnt->absmax, &vis ) ) {
		ent->numClusters = 0;
		ent->lastCluster = 0;
		ent->areanum = -1;
		ent->areanum2 = -1;
		return;
	}

	if ( vis.touchedThreeAreas && sv.state == SS_LOADING ) {
		Com_DPrintf( "Object %i touching 3 areas at %f %f %f\n",
			gEnt->s.number,
			gEnt->absmin[0], gEnt->absmin[1], gEnt->absmin[2] );
	}

	ent->areanum = vis.areanum;
	ent->areanum2 = vis.areanum2;
	ent->numClusters = vis.numClusters;
	for ( i = 0; i < vis.numClusters; ++i ) {
		ent->clusternums[i] = vis.clusternums[i];
	}
	ent->lastCluster = vis.lastCluster;

	ent->bvhHandle = sv_entityBvh.Insert( gEnt->s.number, gEnt->absmin, gEnt->absmax );
	gEnt->linked = qtrue;
	if ( ( gEnt->svFlags & SVF_BROADCAST ) || gEnt->s.isPortalEnt || ent->lastCluster != 0 ) {
		SV_GlobalEntAdd( gEnt->s.number );
	}
}

/*
============================================================================

AREA QUERY

Fills in a list of all entities whose absmin / absmax intersects the given
bounds.  This does NOT mean that they actually touch in the case of bmodels.
============================================================================
*/

/*
================
SV_AreaEntities
================
*/
int SV_AreaEntities( const vec3_t mins, const vec3_t maxs, gentity_t **elist, int maxcount ) {
	int count = 0;
	sv_entityBvh.Query( mins, maxs, [&]( int entNum ) -> bool {
		gentity_t *gcheck = SV_GentityNum( entNum );
		if ( !SvEntityBvh::BoxesOverlap( gcheck->absmin, gcheck->absmax, mins, maxs ) ) {
			return true;
		}
		if ( count == maxcount ) {
			Com_DPrintf( "SV_AreaEntities: reached maxcount (%d)\n", maxcount );
			return false;
		}
		elist[count++] = gcheck;
		return true;
	} );
	return count;
}

/*
===============
SV_SectorList_f
===============
*/
void SV_SectorList_f( void ) {
	Com_Printf( "entity BVH: %i linked, %i nodes, height %i\n",
		sv_entityBvh.LeafCount(), sv_entityBvh.NodeCount(), sv_entityBvh.Height() );
}

//===========================================================================


typedef struct {
	vec3_t		boxmins, boxmaxs;// enclose the test object along entire move
	const float	*mins;
	const float *maxs;	// size of the moving object
/*
Ghoul2 Insert Start
*/
	vec3_t		start;
/*
Ghoul2 Insert End
*/
	vec3_t		end;
	int			passEntityNum;
	int			contentmask;
/*
Ghoul2 Insert Start
*/
	EG2_Collision	eG2TraceType;
	int			useLod;
	trace_t		trace;			// make sure nothing goes under here for Ghoul2 collision purposes
/*
Ghoul2 Insert End
*/
} moveclip_t;


/*
====================
SV_ClipMoveToEntities

====================
*/
void SV_ClipMoveToEntities( moveclip_t *clip ) {
	gentity_t		*owner;

	if ( clip->passEntityNum != ENTITYNUM_NONE ) {
		owner = ( SV_GentityNum( clip->passEntityNum ) )->owner;
	} else {
		owner = nullptr;
	}

	// ARC-98: Query sv_entityBvh directly without a 32 KiB stack touchlist.
	sv_entityBvh.Query( clip->boxmins, clip->boxmaxs, [&]( int entNum ) -> bool {
		if ( clip->trace.allsolid ) {
			return false;
		}
		gentity_t *touch = SV_GentityNum( entNum );
		if ( !SvEntityBvh::BoxesOverlap( touch->absmin, touch->absmax, clip->boxmins, clip->boxmaxs ) ) {
			return true;
		}

		// see if we should ignore this entity
		if ( clip->passEntityNum != ENTITYNUM_NONE ) {
			if (touch->s.number == clip->passEntityNum) {
				return true; // don't clip against the pass entity
			}
			if (touch->owner && touch->owner->s.number == clip->passEntityNum) {
				return true;	// don't clip against own missiles
			}
			if ( owner == touch) {
				return true;	// don't clip against owner
			}
			if ( owner && touch->owner == owner) {
				return true;	// don't clip against other missiles from our owner
			}
		}

		// if it doesn't have any brushes of a type we
		// are looking for, ignore it
		if ( ! ( clip->contentmask & touch->contents ) ) {
			return true;
		}

		// might intersect, so do an exact clip
		clipHandle_t clipHandle = SV_ClipHandleForEntity (touch);

		const float *origin = touch->currentOrigin;
		const float *angles = touch->currentAngles;


		if ( !touch->bmodel ) {
			angles = vec3_origin;	// boxes don't rotate
		}

		trace_t trace, oldTrace;
		{
#ifdef __MACOS__
			// compiler bug with const
			CM_TransformedBoxTrace ( &trace, (float *)clip->start, (float *)clip->end,
				(float *)clip->mins, (float *)clip->maxs, clipHandle,  clip->contentmask,
				origin, angles);
#else
			CM_TransformedBoxTrace ( &trace, clip->start, clip->end,
				clip->mins, clip->maxs, clipHandle,  clip->contentmask,
				origin, angles);
#endif
		//FIXME: when startsolid in another ent, doesn't return correct entityNum
		//ALSO: 2 players can be standing next to each other and this function will
		//think they're in each other!!!
		}
		oldTrace = clip->trace;

		if ( trace.allsolid )
		{
			if(!clip->trace.allsolid)
			{//We didn't come in here all solid, so set the clip->trace's entityNum
				clip->trace.entityNum = touch->s.number;
			}
			clip->trace.allsolid = qtrue;
			trace.entityNum = touch->s.number;
		}
		else if ( trace.startsolid )
		{
			if(!clip->trace.startsolid)
			{//We didn't come in here starting solid, so set the clip->trace's entityNum
				clip->trace.entityNum = touch->s.number;
			}
			clip->trace.startsolid = qtrue;
			trace.entityNum = touch->s.number;
		}

		if ( trace.fraction < clip->trace.fraction )
		{
			qboolean	oldStart;

			// make sure we keep a startsolid from a previous trace
			oldStart = clip->trace.startsolid;

			trace.entityNum = touch->s.number;
			clip->trace = trace;
			if ( oldStart )
			{
				clip->trace.startsolid = qtrue;
			}
		}
/*
Ghoul2 Insert Start
*/

		// decide if we should do the ghoul2 collision detection right here
		if ((trace.entityNum == touch->s.number) && (clip->eG2TraceType != G2_NOCOLLIDE))
		{
			// do we actually have a ghoul2 model here?
			if (touch->ghoul2.size() && !(touch->contents & CONTENTS_LIGHTSABER))
			{
				int			oldTraceRecSize = 0;
				int			newTraceRecSize = 0;
				int			z;

				// we have to do this because sometimes you may hit a model's bounding box, but not actually penetrate the Ghoul2 Models polygons
				// this is, needless to say, not good. So we must check to see if we did actually hit the model, and if not, reset the trace stuff
				// to what it was to begin with

				// set our trace record size
				for (z=0;z<MAX_G2_COLLISIONS;z++)
				{
					if (clip->trace.G2CollisionMap[z].mEntityNum != -1)
					{
						oldTraceRecSize++;
					}
				}

				// if we are looking at an entity then use the player state to get it's angles and origin from
				float radius;
				{
					radius=(clip->maxs[0]-clip->mins[0])/2.0f;
				}
				if (touch->client)
				{
					vec3_t world_angles;

					world_angles[PITCH] =  0;
					//legs do not *always* point toward the viewangles!
					//world_angles[YAW] =  touch->client->viewangles[YAW];
					world_angles[YAW] =  touch->client->legsYaw;
					world_angles[ROLL] =  0;

					re.G2API_CollisionDetect(clip->trace.G2CollisionMap, touch->ghoul2,
							world_angles, touch->client->origin, sv.time, touch->s.number, clip->start, clip->end, touch->s.modelScale, G2VertSpaceServer, clip->eG2TraceType, clip->useLod,radius);
				}
				// no, so use the normal entity state
				else
				{
					//use the correct origin and angles!  is this right now?
					re.G2API_CollisionDetect(clip->trace.G2CollisionMap, touch->ghoul2,
						touch->currentAngles, touch->currentOrigin, sv.time, touch->s.number, clip->start, clip->end, touch->s.modelScale, G2VertSpaceServer, clip->eG2TraceType, clip->useLod,radius);
				}

				// set our new trace record size

				for (z=0;z<MAX_G2_COLLISIONS;z++)
				{
					if (clip->trace.G2CollisionMap[z].mEntityNum != -1)
					{
						newTraceRecSize++;
					}
				}

				// did we actually touch this model? If not, lets reset this ent as being hit..
				if (newTraceRecSize == oldTraceRecSize)
				{
					clip->trace = oldTrace;
				}
				else//this trace was valid, so copy the best collision into quake trace place info
				{
					for (z=0;z<MAX_G2_COLLISIONS;z++)
					{
						if (clip->trace.G2CollisionMap[z].mEntityNum==touch->s.number)
						{
							clip->trace.plane.normal[0] = clip->trace.G2CollisionMap[z].mCollisionNormal[0];
							clip->trace.plane.normal[1] = clip->trace.G2CollisionMap[z].mCollisionNormal[1];
							clip->trace.plane.normal[2] = clip->trace.G2CollisionMap[z].mCollisionNormal[2];
							break;
						}
					}
					assert(z<MAX_G2_COLLISIONS); // hmm well ah, weird
					assert(VectorLength(clip->trace.plane.normal)>0.1f);
				}
			}
		}
/*
Ghoul2 Insert End
*/
		return true;
	} );
}


/*
==================
SV_Trace

Moves the given mins/maxs volume through the world from start to end.
passEntityNum and entities owned by passEntityNum are explicitly not checked.
==================
*/
/*
Ghoul2 Insert Start
*/
void SV_Trace( trace_t *results, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, const int passEntityNum, const int contentmask, const EG2_Collision eG2TraceType, const int useLod ) {
/*
Ghoul2 Insert End
*/
#ifdef _DEBUG
	assert( !Q_isnan(start[0])&&!Q_isnan(start[1])&&!Q_isnan(start[2])&&!Q_isnan(end[0])&&!Q_isnan(end[1])&&!Q_isnan(end[2]));
#endif// _DEBUG

	moveclip_t	clip;
	int			i;
//	int			startMS, endMS;
	float		world_frac;

	/*
	startMS = Sys_Milliseconds ();
	numTraces++;
	*/
	if ( !mins ) {
		mins = vec3_origin;
	}
	if ( !maxs ) {
		maxs = vec3_origin;
	}

	memset ( &clip, 0, sizeof ( moveclip_t ) - sizeof(clip.trace.G2CollisionMap ));

	// clip to world
	//NOTE: this will stop not only on static architecture but also entity brushes such as
	//doors, etc.  This prevents us from being able to shorten the trace so that we can
	//ignore all ents past this endpoint... perhaps need to check the entityNum in this
	//BoxTrace or have it not clip against entity brushes here.
	CM_BoxTrace( &clip.trace, start, end, mins, maxs, 0, contentmask );
	clip.trace.entityNum = clip.trace.fraction != 1.0 ? ENTITYNUM_WORLD : ENTITYNUM_NONE;
	if ( clip.trace.fraction == 0 )
	{// blocked immediately by the world
		*results = clip.trace;
//		goto addtime;
		return;
	}

	clip.contentmask = contentmask;
/*
Ghoul2 Insert Start
*/
	VectorCopy( start, clip.start );
	clip.eG2TraceType = eG2TraceType;
	clip.useLod = useLod;
/*
Ghoul2 Insert End
*/
	//Shorten the trace to the size of the trace until it hit the world
	VectorCopy( clip.trace.endpos, clip.end );
	//remember the current completion fraction
	world_frac = clip.trace.fraction;
	//set the fraction back to 1.0 for the trace vs. entities
	clip.trace.fraction = 1.0f;

	//VectorCopy( end, clip.end );
	// create the bounding box of the entire move
	// we can limit it to the part of the move not
	// already clipped off by the world, which can be
	// a significant savings for line of sight and shot traces
	clip.passEntityNum = passEntityNum;

	{
		clip.mins = mins;
		clip.maxs = maxs;
	}

	for ( i=0 ; i<3 ; i++ ) {
		if ( end[i] > start[i] ) {
			clip.boxmins[i] = clip.start[i] + clip.mins[i] - 1;
			clip.boxmaxs[i] = clip.end[i] + clip.maxs[i] + 1;
		} else {
			clip.boxmins[i] = clip.end[i] + clip.mins[i] - 1;
			clip.boxmaxs[i] = clip.start[i] + clip.maxs[i] + 1;
		}
	}

	// clip to other solid entities
	SV_ClipMoveToEntities ( &clip );

	//scale the trace back down by the previous fraction
	clip.trace.fraction *= world_frac;
	*results = clip.trace;

/*
addtime:
	endMS = Sys_Milliseconds ();

	timeInTrace += endMS - startMS;
*/
}



/*
=============
SV_PointContents
=============
*/
int SV_PointContents( const vec3_t p, int passEntityNum ) {
	// get base contents from world
	int contents = CM_PointContents( p, 0 );

	// ARC-98: Query sv_entityBvh directly without a 32 KiB stack touch array.
	sv_entityBvh.Query( p, p, [&]( int entNum ) -> bool {
		gentity_t *hit = SV_GentityNum( entNum );
		if ( !SvEntityBvh::BoxesOverlap( hit->absmin, hit->absmax, p, p ) ) {
			return true;
		}
		if ( hit->s.number == passEntityNum ) {
			return true;
		}
		// might intersect, so do an exact clip
		clipHandle_t clipHandle = SV_ClipHandleForEntity( hit );
		contents |= CM_TransformedPointContents( p, clipHandle, hit->s.origin, hit->s.angles );
		return true;
	} );

	return contents;
}


