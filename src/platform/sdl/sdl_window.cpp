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

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include "core/qcommon.h"
#include "render/common/tr_types.h"
#include "platform/sys/sys_local.h"
#include "sdl_icon.h"

enum rserr_t
{
	RSERR_OK,

	RSERR_INVALID_FULLSCREEN,
	RSERR_INVALID_MODE,

	RSERR_UNKNOWN
};

static SDL_Window *screen = NULL;
static SDL_GLContext opengl_context;
static float displayAspect;
static qboolean vkLibraryLoaded = qfalse;

cvar_t *r_sdlDriver;
cvar_t *r_allowSoftwareGL;

// Window cvars
cvar_t	*r_fullscreen = 0;
cvar_t	*r_noborder;
cvar_t	*r_centerWindow;
cvar_t	*r_customwidth;
cvar_t	*r_customheight;
cvar_t	*r_swapInterval;
cvar_t	*r_stereo;
cvar_t	*r_mode;
cvar_t	*r_displayRefresh;

// Window surface cvars
cvar_t	*r_stencilbits;
cvar_t	*r_depthbits;
cvar_t	*r_colorbits;
cvar_t	*r_ignorehwgamma;
cvar_t  *r_ext_multisample;

/*
** R_GetModeInfo
*/
typedef struct vidmode_s
{
    const char *description;
    int         width, height;
} vidmode_t;

// The modes offered in the video menu.
//
// Raven's list started at 320x240, was ten-thirteenths 4:3, topped out at
// 2048x1536, and contained exactly one widescreen entry - 856x480, which is
// 16:9 in the sense that 856/480 is about 1.78 and in no other sense. It was
// written for monitors that no longer exist. This one starts at 720p, because
// below that the interface is not readable on any panel made this decade, and
// covers the shapes people actually own.
//
// The index is not stable across this change and cannot be: r_mode is an
// ordinal into this array, so a config that said 6 now means something else.
// That is why the default is -2 - use whatever the desktop is - and why anyone
// who has picked a resolution by hand will pick it again once. Custom sizes are
// still -1 with r_customWidth and r_customHeight, which is the escape hatch for
// anything not listed.
const vidmode_t r_vidModes[] = {
    // 16:9
    { "Mode  0: 1280x720  (16:9)",   1280,  720 },
    { "Mode  1: 1600x900  (16:9)",   1600,  900 },
    { "Mode  2: 1920x1080 (16:9)",   1920, 1080 },
    { "Mode  3: 2560x1440 (16:9)",   2560, 1440 },
    { "Mode  4: 3200x1800 (16:9)",   3200, 1800 },
    { "Mode  5: 3840x2160 (16:9)",   3840, 2160 },

    // 16:10
    { "Mode  6: 1280x800  (16:10)",  1280,  800 },
    { "Mode  7: 1680x1050 (16:10)",  1680, 1050 },
    { "Mode  8: 1920x1200 (16:10)",  1920, 1200 },
    { "Mode  9: 2560x1600 (16:10)",  2560, 1600 },

    // 21:9
    { "Mode 10: 2560x1080 (21:9)",   2560, 1080 },
    { "Mode 11: 3440x1440 (21:9)",   3440, 1440 },
    { "Mode 12: 5120x2160 (21:9)",   5120, 2160 },

    // 32:9 and 32:10 - the super ultrawides, which are two 16:9 panels wide.
    // An aspect of 3.56 is far enough outside anything this engine was built
    // for that it is worth listing explicitly rather than leaving to
    // r_customWidth: it is where a stretched interface stops being ugly and
    // starts being unusable, and where the cutscene framing policy in
    // the project backlog has to do its work.
    { "Mode 13: 3840x1080 (32:9)",   3840, 1080 },
    { "Mode 14: 5120x1440 (32:9)",   5120, 1440 },
    { "Mode 15: 7680x2160 (32:9)",   7680, 2160 },
    { "Mode 16: 3840x1200 (32:10)",  3840, 1200 }
};
static const int	s_numVidModes = ARRAY_LEN( r_vidModes );

// The desktop's own resolution. It was 4, which the comment beside it said was
// 640x480 and which was in fact 800x600 - the list had been edited and the
// comment had not. A fallback that is an index into a list that can change is
// the wrong kind of constant; "whatever the display already is" cannot go
// stale.
#define R_MODE_FALLBACK (-2)

qboolean R_GetModeInfo( int *width, int *height, int mode ) {
	const vidmode_t	*vm;

    if ( mode < -1 ) {
        // -2 is the desktop's resolution, which this function cannot answer -
        // it is decided against the display, in GLimp_SetMode.
        return qfalse;
	}
	if ( mode >= s_numVidModes ) {
		return qfalse;
	}

	if ( mode == -1 ) {
		*width = r_customwidth->integer;
		*height = r_customheight->integer;
		return qtrue;
	}

	vm = &r_vidModes[mode];

    *width  = vm->width;
    *height = vm->height;

    return qtrue;
}

int WIN_ModeCount( void ) {
	return s_numVidModes;
}

qboolean WIN_ModeSize( int mode, int *width, int *height ) {
	if ( mode < 0 || mode >= s_numVidModes ) {
		return qfalse;
	}
	if ( width ) {
		*width = r_vidModes[mode].width;
	}
	if ( height ) {
		*height = r_vidModes[mode].height;
	}
	return qtrue;
}

/*
** R_ModeList_f
*/
static void R_ModeList_f( void )
{
	int i;

	Com_Printf( "\n" );
	Com_Printf( "Mode -2: Use desktop resolution\n" );
	Com_Printf( "Mode -1: Use r_customWidth and r_customHeight variables\n" );
	for ( i = 0; i < s_numVidModes; i++ )
	{
		Com_Printf( "%s\n", r_vidModes[i].description );
	}
	Com_Printf( "\n" );
}

/*
===============
GLimp_Minimize

Minimize the game so that user is back at the desktop
===============
*/
void GLimp_Minimize(void)
{
	SDL_MinimizeWindow( screen );

	// Set it here rather than waiting for the window event. Under Vulkan the
	// renderer asks whether the window is minimized before it acquires a
	// swapchain image, and asking one frame too early means acquiring against
	// a zero extent.
	Cvar_SetValue( "com_minimized", 1 );
}

