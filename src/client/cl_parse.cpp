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

// cl_parse.cpp -- receive gamestate, commands and snapshots from the local server

#include "../server/exe_headers.h"

#include "client.h"
#include "core/local_link.h"
#include "ui/rml/cl_rml.h"
#include "client_ui.h"

void CL_ReceiveSnapshot( const df3LocalSnapshot_t &snap ) {
	clc.reliableAcknowledge = snap.reliableAcknowledge;

	clSnapshot_t newSnap;
	memset( &newSnap, 0, sizeof( newSnap ) );

	newSnap.valid = qtrue;
	newSnap.serverCommandNum = clc.serverCommandSequence;
	newSnap.serverTime = snap.serverTime;
	cl_paused->modified = qfalse;
	newSnap.messageNum = snap.messageNum;
	newSnap.cmdNum = snap.cmdNum;
	newSnap.snapFlags = snap.snapFlags;
	newSnap.ping = 0;
	memcpy( newSnap.areamask, snap.areamask, sizeof( newSnap.areamask ) );
	newSnap.ps = snap.ps;

	newSnap.parseEntitiesNum = cl.parseEntitiesNum;
	newSnap.numEntities = static_cast<int>( snap.entities.size() );
	for ( const entityState_t &es : snap.entities ) {
		cl.parseEntities[cl.parseEntitiesNum & (MAX_PARSE_ENTITIES - 1)] = es;
		cl.parseEntitiesNum++;
	}

	// invalidate any skipped frame slots between previous and new messageNum
	int oldMessageNum = cl.frame.messageNum + 1;
	if ( cl.frame.messageNum - oldMessageNum >= PACKET_BACKUP ) {
		oldMessageNum = cl.frame.messageNum - ( PACKET_BACKUP - 1 );
	}
	for ( ; oldMessageNum < newSnap.messageNum ; oldMessageNum++ ) {
		cl.frames[oldMessageNum & PACKET_MASK].valid = qfalse;
	}

	cl.frame = newSnap;
	cl.frames[cl.frame.messageNum & PACKET_MASK] = cl.frame;
	cl.newSnapshots = qtrue;
}

//=====================================================================

int cl_connectedToCheatServer;

void CL_SystemInfoChanged( void ) {
	char			*systemInfo;
	const char		*s;
	char			key[MAX_INFO_KEY];
	char			value[MAX_INFO_VALUE];

	systemInfo = cl.gameState.stringData + cl.gameState.stringOffsets[ CS_SYSTEMINFO ];
	cl.serverId = atoi( Info_ValueForKey( systemInfo, "sv_serverid" ) );

	s = Info_ValueForKey( systemInfo, "devMode" );
	cl_connectedToCheatServer = atoi( s );
	if ( !cl_connectedToCheatServer )
	{
		Cvar_SetCheatState();
	}

	// scan through all the variables in the systeminfo and locally set cvars to match
	s = systemInfo;
	while ( s ) {
		Info_NextPair( &s, key, value );
		if ( !key[0] ) {
			break;
		}

		Cvar_Set( key, value );
	}
}

void CL_ReceiveGamestate( const df3LocalGamestate_t &gs ) {
	Con_Close();

	CL_SetConnectProgress( "" );
	CL_SetConnectMessage( "" );
	CL_RmlConnectDone();

	// wipe local client state
	CL_ClearState();

	clc.serverCommandSequence = gs.serverCommandSequence;

	// populate configstrings
	cl.gameState.dataCount = 1;	// leave a 0 at the beginning for uninitialized configstrings
	for ( const auto &entry : gs.configstrings ) {
		const int i = entry.first;
		const std::string &s = entry.second;
		if ( i < 0 || i >= MAX_CONFIGSTRINGS ) {
			Com_Error( ERR_DROP, "configstring > MAX_CONFIGSTRINGS" );
		}
		const int len = static_cast<int>( s.size() );
		if ( len + 1 + cl.gameState.dataCount > MAX_GAMESTATE_CHARS ) {
			Com_Error( ERR_DROP, "MAX_GAMESTATE_CHARS exceeded" );
		}

		cl.gameState.stringOffsets[ i ] = cl.gameState.dataCount;
		memcpy( cl.gameState.stringData + cl.gameState.dataCount, s.c_str(), len + 1 );
		cl.gameState.dataCount += len + 1;
	}

	CL_SystemInfoChanged();

	cls.state = CA_LOADING;
	CL_StartHunkUsers();

	Cvar_Set( "cl_paused", "0" );
}

//=====================================================================

void CL_FreeServerCommands(void)
{
	for ( int i = 0; i < MAX_RELIABLE_COMMANDS; i++ ) {
		if ( clc.serverCommands[ i ] ) {
			Z_Free( clc.serverCommands[ i ] );
			clc.serverCommands[ i ] = NULL;
		}
	}
}

void CL_ReceiveServerCommand( const df3LocalServerCommand_t &cmd ) {
	if ( clc.serverCommandSequence >= cmd.seq ) {
		return;
	}
	clc.serverCommandSequence = cmd.seq;

	const int index = cmd.seq & (MAX_RELIABLE_COMMANDS - 1);
	if ( clc.serverCommands[ index ] ) {
		Z_Free( clc.serverCommands[ index ] );
	}
	clc.serverCommands[ index ] = CopyString( cmd.text.c_str() );
}
