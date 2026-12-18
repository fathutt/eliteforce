/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "sim/g_local.h"
#include "sim/b_local.h"
#include "sim/g_nav.h"
#include "sim/g_nav_detour.h"
#include "sim/df3_script_iface.h"

#include <cmath>
#include <cstring>
#include <string>

extern void G_UcmdMoveForDir( gentity_t *self, usercmd_t *cmd, vec3_t dir );
extern void NPC_BSSearchStart( int homeWp, bState_t bState );
extern void NPC_SetAnim( gentity_t *ent, int setAnimParts, int anim, int setAnimFlags, int64_t iBlend );
extern qboolean NPC_UpdateAngles( qboolean doPitch, qboolean doYaw );
extern navInfo_t frameNavInfo;

bool navCalculatePaths = false;
bool NAVDEBUG_showNodes = false;
bool NAVDEBUG_showRadius = false;
bool NAVDEBUG_showEdges = false;
bool NAVDEBUG_showTestPath = false;
bool NAVDEBUG_showEnemyPath = false;
bool NAVDEBUG_showCombatPoints = false;
bool NAVDEBUG_showNavGoals = false;
bool NAVDEBUG_showCollision = false;
bool NAVDEBUG_showGrid = false;
bool NAVDEBUG_showNearest = false;
int NAVDEBUG_curGoal = 0;
bool NAVDEBUG_showPointLines = false;

