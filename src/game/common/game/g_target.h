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

#pragma once

// ARC-93. g_target.cpp is one file for both games; these two are the only
// things in it that a game has to answer for itself, and the reason is map
// data rather than taste. See the note at the top of g_target.cpp.

struct gentity_s;

// Read the per-game spawn keys of target_level_change. Called from
// SP_target_level_change after the mapname has been checked and before the
// entity's origin and use function are set.
void G_LevelChangeSpawn( gentity_s *self );

// Arrange whatever the game shows between levels. Called from
// target_level_change_use as the last thing it does, after G_ChangeMap.
void G_LevelChangeInfo( gentity_s *self );

// Fill the ui_stats_* cvars from the player's missionStats. Shared because
// missionStats_t is identical in both games; only Academy calls it today.
void set_mission_stats_cvars( void );
