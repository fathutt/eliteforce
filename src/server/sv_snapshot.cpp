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

#include "../server/exe_headers.h"

#include "../client/vmachine.h"
#include "server.h"
#include "sv_entity_bvh.h"
#include "sv_snapshot_warn.h"
#include "core/local_link.h"
#include "engine/api/cg_public.h"

static void SV_UpdateServerCommandsToClient( client_t *client ) {
	for ( int i = client->reliableAcknowledge + 1 ; i <= client->reliableSequence ; i++ ) {
		df3SvToClMsg_t msg;
		msg.kind = df3SvToClKind::ServerCommand;
		msg.serverCommand.seq = i;
		msg.serverCommand.text = client->reliableCommands[ i & (MAX_RELIABLE_COMMANDS-1) ];
		LocalLink_SendToClient( std::move( msg ) );
	}
	client->reliableAcknowledge = client->reliableSequence;
}

/*
=============================================================================

Build a client snapshot structure

=============================================================================
*/

static_assert( MAX_SNAPSHOT_ENTITIES == MAX_ENTITIES_IN_SNAPSHOT,
	"MAX_SNAPSHOT_ENTITIES must match MAX_ENTITIES_IN_SNAPSHOT" );

typedef struct {
	int		numSnapshotEntities;
	int		droppedEntities;
	int		snapshotEntities[MAX_SNAPSHOT_ENTITIES];
} snapshotEntityNumbers_t;

/*
=======================
SV_QsortEntityNumbers
=======================
*/
static int SV_QsortEntityNumbers( const void *a, const void *b ) {
	int	*ea, *eb;

	ea = (int *)a;
	eb = (int *)b;

	if ( *ea == *eb ) {
		Com_Error( ERR_DROP, "SV_QsortEntityStates: duplicated entity" );
	}

	if ( *ea < *eb ) {
		return -1;
	}

	return 1;
}


/*
===============
SV_AddEntToSnapshot
===============
*/
static void SV_AddEntToSnapshot( svEntity_t *svEnt, gentity_t *gEnt, snapshotEntityNumbers_t *eNums ) {
	// if we have already added this entity to this snapshot, don't add again
	if ( svEnt->snapshotCounter == sv.snapshotCounter ) {
		return;
	}
	svEnt->snapshotCounter = sv.snapshotCounter;

	// if we are full, count discarded entities for loud rate-limited reporting
	const int slot = eNums->numSnapshotEntities;
	if ( !SV_SnapshotTryAcceptEntity( eNums->numSnapshotEntities, eNums->droppedEntities,
			MAX_SNAPSHOT_ENTITIES, MAX_SNAPSHOT_ENTITIES * 2, false ) ) {
		return;
	}

	eNums->snapshotEntities[ slot ] = gEnt->s.number;
}


float sv_sightRangeForLevel[6] =
{
	0,//FORCE_LEVEL_0
    1024.f, //FORCE_LEVEL_1
	2048.0f,//FORCE_LEVEL_2
	4096.0f,//FORCE_LEVEL_3
	4096.0f,//FORCE_LEVEL_4
	4096.0f//FORCE_LEVEL_5
};