/*
===============
WIN_Resize

Resize the window in place to whatever r_mode and the custom size now say, and
report whether anything actually changed.

The renderer calls this when it notices one of those cvars move, and rebuilds
the swapchain afterwards. Before this existed the only answer was vid_restart -
the device, every pipeline, every texture, the UI and the client game, and a
level reload - for a change that moves a window.

It answers false for a mode it cannot resolve and for a size that is already the
size it is, so the caller can skip the rebuild rather than do a pointless one.
Fullscreen is left alone: WIN_Present already toggles that through SDL and has
for years.
===============
*/
qboolean WIN_Resize( glconfig_t *glConfig )
{
	int width = 0;
	int height = 0;

	if ( screen == NULL ) {
		return qfalse;
	}

	if ( r_mode->integer == -2 ) {
		SDL_DisplayID display = SDL_GetDisplayForWindow( screen );
		if ( !display ) {
			display = SDL_GetPrimaryDisplay();
		}
		const SDL_DisplayMode *dm = display ? SDL_GetDesktopDisplayMode( display ) : NULL;
		if ( !dm || dm->w <= 0 || dm->h <= 0 ) {
			Com_Printf( "r_mode -2 could not query desktop resolution\n" );
			return qfalse;
		}
		width = dm->w;
		height = dm->h;
	} else if ( !R_GetModeInfo( &width, &height, r_mode->integer ) ) {
		Com_Printf( "r_mode %i is not a mode this display has\n", r_mode->integer );
		return qfalse;
	}

	if ( width == glConfig->vidWidth && height == glConfig->vidHeight ) {
		return qfalse;
	}

	Com_Printf( "resizing the window to %d %d\n", width, height );

	SDL_SetWindowSize( screen, width, height );

	glConfig->vidWidth = width;
	glConfig->vidHeight = height;

	return qtrue;
}

qboolean WIN_SetFullscreen( glconfig_t *glConfig, qboolean fullscreen )
{
	if ( screen == NULL ) {
		return qfalse;
	}

	if ( fullscreen && Cvar_VariableIntegerValue( "in_nograb" ) ) {
		Com_Printf( "Fullscreen not allowed with in_nograb 1\n" );
		Cvar_Set( "r_fullscreen", "0" );
		if ( r_fullscreen ) {
			r_fullscreen->modified = qfalse;
		}
		return qfalse;
	}

	const bool isFullscreen = ( SDL_GetWindowFlags( screen ) & SDL_WINDOW_FULLSCREEN ) != 0;
	const bool wantFullscreen = ( fullscreen != qfalse );

	if ( wantFullscreen == isFullscreen ) {
		glConfig->isFullscreen = fullscreen;
		return qfalse;
	}

	if ( wantFullscreen ) {
		SDL_SetWindowFullscreenMode( screen, NULL );
	}

	if ( !SDL_SetWindowFullscreen( screen, wantFullscreen ) ) {
		Com_Printf( "WIN_SetFullscreen(%i) failed: %s\n", (int)wantFullscreen, SDL_GetError() );
		return qfalse;
	}

	glConfig->isFullscreen = fullscreen;

	if ( !wantFullscreen ) {
		int targetW = 0;
		int targetH = 0;
		if ( r_mode && r_mode->integer == -2 ) {
			SDL_DisplayID display = SDL_GetDisplayForWindow( screen );
			if ( !display ) {
				display = SDL_GetPrimaryDisplay();
			}
			const SDL_DisplayMode *dm = display ? SDL_GetDesktopDisplayMode( display ) : NULL;
			if ( dm && dm->w > 0 && dm->h > 0 ) {
				targetW = dm->w;
				targetH = dm->h;
			}
		} else if ( r_mode && R_GetModeInfo( &targetW, &targetH, r_mode->integer ) ) {
			// resolved from r_vidModes or custom size
		}
		if ( targetW > 0 && targetH > 0 ) {
			SDL_SetWindowSize( screen, targetW, targetH );
		}
	}

	int actualW = 0;
	int actualH = 0;
	if ( SDL_GetWindowSizeInPixels( screen, &actualW, &actualH ) && actualW > 0 && actualH > 0 ) {
		glConfig->vidWidth = actualW;
		glConfig->vidHeight = actualH;
	}

	IN_Restart();
	Com_Printf( "switching display to %s (%dx%d)\n",
		wantFullscreen ? "fullscreen" : "windowed", glConfig->vidWidth, glConfig->vidHeight );
	return qtrue;
}

void WIN_UpdateWindowIdentity( const char *title )
{
	if ( screen == NULL ) {
		return;
	}
	if ( title && title[0] ) {
		SDL_SetWindowTitle( screen, title );
	}
	const clientWindowIcon_t *windowIcon = Sys_ClientWindowIcon();
	if ( windowIcon ) {
		SDL_Surface *icon = SDL_CreateSurfaceFrom(
			windowIcon->width,
			windowIcon->height,
			SDL_PIXELFORMAT_RGBA32,
			(void *)windowIcon->pixel_data,
			windowIcon->bytes_per_pixel * windowIcon->width );
		if ( icon ) {
			SDL_SetWindowIcon( screen, icon );
			SDL_DestroySurface( icon );
		}
	}
}

void WIN_Present( window_t *window )
{
	if ( window->api == GRAPHICS_API_OPENGL )
	{
		SDL_GL_SwapWindow(screen);

		if ( r_swapInterval->modified )
		{
			r_swapInterval->modified = qfalse;
			if ( !SDL_GL_SetSwapInterval( r_swapInterval->integer ) )
			{
				Com_DPrintf( "SDL_GL_SetSwapInterval failed: %s\n", SDL_GetError() );
			}
		}
	}

	if ( r_fullscreen->modified )
	{
		bool	fullscreen;
		bool	needToToggle;
		bool	sdlToggled = qfalse;

		// Find out the current state
		fullscreen = (SDL_GetWindowFlags( screen ) & SDL_WINDOW_FULLSCREEN) != 0;

		if ( r_fullscreen->integer && Cvar_VariableIntegerValue( "in_nograb" ) )
		{
			Com_Printf( "Fullscreen not allowed with in_nograb 1\n" );
			Cvar_Set( "r_fullscreen", "0" );
			r_fullscreen->modified = qfalse;
		}

		// Is the state we want different from the current state?
		needToToggle = !!r_fullscreen->integer != fullscreen;

		if ( needToToggle )
		{
			// TRUE OR FALSE, and the flag is a bool rather than a set of
			// window flags: SDL3 decides between exclusive and borderless from
			// the fullscreen MODE set on the window - see
			// SDL_SetWindowFullscreenMode above - so this only says whether it
			// is fullscreen at all.
			sdlToggled = SDL_SetWindowFullscreen( screen, r_fullscreen->integer != 0 );

			// SDL_WM_ToggleFullScreen didn't work, so do it the slow way
			if ( !sdlToggled )
				Cbuf_AddText( "vid_restart\n" );

			IN_Restart();
		}

		r_fullscreen->modified = qfalse;
	}
}

