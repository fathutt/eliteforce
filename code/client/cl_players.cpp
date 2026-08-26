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
#include "cl_players.h"

// The caps are the old interface's own, turned from a growing allocation into a
// fixed one. It doubled a malloc every eight species and every eight skins, and
// what that bought is the ability to list a thousand of something a person picks
// from a screen. Sixty-four species and sixty-four skins a part is more than any
// install has, and a directory that has more says so in the log instead of
// spending the rest of a frame in realloc.
#define MAX_UI_SPECIES		64
#define MAX_UI_SKINS		64
#define MAX_UI_SETS			32
#define UI_SKIN_LEN			64

typedef struct {
	char	name[UI_SKIN_LEN];
	char	icon[MAX_QPATH];
} uiSkin_t;

// A COMPLETE SET: three skins that go together, and the picture that stands for
// them. Read from PlayerChoice.txt, which is where the shipped data says which
// three those are.
typedef struct {
	char	skin[UI_PART_COUNT][UI_SKIN_LEN];
	char	icon[MAX_QPATH];
} uiSet_t;

typedef struct {
	char		name[MAX_QPATH];
	uiSkin_t	skins[UI_PART_COUNT][MAX_UI_SKINS];
	int			skinCount[UI_PART_COUNT];

	uiSet_t		sets[MAX_UI_SETS];
	int			setCount;
} uiSpecies_t;

static uiSpecies_t	ui_species[MAX_UI_SPECIES];
static int			ui_speciesCount;

// TRIED, not FOUND. An install with no player models at all is a legitimate
// state - it is what an install with no assets looks like - and without this
// the walk is repeated on every question a screen asks, which on a list is once
// per row per frame. The head-up display's reader learned this the same way.
static qboolean		ui_speciesTried;

/*
=================
UI_SkinPart

Which of the three a skin file's name makes it, or -1.

The prefixes are the shipped ones and the third is not "legs_". Every character
in both games has a lower_ file and none has a legs_ one; a reader that guessed
the obvious name would find two parts out of three and drop every species on
disk, silently, because a species missing a part is skipped by design.
=================
*/
static int UI_SkinPart( const char *name )
{
	if ( !Q_stricmpn( name, "head_", 5 ) ) {
		return UI_PART_HEAD;
	}

	if ( !Q_stricmpn( name, "torso_", 6 ) ) {
		return UI_PART_TORSO;
	}

	if ( !Q_stricmpn( name, "lower_", 6 ) ) {
		return UI_PART_LEGS;
	}

	return -1;
}

/*
=================
UI_SkinIcon

The icon beside a skin, and whether there is one.

THE ICON IS THE TEST. A .skin file with no icon_<name> next to it is not offered
by the old interface at all, and that is not a decoration rule: the character
screen is a grid of pictures, and a row with no picture is a row a person cannot
tell from its neighbours. Three extensions in the order the old reader tries
them, because which one an author shipped is not something to guess.
=================
*/
static qboolean UI_SkinIcon( const char *species, const char *skin, char *dest, int destSize )
{
	static const char *extensions[] = { "jpg", "png", "tga" };

	for ( size_t i = 0; i < ARRAY_LEN( extensions ); i++ ) {
		char path[MAX_QPATH];

		Com_sprintf( path, sizeof( path ), "models/players/%s/icon_%s.%s",
			species, skin, extensions[i] );

		fileHandle_t handle = 0;

		FS_FOpenFileRead( path, &handle, qfalse );

		if ( handle ) {
			FS_FCloseFile( handle );
			Q_strncpyz( dest, path, destSize );
			return qtrue;
		}
	}

	dest[0] = '\0';
	return qfalse;
}

