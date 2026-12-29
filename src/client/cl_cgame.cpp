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

// cl_cgame.c  -- client system interaction with client game

// leave this as first line for PCH reasons...
//
#include "../server/exe_headers.h"
#include "client_ui.h"

#include "client.h"
#include "ui/rml/cl_rml.h"
#include "vmachine.h"

vm_t	cgvm;

extern void S_UpdateAmbientSet ( const char *name, vec3_t origin );
extern void AS_ParseSets( void );
extern void	AS_AddPrecacheEntry( const char *name );

intptr_t QDECL CL_CgameSystemCalls( const intptr_t *args );

extern "C" void QDECL dllEntry( intptr_t (QDECL *syscallptr)( const intptr_t *args ) );
extern "C" intptr_t QDECL vmMain( int command, intptr_t arg0, intptr_t arg1, intptr_t arg2, intptr_t arg3, intptr_t arg4, intptr_t arg5, intptr_t arg6, intptr_t arg7 );

qboolean CL_InitCGameVM( void )
{
	cgvm.entryPoint = vmMain;
	dllEntry( CL_CgameSystemCalls );
	return qtrue;
}

void CL_GetGlconfig( glconfig_t *glconfig ) {
	if ( re.GetGlconfig ) {
		re.GetGlconfig( &cls.glconfig );
	}
	*glconfig = cls.glconfig;
}

extern float cl_mPitchOverride;
extern float cl_mYawOverride;
void CL_SetUserCmdValue( int userCmdValue, float sensitivityScale, float mPitchOverride, float mYawOverride ) {
	cl.cgameUserCmdValue = userCmdValue;
	cl.cgameSensitivity = sensitivityScale;
	cl_mPitchOverride = mPitchOverride;
	cl_mYawOverride = mYawOverride;
}

void CL_CM_LoadMap( const char *mapname, qboolean subBSP ) {
	int		checksum;

	CM_LoadMap( mapname, qtrue, &checksum, subBSP );
}

void CL_ShutdownCGame( void ) {
	cls.cgameStarted = qfalse;

	if ( !cgvm.entryPoint ) {
		return;
	}
	VM_Call( CG_SHUTDOWN );
}

