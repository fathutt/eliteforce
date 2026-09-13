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
#include "cl_rml.h"
#include "vmachine.h"
#include "qcommon/stringed_ingame.h"
#include "cl_hudlayout.h"
#include "sys/sys_loadlib.h"

vm_t	cgvm;
/*
Ghoul2 Insert Start
*/

#if !defined(G2_H_INC)
	#include "../ghoul2/G2.h"
#endif

/*
Ghoul2 Insert End
*/

//FIXME: Temp
extern void S_UpdateAmbientSet ( const char *name, vec3_t origin );
extern int S_AddLocalSet( const char *name, vec3_t listener_origin, vec3_t origin, int entID, int time );
extern void AS_ParseSets( void );
extern sfxHandle_t AS_GetBModelSound( const char *name, int stage );
extern void	AS_AddPrecacheEntry( const char *name );

extern qboolean R_inPVS( vec3_t p1, vec3_t p2 );

qboolean CL_InitCGameVM( void *gameLibrary )
{
	typedef intptr_t SyscallProc( intptr_t, ... );
	typedef void DllEntryProc( SyscallProc * );

	DllEntryProc *dllEntry = (DllEntryProc *)Sys_LoadFunction( gameLibrary, "dllEntry" );

	// NOTE: arm64 mac has a different calling convention for fixed parameters vs. variadic parameters.
	//       As the cgame entryPoints (vmMain) in jk2 and jka use fixed arg0 to arg7 we can't use "..." around here or we end up with undefined behavior.
	//       See: https://developer.apple.com/documentation/apple-silicon/addressing-architectural-differences-in-your-macos-code
	cgvm.entryPoint = (intptr_t (*)(int,intptr_t,intptr_t,intptr_t,intptr_t,intptr_t,intptr_t,intptr_t,intptr_t))Sys_LoadFunction( gameLibrary, "vmMain" );

	if ( !cgvm.entryPoint || !dllEntry ) {
		const char *gamename = Com_IsOutcast() ? "jogame" : "jagame";

		Com_Printf( "CL_InitCGameVM: client game entry point not found in %s" ARCH_STRING DLL_EXT ": %s\n",
					gamename, Sys_LibraryError() );
		return qfalse;
	}

	dllEntry( VM_DllSyscall );

	return qtrue;
}

/*
====================
CL_GetGameState
====================
*/
void CL_GetGameState( gameState_t *gs ) {
	*gs = cl.gameState;
}

/*
====================
CL_GetGlconfig
====================
*/
void CL_GetGlconfig( glconfig_t *glconfig ) {
	*glconfig = cls.glconfig;
}


/*
====================
CL_GetUserCmd
====================
*/
qboolean CL_GetUserCmd( int cmdNumber, usercmd_t *ucmd ) {
	// cmds[cmdNumber] is the last properly generated command

	// can't return anything that we haven't created yet
	if ( cmdNumber > cl.cmdNumber ) {
		Com_Error( ERR_DROP, "CL_GetUserCmd: %i >= %i", cmdNumber, cl.cmdNumber );
	}

	// the usercmd has been overwritten in the wrapping
	// buffer because it is too far out of date
	if ( cmdNumber <= cl.cmdNumber - CMD_BACKUP ) {
		return qfalse;
	}

	*ucmd = cl.cmds[ cmdNumber & CMD_MASK ];

	return qtrue;
}

int CL_GetCurrentCmdNumber( void ) {
	return cl.cmdNumber;
}


/*
====================
CL_GetParseEntityState
====================
*/
/*
qboolean	CL_GetParseEntityState( int parseEntityNumber, entityState_t *state ) {
	// can't return anything that hasn't been parsed yet
	if ( parseEntityNumber >= cl.parseEntitiesNum ) {
		Com_Error( ERR_DROP, "CL_GetParseEntityState: %i >= %i",
			parseEntityNumber, cl.parseEntitiesNum );
	}

	// can't return anything that has been overwritten in the circular buffer
	if ( parseEntityNumber <= cl.parseEntitiesNum - MAX_PARSE_ENTITIES ) {
		return qfalse;
	}

	*state = cl.parseEntities[ parseEntityNumber & ( MAX_PARSE_ENTITIES - 1 ) ];
	return qtrue;
}
*/

/*
====================
CL_GetCurrentSnapshotNumber
====================
*/
void	CL_GetCurrentSnapshotNumber( int *snapshotNumber, int *serverTime ) {
	*snapshotNumber = cl.frame.messageNum;
	*serverTime = cl.frame.serverTime;
}

/*
====================
CL_GetSnapshot
====================
*/
qboolean	CL_GetSnapshot( int snapshotNumber, snapshot_t *snapshot ) {
	clSnapshot_t	*clSnap;
	int				i, count;

	if ( snapshotNumber > cl.frame.messageNum ) {
		Com_Error( ERR_DROP, "CL_GetSnapshot: snapshotNumber > cl.frame.messageNum" );
	}

	// if the frame has fallen out of the circular buffer, we can't return it
	if ( cl.frame.messageNum - snapshotNumber >= PACKET_BACKUP ) {
		return qfalse;
	}

	// if the frame is not valid, we can't return it
	clSnap = &cl.frames[snapshotNumber & PACKET_MASK];
	if ( !clSnap->valid ) {
		return qfalse;
	}

	// if the entities in the frame have fallen out of their
	// circular buffer, we can't return it
	if ( cl.parseEntitiesNum - clSnap->parseEntitiesNum >= MAX_PARSE_ENTITIES ) {
		return qfalse;
	}

	// write the snapshot
	snapshot->snapFlags = clSnap->snapFlags;
	snapshot->serverCommandSequence = clSnap->serverCommandNum;
	snapshot->serverTime = clSnap->serverTime;
	memcpy( snapshot->areamask, clSnap->areamask, sizeof( snapshot->areamask ) );
	snapshot->cmdNum = clSnap->cmdNum;
	snapshot->ps = clSnap->ps;
	count = clSnap->numEntities;
	if ( count > MAX_ENTITIES_IN_SNAPSHOT ) {
		Com_DPrintf( "CL_GetSnapshot: truncated %i entities to %i\n", count, MAX_ENTITIES_IN_SNAPSHOT );
		count = MAX_ENTITIES_IN_SNAPSHOT;
	}
	snapshot->numEntities = count;
/*
Ghoul2 Insert Start
*/
 	for ( i = 0 ; i < count ; i++ )
	{

		int entNum =  ( clSnap->parseEntitiesNum + i ) & (MAX_PARSE_ENTITIES-1) ;
		snapshot->entities[i] = cl.parseEntities[ entNum ];
	}
/*
Ghoul2 Insert End
*/


	// FIXME: configstring changes and server commands!!!

	return qtrue;
}