/*
===============
GLimp_CompareModes
===============
*/
static int GLimp_CompareModes( const void *a, const void *b )
{
	const float ASPECT_EPSILON = 0.001f;
	SDL_Rect *modeA = (SDL_Rect *)a;
	SDL_Rect *modeB = (SDL_Rect *)b;
	float aspectA = (float)modeA->w / (float)modeA->h;
	float aspectB = (float)modeB->w / (float)modeB->h;
	int areaA = modeA->w * modeA->h;
	int areaB = modeB->w * modeB->h;
	float aspectDiffA = fabs( aspectA - displayAspect );
	float aspectDiffB = fabs( aspectB - displayAspect );
	float aspectDiffsDiff = aspectDiffA - aspectDiffB;

	if( aspectDiffsDiff > ASPECT_EPSILON )
		return 1;
	else if( aspectDiffsDiff < -ASPECT_EPSILON )
		return -1;
	else
		return areaA - areaB;
}

/*
===============
GLimp_DetectAvailableModes
===============
*/
static bool GLimp_DetectAvailableModes(void)
{
	int i, j;
	char buf[ MAX_STRING_CHARS ] = { 0 };
	SDL_Rect *modes;
	int numModes = 0;

	// A DISPLAY IS AN ID, NOT AN INDEX, and the modes come back as an array
	// rather than one at a time by number.
	//
	// SDL2 numbered displays 0..n-1 and asked for mode i of display d; SDL3
	// hands out a stable SDL_DisplayID and SDL_GetFullscreenDisplayModes gives
	// the whole list at once, which has to be freed. The index was never
	// anything this code kept - it asked for it and used it immediately - so
	// nothing above this function changes.
	const SDL_DisplayID display = SDL_GetDisplayForWindow( screen );
	if ( !display )
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: Couldn't get window display, no resolutions detected: %s\n", SDL_GetError() );
		return false;
	}

	// THE DESKTOP'S MODE, not the window's.
	//
	// SDL_GetWindowFullscreenMode - what SDL_GetWindowDisplayMode became -
	// answers NULL for a windowed window, which is every window this asks
	// about, so its format could not be the one to compare against. The
	// desktop's is what the old call fell back to reporting anyway.
	const SDL_DisplayMode *windowMode = SDL_GetDesktopDisplayMode( display );

	if( !windowMode )
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: Couldn't get the desktop display mode, no resolutions detected (%s).\n", SDL_GetError() );
		return false;
	}

	int numDisplayModes = 0;
	SDL_DisplayMode **displayModes = SDL_GetFullscreenDisplayModes( display, &numDisplayModes );

	if ( !displayModes )
		Com_Error( ERR_FATAL, "SDL_GetFullscreenDisplayModes() FAILED (%s)", SDL_GetError() );

	modes = (SDL_Rect *)SDL_calloc( (size_t)numDisplayModes, sizeof( SDL_Rect ) );
	if ( !modes )
		Com_Error( ERR_FATAL, "Out of memory" );

	for( i = 0; i < numDisplayModes; i++ )
	{
		const SDL_DisplayMode mode = *displayModes[ i ];

		if( !mode.w || !mode.h )
		{
			Com_Printf( "Display supports any resolution\n" );
			SDL_free( modes );
			SDL_free( displayModes );
			return true;
		}

		if( windowMode->format != mode.format )
			continue;

		// SDL can give the same resolution with different refresh rates.
		// Only list resolution once.
		for( j = 0; j < numModes; j++ )
		{
			if( mode.w == modes[ j ].w && mode.h == modes[ j ].h )
				break;
		}

		if( j != numModes )
			continue;

		modes[ numModes ].w = mode.w;
		modes[ numModes ].h = mode.h;
		numModes++;
	}

	if( numModes > 1 )
		qsort( modes, numModes, sizeof( SDL_Rect ), GLimp_CompareModes );

	for( i = 0; i < numModes; i++ )
	{
		const char *newModeString = va( "%ux%u ", modes[ i ].w, modes[ i ].h );

		if( strlen( newModeString ) < (int)sizeof( buf ) - strlen( buf ) )
			Q_strcat( buf, sizeof( buf ), newModeString );
		else
			Com_Printf( "Skipping mode %ux%u, buffer too small\n", modes[ i ].w, modes[ i ].h );
	}

	if( *buf )
	{
		buf[ strlen( buf ) - 1 ] = 0;
		Com_Printf( "Available modes: '%s'\n", buf );
		Cvar_Set( "r_availableModes", buf );
	}

	SDL_free( modes );
	SDL_free( displayModes );
	return true;
}

