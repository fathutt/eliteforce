/*
===========================================================================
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

#include <csignal>
#include <cstdlib>
#include <cstdarg>
#include <cstdio>
#include <sys/stat.h>
#define __STDC_FORMAT_MACROS
#include <inttypes.h>
#include "core/qcommon.h"
#include "sys_local.h"
#include "sys_loadlib.h"
#include "sys_public.h"
#include "con_local.h"
#ifndef DEDICATED
#include "platform/openal/al_sound.h"
#endif

static char binaryPath[ MAX_OSPATH ] = { 0 };
static char installPath[ MAX_OSPATH ] = { 0 };

cvar_t *com_minimized;
cvar_t *com_unfocused;
cvar_t *com_maxfps;
cvar_t *com_maxfpsMinimized;
cvar_t *com_maxfpsUnfocused;
cvar_t *com_unpackLibraries;

/*
=================
Sys_SetBinaryPath
=================
*/
void Sys_SetBinaryPath(const char *path)
{
	Q_strncpyz(binaryPath, path, sizeof(binaryPath));
}

/*
=================
Sys_BinaryPath
=================
*/
char *Sys_BinaryPath(void)
{
	return binaryPath;
}

/*
=================
Sys_SetDefaultInstallPath
=================
*/
void Sys_SetDefaultInstallPath(const char *path)
{
	Q_strncpyz(installPath, path, sizeof(installPath));
}

/*
=================
Sys_DefaultInstallPath
=================
*/
char *Sys_DefaultInstallPath(void)
{
	if (*installPath)
		return installPath;
	else
		return Sys_Cwd();
}

/*
=================
Sys_DefaultHomePath

Where saves, the config and the log go: BESIDE THE ENGINE, not in the documents.

    <the folder the engine is in>/games/jedi academy/
    <the folder the engine is in>/games/jedi outcast/

This used to be Documents\My Games\DF3_JA on Windows and ~/.local/share/df3_ja
elsewhere, which is what every game of this lineage does and is wrong for this
one. Two reasons, and the second is the one that decided it.

A person who wants to look at a save, copy a config to another machine or send a
log has to be told where it is, every time, and the answer is a path four
directories deep under a name that is not the name of the game. It is also the
one part of an installation that is not in the installation: the folder can be
moved, zipped, put on another disk or deleted, and this bit stays behind on the
old machine, quietly, until somebody wonders where their saves went.

The layout is the player's rather than the engine's. "jedi academy" spelled out,
because it is a directory somebody opens; two games side by side under one
"games" folder, because the launcher already treats them as two installations of
one program.

WHEN IT CANNOT WRITE THERE it says so and falls back to the platform's own
place. An engine under Program Files, or on a read-only mount, or in somebody
else's home directory has no business failing to start over where to put a
config - and a fallback that happened silently would be the old defect wearing a
hat: the saves would be somewhere else again, and again nothing would say where.
=================
*/
char *Sys_DefaultHomePath( void )
{
	static char	path[MAX_OSPATH];
	static int	decided;

	if ( decided ) {
		return path[0] ? path : NULL;
	}

	decided = 1;

	// This is the "games" directory and NOT the game's own directory inside it.
	// The game's name is the file system's game directory here - see FS_Startup
	// - which is what puts saves at games/jedi academy/saves rather than at
	// games/jedi academy/base/saves.
	Com_sprintf( path, sizeof( path ), "%s%cgames", Sys_BinaryPath(), PATH_SEP );

	// Made, and then written to. Sys_Mkdir succeeding says the directory is
	// there, which is not the same as it being ours to write in: a directory
	// that already exists succeeds whoever owns it. The probe is one file
	// created and removed, and it is the only thing that answers the question
	// actually being asked.
	Sys_Mkdir( path );

	{
		const char	*probe = va( "%s%c.writable", path, PATH_SEP );
		FILE		*f = fopen( probe, "wb" );

		if ( f ) {
			fclose( f );
			remove( probe );
			return path;
		}
	}

	Com_Printf( S_COLOR_YELLOW "cannot write to %s, so saves and the log go to "
		"the system location instead\n", path );

	{
		char *fallback = Sys_UserHomePath();

		if ( !fallback || !fallback[0] ) {
			path[0] = '\0';
			return NULL;
		}

		Q_strncpyz( path, fallback, sizeof( path ) );
		Com_Printf( S_COLOR_YELLOW "  which is %s\n", path );
	}

	return path;
}