qboolean CL_GetDefaultState(int index, entityState_t *state)
{
	if (index < 0 || index >= MAX_GENTITIES)
	{
		return qfalse;
	}

	// Is this safe? I think so. But it's still ugly as sin.
	if (!(sv.svEntities[index].baseline.eFlags & EF_PERMANENT))
//	if (!(cl.entityBaselines[index].eFlags & EF_PERMANENT))
	{
		return qfalse;
	}

	*state = sv.svEntities[index].baseline;
//	*state = cl.entityBaselines[index];

	return qtrue;
}

extern float cl_mPitchOverride;
extern float cl_mYawOverride;
void CL_SetUserCmdValue( int userCmdValue, float sensitivityScale, float mPitchOverride, float mYawOverride ) {
	cl.cgameUserCmdValue = userCmdValue;
	cl.cgameSensitivity = sensitivityScale;
	cl_mPitchOverride = mPitchOverride;
	cl_mYawOverride = mYawOverride;
}

extern vec3_t cl_overriddenAngles;
extern qboolean cl_overrideAngles;
void CL_SetUserCmdAngles( float pitchOverride, float yawOverride, float rollOverride ) {
	cl_overriddenAngles[PITCH] = pitchOverride;
	cl_overriddenAngles[YAW] = yawOverride;
	cl_overriddenAngles[ROLL] = rollOverride;
	cl_overrideAngles = qtrue;
}

void CL_AddCgameCommand( const char *cmdName ) {
	Cmd_AddCommand( cmdName, NULL );
}

/*
=====================
CL_ConfigstringModified
=====================
*/
void CL_ConfigstringModified( void ) {
	const char *s;
	char		*old;
	int			i, index;
	const char		*dup;
	gameState_t	oldGs;
	int			len;

	index = atoi( Cmd_Argv(1) );
	if ( index < 0 || index >= MAX_CONFIGSTRINGS ) {
		Com_Error( ERR_DROP, "configstring > MAX_CONFIGSTRINGS" );
	}
	s = Cmd_Argv(2);

	old = cl.gameState.stringData + cl.gameState.stringOffsets[ index ];
	if ( !strcmp( old, s ) ) {
		return;		// unchanged
	}

	// build the new gameState_t
	oldGs = cl.gameState;

	memset( &cl.gameState, 0, sizeof( cl.gameState ) );

	// leave the first 0 for uninitialized strings
	cl.gameState.dataCount = 1;

	for ( i = 0 ; i < MAX_CONFIGSTRINGS ; i++ ) {
		if ( i == index ) {
			dup = s;
		} else {
			dup = oldGs.stringData + oldGs.stringOffsets[ i ];
		}
		if ( !dup[0] ) {
			continue;		// leave with the default empty string
		}

		len = strlen( dup );

		if ( len + 1 + cl.gameState.dataCount > MAX_GAMESTATE_CHARS ) {
			Com_Error( ERR_DROP, "MAX_GAMESTATE_CHARS exceeded" );
		}

		// append it to the gameState string buffer
		cl.gameState.stringOffsets[ i ] = cl.gameState.dataCount;
		memcpy( cl.gameState.stringData + cl.gameState.dataCount, dup, len + 1 );
		cl.gameState.dataCount += len + 1;
	}

	if ( index == CS_SYSTEMINFO ) {
		// parse serverId and other cvars
		CL_SystemInfoChanged();
	}

}


/*
===================
CL_GetServerCommand

Set up argc/argv for the given command
===================
*/
qboolean CL_GetServerCommand( int serverCommandNumber ) {
	char	*s;
	const char	*cmd;

	// if we have irretrievably lost a reliable command, drop the connection
	if ( serverCommandNumber <= clc.serverCommandSequence - MAX_RELIABLE_COMMANDS ) {
		Com_Error( ERR_DROP, "CL_GetServerCommand: a reliable command was cycled out" );
		return qfalse;
	}

	if ( serverCommandNumber > clc.serverCommandSequence ) {
		Com_Error( ERR_DROP, "CL_GetServerCommand: requested a command not received" );
		return qfalse;
	}

	s = clc.serverCommands[ serverCommandNumber & ( MAX_RELIABLE_COMMANDS - 1 ) ];

	Com_DPrintf( "serverCommand: %i : %s\n", serverCommandNumber, s );

	Cmd_TokenizeString( s );
	cmd = Cmd_Argv(0);

	if ( !strcmp( cmd, "disconnect" ) ) {
		Com_Error (ERR_DISCONNECT,"Server disconnected\n");
	}

	if ( !strcmp( cmd, "cs" ) ) {
		CL_ConfigstringModified();
		// reparse the string, because CL_ConfigstringModified may have done another Cmd_TokenizeString()
		Cmd_TokenizeString( s );
		return qtrue;
	}

	// the clientLevelShot command is used during development
	// to generate 128*128 screenshots from the intermission
	// point of levels for the menu system to use
	// we pass it along to the cgame to make apropriate adjustments,
	// but we also clear the console and notify lines here
	if ( !strcmp( cmd, "clientLevelShot" ) ) {
		// don't do it if we aren't running the server locally,
		// otherwise malicious remote servers could overwrite
		// the existing thumbnails
		if ( !com_sv_running->integer ) {
			return qfalse;
		}
		// close the console
		Con_Close();
		// take a special screenshot next frame
		Cbuf_AddText( "wait ; wait ; wait ; wait ; screenshot levelshot\n" );
		return qtrue;
	}

	// we may want to put a "connect to other server" command here

	// cgame can now act on the command
	return qtrue;
}


/*
====================
CL_CM_LoadMap

Just adds default parameters that cgame doesn't need to know about
====================
*/
void CL_CM_LoadMap( const char *mapname, qboolean subBSP ) {
	int		checksum;

	CM_LoadMap( mapname, qtrue, &checksum, subBSP );
}

