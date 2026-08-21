/*
===========================================================================
Copyright (C) 2026 JKX contributors

This file is part of JKX.

JKX is free software; you can redistribute it and/or modify it under the terms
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

void CL_RmlInit( void );
void CL_RmlShutdown( void );

// Whether the library is up. Every future caller has to ask, because a build
// with BuildRmlUi off compiles this file to a pair of empty functions and the
// answer is then always no.
qboolean CL_RmlActive( void );
