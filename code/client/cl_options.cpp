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
#include "cl_options.h"
#include "../qcommon/stringed_ingame.h"

// The list. Order is the order a screen shows them in, and the groups are
// contiguous rather than sorted at display time - a table that reads top to
// bottom the way the screen does is a table whose mistakes are visible in it.
static const uiOption_t ui_options[] = {
	{ "r_shadowMap",		"shadows",			"0 1",			"off on",
		"Lighting",		qfalse },
	{ "r_shadowMapPCF",		"shadow filter",	"0 1 2 4",		"hard 1 2 4",
		"Lighting",		qfalse },
	{ "r_toneMap",			"tone curve",		"0 1 2",		"off filmic aces",
		"Lighting",		qfalse },
	{ "r_autoExposure",		"auto exposure",	"0 1",			"off on",
		"Lighting",		qfalse },
	{ "r_softParticles",	"soft particles",	"0 1",			"off on",
		"Effects",		qfalse },
	{ "r_bloom",			"bloom",			"0 1",			"off on",
		"Effects",		qfalse },
	{ "r_DynamicGlow",		"dynamic glow",		"0 1",			"off on",
		"Effects",		qfalse },
	// The two halves of what a water surface reflects, and they are separate
	// rows because they fail differently. The sky is the fallback and covers
	// most of a river; the march covers what the sky cannot - a bank, a rock,
	// somebody standing in the water - and is the one that can put an artefact
	// on screen, so it is the one worth being able to turn off on its own.
	{ "r_liquidSkyReflect",	"water sky",		"0 0.4 0.7 1",	"off dim normal mirror",
		"Effects",		qfalse },
	{ "r_liquidSsr",		"water reflections","0 0.5 1",		"off half full",
		"Effects",		qfalse },
	{ "r_ext_multisample",	"msaa",				"0 2 4 8",		"off 2x 4x 8x",
		"Display",		qfalse },
	{ "r_swapInterval",		"vsync",			"0 1 2 3",		"off on half third",
		"Display",		qfalse },
	{ "r_subdivisions",		"patch detail",		"1 2 4 8 16",	NULL,
		"Display",		qtrue },
	// Last, because it is the one control that is a range rather than a cycle
	// and it draws differently. Also the one the bench clicks past.
	{ "r_debugView",		"debug view",		NULL,			NULL,
		"Diagnostics",	qfalse },
	// The migration switch, on the panel on purpose.
	//
	// Both interfaces exist for as long as the screens are being moved one at a
	// time, and the only way to tell whether the new one is better is to look at
	// them one after the other. That was `set cl_rmlEscape 1` in a console -
	// which meant knowing the name, which meant nobody but me ever compared
	// them. It goes away with the old menu, and so does this row.
	{ "cl_rmlEscape",		"new menu",			"0 1",			"off on",
		"Interface",	qfalse },
	// THE ONE SETTING HERE THAT IS NOT ABOUT THE PICTURE.
	//
	// Outcast has had a saber colour since 2002 and no way to choose it; the
	// spawn read blue out of the source. Academy's belongs on the sabre screen,
	// which is not written yet, and until it is this row is where both games
	// have one. The values ARE their own names, which is why the last two
	// columns say the same words: a colour is a word, not a number with a word
	// beside it.
	//
	// Not latched. The blade follows this while the game is running - the game
	// watches the modification count - so a restart would be the wrong thing to
	// promise.
	{ "g_saber_color",		"sabre colour",
		"red orange yellow green blue purple",
		"red orange yellow green blue purple",
		"Gameplay",		qfalse },
	{ "r_normalMapping",	"normal maps",		"0 1",			"off on",
		"Textures",		qtrue },
	{ "r_specularMapping",	"specular maps",	"0 1",			"off on",
		"Textures",		qtrue },
	{ "r_cubeMapping",		"cubemaps",			"0 1",			"off on",
		"Textures",		qtrue },
};

/*
=================
The language, which is the one setting whose values are not known until the
install is looked at.

Every other row in the table above is a list somebody typed, because the answers
are the same everywhere: a toggle is off and on, and multisampling is off, two,
four and eight. The languages a copy of the game has are whatever is in
base/strings, which differs per install and per retail edition, so the row has
to be built rather than written.

Built ONCE and kept, because it is a directory scan. SE_GetNumLanguages caches
its own answer and this caches the strings made out of it, so a screen that
opens fifty times reads the disk no more than the first one did.

ONLY WHEN THERE IS A CHOICE. One language is not a setting: the row would sit
there with a name on it and no other side to step to, and a player would press
it and conclude the menu was broken. Nought languages is an install with no
string files at all - which is every headless fixture - and the row would be
worse than absent.

The values ARE the labels. Everywhere else in this table the two differ because
"0 1" means nothing to a person; here the value is the word "english", which is
the thing to show.
=================
*/
static uiOption_t	ui_language;
static char			ui_languageValues[512];
static qboolean		ui_languageLooked;