/*
=================
UI_ReadSpecies

One directory, and whether it is a character at all.

Three ways it is not, and all three are the old reader's: no PlayerChoice.txt,
no skin with an icon for one of the three parts, or a name that is not a
directory. The first is the one worth naming - PlayerChoice.txt is a file about
COLOURS, and using it to decide whether a directory is a character at all is not
what its name suggests. It is what the old interface does, and the set of models
a person sees must not change under them.
=================
*/
/*
=================
UI_ReadSets

PlayerChoice.txt, read as DATA rather than executed as a program.

The file is a list of "<icon shader> { <menu script> }" and the script inside
each block sets ui_char_skin_head, ui_char_skin_torso and ui_char_skin_legs -
so one entry is one complete set of clothes in one tone of skin. The old
interface RUNS that block through the menu system's script interpreter, which
makes this the one feeder in that interface whose payload is code and the last
reason to carry the interpreter across.

It does not need to be code. What is wanted from the block is three
assignments, and three assignments can be read. Everything else in the block is
skipped and an entry that does not set all three is dropped - a set that is only
two thirds of a set would put a dark head on light arms, which is precisely the
mistake this file exists to prevent.

An empty or unreadable file is NOT a failure. A species with no sets is still a
species; the old reader lists it either way, and the list of models a person
sees must not change under them.
=================
*/
static void UI_ReadSets( const char *dir, uiSpecies_t *out )
{
	char		*buffer = NULL;
	const int	len = FS_ReadFile( va( "models/players/%s/PlayerChoice.txt", dir ),
					(void **)&buffer );

	if ( len <= 0 || !buffer ) {
		return;
	}

	const char *p = buffer;

	COM_BeginParseSession();

	while ( p ) {
		const char *token = COM_ParseExt( &p, qtrue );

		if ( !token[0] ) {
			break;
		}

		uiSet_t set;

		memset( &set, 0, sizeof( set ) );
		Q_strncpyz( set.icon, token, sizeof( set.icon ) );

		token = COM_ParseExt( &p, qtrue );

		if ( Q_stricmp( token, "{" ) ) {
			break;
		}

		while ( 1 ) {
			token = COM_ParseExt( &p, qtrue );

			if ( !token[0] || !Q_stricmp( token, "}" ) ) {
				break;
			}

			if ( Q_stricmp( token, "setcvar" ) ) {
				continue;
			}

			char name[MAX_QPATH];

			Q_strncpyz( name, COM_ParseExt( &p, qtrue ), sizeof( name ) );

			const char *value = COM_ParseExt( &p, qtrue );

			// The three that matter, by the cvar the script writes. A block
			// that sets something else as well is not wrong - it is a block
			// doing more than this reader cares about.
			static const struct { const char *cvar; uiPlayerPart_t part; } wanted[] = {
				{ "ui_char_skin_head",	UI_PART_HEAD },
				{ "ui_char_skin_torso",	UI_PART_TORSO },
				{ "ui_char_skin_legs",	UI_PART_LEGS },
			};

			for ( size_t i = 0; i < ARRAY_LEN( wanted ); i++ ) {
				if ( !Q_stricmp( name, wanted[i].cvar ) ) {
					Q_strncpyz( set.skin[wanted[i].part], value, UI_SKIN_LEN );
					break;
				}
			}
		}

		if ( !token[0] ) {
			break;
		}

		qboolean whole = qtrue;

		for ( int part = 0; part < UI_PART_COUNT; part++ ) {
			if ( !set.skin[part][0] ) {
				whole = qfalse;
			}
		}

		if ( !whole ) {
			continue;
		}

		if ( out->setCount >= MAX_UI_SETS ) {
			Com_Printf( S_COLOR_YELLOW "players: %s offers more than %i sets, "
				"the rest are dropped\n", dir, MAX_UI_SETS );
			break;
		}

		out->sets[out->setCount++] = set;
	}

	COM_EndParseSession();
	FS_FreeFile( buffer );
}

static qboolean UI_ReadSpecies( const char *dir, uiSpecies_t *out )
{
	char			path[MAX_QPATH];
	fileHandle_t	handle = 0;

	Com_sprintf( path, sizeof( path ), "models/players/%s/PlayerChoice.txt", dir );
	FS_FOpenFileRead( path, &handle, qfalse );

	if ( !handle ) {
		return qfalse;
	}

	FS_FCloseFile( handle );

	memset( out, 0, sizeof( *out ) );
	Q_strncpyz( out->name, dir, sizeof( out->name ) );

	char	list[4096];
	const int count = FS_GetFileList( va( "models/players/%s", dir ), ".skin",
		list, sizeof( list ) );
	const char *entry = list;

	for ( int i = 0; i < count; i++, entry += strlen( entry ) + 1 ) {
		char skin[UI_SKIN_LEN];

		COM_StripExtension( entry, skin, sizeof( skin ) );

		const int part = UI_SkinPart( skin );

		if ( part < 0 ) {
			continue;
		}

		char icon[MAX_QPATH];

		if ( !UI_SkinIcon( dir, skin, icon, sizeof( icon ) ) ) {
			continue;
		}

		if ( out->skinCount[part] >= MAX_UI_SKINS ) {
			Com_Printf( S_COLOR_YELLOW "players: %s has more than %i skins for "
				"one part, the rest are dropped\n", dir, MAX_UI_SKINS );
			continue;
		}

		uiSkin_t *slot = &out->skins[part][out->skinCount[part]++];

		Q_strncpyz( slot->name, skin, sizeof( slot->name ) );
		Q_strncpyz( slot->icon, icon, sizeof( slot->icon ) );
	}

	for ( int part = 0; part < UI_PART_COUNT; part++ ) {
		if ( out->skinCount[part] == 0 ) {
			return qfalse;
		}
	}

	UI_ReadSets( dir, out );

	return qtrue;
}