/*
===============
GLimp_SetMode
===============
*/
static rserr_t GLimp_SetMode(glconfig_t *glConfig, const windowDesc_t *windowDesc, const char *windowTitle, int mode, qboolean fullscreen, qboolean noborder)
{
	int perChannelColorBits;
	int colorBits, depthBits, stencilBits;
	int samples;
	int i = 0;
	SDL_Surface *icon = NULL;
	// A WINDOW IS SHOWN UNLESS IT SAYS OTHERWISE, so the flag that used to say
	// so is gone. SDL_WINDOW_HIDDEN is the one that exists now.
	SDL_WindowFlags flags = 0;
	SDL_DisplayMode desktopMode;
	SDL_DisplayID display = 0;

	switch ( windowDesc->api )
	{
		case GRAPHICS_API_OPENGL:	flags |= SDL_WINDOW_OPENGL;	break;
		case GRAPHICS_API_VULKAN:	flags |= SDL_WINDOW_VULKAN;	break;
		default:												break;
	}

	Com_Printf( "Initializing display\n");

	const clientWindowIcon_t *windowIcon = Sys_ClientWindowIcon();

	// A PIXEL FORMAT BY NAME, not four channel masks.
	//
	// SDL2 took the masks and worked out which format they described; SDL3
	// takes the format. The icon is four bytes per pixel in memory order R, G,
	// B, A - which is what the two mask arrangements below were spelling out,
	// once per endianness - and SDL_PIXELFORMAT_RGBA32 is the name for exactly
	// that on either.
	icon = SDL_CreateSurfaceFrom(
		windowIcon->width,
		windowIcon->height,
		SDL_PIXELFORMAT_RGBA32,
		(void *)windowIcon->pixel_data,
		windowIcon->bytes_per_pixel * windowIcon->width );

	// If a window exists, note which display it is on
	if ( screen != NULL )
	{
		display = SDL_GetDisplayForWindow( screen );
		if ( !display )
		{
			Com_DPrintf( "SDL_GetDisplayForWindow() failed: %s\n", SDL_GetError() );
		}
	}

	if ( !display )
		display = SDL_GetPrimaryDisplay();

	// THE MODE IS BORROWED, NOT COPIED OUT.
	//
	// SDL3 answers with a pointer into its own list; SDL2 filled in a struct.
	// It is copied here rather than kept, because what happens to that list
	// when a display is unplugged is SDL's business and this is read across
	// window creation.
	{
		const SDL_DisplayMode *desktop = display ? SDL_GetDesktopDisplayMode( display ) : NULL;

		if( desktop )
		{
			desktopMode = *desktop;
			displayAspect = (float)desktopMode.w / (float)desktopMode.h;

			Com_Printf( "Display aspect: %.3f\n", displayAspect );
		}
		else
		{
			Com_Memset( &desktopMode, 0, sizeof( SDL_DisplayMode ) );

			Com_Printf( "Cannot determine display aspect, assuming 1.333\n" );
		}
	}

	Com_Printf( "...setting mode %d:", mode );

	if (mode == -2)
	{
		// use desktop video resolution
		if( desktopMode.h > 0 )
		{
			glConfig->vidWidth = desktopMode.w;
			glConfig->vidHeight = desktopMode.h;
		}
		else
		{
			glConfig->vidWidth = 640;
			glConfig->vidHeight = 480;
			Com_Printf( "Cannot determine display resolution, assuming 640x480\n" );
		}

		//glConfig.windowAspect = (float)glConfig.vidWidth / (float)glConfig.vidHeight;
	}
	else if ( !R_GetModeInfo( &glConfig->vidWidth, &glConfig->vidHeight, /*&glConfig.windowAspect,*/ mode ) )
	{
		Com_Printf( " invalid mode\n" );
		SDL_DestroySurface( icon );
		return RSERR_INVALID_MODE;
	}
	Com_Printf( " %d %d\n", glConfig->vidWidth, glConfig->vidHeight);

	// WHERE THE WINDOW GOES IS DECIDED AFTER IT EXISTS.
	//
	// SDL2 took a position in SDL_CreateWindow; SDL3 does not, so the two
	// numbers are worked out here and applied with SDL_SetWindowPosition once
	// the window is up. Nought means "leave it where the platform put it",
	// which is what SDL_WINDOWPOS_UNDEFINED used to say.
	int centreX = 0, centreY = 0;
	qboolean centre = qfalse;

	if( r_centerWindow->integer && !fullscreen )
	{
		centreX = ( desktopMode.w / 2 ) - ( glConfig->vidWidth / 2 );
		centreY = ( desktopMode.h / 2 ) - ( glConfig->vidHeight / 2 );
		centre = qtrue;
	}

	// Destroy existing state if it exists
	if( opengl_context != NULL )
	{
		SDL_GL_DestroyContext( opengl_context );
		opengl_context = NULL;
	}

	if( screen != NULL )
	{
		int oldX = 0, oldY = 0;

		SDL_GetWindowPosition( screen, &oldX, &oldY );
		Com_DPrintf( "Existing window at %dx%d before being destroyed\n", oldX, oldY );
		SDL_DestroyWindow( screen );
		screen = NULL;
	}

	if( fullscreen )
	{
#ifdef MACOS_X
        flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
#else
        flags |= SDL_WINDOW_FULLSCREEN;
#endif
		glConfig->isFullscreen = qtrue;
	}
	else
	{
		if( noborder )
			flags |= SDL_WINDOW_BORDERLESS;

		glConfig->isFullscreen = qfalse;
	}

	colorBits = r_colorbits->integer;
	if ((!colorBits) || (colorBits >= 32))
		colorBits = 24;

	if (!r_depthbits->integer)
		depthBits = 24;
	else
		depthBits = r_depthbits->integer;

	stencilBits = r_stencilbits->integer;
	samples = r_ext_multisample->integer;

	if ( windowDesc->api == GRAPHICS_API_OPENGL )
	{
		for (i = 0; i < 16; i++)
		{
			int testColorBits, testDepthBits, testStencilBits;

			// 0 - default
			// 1 - minus colorBits
			// 2 - minus depthBits
			// 3 - minus stencil
			if ((i % 4) == 0 && i)
			{
				// one pass, reduce
				switch (i / 4)
				{
					case 2 :
						if (colorBits == 24)
							colorBits = 16;
						break;
					case 1 :
						if (depthBits == 24)
							depthBits = 16;
						else if (depthBits == 16)
							depthBits = 8;
					case 3 :
						if (stencilBits == 24)
							stencilBits = 16;
						else if (stencilBits == 16)
							stencilBits = 8;
				}
			}

			testColorBits = colorBits;
			testDepthBits = depthBits;
			testStencilBits = stencilBits;

			if ((i % 4) == 3)
			{ // reduce colorBits
				if (testColorBits == 24)
					testColorBits = 16;
			}

			if ((i % 4) == 2)
			{ // reduce depthBits
				if (testDepthBits == 24)
					testDepthBits = 16;
				else if (testDepthBits == 16)
					testDepthBits = 8;
			}

			if ((i % 4) == 1)
			{ // reduce stencilBits
				if (testStencilBits == 24)
					testStencilBits = 16;
				else if (testStencilBits == 16)
					testStencilBits = 8;
				else
					testStencilBits = 0;
			}

			if (testColorBits == 24)
				perChannelColorBits = 8;
			else
				perChannelColorBits = 4;

			SDL_GL_SetAttribute( SDL_GL_RED_SIZE, perChannelColorBits );
			SDL_GL_SetAttribute( SDL_GL_GREEN_SIZE, perChannelColorBits );
			SDL_GL_SetAttribute( SDL_GL_BLUE_SIZE, perChannelColorBits );
			SDL_GL_SetAttribute( SDL_GL_DEPTH_SIZE, testDepthBits );
			SDL_GL_SetAttribute( SDL_GL_STENCIL_SIZE, testStencilBits );

			SDL_GL_SetAttribute( SDL_GL_MULTISAMPLEBUFFERS, samples ? 1 : 0 );
			SDL_GL_SetAttribute( SDL_GL_MULTISAMPLESAMPLES, samples );

			if ( windowDesc->gl.majorVersion )
			{
				int compactVersion = windowDesc->gl.majorVersion * 100 + windowDesc->gl.minorVersion * 10;

				SDL_GL_SetAttribute( SDL_GL_CONTEXT_MAJOR_VERSION, windowDesc->gl.majorVersion );
				SDL_GL_SetAttribute( SDL_GL_CONTEXT_MINOR_VERSION, windowDesc->gl.minorVersion );

				if ( windowDesc->gl.profile == GLPROFILE_ES || compactVersion >= 320 )
				{
					int profile;
					switch ( windowDesc->gl.profile )
					{
					default:
					case GLPROFILE_COMPATIBILITY:
						profile = SDL_GL_CONTEXT_PROFILE_COMPATIBILITY;
						break;

					case GLPROFILE_CORE:
						profile = SDL_GL_CONTEXT_PROFILE_CORE;
						break;

					case GLPROFILE_ES:
						profile = SDL_GL_CONTEXT_PROFILE_ES;
						break;
					}

					SDL_GL_SetAttribute( SDL_GL_CONTEXT_PROFILE_MASK, profile );
				}
			}

			if ( windowDesc->gl.contextFlags & GLCONTEXT_DEBUG )
			{
				SDL_GL_SetAttribute( SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_DEBUG_FLAG );
			}

			if(r_stereo->integer)
			{
				glConfig->stereoEnabled = qtrue;
				SDL_GL_SetAttribute(SDL_GL_STEREO, 1);
			}
			else
			{
				glConfig->stereoEnabled = qfalse;
				SDL_GL_SetAttribute(SDL_GL_STEREO, 0);
			}

			SDL_GL_SetAttribute( SDL_GL_DOUBLEBUFFER, 1 );
			SDL_GL_SetAttribute( SDL_GL_ACCELERATED_VISUAL, !r_allowSoftwareGL->integer );

			// NO POSITION. SDL3 creates a window where the platform puts one
			// and SDL_SetWindowPosition moves it afterwards; the two
			// SDL_WINDOWPOS_UNDEFINED arguments that used to be here said
			// exactly that and now have nowhere to say it.
			if( ( screen = SDL_CreateWindow( windowTitle,
					glConfig->vidWidth, glConfig->vidHeight, flags ) ) == NULL )
			{
				Com_DPrintf( "SDL_CreateWindow failed: %s\n", SDL_GetError( ) );
				continue;
			}

#ifndef MACOS_X
			SDL_SetWindowIcon( screen, icon );
#endif

			if( fullscreen )
			{
				SDL_DisplayMode mode;

				switch( testColorBits )
				{
					case 16: mode.format = SDL_PIXELFORMAT_RGB565; break;
					case 24: mode.format = SDL_PIXELFORMAT_RGB24;  break;
					default: Com_DPrintf( "testColorBits is %d, can't fullscreen\n", testColorBits ); continue;
				}

				mode.w = glConfig->vidWidth;
				mode.h = glConfig->vidHeight;
				mode.refresh_rate = (float)r_displayRefresh->integer;
				mode.displayID = display;

				glConfig->displayFrequency = r_displayRefresh->integer;

				// FULLSCREEN MODE, and the name says which of the two things it
				// is. SDL2's SDL_SetWindowDisplayMode set the mode a window
				// would take when it went fullscreen; SDL3 calls that
				// SDL_SetWindowFullscreenMode, which is what it always meant.
				if( !SDL_SetWindowFullscreenMode( screen, &mode ) )
				{
					Com_DPrintf( "SDL_SetWindowFullscreenMode failed: %s\n", SDL_GetError( ) );
					continue;
				}
			}

			if( ( opengl_context = SDL_GL_CreateContext( screen ) ) == NULL )
			{
				Com_Printf( "SDL_GL_CreateContext failed: %s\n", SDL_GetError( ) );
				continue;
			}

			if ( !SDL_GL_SetSwapInterval( r_swapInterval->integer ) )
			{
				Com_DPrintf( "SDL_GL_SetSwapInterval failed: %s\n", SDL_GetError() );
			}

			glConfig->colorBits = testColorBits;
			glConfig->depthBits = testDepthBits;
			glConfig->stencilBits = testStencilBits;

			Com_Printf( "Using %d color bits, %d depth, %d stencil display.\n",
					glConfig->colorBits, glConfig->depthBits, glConfig->stencilBits );
			break;
		}

		if (opengl_context == NULL) {
			SDL_DestroySurface(icon);
			return RSERR_UNKNOWN;
		}
	}
	else
	{
		// Just create a regular window. Vulkan comes through here: there is no
		// context to negotiate and no format to fall back on, so the loop above
		// has nothing to do - the swapchain format is chosen by the renderer
		// against what the surface reports, not by the window.
		if( ( screen = SDL_CreateWindow( windowTitle,
				glConfig->vidWidth, glConfig->vidHeight, flags ) ) == NULL )
		{
			Com_Printf( "SDL_CreateWindow failed: %s\n", SDL_GetError( ) );
			SDL_DestroySurface( icon );
			return RSERR_INVALID_MODE;
		}

#ifndef MACOS_X
		SDL_SetWindowIcon( screen, icon );
#endif
		if( fullscreen )
		{
			// NULL still means "whatever the desktop is doing", which is what
			// borderless fullscreen wants.
			if( !SDL_SetWindowFullscreenMode( screen, NULL ) )
			{
				Com_DPrintf( "SDL_SetWindowFullscreenMode failed: %s\n", SDL_GetError( ) );
			}
		}

		// Nothing negotiated these, but glConfig is what the rest of the engine
		// reads, so it gets what was asked for rather than zeroes.
		glConfig->colorBits = colorBits;
		glConfig->depthBits = depthBits;
		glConfig->stencilBits = stencilBits;
	}

	SDL_DestroySurface( icon );

	// AND NOW IT CAN BE MOVED, because now there is a window to move.
	if( centre && screen )
		SDL_SetWindowPosition( screen, centreX, centreY );

	if (!GLimp_DetectAvailableModes())
	{
		return RSERR_UNKNOWN;
	}

	return RSERR_OK;
}

