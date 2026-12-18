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

#include "../server/exe_headers.h"

#include "../audio/snd_public.h"
#include "server.h"
#include "sv_physics.h"

#if !defined (MINIHEAP_H_INC)
	#include "../core/MiniHeap.h"
#endif

void CM_CleanLeafCache(void);
extern void SV_FreeClient(client_t*);

CMiniHeap *G2VertSpaceServer = nullptr;
/*
Ghoul2 Insert End
*/


/*
===============
SV_SetConfigstring

===============
*/
df3LevelState_t sv_levelState;

void SV_SetLevelState( df3StateSlot slot, int index, const char *val ) {
	const int cap = DF3_LevelStateCapacity( slot );
	if ( !DF3_IsValidStateSlot( static_cast<int>( slot ) ) || index < 0 || index >= cap ) {
		Com_Error( ERR_DROP, "SV_SetLevelState: bad slot %i index %i\n",
			static_cast<int>( slot ), index );
	}

	if ( !val ) {
		val = "";
	}

	if ( !sv_levelState.Set( slot, index, val ) ) {
		return;
	}

	if ( sv.state == SS_GAME ) {
		SV_SendServerCommand( nullptr, "ls %i %i \"%s\"\n", static_cast<int>( slot ), index, val );
	}
}

void SV_GetLevelState( df3StateSlot slot, int index, char *buffer, int bufferSize ) {
	if ( bufferSize < 1 ) {
		Com_Error( ERR_DROP, "SV_GetLevelState: bufferSize == %i", bufferSize );
	}
	const int cap = DF3_LevelStateCapacity( slot );
	if ( !DF3_IsValidStateSlot( static_cast<int>( slot ) ) || index < 0 || index >= cap ) {
		Com_Error( ERR_DROP, "SV_GetLevelState: bad slot %i index %i\n",
			static_cast<int>( slot ), index );
	}
	Q_strncpyz( buffer, sv_levelState.Get( slot, index ).c_str(), bufferSize );
}

const char *SV_GetLevelStateStr( df3StateSlot slot, int index ) {
	return sv_levelState.Get( slot, index ).c_str();
}


/*
===============
SV_SetUserinfo

===============
*/
void SV_BuildServerInfo( char *out, size_t outSize ) {
	if ( !out || outSize == 0 ) {
		return;
	}
	out[0] = '\0';
	Info_SetValueForKey( out, "mapname", Cvar_VariableString( "mapname" ) );
	Info_SetValueForKey( out, "gamename", Cvar_VariableString( "gamename" ) );
	Info_SetValueForKey( out, "protocol", Cvar_VariableString( "protocol" ) );
	Info_SetValueForKey( out, "version", Cvar_VariableString( "version" ) );
}

void SV_BuildSystemInfo( char *out, size_t outSize ) {
	if ( !out || outSize == 0 ) {
		return;
	}
	out[0] = '\0';
	Info_SetValueForKey( out, "sv_serverid", Cvar_VariableString( "sv_serverid" ) );
	Info_SetValueForKey( out, "devMode", Cvar_VariableString( "devMode" ) );
	const char *fsGame = Cvar_VariableString( "fs_game" );
	if ( fsGame && fsGame[0] ) {
		Info_SetValueForKey( out, "fs_game", fsGame );
	}
}

void SV_SetUserinfo( int index, const char *val ) {
	if ( index < 0 || index >= 1 ) {
		Com_Error (ERR_DROP, "SV_SetUserinfo: bad index %i\n", index);
	}

	if ( !val ) {
		val = "";
	}

	Q_strncpyz( svs.clients[ index ].userinfo, val, sizeof( svs.clients[ index ].userinfo ) );
}



/*
===============
SV_GetUserinfo

===============
*/
void SV_GetUserinfo( int index, char *buffer, int bufferSize ) {
	if ( bufferSize < 1 ) {
		Com_Error( ERR_DROP, "SV_GetUserinfo: bufferSize == %i", bufferSize );
	}
	if ( index < 0 || index >= 1 ) {
		Com_Error (ERR_DROP, "SV_GetUserinfo: bad index %i\n", index);
	}
	Q_strncpyz( buffer, svs.clients[ index ].userinfo, bufferSize );
}


