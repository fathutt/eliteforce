/*
===========================================================================
Copyright (C) 2026 JKX contributors

This file is part of JKX.

JKX is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "client.h"
#include "cl_hudlayout.h"

// PC_ParseString, PC_ParseFloat and PC_ParseColor return TRUE ON FAILURE.
//
// They are error flags wearing a qboolean, and the name says the opposite of
// what the value means. Read the wrong way round they are silent: every field
// stays at its default, every menu comes out nameless, and the reader reports
// "0 menu(s)" from a file it opened and tokenised correctly. That is exactly
// how this file behaved for its first three runs.

// What a menu file says about one item, and nothing else.
//
// The real itemDef in ui_shared.h carries a hundred and some fields - scripts,
// focus sounds, feeders, ownerdraw numbers, text alignment, cvar bindings. None
// of them is ever read back through the three lookups the game uses, so none of
// them is here. A structure that holds only what somebody asks for cannot drift
// out of step with what it is for.
typedef struct {
	char		name[MAX_QPATH];
	float		rect[4];
	vec4_t		foreColor;
	char		background[MAX_QPATH];
	qhandle_t	shader;
	char		text[256];
} hlItem_t;

typedef struct {
	char		name[MAX_QPATH];
	float		rect[4];
	hlItem_t	*items;
	int			itemCount;
} hlMenu_t;

#define MAX_HL_MENUS	64
#define MAX_HL_ITEMS	256

static hlMenu_t	hl_menus[MAX_HL_MENUS];
static int		hl_menuCount;

// One block of items for every menu, sized once. A menu file with more items
// than this loses the tail and says so, which is the same thing the interface
// it replaces did and for the same reason: a head-up display missing its last
// element is a defect somebody can see, and a heap allocation per item is a
// lifetime somebody has to get right on every vid_restart.
static hlItem_t	hl_items[MAX_HL_ITEMS];
static int		hl_itemCount;

// Whether a load has been TRIED, which is not the same as whether it found
// anything. Without this a file with no menus in it - or a missing one - is
// re-read on every lookup, and the head-up display asks forty-one times a
// frame. Measured: five identical "0 menu(s)" lines in five consecutive
// frames, which is a file system call per element per frame.
static qboolean	hl_tried;

/*
=================
HL_SkipBlock

Everything from the current brace to its match, with nesting.

Menu files carry keywords this reader does not know and never will - scripts,
sounds, ownerdraw numbers - and most of them are a single token pair. The ones
that are not are blocks, and a reader that treated an unknown block's contents
as its own keywords would find "rect" inside somebody's mouseEnter script and
believe it.
=================
*/
static void HL_SkipBlock( void )
{
	int depth = 1;

	while ( depth > 0 ) {
		const char *token = PC_ParseExt();

		if ( !token || !token[0] ) {
			return;
		}

		if ( !strcmp( token, "{" ) ) {
			depth++;
		} else if ( !strcmp( token, "}" ) ) {
			depth--;
		}
	}
}

static qboolean HL_ParseRect( float *rect )
{
	for ( int i = 0; i < 4; i++ ) {
		if ( PC_ParseFloat( &rect[i] ) ) {
			return qfalse;
		}
	}

	return qtrue;
}

static void HL_ParseItem( hlMenu_t *menu )
{
	if ( hl_itemCount >= MAX_HL_ITEMS ) {
		Com_Printf( S_COLOR_YELLOW "hud layout: more than %i items, the rest are "
			"dropped\n", MAX_HL_ITEMS );
		HL_SkipBlock();
		return;
	}

	hlItem_t *item = &hl_items[hl_itemCount];

	memset( item, 0, sizeof( *item ) );

	item->foreColor[0] = 1.0f;
	item->foreColor[1] = 1.0f;
	item->foreColor[2] = 1.0f;
	item->foreColor[3] = 1.0f;

	int depth = 1;

	while ( depth > 0 ) {
		const char *token = PC_ParseExt();

		if ( !token || !token[0] ) {
			return;
		}

		if ( !strcmp( token, "{" ) ) {
			// A block inside an item, which this reader does not read.
			HL_SkipBlock();
			continue;
		}

		if ( !strcmp( token, "}" ) ) {
			depth--;
			continue;
		}

		if ( !Q_stricmp( token, "name" ) ) {
			const char *value;

			if ( !PC_ParseString( &value ) ) {
				Q_strncpyz( item->name, value, sizeof( item->name ) );
			}
		} else if ( !Q_stricmp( token, "rect" ) ) {
			HL_ParseRect( item->rect );
		} else if ( !Q_stricmp( token, "forecolor" ) ) {
			PC_ParseColor( &item->foreColor );
		} else if ( !Q_stricmp( token, "background" ) ) {
			const char *value;

			if ( !PC_ParseString( &value ) ) {
				Q_strncpyz( item->background, value, sizeof( item->background ) );
			}
		} else if ( !Q_stricmp( token, "text" ) ) {
			const char *value;

			if ( !PC_ParseString( &value ) ) {
				Q_strncpyz( item->text, value, sizeof( item->text ) );
			}
		}
	}

	if ( !item->name[0] ) {
		// Nameless items exist and are decoration. Nothing can look one up, so
		// keeping it would only spend a slot.
		return;
	}

	if ( !menu->items ) {
		menu->items = item;
	}

	menu->itemCount++;
	hl_itemCount++;
}

