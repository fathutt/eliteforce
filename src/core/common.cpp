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

// common.c -- misc functions used in client and server

#include <assert.h>
#include <stdexcept>
#include <exception>
#include <thread>
#include "terminate_handler.h"
#include "journal_tape.h"
#include "q_shared.h"
#include "client/cl_binds.h"
#include "qcommon.h"
#include "df_paths.h"
#include "game_desc.h"
#include "sstring.h"	// to get Gil's string class, because MS's doesn't compile properly in here
#include "stringed_ingame.h"
#include "game_version.h"
#include "profile.h"
#include "../platform/sys/sys_local.h"
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

// Because renderer.
#include "../render/common/tr_public.h"
extern refexport_t re;

static fileHandle_t	logfile;
static fileHandle_t	speedslog;
static fileHandle_t	camerafile;
fileHandle_t	com_journalFile;
fileHandle_t	com_journalDataFile;		// config files are written here
cvar_t		*com_journal;
static cvar_t	*com_journalHashStride;
static unsigned int com_journalActiveHashStride = 0;
static unsigned int com_journalWorldChecks = 0;
static std::string com_startupCommandLine;
static std::thread::id com_mainThreadId;

cvar_t	*com_speeds;
cvar_t	*com_developer;
cvar_t	*com_timescale;
cvar_t	*com_fixedtime;
cvar_t	*com_randomSeed;
cvar_t	*com_sv_running;
cvar_t	*com_cl_running;
cvar_t	*com_logfile;		// 1 = buffer log, 2 = flush after each print
cvar_t	*com_showtrace;
cvar_t	*com_version;
cvar_t	*com_buildScript;	// for automated data building scripts
cvar_t	*com_bootlogo;
cvar_t	*cl_paused;
cvar_t	*sv_paused;
cvar_t	*com_skippingcin;
cvar_t	*com_speedslog;		// 1 = buffer log, 2 = flush after each print
cvar_t  *com_homepath;

// WHICH GAME THIS IS, and the one place that decides it.
//
// It used to be decided by JK2_MODE at compile time, which is what made two
// binaries out of one engine. The cvar is CVAR_INIT - "don't allow change from
// console at all, but can be set from the command line", which is exactly the
// property wanted: the identity of the game has to be settled before anything
// loads and must not move afterwards. Changing it mid-run would mean reading
// the same structures a different way while the other game's module is already
// in memory.
//
// The cvar is read ONCE, here, into the boolean below, and every caller goes
// through Com_IsOutcast(). That is not ceremony: a cvar can be reset by
// cvar_restart or by a config nobody expected, and a hundred and twenty-eight
// call sites reading it directly would each be a chance to disagree with the
// rest of the process about what game this is.
cvar_t  *com_game;

/*
=================
Com_FormatDiscoveredGames

Helper for startup installation refusal messages (AST-18): lists every game
found under <data>/<id>/game.dfscript so a missing or misspelled game id tells
the player what IS installed.
=================
*/
static std::string Com_FormatDiscoveredGames( void )
{
	char dataRoot[MAX_OSPATH];
	const char *basePath = Cvar_VariableString( "fs_basepath" );
	const char *dataArg = Cvar_VariableString( "fs_datapath" );
	if ( !DF3_DataRootFor( dataArg, std::getenv( "DF3_DATA" ), basePath, dataRoot, sizeof( dataRoot ) ) ) {
		return "(data root not resolved)";
	}
	df3GameEntry_t games[16];
	const int n = DF3_DiscoverGames( dataRoot, games, 16, NULL, 0 );
	if ( n <= 0 ) {
		return std::string( "(none found under " ) + dataRoot + ")";
	}
	std::string out;
	for ( int i = 0; i < n; ++i ) {
		if ( !out.empty() ) {
			out += ", ";
		}
		out += games[i].id;
	}
	return out;
}

static bool Com_ReadOsFileText( const std::string &path, std::string &text )
{
	std::FILE *f = std::fopen( path.c_str(), "rb" );
	if ( !f ) {
		return false;
	}
	if ( std::fseek( f, 0, SEEK_END ) != 0 ) {
		std::fclose( f );
		return false;
	}
	const long sz = std::ftell( f );
	if ( sz <= 0 || sz > ( 4L * 1024 * 1024 ) || std::fseek( f, 0, SEEK_SET ) != 0 ) {
		std::fclose( f );
		return false;
	}
	text.resize( static_cast<size_t>( sz ) );
	const bool ok = ( std::fread( &text[0], 1, text.size(), f ) == text.size() );
	std::fclose( f );
	return ok;
}

int Com_ListDiscoveredGames( df3DiscoveredGame_t *out, int maxGames )
{
	if ( !out || maxGames <= 0 ) {
		return 0;
	}
	char dataRoot[MAX_OSPATH];
	const char *basePath = Cvar_VariableString( "fs_basepath" );
	const char *dataArg = Cvar_VariableString( "fs_datapath" );
	if ( !DF3_DataRootFor( dataArg, std::getenv( "DF3_DATA" ), basePath, dataRoot, sizeof( dataRoot ) ) ) {
		return 0;
	}
	df3GameEntry_t entries[16];
	const int cap = ( maxGames < 16 ) ? maxGames : 16;
	const int n = DF3_DiscoverGames( dataRoot, entries, cap, NULL, 0 );
	for ( int i = 0; i < n; ++i ) {
		Q_strncpyz( out[i].id, entries[i].id, sizeof( out[i].id ) );
		Q_strncpyz( out[i].title, entries[i].id, sizeof( out[i].title ) );
		out[i].gameNum = 0;

		const std::string gameDir = std::string( dataRoot ) + "/" + entries[i].id;
		const auto diskReader = [&]( const std::string &rel, std::string &text, std::string &err ) -> bool {
			if ( Com_ReadOsFileText( gameDir + "/" + rel, text ) ) return true;
			if ( Com_ReadOsFileText( std::string( dataRoot ) + "/" + rel, text ) ) return true;
			if ( basePath && basePath[0] && Com_ReadOsFileText( std::string( basePath ) + "/assets/" + rel, text ) ) return true;
			err = "cannot read `" + rel + "`";
			return false;
		};
		df3GameDesc_t desc;
		std::string err;
		if ( DF3_GameDesc_LoadFromReader( "game.dfscript", diskReader, desc, err ) ) {
			if ( desc.title[0] ) {
				Q_strncpyz( out[i].title, desc.title, sizeof( out[i].title ) );
			}
			out[i].gameNum = desc.id;
		}
	}
	return n;
}

static qboolean Com_NormalizeGameId( const char *rawGame, char *canonId, size_t canonSize )
{
	if ( !rawGame || !rawGame[0] ) {
		return qfalse;
	}

	// Check discovered data/<id>/game.dfscript directories and their `aliases`
	// lists so friendly names resolve purely from game descriptions (ARC-83).
	char dataRoot[MAX_OSPATH];
	const char *basePath = Cvar_VariableString( "fs_basepath" );
	if ( !basePath || !basePath[0] ) {
		basePath = Sys_DefaultInstallPath();
	}
	const char *dataArg = Cvar_VariableString( "fs_datapath" );
	if ( DF3_DataRootFor( dataArg, std::getenv( "DF3_DATA" ), basePath, dataRoot, sizeof( dataRoot ) ) ) {
		df3GameEntry_t entries[16];
		const int n = DF3_DiscoverGames( dataRoot, entries, 16, NULL, 0 );
		for ( int i = 0; i < n; ++i ) {
			if ( Q_stricmp( rawGame, entries[i].id ) == 0 ) {
				Q_strncpyz( canonId, entries[i].id, (int)canonSize );
				return qtrue;
			}
		}
		for ( int i = 0; i < n; ++i ) {
			const std::string gameDir = std::string( dataRoot ) + "/" + entries[i].id;
			const auto diskReader = [&]( const std::string &rel, std::string &text, std::string &err ) -> bool {
				if ( Com_ReadOsFileText( gameDir + "/" + rel, text ) ) return true;
				if ( Com_ReadOsFileText( std::string( dataRoot ) + "/" + rel, text ) ) return true;
				if ( basePath && basePath[0] && Com_ReadOsFileText( std::string( basePath ) + "/assets/" + rel, text ) ) return true;
				err = "cannot read `" + rel + "`";
				return false;
			};
			df3GameDesc_t desc;
			std::string err;
			if ( DF3_GameDesc_LoadFromReader( "game.dfscript", diskReader, desc, err ) &&
				 DF3_GameDescHasAlias( &desc, rawGame ) ) {
				Q_strncpyz( canonId, entries[i].id, (int)canonSize );
				return qtrue;
			}
		}
	}

	return DF3_CanonicalGameId( rawGame, canonId, canonSize ) ? qtrue : qfalse;
}

static qboolean Com_LoadActiveGameDesc( const char *expectedId, std::string &errOut )
{
	DF3_GameDesc_Reset();
	if ( FS_ReadFile( "game.dfscript", NULL ) <= 0 ) {
		const std::string avail = Com_FormatDiscoveredGames();
		errOut = std::string( "Missing game data: data/" ) + expectedId + "/game.dfscript was not found.\n\n"
			+ "Selected game: " + expectedId + " (discovered under data/: " + avail + ").\n"
			+ "Install the game data folder under data/" + expectedId + "/ or pass +set com_game <id>.";
		return qfalse;
	}
	const auto readFromVfs = []( const std::string &path, std::string &text, std::string &err ) -> bool {
		void *buf = NULL;
		long len = FS_ReadFile( path.c_str(), &buf );
		if ( len <= 0 || !buf ) {
			const size_t slash = path.find( '/' );
			if ( slash != std::string::npos ) {
				const std::string tail = path.substr( slash + 1 );
				len = FS_ReadFile( tail.c_str(), &buf );
			}
		}
		if ( len <= 0 || !buf ) {
			err = "cannot read `" + path + "` from VFS";
			return false;
		}
		text.assign( static_cast<const char *>( buf ), static_cast<size_t>( len ) );
		FS_FreeFile( buf );
		return true;
	};
	df3GameDesc_t desc;
	std::string parseErr;
	if ( !DF3_GameDesc_LoadFromReader( "game.dfscript", readFromVfs, desc, parseErr ) ) {
		errOut = std::string( "game.dfscript refused: " ) + parseErr;
		return qfalse;
	}
	if ( desc.dir[0] && Q_stricmp( desc.dir, expectedId ) != 0 ) {
		errOut = std::string( "Game data mismatch: com_game is '" ) + expectedId
			+ "', but data/" + expectedId + "/game.dfscript declares dir '" + desc.dir + "'.";
		return qfalse;
	}
	DF3_GameDesc_SetActive( desc );
	Com_SetWindowTitle( desc.title );
	Com_Printf( "game description: %s (%s, %d difficulties, %d movies)\n",
		desc.title, desc.dir, desc.difficultyCount, desc.movieCount );
	return qtrue;
}

static qboolean Com_HasMapStartupCommand( void );
void Com_WriteConfiguration( void );
void Com_ExecuteCfg( void );
extern int com_numConsoleLines;
extern char *com_consoleLines[];

static qboolean Com_HasMapStartupCommand( void )
{
	for ( int i = 0; i < com_numConsoleLines; ++i ) {
		const char *line = com_consoleLines[i];
		if ( !line ) {
			continue;
		}
		while ( *line == ' ' || *line == '\t' ) {
			line++;
		}
		if ( !Q_stricmpn( line, "map ", 4 ) || !Q_stricmpn( line, "devmap ", 7 ) ||
			!Q_stricmpn( line, "spmap ", 6 ) || !Q_stricmpn( line, "spdevmap ", 9 ) ) {
			return qtrue;
		}
	}
	return qfalse;
}

qboolean Com_SelectGame( const char *gameId )
{
	char canonId[DF3_GAME_ID_MAX];
	if ( !Com_NormalizeGameId( gameId, canonId, sizeof( canonId ) ) ) {
		Com_Printf( S_COLOR_RED "game: \"%s\" is not a valid game directory id\n",
			gameId ? gameId : "" );
		return qfalse;
	}

	if ( Com_GameChosen() && Q_stricmp( Com_GameId(), canonId ) == 0 ) {
		CL_ShowMainMenuAfterSwitch();
		return qtrue;
	}

	const qboolean hadGame = Com_GameChosen();
	if ( hadGame ) {
		Com_WriteConfiguration();
		SV_Shutdown( "Switching game" );
	}

	CL_PrepareGameSwitch( hadGame );
	CM_ClearMap();
	if ( hadGame ) {
		Hunk_Clear();
	}

	Cvar_Set2( "com_game", canonId, qtrue );
	Com_SetGameId( canonId );
	FS_Restart( qfalse );

	std::string err;
	if ( !Com_LoadActiveGameDesc( canonId, err ) ) {
		Com_Printf( S_COLOR_RED "game: failed to switch to '%s': %s\n", canonId, err.c_str() );
		Com_ClearGameId();
		Cvar_Set2( "com_game", "", qtrue );
		DF3_GameDesc_Reset();
		FS_Restart( qfalse );
		Cvar_Set( "com_errorMessage", err.c_str() );
		SE_LoadLanguage( Cvar_VariableString( "s_language" ) );
		CL_FinishGameSwitch();
		CL_StartHunkUsers();
		CL_ShowMainMenuAfterSwitch();
		return qfalse;
	}

	CL_FinishGameSwitch();
	Com_ExecuteCfg();
	cvar_modifiedFlags &= ~CVAR_ARCHIVE;
	SE_LoadLanguage( Cvar_VariableString( "s_language" ) );
	CL_StartHunkUsers();
	CL_ShowMainMenuAfterSwitch();

	Com_Printf( "game: switched to %s (%s)\n", Com_WindowTitle(), Com_GameId() );
	return qtrue;
}

