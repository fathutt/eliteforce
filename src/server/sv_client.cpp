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

// sv_client.c -- server code for dealing with clients

#include "../server/exe_headers.h"

#include "server.h"
#include "core/game_desc.h"
#include "core/local_link.h"

static void SV_SendLocalPrint( const char *text ) {
	df3SvToClMsg_t msg;
	msg.kind = df3SvToClKind::Print;
	msg.text = text ? text : "";
	LocalLink_SendToClient( std::move( msg ) );
}

void SV_DirectConnect( const char *userinfoStr ) {
	char		userinfo[MAX_INFO_STRING];
	client_t	*newcl;
	client_t	temp;
	gentity_t	*ent;
	int			clientNum;
	char		*denied;

	Com_DPrintf ("SV_DirectConnect ()\n");

	Q_strncpyz( userinfo, userinfoStr ? userinfoStr : "", sizeof(userinfo) );
	Info_SetValueForKey( userinfo, "ip", "localhost" );

	memset( &temp, 0, sizeof(client_t) );

	newcl = &svs.clients[0];
	if ( newcl->state != CS_FREE ) {
		for ( int i = 0; i < MAX_RELIABLE_COMMANDS; i++ ) {
			if ( newcl->reliableCommands[i] ) {
				Z_Free( newcl->reliableCommands[i] );
				newcl->reliableCommands[i] = NULL;
			}
		}
	}

	*newcl = temp;
	clientNum = 0;
	ent = SV_GentityNum( clientNum );
	newcl->gentity = ent;
	newcl->snapshotSequence = 1;
	newcl->gamestateSent = qfalse;

	Q_strncpyz( newcl->userinfo, userinfo, sizeof(newcl->userinfo) );

	denied = ge->ClientConnect( clientNum, qtrue, eSavedGameJustLoaded );
	if ( denied ) {
		SV_SendLocalPrint( va( "%s\n", denied ) );
		Com_DPrintf ("Game rejected a connection: %s.\n", denied);
		return;
	}

	SV_UserinfoChanged( newcl );

	df3SvToClMsg_t resp;
	resp.kind = df3SvToClKind::ConnectResponse;
	LocalLink_SendToClient( std::move( resp ) );

	newcl->state = CS_CONNECTED;
	newcl->lastPacketTime = sv.time;
	newcl->lastConnectTime = sv.time;
}


/*
=====================
SV_DropClient

Called when the player is totally leaving the server, either willingly
or unwillingly.  This is NOT called if the entire server is quiting
or crashing -- SV_FinalMessage() will handle that
=====================
*/
void SV_DropClient( client_t *drop, const char *reason ) {
	if ( drop->state == CS_ZOMBIE ) {
		return;		// already dropped
	}
	drop->state = CS_ZOMBIE;		// become free in a few seconds

	// call the prog function for removing a client
	// this will remove the body, among other things
	ge->ClientDisconnect( drop - svs.clients );

	// tell everyone why they got dropped
	SV_SendServerCommand( NULL, "print \"%s %s\n\"", drop->name, reason );

	// add the disconnect command
	SV_SendServerCommand( drop, "disconnect" );
}

/*
================
SV_SendClientGameState

Sends the first message from the server to a connected client.
This will be sent on the initial connection and upon each new map load.

It will be resent if the client acknowledges a later message but has
the wrong gamestate.
================
*/
void SV_SendClientGameState( client_t *client ) {
	Com_DPrintf ("SV_SendGameState() for %s\n", client->name);
	client->state = CS_PRIMED;
	client->gamestateSent = qtrue;

	// clear the reliable message list for this client
	client->reliableSequence = 0;
	client->reliableAcknowledge = 0;

	df3SvToClMsg_t msg;
	msg.kind = df3SvToClKind::Gamestate;
	msg.gamestate.serverCommandSequence = client->reliableSequence;
	for ( int start = 0 ; start < MAX_CONFIGSTRINGS ; start++ ) {
		if ( sv.configstrings[start] && sv.configstrings[start][0] ) {
			msg.gamestate.configstrings.emplace_back( start, sv.configstrings[start] );
		}
	}

	LocalLink_SendToClient( std::move( msg ) );
}


