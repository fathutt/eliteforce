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

// cl_scrn.c -- master for refresh, status bar, console, chat, notify, etc

#include "../server/exe_headers.h"

#include "client.h"
#include "ui/rml/cl_rml.h"
#include "client_ui.h"

qboolean	scr_initialized;		// ready to draw

cvar_t		*cl_timegraph;
cvar_t		*cl_debuggraph;
cvar_t		*cl_graphheight;
cvar_t		*cl_graphscale;
cvar_t		*cl_graphshift;

/*
================
SCR_FillRect

Coordinates are 640*480 virtual values
=================
*/
void SCR_FillRect( float x, float y, float width, float height, const float *color ) {
	re.SetColor( color );

	re.DrawStretchPic( x, y, width, height, 0, 0, 0, 0, cls.whiteShader );

	re.SetColor( nullptr );
}


/*
================
SCR_DrawPic

Coordinates are 640*480 virtual values
A width of 0 will draw with the original image width
=================
*/
void SCR_DrawPic( float x, float y, float width, float height, qhandle_t hShader ) {
	re.DrawStretchPic( x, y, width, height, 0, 0, 1, 1, hShader );
}

/*
** SCR_Strlen -- skips color escape codes
*/
static int SCR_Strlen( const char *str ) {
	const char *s = str;
	int count = 0;

	while ( *s ) {
		if ( Q_IsColorString( s ) ) {
			s += 2;
		} else {
			count++;
			s++;
		}
	}

	return count;
}

/*
** SCR_GetBigStringWidth
*/
int	SCR_GetBigStringWidth( const char *str ) {
	return SCR_Strlen( str ) * BIGCHAR_WIDTH;
}

//===============================================================================


/*
===============================================================================

DEBUG GRAPH

===============================================================================
*/
typedef struct
{
	float	value;
	int		color;
} graphsamp_t;

static	int			current;
static	graphsamp_t	values[1024];

/*
==============
SCR_DebugGraph
==============
*/
void SCR_DebugGraph (float value, int color)
{
	values[current&1023].value = value;
	values[current&1023].color = color;
	current++;
}

/*
==============
SCR_DrawDebugGraph
==============
*/
void SCR_DrawDebugGraph (void)
{
	int		a, x, y, w, i, h;
	float	v;

	//
	// draw the graph
	//
	w = cls.glconfig.vidWidth;
	if ( !cl_graphheight || cl_graphheight->integer <= 0 ) {
		return;
	}
	x = 0;
	y = cls.glconfig.vidHeight;
	re.SetColor( g_color_table[0] );
	re.DrawStretchPic(x, y - cl_graphheight->integer,
		w, cl_graphheight->integer, 0, 0, 0, 0, 0 );
	re.SetColor( nullptr );

	for (a=0 ; a<w ; a++)
	{
		i = (current-1-a+1024) & 1023;
		v = values[i].value;
		v = v * cl_graphscale->integer + cl_graphshift->integer;

		if (v < 0)
			v += cl_graphheight->integer * (1+(int)(-v / cl_graphheight->integer));
		h = (int)v % cl_graphheight->integer;
		re.DrawStretchPic( x+w-1-a, y - h, 1, h, 0, 0, 0, 0, 0 );
	}
}
//=============================================================================

/*
==================
SCR_Init
==================
*/
void SCR_Init( void ) {
	cl_timegraph = Cvar_Get ("timegraph", "0", CVAR_CHEAT,
		"draw the frame-time graph along the bottom of the screen" );
	cl_debuggraph = Cvar_Get ("debuggraph", "0", CVAR_CHEAT);
	cl_graphheight = Cvar_Get ("graphheight", "32", CVAR_CHEAT,
		"how tall the frame-time graph is drawn, in pixels" );
	cl_graphscale = Cvar_Get ("graphscale", "1", CVAR_CHEAT,
		"how tall the frame-time graph's bars are drawn, as a multiplier" );
	cl_graphshift = Cvar_Get ("graphshift", "0", CVAR_CHEAT,
		"how far up the frame-time graph is shifted from the bottom of the screen" );

	scr_initialized = qtrue;
}


