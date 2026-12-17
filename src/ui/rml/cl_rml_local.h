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

// Internal header shared across the RmlUi client modules (UI-96).
// Kept private to src/ui/rml/ -- engine callers include cl_rml.h.

#ifdef DF3_RMLUI
#include <RmlUi/Core.h>
#include <string>
#include <vector>
#endif

#include "client/client.h"
#include "cl_rml.h"
#include "client/cl_options.h"
#include "client/cl_icons.h"

// Saber catalog read-only queries (defined in cl_rml_model.cpp).
int				CL_SaberCount( void );
const char		*CL_SaberName( int saber );
int				CL_SaberIndex( const char *name );
const char		*CL_SaberProperName( const char *saberName );
saber_colors_t	CL_SaberColor( const char *name );
const char		*CL_SaberColorName( saber_colors_t color );

#ifdef DF3_RMLUI

// Console panel dimensions (in real pixels / scrollback rows).
#define CON_RML_ROWS			40
#define CON_RML_TEXT_PIXELS		16
#define CON_RML_PANEL_PIXELS	300

// Menu navigation stack depth and virtual design height.
#define MAX_MENU_DEPTH			8
#define RML_DESIGN_H			( (float)SCREEN_HEIGHT )

// Document z-index ordering.
#define RML_Z_MENU				"0"
#define RML_Z_CRAWL				"10"
#define RML_Z_TEST				"50"
#define RML_Z_INSPECTOR			"100"
#define RML_Z_CONSOLE			"200"
#define RML_Z_HUD				"-100"
#define RML_Z_ZOOM				"-95"
#define RML_Z_SELECT			"-90"
#define RML_Z_WHEEL				"-85"
#define RML_Z_SUBTITLES			"-80"

// Deferred DOM rebuild mask for clicks dispatched inside Df3OptionListener::ProcessEvent
// so SetInnerRML never destroys the event target mid-dispatch (UI-98).
enum {
	RML_DIRTY_CHARACTER	= ( 1u << 0 ),
	RML_DIRTY_FORCE		= ( 1u << 1 ),
	RML_DIRTY_MOVES		= ( 1u << 2 ),
	RML_DIRTY_DATAPAD	= ( 1u << 3 ),
	RML_DIRTY_BINDS		= ( 1u << 4 ),
};

// Shared RmlUi state (defined in cl_rml.cpp).
extern qboolean					rml_active;
extern cvar_t					*cl_hud;
extern cvar_t					*cl_hudTrace;
extern cvar_t					*cl_inspector;
extern Rml::Context				*rml_context;
extern Rml::ElementDocument		*rml_inspector;
extern Rml::ElementDocument		*rml_console;
extern qboolean					rml_console_tried;
extern Rml::ElementDocument		*rml_connect;
extern qboolean					rml_connect_tried;
extern Rml::ElementDocument		*rml_loading;
extern qboolean					rml_loading_tried;
extern Rml::ElementDocument		*rml_crawl;
extern int						rml_console_tab;
extern qboolean					rml_console_tabDirty;
extern Rml::ElementDocument		*rml_menu;
extern Rml::ElementDocument		*rml_menu_closing;
extern int64_t					rml_menu_closing_at;
extern char						rml_menu_closing_name[MAX_QPATH];
extern char						rml_menu_name[MAX_QPATH];
extern char						rml_menu_failed[MAX_QPATH];
extern qboolean					rml_menu_options;
extern qboolean					rml_inEvent;
extern unsigned					rml_menu_dirty;
extern char						rml_menu_focusAfter[MAX_QPATH];
extern std::vector<std::string>	rml_rows;
extern int						rml_menu_row;
extern char						rml_menu_back[MAX_MENU_DEPTH][MAX_QPATH];
extern int						rml_menu_depth;
extern qboolean					rml_menu_navigating;
extern float					rml_spaceW;
extern float					rml_spaceH;
extern float					rml_cursorX;
extern float					rml_cursorY;
extern int						rml_bindWait;
extern qboolean					rml_paused;
extern Rml::EventListener		*CL_RmlListener( void );

