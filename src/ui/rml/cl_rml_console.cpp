/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// RmlUi console document, inspector panel and bench commands (UI-96).

#include "cl_rml_local.h"
#include "rml_text.h"

#ifdef DF3_RMLUI

/*
=================
CL_RmlColoured

One console row - "^1red ^7white" - as spans a style sheet can colour.

The colours themselves are NOT here. They are eight rules in console.rml, so
that somebody who cannot read the console on a bright monitor edits a stylesheet
rather than rebuilding the engine.
=================
*/
static void CL_RmlColoured( const char *line, Rml::String &out )
{
	int		colour = 7;
	qboolean open = qfalse;
	char	run[MAX_STRING_CHARS];
	int		len = 0;

	for ( ;; )
	{
		const qboolean end = ( *line == '\0' ) ? qtrue : qfalse;
		const qboolean code = ( !end && line[0] == Q_COLOR_ESCAPE && line[1] )
			? qtrue : qfalse;

		if ( end || code )
		{
			if ( len > 0 )
			{
				run[len] = '\0';

				if ( !open )
				{
					out += Rml::String( "<span class=\"c" )
						+ Rml::String( 1, (char)( '0' + ( colour & 7 ) ) )
						+ "\">";
					open = qtrue;
				}

				CL_RmlEscape( run, out );
				len = 0;
			}

			if ( open )
			{
				out += "</span>";
				open = qfalse;
			}

			if ( end )
			{
				break;
			}

			colour = ColorIndex( line[1] );
			line += 2;
			continue;
		}

		if ( len < (int)sizeof( run ) - 1 )
		{
			run[len++] = *line;
		}
		line++;
	}

	// An empty row still has to be a row. Without this an empty line collapses
	// and the scrollback closes up behind it, so a message that was printed
	// with a blank line either side of it - which is how the engine separates
	// its reports - reads as part of whatever came before.
	if ( out.empty() )
	{
		out += "&nbsp;";
	}
}


/*
=================
CL_RmlConsole

The console, drawn as a document. See the note beside rml_console.

Rebuilt every frame while it is open, and that is affordable for the reason the
whole thing is affordable: it is thirty rows of text on a panel a person is
looking at instead of playing. What it buys is that there is no second copy of
the scrollback to keep in step with the first, and the first is the one condump
writes and the resize reflows.
=================
*/
/*
=================
CL_RmlBuildTabs

The tab strip, from the same table the rows come from.

Which tab is current is marked with a class rather than with a style written
here, for the reason every other decision in these documents went the same way:
what a current tab LOOKS like is a stylesheet edit, and a colour set from C++ is
a colour nobody can change without a compiler.
=================
*/
void CL_RmlBuildTabs( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "tabs" );

	if ( !host ) {
		return;
	}

	Rml::String html;

	for ( int i = 0; i < UI_GroupCount( UI_SET_DEBUG ); i++ ) {
		const char *group = UI_GroupAt( UI_SET_DEBUG, i );

		if ( !group ) {
			continue;
		}

		html += Rml::String( "<div class=\"tab" ) +
			( i == rml_console_tab ? " current" : "" ) +
			"\" id=\"tab_" + va( "%i", i ) + "\">" + CL_RmlEsc( UI_GroupLabel( group ) ) +
			"</div>";
	}

	host->SetInnerRML( html );
}