//=======================================================


/*
==================
SCR_DrawScreenField

This will be called twice if rendering in stereo mode
==================
*/
// SCR_FillFrameMargins
void SCR_FillFrameMargins( void ) {
	const float frame = (float)SCREEN_WIDTH / (float)SCREEN_HEIGHT;
	const float have = ( cls.glconfig.vidHeight > 0 )
		? (float)cls.glconfig.vidWidth / (float)cls.glconfig.vidHeight : frame;

	// ASKED, not derived. This used to take glconfig_t::virtualWidth and pair it
	// with SCREEN_HEIGHT, and that pair is the space only at r_uiScale 1: the
	// renderer divides BOTH axes by the scale, so at 2 the bars were computed in
	// units twice as big as the ones they were drawn in and reached halfway
	// across the picture. The fallback here used to be SCREEN_WIDTH, which is
	// the FRAME's width, and made the bar (640 - 640) / 2 = 0 - this function
	// drawing nothing while reporting nothing, during a map load, which is when
	// the introduction crawl plays and where the margins kept coming back.
	// Neither trap survives asking the renderer what its own space is.
	float spaceW, spaceH;

	re.Get2DSpace( &spaceW, &spaceH );

	if ( spaceW <= 0.0f || spaceH <= 0.0f ) {
		return;
	}

	if ( fabsf( have - frame ) < 0.001f ) {
		return;					// the frame covers the window
	}

	re.Set2DSpace( 1, 0.0f );		// SPACE2D_SCREEN
	re.SetColor( colorBlack );

	if ( have > frame ) {
		// Bars at the sides. The frame is as wide as the space is tall, times
		// the frame's own shape, centred.
		const float frameWidth = spaceH * frame;
		const float bar = ( spaceW - frameWidth ) * 0.5f;

		re.DrawStretchPic( 0, 0, bar, spaceH, 0, 0, 0, 0, cls.whiteShader );
		re.DrawStretchPic( spaceW - bar, 0, bar, spaceH,
			0, 0, 0, 0, cls.whiteShader );
	} else {
		// Bars top and bottom.
		const float frameHeight = spaceW / frame;
		const float bar = ( spaceH - frameHeight ) * 0.5f;

		re.DrawStretchPic( 0, 0, spaceW, bar, 0, 0, 0, 0, cls.whiteShader );
		re.DrawStretchPic( 0, spaceH - bar, spaceW, bar,
			0, 0, 0, 0, cls.whiteShader );
	}

	re.SetColor( nullptr );
	re.Set2DSpace( 0, 0.0f );		// SPACE2D_FRAME
}

static void SCR_FillSolidScreen( const vec4_t color ) {
	float spaceW, spaceH;

	re.Get2DSpace( &spaceW, &spaceH );
	if ( spaceW <= 0.0f || spaceH <= 0.0f ) {
		return;
	}

	re.Set2DSpace( 1, 0.0f );		// SPACE2D_SCREEN
	re.SetColor( color );
	re.DrawStretchPic( 0, 0, spaceW, spaceH, 0, 0, 0, 0, cls.whiteShader );
	re.SetColor( nullptr );
	re.Set2DSpace( 0, 0.0f );		// SPACE2D_FRAME
}

// The connection text, kept where something reads it.
static char	scr_connectProgress[64];
static char	scr_connectMessage[MAX_STRING_CHARS];

void CL_SetConnectProgress( const char *text )
{
	Q_strncpyz( scr_connectProgress, text ? text : "", sizeof( scr_connectProgress ) );
}

void CL_SetConnectMessage( const char *text )
{
	char *newline;

	Q_strncpyz( scr_connectMessage, text ? text : "", sizeof( scr_connectMessage ) );

	// One line. The server's print ends with a newline and the screen has no
	// use for it.
	newline = strchr( scr_connectMessage, '\n' );

	if ( newline ) {
		*newline = '\0';
	}
}

