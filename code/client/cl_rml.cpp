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

void CL_RmlInit( void )
{
	if ( rml_active )
		return;

	Rml::SetSystemInterface( &rml_system );

	// AND THAT IS AS FAR AS THIS GOES TODAY, on purpose.
	//
	// Rml::Initialise() refuses without a font engine interface - it prints "No
	// font engine interface set!" and returns false - because the library is
	// built with RMLUI_FONT_ENGINE none, which is the whole reason FreeType is
	// not linked. So the font engine is not an optional second step: it is the
	// gate.
	//
	// It is also not a small one. GenerateString hands back textured meshes
	// through a RenderManager, so the font engine and the render interface are
	// one piece of work rather than two, and neither can be stubbed usefully -
	// a font engine that reports zero widths lays every document out wrong in a
	// way that reads as a layout defect.
	//
	// Calling Initialise() here anyway would put two red lines in the log of
	// every run for however long that takes. The version line below says the
	// library is present and linked, which is what this commit is for.
	Com_Printf( "RmlUi: %s linked, waiting on a font engine interface\n",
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

#else // JKX_RMLUI

void CL_RmlInit( void ) {}
void CL_RmlShutdown( void ) {}
qboolean CL_RmlActive( void ) { return qfalse; }

#endif // JKX_RMLUI