// Single-process cgame trap dispatch (REF-04: pruned to live syscalls only).
intptr_t QDECL CL_CgameSystemCalls( const intptr_t *args ) {
	switch( args[0] ) {
	case CG_CVAR_REGISTER:
		Cvar_Register( (vmCvar_t *) VMA(1), (const char *) VMA(2), (const char *) VMA(3), args[4],
			(const char *) VMA(5) );
		return 0;
	case CG_CVAR_UPDATE:
		Cvar_Update( (vmCvar_t *) VMA(1) );
		return 0;
	case CG_CVAR_SET:
		Cvar_Set( (const char *) VMA(1), (const char *) VMA(2) );
		return 0;
	case CG_SENDCONSOLECOMMAND:
		Cbuf_AddText( (const char *) VMA(1) );
		return 0;
	case CG_CM_LOADMAP:
		CL_CM_LoadMap( (const char *) VMA(1), (qboolean)(args[2] != 0) );
		return 0;
	case CG_S_STOPENTITYSOUND:
		S_StopEntitySound( args[1], args[2] );
		return 0;
	case CG_S_STARTSOUND:
		if ( !cls.cgameStarted ) {
			return 0;
		}
		S_StartSound( (float *) VMA(1), args[2], (soundChannel_t)args[3], args[4] );
		return 0;
	case CG_S_UPDATEAMBIENTSET:
		if ( !cls.cgameStarted ) {
			return 0;
		}
		S_UpdateAmbientSet( (const char *) VMA(1), (float *) VMA(2) );
		return 0;
	case CG_AS_PARSESETS:
		AS_ParseSets();
		return 0;
	case CG_AS_ADDENTRY:
		AS_AddPrecacheEntry( (const char *) VMA(1) );
		return 0;
	case CG_S_STARTLOCALSOUND:
		if ( !cls.cgameStarted ) {
			return 0;
		}
		S_StartLocalSound( args[1], args[2] );
		return 0;
	case CG_S_CLEARLOOPINGSOUNDS:
		S_ClearLoopingSounds();
		return 0;
	case CG_S_ADDLOOPINGSOUND:
		if ( !cls.cgameStarted ) {
			return 0;
		}
		S_AddLoopingSound( args[1], (const float *) VMA(2), (const float *) VMA(3), args[4], (soundChannel_t)args[5] );
		return 0;
	case CG_S_RESPATIALIZE:
		S_Respatialize( args[1], (const float *) VMA(2), (float(*)[3]) VMA(3), (qboolean)(args[4] != 0) );
		return 0;
	case CG_S_REGISTERSOUND:
		return S_RegisterSound( (const char *) VMA(1) );
	case CG_S_STARTBACKGROUNDTRACK:
		S_StartBackgroundTrack( (const char *) VMA(1), (const char *) VMA(2), (qboolean)(args[3] != 0) );
		return 0;
	case CG_R_LOADWORLDMAP:
		re.LoadWorld( (const char *) VMA(1) );
		return 0;
	case CG_R_REGISTERMODEL:
		return re.RegisterModel( (const char *) VMA(1) );
	case CG_R_REGISTERSHADER:
		return re.RegisterShader( (const char *) VMA(1) );
	case CG_R_CLEARSCENE:
		re.ClearScene();
		return 0;
	case CG_R_ADDREFENTITYTOSCENE:
		re.AddRefEntityToScene( (const refEntity_t *) VMA(1) );
		return 0;
	case CG_R_ADDPOLYTOSCENE:
		re.AddPolyToScene( args[1], args[2], (const polyVert_t *) VMA(3) );
		return 0;
	case CG_R_ADDDECAL:
		if ( re.AddDecal ) {
			re.AddDecal( (const refDecal_t *) VMA(1) );
		}
		return 0;
	case CG_R_ADDFXINSTANCES:
		if ( re.AddFxInstances ) {
			re.AddFxInstances( args[1], (const refFxInstance_t *) VMA(2), args[3], args[4] );
		}
		return 0;
	case CG_R_ADDLIGHTTOSCENE:
		re.AddLightToScene( (const float *) VMA(1), VMF(2), VMF(3), VMF(4), VMF(5) );
		return 0;
	case CG_R_ADDCOOKIELIGHTTOSCENE:
		if ( re.AddCookieLightToScene ) {
			re.AddCookieLightToScene( (const refCookieLight_t *) VMA(1) );
		}
		return 0;
	case CG_R_ADDDFOSCORCH:
		if ( re.AddDfoEntityScorch ) {
			re.AddDfoEntityScorch( (const refDfoScorch_t *) VMA(1) );
		}
		return 0;
	case CG_R_CLEARDFOSCORCH:
		if ( re.ClearDfoEntityScorches ) {
			re.ClearDfoEntityScorches( args[1] );
		}
		return 0;
	case CG_R_EXTINGUISH_SCREEN_LIGHT:
		if ( re.ExtinguishScreenLightAt ) {
			re.ExtinguishScreenLightAt( (const float *) VMA(1), VMF(2) );
		}
		return 0;
	case CG_R_RENDERSCENE:
		re.RenderScene( (const refdef_t *) VMA(1) );
		return 0;
	case CG_R_SETCOLOR:
		re.SetColor( (const float *) VMA(1) );
		return 0;
	case CG_R_DRAWSTRETCHPIC:
		re.DrawStretchPic( VMF(1), VMF(2), VMF(3), VMF(4), VMF(5), VMF(6), VMF(7), VMF(8), args[9] );
		return 0;
	case CG_GETGLCONFIG:
		CL_GetGlconfig( (glconfig_t *) VMA(1) );
		return 0;
	case CG_SETUSERCMDVALUE:
		CL_SetUserCmdValue( args[1], VMF(2), VMF(3), VMF(4) );
		return 0;
	case CG_R_SET_LIGHT_STYLE:
		re.SetLightStyle( args[1], args[2] );
		return 0;
	case CG_R_WORLD_EFFECT_COMMAND:
		re.WorldEffectCommand( (const char *) VMA(1) );
		return 0;
	case CG_RML_SETSUBTITLE:
		return CL_RmlSetSubtitle( (const char *)VMA(1), (const char *)VMA(2), (qboolean)args[3] );
	default:
		Com_Error( ERR_DROP, "Bad cgame system trap: %ld", (long int) args[0] );
	}
	return 0;
}