const char *CL_ConnectProgress( void )
{
	return scr_connectProgress;
}

const char *CL_ConnectMessage( void )
{
	return scr_connectMessage;
}

static qboolean	scr_backdropFrozen = qfalse;
static int		scr_backdropW = 0;
static int		scr_backdropH = 0;

void SCR_ResetBackdropFreeze( void )
{
	scr_backdropFrozen = qfalse;
	scr_backdropW = 0;
	scr_backdropH = 0;
}

void SCR_DrawScreenField( stereoFrame_t stereoFrame ) {

	re.BeginFrame( stereoFrame );

	// THE INTERFACE MAY COVER THE SCREEN.
	//
	// Asked so that a level under an opaque screen is not rendered in full for
	// nobody. There was a second answer here until the old interface went, and
	// the two were or-ed together; there is one interface now. See
	// CL_RmlIsFullscreen.
	const qboolean uiFullscreen = CL_RmlIsFullscreen();
	const qboolean bVideo = (qboolean)( cls.state == CA_CINEMATIC
		|| CL_IsRunningInGameCinematic() || CL_InGameCinematicOnStandBy() );
	const qboolean wantBlur = ( cls.state == CA_ACTIVE && !bVideo && CL_RmlWantsBackdropBlur() )
		? qtrue : qfalse;

	if ( !wantBlur ) {
		if ( scr_backdropFrozen ) {
			scr_backdropFrozen = qfalse;
			scr_backdropW = 0;
			scr_backdropH = 0;
			if ( re.DrawBackdropBlur ) {
				re.DrawBackdropBlur( qfalse, 0.0f );
			}
		}
	} else if ( scr_backdropFrozen
		&& ( cls.glconfig.vidWidth != scr_backdropW || cls.glconfig.vidHeight != scr_backdropH ) ) {
		// Resolution changed while paused: re-capture once at the new size.
		scr_backdropFrozen = qfalse;
	}

	// if the menu is going to cover the entire screen, we
	// don't need to render anything under it (never suppress active cinematics).
	qboolean rmlFullScreenOverlay = qfalse;
	if ( !uiFullscreen || bVideo ) {
		switch( cls.state ) {
		default:
			Com_Error( ERR_FATAL, "SCR_DrawScreenField: bad cls.state" );
			break;
		case CA_CINEMATIC:
			SCR_FillSolidScreen( colorBlack );
			SCR_DrawCinematic();
			break;
		case CA_DISCONNECTED:
			CL_RmlLoadingDone();
			// force menu up
			//
			// Every frame, which is why CL_RmlSetActiveMenu treats "a document
			// is already up" as handled: setting it again here would put the
			// front screen back over whatever the player had navigated to,
			// sixty times a second.
			CL_RmlSetActiveMenu( "mainMenu" );
			break;
		case CA_CHALLENGING:
		case CA_CONNECTED:
			// connecting clients will only show the connection dialog
			//
			// The document shows the text: the two strings this client has
			// been collecting for twenty years reach a person now. What stood
			// here before painted a background and no words.
			rmlFullScreenOverlay = CL_RmlConnect();
			if ( !rmlFullScreenOverlay ) {
				SCR_FillSolidScreen( colorBlack );
				rmlFullScreenOverlay = qtrue;
			}
			break;
		case CA_LOADING:
		case CA_PRIMED:
			// UI-101: client RmlUi level loading screen (replaces cg_info.cpp).
			rmlFullScreenOverlay = CL_RmlLoading();
			if ( !rmlFullScreenOverlay ) {
				SCR_FillSolidScreen( colorBlack );
				rmlFullScreenOverlay = qtrue;
			}
			break;
		case CA_ACTIVE:
			CL_RmlLoadingDone();
			if (CL_IsRunningInGameCinematic() || CL_InGameCinematicOnStandBy())
			{
				SCR_FillSolidScreen( colorBlack );
				SCR_DrawCinematic();
			}
			else if ( wantBlur )
			{
				// UI-69: capture & Dual Kawase blur on the first pause frame, then
				// composite the frozen blurred pyramid on subsequent frames with 0 3D draws.
				if ( !scr_backdropFrozen ) {
					CL_CGameRendering( stereoFrame );
					if ( re.DrawBackdropBlur ) {
						re.DrawBackdropBlur( qtrue, 1.0f );
					}
					scr_backdropFrozen = qtrue;
					scr_backdropW = cls.glconfig.vidWidth;
					scr_backdropH = cls.glconfig.vidHeight;
				} else if ( re.DrawBackdropBlur ) {
					re.DrawBackdropBlur( qfalse, 1.0f );
				}
			}
			else
			{
				CL_CGameRendering( stereoFrame );
			}
			break;
		}
	}

	re.ProcessDissolve();

	// draw downloading progress bar

	// Bars first, so the interface draws over them and the scene, when there is
	// one, is not covered by them. Blurred freeze-frame, CIN-01 3D engine
	// cutscenes, and full-bleed RmlUi connect/loading overlays stay full-bleed (UI-69, UI-101, CIN-01).
	extern qboolean CL_IsRunningSpaceCinematic( void );
	if ( ( uiFullscreen || cls.state < CA_ACTIVE || bVideo ) && !wantBlur && !rmlFullScreenOverlay && !CL_IsRunningSpaceCinematic() ) {
		SCR_FillFrameMargins();
	}

	// Interface and console draw through RmlUi (UI-100).
	CL_RmlFrame();

	// debug graph can be drawn on top of anything
	if ( cl_debuggraph->integer || cl_timegraph->integer ) {
		SCR_DrawDebugGraph ();
	}
}

