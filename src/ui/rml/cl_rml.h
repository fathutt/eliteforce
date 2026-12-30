/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#pragma once

// RmlUi, brought up and taken down with the client.
//
// Nothing draws through it yet. What exists here is the part that has to be
// settled before anything can: the library builds, links, logs where the rest
// of the engine logs, and takes its time from the engine's clock rather than
// from the platform's.

// The name a font atlas travels under.
#define DF3_RML_FONT_PREFIX "dffont:"

void CL_RmlInit( void );
void CL_RmlShutdown( void );

// Whether the library is up. Every future caller has to ask, because a build
// with BuildRmlUi off compiles this file to a pair of empty functions and the
// answer is then always no.
qboolean CL_RmlActive( void );

// Draw whatever RmlUi has, this frame. Called from the screen's 2D pass, after
// the menu and before the console: the console is the thing that is read when
// everything else has failed and it goes on top of everything, including this.
void CL_RmlFrame( void );

// Whether the inspector has the mouse this frame. When it does, the pointer
// moves a cursor over the panel instead of turning the view, and mouse one goes
// to the document instead of firing. cl_inspector 2 is what turns that on -
// a debug panel that takes the mouse the moment it is visible would make the
// game unplayable while it is up, and a debug panel is for looking at something
// that is happening.
qboolean CL_RmlWantsMouse( void );

// Whether the console is on screen as a document rather than drawn the old way.
// False when RmlUi is off, when the document is missing, and when the console is
// shut - see the block beside rml_console in cl_rml.cpp.
qboolean CL_RmlConsoleShown( void );
void CL_RmlMouseMove( int dx, int dy );

// Where the pointer is, in the document's own space, and whether there is one to
// ask about. For the mouse-owner report: a lane that pushes a real mouse event
// through SDL has no other way to find out where the pointer ended up, and
// "the click did nothing" and "the click landed somewhere else" are different
// defects that look identical without it.
qboolean CL_RmlCursorPos( float *x, float *y );

// Whether a screen standing in for the menu should get the keyboard, and the
// handler. Returns true when the key was used, so the caller knows whether to
// pass it on. The inspector never takes the keyboard - see the note in the
// source - so this is only ever true while cl_rmlMenu names a document.
qboolean CL_RmlWantsKeys( void );
qboolean CL_RmlIsBinding( void );
qboolean CL_RmlKeyEvent( int key, qboolean down );

// Escape pressed with no screen up. False means the interface is not built in
// or refused - during a cutscene, for one - and the caller does what it would
// have done without a menu.
qboolean CL_RmlOpenMenu( qboolean inGame );

// The engine asking for a screen by name. False means there is no document by
// that name; see CL_RmlSetActiveMenu.
qboolean CL_RmlSetActiveMenu( const char *name );
void CL_RmlCloseImmediate( void );
void CL_RmlClearFailedMenu( void );
void CL_RmlMouseButton( int button, qboolean down );
void CL_RmlMouseWheel( float delta );
qboolean CL_RmlCursorInConsolePanel( void );

// Non-pausing radial weapon wheel overlay (UI-19).
qboolean CL_RmlWheelActive( void );
void CL_RmlWheelMouseMove( int dx, int dy );

// The renderer has gone away and is coming back. Every texture handle RmlUi
// holds is a shader index into a table that is about to be rebuilt, and every
// compiled mesh names one - so the context goes, and the next frame builds a
// new one. A document that survives a vid_restart is a document drawing with
// whatever shader ended up at that index.
void CL_RmlRendererLost( void );

// Dev hot reload hooks (ENG-14), called strictly on main thread outside frame.
qboolean CL_RmlHotReloadStyle( const char *vfsPath );
qboolean CL_RmlHotReloadDocument( const char *vfsPath );
void     CL_RmlReleaseTextures( void );

// The connection screen. True means a document drew it and the caller has
// nothing to do; false means the old interface still has this one.
qboolean CL_RmlConnect( void );

// Whether the screen that is up covers the window, so the world behind it need
// not be drawn. The DOCUMENT says, with fullscreen="1" on its body.
qboolean CL_RmlIsFullscreen( void );
// Whether the active in-game menu layer wants a blurred freeze-frame backdrop (UI-69).
qboolean CL_RmlWantsBackdropBlur( void );
void CL_RmlConnectDone( void );

// Level loading screen (UI-101, replaces cg_info.cpp).
qboolean CL_RmlLoading( void );
void CL_RmlLoadingDone( void );

// Opening title/crawl screen (UI-84), CIN-02 vector credits & UI-05 MSDF logo/title cards.
void CL_RmlCrawlStart( const char *introKey, const char *logoSprite,
	const char *titleKey, const char *bodyKey );
void CL_RmlCrawlStop( void );
qboolean CL_RmlCrawlActive( void );
void CL_RmlSetCreditsCard( const char *role, const char *title,
	const char *subtitle, const char *style, const char *align, float opacity,
	const char *icon = nullptr );
void CL_RmlShowTimedCreditsCard( int durationMs, const char *role, const char *title,
	const char *subtitle, const char *style, const char *align, const char *icon = nullptr );
void CL_RmlClearTimedCreditsCard( void );

// Subtitle overlay (UI-08): sets or clears the RmlUi subtitle document.
// Returns qtrue when RmlUi handled the subtitle; qfalse falls back to legacy captions.
qboolean CL_RmlSetSubtitle( const char *speaker, const char *text, qboolean inCamera );

// Automap fog-of-war savegame bridge (SAV-22 / MAP-04).
// Export returns byte count written (0 if no active fog for mapName);
// StagePending holds restored bits across loading-screen frames until CA_ACTIVE.
int  CL_RmlMapExportFog( const char *mapName, int *outNumClusters,
	unsigned char *outBits, int outCapacity );
void CL_RmlMapStagePendingFog( const char *mapName, int numClusters,
	const unsigned char *bits, int byteCount );
void CL_RmlMapClearPendingFog( void );

// The document standing in for the old menu, by path, or empty. Read by the
// screen: while it is set the old menu system does not draw, because two
// screens on top of each other is not a transitional state.
extern cvar_t *cl_rmlMenu;
