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

//g_target_jo.cpp - Outcast's half of target_level_change. ARC-93.

#include "game/g_local.h"
#include "game/g_target.h"

// Outcast reads no spawn keys of its own. Spawnflag 2 is HIDEINFO and is read
// where it is used, below, rather than cached at spawn time - which is how
// Raven wrote it and there is no reason to move it.
void G_LevelChangeSpawn( gentity_t *self )
{
	(void)self;
}

// Outcast draws its own end-of-level screen, in cgame, straight out of
// missionStats - see CG_DrawMissionInformation in cg_info.cpp. All this has to
// decide is whether the screen appears at all.
void G_LevelChangeInfo( gentity_t *self )
{
	if (self->spawnflags&2)	//HIDEINFO
	{
		gi.cvar_set("cg_missionstatusscreen", "0");
	}
	else
	{
		gi.cvar_set("cg_missionstatusscreen", "1");	//turn it on!
	}

	// set_mission_stats_cvars() is compiled into this game too and is not
	// called: nothing in Outcast reads ui_stats_*, because its screen reads the
	// structure directly. When that screen is re-authored on our own interface
	// the call goes here and the function is already written. UI-92's line.
}