/*
==================
SCR_UpdateScreen

This is called every frame, and can also be called explicitly to flush
text to the screen.
==================
*/
// WHAT THE LOADING SCREEN COSTS, and it is asked because nine seconds are missing.
int	cl_loadScreenDraws;
int	cl_loadScreenMs;

// AND WHICH HALF OF THE FRAME - LOAD-04.
int64_t	cl_loadScreenBuildNs;
int64_t	cl_loadScreenPresentNs;
int		cl_loadScreenSkipped;

void SCR_UpdateScreen( void ) {
	static int	recursive;
	int			started;
	int64_t		mark;

	if ( !scr_initialized ) {
		return;				// not initialized yet
	}

	started = Sys_Milliseconds();
	mark = Sys_Nanoseconds();

	// load the ref / ui / cgame if needed
	CL_StartHunkUsers();

	if ( ++recursive > 2 ) {
		Com_Error( ERR_FATAL, "SCR_UpdateScreen: recursively called" );
	}
	recursive = qtrue;

	// If there is no VM, there are also no rendering commands issued. Stop the renderer in
	// that case.
	if ( cls.uiStarted )
	{
		// Keep client glconfig synced with live swapchain / fullscreen / render-scale changes
		// that happen inside vk_restart_swapchain without a full vid_restart.
		if ( re.GetGlconfig ) {
			re.GetGlconfig( &cls.glconfig );
		}

		// if running in stereo, we need to draw the frame twice
		if ( cls.glconfig.stereoEnabled ) {
			SCR_DrawScreenField( STEREO_LEFT );
			SCR_DrawScreenField( STEREO_RIGHT );
		} else {
			SCR_DrawScreenField( STEREO_CENTER );
		}

		cl_loadScreenBuildNs += Sys_Nanoseconds() - mark;
		mark = Sys_Nanoseconds();

		if ( com_speeds->integer ) {
			re.EndFrame( &time_frontend, &time_backend );
		} else {
			re.EndFrame( nullptr, nullptr );
		}

		cl_loadScreenPresentNs += Sys_Nanoseconds() - mark;
	}

	recursive = 0;

	// Counted always and cleared by whoever reads it. It is one subtraction on a
	// path that has just drawn a frame.
	cl_loadScreenDraws++;
	cl_loadScreenMs += Sys_Milliseconds() - started;
}


