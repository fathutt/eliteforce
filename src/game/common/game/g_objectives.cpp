/*
===========================================================================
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

//g_objectives.cpp
//reads in ext_data\objectives.dat to objectives[]

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// WHAT KEPT IT APART WAS ONE INCLUDE LINE, and the line was Outcast's
// precompiled-header organiser, g_headers.h - a file Academy does not have at
// all. Once that line is set aside the two versions are identical, every line
// of them. The organiser pulls in g_local.h, teams.h, b_local.h, g_functions.h,
// g_nav.h, g_navigator.h and two cgame headers; Academy compiles this same code
// with only what is named below, so nothing here needed the rest.
//
// The includes are written with their directory, which is what lets one file
// serve two trees: ${JADir} and ${JODir} each come first on their own build's
// include path, so "game/b_local.h" resolves into whichever game is being
// compiled.
#include "game/g_local.h"
#include "game/g_items.h"

#define	G_OBJECTIVES_CPP

#include "game/objectives.h"
#include "game/g_functions.h"
#include "core/saved_game_helper.h"

qboolean	missionInfo_Updated;

void G_ResetObjectivesState( void )
{
	missionInfo_Updated = qfalse;
}


/*
============
OBJ_SetPendingObjectives
============
*/
void OBJ_SetPendingObjectives(gentity_t *ent)
{
	int i;

	for (i=0;i<MAX_OBJECTIVES;++i)
	{
		if ((ent->client->sess.mission_objectives[i].status == OBJECTIVE_STAT_PENDING) &&
			(ent->client->sess.mission_objectives[i].display))
		{
			ent->client->sess.mission_objectives[i].status = OBJECTIVE_STAT_FAILED;
		}
	}
}

/*
============
OBJ_SaveMissionObjectives
============
*/
void OBJ_SaveMissionObjectives( gclient_t *client )
{
	df3::SavedGameHelper saved_game(
		::gi.saved_game);

	saved_game.write_chunk(
		INT_ID('O', 'B', 'J', 'T'),
		client->sess.mission_objectives);
}


/*
============
OBJ_SaveObjectiveData
============
*/
void OBJ_SaveObjectiveData(void)
{
	gclient_t *client;

	client = &level.clients[0];

	OBJ_SaveMissionObjectives( client );
}

/*
============
OBJ_LoadMissionObjectives
============
*/
void OBJ_LoadMissionObjectives( gclient_t *client )
{
	df3::SavedGameHelper saved_game(
		::gi.saved_game);

	saved_game.read_chunk(
		INT_ID('O', 'B', 'J', 'T'),
		client->sess.mission_objectives);
}


/*
============
OBJ_LoadObjectiveData
============
*/
void OBJ_LoadObjectiveData(void)
{
	gclient_t *client;

	client = &level.clients[0];

	OBJ_LoadMissionObjectives( client );
}