void CL_RmlConsole( void )
{
	if ( !rml_context )
	{
		return;
	}

	if ( !rml_console )
	{
		if ( rml_console_tried )
		{
			return;
		}

		rml_console_tried = qtrue;
		rml_console = rml_context->LoadDocument( "rml/console.rml" );

		if ( !rml_console )
		{
			// Not an error and not silence either. The old console is drawing
			// this very message, which is the whole reason it is still here.
			Com_Printf( S_COLOR_YELLOW "RmlUi: rml/console.rml did not load, so the "
				"console is drawn the old way\n" );
			return;
		}
		CL_RmlLocaliseTree( rml_console );

		CL_RmlBuildTabs( rml_console );
		CL_RmlBuildOptions( rml_console, "options", UI_SET_DEBUG, qfalse, rml_console_tab );
		rml_console->AddEventListener( "click", CL_RmlListener() );
		rml_console->SetProperty( "z-index", RML_Z_CONSOLE );
		rml_console->Show();
	}

	// THE SLIDE, and both halves of it ride on one number.
	const float height = Con_DisplayFrac();
	const float open = Con_OpenFraction();

	// SIXTEEN REAL PIXELS, whatever the monitor is.
	const float unitsPerPixel = ( cls.glconfig.vidHeight > 0 && rml_spaceH > 0.0f )
		? ( rml_spaceH / (float)cls.glconfig.vidHeight ) : 1.0f;

	rml_console->SetProperty( "font-size",
		va( "%.2fpx", (float)CON_RML_TEXT_PIXELS * unitsPerPixel ) );

	// And the drawer, for the same reason and by the same arithmetic. Left as a
	// number of frame units it would be a fixed FRACTION of the screen - thirty
	// per cent of it - and thirty per cent of a wide monitor holding
	// sixteen-pixel text is mostly empty drawer.
	const float panelWidth = (float)CON_RML_PANEL_PIXELS * unitsPerPixel;

	Rml::Element *box = rml_console->GetElementById( "console" );

	if ( box )
	{
		box->SetProperty( "height", va( "%.2f%%", height * 100.0f ) );

		// And its right edge follows the drawer, so a line of text never runs
		// underneath the panel while the panel is still on its way in - and
		// runs the whole width when there is no drawer, which is the point of
		// turning developer mode off.
		box->SetProperty( "right", va( "%.2fpx", panelWidth * open ) );
	}

	// NOTHING GATES THE DRAWER HERE, and the two versions this went through are
	// worth one line: it first drew the rows greyed while cheats were off, then
	// slid the panel off the edge with the rows still in it - which the lane
	// caught by asking for one of them and getting a rectangle back. Both were
	// half measures. Con_ToggleConsole_f will not OPEN the console outside
	// developer mode now, so there is no state in which this panel exists and
	// its switches do not work.
	Rml::Element *panel = rml_console->GetElementById( "panel" );

	if ( panel )
	{
		panel->SetProperty( "width", va( "%.2fpx", panelWidth ) );
		panel->SetProperty( "right", va( "%.2fpx", -panelWidth * ( 1.0f - open ) ) );
	}

	Rml::Element *scrollback = rml_console->GetElementById( "scrollback" );

	if ( scrollback )
	{
		Rml::String	html;
		char		line[MAX_STRING_CHARS];

		// Newest last, so the text reads downwards and the input line is
		// directly under the last thing printed. The buffer is walked from the
		// bottom because that is how it scrolls; the order is reversed here.
		Rml::String rows[CON_RML_ROWS];
		int count = 0;

		for ( int i = 0; i < CON_RML_ROWS; i++ )
		{
			if ( !Con_RowFromBottom( i, line, sizeof( line ) ) )
			{
				break;
			}

			CL_RmlColoured( line, rows[count++] );
		}

		if ( Con_IsBackscrolled() )
		{
			html += "<p><span class=\"c3\">^^^ scrolled back ^^^</span></p>";
		}

		while ( count > 0 )
		{
			html += "<p>";
			html += rows[--count];
			html += "</p>";
		}

		scrollback->SetInnerRML( html );
	}

	Rml::Element *input = rml_console->GetElementById( "input" );

	if ( input )
	{
		Rml::String html = "<span id=\"prompt\">] </span>";

		CL_RmlEscape( g_consoleField.buffer, html );

		// The cursor is a character rather than a caret, because the field this
		// draws is the engine's own and it has no notion of a caret - it has a
		// byte offset. Drawing it at the end is what the old console did while
		// the offset was elsewhere, and that was wrong in the same way; here it
		// is at least honest about being a block on the end.
		html += "<span id=\"cursor\">_</span>";

		input->SetInnerRML( html );
	}

	if ( rml_console_tabDirty ) {
		rml_console_tabDirty = qfalse;
		CL_RmlBuildTabs( rml_console );
		CL_RmlBuildOptions( rml_console, "options", UI_SET_DEBUG, qfalse, rml_console_tab );
	}

	CL_RmlSetText( rml_console, "fps",
		va( "%i", (int)( 1000000.0 / (double)( cls.frametime > 0 ? cls.frametime : 1 ) ) ) );

	CL_RmlUpdateOptions( rml_console, UI_SET_DEBUG, qfalse );
}

