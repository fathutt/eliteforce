/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2005 - 2015, ioquake3 contributors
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

// cl_main.c  -- client main loop

#include "../server/exe_headers.h"

#include "client.h"
extern void DF3_Physics_Shutdown();
#include "cl_options.h"
#include "client_ui.h"
#include "ui/rml/cl_rml.h"
#include <limits.h>
#include "core/stringed_ingame.h"
#include "platform/sys/sys_loadlib.h"
#include "core/game_desc.h"
#include "core/local_link.h"

#define	RETRANSMIT_TIMEOUT	3000000LL	// time between connection retransmits (usec)


cvar_t	*cl_debugMove;

cvar_t	*cl_noprint;
cvar_t	*cl_loadScreenHz;

cvar_t	*cl_timeout;
cvar_t	*cl_timeNudge;
cvar_t	*cl_showTimeDelta;
cvar_t	*cl_newClock=nullptr;

cvar_t	*cl_avidemo;

cvar_t	*cl_pano;
cvar_t	*cl_panoNumShots;
cvar_t	*cl_skippingcin;
cvar_t	*cl_cinematicSkipHold;
cvar_t	*cl_endcredits;

cvar_t	*cl_freelook;
cvar_t	*cl_sensitivity;

cvar_t	*cl_mouseAccel;
cvar_t	*cl_showMouseRate;
cvar_t	*cl_framerate;

cvar_t	*m_pitch;
cvar_t	*m_yaw;
cvar_t	*m_forward;
cvar_t	*m_side;
cvar_t	*m_filter;

cvar_t	*cl_activeAction;

cvar_t	*cl_allowAltEnter;

cvar_t	*cl_inGameVideo;

cvar_t	*cl_consoleKeys;
cvar_t	*cl_consoleUseScanCode;
cvar_t	*cl_consoleShiftRequirement;

clientActive_t		cl;
clientConnection_t	clc;
clientStatic_t		cls;

// Structure containing functions exported from refresh DLL
refexport_t	re;

static void CL_ShutdownRef( qboolean restarting );
void CL_InitRef( void );
void CL_CheckForResend( void );

/*
=======================================================================

CLIENT RELIABLE COMMAND COMMUNICATION

=======================================================================
*/

/*
======================
CL_AddReliableCommand

The given command will be transmitted to the server, and is gauranteed to
not have future usercmd_t executed before it is executed
======================
*/
void CL_AddReliableCommand( const char *cmd ) {
	int		index;

	// if we would be losing an old command that hasn't been acknowledged,
	// we must drop the connection
	if ( clc.reliableSequence - clc.reliableAcknowledge > MAX_RELIABLE_COMMANDS ) {
		Com_Error( ERR_DROP, "Client command overflow" );
	}
	clc.reliableSequence++;
	index = clc.reliableSequence & ( MAX_RELIABLE_COMMANDS - 1 );
	if ( clc.reliableCommands[ index ] ) {
		Z_Free( clc.reliableCommands[ index ] );
	}
	clc.reliableCommands[ index ] = CopyString( cmd );
}

//======================================================================

/*
=================
CL_FlushMemory

Called by CL_MapLoading, CL_Connect_f, and CL_ParseGamestate the only
ways a client gets into a game
Also called by Com_Error
=================
*/
void CL_FlushMemory( void ) {

	// clear sounds (moved higher up within this func to avoid the odd sound stutter)
	S_DisableSounds();

	// unload the old VM
	CL_ShutdownCGame();

	CL_ShutdownUI();

	// FND-89: Drop RmlUi context, texture cache, and font handles before
	// re.Shutdown() resets the renderer's shader and SDF font tables.
	CL_RmlRendererLost();

	if ( re.Shutdown ) {
		re.Shutdown( qfalse, qfalse );		// don't destroy window or context
	}

	//rwwFIXMEFIXME: The game server appears to continue running, so clearing common bsp data causes crashing and other bad things
	/*
	CM_ClearMap();
	*/

	// ERR_DROP / ERR_DISCONNECT: clear stale hunk allocations once the server is down.
	if ( !com_sv_running || !com_sv_running->integer ) {
		Hunk_Clear();
	}

	cls.soundRegistered = qfalse;
	cls.rendererStarted = qfalse;
}

void CL_PrepareGameSwitch( qboolean hadGame ) {
	if ( hadGame ) {
		CL_Disconnect();
		CL_FlushMemory();
	} else {
		S_DisableSounds();
		CL_RmlRendererLost();
		if ( re.Shutdown ) {
			re.Shutdown( qfalse, qfalse );
		}
		cls.soundRegistered = qfalse;
		cls.rendererStarted = qfalse;
	}

	DF3_Physics_Shutdown();

	if ( re.PurgeGameAssets ) {
		re.PurgeGameAssets();
	}
	S_ResetCache();
	UI_OptionsResetDynamic();
}

