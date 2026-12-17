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

// console.c

#include "server/exe_headers.h"

#include "client.h"
#include "core/stringed_ingame.h"
#include "core/game_version.h"
#include "ui/rml/cl_rml.h"

int g_console_field_width = 78;

console_t	con;

cvar_t		*con_conspeed;
cvar_t		*con_notifytime;
cvar_t		*con_autoclear;
cvar_t		*con_height;
cvar_t		*con_timestamps;

#define	DEFAULT_CONSOLE_WIDTH	120

#define CON_BLANK_CHAR			' '
#define CON_TIMESTAMP_LEN		11 // "[13:37:00] "

static const conChar_t CON_WRAP = { { '\\', ColorIndex(COLOR_GREY) } };
static const conChar_t CON_BLANK = { { CON_BLANK_CHAR, ColorIndex(COLOR_WHITE) } };

/*
================
Con_RowToString

One row of cells as a string, with the colour changes put back as ^n codes so
the whole row goes to RmlUi in one call. Trailing blanks are dropped.
================
*/
static void Con_RowToString( const conChar_t *text, int count, char *out, int outSize )
{
	int len = 0;
	int colour = -1;

	while ( count > 0 && text[count - 1].f.codePoint == CON_BLANK_CHAR ) {
		count--;
	}

	for ( int i = 0 ; i < count && len < outSize - 8 ; i++ ) {
		if ( (int)text[i].f.color != colour ) {
			colour = (int)text[i].f.color;
			out[len++] = '^';
			out[len++] = (char)( '0' + ( colour & 7 ) );
		}
		len += Q_UTF8Encode( out + len, text[i].f.codePoint );
	}
	out[len] = '\0';
}

// WHAT THE CONSOLE IS, FOR RMLUI TO DRAW (UI-100)

qboolean Con_IsOpen( void )
{
	return con.open;
}

float Con_DisplayFrac( void )
{
	return con.displayFrac;
}

// Con_OpenFraction
float Con_OpenFraction( void )
{
	const float height = con_height ? con_height->value : 0.5f;

	if ( height <= 0.0f ) {
		return 0.0f;
	}

	return Com_Clamp( 0.0f, 1.0f, con.displayFrac / height );
}

qboolean Con_IsBackscrolled( void )
{
	return ( con.display != con.current ) ? qtrue : qfalse;
}

/*
================
Con_RowFromBottom

One row of scrollback as a string with the engine's own ^n colour codes in it,
counted from the newest line on screen. False when there is no such row - the
buffer has not filled that far back, or the caller asked past the wrap point.
================
*/
qboolean Con_RowFromBottom( int fromBottom, char *out, int outSize )
{
	if ( !con.initialized || fromBottom < 0 || outSize < 2 ) {
		return qfalse;
	}

	int row = con.display - fromBottom;

	// The line being typed into is not a finished row. Con_DrawSolidConsole
	// makes the same adjustment and for the same reason: with nothing printed
	// on the current line yet, the newest row on screen is the one before it.
	if ( con.x == 0 ) {
		row--;
	}

	if ( row < 0 || con.current - row >= con.totallines ) {
		return qfalse;
	}

	const conChar_t	*text = con.text + ( row % con.totallines ) * con.rowwidth;
	int				count = con.rowwidth;

	if ( !con_timestamps->integer ) {
		text += CON_TIMESTAMP_LEN;
		count -= CON_TIMESTAMP_LEN;
	}

	Con_RowToString( text, count, out, outSize );
	return qtrue;
}

/*
================
Con_ToggleConsole_f
================
*/
void Con_ToggleConsole_f (void) {
	// THE CONSOLE CLOSES, ALWAYS, and it did not always.
	if ( !Cvar_CheatsOn() && !con.open ) {
		Com_Printf( "the console is part of developer mode - turn it on in "
			"Settings, or start with +set devMode 1\n" );
		return;
	}

	if( con_autoclear->integer )
		Field_Clear( &g_consoleField );
	g_consoleField.widthInChars = g_console_field_width;

	Con_ClearNotify ();
	con.open = con.open ? qfalse : qtrue;
	Key_ClearStates();
}

/*
===================
Con_ToggleMenu_f
===================
*/
void Con_ToggleMenu_f( void ) {
	CL_KeyEvent( A_ESCAPE, qtrue, Sys_Microseconds() );
	CL_KeyEvent( A_ESCAPE, qfalse, Sys_Microseconds() );
}

/*
================
Con_Clear_f
================
*/
void Con_Clear_f (void) {
	int		i;

	for ( i = 0 ; i < CON_TEXTSIZE ; i++ ) {
		con.text[i] = CON_BLANK;
	}

	Con_Bottom();		// go to end
}