/*
=================
Sys_DefaultAppPath
=================
*/
char *Sys_DefaultAppPath(void)
{
	return Sys_BinaryPath();
}

/*
==================
Sys_GetClipboardData
==================
*/
char *Sys_GetClipboardData( void ) {
#ifdef DEDICATED
	return NULL;
#else
	if ( !SDL_HasClipboardText() )
		return NULL;

	char *cbText = SDL_GetClipboardText();
	size_t len = strlen( cbText ) + 1;

	char *buf = (char *)Z_Malloc( len, TAG_CLIPBOARD );
	Q_strncpyz( buf, cbText, len );

	SDL_free( cbText );
	return buf;
#endif
}

/*
=================
Sys_ConsoleInput

Handle new console input
=================
*/
char *Sys_ConsoleInput(void)
{
	return CON_Input( );
}

void Sys_Print( const char *msg ) {
	// TTimo - prefix for text that shows up in console but not in notify
	// backported from RTCW
	if ( !Q_strncmp( msg, "[skipnotify]", 12 ) ) {
		msg += 12;
	}
	if ( msg[0] == '*' ) {
		msg += 1;
	}
	ConsoleLogAppend( msg );
	CON_Print( msg );
}

/*
================
Sys_Init

Called after the common systems (cvars, files, etc)
are initialized
================
*/
void Sys_Init( void ) {
	Cmd_AddCommand ("in_restart", IN_Restart);
	Cvar_Get( "arch", OS_STRING " " ARCH_STRING, CVAR_ROM );
	Cvar_Get( "username", Sys_GetCurrentUser(), CVAR_ROM );

	com_unfocused = Cvar_Get( "com_unfocused", "0", CVAR_ROM,
		"written by the engine: 1 while the window does not have focus" );
	com_minimized = Cvar_Get( "com_minimized", "0", CVAR_ROM,
		"written by the engine: 1 while the window is minimised" );
#ifdef DF3_ENGINE
	com_maxfps = Cvar_Get ("com_maxfps", "125", CVAR_ARCHIVE,
		"frame rate cap; 0 uncaps it" );
#else
	com_maxfps = Cvar_Get( "com_maxfps", "125", CVAR_ARCHIVE, "Maximum frames per second" );
#endif
	com_maxfpsUnfocused = Cvar_Get( "com_maxfpsUnfocused", "0", CVAR_ARCHIVE_ND,
		"frame rate cap while another window has focus; 0 uses com_maxfps" );
	com_maxfpsMinimized = Cvar_Get( "com_maxfpsMinimized", "50", CVAR_ARCHIVE_ND,
		"frame rate cap while the window is minimised" );

	com_unpackLibraries = Cvar_Get( "com_unpackLibraries", "0", CVAR_INIT|CVAR_PROTECTED,
		"write the game modules out of the archive to disk before loading them" );
}

static void NORETURN Sys_Exit( int ex ) {
#ifndef DEDICATED
	// Stop and join the OpenAL streaming thread before tearing down SDL,
	// zone memory, or calling exit() so Sys_Error / recursive Com_Error
	// cannot trigger std::terminate() or UAF on dma.buffer (FND-96/FND-97).
	SNDDMA_Shutdown();
#endif
	IN_Shutdown();
#ifndef DEDICATED
	SDL_Quit();
#endif

	NET_Shutdown();

	Sys_PlatformExit();

	Com_ShutdownHunkMemory();
	Com_ShutdownZoneMemory();

	CON_Shutdown();

    exit( ex );
}

#if !defined(DEDICATED)
// A modal box on a machine with nobody in front of it is a hang, not a
// diagnostic. The headless run has an X server - that is the whole point of
// Xvfb - so SDL puts a real dialog up and waits for a click that never comes,
// and a fatal error that should have failed the run in two seconds instead
// burns the timeout and reports nothing. Anything unattended passes
// +set com_errorDialog 0.
//
// Read as a string rather than an integer so that "not set" and "set to zero"
// are different answers: unset means a person is watching and the box is the
// right thing to do. Safe before the cvar system is up - Cvar_VariableString
// returns "" for a name it has never seen.
static qboolean Sys_WantsErrorDialog( void )
{
	const char *value = Cvar_VariableString( "com_errorDialog" );

	if ( value && value[0] && atoi( value ) == 0 )
		return qfalse;

	return qtrue;
}

