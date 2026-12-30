/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// RmlUi core lifecycle, input, navigation, frame loop and hot-reload (UI-96).

#include "cl_rml_local.h"
#include "rml_turbolift.h"
#include "rml_text.h"
#include "client/cl_binds.h"
#include "client/vmachine.h"
#include "audio/snd_public.h"
#include "core/game_desc.h"
#include "engine/api/datapad.h"
#include <cmath>

extern void CL_RmlRefreshDialogue( Rml::ElementDocument *doc );
extern bool CL_RmlConsumeDialogRefresh( void );

extern qboolean SG_GameAllowedToSaveHere( qboolean inCamera );

#ifdef DF3_RMLUI

// The system interface: time and messages, and nothing else.
//
// Rml::SystemInterface also offers clipboard, cursor and translation hooks.
// None is overridden here, because each of them is a decision about behaviour
// and this file is not the place to make one silently - the defaults do
// nothing, which is visible, and a hook that half works is not.
class Df3RmlSystemInterface : public Rml::SystemInterface
{
public:
	bool	countingParseErrors = false;
	int		parseErrorCount = 0;

	// SECONDS, and the engine's own clock rather than the platform's.
	//
	// RmlUi animates and times transitions off this. Taking it from the
	// platform would mean the interface kept moving while the engine was
	// stopped in a load or a breakpoint, which is exactly the difference
	// between an interface that pauses with the game and one that does not.
	double GetElapsedTime() override
	{
		// Use com_frameTime (updated once per frame by Com_EventLoop) instead of
		// Com_Microseconds() so RmlUi never pumps events or touches the journal
		// out-of-band during playback/recording (FND-91 / DET-03).
		return (double)com_frameTime * 1e-6;
	}

	bool LogMessage( Rml::Log::Type type, const Rml::String &message ) override
	{
		switch ( type )
		{
		case Rml::Log::LT_ALWAYS:
		case Rml::Log::LT_ERROR:
		case Rml::Log::LT_ASSERT:
			if ( countingParseErrors && ( type == Rml::Log::LT_ERROR || type == Rml::Log::LT_ASSERT ) ) {
				++parseErrorCount;
			}
			Com_Printf( S_COLOR_RED "RmlUi: %s\n", message.c_str() );
			break;
		case Rml::Log::LT_WARNING:
			Com_Printf( S_COLOR_YELLOW "RmlUi: %s\n", message.c_str() );
			break;
		default:
			Com_DPrintf( "RmlUi: %s\n", message.c_str() );
			break;
		}

		// False would abort the process on an assert. The engine has its own
		// idea of what is fatal and an interface library does not get to
		// overrule it.
		return true;
	}
};

static Df3RmlSystemInterface	rml_system;
qboolean					rml_active = qfalse;

// The lever the bench pulls. Nothing in the game turns this on: it exists so
// that a lane can ask "did a document reach the frame" without a menu having
// been ported first, and so that the answer is a picture rather than a claim.
static cvar_t					*cl_rmlTest = nullptr;

// THE HEAD-UP DISPLAY, drawn here instead of in cgame.
//
// A cvar rather than a straight replacement, and only for as long as both
// exist: cgame reads it too and stands down when it is on, so exactly one
// display draws and exactly one reports the trace. The commit that deletes the
// old display deletes this with it.
cvar_t					*cl_hud = nullptr;
cvar_t					*cl_hudTrace = nullptr;

// The inspector panel, which is a tool rather than a test: off by default,
// turned on by whoever is looking at something.
cvar_t					*cl_inspector = nullptr;

// A document to draw instead of the old menu, by name.
//
// This is the migration switch, not a test hook: for as long as both interfaces
// exist, "draw this screen the new way" has to be one thing somebody can say.
// It takes a path rather than a boolean because the screens arrive one at a
// time and each of them is a file.
cvar_t							*cl_rmlMenu = nullptr;

// Whether escape opens the new screens instead of the old ones.
//
// The other half of cl_rmlMenu, and a cvar for the same reason: for as long as
// both interfaces exist, "which one does the escape key reach" has to be one
// thing somebody can say. It goes away with the old menu, not before.
static qboolean					rml_test_shown = qfalse;
static Rml::ElementDocument		*rml_test_doc;

// Declared here and defined further down, beside the code that owns them.
// CL_RmlShutdown has to clear both and it is at the top of the file with the
// rest of the lifetime.
Rml::Context				*rml_context;
Rml::ElementDocument		*rml_inspector;

// The console, drawn as a document.
Rml::ElementDocument		*rml_console;
qboolean					rml_console_tried;

// The connection screen, and the same not-a-cache rule as the console: an
// install with no base/rml gets the old one and one line saying so, rather
// than that line sixty times a second.
Rml::ElementDocument		*rml_connect;
qboolean					rml_connect_tried;
Rml::ElementDocument		*rml_loading;
qboolean					rml_loading_tried;
static Rml::ElementDocument	*rml_credits = nullptr;
static qboolean					rml_credits_tried = qfalse;
static bool						rml_credits_visible = false;
static bool						rml_credits_dirty = false;
static std::string				rml_cred_role;
static std::string				rml_cred_title;
static std::string				rml_cred_sub;
static std::string				rml_cred_icon;
static std::string				rml_cred_style = "starring";
static std::string				rml_cred_align = "bottom-left";
static float					rml_cred_opacity = 0.0f;
static bool						rml_cred_show_skip = true;
// Timed title/logo card state driven by cin_title / Morpheus titlecard (UI-05).
static bool						rml_cred_timed_active = false;
static int64_t					rml_cred_timed_last_us = 0;
static int64_t					rml_cred_timed_elapsed_us = 0;
static int						rml_cred_timed_dur_ms = 0;
static std::string				rml_cred_timed_role;
static std::string				rml_cred_timed_title;
static std::string				rml_cred_timed_sub;
static std::string				rml_cred_timed_style;
static std::string				rml_cred_timed_align;
static std::string				rml_cred_timed_icon;

// How many rows of scrollback the panel shows.

// The console's two sizes, IN REAL PIXELS rather than in the units the document
// is laid out in.

// Which tab of the drawer is showing. A panel of a dozen rows was read at a
// glance; a panel meant to carry every setting this engine has is a wall unless
// it is divided, and the table already carries the division - one group name per
// row. So the tab strip is that column read the other way up, and adding a
// setting under a new heading adds a tab without anything here knowing.
int						rml_console_tab;

// Set when the tab changed and cleared when the panel has been rebuilt.
//
// Rebuilding inside the click would be rebuilding the element tree from inside
// an event dispatched over that same tree, which is the shape that turns a
// click into a crash. The rebuild happens on the next frame instead, where
// nothing is walking anything.
qboolean					rml_console_tabDirty;
Rml::ElementDocument		*rml_menu;

// The screen that is fading out, and when it started. See CL_RmlMenu.
Rml::ElementDocument		*rml_menu_closing;
int64_t					rml_menu_closing_at;
char						rml_menu_closing_name[MAX_QPATH];
char						rml_menu_name[MAX_QPATH];
char						rml_menu_failed[MAX_QPATH];
qboolean					rml_menu_options;

// Deferred DOM rebuild mask for clicks dispatched inside Df3OptionListener::ProcessEvent
// so SetInnerRML never destroys the event target mid-dispatch (UI-98).
qboolean					rml_inEvent;
unsigned					rml_menu_dirty;
char						rml_menu_focusAfter[MAX_QPATH];

// The rows of the screen that is up, in document order, and which one the
// keyboard is on.
//
// Stored dynamically rather than capped at 64 so JA Controls (67 rows) and
// large save lists never drop trailing rows or Back (UI-98).
std::vector<std::string>	rml_rows;
int						rml_menu_row = -1;

// Where escape goes back to.
//
// cl_rmlMenu stays the one answer to "which screen is up" - this is only the
// history behind it, and it is written ONLY by the two functions that navigate.
// A screen named from the console clears it, because a person who typed a
// document name did not arrive from anywhere and "back" would be a lie.
char						rml_menu_back[MAX_MENU_DEPTH][MAX_QPATH];
int						rml_menu_depth;
qboolean					rml_menu_navigating;

// THE DESIGN BOX AND THE SPACE, which are two different things, and telling
// them apart is the whole of why this interface stopped being pillarboxed.

float					rml_spaceW;
float					rml_spaceH;

// The cursor, in the same space the document is laid out in.
float					rml_cursorX;
float					rml_cursorY;

// How long a screen takes to arrive and to leave, in milliseconds.
static cvar_t					*cl_rmlFade;
// Whether in-game menus blur the frozen world backdrop (UI-69).
static cvar_t					*r_menuBlur;

// Explicit UI layer policy table (UI-69): one source of truth for z-order,
// input capture, and backdrop blur eligibility across all RmlUi layers.
typedef struct rmlLayerPolicy_s {
	const char	*name;
	const char	*zIndex;
	qboolean	wantsKeys;
	qboolean	wantsMouse;
	qboolean	blursBackdrop;
} rmlLayerPolicy_t;

static const rmlLayerPolicy_t rml_layers[] = {
	{ "hud",       RML_Z_HUD,       qfalse, qfalse, qfalse },
	{ "zoom",      RML_Z_ZOOM,      qfalse, qfalse, qfalse },
	{ "wheel",     RML_Z_WHEEL,     qfalse, qfalse, qfalse },
	{ "subtitles", RML_Z_SUBTITLES, qfalse, qfalse, qfalse },
	{ "menu",      RML_Z_MENU,      qtrue,  qtrue,  qtrue  },
	{ "test",      RML_Z_TEST,      qfalse, qfalse, qfalse },
	{ "inspector", RML_Z_INSPECTOR, qfalse, qfalse, qfalse },
	{ "console",   RML_Z_CONSOLE,   qfalse, qtrue,  qfalse },
};

static const rmlLayerPolicy_t *CL_RmlLayerPolicy( const char *name )
{
	for ( size_t i = 0; i < ARRAY_LEN( rml_layers ); ++i ) {
		if ( !strcmp( rml_layers[i].name, name ) ) {
			return &rml_layers[i];
		}
	}
	return nullptr;
}

static int CL_RmlFadeMs( void )
{
	if ( !cl_rmlFade || cl_rmlFade->integer < 0 ) {
		return 0;
	}

	return ( cl_rmlFade->integer > 5000 ) ? 5000 : cl_rmlFade->integer;
}

// Written by the two files beside this one. Declared here rather than in a
// header because nothing outside this trio has any business holding either.
Rml::RenderInterface *CL_RmlRenderInterface( void );
void CL_RmlRenderReset( void );
Rml::FontEngineInterface *CL_RmlFontEngine( void );
Rml::FileInterface *CL_RmlFileInterface( void );


// CL_RmlSpace
qboolean CL_RmlSpace( void )
{
	float w = 0.0f, h = 0.0f;

	if ( !re.Get2DSpace ) {
		return qfalse;
	}

	re.Get2DSpace( &w, &h );

	if ( w < 1.0f || h < 1.0f ) {
		return qfalse;
	}

	if ( w == rml_spaceW && h == rml_spaceH ) {
		return qtrue;
	}

	// The pointer, kept where it was in PROPORTION rather than in units. A
	// cursor left at unit 800 when the space narrows to 640 is off the screen,
	// and one clamped to the edge has silently moved somewhere the person did
	// not put it. Centred the first time, when there is no old space to be a
	// fraction of.
	if ( rml_spaceW > 0.0f && rml_spaceH > 0.0f ) {
		rml_cursorX *= w / rml_spaceW;
		rml_cursorY *= h / rml_spaceH;
	} else {
		rml_cursorX = w * 0.5f;
		rml_cursorY = h * 0.5f;
	}

	rml_spaceW = w;
	rml_spaceH = h;

	if ( rml_context ) {
		rml_context->SetDimensions( Rml::Vector2i( (int)w, (int)h ) );
		rml_context->SetDensityIndependentPixelRatio( h / RML_DESIGN_H );
	}

	// SAID OUT LOUD, every time it changes, and the width is the whole point of
	// saying it: a context 640 wide would mean the interface is being laid out
	Com_Printf( "RmlUi: context %ix%i, window %ix%i\n",
		(int)w, (int)h, cls.glconfig.vidWidth, cls.glconfig.vidHeight );

	return qtrue;
}

