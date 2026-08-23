/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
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

#include "qcommon/q_version.h"

#if !defined(STRING) && !defined(XSTRING)
	// rather than including q_shared.h from win32 resource scripts (win32/*.rc)
	#define STRING( a ) #a
	#define XSTRING( a ) STRING( a )
#endif

// OURS, and this used to be Raven's.
//
// It said 1.0.1.1 - the version Jedi Academy shipped at in 2003 - and nothing
// had moved it since, so the properties page of every executable this project
// has ever produced claimed to be that. Not a big lie, and the kind that
// survives for years because nobody looks at it and it is never wrong enough to
// notice.
//
// Four numbers because that is what Windows resources want (FILEVERSION takes
// exactly four). Only the first two are used: major.minor, moved by hand when a
// tag is put on. The other two stay zero rather than pretending to be a build
// counter nobody increments.
//
// WHAT A BUILD ACTUALLY CALLS ITSELF is not this. JK_VERSION is
// "JKX: <git describe --tags --always --dirty>", worked out at configure time,
// and that is the string in the log and the one worth asking somebody for. This
// exists so that a Windows executable's properties page does not claim to be
// somebody else's software.
//
// 0.x while the campaign does not yet run end to end on both games. When it
// does, that is 1.0 and it will mean something.
#define VERSION_MAJOR_RELEASE		0
#define VERSION_MINOR_RELEASE		1
#define VERSION_EXTERNAL_BUILD		0
#define VERSION_INTERNAL_BUILD		0

#define VERSION_STRING XSTRING(VERSION_MAJOR_RELEASE) ", " XSTRING(VERSION_MINOR_RELEASE) ", " XSTRING(VERSION_EXTERNAL_BUILD) ", " XSTRING(VERSION_INTERNAL_BUILD) // "a, b, c, d"
#define VERSION_STRING_DOTTED XSTRING(VERSION_MAJOR_RELEASE) "." XSTRING(VERSION_MINOR_RELEASE) "." XSTRING(VERSION_EXTERNAL_BUILD) "." XSTRING(VERSION_INTERNAL_BUILD) // "a.b.c.d"

// JK_VERSION_OLD is gone. It spelled the same four numbers as "JA: v1.0.1.1",
// nothing in the tree used it, and what it named was Jedi Academy rather than
// this.
#if defined(_DEBUG)
	#define	JK_VERSION		"(debug)JKX: " GIT_TAG
#else
	#define	JK_VERSION		"JKX: " GIT_TAG
#endif