namespace
{

constexpr int kMaxPathCorners = 32;
constexpr int kMaxDangers = 16;
constexpr int64_t kPathRecalcIntervalUs = DF3_MsToUs( 400 );
constexpr int64_t kDangerLifetimeUs = DF3_MsToUs( 5000 );

struct AgentPath
{
	bool valid = false;
	int64_t recalcTime = 0;
	vec3_t goalPos = { 0.0f, 0.0f, 0.0f };
	float corners[kMaxPathCorners * 3] = {};
	int count = 0;
	int cursor = 0;
};

struct DangerZone
{
	bool active = false;
	vec3_t origin = { 0.0f, 0.0f, 0.0f };
	float radius = 0.0f;
	int64_t expireTime = 0;
};

df3::nav::DetourRuntime g_detour;
AgentPath g_paths[MAX_GENTITIES];
DangerZone g_dangers[kMaxDangers];

float NavRand01()
{
	return Q_flrand( 0.0f, 1.0f );
}

void ClearAgentPath( int entNum )
{
	if ( entNum >= 0 && entNum < MAX_GENTITIES )
	{
		g_paths[entNum] = AgentPath{};
	}
}

void StopEntityMove( gentity_t *self, usercmd_t *cmd )
{
	if ( cmd )
	{
		cmd->forwardmove = 0;
		cmd->rightmove = 0;
		cmd->upmove = 0;
	}
	if ( self && self->client )
	{
		VectorClear( self->client->ps.moveDir );
	}
	if ( self && self->NPC )
	{
		self->NPC->desiredSpeed = 0;
	}
}

void ApplySteerDir( gentity_t *self, usercmd_t *cmd, const vec3_t rawDir, float distToGoal, bool flying )
{
	if ( !self || !self->client || !self->NPC || !cmd )
	{
		return;
	}

	vec3_t dir;
	VectorCopy( rawDir, dir );
	if ( !flying )
	{
		dir[2] = 0.0f;
	}
	if ( VectorNormalize( dir ) < 1e-4f )
	{
		StopEntityMove( self, cmd );
		return;
	}

	self->NPC->distToGoal = distToGoal;
	if ( ( self->NPC->aiFlags & NPCAI_WALKING ) || self->NPC->stats.runSpeed <= 0 )
	{
		cmd->buttons |= BUTTON_WALKING;
	}
	else
	{
		cmd->buttons &= ~BUTTON_WALKING;
	}

	vec3_t angles;
	vectoangles( dir, angles );
	VectorCopy( angles, self->NPC->lastPathAngles );
	self->NPC->desiredYaw = AngleNormalize360( angles[YAW] );
	self->NPC->desiredPitch = flying ? angles[PITCH] : 0.0f;

	if ( flying )
	{
		VectorCopy( dir, self->client->ps.moveDir );
		cmd->forwardmove = 127;
		cmd->rightmove = 0;
		cmd->upmove = (signed char)Com_Clamp( -127.0f, 127.0f, dir[2] * 127.0f );
	}
	else
	{
		G_UcmdMoveForDir( self, cmd, dir );
		cmd->upmove = 0;
	}

	VectorCopy( dir, frameNavInfo.direction );
	frameNavInfo.distance = distToGoal;
}

// Compute or update cached straight path for an agent and return the next steering point.
bool ComputeSteeringTarget( gentity_t *self, const vec3_t goalPos, vec3_t outTarget, bool &outUsingMesh )
{
	outUsingMesh = false;
	VectorCopy( goalPos, outTarget );
	if ( !self || !g_detour.IsLoaded() )
	{
		return true;
	}

	const int entNum = self->s.number;
	if ( entNum < 0 || entNum >= MAX_GENTITIES )
	{
		return true;
	}

	AgentPath &ap = g_paths[entNum];
	const int64_t sinceRecalc = level.time - ap.recalcTime;
	const bool timeWrapped = sinceRecalc < 0;
	constexpr int64_t kMinGoalMovedIntervalUs = DF3_MsToUs( 200 );
	const bool goalMoved =
		!ap.valid || ( ( timeWrapped || sinceRecalc >= kMinGoalMovedIntervalUs ) &&
					   DistanceSquared( ap.goalPos, goalPos ) > ( 24.0f * 24.0f ) );
	const bool expired = !ap.valid || timeWrapped || sinceRecalc >= kPathRecalcIntervalUs;
	if ( ( goalMoved || expired ) && ( timeWrapped || sinceRecalc >= kMinGoalMovedIntervalUs || ap.recalcTime == 0 ) )
	{
		ap.recalcTime = level.time;
		VectorCopy( goalPos, ap.goalPos );
		bool partial = false;
		int count = 0;
		if ( g_detour.FindStraightPath( self->currentOrigin, goalPos, ap.corners, kMaxPathCorners, count, &partial ) &&
			 count > 0 )
		{
			ap.valid = true;
			ap.count = count;
			ap.cursor = ( count > 1 ) ? 1 : 0;
		}
		else
		{
			ap.valid = false;
			return true; // fall back to direct steering when off-mesh (cooldown prevents per-tick A* retry)
		}
	}
	else if ( !ap.valid )
	{
		return true; // still inside failure cooldown; keep direct steering
	}

	// Advance past corners already reached.
	while ( ap.cursor < ap.count - 1 )
	{
		const float *c = &ap.corners[ap.cursor * 3];
		const float dx = c[0] - self->currentOrigin[0];
		const float dy = c[1] - self->currentOrigin[1];
		const float dz = std::fabs( c[2] - self->currentOrigin[2] );
		if ( ( dx * dx + dy * dy ) <= ( 20.0f * 20.0f ) && dz <= 56.0f )
		{
			++ap.cursor;
		}
		else
		{
			break;
		}
	}

	outUsingMesh = true;
	if ( ap.cursor < ap.count - 1 )
	{
		const float *c = &ap.corners[ap.cursor * 3];
		VectorSet( outTarget, c[0], c[1], c[2] );
	}
	else
	{
		VectorCopy( goalPos, outTarget );
	}
	return true;
}

// Local entity/obstacle avoidance and blocked detection.
void SteerWithAvoidance( gentity_t *self, const vec3_t targetPos, const vec3_t finalGoalPos, int ignoreEntNum,
						 usercmd_t *cmd, bool usingMesh )
{
	if ( !self || !self->client || !self->NPC || !cmd )
	{
		return;
	}

	const bool flying = ( self->client->moveType == MT_FLYSWIM );
	vec3_t dir;
	VectorSubtract( targetPos, self->currentOrigin, dir );
	const float distToFinal = Distance( self->currentOrigin, finalGoalPos );

	if ( !flying )
	{
		dir[2] = 0.0f;
	}
	if ( VectorNormalize( dir ) < 1e-4f )
	{
		StopEntityMove( self, cmd );
		return;
	}

	// Reset per-frame nav info.
	frameNavInfo = navInfo_t{};
	frameNavInfo.blocker = nullptr;

	// Short probe ahead for dynamic blockers (other NPCs, player, closed doors).
	vec3_t probeEnd;
	VectorMA( self->currentOrigin, 32.0f, dir, probeEnd );
	trace_t tr;
	gi.trace( &tr, self->currentOrigin, self->mins, self->maxs, probeEnd, self->s.number, self->clipmask,
			  (EG2_Collision)0, 0 );

	bool blocked = ( tr.fraction < 0.85f && tr.entityNum != ignoreEntNum && tr.entityNum != self->s.number );
	if ( blocked )
	{
		gentity_t *blocker = ( tr.entityNum < ENTITYNUM_WORLD ) ? &g_entities[tr.entityNum] : nullptr;
		frameNavInfo.blocker = blocker;
		frameNavInfo.flags |= NIF_COLLISION;
		if ( blocker )
		{
			frameNavInfo.flags |= NIF_BLOCKED;
			self->NPC->blockedEntity = blocker;
		}
		if ( ( self->NPC->aiFlags & NPCAI_BLOCKED ) == 0 )
		{
			self->NPC->blockedDebounceTime = level.time;
		}
		self->NPC->aiFlags |= NPCAI_BLOCKED;
		self->NPC->consecutiveBlockedMoves++;

		// Try sliding laterally around dynamic blocker (or refresh nav path on world hit).
		if ( !blocker && usingMesh )
		{
			ClearAgentPath( self->s.number );
		}
		const float side = ( self->NPC->avoidSide >= 0 ) ? 1.0f : -1.0f;
		vec3_t rightDir = { -dir[1] * side, dir[0] * side, 0.0f };
		vec3_t altDir;
		VectorMA( dir, 1.25f, rightDir, altDir );
		VectorNormalize( altDir );

		vec3_t altEnd;
		VectorMA( self->currentOrigin, 32.0f, altDir, altEnd );
		trace_t altTr;
		gi.trace( &altTr, self->currentOrigin, self->mins, self->maxs, altEnd, self->s.number, self->clipmask,
				  (EG2_Collision)0, 0 );
		if ( altTr.fraction > tr.fraction + 0.1f )
		{
			VectorCopy( altDir, dir );
		}
		else
		{
			self->NPC->avoidSide = ( side > 0.0f ) ? -1 : 1;
		}
	}
	else
	{
		self->NPC->aiFlags &= ~NPCAI_BLOCKED;
		self->NPC->blockedEntity = nullptr;
		self->NPC->consecutiveBlockedMoves = 0;
	}

	// Gently steer away from active danger zones (grenades/detpacks).
	for ( int i = 0; i < kMaxDangers; ++i )
	{
		if ( !g_dangers[i].active )
		{
			continue;
		}
		vec3_t away;
		VectorSubtract( self->currentOrigin, g_dangers[i].origin, away );
		away[2] = 0.0f;
		const float d = VectorNormalize( away );
		if ( d > 1.0f && d < g_dangers[i].radius )
		{
			VectorMA( dir, 1.5f, away, dir );
			VectorNormalize( dir );
		}
	}

	ApplySteerDir( self, cmd, dir, distToFinal, flying );
}

qboolean GoToPosition( gentity_t *self, const vec3_t goalPos, float goalRadius, int ignoreEntNum, usercmd_t *cmd )
{
	if ( !self || !self->client || !self->NPC )
	{
		return qfalse;
	}

	const qboolean flying = (qboolean)( self->client->moveType == MT_FLYSWIM );
	vec3_t gPos;
	VectorCopy( goalPos, gPos );
	if ( NAV_HitNavGoal( self->currentOrigin, self->mins, self->maxs, gPos, (int)goalRadius, flying ) )
	{
		ClearAgentPath( self->s.number );
		StopEntityMove( self, cmd );
		return qtrue;
	}

	vec3_t targetPos;
	bool usingMesh = false;
	ComputeSteeringTarget( self, goalPos, targetPos, usingMesh );
	SteerWithAvoidance( self, targetPos, goalPos, ignoreEntNum, cmd, usingMesh );
	return qtrue;
}

void SpawnNavGoalHelper( gentity_t *ent, int defaultRadius )
{
	const int radius = ( ent->radius ) ? (int)ent->radius : defaultRadius;
	VectorSet( ent->mins, -16, -16, -24 );
	VectorSet( ent->maxs, 16, 16, 32 );
	ent->s.origin[2] += 0.125f;
	if ( !( ent->spawnflags & 2 ) && !( ent->spawnflags & 1 ) )
	{
		trace_t tr;
		vec3_t dest;
		VectorSet( dest, ent->s.origin[0], ent->s.origin[1], ent->s.origin[2] - 128.0f );
		gi.trace( &tr, ent->s.origin, ent->mins, ent->maxs, dest, ent->s.number, MASK_NPCSOLID, (EG2_Collision)0, 0 );
		if ( !tr.startsolid && !tr.allsolid && tr.fraction < 1.0f )
		{
			VectorCopy( tr.endpos, ent->s.origin );
		}
	}
	if ( ent->targetname && ent->targetname[0] )
	{
		TAG_Add( ent->targetname, nullptr, ent->s.origin, ent->s.angles, radius, RTF_NAVGOAL );
	}
	G_FreeEntity( ent );
}

} // namespace

