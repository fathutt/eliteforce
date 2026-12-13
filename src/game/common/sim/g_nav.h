/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef __G_NAV_H__
#define __G_NAV_H__

// Unified Recast/Detour navigation interface for both JA and JO (NAV-01).
// Replaces legacy per-game g_navigator*/g_nav* waypoint graphs.

#define WAYPOINT_NONE 0
#define MAX_RADIUS_CHECK 1024
#define YAW_ITERATIONS 16

extern bool navCalculatePaths;
extern bool NAVDEBUG_showNodes;
extern bool NAVDEBUG_showRadius;
extern bool NAVDEBUG_showEdges;
extern bool NAVDEBUG_showTestPath;
extern bool NAVDEBUG_showEnemyPath;
extern bool NAVDEBUG_showCombatPoints;
extern bool NAVDEBUG_showNavGoals;
extern bool NAVDEBUG_showCollision;
extern bool NAVDEBUG_showGrid;
extern bool NAVDEBUG_showNearest;
extern int NAVDEBUG_curGoal;
extern bool NAVDEBUG_showPointLines;

// Lifecycle
void NAV_ResetLevelState( void );
void NAV_Shutdown( void );
void NAV_LoadMap( const char *mapname );
void NAV_DecayDangerSenses( void );
void NAV_ShowDebugInfo( const vec3_t playerOrigin );

// Spawns & console command
void SP_waypoint( gentity_t *ent );
void SP_waypoint_small( gentity_t *ent );
void SP_waypoint_navgoal( gentity_t *ent );
void SP_waypoint_navgoal_8( gentity_t *ent );
void SP_waypoint_navgoal_4( gentity_t *ent );
void SP_waypoint_navgoal_2( gentity_t *ent );
void SP_waypoint_navgoal_1( gentity_t *ent );
void Svcmd_Nav_f( void );

// Core queries & movement helpers
qboolean NAV_HitNavGoal( vec3_t point, vec3_t mins, vec3_t maxs, vec3_t dest, int radius, qboolean flying );
qboolean NAV_CheckAhead( gentity_t *self, vec3_t end, trace_t &trace, int clipmask );
qboolean NAV_DirSafe( gentity_t *self, vec3_t dir, float dist );
qboolean NAV_MoveDirSafe( gentity_t *self, usercmd_t *cmd, float distScale = 1.0f );

// Debug draw (implemented in cgame/cg_nav_debug.h)
void CG_DrawNode( vec3_t origin, int type );
void CG_DrawEdge( vec3_t start, vec3_t end, int type );
void CG_DrawRadius( vec3_t origin, unsigned int radius, int type );
void CG_DrawCombatPoint( vec3_t origin, int type );

// Unified Game_Nav* entry points called by src/game/common/sim/ (shared by JA & JO)
void Game_NavClearWayEdges( gentity_t *ed );
void Game_NavOnSetOrigin( gentity_t *ent );
void Game_NavStartSearchBehavior( gentity_t *self, bState_t bSID );
void Game_NavRegisterDangerSense( gentity_t *self, int alertIndex );
qboolean Game_NavReachedGoal( gentity_t *self, gentity_t *goal, int radius, qboolean flying );
qboolean Game_NavReachedPoint( gentity_t *actor, const vec3_t &pt, float radius );
void Game_NavJumpBackUpFlee( gentity_t *self, vec3_t jumpDest, usercmd_t *cmd );
qboolean Game_NavMoveToGoal( qboolean tryStraight );
void Game_NavSpawnedCombatPoint( gentity_t *self );
void Game_NavFindCombatPointWaypoints( void );
qboolean Game_NavInSameRegionPoint( gentity_t *self, const vec3_t point );
qboolean Game_NavSafePathExists( const vec3_t start, const vec3_t stop, const vec3_t danger, float dangerDist );
qboolean Game_NavCanReachEnt( gentity_t *self, gentity_t *target );
int Game_NavNearestWaypoint( gentity_t *ent );
int Game_NavEstimatePathCost( int wp1, int wp2 );
int Game_NavChooseRandomNeighbor( int wp );
void Game_NavGetNodePosition( int wp, vec3_t out );
void Game_NavFollowLeaderMove( void );
qboolean Game_NavUseLegacyBSFlee( void );
qboolean Game_NavLegacyBSFlee( void );
void Game_NavClearPath( gentity_t *self );
void Game_NavWander( void );
void Game_NavFleeSteer( bool hasEscapePoint, bool &reachedEscapePoint, bool enemyRecentlySeen,
						float enemyTooCloseDist, bool inSurrender );
qboolean Game_NavDirSafe( gentity_t *self, vec3_t dir, float dist );
qboolean Game_NavMoveDirSafe( gentity_t *self, usercmd_t *cmd, float distScale );
qboolean Game_NavHasBeenBlockedFor( gentity_t *self, int64_t duration );
qboolean Game_NavJediTryJumpToEnemy( void );
qboolean Game_NavJediTryJumpBlocked( void );
qboolean Game_NavJediFollowLeaderJump( void );
void Game_NavSteerEvadeWithLeader( gentity_t *self, gentity_t *enemy, gentity_t *leader, usercmd_t *cmd );
void Game_NavSteerStop( gentity_t *self, usercmd_t *cmd );
qboolean Game_NavUsesNewNavSystem( void );
void Game_NavSteerSeek( gentity_t *ent, const vec3_t &dest, usercmd_t *cmd );
qboolean Game_NavPilotGotoVehicle( gentity_t *ent, gentity_t *vehicle, usercmd_t *cmd );
void Game_NavNextPosition( gentity_t *ent, const vec3_t fallback, vec3_t out );
void Game_NavTrooperSteer( gentity_t *actor, gentity_t *npc, gentity_t *fleeFrom, qboolean *atPos, usercmd_t *cmd );
void Game_NavAnimalSteer( gentity_t *ent, gentity_t *leader, qboolean charmedApproach, qboolean charmedDocile,
						  qboolean evadeThreat, usercmd_t *cmd );

#endif // __G_NAV_H__