void CL_InitGameUserCvars( void ) {
	if ( !Com_GameChosen() ) {
		return;
	}

	const df3GameDesc_t *desc = DF3_GameDesc();
	const char *defaultName = ( desc && desc->loaded && desc->defaultName[0] ) ? desc->defaultName : "Player";
	const char *defaultSnd  = ( desc && desc->loaded && desc->defaultSnd[0] )  ? desc->defaultSnd  : "";

	// player identity cvars (ENG-16: no MP CVAR_USERINFO flag)
	Cvar_Get ("name", defaultName, CVAR_ARCHIVE_ND | CVAR_SAVEGAME );

	if ( defaultSnd[0] ) {
		Cvar_Get ("snd", defaultSnd, CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"which folder under sound/chars the player's own grunts and pain come from" );
	}
	Cvar_Get ("handicap", "100", CVAR_SAVEGAME | CVAR_NORESTART,
		"health the player starts and tops out at, 1 to 100" );
}

void CL_FinishGameSwitch( void ) {
	WIN_UpdateWindowIdentity( Com_WindowTitle() );
	CL_SyncGameInputCommands();
	CL_InitGameUserCvars();
	CL_InitGameCvars();
	CL_HotReloadSyncWatches();
}

void CL_ShowMainMenuAfterSwitch( void ) {
	CL_RmlClearFailedMenu();
	CL_RmlOpenMenu( qfalse );
}

/*
=====================
CL_MapLoading

A local server is starting to load a map, so update the
screen to let the user know about it, then dump all client
memory on the hunk from cgame, ui, and renderer
=====================
*/
void CL_MapLoading( void ) {
	if ( !com_cl_running->integer ) {
		return;
	}

	Con_Close();
	Con_Close();

	// SAV-22: discard any stale pending fog-of-war from an earlier load before
	// the new map or incoming savegame stages its own state.
	CL_RmlMapClearPendingFog();

	// if we are already connected to the local host, stay connected
	if ( cls.state >= CA_CONNECTED && !Q_stricmp( cls.servername, "localhost" ) )  {
		cls.state = CA_CONNECTED;		// so the connect screen is drawn
		memset( cls.updateInfoString, 0, sizeof( cls.updateInfoString ) );
		cl_levelState.Clear();
		cl.serverId = 0;
		clc.lastPacketSentTime = -9999000LL;
		SCR_UpdateScreen();
	} else {
		// clear nextmap so the cinematic shutdown doesn't execute it
		Cvar_Set( "nextmap", "" );
		CL_Disconnect();
		Q_strncpyz( cls.servername, "localhost", sizeof(cls.servername) );
		cls.state = CA_CHALLENGING;		// so the connect screen is drawn
		Con_Close();
		SCR_UpdateScreen();
		clc.connectTime = -RETRANSMIT_TIMEOUT;

		CL_CheckForResend();
	}

	CL_FlushMemory();
}

void CL_LevelLoadBegin( const char *mapName ) {
	if ( re.RegisterMedia_LevelLoadBegin ) {
		re.RegisterMedia_LevelLoadBegin( mapName, eForceReload_NOTHING, qtrue );
	}
}

void CL_SVModelInit( void ) {
	if ( re.SVModelInit ) {
		re.SVModelInit();
	}
}

/*
=====================
CL_ClearState

Called before parsing a gamestate
=====================
*/
void CL_ClearState (void) {
	CL_ShutdownCGame();

	S_StopAllSounds();

	memset( &cl, 0, sizeof( cl ) );
	cl.cgameSensitivity = 1.0f;
	cl_levelState.Clear();
	clc.lastSentCmdNum = 0;
}

/*
=====================
CL_FreeReliableCommands

Wipes all reliableCommands strings from clc
=====================
*/
void CL_FreeReliableCommands( void )
{
	// wipe the client connection
	for ( int i = 0 ; i < MAX_RELIABLE_COMMANDS ; i++ ) {
		if ( clc.reliableCommands[i] ) {
			Z_Free( clc.reliableCommands[i] );
		 	clc.reliableCommands[i] = nullptr;
		}
	}
}


/*
=====================
CL_Disconnect

Called when a connection, or cinematic is being terminated.
Goes from a connected state to either a menu state or a console state
Sends a disconnect message to the server
This is also called on Com_Error and Com_Quit, so it shouldn't cause any errors
=====================
*/
void CL_Disconnect( void ) {
	if ( !com_cl_running || !com_cl_running->integer ) {
		return;
	}

	// A screen up while the world goes is a menu drawn over nothing. There were
	// two interfaces to put away here and there is one.
	if ( cl_rmlMenu ) {
		Cvar_Set( "cl_rmlMenu", "" );
	}

	SCR_StopCinematic ();
	SCR_ResetBackdropFreeze();
	CL_RmlLoadingDone();
	CL_RmlConnectDone();
	CL_RmlCrawlStop();
	CL_RmlSetSubtitle( "", "", qfalse );
	S_ClearSoundBuffer();

	// send a disconnect message to the server
	if ( cls.state >= CA_CONNECTED ) {
		CL_AddReliableCommand( "disconnect" );
		CL_WritePacket();
	}

	CL_ClearState ();

	CL_FreeReliableCommands();

	extern void CL_FreeServerCommands(void);
	CL_FreeServerCommands();

	memset( &clc, 0, sizeof( clc ) );

	cls.state = CA_DISCONNECTED;

	// allow cheats locally
	Cvar_Set( "timescale", "1" );//jic we were skipping
	Cvar_Set( "skippingCinematic", "0" );//jic we were skipping
}