void NAV_ResetLevelState( void )
{
	g_detour.Clear();
	for ( int i = 0; i < MAX_GENTITIES; ++i )
	{
		g_paths[i] = AgentPath{};
	}
	for ( int i = 0; i < kMaxDangers; ++i )
	{
		g_dangers[i] = DangerZone{};
	}
	navCalculatePaths = false;
	NAVDEBUG_showNodes = false;
	NAVDEBUG_showRadius = false;
	NAVDEBUG_showEdges = false;
	NAVDEBUG_showTestPath = false;
	NAVDEBUG_showEnemyPath = false;
	NAVDEBUG_showCombatPoints = false;
	NAVDEBUG_showNavGoals = false;
	NAVDEBUG_showCollision = false;
	NAVDEBUG_showGrid = false;
	NAVDEBUG_showNearest = false;
	NAVDEBUG_curGoal = 0;
	NAVDEBUG_showPointLines = false;
}

void NAV_Shutdown( void )
{
	NAV_ResetLevelState();
}

void NAV_LoadMap( const char *mapname )
{
	g_detour.Clear();
	for ( int i = 0; i < MAX_GENTITIES; ++i )
	{
		g_paths[i] = AgentPath{};
	}
	if ( !mapname || !mapname[0] )
	{
		return;
	}

	const char *path = va( "level/%s.dfnav", mapname );
	void *buf = nullptr;
	const int len = gi.FS_ReadFile( path, &buf );
	if ( len <= 0 || !buf )
	{
		if ( buf )
		{
			gi.FS_FreeFile( buf );
		}
		gi.Printf( "Nav: %s not found; using direct steering fallback\n", path );
		return;
	}

	std::string err;
	const bool ok = g_detour.LoadFromMemory( static_cast<const uint8_t *>( buf ), (size_t)len, err );
	gi.FS_FreeFile( buf );
	if ( !ok )
	{
		gi.Printf( S_COLOR_RED "ERROR: Nav: failed to load %s: %s\n", path, err.c_str() );
		return;
	}

	gi.Printf( "Nav: loaded %s (%u tiles, %u polys)\n", path, g_detour.TileCount(), g_detour.PolyCount() );
}

void NAV_DecayDangerSenses( void )
{
	for ( int i = 0; i < kMaxDangers; ++i )
	{
		if ( g_dangers[i].active && g_dangers[i].expireTime <= level.time )
		{
			g_dangers[i].active = false;
		}
	}
}