static void Sys_ErrorDialog( const char *error )
{
	time_t rawtime;
	char timeStr[32] = {}; // should really only reach ~19 chars
	char crashLogPath[MAX_OSPATH];

	time( &rawtime );
	strftime( timeStr, sizeof( timeStr ), "%Y-%m-%d_%H-%M-%S", localtime( &rawtime ) ); // or gmtime
	// Beside the game's own logs, which is where every log this project writes
	// goes - the console log, the renderer's crash report and this one. They
	// used to be spread across the home path and the game directory, so which
	// folder held the answer depended on which layer noticed the fault.
	//
	// The game's name is spelled here rather than taken from the file system,
	// and it has to be: this runs when the engine is dying, which includes
	// dying before the file system exists. Com_HomepathName reads one boolean
	// that is set from the command line before anything else, so the worst it
	// can be wrong about is a crash so early that the game was not chosen yet -
	// and then the default is the right guess anyway.
	Com_sprintf( crashLogPath, sizeof( crashLogPath ),
					"%s%c%s%clogs%ccrashlog-%s.txt",
					Sys_DefaultHomePath(), PATH_SEP, Com_HomepathName(),
					PATH_SEP, PATH_SEP, timeStr );

	Sys_Mkdir( Sys_DefaultHomePath() );
	Sys_Mkdir( va( "%s%c%s", Sys_DefaultHomePath(), PATH_SEP,
					Com_HomepathName() ) );
	Sys_Mkdir( va( "%s%c%s%clogs", Sys_DefaultHomePath(), PATH_SEP,
					Com_HomepathName(), PATH_SEP ) );

	FILE *fp = fopen( crashLogPath, "w" );
	if ( fp )
	{
		ConsoleLogWriteOut( fp );
		fclose( fp );

		const char *errorMessage = va( "%s\n\nThe crash log was written to %s", error, crashLogPath );
		if ( !Sys_WantsErrorDialog() ||
			 !SDL_ShowSimpleMessageBox( SDL_MESSAGEBOX_ERROR, "Error", errorMessage, NULL ) )
		{
			fprintf( stderr, "%s", errorMessage );
		}
	}
	else
	{
		// Getting pretty desperate now
		ConsoleLogWriteOut( stderr );
		fflush( stderr );

		const char *errorMessage = va( "%s\nCould not write the crash log file, but we printed it to stderr.\n"
										"Try running the game using a command line interface.", error );
		if ( !Sys_WantsErrorDialog() ||
			 !SDL_ShowSimpleMessageBox( SDL_MESSAGEBOX_ERROR, "Error", errorMessage, NULL ) )
		{
			// We really have hit rock bottom here :(
			fprintf( stderr, "%s", errorMessage );
		}
	}
}
#endif

void NORETURN QDECL Sys_Error( const char *error, ... )
{
	va_list argptr;
	char    string[1024];

	va_start (argptr,error);
	Q_vsnprintf (string, sizeof(string), error, argptr);
	va_end (argptr);

	Sys_Print( string );

	// Only print Sys_ErrorDialog for client binary. The dedicated
	// server binary is meant to be a command line program so you would
	// expect to see the error printed.
#if !defined(DEDICATED)
	Sys_ErrorDialog( string );
#endif

	Sys_Exit( 3 );
}

void NORETURN Sys_Quit (void) {
    Sys_Exit(0);
}

/*
============
Sys_FileTime

returns -1 if not present
============
*/
time_t Sys_FileTime( const char *path )
{
	struct stat buf;

	if ( stat( path, &buf ) == -1 )
		return -1;

	return buf.st_mtime;
}

/*
=================
Sys_UnloadDll
=================
*/
void Sys_UnloadDll( void *dllHandle )
{
	if( !dllHandle )
	{
		Com_Printf("Sys_UnloadDll(NULL)\n");
		return;
	}

	Sys_UnloadLibrary(dllHandle);
}