static void Com_Game_f( void )
{
	if ( Cmd_Argc() < 2 ) {
		Com_Printf( "usage: game <id> (active: %s, discovered: %s)\n",
			Com_GameChosen() ? Com_GameId() : "(none)",
			Com_FormatDiscoveredGames().c_str() );
		return;
	}
	Com_SelectGame( Cmd_Argv( 1 ) );
}
#ifndef _WIN32
cvar_t	*com_ansiColor = NULL;
#endif
cvar_t	*com_busyWait;

#ifdef G2_PERFORMANCE_ANALYSIS
cvar_t	*com_G2Report;
#endif

cvar_t *com_affinity;

cvar_t	*com_timestamps;

// com_speeds times
int		time_game;
int		time_frontend;		// renderer frontend time
int		time_backend;		// renderer backend time

int		timeInTrace;
int		timeInPVSCheck;
int		numTraces;

int64_t		com_frameTime;
int			com_frameNumber = 0;

qboolean	com_errorEntered = qfalse;
qboolean	com_fullyInitialized = qfalse;

char	com_errorMessage[MAXPRINTMSG] = {0};

void Com_WriteConfig_f( void );
//JLF

//============================================================================

#if !defined(FINAL_BUILD) && defined(_WIN32)
#define OUTPUT_TO_BUILD_WINDOW
#endif

/*
=============
Com_Printf

Both client and server can use this, and it will output
to the apropriate place.

A raw string should NEVER be passed as fmt, because of "%f" type crashers.
=============
*/
void QDECL Com_Printf( const char *fmt, ... ) {
	va_list		argptr;
	char		msg[MAXPRINTMSG];
	const char *p;

	va_start (argptr,fmt);
	Q_vsnprintf (msg, sizeof(msg), fmt, argptr);
	va_end (argptr);

	CL_ConsolePrint( msg );

	p = msg;
	while (*p) {
		static qboolean	newLine = qtrue;
		char			line[MAXPRINTMSG];
		size_t			lineLen;

		if (newLine && com_timestamps && com_timestamps->integer) {
			time_t t = time( NULL );
			struct tm *tms = localtime( &t );
			Com_sprintf(line, sizeof(line), "%04i-%02i-%02i %02i:%02i:%02i ",
				1900 + tms->tm_year, 1 + tms->tm_mon, tms->tm_mday, tms->tm_hour, tms->tm_min, tms->tm_sec);
			lineLen = strlen(line);
			newLine = qfalse;
		} else {
			if (const char *s = strchr(p, '\n')) {
				lineLen = (size_t)(s - p + 1);
				newLine = qtrue;
			} else {
				lineLen = strlen(p);
			}

			Com_Memcpy(line, p, lineLen);
			line[lineLen] = '\0';
			p += lineLen;
		}

		// echo to dedicated console and early console
		Sys_Print( line );


#ifdef OUTPUT_TO_BUILD_WINDOW
		OutputDebugString(line);
#endif

		// logfile
		if ( com_logfile && com_logfile->integer ) {
			// Opening the log prints, and printing opens the log.
			//
			// FS_SV_FOpenFileWrite says "writing to: <path>" through
			// Com_DPrintf on its way to fopen. That lands back here with
			// logfile still zero, which opens it again, which prints again -
			// and the stack runs out. The engine dies before the renderer
			// starts, with several hundred copies of one line in the log.
			//
			// It needs developer to be on, which is why it has never happened:
			// Com_DPrintf returns immediately otherwise, so the cycle has no
			// second step. Nothing on this bench had ever set it, and the first
			// run that did found this in one go - which puts "the engine has
			// never been started with developer 1" on the list of things nobody
			// had tried, beside vid_restart and the rest.
			//
			// It matters more than a switch nobody uses: developer 1 is exactly
			// what a person is asked to turn on when something needs
			// diagnosing, so this was a trap laid in the path out of trouble.
			static qboolean	opening = qfalse;

			if ( !logfile && FS_Initialized() && !opening ) {
				opening = qtrue;
				// FMT-10: once com_game is selected, logs go under <user>/<id>/logs/;
				// pre-game logs go under <user>/logs/.
				logfile = Com_GameChosen()
					? FS_FOpenFileWrite( "logs/qconsole.log" )
					: FS_SV_FOpenFileWrite( "logs/qconsole.log" );
				if ( com_logfile->integer > 1 ) {
					// force it to not buffer so we get valid
					// data even if we are crashing
					FS_ForceFlush(logfile);
				}
				opening = qfalse;
			}
			if ( logfile ) {
				FS_Write(line, strlen(line), logfile);
			}
		}
	}
}


/*
================
Com_DPrintf

A Com_Printf that only shows up if the "developer" cvar is set
================
*/
void QDECL Com_DPrintf( const char *fmt, ...) {
	va_list		argptr;
	char		msg[MAXPRINTMSG];

	if ( !com_developer || !com_developer->integer ) {
		return;			// don't confuse non-developers with techie stuff...
	}

	va_start (argptr,fmt);
	Q_vsnprintf (msg, sizeof(msg), fmt, argptr);
	va_end (argptr);

	Com_Printf ("%s", msg);
}

void Com_WriteCam ( const char *text )
{
	static	char	mapname[MAX_QPATH];
	// camerafile
	if ( !camerafile )
	{
		extern	cvar_t	*sv_mapname;

		//NOTE: always saves in working dir if using one...
		Com_sprintf( mapname, MAX_QPATH, "maps/%s_cam.map", sv_mapname->string );
		camerafile = FS_FOpenFileWrite( mapname );
	}

	if ( camerafile )
	{
		FS_Printf( camerafile, "%s", text );
	}

	Com_Printf( "%s\n", mapname );
}

void Com_FlushCamFile()
{
	if (!camerafile)
	{
		// nothing to flush, right?
		Com_Printf("No cam file available\n");
		return;
	}
	FS_ForceFlush(camerafile);
	FS_FCloseFile (camerafile);
	camerafile = 0;

	static	char	flushedMapname[MAX_QPATH];
	extern	cvar_t	*sv_mapname;
	Com_sprintf( flushedMapname, MAX_QPATH, "maps/%s_cam.map", sv_mapname->string );
	Com_Printf("flushed all cams to %s\n", flushedMapname);
}

/*
=============
Com_Error

Both client and server can use this, and it will
do the apropriate things.
=============
*/
void SG_Shutdown();
void NORETURN QDECL Com_Error( int code, const char *fmt, ... ) {
	va_list		argptr;
	static int	lastErrorTime;
	static int	errorCount;
	int			currentTime;

	// FND-64: Com_Error must only be invoked from the main thread (jobs are noexcept).
	assert( com_mainThreadId == std::thread::id{} || std::this_thread::get_id() == com_mainThreadId );

	if ( com_errorEntered ) {
		Sys_Error( "recursive error after: %s", com_errorMessage );
	}
	com_errorEntered = qtrue;

	// when we are running automated scripts, make sure we
	// know if anything failed
	if ( com_buildScript && com_buildScript->integer ) {
		code = ERR_FATAL;
	}

	// if we are getting a solid stream of ERR_DROP, do an ERR_FATAL
	currentTime = Sys_Milliseconds();
	if ( currentTime - lastErrorTime < 100 ) {
		if ( ++errorCount > 3 ) {
			code = ERR_FATAL;
		}
	} else {
		errorCount = 0;
	}
	lastErrorTime = currentTime;

	va_start (argptr,fmt);
	Q_vsnprintf (com_errorMessage, sizeof(com_errorMessage), fmt, argptr);
	va_end (argptr);

	if ( code != ERR_DISCONNECT ) {
		Cvar_Get("com_errorMessage", "", CVAR_ROM);	//give com_errorMessage a default so it won't come back to life after a resetDefaults
		Cvar_Set("com_errorMessage", com_errorMessage);
	}

	SG_Shutdown();	// close any file pointers
	if ( code == ERR_DISCONNECT || code == ERR_DROP ) {
		throw code;
	} else {
		SV_Shutdown (va("Server fatal crashed: %s\n", com_errorMessage));
		CL_Shutdown ();
	}

	Com_Shutdown ();

	Sys_Error ("%s", com_errorMessage);
}


/*
=============
Com_Quit_f

Both client and server can use this, and it will
do the apropriate things.
=============
*/
void NORETURN Com_Quit_f( void ) {
	// don't try to shutdown if we are in a recursive error
	if ( !com_errorEntered ) {
		SV_Shutdown ("Server quit\n");
		CL_Shutdown ();
		Com_Shutdown ();
		FS_Shutdown();
	}
	Sys_Quit ();
}



/*
============================================================================

COMMAND LINE FUNCTIONS

+ characters seperate the commandLine string into multiple console
command lines.

All of these are valid:

quake3 +set test blah +map test
quake3 set test blah+map test
quake3 set test blah + map test

============================================================================
*/

// One entry per "+command" on the command line. The number used to be 32, which
// is a 1999 number and small enough to reach by accident: the headless bench
// reaches it with an ordinary run, and what happens at the limit is worse than
// the limit itself - Com_ParseCommandLine simply returns, so the commands past
// it are silently dropped. That included the "+quit" at the end of the bench
// run, and the symptom was a stage that "hung" until its timeout killed it,
// with nothing anywhere saying why.
//
// Ninety-six because these are pointers into the command line the OS already
// gave us, so the array costs a page at most, and because anything that reaches
// ninety-six deserves the warning below rather than a bigger array.
#define	MAX_CONSOLE_LINES	96
int		com_numConsoleLines;
int		com_droppedConsoleLines;
char	*com_consoleLines[MAX_CONSOLE_LINES];

/*
==================
Com_ParseCommandLine

Break it up into multiple console lines
==================
*/
void Com_ParseCommandLine( char *commandLine ) {
	int inq = 0;
	com_consoleLines[0] = commandLine;
	com_numConsoleLines = 1;
	com_droppedConsoleLines = 0;

	while ( *commandLine ) {
		if (*commandLine == '"') {
			inq = !inq;
		}
		// look for a + separating character
		// if commandLine came from a file, we might have real line seperators
		if ( (*commandLine == '+' && !inq) || *commandLine == '\n'  || *commandLine == '\r' ) {
			if ( com_numConsoleLines == MAX_CONSOLE_LINES ) {
				// Keep counting rather than returning, so that the warning in
				// Com_AddStartupCommands can say how many were lost. There is
				// no console yet at this point in startup, which is why nothing
				// is printed here.
				com_droppedConsoleLines++;
				commandLine++;
				continue;
			}
			com_consoleLines[com_numConsoleLines] = commandLine + 1;
			com_numConsoleLines++;
			*commandLine = 0;
		}
		commandLine++;
	}
}


/*
===================
Com_SafeMode

Check for "safe" on the command line, which will
skip loading of config.cfg
===================
*/
qboolean Com_SafeMode( void ) {
	int		i;

	for ( i = 0 ; i < com_numConsoleLines ; i++ ) {
		Cmd_TokenizeString( com_consoleLines[i] );
		if ( !Q_stricmp( Cmd_Argv(0), "safe" )
			|| !Q_stricmp( Cmd_Argv(0), "cvar_restart" ) ) {
			com_consoleLines[i][0] = 0;
			return qtrue;
		}
	}
	return qfalse;
}


/*
===============
Com_StartupVariable

Searches for command line parameters that are set commands.
If match is not NULL, only that cvar will be looked for.
That is necessary because cddir and basedir need to be set
before the filesystem is started, but all other sets should
be after execing the config and default.
===============
*/
void Com_StartupVariable( const char *match ) {
	char	*s;

	for (int i=0 ; i < com_numConsoleLines ; i++) {
		Cmd_TokenizeString( com_consoleLines[i] );
		if ( strcmp( Cmd_Argv(0), "set" ) ) {
			continue;
		}

		s = Cmd_Argv(1);

		if(!match || !strcmp(s, match))
		{
			if((unsigned)Cvar_Flags(s) == CVAR_NONEXISTENT)
				Cvar_Get(s, Cmd_ArgsFrom(2), CVAR_USER_CREATED);
			else
				Cvar_Set2(s, Cmd_ArgsFrom(2), qfalse);
		}
	}
}


