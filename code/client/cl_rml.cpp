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

// Written by the two files beside this one. Declared here rather than in a
// header because nothing outside this trio has any business holding either.
Rml::RenderInterface *CL_RmlRenderInterface( void );
Rml::FontEngineInterface *CL_RmlFontEngine( void );

void CL_RmlInit( void )
{
	if ( rml_active )
		return;

	cl_rmlTest = Cvar_Get( "cl_rmlTest", "0", CVAR_TEMP,
		"draw a built-in RmlUi document over the frame; for the bench" );

	Rml::SetSystemInterface( &rml_system );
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

	rml_active = qfalse;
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
static Rml::Context *rml_context = NULL;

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

void CL_RmlFrame( void )
{
	if ( !rml_active || !cl_rmlTest || !cl_rmlTest->integer ) {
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

		Rml::ElementDocument *doc = rml_context->LoadDocumentFromMemory( rml_test_document );

		if ( !doc ) {
			Com_Printf( S_COLOR_RED "RmlUi: the test document did not parse\n" );
			Cvar_Set( "cl_rmlTest", "0" );
			return;
		}

		doc->Show();
		Com_Printf( "RmlUi: test document shown\n" );
	}

	// The virtual screen, not the window: everything this renderer's 2D path
	// takes is in 640x480 and the fitted rectangle is applied further down.
	re.Set2DSpace( 0, 0.0f );

	rml_context->Update();
	rml_context->Render();
}

#else // JKX_RMLUI

void CL_RmlFrame( void ) {}
void CL_RmlInit( void ) {}
void CL_RmlShutdown( void ) {}
qboolean CL_RmlActive( void ) { return qfalse; }

#endif // JKX_RMLUI