// The custom elements, registered after Rml::Initialise. Declared here and
// defined beside the elements themselves, further down.

// Defined next to the last of the documents it forgets; see there.

static std::string rml_campaignGame;
static df3::CampaignConfig rml_campaignCfg;
static bool rml_campaignValid = false;

const df3::CampaignConfig *CL_RmlCampaignConfig( void )
{
	if ( !Com_GameChosen() ) {
		rml_campaignValid = false;
		rml_campaignGame.clear();
		return nullptr;
	}
	const char *gid = Com_GameId();
	const std::string curGame = ( gid && gid[0] ) ? gid : "";
	if ( curGame.empty() ) {
		rml_campaignValid = false;
		rml_campaignGame.clear();
		return nullptr;
	}
	if ( rml_campaignValid && rml_campaignGame == curGame ) {
		return &rml_campaignCfg;
	}
	rml_campaignGame = curGame;
	rml_campaignValid = false;
	rml_campaignCfg = df3::CampaignConfig{};

	auto readVfs = []( const std::string &rel, std::string &outText, std::string & ) -> bool {
		void *buf = nullptr;
		const long len = FS_ReadFile( rel.c_str(), &buf );
		if ( len <= 0 || !buf ) {
			return false;
		}
		outText.assign( static_cast<const char *>( buf ), static_cast<size_t>( len ) );
		FS_FreeFile( buf );
		return true;
	};

	std::string err;
	if ( df3::LoadCampaignConfigVfs( readVfs, rml_campaignCfg, err ) ) {
		rml_campaignCfg.gameId = curGame;
		rml_campaignValid = true;
		if ( !rml_campaignCfg.hubCvar.empty() ) {
			Cvar_Get( rml_campaignCfg.hubCvar.c_str(), "1", CVAR_ARCHIVE,
				"current campaign episode for ship hub dispatch" );
		}
		return &rml_campaignCfg;
	}
	return nullptr;
}

void CL_RmlInit( void )
{
	if ( rml_active )
		return;

	cl_rmlTest = Cvar_Get( "cl_rmlTest", "0", CVAR_TEMP,
		"draw a built-in RmlUi document over the frame; for the bench" );
	// ON BY DEFAULT NOW, AND ARCHIVED, because there is no longer a second
	// display for it to choose between: cgame draws none. What it means has
	// changed with that - it used to say "here rather than in cgame" and now
	// says "draw it at all", which is the job cg_drawHUD used to do for the
	// half of itself that was the display. A person who wants a clean frame
	// for a screenshot sets it to 0 and gets one.
	cl_hud = Cvar_Get( "cl_hud", "1", 0,
		"draw the head-up display" );

	// AND THE TRACE HAS A LEVER, WHICH IT DID NOT WHEN IT ARRIVED.
	//
	// cgame's version was behind cg_hudTrace from the day it was written; the
	// client's copy was not, and printed a line on every change in every
	// build. Nobody noticed because it only prints when a number moves and the
	// bench wanted the lines - which is exactly how a debug print ships.
	cl_hudTrace = Cvar_Get( "cl_hudTrace", "0", CVAR_TEMP,
		"print one line whenever the head-up display's numbers change" );
	cl_inspector = Cvar_Get( "cl_inspector", "0", CVAR_TEMP,
		"renderer inspector panel: 0 off, 1 shown, 2 shown and taking the mouse" );

	cl_rmlMenu = Cvar_Get( "cl_rmlMenu", "", CVAR_TEMP,
		"an RML document to draw instead of the old menu, by path" );
	// cl_rmlEscape was here: the switch that decided which of the two
	// interfaces escape opened. It defaulted to off, because the old one was
	// what shipped, and every screen moved across was compared by turning it on
	// and looking at both. There is one interface now, so there is nothing to
	// choose between and the switch would be a way to turn the menu OFF - which
	// is not a setting anybody wants.
	cl_rmlFade = Cvar_Get( "cl_rmlFade", "120", CVAR_ARCHIVE,
		"milliseconds a menu screen takes to fade in and out; 0 for none" );
	r_menuBlur = Cvar_Get( "r_menuBlur", "1", CVAR_ARCHIVE,
		"blur the frozen game world behind in-game menus (0 off, 1 on)" );

	Cmd_AddCommand( "turbolift", []() {
		if ( cls.state != CA_ACTIVE ) {
			return;
		}
		const df3::CampaignConfig *cfg = CL_RmlCampaignConfig();
		if ( cfg && !cfg->turbolift.stops.empty() ) {
			Cvar_Set( "cl_rmlMenu", "rml/turbolift.rml" );
		}
	} );

	// UI-05: Timed vector MSDF logo / title card over in-level or console-blocked cutscenes.
	// Usage: cin_title <duration_ms> <role> <title> [subtitle] [style] [align] [icon]
	Cmd_AddCommand( "cin_title", []() {
		if ( Cmd_Argc() < 4 ) {
			Com_Printf( "usage: cin_title <duration_ms> <role> <title> [subtitle] [style] [align] [icon]\n" );
			return;
		}
		const int durMs = atoi( Cmd_Argv( 1 ) );
		const char *role = Cmd_Argv( 2 );
		const char *title = Cmd_Argv( 3 );
		const char *sub = ( Cmd_Argc() > 4 ) ? Cmd_Argv( 4 ) : "";
		const char *style = ( Cmd_Argc() > 5 ) ? Cmd_Argv( 5 ) : "cinema";
		const char *align = ( Cmd_Argc() > 6 ) ? Cmd_Argv( 6 ) : "center";
		const char *icon = ( Cmd_Argc() > 7 ) ? Cmd_Argv( 7 ) : "";
		CL_RmlShowTimedCreditsCard( durMs, role, title, sub, style, align, icon );
	} );
	Cmd_AddCommand( "cin_title_clear", []() {
		CL_RmlClearTimedCreditsCard();
	} );

	Cmd_AddCommand( "inspector_click", CL_RmlClick_f );
	Cmd_AddCommand( "inspector_key", CL_RmlKey_f );
	Cmd_AddCommand( "inspector_drag", CL_RmlDrag_f );
	Cmd_AddCommand( "inspector_rect", CL_RmlRect_f );
	Cmd_AddCommand( "inspector_point", CL_RmlPoint_f );
	Cmd_AddCommand( "inspector_text", CL_RmlText_f );
	Cmd_AddCommand( "inspector_style", CL_RmlStyle_f );

	Rml::SetSystemInterface( &rml_system );
	Rml::SetFileInterface( CL_RmlFileInterface() );
	Rml::SetRenderInterface( CL_RmlRenderInterface() );
	Rml::SetFontEngineInterface( CL_RmlFontEngine() );

	if ( !Rml::Initialise() )
	{
		Com_Printf( S_COLOR_RED "RmlUi: Initialise() failed\n" );
		return;
	}

	CL_RmlRegisterElements();
	CL_RmlWheelInit();
	CL_RmlMapInit();

	rml_active = qtrue;

	// The version, from the library rather than from a constant here. A number
	// written down in two places is a number that disagrees with itself the
	// first time one of them moves.
	Com_Printf( "RmlUi: %s initialised, drawing through the engine's own fonts\n",
		Rml::GetVersion().c_str() );
}

void CL_RmlShutdown( void )
{
	if ( !rml_active )
		return;

	Cmd_RemoveCommand( "inspector_click" );
	Cmd_RemoveCommand( "inspector_key" );
	Cmd_RemoveCommand( "inspector_drag" );
	Cmd_RemoveCommand( "inspector_rect" );
	Cmd_RemoveCommand( "inspector_point" );
	Cmd_RemoveCommand( "inspector_text" );
	Cmd_RemoveCommand( "inspector_style" );

	rml_active = qfalse;
	if ( rml_context ) {
		Rml::RemoveContext( rml_context->GetName() );
		rml_context = nullptr;
	}
	rml_inspector = nullptr;
	rml_test_doc = nullptr;
	rml_test_shown = qfalse;
	rml_console = nullptr;
	rml_console_tried = qfalse;
	rml_connect = nullptr;
	rml_connect_tried = qfalse;
	rml_loading = nullptr;
	rml_loading_tried = qfalse;
	rml_credits = nullptr;
	rml_credits_tried = qfalse;
	rml_credits_visible = false;
	rml_credits_dirty = false;
	rml_menu = nullptr;
	rml_menu_closing = nullptr;
	rml_menu_name[0] = '\0';
	rml_menu_closing_name[0] = '\0';
	rml_menu_failed[0] = '\0';
	rml_menu_dirty = 0;
	rml_menu_focusAfter[0] = '\0';
	rml_rows.clear();
	rml_menu_row = -1;
	rml_campaignValid = false;
	rml_campaignGame.clear();
	CL_RmlForgetLaterDocuments();
	CL_RmlWheelForget();
	Rml::Shutdown();
	CL_RmlRenderReset();

	// The interface outlives Shutdown deliberately: it is a file static, and
	// RmlUi keeps the pointer it was given until something replaces it. An
	// interface owned by whatever is being torn down is the shape that cost
	// three crashes on the Hunk_Clear window.
	Com_Printf( "RmlUi: shut down\n" );
}

qboolean CL_RmlActive( void )
{
	return rml_active;
}

/*
=================
CL_RmlFrame

One context, drawn at the virtual screen's size.

The document is built from a string rather than read from a file, and it is
here rather than in base/ because what it proves is the PATH: that a context
updates, that the font engine lays a line of text out, that the render
interface's meshes reach the frame. An asset would prove the same thing plus
the file system, and would also be the thing somebody deleted.
=================
*/

// Two boxes and a line of text. The colours are chosen to be findable rather
// than pretty: nothing else on the bench frame is either of them.
static const char *rml_test_document =
	"<rml><head><style>"
	"body { font-family: franklin_medium; font-size: 24px; color: #33ccff; }"
	"div#a { position: absolute; left: 40px; top: 40px; width: 120px; height: 60px;"
	" background-color: #ff00ff; }"
	"div#b { position: absolute; left: 40px; top: 120px; width: 200px; height: 40px;"
	" background-color: #00ff66; }"
	"</style></head><body>"
	"<div id=\"a\"></div><div id=\"b\">DF3</div>"
	"</body></rml>";

// The inspector panel, and now the settings screen, are the same list of
// settings drawn two ways. The list is in cl_options.cpp; what is here is the
// drawing, the clicking and the reading back.

void CL_RmlEscape( const char *in, Rml::String &out )
{
	df3::rml_escape_append( in, out );
}

Rml::String CL_RmlEsc( const char *in )
{
	return df3::rml_escape( in );
}

void CL_RmlSetText( Rml::ElementDocument *doc, const char *id, const char *text )
{
	Rml::Element *element = doc->GetElementById( id );

	if ( element ) {
		const Rml::String escaped = CL_RmlEsc( text );
		if ( element->GetInnerRML() == escaped ) {
			return;
		}
		element->SetInnerRML( escaped );
	}
}

// What a row does, whether it was clicked or Enter was pressed on it.
//
// One function for both, because "what this row means" is a property of the row
// and not of how it was reached. Two copies of this list is how a screen ends up
// doing one thing to the mouse and another to the keyboard.

static void CL_RmlCollectRow( Rml::Element *element )
{
	if ( !element ) {
		return;
	}

	const Rml::String id = element->GetId();

	if ( !id.empty() && element->IsClassSet( "opt" ) ) {
		rml_rows.push_back( id );
	}

	for ( int i = 0; i < element->GetNumChildren(); i++ ) {
		CL_RmlCollectRow( element->GetChild( i ) );
	}
}

void CL_RmlCollectRows( Rml::ElementDocument *doc )
{
	rml_rows.clear();
	rml_menu_row = -1;

	CL_RmlCollectRow( doc );
}

// Forward, remembering where from.
//
// A stack rather than one previous screen: menus nest - settings has controls
// under it, and load has a confirmation - and one slot would send escape from
// three levels down to the top in one step, silently.
// CL_RmlDocumentFor
const char *CL_RmlDocumentFor( const char *document )
{
	// FMT-10: per-game RML documents live in data/<id>/rml/<name>.rml and
	// shadow platform defaults in assets/rml/<name>.rml by VFS layer order.
	// No game-name branching is needed here.
	return document;
}


