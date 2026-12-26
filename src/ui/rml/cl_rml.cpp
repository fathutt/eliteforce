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
#include "rml_crawl_state.h"
#include "client/cl_binds.h"
#include "audio/snd_public.h"
#include "core/game_desc.h"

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
Rml::ElementDocument		*rml_crawl;

static qboolean				rml_crawl_active = qfalse;
static int64_t				rml_crawl_startUs = 0;
static char					rml_crawl_introKey[64];
static char					rml_crawl_logoSprite[64];
static char					rml_crawl_titleKey[64];
static char					rml_crawl_bodyKey[64];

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
	{ "select",    RML_Z_SELECT,    qfalse, qfalse, qfalse },
	{ "wheel",     RML_Z_WHEEL,     qfalse, qfalse, qfalse },
	{ "subtitles", RML_Z_SUBTITLES, qfalse, qfalse, qfalse },
	{ "menu",      RML_Z_MENU,      qtrue,  qtrue,  qtrue  },
	{ "crawl",     RML_Z_CRAWL,     qfalse, qfalse, qfalse },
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
	cl_hud = Cvar_Get( "cl_hud", "1", CVAR_ARCHIVE,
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
	Cvar_Get( "ef1_hub_episode", "1", CVAR_ARCHIVE,
		"current Season 1 Voyager campaign episode for ship hub dispatch (1..6)" );

	Cmd_AddCommand( "turbolift", []() {
		if ( DF3_FindShipHub( Com_GameId() ) ) {
			Cvar_Set( "cl_rmlMenu", "rml/turbolift.rml" );
		}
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
	rml_crawl = nullptr;
	rml_crawl_active = qfalse;
	rml_menu = nullptr;
	rml_menu_closing = nullptr;
	rml_menu_name[0] = '\0';
	rml_menu_failed[0] = '\0';
	rml_menu_dirty = 0;
	rml_menu_focusAfter[0] = '\0';
	rml_rows.clear();
	rml_menu_row = -1;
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
		element->SetInnerRML( CL_RmlEsc( text ) );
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
		if ( DF3_IsTurboliftAvailable( Com_GameId(), Cvar_VariableString( "mapname" ) ) ) {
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
	const char *gid = Com_GameId();
	const bool isEf1 = ( gid && !Q_stricmp( gid, "ef1" ) );
	const char *ef2Sfx = nullptr;
	const char *ef1Sfx = nullptr;
	switch ( kind ) {
	case RmlUiSfx::Hover:  ef2Sfx = "sound/misc/menu/hover.wav";  ef1Sfx = "sound/interface/button2.wav"; break;
	case RmlUiSfx::Click:  ef2Sfx = "sound/misc/menu/click.wav";  ef1Sfx = "sound/interface/button1.wav"; break;
	case RmlUiSfx::Back:   ef2Sfx = "sound/misc/menu/back1.wav";  ef1Sfx = "sound/interface/button3.wav"; break;
	case RmlUiSfx::Change: ef2Sfx = "sound/misc/menu/change.wav"; ef1Sfx = "sound/interface/button4.wav"; break;
	case RmlUiSfx::Reject: ef2Sfx = "sound/misc/menu/reject.wav"; ef1Sfx = "sound/interface/button5.wav"; break;
	}
	const char *primary = isEf1 ? ef1Sfx : ef2Sfx;
	const char *fallback = isEf1 ? ef2Sfx : ef1Sfx;
	sfxHandle_t sfx = primary ? S_RegisterSound( primary ) : 0;
	if ( !sfx && fallback ) {
		sfx = S_RegisterSound( fallback );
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
	const char *track = nullptr;
	if ( !Q_stricmp( gid, "ef1" ) ) {
		track = "music/elite1.mp3";
	} else {
		track = "sound/music/intro/intro.mp3";
	}
	extern qboolean S_FileExists( const char *psFilename );
	if ( S_FileExists( track ) ) {
		S_StartBackgroundTrack( track, track, qfalse );
		rml_menuMusicGame = gid;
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

// Back one, or out.
//
// Out is the empty string, which is the same thing the console would set: the
// interface has exactly one way to say "no screen", and a second one would be a
// second thing to keep in step.
void CL_RmlBack( void )
{
	const char *to = "";

	if ( rml_menu_depth > 0 ) {
		rml_menu_depth--;
		to = rml_menu_back[rml_menu_depth];
	}

	CL_RmlPlayUiSound( RmlUiSfx::Back );
	rml_menu_navigating = qtrue;
	Cvar_Set( "cl_rmlMenu", to );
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
		{ "ingamesavemenu",		"rml/save.rml" },
		{ "ingameloadmenu",		"rml/load.rml" },
		{ "controls",			"rml/controls.rml" },
		{ "workbench",			"rml/workbench.rml" },

		// The one the GAME asks for rather than the player. Every other name
		// here arrives from a key or a row; this one arrives because the player
		// died, from cgame, through CG_UI_SETACTIVE_MENU.
		{ "missionfailed_menu",	"rml/missionfailed.rml" },

		// THE TIER HUB, and it arrives the same way: from the GAME. A
		// target_level_change whose map name starts with a plus sends
		// "uimenu <the rest>", which is how the campaign gets back to a menu
		// between missions. Retail had one document per tier because its format
		// could not build a list; ours works out which tier it is, so all four
		// spellings land on the same screen.
		{ "ingameMissionSelect",	"rml/missions.rml" },
		{ "ingameMissionSelect1",	"rml/missions.rml" },
		{ "ingameMissionSelect2",	"rml/missions.rml" },
		{ "ingameMissionSelect3",	"rml/missions.rml" },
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

	// AMG-11: tier mission-select hub is disabled when the campaign runs linearly.
	if ( !Q_stricmp( document, "rml/missions.rml" ) && DF3_CampaignIsLinear( &DF3_GameDesc()->campaign ) ) {
		Com_Printf( "uimenu: '%s' is disabled in linear campaign mode\n", name );
		return qfalse;
	}

	// Physical Academy hub lightsaber workbench is JA-only (never available in JO).
	if ( !Q_stricmp( document, "rml/workbench.rml" ) ) {
		const df3GameDesc_t *desc = DF3_GameDesc();
		if ( !desc || !desc->loaded || !desc->workbenchStartUnlocked ) {
			Com_Printf( "uimenu: '%s' is not available in this game\n", name );
			return qfalse;
		}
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

	rml_menu_depth = 0;
	rml_menu_navigating = qtrue;
	Cvar_Set( "cl_rmlMenu", document );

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
	rml_crawl = nullptr;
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
	return ( rml_active && rml_context
		&& ( rml_menu || ( rml_menu_closing && cl_rmlMenu && cl_rmlMenu->string[0] ) ) )
		? qtrue : qfalse;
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

static void CL_RmlPopulateCrawlText( Rml::ElementDocument *doc )
{
	if ( !doc ) {
		return;
	}
	CL_RmlSetText( doc, "crawl_intro", rml_crawl_introKey[0] ? CL_RmlText( rml_crawl_introKey ) : "" );
	CL_RmlSetText( doc, "crawl_title", rml_crawl_titleKey[0] ? CL_RmlText( rml_crawl_titleKey ) : "" );
	CL_RmlSetText( doc, "crawl_body",  rml_crawl_bodyKey[0]  ? CL_RmlText( rml_crawl_bodyKey )  : "" );
	if ( Rml::Element *logo = doc->GetElementById( "crawl_logo" ) ) {
		if ( rml_crawl_logoSprite[0] ) {
			logo->SetProperty( "decorator", va( "image(%s)", rml_crawl_logoSprite ) );
		}
	}
}

void CL_RmlCrawlStart( const char *introKey, const char *logoSprite,
	const char *titleKey, const char *bodyKey )
{
	Q_strncpyz( rml_crawl_introKey,   introKey   ? introKey   : "", sizeof( rml_crawl_introKey ) );
	Q_strncpyz( rml_crawl_logoSprite, logoSprite ? logoSprite : "", sizeof( rml_crawl_logoSprite ) );
	Q_strncpyz( rml_crawl_titleKey,   titleKey   ? titleKey   : "", sizeof( rml_crawl_titleKey ) );
	Q_strncpyz( rml_crawl_bodyKey,    bodyKey    ? bodyKey    : "", sizeof( rml_crawl_bodyKey ) );
	rml_crawl_startUs = cls.realtime;
	rml_crawl_active = qtrue;
	if ( rml_crawl ) {
		CL_RmlPopulateCrawlText( rml_crawl );
	}
}

void CL_RmlCrawlStop( void )
{
	rml_crawl_active = qfalse;
	if ( rml_crawl ) {
		rml_crawl->Close();
		rml_crawl = nullptr;
	}
}

qboolean CL_RmlCrawlActive( void )
{
	return rml_crawl_active;
}

static void CL_RmlCrawlFrame( void )
{
	if ( !rml_crawl_active || !rml_context ) {
		return;
	}

	if ( !rml_crawl ) {
		rml_crawl = rml_context->LoadDocument( "rml/crawl.rml" );
		if ( !rml_crawl ) {
			Com_Printf( S_COLOR_RED "RmlUi: rml/crawl.rml did not load\n" );
			rml_crawl_active = qfalse;
			return;
		}
		CL_RmlPopulateCrawlText( rml_crawl );
		rml_crawl->SetProperty( "z-index", RML_Z_CRAWL );
		rml_crawl->Show();
	}

	const df3::crawl::Timing timing{};
	const bool hasIntro = ( rml_crawl_introKey[0] != '\0' );
	const bool hasLogo  = ( rml_crawl_logoSprite[0] != '\0' );
	const bool hasCrawl = ( rml_crawl_titleKey[0] != '\0' || rml_crawl_bodyKey[0] != '\0' );
	const int64_t elapsedMs = DF3_UsToMs( cls.realtime - rml_crawl_startUs );
	const df3::crawl::Sample s = df3::crawl::Evaluate( elapsedMs, timing, hasIntro, hasLogo, hasCrawl );

	if ( s.finished ) {
		CL_RmlCrawlStop();
		SCR_StopCinematic();
		return;
	}

	if ( Rml::Element *el = rml_crawl->GetElementById( "crawl_black" ) ) {
		el->SetProperty( "opacity", va( "%.3f", s.blackOpacity ) );
	}
	if ( Rml::Element *el = rml_crawl->GetElementById( "crawl_intro" ) ) {
		el->SetProperty( "opacity", va( "%.3f", s.introOpacity ) );
	}
	if ( Rml::Element *el = rml_crawl->GetElementById( "crawl_logo_wrap" ) ) {
		el->SetProperty( "opacity", va( "%.3f", s.logoOpacity ) );
	}
	if ( Rml::Element *el = rml_crawl->GetElementById( "crawl_logo" ) ) {
		el->SetProperty( "transform", va( "scale(%.4f)", s.logoScale ) );
	}
	if ( Rml::Element *el = rml_crawl->GetElementById( "crawl_viewport" ) ) {
		el->SetProperty( "opacity", va( "%.3f", s.crawlOpacity ) );
	}
	if ( Rml::Element *el = rml_crawl->GetElementById( "crawl_plane" ) ) {
		const float yDp = 480.0f - s.crawlProgress * 1260.0f;
		el->SetProperty( "transform", va( "perspective(360dp) rotateX(24deg) translateY(%.1fdp)", yDp ) );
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
	CL_RmlLocaliseTree( rml_select );
	CL_RmlLocaliseTree( rml_hud );
	CL_RmlPopulateCrawlText( rml_crawl );
}


void CL_RmlFrame( void )
{
	CL_RmlCheckLanguageReload();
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

	// THE FIFTH WANT. Only while there is a game to draw over and a snapshot to
	// read: cl.frame.ps is what the display shows, and an invalid frame is one
	// whose numbers mean nothing yet.
	const qboolean wantHud = ( cl_hud && cl_hud->integer &&
		cls.state == CA_ACTIVE && cl.frame.valid ) ? qtrue : qfalse;
	const qboolean wantSubtitles = ( ( cls.state == CA_ACTIVE || cls.state == CA_CINEMATIC ) &&
		!rml_sub_text.empty() ) ? qtrue : qfalse;
	const qboolean wantCrawl = rml_crawl_active;

	if ( !wantCrawl && rml_crawl ) {
		rml_crawl->Close();
		rml_crawl = nullptr;
	}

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
		( !wantTest && !wantInspector && !wantMenu && !wantConsole && !wantHud && !wantSubtitles && !wantCrawl ) ) {
		return;
	}

	if ( !CL_RmlSpace() ) {
		return;					// no renderer yet, so no space to lay out in
	}

	if ( !rml_context ) {
		rml_context = Rml::CreateContext( "df3",
			Rml::Vector2i( (int)rml_spaceW, (int)rml_spaceH ) );

		if ( !rml_context ) {
			Com_Printf( S_COLOR_RED "RmlUi: CreateContext failed\n" );
			Cvar_Set( "cl_rmlTest", "0" );
			return;
		}

		// dp, not px, and this is the line that makes a document portable.
		rml_context->SetDensityIndependentPixelRatio( rml_spaceH / RML_DESIGN_H );

		// The font the fixture and the game both have. Loaded by family name;
		// our font engine takes the bare name and finds the files itself.
		Rml::LoadFontFace( "franklin_medium" );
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
		// Zoom, turret, and force-sight overlays (UI-22, UI-68).
		CL_RmlZoom();
		// Beside the display and governed by the same switch: the overlay is
		// part of it, and a player who has turned the display off has not
		// asked to keep one corner of it.
		CL_RmlSelect();
		CL_RmlWheelFrame();
	}

	if ( wantSubtitles ) {
		CL_RmlSubtitles();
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

	// UI-69: toggle translucent veil over the blurred freeze-frame and hide
	// in-game HUD/select overlays cleanly while the pause backdrop is up.
	if ( rml_menu ) {
		rml_menu->SetClass( "backdrop-blur", wantBlur ? true : false );
	}
	if ( rml_menu_closing ) {
		rml_menu_closing->SetClass( "backdrop-blur", wantBlur ? true : false );
	}
	if ( rml_hud ) {
		if ( wantBlur && rml_hud->IsVisible() ) {
			rml_hud->Hide();
		} else if ( !wantBlur && wantHud && !rml_hud->IsVisible() ) {
			rml_hud->Show();
		}
	}
	if ( rml_zoom && wantBlur && rml_zoom->IsVisible() ) {
		rml_zoom->Hide();
	}
	if ( rml_select && wantBlur && rml_select->IsVisible() ) {
		rml_select->Hide();
	}
	if ( rml_wheel && wantBlur && rml_wheel->IsVisible() ) {
		rml_wheel->Hide();
	}

	if ( wantCrawl ) {
		CL_RmlCrawlFrame();
	}

	// LAST, so it is on top of everything else RmlUi has.
	if ( wantConsole ) {
		CL_RmlConsole();
	}

	// AND THE GAME STOPS WHILE A SCREEN IS UP.
	{
		const qboolean want = ( ( rml_menu || rml_menu_closing ) &&
			cls.state == CA_ACTIVE ) ? qtrue : qfalse;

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
		rml_select,
		rml_subtitles,
		rml_menu,
		rml_inspector,
		rml_console,
		rml_connect,
		rml_loading,
		rml_crawl,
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
	if ( !Q_stricmp( vfsPath, "rml/select.rml" ) ) {
		rml_select_tried = qfalse;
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

	if ( rml_select && !Q_stricmp( rml_select->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_select->Close();
		rml_select = next;
		CL_RmlLocaliseTree( rml_select );
		rml_select->SetProperty( "z-index", RML_Z_SELECT );
		rml_select->Show();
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

	if ( rml_crawl && !Q_stricmp( rml_crawl->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_crawl->Close();
		rml_crawl = next;
		CL_RmlPopulateCrawlText( rml_crawl );
		rml_crawl->SetProperty( "z-index", RML_Z_CRAWL );
		rml_crawl->Show();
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
