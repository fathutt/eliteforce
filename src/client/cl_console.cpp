/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2005 - 2015, ioquake3 contributors
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 Engine contributors

This file is part of DF3 Engine.

DF3 Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.
===========================================================================
*/

// Modern UTF-8 line ring-buffer console backend for RmlUi rml/console.rml (REF-03).

#include "server/exe_headers.h"

#include "client.h"
#include "core/stringed_ingame.h"
#include "core/game_version.h"
#include "ui/rml/cl_rml.h"

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <deque>
#include <string>

int g_console_field_width = 119;

cvar_t *con_conspeed;
cvar_t *con_notifytime;
cvar_t *con_autoclear;
cvar_t *con_height;
cvar_t *con_timestamps;

namespace {

constexpr size_t kMaxConsoleLines = 2048;

struct ConLine {
	std::string timestamp;
	std::string text;
};

struct ConsoleState {
	qboolean			initialized = qfalse;
	qboolean			open = qfalse;
	std::deque<ConLine>	lines;
	ConLine				pending;
	int					scrollOffset = 0; // lines scrolled back from bottom (0 = live bottom)
	float				displayFrac = 0.0f;
	float				finalFrac = 0.0f;
	uint64_t			revision = 1;
	int					lastTimestampsFlag = -1;
};

ConsoleState s_con;

std::string FormatTimestampNow()
{
	const time_t t = std::time( nullptr );
	struct tm *tms = std::localtime( &t );
	if ( !tms ) {
		return "[00:00:00] ";
	}
	char buf[16];
	Com_sprintf( buf, sizeof( buf ), "[%02d:%02d:%02d] ",
		tms->tm_hour, tms->tm_min, tms->tm_sec );
	return std::string( buf );
}

void CommitPendingLine()
{
	if ( s_con.pending.timestamp.empty() ) {
		s_con.pending.timestamp = FormatTimestampNow();
	}
	s_con.lines.push_back( std::move( s_con.pending ) );
	s_con.pending = ConLine{};

	if ( s_con.lines.size() > kMaxConsoleLines ) {
		s_con.lines.pop_front();
		if ( s_con.scrollOffset > 0 ) {
			const int maxScroll = (int)s_con.lines.size() - 1;
			if ( s_con.scrollOffset > maxScroll ) {
				s_con.scrollOffset = maxScroll;
			}
		}
	} else if ( s_con.scrollOffset > 0 ) {
		// Keep viewport anchored on the same historical line while backscrolled.
		s_con.scrollOffset++;
	}
}

void StripColorCodes( const std::string &in, std::string &out )
{
	out.clear();
	out.reserve( in.size() );
	for ( size_t i = 0; i < in.size(); ) {
		if ( i + 1 < in.size() && in[i] == Q_COLOR_ESCAPE && in[i + 1] != '\0' ) {
			i += 2;
			continue;
		}
		out.push_back( in[i++] );
	}
}

} // namespace

qboolean Con_IsOpen( void )
{
	return s_con.open;
}

float Con_DisplayFrac( void )
{
	return s_con.displayFrac;
}

float Con_OpenFraction( void )
{
	const float height = con_height ? con_height->value : 0.5f;
	if ( height <= 0.0f ) {
		return 0.0f;
	}
	return Com_Clamp( 0.0f, 1.0f, s_con.displayFrac / height );
}

qboolean Con_IsBackscrolled( void )
{
	return ( s_con.scrollOffset > 0 ) ? qtrue : qfalse;
}

uint64_t Con_Revision( void )
{
	const int tsFlag = ( con_timestamps && con_timestamps->integer ) ? 1 : 0;
	if ( tsFlag != s_con.lastTimestampsFlag ) {
		s_con.lastTimestampsFlag = tsFlag;
		++s_con.revision;
	}
	return s_con.revision;
}