/*
=================
Sys_LoadDll

First try to load library name from system library path,
from executable path, then fs_basepath.
=================
*/
void *Sys_LoadDll( const char *name, qboolean useSystemLib )
{
	void *dllhandle = NULL;

	// Don't load any DLLs that end with the pk3 extension
	if ( COM_CompareExtension( name, ".pk3" ) )
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: Rejecting DLL named \"%s\"", name );
		return NULL;
	}

	if ( useSystemLib )
	{
		Com_Printf( "Trying to load \"%s\"...\n", name );

		dllhandle = Sys_LoadLibrary( name );
		if ( dllhandle )
			return dllhandle;

		Com_Printf( "%s(%s) failed: \"%s\"\n", __FUNCTION__, name, Sys_LibraryError() );
	}

	const char *binarypath = Sys_BinaryPath();
	const char *basepath = Cvar_VariableString( "fs_basepath" );

	if ( !*binarypath )
		binarypath = ".";

	const char *searchPaths[] = {
		binarypath,
		basepath,
	};
	const size_t numPaths = ARRAY_LEN( searchPaths );

	for ( size_t i = 0; i < numPaths; i++ )
	{
		const char *libDir = searchPaths[i];
		if ( !libDir[0] )
			continue;

		Com_Printf( "Trying to load \"%s\" from \"%s\"...\n", name, libDir );
		char *fn = va( "%s%c%s", libDir, PATH_SEP, name );
		dllhandle = Sys_LoadLibrary( fn );
		if ( dllhandle )
			return dllhandle;

		Com_Printf( "%s(%s) failed: \"%s\"\n", __FUNCTION__, fn, Sys_LibraryError() );
	}
	return NULL;
}

#if defined(MACOS_X) && !defined(DF3_ENGINE)
void *Sys_LoadMachOBundle( const char *name )
{
	if ( !FS_LoadMachOBundle(name) )
		return NULL;

	char *homepath = Cvar_VariableString( "fs_homepath" );
	char *gamedir = Cvar_VariableString( "fs_game" );
	char dllName[MAX_QPATH];

	Com_sprintf( dllName, sizeof(dllName), "%s_pk3" DLL_EXT, name );

	//load the unzipped library
	char *fn = FS_BuildOSPath( homepath, gamedir, dllName );

	void    *libHandle = Sys_LoadLibrary( fn );

	if ( libHandle != NULL ) {
		Com_Printf( "Loaded pk3 bundle %s.\n", name );
	}

	return libHandle;
}
#endif

// Where the game library is looked for. There used to be a fourth entry between
// base and root - a directory literally called "OpenJK" - and it is gone.
//
// It existed so that OpenJK's own game library could sit beside a retail
// installation without overwriting the one that shipped in base/. This engine
// builds its own game library under its own name, so there is nothing to avoid
// colliding with; what the extra path did here was offer to load somebody else's
// gamecode into our engine, silently, if a copy happened to be installed. Two
// builds of a game whose interface is a raw C++ ABI is not a combination that
// fails loudly.
enum SearchPathFlag
{
	SEARCH_PATH_MOD		= 1 << 0,
	SEARCH_PATH_BASE	= 1 << 1,
	SEARCH_PATH_ROOT	= 1 << 2
};