/*
================
SV_CreateBaseline

Entity baselines are used to compress non-delta messages
to the clients -- only the fields that differ from the
baseline will be transmitted
================
*/
void SV_CreateBaseline( void ) {
	gentity_t			*svent;
	int				entnum;

	for ( entnum = 0; entnum < ge->num_entities ; entnum++ ) {
		svent = SV_GentityNum(entnum);
		if (!svent->inuse) {
			continue;
		}
		if (!svent->linked) {
			continue;
		}
		svent->s.number = entnum;

		//
		// take current state as baseline
		//
		sv.svEntities[entnum].baseline = svent->s;
	}
}




/*
===============
SV_Startup

Called when a game is about to begin
===============
*/
void SV_Startup( void ) {
	if ( svs.initialized ) {
		Com_Error( ERR_FATAL, "SV_Startup: svs.initialized" );
	}

	svs.clients = (struct client_s *) Z_Malloc ( sizeof(client_t) * 1, TAG_CLIENTS, qtrue );
	svs.initialized = qtrue;

	Cvar_Set( "sv_running", "1" );
}

qboolean CM_SameMap(const char *server);
void Cvar_Defrag(void);

/*
================
SV_SpawnServer

Change the server to a new map, taking all connected
clients along with it.
================
*/
void SV_SpawnServer( const char *server, ForceReload_e eForceReload, qboolean bAllowScreenDissolve )
{
	int			i;
	int			checksum;

	Com_LoadPhaseBegin();
	Com_LoadPhase( "clearing the last level" );

	// LOAD-08: begin background disk prefetch for the incoming level's core files
	// so I/O overlaps previous-level teardown (game shutdown, hunk clear).
	FS_PreloadMap( server );

	re.RegisterMedia_LevelLoadBegin( server, eForceReload, bAllowScreenDissolve );


	Cvar_SetValue( "cl_paused", 0 );
	Cvar_Set( "timescale", "1" );//jic we were skipping

	// shut down the existing game if it is running
	SV_ShutdownGameProgs(qtrue);

	Com_Printf ("------ Server Initialization ------\n%s\n", com_version->string);
	Com_Printf ("Server: %s\n",server);

	// don't let sound stutter and dump all stuff on the hunk
	CL_MapLoading();

	if ( eForceReload == eForceReload_BSP || eForceReload == eForceReload_ALL )
	{
		CM_DeleteCachedMap( qtrue );
	}

	if (!CM_SameMap(server))
	{ //rww - only clear if not loading the same map
		CM_ClearMap();
	}

	// Miniheap never changes sizes, so I just put it really early in mem.
	G2VertSpaceServer->ResetHeap();

	Hunk_Clear();

	// wipe the per-level state
	sv_levelState.Clear();

	// Collect all the small allocations done by the cvar system
	// This frees, then allocates. Make it the last thing before other
	// allocations begin!
	Cvar_Defrag();

/*
		This is useful for debugging memory fragmentation.  Please don't
	   remove it.
*/

	// init client structures and svs.numSnapshotEntities
	// This is moved down quite a bit, but should be safe. And keeps
	// svs.clients right at the beginning of memory
	if ( !Cvar_VariableIntegerValue("sv_running") ) {
		SV_Startup();
	}

 	// clear out those shaders, images and Models
	/*R_InitImages();
	R_InitShaders();
	R_ModelInit();*/

	re.SVModelInit();

	S_SetMusicLevelName(server);

	// toggle the server bit so clients can detect that a
	// server has changed
//!@	svs.snapFlagServerBit ^= SNAPFLAG_SERVERCOUNT;

	// set nextmap to the same map, but it may be overriden
	// by the game startup or another console command
	Cvar_Set( "nextmap", va("map %s", server) );


	memset (&sv, 0, sizeof(sv));
	sv_levelState.Clear();

	sv.time = ( DF3_MsToUs( 1000 ) );
	re.G2API_SetTime( sv.time, G2T_SV_TIME );

	Com_LoadPhase( "reading the collision tree" );
	CM_LoadMap( va("maps/%s.bsp", server), qfalse, &checksum, qfalse );
	DF3_Physics_SetMap( server,
		eForceReload == eForceReload_BSP || eForceReload == eForceReload_ALL );

	// set serverinfo visible name
	Cvar_Set( "mapname", server );

	Cvar_Set( "sv_mapChecksum", va("%i",checksum) );

	// serverid should be different each time
	sv.serverId = DF3_UsToMs( com_frameTime );
	Cvar_Set( "sv_serverid", va("%i", sv.serverId ) );

	// clear physics interaction links
	SV_ClearWorld ();

	// media configstring setting should be done during
	// the loading stage, so connected clients don't have
	// to load during actual gameplay
	sv.state = SS_LOADING;

	// Where most of a load goes, and the name says why: spawning the entities
	// is what asks the renderer for every image, model and material the level
	// uses, so this phase is the asset registration as much as it is the
	// gamecode.
	Com_LoadPhase( "starting the gamecode and spawning entities" );
	// load and spawn all other entities
	SV_InitGameProgs();

	Com_LoadPhase( "settling the first frames" );
	// run a few frames to allow everything to settle
	for ( i = 0 ;i < 4 ; i++ ) {
		ge->RunFrame( sv.time );
		sv.time += ( DF3_MsToUs( 100 ) );
		re.G2API_SetTime( sv.time, G2T_SV_TIME );
	}
	// Legacy ConnectNavs hook (NAV-01 loads .dfnav in InitGame for both games).
	if ( ge->ConnectNavs ) {
		ge->ConnectNavs(sv_mapname->string, sv_mapChecksum->integer);
	}

	Com_LoadPhase( "baseline and connecting the client" );
	// create a baseline for more efficient communications
	SV_CreateBaseline ();

	for (i=0 ; i<1 ; i++) {
		// clear all time counters, because we have reset sv.time
		svs.clients[i].lastPacketTime = 0;
		svs.clients[i].lastConnectTime = 0;

		// send the new gamestate to all connected clients
		if (svs.clients[i].state >= CS_CONNECTED) {
			char	*denied;

			// connect the client again
			denied = ge->ClientConnect( i, qfalse, eNO/*qfalse*/ );	// firstTime = qfalse, qbFromSavedGame
			if ( denied ) {
				// this generally shouldn't happen, because the client
				// was connected before the level change
				SV_DropClient( &svs.clients[i], denied );
			} else {
				svs.clients[i].state = CS_CONNECTED;
				svs.clients[i].gamestateSent = qfalse;
			}
		}
	}

	// run another frame to allow things to look at all connected clients
	ge->RunFrame( sv.time );
	sv.time += ( DF3_MsToUs( 100 ) );
	re.G2API_SetTime( sv.time, G2T_SV_TIME );


	// save systeminfo and serverinfo strings (ENG-16: direct SP info builders)
	{
		char info[MAX_INFO_STRING];
		SV_BuildSystemInfo( info, sizeof( info ) );
		SV_SetLevelState( df3StateSlot::SystemInfo, 0, info );

		SV_BuildServerInfo( info, sizeof( info ) );
		SV_SetLevelState( df3StateSlot::ServerInfo, 0, info );
	}

	// any media configstring setting now should issue a warning
	// and any configstring changes should be reliably transmitted
	// to all clients
	sv.state = SS_GAME;

	// Hunk_SetMark was here and did nothing; see the note where it used to be
	// defined. Z_Validate three times over is Raven's, and it is left alone:
	// it walks the whole zone and is a debug build no-op.
	Z_Validate();
	Z_Validate();
	Z_Validate();

	Com_ResetFrameTiming();

	Com_Printf ("-----------------------------------\n");
}

