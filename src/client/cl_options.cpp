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
#include "cl_options.h"
#include "../core/stringed_ingame.h"
#include <cmath>
#include <cstdlib>

// The list. Order is the order a screen shows them in, and the groups are
// contiguous rather than sorted at display time - a table that reads top to
// bottom the way the screen does is a table whose mistakes are visible in it.
static uiOption_t ui_options[] = {
	{ "r_shadowMap",		"shadows",			"0 1",			"off on",
		"Lighting",		qfalse },
	{ "r_shadowMapPCF",		"shadow filter",	"0 1 2 4",		"hard 1 2 4",
		"Lighting",		qfalse },
	{ "r_toneMap",			"tone curve",		"0 1 2",		"off filmic aces",
		"Lighting",		qfalse },
	{ "r_autoExposure",		"auto exposure",	"0 1",			"off on",
		"Lighting",		qfalse },
	// APPENDED TO THE GROUP RATHER THAN SORTED INTO IT, here and in the two
	// groups below. Shadow detail belongs beside the shadow filter by meaning
	// and is under it by four rows instead, and that is on purpose: a row's
	// position is what a player's hand remembers and what a lane that walks the
	// list by keystroke counts, so an addition goes on the end of its group
	// where it renumbers nothing. The day this list is redesigned is the day to
	// order it by meaning, and that is one edit rather than one per addition.
	//
	// LIGHTING AND NOT EFFECTS, and the group is the claim. What this computes
	// is how much of the sky a point can see, which is a term in the lighting
	// equation and not a filter over the picture - it belongs beside the
	// shadows for the same reason the shadows are not in Effects.
	//
	// ONE ROW AND NOT FOUR. The radius, the exponent and the mix are all cvars
	// and all archived, and none of them is a question to put to a player: two
	// of them change what is measured and would need an eye on a real map to
	// answer. The switch is the only one of the four with an answer a person
	// has - whether they want it - so the switch is the one with a row.
	{ "r_ambientOcclusion",	"ambient occlusion","0 1",			"off on",
		"Lighting",		qfalse },
	// The map's own size, and it is HERE rather than absent because it stopped
	// being a latched setting. It used to need a vid_restart - the image was
	// made once, at device time - and a row that asks a player to restart the
	// game to see a shadow is a row nobody uses. The image is now rebuilt when
	// the number changes, so the setting is worth offering.
	//
	// The values are the powers of two the image can be; the ceiling is the
	// DEVICE's rather than this list's, and vk_set_shadowmap clamps to it. A
	// row offering 4096 on a card that cannot make one is a row that lands on
	// 2048 and says 4096, which is the one thing worth knowing about it.
	{ "r_shadowMapSize",	"shadow detail",	"256 512 1024 2048 4096",	NULL,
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
	{ "r_swapInterval",		"vsync",			"0 1 2 3",		"off on adaptive mailbox",
		"Display",		qfalse },
	{ "r_subdivisions",		"patch detail",		"1 2 4 8 16",	NULL,
		"Display",		qfalse },
	// RENDER AT A DIFFERENT SIZE FROM THE WINDOW, in both directions: the two
	// rows below are the same knob turned the two ways somebody wants it
	// turned.
	//
	// This one renders SMALLER and stretches, which is what a machine that
	// cannot hold the frame rate wants. The width and height it renders at are
	// r_renderWidth and r_renderHeight and they have no row: a pair of pixel
	// counts is not a choice a menu can offer sensibly, and the four modes here
	// are about how the result reaches the window rather than about the size.
	//
	// The names say the two things that differ, in the order they matter: how
	// the stretch is filtered, and whether the shape of the picture is kept.
	// "fit" is the one that leaves black bars and is the one that does not
	// distort anybody's face.
	{ "r_renderScale",		"render scale",		"0 1 2 3 4",
		"off sharp sharp-fit smooth smooth-fit",
		"Display",		qfalse },
	// And this one renders LARGER and averages down, which is what a machine
	// with frames to spare wants. Twice the width and twice the height, so four
	// times the pixels - which is why it is a switch rather than a list: there
	// is one useful answer above "no" and offering three would be offering two
	// that nobody can run.
	{ "r_ext_supersample",	"supersampling",	"0 1",			"off on",
		"Display",		qfalse },
	// Populated once from WIN_ModeCount() / WIN_ModeSize() in UI_EnsureModes().
	{ "r_mode",				"resolution",		"-2",			"desktop",
		"Display",		qfalse },
	{ "r_fullscreen",		"fullscreen",		"0 1",			"off on",
		"Display",		qfalse },
	{ "r_gamma",			"gamma",			"0.5 0.6 0.7 0.8 0.9 1.0 1.2 1.4 1.6 1.8 2.0",	NULL,
		"Display",		qfalse },
	// r_debugView WAS HERE, under a heading called Diagnostics, and it has moved
	// to the debug table below. It is not a setting: nobody chooses to play with
	// the normal buffer on the screen, and a settings screen that offers it is a
	// settings screen with a developer tool in the middle of it.
	// The migration switch was here - "new menu", off or on - and it went with
	// the menu it was switching away from. A row that can turn the interface
	// off is not a setting.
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
	{ "g_subtitles",		"subtitles",		"0 2 1",		"off cinematics all",
		"Gameplay",		qfalse },
	{ "g_spskill",			"difficulty",		"0 1 2",		"padawan jedi knight",
		"Gameplay",		qfalse },
	// NO ROW FOR NORMAL OR SPECULAR MAPS, and that is a decision rather than an
	// omission. A modern game does not ask: they are what a material IS, not a
	// feature to be afforded, and the two rows that used to be here offered a
	// player a way to make the game look worse for a saving nobody had
	// measured. Both cvars are gone; the renderer turns the path off only when
	// the DEVICE cannot carry it, and says so in the log when it does.
	{ "r_cubeMapping",		"cubemaps",			"0 1",			"off on",
		"Textures",		qtrue },
	// HOW A TEXEL IS FETCHED, under the OpenGL names the cvar has always taken.
	//
	// THREE OF THE SIX, and the three left out are left out on purpose. The
	// filter is two decisions - what happens between texels and what happens
	// between mip levels - and the six names are those two crossed. Four of the
	// crossings are useful to nobody: a person who wants the picture sharp
	// wants it sharp all the way, and a person who wants it smooth is not
	// asking for a visible seam where one mip level ends.
	//
	// So the row offers the three points anybody actually sits on, under the
	// names the rest of the industry uses for them rather than under the
	// GL ones. Somebody who wants GL_NEAREST_MIPMAP_LINEAR can still type it,
	// and the row will show the raw name rather than lie about it.
	{ "r_textureMode",		"texture filter",
		"GL_NEAREST GL_LINEAR_MIPMAP_NEAREST GL_LINEAR_MIPMAP_LINEAR",
		"nearest bilinear trilinear",
		"Textures",		qfalse },
	// HOW MANY SAMPLES A TEXEL GETS WHEN THE SURFACE IS SEEN EDGE ON, which is
	// every floor in the game past a few metres away. One sample is the filter
	// above on its own and is what makes a corridor floor turn to mush.
	//
	// The row drives r_ext_max_anisotropy and not the switch beside it.
	// r_ext_texture_filter_anisotropic is read as a boolean and is on by
	// default, and one row that can turn the feature off - by asking for a
	// single sample - is better than two rows that can each turn it off
	// differently. Somebody who has set the switch to nought by hand will find
	// this row does nothing, which is the one case it is worth knowing about.
	//
	// Sixteen is the ceiling the cvar is clamped to and the default; the DEVICE
	// may allow fewer, and vk_texture_mode takes the smaller of the two.
	{ "r_ext_max_anisotropy","anisotropic filter","1 2 4 8 16",	"off 2x 4x 8x 16x",
		"Textures",		qfalse },
	{ "s_volume",			"master volume",
		"0 0.1 0.2 0.3 0.4 0.5 0.6 0.7 0.8 0.9 1",
		"0% 10% 20% 30% 40% 50% 60% 70% 80% 90% 100%",
		"Audio",		qfalse },
	{ "s_musicvolume",		"music volume",
		"0 0.1 0.2 0.25 0.3 0.4 0.5 0.6 0.7 0.8 0.9 1",
		"0% 10% 20% 25% 30% 40% 50% 60% 70% 80% 90% 100%",
		"Audio",		qfalse },
	{ "s_volumeVoice",		"voice volume",
		"0 0.1 0.2 0.3 0.4 0.5 0.6 0.7 0.8 0.9 1",
		"0% 10% 20% 30% 40% 50% 60% 70% 80% 90% 100%",
		"Audio",		qfalse },
	{ "sensitivity",		"mouse sensitivity",
		"1 2 3 4 5 6 8 10 12 15 20",
		NULL,
		"Mouse",		qfalse },
	// DEVELOPER MODE, and it is the engine's cheat switch under the name it
	// actually deserves.
	//
	// devMode is what Quake III called sv_cheats, what this engine called
	// helpUsObi until the three projects agreed on one name, and what every
	// CVAR_CHEAT in this tree is gated on - eighty-five of them: the renderer's
	// thirty-one debug switches, the gamecode's AI and saber dials, the
	// console's graphs.
	// A person who wants any of that has had to know the word; a person who
	// does not want it has had no way to be sure it was off.
	//
	// It is one row now, and it is what decides whether the console has a side
	// panel at all - see the note in cl_rml.cpp. That is the whole reason it is
	// worth a row rather than a wiki page: with it off there is nothing to
	// disable, because there is nothing offered.
	//
	// LAST IN THE TABLE and in a group of its own, so that a person scrolling
	// the settings screen for a picture setting never lands on it by accident.
	{ "devMode",			"developer mode",	"0 1",			"off on",
		"Developer",	qfalse },
};

/*
=================
THE OTHER LIST: what somebody opening a debug console came for.

The console's side panel and the settings screen were the SAME table, so the
panel carried a dozen rows about bloom and anisotropy that the main menu already
has - and not one of the switches a person debugging a frame actually wants.
Wireframe, sky off, culling off, lightmaps alone: every one of them was a cvar
you had to know the name of and type.

WHY IT IS A SECOND TABLE AND NOT A FLAG ON THE FIRST. The two lists have
different audiences and almost no overlap; a column saying "show this one on the
panel and not on the screen" would be a filter over a list that is mostly filtered
out, and it would leave both screens reading the same order for two different
purposes. r_debugView is the one row that used to be on the settings screen under
"Diagnostics" and has moved here, where it belongs: it is not a setting.

MOST OF THESE ARE CVAR_CHEAT, and that is not something to hide from. A row that
does nothing is the worst thing a menu can contain, so UI_OptionLocked reads the
flag off the cvar itself and the row is drawn locked while sv_cheats is nought.
Nothing here declares it; a cvar that stops being a cheat stops being locked on
the same day.

The groups are what you are asking about rather than what part of the renderer
answers: what is drawn, what the world is made of, what was thrown away, and
what the frame cost.
=================
*/
static const uiOption_t ui_debugOptions[] = {
	// WHAT IS DRAWN
	{ "r_showtris",			"wireframe",		"0 1",			"off on",
		"Draw",			qfalse },
	{ "r_shownormals",		"normals",			"0 1",			"off on",
		"Draw",			qfalse },
	{ "r_lightmap",			"lightmaps",		"0 1 2",		"off alone by-brightness",
		"Draw",			qfalse },
	{ "r_clear",			"clear colour",		"0 1",			"off on",
		"Draw",			qfalse },
	// The debug view is a RANGE of twenty-three and gets steppers, which is why
	// it has no values: see UI_OptionControl.
	{ "r_debugView",		"debug view",		NULL,			NULL,
		"Draw",			qfalse },

	// WHAT THE WORLD IS MADE OF
	{ "r_drawworld",		"world",			"0 1",			"off on",
		"World",		qfalse },
	{ "r_drawentities",		"entities",			"0 1",			"off on",
		"World",		qfalse },
	{ "r_nocurves",			"patches",			"1 0",			"off on",
		"World",		qfalse },
	// Both halves of the sky, and they answer opposite questions. fastsky stops
	// drawing it; showsky draws it in FRONT of everything, which is how you find
	// out where it actually is.
	{ "r_fastsky",			"sky",				"1 0",			"off on",
		"World",		qfalse },
	{ "r_showsky",			"sky in front",		"0 1",			"off on",
		"World",		qfalse },
	{ "r_noportals",		"portals",			"1 0",			"off on",
		"World",		qfalse },
	{ "r_drawfog",			"fog",				"0 1 2",		"off on volumetric",
		"World",		qfalse },
	{ "r_drawSun",			"sun",				"0 1",			"off on",
		"World",		qfalse },

	// WHAT WAS THROWN AWAY BEFORE IT WAS DRAWN
	{ "r_nocull",			"frustum culling",	"1 0",			"off on",
		"Culling",		qfalse },
	{ "r_novis",			"map visibility",	"1 0",			"off on",
		"Culling",		qfalse },
	{ "r_lockpvs",			"freeze the pvs",	"0 1",			"off on",
		"Culling",		qfalse },
	{ "r_showcluster",		"say the cluster",	"0 1",			"off on",
		"Culling",		qfalse },

	// WHAT THE FRAME COST
	{ "r_speeds",			"frame counts",		"0 1",			"off on",
		"Frame",		qfalse },
	{ "r_debuglight",		"light values",		"0 1",			"off on",
		"Frame",		qfalse },
	{ "r_norefresh",		"skip drawing",		"0 1",			"off on",
		"Frame",		qfalse },
	// Waits for the queue to go idle at the start of every view, which is the
	// only way to tell what the card is doing from what the driver has queued.
	{ "r_finish",			"wait for the gpu",	"0 1",			"off on",
		"Frame",		qfalse },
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

static char			ui_modeValues[256];
static char			ui_modeLabels[512];
static qboolean		ui_modesBuilt;

static qboolean		ui_latchedDirty;

static void UI_EnsureModes( void )
{
	if ( ui_modesBuilt ) {
		return;
	}
	ui_modesBuilt = qtrue;

	Q_strncpyz( ui_modeValues, "-2", sizeof( ui_modeValues ) );
	Q_strncpyz( ui_modeLabels, "desktop", sizeof( ui_modeLabels ) );

	const int count = WIN_ModeCount();
	for ( int i = 0; i < count; i++ ) {
		int w = 0, h = 0;
		if ( !WIN_ModeSize( i, &w, &h ) || w <= 0 || h <= 0 ) {
			continue;
		}
		char valBuf[32];
		char lblBuf[32];
		Com_sprintf( valBuf, sizeof( valBuf ), " %i", i );
		Com_sprintf( lblBuf, sizeof( lblBuf ), " %ix%i", w, h );
		Q_strcat( ui_modeValues, sizeof( ui_modeValues ), valBuf );
		Q_strcat( ui_modeLabels, sizeof( ui_modeLabels ), lblBuf );
	}

	for ( size_t i = 0; i < ARRAY_LEN( ui_options ); i++ ) {
		if ( !strcmp( ui_options[i].cvar, "r_mode" ) ) {
			ui_options[i].values = ui_modeValues;
			ui_options[i].valueLabels = ui_modeLabels;
			break;
		}
	}
}

void UI_OptionsResetDynamic( void )
{
	ui_languageLooked = qfalse;
	ui_languageValues[0] = '\0';
}

qboolean UI_OptionNeedsRestart( void )
{
	return ui_latchedDirty;
}

void UI_OptionClearRestart( void )
{
	ui_latchedDirty = qfalse;
}

static void UI_MarkIfLatched( const uiOption_t *opt )
{
	if ( !opt ) {
		return;
	}
	if ( opt->latched || ( Cvar_Flags( opt->cvar ) & CVAR_LATCH ) ) {
		ui_latchedDirty = qtrue;
	}
}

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

int UI_OptionCount( uiOptionSet_t set )
{
	if ( set == UI_SET_DEBUG ) {
		// No built row here. The language is a player's setting and the debug
		// panel has nothing that has to be looked up on disk.
		return (int)ARRAY_LEN( ui_debugOptions );
	}
	return (int)ARRAY_LEN( ui_options ) + ( UI_LanguageOption() ? 1 : 0 );
}

/*
=================
UI_OptionLocked

Whether this row can do anything at all right now.

Most of the debug list is CVAR_CHEAT, and Cvar_Set refuses those outright while
sv_cheats is nought - so without this the panel would be a column of switches
that flip back the instant they are pressed, which is worse than not offering
them.

READ OFF THE CVAR rather than declared in the table, for the same reason
UI_OptionControl derives the control from the values: a column would be a second
thing to keep in step, and it would be wrong the day a cvar stopped being a
cheat.

A cvar the build does not have at all is locked too. That is not the same
condition and it is the right answer to both: a row naming a cvar nothing
registered is a row that can do nothing.
=================
*/
qboolean UI_OptionLocked( const uiOption_t *opt )
{
	if ( !opt || !opt->cvar ) {
		return qtrue;
	}

	const unsigned flags = (unsigned)Cvar_Flags( opt->cvar );

	if ( flags == (unsigned)CVAR_NONEXISTENT ) {
		return qtrue;
	}
	// NO CHEAT BRANCH, and it had one for an afternoon. Most of the debug list
	// is CVAR_CHEAT, so the first version drew those rows greyed while cheats
	// were off - and that was answering the wrong question. The panel lives in
	// the console, the console does not open outside developer mode, and
	// developer mode IS the cheat switch: there is no state in which a row of
	// that panel is on screen and cannot be pressed.
	//
	// What is left is the case that has nothing to do with cheats: a row naming
	// a cvar this build never registered. That one is real - a table outliving
	// the cvar it names is exactly the drift check_cvars exists for - and it is
	// the reason this function still exists at all.
	return qfalse;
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
int UI_GroupCount( uiOptionSet_t set )
{
	int count = 0;

	for ( int i = 0; i < UI_OptionCount( set ); i++ ) {
		const uiOption_t	*opt = UI_OptionAt( set, i );
		qboolean			seen = qfalse;

		if ( !opt->group ) {
			continue;
		}

		for ( int j = 0; j < i; j++ ) {
			const uiOption_t *earlier = UI_OptionAt( set, j );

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

const char *UI_GroupAt( uiOptionSet_t set, int index )
{
	int count = 0;

	for ( int i = 0; i < UI_OptionCount( set ); i++ ) {
		const uiOption_t	*opt = UI_OptionAt( set, i );
		qboolean			seen = qfalse;

		if ( !opt->group ) {
			continue;
		}

		for ( int j = 0; j < i; j++ ) {
			const uiOption_t *earlier = UI_OptionAt( set, j );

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

int UI_GroupOf( uiOptionSet_t set, const uiOption_t *opt )
{
	if ( !opt || !opt->group ) {
		return -1;
	}

	for ( int i = 0; i < UI_GroupCount( set ); i++ ) {
		const char *group = UI_GroupAt( set, i );

		if ( group && !Q_stricmp( group, opt->group ) ) {
			return i;
		}
	}

	return -1;
}

const uiOption_t *UI_OptionAt( uiOptionSet_t set, int index )
{
	if ( index < 0 || index >= UI_OptionCount( set ) ) {
		return NULL;
	}

	if ( set == UI_SET_DEBUG ) {
		return &ui_debugOptions[index];
	}

	// The built row is last, which puts it at the bottom of its group rather
	// than in the middle of the typed ones - and means adding a typed row does
	// not move it.
	if ( index >= (int)ARRAY_LEN( ui_options ) ) {
		return UI_LanguageOption();
	}

	UI_EnsureModes();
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

	return UI_Text( va( "DF3_OPT_%s", Q_strupr( va( "%s", opt->cvar ) ) ),
		opt->label );
}


const char *UI_GroupLabel( const char *group )
{
	if ( !group || !group[0] ) {
		return group;
	}

	return UI_Text( va( "DF3_GROUP_%s", Q_strupr( va( "%s", group ) ) ), group );
}


qboolean UI_OptionValueAt( const uiOption_t *opt, int index, char *out, int size )
{
	if ( !opt || !opt->values || index < 0 || !out || size <= 0 ) {
		return qfalse;
	}
	return UI_ListWord( opt->values, index, out, size ) != NULL ? qtrue : qfalse;
}

static qboolean UI_ParseFiniteNumber( const char *s, double *out )
{
	if ( !s || !s[0] ) {
		return qfalse;
	}
	char *end = NULL;
	const double v = std::strtod( s, &end );
	if ( end == s || !end || *end != '\0' || !std::isfinite( v ) ) {
		return qfalse;
	}
	*out = v;
	return qtrue;
}

qboolean UI_OptionValueMatches( const char *a, const char *b )
{
	if ( !a || !b ) {
		return qfalse;
	}
	if ( strcmp( a, b ) == 0 ) {
		return qtrue;
	}
	double va = 0.0, vb = 0.0;
	if ( UI_ParseFiniteNumber( a, &va ) && UI_ParseFiniteNumber( b, &vb ) ) {
		return std::fabs( va - vb ) <= 1e-5 ? qtrue : qfalse;
	}
	return qfalse;
}

const char *UI_OptionValueLabelAt( const uiOption_t *opt, int index )
{
	static char value[64];
	static char label[64];

	if ( !opt || !opt->values || index < 0 ) {
		return "";
	}

	if ( !UI_ListWord( opt->values, index, value, sizeof( value ) ) ) {
		return "";
	}

	if ( opt->valueLabels && UI_ListWord( opt->valueLabels, index, label, sizeof( label ) ) ) {
		return UI_Text( va( "DF3_OPT_%s_%i",
			Q_strupr( va( "%s", opt->cvar ) ), index ), label );
	}

	return value;
}

const char *UI_OptionValueLabel( const uiOption_t *opt )
{
	const char *current = Cvar_VariableString( opt->cvar );

	if ( !opt->values || !opt->valueLabels ) {
		return current;
	}

	static char	value[64];
	static char	label[64];

	for ( int i = 0; UI_ListWord( opt->values, i, value, sizeof( value ) ); i++ ) {
		if ( !UI_OptionValueMatches( value, current ) ) {
			continue;
		}

		if ( UI_ListWord( opt->valueLabels, i, label, sizeof( label ) ) ) {
			return UI_Text( va( "DF3_OPT_%s_%i",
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
		if ( UI_OptionValueMatches( word, current ) ) {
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

	// TWELVE, so 6 saber colours and 10-12 step volume/gamma/sensitivity scales
	// stay steppers while 18+ resolutions (r_mode) open as a native <select>
	// list (UI-49 / UI-99).
	return ( count > 12 ) ? UI_CONTROL_LIST : UI_CONTROL_STEPPER;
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
	UI_MarkIfLatched( opt );

	Com_Printf( "inspector: %s %s -> %s%s\n", opt->cvar, current, word,
		opt->latched ? " (needs vid_restart)" : "" );

	return qtrue;
}

qboolean UI_OptionSetIndex( const uiOption_t *opt, int index )
{
	if ( !opt || !opt->values || index < 0 ) {
		return qfalse;
	}

	char word[64];
	if ( !UI_ListWord( opt->values, index, word, sizeof( word ) ) ) {
		return qfalse;
	}

	char current[MAX_CVAR_VALUE_STRING];
	Q_strncpyz( current, Cvar_VariableString( opt->cvar ), sizeof( current ) );
	if ( UI_OptionValueMatches( current, word ) ) {
		return qfalse;
	}

	Cvar_Set( opt->cvar, word );
	UI_MarkIfLatched( opt );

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
		if ( !UI_OptionValueMatches( value, current ) ) {
			continue;
		}

		if ( UI_ListWord( opt->values, i + 1, value, sizeof( value ) ) ) {
			Q_strncpyz( next, value, sizeof( next ) );
		}

		break;
	}

	Cvar_Set( opt->cvar, next );
	UI_MarkIfLatched( opt );

	Com_Printf( "inspector: %s %s -> %s%s\n", opt->cvar, current, next,
		opt->latched ? " (needs vid_restart)" : "" );
}