static void HL_ParseMenu( void )
{
	if ( hl_menuCount >= MAX_HL_MENUS ) {
		Com_Printf( S_COLOR_YELLOW "hud layout: more than %i menus, the rest are "
			"dropped\n", MAX_HL_MENUS );
		HL_SkipBlock();
		return;
	}

	hlMenu_t *menu = &hl_menus[hl_menuCount];

	memset( menu, 0, sizeof( *menu ) );

	// The opening brace of the menuDef.
	const char *token = PC_ParseExt();

	if ( !token || strcmp( token, "{" ) != 0 ) {
		return;
	}

	int depth = 1;

	while ( depth > 0 ) {
		token = PC_ParseExt();

		if ( !token || !token[0] ) {
			return;
		}

		if ( !strcmp( token, "}" ) ) {
			depth--;
			continue;
		}

		if ( !Q_stricmp( token, "itemDef" ) ) {
			const char *brace = PC_ParseExt();

			if ( brace && !strcmp( brace, "{" ) ) {
				HL_ParseItem( menu );
			}
			continue;
		}

		if ( !strcmp( token, "{" ) ) {
			HL_SkipBlock();
			continue;
		}

		if ( !Q_stricmp( token, "name" ) ) {
			const char *value;

			if ( !PC_ParseString( &value ) ) {
				Q_strncpyz( menu->name, value, sizeof( menu->name ) );
			}
		} else if ( !Q_stricmp( token, "rect" ) ) {
			HL_ParseRect( menu->rect );
		}
	}

	if ( menu->name[0] ) {
		hl_menuCount++;
	}
}

static void HL_LoadMenuFile( const char *fileName )
{
	char	*buffer;
	const int len = PC_StartParseSession( fileName, &buffer );

	if ( len <= 0 ) {
		Com_Printf( S_COLOR_YELLOW "hud layout: %s not found\n", fileName );
		return;
	}

	while ( 1 ) {
		const char *token = PC_ParseExt();

		if ( !token || !token[0] ) {
			break;
		}


		if ( !Q_stricmp( token, "menuDef" ) ) {
			HL_ParseMenu();
		}
	}

	PC_EndParseSession( buffer );
}

/*
=================
HL_Load

The list file, and every menu file it names.

The list is the same one the game already points at through cg_hudFiles, and it
is read the same way: a loadmenu block of quoted paths. Reading the game's own
file rather than one of ours is what makes this a move rather than a rewrite -
the answers have to be the ones the old reader gave, and the only way to be sure
is to read the same input.
=================
*/
void HL_Load( const char *listFile )
{
	HL_Shutdown();

	hl_tried = qtrue;

	char	*buffer;
	const int len = PC_StartParseSession( listFile, &buffer );

	if ( len <= 0 ) {
		Com_Printf( S_COLOR_YELLOW "hud layout: %s not found\n", listFile );
		return;
	}

	// The whole list is read before any of it is opened, because opening a
	// menu file starts a parse session and there is exactly one of those.
	char	files[MAX_HL_MENUS][MAX_QPATH];
	int		count = 0;
	qboolean inList = qfalse;

	while ( count < MAX_HL_MENUS ) {
		const char *token = PC_ParseExt();

		if ( !token || !token[0] ) {
			break;
		}

		if ( !inList ) {
			if ( !Q_stricmp( token, "loadmenu" ) ) {
				const char *brace = PC_ParseExt();

				if ( brace && !strcmp( brace, "{" ) ) {
					inList = qtrue;
				}
			}
			continue;
		}

		if ( !strcmp( token, "}" ) ) {
			break;
		}

		Q_strncpyz( files[count++], token, sizeof( files[0] ) );
	}

	PC_EndParseSession( buffer );

	for ( int i = 0; i < count; i++ ) {
		HL_LoadMenuFile( files[i] );
	}

	// The shaders, after the files rather than during them: registering one
	// reads from the file system, and doing that inside a parse session is how
	// a reader ends up reading somebody else's file.
	for ( int i = 0; i < hl_itemCount; i++ ) {
		if ( hl_items[i].background[0] ) {
			hl_items[i].shader = re.RegisterShaderNoMip( hl_items[i].background );
		}
	}

	Com_Printf( "hud layout: %i menu(s), %i item(s) from %s\n",
		hl_menuCount, hl_itemCount, listFile );
}