/*
=================
Com_AddStartupCommands

Adds command line parameters as script statements
Commands are seperated by + signs

Returns qtrue if any late commands were added, which
will keep the demoloop from immediately starting
=================
*/
qboolean Com_AddStartupCommands( void ) {
	int		i;
	qboolean	added;

	added = qfalse;

	if ( com_droppedConsoleLines ) {
		Com_Printf( S_COLOR_YELLOW "WARNING: the command line holds more than %i "
			"+commands; the last %i were dropped and will not run\n",
			MAX_CONSOLE_LINES, com_droppedConsoleLines );
	}

	// quote every token, so args with semicolons can work
	for (i=0 ; i < com_numConsoleLines ; i++) {
		if ( !com_consoleLines[i] || !com_consoleLines[i][0] ) {
			continue;
		}

		// set commands won't override menu startup
		if ( Q_stricmpn( com_consoleLines[i], "set", 3 ) ) {
			added = qtrue;
		}
		Cbuf_AddText( com_consoleLines[i] );
		Cbuf_AddText( "\n" );
	}

	return added;
}


//============================================================================


void Info_Print( const char *s ) {
	char	key[MAX_INFO_KEY];
	char	value[MAX_INFO_VALUE];
	char	*o;
	int		l;

	if ( !s )
		return;
	if (*s == '\\')
		s++;
	while (*s)
	{
		o = key;
		while (*s && *s != '\\')
		{
			if ( (size_t)(o - key) < sizeof(key) - 1 )
				*o++ = *s;
			s++;
		}

		l = (int)(o - key);
		if (l < 20)
		{
			memset (o, ' ', 20-l);
			key[20] = 0;
		}
		else
			*o = 0;
		Com_Printf ("%s", key);

		if (!*s)
		{
			Com_Printf ("MISSING VALUE\n");
			return;
		}

		o = value;
		s++;
		while (*s && *s != '\\')
		{
			if ( (size_t)(o - value) < sizeof(value) - 1 )
				*o++ = *s;
			s++;
		}
		*o = 0;

		if (*s)
			s++;
		Com_Printf ("%s\n", value);
	}
}

/*
============
Com_StringContains
============
*/
const char *Com_StringContains(const char *str1, const char *str2, int casesensitive) {
	int len, i, j;

	len = strlen(str1) - strlen(str2);
	for (i = 0; i <= len; i++, str1++) {
		for (j = 0; str2[j]; j++) {
			if (casesensitive) {
				if (str1[j] != str2[j]) {
					break;
				}
			}
			else {
				if (toupper(str1[j]) != toupper(str2[j])) {
					break;
				}
			}
		}
		if (!str2[j]) {
			return str1;
		}
	}
	return NULL;
}

/*
============
Com_Filter
============
*/
int Com_Filter(const char *filter, const char *name, int casesensitive) {
	char buf[MAX_TOKEN_CHARS];
	const char *ptr;
	int i, found;

	while(*filter) {
		if (*filter == '*') {
			filter++;
			for (i = 0; *filter; i++) {
				if (*filter == '*' || *filter == '?') break;
				buf[i] = *filter;
				filter++;
			}
			buf[i] = '\0';
			if (strlen(buf)) {
				ptr = Com_StringContains(name, buf, casesensitive);
				if (!ptr) return qfalse;
				name = ptr + strlen(buf);
			}
		}
		else if (*filter == '?') {
			filter++;
			name++;
		}
		else if (*filter == '[' && *(filter+1) == '[') {
			filter++;
		}
		else if (*filter == '[') {
			filter++;
			found = qfalse;
			while(*filter && !found) {
				if (*filter == ']' && *(filter+1) != ']') break;
				if (*(filter+1) == '-' && *(filter+2) && (*(filter+2) != ']' || *(filter+3) == ']')) {
					if (casesensitive) {
						if (*name >= *filter && *name <= *(filter+2)) found = qtrue;
					}
					else {
						if (toupper(*name) >= toupper(*filter) &&
							toupper(*name) <= toupper(*(filter+2))) found = qtrue;
					}
					filter += 3;
				}
				else {
					if (casesensitive) {
						if (*filter == *name) found = qtrue;
					}
					else {
						if (toupper(*filter) == toupper(*name)) found = qtrue;
					}
					filter++;
				}
			}
			if (!found) return qfalse;
			while(*filter) {
				if (*filter == ']' && *(filter+1) != ']') break;
				filter++;
			}
			filter++;
			name++;
		}
		else {
			if (casesensitive) {
				if (*filter != *name) return qfalse;
			}
			else {
				if (toupper(*filter) != toupper(*name)) return qfalse;
			}
			filter++;
			name++;
		}
	}
	return qtrue;
}

/*
============
Com_FilterPath
============
*/
int Com_FilterPath(const char *filter, const char *name, int casesensitive)
{
	int i;
	char new_filter[MAX_QPATH];
	char new_name[MAX_QPATH];

	for (i = 0; i < MAX_QPATH-1 && filter[i]; i++) {
		if ( filter[i] == '\\' || filter[i] == ':' ) {
			new_filter[i] = '/';
		}
		else {
			new_filter[i] = filter[i];
		}
	}
	new_filter[i] = '\0';
	for (i = 0; i < MAX_QPATH-1 && name[i]; i++) {
		if ( name[i] == '\\' || name[i] == ':' ) {
			new_name[i] = '/';
		}
		else {
			new_name[i] = name[i];
		}
	}
	new_name[i] = '\0';
	return Com_Filter(new_filter, new_name, casesensitive);
}



/*
=================
Com_InitHunkMemory
=================
*/
void Com_InitHunkMemory( void )
{
	Hunk_Clear();

//	Cmd_AddCommand( "meminfo", Z_Details_f );
}

// I'm leaving this in just in case we ever need to remember where's a good place to hook something like this in.
//
void Com_ShutdownHunkMemory(void)
{
}


/*
===================
Hunk_SetMark and Hunk_ClearToMark used to be here.

SetMark was empty. ClearToMark freed TAG_HUNKALLOC and TAG_HUNKMISCMODELS and
told nobody - no RE_HunkClear, no re.SVModelInit - which is the whole of the
sequence documented above RE_HunkClear, skipped. Nothing called it, so it never
fired; the next person to reach for a "clear the hunk" function would have found
the wrong one and got four crashes back. Removed rather than fixed: there is one
way to free the hunk and it is Hunk_Clear.
===================
*/



/*
=================
Hunk_Clear

The server calls this before shutting down or loading a new map
=================
*/
void Hunk_Clear( void )
{
	// Before the free, not after: the renderer keeps device objects whose only
	// bookkeeping is hunk-allocated, and once the hunk is gone nothing knows
	// they exist. See the note above RE_HunkClearBegin.
	if(re.RE_HunkClearBegin)
		re.RE_HunkClearBegin();

	Z_TagFree(TAG_HUNKALLOC);
	Z_TagFree(TAG_HUNKMISCMODELS);

extern void CIN_CloseAllVideos();
	CIN_CloseAllVideos();

	if(re.RE_HunkClear)
		re.RE_HunkClear();
}






/*
===================================================================

EVENTS AND JOURNALING

In addition to these events, .cfg files are also copied to the
journaled file
===================================================================
*/

#define	MAX_PUSHED_EVENTS	64
int			com_pushedEventsHead, com_pushedEventsTail;
sysEvent_t	com_pushedEvents[MAX_PUSHED_EVENTS];

/*
=================
Com_GetRealEvent
=================
*/
// THE TAPE - DET-03 / DET-10 (REPLAY-01).
//
// Everything the engine is told from outside arrives here: keys, mouse,
// console lines, and - in the empty event that ends every batch - the time.
// Frame length, sv.time, cls.realtime and the game's seed all grow from those
// times (docs/DF3/DF3-DET-03-Clock-Census.md), so writing down every event this
// returns, empty ones included, and handing the same ones back later replays
// the run.
//
// DET-10 upgrades the tape to journal.dfr (DF3R v2, see journal_tape.h): the
// header carries the build hash (GIT_TAG), game id, startup argv and world-CRC
// stride, so a tape from another build or game is refused loudly; and the
// stream interleaves tagged event records with periodic world CRC records
// (player, entities, config) verified on the matching server tick.

static qboolean Com_JournalWriteBytes( const void *buf, size_t len ) {
	if ( !len ) {
		return qtrue;
	}
	return ( FS_Write( buf, (int)len, com_journalFile ) == (int)len ) ? qtrue : qfalse;
}

static qboolean Com_JournalReadBytes( void *buf, size_t len ) {
	if ( !len ) {
		return qtrue;
	}
	return ( FS_Read( buf, (int)len, com_journalFile ) == (int)len ) ? qtrue : qfalse;
}

static qboolean Com_JournalWriteInts( fileHandle_t f, const int *v, int n ) {
	for ( int i = 0; i < n; i++ ) {
		const int le = LittleLong( v[i] );
		if ( FS_Write( &le, 4, f ) != 4 ) {
			return qfalse;
		}
	}
	return qtrue;
}

static qboolean Com_JournalReadInts( fileHandle_t f, int *v, int n ) {
	for ( int i = 0; i < n; i++ ) {
		int le;
		if ( FS_Read( &le, 4, f ) != 4 ) {
			return qfalse;
		}
		v[i] = LittleLong( le );
	}
	return qtrue;
}

static void Com_JournalReportSummary( void ) {
	if ( !com_journal || !com_journalFile ) {
		return;
	}
	if ( com_journal->integer == 1 ) {
		Com_Printf( "journal: %u world CRC sample(s) recorded\n", com_journalWorldChecks );
	} else if ( com_journal->integer == 2 ) {
		Com_Printf( "journal: %u world CRC sample(s) verified\n", com_journalWorldChecks );
	}
}

// The end of a tape is the end of the run: there is nothing left that happened.
static void NORETURN Com_JournalEnded( const char *what ) {
	Com_JournalReportSummary();
	Com_Printf( "journal: %s, the replay is over\n", what );
	Com_Quit_f();
}

sysEvent_t	Com_GetRealEvent( void ) {
	sysEvent_t	ev;

	if ( com_journal && com_journal->integer == 2 && com_journalFile ) {
		uint8_t tag = 0;
		if ( FS_Read( &tag, 1, com_journalFile ) != 1 ) {
			Com_JournalEnded( "the tape ended" );
		}
		if ( tag == df3::DF3_JREC_WORLD_CRC ) {
			df3::JournalWorldCrc rec;
			auto reader = []( void *p, size_t n ) -> bool { return Com_JournalReadBytes( p, n ) != qfalse; };
			if ( df3::ReadJournalWorldCrcPayload( reader, rec ) ) {
				Com_Error( ERR_FATAL,
					"journal: desync -- expected event record, found world CRC at tick %u (sv.time=%lld)",
					rec.tickIndex, (long long)rec.svTime );
			}
			Com_Error( ERR_FATAL, "journal: desync -- expected event record, found truncated world CRC" );
		}
		if ( tag != df3::DF3_JREC_EVENT ) {
			Com_Error( ERR_FATAL, "journal: corrupt record tag %u", (unsigned)tag );
		}
		uint64_t rawTime = 0;
		int v[4];
		auto reader = []( void *p, size_t n ) -> bool { return Com_JournalReadBytes( p, n ) != qfalse; };
		if ( !df3::detail::ReadU64LE( reader, rawTime )
			|| !Com_JournalReadInts( com_journalFile, v, 4 ) ) {
			Com_JournalEnded( "the tape ended" );
		}
		Com_Memset( &ev, 0, sizeof( ev ) );
		ev.evTime		= static_cast<int64_t>( rawTime );
		ev.evType		= (sysEventType_t)v[0];
		ev.evValue		= v[1];
		ev.evValue2		= v[2];
		ev.evPtrLength	= v[3];
		if ( ev.evType < SE_NONE || ev.evType >= SE_MAX || ev.evPtrLength < 0 || ev.evPtrLength > 0x10000 ) {
			Com_JournalEnded( "a record that is not one" );
		}
		if ( ev.evPtrLength ) {
			ev.evPtr = Z_Malloc( ev.evPtrLength, TAG_EVENT, qtrue );
			if ( FS_Read( ev.evPtr, ev.evPtrLength, com_journalFile ) != ev.evPtrLength ) {
				Com_JournalEnded( "the tape ended inside a record" );
			}
		}
		return ev;
	}

	// get an event from the system
	ev = Sys_GetEvent();

	if ( com_journal && com_journal->integer == 1 && com_journalFile ) {
		const uint8_t tag = df3::DF3_JREC_EVENT;
		const int v[4] = { (int)ev.evType, ev.evValue, ev.evValue2,
			ev.evPtr ? ev.evPtrLength : 0 };
		auto writer = []( const void *p, size_t n ) -> bool { return Com_JournalWriteBytes( p, n ) != qfalse; };
		if ( FS_Write( &tag, 1, com_journalFile ) != 1
			|| !df3::detail::WriteU64LE( writer, static_cast<uint64_t>( ev.evTime ) )
			|| !Com_JournalWriteInts( com_journalFile, v, 4 )
			|| ( v[3] && FS_Write( ev.evPtr, v[3], com_journalFile ) != v[3] ) ) {
			Com_Printf( S_COLOR_YELLOW "journal: could not write, recording stops here\n" );
			FS_FCloseFile( com_journalFile );
			com_journalFile = 0;
		}
	}

	return ev;
}

