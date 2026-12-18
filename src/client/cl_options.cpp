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
#include "../core/aa_budget.h"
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
	// groups below.
	{ "r_ambientOcclusion",	"ambient occlusion","0 1",			"off on",
		"Lighting",		qfalse },
	// The map's own size, and it is HERE rather than absent because it stopped
	// being a latched setting.
	{ "r_shadowMapSize",	"shadow detail",	"256 512 1024 2048 4096",	nullptr,
		"Lighting",		qfalse },
	{ "r_softParticles",	"soft particles",	"0 1",			"off on",
		"Effects",		qfalse },
	{ "r_bloom",			"bloom",			"0 1",			"off on",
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
	{ "r_subdivisions",		"patch detail",		"1 2 4 8 16",	nullptr,
		"Display",		qfalse },
	// RENDER AT A DIFFERENT SIZE FROM THE WINDOW, in both directions: the two
	// rows below are the same knob turned the two ways somebody wants it
	// turned.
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
	{ "r_gamma",			"gamma",			"0.5 0.6 0.7 0.8 0.9 1.0 1.2 1.4 1.6 1.8 2.0",	nullptr,
		"Display",		qfalse },
	{ "cg_fov",				"field of view",	"65 70 75 80 85 90 95 100 105 110",	nullptr,
		"Display",		qfalse },
	{ "r_upscale",			"upscaler",			"0 1 2",
		"off lanczos fsr",
		"Display",		qfalse },
	{ "r_upscaleScale",		"upscale ratio",	"0.5 0.59 0.67 0.77 0.85 1",
		"50% 59% 67% 77% 85% 100%",
		"Display",		qfalse },
	{ "r_fsrSharpness",		"fsr sharpness",	"0 0.2 0.5 1 1.5 2",
		"max high medium low soft min",
		"Display",		qfalse },
	// r_debugView WAS HERE, under a heading called Diagnostics, and it has moved
	// to the debug table below.
	{ "g_saber_color",		"sabre colour",
		"red orange yellow green blue purple",
		"red orange yellow green blue purple",
		"Gameplay",		qfalse },
	{ "g_subtitles",		"subtitles",		"0 2 1",		"off cinematics all",
		"Gameplay",		qfalse },
	{ "g_spskill",			"difficulty",		"0 1 2",		"padawan jedi knight",
		"Gameplay",		qfalse },
	{ "g_saberRealisticCombat", "saber combat",	"0 1 2",		"off realistic dismember",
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
	{ "r_textureMode",		"texture filter",
		"GL_NEAREST GL_LINEAR_MIPMAP_NEAREST GL_LINEAR_MIPMAP_LINEAR",
		"nearest bilinear trilinear",
		"Textures",		qfalse },
	// HOW MANY SAMPLES A TEXEL GETS WHEN THE SURFACE IS SEEN EDGE ON, which is
	// every floor in the game past a few metres away. One sample is the filter
	// above on its own and is what makes a corridor floor turn to mush.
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
		nullptr,
		"Mouse",		qfalse },
	// DEVELOPER MODE, and it is the engine's cheat switch under the name it
	// actually deserves.
	{ "devMode",			"developer mode",	"0 1",			"off on",
		"Developer",	qfalse },
};