/*
==================
SV_ClientEnterWorld
==================
*/
void SV_ClientEnterWorld( client_t *client, usercmd_t *cmd, SavedGameJustLoaded_e eSavedGameJustLoaded ) {
	int		clientNum;
	gentity_t	*ent;

	Com_DPrintf ("SV_ClientEnterWorld() from %s\n", client->name);
	client->state = CS_ACTIVE;

	// set up the entity for the client
	clientNum = client - svs.clients;
	ent = SV_GentityNum( clientNum );
	ent->s.number = clientNum;
	client->gentity = ent;

	client->cmdNum = 0;

	// call the game begin function
	ge->ClientBegin( client - svs.clients, cmd, eSavedGameJustLoaded );
}

/*
============================================================

CLIENT COMMAND EXECUTION

============================================================
*/


/*
=================
SV_Disconnect_f

The client is going to disconnect, so remove the connection immediately  FIXME: move to game?
=================
*/
static void SV_Disconnect_f( client_t *cl ) {
	SV_DropClient( cl, "disconnected" );
}



/*
=================
SV_UserinfoChanged

Pull specific info from a newly changed userinfo string into a more C friendly form.
=================
*/
void SV_UserinfoChanged( client_t *cl ) {
	Q_strncpyz( cl->name, Info_ValueForKey( cl->userinfo, "name" ), sizeof( cl->name ) );
}


/*
==================
SV_UpdateUserinfo_f
==================
*/
static void SV_UpdateUserinfo_f( client_t *cl ) {
	Q_strncpyz( cl->userinfo, Cmd_Argv(1), sizeof(cl->userinfo) );

	SV_UserinfoChanged( cl );
	// call prog code to allow overrides
	ge->ClientUserinfoChanged( cl - svs.clients );
}

typedef struct {
	const char	*name;
	void	(*func)( client_t *cl );
} ucmd_t;

static ucmd_t ucmds[] = {
	{"userinfo", SV_UpdateUserinfo_f},
	{"disconnect", SV_Disconnect_f},

	{NULL, NULL}
};

/*
==================
SV_ExecuteClientCommand
==================
*/
void SV_ExecuteClientCommand( client_t *cl, const char *s ) {
	ucmd_t	*u;

	Cmd_TokenizeString( s );

	// see if it is a server level command
	for (u=ucmds ; u->name ; u++) {
		if (!strcmp (Cmd_Argv(0), u->name) ) {
			u->func( cl );
			break;
		}
	}

	// pass unknown strings to the game
	if (!u->name && sv.state == SS_GAME) {
		ge->ClientCommand( cl - svs.clients );
	}
}

#define	MAX_STRINGCMDS	8

/*
===============
SV_ClientCommand
===============
*/
void SV_HandleLocalClientCommand( client_t *cl, int seq, const char *s ) {
	if ( cl->lastClientCommand >= seq ) {
		return;
	}

	Com_DPrintf( "clientCommand: %s : %i : %s\n", cl->name, seq, s );

	if ( seq > cl->lastClientCommand + 1 ) {
		Com_Printf( "Client %s lost %i clientCommands\n", cl->name,
			seq - cl->lastClientCommand + 1 );
	}

	SV_ExecuteClientCommand( cl, s );
	cl->lastClientCommand = seq;
}


//==================================================================================


/*
==================
SV_ClientThink
==================
*/
void SV_ClientThink (client_t *cl, usercmd_t *cmd) {
	cl->lastUsercmd = *cmd;

	if ( cl->state != CS_ACTIVE ) {
		return;		// may have been kicked during the last usercmd
	}

	ge->ClientThink( cl - svs.clients, cmd );
}

