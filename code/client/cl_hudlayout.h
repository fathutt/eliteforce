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

// The head-up display's layout, without the menu system.
//
// The game does not use the interface to DRAW its head-up display - it asks for
// a rectangle, a colour and a shader and paints them itself, forty-one times in
// cg_draw.cpp alone. That is the whole of what it needs from code/ui: a lookup
// by menu name and item name.
//
// So the lookup lives here instead, over a reader that understands the handful
// of keywords those files use. It is not a menu system and must not become one:
// no scripts, no focus, no ownerdraw, no painting. When the last screen has
// moved to RmlUi this is what the game keeps talking to, and eleven thousand
// lines of ui_shared.cpp go.

void		HL_Load( const char *listFile );

// Load if nothing is loaded, from the list the game's cg_hudFiles names.
void		HL_Ensure( void );
void		HL_Shutdown( void );

// How many menus were read. Zero means nothing was loaded and every lookup
// below will say no, which is how the callers tell "not built" from "not found".
int			HL_MenuCount( void );

qboolean	HL_GetMenuInfo( const char *menuName, int *x, int *y, int *w, int *h );
qboolean	HL_GetItemInfo( const char *menuName, const char *itemName,
				int *x, int *y, int *w, int *h, vec4_t *color, qhandle_t *background );
qboolean	HL_GetItemText( const char *menuName, const char *itemName,
				char *dest, int destSize );

// AND DRAWS THEM.
//
// Menu_Paint, Menu_PaintAll, Menus_OpenByName and Menus_CloseAll are the last
// four things the head-up display asks the old menu system for, and they are
// the only reason twenty thousand lines of it are still linked. These answer
// the same four questions from the same menus the three lookups above already
// answer from.
int			HL_MenuIndex( const char *menuName );
void		HL_PaintIndex( int index );
void		HL_PaintAll( void );
void		HL_OpenMenu( const char *menuName );
void		HL_CloseAll( void );