/*
===============
GLimp_StartDriverAndSetMode
===============
*/
static qboolean GLimp_StartDriverAndSetMode(glconfig_t *glConfig, const windowDesc_t *windowDesc, int mode, qboolean fullscreen, qboolean noborder)
{
	rserr_t err;

	if (!SDL_WasInit(SDL_INIT_VIDEO))
	{
		const char *driverName;

		if (!SDL_Init(SDL_INIT_VIDEO))
		{
			Com_Printf( "SDL_Init( SDL_INIT_VIDEO ) FAILED (%s)\n", SDL_GetError());
			return qfalse;
		}

		driverName = SDL_GetCurrentVideoDriver();

		if (!driverName)
		{
			Com_Error( ERR_FATAL, "No video driver initialized" );
			return qfalse;
		}

		Com_Printf( "SDL using driver \"%s\"\n", driverName );
		Cvar_Set( "r_sdlDriver", driverName );
	}

	// DISPLAYS COME BACK AS A LIST, and the list has to be freed. Asking for
	// the count alone is asking for the list and throwing it away, which is
	// what this does - the answer wanted here is "is there a screen at all".
	{
		int numDisplays = 0;
		SDL_DisplayID *displays = SDL_GetDisplays( &numDisplays );

		SDL_free( displays );

		if ( numDisplays <= 0 )
		{
			Com_Error( ERR_FATAL, "SDL_GetDisplays() FAILED (%s)", SDL_GetError() );
		}
	}

	if (fullscreen && Cvar_VariableIntegerValue( "in_nograb" ) )
	{
		Com_Printf( "Fullscreen not allowed with in_nograb 1\n");
		Cvar_Set( "r_fullscreen", "0" );
		r_fullscreen->modified = qfalse;
		fullscreen = qfalse;
	}

	err = GLimp_SetMode(glConfig, windowDesc, Com_WindowTitle(), mode, fullscreen, noborder);

	switch ( err )
	{
		case RSERR_INVALID_FULLSCREEN:
			Com_Printf( "...WARNING: fullscreen unavailable in this mode\n" );
			return qfalse;
		case RSERR_INVALID_MODE:
			Com_Printf( "...WARNING: could not set the given mode (%d)\n", mode );
			return qfalse;
		case RSERR_UNKNOWN:
			Com_Printf( "...ERROR: no display modes could be found.\n" );
			return qfalse;
		default:
			break;
	}

	return qtrue;
}