/*
===================
CL_ForwardCommandToServer

adds the current command line as a clientCommand
things like godmode, noclip, etc, are commands directed to the server,
so when they are typed in at the console, they will need to be forwarded.
===================
*/
void CL_ForwardCommandToServer( void ) {
	const char	*cmd;
	char	string[MAX_STRING_CHARS];

	cmd = Cmd_Argv(0);

	// ignore key up commands
	if ( cmd[0] == '-' ) {
		return;
	}

	if ( cls.state != CA_ACTIVE || cmd[0] == '+' ) {
		Com_Printf ("Unknown command \"%s\"\n", cmd);
		return;
	}

	if ( Cmd_Argc() > 1 ) {
		Com_sprintf( string, sizeof(string), "%s %s", cmd, Cmd_Args() );
	} else {
		Q_strncpyz( string, cmd, sizeof(string) );
	}

	CL_AddReliableCommand( string );
}


/*
======================================================================

CONSOLE COMMANDS

======================================================================
*/

/*
==================
CL_ForwardToServer_f
==================
*/
void CL_ForwardToServer_f( void ) {
	if ( cls.state != CA_ACTIVE ) {
		Com_Printf ("Not connected to a server.\n");
		return;
	}

	// don't forward the first argument
	if ( Cmd_Argc() > 1 ) {
		CL_AddReliableCommand( Cmd_Args() );
	}
}

/*
==================
CL_Disconnect_f
==================
*/
void CL_Disconnect_f( void ) {
	SCR_StopCinematic();

	//FIXME:
	// TA codebase added additional CA_CINEMATIC check below, presumably so they could play cinematics
	//	in the menus when disconnected, although having the SCR_StopCinematic() call above is weird.
	// Either there's a bug, or the new version of that function conditionally-doesn't stop cinematics...
	//
	if ( cls.state != CA_DISCONNECTED && cls.state != CA_CINEMATIC ) {
		Com_Error (ERR_DISCONNECT, "Disconnected from server");
	}
}


/*
=================
CL_Vid_Restart_f

Restart the video subsystem
=================
*/
void CL_Vid_Restart_f( void ) {
	S_StopAllSounds();		// don't let them loop during the restart
	S_BeginRegistration();	// all sound handles are now invalid
	// Before the renderer goes, not after: what this drops is handles INTO the
	// renderer, and reading them once it has gone is the same defect a frame
	// earlier.
	CL_RmlRendererLost();

	CL_ShutdownRef(qtrue);
	CL_ShutdownUI();
	CL_ShutdownCGame();

	//rww - sof2mp does this here, but it seems to cause problems in this codebase.
//	CM_ClearMap();

	cls.rendererStarted = qfalse;
	cls.uiStarted = qfalse;
	cls.cgameStarted = qfalse;
	cls.soundRegistered = qfalse;

	CL_InitRef();

	CL_StartHunkUsers();

	// unpause so the cgame definately gets a snapshot and renders a frame
	Cvar_Set( "cl_paused", "0" );
}

/*
=================
CL_Snd_Restart_f

Restart the sound subsystem
The cgame and game must also be forced to restart because
handles will be invalid
=================
*/
void CL_Snd_Restart_f( void ) {
	S_Shutdown();

	S_Init();

//	CL_Vid_Restart_f();

	extern qboolean	s_soundMuted;
	s_soundMuted = qfalse;		// we can play again

	S_RestartMusic();

	extern void S_ReloadAllUsedSounds(void);
	S_ReloadAllUsedSounds();

	extern void AS_ParseSets(void);
	AS_ParseSets();
}
/*
==================
CL_Configstrings_f
==================
*/
void CL_Configstrings_f( void ) {
	if ( cls.state != CA_ACTIVE ) {
		Com_Printf( "Not connected to a server.\n");
		return;
	}

	for ( int s = 0; s < static_cast<int>( df3StateSlot::Count ); ++s ) {
		const df3StateSlot slot = static_cast<df3StateSlot>( s );
		const int cap = DF3_LevelStateCapacity( slot );
		for ( int i = 0; i < cap; ++i ) {
			const std::string &val = cl_levelState.Get( slot, i );
			if ( !val.empty() ) {
				Com_Printf( "%2i:%4i: %s\n", s, i, val.c_str() );
			}
		}
	}
}

/*
==============
CL_Clientinfo_f
==============
*/
static void CL_BuildPlayerInfoString( char *out, size_t outSize ) {
	if ( !out || outSize == 0 ) {
		return;
	}
	out[0] = '\0';
	const char *name = Cvar_VariableString( "name" );
	const char *snd = Cvar_VariableString( "snd" );
	const char *handicap = Cvar_VariableString( "handicap" );
	if ( name && name[0] ) Info_SetValueForKey( out, "name", name );
	if ( snd && snd[0] ) Info_SetValueForKey( out, "snd", snd );
	if ( handicap && handicap[0] ) Info_SetValueForKey( out, "handicap", handicap );
}