void NAV_ShowDebugInfo( const vec3_t playerOrigin )
{
	(void)playerOrigin;
	if ( NAVDEBUG_showNavGoals )
	{
		TAG_ShowTags( RTF_NAVGOAL );
	}
	if ( NAVDEBUG_showCombatPoints )
	{
		for ( int i = 0; i < level.numCombatPoints; ++i )
		{
			CG_DrawCombatPoint( level.combatPoints[i].origin, 0 );
		}
	}
	if ( NAVDEBUG_showEdges || NAVDEBUG_showNodes )
	{
		for ( int i = 0; i < globals.num_entities; ++i )
		{
			if ( !PInUse( i ) || !g_paths[i].valid )
			{
				continue;
			}
			const AgentPath &ap = g_paths[i];
			for ( int c = 0; c + 1 < ap.count; ++c )
			{
				vec3_t a = { ap.corners[c * 3 + 0], ap.corners[c * 3 + 1], ap.corners[c * 3 + 2] + 8.0f };
				vec3_t b = { ap.corners[( c + 1 ) * 3 + 0], ap.corners[( c + 1 ) * 3 + 1],
							 ap.corners[( c + 1 ) * 3 + 2] + 8.0f };
				CG_DrawEdge( a, b, EDGE_PATH );
			}
		}
	}
}

void SP_waypoint( gentity_t *ent )
{
	// Legacy graph waypoints are replaced by offline Recast .dfnav (NAV-01).
	G_FreeEntity( ent );
}

void SP_waypoint_small( gentity_t *ent )
{
	G_FreeEntity( ent );
}

void SP_waypoint_navgoal( gentity_t *ent ) { SpawnNavGoalHelper( ent, 12 ); }
void SP_waypoint_navgoal_8( gentity_t *ent ) { SpawnNavGoalHelper( ent, 8 ); }
void SP_waypoint_navgoal_4( gentity_t *ent ) { SpawnNavGoalHelper( ent, 4 ); }
void SP_waypoint_navgoal_2( gentity_t *ent ) { SpawnNavGoalHelper( ent, 2 ); }
void SP_waypoint_navgoal_1( gentity_t *ent ) { SpawnNavGoalHelper( ent, 1 ); }

void Svcmd_Nav_f( void )
{
	const char *cmd = gi.argv( 1 );
	if ( !cmd || !cmd[0] || Q_stricmp( cmd, "info" ) == 0 )
	{
		gi.Printf( "Nav (Detour): loaded=%d tiles=%u polys=%u\n", g_detour.IsLoaded() ? 1 : 0, g_detour.TileCount(),
				   g_detour.PolyCount() );
	}
	else if ( Q_stricmp( cmd, "show" ) == 0 || Q_stricmp( cmd, "edges" ) == 0 || Q_stricmp( cmd, "nodes" ) == 0 )
	{
		NAVDEBUG_showEdges = !NAVDEBUG_showEdges;
		NAVDEBUG_showNodes = NAVDEBUG_showEdges;
		gi.Printf( "Nav debug paths: %s\n", NAVDEBUG_showEdges ? "ON" : "OFF" );
	}
	else if ( Q_stricmp( cmd, "collision" ) == 0 )
	{
		NAVDEBUG_showCollision = !NAVDEBUG_showCollision;
		gi.Printf( "Nav debug collision: %s\n", NAVDEBUG_showCollision ? "ON" : "OFF" );
	}
	else if ( Q_stricmp( cmd, "goals" ) == 0 )
	{
		NAVDEBUG_showNavGoals = !NAVDEBUG_showNavGoals;
		gi.Printf( "Nav debug goals: %s\n", NAVDEBUG_showNavGoals ? "ON" : "OFF" );
	}
	else if ( Q_stricmp( cmd, "combatpoints" ) == 0 )
	{
		NAVDEBUG_showCombatPoints = !NAVDEBUG_showCombatPoints;
		gi.Printf( "Nav debug combatpoints: %s\n", NAVDEBUG_showCombatPoints ? "ON" : "OFF" );
	}
	else
	{
		gi.Printf( "usage: nav [info|show|collision|goals|combatpoints]\n" );
	}
}

void NPC_SetMoveGoal( gentity_t *ent, vec3_t point, int radius, qboolean isNavGoal, int combatPoint, gentity_t *targetEnt )
{
	if ( !ent || !ent->NPC || !ent->NPC->tempGoal )
	{
		return;
	}

	VectorCopy( point, ent->NPC->tempGoal->currentOrigin );
	VectorCopy( ent->mins, ent->NPC->tempGoal->mins );
	VectorCopy( ent->maxs, ent->NPC->tempGoal->maxs );

	ent->NPC->tempGoal->target = nullptr;
	ent->NPC->tempGoal->clipmask = ent->clipmask;
	ent->NPC->tempGoal->svFlags &= ~SVF_NAVGOAL;
	ent->NPC->tempGoal->waypoint = ( targetEnt && targetEnt->waypoint != WAYPOINT_NONE ) ? targetEnt->waypoint : WAYPOINT_NONE;
	ent->NPC->tempGoal->noWaypointTime = 0;

	if ( isNavGoal )
	{
		assert( ent->NPC->tempGoal->owner );
		ent->NPC->tempGoal->svFlags |= SVF_NAVGOAL;
	}

	ent->NPC->tempGoal->combatPoint = combatPoint;
	ent->NPC->tempGoal->enemy = targetEnt;
	ent->NPC->goalEntity = ent->NPC->tempGoal;
	ent->NPC->goalRadius = (float)radius;
	ent->NPC->aiFlags &= ~NPCAI_STOP_AT_LOS;
	ClearAgentPath( ent->s.number );

	gi.linkentity( ent->NPC->goalEntity );
}