window_t WIN_Init( const windowDesc_t *windowDesc, glconfig_t *glConfig )
{
	Cmd_AddCommand("modelist", R_ModeList_f);
	Cmd_AddCommand("minimize", GLimp_Minimize);

	r_sdlDriver			= Cvar_Get( "r_sdlDriver",			"",			CVAR_ROM,
		"written by the engine with the SDL video driver in use" );
	r_allowSoftwareGL	= Cvar_Get( "r_allowSoftwareGL",	"0",		CVAR_ARCHIVE_ND|CVAR_LATCH ,
		"an OpenGL hint; the Vulkan window never takes that branch" );

	// Window cvars
	r_fullscreen		= Cvar_Get( "r_fullscreen",			"0",		CVAR_ARCHIVE ,
		"0 windowed, non-zero fullscreen" );
	r_noborder			= Cvar_Get( "r_noborder",			"0",		CVAR_ARCHIVE|CVAR_LATCH ,
		"1 makes a windowed window borderless" );
	r_centerWindow		= Cvar_Get( "r_centerWindow",		"0",		CVAR_ARCHIVE|CVAR_LATCH ,
		"centre the window on the desktop instead of using vid_xpos and vid_ypos" );
	r_customwidth		= Cvar_Get( "r_customwidth",		"1600",		CVAR_ARCHIVE ,
		"window width in pixels, used when r_mode is -1" );
	r_customheight		= Cvar_Get( "r_customheight",		"1024",		CVAR_ARCHIVE ,
		"window height in pixels, used when r_mode is -1" );
	r_swapInterval		= Cvar_Get( "r_swapInterval",		"0",		CVAR_ARCHIVE_ND ,
		"how frames are presented: 0 immediate, 1 vsync, 2 relaxed vsync, 3 mailbox" );
	r_stereo			= Cvar_Get( "r_stereo",				"0",		CVAR_ARCHIVE_ND|CVAR_LATCH ,
		"asks SDL for a stereo pixel format; the OpenGL window path only" );
	// Not latched any more, these three. A latched cvar keeps its old value until
	// the renderer is torn down and rebuilt, which is precisely the thing the
	// ladder in RE_BeginFrame exists to stop being necessary: the window can be
	// resized where it stands and the swapchain rebuilt against it. See
	// WIN_Resize below and the r_mode block in RE_BeginFrame.
	r_mode				= Cvar_Get( "r_mode",				"-2",		CVAR_ARCHIVE ,
		"window size: -2 the desktop, -1 r_customwidth by r_customheight, 0 and up a mode from the list" );
	r_displayRefresh	= Cvar_Get( "r_displayRefresh",		"0",		CVAR_LATCH ,
		"refresh rate in Hz; the OpenGL path only, Vulkan prints it and moves on" );
	Cvar_CheckRange( r_displayRefresh, 0, 240, qtrue );

	// Window render surface cvars
	// NOUGHT, AND THAT IS SHD-13.
	//
	// This renderer has no reader for a stencil buffer. fill_depth_stencil_state
	// sets stencilTestEnable to VK_FALSE for every pipeline it builds and says
	// so in as many words: the one technique that used the buffer was shadow
	// volumes, and they went with the OpenGL renderer.
	//
	// What eight was still buying: a depth attachment created as D24_UNORM_S8
	// rather than X8_D24, a VK_IMAGE_ASPECT_STENCIL_BIT on every transition of
	// it, a stencil clear at the top of the frame and a stencil store at the
	// bottom. No pixels, no memory - a packed 24-bit depth is four bytes either
	// way - just work done on an aspect nobody reads.
	//
	// It is a cvar and not a deletion because a stencil is how several ordinary
	// techniques are done (portals, decals, outlines), and the day one of them
	// arrives the buffer should come back by setting this rather than by
	// re-deriving why it went. Every branch that reads glConfig.stencilBits is
	// already written for nought - see get_depth_format, vk_attachments and
	// vk_frame - and this is the first build in which any of them runs.
	r_stencilbits		= Cvar_Get( "r_stencilbits",		"0",		CVAR_ARCHIVE_ND|CVAR_LATCH ,
		"stencil bits asked for; non-zero makes the depth attachment carry stencil" );
	r_depthbits			= Cvar_Get( "r_depthbits",			"0",		CVAR_ARCHIVE_ND|CVAR_LATCH ,
		"depth buffer bits: 16 asks for D16, anything else gives D24" );
	r_colorbits			= Cvar_Get( "r_colorbits",			"0",		CVAR_ARCHIVE_ND|CVAR_LATCH ,
		"reported colour depth in bits, 0 means 24" );
	r_ignorehwgamma		= Cvar_Get( "r_ignorehwgamma",		"0",		CVAR_ARCHIVE_ND|CVAR_LATCH ,
		"1 never sets a hardware gamma ramp" );
	// NOT latched, and this is the registration that decides it. A cvar's flags
	// are the union of every Cvar_Get for that name, so the renderer un-latching
	// it in tr_init.cpp counts for nothing while this line still latches it: the
	// value the player sets goes to latchedString and r_ext_multisample->integer
	// keeps the old number until a vid_restart. The MSAA lane saw exactly that -
	// "using 4x" after setting 0 - and the renderer was innocent.
	r_ext_multisample	= Cvar_Get( "r_ext_multisample",	"0",		CVAR_ARCHIVE_ND ,
		"multisample count: 0 off, else rounded to 2, 4 or 8 and clamped to the device" );
	Cvar_Get( "r_availableModes", "", CVAR_ROM ,
		"written by the engine with the fullscreen modes it found; read by nothing here" );

	// Null-GPU headless mode (--null-gpu / r_nullGpu 1): use SDL's built-in
	// dummy video driver so no X11/Xvfb display and no Vulkan surface are
	// required, while input and event subsystems still initialise normally.
	if ( Cvar_VariableIntegerValue( "r_nullGpu" ) ) {
		if ( !SDL_WasInit( SDL_INIT_VIDEO ) ) {
			SDL_SetHint( SDL_HINT_VIDEO_DRIVER, "dummy" );
			if ( !SDL_Init( SDL_INIT_VIDEO ) ) {
				Com_Error( ERR_FATAL, "SDL_Init( SDL_INIT_VIDEO ) with dummy driver FAILED (%s)", SDL_GetError() );
			}
			const char *driverName = SDL_GetCurrentVideoDriver();
			Com_Printf( "SDL using driver \"%s\" (null-gpu)\n", driverName ? driverName : "dummy" );
			Cvar_Set( "r_sdlDriver", driverName ? driverName : "dummy" );
		}

		if ( !screen ) {
			screen = SDL_CreateWindow( Com_WindowTitle(), 1280, 720, 0 );
			if ( !screen ) {
				Com_Error( ERR_FATAL, "SDL_CreateWindow (null-gpu) FAILED (%s)", SDL_GetError() );
			}
		}

		glConfig->vidWidth = 1280;
		glConfig->vidHeight = 720;
		glConfig->colorBits = 24;
		glConfig->depthBits = 24;
		glConfig->stencilBits = 0;
		glConfig->maxTextureSize = 2048;
		glConfig->deviceSupportsGamma = qfalse;
		glConfig->renderer_string = "DF3 NullRenderer (--null-gpu)";

		IN_Init( screen );

		window_t window = {};
		window.api = windowDesc->api;
		return window;
	}

	// Create the window and set up the context
	if(!GLimp_StartDriverAndSetMode( glConfig, windowDesc, r_mode->integer,
										(qboolean)r_fullscreen->integer, (qboolean)r_noborder->integer ))
	{
		if( r_mode->integer != R_MODE_FALLBACK )
		{
			Com_Printf( "Setting r_mode %d failed, falling back on r_mode %d\n", r_mode->integer, R_MODE_FALLBACK );

			if (!GLimp_StartDriverAndSetMode( glConfig, windowDesc, R_MODE_FALLBACK, qfalse, qfalse ))
			{
				// Nothing worked, give up
				Com_Error( ERR_FATAL, "GLimp_Init() - could not load OpenGL subsystem" );
			}
		}
	}

	// HARDWARE GAMMA IS GONE FROM SDL, and this is where that has to be said.
	//
	// SDL2 had SDL_SetWindowBrightness and SDL_SetWindowGammaRamp; both were
	// removed in SDL3 because on every modern platform they either did nothing
	// or changed the gamma of the whole desktop, which is not a thing a game
	// should be able to do. So the answer to "does this device support gamma"
	// is now no, always - and it is the honest answer rather than a regression:
	// the ramp this engine used to set was applied to the desktop on X11 and
	// ignored on Wayland.
	//
	// What the engine does with a no is what it already did on a machine that
	// said no: r_gamma is applied in the shader, on the frame, which is where
	// it belongs. See RE_SetColorMappings.
	glConfig->deviceSupportsGamma = qfalse;

	// This depends on SDL_INIT_VIDEO, hence having it here
	IN_Init( screen );

	// window_t is only really useful for Windows if the renderer wants to create a D3D context.
	window_t window = {};

	window.api = windowDesc->api;

#if defined(_WIN32)
	// THE NATIVE HANDLE IS A WINDOW PROPERTY NOW.
	//
	// SDL2 answered this with SDL_SysWMinfo: a versioned struct, a union of
	// every platform's handle and a subsystem tag to say which arm was live.
	// SDL3 removed the whole mechanism - header, struct, tag and call - and
	// replaced it with named properties on the window, so there is one lookup
	// and no union to get wrong.
	//
	// NULL is a legitimate answer and is what the field already held: only a
	// renderer that wants to make a D3D context off our window ever reads it,
	// and neither of ours does.
	window.handle = SDL_GetPointerProperty( SDL_GetWindowProperties( screen ),
		SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL );
#endif

	return window;
}