static const uiOption_t *UI_LanguageOption( void )
{
	if ( !ui_languageLooked ) {
		ui_languageLooked = qtrue;

		const int count = SE_GetNumLanguages();

		if ( count > 1 ) {
			for ( int i = 0; i < count; i++ ) {
				const char *name = SE_GetLanguageName( i );

				if ( !name || !name[0] ) {
					continue;
				}

				if ( ui_languageValues[0] ) {
					Q_strcat( ui_languageValues, sizeof( ui_languageValues ), " " );
				}
				Q_strcat( ui_languageValues, sizeof( ui_languageValues ), name );
			}
		}

		if ( ui_languageValues[0] ) {
			ui_language.cvar = "s_language";
			ui_language.label = "language";
			ui_language.values = ui_languageValues;
			ui_language.valueLabels = ui_languageValues;
			ui_language.group = "Interface";
			ui_language.latched = qfalse;

			Com_Printf( "settings: %i language(s) to choose from: %s\n",
				count, ui_languageValues );
		}
	}

	return ui_languageValues[0] ? &ui_language : NULL;
}

int UI_OptionCount( void )
{
	return (int)ARRAY_LEN( ui_options ) + ( UI_LanguageOption() ? 1 : 0 );
}

/*
=================
The groups, as a list.

Derived from the table rather than kept beside it, because a second list is a
second thing to forget: a setting added under a new heading would show up in the
rows and not in the tabs, and a tab strip missing a tab is a screen that quietly
hides settings.

Order is first-appearance order in the table, which is the order the table is
written in, which is the order a screen shows. Repeats are skipped rather than
sorted away, so a group whose rows are split across the table still gets one tab
- and its rows still land under it, because the filter is by name.
=================
*/
int UI_GroupCount( void )
{
	int count = 0;

	for ( int i = 0; i < UI_OptionCount(); i++ ) {
		const uiOption_t	*opt = UI_OptionAt( i );
		qboolean			seen = qfalse;

		if ( !opt->group ) {
			continue;
		}

		for ( int j = 0; j < i; j++ ) {
			const uiOption_t *earlier = UI_OptionAt( j );

			if ( earlier->group && !Q_stricmp( earlier->group, opt->group ) ) {
				seen = qtrue;
				break;
			}
		}

		if ( !seen ) {
			count++;
		}
	}

	return count;
}

const char *UI_GroupAt( int index )
{
	int count = 0;

	for ( int i = 0; i < UI_OptionCount(); i++ ) {
		const uiOption_t	*opt = UI_OptionAt( i );
		qboolean			seen = qfalse;

		if ( !opt->group ) {
			continue;
		}

		for ( int j = 0; j < i; j++ ) {
			const uiOption_t *earlier = UI_OptionAt( j );

			if ( earlier->group && !Q_stricmp( earlier->group, opt->group ) ) {
				seen = qtrue;
				break;
			}
		}

		if ( seen ) {
			continue;
		}

		if ( count == index ) {
			return opt->group;
		}

		count++;
	}

	return NULL;
}

int UI_GroupOf( const uiOption_t *opt )
{
	if ( !opt || !opt->group ) {
		return -1;
	}

	for ( int i = 0; i < UI_GroupCount(); i++ ) {
		const char *group = UI_GroupAt( i );

		if ( group && !Q_stricmp( group, opt->group ) ) {
			return i;
		}
	}

	return -1;
}

const uiOption_t *UI_OptionAt( int index )
{
	if ( index < 0 || index >= UI_OptionCount() ) {
		return NULL;
	}

	// The built row is last, which puts it at the bottom of its group rather
	// than in the middle of the typed ones - and means adding a typed row does
	// not move it.
	if ( index >= (int)ARRAY_LEN( ui_options ) ) {
		return UI_LanguageOption();
	}

	return &ui_options[index];
}