qboolean NAV_HitNavGoal( vec3_t point, vec3_t mins, vec3_t maxs, vec3_t dest, int radius, qboolean flying )
{
	if ( radius > 0 )
	{
		vec3_t dmins, dmaxs, pmins, pmaxs;
		VectorSet( dmins, -radius, -radius, -radius );
		VectorSet( dmaxs, radius, radius, radius );
		VectorAdd( dest, dmins, dmins );
		VectorAdd( dest, dmaxs, dmaxs );
		VectorAdd( point, mins, pmins );
		VectorAdd( point, maxs, pmaxs );

		if ( !flying )
		{
			pmins[2] -= 16.0f;
			pmaxs[2] += 16.0f;
		}
		if ( G_BoundsOverlap( pmins, pmaxs, dmins, dmaxs ) )
		{
			return qtrue;
		}
	}

	const float dx = point[0] - dest[0];
	const float dy = point[1] - dest[1];
	const float dz = flying ? ( point[2] - dest[2] ) : 0.0f;
	const float effR = ( radius > 0 ) ? (float)radius : 24.0f;
	if ( !flying && std::fabs( point[2] - dest[2] ) > 64.0f )
	{
		return qfalse;
	}
	return ( ( dx * dx + dy * dy + dz * dz ) <= ( effR * effR ) ) ? qtrue : qfalse;
}

qboolean NAV_CheckAhead( gentity_t *self, vec3_t end, trace_t &trace, int clipmask )
{
	if ( !self )
	{
		return qfalse;
	}
	vec3_t mins;
	VectorCopy( self->mins, mins );
	mins[2] += STEPSIZE;
	if ( mins[2] > self->maxs[2] )
	{
		mins[2] = self->maxs[2];
	}
	gi.trace( &trace, self->currentOrigin, mins, self->maxs, end, self->s.number, clipmask, (EG2_Collision)0, 0 );
	if ( trace.startsolid && ( trace.contents & CONTENTS_BOTCLIP ) )
	{
		gi.trace( &trace, self->currentOrigin, mins, self->maxs, end, self->s.number,
				  ( clipmask & ~CONTENTS_BOTCLIP ), (EG2_Collision)0, 0 );
	}
	return ( trace.fraction == 1.0f && !trace.startsolid && !trace.allsolid ) ? qtrue : qfalse;
}

qboolean NAV_DirSafe( gentity_t *self, vec3_t dir, float dist )
{
	if ( !self )
	{
		return qfalse;
	}
	vec3_t end;
	VectorMA( self->currentOrigin, dist, dir, end );
	if ( g_detour.IsLoaded() )
	{
		float t = 0.0f;
		if ( g_detour.Raycast( self->currentOrigin, end, t ) && t < 0.9f )
		{
			return qfalse;
		}
	}
	trace_t tr;
	if ( !NAV_CheckAhead( self, end, tr, self->clipmask ) )
	{
		return qfalse;
	}
	// Drop check to avoid stepping off cliffs.
	vec3_t dropEnd;
	VectorCopy( end, dropEnd );
	dropEnd[2] -= 128.0f;
	gi.trace( &tr, end, self->mins, self->maxs, dropEnd, self->s.number, MASK_NPCSOLID, (EG2_Collision)0, 0 );
	return ( tr.fraction < 1.0f && !tr.startsolid ) ? qtrue : qfalse;
}

qboolean NAV_MoveDirSafe( gentity_t *self, usercmd_t *cmd, float distScale )
{
	if ( !self || !cmd )
	{
		return qtrue;
	}
	if ( !cmd->forwardmove && !cmd->rightmove )
	{
		return qtrue;
	}
	vec3_t fwd, right, dir;
	AngleVectors( self->currentAngles, fwd, right, nullptr );
	VectorScale( fwd, (float)cmd->forwardmove, dir );
	VectorMA( dir, (float)cmd->rightmove, right, dir );
	dir[2] = 0.0f;
	if ( VectorNormalize( dir ) < 1e-4f )
	{
		return qtrue;
	}
	return NAV_DirSafe( self, dir, 48.0f * distScale );
}

// =========================================================================
// Unified Game_Nav* entry points
// =========================================================================

void Game_NavClearWayEdges( gentity_t *ed )
{
	(void)ed;
	// Clear cached agent paths when a breakable/door opens so NPCs re-plan.
	for ( int i = 0; i < MAX_GENTITIES; ++i )
	{
		g_paths[i].recalcTime = 0;
	}
}

void Game_NavOnSetOrigin( gentity_t *ent )
{
	if ( !ent )
	{
		return;
	}
	ent->waypoint = WAYPOINT_NONE;
	ent->lastWaypoint = WAYPOINT_NONE;
	ClearAgentPath( ent->s.number );
}

void Game_NavStartSearchBehavior( gentity_t *self, bState_t bSID )
{
	if ( !self )
	{
		return;
	}
	if ( self->waypoint == WAYPOINT_NONE )
	{
		self->waypoint = Game_NavNearestWaypoint( self );
	}
	if ( self->waypoint != WAYPOINT_NONE )
	{
		NPC_BSSearchStart( self->waypoint, bSID );
	}
}

void Game_NavRegisterDangerSense( gentity_t *self, int alertIndex )
{
	(void)self;
	if ( alertIndex < 0 || alertIndex >= MAX_ALERT_EVENTS )
	{
		return;
	}
	const alertEvent_t &ev = level.alertEvents[alertIndex];
	int slot = 0;
	for ( int i = 0; i < kMaxDangers; ++i )
	{
		if ( !g_dangers[i].active )
		{
			slot = i;
			break;
		}
		if ( g_dangers[i].expireTime < g_dangers[slot].expireTime )
		{
			slot = i;
		}
	}
	g_dangers[slot].active = true;
	VectorCopy( ev.position, g_dangers[slot].origin );
	g_dangers[slot].radius = ( ev.radius > 64.0f ) ? ev.radius : 128.0f;
	g_dangers[slot].expireTime = level.time + kDangerLifetimeUs;
}