// Shared HUD/overlay document pointers (defined in cl_rml_hud.cpp).
extern Rml::ElementDocument		*rml_hud;
extern qboolean					rml_hud_tried;
extern Rml::ElementDocument		*rml_zoom;
extern qboolean					rml_zoom_tried;
extern Rml::ElementDocument		*rml_select;
extern qboolean					rml_select_tried;
extern Rml::ElementDocument		*rml_wheel;
extern qboolean					rml_wheel_tried;
extern Rml::ElementDocument		*rml_subtitles;
extern qboolean					rml_subtitles_tried;
extern std::string				rml_sub_text;
extern qboolean					rml_sub_dirty;

// Core DOM / navigation / localisation helpers (cl_rml.cpp).
qboolean				CL_RmlSpace( void );
void					CL_RmlEscape( const char *in, Rml::String &out );
Rml::String				CL_RmlEsc( const char *in );
void					CL_RmlSetText( Rml::ElementDocument *doc, const char *id, const char *text );
void					CL_RmlCollectRows( Rml::ElementDocument *doc );
const char				*CL_RmlDocumentFor( const char *document );
void					CL_RmlPruneDoors( Rml::Element *element );
void					CL_RmlGoto( const char *document );
void					CL_RmlBack( void );
const char				*CL_RmlText( const char *key );
void					CL_RmlLocaliseTree( Rml::Element *el );
void					CL_RmlFocusRow( int row );
void					CL_RmlFocusById( const char *id );
const df3IconSprite_t	*CL_RmlIconSprite( const char *name );

// Custom 3D model element registration (cl_rml_model.cpp).
void					CL_RmlRegisterElements( void );

// Screen builders, actions & binding helpers (cl_rml_screens.cpp).
const uiOption_t		*CL_RmlOptionFor( const char *cvar );
void					CL_RmlStepRow( const char *id, int direction );
void					CL_RmlFlushDirty( void );
qboolean				CL_RmlActivate( const char *id );
void					CL_RmlBuildOptions( Rml::ElementDocument *doc, const char *hostId,
							uiOptionSet_t set, qboolean grouped, int tab );
void					CL_RmlUpdateOptions( Rml::ElementDocument *doc, uiOptionSet_t set, qboolean named );
qboolean				CL_RmlBindKey( int key );
void					CL_RmlAssembleMenu( Rml::ElementDocument *doc, qboolean resetForceSpent );

// Console, inspector & bench commands (cl_rml_console.cpp).
void					CL_RmlBuildTabs( Rml::ElementDocument *doc );
void					CL_RmlConsole( void );
void					CL_RmlInspector( void );
void					CL_RmlClick_f( void );
void					CL_RmlDrag_f( void );
void					CL_RmlPoint_f( void );
void					CL_RmlRect_f( void );
void					CL_RmlStyle_f( void );
void					CL_RmlText_f( void );
void					CL_RmlKey_f( void );

// HUD, zoom/tactical overlays, selection overlay & subtitles (cl_rml_hud.cpp).
void					CL_RmlForgetLaterDocuments( void );
void					CL_RmlHudResetOnLeave( qboolean wantHud, qboolean wantSubtitles );
void					CL_RmlZoom( void );
void					CL_RmlSelect( void );
void					CL_RmlHud( void );
void					CL_RmlSubtitles( void );

// Radial weapon wheel (cl_rml_wheel.cpp).
void					CL_RmlWheelInit( void );
void					CL_RmlWheelFrame( void );
void					CL_RmlWheelForget( void );
void					CL_RmlWheelResetOnLeave( qboolean wantHud );

// Datapad 2D level map & fog-of-war (cl_rml_map.cpp).
void					CL_RmlMapInit( void );
void					CL_RmlRegisterMapElement( void );
void					CL_RmlMapUpdateFog( void );
void					CL_RmlMapAction( const char *action );
void					CL_RmlMapStatusText( char *out, size_t outSize );

#endif // DF3_RMLUI