qboolean Com_JournalWorldHashActive( int *outStride ) {
	if ( !com_journal || !com_journalFile || com_journalActiveHashStride == 0 ) {
		return qfalse;
	}
	if ( com_journal->integer != 1 && com_journal->integer != 2 ) {
		return qfalse;
	}
	if ( outStride ) {
		*outStride = (int)com_journalActiveHashStride;
	}
	return qtrue;
}

void Com_JournalWorldHash( const char *mapName, int64_t svTime, unsigned int tickIndex,
	unsigned int crcPlayer, unsigned int crcEntities, unsigned int crcConfig ) {
	if ( !com_journal || !com_journalFile || com_journalActiveHashStride == 0 ) {
		return;
	}

	df3::JournalWorldCrc actual;
	actual.svTime = svTime;
	actual.tickIndex = tickIndex;
	actual.crcPlayer = crcPlayer;
	actual.crcEntities = crcEntities;
	actual.crcConfig = crcConfig;
	actual.crcTotal = df3::CombineWorldCrc( svTime, crcPlayer, crcEntities, crcConfig );

	if ( com_journal->integer == 1 ) {
		auto writer = []( const void *p, size_t n ) -> bool { return Com_JournalWriteBytes( p, n ) != qfalse; };
		if ( !df3::WriteJournalWorldCrcRecord( writer, actual ) ) {
			Com_Printf( S_COLOR_YELLOW "journal: could not write world CRC, recording stops here\n" );
			FS_FCloseFile( com_journalFile );
			com_journalFile = 0;
			return;
		}
		com_journalWorldChecks++;
		return;
	}

	if ( com_journal->integer == 2 ) {
		uint8_t tag = 0;
		if ( FS_Read( &tag, 1, com_journalFile ) != 1 ) {
			Com_Error( ERR_FATAL,
				"journal: tape ended before world CRC on map \"%s\" at tick %u (sv.time=%lld)",
				( mapName && mapName[0] ) ? mapName : "<none>", tickIndex, (long long)svTime );
		}
		if ( tag != df3::DF3_JREC_WORLD_CRC ) {
			Com_Error( ERR_FATAL,
				"journal: desync -- expected world CRC on map \"%s\" at tick %u (sv.time=%lld), found record tag %u",
				( mapName && mapName[0] ) ? mapName : "<none>", tickIndex, (long long)svTime, (unsigned)tag );
		}
		df3::JournalWorldCrc expected;
		auto reader = []( void *p, size_t n ) -> bool { return Com_JournalReadBytes( p, n ) != qfalse; };
		if ( !df3::ReadJournalWorldCrcPayload( reader, expected ) ) {
			Com_Error( ERR_FATAL,
				"journal: truncated world CRC record on map \"%s\" at tick %u (sv.time=%lld)",
				( mapName && mapName[0] ) ? mapName : "<none>", tickIndex, (long long)svTime );
		}
		std::string diff;
		if ( !df3::CompareJournalWorldCrc( expected, actual, mapName, diff ) ) {
			Com_Error( ERR_FATAL, "journal: %s", diff.c_str() );
		}
		com_journalWorldChecks++;
	}
}

/*
=================
Com_JournalSeed

The engine's seed is taken before there is an event to take it from, so it
goes on the tape by itself, first thing after the header.
=================
*/
int Com_JournalSeed( int seed ) {
	if ( !com_journal || !com_journalFile ) {
		return seed;
	}
	if ( com_journal->integer == 2 ) {
		int taped;
		if ( !Com_JournalReadInts( com_journalFile, &taped, 1 ) ) {
			Com_Error( ERR_FATAL, "journal: the tape has no seed" );
		}
		return taped;
	}
	if ( com_journal->integer == 1 ) {
		Com_JournalWriteInts( com_journalFile, &seed, 1 );
	}
	return seed;
}

/*
=================
Com_InitJournaling

journal 1 writes journal.dfr (header, seed, events and periodic world CRCs) and
journaldata.dat (every .cfg read, see FS_ReadFile) in the home folder; journal 2
reads them back instead of the system and the disk. Before Com_ExecuteCfg, so
the configs are on the tape.
=================
*/
static void Com_InitJournaling( void ) {
	com_journal = Cvar_Get( "journal", "0", CVAR_INIT,
		"1 records events, config reads and world CRCs to journal.dfr, 2 plays them back instead; command line only" );
	com_journalHashStride = Cvar_Get( "journal_hashStride", "20", CVAR_INIT,
		"server ticks between world CRC checkpoints written into journal.dfr (0 disables); command line only" );
	com_journalActiveHashStride = 0;
	com_journalWorldChecks = 0;
	if ( !com_journal->integer ) {
		return;
	}

	const std::string runningBuild = GIT_TAG;
	const std::string runningGame = Com_GameChosen() ? Com_GameId() : "";

	if ( com_journal->integer == 1 ) {
		com_journalFile = FS_FOpenFileWrite( "journal.dfr", qtrue );
		com_journalDataFile = FS_FOpenFileWrite( "journaldata.dat", qtrue );
		if ( !com_journalFile || !com_journalDataFile ) {
			Com_Error( ERR_FATAL, "journal: could not create journal.dfr or journaldata.dat" );
		}
		FS_ForceFlush( com_journalFile );
		FS_ForceFlush( com_journalDataFile );

		df3::JournalHeader hdr;
		hdr.version = df3::DF3_JOURNAL_VERSION;
		hdr.hashStride = ( com_journalHashStride->integer > 0 )
			? static_cast<uint32_t>( com_journalHashStride->integer ) : 0u;
		hdr.buildHash = runningBuild;
		hdr.gameId = runningGame;
		hdr.argv = com_startupCommandLine;

		auto writer = []( const void *p, size_t n ) -> bool { return Com_JournalWriteBytes( p, n ) != qfalse; };
		if ( !df3::WriteJournalHeader( writer, hdr ) ) {
			Com_Error( ERR_FATAL, "journal: failed to write journal.dfr header" );
		}
		com_journalActiveHashStride = hdr.hashStride;
		Com_Printf( "journal: recording to journal.dfr (build=%s, game=%s, hashStride=%u)\n",
			hdr.buildHash.c_str(), hdr.gameId.c_str(), hdr.hashStride );
	} else if ( com_journal->integer == 2 ) {
		FS_FOpenFileRead( "journal.dfr", &com_journalFile, qtrue );
		FS_FOpenFileRead( "journaldata.dat", &com_journalDataFile, qtrue );
		if ( !com_journalFile || !com_journalDataFile ) {
			Com_Error( ERR_FATAL, "journal: journal.dfr or journaldata.dat is missing" );
		}
		df3::JournalHeader hdr;
		std::string err;
		auto reader = []( void *p, size_t n ) -> bool { return Com_JournalReadBytes( p, n ) != qfalse; };
		if ( !df3::ReadJournalHeader( reader, hdr, err )
			|| !df3::ValidateJournalHeader( hdr, runningBuild, runningGame, err ) ) {
			Com_Error( ERR_FATAL, "journal: %s", err.c_str() );
		}
		com_journalActiveHashStride = hdr.hashStride;
		Com_Printf( "journal: playing back journal.dfr (build=%s, game=%s, hashStride=%u, argv=%s)\n",
			hdr.buildHash.c_str(), hdr.gameId.c_str(), hdr.hashStride, hdr.argv.c_str() );
	} else {
		Com_Printf( S_COLOR_YELLOW "journal: %i means nothing, left off\n", com_journal->integer );
	}
}

/*
=================
Com_PushEvent
=================
*/
void Com_PushEvent( sysEvent_t *event ) {
	sysEvent_t		*ev;
	static int		printedWarning;

	ev = &com_pushedEvents[ com_pushedEventsHead & (MAX_PUSHED_EVENTS-1) ];

	if ( com_pushedEventsHead - com_pushedEventsTail >= MAX_PUSHED_EVENTS ) {

		// don't print the warning constantly, or it can give time for more...
		if ( !printedWarning ) {
			printedWarning = qtrue;
			Com_Printf( "WARNING: Com_PushEvent overflow\n" );
		}

		if ( ev->evPtr ) {
			Z_Free( ev->evPtr );
		}
		com_pushedEventsTail++;
	} else {
		printedWarning = qfalse;
	}

	*ev = *event;
	com_pushedEventsHead++;
}

/*
=================
Com_GetEvent
=================
*/
sysEvent_t	Com_GetEvent( void ) {
	if ( com_pushedEventsHead > com_pushedEventsTail ) {
		com_pushedEventsTail++;
		return com_pushedEvents[ (com_pushedEventsTail-1) & (MAX_PUSHED_EVENTS-1) ];
	}
	return Com_GetRealEvent();
}

/*
=================
Com_RunAndTimeServerPacket
=================
*/
void Com_RunAndTimeServerPacket( netadr_t *evFrom, msg_t *buf ) {
	int		t1, t2, msec;

	t1 = 0;

	if ( com_speeds->integer ) {
		t1 = Sys_Milliseconds ();
	}

	SV_PacketEvent( *evFrom, buf );

	if ( com_speeds->integer ) {
		t2 = Sys_Milliseconds ();
		msec = t2 - t1;
		if ( com_speeds->integer == 3 ) {
			Com_Printf( "SV_PacketEvent time: %i\n", msec );
		}
	}
}

/*
=================
Com_EventLoop

Returns last event time
=================
*/
int64_t Com_EventLoop( void ) {
	sysEvent_t	ev;
	netadr_t	evFrom;
	byte		bufData[MAX_MSGLEN];
	msg_t		buf;

	MSG_Init( &buf, bufData, sizeof( bufData ) );

	while ( 1 ) {
		ev = Com_GetEvent();

		// if no more events are available
		if ( ev.evType == SE_NONE ) {
			// manually send packet events for the loopback channel
			while ( NET_GetLoopPacket( NS_CLIENT, &evFrom, &buf ) ) {
				CL_PacketEvent( evFrom, &buf );
			}

			while ( NET_GetLoopPacket( NS_SERVER, &evFrom, &buf ) ) {
				// if the server just shut down, flush the events
				if ( com_sv_running->integer ) {
					Com_RunAndTimeServerPacket( &evFrom, &buf );
				}
			}

			return ev.evTime;
		}


		switch ( ev.evType ) {
		default:
			Com_Error( ERR_FATAL, "Com_EventLoop: bad event type %i", ev.evType );
			break;
        case SE_NONE:
            break;
		case SE_KEY:
			CL_KeyEvent( ev.evValue, (qboolean)ev.evValue2, ev.evTime );
			break;
		case SE_CHAR:
			CL_CharEvent( ev.evValue );
			break;
		case SE_MOUSE:
			CL_MouseEvent( ev.evValue, ev.evValue2, ev.evTime );
			break;
		case SE_JOYSTICK_AXIS:
			CL_JoystickEvent( ev.evValue, ev.evValue2, ev.evTime );
			break;
		case SE_CONSOLE:
			Cbuf_AddText( (char *)ev.evPtr );
			Cbuf_AddText( "\n" );
			break;
		}

		// free any block data
		if ( ev.evPtr ) {
			Z_Free( ev.evPtr );
		}
	}
}

/*
================
Com_Milliseconds

Can be used for profiling, but will be journaled accurately
================
*/
int64_t Com_Microseconds (void) {
	sysEvent_t	ev;

	// get events and push them until we get a null event with the current time
	do {

		ev = Com_GetRealEvent();
		if ( ev.evType != SE_NONE ) {
			Com_PushEvent( &ev );
		}
	} while ( ev.evType != SE_NONE );

	return ev.evTime;
}

int Com_Milliseconds (void) {
	return DF3_UsToMs( Com_Microseconds() );
}

//============================================================================

/*
=============
Com_Error_f

Just throw a fatal error to
test error shutdown procedures
=============
*/
static void NORETURN Com_Error_f (void) {
	if ( Cmd_Argc() > 1 ) {
		Com_Error( ERR_DROP, "Testing drop error" );
	} else {
		Com_Error( ERR_FATAL, "Testing fatal error" );
	}
}

#if !defined(NDEBUG)
static void Com_TestThrow_f( void ) {
	const char *kind = ( Cmd_Argc() > 1 ) ? Cmd_Argv( 1 ) : "length_error";
	if ( !Q_stricmp( kind, "bad_alloc" ) ) {
		throw std::bad_alloc();
	}
	if ( !Q_stricmp( kind, "terminate" ) ) {
		std::terminate();
	}
	throw std::length_error( "ENG-08 test length_error" );
}
#endif


/*
=============
Com_Freeze_f

Just freeze in place for a given number of seconds to test
error recovery
=============
*/
static void Com_Freeze_f (void) {
	float	s;
	int64_t	start, now;

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "freeze <seconds>\n" );
		return;
	}
	s = Q_atof( Cmd_Argv(1) );

	start = Com_Microseconds();

	while ( 1 ) {
		now = Com_Microseconds();
		if ( (double)( now - start ) * 1e-6 > s ) {
			break;
		}
	}
}