qboolean Game_NavReachedGoal( gentity_t *self, gentity_t *goal, int radius, qboolean flying )
{
	if ( !self || !goal )
	{
		return qfalse;
	}
	return NAV_HitNavGoal( self->currentOrigin, self->mins, self->maxs, goal->currentOrigin, radius, flying );
}

qboolean Game_NavReachedPoint( gentity_t *actor, const vec3_t &pt, float radius )
{
	if ( !actor )
	{
		return qfalse;
	}
	vec3_t dest;
	VectorCopy( pt, dest );
	const qboolean flying = (qboolean)( actor->client && actor->client->moveType == MT_FLYSWIM );
	return NAV_HitNavGoal( actor->currentOrigin, actor->mins, actor->maxs, dest, (int)radius, flying );
}

void Game_NavJumpBackUpFlee( gentity_t *self, vec3_t jumpDest, usercmd_t *cmd )
{
	if ( !self || !cmd )
	{
		return;
	}
	vec3_t fleeDir;
	VectorSubtract( self->currentOrigin, jumpDest, fleeDir );
	ApplySteerDir( self, cmd, fleeDir, 256.0f, false );
}

qboolean Game_NavMoveToGoal( qboolean tryStraight )
{
	(void)tryStraight;
	if ( !NPC || !NPCInfo || !NPCInfo->goalEntity )
	{
		return qfalse;
	}
	return GoToPosition( NPC, NPCInfo->goalEntity->currentOrigin, NPCInfo->goalRadius,
						 NPCInfo->goalEntity->s.number, &ucmd );
}

void Game_NavSpawnedCombatPoint( gentity_t *self )
{
	(void)self;
}

void Game_NavFindCombatPointWaypoints( void )
{
	for ( int i = 0; i < level.numCombatPoints; ++i )
	{
		dtPolyRef ref = 0;
		float nearest[3];
		if ( g_detour.FindNearestPoly( level.combatPoints[i].origin, ref, nearest ) )
		{
			level.combatPoints[i].waypoint = (int)ref;
		}
		else
		{
			level.combatPoints[i].waypoint = WAYPOINT_NONE;
		}
	}
}

qboolean Game_NavInSameRegionPoint( gentity_t *self, const vec3_t point )
{
	if ( !self )
	{
		return qfalse;
	}
	return g_detour.AreConnected( self->currentOrigin, point ) ? qtrue : qfalse;
}

qboolean Game_NavSafePathExists( const vec3_t start, const vec3_t stop, const vec3_t danger, float dangerDist )
{
	return g_detour.SafePathExists( start, stop, danger, dangerDist ) ? qtrue : qfalse;
}

qboolean Game_NavCanReachEnt( gentity_t *self, gentity_t *target )
{
	if ( !self || !target )
	{
		return qfalse;
	}
	return g_detour.AreConnected( self->currentOrigin, target->currentOrigin ) ? qtrue : qfalse;
}

int Game_NavNearestWaypoint( gentity_t *ent )
{
	if ( !ent )
	{
		return WAYPOINT_NONE;
	}
	dtPolyRef ref = 0;
	float nearest[3];
	if ( g_detour.FindNearestPoly( ent->currentOrigin, ref, nearest ) )
	{
		ent->waypoint = (int)ref;
		return (int)ref;
	}
	return WAYPOINT_NONE;
}

int Game_NavEstimatePathCost( int wp1, int wp2 )
{
	if ( !g_detour.IsLoaded() )
	{
		return 0;
	}
	return g_detour.EstimatePathCost( (dtPolyRef)wp1, (dtPolyRef)wp2 );
}

int Game_NavChooseRandomNeighbor( int wp )
{
	return (int)g_detour.ChooseRandomNeighbor( (dtPolyRef)wp, NavRand01 );
}

void Game_NavGetNodePosition( int wp, vec3_t out )
{
	if ( !g_detour.GetPolyCenter( (dtPolyRef)wp, out ) )
	{
		VectorClear( out );
	}
}

void Game_NavFollowLeaderMove( void )
{
	if ( !NPC || !NPC->client || !NPC->client->leader || !NPCInfo )
	{
		return;
	}
	gentity_t *leader = NPC->client->leader;
	const float followDist = NPCInfo->followDist ? NPCInfo->followDist : 110.0f;
	if ( leader->client && leader->client->ps.groundEntityNum != ENTITYNUM_NONE )
	{
		if ( Distance( NPC->currentOrigin, leader->currentOrigin ) < 65.0f )
		{
			vec3_t away;
			VectorSubtract( NPC->currentOrigin, leader->currentOrigin, away );
			ApplySteerDir( NPC, &ucmd, away, 65.0f, false );
		}
		else
		{
			GoToPosition( NPC, leader->currentOrigin, followDist, leader->s.number, &ucmd );
		}
	}
	else
	{
		StopEntityMove( NPC, &ucmd );
	}
}

qboolean Game_NavUseLegacyBSFlee( void ) { return qfalse; }
qboolean Game_NavLegacyBSFlee( void ) { return qfalse; }

void Game_NavClearPath( gentity_t *self )
{
	if ( self )
	{
		ClearAgentPath( self->s.number );
	}
}