// CL_RmlPruneDoors
void CL_RmlPruneDoors( Rml::Element *element )
{
	if ( !element ) {
		return;
	}

	// Children first and BACKWARDS, because removing one moves the rest. The
	// forwards version skipped every second dead row, which on a screen with
	// two of them in a row looks like the rule half working.
	for ( int i = (int)element->GetNumChildren() - 1; i >= 0; i-- ) {
		CL_RmlPruneDoors( element->GetChild( i ) );
	}

	const Rml::String id = element->GetId();

	if ( id == "goto_games" ) {
		df3DiscoveredGame_t probe[2];
		if ( Com_ListDiscoveredGames( probe, 2 ) > 1 ) {
			return;
		}
		Rml::Element *parent = element->GetParentNode();
		if ( parent ) {
			parent->RemoveChild( element );
		}
		return;
	}

	if ( id == "goto_turbolift" ) {
		const df3::CampaignConfig *cfg = CL_RmlCampaignConfig();
		if ( DF3_IsTurboliftAvailable( cfg, Cvar_VariableString( "mapname" ) ) ) {
			return;
		}
		Rml::Element *parent = element->GetParentNode();
		if ( parent ) {
			parent->RemoveChild( element );
		}
		return;
	}

	if ( id.compare( 0, 5, "goto_" ) != 0 ) {
		return;
	}

	const Rml::String want = "rml/" + id.substr( 5 ) + ".rml";

	// Both places, in the order the loader tries them.
	if ( FS_ReadFile( CL_RmlDocumentFor( want.c_str() ), nullptr ) > 0 ) {
		return;
	}

	Com_Printf( "RmlUi: %s leads to %s, which is not there - the row is "
		"taken out\n", id.c_str(), want.c_str() );

	Rml::Element *parent = element->GetParentNode();

	if ( parent ) {
		parent->RemoveChild( element );
	}
}

enum class RmlUiSfx { Hover, Click, Back, Change, Reject };

static void CL_RmlPlayUiSound( RmlUiSfx kind )
{
	const df3::CampaignConfig *cfg = CL_RmlCampaignConfig();
	if ( !cfg ) {
		return;
	}
	const std::vector<std::string> *list = nullptr;
	switch ( kind ) {
	case RmlUiSfx::Hover:  list = &cfg->uiSounds.hover;  break;
	case RmlUiSfx::Click:  list = &cfg->uiSounds.click;  break;
	case RmlUiSfx::Back:   list = &cfg->uiSounds.back;   break;
	case RmlUiSfx::Change: list = &cfg->uiSounds.change; break;
	case RmlUiSfx::Reject: list = &cfg->uiSounds.error;  break;
	}
	if ( !list ) {
		return;
	}
	sfxHandle_t sfx = 0;
	for ( const std::string &cand : *list ) {
		sfx = S_RegisterSound( cand.c_str() );
		if ( sfx ) {
			break;
		}
	}
	if ( sfx ) {
		S_StartLocalSound( sfx, CHAN_LOCAL_SOUND );
	}
}

static std::string rml_menuMusicGame;

static void CL_RmlMaybeStartMenuMusic( void )
{
	if ( cls.state != CA_DISCONNECTED || !Com_GameChosen() ) {
		return;
	}
	const char *gid = Com_GameId();
	if ( !gid || !gid[0] ) {
		return;
	}
	if ( rml_menuMusicGame == gid ) {
		return;
	}
	const df3::CampaignConfig *cfg = CL_RmlCampaignConfig();
	if ( !cfg ) {
		return;
	}
	extern qboolean S_FileExists( const char *psFilename );
	for ( const std::string &track : cfg->menuMusic ) {
		if ( S_FileExists( track.c_str() ) ) {
			S_StartBackgroundTrack( track.c_str(), track.c_str(), qfalse );
			rml_menuMusicGame = gid;
			return;
		}
	}
}

void CL_RmlGoto( const char *document )
{
	if ( rml_menu_depth < MAX_MENU_DEPTH ) {
		Q_strncpyz( rml_menu_back[rml_menu_depth], cl_rmlMenu->string,
			sizeof( rml_menu_back[0] ) );
		rml_menu_depth++;
	} else {
		// Full. The screen still opens - refusing to navigate because a
		// history is full would be a worse answer than forgetting the oldest
		// step - but it says so, because a back button that stops going all
		// the way back is otherwise a mystery.
		Com_Printf( "RmlUi: menu history is %i deep, dropping the oldest step\n",
			MAX_MENU_DEPTH );

		memmove( rml_menu_back[0], rml_menu_back[1],
			sizeof( rml_menu_back[0] ) * ( MAX_MENU_DEPTH - 1 ) );
		Q_strncpyz( rml_menu_back[MAX_MENU_DEPTH - 1], cl_rmlMenu->string,
			sizeof( rml_menu_back[0] ) );
	}

	rml_menu_navigating = qtrue;
	Cvar_Set( "cl_rmlMenu", document );
}

static qboolean CL_RmlIsDialogueDoc( const char *docPath )
{
	return ( docPath && docPath[0] && !Q_stricmp( docPath, "rml/dialogue.rml" ) ) ? qtrue : qfalse;
}

static void CL_RmlSyncDiegeticPadd( void );

// Back one, or out.
//
// Out is the empty string, which is the same thing the console would set: the
// interface has exactly one way to say "no screen", and a second one would be a
// second thing to keep in step.
void CL_RmlBack( void )
{
	const char *to = "";
	const bool closingDialogue = CL_RmlIsDialogueDoc( rml_menu_name ) ||
		( cl_rmlMenu && CL_RmlIsDialogueDoc( cl_rmlMenu->string ) );

	if ( rml_menu_depth > 0 ) {
		rml_menu_depth--;
		to = rml_menu_back[rml_menu_depth];
	}

	if ( closingDialogue && cls.state == CA_ACTIVE ) {
		Cmd_ExecuteString( "dialog_choice -1" );
	}

	CL_RmlPlayUiSound( RmlUiSfx::Back );
	rml_menu_navigating = qtrue;
	Cvar_Set( "cl_rmlMenu", to );
	CL_RmlSyncDiegeticPadd();
}

// One click, on whatever was under the pointer.
//
// The listener is on the DOCUMENT rather than one per row: clicks bubble, the
// element that was hit carries its own id, and a listener per row would be
// fourteen objects whose lifetime has to match fourteen elements. One instance
// serves every document for the same reason - it holds nothing.

class Df3OptionListener : public Rml::EventListener
{
public:
	Rml::Element *lastHovered = nullptr;

	void ProcessEvent( Rml::Event &event ) override
	{
		Rml::Element *element = event.GetTargetElement();

		if ( event.GetId() == Rml::EventId::Mouseover ) {
			Rml::Element *hit = nullptr;
			for ( Rml::Element *cur = element; cur; cur = cur->GetParentNode() ) {
				if ( cur->IsClassSet( "opt" ) || cur->IsClassSet( "tab" ) ||
					 cur->IsClassSet( "step" ) || cur->IsClassSet( "map-btn" ) ) {
					hit = cur;
					break;
				}
			}
			if ( hit && hit != lastHovered && !hit->IsClassSet( "locked" ) ) {
				lastHovered = hit;
				CL_RmlPlayUiSound( RmlUiSfx::Hover );
			} else if ( !hit ) {
				lastHovered = nullptr;
			}
			return;
		}

		if ( event.GetId() == Rml::EventId::Change ) {
			while ( element ) {
				const Rml::String id = element->GetId();
				if ( !strncmp( id.c_str(), "sel_", 4 ) ) {
					auto *sel = dynamic_cast<Rml::ElementFormControlSelect *>( element );
					const uiOption_t *opt = CL_RmlOptionFor( id.c_str() + 4 );
					if ( sel && opt && !UI_OptionLocked( opt ) ) {
						const int idx = sel->GetSelection();
						if ( idx >= 0 && idx != UI_OptionValueIndex( opt ) ) {
							UI_OptionSetIndex( opt, idx );
							CL_RmlPlayUiSound( RmlUiSfx::Change );
						}
					}
					return;
				}
				element = element->GetParentNode();
			}
			return;
		}

		Rml::String	deepest;

		// UP UNTIL SOMETHING ANSWERS, not up until something has an id.
		while ( element ) {
			const Rml::String id = element->GetId();

			if ( !id.empty() ) {
				if ( deepest.empty() ) {
					deepest = id;
				}

				// ONE FOCUS, shared by the pointer and the keyboard.
				CL_RmlFocusById( id.c_str() );

				const bool isLocked = element->IsClassSet( "locked" );
				const bool isStep = element->IsClassSet( "step" );
				const bool isBack = ( id == "back" );
				rml_inEvent = qtrue;
				const qboolean handled = CL_RmlActivate( id.c_str() );
				rml_inEvent = qfalse;
				if ( handled ) {
					if ( !isBack ) {
						CL_RmlPlayUiSound( isLocked ? RmlUiSfx::Reject
							: ( isStep ? RmlUiSfx::Change : RmlUiSfx::Click ) );
					}
					return;
				}
			}

			element = element->GetParentNode();
		}

		// SAID WHEN NOTHING ANSWERS, and that silence was worth a session on
		// its own: a click nothing is bound to looks identical to a click that
		// missed, to a listener that is not attached, and to a setting that
		// refused to move.
		if ( !deepest.empty() ) {
			Com_Printf( "RmlUi: nothing is bound to \"%s\"\n", deepest.c_str() );
		}
	}
};

static Df3OptionListener rml_listener;


int		rml_bindWait = -1;
qboolean	rml_paused = qfalse;
Rml::EventListener *CL_RmlListener( void ) { return &rml_listener; }

static int		rml_diegeticPaddSent = -1;
static qhandle_t	rml_paddScreenShader = 0;
static std::string	rml_paddLastMenu;
static int		rml_paddLastRow = -2;
static int		rml_paddLastPulse = -1;

static qboolean CL_RmlIsDiegeticPaddDoc( const char *docPath )
{
	if ( !docPath || !docPath[0] ) {
		return qfalse;
	}
	return ( !Q_stricmp( docPath, "rml/datapad.rml" ) ||
			 !Q_stricmp( docPath, "rml/ingame.rml" ) ||
			 !Q_stricmp( docPath, "rml/turbolift.rml" ) ||
			 !Q_stricmp( docPath, "rml/settings.rml" ) ||
			 !Q_stricmp( docPath, "rml/controls.rml" ) ||
			 !Q_stricmp( docPath, "rml/load.rml" ) ||
			 !Q_stricmp( docPath, "rml/save.rml" ) ||
			 !Q_stricmp( docPath, "rml/missionfailed.rml" ) ) ? qtrue : qfalse;
}

static void CL_RmlUpdatePaddDynamicTexture( const char *menuStr )
{
	constexpr int kW = 128;
	constexpr int kH = 96;
	const int pulseBucket = (int)( ( cls.realtime / 250000LL ) & 7 );
	const std::string key = menuStr ? menuStr : "";
	if ( rml_paddScreenShader > 0 && key == rml_paddLastMenu &&
		rml_menu_row == rml_paddLastRow && pulseBucket == rml_paddLastPulse ) {
		return;
	}
	rml_paddLastMenu = key;
	rml_paddLastRow = rml_menu_row;
	rml_paddLastPulse = pulseBucket;

	static byte buf[kW * kH * 4];
	auto fillRect = [&]( int x0, int y0, int w, int h, byte r, byte g, byte b, byte a ) {
		const int x1 = std::min( kW, x0 + w );
		const int y1 = std::min( kH, y0 + h );
		for ( int y = std::max( 0, y0 ); y < y1; ++y ) {
			for ( int x = std::max( 0, x0 ); x < x1; ++x ) {
				byte *p = &buf[( y * kW + x ) * 4];
				p[0] = r; p[1] = g; p[2] = b; p[3] = a;
			}
		}
	};
	fillRect( 0, 0, kW, kH, 6, 14, 28, 245 );
	fillRect( 0, 0, kW, 12, 99, 134, 188, 255 );
	fillRect( 0, 0, 18, 12, 224, 152, 48, 255 );
	fillRect( 0, 14, 4, kH - 26, 88, 130, 190, 255 );
	fillRect( kW - 4, 14, 4, kH - 26, 224, 152, 48, 255 );
	fillRect( 0, kH - 10, kW, 10, 24, 38, 64, 255 );
	fillRect( 4, kH - 8, 28, 6, 224, 152, 48, 255 );

	const int rows = std::min( 6, std::max( 3, (int)rml_rows.size() ) );
	for ( int i = 0; i < rows; ++i ) {
		const bool active = ( i == rml_menu_row );
		const int ry = 18 + i * 11;
		fillRect( 10, ry, kW - 20, 8,
			active ? 240 : 28, active ? 168 : 48, active ? 60 : 82, 235 );
		fillRect( 14, ry + 2, active ? 76 : 54, 4,
			active ? 8 : 158, active ? 14 : 192, active ? 28 : 242, 255 );
	}
	fillRect( 40, kH - 7, 16 + pulseBucket * 8, 4, 96, 212, 248, 240 );

	if ( rml_paddScreenShader <= 0 ) {
		rml_paddScreenShader = re.CreateRawImage( "*df3_padd_screen", buf, kW, kH );
	} else {
		re.UpdateRawImage( rml_paddScreenShader, buf, kW, kH );
	}
}