/*
=================
Com_Crash_f

A way to force a bus error for development reasons
=================
*/
static void NORETURN Com_Crash_f( void ) {
	* ( volatile int * ) 0 = 0x12345678;
	/* that should crash already, but to reassure the compiler: */
	abort();
}

/*
==================
Com_ExecuteCfg
==================
*/

void Com_ExecuteCfg(void)
{
	// THE DEFAULT BINDINGS COME FROM THE TABLE IN cl_binds.cpp, and default.cfg
	// is not read at all any more. Owner's decision of 14 September: no looking
	// back at mods, no config versioning, the file goes.
	//
	// What it used to be: default.cfg, a text file inside a retail pak, exec'd
	// here before the user's config. AST-27 had already made it optional so a
	// folder with our own data and no twenty-year-old installation would start -
	// and it did start, with not one key bound to anything.
	//
	// The deeper reason is that the layout is a decision of this project and it
	// was living in data we do not ship. Settings never worked that way: a
	// cvar's default is written where the cvar is declared, and the user's
	// config is a sparse overlay of what he has touched. Bindings were the
	// exception only because Quake shipped them as text in 1996, so that a
	// modder could change the layout without a compiler.
	//
	// The order below is unchanged and still matters: this puts the table's
	// keys on, and the user's config - which begins with unbindall and then
	// lists everything - runs next and wins entire.
	UI_BindApplyDefaults();

	if(!Com_SafeMode())
	{
		// skip the q3config.cfg and autoexec.cfg if "safe" is on the command line
		Cbuf_ExecuteText(EXEC_NOW, va( "exec %s\n", DF3_CONFIG_NAME ) );
		Cbuf_Execute();
		Cbuf_ExecuteText(EXEC_NOW, "exec autoexec.cfg\n");
		Cbuf_Execute();
	}
}

/*
=================
Com_ErrorString
Error string for the given error code (from Com_Error).
=================
*/
static const char *Com_ErrorString ( int code )
{
	switch ( code )
	{
		case ERR_DISCONNECT:
			return "DISCONNECTED";

		case ERR_DROP:
			return "DROPPED";

		default:
			return "UNKNOWN";
	}
}

/*
=================
Com_CatchError
Handles freeing up of resources when Com_Error is called.
=================
*/
void SG_WipeSavegame(const char *name);	// pretty sucky, but that's how SoF did it...<g>
static void Com_CatchError ( int code )
{
	COM_ParseInit();

	if ( code == ERR_DISCONNECT ) {
		SV_Shutdown( "Server disconnected" );
		CL_Disconnect( );
		CL_FlushMemory(  );
		com_errorEntered = qfalse;
	} else if ( code == ERR_DROP ) {
		// If loading/saving caused the crash/error - delete the temp file
		SG_WipeSavegame("current");	// delete file

		Com_Printf ("********************\n"
					"ERROR: %s\n"
					"********************\n", com_errorMessage);
		SV_Shutdown (va("Server crashed: %s\n",  com_errorMessage));
		CL_Disconnect( );
		CL_FlushMemory( );
		com_errorEntered = qfalse;
	}
}

static void Com_HandleFrameException( const char *what ) {
	static int lastExceptionTime = 0;
	static int exceptionCount = 0;
	const int currentTime = Sys_Milliseconds();
	const char *msg = ( what && what[0] ) ? what : "unknown C++ exception";

	if ( currentTime - lastExceptionTime < 100 ) {
		if ( ++exceptionCount > 3 ) {
			Sys_Error( "Repeated unhandled C++ exception: %s", msg );
		}
	} else {
		exceptionCount = 0;
	}
	lastExceptionTime = currentTime;

	Com_sprintf( com_errorMessage, sizeof( com_errorMessage ),
		"Unhandled C++ exception: %s", msg );

	if ( com_buildScript && com_buildScript->integer ) {
		SG_Shutdown();
		SV_Shutdown( va( "Server fatal crashed: %s\n", com_errorMessage ) );
		CL_Shutdown();
		Com_Shutdown();
		Sys_Error( "%s", com_errorMessage );
	}

	Cvar_Get( "com_errorMessage", "", CVAR_ROM );
	Cvar_Set( "com_errorMessage", com_errorMessage );
	SG_Shutdown();
	Com_CatchError( ERR_DROP );
	Com_Printf( "%s\n", Com_ErrorString( ERR_DROP ) );
}

/*
=================
Com_Init
=================
*/
void Com_Init( char *commandLine ) {
	char	*s;

	com_mainThreadId = std::this_thread::get_id();
	COM_ParseInit();
	DF3_InstallTerminateHandler();

	Com_Printf( "%s %s %s\n", JK_VERSION, PLATFORM_STRING, SOURCE_DATE );

	try {
		Com_InitZoneMemory();
		Cvar_Init ();

		// Save the unmutated command line before Com_ParseCommandLine splits
		// '+' delimiters with NUL bytes, so journal.dfr can record argv intact.
		com_startupCommandLine = commandLine ? commandLine : "";

		// prepare enough of the subsystems to handle
		// cvar and command buffer management
		Com_ParseCommandLine( commandLine );

		//Swap_Init ();
		Cbuf_Init ();

		// override anything from the config files with command line args
		Com_StartupVariable( NULL );

		Com_InitZoneMemoryVars();
		Cmd_Init ();

		// done early so bind command exists
		CL_InitKeyCommands();

		com_homepath = Cvar_Get("com_homepath", "", CVAR_INIT,
		"the folder name under user/ that saves, config and logs go in; empty means the game id" );

		// FMT-10 / UI-20: game directory id under data/<id>/ and user/<id>/.
		// Empty when not specified on the command line so the engine can
		// auto-enter a sole discovered game or open the in-engine game picker.
		com_game = Cvar_Get( "com_game", "",
			CVAR_INIT, "Active game directory id under data/<id>/ (set via +set com_game <id> or game picker)." );

		const qboolean explicitGame = ( com_game->string && com_game->string[0] ) ? qtrue : qfalse;
		if ( explicitGame ) {
			char canonId[DF3_GAME_ID_MAX];
			if ( !Com_NormalizeGameId( com_game->string, canonId, sizeof( canonId ) ) ) {
				Com_Error( ERR_FATAL, "com_game \"%s\" is not a valid game directory id.", com_game->string );
			}
			if ( strcmp( com_game->string, canonId ) != 0 ) {
				Cvar_Set2( "com_game", canonId, qtrue );
			}
			Com_SetGameId( canonId );
		} else {
			Com_ClearGameId();
		}

		// Init network before filesystem
		NET_Init();

		FS_InitFilesystem ();	//uses z_malloc

		if ( !Com_GameChosen() ) {
			df3DiscoveredGame_t discovered[16];
			const int found = Com_ListDiscoveredGames( discovered, 16 );
			if ( found == 1 ) {
				Cvar_Set2( "com_game", discovered[0].id, qtrue );
				Com_SetGameId( discovered[0].id );
				FS_Restart( qfalse );
			} else if ( Com_HasMapStartupCommand() ) {
				const std::string avail = Com_FormatDiscoveredGames();
				Com_Error( ERR_FATAL,
					"Cannot load a map without a selected game (%d game(s) discovered under data/: %s).\n"
					"Pass +set com_game <id> on the command line.",
					found, avail.c_str() );
			} else {
				DF3_GameDesc_Reset();
				Com_SetWindowTitle( "DF3" );
				Com_Printf( "game: picker mode (%d game(s) discovered under data/: %s)\n",
					found, Com_FormatDiscoveredGames().c_str() );
			}
		}

		if ( Com_GameChosen() ) {
			std::string err;
			if ( !Com_LoadActiveGameDesc( Com_GameId(), err ) ) {
				Com_Error( ERR_FATAL, "%s", err.c_str() );
			}
			Com_Printf( "game: %s (%s)\n", Com_WindowTitle(), Com_GameId() );
		}

		// Verify every file listed in assets/manifest.def is present (AST-18).
		Com_ReportShippedData();

		Com_InitJournaling();

		if ( Com_GameChosen() ) {
			Com_ExecuteCfg();
		}

		// override anything from the config files with command line args
		Com_StartupVariable( NULL );

		// allocate the stack based hunk allocator
		Com_InitHunkMemory();

		// if any archived cvars are modified after this, we will trigger a writing
		// of the config file
		cvar_modifiedFlags &= ~CVAR_ARCHIVE;

		//
		// init commands and vars
		//
		Cmd_AddCommand ("quit", Com_Quit_f);
		Cmd_AddCommand ("writeconfig", Com_WriteConfig_f );
		Cmd_AddCommand ("game", Com_Game_f );

		// The frame profile: com_profile, profiledump, profileclear.
		//
		// Here rather than in the renderer, and that is the whole reason it lives
		// in qcommon at all. The two things this project most wants to time - the
		// skinning of a character, and the SECOND skinning of the same character on
		// every collision trace - are in src/render/ghoul2, which is neither the engine
		// nor the renderer. A profiler owned by the renderer could not see the one
		// measurement the audit calls the most undervalued node in the frame.
		Prof_Init();

		com_developer = Cvar_Get ("developer", "0", CVAR_TEMP,
		"print what the engine is doing as it does it, and let developer-only commands run" );
		// On, and flushed after every line, which is what the 2 means.
		//
		// The default was off, so the only record of a run was whatever the
		// player thought to type condump into before the window went away - and
		// a crash takes the console with it, which is precisely the run whose
		// record is worth having. Asking somebody to reproduce a crash with
		// logging switched on is asking them to have it happen twice.
		//
		// Flushed rather than buffered because a buffered log of a crash ends
		// several hundred lines before the crash. The cost is one fflush per
		// printed line, against a game that is doing rather more than that per
		// frame. Turn it off with +set logfile 0.
		com_logfile = Cvar_Get ("logfile", "2", CVAR_TEMP,
		"0 off, 1 write the console to qconsole.log, 2 the same and flush after every line" );
		com_speedslog = Cvar_Get ("speedslog", "0", CVAR_TEMP,
		"write the com_speeds numbers to a file as well as to the console" );

		// Registered here so it turns up in the cvar list; Sys_ErrorDialog reads
		// it as a string, because it has to work before this line runs. Set it
		// to 0 for anything unattended: a modal error box with nobody there is
		// a hang.
		Cvar_Get ("com_errorDialog", "1", CVAR_ARCHIVE,
		"put a dialog box on screen when the engine stops with an error" );

		com_timescale = Cvar_Get ("timescale", "1", CVAR_CHEAT );
		com_fixedtime = Cvar_Get ("fixedtime", "0", CVAR_CHEAT,
		"run every frame as though exactly this many milliseconds had passed, which makes a run repeatable" );
		Cvar_Get ("dev_capture", "0", 0,
		"allow dev_screenshot() calls in .dfscript when devMode is active" );

		// THE ENGINE'S DICE, AND WHERE THEY START - DET-01.
		//
		// Q_flrand and Q_irand run off one generator per module, and the
		// engine's copy of it has been starting at the same literal since 1999
		// because Rand_Init existed and NOTHING CALLED IT. Every run of the
		// engine drew the same numbers in the same order, which nobody noticed
		// because what they decide is a spark's angle and a fog's tint.
		//
		// The reason to fix it is not the sparks. It is that "run it again the
		// same way" has to be possible before anything can be replayed, and
		// that needs a seed you can see and set, not one you cannot reach.
		//
		// Zero means the clock, which is what a player should get. Anything
		// else is the seed, and the number is printed either way, so a run that
		// went wrong can be repeated from its own log.
		com_randomSeed = Cvar_Get ("com_randomSeed", "0", CVAR_INIT,
		"the seed the engine's random numbers start from; 0 takes it from the clock" );
		{
			// Sys_Milliseconds and not Com_Milliseconds: the latter pumps the
			// event loop to get its answer, and this runs long before there is
			// one to pump.
			int seed = com_randomSeed->integer;
			if ( !seed ) {
				seed = Sys_Milliseconds();
			}
			seed = Com_JournalSeed( seed );	// a replay starts where the recording did
			Rand_Init( seed );
			Com_Printf( "random seed %i\n", seed );
		}
		com_showtrace = Cvar_Get ("com_showtrace", "0", CVAR_CHEAT,
		"print how many collision traces each frame ran" );
		com_speeds = Cvar_Get ("com_speeds", "0", 0,
		"print how long each part of the frame took" );

#ifdef G2_PERFORMANCE_ANALYSIS
		com_G2Report = Cvar_Get("com_G2Report", "0", 0,
		"print what the Ghoul2 model system is holding" );
#endif

		cl_paused	   = Cvar_Get ("cl_paused", "0", CVAR_ROM);
		sv_paused	   = Cvar_Get ("sv_paused", "0", CVAR_ROM,
		"written by the engine: 1 while the server is paused" );
		com_sv_running = Cvar_Get ("sv_running", "0", CVAR_ROM,
		"written by the engine: 1 while a server is up in this process" );
		com_cl_running = Cvar_Get ("cl_running", "0", CVAR_ROM,
		"written by the engine: 1 while a client is up in this process" );
		com_skippingcin = Cvar_Get ("skippingCinematic", "0", CVAR_ROM,
		"written by the engine: 1 while a cutscene is being skipped" );
		com_buildScript = Cvar_Get( "com_buildScript", "0", 0,
		"1 touches every asset a map needs so a build script can find them; 2 also loads every language" );

		com_affinity = Cvar_Get( "com_affinity", "0", CVAR_ARCHIVE_ND,
		"which processor cores the engine asks to run on, as a bit mask; 0 leaves the choice to the system" );
		com_busyWait = Cvar_Get( "com_busyWait", "0", CVAR_ARCHIVE_ND,
		"spin instead of sleeping between frames, which costs a core and shaves a millisecond off latency" );

		com_bootlogo = Cvar_Get( "com_bootlogo", "1", CVAR_ARCHIVE_ND,
		"play the logo movies at startup" );

		com_timestamps = Cvar_Get( "com_timestamps", "1", CVAR_ARCHIVE_ND,
		"put the time in front of every line written to the console log" );

		if ( com_developer && com_developer->integer ) {
			Cmd_AddCommand ("error", Com_Error_f);
			Cmd_AddCommand ("crash", Com_Crash_f );
			Cmd_AddCommand ("freeze", Com_Freeze_f);
#if !defined(NDEBUG)
			Cmd_AddCommand ("test_throw", Com_TestThrow_f);
#endif
		}

		com_version = Cvar_Get ("version", JK_VERSION " " PLATFORM_STRING " " SOURCE_DATE, CVAR_ROM | CVAR_SERVERINFO );

		// Native .def string table (text/<lang>/*.def), shared by all games.
		SE_Init();

		Sys_Init();	// this also detects CPU type, so I can now do this CPU check below...

		Sys_SetProcessorAffinity();

		Netchan_Init( Com_Milliseconds() & 0xffff );	// pick a port value that should be nice and random
//	VM_Init();
		SV_Init();

		CL_Init();

		// set com_frameTime so that if a map is started on the
		// command line it will still be able to count on com_frameTime
		// being random enough for a serverid
		com_frameTime = Com_Microseconds();

		// add + commands from command line
		if ( !Com_AddStartupCommands() ) {
			// if the user didn't give any commands, run default action
			if ( Com_GameChosen() && com_bootlogo->integer )
			{
				Cbuf_AddText ("cinematic openinglogos\n");
			}
		}
		CL_StartHunkUsers();
		com_fullyInitialized = qtrue;

		// Last, and where a person looks. Everything above this line can fail
		// in ways that a missing file explains, so the list of missing files
		// belongs under them rather than scrolled off above.
		// Shipped assets were already verified in Com_Init before CL_Init (AST-18).

		Com_Printf ("--- Common Initialization Complete ---\n");

//HACKERY FOR THE DEUTSCH
		//if ( (Cvar_VariableIntegerValue("ui_iscensored") == 1) 	//if this was on before, set it again so it gets its flags
		//	)
		//{
		//	Cvar_Get( "ui_iscensored",   "1", CVAR_ARCHIVE|CVAR_ROM|CVAR_INIT|CVAR_CHEAT|CVAR_NORESTART);
		//	Cvar_Set( "ui_iscensored",   "1");	//just in case it was archived
		//	// NOTE : I also create this in UI_Init()
		//	Cvar_Get( "g_dismemberment", "0", CVAR_ARCHIVE|CVAR_ROM|CVAR_INIT|CVAR_CHEAT);
		//	Cvar_Set( "g_dismemberment", "0");	//just in case it was archived
		//}
	}
	catch ( int code )
	{
		Com_CatchError (code);
		Sys_Error ("Error during initialization %s", Com_ErrorString (code));
	}
	catch ( const std::exception &e )
	{
		const char *msg = e.what();
		Sys_Error ("Unhandled C++ exception during initialization: %s",
			( msg && msg[0] ) ? msg : "std::exception");
	}
	catch ( ... )
	{
		Sys_Error ("Unhandled unknown C++ exception during initialization");
	}
}