void Game_NavWander( void )
{
	if ( !NPC || !NPCInfo )
	{
		return;
	}
	const int entNum = NPC->s.number;
	bool needTarget = !g_paths[entNum].valid ||
					  NAV_HitNavGoal( NPC->currentOrigin, NPC->mins, NPC->maxs, g_paths[entNum].goalPos, 24, qfalse ) ||
					  ( ( NPCInfo->aiFlags & NPCAI_BLOCKED ) &&
						( level.time - NPCInfo->blockedDebounceTime ) > DF3_MsToUs( 1000 ) );
	if ( needTarget )
	{
		if ( NPCInfo->investigateDebounceTime < level.time )
		{
			NPCInfo->aiFlags &= ~( NPCAI_OFF_PATH | NPCAI_WALKING );
			if ( Q_irand( 0, 10 ) < 9 )
			{
				if ( Q_irand( 0, 1 ) == 0 )
				{
					NPCInfo->aiFlags |= NPCAI_WALKING;
				}
				NPCInfo->investigateDebounceTime = level.time + DF3_MsToUs( Q_irand( 3000, 10000 ) );
				vec3_t dest;
				if ( g_detour.FindRandomPointAround( NPC->currentOrigin, 384.0f, dest, NavRand01 ) )
				{
					GoToPosition( NPC, dest, 24.0f, ENTITYNUM_NONE, &ucmd );
				}
				else
				{
					StopEntityMove( NPC, &ucmd );
				}
			}
			else
			{
				ClearAgentPath( entNum );
				NPCInfo->investigateDebounceTime = level.time + DF3_MsToUs( Q_irand( 2000, 10000 ) );
				NPC_SetAnim( NPC, SETANIM_BOTH, ( Q_irand( 0, 1 ) == 0 ) ? BOTH_GUARD_LOOKAROUND1 : BOTH_GUARD_IDLE1,
							 SETANIM_FLAG_NORMAL, SETANIM_BLEND_DEFAULT );
				StopEntityMove( NPC, &ucmd );
			}
		}
		else
		{
			StopEntityMove( NPC, &ucmd );
		}
	}
	else
	{
		GoToPosition( NPC, g_paths[entNum].goalPos, 24.0f, ENTITYNUM_NONE, &ucmd );
	}
	NPC_UpdateAngles( qtrue, qtrue );
}

void Game_NavFleeSteer( bool hasEscapePoint, bool &reachedEscapePoint, bool enemyRecentlySeen,
						float enemyTooCloseDist, bool inSurrender )
{
	if ( !NPC || !NPCInfo )
	{
		return;
	}
	if ( hasEscapePoint && NPCInfo->goalEntity &&
		 Game_NavReachedGoal( NPC, NPCInfo->goalEntity, (int)NPCInfo->goalRadius, qfalse ) )
	{
		if ( G_TaskIDPending( NPC, TID_MOVE_NAV ) )
		{
			G_TaskIDComplete( NPC, TID_MOVE_NAV );
		}
		reachedEscapePoint = true;
	}

	if ( enemyRecentlySeen && NPC->enemy &&
		 Distance( NPC->enemy->currentOrigin, NPC->currentOrigin ) < enemyTooCloseDist )
	{
		vec3_t away;
		VectorSubtract( NPC->currentOrigin, NPC->enemy->currentOrigin, away );
		ApplySteerDir( NPC, &ucmd, away, enemyTooCloseDist, false );
	}
	else if ( reachedEscapePoint || inSurrender )
	{
		StopEntityMove( NPC, &ucmd );
	}
	else if ( hasEscapePoint && NPCInfo->goalEntity )
	{
		GoToPosition( NPC, NPCInfo->goalEntity->currentOrigin, NPCInfo->goalRadius, NPCInfo->goalEntity->s.number,
					  &ucmd );
	}
	else if ( enemyRecentlySeen && NPC->enemy )
	{
		const int entNum = NPC->s.number;
		bool reuseFleeGoal = false;
		if ( entNum >= 0 && entNum < MAX_GENTITIES && g_paths[entNum].valid &&
			 ( level.time - g_paths[entNum].recalcTime ) >= 0 &&
			 ( level.time - g_paths[entNum].recalcTime ) < kPathRecalcIntervalUs &&
			 !NAV_HitNavGoal( NPC->currentOrigin, NPC->mins, NPC->maxs, g_paths[entNum].goalPos, 32, qfalse ) )
		{
			reuseFleeGoal = true;
		}
		if ( reuseFleeGoal )
		{
			GoToPosition( NPC, g_paths[entNum].goalPos, 32.0f, ENTITYNUM_NONE, &ucmd );
		}
		else
		{
			vec3_t fleeDest;
			if ( g_detour.FindFarthestPointFrom( NPC->currentOrigin, NPC->enemy->currentOrigin, 512.0f, fleeDest,
												 NavRand01 ) )
			{
				GoToPosition( NPC, fleeDest, 32.0f, ENTITYNUM_NONE, &ucmd );
			}
			else
			{
				vec3_t away;
				VectorSubtract( NPC->currentOrigin, NPC->enemy->currentOrigin, away );
				ApplySteerDir( NPC, &ucmd, away, 256.0f, false );
			}
		}
	}
	else
	{
		StopEntityMove( NPC, &ucmd );
	}
}

qboolean Game_NavDirSafe( gentity_t *self, vec3_t dir, float dist ) { return NAV_DirSafe( self, dir, dist ); }
qboolean Game_NavMoveDirSafe( gentity_t *self, usercmd_t *cmd, float distScale )
{
	return NAV_MoveDirSafe( self, cmd, distScale );
}

qboolean Game_NavHasBeenBlockedFor( gentity_t *self, int64_t duration )
{
	if ( !self || !self->NPC || !( self->NPC->aiFlags & NPCAI_BLOCKED ) )
	{
		return qfalse;
	}
	return ( ( level.time - self->NPC->blockedDebounceTime ) >= duration ) ? qtrue : qfalse;
}