/*
================
Con_Dump_f

Save the console contents out to a file
================
*/
void Con_Dump_f (void)
{
	char			filename[MAX_QPATH];
	qboolean		empty;
	int				l, i, j;
	int				line;
	int				lineLen;
	fileHandle_t	f;
#ifdef WIN32
	char			buffer[CON_TIMESTAMP_LEN + MAXPRINTMSG + 2];
#else
	char			buffer[CON_TIMESTAMP_LEN + MAXPRINTMSG + 1];
#endif

	if (Cmd_Argc() != 2)
	{
		Com_Printf ("%s\n", SE_GetString("CON_TEXT_DUMP_USAGE"));
		return;
	}

	Q_strncpyz( filename, Cmd_Argv( 1 ), sizeof( filename ) );
	COM_DefaultExtension( filename, sizeof( filename ), ".txt" );

	if(!COM_CompareExtension(filename, ".txt"))
	{
		Com_Printf( "Con_Dump_f: Only the \".txt\" extension is supported by this command!\n" );
		return;
	}

	f = FS_FOpenFileWrite( filename );
	if (!f)
	{
		Com_Printf ("ERROR: couldn't open %s.\n", filename);
		return;
	}

	Com_Printf ("Dumped console text to %s.\n", filename );

	// skip empty lines
	for (l = 1, empty = qtrue ; l < con.totallines && empty ; l++)
	{
		line = ((con.current + l) % con.totallines) * con.rowwidth;

		for (j = CON_TIMESTAMP_LEN ; j < con.rowwidth - 1 ; j++)
			if (con.text[line + j].f.codePoint != CON_BLANK_CHAR)
				empty = qfalse;
	}

	for ( ; l < con.totallines ; l++)
	{
		lineLen = 0;
		i = 0;

		// Print timestamp
		if (con_timestamps->integer) {
			line = ((con.current + l) % con.totallines) * con.rowwidth;

			for (i = 0; i < CON_TIMESTAMP_LEN; i++)
				buffer[i] = (char)con.text[line + i].f.codePoint;

			lineLen = CON_TIMESTAMP_LEN;
		}

		// Concatenate wrapped lines
		for ( ; l < con.totallines ; l++)
		{
			line = ((con.current + l) % con.totallines) * con.rowwidth;

			// The dump is a text file, so the cells go back out as UTF-8.
			for (j = CON_TIMESTAMP_LEN; j < con.rowwidth - 1 && i < (int)sizeof(buffer) - 5; j++) {
				const int wrote = Q_UTF8Encode( buffer + i, con.text[line + j].f.codePoint );
				i += wrote;

				if (con.text[line + j].f.codePoint != CON_BLANK_CHAR)
					lineLen = i;
			}

			if (i >= (int)sizeof(buffer) - 5)
				break;

			if (con.text[line + j].compare != CON_WRAP.compare)
				break;
		}

#ifdef WIN32 // I really don't like this inconsistency, but OpenJK has been doing this since April 2013
		buffer[lineLen] = '\r';
		buffer[lineLen+1] = '\n';
		FS_Write(buffer, lineLen + 2, f);
#else
		buffer[lineLen] = '\n';
		FS_Write(buffer, lineLen + 1, f);
#endif
	}

	FS_FCloseFile( f );
}


/*
================
Con_ClearNotify
================
*/
void Con_ClearNotify( void ) {
	int		i;

	for ( i = 0 ; i < NUM_CON_TIMES ; i++ ) {
		con.times[i] = 0;
	}
}

/*
================
Con_Initialize

Initialize console for the first time.
================
*/
void Con_Initialize(void)
{
	int	i;

	con.linewidth = DEFAULT_CONSOLE_WIDTH;
	con.rowwidth = CON_TIMESTAMP_LEN + con.linewidth + 1;
	con.totallines = CON_TEXTSIZE / con.rowwidth;
	con.current = con.totallines - 1;
	con.display = con.current;
	for(i=0; i<CON_TEXTSIZE; i++)
	{
		con.text[i] = CON_BLANK;
	}

	con.initialized = qtrue;
}