//==================================================================

/*
THE SETTINGS ARE WRITTEN BESIDE THE OLD ONES AND THEN MOVED OVER - CFG-01.

FS_FOpenFileWrite truncates. That means the instant this function is entered the
player's entire configuration - every archived cvar and every key binding - has
already been destroyed, and it exists again only once the last byte is written.
Anything in between leaves nothing: this runs on the way out of the process,
which is exactly when a machine gets shut down, a driver takes the process with
it, or somebody closes the window twice.

The cost of doing it properly is one temporary name and one rename, both of
which the filesystem has had all along. A rename over an existing file is atomic
on every platform this builds for, so the old settings survive until the new
ones are complete, and a run that dies half way through loses the write rather
than the settings.

The header line says what the file is rather than telling the reader not to
touch it. People do edit these by hand - that is what a text file in a home
directory is for - and "do not modify" was inherited from a decade before the
engine had a console that could set anything.
*/
void Com_WriteConfigToFile( const char *filename ) {
	fileHandle_t	f;
	char			temp[MAX_QPATH];

	Com_sprintf( temp, sizeof( temp ), "%s.new", filename );

	f = FS_FOpenFileWrite( temp );
	if ( !f ) {
		Com_Printf ("Couldn't write %s.\n", temp );
		return;
	}

	FS_Printf (f, "// written by DF3 when it exits - edit it while the game is not running\n");
	Key_WriteBindings (f);
	Cvar_WriteVariables (f);
	if ( !FS_FCloseFileSync( f, qtrue ) ) {
		Com_Printf( "WARNING: Com_WriteConfigToFile: failed writing %s; keeping previous %s\n", temp, filename );
		FS_HomeRemove( temp );
		return;
	}

	FS_Rename( temp, filename );
}


/*
===============
Com_WriteConfiguration

Writes key bindings and archived cvars to config file if modified
===============
*/
void Com_WriteConfiguration( void ) {
	// if we are quiting without fully initializing or before picking a game,
	// make sure we don't write out anything
	if ( !com_fullyInitialized || !Com_GameChosen() ) {
		return;
	}

	if ( !(cvar_modifiedFlags & CVAR_ARCHIVE ) ) {
		return;
	}
	cvar_modifiedFlags &= ~CVAR_ARCHIVE;

	Com_WriteConfigToFile( DF3_CONFIG_NAME );
}


/*
===============
Com_WriteConfig_f

Write the config file to a specific name
===============
*/
void Com_WriteConfig_f( void ) {
	char	filename[MAX_QPATH];

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "Usage: writeconfig <filename>\n" );
		return;
	}

	Q_strncpyz( filename, Cmd_Argv(1), sizeof( filename ) );
	COM_DefaultExtension( filename, sizeof( filename ), ".cfg" );

	if(!COM_CompareExtension(filename, ".cfg"))
	{
		Com_Printf( "Com_WriteConfig_f: Only the \".cfg\" extension is supported by this command!\n" );
		return;
	}

	if(!FS_FilenameCompare(filename, "mpdefault.cfg") || !FS_FilenameCompare(filename, "default.cfg"))
	{
		Com_Printf( S_COLOR_YELLOW "Com_WriteConfig_f: The filename \"%s\" is reserved! Please choose another name.\n", filename );
		return;
	}

	Com_Printf( "Writing %s.\n", filename );
	Com_WriteConfigToFile( filename );
}

/*
================
Com_ModifyMsec
================
*/


int64_t Com_ModifyUsec( int64_t usec )
{
	int64_t	clampTime;

	//
	// modify time for debugging values
	//
	if ( com_fixedtime->integer )
	{
		usec = static_cast<int64_t>( com_fixedtime->integer ) * DF3_USEC_PER_MSEC;
	}
	else
	{
		if ( com_maxfps && com_maxfps->integer < 0 )
		{
			// Bench no-sleep mode (com_maxfps < 0) runs frames back-to-back in
			// sub-millisecond wall time; advance a standard 30 Hz game tick when
			// fixedtime is not explicitly pinning the step.
			usec = 33LL * DF3_USEC_PER_MSEC;
		}
		if ( com_timescale->value )
		{
			const double scaled = static_cast<double>( usec ) * static_cast<double>( com_timescale->value );
			usec = static_cast<int64_t>( std::floor( scaled ) );
		}
	}

	// don't let it scale below 1 usec
	if ( usec < 1 )
	{
		usec = 1;
	}

	if ( com_skippingcin->integer ) {
		// we're skipping ahead so let it go a bit faster
		clampTime = 500LL * DF3_USEC_PER_MSEC;
	} else {
		// for local single player gaming
		// we may want to clamp the time to prevent players from
		// flying off edges when something hitches.
		clampTime = 200LL * DF3_USEC_PER_MSEC;
	}

	if ( usec > clampTime ) {
		usec = clampTime;
	}

	return usec;
}

/*
=================
Com_TimeVal
=================
*/

int64_t Com_TimeVal( int64_t minUsec )
{
	int64_t timeVal = Sys_Microseconds() - com_frameTime;

	if ( timeVal >= minUsec )
		timeVal = 0;
	else
		timeVal = minUsec - timeVal;

	return timeVal;
}

/*
=================
Com_Frame
=================
*/
static vec3_t corg;
static vec3_t cangles;
static bool com_resetFrameTiming = false;

void Com_ResetFrameTiming( void ) {
	com_resetFrameTiming = true;
}

void Com_CloseLogfiles( void ) {
	if ( logfile ) {
		FS_FCloseFile( logfile );
		logfile = 0;
	}
	if ( speedslog ) {
		FS_FCloseFile( speedslog );
		speedslog = 0;
	}
}
static bool bComma;
void Com_SetOrgAngles(vec3_t org,vec3_t angles)
{
	VectorCopy(org,corg);
	VectorCopy(angles,cangles);
}

#ifdef G2_PERFORMANCE_ANALYSIS
void G2Time_ResetTimers(void);
void G2Time_ReportTimers(void);
#endif

/*
==============================================================================

WHERE A MAP LOAD SPENT ITS TIME

Loading a level is the longest thing the engine does with the player watching,
and until now the only number anybody had for it was the whole of it. That is
enough to know a load is slow and not enough to do anything about it: reading
the collision tree, registering every image and model, starting the gamecode
and settling the first frames are four different problems with four different
fixes, and a single figure hides which one is the expensive one.

It is also the number the whole question of loading screens turns on - whether
two halves of a level can be joined, whether the next map can be read while the
player is still walking around this one. Choosing between those without knowing
where the seconds go is guessing.

Deliberately coarse: half a dozen phases, named after what they are rather than
after the function that happens to bracket them. A profiler gives more and is
not here when a player says "it takes ages on my machine".

==============================================================================
*/

#define	MAX_LOAD_PHASES	16

typedef struct {
	const char	*name;
	int			startMsec;
} loadPhase_t;

static loadPhase_t	com_loadPhases[MAX_LOAD_PHASES];
static int			com_numLoadPhases = 0;
static int			com_loadStartMsec = 0;

/*
=================
Com_LoadPhaseBegin

Start a fresh table. Called once, where the load begins.
=================
*/
void Com_LoadPhaseBegin( void )
{
	com_numLoadPhases = 0;
	com_loadStartMsec = Sys_Milliseconds();
}

/*
=================
Com_LoadPhase

The phase that was running has just ended and this one begins.

The name is not copied. Every caller passes a literal, and a phase table that
owned its strings would need to be freed on a path that already has enough
ways to go wrong.
=================
*/
void Com_LoadPhase( const char *name )
{
	if ( !com_loadStartMsec || com_numLoadPhases >= MAX_LOAD_PHASES ) {
		return;
	}
	com_loadPhases[com_numLoadPhases].name = name;
	com_loadPhases[com_numLoadPhases].startMsec = Sys_Milliseconds();
	com_numLoadPhases++;
}

/*
=================
Com_LoadPhaseReport

The table, and the total, and the difference between them.

The unaccounted line is the point of printing the total separately: phases that
do not add up to the whole are phases with a gap in them, and a gap is exactly
the thing this is for finding. Without it a table of six plausible numbers looks
complete whether or not it is.
=================
*/
void Com_LoadPhaseReport( void )
{
	int	i, now, end;

	if ( !com_loadStartMsec || !com_numLoadPhases ) {
		return;
	}

	now = Sys_Milliseconds();
	Com_Printf( "----- where the load went -----\n" );
	for ( i = 0; i < com_numLoadPhases; i++ ) {
		end = ( i + 1 < com_numLoadPhases )
			? com_loadPhases[i + 1].startMsec : now;
		Com_Printf( "load phase %5i ms  %s\n",
			end - com_loadPhases[i].startMsec, com_loadPhases[i].name );
	}
	Com_Printf( "load total %5i ms, %i ms before the first phase\n",
		now - com_loadStartMsec,
		com_loadPhases[0].startMsec - com_loadStartMsec );

	com_loadStartMsec = 0;
	com_numLoadPhases = 0;
}