void CL_Clientinfo_f( void ) {
	char info[MAX_INFO_STRING];
	CL_BuildPlayerInfoString( info, sizeof( info ) );
	Com_Printf( "--------- Client Information ---------\n" );
	Com_Printf( "state: %i\n", cls.state );
	Com_Printf( "Server: %s\n", cls.servername );
	Com_Printf ("Player settings:\n");
	Info_Print( info );
	Com_Printf( "--------------------------------------\n" );
}


//====================================================================

/*
=================
CL_CheckForResend

Resend a connect message if the last one has timed out
=================
*/
void CL_CheckForResend( void ) {
	char	info[MAX_INFO_STRING];

	if ( cls.state == CA_CINEMATIC || CL_IsRunningInGameCinematic())
	{
		return;
	}

	// resend if we haven't gotten a reply yet
	if ( cls.state != CA_CHALLENGING ) {
		return;
	}

	if ( cls.realtime - clc.connectTime < RETRANSMIT_TIMEOUT ) {
		return;
	}

	clc.connectTime = cls.realtime;
	clc.connectPacketCount++;

	CL_SetConnectProgress( va("(%i)", clc.connectPacketCount ) );

	CL_BuildPlayerInfoString( info, sizeof( info ) );
	Info_SetValueForKey( info, "protocol", va("%i", PROTOCOL_VERSION ) );

	df3ClToSvMsg_t msg;
	msg.kind = df3ClToSvKind::Connect;
	msg.userinfo = info;
	LocalLink_SendToServer( std::move( msg ) );
}

void CL_ProcessLocalMessage( const df3SvToClMsg_t &msg ) {
	clc.lastPacketTime = cls.realtime;

	switch ( msg.kind ) {
	case df3SvToClKind::ConnectResponse:
		if ( cls.state >= CA_CONNECTED ) {
			return;
		}
		if ( cls.state != CA_CHALLENGING ) {
			return;
		}
		cls.state = CA_CONNECTED;
		clc.lastPacketSentTime = -9999000LL;
		return;

	case df3SvToClKind::Print:
		CL_SetConnectMessage( msg.text.c_str() );
		Com_Printf( "%s", msg.text.c_str() );
		return;

	case df3SvToClKind::Disconnect:
		if ( cls.state == CA_ACTIVE ) {
			Com_Printf( "Server disconnected\n" );
			CL_Disconnect();
		}
		return;

	case df3SvToClKind::Gamestate:
		if ( cls.state >= CA_CONNECTED && msg.gamestate ) {
			CL_ReceiveGamestate( *msg.gamestate );
		}
		return;

	case df3SvToClKind::ServerCommand:
		if ( cls.state >= CA_CONNECTED ) {
			CL_ReceiveServerCommand( msg.serverCommand );
		}
		return;

	case df3SvToClKind::Snapshot:
		if ( cls.state >= CA_CONNECTED ) {
			CL_ReceiveSnapshot( msg.snapshot );
		}
		return;
	}
}

/*
==================
CL_CheckTimeout

==================
*/
void CL_CheckTimeout( void ) {
	//
	// check timeout
	//
	if ( ( !CL_CheckPaused() || !sv_paused->integer )
//		&& cls.state >= CA_CONNECTED && cls.state != CA_CINEMATIC
		&& cls.state >= CA_CONNECTED && (cls.state != CA_CINEMATIC && !CL_IsRunningInGameCinematic())
		&& cls.realtime - clc.lastPacketTime > (int64_t)( cl_timeout->value * (float)DF3_USEC_PER_SEC ) ) {
		if (++cl.timeoutcount > 5) {	// timeoutcount saves debugger
			Com_Printf ("\nServer connection timed out.\n");
			CL_Disconnect ();
			return;
		}
	} else {
		cl.timeoutcount = 0;
	}
}

/*
==================
CL_CheckPaused
Check whether client has been paused.
==================
*/
qboolean CL_CheckPaused(void)
{
	// if cl_paused->modified is set, the cvar has only been changed in
	// this frame. Keep paused in this frame to ensure the server doesn't
	// lag behind.
	if(cl_paused->integer || cl_paused->modified)
		return qtrue;

	return qfalse;
}

//============================================================================

/*
==================
CL_CheckUserinfo

==================
*/
void CL_CheckUserinfo( void ) {
	if ( cls.state < CA_CHALLENGING ) {
		return;
	}
	// don't overflow the reliable command buffer when paused
	if ( CL_CheckPaused() ) {
		return;
	}
}