static void UI_BuildSpecies( void )
{
	ui_speciesTried = qtrue;
	ui_speciesCount = 0;

	char		dirs[4096];
	const int	count = FS_GetFileList( "models/players", "/", dirs, sizeof( dirs ) );
	const char	*entry = dirs;

	for ( int i = 0; i < count && ui_speciesCount < MAX_UI_SPECIES;
			i++, entry += strlen( entry ) + 1 ) {
		char dir[MAX_QPATH];

		Q_strncpyz( dir, entry, sizeof( dir ) );

		const int len = (int)strlen( dir );

		if ( len == 0 ) {
			continue;
		}

		// The list comes back with the separator on the end of some entries and
		// not others depending on where it was read from, so it is taken off
		// rather than assumed either way.
		if ( dir[len - 1] == '/' ) {
			dir[len - 1] = '\0';
		}

		if ( !dir[0] || !strcmp( dir, "." ) || !strcmp( dir, ".." ) ) {
			continue;
		}

		if ( UI_ReadSpecies( dir, &ui_species[ui_speciesCount] ) ) {
			ui_speciesCount++;
		}
	}

	Com_Printf( "players: %i species from models/players\n", ui_speciesCount );
}

static void UI_EnsureSpecies( void )
{
	if ( !ui_speciesTried ) {
		UI_BuildSpecies();
	}
}

void UI_SpeciesForget( void )
{
	ui_speciesTried = qfalse;
	ui_speciesCount = 0;
}

int UI_SpeciesCount( void )
{
	UI_EnsureSpecies();

	return ui_speciesCount;
}

const char *UI_SpeciesName( int species )
{
	UI_EnsureSpecies();

	if ( species < 0 || species >= ui_speciesCount ) {
		return "";
	}

	return ui_species[species].name;
}

int UI_SpeciesSkinCount( int species, uiPlayerPart_t part )
{
	UI_EnsureSpecies();

	if ( species < 0 || species >= ui_speciesCount
			|| part < 0 || part >= UI_PART_COUNT ) {
		return 0;
	}

	return ui_species[species].skinCount[part];
}

const char *UI_SpeciesSkin( int species, uiPlayerPart_t part, int skin )
{
	if ( skin < 0 || skin >= UI_SpeciesSkinCount( species, part ) ) {
		return "";
	}

	return ui_species[species].skins[part][skin].name;
}

const char *UI_SpeciesSkinIcon( int species, uiPlayerPart_t part, int skin )
{
	if ( skin < 0 || skin >= UI_SpeciesSkinCount( species, part ) ) {
		return "";
	}

	return ui_species[species].skins[part][skin].icon;
}

int UI_SpeciesIndex( const char *name )
{
	UI_EnsureSpecies();

	if ( !name || !name[0] ) {
		return -1;
	}

	for ( int i = 0; i < ui_speciesCount; i++ ) {
		if ( !Q_stricmp( ui_species[i].name, name ) ) {
			return i;
		}
	}

	return -1;
}

int UI_SpeciesSetCount( int species )
{
	UI_EnsureSpecies();

	if ( species < 0 || species >= ui_speciesCount ) {
		return 0;
	}

	return ui_species[species].setCount;
}

const char *UI_SpeciesSetSkin( int species, int set, uiPlayerPart_t part )
{
	if ( set < 0 || set >= UI_SpeciesSetCount( species )
			|| part < 0 || part >= UI_PART_COUNT ) {
		return "";
	}

	return ui_species[species].sets[set].skin[part];
}

const char *UI_SpeciesSetIcon( int species, int set )
{
	if ( set < 0 || set >= UI_SpeciesSetCount( species ) ) {
		return "";
	}

	return ui_species[species].sets[set].icon;
}

/*
=================
CL_Characters_f

What the character screen would offer, as text.

The list is read from the disk and there is no other way to look at it: a screen
that shows nothing and a disk that holds nothing produce the same picture, and
the difference between them is the difference between a defect and an empty
install. One line per species and one summing them up, so a check can name the
species it expects rather than count pixels.
=================
*/
static void CL_Characters_f( void )
{
	const int count = UI_SpeciesCount();

	for ( int i = 0; i < count; i++ ) {
		Com_Printf( "characters: %s, head %i, torso %i, legs %i, sets %i\n",
			UI_SpeciesName( i ),
			UI_SpeciesSkinCount( i, UI_PART_HEAD ),
			UI_SpeciesSkinCount( i, UI_PART_TORSO ),
			UI_SpeciesSkinCount( i, UI_PART_LEGS ),
			UI_SpeciesSetCount( i ) );

		// A LINE PER SET, with all three names on it. The set is the only thing
		// on this screen that holds a tone of skin together across the three
		// parts, so what has to be readable is the THREE - a check on the count
		// alone would pass a reader that filled every set with the same skin.
		for ( int set = 0; set < UI_SpeciesSetCount( i ); set++ ) {
			Com_Printf( "characters: %s set %i, %s + %s + %s, icon %s\n",
				UI_SpeciesName( i ), set,
				UI_SpeciesSetSkin( i, set, UI_PART_HEAD ),
				UI_SpeciesSetSkin( i, set, UI_PART_TORSO ),
				UI_SpeciesSetSkin( i, set, UI_PART_LEGS ),
				UI_SpeciesSetIcon( i, set ) );
		}
	}

	Com_Printf( "characters: %i species\n", count );
}

void CL_InitPlayers( void )
{
	Cmd_AddCommand( "characters", CL_Characters_f );
}