/*
===============
GLimp_Shutdown
===============
*/
void WIN_Shutdown( void )
{
	Cmd_RemoveCommand("modelist");
	Cmd_RemoveCommand("minimize");

	IN_Shutdown();

	if ( opengl_context ) {
		SDL_GL_DestroyContext( opengl_context );
		opengl_context = NULL;
	}

	if ( screen ) {
		SDL_DestroyWindow( screen );
		screen = NULL;
	}

	SDL_QuitSubSystem( SDL_INIT_VIDEO );
}

void GLimp_EnableLogging( qboolean enable )
{
}

void GLimp_LogComment( const char *comment )
{
}

void WIN_SetGamma( glconfig_t *glConfig, byte red[256], byte green[256], byte blue[256] )
{
	Uint16 table[3][256];
	int i, j;

	if( !glConfig->deviceSupportsGamma || r_ignorehwgamma->integer > 0 )
		return;

	for (i = 0; i < 256; i++)
	{
		table[0][i] = ( ( ( Uint16 ) red[i] ) << 8 ) | red[i];
		table[1][i] = ( ( ( Uint16 ) green[i] ) << 8 ) | green[i];
		table[2][i] = ( ( ( Uint16 ) blue[i] ) << 8 ) | blue[i];
	}

	// THE WINDOWS 2000 GAMMA CLAMP USED TO BE HERE, and it is gone with the
	// ramp it was clamping.
	//
	// It asked GetVersionEx whether this was NT 5 or newer and, if so, held the
	// lower half of the ramp down - a restriction that Windows put on ramps
	// twenty-five years ago. There is no ramp any more: SDL3 removed the call,
	// deviceSupportsGamma is false, and this function returns above. Keeping a
	// version check on a deprecated API to condition an unreachable loop is
	// three kinds of dead at once.
	//
	// It also compiled only by accident. GetVersionEx and OSVERSIONINFO come
	// from windows.h, which nothing here includes - SDL_syswm.h used to drag it
	// in, and that header went out with SDL2. That is how this file broke the
	// MSVC build while every local sweep stayed green.

	// enforce constantly increasing
	for (j = 0; j < 3; j++)
	{
		for (i = 1; i < 256; i++)
		{
			if (table[j][i] < table[j][i-1])
				table[j][i] = table[j][i-1];
		}
	}

	// AND NOWHERE TO PUT IT. See the note beside deviceSupportsGamma above:
	// SDL3 has no gamma ramp call, so this function is only ever reached with
	// deviceSupportsGamma false and returns at the top. The table is still
	// built because the arithmetic in it - the clamp, the enforced increase - is
	// the description of what a ramp has to be, and whoever puts gamma back
	// (through the swapchain's colour space, which is where it belongs) will
	// want it.
	Com_DPrintf( "WIN_SetGamma: SDL3 has no hardware gamma ramp; "
		"r_gamma is applied in the frame instead\n" );
}