/*
====================
CL_ShutdonwCGame

====================
*/
void CL_ShutdownCGame( void ) {
	cls.cgameStarted = qfalse;

	if ( !cgvm.entryPoint) {
		return;
	}
	VM_Call( CG_SHUTDOWN );

//	VM_Free( cgvm );
//	cgvm = NULL;
}

/*
====================
CL_CgameSystemCalls

The cgame module is making a system call
====================
*/
void CM_SnapPVS(vec3_t origin,byte *buffer);
/*
=================
The head-up display's layout, from a reader that is not a menu system.

The game asks for a rectangle, a colour, a shader and a line of text by menu
name and item name - forty-one times in cg_draw.cpp alone - and it asks for four
paintings besides. Until the move, the only thing that could answer was the menu
system; cl_hudlayout.cpp answers the same questions from the same files without
being one.

THE MOVE IS OVER AND THE SEAM IS GONE. There was a cvar here, cl_hudLayout,
whose three values chose the old reader, the new one, or both with the old one
checked against the new: eight of these functions began with a branch to the old
reader and half of them ended with a comparison against it. In every lane of
every full sweep the two never disagreed once, the default moved to the new
reader alone, and the old reader has now been deleted - which is the only event
that could end the question.

What is left is what the game actually asks for, answered once.
=================
*/

void CL_HudLayoutInit( void )
{
	HL_Init();
}

// The renderer is going away, and the layout holds shader handles.
void CL_HudLayoutLost( void )
{
	HL_Shutdown();
}

qboolean CL_HudMenuInfo( const char *menuName, int *x, int *y, int *w, int *h )
{
	HL_Ensure();

	return HL_GetMenuInfo( menuName, x, y, w, h );
}

qboolean CL_HudItemInfo( const char *menuName, const char *itemName,
	int *x, int *y, int *w, int *h, vec4_t *color, qhandle_t *background )
{
	HL_Ensure();

	return HL_GetItemInfo( menuName, itemName, x, y, w, h, color, background );
}

qboolean CL_HudItemText( const char *menuName, const char *itemName,
	char *dest, int destSize )
{
	HL_Ensure();

	return HL_GetItemText( menuName, itemName, dest, destSize );
}

/*
=================
The head-up display's four paintings.

The three lookups above answer questions; these four DRAW. They were the last
thing the game asked the old menu system for, and the reason twenty thousand
lines of it stayed linked into a build that had an interface of its own.

Painting was the one part of the move that could not be checked from inside the
engine. A lookup can be asked twice and the two answers compared - that is what
cl_hudLayout 2 did - but two painters given the same frame do not produce two
answers, they produce one picture. So the comparison was the BENCH's: the same
map, the same frame, once each way, and the two screenshots had to be the same
file. That lane was smokehudpaint and it went with the painter it compared
against; what it proved is in the history and cannot be proved again, because
there is nothing left to compare to.
=================
*/
void CL_HudPaintAll( void )
{
	HL_PaintAll();
}

void CL_HudCloseAll( void )
{
	HL_CloseAll();
}

void CL_HudOpenByName( const char *menuName )
{
	HL_OpenMenu( menuName );
}

intptr_t CL_HudFindMenu( const char *menuName )
{
	// One more than the index, so that "not found" is zero the way the game's
	// own "did I get one" test expects.
	const int index = HL_MenuIndex( menuName );

	return ( index < 0 ) ? 0 : (intptr_t)( index + 1 );
}

void CL_HudPaintMenu( intptr_t handle, qboolean force )
{
	HL_PaintIndex( (int)handle - 1 );
}

/*
WHICH TRAP SPENDS CG_INIT'S TEN SECONDS.

The load is 14112 ms and 9960 of them are inside VM_Call(CG_INIT). Two guesses
have already been measured and rejected: the renderer's own share of the whole
load is nought to one millisecond, and the loading screen's 131 frames cost
645 ms - six per cent. What is left is the cgame asking the engine for things,
and it asks through exactly one door.

So the door is timed, per trap number, and the busiest few are printed once when
CG_INIT returns. Nothing is named in advance: whichever trap it turns out to be,
the table will say so, and if the answer is "no trap at all" the total will not
add up to nine seconds and that is an answer too.

The cgame cannot be instrumented from inside - it is a separate shared library
and reaches the engine only through this function - which is why this is here
rather than beside the four registration calls it is really about.
*/
#define CL_CG_TRAP_SLOTS 256

static int	cl_cgTrapMs[CL_CG_TRAP_SLOTS];
static int	cl_cgTrapCalls[CL_CG_TRAP_SLOTS];
static int	cl_cgTrapDepth;

void CL_CgameTrapProfileClear( void )
{
	Com_Memset( cl_cgTrapMs, 0, sizeof( cl_cgTrapMs ) );
	Com_Memset( cl_cgTrapCalls, 0, sizeof( cl_cgTrapCalls ) );
}

/*
The name of a trap, for the ones a map load actually uses.

A switch and not a table: the enum has a hundred and fifty entries, an array
indexed by it would have to be kept in step by hand, and being silently one out
is exactly the defect this whole exercise keeps finding. Anything not named here
prints as its number, which is what the first version of this report printed for
everything - readable enough to work from, and this is the part that makes it
readable without a header open beside it.
*/
static const char *CL_CgameTrapName( int trap )
{
	switch ( trap ) {
	case CG_PRINT:					return "print";
	case CG_MILLISECONDS:			return "milliseconds";
	case CG_CVAR_REGISTER:			return "cvar register";
	case CG_CVAR_UPDATE:			return "cvar update";
	case CG_CVAR_SET:				return "cvar set";
	case CG_FS_FOPENFILE:			return "fs open";
	case CG_FS_READ:				return "fs read";
	case CG_FS_FCLOSEFILE:			return "fs close";
	case CG_ADDCOMMAND:				return "add command";
	case CG_UPDATESCREEN:			return "update screen";
	case CG_CM_LOADMAP:				return "cm load map";
	case CG_S_REGISTERSOUND:		return "register sound";
	case CG_S_STARTBACKGROUNDTRACK:	return "background track";
	case CG_R_LOADWORLDMAP:			return "load world map";
	case CG_R_REGISTERMODEL:		return "register model";
	case CG_R_REGISTERSKIN:			return "register skin";
	case CG_R_REGISTERSHADER:		return "register shader";
	case CG_R_REGISTERSHADERNOMIP:	return "register shader nomip";
	case CG_R_REGISTERFONT:			return "register font";
	case CG_G2_HAVEWEGHOULMODELS:	return "ghoul2 have models";
	case CG_UI_PARSE_INT:			return "ui parse int";
	case CG_UI_PARSE_STRING:		return "ui parse string";
	case CG_UI_PARSE_FLOAT:			return "ui parse float";
	case CG_UI_STARTPARSESESSION:	return "ui start parse";
	case CG_UI_ENDPARSESESSION:		return "ui end parse";
	case CG_UI_MENU_OPENBYNAME:		return "ui menu open";
	case CG_UI_MENUCLOSE_ALL:		return "ui menu close all";
	case CG_SP_GETSTRINGTEXTSTRING:	return "string lookup";
	default:						return NULL;
	}
}

