/*
===========================================================================
Copyright (C) 2026 JKX contributors

This file is part of JKX.

JKX is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// RmlUi, brought up and taken down with the client.
//
// This is the first step of the interface migration and it deliberately draws
// nothing. What it settles is everything that has to be true before a document
// can exist: that the library builds against this tree's C++ dialect and
// warning set, that it links with no font engine and therefore no FreeType,
// that its diagnostics arrive in the engine's log instead of on stderr, and
// that its clock is the engine's.
//
// The order those were settled in is not an accident. A library that reports
// its own errors somewhere nobody reads is a library whose first real failure
// costs a day.

// RmlUi FIRST, before anything of ours.
//
// qcommon.h defines RoundUp and RoundDown as two-argument macros and
// RmlUi/Core/Math.h declares functions with those names. Whichever is second
// loses, and when it is RmlUi the error is "macro RoundUp requires 2 arguments,
// but only 1 given" from inside a library header, which reads as a bug in the
// library. Include order is the whole fix; undefining ours here would leave the
// next file in this directory to rediscover it.
#ifdef JKX_RMLUI
#include <RmlUi/Core.h>
#endif

#include "client.h"
#include "cl_rml.h"

#ifdef JKX_RMLUI

// The system interface: time and messages, and nothing else.
//
// Rml::SystemInterface also offers clipboard, cursor and translation hooks.
// None is overridden here, because each of them is a decision about behaviour
// and this file is not the place to make one silently - the defaults do
// nothing, which is visible, and a hook that half works is not.
class JkxRmlSystemInterface : public Rml::SystemInterface
{
public:
	// SECONDS, and the engine's own clock rather than the platform's.
	//
	// RmlUi animates and times transitions off this. Taking it from the
	// platform would mean the interface kept moving while the engine was
	// stopped in a load or a breakpoint, which is exactly the difference
	// between an interface that pauses with the game and one that does not.
	double GetElapsedTime() override
	{
		return (double)Com_Milliseconds() * 0.001;
	}

	bool LogMessage( Rml::Log::Type type, const Rml::String &message ) override
	{
		switch ( type )
		{
		case Rml::Log::LT_ALWAYS:
		case Rml::Log::LT_ERROR:
		case Rml::Log::LT_ASSERT:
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

static JkxRmlSystemInterface	rml_system;
static qboolean					rml_active = qfalse;

// The lever the bench pulls. Nothing in the game turns this on: it exists so
// that a lane can ask "did a document reach the frame" without a menu having
// been ported first, and so that the answer is a picture rather than a claim.
static cvar_t					*cl_rmlTest = NULL;

// The inspector panel, which is a tool rather than a test: off by default,
// turned on by whoever is looking at something.
static cvar_t					*cl_inspector = NULL;

// A document to draw instead of the old menu, by name.
//
// This is the migration switch, not a test hook: for as long as both interfaces
// exist, "draw this screen the new way" has to be one thing somebody can say.
// It takes a path rather than a boolean because the screens arrive one at a
// time and each of them is a file.
cvar_t							*cl_rmlMenu = NULL;
static qboolean					rml_test_shown = qfalse;

// Declared here and defined further down, beside the code that owns them.
// CL_RmlShutdown has to clear both and it is at the top of the file with the
// rest of the lifetime.
static Rml::Context				*rml_context;
static Rml::ElementDocument		*rml_inspector;
static Rml::ElementDocument		*rml_menu;
static char						rml_menu_name[MAX_QPATH];

// Written by the two files beside this one. Declared here rather than in a
// header because nothing outside this trio has any business holding either.
Rml::RenderInterface *CL_RmlRenderInterface( void );
Rml::FontEngineInterface *CL_RmlFontEngine( void );
Rml::FileInterface *CL_RmlFileInterface( void );

static void CL_RmlClick_f( void );

void CL_RmlInit( void )
{
	if ( rml_active )
		return;

	cl_rmlTest = Cvar_Get( "cl_rmlTest", "0", CVAR_TEMP,
		"draw a built-in RmlUi document over the frame; for the bench" );
	cl_inspector = Cvar_Get( "cl_inspector", "0", CVAR_TEMP,
		"renderer inspector panel: 0 off, 1 shown, 2 shown and taking the mouse" );

	cl_rmlMenu = Cvar_Get( "cl_rmlMenu", "", CVAR_TEMP,
		"an RML document to draw instead of the old menu, by path" );

	Cmd_AddCommand( "inspector_click", CL_RmlClick_f );

	Rml::SetSystemInterface( &rml_system );
	Rml::SetFileInterface( CL_RmlFileInterface() );
	Rml::SetRenderInterface( CL_RmlRenderInterface() );
	Rml::SetFontEngineInterface( CL_RmlFontEngine() );

	if ( !Rml::Initialise() )
	{
		Com_Printf( S_COLOR_RED "RmlUi: Initialise() failed\n" );
		return;
	}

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

	rml_active = qfalse;
	rml_context = NULL;
	rml_inspector = NULL;
	Rml::Shutdown();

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
	"body { font-family: ergoec; font-size: 24px; color: #33ccff; }"
	"div#a { position: absolute; left: 40px; top: 40px; width: 120px; height: 60px;"
	" background-color: #ff00ff; }"
	"div#b { position: absolute; left: 40px; top: 120px; width: 200px; height: 40px;"
	" background-color: #00ff66; }"
	"</style></head><body>"
	"<div id=\"a\"></div><div id=\"b\">JKX</div>"
	"</body></rml>";

// The inspector panel: the first thing this interface exists to draw, and now
// the first thing it can be clicked on.
//
// The settings are a table here rather than markup in the document, and the
// split is deliberate: WHICH cvars a build offers and what values each of them
// takes is code - it changes when the renderer changes - while how a row looks
// is style, and style is what an asset is for. The document carries an empty
// div and this fills it.
struct JkxInspectorOption {
	const char	*cvar;
	const char	*label;
	const char	*values;	// space separated, cycled in order
	qboolean	latched;	// needs vid_restart before it means anything
};

static const JkxInspectorOption rml_options[] = {
	{ "r_shadowMap",		"shadows",		"0 1",			qfalse },
	{ "r_shadowMapPCF",		"shadow filter","0 1 2 4",		qfalse },
	{ "r_toneMap",			"tone curve",	"0 1 2",		qfalse },
	{ "r_autoExposure",		"auto exposure","0 1",			qfalse },
	{ "r_softParticles",	"soft particles","0 1",			qfalse },
	{ "r_bloom",			"bloom",		"0 1",			qfalse },
	{ "r_DynamicGlow",		"dynamic glow",	"0 1",			qfalse },
	{ "r_ext_multisample",	"msaa",			"0 2 4 8",		qfalse },
	{ "r_swapInterval",		"vsync",		"0 1 2 3",		qfalse },
	{ "r_subdivisions",		"patch detail",	"1 2 4 8 16",	qtrue },
	// Last, because it is the one control that is a range rather than a cycle
	// and it draws differently. Also the one the bench clicks past.
	{ "r_debugView",		"debug view",	NULL,			qfalse },
	{ "r_normalMapping",	"normal maps",	"0 1",			qtrue },
	{ "r_specularMapping",	"specular maps","0 1",			qtrue },
	{ "r_cubeMapping",		"cubemaps",		"0 1",			qtrue },
};



static void CL_RmlSetText( Rml::ElementDocument *doc, const char *id, const char *text )
{
	Rml::Element *element = doc->GetElementById( id );

	if ( element ) {
		element->SetInnerRML( text );
	}
}

// Change one, and say so.
//
// The line in the console is not decoration. A latched setting looks broken
// when it is clicked - the number moves and the picture does not - so the panel
// says which ones need a restart, and it says it at the moment somebody is
// wondering rather than in a footnote they have already stopped reading. It is
// also what the bench reads, which is a second reason to have exactly one place
// that changes a setting.
static void CL_RmlSetting( const JkxInspectorOption *opt, const char *from, const char *to )
{
	Cvar_Set( opt->cvar, to );

	Com_Printf( "inspector: %s %s -> %s%s\n", opt->cvar, from, to,
		opt->latched ? " (needs vid_restart)" : "" );
}

// The next value in a setting's list, wrapping. An empty or missing list means
// the setting is not a cycle and something else drives it.
static void CL_RmlCycle( const JkxInspectorOption *opt )
{
	if ( !opt->values ) {
		return;
	}

	const char	*current = Cvar_VariableString( opt->cvar );
	char		list[128];
	char		*token;
	char		*save = NULL;
	qboolean	takeNext = qfalse;
	const char	*first = NULL;

	Q_strncpyz( list, opt->values, sizeof( list ) );

	for ( token = strtok_r( list, " ", &save ); token; token = strtok_r( NULL, " ", &save ) ) {
		if ( !first ) {
			first = token;
		}
		if ( takeNext ) {
			CL_RmlSetting( opt, current, token );
			return;
		}
		if ( !strcmp( token, current ) ) {
			takeNext = qtrue;
		}
	}

	// Off the end, or the value was not in the list at all - which happens the
	// moment somebody types one in the console. Either way the next press
	// starts the cycle again rather than doing nothing, because a control that
	// does nothing once is a control nobody trusts afterwards.
	if ( first ) {
		CL_RmlSetting( opt, current, first );
	}
}

// One click, on whatever was under the pointer.
//
// The listener is on the DOCUMENT rather than one per row: clicks bubble, the
// element that was hit carries its own id, and a listener per row would be
// twelve objects whose lifetime has to match twelve elements.
class JkxInspectorListener : public Rml::EventListener
{
public:
	void ProcessEvent( Rml::Event &event ) override
	{
		Rml::Element *element = event.GetTargetElement();

		while ( element ) {
			const Rml::String id = element->GetId();

			if ( !id.empty() ) {
				if ( id == "dv_prev" ) {
					const int view = Cvar_VariableIntegerValue( "r_debugView" );
					Cvar_Set( "r_debugView", va( "%i", ( view + 22 ) % 23 ) );
					return;
				}
				if ( id == "dv_next" ) {
					const int view = Cvar_VariableIntegerValue( "r_debugView" );
					Cvar_Set( "r_debugView", va( "%i", ( view + 1 ) % 23 ) );
					return;
				}
				for ( size_t i = 0; i < ARRAY_LEN( rml_options ); i++ ) {
					if ( id == Rml::String( "opt_" ) + rml_options[i].cvar ) {
						CL_RmlCycle( &rml_options[i] );
						return;
					}
				}
			}

			// The click may have landed on the value span rather than on the
			// row; the row is the thing with the id.
			element = element->GetParentNode();
		}
	}
};

static JkxInspectorListener rml_listener;

static void CL_RmlBuildOptions( void )
{
	Rml::Element *host = rml_inspector->GetElementById( "options" );

	if ( !host ) {
		return;
	}

	Rml::String html;

	for ( size_t i = 0; i < ARRAY_LEN( rml_options ); i++ ) {
		const JkxInspectorOption &opt = rml_options[i];

		if ( !opt.values ) {
			// The debug view is a range of twenty-three, not a toggle, so it
			// gets a pair of steppers instead of a cycle.
			html += Rml::String( "<div class=\"opt\"><span class=\"name\">" ) + opt.label +
				" </span><span id=\"dv_prev\">&lt;</span>"
				"<span class=\"value\" id=\"val_" + opt.cvar + "\"> 0 </span>"
				"<span id=\"dv_next\">&gt;</span></div>";
			continue;
		}

		html += Rml::String( "<div class=\"opt\" id=\"opt_" ) + opt.cvar + "\">"
			"<span class=\"name\">" + opt.label + ( opt.latched ? "* " : " " ) + "</span>"
			"<span class=\"value\" id=\"val_" + opt.cvar + "\">?</span></div>";
	}

	host->SetInnerRML( html );
}

static void CL_RmlInspector( void )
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

		CL_RmlBuildOptions();
		rml_inspector->AddEventListener( "click", &rml_listener );
		rml_inspector->Show();
		Com_Printf( "RmlUi: inspector shown, %i setting(s)\n", (int)ARRAY_LEN( rml_options ) );
	}

	// Rebuilt every frame rather than bound. RmlUi has a data binding system
	// and a dozen numbers do not need it; what they do need is to be right, and
	// a binding that silently stops updating looks exactly like a value that
	// stopped changing.
	CL_RmlSetText( rml_inspector, "fps",
		va( "%i", (int)( 1000.0f / (float)( cls.frametime > 0 ? cls.frametime : 1 ) ) ) );

	for ( size_t i = 0; i < ARRAY_LEN( rml_options ); i++ ) {
		const char *id = va( "val_%s", rml_options[i].cvar );

		if ( !rml_options[i].values ) {
			CL_RmlSetText( rml_inspector, id,
				va( " %s ", Cvar_VariableString( rml_options[i].cvar ) ) );
			continue;
		}
		CL_RmlSetText( rml_inspector, id, Cvar_VariableString( rml_options[i].cvar ) );
	}
}

/*
=================
CL_RmlClick_f

A click at a place, from the console.

This exists for the bench, and it is honest about what it does and does not
cover: everything from the context's hit test down - which element was under the
point, which listener fires, which cvar moves - and nothing above it, because
the platform half is SDL handing deltas to CL_MouseEvent and no test here has a
mouse. Naming the seam is worth more than a lane that pretends to cross it.
=================
*/
static void CL_RmlClick_f( void )
{
	if ( !rml_context || !rml_inspector ) {
		Com_Printf( "the inspector is not up\n" );
		return;
	}

	int x, y;

	if ( Cmd_Argc() == 2 ) {
		// By element, which is what the bench uses. Asking the document where a
		// row IS beats writing the number down: a row moves when a setting is
		// added above it, and a lane that clicks a coordinate would then click
		// its neighbour and pass - the wrong setting changing is still a
		// setting changing.
		Rml::Element *element = rml_inspector->GetElementById( Cmd_Argv( 1 ) );

		if ( !element ) {
			Com_Printf( "inspector_click: no element \"%s\"\n", Cmd_Argv( 1 ) );
			return;
		}

		const Rml::Vector2f pos = element->GetAbsoluteOffset();
		const Rml::Vector2f size = element->GetBox().GetSize( Rml::BoxArea::Border );

		x = (int)( pos.x + size.x * 0.5f );
		y = (int)( pos.y + size.y * 0.5f );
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
	rml_context->ProcessMouseButtonDown( 0, 0 );
	rml_context->ProcessMouseButtonUp( 0, 0 );

	Com_Printf( "inspector_click: %i %i\n", x, y );
}

/*
=================
CL_RmlRendererLost

Drop the context, because every handle in it belongs to a renderer that is being
torn down.

Not a shutdown: RmlUi itself stays up, with its interfaces and its loaded font
faces. What goes is the context and everything hanging off it - the documents,
their compiled meshes and the texture handles inside them - because a texture
handle here is a shader index, the shader table is about to be rebuilt, and an
index that still points at something is worse than one that points at nothing.
=================
*/
void CL_RmlRendererLost( void )
{
	if ( !rml_active || !rml_context ) {
		return;
	}

	Rml::RemoveContext( rml_context->GetName() );

	rml_context = NULL;
	rml_inspector = NULL;
	rml_menu = NULL;
	rml_menu_name[0] = '\0';
	rml_test_shown = qfalse;
}

/*
=================
CL_RmlWantsMouse
=================
*/
qboolean CL_RmlWantsMouse( void )
{
	return ( rml_active && rml_context && rml_inspector
		&& cl_inspector && cl_inspector->integer >= 2 ) ? qtrue : qfalse;
}

// The cursor, in the same 640x480 the document is laid out in.
//
// Kept here rather than taken from the menu system's, because the menu's
// belongs to the menu: it moves when the menu is up and stops when it is not,
// and the panel is meant to be usable in the middle of a map with no menu
// anywhere.
static float rml_cursorX = SCREEN_WIDTH * 0.5f;
static float rml_cursorY = SCREEN_HEIGHT * 0.5f;

void CL_RmlMouseMove( int dx, int dy )
{
	if ( !CL_RmlWantsMouse() ) {
		return;
	}

	rml_cursorX += (float)dx;
	rml_cursorY += (float)dy;

	rml_cursorX = Com_Clamp( 0.0f, (float)SCREEN_WIDTH, rml_cursorX );
	rml_cursorY = Com_Clamp( 0.0f, (float)SCREEN_HEIGHT, rml_cursorY );

	rml_context->ProcessMouseMove( (int)rml_cursorX, (int)rml_cursorY, 0 );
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
}

// The pointer, drawn by us.
//
// RmlUi asks the system interface to set a platform cursor, which is a thing
// this engine does not have - it is full screen with the pointer captured. So
// the panel draws its own, and it is a plain rectangle rather than an arrow
// because the arrow would be an asset and the point of it is to be visible.
static void CL_RmlDrawCursor( void )
{
	if ( !CL_RmlWantsMouse() ) {
		return;
	}

	re.SetColor( NULL );
	re.DrawStretchPic( rml_cursorX, rml_cursorY, 8, 12, 0, 0, 1, 1, cls.whiteShader );
}

// The document named by cl_rmlMenu, loaded when the name changes and hidden when
// it empties. One at a time: this is a screen standing in for the old one, and
// two screens standing in for one screen is not a thing to make possible by
// accident.
static void CL_RmlMenu( void )
{
	const char *want = cl_rmlMenu->string;

	if ( !strcmp( want, rml_menu_name ) ) {
		return;
	}

	Q_strncpyz( rml_menu_name, want, sizeof( rml_menu_name ) );

	if ( rml_menu ) {
		rml_menu->Close();
		rml_menu = NULL;
	}

	if ( !want[0] ) {
		return;
	}

	rml_menu = rml_context->LoadDocument( want );

	if ( !rml_menu ) {
		Com_Printf( S_COLOR_RED "RmlUi: %s did not load\n", want );
		Cvar_Set( "cl_rmlMenu", "" );
		rml_menu_name[0] = '\0';
		return;
	}

	rml_menu->Show();
	Com_Printf( "RmlUi: showing %s\n", want );
}

void CL_RmlFrame( void )
{
	const qboolean wantTest = ( cl_rmlTest && cl_rmlTest->integer ) ? qtrue : qfalse;
	const qboolean wantInspector = ( cl_inspector && cl_inspector->integer ) ? qtrue : qfalse;
	const qboolean wantMenu = ( cl_rmlMenu && ( cl_rmlMenu->string[0] || rml_menu ) ) ? qtrue : qfalse;

	if ( !rml_active || ( !wantTest && !wantInspector && !wantMenu ) ) {
		return;
	}

	if ( !rml_context ) {
		rml_context = Rml::CreateContext( "jkx", Rml::Vector2i( SCREEN_WIDTH, SCREEN_HEIGHT ) );

		if ( !rml_context ) {
			Com_Printf( S_COLOR_RED "RmlUi: CreateContext failed\n" );
			Cvar_Set( "cl_rmlTest", "0" );
			return;
		}

		// The font the fixture and the game both have. Loaded by family name;
		// our font engine takes the bare name and finds the files itself.
		Rml::LoadFontFace( "ergoec" );
	}

	if ( wantTest && !rml_test_shown ) {
		Rml::ElementDocument *doc = rml_context->LoadDocumentFromMemory( rml_test_document );

		if ( !doc ) {
			Com_Printf( S_COLOR_RED "RmlUi: the test document did not parse\n" );
			Cvar_Set( "cl_rmlTest", "0" );
			return;
		}

		doc->Show();
		rml_test_shown = qtrue;
		Com_Printf( "RmlUi: test document shown\n" );
	}

	if ( wantInspector ) {
		CL_RmlInspector();
	}

	if ( wantMenu ) {
		CL_RmlMenu();
	}

	// The virtual screen, not the window: everything this renderer's 2D path
	// takes is in 640x480 and the fitted rectangle is applied further down.
	re.Set2DSpace( 0, 0.0f );

	rml_context->Update();
	rml_context->Render();

	// After the document, so it is on top of it.
	CL_RmlDrawCursor();
}

#else // JKX_RMLUI

void CL_RmlFrame( void ) {}
qboolean CL_RmlWantsMouse( void ) { return qfalse; }
void CL_RmlMouseMove( int, int ) {}
void CL_RmlMouseButton( int, qboolean ) {}
void CL_RmlRendererLost( void ) {}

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

#endif // JKX_RMLUI