// Looking for the game library, quietly until there is something to say.
//
// This printed a line per miss, at ordinary log level, in the operating system's
// own words. A normal start on Windows produced five of these in a row -
//
//   Sys_LoadSPGameDll(...\base\jagamex86_64.dll) failed: "The specified
//   module was not found."
//
// - before finding the library beside the executable, where it lives, and
// starting perfectly. Five failures and a phrase that reads like a broken
// install, describing a search working exactly as designed. It is the first
// thing in the log a person sends when something else is wrong, and it has
// already cost one round of "is this the problem?" that it was not.
//
// Two things are wrong and only one of them is the message.
//
// The mod pass is the other. With no mod loaded fs_game is empty, and
// FS_BuildOSPath falls back to BASEGAME for an empty directory - so the mod pass
// builds exactly the paths the base pass is about to build, tries them, and
// fails at all of them a second time. That is where two of the five came from.
// A pass over the same paths twice cannot find anything the first pass missed.
//
// So: no mod pass when there is no mod, and the misses are collected rather than
// printed. If something loads, one line says which file. If nothing does, every
// path that was tried is printed together, which is the case where a person
// actually needs them and the only case where the operating system's phrasing is
// the answer rather than the noise.
static void *Sys_LoadDllFromPaths( const char *filename, const char *gamedir, const char **searchPaths,
									size_t numPaths, uint32_t searchFlags, const char *callerName )
{
	// Enough for every pass over every path. Three passes and a handful of
	// paths; the cap is here so this is a fixed array rather than an allocation
	// on a path that runs before most of the engine exists.
	enum { MAX_TRIED = 32 };
	char		tried[MAX_TRIED][MAX_OSPATH];
	char		why[MAX_TRIED][256];
	int			numTried = 0;
	char		*fn;
	void		*libHandle;

	// A mod is a directory that is not the base game. Anything else means there
	// is no mod, and the pass would repeat the one below it exactly.
	const bool	haveMod = gamedir && gamedir[0] && Q_stricmp( gamedir, BASEGAME ) != 0;

	for ( int pass = 0; pass < 3; pass++ )
	{
		if ( pass == 0 && ( !( searchFlags & SEARCH_PATH_MOD ) || !haveMod ) )
			continue;
		if ( pass == 1 && !( searchFlags & SEARCH_PATH_BASE ) )
			continue;
		if ( pass == 2 && !( searchFlags & SEARCH_PATH_ROOT ) )
			continue;

		for ( size_t i = 0; i < numPaths; i++ )
		{
			const char *libDir = searchPaths[i];
			if ( !libDir[0] )
				continue;

			if ( pass == 0 )
				fn = FS_BuildOSPath( libDir, gamedir, filename );
			else if ( pass == 1 )
				fn = FS_BuildOSPath( libDir, BASEGAME, filename );
			else
				fn = va( "%s%c%s", libDir, PATH_SEP, filename );

			libHandle = Sys_LoadLibrary( fn );
			if ( libHandle )
			{
				Com_DPrintf( "%s: loaded %s\n", callerName, fn );
				return libHandle;
			}

			if ( numTried < MAX_TRIED )
			{
				Q_strncpyz( tried[numTried], fn, sizeof( tried[0] ) );
				Q_strncpyz( why[numTried], Sys_LibraryError(), sizeof( why[0] ) );
				numTried++;
			}
		}
	}

	Com_Printf( "%s: could not load %s. Tried:\n", callerName, filename );
	for ( int i = 0; i < numTried; i++ )
		Com_Printf( "  %s\n      %s\n", tried[i], why[i] );

	return NULL;
}

static void FreeUnpackDLLResult(UnpackDLLResult *result)
{
	if ( result->tempDLLPath )
		Z_Free((void *)result->tempDLLPath);
}

void *Sys_LoadLegacyGameDll( const char *name, VMMainProc **vmMain, SystemCallProc *systemcalls )
{
	void	*libHandle = NULL;
	char	filename[MAX_OSPATH];

	Com_sprintf (filename, sizeof(filename), "%s" ARCH_STRING DLL_EXT, name);

#if defined(_DEBUG)
	libHandle = Sys_LoadLibrary( filename );
	if ( !libHandle )
#endif
	{
		if ( com_unpackLibraries->integer ) {
			UnpackDLLResult unpackResult = Sys_UnpackDLL(filename);
			if ( !unpackResult.succeeded )
			{
				if ( Sys_DLLNeedsUnpacking() )
				{
					FreeUnpackDLLResult(&unpackResult);
					Com_DPrintf( "Sys_LoadLegacyGameDll: Failed to unpack %s from PK3.\n", filename );
					return NULL;
				}
			}
			else
			{
				libHandle = Sys_LoadLibrary(unpackResult.tempDLLPath);
			}

			FreeUnpackDLLResult(&unpackResult);
		}

		if ( !libHandle )
		{
#if defined(MACOS_X) && !defined(DF3_ENGINE)
			//First, look for the old-style mac .bundle that's inside a pk3
			//It's actually zipped, and the zipfile has the same name as 'name'
			libHandle = Sys_LoadMachOBundle( name );
#endif

			if (!libHandle) {
				char *basepath = Cvar_VariableString( "fs_basepath" );
				char *homepath = Cvar_VariableString( "fs_homepath" );
				char *cdpath = Cvar_VariableString( "fs_cdpath" );
				char *gamedir = Cvar_VariableString( "fs_game" );
		#ifdef MACOS_X
				char *apppath = Cvar_VariableString( "fs_apppath" );
		#endif

				const char *searchPaths[] = {
					homepath,
		#ifdef MACOS_X
					apppath,
		#endif
					basepath,
					cdpath,
				};
				size_t numPaths = ARRAY_LEN( searchPaths );

				libHandle = Sys_LoadDllFromPaths( filename, gamedir, searchPaths, numPaths, SEARCH_PATH_BASE | SEARCH_PATH_MOD, __FUNCTION__ );
				if ( !libHandle )
					return NULL;
			}
		}
	}

	typedef void QDECL DllEntryProc( SystemCallProc *syscallptr );

	DllEntryProc *dllEntry = (DllEntryProc *)Sys_LoadFunction( libHandle, "dllEntry" );
	*vmMain = (VMMainProc *)Sys_LoadFunction( libHandle, "vmMain" );

	if ( !*vmMain || !dllEntry ) {
		Com_DPrintf ( "Sys_LoadLegacyGameDll(%s) failed to find vmMain function:\n...%s!\n", name, Sys_LibraryError() );
		Sys_UnloadLibrary( libHandle );
		return NULL;
	}

	Com_DPrintf ( "Sys_LoadLegacyGameDll(%s) found vmMain function at 0x%" PRIxPTR "\n", name, (uintptr_t)*vmMain );
	dllEntry( systemcalls );

	return libHandle;
}

