/*
===========================================================================
Copyright (C) 2026 JKX contributors

This file is part of JKX.

JKX is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// WHO THE PLAYER MAY LOOK LIKE, read from the file system.
//
// The character screen's list is not a list anybody wrote down. It is what is
// on disk: every directory under models/players that carries a PlayerChoice.txt
// and a skin for each of the three parts, and for each part every .skin file
// with an icon beside it. A pk3 somebody installed adds a row; a pk3 they
// remove takes one away.
//
// This is the same walk the old interface does in UI_BuildPlayerModel_List, in
// the same order and with the same rules, and it is here rather than there for
// the reason the whole move exists: reading a directory is not drawing, and the
// thing that draws is going away.
//
// WHAT IT DELIBERATELY DOES NOT CARRY: the colour choices. A colour in
// PlayerChoice.txt is not a value, it is a line of MENU SCRIPT that the old
// interface executes when the row is picked - the one feeder in that interface
// whose payload is code. Deciding what to do about that is UI-41 and it is a
// decision, not a transcription.

#pragma once

// The three parts a character is assembled from, in the order the skin file
// names them: models/players/<species>/|head_x|torso_y|lower_z.
typedef enum {
	UI_PART_HEAD,
	UI_PART_TORSO,
	UI_PART_LEGS,
	UI_PART_COUNT
} uiPlayerPart_t;

// Read on first use. Nothing here holds a renderer handle, so nothing has to be
// thrown away when the renderer goes - the icons are registered by whoever
// draws them, from the names below.
int			UI_SpeciesCount( void );
const char	*UI_SpeciesName( int species );

int			UI_SpeciesSkinCount( int species, uiPlayerPart_t part );
const char	*UI_SpeciesSkin( int species, uiPlayerPart_t part, int skin );

// The icon a row shows, as a path with its extension - jpg, png or tga,
// whichever is there. Empty if none is.
const char	*UI_SpeciesSkinIcon( int species, uiPlayerPart_t part, int skin );

// Which row a name is, or -1. The cvars hold names rather than numbers, so
// every screen that opens has to turn one back into a row.
int			UI_SpeciesIndex( const char *name );

// The "characters" console command, which is how anything outside this file can
// see what the walk found.
void		CL_InitPlayers( void );

// Re-read the disk. Only a file system change can make the answer different -
// a pk3 mounted, a mod switched - and both of those already tear more down
// than this.
void		UI_SpeciesForget( void );