/*
=================
Com_ReportShippedData

What the build ships under base/, and how much of it arrived.

THE DEFECT THIS EXISTS FOR was not in any program. The build produces five
separate things under base/ - shaders.pak, fonts/, rml/, shaders/ and
textures/ - and the instructions for assembling a playable folder listed two of
them. So three never reached the install: the interface documents, our
materials and our pictures. Nothing complained, because an engine cannot miss
what it was never told to expect. A sky we had shipped for kejim was simply not
there, the fonts were not there, and from inside the game every one of those
looked like a rendering bug rather than a missing file.

The build now writes down what it produced (tools/package/manifest.py) and this
reads that list back and opens every file on it. The manifest is part of the
payload like everything else in it, which makes the check self-detecting: if
the manifest itself did not arrive then none of our data did, and that is what
this says.

It reports rather than refuses, and deliberately. Every one of these is
survivable - the engine runs with no interface documents, draws with no
materials of ours and starts with no pictures of ours - and an engine that
refuses to start over a missing decoration is worse than one that says what is
missing. shaders.pak is the exception and it already fails hard on its own, in
the renderer, where the failure means something.

Retail archives are not listed and not checked here. They are not ours, and
without them the engine already fails early and clearly.
=================
*/
void Com_ReportShippedData( void )
{
	union {
		char	*c;
		void	*v;
	}			manifest;
	long		size;
	const char	*line;
	char		name[MAX_QPATH];
	int			found = 0, missing = 0;
	int			i;

	size = FS_ReadFile( "manifest.def", &manifest.v );
	if ( manifest.c == NULL || size <= 0 ) {
		Com_Printf( S_COLOR_YELLOW "assets/manifest.def is missing, so none of the "
			"data this build produces reached this install.\n" );
		Com_Printf( S_COLOR_YELLOW "  Copy the whole of build/assets beside the "
			"executable, not parts of it - see tools/package/assemble.py.\n" );
		return;
	}

	// The first pass counts and the second names, so that an install with
	// everything in place costs one line rather than twenty.
	line = manifest.c;
	while ( *line ) {
		fileHandle_t	handle = 0;

		for ( i = 0; *line && *line != '\n' && *line != '\r'; line++ ) {
			if ( i < (int)sizeof( name ) - 1 ) {
				name[i++] = *line;
			}
		}
		name[i] = '\0';

		while ( *line == '\n' || *line == '\r' ) {
			line++;
		}

		if ( !name[0] ) {
			continue;
		}

		if ( FS_FOpenFileRead( name, &handle, qfalse ) > 0 ) {
			FS_FCloseFile( handle );
			found++;
			continue;
		}

		if ( handle ) {
			FS_FCloseFile( handle );
		}

		if ( !missing ) {
			Com_Printf( S_COLOR_YELLOW "----- data this build produced and this "
				"install does not have -----\n" );
		}
		missing++;
		Com_Printf( S_COLOR_YELLOW "  missing  %s\n", name );
	}

	FS_FreeFile( manifest.v );

	if ( missing ) {
		Com_Printf( S_COLOR_YELLOW "%i of %i file(s) we ship are not here. Copy the "
			"whole of build/assets beside the executable\n", missing, found + missing );
		Com_Printf( S_COLOR_YELLOW "  - see tools/package/assemble.py, which does "
			"exactly that in one command.\n" );
		Com_Error( ERR_FATAL,
			"Incomplete installation: %i of %i required engine asset file(s) listed in "
			"assets/manifest.def are missing (see the 'missing' list above).",
			missing, found + missing );
	} else {
		Com_Printf( "all %i file(s) this build ships under assets are in place\n", found );
	}
}

void Com_Frame( void ) {
	try
	{
		int		timeBeforeFirstEvents = 0, timeBeforeServer = 0, timeBeforeEvents = 0, timeBeforeClient = 0, timeAfter = 0;
		int64_t	usec, minUsec;
		int64_t	timeVal;
		static int64_t	lastTime = 0, bias = 0;

		// write config file if anything changed
		Com_WriteConfiguration();

		//
		// main event loop
		//
		if ( com_speeds->integer ) {
			timeBeforeFirstEvents = Sys_Milliseconds ();
		}

		// In fixedtime / bench no-sleep mode (com_maxfps < 0, or fixedtime > 0
		// with com_maxfps <= 0), skip the frame-rate limiter sleep so headless
		// runs do not burn wall-clock time waiting between ticks.
		const bool benchNoSleep = ( com_maxfps->integer < 0 )
			|| ( com_fixedtime->integer > 0 && com_maxfps->integer <= 0 );

		if ( benchNoSleep ) {
			bias = 0;
		} else {
			if ( com_resetFrameTiming ) {
				bias = 0;
			}
			// Figure out how much time we have
			if(com_minimized->integer && com_maxfpsMinimized->integer > 0)
				minUsec = DF3_USEC_PER_SEC / com_maxfpsMinimized->integer;
			else if(com_unfocused->integer && com_maxfpsUnfocused->integer > 0)
				minUsec = DF3_USEC_PER_SEC / com_maxfpsUnfocused->integer;
			else if(com_maxfps->integer > 0)
				minUsec = DF3_USEC_PER_SEC / com_maxfps->integer;
			else
				minUsec = DF3_USEC_PER_MSEC;

			timeVal = com_frameTime - lastTime;
			bias += timeVal - minUsec;

			if (bias > minUsec)
				bias = minUsec;

			// Adjust minUsec if previous frame took too long to render so
			// that framerate is stable at the requested value.
			minUsec -= bias;

			timeVal = Com_TimeVal(minUsec);
			do {
				// Busy sleep the last millisecond for better timeout precision
				if(com_busyWait->integer || timeVal < DF3_USEC_PER_MSEC)
					Sys_Sleep(0);
				else
					Sys_Sleep((int)((timeVal - DF3_USEC_PER_MSEC) / DF3_USEC_PER_MSEC));
			} while( (timeVal = Com_TimeVal(minUsec)) != 0 );
		}

		// THE FRAME STARTS HERE AND NOT AT THE TOP OF THIS FUNCTION.
		//
		// Everything above is the frame-rate limiter sleeping off whatever time
		// the last frame did not use. Counting it would make every frame read as
		// exactly one over com_maxfps, and the neighbouring tree has already
		// published that table by accident: a p50 of 16.661 ms that turned out
		// to be the schedule rather than the price, with the engine's own work
		// making up 1.4% of it. A profile that reports the sleep is a profile
		// that says the engine is at its frame cap on every machine ever built.
		Prof_BeginFrame();
		Prof_Enter( JP_FRAME );

		// Who owns the pointer, decided once and BEFORE the input layer asks.
		//
		// IN_Frame reads cls.cursorActive to decide whether to let the device go
		// while a map loads in a window, so the answer has to be current when it
		// runs rather than one frame behind - a menu opened during a load would
		// otherwise be a menu with no pointer for exactly as long as the load.
		CL_UpdateMouseOwner();

		IN_Frame();

		lastTime = com_frameTime;
		com_frameTime = Com_EventLoop();

		if ( com_resetFrameTiming ) {
			// Drop accumulated wall time across a map load or ERR_DROP so the
			// first simulated frame does not surge 4 server ticks (200 ms) at once.
			lastTime = com_frameTime;
			bias = 0;
			com_resetFrameTiming = false;
		}

		usec = com_frameTime - lastTime;

		Cbuf_Execute ();

		// Dev hot reload (ENG-14): drain settled filesystem events strictly
		// on the main thread and outside SCR_UpdateScreen / Vulkan frame.
		CL_HotReloadFrame();

		// mess with usec if needed
		usec = Com_ModifyUsec( usec );
		Cbuf_AdvanceTime( usec );

		//
		// server side
		//
		if ( com_speeds->integer ) {
			timeBeforeServer = Sys_Milliseconds ();
		}

		// THE GAME, WHICH IS NOT THE RENDERER AND WAS NOT BEING TIMED AT ALL.
		//
		// Everything else in this profile is inside the client and the back end,
		// and the frame zone covers the lot - so the difference between frame
		// and the sum of the rest was unattributed, silently. That is exactly
		// where a crowd of characters would land: the AI runs here, and so does
		// every collision trace a swing asks for.
		//
		// Named server rather than game because that is the function: the
		// simulation for one tick, whoever it belongs to.
		Prof_Enter( JP_SERVER );
		SV_Frame (usec);
		Prof_Leave( JP_SERVER );


		//
		// client system
		//


	//	if ( !com_dedicated->integer )
		{
			//
			// run event loop a second time to get server to client packets
			// without a frame of latency
			//
			if ( com_speeds->integer ) {
				timeBeforeEvents = Sys_Milliseconds ();
			}
			Com_EventLoop();
			Cbuf_Execute ();


			//
			// client side
			//
			if ( com_speeds->integer ) {
				timeBeforeClient = Sys_Milliseconds ();
			}

			// And the client, which is where the renderer's front end and back
			// end both run. server plus client plus whatever is left is the
			// frame, and "whatever is left" being large is itself a finding.
			Prof_Enter( JP_CLIENT );
			CL_Frame (usec);
			Prof_Leave( JP_CLIENT );

			if ( com_speeds->integer ) {
				timeAfter = Sys_Milliseconds ();
			}
		}


		//
		// report timing information
		//
		if ( com_speeds->integer ) {
			int			all, sv, ev, cl;

			all = timeAfter - timeBeforeServer;
			sv = timeBeforeEvents - timeBeforeServer;
			ev = timeBeforeServer - timeBeforeFirstEvents + timeBeforeClient - timeBeforeEvents;
			cl = timeAfter - timeBeforeClient;
			sv -= time_game;
			cl -= time_frontend + time_backend;

			Com_Printf("fr:%i all:%3i sv:%3i ev:%3i cl:%3i gm:%3i tr:%3i pvs:%3i rf:%3i bk:%3i\n",
						com_frameNumber, all, sv, ev, cl, time_game, timeInTrace, timeInPVSCheck, time_frontend, time_backend);

			// speedslog
			if ( com_speedslog && com_speedslog->integer )
			{
				if(!speedslog)
				{
					speedslog = FS_FOpenFileWrite("speeds.log");
					FS_Write("data={\n", strlen("data={\n"), speedslog);
					bComma=false;
					if ( com_speedslog->integer > 1 )
					{
						// force it to not buffer so we get valid
						// data even if we are crashing
						FS_ForceFlush(logfile);
					}
				}
				if (speedslog)
				{
					char		msg[MAXPRINTMSG];

					if(bComma)
					{
						FS_Write(",\n", strlen(",\n"), speedslog);
						bComma=false;
					}
					FS_Write("{", strlen("{"), speedslog);
					Com_sprintf(msg,sizeof(msg),
								"%8.4f,%8.4f,%8.4f,%8.4f,%8.4f,%8.4f,",corg[0],corg[1],corg[2],cangles[0],cangles[1],cangles[2]);
					FS_Write(msg, strlen(msg), speedslog);
					Com_sprintf(msg,sizeof(msg),
						"%i,%3i,%3i,%3i,%3i,%3i,%3i,%3i,%3i,%3i}",
						com_frameNumber, all, sv, ev, cl, time_game, timeInTrace, timeInPVSCheck, time_frontend, time_backend);
					FS_Write(msg, strlen(msg), speedslog);
					bComma=true;
				}
			}

			timeInTrace = timeInPVSCheck = 0;
		}

		//
		// trace optimization tracking
		//
		if ( com_showtrace->integer ) {
			extern	int c_traces, c_brush_traces, c_patch_traces;
			extern	int	c_pointcontents;

			/*
			Com_Printf( "%4i non-sv_traces, %4i sv_traces, %4i ms, ave %4.2f ms\n", c_traces - numTraces, numTraces, timeInTrace, (float)timeInTrace/(float)numTraces );
			timeInTrace = numTraces = 0;
			c_traces = 0;
			*/

			Com_Printf ("%4i traces  (%ib %ip) %4i points\n", c_traces,
				c_brush_traces, c_patch_traces, c_pointcontents);
			c_traces = 0;
			c_brush_traces = 0;
			c_patch_traces = 0;
			c_pointcontents = 0;
		}

		if ( com_affinity->modified )
		{
			com_affinity->modified = qfalse;
			Sys_SetProcessorAffinity();
		}

		com_frameNumber++;

		Prof_Leave( JP_FRAME );
		Prof_EndFrame();
	}
	catch ( int code )
	{
		// A frame that threw is not a frame and must not become a sample.
		// Prof_Reset drops what it accumulated along with the zones left open;
		// the alternative - committing the row - puts a frame in the ring that
		// ends at an error message, which is a real number for something that
		// did not happen and lands squarely in the tail everybody reads.
		Prof_Reset();
		Com_ResetFrameTiming();

		Com_CatchError (code);
		Com_Printf ("%s\n", Com_ErrorString (code));
		return;
	}
	catch ( const std::exception &e )
	{
		Prof_Reset();
		Com_ResetFrameTiming();
		Com_HandleFrameException( e.what() );
		return;
	}
	catch ( ... )
	{
		Prof_Reset();
		Com_ResetFrameTiming();
		Com_HandleFrameException( "unknown non-std exception" );
		return;
	}

#ifdef G2_PERFORMANCE_ANALYSIS
	if (com_G2Report && com_G2Report->integer)
	{
		re.G2Time_ReportTimers();
	}

	re.G2Time_ResetTimers();
#endif
}