void CL_RmlInspector( void )
{
	if ( !rml_context ) {
		return;
	}

	if ( !rml_inspector ) {
		rml_inspector = rml_context->LoadDocument( "rml/inspector.rml" );

		if ( !rml_inspector ) {
			Com_Printf( S_COLOR_RED "RmlUi: rml/inspector.rml did not load\n" );
			Cvar_Set( "cl_inspector", "0" );
			return;
		}
		CL_RmlLocaliseTree( rml_inspector );

		CL_RmlBuildOptions( rml_inspector, "options", UI_SET_DEBUG, qfalse, -1 );
		rml_inspector->AddEventListener( "click", CL_RmlListener() );
		rml_inspector->SetProperty( "z-index", RML_Z_INSPECTOR );
		rml_inspector->Show();
		Com_Printf( "RmlUi: inspector shown, %i debug switch(es)\n", UI_OptionCount( UI_SET_DEBUG ) );
	}

	CL_RmlSetText( rml_inspector, "fps",
		va( "%i", (int)( 1000000.0 / (double)( cls.frametime > 0 ? cls.frametime : 1 ) ) ) );

	// Raw values: this is the panel somebody reads while debugging, and
	// "shadow filter 4" says more there than "shadow filter 4x" would.
	CL_RmlUpdateOptions( rml_inspector, UI_SET_DEBUG, qfalse );
}

// CL_RmlClick_f
void CL_RmlClick_f( void )
{
	// Whichever document is up. The inspector first, because it is on top of
	// the screen when both are, and a click at a point would reach it first
	// too - a lookup order that disagreed with the drawing order would be a
	// command that clicks something other than what the pointer would.
	// Whichever document is up, in the order they are drawn. The console is
	// last on screen and therefore first here: a lookup order that disagreed
	// with the drawing order would be a command that clicks something other
	// than what the pointer would.
	Rml::ElementDocument *doc = rml_console ? rml_console
		: ( rml_inspector ? rml_inspector : rml_menu );

	if ( !rml_context || !doc ) {
		Com_Printf( "no document is up\n" );
		return;
	}

	int x, y;

	if ( Cmd_Argc() == 2 ) {
		// By element, which is what the bench uses. Asking the document where a
		// row IS beats writing the number down: a row moves when a setting is
		// added above it, and a lane that clicks a coordinate would then click
		// its neighbour and pass - the wrong setting changing is still a
		// setting changing.
		Rml::Element *element = doc->GetElementById( Cmd_Argv( 1 ) );

		// The other document, if the first one does not have it. Both can be
		// up at once and the ids do not collide, so "which document" is not a
		// question the caller should have to answer.
		if ( !element && doc == rml_inspector && rml_menu ) {
			element = rml_menu->GetElementById( Cmd_Argv( 1 ) );
		}

		if ( !element ) {
			Com_Printf( "inspector_click: no element \"%s\"\n", Cmd_Argv( 1 ) );
			return;
		}

		// Border box for BOTH, or the two halves describe different
		// rectangles. GetAbsoluteOffset defaults to the CONTENT box while the
		// size below is the border box, so a row with four units of horizontal
		// padding reported a rectangle four units to the right of the one it
		// paints - invisible until a check made from those numbers is asked to
		// hold for every pixel, and then it is 112 pixels along the left edge.
		const Rml::Vector2f pos = element->GetAbsoluteOffset( Rml::BoxArea::Border );
		const Rml::Vector2f size = element->GetBox().GetSize( Rml::BoxArea::Border );

		x = (int)( pos.x + size.x * 0.5f );
		y = (int)( pos.y + size.y * 0.5f );

		// Where the document thinks the element is, in the 640x480 the
		// document is laid out in. Printed because a row in the wrong place is
		// the commonest way a screen is wrong, and reading it off a screenshot
		// means converting through the fitted rectangle by hand - which is how
		// an afternoon went once, on arithmetic that turned out to be the
		// wrong arithmetic rather than the wrong layout.
		Com_Printf( "inspector_click: %s at %i,%i %ix%i\n", Cmd_Argv( 1 ),
			(int)pos.x, (int)pos.y, (int)size.x, (int)size.y );
	}
	else if ( Cmd_Argc() == 3 ) {
		x = atoi( Cmd_Argv( 1 ) );
		y = atoi( Cmd_Argv( 2 ) );
	}
	else {
		Com_Printf( "usage: inspector_click <x> <y> | <element id>\n" );
		return;
	}

	rml_context->ProcessMouseMove( x, y, 0 );

	// WHAT IS ACTUALLY UNDER THE POINT, named before the click rather than
	// deduced from what happened after it.
	{
		Rml::Element *hover = rml_context->GetHoverElement();
		Rml::ElementDocument *owner = hover ? hover->GetOwnerDocument() : nullptr;

		Com_Printf( "inspector_click: %i %i, over <%s id=\"%s\"> in %s\n", x, y,
			hover ? hover->GetTagName().c_str() : "nothing",
			hover ? hover->GetId().c_str() : "",
			owner ? owner->GetTitle().c_str() : "no document" );
	}

	rml_context->ProcessMouseButtonDown( 0, 0 );
	rml_context->ProcessMouseButtonUp( 0, 0 );
	CL_RmlFlushDirty();
}