qboolean SV_PlayerCanSeeEnt( gentity_t *ent, int sightLevel )
{//return true if this ent is in view
	//NOTE: this is similar to the func CG_PlayerCanSeeCent in cg_players
	vec3_t viewOrg, viewAngles, viewFwd, dir2Ent;
	if ( !ent )
	{
		return qfalse;
	}
	if ( VM_Call( CG_CAMERA_POS, viewOrg))
	{
		if ( VM_Call( CG_CAMERA_ANG, viewAngles))
		{
			float dot = 0.25f;//1.0f;
			const int clampedLevel = ( sightLevel < 0 ) ? 0 : ( ( sightLevel > 5 ) ? 5 : sightLevel );
			float range = sv_sightRangeForLevel[clampedLevel];

			VectorSubtract( ent->currentOrigin, viewOrg, dir2Ent );
			float entDist = VectorNormalize( dir2Ent );

			if ( (ent->s.eFlags&EF_FORCE_VISIBLE) )
			{//no dist check on them?
			}
			else
			{
				if ( entDist < 128.0f )
				{//can always see them if they're really close
					return qtrue;
				}

				if ( range <= 0.0f || entDist > range )
				{//too far away to see them
					return qfalse;
				}
			}

			if ( range > 0.0f )
			{
				dot += (0.99f-dot)*entDist/range;//the farther away they are, the more in front they have to be
			}

			AngleVectors( viewAngles, viewFwd, nullptr, nullptr );
			if ( DotProduct( viewFwd, dir2Ent ) < dot )
			{
				return qfalse;
			}
			return qtrue;
		}
	}
	return qfalse;
}
/*
===============
SV_AddEntitiesVisibleFromPoint
===============
*/
static void SV_AddEntitiesVisibleFromPoint( vec3_t origin, df3LocalSnapshot_t *frame,
									snapshotEntityNumbers_t *eNums, qboolean portal ) {
	int		e, i;
	gentity_t	*ent;
	svEntity_t	*svEnt;
	int		l;
	int		clientarea, clientcluster;
	const byte *clientpvs;
	const byte *bitvector;
	qboolean sightOn = qfalse;

	// during an error shutdown message we may need to transmit
	// the shutdown message after the server has shutdown, so
	// specfically check for it
	if ( !sv.state ) {
		return;
	}

	CM_PointAreaCluster( origin, &clientarea, &clientcluster );

	// calculate the visible areas
	CM_WriteAreaBits( frame->areamask, clientarea );

	clientpvs = CM_ClusterPVS (clientcluster);

	// Force Sight is Academy's, and Outcast never sets the bit - so the test
	// answers false there without having to be asked which game it is.
	if ( !portal )
	{//not if this if through a portal...???  James said to do this...
		if ( (frame->ps.forcePowersActive&(1<<FP_SEE)) )
		{
			sightOn = qtrue;
		}
	}

	// ARC-98: Spatial BVH traversal + global broadcast/portal list instead of
	// scanning every entity slot linearly.
	std::vector<int> portalEnts;
	auto considerEntity = [&]( int eNum ) {
		if ( eNum < 0 || eNum >= ge->num_entities ) {
			return;
		}
		gentity_t *cur = SV_GentityNum( eNum );
		if ( !cur->inuse ) {
			return;
		}
		if ( cur->s.eFlags & EF_PERMANENT ) {
			return;
		}
		if ( cur->s.number != eNum ) {
			Com_DPrintf( "FIXING ENT->S.NUMBER!!!\n" );
			cur->s.number = eNum;
		}
		if ( !cur->linked ) {
			return;
		}
		if ( cur->svFlags & SVF_NOCLIENT ) {
			return;
		}

		svEntity_t *curSvEnt = SV_SvEntityForGentity( cur );
		if ( curSvEnt->snapshotCounter == sv.snapshotCounter ) {
			return;
		}

		// broadcast entities are always sent, and so is the main player so we don't see noclip weirdness
		if ( ( cur->svFlags & SVF_BROADCAST ) || !eNum ) {
			SV_AddEntToSnapshot( curSvEnt, cur, eNums );
			return;
		}

		// isPortalEnt is Academy's and Outcast's gamecode never sets it.
		if ( cur->s.isPortalEnt ) {
			SV_AddEntToSnapshot( curSvEnt, cur, eNums );
			return;
		}

		if ( sightOn ) {
			if ( SV_PlayerCanSeeEnt( cur, frame->ps.forcePowerLevel[FP_SEE] ) ) {
				SV_AddEntToSnapshot( curSvEnt, cur, eNums );
				return;
			}
		}

		// check area connectivity
		if ( !CM_AreasConnected( clientarea, curSvEnt->areanum ) ) {
			if ( !CM_AreasConnected( clientarea, curSvEnt->areanum2 ) ) {
				return;		// blocked by a door
			}
		}

		const byte *bv = clientpvs;
		if ( !curSvEnt->numClusters ) {
			return;
		}
		int clIdx = 0;
		int idx = 0;
		for ( idx = 0; idx < curSvEnt->numClusters; idx++ ) {
			clIdx = curSvEnt->clusternums[idx];
			if ( bv[clIdx >> 3] & ( 1 << ( clIdx & 7 ) ) ) {
				break;
			}
		}

		if ( idx == curSvEnt->numClusters ) {
			if ( curSvEnt->lastCluster ) {
				for ( ; clIdx <= curSvEnt->lastCluster; clIdx++ ) {
					if ( bv[clIdx >> 3] & ( 1 << ( clIdx & 7 ) ) ) {
						break;
					}
				}
				if ( clIdx > curSvEnt->lastCluster ) {
					return;		// not visible
				}
			} else {
				return;
			}
		}

		SV_AddEntToSnapshot( curSvEnt, cur, eNums );

		if ( cur->svFlags & SVF_PORTAL ) {
			portalEnts.push_back( eNum );
		}
	};

	// Always check player entity 0 first.
	if ( ge->num_entities > 0 ) {
		considerEntity( 0 );
	}

	// Check broadcast / portal / overflow-cluster entities regardless of spatial bounds.
	int globalCount = 0;
	const int *globalList = SV_GetGlobalVisEntities( &globalCount );
	for ( i = 0; i < globalCount; ++i ) {
		considerEntity( globalList[i] );
	}

	const SvEntityBvh &bvh = SV_GetEntityBvh();
	if ( sightOn ) {
		bvh.ForEachLeaf( [&]( int eNum ) -> bool {
			considerEntity( eNum );
			return true;
		} );
	} else {
		cmVisBounds_t vb;
		CM_VisibleBounds( clientarea, clientcluster, &vb );
		if ( !vb.pvsEmpty && !vb.areaEmpty ) {
			bvh.QueryFiltered(
				[&]( const float nMins[3], const float nMaxs[3] ) -> bool {
					if ( vb.hasPvs && !SvEntityBvh::BoxesOverlap( nMins, nMaxs, vb.pvsMins, vb.pvsMaxs ) ) {
						return false;
					}
					if ( vb.hasArea && !SvEntityBvh::BoxesOverlap( nMins, nMaxs, vb.areaMins, vb.areaMaxs ) ) {
						return false;
					}
					return true;
				},
				[&]( int eNum ) -> bool {
					considerEntity( eNum );
					return true;
				} );
		}
	}

#ifndef NDEBUG
	// Debug parity guard: catch any gamecode that mutates SVF_BROADCAST or
	// isPortalEnt after gi.linkentity without relinking.
	for ( e = 0; e < ge->num_entities; ++e ) {
		ent = SV_GentityNum( e );
		if ( !ent->inuse || !ent->linked || ( ent->s.eFlags & EF_PERMANENT ) || ( ent->svFlags & SVF_NOCLIENT ) ) {
			continue;
		}
		if ( ( ent->svFlags & SVF_BROADCAST ) || ent->s.isPortalEnt ) {
			svEnt = SV_SvEntityForGentity( ent );
			assert( svEnt->snapshotCounter == sv.snapshotCounter );
		}
	}
#endif

	for ( int portalEntNum : portalEnts ) {
		gentity_t *portalEnt = SV_GentityNum( portalEntNum );
		SV_AddEntitiesVisibleFromPoint( portalEnt->s.origin2, frame, eNums, qtrue );
	}
	(void)bitvector;
	(void)l;
	(void)ent;
	(void)svEnt;
	(void)e;
}

