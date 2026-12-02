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

// What is left of Outcast's own g_svcmds.cpp after ARC-89 put the rest in
// src/game/common - and it is one function nothing calls.
//
// ClientForString turns "3" or a player name into a gclient_t. It is Quake 3
// multiplayer machinery: kick, ban, mute, all addressed at a client by name.
// Single-player has one client and none of those commands, so nothing in either
// tree has called it in twenty years, and Academy deleted it.
//
// IT IS KEPT, and that is the owner's standing rule of 15 September: dead and
// commented-out code is not removed on sight, because it is often an unfinished
// feature that can be brought back. This one is not unfinished - it is finished
// and orphaned - but the rule does not ask me to sort the two, and deleting it
// during a file move would be deciding by stealth. It is here, named, with its
// origin written down, and AUD-01 can decide.

#include "g_headers.h"

#include "game/g_local.h"

gclient_t	*ClientForString( const char *s ) {
	gclient_t	*cl;
	int			i;
	int			idnum;

	// numeric values are just slot numbers
	if ( s[0] >= '0' && s[0] <= '9' ) {
		idnum = atoi( s );
		if ( idnum < 0 || idnum >= level.maxclients ) {
			Com_Printf( "Bad client slot: %i\n", idnum );
			return NULL;
		}

		cl = &level.clients[idnum];
		if ( cl->pers.connected == CON_DISCONNECTED ) {
			gi.Printf( "Client %i is not connected\n", idnum );
			return NULL;
		}
		return cl;
	}

	// check for a name match
	for ( i=0 ; i < level.maxclients ; i++ ) {
		cl = &level.clients[i];
		if ( cl->pers.connected == CON_DISCONNECTED ) {
			continue;
		}
		if ( !Q_stricmp( cl->pers.netname, s ) ) {
			return cl;
		}
	}

	gi.Printf( "User %s is not on the server\n", s );

	return NULL;
}
