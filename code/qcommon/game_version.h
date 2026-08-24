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
// WHAT THE NUMBERS MEAN, and none of the three is a free choice:
//
//   major   0 until milestone M3 - both campaigns played through, both games.
//           1.0 will therefore mean something rather than being a mood.
//   minor   WHICH PHASE OF THE ROADMAP is open. It moves when a phase closes,
//           not when a lot of work happens. Phase 2 is bring-up in single
//           player plus the monolith, and it closes when both campaigns run on
//           Vulkan.
//   patch   one per build handed over for live testing. That is the only event
//           it counts, so the number answers "how many times has this been in
//           front of a person", which is the useful question about a build.
//
// The fourth is Windows' doing: FILEVERSION takes exactly four numbers. It stays
// zero rather than pretending to be a build counter nobody increments.
//
// WHAT A BUILD ACTUALLY CALLS ITSELF is still not this. JK_VERSION is
// "JKX: <git describe --tags --always --dirty>", worked out at configure time,
// and that is the string in the log and the one worth asking somebody for -
// it names the commit, which these four numbers cannot. This exists so that a
// Windows executable's properties page does not claim to be somebody else's
// software, which it did: it said 1.0.1.1, the version Jedi Academy shipped at
// in 2003.
#define VERSION_MAJOR_RELEASE		0
#define VERSION_MINOR_RELEASE		2
#define VERSION_EXTERNAL_BUILD		4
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