/*
==================
CL_Frame

==================
*/
static unsigned int frameCount;
double avgFrametime=0.0;
void CL_Frame ( int64_t usec ) {

	if ( !com_cl_running->integer ) {
		return;
	}

	// load the ref / cgame if needed
	CL_StartHunkUsers();

	if ( cls.state == CA_DISCONNECTED && !com_sv_running->integer ) {
		// if disconnected, bring up the menu
		if (!CL_CheckPendingCinematic())	// this avoid having the menu flash for one frame before pending cinematics
		{
			CL_RmlSetActiveMenu( "mainMenu" );
		}
	}


	// if recording an avi, lock to a fixed fps
	if ( cl_avidemo->integer ) {
		// save the current screen
		if ( cls.state == CA_ACTIVE ) {
			if (cl_avidemo->integer > 0) {
				Cbuf_ExecuteText( EXEC_NOW, "screenshot silent\n" );
			} else {
				Cbuf_ExecuteText( EXEC_NOW, "screenshot_tga silent\n" );
			}
		}
		// fixed time for next frame
		if (cl_avidemo->integer > 0) {
			usec = DF3_USEC_PER_SEC / cl_avidemo->integer;
		} else {
			usec = DF3_USEC_PER_SEC / -cl_avidemo->integer;
		}
	}

	// save the usec before checking pause
	cls.realFrametime = usec;

	// decide the simulation time
	cls.frametime = usec;
	if(cl_framerate->integer)
	{
		avgFrametime += (double)usec;
		char mess[256];
		if(!(frameCount&0x1f))
		{
			Com_sprintf(mess,"Frame rate=%f\n\n",1000000.0*(1.0/(avgFrametime/32.0)));
	//		OutputDebugString(mess);
			// "%s", not mess: mess is built at run time and a per cent sign in it
			// made Com_Printf read arguments nobody passed.
			Com_Printf("%s", mess);
			avgFrametime=0.0;
		}
		frameCount++;
	}
	cls.realtime += usec;
	if ( cl_timegraph->integer ) {
		SCR_DebugGraph ( (float)cls.realFrametime * 0.00025f, 0 );
	}

	// see if we need to update any userinfo
	CL_CheckUserinfo();

	// if we haven't gotten a packet in a long time,
	// drop the connection
	CL_CheckTimeout();

	// send intentions now
	CL_SendCmd();

	// resend a connection request if necessary
	CL_CheckForResend();

	// decide on the serverTime to render
	CL_SetCGameTime();

	if (cl_pano->integer && cls.state == CA_ACTIVE) {	//grab some panoramic shots
		int i = 1;
		int pref = cl_pano->integer;
		int oldnoprint = cl_noprint->integer;
		Con_Close();
		cl_noprint->integer = 1;	//hide the screen shot msgs
		for (; i <= cl_panoNumShots->integer; i++) {
			Cvar_SetValue( "pano", i );
			SCR_UpdateScreen();// update the screen
			Cbuf_ExecuteText( EXEC_NOW, va("screenshot %dpano%02d\n", pref, i) );	//grab this screen
		}
		Cvar_SetValue( "pano", 0 );	//done
		cl_noprint->integer = oldnoprint;
	}

	if (cl_skippingcin->integer && !cl_endcredits->integer && !com_developer->integer ) {
		if (cl_skippingcin->modified){
			S_StopSounds();		//kill em all but music
			cl_skippingcin->modified=qfalse;
			Com_Printf (S_COLOR_YELLOW "%s", SE_GetString("CON_TEXT_SKIPPING"));
			SCR_UpdateScreen();
		}
	} else {
		// update the screen
		SCR_UpdateScreen();
	}
	// update audio
	S_Update();

	// advance local effects for next frame
	SCR_RunCinematic();

	Con_RunConsole();

	cls.framecount++;
}

//============================================================================

/*
============
CL_ShutdownRef
============
*/
static void CL_ShutdownRef( qboolean restarting ) {
	Z_SetRendererReclaimHooks( nullptr, nullptr );
	Hunk_SetRendererClearHooks( nullptr, nullptr );

	if ( re.Shutdown ) {
		re.Shutdown( qtrue, restarting );
	}

	memset( &re, 0, sizeof( re ) );
}

/*
============================
CL_StartSound

Convenience function for the sound system to be started
REALLY early on Xbox, helps with memory fragmentation.
============================
*/
void CL_StartSound( void ) {
	if ( !cls.soundStarted ) {
		cls.soundStarted = qtrue;
		S_Init();
	}

	if ( !cls.soundRegistered ) {
		cls.soundRegistered = qtrue;
		S_BeginRegistration();
	}
}

/*
============
CL_InitRenderer
============
*/
void CL_InitRenderer( void ) {
	// this sets up the renderer and calls R_Init
	re.BeginRegistration( &cls.glconfig );

	// load character sets
	cls.charSetShader = re.RegisterShaderNoMip("gfx/2d/charsgrid_med");
	cls.whiteShader = re.RegisterShader( "white" );
	g_console_field_width = 119;
	g_consoleField.widthInChars = g_console_field_width;
}

/*
============================
CL_StartHunkUsers

After the server has cleared the hunk, these will need to be restarted
This is the only place that any of these functions are called from
============================
*/
void CL_StartHunkUsers( void ) {
	if ( !com_cl_running->integer ) {
		return;
	}

	if ( !cls.rendererStarted ) {
		cls.rendererStarted = qtrue;
		CL_InitRenderer();
	}

	if ( !cls.soundStarted ) {
		cls.soundStarted = qtrue;
		S_Init();
	}

	if ( !cls.soundRegistered ) {
		cls.soundRegistered = qtrue;
		S_BeginRegistration();
	}

	//we require the ui to be loaded here or else it crashes trying to access the ui on command line map loads
	if ( !cls.uiStarted ) {
		cls.uiStarted = qtrue;
		CL_InitUI();
	}

//	if ( !cls.cgameStarted && cls.state > CA_CONNECTED && cls.state != CA_CINEMATIC ) {
	if ( !cls.cgameStarted && cls.state > CA_CONNECTED && (cls.state != CA_CINEMATIC && !CL_IsRunningInGameCinematic()) )
	{
		cls.cgameStarted = qtrue;
		CL_InitCGame();
	}
}