static void CL_RmlSyncDiegeticPadd( void )
{
	if ( !cls.cgameStarted ) {
		rml_diegeticPaddSent = -1;
		return;
	}
	const char *menuStr = ( cl_rmlMenu && cl_rmlMenu->string[0] ) ? cl_rmlMenu->string : rml_menu_name;
	const int want = ( cls.state == CA_ACTIVE && CL_RmlIsDiegeticPaddDoc( menuStr ) ) ? 1 : 0;
	if ( want ) {
		CL_RmlUpdatePaddDynamicTexture( menuStr );
	}
	if ( want != rml_diegeticPaddSent ) {
		rml_diegeticPaddSent = want;
		VM_Call( CG_SET_DIEGETIC_PADD, want, want );
	}
}

void CL_RmlCloseImmediate( void )
{
	if ( rml_menu ) {
		rml_menu->Close();
		rml_menu = nullptr;
	}
	if ( rml_menu_closing ) {
		rml_menu_closing->Close();
		rml_menu_closing = nullptr;
	}
	rml_menu_name[0] = '\0';
	rml_menu_closing_name[0] = '\0';
	rml_menu_depth = 0;
	rml_menu_options = qfalse;
	rml_menu_dirty = 0;
	rml_rows.clear();
	rml_menu_row = -1;
	rml_bindWait = -1;
	rml_listener.lastHovered = nullptr;
	rml_menuMusicGame.clear();
	if ( cl_rmlMenu ) {
		Cvar_Set( "cl_rmlMenu", "" );
	}
	CL_RmlSyncDiegeticPadd();
}

const char *CL_RmlText( const char *key )
{
	if ( !key || !key[0] ) {
		return "";
	}

	// Loud miss (logged once) + key shown on screen when absent (FMT-11).
	return SE_GetStringOrKey( key );
}

void CL_RmlLocaliseTree( Rml::Element *el )
{
	if ( !el ) {
		return;
	}
	const Rml::String key = el->GetAttribute<Rml::String>( "data-l10n", "" );
	if ( !key.empty() ) {
		el->SetInnerRML( CL_RmlEsc( CL_RmlText( key.c_str() ) ) );
		return;
	}
	const int numChildren = el->GetNumChildren();
	for ( int i = 0; i < numChildren; i++ ) {
		CL_RmlLocaliseTree( el->GetChild( i ) );
	}
}


/*
=================
CL_RmlOpenMenu

Escape, from a screen that is not up yet.

Returns false when the new interface is not the one that should answer - not
built in, not switched on, or already showing something, in which case
CL_RmlKeyEvent has the key and this is not reached at all.
=================
*/
qboolean CL_RmlOpenMenu( qboolean inGame )
{
	if ( !rml_active ) {
		return qfalse;
	}

	// NOT DURING A CUTSCENE, which is the rule the old interface had and this
	// one did not until it was given it.
	if ( cls.state != CA_DISCONNECTED && !SG_GameAllowedToSaveHere( qtrue ) ) {
		return qfalse;
	}

	// If a screen is already mid-fade to another screen, do not wipe the Back
	// history stack (UI-98).
	if ( rml_menu_closing && cl_rmlMenu && cl_rmlMenu->string[0] ) {
		return qtrue;
	}

	// Straight to the cvar rather than through CL_RmlGoto: this is the first
	// screen, so there is nothing behind it, and a history entry naming the
	// empty string would make the first escape take two presses.
	rml_menu_failed[0] = '\0';
	rml_menu_depth = 0;
	rml_menu_navigating = qtrue;
	const char *firstDoc = inGame ? "rml/ingame.rml"
		: ( Com_GameChosen() ? "rml/main.rml" : "rml/games.rml" );
	Cvar_Set( "cl_rmlMenu", firstDoc );
	CL_RmlSyncDiegeticPadd();

	return qtrue;
}

void CL_RmlClearFailedMenu( void )
{
	rml_menu_failed[0] = '\0';
}

// CL_RmlSetActiveMenu
qboolean CL_RmlSetActiveMenu( const char *name )
{
	const char *document = nullptr;

	if ( !rml_active || !name ) {
		return qfalse;
	}

	// A TABLE, because the list stopped being three.
	static const struct { const char *name; const char *document; } screens[] = {
		{ "mainMenu",			"rml/main.rml" },
		{ "ingame",				"rml/ingame.rml" },
		{ "datapad",			"rml/datapad.rml" },
		{ "dialogue",			"rml/dialogue.rml" },
		{ "ingamesavemenu",		"rml/save.rml" },
		{ "ingameloadmenu",		"rml/load.rml" },
		{ "controls",			"rml/controls.rml" },

		// The one the GAME asks for rather than the player. Every other name
		// here arrives from a key or a row; this one arrives because the player
		// died, from cgame, through CG_UI_SETACTIVE_MENU.
		{ "missionfailed_menu",	"rml/missionfailed.rml" },
	};

	for ( size_t i = 0; i < ARRAY_LEN( screens ); i++ ) {
		if ( !Q_stricmp( name, screens[i].name ) ) {
			document = screens[i].document;
			break;
		}
	}

	if ( !document ) {
		return qfalse;
	}

	if ( !Q_stricmp( name, "mainMenu" ) && !Com_GameChosen() ) {
		document = "rml/games.rml";
	}

	// ALREADY THE ONE ASKED FOR. Nothing to do, and saying so is what stops the
	// every-frame caller from reloading the document sixty times a second.
	if ( !strcmp( cl_rmlMenu->string, document ) ) {
		return qtrue;
	}

	// A DIFFERENT SCREEN IS UP, and what happens next depends on who asked.
	if ( !Q_stricmp( name, "mainMenu" ) ) {
		if ( cl_rmlMenu->string[0] ) {
			return qtrue;
		}
		// UI-95: if mainMenu already failed to load, do not loop every frame
		// from CL_Frame / SCR_DrawScreenField until explicitly retried.
		if ( rml_menu_failed[0] && !strcmp( rml_menu_failed, document ) ) {
			return qfalse;
		}
	}

	if ( CL_RmlIsDialogueDoc( document ) ) {
		// Release held +attack/+movement buttons before non-blocking dialogue steals mouse clicks.
		Key_ClearStates();
	}

	rml_menu_depth = 0;
	rml_menu_navigating = qtrue;
	Cvar_Set( "cl_rmlMenu", document );
	CL_RmlSyncDiegeticPadd();

	return qtrue;
}

/*
=================
CL_RmlRendererLost

Drop the context, cached textures, and font handles, because every handle
belongs to a renderer that is being torn down (CL_FlushMemory or vid_restart).

Not a shutdown: RmlUi itself stays up with its interfaces, while the context,
documents, compiled meshes, TextureDatabase entries, and Df3RmlFontEngine faces
are cleared so the next frame re-registers fresh shader and font handles against
the rebuilt renderer tables (FND-89 / FND-90).
=================
*/
void CL_RmlRendererLost( void )
{
	if ( !rml_active ) {
		return;
	}

	if ( rml_context ) {
		Rml::RemoveContext( rml_context->GetName() );
	}

	Rml::ReleaseTextures();
	Rml::ReleaseFontResources();

	rml_context = nullptr;
	rml_inspector = nullptr;
	rml_test_doc = nullptr;
	rml_console = nullptr;
	rml_console_tried = qfalse;
	rml_menu = nullptr;
	rml_menu_closing = nullptr;
	rml_menu_name[0] = '\0';
	rml_menu_closing_name[0] = '\0';
	rml_menu_failed[0] = '\0';
	rml_menu_options = qfalse;
	rml_menu_dirty = 0;
	rml_menu_focusAfter[0] = '\0';
	rml_rows.clear();
	rml_menu_row = -1;
	rml_menu_depth = 0;
	rml_test_shown = qfalse;
	rml_connect = nullptr;
	rml_connect_tried = qfalse;
	rml_loading = nullptr;
	rml_loading_tried = qfalse;
	rml_credits = nullptr;
	rml_credits_tried = qfalse;
	rml_credits_visible = false;
	rml_credits_dirty = false;
	rml_paddScreenShader = 0;
	rml_paddLastMenu.clear();
	rml_paddLastRow = -2;
	rml_paddLastPulse = -1;
	rml_diegeticPaddSent = -1;
	CL_RmlRenderReset();
	CL_RmlForgetLaterDocuments();
	CL_RmlWheelForget();

	// The pause is not ours any more either. Left set, a renderer restart with a
	// screen up would leave the game paused and nothing on screen to unpause it.
	if ( rml_paused ) {
		rml_paused = qfalse;
		Cvar_Set( "cl_paused", "0" );
	}

	// And the space, so the next context is built from a fresh measurement
	// rather than from the one the old device reported.
	rml_spaceW = 0.0f;
	rml_spaceH = 0.0f;
	SCR_ResetBackdropFreeze();
	UI_OptionClearRestart();
}

/*
=================
CL_RmlWantsMouse
=================
*/
qboolean CL_ConsoleWantsMouse( void )
{
	return CL_RmlWantsMouse();
}

qboolean CL_RmlConsoleShown( void )
{
	return ( rml_console != nullptr ) ? qtrue : qfalse;
}

qboolean CL_RmlWantsMouse( void )
{
	if ( !rml_active || !rml_context ) {
		return qfalse;
	}

	// A screen standing in for the menu takes the mouse whenever it is up.
	if ( rml_menu || ( rml_menu_closing && cl_rmlMenu && cl_rmlMenu->string[0] ) ) {
		return qtrue;
	}

	// An open console takes the mouse, and that is not a new decision so much as
	// the old one made honest. The settings live on the console panel now, they
	// are clicked, and a panel with clickable rows and no pointer is a panel
	// whose rows look like readouts. The console already takes the keyboard;
	// taking the pointer with it is what a person expects and what stops
	// cl_inspector 2 from having to exist.
	if ( rml_console ) {
		return qtrue;
	}

	return ( rml_inspector && cl_inspector && cl_inspector->integer >= 2 )
		? qtrue : qfalse;
}

qboolean CL_RmlCursorPos( float *x, float *y )
{
	if ( !rml_context ) {
		return qfalse;
	}

	*x = rml_cursorX;
	*y = rml_cursorY;
	return qtrue;
}

void CL_RmlMouseMove( int dx, int dy )
{
	if ( !CL_RmlWantsMouse() ) {
		return;
	}

	rml_cursorX += (float)dx;
	rml_cursorY += (float)dy;

	rml_cursorX = Com_Clamp( 0.0f, (float)rml_spaceW, rml_cursorX );
	rml_cursorY = Com_Clamp( 0.0f, (float)rml_spaceH, rml_cursorY );

	rml_context->ProcessMouseMove( (int)rml_cursorX, (int)rml_cursorY, 0 );
}

