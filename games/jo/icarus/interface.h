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

// ICARUS Interface header file

#ifndef __INTERFACE__
#define __INTERFACE__

#include "g_shared.h"

typedef	float	vec_t;
typedef	vec_t	vec3_t[3];

class CSequencer;
class CTaskManager;

// interface_export_t STOOD HERE: about forty function pointers through which
// ICARUS reached the game, filled by Interface_Init and handed to
// ICARUS_Instance::Create.
//
// Every call site has moved to IGameInterface::GetGame()->X, which is the way
// Academy has always done it, and the last field anyone still read - saved_game
// - is get_saved_game_file() on that same interface. See the note where
// Interface_Init used to be, in Q3_Interface.cpp.

#endif	//__INTERFACE__