/*
================
CL_RefPrintf

DLL glue
================
*/
void QDECL CL_RefPrintf( int print_level, const char *fmt, ...) {
	va_list		argptr;
	char		msg[MAXPRINTMSG];

	va_start (argptr,fmt);
	Q_vsnprintf(msg, sizeof(msg), fmt, argptr);
	va_end (argptr);

	if ( print_level == PRINT_ALL ) {
		Com_Printf ("%s", msg);
	} else if ( print_level == PRINT_WARNING ) {
		Com_Printf (S_COLOR_YELLOW "%s", msg);		// yellow
	} else if ( print_level == PRINT_DEVELOPER ) {
		Com_DPrintf (S_COLOR_RED "%s", msg);		// red
	} else if ( print_level == PRINT_ERROR ) {
		// This branch did not exist, so PRINT_ERROR - which is in the enum and
		// is what a renderer reaches for when something is badly wrong but not
		// fatal - printed nothing at all. Found by writing a message for "there
		// is no font loaded, so nothing will have any text in it" and then not
		// being able to find it in the log.
		Com_Printf (S_COLOR_RED "%s", msg);
	}
}

/*
============
String_GetStringValue

DLL glue, but highly reusuable DLL glue at that
============
*/

const char *String_GetStringValue( const char *reference )
{
	return SE_GetString( reference );
}

extern qboolean gbAlreadyDoingLoad;
extern void *gpvCachedMapDiskImage;
extern char  gsCachedMapDiskImage[MAX_QPATH];
extern qboolean gbUsingCachedMapDataRightNow;

char *get_gsCachedMapDiskImage( void )
{
	return gsCachedMapDiskImage;
}

void *get_gpvCachedMapDiskImage( void )
{
	return gpvCachedMapDiskImage;
}

qboolean *get_gbUsingCachedMapDataRightNow( void )
{
	return &gbUsingCachedMapDataRightNow;
}

qboolean *get_gbAlreadyDoingLoad( void )
{
	return &gbAlreadyDoingLoad;
}

void *CL_Malloc(int64_t iSize, memtag_t eTag, qboolean bZeroit, int iAlign)
{
#ifdef DEBUG_ZONE_ALLOCS
    (void)iAlign;
    return Z_Malloc(iSize, eTag, bZeroit);
#else
    return Z_Malloc(iSize, eTag, bZeroit, iAlign);
#endif
}

/*
============
CL_InitRef
============
*/
extern qboolean S_FileExists( const char *psFilename );
extern bool CM_CullWorldBox (const cplane_t *frustum, const vec3pair_t bounds);
extern qboolean SND_RegisterAudio_LevelLoadEnd(qboolean bDeleteEverythingNotUsedThisLevel /* 99% qfalse */);
extern cvar_t *Cvar_Set2( const char *var_name, const char *value, qboolean force);

// The renderer is linked in. There is no file to find, no symbol to look up, no
// second heap, and no unload path that has to put the world back exactly as it
// found it - and no refimport_t either.

extern "C" refexport_t *GetRefAPI( int apiVersion );

static qboolean CL_ReclaimImagesHook( void ) {
	return re.RegisterImages_LevelLoadEnd ? re.RegisterImages_LevelLoadEnd() : qfalse;
}

static qboolean CL_ReclaimModelsHook( void ) {
	return re.RegisterModels_LevelLoadEnd ? re.RegisterModels_LevelLoadEnd( qtrue ) : qfalse;
}

static void CL_HunkClearBeginHook( void ) {
	if ( re.RE_HunkClearBegin ) {
		re.RE_HunkClearBegin();
	}
}

static void CL_HunkClearEndHook( void ) {
	if ( re.RE_HunkClear ) {
		re.RE_HunkClear();
	}
}

qboolean CL_IsClientActive( void ) {
	return ( cls.state >= CA_ACTIVE ) ? qtrue : qfalse;
}

qboolean CL_IsCtrlKeyDown( void ) {
	return kg.keys[A_CTRL].down ? qtrue : qfalse;
}

void CL_GetInputState( df3ClientInputState_t *out ) {
	if ( !out ) {
		return;
	}
	out->connState = (int)cls.state;
	out->isLoading = ( cls.state != CA_DISCONNECTED && cls.state != CA_ACTIVE ) ? qtrue : qfalse;
	out->isFullscreen = cls.glconfig.isFullscreen ? qtrue : qfalse;
	out->cursorActive = cls.cursorActive ? qtrue : qfalse;
	out->consoleOpen = Con_IsOpen();
	out->consoleWantsMouse = CL_ConsoleWantsMouse();
	out->vidWidth = cls.glconfig.vidWidth;
	out->vidHeight = cls.glconfig.vidHeight;
}