void *WIN_GL_GetProcAddress( const char *proc )
{
	// Same cast as the Vulkan loader below and for the same reason: SDL3 hands
	// back a function pointer by its own type, and turning one of those into a
	// void * is not a conversion C++ does implicitly.
	return (void *)(uintptr_t)SDL_GL_GetProcAddress( proc );
}

qboolean WIN_GL_ExtensionSupported( const char *extension )
{
	return SDL_GL_ExtensionSupported( extension ) ? qtrue : qfalse;
}

/*
===============
WIN_VK_IsMinimized

A minimized window has an extent of zero, and a swapchain cannot be created for
one. com_minimized is maintained by the event loop, but the flags are the truth,
so a set com_minimized is confirmed against them - the event that clears it can
arrive a frame late, and a frame of not presenting is a frame of not presenting.
===============
*/
qboolean WIN_VK_IsMinimized( void )
{
	if ( com_minimized->integer )
	{
		const SDL_WindowFlags flags = screen ? SDL_GetWindowFlags( screen ) : 0;

		if ( ( flags & SDL_WINDOW_MINIMIZED ) || ( flags & SDL_WINDOW_HIDDEN ) )
			return qtrue;

		Cvar_SetValue( "com_minimized", 0 );
	}

	return qfalse;
}

/*
===============
WIN_VK_GetInstanceProcAddress

The loader comes from SDL rather than from a linked libvulkan, so this is the
single entry point the renderer bootstraps volk from.
===============
*/
void *WIN_VK_GetInstanceProcAddress( void )
{
	// TRUE ON SUCCESS, and it used to be nought on success - which is why the
	// test is inverted rather than merely rewritten.
	if ( !SDL_Vulkan_LoadLibrary( NULL ) )
	{
		Com_Printf( S_COLOR_RED "SDL_Vulkan_LoadLibrary failed: %s\n", SDL_GetError() );
		return NULL;
	}
	vkLibraryLoaded = qtrue;

	// A FUNCTION POINTER, NOT A void *, and the cast is through the one that
	// keeps the standard happy: converting a function pointer to an object
	// pointer is not something C++ promises anything about, so it goes through
	// its own type. The renderer casts it straight back to a
	// PFN_vkGetInstanceProcAddr.
	SDL_FunctionPointer loader = SDL_Vulkan_GetVkGetInstanceProcAddr();

	return (void *)(uintptr_t)loader;
}

qboolean WIN_VK_CreateSurface( VkInstance instance, VkSurfaceKHR *surface )
{
	// AN ALLOCATOR IN THE MIDDLE. SDL3 takes the VkAllocationCallbacks the
	// surface should be created with; NULL is the default allocator, which is
	// what SDL2 used and what this engine uses everywhere else.
	if ( !SDL_Vulkan_CreateSurface( screen, instance, NULL, surface ) )
	{
		Com_Printf( S_COLOR_RED "SDL_Vulkan_CreateSurface failed: %s\n", SDL_GetError() );
		// Not VK_NULL_HANDLE: this file does not have the Vulkan headers, and a
		// zero of the handle's own type is the same value either way it is
		// spelled - pointer on 64-bit targets, integer on the rest.
		*surface = (VkSurfaceKHR)0;
		return qfalse;
	}

	return qtrue;
}

/*
===============
WIN_VK_DestroyWindow

The Vulkan renderer never calls WIN_Shutdown, so this is where the window goes
away. It is only reached with the surface and the instance already destroyed -
the renderer tears those down first - which is what makes unloading the loader
here safe.
===============
*/
void WIN_VK_DestroyWindow( void )
{
	WIN_Shutdown();

	if ( vkLibraryLoaded ) {
		SDL_Vulkan_UnloadLibrary();
		vkLibraryLoaded = qfalse;
	}
}
