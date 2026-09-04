/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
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

	// WHAT IT TAKES TO DRAW ONE, which the three lookups never needed.
	//
	// The game asks for a rectangle, a colour and a shader and paints the rest
	// itself; the frame the rectangle sits in is painted by the menu system,
	// and these six fields are that frame. Nothing else in Window_Paint's
	// hundred and thirty lines applies to a head-up display: there is no focus
	// to fade, no team to colour, and no cinematic behind a health bar.
	int			type;
	int			style;
	vec4_t		backColor;
	int			border;
	float		borderSize;
	vec4_t		borderColor;
	qboolean	visible;
	float		textScale;
	int			textAlign;
	float		textAlignX;
	float		textAlignY;
	int			textStyle;
	int			font;
} hlItem_t;

typedef struct {
	char		name[MAX_QPATH];
	float		rect[4];
	hlItem_t	*items;
	int			itemCount;

	int			style;
	vec4_t		backColor;
	char		background[MAX_QPATH];
	qhandle_t	shader;
	qboolean	fullScreen;

	// TWO BITS WHERE THE OLD SYSTEM HAS ONE, and the reason is timing rather
	// than taste.
	//
	// The old menu system kept a single WINDOW_VISIBLE: the file sets it with
	// "visible 1", Menus_OpenByName set it, Menus_CloseAll cleared it, and
	// Menu_PaintAll painted whatever had it. Copied literally, this reader
	// stopped painting the head-up display: the game closes everything at the
	// end of its own start-up, and by then THIS reader has already read the hud
	// files - it reads them on the first lookup, which happens during loading -
	// while the old one had not (measured while both existed: menuCount was 1,
	// the front end's own menu, at every single close). So the one flag the old
	// system cleared there was never the file's, and a reader that clears its
	// own loses the display.
	//
	// Split, the rule survives the difference in timing: what the FILE says is
	// permanent, what the GAME opened is what closing takes away. Painted if
	// either.
	qboolean	visible;
	qboolean	open;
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

// THE FONTS A MENU FILE'S "font 2" MEANS.
//
// It is not a renderer handle and never was: it is a position in the list the
// INTERFACE registered while reading its own assets block, one-based, and out
// of range means the medium one. Two files decide it - the hud file says the
// number, ui/menus.txt says what the numbers are - and a reader of one that
// guessed at the other would put the head-up display's text in whatever font
// happened to be registered first.
#define MAX_HL_FONTS	16

static int		hl_fonts[MAX_HL_FONTS];
static int		hl_fontCount;
static int		hl_mediumFont;

static int HL_RegisterFont( const char *name )
{
	int handle = re.RegisterFont( name );

	if ( handle == 0 ) {
		// The same fall-back the interface has, and the same name. A hud file
		// that asks for a font nobody shipped gets the one everybody has.
		handle = re.RegisterFont( "franklin-medium" );
	}

	if ( handle ) {
		int i;

		for ( i = 0; i < hl_fontCount; i++ ) {
			if ( hl_fonts[i] == handle ) {
				break;
			}
		}

		if ( i == hl_fontCount && hl_fontCount < MAX_HL_FONTS ) {
			hl_fonts[hl_fontCount++] = handle;
		}
	}

	return handle;
}

// One-based, and out of range is the medium one.
static int HL_FontFromMenuIndex( int index )
{
	index--;

	if ( index < 0 || index >= hl_fontCount ) {
		return hl_mediumFont;
	}

	return hl_fonts[index];
}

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

// The six style names in the order the menu files were written against, because
// the number a file means IS the position in this list. Same for the three
// alignments. Copying the order rather than the code is what keeps this a
// reader of the same files rather than a fork of the menu system.
static const char *hl_styles[] = {
	"WINDOW_STYLE_EMPTY",
	"WINDOW_STYLE_FILLED",
	"WINDOW_STYLE_GRADIENT",
	"WINDOW_STYLE_SHADER",
	"WINDOW_STYLE_TEAMCOLOR",
	"WINDOW_STYLE_CINEMATIC",
	NULL
};

static const char *hl_types[] = {
	"ITEM_TYPE_TEXT",
	"ITEM_TYPE_BUTTON",
	"ITEM_TYPE_RADIOBUTTON",
	"ITEM_TYPE_CHECKBOX",
	"ITEM_TYPE_EDITFIELD",
	"ITEM_TYPE_COMBO",
	"ITEM_TYPE_LISTBOX",
	"ITEM_TYPE_MODEL",
	"ITEM_TYPE_OWNERDRAW",
	"ITEM_TYPE_NUMERICFIELD",
	"ITEM_TYPE_SLIDER",
	"ITEM_TYPE_YESNO",
	"ITEM_TYPE_MULTI",
	"ITEM_TYPE_BIND",
	"ITEM_TYPE_TEXTSCROLL",
	NULL
};

static const char *hl_aligns[] = {
	"ITEM_ALIGN_LEFT",
	"ITEM_ALIGN_CENTER",
	"ITEM_ALIGN_RIGHT",
	NULL
};

static int HL_ParseNamed( const char **table )
{
	const char *value;

	if ( PC_ParseString( &value ) ) {
		return 0;
	}

	for ( int i = 0; table[i]; i++ ) {
		if ( !Q_stricmp( value, table[i] ) ) {
			return i;
		}
	}

	// A bare number is also allowed and some files use one. atoi of a name it
	// does not know is zero, which is the same thing the old parser did with an
	// unknown style: leave it empty rather than guess.
	return atoi( value );
}

static qboolean HL_ParseBool( void )
{
	int value = 0;

	if ( PC_ParseInt( &value ) ) {
		return qfalse;
	}

	return value ? qtrue : qfalse;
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

	// A tenth of nothing. The old parser's default, and it matters: an item
	// that says "text" and forgets "textscale" draws at this size or not at
	// all, and "not at all" is the kind of difference nobody notices until the
	// ammo counter is missing.
	item->textScale = 0.1f;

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
		} else if ( !Q_stricmp( token, "backcolor" ) ) {
			PC_ParseColor( &item->backColor );
		} else if ( !Q_stricmp( token, "bordercolor" ) ) {
			PC_ParseColor( &item->borderColor );
		} else if ( !Q_stricmp( token, "style" ) ) {
			item->style = HL_ParseNamed( hl_styles );
		} else if ( !Q_stricmp( token, "type" ) ) {
			item->type = HL_ParseNamed( hl_types );
		} else if ( !Q_stricmp( token, "border" ) ) {
			int value = 0;

			if ( !PC_ParseInt( &value ) ) {
				item->border = value;
			}
		} else if ( !Q_stricmp( token, "bordersize" ) ) {
			PC_ParseFloat( &item->borderSize );
		} else if ( !Q_stricmp( token, "visible" ) ) {
			item->visible = HL_ParseBool();
		} else if ( !Q_stricmp( token, "textscale" ) ) {
			PC_ParseFloat( &item->textScale );
		} else if ( !Q_stricmp( token, "textalign" ) ) {
			item->textAlign = HL_ParseNamed( hl_aligns );
		} else if ( !Q_stricmp( token, "textalignx" ) ) {
			PC_ParseFloat( &item->textAlignX );
		} else if ( !Q_stricmp( token, "textaligny" ) ) {
			PC_ParseFloat( &item->textAlignY );
		} else if ( !Q_stricmp( token, "textstyle" ) ) {
			int value = 0;

			if ( !PC_ParseInt( &value ) ) {
				item->textStyle = value;
			}
		} else if ( !Q_stricmp( token, "font" ) ) {
			int value = 0;

			if ( !PC_ParseInt( &value ) ) {
				item->font = HL_FontFromMenuIndex( value );
			}
		}
	}

	// A BORDERED ITEM SITS ONE BORDER IN.
	//
	// Item_SetScreenCoords adds borderSize to both axes before it adds the
	// menu's origin, so an item with a border is drawn - and REPORTED - two
	// units down and right of where its own file says. Nothing about that is
	// documented and nothing else in the format behaves like it; it is here
	// because the old reader does it, and the game asks both readers the same
	// question and compares the answers.
	if ( item->border != 0 ) {
		item->rect[0] += item->borderSize;
		item->rect[1] += item->borderSize;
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
		} else if ( !Q_stricmp( token, "backcolor" ) ) {
			PC_ParseColor( &menu->backColor );
		} else if ( !Q_stricmp( token, "style" ) ) {
			menu->style = HL_ParseNamed( hl_styles );
		} else if ( !Q_stricmp( token, "background" ) ) {
			const char *value;

			if ( !PC_ParseString( &value ) ) {
				Q_strncpyz( menu->background, value, sizeof( menu->background ) );
			}
		} else if ( !Q_stricmp( token, "fullscreen" ) ) {
			menu->fullScreen = HL_ParseBool();
		} else if ( !Q_stricmp( token, "visible" ) ) {
			menu->visible = HL_ParseBool();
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
HL_LoadFonts

The interface's assets block, read for the four lines in it that a head-up
display depends on.

This is the one thing a hud file cannot tell us. "font 2" is a position in a
list, and the list is built while the INTERFACE reads its own menu files, in the
order they name fonts - so a reader that skipped them would have no list to
count into, every number would fall back to the medium one, and on a build with
no interface data at all that is zero, which draws nothing. Which is what
happened, in both painters at once, and the frame comparison passed on it.

The block is in the menu files rather than in the list that names them, and
finding that out cost a run: put in menus.txt it is an unknown keyword to the
interface's own reader, which then re-reads the file from the top, for ever.

Registered BEFORE the hud files rather than after, because the numbers in them
are resolved as they are parsed, exactly as the old parser resolved them.
=================
*/
static void HL_LoadFonts( void )
{
	hl_fontCount = 0;
	hl_mediumFont = 0;

	const char *list = Cvar_VariableString( "ui_menuFiles" );

	if ( !list[0] ) {
		list = "ui/menus.txt";
	}

	// THE LIST FIRST, WHOLE, before any of the files in it is opened. There is
	// one parse session, and opening the second file while the first is open
	// loses both.
	char	files[MAX_HL_MENUS][MAX_QPATH];
	int		count = 0;

	{
		char		*buffer;
		const int	len = PC_StartParseSession( list, &buffer );

		if ( len <= 0 ) {
			// No interface data at all is a legitimate state - a build can ship
			// without it - and the head-up display still has to come up. Every
			// font number then resolves to nothing, which is exactly what the
			// old reader does with an empty list.
			return;
		}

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
	}

	for ( int i = 0; i < count; i++ ) {
		char		*buffer;
		const int	len = PC_StartParseSession( files[i], &buffer );

		if ( len <= 0 ) {
			continue;
		}

		qboolean inAssets = qfalse;

		while ( 1 ) {
			const char *token = PC_ParseExt();

			if ( !token || !token[0] ) {
				break;
			}

			if ( !inAssets ) {
				if ( !Q_stricmp( token, "assetGlobalDef" ) ) {
					const char *brace = PC_ParseExt();

					if ( brace && !strcmp( brace, "{" ) ) {
						inAssets = qtrue;
					}
				}
				continue;
			}

			if ( !strcmp( token, "}" ) ) {
				inAssets = qfalse;
				continue;
			}

			if ( !strcmp( token, "{" ) ) {
				HL_SkipBlock();
				continue;
			}

			// The order they are named in is the order they are numbered in,
			// and the names are historical: small, medium and big were three
			// sizes of one font once and are three unrelated fonts now.
			const qboolean isFont = ( !Q_stricmp( token, "smallFont" ) ||
				!Q_stricmp( token, "mediumFont" ) ||
				!Q_stricmp( token, "bigFont" ) ||
				!Q_stricmp( token, "font" ) ) ? qtrue : qfalse;

			if ( !isFont ) {
				continue;
			}

			const qboolean isMedium = ( !Q_stricmp( token, "mediumFont" ) ||
				!Q_stricmp( token, "font" ) ) ? qtrue : qfalse;
			const char *name;

			if ( PC_ParseString( &name ) ) {
				continue;
			}

			const int handle = HL_RegisterFont( name );

			if ( isMedium ) {
				hl_mediumFont = handle;
			}
		}

		PC_EndParseSession( buffer );
	}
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

	HL_LoadFonts();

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

	for ( int i = 0; i < hl_menuCount; i++ ) {
		if ( hl_menus[i].background[0] ) {
			hl_menus[i].shader = re.RegisterShaderNoMip( hl_menus[i].background );
		}
	}

	Com_Printf( "hud layout: %i menu(s), %i item(s) from %s\n",
		hl_menuCount, hl_itemCount, listFile );
}

void HL_Shutdown( void )
{
	hl_menuCount = 0;
	hl_itemCount = 0;
	hl_fontCount = 0;
	hl_mediumFont = 0;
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

/*
=================
loadhud

Read the files again, without leaving the map.

The game module used to own this command, because the game module was what
parsed those files. It does not any more - the engine reads them - so the
command moved with the reading, and it got better on the way: the old one worked
only while a map was running, and this one works whenever somebody wants to look
at a .menu file and see what changed.

Thrown away rather than reloaded in place, because "throw it away and let the
next lookup load it" is the path HL_Ensure already takes on every renderer
restart and is therefore the one that is exercised.
=================
*/
static void HL_Load_f( void )
{
	HL_Shutdown();
	HL_Ensure();
}

void HL_Init( void )
{
	Cmd_AddCommand( "loadhud", HL_Load_f );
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

/*
=================
HL_PaintWindow

The frame one element sits in.

Window_Paint in ui_shared.cpp is a hundred and thirty lines because it paints a
MENU SYSTEM: focus fades, team colours, player colours, cinematics, five kinds
of border. A head-up display is drawn from two of those - a filled box and a
shader - and every one of the others would be painted underneath something the
game draws itself a moment later. What is here is what a hud file can ask for
and get a different picture by asking.

The gradient bar is the one thing deliberately not reproduced: its shader is
declared in the INTERFACE's assets block, not in any hud file, so a reader of
hud files has no way to name it. A gradient window is painted as a flat bar of
the same colour, which is the same bar without the fade across it. Recorded as
UI-34.
=================
*/
#define HL_STYLE_EMPTY		0
#define HL_STYLE_FILLED		1
#define HL_STYLE_GRADIENT	2
#define HL_STYLE_SHADER		3

#define HL_BORDER_NONE		0
#define HL_BORDER_FULL		1
#define HL_BORDER_HORZ		2
#define HL_BORDER_VERT		3

/*
=================
HL_BorderScale

The interface's own idea of how big a unit is.

Four by three fitted into the window: the same rectangle the renderer draws the
640 by 480 space into, and its width over 640. Recomputed on every border rather
than cached, because it is read a handful of times a frame and a cached copy is
one more thing that has to be told when the window changes size.
=================
*/
static float HL_BorderScale( void )
{
	const float vidW = (float)cls.glconfig.vidWidth;
	const float vidH = (float)cls.glconfig.vidHeight;

	if ( vidW <= 0.0f || vidH <= 0.0f ) {
		return 1.0f;
	}

	const float frameAspect = (float)SCREEN_WIDTH / (float)SCREEN_HEIGHT;
	const float windowAspect = vidW / vidH;
	const float frameW = ( windowAspect > frameAspect ) ? vidH * frameAspect : vidW;

	return frameW / (float)SCREEN_WIDTH;
}

static void HL_PaintWindow( const float *rect, int style, const vec4_t backColor,
	const vec4_t foreColor, qhandle_t shader, int border, float borderSize,
	const vec4_t borderColor )
{
	if ( style == HL_STYLE_EMPTY && border == HL_BORDER_NONE ) {
		return;
	}

	float x = rect[0];
	float y = rect[1];
	float w = rect[2];
	float h = rect[3];

	// The border eats into the fill, and the one it takes off the far edge is
	// one MORE than it took off the near one. That asymmetry is in the old
	// painter and it is not a rounding accident: a one pixel border drawn on
	// the rectangle's own edge would otherwise be painted over by the fill.
	if ( border != HL_BORDER_NONE ) {
		x += borderSize;
		y += borderSize;
		w -= borderSize + 1.0f;
		h -= borderSize + 1.0f;
	}

	if ( style == HL_STYLE_FILLED || style == HL_STYLE_GRADIENT ) {
		if ( style == HL_STYLE_FILLED && shader ) {
			re.SetColor( backColor );
			SCR_DrawPic( x, y, w, h, shader );
			re.SetColor( NULL );
		} else {
			SCR_FillRect( x, y, w, h, backColor );
		}
	} else if ( style == HL_STYLE_SHADER && shader ) {
		re.SetColor( foreColor );
		SCR_DrawPic( x, y, w, h, shader );
		re.SetColor( NULL );
	}

	if ( border == HL_BORDER_NONE || borderSize <= 0.0f ) {
		return;
	}

	// THE THICKNESS IS SCALED TWICE, and that is not a mistake here - it is a
	// mistake being reproduced. _UI_DrawSides multiplies the size by the
	// interface's own scale and then hands the result to a call that scales
	// everything it is given, so a two unit border is drawn three units thick
	// on a 720 tall window and six on a 1440 one. It has been that way since
	// 2002. Copying it is what makes the two painters produce the same file,
	// which is the only proof this move has; UI-35 in the backlog is fixing it
	// afterwards, when "the same as before" has stopped being the standard.
	const float scale = HL_BorderScale();
	const float thick = borderSize * scale;

	// Back to the rectangle the file wrote, because a border is drawn ON the
	// edge rather than inside the fill.
	const float bx = rect[0];
	const float by = rect[1];
	const float bw = rect[2];
	const float bh = rect[3];

	// TOP AND BOTTOM FIRST, then the sides, because they overlap at the corners
	// and the second one drawn is the one that shows. The colour is the same,
	// so this only matters where the two thicknesses differ - which they do on
	// any window that is not four by three.
	if ( border == HL_BORDER_FULL || border == HL_BORDER_HORZ ) {
		SCR_FillRect( bx, by, bw, thick, borderColor );
		SCR_FillRect( bx, by + bh - thick, bw, thick, borderColor );
	}

	if ( border == HL_BORDER_FULL || border == HL_BORDER_VERT ) {
		SCR_FillRect( bx, by, thick, bh, borderColor );
		SCR_FillRect( bx + bw - thick, by, thick, bh, borderColor );
	}
}

/*
=================
HL_PaintText

One line, where the file put it.

The alignment is not the rectangle's - it is a point INSIDE the rectangle, named
by textalignx and textaligny, and left, centre and right say what part of the
line lands on it. A painter that centred inside the rectangle instead would look
right on every element whose textalignx happens to be half its width and wrong
on every other one, which is the kind of difference that survives a screenshot
comparison and shows up in somebody's game.
=================
*/
static void HL_PaintText( const hlItem_t *item, float x, float y )
{
	if ( !item->text[0] ) {
		return;
	}

	const char *text = item->text;

	// A leading at-sign names a string in the string package rather than the
	// text itself, which is how every translated line in the interface is
	// written.
	if ( text[0] == '@' ) {
		text = SE_GetString( &text[1] );

		if ( !text || !text[0] ) {
			return;
		}
	}

	// FONT ZERO IS THE MEDIUM ONE. An item that never says "font" gets it, and
	// so does one whose number was out of range - the mapping above already
	// returned the medium handle for those, and this catches the file that says
	// nothing at all.
	const int font = item->font ? item->font : hl_mediumFont;

	float tx = x + item->textAlignX;
	const float ty = y + item->textAlignY;

	if ( item->textAlign != 0 ) {
		const int width = re.Font_StrLenPixels( text, font, item->textScale );

		if ( item->textAlign == 2 ) {
			tx -= (float)width;
		} else {
			tx -= (float)width * 0.5f;
		}
	}

	// THE STYLE IS OR'ED INTO THE FONT HANDLE, which is the renderer's own
	// convention and reads like a mistake until you know it. Everything except
	// normal and the two blinks is a drop shadow: the menu format distinguishes
	// outlined, shadowed and shadowed-more, and the font system has one shadow,
	// so the four collapse. Copied rather than improved for the same reason as
	// the border's thickness - what is being proved here is sameness.
	int style = 0;

	switch ( item->textStyle ) {
	case 2:									// pulse
		style = STYLE_BLINK;
		break;
	case 3: case 4: case 5: case 6:			// shadowed, outlined, and both
		style = STYLE_DROPSHADOW;
		break;
	default:
		break;
	}

	re.Font_DrawString( (int)tx, (int)ty, text, item->foreColor,
		style | font, -1, item->textScale );
}

static void HL_PaintMenuAt( hlMenu_t *menu )
{
	if ( menu->fullScreen ) {
		re.SetColor( menu->backColor );
		SCR_DrawPic( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT,
			menu->shader ? menu->shader : cls.whiteShader );
		re.SetColor( NULL );
	}

	HL_PaintWindow( menu->rect, menu->style, menu->backColor, menu->backColor,
		menu->shader, HL_BORDER_NONE, 0.0f, menu->backColor );

	for ( int i = 0; i < menu->itemCount; i++ ) {
		const hlItem_t *item = &menu->items[i];

		if ( !item->visible ) {
			continue;
		}

		const float rect[4] = {
			menu->rect[0] + item->rect[0],
			menu->rect[1] + item->rect[1],
			item->rect[2],
			item->rect[3]
		};

		HL_PaintWindow( rect, item->style, item->backColor, item->foreColor,
			item->shader, item->border, item->borderSize, item->borderColor );

		// Only plain text. Every other kind of element in a hud file - owner
		// draws, models, lists - is drawn by the GAME, which reads the same
		// rectangle through the three lookups and paints its own picture into
		// it. A painter that also drew them would draw them twice.
		if ( item->type == 0 ) {
			HL_PaintText( item, rect[0], rect[1] );
		}
	}
}

/*
=================
HL_MenuIndex / HL_PaintIndex

The game LOOKS ONE UP AND THEN PAINTS IT, in two calls, holding on to whatever
came out of the first. What it holds used to be a menuDef_t pointer and is now a
number, and neither is anything the game reads: it asks for "lefthud" once a
frame and hands back what it was given. A number is the one of the two that
cannot be dereferenced by a game module that got it from a different build.
=================
*/
int HL_MenuIndex( const char *menuName )
{
	HL_Ensure();

	for ( int i = 0; i < hl_menuCount; i++ ) {
		if ( !Q_stricmp( hl_menus[i].name, menuName ) ) {
			return i;
		}
	}

	return -1;
}

void HL_PaintIndex( int index )
{
	if ( index < 0 || index >= hl_menuCount ) {
		return;
	}

	// Painted because it was ASKED FOR by name, whatever the file says about
	// visibility - which is what the old call's force flag meant.
	HL_PaintMenuAt( &hl_menus[index] );
}

void HL_PaintAll( void )
{
	HL_Ensure();

	for ( int i = 0; i < hl_menuCount; i++ ) {
		if ( hl_menus[i].visible || hl_menus[i].open ) {
			HL_PaintMenuAt( &hl_menus[i] );
		}
	}
}

void HL_OpenMenu( const char *menuName )
{
	HL_Ensure();

	hlMenu_t *menu = (hlMenu_t *)HL_FindMenu( menuName );

	if ( menu ) {
		menu->open = qtrue;
	}
}

void HL_CloseAll( void )
{
	for ( int i = 0; i < hl_menuCount; i++ ) {
		hl_menus[i].open = qfalse;
	}
}