/*
=============
SV_BuildClientSnapshot

Decides which entities are going to be visible to the client, and
copies off the playerstate and areabits.

This properly handles multiple recursive portals, but the render
currently doesn't.

For viewing through other player's eyes, clent can be something other than client->gentity
=============
*/
static void SV_BuildClientSnapshot( client_t *client, df3LocalSnapshot_t &frame ) {
	vec3_t						org;
	static snapshotEntityNumbers_t	entityNumbers;
	int							i;
	gentity_t					*ent;
	gentity_t					*clent;

	// bump the counter used to prevent double adding
	sv.snapshotCounter++;

	// clear everything in this snapshot
	entityNumbers.numSnapshotEntities = 0;
	entityNumbers.droppedEntities = 0;
	memset( frame.areamask, 0, sizeof( frame.areamask ) );

	clent = client->gentity;
	if ( !clent ) {
		return;
	}

	// grab the current playerState_t directly without bit-field truncation
	frame.ps = *clent->client;

	// find the client's viewpoint
	if ( VM_Call( CG_CAMERA_POS, org))
	{
	}
	else
	{
		VectorCopy( clent->client->origin, org );
		org[2] += clent->client->viewheight;

		if (frame.ps.leanofs != 0)
		{
			vec3_t	right;
			vec3_t v3ViewAngles;
			VectorCopy(clent->client->viewangles, v3ViewAngles);
			v3ViewAngles[2] += (float)frame.ps.leanofs/2;
			AngleVectors(v3ViewAngles, nullptr, right, nullptr);
			VectorMA(org, (float)frame.ps.leanofs, right, org);
		}
	}
	VectorCopy( org, frame.ps.serverViewOrg );
	VectorCopy( org, clent->client->serverViewOrg );

	// add all the entities directly visible to the eye, which
	// may include portal entities that merge other viewpoints
	SV_AddEntitiesVisibleFromPoint( org, &frame, &entityNumbers, qfalse );

	{
		static SV_SnapshotWarnState entCapWarn;
		if ( entityNumbers.droppedEntities > 0 ) {
			int suppressed = 0;
			if ( SV_SnapshotWarnShouldPrint( entCapWarn, SV_SNAPSHOT_WARN_INTERVAL, &suppressed ) ) {
				Com_Printf( S_COLOR_YELLOW "WARNING: snapshot entity cap exceeded (%d kept, %d dropped; max=%d%s)\n",
					entityNumbers.numSnapshotEntities, entityNumbers.droppedEntities,
					MAX_SNAPSHOT_ENTITIES,
					suppressed ? va( ", %d similar frame(s) suppressed", suppressed ) : "" );
			}
		} else {
			SV_SnapshotWarnReset( entCapWarn );
		}
	}

	// keep entity states sorted by entity number (also detects duplicate inclusion)
	qsort( entityNumbers.snapshotEntities, entityNumbers.numSnapshotEntities,
		sizeof( entityNumbers.snapshotEntities[0] ), SV_QsortEntityNumbers );

	// invert areabits into renderer mask
	for ( i = 0 ; i < MAX_MAP_AREA_BYTES/4 ; i++ ) {
		((int *)frame.areamask)[i] = ((int *)frame.areamask)[i] ^ -1;
	}

	// copy entity states directly into the snapshot
	frame.entities.clear();
	frame.entities.reserve( entityNumbers.numSnapshotEntities );
	for ( i = 0 ; i < entityNumbers.numSnapshotEntities ; i++ ) {
		ent = SV_GentityNum(entityNumbers.snapshotEntities[i]);
		frame.entities.push_back( ent->s );
	}
}

void SV_SendClientSnapshot( client_t *client ) {
	SV_UpdateServerCommandsToClient( client );

	df3SvToClMsg_t msg;
	msg.kind = df3SvToClKind::Snapshot;
	msg.snapshot.reliableAcknowledge = client->lastClientCommand;
	msg.snapshot.serverTime = sv.time;
	msg.snapshot.messageNum = client->snapshotSequence++;
	msg.snapshot.cmdNum = client->cmdNum;
	msg.snapshot.snapFlags = client->droppedCommands << 1;
	client->droppedCommands = qfalse;

	SV_BuildClientSnapshot( client, msg.snapshot );
	LocalLink_SendToClient( std::move( msg ) );
}

void SV_SendClientMessages( void ) {
	client_t *c = svs.clients;
	if ( !c || c->state != CS_ACTIVE ) {
		return;
	}

	SV_SendClientSnapshot( c );
}