void CL_InitRef( void ) {
	Com_Printf( "----- Initializing Renderer ----\n" );
	Com_Printf( "renderer: rd-vulkan, built in\n" );

	refexport_t *ret = GetRefAPI( REF_API_VERSION );
	if ( !ret ) {
		Com_Error( ERR_FATAL, "Couldn't initialize refresh" );
	}

	re = *ret;
	Z_SetRendererReclaimHooks( CL_ReclaimImagesHook, CL_ReclaimModelsHook );
	Hunk_SetRendererClearHooks( CL_HunkClearBeginHook, CL_HunkClearEndHook );

	Com_Printf( "-------------------------------\n");

	// unpause so the cgame definately gets a snapshot and renders a frame
	Cvar_Set( "cl_paused", "0" );
}


//===========================================================================================

void CL_CompleteCinematic( char *args, int argNum );

/*
====================
CL_Init
====================
*/
void CL_Init( void ) {
	Com_Printf( "----- Client Initialization -----\n" );

	Con_Init ();

	CL_ClearState ();

	cls.state = CA_DISCONNECTED;	// no longer CA_UNINITIALIZED
	// Console opens on demand via Con_ToggleConsole_f.
	cls.realtime = 0;

	CL_InitInput ();

	//
	// register our variables
	//
	cl_noprint = Cvar_Get( "cl_noprint", "0", 0 ,
		"swallow console output instead of printing it" );

	// HOW OFTEN THE LOADING SCREEN IS ACTUALLY REDRAWN - LOAD-04. The game asks
	// after every caption; the engine decides how often the picture changes.
	// Nought draws every request, which is what it did before this existed.
	cl_loadScreenHz = Cvar_Get( "cl_loadScreenHz", "20", CVAR_ARCHIVE_ND,
		"how many times a second the loading screen is redrawn, 0 for every request" );

	cl_timeout = Cvar_Get ("cl_timeout", "125", 0,
		"how many seconds without a packet before the client gives up on the server" );

	cl_timeNudge = Cvar_Get ("cl_timeNudge", "0", CVAR_TEMP,
		"shift the client's clock by this many milliseconds against the server's" );
	cl_showTimeDelta = Cvar_Get ("cl_showTimeDelta", "0", CVAR_TEMP ,
		"print how far the client's clock is drifting from the server's" );
	cl_newClock = Cvar_Get ("cl_newClock", "1", 0,
		"use the newer clock for interpolating between snapshots" );
	cl_activeAction = Cvar_Get( "activeAction", "", CVAR_TEMP,
		"a command line the server asked the client to run once it is connected; cleared as soon as it runs" );

	cl_avidemo = Cvar_Get ("cl_avidemo", "0", 0,
		"non-zero writes every frame to disk at that many frames a second" );
	cl_pano = Cvar_Get ("pano", "0", 0,
		"set it non-zero to take a ring of panoramic screenshots; the engine then writes the shot number back into it as it goes" );
	cl_panoNumShots= Cvar_Get ("panoNumShots", "10", CVAR_ARCHIVE_ND,
		"how many shots a panoramic sequence takes around the circle" );
	cl_skippingcin = Cvar_Get ("skippingCinematic", "0", CVAR_ROM);
	// How long a key has to be held to end a cutscene. One name for one number:
	// the gamecode registers the same cvar for the camera cutscenes it drives,
	// because whether the scene is a film or a camera is not something the
	// player knows or should have to.
	cl_cinematicSkipHold = Cvar_Get ("cl_cinematicSkipHold", "800", CVAR_ARCHIVE,
		"how long, in milliseconds, the use key must be held to skip a cutscene; a tap does nothing" );
	cl_endcredits = Cvar_Get ("cg_endcredits", "0", 0,
		"1 rolls the end credits over the screen and disconnects when they finish" );

	cl_yawspeed = Cvar_Get ("cl_yawspeed", "140", CVAR_ARCHIVE_ND,
		"keyboard turn speed in degrees per second held down" );
	cl_pitchspeed = Cvar_Get ("cl_pitchspeed", "140", CVAR_ARCHIVE_ND,
		"keyboard look up and down speed in degrees per second held down" );
	cl_anglespeedkey = Cvar_Get ("cl_anglespeedkey", "1.5", CVAR_ARCHIVE_ND,
		"multiplier on keyboard turn and look speed while +speed is held" );

	cl_run = Cvar_Get ("cl_run", "1", CVAR_ARCHIVE_ND,
		"deprecated legacy cvar; player runs by default and holds +speed (Shift) to sprint" );
	cl_sensitivity = Cvar_Get ("sensitivity", "5", CVAR_ARCHIVE,
		"mouse sensitivity, applied to both axes" );
	cl_mouseAccel = Cvar_Get ("cl_mouseAccel", "0", CVAR_ARCHIVE_ND,
		"extra sensitivity added per unit of mouse speed, 0 is no acceleration" );
	cl_freelook = Cvar_Get( "cl_freelook", "1", CVAR_ARCHIVE_ND ,
		"0 makes mouse Y move forward and back and recentres the view, 1 is mouselook" );

	cl_showMouseRate = Cvar_Get ("cl_showmouserate", "0", 0,
		"print how many mouse events arrived each frame" );

	cl_allowAltEnter = Cvar_Get ("cl_allowAltEnter", "1", CVAR_ARCHIVE_ND,
		"let alt and enter together switch between window and fullscreen" );
	cl_inGameVideo = Cvar_Get ("cl_inGameVideo", "1", CVAR_ARCHIVE_ND,
		"play the videos maps put on screens in the world" );
	cl_framerate	= Cvar_Get ("cl_framerate", "0", CVAR_TEMP,
		"print the frame rate to the console every second" );

	// init autoswitch so the ui will have it correctly even
	// if the cgame hasn't been started
	Cvar_Get ("cg_autoswitch", "1", CVAR_ARCHIVE,
		"switching on pickup: 0 never, 1 to the best non-explosive, 2 to the best of any kind" );

	m_pitch = Cvar_Get ("m_pitch", "0.022", CVAR_ARCHIVE_ND,
		"degrees of pitch per mouse count, negative inverts vertical look" );
	m_yaw = Cvar_Get ("m_yaw", "0.022", CVAR_ARCHIVE_ND,
		"degrees of yaw per mouse count" );
	m_forward = Cvar_Get ("m_forward", "0.25", CVAR_ARCHIVE_ND,
		"scale from mouse Y to forward and back movement when mouselook is off" );
	m_side = Cvar_Get ("m_side", "0.25", CVAR_ARCHIVE_ND,
		"scale from mouse X to strafe movement while +strafe is held" );
	m_filter = Cvar_Get ("m_filter", "0", CVAR_ARCHIVE_ND,
		"1 averages this frame's mouse movement with the last one to smooth it" );

	// ~ and `, as keys and characters
	cl_consoleKeys = Cvar_Get( "cl_consoleKeys", "~ ` 0x7e 0x60 0xb2", CVAR_ARCHIVE,
		"which keys open the console, by character or by hex code" );
	cl_consoleUseScanCode = Cvar_Get( "cl_consoleUseScanCode", "1", CVAR_ARCHIVE,
		"match the console key by its physical position rather than by what it types, which is what makes it work on a non-US layout" );
	cl_consoleShiftRequirement = Cvar_Get( "cl_consoleShiftRequirement", "0", CVAR_ARCHIVE ,
		"1 requires shift with the console key, for keyboard layouts where that key is needed for typing" );

	CL_InitGameUserCvars();

	//
	// register our commands
	//
	Cmd_AddCommand ("cmd", CL_ForwardToServer_f);
	Cmd_AddCommand ("configstrings", CL_Configstrings_f);
	Cmd_AddCommand ("clientinfo", CL_Clientinfo_f);
	Cmd_AddCommand ("snd_restart", CL_Snd_Restart_f);
	Cmd_AddCommand ("vid_restart", CL_Vid_Restart_f);
	Cmd_AddCommand ("disconnect", CL_Disconnect_f);
	Cmd_AddCommand ("cinematic", CL_PlayCinematic_f);
	Cmd_SetCommandCompletionFunc( "cinematic", CL_CompleteCinematic );
	Cmd_AddCommand ("ingamecinematic", CL_PlayInGameCinematic_f);
	CL_CinDirectorInitCommands();
	Cmd_AddCommand ("uimenu", CL_GenericMenu_f);
	Cmd_AddCommand ("datapad", CL_DataPad_f);
	Cmd_AddCommand ("endscreendissolve", CL_EndScreenDissolve_f);

	// Who the pointer belongs to, on demand. See CL_MouseOwner_f.
	CL_InitMouseOwner();

	CL_InitRef();

	// After the renderer, because everything this will eventually draw with
	// belongs to the renderer, and before the screen, because the screen is
	// the first thing that will ask for a document.
	CL_RmlInit();

	CL_StartHunkUsers();

	SCR_Init ();

	CL_HotReloadInit();

	Cbuf_Execute ();

	Cvar_Set( "cl_running", "1" );

	Com_Printf( "----- Client Initialization Complete -----\n" );
}


