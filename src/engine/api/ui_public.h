/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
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

#ifndef __UI_PUBLIC_H__
#define __UI_PUBLIC_H__


#include "../../client/keycodes.h"


#define UI_API_VERSION	3


/*
===============================================================================

WHAT IS LEFT OF THE ENGINE-TO-INTERFACE CONTRACT, which is nothing.

This header named two things. The first was a list of functions the client was
allowed to call in the menu system - find a menu, paint it, ask how wide an item
is - and it existed because the alternative was what cl_cgame.cpp did for twenty
years: include ui_shared.h, the menu system's whole private vocabulary, 517
lines of it, and reach into menuDef_t from outside. The second was uiimport_t,
the struct of engine functions the interface was handed on its way up, because
single-player compiled the interface in rather than loading it as a module.

Both are gone with the menu system, and so is cl_hudlayout.cpp, which answered
the head-up display's lookups out of the same files for a while without being a
menu system. The interface is RmlUi, it is part of the client, it calls what it
needs by name, and its documents carry their own geometry.

The file is KEPT, empty of declarations, because it is one of the four headers
that describe the boundaries between the parts of this program and the list of
four is itself a statement - see src/engine/api/README.md. An empty one says the
boundary closed, which is a different thing from a file nobody can find.

===============================================================================
*/

#endif