qboolean Game_NavJediTryJumpToEnemy( void ) { return qfalse; }
qboolean Game_NavJediTryJumpBlocked( void ) { return qfalse; }
qboolean Game_NavJediFollowLeaderJump( void ) { return qfalse; }

void Game_NavSteerEvadeWithLeader( gentity_t *self, gentity_t *enemy, gentity_t *leader, usercmd_t *cmd )
{
	(void)leader;
	if ( !self || !enemy || !cmd )
	{
		return;
	}
	vec3_t away;
	VectorSubtract( self->currentOrigin, enemy->currentOrigin, away );
	ApplySteerDir( self, cmd, away, 128.0f, false );
}

void Game_NavSteerStop( gentity_t *self, usercmd_t *cmd )
{
	StopEntityMove( self, cmd );
}

qboolean Game_NavUsesNewNavSystem( void )
{
	// Both JA and JO use ClientAlterSpeed + ps.moveDir via G_UcmdMoveForDir.
	return qfalse;
}

void Game_NavSteerSeek( gentity_t *ent, const vec3_t &dest, usercmd_t *cmd )
{
	GoToPosition( ent, dest, 24.0f, ENTITYNUM_NONE, cmd );
}

qboolean Game_NavPilotGotoVehicle( gentity_t *ent, gentity_t *vehicle, usercmd_t *cmd )
{
	if ( !ent || !vehicle )
	{
		return qfalse;
	}
	if ( Game_NavReachedGoal( ent, vehicle, 80, qfalse ) )
	{
		StopEntityMove( ent, cmd );
		return qtrue;
	}
	GoToPosition( ent, vehicle->currentOrigin, 80.0f, vehicle->s.number, cmd );
	return qfalse;
}

void Game_NavNextPosition( gentity_t *ent, const vec3_t fallback, vec3_t out )
{
	if ( ent && ent->s.number >= 0 && ent->s.number < MAX_GENTITIES && g_paths[ent->s.number].valid )
	{
		const AgentPath &ap = g_paths[ent->s.number];
		const int idx = ( ap.cursor < ap.count ) ? ap.cursor : ( ap.count - 1 );
		if ( idx >= 0 )
		{
			VectorSet( out, ap.corners[idx * 3 + 0], ap.corners[idx * 3 + 1], ap.corners[idx * 3 + 2] );
			return;
		}
	}
	VectorCopy( fallback, out );
}

void Game_NavTrooperSteer( gentity_t *actor, gentity_t *npc, gentity_t *fleeFrom, qboolean *atPos, usercmd_t *cmd )
{
	if ( !actor || !atPos )
	{
		return;
	}
	if ( fleeFrom )
	{
		vec3_t away;
		VectorSubtract( actor->currentOrigin, fleeFrom->currentOrigin, away );
		ApplySteerDir( actor, cmd, away, 128.0f, false );
		*atPos = qfalse;
		return;
	}
	if ( *atPos )
	{
		ClearAgentPath( actor->s.number );
		StopEntityMove( actor, cmd );
		return;
	}
	gentity_t *mover = npc ? npc : actor;
	const qboolean ok = GoToPosition( mover, actor->pos1, 16.0f, ENTITYNUM_NONE, cmd );
	if ( !ok || Game_NavReachedPoint( mover, actor->pos1, 16.0f ) ||
		 ( level.time - actor->lastMoveTime ) > DF3_MsToUs( 4000 ) )
	{
		*atPos = qtrue;
	}
}

void Game_NavAnimalSteer( gentity_t *ent, gentity_t *leader, qboolean charmedApproach, qboolean charmedDocile,
						  qboolean evadeThreat, usercmd_t *cmd )
{
	if ( !ent || !ent->NPC )
	{
		return;
	}
	if ( charmedApproach )
	{
		GoToPosition( ent, ent->NPC->investigateGoal, 24.0f, ENTITYNUM_NONE, cmd );
	}
	else if ( charmedDocile )
	{
		ClearAgentPath( ent->s.number );
		StopEntityMove( ent, cmd );
	}
	else if ( evadeThreat )
	{
		ClearAgentPath( ent->s.number );
		vec3_t away;
		VectorSubtract( ent->currentOrigin, ent->NPC->investigateGoal, away );
		ApplySteerDir( ent, cmd, away, 256.0f, false );
	}
	else if ( leader && leader != ent )
	{
		if ( ( level.time - leader->lastMoveTime ) > DF3_MsToUs( 500 ) &&
			 Distance( ent->currentOrigin, leader->currentOrigin ) < 150.0f )
		{
			StopEntityMove( ent, cmd );
		}
		else
		{
			GoToPosition( ent, leader->currentOrigin, 100.0f, leader->s.number, cmd );
		}
	}
	else
	{
		// Lightweight animal wander on navmesh.
		if ( ent->NPC->investigateDebounceTime < level.time )
		{
			ent->NPC->investigateDebounceTime = level.time + DF3_MsToUs( Q_irand( 3000, 9000 ) );
			vec3_t dest;
			if ( g_detour.FindRandomPointAround( ent->currentOrigin, 256.0f, dest, NavRand01 ) )
			{
				GoToPosition( ent, dest, 24.0f, ENTITYNUM_NONE, cmd );
			}
			else
			{
				StopEntityMove( ent, cmd );
			}
		}
		else if ( g_paths[ent->s.number].valid )
		{
			GoToPosition( ent, g_paths[ent->s.number].goalPos, 24.0f, ENTITYNUM_NONE, cmd );
		}
		else
		{
			StopEntityMove( ent, cmd );
		}
	}
}