#define G2_VERT_SPACE_SIZE 256
#define G2_MINIHEAP_SIZE	G2_VERT_SPACE_SIZE*1024

/*
===============
SV_Init

Only called at main exe startup, not for each game
===============
*/
void SV_Init (void) {
	SV_AddOperatorCommands ();

	// serverinfo vars
	Cvar_Get ("protocol", va("%i", PROTOCOL_VERSION), CVAR_ROM);
	sv_mapname = Cvar_Get ("mapname", "nomap", CVAR_ROM,
		"written by the engine with the map that is loaded" );

	// systeminfo
	Cvar_Get ("devMode", "0", 0 ,
		"1 lets cheat cvars and cheat commands work at all" );
	sv_serverid = Cvar_Get ("sv_serverid", "0", CVAR_ROM,
		"written by the engine: an id that changes every time the map does" );

	// server vars
	sv_fps = Cvar_Get ("sv_fps", "20", CVAR_TEMP );
	Cvar_CheckRange( sv_fps, 1, 1000, qtrue );
	sv_timeout = Cvar_Get ("sv_timeout", "120", CVAR_TEMP,
		"how many seconds without a packet before the server drops a client" );
	sv_zombietime = Cvar_Get ("sv_zombietime", "2", CVAR_TEMP,
		"how many seconds a dropped client's slot is held before it is reused" );
	Cvar_Get ("nextmap", "", CVAR_TEMP,
		"what to run when this map ends" );
	sv_spawntarget = Cvar_Get ("spawntarget", "", 0,
		"which spawn point the player starts at when the map loads; empty means the map's own choice" );

	sv_reconnectlimit = Cvar_Get ("sv_reconnectlimit", "3", 0,
		"how many times a client may reconnect in a row before the server refuses" );
	sv_showloss = Cvar_Get ("sv_showloss", "0", 0,
		"print how much of the traffic is being lost" );
	sv_killserver = Cvar_Get ("sv_killserver", "0", 0,
		"set it to 1 and the server shuts itself down at the end of the frame" );
	sv_mapChecksum = Cvar_Get ("sv_mapChecksum", "", CVAR_ROM,
		"written by the engine with the checksum of the loaded map" );
	sv_testsave = Cvar_Get ("sv_testsave", "0", 0,
		"read every savegame back immediately after writing it and complain if it does not match" );
	sv_compress_saved_games = Cvar_Get ("sv_compress_saved_games", "1", 0,
		"compress savegames as they are written" );

	// Only allocated once, no point in moving it around and fragmenting
	// create a heap for Ghoul2 to use for game side model vertex transforms used in collision detection
	{
		static CMiniHeap singleton(G2_MINIHEAP_SIZE);
		G2VertSpaceServer = &singleton;
	}
}


