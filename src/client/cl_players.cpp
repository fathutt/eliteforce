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
#include "cl_players.h"

#include "asset/dfo.h"
#include "asset/dfo_df3.h"

#include <algorithm>
#include <string>
#include <vector>

// The caps are the old interface's own, turned from a growing allocation into a
// fixed one. It doubled a malloc every eight species and every eight skins, and
// what that bought is the ability to list a thousand of something a person picks
// from a screen. Sixty-four species and sixty-four skins a part is more than any
// install has, and a directory that has more says so in the log instead of
// spending the rest of a frame in realloc.
#define MAX_UI_SPECIES		64
#define MAX_UI_SKINS		64
#define MAX_UI_SETS			32
#define MAX_UI_TINTS		32
#define UI_SKIN_LEN			64

typedef struct {
	char	name[UI_SKIN_LEN];
	char	icon[MAX_QPATH];
} uiSkin_t;

// AN OUTFIT: a torso and the trousers that go with it, offered as one choice.
// The head is not part of it - that is its own column - so only two of the
// three slots are ever filled.
typedef struct {
	char	skin[UI_PART_COUNT][UI_SKIN_LEN];
} uiSet_t;

// A COLOUR, and the picture that stands for it on the screen.
typedef struct {
	char	icon[MAX_QPATH];
	byte	rgb[3];
} uiTint_t;

typedef struct {
	char		name[MAX_QPATH];
	uiSkin_t	skins[UI_PART_COUNT][MAX_UI_SKINS];
	int			skinCount[UI_PART_COUNT];

	uiSet_t		sets[MAX_UI_SETS];
	int			setCount;

	uiTint_t	tints[MAX_UI_TINTS];
	int			tintCount;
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
UI_ReadTints

PlayerChoice.txt, read as DATA rather than executed as a program.

The file is a list of "<icon shader> { <menu script> }" and the script inside
each block sets ui_char_color_red, ui_char_color_green and ui_char_color_blue -
so one entry is a COLOUR, and the icon beside it is the swatch. The old
interface RUNS that block through the menu system's script interpreter, which
makes it the one feeder in that interface whose payload is code and the last
reason to carry the interpreter across. It does not need to be: what is wanted
is three numbers, and three numbers can be read.

WHAT THE COLOUR PAINTS is not in this file and is not the same for every
species. It reaches the player as customRGBA, and what that tints is whichever
shader stage says "rgbGen lightingDiffuseEntity" - measured in the shipped
material: for five of the six playable species those are robes, vests and
trousers, and for the Twi'lek they are the face, head and tentacles. So the
same one choice is a colour of clothes for a human and a colour of skin for a
Twi'lek, and there is no flag anywhere that says which. Written down because
the obvious next question - "keep the skin tint and drop the clothes one" - has
no answer that is not "take the only colour choice away from five species".

An empty or unreadable file is NOT a failure. A species with no colours is
still a species; the old reader lists it either way.
=================
*/
static void UI_ReadTints( const char *dir, uiSpecies_t *out )
{
	char		*buffer = nullptr;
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

		uiTint_t tint;

		memset( &tint, 0, sizeof( tint ) );
		Q_strncpyz( tint.icon, token, sizeof( tint.icon ) );

		token = COM_ParseExt( &p, qtrue );

		if ( Q_stricmp( token, "{" ) ) {
			break;
		}

		int given = 0;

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

			static const char *channels[3] = {
				"ui_char_color_red",
				"ui_char_color_green",
				"ui_char_color_blue"
			};

			for ( int c = 0; c < 3; c++ ) {
				if ( !Q_stricmp( name, channels[c] ) ) {
					int v = atoi( value );

					tint.rgb[c] = (byte)( ( v < 0 ) ? 0 : ( ( v > 255 ) ? 255 : v ) );
					given++;
					break;
				}
			}
		}

		if ( !token[0] ) {
			break;
		}

		// ALL THREE OR NONE. A block that names two channels would leave the
		// third at whatever the struct was cleared to, which is a colour
		// nobody chose - and the file's own first entry in most species is
		// plain white, so "black" is not a harmless default here.
		if ( given < 3 ) {
			continue;
		}

		if ( out->tintCount >= MAX_UI_TINTS ) {
			Com_Printf( S_COLOR_YELLOW "players: %s offers more than %i "
				"colours, the rest are dropped\n", dir, MAX_UI_TINTS );
			break;
		}

		out->tints[out->tintCount++] = tint;
	}

	COM_EndParseSession();
	FS_FreeFile( buffer );
}

/*
=================
UI_SkinLetter

The letter a skin's name ends its prefix with, or nought.

"torso_d2" is letter 'd', variant 2. The letter is the OUTFIT and the number is
a variation on it, which is not documented anywhere - it is read off the shipped
files: torso_d1 and torso_d2 are two versions of one costume, and lower_d1 is
the trousers that go with both.
=================
*/
static char UI_SkinLetter( const char *skin )
{
	const char *underscore = strchr( skin, '_' );

	if ( !underscore || !underscore[1] ) {
		return 0;
	}

	return (char)tolower( underscore[1] );
}