// CL_RmlWantsBackdropBlur (UI-69)
qboolean CL_RmlWantsBackdropBlur( void )
{
	const rmlLayerPolicy_t *menuPolicy = CL_RmlLayerPolicy( "menu" );

	if ( !rml_active || !menuPolicy || !menuPolicy->blursBackdrop ) {
		return qfalse;
	}
	if ( !r_menuBlur || !r_menuBlur->integer ) {
		return qfalse;
	}
	if ( cls.state != CA_ACTIVE ) {
		return qfalse;
	}
	const char *menuStr = ( cl_rmlMenu && cl_rmlMenu->string[0] ) ? cl_rmlMenu->string : rml_menu_name;
	if ( CL_RmlIsDiegeticPaddDoc( menuStr ) || CL_RmlIsDialogueDoc( menuStr ) ) {
		return qfalse;
	}
	const qboolean menuActive = ( ( cl_rmlMenu && cl_rmlMenu->string[0] )
		|| rml_menu || rml_menu_closing ) ? qtrue : qfalse;
	return menuActive;
}

// CL_RmlIsFullscreen
qboolean CL_RmlIsFullscreen( void )
{
	if ( !rml_active || !rml_menu ) {
		return qfalse;
	}

	if ( cls.state == CA_ACTIVE && CL_RmlIsDiegeticPaddDoc( rml_menu_name ) ) {
		return qfalse;
	}

	// UI-69: when an in-game menu blurs the frozen world backdrop, the screen
	// is translucent over the blur rather than an opaque fullscreen occluder.
	if ( CL_RmlWantsBackdropBlur() ) {
		return qfalse;
	}

	if ( !rml_menu->GetAttribute<int>( "fullscreen", 0 ) ) {
		return qfalse;
	}

	// AND ONLY WHEN IT HAS FINISHED ARRIVING.
	const Rml::Property *opacity = rml_menu->GetProperty( "opacity" );

	if ( opacity && opacity->Get<float>() < 0.99f ) {
		return qfalse;
	}

	return qtrue;
}

/*
=================
CL_RmlWantsKeys

Whether a screen standing in for the menu should get the keyboard.

Deliberately NOT true for the inspector. That panel is read while something else
is being looked at, and one that swallowed the escape key would be a debug panel
nobody could put away - the same argument that keeps it off the mouse until
cl_inspector 2 asks.
=================
*/
qboolean CL_RmlWantsKeys( void )
{
	// Console always wins keyboard navigation over any menu underneath (REF-03).
	if ( Con_IsOpen() ) {
		return qfalse;
	}
	return ( rml_active && rml_context
		&& ( rml_menu || ( rml_menu_closing && cl_rmlMenu && cl_rmlMenu->string[0] ) ) )
		? qtrue : qfalse;
}

qboolean CL_RmlCursorInConsolePanel( void )
{
	if ( !rml_active || !rml_context || !rml_console ) {
		return qfalse;
	}
	const float unitsPerPixel = ( cls.glconfig.vidHeight > 0 && rml_spaceH > 0.0f )
		? ( rml_spaceH / (float)cls.glconfig.vidHeight ) : 1.0f;
	const float panelWidth = (float)CON_RML_PANEL_PIXELS * unitsPerPixel * Con_OpenFraction();
	return ( panelWidth > 1.0f && rml_cursorX >= (float)rml_spaceW - panelWidth ) ? qtrue : qfalse;
}

qboolean CL_RmlIsBinding( void )
{
	return ( rml_active && rml_context && rml_menu && rml_bindWait >= 0 )
		? qtrue : qfalse;
}

void CL_RmlFocusRow( int row )
{
	if ( !rml_menu || row < 0 || row >= (int)rml_rows.size() ) {
		return;
	}

	Rml::Element *element = rml_menu->GetElementById( rml_rows[row].c_str() );

	if ( !element ) {
		return;
	}

	element->Focus();

	// And bring it into view, because a list can be taller than the box it is
	// in. Focus alone moves an invisible thing: the row would be current, the
	// arrow keys would keep working, and the screen would not move at all.
	element->ScrollIntoView( false );

	rml_menu_row = row;
}

// The row an id names, focused, or nothing when the id is not a row.
void CL_RmlFocusById( const char *id )
{
	for ( int i = 0; i < (int)rml_rows.size(); i++ ) {
		if ( rml_rows[i] == id ) {
			CL_RmlFocusRow( i );
			return;
		}
	}
}

static int CL_RmlNextRow( int from, int step )
{
	const int count = (int)rml_rows.size();
	if ( count <= 0 ) {
		return -1;
	}

	return ( ( from + step ) % count + count ) % count;
}

// CL_RmlKeyEvent
qboolean CL_RmlKeyEvent( int key, qboolean down )
{
	if ( !CL_RmlWantsKeys() ) {
		return qfalse;
	}

	// A ROW THAT IS WAITING TAKES EVERY KEY, and it takes the release as well
	// as the press. Letting the release through would fire whatever the key was
	// just bound to, on the screen the person is still standing on: bind space
	// to jump and jump once, immediately, in the menu.
	if ( rml_bindWait >= 0 ) {
		if ( down ) {
			CL_RmlBindKey( key );
		}

		return qtrue;
	}

	if ( !down ) {
		return qfalse;
	}

	// During the 120 ms transition fade (rml_menu == NULL, next screen pending),
	// still honor Escape via CL_RmlBack() without falling through to
	// CL_RmlOpenMenu (which would reset the Back stack) (UI-98).
	if ( !rml_menu ) {
		if ( key == A_ESCAPE ) {
			CL_RmlBack();
			return qtrue;
		}
		return qfalse;
	}

	if ( CL_RmlIsDialogueDoc( rml_menu_name ) ) {
		int numChoice = -1;
		if ( key >= A_1 && key <= A_4 ) {
			numChoice = key - A_1;
		} else if ( key == A_KP_1 ) {
			numChoice = 0;
		} else if ( key == A_KP_2 ) {
			numChoice = 1;
		} else if ( key == A_KP_3 ) {
			numChoice = 2;
		} else if ( key == A_KP_4 ) {
			numChoice = 3;
		}
		if ( numChoice >= 0 ) {
			const char *choiceId = va( "dialog_choice_%d", numChoice );
			if ( rml_menu->GetElementById( choiceId ) && CL_RmlActivate( choiceId ) ) {
				CL_RmlPlayUiSound( RmlUiSfx::Click );
			}
			return qtrue;
		}
	}

	switch ( key )
	{
	case A_ESCAPE:
		// Back one screen, and out from the first. It is the cvar that moves
		// rather than the document: the cvar is what the rest of the engine
		// reads to know whether the old menu should draw, and closing the
		// document behind its back would leave two answers to that question.
		CL_RmlBack();
		return qtrue;

	case A_CURSOR_UP:
	{
		const int nextRow = CL_RmlNextRow( rml_menu_row < 0 ? 0 : rml_menu_row, -1 );
		if ( nextRow != rml_menu_row ) {
			CL_RmlFocusRow( nextRow );
			CL_RmlPlayUiSound( RmlUiSfx::Hover );
		}
		return qtrue;
	}

	case A_CURSOR_DOWN:
	{
		const int nextRow = CL_RmlNextRow( rml_menu_row < 0 ? -1 : rml_menu_row, 1 );
		if ( nextRow != rml_menu_row ) {
			CL_RmlFocusRow( nextRow );
			CL_RmlPlayUiSound( RmlUiSfx::Hover );
		}
		return qtrue;
	}

	case A_CURSOR_LEFT:
	case A_CURSOR_RIGHT:
		if ( rml_menu_row >= 0 && rml_menu_row < (int)rml_rows.size() ) {
			CL_RmlStepRow( rml_rows[rml_menu_row].c_str(), ( key == A_CURSOR_RIGHT ) ? 1 : -1 );
			CL_RmlPlayUiSound( RmlUiSfx::Change );
		}
		return qtrue;

	case A_ENTER:
	case A_KP_ENTER:
		if ( rml_menu_row >= 0 && rml_menu_row < (int)rml_rows.size() ) {
			const std::string &rowId = rml_rows[rml_menu_row];
			Rml::Element *rowEl = rml_menu ? rml_menu->GetElementById( rowId ) : nullptr;
			const bool isLocked = rowEl && rowEl->IsClassSet( "locked" );
			const bool isBack = ( rowId == "back" );
			if ( CL_RmlActivate( rowId.c_str() ) && !isBack ) {
				CL_RmlPlayUiSound( isLocked ? RmlUiSfx::Reject : RmlUiSfx::Click );
			}
		}
		return qtrue;
	}

	return qfalse;
}

void CL_RmlMouseButton( int button, qboolean down )
{
	if ( !CL_RmlWantsMouse() ) {
		return;
	}

	if ( down ) {
		rml_context->ProcessMouseButtonDown( button, 0 );
	} else {
		rml_context->ProcessMouseButtonUp( button, 0 );
	}
	CL_RmlFlushDirty();
}

void CL_RmlMouseWheel( float delta )
{
	if ( !CL_RmlWantsMouse() ) {
		return;
	}

	rml_context->ProcessMouseWheel( Rml::Vector2f( 0.0f, delta ), 0 );
	CL_RmlFlushDirty();
}

// The pointer, drawn by us.
#define RML_CURSOR_W	20.0f
#define RML_CURSOR_H	20.0f

const df3IconSprite_t *CL_RmlIconSprite( const char *name )
{
	size_t i;

	for ( i = 0; i < ARRAY_LEN( df3_icon_sprites ); i++ ) {
		if ( !strcmp( df3_icon_sprites[i].name, name ) ) {
			return &df3_icon_sprites[i];
		}
	}

	return nullptr;
}