/*
The busiest traps, and the total. Sorted by time by selection because there are
256 of them and this runs once.

RECURSION IS NOT COUNTED TWICE. A trap that calls back into the cgame - and
several do, through the screen update - would otherwise have its children's time
added to its own and to theirs. Only the outermost call is timed.
*/
void CL_CgameTrapProfileReport( int worst )
{
	int	i, k, total = 0, calls = 0;

	for ( i = 0; i < CL_CG_TRAP_SLOTS; i++ ) {
		total += cl_cgTrapMs[i];
		calls += cl_cgTrapCalls[i];
	}

	Com_Printf( "cgame traps: %i call(s), %i ms in total\n", calls, total );

	for ( k = 0; k < worst; k++ ) {
		int best = -1;

		for ( i = 0; i < CL_CG_TRAP_SLOTS; i++ ) {
			if ( cl_cgTrapMs[i] > 0 && ( best < 0 || cl_cgTrapMs[i] > cl_cgTrapMs[best] ) ) {
				best = i;
			}
		}
		if ( best < 0 ) {
			break;
		}
		{
			// THE NUMBER IS ALWAYS PRINTED, and the first version of this
			// dropped it as soon as it had a name.
			//
			// A name here comes from a switch the compiler resolves, so it
			// cannot be off by one. Reading the enum by eye CAN be, and was:
			// trap 101 was read out of the header as "ui parse string", which
			// is a case that returns 0 without doing anything, and a call that
			// does nothing does not take 192 ms. With the number beside the
			// name, a mapping that has drifted says so instead of inviting a
			// hunt for a slow function that is not slow.
			const char *name = CL_CgameTrapName( best );

			Com_Printf( "  %-22s %5i ms over %i call(s)  [trap %i]\n",
				name ? name : "?", cl_cgTrapMs[best], cl_cgTrapCalls[best], best );
		}
		cl_cgTrapMs[best] = -cl_cgTrapMs[best];	// so the next pass skips it
	}

	for ( i = 0; i < CL_CG_TRAP_SLOTS; i++ ) {
		if ( cl_cgTrapMs[i] < 0 ) {
			cl_cgTrapMs[i] = -cl_cgTrapMs[i];
		}
	}
}

static intptr_t CL_CgameSystemCallsInner( intptr_t *args );

intptr_t CL_CgameSystemCalls( intptr_t *args ) {
	intptr_t	ret;
	int			started;
	int			slot;

	if ( cl_cgTrapDepth > 0 ) {
		return CL_CgameSystemCallsInner( args );
	}

	slot = (int)args[0];
	if ( slot < 0 || slot >= CL_CG_TRAP_SLOTS ) {
		return CL_CgameSystemCallsInner( args );
	}

	started = Sys_Milliseconds();
	cl_cgTrapDepth++;
	ret = CL_CgameSystemCallsInner( args );
	cl_cgTrapDepth--;

	cl_cgTrapMs[slot] += Sys_Milliseconds() - started;
	cl_cgTrapCalls[slot]++;

	return ret;
}