/*
==================
SV_UserMove

The message usually contains all the movement commands
that were in the last three packets, so that the information
in dropped packets can be recovered.

On very fast clients, there may be multiple usercmd packed into
each of the backup packets.
==================
*/
void SV_HandleLocalUserMove( client_t *cl, const df3LocalUserMove_t &move ) {
	int			i, start;
	int			firstNum;
	const int	cmdNum = move.cmdNum;
	const int	cmdCount = move.cmdCount;
	const int	serverId = move.serverId;

	if ( cmdCount < 1 ) {
		Com_Printf( "cmdCount < 1\n" );
		return;
	}

	if ( cmdCount > DF3_MAX_LOCAL_USERCMDS ) {
		Com_Printf( "cmdCount > DF3_MAX_LOCAL_USERCMDS\n" );
		return;
	}

	usercmd_t cmds[DF3_MAX_LOCAL_USERCMDS];
	for ( i = 0 ; i < cmdCount ; i++ ) {
		cmds[i] = move.cmds[i];
	}

	// If this move belongs to a previous gamestate, send the current gamestate once.
	if ( serverId != sv.serverId ) {
		if ( !cl->gamestateSent ) {
			SV_SendClientGameState( cl );
		}
		return;
	}

	// if this is the first usercmd we have received
	// this gamestate, put the client into the world
	if ( cl->state == CS_PRIMED ) {

		SV_ClientEnterWorld( cl, &cmds[0], eSavedGameJustLoaded );
		if ( sv_mapname->string[0]!='_' )
		{
			char savename[MAX_QPATH];
			if ( eSavedGameJustLoaded == eNO )
			{
				SG_WriteSavegame("auto",qtrue);
				const df3GameDesc_t *gameDesc = DF3_GameDesc();
				const char *skipPrefix = ( gameDesc && gameDesc->loaded ) ? gameDesc->autosaveSkipPrefix : "";
				if ( !skipPrefix[0] || Q_stricmpn( sv_mapname->string, skipPrefix, (int)strlen( skipPrefix ) ) != 0 )
				{
					Com_sprintf (savename, sizeof(savename), "auto_%s",sv_mapname->string);
					SG_WriteSavegame(savename,qtrue);//can't use va becuase it's nested
				}
			}
			// Note (FND-23): the former `else if (qbLoadTransition == qtrue)` branch here
			// was unreachable because SV_LoadTransition_f clears qbLoadTransition synchronously
			// before the client ever reaches CS_PRIMED.
		}
		eSavedGameJustLoaded = eNO;

		// AND THE LOAD IS OVER, so a second one is allowed again.
		//
		// gbAlreadyDoingLoad exists to stop somebody stabbing the load key while
		// a load is in progress. It was set by SV_LoadGame_f and cleared by
		// nothing on this path: only by SG_Shutdown, which runs on an error drop,
		// and by a read that failed. So the first load in a session worked and
		// every load after it returned at the top of SV_LoadGame_f - through a
		// Com_DPrintf, which is off unless developer is on, so it left no trace
		// in the console at all.
		//
		// MEASURED BEFORE IT WAS FIXED, and it was found by a check rather than
		// by reading: the bench's save lane counts how many times each map is
		// served, and a second round trip in the same run showed the map served
		// ONCE - the level never restarted, the script running on it simply
		// carried on, and the lane could not tell a restored sequencer from one
		// that had never been put away.
		//
		// Here rather than anywhere else because here is what the comment beside
		// the setting asks for: "need to wait until client spawn". This is
		// client spawn - SV_ClientEnterWorld has returned and the first usercmd
		// of the new gamestate is being processed - and it is the same line at
		// which the other load flag is put down.
		//
		// The declaration is in server.h and not repeated here on purpose. This
		// tree has already paid once for a second extern of the same symbol: it
		// was put in a header, and a mutation removed it and nothing changed,
		// which is how a declaration that says nothing is found.
		gbAlreadyDoingLoad = qfalse;

		// the moves can be processed normaly
	}

	if ( cl->state != CS_ACTIVE ) {
		return;
	}


	// if there is a time gap from the last packet to this packet,
	// fill in with the first command in the packet

	// with a packetdup of 0, firstNum == cmdNum
	firstNum = cmdNum - ( cmdCount - 1 );
	if ( cl->cmdNum < firstNum - 1 ) {
		cl->droppedCommands = qtrue;
		if ( sv_showloss->integer ) {
			Com_Printf("Lost %i usercmds from %s\n", firstNum - 1 - cl->cmdNum,
				cl->name);
		}
		if ( cl->cmdNum < firstNum - 6 ) {
			cl->cmdNum = firstNum - 6;		// don't generate too many
		}
		while ( cl->cmdNum < firstNum - 1 ) {
			cl->cmdNum++;
			SV_ClientThink( cl, &cmds[0] );
		}
	}
	// skip over any usercmd_t we have already executed
	start = cl->cmdNum - ( firstNum - 1 );
	for ( i =  start ; i < cmdCount ; i++ ) {
		SV_ClientThink (cl, &cmds[ i ]);
	}
	cl->cmdNum = cmdNum;
}


void SV_FreeClient(client_t *client)
{
	int i;

	if (!client) return;

	for(i=0; i<MAX_RELIABLE_COMMANDS; i++) {
		if ( client->reliableCommands[ i] ) {
			Z_Free( client->reliableCommands[ i] );
			client->reliableCommands[i] = NULL;
			client->reliableSequence = 0;
		}
	}
}