/*
===============
CL_Shutdown

===============
*/
void CL_Shutdown( void ) {
	static qboolean recursive = qfalse;

	if ( !com_cl_running || !com_cl_running->integer ) {
		return;
	}

	Com_Printf( "----- CL_Shutdown -----\n" );

	if ( recursive ) {
		Com_Printf( "WARNING: Recursive CL_Shutdown called!\n" );
		return;
	}
	recursive = qtrue;

	CL_HotReloadShutdown();
	CL_ShutdownUI();
	CL_RmlShutdown();
	CL_Disconnect();
	DF3_Physics_Shutdown();

	S_Shutdown();
	CL_ShutdownRef(qfalse);

	Cmd_RemoveCommand ("cmd");
	Cmd_RemoveCommand ("configstrings");
	Cmd_RemoveCommand ("clientinfo");
	Cmd_RemoveCommand ("snd_restart");
	Cmd_RemoveCommand ("vid_restart");
	Cmd_RemoveCommand ("disconnect");
	Cmd_RemoveCommand ("cinematic");
	Cmd_RemoveCommand ("ingamecinematic");
	Cmd_RemoveCommand ("uimenu");
	Cmd_RemoveCommand ("datapad");
	Cmd_RemoveCommand ("endscreendissolve");

	Cvar_Set( "cl_running", "0" );

	recursive = qfalse;

	memset( &cls, 0, sizeof( cls ) );

	Com_Printf( "-----------------------\n" );
}