static void CL_RmlDrawCursor( void )
{
	qhandle_t			cursorShader = 0;
	const df3IconSprite_t *sprite;

	if ( !CL_RmlWantsMouse() ) {
		return;
	}

	// CIN-09: never draw the RmlUi cursor over a playing video or in-game video cinematic.
	if ( cls.state == CA_CINEMATIC || CL_IsRunningInGameCinematic() || CL_InGameCinematicOnStandBy() ) {
		return;
	}

	sprite = CL_RmlIconSprite( "cursor" );

	// REGISTERED EVERY FRAME, not once, and the cache this replaces was a real
	// defect rather than a missed optimisation.
	if ( sprite ) {
		cursorShader = re.RegisterShaderNoMip( sprite->material );
	}

	// The white block is still here, and it is the fallback rather than a
	// leftover: an install with no icons under base/ has no sheet to draw from,
	// and a pointer that is not drawn at all is worse than a plain one.
	if ( !sprite || !cursorShader ) {
		re.SetColor( nullptr );
		re.DrawStretchPic( rml_cursorX, rml_cursorY, 8, 12, 0, 0, 1, 1, cls.whiteShader );
		return;
	}

	// TWICE, dark first, and that is not decoration.
	{
		const float dark[4]  = { 0.0f, 0.0f, 0.0f, 0.85f };
		const float light[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

		re.SetColor( dark );
		re.DrawStretchPic( rml_cursorX - 1.0f, rml_cursorY - 1.0f,
			RML_CURSOR_W + 2.0f, RML_CURSOR_H + 2.0f,
			sprite->s1, sprite->t1, sprite->s2, sprite->t2, cursorShader );

		re.SetColor( light );
		re.DrawStretchPic( rml_cursorX, rml_cursorY, RML_CURSOR_W, RML_CURSOR_H,
			sprite->s1, sprite->t1, sprite->s2, sprite->t2, cursorShader );

		re.SetColor( nullptr );
	}
}



static void CL_RmlMenu( void )
{
	const char *want = cl_rmlMenu->string;

	// A screen on its way out, and nothing else happens until it has gone.
	if ( rml_menu_closing ) {
		if ( cls.realtime - rml_menu_closing_at < (int64_t)CL_RmlFadeMs() * DF3_USEC_PER_MSEC ) {
			return;
		}

		// SAID, and with the elapsed time in it, because "the screen is still
		// there" is the whole claim and a screenshot cannot make it: the frame
		// after an instant close and the frame after a finished fade are the
		// same frame. The number is what a check reads.
		Com_Printf( "RmlUi: %s closed after %i ms\n", rml_menu_closing_name,
			DF3_UsToMs( cls.realtime - rml_menu_closing_at ) );

		rml_menu_closing->Close();
		rml_menu_closing = nullptr;
	}

	if ( !strcmp( want, rml_menu_name ) ) {
		return;
	}

	// The screen that is up goes first, and it takes a moment. Everything below
	// this - the history, the name, the load - happens on the pass AFTER the
	// fade has finished, so nothing here may be touched on the way past: in
	// particular rml_menu_navigating, which was set by whoever asked for the
	// new screen and would be cleared before it was read.
	if ( rml_menu ) {
		rml_menu->SetProperty( "opacity", "0" );

		rml_menu_closing = rml_menu;
		rml_menu_closing_at = cls.realtime;
		Q_strncpyz( rml_menu_closing_name, rml_menu_name,
			sizeof( rml_menu_closing_name ) );

		rml_menu = nullptr;
		rml_menu_options = qfalse;
		rml_menu_dirty = 0;
		rml_menu_focusAfter[0] = '\0';
		rml_rows.clear();
		rml_menu_row = -1;
		rml_bindWait = -1;
		rml_listener.lastHovered = nullptr;

		// AND THE NAME GOES WITH IT, because the name says what is UP and from
		// this line nothing is.
		rml_menu_name[0] = '\0';

		return;
	}

	// Named from somewhere that is not the two functions above - the console,
	// a config, a lane - so there is nowhere to go back to.
	if ( !rml_menu_navigating ) {
		rml_menu_depth = 0;
	}

	rml_menu_navigating = qfalse;

	Q_strncpyz( rml_menu_name, want, sizeof( rml_menu_name ) );

	if ( !want[0] ) {
		return;
	}

	rml_menu = rml_context->LoadDocument( CL_RmlDocumentFor( want ) );

	if ( !rml_menu ) {
		Com_Printf( S_COLOR_RED "RmlUi: %s did not load\n", want );
		Q_strncpyz( rml_menu_failed, want, sizeof( rml_menu_failed ) );
		Cvar_Set( "cl_rmlMenu", "" );
		rml_menu_name[0] = '\0';
		return;
	}
	CL_RmlAssembleMenu( rml_menu, qtrue );
	if ( cls.state == CA_DISCONNECTED && Com_GameChosen() &&
		 ( !Q_stricmp( want, "rml/main.rml" ) || !Q_stricmp( want, "rml/episodes.rml" ) ) ) {
		CL_RmlMaybeStartMenuMusic();
	} else if ( cls.state != CA_DISCONNECTED ) {
		rml_menuMusicGame.clear();
	}

	// The fade, set on the document rather than declared in the style sheet.
	{
		const int fade = CL_RmlFadeMs();

		if ( fade > 0 ) {
			rml_menu->SetProperty( "animation",
				va( "%.3fs cubic-out df3-fade-in", (float)fade * 0.001f ) );
			rml_menu->SetProperty( "transition",
				va( "opacity %.3fs cubic-in", (float)fade * 0.001f ) );
		} else {
			rml_menu->SetProperty( "animation", "none" );
			rml_menu->SetProperty( "transition", "none" );
		}
	}

	rml_menu->SetProperty( "z-index", RML_Z_MENU );
	rml_menu->Show();

	// The row count is in the line because it is the one number that says the
	// screen was assembled rather than merely loaded: a document whose list
	// never got filled shows, draws its frame and its title, and reports one
	// row where it should report fourteen.
	Com_Printf( "RmlUi: showing %s, %i row(s)%s\n", want, (int)rml_rows.size(),
		rml_menu_options ? va( ", %i setting(s)", UI_OptionCount( UI_SET_SETTINGS ) ) : "" );
}

static int rml_lastLangGen = -1;

static std::string CL_RmlSanitizeIconName( const char *raw )
{
	if ( !raw || !raw[0] ) {
		return {};
	}
	std::string out;
	out.reserve( 48 );
	for ( const char *p = raw; *p && out.size() < 48; ++p ) {
		const unsigned char ch = (unsigned char)*p;
		if ( ( ch >= 'a' && ch <= 'z' ) || ( ch >= '0' && ch <= '9' ) || ch == '-' || ch == '_' ) {
			out.push_back( (char)ch );
		} else if ( ch >= 'A' && ch <= 'Z' ) {
			out.push_back( (char)( ch - 'A' + 'a' ) );
		} else {
			return {};
		}
	}
	return out;
}

static void CL_RmlApplyCreditsCardState( const char *role, const char *title,
	const char *subtitle, const char *style, const char *align, float opacity,
	const char *icon, bool showSkip )
{
	if ( !rml_active ) {
		return;
	}
	const std::string nRole = role ? role : "";
	const std::string nTitle = title ? title : "";
	const std::string nSub = subtitle ? subtitle : "";
	const std::string nIcon = CL_RmlSanitizeIconName( icon );
	const std::string nStyle = ( style && style[0] ) ? style : "starring";
	const std::string nAlign = ( align && align[0] ) ? align : "bottom-left";
	const float nOp = ( opacity < 0.0f ) ? 0.0f : ( opacity > 1.0f ? 1.0f : opacity );
	const bool nVis = ( nOp > 0.005f ) && ( !nRole.empty() || !nTitle.empty() || !nSub.empty() || !nIcon.empty() );

	if ( nRole != rml_cred_role || nTitle != rml_cred_title || nSub != rml_cred_sub ||
		nIcon != rml_cred_icon || nStyle != rml_cred_style || nAlign != rml_cred_align ||
		showSkip != rml_cred_show_skip ||
		std::fabs( nOp - rml_cred_opacity ) > 0.005f || nVis != rml_credits_visible ) {
		rml_cred_role = nRole;
		rml_cred_title = nTitle;
		rml_cred_sub = nSub;
		rml_cred_icon = nIcon;
		rml_cred_style = nStyle;
		rml_cred_align = nAlign;
		rml_cred_opacity = nOp;
		rml_cred_show_skip = showSkip;
		rml_credits_visible = nVis;
		rml_credits_dirty = true;
	}
}

void CL_RmlSetCreditsCard( const char *role, const char *title,
	const char *subtitle, const char *style, const char *align, float opacity,
	const char *icon )
{
	// Direct SpaceScene credit updates supersede any timed in-level card.
	rml_cred_timed_active = false;
	CL_RmlApplyCreditsCardState( role, title, subtitle, style, align, opacity, icon, true );
}

void CL_RmlShowTimedCreditsCard( int durationMs, const char *role, const char *title,
	const char *subtitle, const char *style, const char *align, const char *icon )
{
	if ( !rml_active ) {
		return;
	}
	if ( durationMs <= 0 ) {
		CL_RmlClearTimedCreditsCard();
		return;
	}
	rml_cred_timed_active = true;
	rml_cred_timed_last_us = cls.realtime;
	rml_cred_timed_elapsed_us = 0;
	rml_cred_timed_dur_ms = ( durationMs > 30000 ) ? 30000 : durationMs;
	rml_cred_timed_role = role ? role : "";
	rml_cred_timed_title = title ? title : "";
	rml_cred_timed_sub = subtitle ? subtitle : "";
	rml_cred_timed_style = ( style && style[0] ) ? style : "cinema";
	rml_cred_timed_align = ( align && align[0] ) ? align : "center";
	rml_cred_timed_icon = CL_RmlSanitizeIconName( icon );
}

void CL_RmlClearTimedCreditsCard( void )
{
	if ( !rml_cred_timed_active ) {
		return;
	}
	rml_cred_timed_active = false;
	CL_RmlApplyCreditsCardState( "", "", "", "cinema", "center", 0.0f, "", false );
}

static void CL_RmlTickTimedCredits( bool paused )
{
	if ( !rml_cred_timed_active ) {
		return;
	}
	const int64_t nowUs = cls.realtime;
	const int64_t dtUs = nowUs - rml_cred_timed_last_us;
	rml_cred_timed_last_us = nowUs;
	if ( paused ) {
		return;
	}
	if ( dtUs > 0 && dtUs < 5 * DF3_USEC_PER_SEC ) {
		rml_cred_timed_elapsed_us += dtUs;
	}
	const int elapsed = (int)DF3_UsToMs( rml_cred_timed_elapsed_us );
	if ( elapsed < 0 || elapsed >= rml_cred_timed_dur_ms ) {
		CL_RmlClearTimedCreditsCard();
		return;
	}
	const int fadeInMs = std::min( 450, std::max( 1, rml_cred_timed_dur_ms / 4 ) );
	const int fadeOutMs = std::min( 550, std::max( 1, rml_cred_timed_dur_ms / 4 ) );
	float alpha = 1.0f;
	if ( elapsed < fadeInMs ) {
		alpha = (float)elapsed / (float)fadeInMs;
	} else if ( elapsed > rml_cred_timed_dur_ms - fadeOutMs ) {
		alpha = (float)( rml_cred_timed_dur_ms - elapsed ) / (float)fadeOutMs;
	}
	CL_RmlApplyCreditsCardState(
		rml_cred_timed_role.c_str(), rml_cred_timed_title.c_str(),
		rml_cred_timed_sub.c_str(), rml_cred_timed_style.c_str(),
		rml_cred_timed_align.c_str(), alpha, rml_cred_timed_icon.c_str(), false );
}

void CL_RmlCrawlStart( const char *introKey, const char *logoSprite,
	const char *titleKey, const char *bodyKey )
{
	CL_RmlSetCreditsCard( introKey, titleKey, bodyKey, "cinema", "center", 1.0f, logoSprite );
}

void CL_RmlCrawlStop( void )
{
	rml_cred_timed_active = false;
	rml_credits_visible = false;
	rml_credits_dirty = true;
	rml_cred_role.clear();
	rml_cred_title.clear();
	rml_cred_sub.clear();
	rml_cred_icon.clear();
	rml_cred_opacity = 0.0f;
	if ( rml_credits && rml_credits->IsVisible() ) {
		rml_credits->Hide();
	}
}

qboolean CL_RmlCrawlActive( void )
{
	return rml_credits_visible ? qtrue : qfalse;
}

static void CL_RmlCredits( void )
{
	if ( !rml_credits && !rml_credits_tried ) {
		const char *path = CL_RmlDocumentFor( "rml/credits.rml" );
		rml_credits_tried = qtrue;
		if ( path && path[0] ) {
			rml_credits = rml_context->LoadDocument( path );
		}
		if ( !rml_credits ) {
			return;
		}
		rml_credits->SetProperty( "z-index", RML_Z_CREDITS );
		rml_credits_dirty = true;
	}

	if ( !rml_credits ) {
		return;
	}

	if ( rml_credits_dirty ) {
		rml_credits_dirty = false;
		CL_RmlSetText( rml_credits, "cred-role", rml_cred_role.c_str() );
		CL_RmlSetText( rml_credits, "cred-title", rml_cred_title.c_str() );
		CL_RmlSetText( rml_credits, "cred-sub", rml_cred_sub.c_str() );
		if ( Rml::Element *el = rml_credits->GetElementById( "cred-icon" ) ) {
			const bool hasIcon = !rml_cred_icon.empty();
			el->SetClass( "hidden", !hasIcon );
			el->SetClass( "icon-wide", hasIcon && rml_cred_icon.find( "logo" ) != std::string::npos );
			if ( hasIcon ) {
				el->SetProperty( "decorator", va( "image(%s)", rml_cred_icon.c_str() ) );
			} else {
				el->RemoveProperty( "decorator" );
			}
		}
		if ( Rml::Element *el = rml_credits->GetElementById( "cred-role" ) ) {
			el->SetClass( "hidden", rml_cred_role.empty() );
		}
		if ( Rml::Element *el = rml_credits->GetElementById( "cred-title" ) ) {
			el->SetClass( "hidden", rml_cred_title.empty() );
		}
		if ( Rml::Element *el = rml_credits->GetElementById( "cred-sub" ) ) {
			el->SetClass( "hidden", rml_cred_sub.empty() );
		}
		if ( Rml::Element *el = rml_credits->GetElementById( "cred-skip" ) ) {
			el->SetClass( "hidden", !rml_cred_show_skip );
		}
		if ( Rml::Element *card = rml_credits->GetElementById( "cred-card" ) ) {
			for ( const char *st : { "style-title", "style-starring", "style-crew", "style-card", "style-logo", "style-cinema" } ) {
				card->SetClass( st, false );
			}
			for ( const char *al : { "align-bottom-left", "align-center", "align-top-left", "align-bottom-right" } ) {
				card->SetClass( al, false );
			}
			card->SetClass( ( std::string( "style-" ) + rml_cred_style ).c_str(), true );
			card->SetClass( ( std::string( "align-" ) + rml_cred_align ).c_str(), true );
			card->SetProperty( "opacity", va( "%.3f", rml_cred_opacity ) );
		}
	}

	if ( !rml_credits_visible ) {
		if ( rml_credits->IsVisible() ) {
			rml_credits->Hide();
		}
	} else if ( !rml_credits->IsVisible() ) {
		rml_credits->Show();
	}
}

static void CL_RmlCheckLanguageReload( void )
{
	const int gen = SE_LanguageGeneration();
	if ( gen == rml_lastLangGen ) {
		return;
	}
	rml_lastLangGen = gen;
	CL_RmlLocaliseTree( rml_connect );
	CL_RmlLocaliseTree( rml_loading );
	CL_RmlLocaliseTree( rml_console );
	CL_RmlLocaliseTree( rml_inspector );
	CL_RmlLocaliseTree( rml_menu );
	CL_RmlLocaliseTree( rml_hud );
	CL_RmlLocaliseTree( rml_zoom );
	CL_RmlLocaliseTree( rml_wheel );
}


qboolean CL_RmlEnsureContext( void )
{
	if ( !rml_active || !CL_RmlSpace() ) {
		return qfalse;
	}

	if ( !rml_context ) {
		rml_context = Rml::CreateContext( "df3",
			Rml::Vector2i( (int)rml_spaceW, (int)rml_spaceH ) );

		if ( !rml_context ) {
			Com_Printf( S_COLOR_RED "RmlUi: CreateContext failed\n" );
			Cvar_Set( "cl_rmlTest", "0" );
			return qfalse;
		}

		// dp, not px, and this is the line that makes a document portable.
		rml_context->SetDensityIndependentPixelRatio( rml_spaceH / RML_DESIGN_H );

		// The font the fixture and the game both have. Loaded by family name;
		// our font engine takes the bare name and finds the files itself.
		Rml::LoadFontFace( "franklin_medium" );
	}

	return qtrue;
}

void CL_RmlFrame( void )
{
	CL_RmlCheckLanguageReload();

	// HUB-03: Automatically present/refresh/close non-blocking branching dialogue overlay
	// whenever HubDialogueManager activates or advances a conversation node.
	if ( rml_active && cls.state == CA_ACTIVE && cls.cgameStarted && cl_rmlMenu ) {
		static std::string s_lastDlgSig;
		datapadState_t dp{};
		VM_Call( CG_GET_DATAPAD_STATE, (intptr_t)&dp );
		const bool dlgActive = ( dp.version == DATAPAD_VERSION && dp.dialog.active != 0 );
		const char *curMenu = cl_rmlMenu->string[0] ? cl_rmlMenu->string : rml_menu_name;
		if ( dlgActive ) {
			const std::string sig = std::string( dp.dialog.speaker ) + "|" + dp.dialog.prompt + "|" +
				std::to_string( dp.dialog.choiceCount );
			if ( !curMenu[0] && !rml_menu && !rml_menu_closing ) {
				s_lastDlgSig = sig;
				CL_RmlSetActiveMenu( "dialogue" );
			} else if ( rml_menu && CL_RmlIsDialogueDoc( rml_menu_name ) &&
						( CL_RmlConsumeDialogRefresh() || sig != s_lastDlgSig ) ) {
				s_lastDlgSig = sig;
				CL_RmlRefreshDialogue( rml_menu );
			}
		} else {
			s_lastDlgSig.clear();
			if ( CL_RmlIsDialogueDoc( curMenu ) ) {
				rml_menu_depth = 0;
				rml_menu_navigating = qtrue;
				Cvar_Set( "cl_rmlMenu", "" );
			}
		}
	}

	const qboolean wantTest = ( cl_rmlTest && cl_rmlTest->integer ) ? qtrue : qfalse;
	const qboolean wantInspector = ( cl_inspector && cl_inspector->integer ) ? qtrue : qfalse;
	// rml_menu_closing is in here for a reason that is easy to lose: on the way
	// to NO screen at all, cl_rmlMenu is empty and rml_menu is already NULL, so
	// without it this function would return before CL_RmlMenu ever ran again -
	// and the document fading out would be left on screen at zero opacity,
	// forever, never closed.
	const qboolean wantMenu = ( cl_rmlMenu &&
		( cl_rmlMenu->string[0] || rml_menu || rml_menu_closing ) ) ? qtrue : qfalse;

	// The console, which is not behind a cvar and should not be: it is opened
	// with the key it has always been opened with, and whether it is drawn as a
	// document depends on one thing only - whether the document is there. An
	// install missing base/rml gets the old console and a line saying so.
	const qboolean wantConsole = ( Con_DisplayFrac() > 0.0f ) ? qtrue : qfalse;

	// Track explored PVS clusters continuously while playing (MAP-04).
	CL_RmlMapUpdateFog();
	CL_RmlSyncDiegeticPadd();

	// Pause timed credits while a non-dialogue menu or pause state is active (UX-01).
	const bool creditsPaused = ( rml_paused != qfalse )
		|| ( cl_paused && cl_paused->integer != 0 )
		|| ( wantMenu && !CL_RmlIsDialogueDoc(
			( cl_rmlMenu && cl_rmlMenu->string[0] ) ? cl_rmlMenu->string : rml_menu_name ) );
	CL_RmlTickTimedCredits( creditsPaused );

	const qboolean wantHud = ( cl_hud && cl_hud->integer &&
		cls.state == CA_ACTIVE && cl.frame.valid ) ? qtrue : qfalse;
	const qboolean wantSubtitles = ( ( cls.state == CA_ACTIVE || cls.state == CA_CINEMATIC ) &&
		!rml_sub_text.empty() ) ? qtrue : qfalse;
	const qboolean wantCredits = ( ( cls.state == CA_ACTIVE || cls.state == CA_CINEMATIC || CL_IsRunningInGameCinematic() ) &&
		rml_credits_visible ) ? qtrue : qfalse;

	// THE CONSOLE GOING AWAY IS NOTICED HERE, ABOVE THE EARLY RETURN, and that
	// placement is the whole of a defect that made the game unplayable.
	if ( !wantConsole && rml_console ) {
		rml_console->Close();
		rml_console = nullptr;
			rml_console_tried = qfalse;
	}

	// And the display, for exactly the reason written above it: leaving the map
	// is the state the return below fires on, so a teardown at the bottom would
	// never run and the display would still be there over the main menu.
	CL_RmlHudResetOnLeave( wantHud, wantSubtitles );
	if ( !wantCredits ) {
		if ( cls.state != CA_ACTIVE && cls.state != CA_CINEMATIC && !CL_IsRunningInGameCinematic() ) {
			rml_cred_timed_active = false;
			rml_credits_visible = false;
		}
		if ( rml_credits && rml_credits->IsVisible() ) {
			rml_credits->Hide();
		}
	}
	if ( !wantInspector && rml_inspector ) {
		rml_inspector->Close();
		rml_inspector = nullptr;
	}
	if ( !wantTest && rml_test_doc ) {
		rml_test_doc->Close();
		rml_test_doc = nullptr;
		rml_test_shown = qfalse;
	}

	CL_RmlFlushDirty();

	if ( !rml_active ||
		( !wantTest && !wantInspector && !wantMenu && !wantConsole && !wantHud && !wantSubtitles && !wantCredits ) ) {
		return;
	}

	if ( !CL_RmlEnsureContext() ) {
		return;					// no renderer yet, so no space to lay out in
	}

	if ( wantTest && !rml_test_shown ) {
		Rml::ElementDocument *doc = rml_context->LoadDocumentFromMemory( rml_test_document );

		if ( !doc ) {
			Com_Printf( S_COLOR_RED "RmlUi: the test document did not parse\n" );
			Cvar_Set( "cl_rmlTest", "0" );
			return;
		}

		doc->SetProperty( "z-index", RML_Z_TEST );
		doc->Show();
		rml_test_doc = doc;
		rml_test_shown = qtrue;
		Com_Printf( "RmlUi: test document shown\n" );
	}

	// BEFORE the menu and the console rather than after, so that a document
	// loaded later sits above it. The z-index says the same thing and says it
	// more strongly; the order is belt as well as braces, and it costs nothing.
	if ( wantHud ) {
		CL_RmlHud();
		// Zoom and tricorder overlays (UI-22, UI-68).
		CL_RmlZoom();
		CL_RmlWheelFrame();
	}

	if ( wantSubtitles ) {
		CL_RmlSubtitles();
	}

	if ( wantCredits ) {
		CL_RmlCredits();
		if ( rml_credits ) {
			const bool gameplayInset = ( wantHud != qfalse )
				&& ( cls.state == CA_ACTIVE )
				&& !CL_IsRunningInGameCinematic();
			rml_credits->SetClass( "subtitles-active", wantSubtitles ? true : false );
			rml_credits->SetClass( "gameplay-inset", gameplayInset );
		}
	}

	if ( wantInspector ) {
		CL_RmlInspector();
	}

	const qboolean wantBlur = CL_RmlWantsBackdropBlur();

	if ( wantMenu ) {
		CL_RmlMenu();

		if ( rml_menu && rml_menu_options ) {
			CL_RmlUpdateOptions( rml_menu, UI_SET_SETTINGS, qtrue );
		}
	}

	// UI-69 / UI-03: toggle translucent veil over the blurred freeze-frame (or diegetic PADD
	// over the live world + raised 3D PADD viewmodel) and hide overlapping overlays.
	const char *activeMenuDoc = ( cl_rmlMenu && cl_rmlMenu->string[0] )
		? cl_rmlMenu->string : rml_menu_name;
	const qboolean isDiegeticPadd = ( cls.state == CA_ACTIVE &&
		CL_RmlIsDiegeticPaddDoc( activeMenuDoc ) ) ? qtrue : qfalse;
	const qboolean isDialogue = ( cls.state == CA_ACTIVE &&
		CL_RmlIsDialogueDoc( activeMenuDoc ) ) ? qtrue : qfalse;
	const qboolean hideHudForMenu = ( wantBlur || isDiegeticPadd ) ? qtrue : qfalse;
	if ( rml_menu ) {
		rml_menu->SetClass( "backdrop-blur", wantBlur ? true : false );
		rml_menu->SetClass( "diegetic-padd", isDiegeticPadd ? true : false );
	}
	if ( rml_menu_closing ) {
		rml_menu_closing->SetClass( "backdrop-blur", wantBlur ? true : false );
		rml_menu_closing->SetClass( "diegetic-padd", false );
	}
	if ( rml_hud ) {
		if ( hideHudForMenu && rml_hud->IsVisible() ) {
			rml_hud->Hide();
		} else if ( !hideHudForMenu && wantHud && !rml_hud->IsVisible() ) {
			rml_hud->Show();
		}
	}
	if ( rml_subtitles ) {
		if ( hideHudForMenu && !isDialogue && rml_subtitles->IsVisible() ) {
			rml_subtitles->Hide();
		} else if ( ( !hideHudForMenu || isDialogue ) && wantSubtitles && !rml_subtitles->IsVisible() ) {
			rml_subtitles->Show();
		}
	}
	if ( rml_zoom && hideHudForMenu && rml_zoom->IsVisible() ) {
		rml_zoom->Hide();
	}
	if ( rml_wheel && hideHudForMenu && rml_wheel->IsVisible() ) {
		rml_wheel->Hide();
	}
	if ( rml_credits ) {
		if ( hideHudForMenu && rml_credits->IsVisible() ) {
			rml_credits->Hide();
		} else if ( !hideHudForMenu && wantCredits && !rml_credits->IsVisible() ) {
			rml_credits->Show();
		}
	}

	// LAST, so it is on top of everything else RmlUi has.
	if ( wantConsole ) {
		CL_RmlConsole();
	}

	// AND THE GAME STOPS WHILE A SCREEN IS UP (except non-blocking branching dialogue).
	{
		const qboolean want = ( ( rml_menu || rml_menu_closing ) &&
			cls.state == CA_ACTIVE && !isDialogue ) ? qtrue : qfalse;

		if ( want != rml_paused ) {
			rml_paused = want;
			Cvar_Set( "cl_paused", want ? "1" : "0" );

			Com_Printf( "RmlUi: the game is %s\n", want ? "paused" : "running" );
		}
	}

	// THE WINDOW, not a picture inside it.
	re.Set2DSpace( 1, 0.0f );

	rml_context->Update();

	rml_context->Render();

	// After the document, so it is on top of it.
	CL_RmlDrawCursor();

	// And back, because everything else the client draws expects the frame.
	// The space is reset at the top of each frame, but the head-up display is
	// drawn AFTER this one within the same frame.
	re.Set2DSpace( 0, 0.0f );
}

static Rml::ElementDocument *CL_RmlLoadCandidateDoc( const char *vfsPath )
{
	if ( !rml_context || !vfsPath || !vfsPath[0] ) {
		return nullptr;
	}

	Rml::Factory::ClearStyleSheetCache();
	Rml::Factory::ClearTemplateCache();

	rml_system.countingParseErrors = true;
	rml_system.parseErrorCount = 0;
	Rml::ElementDocument *candidate = rml_context->LoadDocument( vfsPath );
	rml_system.countingParseErrors = false;

	// RmlUi's XMLParser returns a non-null document even on broken markup,
	// reporting syntax issues via LT_ERROR. Reject any errored or empty doc
	// before closing the live document so last-known-good stays on screen.
	if ( !candidate || rml_system.parseErrorCount > 0 || candidate->GetNumChildren() == 0 ) {
		if ( candidate ) {
			candidate->Close();
			rml_context->Update();
		}
		Com_Printf( S_COLOR_YELLOW "HotReload: refusing malformed RmlUi '%s' (%d error(s)) - keeping last-known-good\n",
			vfsPath, rml_system.parseErrorCount );
		return nullptr;
	}

	return candidate;
}

qboolean CL_RmlHotReloadStyle( const char *vfsPath )
{
	if ( !rml_active || !rml_context || rml_inEvent ) {
		return qfalse;
	}

	Rml::Factory::ClearStyleSheetCache();
	Rml::Factory::ClearTemplateCache();

	// Reload style sheets on all open file-backed documents (skip in-memory
	// rml_test_doc and fading-out rml_menu_closing).
	Rml::ElementDocument *docs[] = {
		rml_hud,
		rml_zoom,
		rml_wheel,
		rml_subtitles,
		rml_menu,
		rml_inspector,
		rml_console,
		rml_connect,
		rml_loading,
		rml_credits,
	};

	int reloaded = 0;
	for ( Rml::ElementDocument *doc : docs ) {
		if ( doc ) {
			doc->ReloadStyleSheet();
			++reloaded;
		}
	}

	if ( reloaded > 0 ) {
		rml_context->Update();
		Com_Printf( "HotReload: reloaded RmlUi stylesheet '%s' (%d document%s)\n",
			( vfsPath && vfsPath[0] ) ? vfsPath : "*.rcss",
			reloaded, reloaded == 1 ? "" : "s" );
		return qtrue;
	}
	return qfalse;
}

qboolean CL_RmlHotReloadDocument( const char *vfsPath )
{
	if ( !rml_active || !rml_context || !vfsPath || !vfsPath[0] || rml_inEvent ) {
		return qfalse;
	}

	// Clear negative-load guards so previously missing or broken files can load.
	if ( rml_menu_failed[0] && !Q_stricmp( rml_menu_failed, vfsPath ) ) {
		rml_menu_failed[0] = '\0';
	}
	if ( !Q_stricmp( vfsPath, "rml/console.rml" ) ) {
		rml_console_tried = qfalse;
	}
	if ( !Q_stricmp( vfsPath, "rml/connect.rml" ) ) {
		rml_connect_tried = qfalse;
	}
	if ( !Q_stricmp( vfsPath, "rml/loading.rml" ) ) {
		rml_loading_tried = qfalse;
	}
	if ( !Q_stricmp( vfsPath, "rml/hud.rml" ) ) {
		rml_hud_tried = qfalse;
	}
	if ( !Q_stricmp( vfsPath, "rml/zoom.rml" ) ) {
		rml_zoom_tried = qfalse;
	}
	if ( !Q_stricmp( vfsPath, "rml/wheel.rml" ) ) {
		rml_wheel_tried = qfalse;
	}
	if ( !Q_stricmp( vfsPath, "rml/subtitles.rml" ) ) {
		rml_subtitles_tried = qfalse;
	}

	int reloaded = 0;

	if ( rml_menu && !Q_stricmp( rml_menu->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		const int prevRow = rml_menu_row;
		rml_menu->Close();
		rml_menu = next;
		CL_RmlAssembleMenu( rml_menu, qfalse );
		if ( prevRow >= 0 && !rml_rows.empty() ) {
			const int clamped = ( prevRow < (int)rml_rows.size() ) ? prevRow : ( (int)rml_rows.size() - 1 );
			CL_RmlFocusRow( clamped );
		}
		rml_menu->SetProperty( "animation", "none" );
		rml_menu->SetProperty( "transition", "none" );
		rml_menu->SetProperty( "z-index", RML_Z_MENU );
		rml_menu->Show();
		++reloaded;
	}

	if ( rml_console && !Q_stricmp( rml_console->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_console->Close();
		rml_console = next;
		CL_RmlLocaliseTree( rml_console );
		CL_RmlBuildTabs( rml_console );
		CL_RmlBuildOptions( rml_console, "options", UI_SET_DEBUG, qfalse, rml_console_tab );
		rml_console->AddEventListener( "click", &rml_listener );
		rml_console->SetProperty( "z-index", RML_Z_CONSOLE );
		rml_console->Show();
		++reloaded;
	}

	if ( rml_inspector && !Q_stricmp( rml_inspector->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_inspector->Close();
		rml_inspector = next;
		CL_RmlLocaliseTree( rml_inspector );
		CL_RmlBuildOptions( rml_inspector, "options", UI_SET_DEBUG, qfalse, -1 );
		rml_inspector->AddEventListener( "click", &rml_listener );
		rml_inspector->SetProperty( "z-index", RML_Z_INSPECTOR );
		rml_inspector->Show();
		++reloaded;
	}

	if ( rml_hud && !Q_stricmp( rml_hud->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_hud->Close();
		rml_hud = next;
		CL_RmlLocaliseTree( rml_hud );
		rml_hud->SetProperty( "z-index", RML_Z_HUD );
		rml_hud->Show();
		++reloaded;
	}

	if ( rml_zoom && !Q_stricmp( rml_zoom->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		const bool wasVis = rml_zoom->IsVisible();
		rml_zoom->Close();
		rml_zoom = next;
		CL_RmlLocaliseTree( rml_zoom );
		rml_zoom->SetProperty( "z-index", RML_Z_ZOOM );
		if ( wasVis ) {
			rml_zoom->Show();
		}
		++reloaded;
	}

	if ( rml_wheel && !Q_stricmp( rml_wheel->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		const bool wasVis = rml_wheel->IsVisible();
		rml_wheel->Close();
		rml_wheel = next;
		CL_RmlLocaliseTree( rml_wheel );
		rml_wheel->SetProperty( "z-index", RML_Z_WHEEL );
		if ( wasVis ) {
			rml_wheel->Show();
		}
		++reloaded;
	}

	if ( rml_subtitles && !Q_stricmp( rml_subtitles->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_subtitles->Close();
		rml_subtitles = next;
		rml_subtitles->SetProperty( "z-index", RML_Z_SUBTITLES );
		rml_sub_dirty = qtrue;
		if ( !rml_sub_text.empty() ) {
			rml_subtitles->Show();
		}
		++reloaded;
	}

	if ( rml_connect && !Q_stricmp( rml_connect->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_connect->Close();
		rml_connect = next;
		CL_RmlLocaliseTree( rml_connect );
		rml_connect->Show();
		++reloaded;
	}

	if ( rml_loading && !Q_stricmp( rml_loading->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_loading->Close();
		rml_loading = next;
		CL_RmlLocaliseTree( rml_loading );
		rml_loading->Show();
		++reloaded;
	}

	if ( rml_credits && !Q_stricmp( rml_credits->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_credits->Close();
		rml_credits = next;
		rml_credits->SetProperty( "z-index", RML_Z_CREDITS );
		rml_credits_dirty = true;
		if ( rml_credits_visible ) {
			rml_credits->Show();
		}
		++reloaded;
	}

	if ( reloaded > 0 ) {
		rml_context->Update();
		Com_Printf( "HotReload: reloaded RmlUi document '%s'\n", vfsPath );
		return qtrue;
	}
	return qfalse;
}

void CL_RmlReleaseTextures( void )
{
	if ( !rml_active || !rml_context ) {
		return;
	}
	// Release RmlUi's texture database only (NOT ReleaseFontResources, which
	// would drop loaded font faces) so sprite/icon dimensions re-query from the renderer.
	Rml::ReleaseTextures();
}

#else // DF3_RMLUI

void CL_RmlFrame( void ) {}
qboolean CL_RmlWantsMouse( void ) { return qfalse; }
qboolean CL_RmlIsFullscreen( void ) { return qfalse; }
qboolean CL_RmlWantsBackdropBlur( void ) { return qfalse; }
qboolean CL_RmlConsoleShown( void ) { return qfalse; }
qboolean CL_ConsoleWantsMouse( void ) { return qfalse; }
qboolean CL_RmlWantsKeys( void ) { return qfalse; }
qboolean CL_RmlCursorInConsolePanel( void ) { return qfalse; }
qboolean CL_RmlIsBinding( void ) { return qfalse; }
qboolean CL_RmlOpenMenu( qboolean ) { return qfalse; }
qboolean CL_RmlSetActiveMenu( const char * ) { return qfalse; }
void CL_RmlCloseImmediate( void ) {}
void CL_RmlClearFailedMenu( void ) {}
qboolean CL_RmlKeyEvent( int, qboolean ) { return qfalse; }
void CL_RmlMouseMove( int, int ) {}
qboolean CL_RmlCursorPos( float *, float * ) { return qfalse; }
void CL_RmlMouseButton( int, qboolean ) {}
void CL_RmlMouseWheel( float ) {}
void CL_RmlRendererLost( void ) {}
qboolean CL_RmlHotReloadStyle( const char * ) { return qfalse; }
qboolean CL_RmlHotReloadDocument( const char * ) { return qfalse; }
void CL_RmlReleaseTextures( void ) {}
qboolean CL_RmlConnect( void ) { return qfalse; }
void CL_RmlConnectDone( void ) {}
qboolean CL_RmlLoading( void ) { return qfalse; }
void CL_RmlLoadingDone( void ) {}
void CL_RmlCrawlStart( const char *, const char *, const char *, const char * ) {}
void CL_RmlCrawlStop( void ) {}
qboolean CL_RmlCrawlActive( void ) { return qfalse; }
void CL_RmlSetCreditsCard( const char *, const char *, const char *, const char *, const char *, float, const char * ) {}
void CL_RmlShowTimedCreditsCard( int, const char *, const char *, const char *, const char *, const char *, const char * ) {}
void CL_RmlClearTimedCreditsCard( void ) {}
qboolean CL_RmlSetSubtitle( const char *, const char *, qboolean ) { return qfalse; }
int CL_RmlMapExportFog( const char *, int *outNumClusters, unsigned char *, int ) {
	if ( outNumClusters ) *outNumClusters = 0;
	return 0;
}
void CL_RmlMapStagePendingFog( const char *, int, const unsigned char *, int ) {}
void CL_RmlMapClearPendingFog( void ) {}

// Says so, rather than saying nothing.
//
// The bench looks for a line beginning "RmlUi: " to know the interface library
// is there. Without this line a build with BuildRmlUi off is a build where that
// check fails for a reason nobody would guess from the message, and the check
// would have to know about the build option - which is a check that tests the
// build system instead of the engine.
void CL_RmlInit( void ) { Com_Printf( "RmlUi: not built in\n" ); }
void CL_RmlShutdown( void ) {}
qboolean CL_RmlActive( void ) { return qfalse; }

#endif // DF3_RMLUI