// The nth word of a space separated list, into a caller's buffer. NULL when
// there is no nth word, which is how both loops below know where the list ends.
static const char *UI_ListWord( const char *list, int index, char *out, int size )
{
	int word = 0;

	while ( *list ) {
		while ( *list == ' ' ) {
			list++;
		}

		if ( !*list ) {
			break;
		}

		const char	*start = list;
		int			length;

		while ( *list && *list != ' ' ) {
			list++;
		}

		if ( word == index ) {
			length = (int)( list - start );

			if ( length >= size ) {
				length = size - 1;
			}

			memcpy( out, start, length );
			out[length] = '\0';
			return out;
		}

		word++;
	}

	return NULL;
}

/*
=================
UI_OptionValueLabel

What the setting's current value is called.

Falls back to the value itself, and does so in three separate cases: a setting
with no names for its values, a value that is not in the list, and a list of
names shorter than the list of values. The last two are mistakes in the table
above, and showing the number is the right way to report them - a row reading
"vsync 3" is a row somebody fixes, and a row reading "vsync off" when the
setting is 3 is a row that lies quietly.
=================
*/
/*
=================
UI_Text

A string from the table if there is one, and the English written here if not.

SE_HasString rather than a test on the returned text, because a miss and an
empty entry are the same answer from SE_GetString - which would turn a key
somebody has translated to nothing into a silent fallback to English, and a
translator would have no way to tell that from the key never being read.
=================
*/
static const char *UI_Text( const char *key, const char *fallback )
{
	if ( !key || !key[0] ) {
		return fallback;
	}

	return SE_HasString( key ) ? SE_GetString( key ) : fallback;
}


const char *UI_OptionLabel( const uiOption_t *opt )
{
	if ( !opt ) {
		return "";
	}

	return UI_Text( va( "JKX_OPT_%s", Q_strupr( va( "%s", opt->cvar ) ) ),
		opt->label );
}


const char *UI_GroupLabel( const char *group )
{
	if ( !group || !group[0] ) {
		return group;
	}

	return UI_Text( va( "JKX_GROUP_%s", Q_strupr( va( "%s", group ) ) ), group );
}


const char *UI_OptionValueLabel( const uiOption_t *opt )
{
	const char *current = Cvar_VariableString( opt->cvar );

	if ( !opt->values || !opt->valueLabels ) {
		return current;
	}

	// Static, and therefore good until the next call - the same contract va()
	// has, in the same engine, for the same reason. Two of these in one
	// expression would return the same string twice; there is one caller per
	// row and it uses the answer before it asks again.
	static char	value[64];
	static char	label[64];

	for ( int i = 0; UI_ListWord( opt->values, i, value, sizeof( value ) ); i++ ) {
		if ( strcmp( value, current ) != 0 ) {
			continue;
		}

		if ( UI_ListWord( opt->valueLabels, i, label, sizeof( label ) ) ) {
			// By INDEX rather than by the English word, because the English
			// word is what is being replaced: keying on it would mean a
			// translation stops working the moment somebody rewords the table,
			// and the two files would agree about nothing.
			return UI_Text( va( "JKX_OPT_%s_%i",
				Q_strupr( va( "%s", opt->cvar ) ), i ), label );
		}

		break;
	}

	return current;
}

/*
=================
UI_OptionCycle

The next value in the list, wrapping.

The line in the console is not decoration. A latched setting looks broken when
it is clicked - the number moves and the picture does not - so the answer says
which ones need a restart, and it says it at the moment somebody is wondering
rather than in a footnote they have already stopped reading. It is also what the
bench reads, which is a second reason to have exactly one place that changes a
setting.
=================
*/
/*
=================
UI_OptionValueCount
=================
*/
int UI_OptionValueCount( const uiOption_t *opt )
{
	char	word[64];
	int		n = 0;

	if ( !opt->values ) {
		return 0;
	}

	while ( UI_ListWord( opt->values, n, word, sizeof( word ) ) ) {
		n++;
	}

	return n;
}

/*
=================
UI_OptionValueIndex
=================
*/
int UI_OptionValueIndex( const uiOption_t *opt )
{
	const char	*current = Cvar_VariableString( opt->cvar );
	char		word[64];

	if ( !opt->values ) {
		return -1;
	}

	for ( int i = 0; UI_ListWord( opt->values, i, word, sizeof( word ) ); i++ ) {
		if ( !strcmp( word, current ) ) {
			return i;
		}
	}

	return -1;
}