/*
====================
CL_InitCGame

Should only be called by CL_StartHunkUsers
====================
*/
extern qboolean Sys_LowPhysicalMemory();
void CL_InitCGame( void ) {
	const char			*info;
	const char			*mapname;
	//int		t1, t2;

	//t1 = Sys_Milliseconds();

	// put away the console
	Con_Close();

	// find the current mapname
	info = cl_levelState.serverInfo.c_str();
	mapname = Info_ValueForKey( info, "mapname" );
	Com_sprintf( cl.mapname, sizeof( cl.mapname ), "maps/%s.bsp", mapname );

	cls.state = CA_LOADING;

	Com_LoadPhase( "starting cgame" );

	// See the note in SCR_UpdateScreen: nine of the load's thirteen seconds are
	// inside the call below, and the renderer's whole share of the load is one
	// millisecond. Cleared here so the count belongs to cgame's startup and not
	// to whatever drew before it.
	cl_loadScreenDraws = 0;
	cl_loadScreenMs = 0;
	cl_loadScreenBuildNs = 0;
	cl_loadScreenPresentNs = 0;
	cl_loadScreenSkipped = 0;

	// Ensure the in-process EF2 cgame entry point is wired before CG_INIT.
	if ( !cgvm.entryPoint ) {
		CL_InitCGameVM();
	}

	// init for this gamestate
	VM_Call( CG_INIT, clc.serverCommandSequence );

	// Split - LOAD-04. "building" is the cgame's draw code and the commands it
	// queues, which is ours; "presenting" is the backend, the submit and the
	// swapchain, which on a headless bench is llvmpipe rasterising in software
	// and on a player's machine is a graphics card. A number that is mostly the
	// second half is the bench and not the engine.
	Com_Printf( "loading screen: %i frame(s) drawn, %i ms; %i request(s) declined\n",
		cl_loadScreenDraws, cl_loadScreenMs, cl_loadScreenSkipped );
	Com_Printf( "  %-10s %5i ms\n", "building", (int)( cl_loadScreenBuildNs / 1000000 ) );
	Com_Printf( "  %-10s %5i ms\n", "presenting", (int)( cl_loadScreenPresentNs / 1000000 ) );

	// reset any CVAR_CHEAT cvars registered by cgame
	if ( !cl_connectedToCheatServer )
		Cvar_SetCheatState();

	// we will send a usercmd this frame, which
	// will cause the server to send us the first snapshot
	cls.state = CA_PRIMED;

	//t2 = Sys_Milliseconds();

	//Com_Printf( "CL_InitCGame: %5.2f seconds\n", (t2-t1)/1000.0 );
	Com_LoadPhase( "uploading images and paging memory in" );
	// have the renderer touch all its images, so they are present
	// on the card even if the driver does deferred loading
	re.EndRegistration();

	// LOAD-08: level load is complete; release retained .dfw buffers while keeping
	// single-use .dfmap alive until CL_RmlMapUpdateFog consumes it on CA_ACTIVE.
	FS_PreloadClearRetained();

	// make sure everything is paged in
//	if (!Sys_LowPhysicalMemory())
	{
		Com_TouchMemory();
	}

	// clear anything that got printed
	Con_ClearNotify ();

	// The end of the load, and the last place that is true: after this the
	// client is primed and the next thing that happens is a frame.
	Com_LoadPhaseReport();
}


/*
====================
CL_GameCommand

See if the current console command is claimed by the cgame
====================
*/
qboolean CL_GameCommand( void ) {
	if ( cls.state != CA_ACTIVE ) {
		return qfalse;
	}

	return (qboolean)(VM_Call( CG_CONSOLE_COMMAND ) != 0);
}



/*
=====================
CL_CGameRendering
=====================
*/
void CL_CGameRendering( stereoFrame_t stereo ) {
	static_assert( sizeof( intptr_t ) >= sizeof( int64_t ), "VM_Call requires 64-bit intptr_t for microsecond timestamps" );
	VM_Call( CG_DRAW_ACTIVE_FRAME, (intptr_t)cl.serverTime, stereo, qfalse );
}