/*
================
Con_Resize

Reformat the buffer for new row width
================
*/
static void Con_Resize(int rowwidth)
{
	static conChar_t tbuf[CON_TEXTSIZE];
	int		i, j;
	int		oldrowwidth;
	int		oldtotallines;

	oldrowwidth = con.rowwidth;
	oldtotallines = con.totallines;

	con.rowwidth = rowwidth;
	con.totallines = CON_TEXTSIZE / rowwidth;

	memcpy (tbuf, con.text, sizeof(tbuf));
	for(i=0; i<CON_TEXTSIZE; i++)
		con.text[i] = CON_BLANK;

	int oi = 0;
	int ni = 0;

	while (oi < oldtotallines)
		{
			conChar_t	line[MAXPRINTMSG];
			conChar_t	timestamp[CON_TIMESTAMP_LEN];
			int		lineLen = 0;
			int		oldline = ((con.current + oi) % oldtotallines) * oldrowwidth;
			int		newline = (ni % con.totallines) * con.rowwidth;

			for (i = 0; i < CON_TIMESTAMP_LEN; i++)
				timestamp[i] = tbuf[oldline + i];

			for (i = 0; oi < oldtotallines; oi++)
				{
					oldline = ((con.current + oi) % oldtotallines) * oldrowwidth;

					for (j = CON_TIMESTAMP_LEN; j < oldrowwidth - 1 && i < (int)ARRAY_LEN(line); j++, i++) {
						line[i] = tbuf[oldline + j];

						if (line[i].f.codePoint != CON_BLANK_CHAR)
							lineLen = i + 1;
					}

					if (i == ARRAY_LEN(line))
						break;

					if (tbuf[oldline + j].compare != CON_WRAP.compare)
						break;
				}

			oi++;

			for (i = 0; ; ni++) {
				newline = (ni % con.totallines) * con.rowwidth;

				for (j = 0; j < CON_TIMESTAMP_LEN; j++)
					con.text[newline + j] = timestamp[j];

				for (j = CON_TIMESTAMP_LEN; j < con.rowwidth - 1 && i < lineLen; j++, i++) {
					con.text[newline + j] = line[i];
				}

				if (i == lineLen) {
					for (; j < con.rowwidth - 1; j++)
						con.text[newline + j] = CON_BLANK;

					ni++;
					break;
				}

				con.text[newline + j] = CON_WRAP;
			}
		}

	con.current = ni;

	int newline = (con.current % con.totallines) * con.rowwidth;
	for (j = 0; j < con.rowwidth; j++)
		con.text[newline + j] = CON_BLANK;

	Con_ClearNotify ();

	con.display = con.current;
}

/*
================
Con_CheckResize

Ensure logical ring-buffer row width is initialized (RmlUi wraps in CSS).
================
*/
void Con_CheckResize (void)
{
	if ( !con.initialized ) {
		Con_Initialize();
	}
	const int width = DEFAULT_CONSOLE_WIDTH;
	const int rowwidth = width + 1 + CON_TIMESTAMP_LEN;
	con.linewidth = width;
	g_consoleField.widthInChars = width - 1;

	if ( con.rowwidth != rowwidth ) {
		Con_Resize( rowwidth );
	}
}


/*
==================
Cmd_CompleteTxtName
==================
*/
void Cmd_CompleteTxtName( char *args, int argNum ) {
	if ( argNum == 2 )
		Field_CompleteFilename( "", "txt", qfalse, qtrue );
}

/*
================
Con_Init
================
*/
void Con_Init (void) {
	int		i;

	con_notifytime = Cvar_Get ("con_notifytime", "3", 0,
		"how many seconds a console line stays on screen after the console is shut; zero shows none" );
	con_conspeed = Cvar_Get ("scr_conspeed", "3", 0,
		"how fast the console slides open and shut" );
	Cvar_CheckRange (con_conspeed, 1.0f, 100.0f, qfalse);

	con_autoclear = Cvar_Get ("con_autoclear", "1", CVAR_ARCHIVE_ND,
		"clear what you had typed when the console is closed" );
	con_height = Cvar_Get ("con_height", "0.5", CVAR_ARCHIVE_ND,
		"how much of the screen the console covers when it is open, as a fraction" );
	con_timestamps = Cvar_Get ("con_timestamps", "0", CVAR_ARCHIVE_ND,
		"put the time in front of every console line" );

	Field_Clear( &g_consoleField );
	g_consoleField.widthInChars = g_console_field_width;
	for ( i = 0 ; i < COMMAND_HISTORY ; i++ ) {
		Field_Clear( &historyEditLines[i] );
		historyEditLines[i].widthInChars = g_console_field_width;
	}

	Cmd_AddCommand ("toggleconsole", Con_ToggleConsole_f);
	Cmd_AddCommand ("togglemenu", Con_ToggleMenu_f);
	Cmd_AddCommand ("clear", Con_Clear_f);
	Cmd_AddCommand ("condump", Con_Dump_f);
	Cmd_SetCommandCompletionFunc( "condump", Cmd_CompleteTxtName );

	//Initialize values on first print
	con.initialized = qfalse;
}