qboolean Con_RowFromBottom( int fromBottom, char *out, int outSize )
{
	if ( !s_con.initialized || fromBottom < 0 || outSize < 2 ) {
		return qfalse;
	}

	const bool hasPending = !s_con.pending.text.empty();
	const int total = (int)s_con.lines.size() + ( hasPending ? 1 : 0 );
	const int idxFromEnd = s_con.scrollOffset + fromBottom;
	if ( idxFromEnd >= total ) {
		return qfalse;
	}

	const int logicalIdx = total - 1 - idxFromEnd;
	const ConLine &line = ( hasPending && logicalIdx == (int)s_con.lines.size() )
		? s_con.pending
		: s_con.lines[(size_t)logicalIdx];

	const bool showTs = ( con_timestamps && con_timestamps->integer != 0 );
	if ( showTs ) {
		const std::string &ts = line.timestamp.empty() ? FormatTimestampNow() : line.timestamp;
		Com_sprintf( out, outSize, "^8%s^7%s", ts.c_str(), line.text.c_str() );
	} else {
		Q_strncpyz( out, line.text.c_str(), outSize );
	}
	return qtrue;
}

void Con_ToggleConsole_f( void )
{
	if ( !Cvar_CheatsOn() && !s_con.open ) {
		Com_Printf( "the console is part of developer mode - turn it on in "
			"Settings, or start with +set devMode 1\n" );
		return;
	}

	if ( con_autoclear && con_autoclear->integer ) {
		Field_Clear( &g_consoleField );
	}
	g_consoleField.widthInChars = g_console_field_width;

	s_con.open = s_con.open ? qfalse : qtrue;
	Key_ClearStates();
}

void Con_ToggleMenu_f( void )
{
	CL_KeyEvent( A_ESCAPE, qtrue, Sys_Microseconds() );
	CL_KeyEvent( A_ESCAPE, qfalse, Sys_Microseconds() );
}

void Con_Clear_f( void )
{
	s_con.lines.clear();
	s_con.pending = ConLine{};
	s_con.scrollOffset = 0;
	++s_con.revision;
}

void Con_Dump_f( void )
{
	char filename[MAX_QPATH];
	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "%s\n", SE_GetString( "CON_TEXT_DUMP_USAGE" ) );
		return;
	}

	Q_strncpyz( filename, Cmd_Argv( 1 ), sizeof( filename ) );
	COM_DefaultExtension( filename, sizeof( filename ), ".txt" );
	if ( !COM_CompareExtension( filename, ".txt" ) ) {
		Com_Printf( "Con_Dump_f: Only the \".txt\" extension is supported by this command!\n" );
		return;
	}

	const fileHandle_t f = FS_FOpenFileWrite( filename );
	if ( !f ) {
		Com_Printf( "ERROR: couldn't open %s.\n", filename );
		return;
	}

	Com_Printf( "Dumped console text to %s.\n", filename );

	const bool showTs = ( con_timestamps && con_timestamps->integer != 0 );
	std::string plain;
	auto writeLine = [&]( const ConLine &ln ) {
		StripColorCodes( ln.text, plain );
		std::string row;
		if ( showTs && !ln.timestamp.empty() ) {
			row += ln.timestamp;
		}
		row += plain;
#ifdef WIN32
		row += "\r\n";
#else
		row += "\n";
#endif
		FS_Write( row.data(), (int)row.size(), f );
	};

	for ( const ConLine &ln : s_con.lines ) {
		writeLine( ln );
	}
	if ( !s_con.pending.text.empty() ) {
		writeLine( s_con.pending );
	}
	FS_FCloseFile( f );
}

void Con_ClearNotify( void )
{
}

void Con_CheckResize( void )
{
	s_con.initialized = qtrue;
	g_consoleField.widthInChars = g_console_field_width;
}

static void Cmd_CompleteTxtName( char *args, int argNum )
{
	if ( argNum == 2 ) {
		Field_CompleteFilename( "", "txt", qfalse, qtrue );
	}
}