void *Sys_LoadSPGameDll( const char *name, GetGameAPIProc **GetGameAPI )
{
	void	*libHandle = NULL;
	char	filename[MAX_OSPATH];

	assert( GetGameAPI );

	Com_sprintf (filename, sizeof(filename), "%s" ARCH_STRING DLL_EXT, name);

#if defined(MACOS_X) && !defined(DF3_ENGINE)
    //First, look for the old-style mac .bundle that's inside a pk3
    //It's actually zipped, and the zipfile has the same name as 'name'
    libHandle = Sys_LoadMachOBundle( filename );
#endif

	if (!libHandle) {
		char *basepath = Cvar_VariableString( "fs_basepath" );
		char *homepath = Cvar_VariableString( "fs_homepath" );
		char *cdpath = Cvar_VariableString( "fs_cdpath" );
		char *gamedir = Cvar_VariableString( "fs_game" );
#ifdef MACOS_X
        char *apppath = Cvar_VariableString( "fs_apppath" );
#endif

		const char *searchPaths[] = {
			homepath,
#ifdef MACOS_X
			apppath,
#endif
			basepath,
			cdpath,
		};
		size_t numPaths = ARRAY_LEN( searchPaths );

		libHandle = Sys_LoadDllFromPaths( filename, gamedir, searchPaths, numPaths,
											SEARCH_PATH_BASE | SEARCH_PATH_MOD | SEARCH_PATH_ROOT,
											__FUNCTION__ );
		if ( !libHandle )
			return NULL;
	}

	*GetGameAPI = (GetGameAPIProc *)Sys_LoadFunction( libHandle, "GetGameAPI" );
	if ( !*GetGameAPI ) {
		Com_DPrintf ( "%s(%s) failed to find GetGameAPI function:\n...%s!\n", __FUNCTION__, name, Sys_LibraryError() );
		Sys_UnloadLibrary( libHandle );
		return NULL;
	}

	return libHandle;
}