// CL_RmlDrag_f
void CL_RmlDrag_f( void )
{
	Rml::ElementDocument *doc = rml_console ? rml_console
		: ( rml_inspector ? rml_inspector : rml_menu );

	if ( !rml_context || !doc ) {
		Com_Printf( "no document is up\n" );
		return;
	}

	if ( Cmd_Argc() != 3 ) {
		Com_Printf( "usage: inspector_drag <element id> <pixels>\n" );
		return;
	}

	Rml::Element *element = doc->GetElementById( Cmd_Argv( 1 ) );

	if ( !element && doc == rml_inspector && rml_menu ) {
		element = rml_menu->GetElementById( Cmd_Argv( 1 ) );
	}

	if ( !element ) {
		Com_Printf( "inspector_drag: no element \"%s\"\n", Cmd_Argv( 1 ) );
		return;
	}

	const Rml::Vector2f pos = element->GetAbsoluteOffset( Rml::BoxArea::Border );
	const Rml::Vector2f size = element->GetBox().GetSize( Rml::BoxArea::Border );

	const int x = (int)( pos.x + size.x * 0.5f );
	const int y = (int)( pos.y + size.y * 0.5f );
	const int by = atoi( Cmd_Argv( 2 ) );

	rml_context->ProcessMouseMove( x, y, 0 );
	rml_context->ProcessMouseButtonDown( 0, 0 );

	// FOUR STEPS, and the count is not taste. One move starts the drag and
	// carries nothing; the rest carry it. A lane that moved once would press,
	// begin a drag and release it at the place it began, which is a drag of
	// zero pixels and looks exactly like a feature that does nothing.
	for ( int step = 1; step <= 4; step++ ) {
		rml_context->ProcessMouseMove( x + ( by * step ) / 4, y, 0 );
	}

	rml_context->ProcessMouseButtonUp( 0, 0 );
	CL_RmlFlushDirty();

	Com_Printf( "inspector_drag: %s from %i,%i by %i\n", Cmd_Argv( 1 ), x, y, by );
}

// CL_RmlRect_f
// CL_RmlPoint_f
// The input layer's way in. Declared here rather than by including the system
// header, which is not the client's to include; common.cpp names Sys_ and CIN_
// functions the same way for the same reason.
extern void IN_PushMouseDelta( int dx, int dy, qboolean click );