// THE OTHER LIST: what somebody opening a debug console came for.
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
	{ "r_debugView",		"debug view",		nullptr,			nullptr,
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

// The language, which is the one setting whose values are not known until the
// install is looked at.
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

// PRF-01: prevent accidentally stacking 2x2 supersampling + 4x/8x MSAA (16x/32x).
static void UI_EnforceAaBudget( const uiOption_t *opt, const char *newValue )
{
	if ( !opt || !opt->cvar || !newValue ) {
		return;
	}
	const int val = atoi( newValue );
	if ( !strcmp( opt->cvar, "r_ext_supersample" ) ) {
		const int msaa = Cvar_VariableIntegerValue( "r_ext_multisample" );
		const int resetTo = DF3_AA_UiConflictResetValue( opt->cvar, val, msaa );
		if ( resetTo >= 0 ) {
			Cvar_Set( "r_ext_multisample", va( "%i", resetTo ) );
			Com_Printf( "settings: r_ext_multisample %i -> %i (PRF-01: avoid stacking >8x SSAA+MSAA)\n",
				msaa, resetTo );
		}
	} else if ( !strcmp( opt->cvar, "r_ext_multisample" ) ) {
		const int ssaa = Cvar_VariableIntegerValue( "r_ext_supersample" );
		const int resetTo = DF3_AA_UiConflictResetValue( opt->cvar, val, ssaa );
		if ( resetTo >= 0 ) {
			Cvar_Set( "r_ext_supersample", va( "%i", resetTo ) );
			Com_Printf( "settings: r_ext_supersample %i -> %i (PRF-01: avoid stacking >8x SSAA+MSAA)\n",
				ssaa, resetTo );
		}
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

	return ui_languageValues[0] ? &ui_language : nullptr;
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

// UI_OptionLocked
qboolean UI_OptionLocked( const uiOption_t *opt )
{
	if ( !opt || !opt->cvar ) {
		return qtrue;
	}

	const unsigned flags = (unsigned)Cvar_Flags( opt->cvar );

	if ( flags == (unsigned)CVAR_NONEXISTENT ) {
		return qtrue;
	}
	// NO CHEAT BRANCH, and it had one for an afternoon.
	return qfalse;
}

// The groups, as a list.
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

	return nullptr;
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
		return nullptr;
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

	return nullptr;
}

// UI_OptionValueLabel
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
	return UI_ListWord( opt->values, index, out, size ) != nullptr ? qtrue : qfalse;
}

static qboolean UI_ParseFiniteNumber( const char *s, double *out )
{
	if ( !s || !s[0] ) {
		return qfalse;
	}
	char *end = nullptr;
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

float UI_CalcEffectiveFov( float baseFov, int vidW, int vidH, qboolean aspectAdjust )
{
	if ( !aspectAdjust || vidW <= 0 || vidH <= 0 ) {
		return baseFov;
	}
	const float baseAspect = 0.75f; // 3/4
	const float aspect = (float)vidW / (float)vidH;
	const double halfRad = (double)baseFov * ( M_PI / 360.0 );
	return (float)( std::atan( std::tan( halfRad ) * (double)( baseAspect * aspect ) ) * ( 360.0 / M_PI ) );
}

const char *UI_OptionValueLabel( const uiOption_t *opt )
{
	const char *current = Cvar_VariableString( opt->cvar );

	if ( !opt->values || !opt->valueLabels ) {
		if ( !Q_stricmp( opt->cvar, "cg_fov" ) ) {
			const float baseFov = Q_atof( current );
			const qboolean aspectAdj = ( Cvar_VariableIntegerValue( "cg_fovAspectAdjust" ) != 0 ) ? qtrue : qfalse;
			const float eff = UI_CalcEffectiveFov( baseFov, cls.glconfig.vidWidth, cls.glconfig.vidHeight, aspectAdj );
			const int baseRound = (int)std::lround( baseFov );
			const int effRound = (int)std::lround( eff );
			if ( aspectAdj && cls.glconfig.vidWidth > 0 && cls.glconfig.vidHeight > 0 && effRound != baseRound ) {
				return va( "%s (%i deg)", current, effRound );
			}
		}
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

// UI_OptionCycle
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

// UI_OptionStep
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
	UI_EnforceAaBudget( opt, word );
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
	UI_EnforceAaBudget( opt, word );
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
	UI_EnforceAaBudget( opt, next );
	UI_MarkIfLatched( opt );

	Com_Printf( "inspector: %s %s -> %s%s\n", opt->cvar, current, next,
		opt->latched ? " (needs vid_restart)" : "" );
}