/*
=================
UI_BuildSets

Torso and trousers, offered as one choice.

THE PAIRS ARE OURS, not the data's. Measured on the shipped material: jedi_hm
offers seven torsos and four sets of trousers, and the letters only overlap on
a to d - torso_e1, torso_f1 and torso_g1 have nothing to go with them. So there
is no list of outfits in the files to read; there is a rule to apply, and this
is it: a torso is offered if there are trousers of the same letter, and the
trousers of a letter are its "1" - lower_d1 dresses both torso_d1 and torso_d2.

The cost is stated rather than hidden: three of jedi_hm's torsos stop being
offered. That was the choice - a list of what can be worn WHOLE is honester
than a list of what can be mixed, and mixing was how a person ended up in half
a costume.
=================
*/
static void UI_BuildSets( uiSpecies_t *out )
{
	for ( int t = 0; t < out->skinCount[UI_PART_TORSO]; t++ ) {
		const char	*torso = out->skins[UI_PART_TORSO][t].name;
		const char	letter = UI_SkinLetter( torso );

		if ( !letter ) {
			continue;
		}

		for ( int l = 0; l < out->skinCount[UI_PART_LEGS]; l++ ) {
			const char *legs = out->skins[UI_PART_LEGS][l].name;

			if ( UI_SkinLetter( legs ) != letter ) {
				continue;
			}

			if ( out->setCount >= MAX_UI_SETS ) {
				break;
			}

			uiSet_t *set = &out->sets[out->setCount++];

			Q_strncpyz( set->skin[UI_PART_TORSO], torso, UI_SKIN_LEN );
			Q_strncpyz( set->skin[UI_PART_LEGS], legs, UI_SKIN_LEN );
			break;
		}
	}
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

	// MDL-05: discover part skins from the VARS chunk of model.dfo
	// (model/players/<dir>/model.dfo or models/players/<dir>/model.dfo).
	std::vector<std::string> variantNames;
	const char *dfoCandidates[2] = {
		va( "model/players/%s/model.dfo", dir ),
		va( "models/players/%s/model.dfo", dir ),
	};
	for ( int c = 0; c < 2; c++ ) {
		void *buf = nullptr;
		const long len = FS_ReadFile( dfoCandidates[c], &buf );
		if ( len <= 0 || !buf ) {
			continue;
		}
		Df2Dfo dfo;
		dfo_df3::Extension ext;
		std::vector<std::string> warnings;
		std::string err;
		if ( dfo_df3::Read( static_cast<const uint8_t *>( buf ), static_cast<size_t>( len ), dfo, ext, warnings, err, dfoCandidates[c] ) ) {
			for ( const dfo_df3::VariantDef &vd : ext.variants.variants ) {
				variantNames.push_back( vd.name );
			}
		}
		FS_FreeFile( buf );
		break;
	}
	std::sort( variantNames.begin(), variantNames.end() );

	for ( const std::string &vname : variantNames ) {
		char skin[UI_SKIN_LEN];

		Q_strncpyz( skin, vname.c_str(), sizeof( skin ) );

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

	UI_ReadTints( dir, out );
	UI_BuildSets( out );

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

int UI_SpeciesTintCount( int species )
{
	UI_EnsureSpecies();

	if ( species < 0 || species >= ui_speciesCount ) {
		return 0;
	}

	return ui_species[species].tintCount;
}

const char *UI_SpeciesTintIcon( int species, int tint )
{
	if ( tint < 0 || tint >= UI_SpeciesTintCount( species ) ) {
		return "";
	}

	return ui_species[species].tints[tint].icon;
}

void UI_SpeciesTintColor( int species, int tint, int rgb[3] )
{
	rgb[0] = rgb[1] = rgb[2] = 255;

	if ( tint < 0 || tint >= UI_SpeciesTintCount( species ) ) {
		return;
	}

	for ( int c = 0; c < 3; c++ ) {
		rgb[c] = ui_species[species].tints[tint].rgb[c];
	}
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
		Com_Printf( "characters: %s, head %i, torso %i, legs %i, sets %i, "
			"colours %i\n",
			UI_SpeciesName( i ),
			UI_SpeciesSkinCount( i, UI_PART_HEAD ),
			UI_SpeciesSkinCount( i, UI_PART_TORSO ),
			UI_SpeciesSkinCount( i, UI_PART_LEGS ),
			UI_SpeciesSetCount( i ),
			UI_SpeciesTintCount( i ) );

		// A LINE PER OUTFIT, with BOTH names on it. The pairing is a rule this
		// client applies rather than a list in the files, so what has to be
		// readable is which trousers went with which torso - a check on the
		// count alone would pass a rule that put the same trousers under
		// everything.
		for ( int set = 0; set < UI_SpeciesSetCount( i ); set++ ) {
			Com_Printf( "characters: %s set %i, %s + %s\n",
				UI_SpeciesName( i ), set,
				UI_SpeciesSetSkin( i, set, UI_PART_TORSO ),
				UI_SpeciesSetSkin( i, set, UI_PART_LEGS ) );
		}

		// AND A LINE PER COLOUR, with the numbers on it. The icon is a shader
		// name the file chose and the three numbers are what actually reaches
		// the player, so a reader that took the icon and lost the colour would
		// still produce a plausible list.
		for ( int tint = 0; tint < UI_SpeciesTintCount( i ); tint++ ) {
			int rgb[3];

			UI_SpeciesTintColor( i, tint, rgb );

			Com_Printf( "characters: %s colour %i, %i %i %i, icon %s\n",
				UI_SpeciesName( i ), tint, rgb[0], rgb[1], rgb[2],
				UI_SpeciesTintIcon( i, tint ) );
		}
	}

	Com_Printf( "characters: %i species\n", count );
}

void CL_InitPlayers( void )
{
	Cmd_AddCommand( "characters", CL_Characters_f );
}