void CL_RmlPoint_f( void )
{
	Rml::ElementDocument *doc = rml_console ? rml_console
		: ( rml_menu ? rml_menu : rml_inspector );

	if ( !rml_context || !doc ) {
		Com_Printf( "no document is up\n" );
		return;
	}

	if ( Cmd_Argc() < 2 ) {
		Com_Printf( "usage: inspector_point <element id|centre> [click]\n" );
		return;
	}

	// "centre" IS NOT AN ELEMENT, and it is here because a lane has to hand the
	// pointer back.
	if ( !Q_stricmp( Cmd_Argv( 1 ), "centre" ) ) {
		const int targetX = (int)( rml_spaceW * 0.5f );
		const int targetY = (int)( rml_spaceH * 0.5f );

		Com_Printf( "inspector_point: centre %i,%i, pointer %i,%i, moving %i %i\n",
			targetX, targetY, (int)rml_cursorX, (int)rml_cursorY,
			targetX - (int)rml_cursorX, targetY - (int)rml_cursorY );

		IN_PushMouseDelta( targetX - (int)rml_cursorX,
			targetY - (int)rml_cursorY, qfalse );
		return;
	}

	Rml::Element *element = doc->GetElementById( Cmd_Argv( 1 ) );

	if ( !element && doc == rml_menu && rml_inspector ) {
		element = rml_inspector->GetElementById( Cmd_Argv( 1 ) );
	}

	if ( !element ) {
		Com_Printf( "inspector_point: no element \"%s\"\n", Cmd_Argv( 1 ) );
		return;
	}

	{
		// Border box for both halves, for the reason written beside
		// inspector_rect: the offset defaults to the content box and the size
		// below is the border box, and mixing them puts the centre a padding
		// off the element it names.
		const Rml::Vector2f pos = element->GetAbsoluteOffset( Rml::BoxArea::Border );
		const Rml::Vector2f size = element->GetBox().GetSize( Rml::BoxArea::Border );

		const int targetX = (int)( pos.x + size.x * 0.5f );
		const int targetY = (int)( pos.y + size.y * 0.5f );

		const qboolean click = ( Cmd_Argc() > 2
			&& !Q_stricmp( Cmd_Argv( 2 ), "click" ) ) ? qtrue : qfalse;

		Com_Printf( "inspector_point: %s centre %i,%i, pointer %i,%i, moving %i %i%s\n",
			Cmd_Argv( 1 ), targetX, targetY,
			(int)rml_cursorX, (int)rml_cursorY,
			targetX - (int)rml_cursorX, targetY - (int)rml_cursorY,
			click ? " and clicking" : "" );

		IN_PushMouseDelta( targetX - (int)rml_cursorX,
			targetY - (int)rml_cursorY, click );
	}
}

void CL_RmlRect_f( void )
{
	Rml::ElementDocument *doc = rml_console ? rml_console
		: ( rml_menu ? rml_menu : rml_inspector );

	if ( !rml_context || !doc ) {
		Com_Printf( "no document is up\n" );
		return;
	}

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "usage: inspector_rect <element id>\n" );
		return;
	}

	Rml::Element *element = doc->GetElementById( Cmd_Argv( 1 ) );

	if ( !element && doc == rml_menu && rml_inspector ) {
		element = rml_inspector->GetElementById( Cmd_Argv( 1 ) );
	}

	if ( !element ) {
		Com_Printf( "inspector_rect: no element \"%s\"\n", Cmd_Argv( 1 ) );
		return;
	}

	// Border box for BOTH, or the two halves describe different rectangles.
	// GetAbsoluteOffset defaults to the CONTENT box while the size below is
	// the border box, so a row with four units of horizontal padding reported
	// a rectangle four units to the right of the one it paints - which is
	// invisible until a check made from those numbers is asked to hold for
	// every pixel, and then it is 112 pixels along the left edge.
	const Rml::Vector2f pos = element->GetAbsoluteOffset( Rml::BoxArea::Border );
	const Rml::Vector2f size = element->GetBox().GetSize( Rml::BoxArea::Border );

	Com_Printf( "inspector_rect: %s at %i,%i %ix%i\n", Cmd_Argv( 1 ),
		(int)pos.x, (int)pos.y, (int)size.x, (int)size.y );
}