static intptr_t CL_CgameSystemCallsInner( intptr_t *args ) {
	// Both games number their system calls the same way now, so nothing is
	// translated on the way in. See the note in cg_public.h.
	switch( args[0] ) {
	case CG_PRINT:
		Com_Printf( "%s", (const char *)VMA(1) );
		return 0;
	case CG_ERROR:
		Com_Error( ERR_DROP, S_COLOR_RED"%s", (const char *)VMA(1) );
		return 0;
	case CG_MILLISECONDS:
		return Sys_Milliseconds();
	case CG_CVAR_REGISTER:
		// A FIFTH ARGUMENT, and it is a description.
		//
		// Every cg_ setting is one a player can see and change, and until now
		// there was nowhere to write down what any of them does: the trap took
		// four arguments and the table behind it had four columns. That is the
		// same shape of gap gi.cvar had, closed the same way - a judgement
		// written into a signature becomes a fact, and "the interface's settings
		// do not need descriptions" was never decided, only implied by there
		// being no room.
		Cvar_Register( (vmCvar_t *) VMA(1), (const char *) VMA(2), (const char *) VMA(3), args[4],
			(const char *) VMA(5) );
		return 0;
	case CG_CVAR_UPDATE:
		Cvar_Update( (vmCvar_t *) VMA(1) );
		return 0;
	case CG_CVAR_SET:
		Cvar_Set( (const char *) VMA(1), (const char *) VMA(2) );
		return 0;
	case CG_ARGC:
		return Cmd_Argc();
	case CG_ARGV:
		Cmd_ArgvBuffer( args[1], (char *) VMA(2), args[3] );
		return 0;
	case CG_ARGS:
		Cmd_ArgsBuffer( (char *) VMA(1), args[2] );
		return 0;
	case CG_FS_FOPENFILE:
		return FS_FOpenFileByMode( (const char *) VMA(1), (int *) VMA(2), (fsMode_t) args[3] );
	case CG_FS_READ:
		FS_Read( VMA(1), args[2], args[3] );
		return 0;
	case CG_FS_WRITE:
		FS_Write( VMA(1), args[2], args[3] );
		return 0;
	case CG_FS_FCLOSEFILE:
		FS_FCloseFile( args[1] );
		return 0;
	case CG_SENDCONSOLECOMMAND:
		Cbuf_AddText( (const char *) VMA(1) );
		return 0;
	case CG_ADDCOMMAND:
		CL_AddCgameCommand( (const char *) VMA(1) );
		return 0;
	case CG_SENDCLIENTCOMMAND:
		CL_AddReliableCommand( (const char *) VMA(1) );
		return 0;
	case CG_UPDATESCREEN:
		/*
		THE EVENT LOOP EVERY TIME, THE PICTURE AT A RATE - LOAD-04.

		The game asks for a redraw after every caption it changes, and on a
		retail load that is 131 of them. Measured on the card, against a real
		installation: 431 ms of a 2089 ms load, of which 4 ms is our own drawing
		and 425 is re.EndFrame - the submit and the swapchain, 3.2 ms a frame
		for a background picture, a line of text and a bar. It was the largest
		single article of the load once SHD-14 took the pipelines out of it.

		The bench had said the opposite and said it convincingly: 596 of 623 ms
		there was llvmpipe rasterising in software, so the item was closed as an
		artefact of the bench. It is not one on a graphics card; it is just a
		different reason for the same number. Hence the split that already
		existed here, and hence this.

		WHAT IS SEPARATED. Pumping the operating system's message queue is why
		this trap exists at all - a window that stops answering for two seconds
		is a window the desktop offers to kill - and that is cheap and happens
		every time. DRAWING is a different question: a progress bar that moves
		twenty times a second is a progress bar, and one that moves 131 times in
		1.6 seconds is 111 frames nobody sees.

		cl_loadScreenHz 0 draws every request, which is what this did before and
		what any comparison needs.
		*/
		Com_EventLoop();	// FIXME: if a server restarts here, BAD THINGS HAPPEN!
		{
			static int	lastDrawMs;
			const int	hz = cl_loadScreenHz ? cl_loadScreenHz->integer : 0;
			const int	now = Sys_Milliseconds();

			// The FIRST one always draws. A load that begins by declining to
			// put anything on the screen is a black window, and the interval
			// below would then measure from a frame that was never shown.
			if ( hz > 0 && cl_loadScreenDraws > 0 && now - lastDrawMs < 1000 / hz ) {
				cl_loadScreenSkipped++;
				return 0;
			}

			lastDrawMs = now;
		}
		SCR_UpdateScreen();
		return 0;
	case CG_CM_LOADMAP:
		CL_CM_LoadMap( (const char *) VMA(1), (qboolean)(args[2] != 0) );
		return 0;
	case CG_CM_NUMINLINEMODELS:
		return CM_NumInlineModels();
	case CG_CM_INLINEMODEL:
		return CM_InlineModel( args[1] );
	case CG_CM_TEMPBOXMODEL:
		return CM_TempBoxModel( (const float *) VMA(1), (const float *) VMA(2) );//, (int) VMA(3) );
	case CG_CM_POINTCONTENTS:
		return CM_PointContents( (float *)VMA(1), args[2] );
	case CG_CM_TRANSFORMEDPOINTCONTENTS:
		return CM_TransformedPointContents( (const float *) VMA(1), args[2], (const float *) VMA(3), (const float *) VMA(4) );
	case CG_CM_BOXTRACE:
		CM_BoxTrace( (trace_t *) VMA(1), (const float *) VMA(2), (const float *) VMA(3), (const float *) VMA(4), (const float *) VMA(5), args[6], args[7] );
		return 0;
	case CG_CM_TRANSFORMEDBOXTRACE:
		CM_TransformedBoxTrace( (trace_t *) VMA(1), (const float *) VMA(2), (const float *) VMA(3), (const float *) VMA(4), (const float *) VMA(5), args[6], args[7], (const float *) VMA(8), (const float *) VMA(9) );
		return 0;
	case CG_CM_MARKFRAGMENTS:
		return re.MarkFragments( args[1], (float(*)[3]) VMA(2), (const float *) VMA(3), args[4], (float *) VMA(5), args[6], (markFragment_t *) VMA(7) );
	case CG_CM_SNAPPVS:
		CM_SnapPVS((float(*))VMA(1),(byte *) VMA(2));
		return 0;
	case CG_S_STOPSOUNDS:
		S_StopSounds( );
		return 0;

	case CG_S_STARTSOUND:
		// stops an ERR_DROP internally if called illegally from game side, but note that it also gets here
		//	legally during level start where normally the internal s_soundStarted check would return. So ok to hit this.
		if (!cls.cgameStarted) {
			return 0;
		}
		S_StartSound( (float *) VMA(1), args[2], (soundChannel_t)args[3], args[4] );
		return 0;
	case CG_S_UPDATEAMBIENTSET:
		// stops an ERR_DROP internally if called illegally from game side, but note that it also gets here
		//	legally during level start where normally the internal s_soundStarted check would return. So ok to hit this.
		if (!cls.cgameStarted) {
			return 0;
		}
		S_UpdateAmbientSet( (const char *) VMA(1), (float *) VMA(2) );
		return 0;
	case CG_S_ADDLOCALSET:
		return S_AddLocalSet( (const char *) VMA(1), (float *) VMA(2), (float *) VMA(3), args[4], args[5] );
	case CG_AS_PARSESETS:
		AS_ParseSets();
		return 0;
	case CG_AS_ADDENTRY:
		AS_AddPrecacheEntry( (const char *) VMA(1) );
		return 0;
	case CG_AS_GETBMODELSOUND:
		return AS_GetBModelSound( (const char *) VMA(1), args[2] );
	case CG_S_STARTLOCALSOUND:
		// stops an ERR_DROP internally if called illegally from game side, but note that it also gets here
		//	legally during level start where normally the internal s_soundStarted check would return. So ok to hit this.
		if (!cls.cgameStarted) {
			return 0;
		}
		S_StartLocalSound( args[1], args[2] );
		return 0;
	case CG_S_CLEARLOOPINGSOUNDS:
		S_ClearLoopingSounds();
		return 0;
	case CG_S_ADDLOOPINGSOUND:
		// stops an ERR_DROP internally if called illegally from game side, but note that it also gets here
		//	legally during level start where normally the internal s_soundStarted check would return. So ok to hit this.
		if (!cls.cgameStarted) {
			return 0;
		}
		S_AddLoopingSound( args[1], (const float *) VMA(2), (const float *) VMA(3), args[4], (soundChannel_t)args[5] );
		return 0;
	case CG_S_UPDATEENTITYPOSITION:
		S_UpdateEntityPosition( args[1], (const float *) VMA(2) );
		return 0;
	case CG_S_RESPATIALIZE:
		S_Respatialize( args[1], (const float *) VMA(2), (float(*)[3]) VMA(3), (qboolean)(args[4] != 0) );
		return 0;
	case CG_S_REGISTERSOUND:
		return S_RegisterSound( (const char *) VMA(1) );
	case CG_S_STARTBACKGROUNDTRACK:
		S_StartBackgroundTrack( (const char *) VMA(1), (const char *) VMA(2), (qboolean)(args[3] != 0) );
		return 0;
	case CG_S_GETSAMPLELENGTH:
		return S_GetSampleLengthInMilliSeconds(  args[1]);
	case CG_R_LOADWORLDMAP:
		re.LoadWorld( (const char *) VMA(1) );
		return 0;
	case CG_R_REGISTERMODEL:
		return re.RegisterModel( (const char *) VMA(1) );
	case CG_R_REGISTERSKIN:
		return re.RegisterSkin( (const char *) VMA(1) );
	case CG_R_REGISTERSHADER:
		return re.RegisterShader( (const char *) VMA(1) );
	case CG_R_REGISTERSHADERNOMIP:
		return re.RegisterShaderNoMip( (const char *) VMA(1) );
	case CG_R_REGISTERFONT:
		return re.RegisterFont( (const char *) VMA(1) );
	case CG_R_FONTSTRLENPIXELS:
		return re.Font_StrLenPixels( (const char *) VMA(1), args[2], VMF(3) );
	case CG_R_FONTSTRLENCHARS:
		return re.Font_StrLenChars( (const char *) VMA(1) );
	case CG_R_FONTHEIGHTPIXELS:
		return re.Font_HeightPixels( args[1], VMF(2) );
	case CG_R_FONTDRAWSTRING:
		re.Font_DrawString(args[1],args[2], (const char *) VMA(3), (float*)args[4], args[5], args[6], VMF(7));
		return 0;
	case CG_LANGUAGE_ISASIAN:
		return re.Language_IsAsian();
	case CG_LANGUAGE_USESSPACES:
		return re.Language_UsesSpaces();
	case CG_ANYLANGUAGE_READFROMSTRING:
		return re.AnyLanguage_ReadCharFromString( (char *) VMA(1), (int *) VMA(2), (qboolean *) VMA(3) );
	case CG_ANYLANGUAGE_READFROMSTRING2:
		return re.AnyLanguage_ReadCharFromString2( (char **) VMA(1), (qboolean *) VMA(3) );
	case CG_R_SETREFRACTIONPROP:
		*(re.tr_distortionAlpha()) = VMF(1);
		*(re.tr_distortionStretch()) = VMF(2);
		*(re.tr_distortionPrePost()) = (qboolean)args[3];
		*(re.tr_distortionNegate()) = (qboolean)args[4];
		return 0;
	case CG_R_CLEARSCENE:
		re.ClearScene();
		return 0;
	case CG_R_ADDREFENTITYTOSCENE:
		re.AddRefEntityToScene( (const refEntity_t *) VMA(1) );
		return 0;

	case CG_R_INPVS:
		return re.R_inPVS((float *) VMA(1), (float *) VMA(2));

	case CG_R_GETLIGHTING:
		return re.GetLighting( (const float * ) VMA(1), (float *) VMA(2), (float *) VMA(3), (float *) VMA(4) );
	case CG_R_ADDPOLYTOSCENE:
		re.AddPolyToScene( args[1], args[2], (const polyVert_t *) VMA(3) );
		return 0;
	case CG_R_ADDLIGHTTOSCENE:
		re.AddLightToScene( (const float *) VMA(1), VMF(2), VMF(3), VMF(4), VMF(5) );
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
		// The below was commented out for whatever reason... /me shrugs --eez
	case CG_R_DRAWSCREENSHOT:
		re.DrawStretchRaw( VMF(1), VMF(2), VMF(3), VMF(4), SG_SCR_WIDTH, SG_SCR_HEIGHT, SCR_GetScreenshot(0), 0, qtrue);
		return 0;
	case CG_R_MODELBOUNDS:
		re.ModelBounds( args[1], (float *) VMA(2), (float *) VMA(3) );
		return 0;
	case CG_R_LERPTAG:
		re.LerpTag( (orientation_t *) VMA(1), args[2], args[3], args[4], VMF(5), (const char *) VMA(6) );
		return 0;
	case CG_R_DRAWROTATEPIC:
		re.DrawRotatePic( VMF(1), VMF(2), VMF(3), VMF(4), VMF(5), VMF(6), VMF(7), VMF(8), VMF(9), args[10] );
		return 0;
	case CG_R_DRAWROTATEPIC2:
		re.DrawRotatePic2( VMF(1), VMF(2), VMF(3), VMF(4), VMF(5), VMF(6), VMF(7), VMF(8), VMF(9), args[10] );
		return 0;
	case CG_R_SETRANGEFOG:
		re.SetRangedFog( VMF( 1 ) );
		return 0;
	case CG_R_LA_GOGGLES:
		re.LAGoggles();
		return 0;
	case CG_R_SCISSOR:
		re.Scissor( VMF(1), VMF(2), VMF(3), VMF(4));
		return 0;
	case CG_R_SET2DSPACE:
		re.Set2DSpace( args[1], VMF(2) );
		return 0;
	case CG_GETGLCONFIG:
		CL_GetGlconfig( (glconfig_t *) VMA(1) );
		return 0;
	case CG_GETGAMESTATE:
		CL_GetGameState( (gameState_t *) VMA(1) );
		return 0;
	case CG_GETCURRENTSNAPSHOTNUMBER:
		CL_GetCurrentSnapshotNumber( (int *) VMA(1), (int *) VMA(2) );
		return 0;
	case CG_GETSNAPSHOT:
		return CL_GetSnapshot( args[1], (snapshot_t *) VMA(2) );

	case CG_GETDEFAULTSTATE:
		return CL_GetDefaultState(args[1], (entityState_t *)VMA(2));

	case CG_GETSERVERCOMMAND:
		return CL_GetServerCommand( args[1] );
	case CG_GETCURRENTCMDNUMBER:
		return CL_GetCurrentCmdNumber();
	case CG_GETUSERCMD:
		return CL_GetUserCmd( args[1], (usercmd_s *) VMA(2) );
	case CG_SETUSERCMDVALUE:
		CL_SetUserCmdValue( args[1], VMF(2), VMF(3), VMF(4) );
		return 0;
	case CG_SETUSERCMDANGLES:
		CL_SetUserCmdAngles( VMF(1), VMF(2), VMF(3) );
		return 0;
	case COM_SETORGANGLES:
		Com_SetOrgAngles((float *)VMA(1),(float *)VMA(2));
		return 0;
/*
Ghoul2 Insert Start
*/

	case CG_G2_LISTSURFACES:
		re.G2API_ListSurfaces( (CGhoul2Info *) VMA(1) );
		return 0;

	case CG_G2_LISTBONES:
		re.G2API_ListBones( (CGhoul2Info *) VMA(1), args[2]);
		return 0;

	case CG_G2_HAVEWEGHOULMODELS:
		return re.G2API_HaveWeGhoul2Models( *((CGhoul2Info_v *)VMA(1)) );

	case CG_G2_SETMODELS:
		re.G2API_SetGhoul2ModelIndexes( *((CGhoul2Info_v *)VMA(1)),(qhandle_t *)VMA(2),(qhandle_t *)VMA(3));
		return 0;

/*
Ghoul2 Insert End
*/

	case CG_R_GET_LIGHT_STYLE:
		re.GetLightStyle(args[1], (byte*) VMA(2) );
		return 0;
	case CG_R_SET_LIGHT_STYLE:
		re.SetLightStyle(args[1], args[2] );
		return 0;

	case CG_R_GET_BMODEL_VERTS:
		re.GetBModelVerts( args[1], (float (*)[3])VMA(2), (float *)VMA(3) );
		return 0;

	case CG_R_WORLD_EFFECT_COMMAND:
		re.WorldEffectCommand( (const char *) VMA(1) );
		return 0;

	case CG_CIN_PLAYCINEMATIC:
	  return CIN_PlayCinematic( (const char *) VMA(1), args[2], args[3], args[4], args[5], args[6], (const char *) VMA(7));

	case CG_CIN_STOPCINEMATIC:
	  return CIN_StopCinematic(args[1]);

	case CG_CIN_RUNCINEMATIC:
	  return CIN_RunCinematic(args[1]);

	case CG_CIN_DRAWCINEMATIC:
	  CIN_DrawCinematic(args[1]);
	  return 0;

	case CG_CIN_SETEXTENTS:
	  CIN_SetExtents(args[1], args[2], args[3], args[4], args[5]);
	  return 0;

	case CG_Z_MALLOC:
		return (intptr_t)Z_Malloc(args[1], (memtag_t) args[2], qfalse);

	case CG_Z_FREE:
		Z_Free((void *) VMA(1));
		return 0;

	case CG_UI_SETACTIVE_MENU:
		// The game module asks for a screen by name. There were two interfaces
		// to ask and this went to the new one first and to the old one for a
		// name it had no document for; that seam is what let the screens move
		// one at a time, and it closed when the last one did.
		CL_RmlSetActiveMenu( (const char *) VMA(1) );
		return 0;

	case CG_UI_MENU_OPENBYNAME:
		CL_HudOpenByName( (const char *) VMA(1) );
		return 0;

	/*
	=================
	RETIRED WITH THE OLD MENU SYSTEM, and still here.

	These nine were the game module's way of feeding the head-up display's
	.menu files into that system: open a parse session, walk it, hand each
	menudef over, reset the lot. The engine reads those same files for itself
	now - cl_hudlayout.cpp, from the same cg_hudFiles the game names - so the
	game module does not parse them any more and nothing calls these.

	The CASES stay because the ENUM has to. cg_public.h is ordinal: a game
	module compiled against it calls trap number thirty-one, not
	CG_UI_MENU_NEW, and taking one out renumbers everything after it. A
	retired ordinal that answers nothing is cheap; a renumbered contract is a
	module that calls a different function than the one it named.

	They return the value that means "nothing happened" rather than erroring,
	so a module built before this still runs - and loads its HUD through the
	engine's reader without knowing anything changed.
	=================
	*/
	case CG_UI_MENU_RESET:
	case CG_UI_MENU_NEW:
	case CG_UI_PARSE_INT:
	case CG_UI_PARSE_STRING:
	case CG_UI_PARSE_FLOAT:
	case CG_UI_STARTPARSESESSION:
	case CG_UI_ENDPARSESESSION:
	case CG_UI_PARSEEXT:
	case CG_UI_STRING_INIT:
		return 0;

	case CG_UI_MENUCLOSE_ALL:
		CL_HudCloseAll();
		return 0;

	case CG_UI_MENUPAINT_ALL:
		CL_HudPaintAll();
		return 0;

	case CG_OPENJK_MENU_PAINT:
		// args[1] RATHER THAN VMA(1), because what the game is handing back is
		// no longer an address. VMA is the identity here and would give the
		// same number, which is exactly why it has to go: a cast that says
		// "pointer" about a thing that is an index is a lie that compiles.
		CL_HudPaintMenu( args[1], (qboolean)( args[2] != 0 ) );
		return 0;

	case CG_OPENJK_GETMENU_BYNAME:
		return CL_HudFindMenu( (const char *)VMA(1) );

	// These three used to be written out here, with menuDef_t and itemDef_t
	// dereferenced by hand: window rectangles, fore colours, background shader
	// handles. That was the only reason the client included ui_shared.h at all,
	// and it was 517 lines of somebody else's private vocabulary to answer "how
	// wide is that item". The bodies moved next to the structures they read,
	// and then those structures and that header went with the menu system.
	// What answers now is cl_hudlayout.cpp, out of the same files.
	case CG_UI_GETMENUINFO:
		return CL_HudMenuInfo( (const char *)VMA(1),
			(int *)VMA(2), (int *)VMA(3), (int *)VMA(4), (int *)VMA(5) );

	case CG_UI_GETITEMTEXT:
		return CL_HudItemText( (const char *)VMA(1), (const char *)VMA(2),
			(char *)VMA(3), 256 );

	case CG_UI_GETITEMINFO:
		return CL_HudItemInfo( (const char *)VMA(1), (const char *)VMA(2),
			(int *)VMA(3), (int *)VMA(4), (int *)VMA(5), (int *)VMA(6),
			(vec4_t *)VMA(7), (qhandle_t *)VMA(8) );

	// Both string systems are compiled in, so both cases exist and the game
	// decides at the call. Academy's gamecode never asks for the ID form and
	// never registers a package; Outcast's never asks SE_GetString. A case that
	// is never reached costs nothing, and it is the switch's SHAPE - the set of
	// trap numbers the engine answers - that a single binary cannot have depend
	// on which game is running.
	case CG_SP_GETSTRINGTEXTSTRING:
	case CG_SP_GETSTRINGTEXT:
	{
		const char *text;

		assert(VMA(1));
//		assert(VMA(2));	// can now pass in NULL to just query the size

		// ONE STRING SYSTEM, so no branch on which game this is. What is left
		// is the two ways of asking: by number, which is what Outcast's mission
		// objectives do because the number is what the game state holds, and by
		// name, which is what everything else does.
		if ( args[0] == CG_SP_GETSTRINGTEXT )
		{
			text = SE_GetStringByID( args[1] );
		}
		else
		{
			text = SE_GetString( (const char *) VMA(1) );
		}

		if (VMA(2))	// only if dest buffer supplied...
		{
			if ( text[0] )
			{
				Q_strncpyz( (char *) VMA(2), text, args[3] );
			}
			else
			{
				// The reference itself when there is no string for it, because
				// a screen showing "??INGAME_OBJECTIVES" says which entry is
				// missing and a screen showing "??" says only that something is.
				Com_sprintf( (char *) VMA(2), args[3], "??%s",
					( args[0] == CG_SP_GETSTRINGTEXT ) ? "" : (const char *)VMA(1) );
			}
		}

		return strlen(text);
	}

	case CG_SP_REGISTER:
		// Nothing to register: StringEd loads every package of the chosen
		// language up front. See UI_SP_Register.
		return 1;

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
	info = cl.gameState.stringData + cl.gameState.stringOffsets[ CS_SERVERINFO ];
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
	CL_CgameTrapProfileClear();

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
	CL_CgameTrapProfileReport( 8 );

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
	int timei=cl.serverTime;
	if (timei>60)
	{
		timei-=0;
	}
	re.G2API_SetTime(cl.serverTime,G2T_CG_TIME);
	VM_Call( CG_DRAW_ACTIVE_FRAME,timei, stereo, qfalse );
//	VM_Debug( 0 );
}


/*
=================
CL_AdjustTimeDelta

Adjust the clients view of server time.

We attempt to have cl.serverTime exactly equal the server's view
of time plus the timeNudge, but with variable latencies over
the internet it will often need to drift a bit to match conditions.

Our ideal time would be to have the adjusted time aproach, but not pass,
the very latest snapshot.

Adjustments are only made when a new snapshot arrives, which keeps the
adjustment process framerate independent and prevents massive overadjustment
during times of significant packet loss.
=================
*/

#define	RESET_TIME	300

void CL_AdjustTimeDelta( void ) {
/*
	cl.newSnapshots = qfalse;
	// if the current time is WAY off, just correct to the current value
	if ( cls.realtime + cl.serverTimeDelta < cl.frame.serverTime - RESET_TIME
		|| cls.realtime + cl.serverTimeDelta > cl.frame.serverTime + RESET_TIME  ) {
		cl.serverTimeDelta = cl.frame.serverTime - cls.realtime;
		cl.oldServerTime = cl.frame.serverTime;
		if ( cl_showTimeDelta->integer ) {
			Com_Printf( "<RESET> " );
		}
	}

	// if any of the frames between this and the previous snapshot
	// had to be extrapolated, nudge our sense of time back a little
	if ( cl.extrapolatedSnapshot ) {
		cl.extrapolatedSnapshot = qfalse;
		cl.serverTimeDelta -= 2;
	} else {
		// otherwise, move our sense of time forward to minimize total latency
		cl.serverTimeDelta++;
	}

	if ( cl_showTimeDelta->integer ) {
		Com_Printf( "%i ", cl.serverTimeDelta );
	}
*/
	int		newDelta;
	int		deltaDelta;

	cl.newSnapshots = qfalse;

	newDelta = cl.frame.serverTime - cls.realtime;
	deltaDelta = abs( newDelta - cl.serverTimeDelta );

	if ( deltaDelta > RESET_TIME ) {
		cl.serverTimeDelta = newDelta;
		cl.oldServerTime = cl.frame.serverTime;	// FIXME: is this a problem for cgame?
		cl.serverTime = cl.frame.serverTime;
		if ( cl_showTimeDelta->integer ) {
			Com_Printf( "<RESET> " );
		}
	} else if ( deltaDelta > 100 ) {
		// fast adjust, cut the difference in half
		if ( cl_showTimeDelta->integer ) {
			Com_Printf( "<FAST> " );
		}
		cl.serverTimeDelta = ( cl.serverTimeDelta + newDelta ) >> 1;
	} else {
		// slow drift adjust, only move 1 or 2 msec

		// if any of the frames between this and the previous snapshot
		// had to be extrapolated, nudge our sense of time back a little
		// the granularity of +1 / -2 is too high for timescale modified frametimes
		if ( com_timescale->value == 0 || com_timescale->value == 1 ) {
			if ( cl.extrapolatedSnapshot ) {
				cl.extrapolatedSnapshot = qfalse;
				cl.serverTimeDelta -= 2;
			} else {
				// otherwise, move our sense of time forward to minimize total latency
				cl.serverTimeDelta++;
			}
		}
	}

	if ( cl_showTimeDelta->integer ) {
		Com_Printf( "%i ", cl.serverTimeDelta );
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
	cl.serverTime = cls.realtime + cl.serverTimeDelta - cl_timeNudge->integer;

	// guarantee that time will never flow backwards, even if
	// serverTimeDelta made an adjustment or cl_timeNudge was changed
	if ( cl.serverTime < cl.oldServerTime ) {
		cl.serverTime = cl.oldServerTime;
	}
	cl.oldServerTime = cl.serverTime;

	// note if we are almost past the latest frame (without timeNudge),
	// so we will try and adjust back a bit when the next snapshot arrives
	if ( cls.realtime + cl.serverTimeDelta >= cl.frame.serverTime - 5 ) {
		cl.extrapolatedSnapshot = qtrue;
	}

	// if we have gotten new snapshots, drift serverTimeDelta
	// don't do this every frame, or a period of packet loss would
	// make a huge adjustment
	if ( cl.newSnapshots ) {
		CL_AdjustTimeDelta();
	}
}

