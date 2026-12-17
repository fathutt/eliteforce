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
#include "sv_snapshot_warn.h"
#include "core/local_link.h"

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

#define	MAX_SNAPSHOT_ENTITIES	1024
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
			float range = sv_sightRangeForLevel[sightLevel];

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

				if ( entDist > range )
				{//too far away to see them
					return qfalse;
				}
			}

			dot += (0.99f-dot)*entDist/range;//the farther away they are, the more in front they have to be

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

	for ( e = 0 ; e < ge->num_entities ; e++ ) {
		ent = SV_GentityNum(e);

		if (!ent->inuse) {
			continue;
		}

		if (ent->s.eFlags & EF_PERMANENT)
		{	// he's permanent, so don't send him down!
			continue;
		}

		if (ent->s.number != e) {
			Com_DPrintf ("FIXING ENT->S.NUMBER!!!\n");
			ent->s.number = e;
		}

		// never send entities that aren't linked in
		if ( !ent->linked ) {
			continue;
		}

		// entities can be flagged to explicitly not be sent to the client
		if ( ent->svFlags & SVF_NOCLIENT ) {
			continue;
		}

		svEnt = SV_SvEntityForGentity( ent );

		// don't double add an entity through portals
		if ( svEnt->snapshotCounter == sv.snapshotCounter ) {
			continue;
		}

		// broadcast entities are always sent, and so is the main player so we don't see noclip weirdness
		if ( ent->svFlags & SVF_BROADCAST || !e) {
			SV_AddEntToSnapshot( svEnt, ent, eNums );
			continue;
		}

		// isPortalEnt is Academy's and Outcast's gamecode never sets it.
		if (ent->s.isPortalEnt)
		{ //rww - portal entities are always sent as well
			SV_AddEntToSnapshot( svEnt, ent, eNums );
			continue;
		}

		if ( sightOn )
		{//force sight is on, sees through portals, so draw them always if in radius
			if ( SV_PlayerCanSeeEnt( ent, frame->ps.forcePowerLevel[FP_SEE] ) )
			{//entity is visible
				SV_AddEntToSnapshot( svEnt, ent, eNums );
				continue;
			}
		}

		// ignore if not touching a PV leaf
		// check area
		if ( !CM_AreasConnected( clientarea, svEnt->areanum ) ) {
			// doors can legally straddle two areas, so
			// we may need to check another one
			if ( !CM_AreasConnected( clientarea, svEnt->areanum2 ) ) {
				continue;		// blocked by a door
			}
		}

		bitvector = clientpvs;

		// check individual leafs
		if ( !svEnt->numClusters ) {
			continue;
		}
		l = 0;

		for ( i=0 ; i < svEnt->numClusters ; i++ ) {
			l = svEnt->clusternums[i];
			if ( bitvector[l >> 3] & (1 << (l&7) ) ) {
				break;
			}
		}

		// if we haven't found it to be visible,
		// check overflow clusters that coudln't be stored
		if ( i == svEnt->numClusters ) {
			if ( svEnt->lastCluster ) {
				for ( ; l <= svEnt->lastCluster ; l++ ) {
					if ( bitvector[l >> 3] & (1 << (l&7) ) ) {
						break;
					}
				}
				if ( l == svEnt->lastCluster ) {
					continue;		// not visible
				}
			} else {
				continue;
			}
		}

		// add it
		SV_AddEntToSnapshot( svEnt, ent, eNums );

		// if its a portal entity, add everything visible from its camera position
		if ( ent->svFlags & SVF_PORTAL ) {
			SV_AddEntitiesVisibleFromPoint( ent->s.origin2, frame, eNums, qtrue );
		}
	}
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
	snapshotEntityNumbers_t		entityNumbers;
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