// CL_RmlStyle_f
void CL_RmlStyle_f( void )
{
	Rml::ElementDocument *doc = rml_menu ? rml_menu
		: ( rml_menu_closing ? rml_menu_closing
			: ( rml_console ? rml_console : rml_inspector ) );

	if ( !rml_context || !doc ) {
		Com_Printf( "no document is up\n" );
		return;
	}

	if ( Cmd_Argc() != 3 ) {
		Com_Printf( "usage: inspector_style <element id> <property>\n" );
		return;
	}

	// "body" names the document itself, which has no id of its own and is the
	// element every question about a screen as a whole is about.
	Rml::Element *element = !strcmp( Cmd_Argv( 1 ), "body" )
		? (Rml::Element *)doc : doc->GetElementById( Cmd_Argv( 1 ) );

	if ( !element ) {
		Com_Printf( "inspector_style: no element \"%s\"\n", Cmd_Argv( 1 ) );
		return;
	}

	const Rml::Property *prop = element->GetProperty( Cmd_Argv( 2 ) );

	if ( !prop ) {
		Com_Printf( "inspector_style: %s has no %s\n", Cmd_Argv( 1 ), Cmd_Argv( 2 ) );
		return;
	}

	Com_Printf( "inspector_style: %s %s is %s\n", Cmd_Argv( 1 ), Cmd_Argv( 2 ),
		prop->ToString().c_str() );
}

// CL_RmlText_f
void CL_RmlText_f( void )
{
	Rml::ElementDocument *doc = rml_console ? rml_console
		: ( rml_menu ? rml_menu : rml_inspector );

	if ( !rml_context || !doc ) {
		Com_Printf( "no document is up\n" );
		return;
	}

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "usage: inspector_text <element id>\n" );
		return;
	}

	Rml::Element *element = doc->GetElementById( Cmd_Argv( 1 ) );

	if ( !element && doc == rml_menu && rml_inspector ) {
		element = rml_inspector->GetElementById( Cmd_Argv( 1 ) );
	}

	if ( !element ) {
		Com_Printf( "inspector_text: no element \"%s\"\n", Cmd_Argv( 1 ) );
		return;
	}

	const Rml::String	rml = element->GetInnerRML();
	const int			client = (int)element->GetClientWidth();
	const int			content = (int)element->GetScrollWidth();

	Com_Printf( "inspector_text: %s says \"%s\" in %i, wants %i\n",
		Cmd_Argv( 1 ), rml.c_str(), client, content );
}

// CL_RmlKey_f
void CL_RmlKey_f( void )
{
	static const struct { const char *name; int key; } keys[] = {
		{ "escape",		A_ESCAPE },
		{ "up",			A_CURSOR_UP },
		{ "down",		A_CURSOR_DOWN },
		{ "left",		A_CURSOR_LEFT },
		{ "right",		A_CURSOR_RIGHT },
		{ "enter",		A_ENTER },
		// Three that no screen navigates with, and that is why they are here:
		// the controls screen binds whatever is pressed, so a lane needs a key
		// that means nothing to the screen it is standing on.
		{ "space",		A_SPACE },
		{ "f5",			A_F5 },
		{ "backspace",	A_BACKSPACE },
		{ "mouse1",		A_MOUSE1 },
		{ "mouse2",		A_MOUSE2 },
	};

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "usage: inspector_key escape | up | down | left | right | enter | space | f5 | backspace | mouse1 | mouse2\n" );
		return;
	}

	for ( size_t i = 0; i < ARRAY_LEN( keys ); i++ ) {
		if ( Q_stricmp( Cmd_Argv( 1 ), keys[i].name ) != 0 ) {
			continue;
		}

		// Through the client's own key entry point rather than straight into the
		// handler below it.
		CL_KeyEvent( keys[i].key, qtrue, Sys_Microseconds() );
		CL_KeyEvent( keys[i].key, qfalse, Sys_Microseconds() );

		Com_Printf( "inspector_key: %s\n", keys[i].name );
		return;
	}

	Com_Printf( "inspector_key: no key called \"%s\"\n", Cmd_Argv( 1 ) );
}

#endif // DF3_RMLUI