void Con_Init( void )
{
	con_notifytime = Cvar_Get( "con_notifytime", "3", 0,
		"how many seconds a console line stays on screen after the console is shut; zero shows none" );
	con_conspeed = Cvar_Get( "scr_conspeed", "3", 0,
		"how fast the console slides open and shut" );
	Cvar_CheckRange( con_conspeed, 1.0f, 100.0f, qfalse );

	con_autoclear = Cvar_Get( "con_autoclear", "1", CVAR_ARCHIVE_ND,
		"clear what you had typed when the console is closed" );
	con_height = Cvar_Get( "con_height", "0.5", CVAR_ARCHIVE_ND,
		"how much of the screen the console covers when it is open, as a fraction" );
	con_timestamps = Cvar_Get( "con_timestamps", "0", CVAR_ARCHIVE_ND,
		"put the time in front of every console line" );

	Field_Clear( &g_consoleField );
	g_consoleField.widthInChars = g_console_field_width;
	for ( int i = 0; i < COMMAND_HISTORY; ++i ) {
		Field_Clear( &historyEditLines[i] );
		historyEditLines[i].widthInChars = g_console_field_width;
	}

	Cmd_AddCommand( "toggleconsole", Con_ToggleConsole_f );
	Cmd_AddCommand( "togglemenu", Con_ToggleMenu_f );
	Cmd_AddCommand( "clear", Con_Clear_f );
	Cmd_AddCommand( "condump", Con_Dump_f );
	Cmd_SetCommandCompletionFunc( "condump", Cmd_CompleteTxtName );

	s_con.initialized = qtrue;
}

void CL_ConsolePrint( const char *txt )
{
	if ( !txt || ( cl_noprint && cl_noprint->integer ) ) {
		return;
	}
	if ( !s_con.initialized ) {
		s_con.initialized = qtrue;
	}

	for ( const char *p = txt; *p; ++p ) {
		if ( *p == '\n' ) {
			CommitPendingLine();
		} else if ( *p == '\r' ) {
			s_con.pending.text.clear();
		} else {
			if ( s_con.pending.timestamp.empty() ) {
				s_con.pending.timestamp = FormatTimestampNow();
			}
			s_con.pending.text.push_back( *p );
		}
	}
	++s_con.revision;
}

void Con_RunConsole( void )
{
	if ( !s_con.initialized ) {
		Con_CheckResize();
	}
	const float target = s_con.open ? ( con_height ? con_height->value : 0.5f ) : 0.0f;
	s_con.finalFrac = target;

	const float speed = con_conspeed ? con_conspeed->value : 3.0f;
	const float delta = speed * (float)( (double)cls.realFrametime * 1e-6 );
	if ( s_con.finalFrac < s_con.displayFrac ) {
		s_con.displayFrac = std::max( s_con.finalFrac, s_con.displayFrac - delta );
	} else if ( s_con.finalFrac > s_con.displayFrac ) {
		s_con.displayFrac = std::min( s_con.finalFrac, s_con.displayFrac + delta );
	}
}

void Con_PageUp( void )
{
	const int maxScroll = std::max( 0, (int)s_con.lines.size() - 1 );
	const int next = std::min( maxScroll, s_con.scrollOffset + 2 );
	if ( next != s_con.scrollOffset ) {
		s_con.scrollOffset = next;
		++s_con.revision;
	}
}

void Con_PageDown( void )
{
	const int next = std::max( 0, s_con.scrollOffset - 2 );
	if ( next != s_con.scrollOffset ) {
		s_con.scrollOffset = next;
		++s_con.revision;
	}
}

void Con_Top( void )
{
	const int maxScroll = std::max( 0, (int)s_con.lines.size() - 1 );
	if ( maxScroll != s_con.scrollOffset ) {
		s_con.scrollOffset = maxScroll;
		++s_con.revision;
	}
}

void Con_Bottom( void )
{
	if ( s_con.scrollOffset != 0 ) {
		s_con.scrollOffset = 0;
		++s_con.revision;
	}
}

void Con_Close( void )
{
	Field_Clear( &g_consoleField );
	if ( s_con.open ) {
		s_con.open = qfalse;
		Key_ClearStates();
	}
	s_con.finalFrac = 0.0f;
	s_con.displayFrac = 0.0f;
}