void *Sys_LoadGameDll( const char *name, GetModuleAPIProc **moduleAPI )
{
	void	*libHandle = NULL;
	char	filename[MAX_OSPATH];

	Com_sprintf (filename, sizeof(filename), "%s" ARCH_STRING DLL_EXT, name);

#if defined(_DEBUG)
	libHandle = Sys_LoadLibrary( filename );
	if ( !libHandle )
#endif
	{
		if ( com_unpackLibraries->integer ) {
			UnpackDLLResult unpackResult = Sys_UnpackDLL(filename);
			if ( !unpackResult.succeeded )
			{
				if ( Sys_DLLNeedsUnpacking() )
				{
					FreeUnpackDLLResult(&unpackResult);
					Com_DPrintf( "Sys_LoadLegacyGameDll: Failed to unpack %s from PK3.\n", filename );
					return NULL;
				}
			}
			else
			{
				libHandle = Sys_LoadLibrary(unpackResult.tempDLLPath);
			}

			FreeUnpackDLLResult(&unpackResult);
		}

		if ( !libHandle )
		{
#if defined(MACOS_X) && !defined(DF3_ENGINE)
			//First, look for the old-style mac .bundle that's inside a pk3
			//It's actually zipped, and the zipfile has the same name as 'name'
			libHandle = Sys_LoadMachOBundle( name );
#endif

			if (!libHandle) {
				char *basepath = Cvar_VariableString( "fs_basepath" );
				char *homepath = Cvar_VariableString( "fs_homepath" );
				char *cdpath = Cvar_VariableString( "fs_cdpath" );
				char *gamedir = Cvar_VariableString( "fs_game" );
#ifdef MACOS_X
				char *apppath = Cvar_VariableString( "fs_apppath" );
#endif

				const char *searchPaths[] = {
					homepath,
#ifdef MACOS_X
					apppath,
#endif
					basepath,
					cdpath,
				};
				size_t numPaths = ARRAY_LEN( searchPaths );

				libHandle = Sys_LoadDllFromPaths( filename, gamedir, searchPaths, numPaths, SEARCH_PATH_BASE | SEARCH_PATH_MOD, __FUNCTION__ );
				if ( !libHandle )
					return NULL;
			}
		}
	}

	*moduleAPI = (GetModuleAPIProc *)Sys_LoadFunction( libHandle, "GetModuleAPI" );
	if ( !*moduleAPI ) {
		Com_DPrintf ( "Sys_LoadGameDll(%s) failed to find GetModuleAPI function:\n...%s!\n", name, Sys_LibraryError() );
		Sys_UnloadLibrary( libHandle );
		return NULL;
	}

	return libHandle;
}

/*
=================
Sys_SigHandler
=================
*/
void Sys_SigHandler( int signal )
{
	static qboolean signalcaught = qfalse;

	if( signalcaught )
	{
		fprintf( stderr, "DOUBLE SIGNAL FAULT: Received signal %d, exiting...\n",
			signal );
	}
	else
	{
		signalcaught = qtrue;
		// Said first, while stderr is the only thing certain to still work:
		// whatever the shutdown below runs into, this line is in the log
		// ahead of it and names what actually happened.
		fprintf( stderr, "Received signal %d, shutting down\n", signal );
		// THE SERVER GOES FIRST, in the order Com_Quit_f uses. The game
		// module reaches the renderer through the server's import table
		// (SV_G2API_* call re.*), and CL_Shutdown clears re - so with the
		// client first, ShutdownGame called a null pointer and the crash
		// in the handler replaced the original fault in every report: an
		// assertion on seventeen retail maps read as "segfault on exit"
		// (FND-02, AUD-06).
		SV_Shutdown(va("Received signal %d", signal) );
#ifndef DEDICATED
		CL_Shutdown();
#endif
	}

	if( signal == SIGTERM || signal == SIGINT )
		Sys_Exit( 1 );
	else
		Sys_Exit( 2 );
}

#ifdef MACOS_X
/*
 =================
 Sys_StripAppBundle

 Discovers if passed dir is suffixed with the directory structure of a Mac OS X
 .app bundle. If it is, the .app directory structure is stripped off the end and
 the result is returned. If not, dir is returned untouched.
 =================
 */
char *Sys_StripAppBundle( char *dir )
{
	static char cwd[MAX_OSPATH];

	Q_strncpyz(cwd, dir, sizeof(cwd));
	if(strcmp(Sys_Basename(cwd), "MacOS"))
		return dir;
	Q_strncpyz(cwd, Sys_Dirname(cwd), sizeof(cwd));
	if(strcmp(Sys_Basename(cwd), "Contents"))
		return dir;
	Q_strncpyz(cwd, Sys_Dirname(cwd), sizeof(cwd));
	if(!strstr(Sys_Basename(cwd), ".app"))
		return dir;
	Q_strncpyz(cwd, Sys_Dirname(cwd), sizeof(cwd));
	return cwd;
}
#endif

#ifndef DEFAULT_BASEDIR
#	ifdef MACOS_X
#		define DEFAULT_BASEDIR Sys_StripAppBundle(Sys_BinaryPath())
#	else
#		define DEFAULT_BASEDIR Sys_BinaryPath()
#	endif
#endif

