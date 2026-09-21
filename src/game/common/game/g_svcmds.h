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

#ifndef G_SVCMDS_H
#define G_SVCMDS_H

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// ARC-89. What a server command IS - a name, a function, and the flags that say
// whether it needs cheats on or the player alive - is the same in both games.
// WHICH commands exist is not, and that is data: see each game's
// game/g_svcmds_table.h. The mechanism that looks a name up and calls it is in
// src/game/common/game/g_svcmds.cpp.
//
// The types are here rather than in the per-game table headers so that the two
// tables cannot drift into two different ideas of what a command is. ARC-85 put
// its equivalent typedef in both per-game headers and that was one copy too
// many; this is the same decision made better.

#define CMD_NONE				(0x00000000u)
#define CMD_CHEAT				(0x00000001u)
#define CMD_ALIVE				(0x00000002u)

typedef struct svcmd_s {
	const char	*name;
	void		(*func)(void);
	uint32_t	flags;
} svcmd_t;

#endif	// #ifndef G_SVCMDS_H