/*
=================
Com_Shutdown
=================
*/
void Com_Shutdown (void) {
	CL_HotReloadShutdown();
	CM_ClearMap();

	if (logfile) {
		FS_FCloseFile (logfile);
		logfile = 0;
	}

	if (speedslog) {
		FS_Write("\n};", strlen("\n};"), speedslog);
		FS_FCloseFile (speedslog);
		speedslog = 0;
	}

	if (camerafile) {
		FS_FCloseFile (camerafile);
		camerafile = 0;
	}

	if ( com_journalFile ) {
		Com_JournalReportSummary();
		FS_FCloseFile( com_journalFile );
		com_journalFile = 0;
	}
	if ( com_journalDataFile ) {
		FS_FCloseFile( com_journalDataFile );
		com_journalDataFile = 0;
	}

	SE_ShutDown();		// close the string packages

	extern void Netchan_Shutdown();
	Netchan_Shutdown();
}

/*
==================
Field_Clear
==================
*/
void Field_Clear( field_t *edit ) {
	memset(edit->buffer, 0, MAX_EDIT_LINE);
	edit->cursor = 0;
	edit->scroll = 0;
}

/*
=============================================================================

CONSOLE LINE EDITING

==============================================================================
*/

static const char *completionString;
static char shortestMatch[MAX_TOKEN_CHARS];
static int	matchCount;
// field we are working on, passed to Field_AutoComplete(&g_consoleCommand for instance)
static field_t *completionField;

/*
===============
FindMatches

===============
*/
static void FindMatches( const char *s ) {
	int		i;

	if ( Q_stricmpn( s, completionString, strlen( completionString ) ) ) {
		return;
	}
	matchCount++;
	if ( matchCount == 1 ) {
		Q_strncpyz( shortestMatch, s, sizeof( shortestMatch ) );
		return;
	}

	// cut shortestMatch to the amount common with s
	for ( i = 0 ; s[i] ; i++ ) {
		if ( tolower(shortestMatch[i]) != tolower(s[i]) ) {
			shortestMatch[i] = 0;
			break;
		}
	}
	if (!s[i])
	{
		shortestMatch[i] = 0;
	}
}

/*
===============
PrintMatches

===============
*/
static void PrintMatches( const char *s ) {
	if ( !Q_stricmpn( s, shortestMatch, strlen( shortestMatch ) ) ) {
		Com_Printf( S_COLOR_GREY "Cmd  " S_COLOR_WHITE "%s\n", s );
	}
}

/*
===============
PrintArgMatches

===============
*/

/*
===============
PrintKeyMatches

===============
*/
static void PrintKeyMatches( const char *s ) {
	if ( !Q_stricmpn( s, shortestMatch, strlen( shortestMatch ) ) ) {
		Com_Printf( S_COLOR_GREY "Key  " S_COLOR_WHITE "%s\n", s );
	}
}

/*
===============
PrintFileMatches

===============
*/
static void PrintFileMatches( const char *s ) {
	if ( !Q_stricmpn( s, shortestMatch, strlen( shortestMatch ) ) ) {
		Com_Printf( S_COLOR_GREY "File " S_COLOR_WHITE "%s\n", s );
	}
}

/*
===============
PrintCvarMatches

===============
*/
static void PrintCvarMatches( const char *s ) {
	char value[TRUNCATE_LENGTH] = {0};

	if ( !Q_stricmpn( s, shortestMatch, (int)strlen( shortestMatch ) ) ) {
		Com_TruncateLongString( value, Cvar_VariableString( s ) );
		Com_Printf( S_COLOR_GREY "Cvar " S_COLOR_WHITE "%s = " S_COLOR_GREY "\"" S_COLOR_WHITE "%s" S_COLOR_GREY "\"" S_COLOR_WHITE "\n", s, value );
	}
}

/*
===============
Field_FindFirstSeparator
===============
*/
static char *Field_FindFirstSeparator( char *s ) {
	for ( size_t i=0; i<strlen( s ); i++ ) {
		if ( s[i] == ';' )
			return &s[ i ];
	}

	return NULL;
}

/*
===============
Field_Complete
===============
*/
static qboolean Field_Complete( void ) {
	int completionOffset;

	if ( matchCount == 0 )
		return qtrue;

	completionOffset = strlen( completionField->buffer ) - strlen( completionString );

	Q_strncpyz( &completionField->buffer[completionOffset], shortestMatch, sizeof( completionField->buffer ) - completionOffset );

	completionField->cursor = strlen( completionField->buffer );

	if ( matchCount == 1 ) {
		Q_strcat( completionField->buffer, sizeof( completionField->buffer ), " " );
		completionField->cursor++;
		return qtrue;
	}

	Com_Printf( "%c%s\n", CONSOLE_PROMPT_CHAR, completionField->buffer );

	return qfalse;
}

/*
===============
Field_CompleteKeyname
===============
*/
void Field_CompleteKeyname( void )
{
	matchCount = 0;
	shortestMatch[ 0 ] = 0;

	Key_KeynameCompletion( FindMatches );

	if( !Field_Complete( ) )
		Key_KeynameCompletion( PrintKeyMatches );
}

/*
===============
Field_CompleteFilename
===============
*/
void Field_CompleteFilename( const char *dir, const char *ext, qboolean stripExt, qboolean allowNonPureFilesOnDisk )
{
	matchCount = 0;
	shortestMatch[ 0 ] = 0;

	FS_FilenameCompletion( dir, ext, stripExt, FindMatches, allowNonPureFilesOnDisk );

	if ( !Field_Complete() )
		FS_FilenameCompletion( dir, ext, stripExt, PrintFileMatches, allowNonPureFilesOnDisk );
}

/*
===============
Field_CompleteCommand
===============
*/
void Field_CompleteCommand( char *cmd, qboolean doCommands, qboolean doCvars )
{
	int completionArgument = 0;

	// Skip leading whitespace and quotes
	cmd = Com_SkipCharset( cmd, " \"" );

	Cmd_TokenizeStringIgnoreQuotes( cmd );
	completionArgument = Cmd_Argc();

	// If there is trailing whitespace on the cmd
	if ( *(cmd + strlen( cmd )-1) == ' ' ) {
		completionString = "";
		completionArgument++;
	}
	else
		completionString = Cmd_Argv( completionArgument - 1 );

	if ( completionArgument > 1 ) {
		const char *baseCmd = Cmd_Argv( 0 );
		char *p;

		if ( baseCmd[0] == '\\' || baseCmd[0] == '/' )
			baseCmd++;

		if( ( p = Field_FindFirstSeparator( cmd ) ) )
			Field_CompleteCommand( p + 1, qtrue, qtrue ); // Compound command
		else
			Cmd_CompleteArgument( baseCmd, cmd, completionArgument );
	}
	else {
		if ( completionString[0] == '\\' || completionString[0] == '/' )
			completionString++;

		matchCount = 0;
		shortestMatch[ 0 ] = 0;

		if ( strlen( completionString ) == 0 )
			return;

		if ( doCommands )
			Cmd_CommandCompletion( FindMatches );

		if ( doCvars )
			Cvar_CommandCompletion( FindMatches );

		if ( !Field_Complete() ) {
			// run through again, printing matches
			if ( doCommands )
				Cmd_CommandCompletion( PrintMatches );

			if ( doCvars )
				Cvar_CommandCompletion( PrintCvarMatches );
		}
	}
}

/*
===============
Field_AutoComplete

Perform Tab expansion
===============
*/
void Field_AutoComplete( field_t *field ) {
	if ( !field || !field->buffer[0] )
		return;

	completionField = field;

	Field_CompleteCommand( completionField->buffer, qtrue, qtrue );
}


/*
===============
Q_UTF8Encode

A code point as UTF-8, into a buffer with at least five bytes in it. Returns
how many were written, not counting the terminator.

This is the other half of ConvertUTF8ToUTF32, and it did not exist because
nothing needed it: text arrived as codepage bytes and left as codepage bytes.
It exists now because the atlas the renderer draws from is indexed by code
point, so everything between the keyboard and the atlas is UTF-8.
===============
*/
int Q_UTF8Encode( char *out, uint32_t cp )
{
	if ( cp < 0x80 ) {
		out[0] = (char)cp;
		out[1] = '\0';
		return 1;
	}
	if ( cp < 0x800 ) {
		out[0] = (char)( 0xC0 | ( cp >> 6 ) );
		out[1] = (char)( 0x80 | ( cp & 0x3F ) );
		out[2] = '\0';
		return 2;
	}
	if ( cp < 0x10000 ) {
		out[0] = (char)( 0xE0 | ( cp >> 12 ) );
		out[1] = (char)( 0x80 | ( ( cp >> 6 ) & 0x3F ) );
		out[2] = (char)( 0x80 | ( cp & 0x3F ) );
		out[3] = '\0';
		return 3;
	}
	if ( cp <= 0x10FFFF ) {
		out[0] = (char)( 0xF0 | ( cp >> 18 ) );
		out[1] = (char)( 0x80 | ( ( cp >> 12 ) & 0x3F ) );
		out[2] = (char)( 0x80 | ( ( cp >> 6 ) & 0x3F ) );
		out[3] = (char)( 0x80 | ( cp & 0x3F ) );
		out[4] = '\0';
		return 4;
	}

	// Not a code point. A question mark says so without pretending.
	out[0] = '?';
	out[1] = '\0';
	return 1;
}

/*
===============
Q_UTF8SeqLen

How many bytes the character starting here occupies. One for anything that is
not a valid lead byte, which keeps a caller stepping through a codepage string
moving one byte at a time rather than stalling or running off the end.
===============
*/
int Q_UTF8SeqLen( const char *s )
{
	const unsigned char c = (unsigned char)*s;

	if ( c < 0x80 )                     return 1;
	if ( ( c & 0xE0 ) == 0xC0 )         return ( ( s[1] & 0xC0 ) == 0x80 ) ? 2 : 1;
	if ( ( c & 0xF0 ) == 0xE0 )         return ( ( s[1] & 0xC0 ) == 0x80 && ( s[2] & 0xC0 ) == 0x80 ) ? 3 : 1;
	if ( ( c & 0xF8 ) == 0xF0 )         return ( ( s[1] & 0xC0 ) == 0x80 && ( s[2] & 0xC0 ) == 0x80
	                                             && ( s[3] & 0xC0 ) == 0x80 ) ? 4 : 1;
	return 1;
}

/*
===============
Q_UTF8PrevOffset

The byte offset of the character before 'offset'. Walking backwards over
continuation bytes rather than subtracting one is what makes backspace delete a
letter instead of half of one.
===============
*/
int Q_UTF8PrevOffset( const char *s, int offset )
{
	if ( offset <= 0 ) {
		return 0;
	}

	int at = offset - 1;
	int steps = 0;
	while ( at > 0 && ( (unsigned char)s[at] & 0xC0 ) == 0x80 && steps < 3 ) {
		at--;
		steps++;
	}

	// A run of continuation bytes with no lead in front of it is not UTF-8, so
	// back off by the one byte a codepage string would want.
	if ( Q_UTF8SeqLen( s + at ) != offset - at ) {
		return offset - 1;
	}
	return at;
}

/*
===============
Converts a UTF-8 character to UTF-32.
===============
*/
// CONST, and it always should have been: this reads the bytes and moves a
// pointer past them, and nothing here writes through either. It was not const
// because the one caller had a writable buffer to hand; SDL3 hands out the text
// of a key event as const, which is what asked the question.
uint32_t ConvertUTF8ToUTF32( const char *utf8CurrentChar, const char **utf8NextChar )
{
	uint32_t utf32 = 0;
	const char *c = utf8CurrentChar;

	if( ( *c & 0x80 ) == 0 )
		utf32 = *c++;
	else if( ( *c & 0xE0 ) == 0xC0 ) // 110x xxxx
	{
		utf32 |= ( *c++ & 0x1F ) << 6;
		utf32 |= ( *c++ & 0x3F );
	}
	else if( ( *c & 0xF0 ) == 0xE0 ) // 1110 xxxx
	{
		utf32 |= ( *c++ & 0x0F ) << 12;
		utf32 |= ( *c++ & 0x3F ) << 6;
		utf32 |= ( *c++ & 0x3F );
	}
	else if( ( *c & 0xF8 ) == 0xF0 ) // 1111 0xxx
	{
		utf32 |= ( *c++ & 0x07 ) << 18;
		utf32 |= ( *c++ & 0x3F ) << 12;
		utf32 |= ( *c++ & 0x3F ) << 6;
		utf32 |= ( *c++ & 0x3F );
	}
	else
	{
		Com_DPrintf( "Unrecognised UTF-8 lead byte: 0x%x\n", (unsigned int)*c );
		c++;
	}

	*utf8NextChar = c;

	return utf32;
}