// The command line is flattened back into one string for Com_Init, and it used
// to be flattened into MAX_STRING_CHARS - one kilobyte. Q_strcat returns without
// a word when what it is given will not fit, so a longer command line did not
// truncate: it dropped whole arguments out of the middle and kept whichever
// shorter ones came after them and still fitted.
//
// What that looks like from outside is not a length problem at all. A bench run
// lost the name argument of "+screenshot_tga df3_sky_lf" while keeping the
// command, so the engine wrote a screenshot under a default name, reported
// success, and quit cleanly - and two of the frames the run exists to compare
// were simply not there. This is the second time a silently bounded command line
// has cost an afternoon; backlog section 29 is the first.
//
// Sixteen kilobytes on the stack of main, and a complaint when even that is not
// enough, because the alternative to a complaint is another afternoon.
#define DF3_MAX_COMMAND_LINE	16384

int main ( int argc, char* argv[] )
{
	int		i;
	char	commandLine[ DF3_MAX_COMMAND_LINE ] = { 0 };
	size_t	needed = 0;

	Sys_PlatformInit( argc, argv );
	CON_Init();

	// get the initial time base
	Sys_Milliseconds();

#ifdef MACOS_X
	// This is passed if we are launched by double-clicking
	if ( argc >= 2 && Q_strncmp ( argv[1], "-psn", 4 ) == 0 )
		argc = 1;
#endif

	Sys_SetBinaryPath( Sys_Dirname( argv[ 0 ] ) );
	Sys_SetDefaultInstallPath( DEFAULT_BASEDIR );

	// Say so before anything is lost. There is no console at this point, but
	// CON_Init has run, so Sys_Print reaches the terminal - and a run that is
	// going to behave strangely is worth a line that says why.
	for ( i = 1; i < argc; i++ ) {
		needed += strlen( argv[i] ) + 3;	// the argument, a space, two quotes
	}
	if ( needed >= sizeof( commandLine ) ) {
		Sys_Print( va( "WARNING: the command line is %u bytes and only %u fit. "
			"Arguments will be dropped, and not necessarily the last ones.\n",
			(unsigned)needed, (unsigned)sizeof( commandLine ) ) );
	}

	// Concatenate the command line for passing to Com_Init
	for( i = 1; i < argc; i++ )
	{
		if ( !strcmp( argv[i], "--null-gpu" ) ) {
			Q_strcat( commandLine, sizeof( commandLine ), "+set r_nullGpu 1 " );
			continue;
		}
		const bool containsSpaces = (strchr(argv[i], ' ') != NULL);
		if (containsSpaces)
			Q_strcat( commandLine, sizeof( commandLine ), "\"" );

		Q_strcat( commandLine, sizeof( commandLine ), argv[ i ] );

		if (containsSpaces)
			Q_strcat( commandLine, sizeof( commandLine ), "\"" );

		Q_strcat( commandLine, sizeof( commandLine ), " " );
	}

	Com_Init (commandLine);

#ifndef DEDICATED
	// A VERSION IS ONE NUMBER NOW, not three fields in a struct.
	//
	// SDL3 packs major, minor and patch into an int - SDL_VERSION is that
	// constant for the headers this was compiled against, SDL_GetVersion()
	// returns the same shape for the library that was linked - and the three
	// macros below take it apart again. The two lines are still printed
	// separately because they answer different questions: a mismatch between
	// them is a build that found one SDL and ran with another.
	{
		const int compiled = SDL_VERSION;
		const int linked = SDL_GetVersion();

		Com_Printf( "SDL Version Compiled: %d.%d.%d\n",
			SDL_VERSIONNUM_MAJOR( compiled ), SDL_VERSIONNUM_MINOR( compiled ),
			SDL_VERSIONNUM_MICRO( compiled ) );
		Com_Printf( "SDL Version Linked: %d.%d.%d\n",
			SDL_VERSIONNUM_MAJOR( linked ), SDL_VERSIONNUM_MINOR( linked ),
			SDL_VERSIONNUM_MICRO( linked ) );
	}
#endif

	// main game loop
	while (1)
	{
		if ( com_busyWait->integer )
		{
			bool shouldSleep = false;

#if !defined(DF3_ENGINE)
			if ( com_dedicated->integer )
			{
				shouldSleep = true;
			}
#endif

			if ( com_minimized->integer )
			{
				shouldSleep = true;
			}

			if ( shouldSleep )
			{
				Sys_Sleep( 5 );
			}
		}

		// run the game
		Com_Frame();
	}

	// never gets here
	return 0;
}