/*
==================
SV_FinalMessage

Used by SV_Shutdown to send a final message to all
connected clients before the server goes down.  The messages are sent immediately,
not just stuck on the outgoing message list, because the server is going
to totally exit after returning from this function.
==================
*/
void SV_FinalMessage( const char *message ) {
	client_t *cl = svs.clients;

	SV_SendServerCommand( nullptr, "print \"%s\"", message );
	SV_SendServerCommand( nullptr, "disconnect" );

	if ( cl->state >= CS_CONNECTED ) {
		SV_SendClientSnapshot( cl );
	}
}


/*
================
SV_Shutdown

Called when each game quits,
before Sys_Quit or Sys_Error
================
*/
void SV_Shutdown( const char *finalmsg ) {
	int i;

	if ( !com_sv_running || !com_sv_running->integer ) {
		SV_ShutdownGameProgs(qfalse);
		return;
	}

	//Com_Printf( "----- Server Shutdown -----\n" );

	if ( svs.clients && !com_errorEntered ) {
		SV_FinalMessage( finalmsg );
	}

	SV_ShutdownGameProgs(qfalse);

	sv_levelState.Clear();

	// free current level
	memset( &sv, 0, sizeof( sv ) );

	// free server static data
	if ( svs.clients ) {
		SV_FreeClient(svs.clients);
		Z_Free( svs.clients );
	}
	memset( &svs, 0, sizeof( svs ) );

	// Ensure we free any memory used by the leaf cache.
	CM_CleanLeafCache();

	if ( !com_cl_running || !com_cl_running->integer ) {
		DF3_Physics_Shutdown();
	}

	Cvar_Set( "sv_running", "0" );

	//Com_Printf( "---------------------------\n" );
}