void HL_Shutdown( void )
{
	hl_menuCount = 0;
	hl_itemCount = 0;
	hl_tried = qfalse;
}

int HL_MenuCount( void )
{
	return hl_menuCount;
}

/*
=================
HL_Ensure

Loaded on first use, and thrown away when the renderer goes.

Lazily rather than at a start-up point, because there is no start-up point that
is after the file system, after the renderer and before the game asks: the game
asks from inside its first frame. The shader handles are the reason it has to be
thrown away - they are indices into a table the renderer rebuilds.
=================
*/
void HL_Ensure( void )
{
	if ( hl_tried ) {
		return;
	}

	const char *list = Cvar_VariableString( "cg_hudFiles" );

	HL_Load( list[0] ? list : "ui/jahud.txt" );
}

static const hlMenu_t *HL_FindMenu( const char *menuName )
{
	for ( int i = 0; i < hl_menuCount; i++ ) {
		if ( !Q_stricmp( hl_menus[i].name, menuName ) ) {
			return &hl_menus[i];
		}
	}

	return NULL;
}

static const hlItem_t *HL_FindItem( const hlMenu_t *menu, const char *itemName )
{
	for ( int i = 0; i < menu->itemCount; i++ ) {
		if ( !Q_stricmp( menu->items[i].name, itemName ) ) {
			return &menu->items[i];
		}
	}

	return NULL;
}

qboolean HL_GetMenuInfo( const char *menuName, int *x, int *y, int *w, int *h )
{
	const hlMenu_t *menu = HL_FindMenu( menuName );

	if ( !menu ) {
		return qfalse;
	}

	*x = (int)menu->rect[0];
	*y = (int)menu->rect[1];

	// Jedi Outcast's caller asks for the position and not the size, and its
	// menus are authored so that the two would not agree. The same shape the
	// old lookup had, kept deliberately: this is a move.
	if ( !Com_IsOutcast() ) {
		*w = (int)menu->rect[2];
		*h = (int)menu->rect[3];
	}

	return qtrue;
}

qboolean HL_GetItemInfo( const char *menuName, const char *itemName,
	int *x, int *y, int *w, int *h, vec4_t *color, qhandle_t *background )
{
	const hlMenu_t *menu = HL_FindMenu( menuName );

	if ( !menu ) {
		return qfalse;
	}

	const hlItem_t *item = HL_FindItem( menu, itemName );

	if ( !item ) {
		return qfalse;
	}

	// The caller passes pointers straight out of the game's address space, so
	// two of them are allowed to be null and the answer is then "no" rather
	// than a write through zero.
	if ( !color || !background ) {
		return qfalse;
	}

	// The menu's origin plus the item's own rectangle, because that is what the
	// item's rectangle MEANS: the file writes it relative to the menu, and the
	// old reader added the origin in Item_UpdatePosition before anyone could
	// see it. Found by the check below rather than by reading that function -
	// the item was drawn twenty units up and to the left of where it belongs,
	// which on a head-up display is a shield bar overlapping a number.
	*x = (int)( menu->rect[0] + item->rect[0] );
	*y = (int)( menu->rect[1] + item->rect[1] );
	*w = (int)item->rect[2];
	*h = (int)item->rect[3];

	(*color)[0] = item->foreColor[0];
	(*color)[1] = item->foreColor[1];
	(*color)[2] = item->foreColor[2];
	(*color)[3] = item->foreColor[3];

	*background = item->shader;
	return qtrue;
}

qboolean HL_GetItemText( const char *menuName, const char *itemName,
	char *dest, int destSize )
{
	const hlMenu_t *menu = HL_FindMenu( menuName );

	if ( !menu ) {
		return qfalse;
	}

	const hlItem_t *item = HL_FindItem( menu, itemName );

	if ( !item ) {
		return qfalse;
	}

	Q_strncpyz( dest, item->text, destSize );
	return qtrue;
}