// Local single-player server runs in-process at 0 ping (REF-04): lock directly
// to serverTime instead of running Q3 network packet-loss drift compensation.
#define	RESET_TIME	300000LL

void CL_AdjustTimeDelta( void ) {
	cl.newSnapshots = qfalse;
	cl.extrapolatedSnapshot = qfalse;

	const int64_t newDelta = cl.frame.serverTime - cls.realtime;
	const int64_t deltaDelta = std::llabs( newDelta - cl.serverTimeDelta );

	cl.serverTimeDelta = newDelta;
	if ( deltaDelta > RESET_TIME ) {
		cl.oldServerTime = cl.frame.serverTime;
		cl.serverTime = cl.frame.serverTime;
		if ( cl_showTimeDelta->integer ) {
			Com_Printf( "<RESET> " );
		}
	}

	if ( cl_showTimeDelta->integer ) {
		Com_Printf( "%lld ", (long long)cl.serverTimeDelta );
	}
}


/*
==================
CL_FirstSnapshot
==================
*/
void CL_FirstSnapshot( void ) {

	re.RegisterMedia_LevelLoadEnd();

	cls.state = CA_ACTIVE;

	// set the timedelta so we are exactly on this first frame
	cl.serverTimeDelta = cl.frame.serverTime - cls.realtime;
	cl.oldServerTime = cl.frame.serverTime;

	// if this is the first frame of active play,
	// execute the contents of activeAction now
	// this is to allow scripting a timedemo to start right
	// after loading
	if ( cl_activeAction->string[0] ) {
		Cbuf_AddText( cl_activeAction->string );
		Cvar_Set( "activeAction", "" );
	}
}

/*
==================
CL_SetCGameTime
==================
*/
void CL_SetCGameTime( void ) {

	// getting a valid frame message ends the connection process
	if ( cls.state != CA_ACTIVE ) {
		if ( cls.state != CA_PRIMED ) {
			return;
		}
		if ( cl.newSnapshots ) {
			cl.newSnapshots = qfalse;
			CL_FirstSnapshot();
		}

		if ( cls.state != CA_ACTIVE ) {
			return;
		}
	}

	// if we have gotten to this point, cl.frame is guaranteed to be valid
	if ( !cl.frame.valid ) {
		Com_Error( ERR_DROP, "CL_SetCGameTime: !cl.snap.valid" );
	}

	// allow pause in single player
	if ( sv_paused->integer && CL_CheckPaused() && com_sv_running->integer ) {
		// paused
		return;
	}

	if ( cl.frame.serverTime < cl.oldFrameServerTime ) {
		Com_Error( ERR_DROP, "cl.frame.serverTime < cl.oldFrameServerTime" );
	}
	cl.oldFrameServerTime = cl.frame.serverTime;


	// get our current view of time

	// cl_timeNudge is a user adjustable cvar that allows more
	// or less latency to be added in the interest of better
	// smoothness or better responsiveness.
	cl.serverTime = cls.realtime + cl.serverTimeDelta - (int64_t)cl_timeNudge->integer * DF3_USEC_PER_MSEC;

	// guarantee that time will never flow backwards, even if
	// serverTimeDelta made an adjustment or cl_timeNudge was changed
	if ( cl.serverTime < cl.oldServerTime ) {
		cl.serverTime = cl.oldServerTime;
	}
	cl.oldServerTime = cl.serverTime;

	// note if we are almost past the latest frame (without timeNudge),
	// so we will try and adjust back a bit when the next snapshot arrives
	if ( cls.realtime + cl.serverTimeDelta >= cl.frame.serverTime - 5 * DF3_USEC_PER_MSEC ) {
		cl.extrapolatedSnapshot = qtrue;
	}

	// if we have gotten new snapshots, drift serverTimeDelta
	// don't do this every frame, or a period of packet loss would
	// make a huge adjustment
	if ( cl.newSnapshots ) {
		CL_AdjustTimeDelta();
	}
}

