/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3 (GPLv2-only).
===========================================================================
*/

// Jedi Outcast per-game spawn table additions for src/game/common/game/g_spawn.cpp (ARC-03b, NAV-01).

#ifndef __G_SPAWN_TABLE_H__
#define __G_SPAWN_TABLE_H__

void SP_waypoint_navgoal_8( gentity_t *self );
void SP_waypoint_navgoal_4( gentity_t *self );
void SP_waypoint_navgoal_2( gentity_t *self );
void SP_waypoint_navgoal_1( gentity_t *self );

#define DF3_GAME_SPAWNS \
	{"waypoint_navgoal_8", SP_waypoint_navgoal_8}, \
	{"waypoint_navgoal_4", SP_waypoint_navgoal_4}, \
	{"waypoint_navgoal_2", SP_waypoint_navgoal_2}, \
	{"waypoint_navgoal_1", SP_waypoint_navgoal_1},

#endif // __G_SPAWN_TABLE_H__