/*
=================
UI_OptionControl

Which control a setting wants, worked out from the values it has. See the note
in cl_options.h; nothing declares this, because a declaration would be a second
thing to keep in step with the list beside it.
=================
*/
uiControl_t UI_OptionControl( const uiOption_t *opt )
{
	if ( !opt->values ) {
		return UI_CONTROL_RANGE;
	}

	const int count = UI_OptionValueCount( opt );

	// A TOGGLE IS 0 AND 1, and it is checked by VALUE rather than by counting
	// two. A setting with two values that are "512 1024" is a choice between
	// two things, and drawing it as a switch would say it has an off position
	// that it does not have.
	if ( count == 2 ) {
		char a[64], b[64];

		if ( UI_ListWord( opt->values, 0, a, sizeof( a ) ) &&
				UI_ListWord( opt->values, 1, b, sizeof( b ) ) &&
				!strcmp( a, "0" ) && !strcmp( b, "1" ) ) {
			return UI_CONTROL_TOGGLE;
		}
	}

	// FIVE, and the number is where a row of arrows stops being readable rather
	// than a limit of anything. The sabre colour has six and so is the first
	// setting to answer LIST - which the screen draws as a stepper anyway, on
	// purpose and with the reason written where it does it. So the kind is
	// still a shape with no user of its own, and a six-colour row works today.
	return ( count > 5 ) ? UI_CONTROL_LIST : UI_CONTROL_STEPPER;
}

/*
=================
UI_OptionStep

One value along, clamped at both ends.

CLAMPED, not wrapped, and that is the whole point of this function existing
beside UI_OptionCycle rather than replacing it. A control that wraps cannot say
how many values there are or which way is forward; a control that stops can,
and its arrow can be drawn dead when there is nowhere further to go.

A value that is not in the list at all - somebody typed one into the console -
lands on the first or the last rather than doing nothing, because a control that
ignores a click once is a control nobody presses twice.
=================
*/
qboolean UI_OptionStep( const uiOption_t *opt, int direction )
{
	if ( !opt->values || direction == 0 ) {
		return qfalse;
	}

	const int count = UI_OptionValueCount( opt );

	if ( count < 2 ) {
		return qfalse;
	}

	int index = UI_OptionValueIndex( opt );

	if ( index < 0 ) {
		index = ( direction > 0 ) ? -1 : count;
	}

	int next = index + ( ( direction > 0 ) ? 1 : -1 );

	if ( next < 0 || next >= count ) {
		return qfalse;
	}

	char word[64];

	if ( !UI_ListWord( opt->values, next, word, sizeof( word ) ) ) {
		return qfalse;
	}

	// COPIED, and this is not tidiness. Cvar_VariableString hands back a
	// pointer to the cvar's OWN string, and Cvar_Set frees that string and puts
	// a new one in its place - so by the line below the pointer is into freed
	// memory and the print shows whatever has landed in that block of the heap
	// since. Reported from the outside as "pressing the same option several
	// times prints random descriptions", which is exactly what a busier heap
	// looks like from a use-after-free.
	char current[MAX_CVAR_VALUE_STRING];

	Q_strncpyz( current, Cvar_VariableString( opt->cvar ), sizeof( current ) );

	Cvar_Set( opt->cvar, word );

	Com_Printf( "inspector: %s %s -> %s%s\n", opt->cvar, current, word,
		opt->latched ? " (needs vid_restart)" : "" );

	return qtrue;
}

void UI_OptionCycle( const uiOption_t *opt )
{
	if ( !opt->values ) {
		return;
	}

	// Copied for the reason spelled out in UI_OptionStep: the string this
	// points at is freed by the Cvar_Set below.
	char		current[MAX_CVAR_VALUE_STRING];
	char		value[64];
	char		next[64];

	Q_strncpyz( current, Cvar_VariableString( opt->cvar ), sizeof( current ) );

	// The first value, kept, because a cycle that has run off the end starts
	// again - and so does one whose current value is not in the list at all,
	// which happens the moment somebody types one in the console. A control
	// that does nothing once is a control nobody trusts afterwards.
	if ( !UI_ListWord( opt->values, 0, next, sizeof( next ) ) ) {
		return;
	}

	for ( int i = 0; UI_ListWord( opt->values, i, value, sizeof( value ) ); i++ ) {
		if ( strcmp( value, current ) != 0 ) {
			continue;
		}

		if ( UI_ListWord( opt->values, i + 1, value, sizeof( value ) ) ) {
			Q_strncpyz( next, value, sizeof( next ) );
		}

		break;
	}

	Cvar_Set( opt->cvar, next );

	Com_Printf( "inspector: %s %s -> %s%s\n", opt->cvar, current, next,
		opt->latched ? " (needs vid_restart)" : "" );
}