/*
===============
Con_Linefeed
===============
*/
void Con_Linefeed (void)
{
	int		i;
	int		line = (con.current % con.totallines) * con.rowwidth;

	// print timestamp on the PREVIOUS line
	{
		time_t t = time( nullptr );
		struct tm *tms = localtime( &t );
		char timestamp[CON_TIMESTAMP_LEN + 1];
		const unsigned char color = ColorIndex(COLOR_GREY);

		Com_sprintf(timestamp, sizeof(timestamp), "[%02d:%02d:%02d] ",
			tms->tm_hour, tms->tm_min, tms->tm_sec);

		for ( i = 0; i < CON_TIMESTAMP_LEN; i++ ) {
			con.text[line + i].f = { (unsigned int)(unsigned char)timestamp[i], color };
		}
	}

	// mark time for transparent overlay
	if (con.current >= 0)
		con.times[con.current % NUM_CON_TIMES] = cls.realtime;

	con.x = 0;

	if (con.display == con.current)
		con.display++;
	con.current++;

	line = (con.current % con.totallines) * con.rowwidth;

	for ( i = 0; i < con.rowwidth; i++ )
		con.text[line + i] = CON_BLANK;
}

/*
================
CL_ConsolePrint

Handles cursor positioning, line wrapping, etc
All console printing must go through this in order to be logged to disk
If no console is visible, the text will appear at the top of the game window
================
*/
void CL_ConsolePrint( const char *txt) {
	int		y;
	unsigned int	c;
	unsigned int	color;

	// for some demos we don't want to ever show anything on the console
	if ( cl_noprint && cl_noprint->integer ) {
		return;
	}

	if (!con.initialized) {
		Con_Initialize();
	}

	color = ColorIndex(COLOR_WHITE);

	// A character at a time, where a character is a code point and not a byte:
	// the text arriving here is UTF-8, and storing its bytes in separate cells
	// would put a third of a Cyrillic letter in each of them.
	while ( *txt ) {
		if ( Q_IsColorString( (unsigned char*) txt ) ) {
			color = ColorIndex( *(txt+1) );
			txt += 2;
			continue;
		}

		// The two casts that were here threw const away on both arguments,
		// because the helper took writable pointers and this one is not. It
		// takes const now.
		c = ConvertUTF8ToUTF32( txt, &txt );
		if ( c == 0 ) {
			break;
		}

		switch (c)
		{
		case '\n':
			Con_Linefeed ();
			break;
		case '\r':
			con.x = 0;
			break;
		default:	// store character and wrap at fixed logical column width
			{
			y = con.current % con.totallines;

			if ( con.x >= con.rowwidth - CON_TIMESTAMP_LEN - 1 ) {
				con.text[y * con.rowwidth + CON_TIMESTAMP_LEN + con.x] = CON_WRAP;
				Con_Linefeed();
				y = con.current % con.totallines;
			}

			con.text[y * con.rowwidth + CON_TIMESTAMP_LEN + con.x].f = { c, color };
			con.x++;
			break;
			}
		}
	}


	// mark time for notify tracking
	if (con.current >= 0)
		con.times[con.current % NUM_CON_TIMES] = cls.realtime;
}

//================================================================

/*
==================
Con_RunConsole

Scroll it up or down (rendered by RmlUi rml/console.rml, UI-100).
==================
*/
void Con_RunConsole (void) {
	if ( !con.initialized ) {
		Con_CheckResize();
	}
	// decide on the destination height of the console
	if ( con.open )
		con.finalFrac = con_height->value;
	else
		con.finalFrac = 0;				// none visible

	// scroll towards the destination height
	if (con.finalFrac < con.displayFrac)
	{
		con.displayFrac -= con_conspeed->value*(double)cls.realFrametime*1e-6;
		if (con.finalFrac > con.displayFrac)
			con.displayFrac = con.finalFrac;

	}
	else if (con.finalFrac > con.displayFrac)
	{
		con.displayFrac += con_conspeed->value*(double)cls.realFrametime*1e-6;
		if (con.finalFrac < con.displayFrac)
			con.displayFrac = con.finalFrac;
	}

}


void Con_PageUp( void ) {
	con.display -= 2;
	if ( con.current - con.display >= con.totallines ) {
		con.display = con.current - con.totallines + 1;
	}
}

void Con_PageDown( void ) {
	con.display += 2;
	if (con.display > con.current) {
		con.display = con.current;
	}
}

void Con_Top( void ) {
	con.display = con.totallines;
	if ( con.current - con.display >= con.totallines ) {
		con.display = con.current - con.totallines + 1;
	}
}

void Con_Bottom( void ) {
	con.display = con.current;
}


void Con_Close( void ) {
	Field_Clear( &g_consoleField );
	Con_ClearNotify ();
	if ( con.open ) {
		con.open = qfalse;
		Key_ClearStates();
	}
	con.finalFrac = 0;				// none visible
	con.displayFrac = 0;
}
