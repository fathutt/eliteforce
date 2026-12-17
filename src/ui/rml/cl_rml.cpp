/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// RmlUi, brought up and taken down with the client.
//
// This is the first step of the interface migration and it deliberately draws
// nothing. What it settles is everything that has to be true before a document
// can exist: that the library builds against this tree's C++ dialect and
// warning set, that it links with no font engine and therefore no FreeType,
// that its diagnostics arrive in the engine's log instead of on stderr, and
// that its clock is the engine's.
//
// The order those were settled in is not an accident. A library that reports
// its own errors somewhere nobody reads is a library whose first real failure
// costs a day.

// RmlUi FIRST, before anything of ours.
//
// qcommon.h defines RoundUp and RoundDown as two-argument macros and
// RmlUi/Core/Math.h declares functions with those names. Whichever is second
// loses, and when it is RmlUi the error is "macro RoundUp requires 2 arguments,
// but only 1 given" from inside a library header, which reads as a bug in the
// library. Include order is the whole fix; undefining ours here would leave the
// next file in this directory to rediscover it.
#ifdef DF3_RMLUI
#include <RmlUi/Core.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#include <string>
#include <vector>
#endif

#include "client/client.h"
#include "cl_rml.h"
#include "rml_text.h"
#include "client/vmachine.h"
#include "engine/api/datapad.h"
#include "client/cl_options.h"
#include "client/cl_binds.h"
#include "client/cl_players.h"
#include "core/saber_catalog.h"
#include "client/cl_loadout.h"
// THE NAMES OF THE PLAYER-STATE STAT SLOTS. The client reads stats[] for the
// head-up display, and this header is where those indices live - shared,
// because the server writes the same array (sv_savegame.cpp includes it for
// the same reason). Without it the display was reading numbered slots.
#include "core/statindex.h"
#include "core/campaign.h"
#include "core/game_desc.h"
#include "client/cl_moves.h"

// The camera question, from the save system: is the player watching rather than
// playing. Declared rather than included - the server header is not the
// client's to reach for, and this is one function.
extern qboolean SG_GameAllowedToSaveHere( qboolean inCamera );

// FMT-18: Single shared .dfscript saber catalog backing RmlUi screens and `sabers` cmd.
namespace {

df3::saber::Catalog s_rmlSabers;
bool s_rmlSabersLoaded = false;

void RmlSabersLoadFile( const char *vfsPath )
{
	char *buf = nullptr;
	const int len = FS_ReadFile( vfsPath, (void **)&buf );
	if ( len <= 0 || !buf ) {
		if ( buf ) FS_FreeFile( buf );
		return;
	}
	std::string err;
	if ( !s_rmlSabers.LoadFromText( buf, (size_t)len, vfsPath, err ) ) {
		Com_Printf( S_COLOR_YELLOW "sabers: failed to parse %s: %s\n", vfsPath, err.c_str() );
	}
	FS_FreeFile( buf );
}

void RmlSabersEnsure( void )
{
	if ( s_rmlSabersLoaded ) {
		return;
	}
	s_rmlSabersLoaded = true;
	s_rmlSabers.Clear();

	int fileCount = 0;
	char **files = FS_ListFiles( "template/sabers", ".dfscript", &fileCount );
	if ( files ) {
		for ( int i = 0; i < fileCount; ++i ) {
			RmlSabersLoadFile( va( "template/sabers/%s", files[i] ) );
		}
		FS_FreeFileList( files );
	}
	RmlSabersLoadFile( "sabers.dfscript" );
}

int CL_SaberCount( void )
{
	RmlSabersEnsure();
	return (int)s_rmlSabers.Count();
}

const char *CL_SaberName( int saber )
{
	RmlSabersEnsure();
	if ( saber < 0 || (size_t)saber >= s_rmlSabers.Count() ) {
		return "";
	}
	return s_rmlSabers.At( (size_t)saber ).id.c_str();
}

int CL_SaberIndex( const char *name )
{
	RmlSabersEnsure();
	return s_rmlSabers.IndexOf( name );
}

const char *CL_SaberModel( const char *saberName )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	return ( def && !def->model.empty() ) ? def->model.c_str() : "models/weapons2/saber/saber_w.glm";
}

const char *CL_SaberSkin( const char *saberName )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	return ( def && !def->customSkin.empty() ) ? def->customSkin.c_str() : "";
}

const char *CL_SaberProperName( const char *saberName )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	if ( def && !def->name.empty() ) {
		return def->name.c_str();
	}
	return saberName ? saberName : "";
}

saberType_t CL_SaberType( const char *saberName )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	return def ? (saberType_t)df3::saber::ParseSaberTypeId( def->type.c_str() ) : SABER_SINGLE;
}

int CL_SaberNumBlades( const char *saberName )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	return def ? def->numBlades : 1;
}

qboolean CL_SaberBladeShown( const char *saberName, int blade )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	if ( !def || blade < 0 || blade >= df3::saber::kMaxBlades ) {
		return qtrue;
	}
	return def->bladeShown[blade] ? qtrue : qfalse;
}

float CL_SaberBladeLength( const char *saberName, int blade )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	if ( !def || blade < 0 || blade >= df3::saber::kMaxBlades ) {
		return 40.0f;
	}
	return def->bladeLength[blade];
}

float CL_SaberBladeRadius( const char *saberName, int blade )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	if ( !def || blade < 0 || blade >= df3::saber::kMaxBlades ) {
		return 3.0f;
	}
	return def->bladeRadius[blade];
}

saber_colors_t CL_SaberColor( const char *name )
{
	return (saber_colors_t)df3::saber::ParseSaberColorId( name );
}

const char *CL_SaberColorName( saber_colors_t color )
{
	return df3::saber::SaberColorName( (int)color );
}

qboolean Rml_SaberBladeAt( CGhoul2Info_v &ghoul2, int saberModel,
	const char *saberName, saberType_t type, int blade,
	const vec3_t angles, const vec3_t origin, float scale,
	vec3_t bladeOrigin, vec3_t bladeDir )
{
	mdxaBone_t	boltMatrix;
	vec3_t		axis[3];
	qboolean	tagHack = qfalse;

	if ( saberModel < 0 || saberModel >= (int)ghoul2.size() ) {
		return qfalse;
	}

	int bolt = re.G2API_AddBolt( &ghoul2[saberModel], va( "*blade%d", blade + 1 ) );
	if ( bolt == -1 ) {
		tagHack = qtrue;
		bolt = re.G2API_AddBolt( &ghoul2[saberModel], "*flash" );
		if ( bolt == -1 ) {
			static char lastComplaint[MAX_QPATH] = { 0 };
			if ( Q_stricmp( lastComplaint, saberName ) ) {
				Q_strncpyz( lastComplaint, saberName, sizeof( lastComplaint ) );
				Com_Printf( S_COLOR_YELLOW "saber %s: neither *blade%d nor *flash is a bolt, so this hilt has no blade\n",
					saberName, blade + 1 );
			}
			return qfalse;
		}
	}

	re.G2API_GetBoltMatrix( ghoul2, saberModel, bolt, &boltMatrix, angles,
		origin, cls.realtime, nullptr, vec3_origin );

	vec3_t at;
	re.G2API_GiveMeVectorFromMatrix( boltMatrix, ORIGIN, at );
	VectorCopy( at, bladeOrigin );
	re.G2API_GiveMeVectorFromMatrix( boltMatrix, NEGATIVE_X, axis[0] );
	re.G2API_GiveMeVectorFromMatrix( boltMatrix, NEGATIVE_Y, axis[1] );
	re.G2API_GiveMeVectorFromMatrix( boltMatrix, POSITIVE_Z, axis[2] );

	if ( tagHack ) {
		switch ( type ) {
		case SABER_STAFF:
			if ( blade == 1 ) {
				VectorScale( axis[0], -1.0f, axis[0] );
				VectorMA( bladeOrigin, 16.0f * scale, axis[0], bladeOrigin );
			}
			break;
		case SABER_BROAD:
			if ( blade == 0 ) VectorMA( bladeOrigin, -1.0f * scale, axis[1], bladeOrigin );
			else if ( blade == 1 ) VectorMA( bladeOrigin, 1.0f * scale, axis[1], bladeOrigin );
			break;
		case SABER_PRONG:
			if ( blade == 0 ) VectorMA( bladeOrigin, -3.0f * scale, axis[1], bladeOrigin );
			else if ( blade == 1 ) VectorMA( bladeOrigin, 3.0f * scale, axis[1], bladeOrigin );
			break;
		case SABER_SAI:
			if ( blade == 1 ) VectorMA( bladeOrigin, -3.0f * scale, axis[1], bladeOrigin );
			else if ( blade == 2 ) VectorMA( bladeOrigin, 3.0f * scale, axis[1], bladeOrigin );
			break;
		case SABER_CLAW:
			if ( blade >= 0 && blade <= 2 ) {
				VectorMA( bladeOrigin, 2.0f * scale, axis[0], bladeOrigin );
				VectorMA( bladeOrigin, 2.0f * scale, axis[2], bladeOrigin );
				if ( blade == 1 ) VectorMA( bladeOrigin, 2.0f * scale, axis[1], bladeOrigin );
				else if ( blade == 2 ) VectorMA( bladeOrigin, -2.0f * scale, axis[1], bladeOrigin );
			}
			break;
		case SABER_ARC:
			VectorSubtract( axis[1], axis[2], axis[1] );
			VectorNormalize( axis[1] );
			if ( blade == 0 ) {
				VectorMA( bladeOrigin, 8.0f * scale, axis[0], bladeOrigin );
				VectorScale( axis[0], 0.75f, axis[0] );
				VectorScale( axis[1], 0.25f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
			} else if ( blade == 1 ) {
				VectorScale( axis[0], 0.25f, axis[0] );
				VectorScale( axis[1], 0.75f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
			} else if ( blade == 2 ) {
				VectorMA( bladeOrigin, -8.0f * scale, axis[0], bladeOrigin );
				VectorScale( axis[0], -0.25f, axis[0] );
				VectorScale( axis[1], 0.75f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
			} else if ( blade == 3 ) {
				VectorMA( bladeOrigin, -16.0f * scale, axis[0], bladeOrigin );
				VectorScale( axis[0], -0.75f, axis[0] );
				VectorScale( axis[1], 0.25f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
			}
			break;
		case SABER_STAR:
			if ( blade == 1 ) {
				VectorScale( axis[0], 0.33f, axis[0] ); VectorScale( axis[2], 0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
			} else if ( blade == 2 ) {
				VectorScale( axis[0], -0.33f, axis[0] ); VectorScale( axis[2], 0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
			} else if ( blade == 3 ) {
				VectorScale( axis[0], -1.0f, axis[0] );
			} else if ( blade == 4 ) {
				VectorScale( axis[0], -0.33f, axis[0] ); VectorScale( axis[2], -0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
			} else if ( blade == 5 ) {
				VectorScale( axis[0], 0.33f, axis[0] ); VectorScale( axis[2], -0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
			}
			VectorMA( bladeOrigin, 8.0f * scale, axis[0], bladeOrigin );
			break;
		case SABER_TRIDENT:
			if ( blade == 0 ) VectorMA( bladeOrigin, 24.0f * scale, axis[0], bladeOrigin );
			else if ( blade == 1 ) {
				VectorMA( bladeOrigin, -6.0f * scale, axis[1], bladeOrigin );
				VectorMA( bladeOrigin, 24.0f * scale, axis[0], bladeOrigin );
			} else if ( blade == 2 ) {
				VectorMA( bladeOrigin, 6.0f * scale, axis[1], bladeOrigin );
				VectorMA( bladeOrigin, 24.0f * scale, axis[0], bladeOrigin );
			} else if ( blade == 3 ) {
				VectorMA( bladeOrigin, -32.0f * scale, axis[0], bladeOrigin );
				VectorScale( axis[0], -1.0f, axis[0] );
			}
			break;
		default:
			break;
		}
	}

	VectorCopy( axis[0], bladeDir );
	return qtrue;
}

void CL_SaberDrawBlades( CGhoul2Info_v &ghoul2, int saberModel,
	const char *saberName, saber_colors_t color,
	const vec3_t angles, const vec3_t origin, float scale )
{
	if ( !saberName || !saberName[0] ) {
		return;
	}
	const saberType_t type = CL_SaberType( saberName );
	if ( type == SABER_SITH_SWORD ) {
		return;
	}
	const int blades = CL_SaberNumBlades( saberName );
	for ( int i = 0; i < blades; ++i ) {
		if ( !CL_SaberBladeShown( saberName, i ) ) {
			continue;
		}
		vec3_t bladeOrigin, bladeDir;
		if ( !Rml_SaberBladeAt( ghoul2, saberModel, saberName, type, i,
				angles, origin, scale, bladeOrigin, bladeDir ) ) {
			continue;
		}
		const float bladeLength = CL_SaberBladeLength( saberName, i );
		if ( bladeLength >= 0.5f ) {
			refEntity_t saber;
			memset( &saber, 0, sizeof( saber ) );
			saber.reType = RT_SABER;
			VectorCopy( bladeOrigin, saber.origin );
			VectorCopy( bladeDir, saber.axis[0] );
			saber.saberLength = bladeLength;
			saber.radius = CL_SaberBladeRadius( saberName, i );
			saber.skinNum = (int)color;
			saber.shaderTime = (float)( i + 1 ) * 1.37f;
			saber.shaderTexCoord[0] = 0.0f;
			re.AddRefEntityToScene( &saber );
		}
	}
}

void CL_RmlSabers_f( void )
{
	const int count = CL_SaberCount();
	for ( int i = 0; i < count; ++i ) {
		const char *name = CL_SaberName( i );
		const int blades = CL_SaberNumBlades( name );
		Com_Printf( "sabers: %s, model %s, type %i, %i blade(s), length %.1f, radius %.1f, shown %i\n",
			name,
			CL_SaberModel( name ),
			(int)CL_SaberType( name ),
			blades,
			CL_SaberBladeLength( name, 0 ),
			CL_SaberBladeRadius( name, 0 ),
			CL_SaberBladeShown( name, 0 ) ? 1 : 0 );
		for ( int blade = 1; blade < blades; ++blade ) {
			Com_Printf( "sabers: %s blade %i, length %.1f, radius %.1f, shown %i\n",
				name, blade + 1,
				CL_SaberBladeLength( name, blade ),
				CL_SaberBladeRadius( name, blade ),
				CL_SaberBladeShown( name, blade ) ? 1 : 0 );
		}
	}
	Com_Printf( "sabers: %i hilt(s) in %zu byte(s)\n", count, s_rmlSabers.TotalBytes() );
}

} // namespace

void CL_RmlSabersForget( void )
{
	s_rmlSabers.Clear();
	s_rmlSabersLoaded = false;
}

void CL_RmlInitSabers( void )
{
	Cmd_AddCommand( "sabers", CL_RmlSabers_f );
}

// STAT_HUD_SELECT was the thirteenth slot of sixteen, and nothing anywhere
// stopped the fourteenth from being the seventeenth. statIndex_t lives in
// src/core/statindex.h and MAX_STATS is a define in q_shared.h, so the
// two have never been in the same sentence; the array is written and read by
// index in msg.cpp, saved whole, and an index past the end would be a silent
// overrun of playerState_t rather than anything that fails to build.
//
// This is the first file that sees both, which is why it is here rather than
// beside either of them.
static_assert( STAT_HUD_SELECT < MAX_STATS,
	"statIndex_t has outgrown stats[MAX_STATS] in playerState_t" );
// Where every icon sits on its sheet, written by tools/iconsgen/icons.py in the
// same run that writes the style sheet RmlUi reads.
#include "client/cl_icons.h"

// The saved-game side of the server, which the client has always been allowed
// to ask: the old interface asked the same function through its own import
// table. Declared here rather than in a header because this is the only file
// outside that table that wants it.
// sComment must hold iSG_COMMENT_SIZE and sMapName iSG_MAPCMD_SIZE. Both are
// written in full, not up to a terminator.
extern int SG_GetSaveGameComment( const char *psPathlessBaseName, char *sComment,
	char *sMapName );

#ifdef DF3_RMLUI

// The system interface: time and messages, and nothing else.
//
// Rml::SystemInterface also offers clipboard, cursor and translation hooks.
// None is overridden here, because each of them is a decision about behaviour
// and this file is not the place to make one silently - the defaults do
// nothing, which is visible, and a hook that half works is not.
class Df3RmlSystemInterface : public Rml::SystemInterface
{
public:
	bool	countingParseErrors = false;
	int		parseErrorCount = 0;

	// SECONDS, and the engine's own clock rather than the platform's.
	//
	// RmlUi animates and times transitions off this. Taking it from the
	// platform would mean the interface kept moving while the engine was
	// stopped in a load or a breakpoint, which is exactly the difference
	// between an interface that pauses with the game and one that does not.
	double GetElapsedTime() override
	{
		// Use com_frameTime (updated once per frame by Com_EventLoop) instead of
		// Com_Microseconds() so RmlUi never pumps events or touches the journal
		// out-of-band during playback/recording (FND-91 / DET-03).
		return (double)com_frameTime * 1e-6;
	}

	bool LogMessage( Rml::Log::Type type, const Rml::String &message ) override
	{
		switch ( type )
		{
		case Rml::Log::LT_ALWAYS:
		case Rml::Log::LT_ERROR:
		case Rml::Log::LT_ASSERT:
			if ( countingParseErrors && ( type == Rml::Log::LT_ERROR || type == Rml::Log::LT_ASSERT ) ) {
				++parseErrorCount;
			}
			Com_Printf( S_COLOR_RED "RmlUi: %s\n", message.c_str() );
			break;
		case Rml::Log::LT_WARNING:
			Com_Printf( S_COLOR_YELLOW "RmlUi: %s\n", message.c_str() );
			break;
		default:
			Com_DPrintf( "RmlUi: %s\n", message.c_str() );
			break;
		}

		// False would abort the process on an assert. The engine has its own
		// idea of what is fatal and an interface library does not get to
		// overrule it.
		return true;
	}
};

static Df3RmlSystemInterface	rml_system;
static qboolean					rml_active = qfalse;

// The lever the bench pulls. Nothing in the game turns this on: it exists so
// that a lane can ask "did a document reach the frame" without a menu having
// been ported first, and so that the answer is a picture rather than a claim.
static cvar_t					*cl_rmlTest = nullptr;

// THE HEAD-UP DISPLAY, drawn here instead of in cgame.
//
// A cvar rather than a straight replacement, and only for as long as both
// exist: cgame reads it too and stands down when it is on, so exactly one
// display draws and exactly one reports the trace. The commit that deletes the
// old display deletes this with it.
static cvar_t					*cl_hud = nullptr;
static cvar_t					*cl_hudTrace = nullptr;

// The inspector panel, which is a tool rather than a test: off by default,
// turned on by whoever is looking at something.
static cvar_t					*cl_inspector = nullptr;

// A document to draw instead of the old menu, by name.
//
// This is the migration switch, not a test hook: for as long as both interfaces
// exist, "draw this screen the new way" has to be one thing somebody can say.
// It takes a path rather than a boolean because the screens arrive one at a
// time and each of them is a file.
cvar_t							*cl_rmlMenu = nullptr;

// Whether escape opens the new screens instead of the old ones.
//
// The other half of cl_rmlMenu, and a cvar for the same reason: for as long as
// both interfaces exist, "which one does the escape key reach" has to be one
// thing somebody can say. It goes away with the old menu, not before.
static qboolean					rml_test_shown = qfalse;
static Rml::ElementDocument		*rml_test_doc;

// Declared here and defined further down, beside the code that owns them.
// CL_RmlShutdown has to clear both and it is at the top of the file with the
// rest of the lifetime.
static Rml::Context				*rml_context;
static Rml::ElementDocument		*rml_inspector;

// The console, drawn as a document.
//
// THE POINT OF THIS is that there were two panels and two ways to open them. The
// console had its own text renderer, its own scrollback drawing and its own
// slide, written in 1996 and carried through every fork since; the settings
// panel was a document behind a cvar somebody had to know the name of. Reading a
// message and changing a setting were two different things to switch on, and one
// of them was `set cl_inspector 1`.
//
// They are one panel now and one key. The console's BEHAVIOUR did not move -
// the scrollback, the history, the completion and the notify lines are all still
// in cl_console.cpp, which is where they belong - only its drawing did.
//
// rml_console_tried is not a cache of the failure for tidiness. Without it a
// missing rml/console.rml is retried every frame, at a file open and a parse
// each, on the one install where the interface documents did not arrive - which
// is exactly the install that can least afford it and the one whose owner is
// already looking at a console to find out why.
static Rml::ElementDocument		*rml_console;
static qboolean					rml_console_tried;

// The connection screen, and the same not-a-cache rule as the console: an
// install with no base/rml gets the old one and one line saying so, rather
// than that line sixty times a second.
static Rml::ElementDocument		*rml_connect;
static qboolean					rml_connect_tried;

// How many rows of scrollback the panel shows.
//
// A number and not "as many as fit", because the panel's height is a percentage
// in a style sheet and the client cannot ask it how many rows that is without
// laying the document out first - which is the thing that has not happened yet
// when this runs. Overshooting is free: rows past the bottom are clipped by
// overflow: hidden, and the buffer stops handing them out at the wrap point
// anyway.
#define CON_RML_ROWS 40

// The console's two sizes, IN REAL PIXELS rather than in the units the document
// is laid out in.
//
// The document is 640x480 and drawn into the fitted frame, so a size written in
// the style sheet is a size in FRAME units, and the same number is a different
// number of pixels on every monitor. Twelve of them read as twelve on the bench
// at 1280x720 and as forty-eight on a 2560-wide screen, which is what a person
// saw and reasonably called four times too big.
//
// So both are worked out per frame from the resolution, and the style sheet
// says its own sizes in ems so that they follow.
#define CON_RML_TEXT_PIXELS 16
#define CON_RML_PANEL_PIXELS 300

// Which tab of the drawer is showing. A panel of a dozen rows was read at a
// glance; a panel meant to carry every setting this engine has is a wall unless
// it is divided, and the table already carries the division - one group name per
// row. So the tab strip is that column read the other way up, and adding a
// setting under a new heading adds a tab without anything here knowing.
static int						rml_console_tab;

// Set when the tab changed and cleared when the panel has been rebuilt.
//
// Rebuilding inside the click would be rebuilding the element tree from inside
// an event dispatched over that same tree, which is the shape that turns a
// click into a crash. The rebuild happens on the next frame instead, where
// nothing is walking anything.
static qboolean					rml_console_tabDirty;
static Rml::ElementDocument		*rml_menu;

// The screen that is fading out, and when it started. See CL_RmlMenu.
static Rml::ElementDocument		*rml_menu_closing;
static int64_t					rml_menu_closing_at;
static char						rml_menu_closing_name[MAX_QPATH];
static char						rml_menu_name[MAX_QPATH];
static char						rml_menu_failed[MAX_QPATH];
static qboolean					rml_menu_options;

// Deferred DOM rebuild mask for clicks dispatched inside Df3OptionListener::ProcessEvent
// so SetInnerRML never destroys the event target mid-dispatch (UI-98).
enum {
	RML_DIRTY_CHARACTER	= ( 1u << 0 ),
	RML_DIRTY_FORCE		= ( 1u << 1 ),
	RML_DIRTY_MOVES		= ( 1u << 2 ),
	RML_DIRTY_DATAPAD	= ( 1u << 3 ),
	RML_DIRTY_BINDS		= ( 1u << 4 ),
};
static qboolean					rml_inEvent;
static unsigned					rml_menu_dirty;
static char						rml_menu_focusAfter[MAX_QPATH];

// The rows of the screen that is up, in document order, and which one the
// keyboard is on.
//
// Stored dynamically rather than capped at 64 so JA Controls (67 rows) and
// large save lists never drop trailing rows or Back (UI-98).
static std::vector<std::string>	rml_rows;
static int						rml_menu_row = -1;

// Where escape goes back to.
//
// cl_rmlMenu stays the one answer to "which screen is up" - this is only the
// history behind it, and it is written ONLY by the two functions that navigate.
// A screen named from the console clears it, because a person who typed a
// document name did not arrive from anywhere and "back" would be a lie.
#define MAX_MENU_DEPTH 8
static char						rml_menu_back[MAX_MENU_DEPTH][MAX_QPATH];
static int						rml_menu_depth;
static qboolean					rml_menu_navigating;

// THE DESIGN BOX AND THE SPACE, which are two different things, and telling
// them apart is the whole of why this interface stopped being pillarboxed.
//
// The SPACE is where the drawing lands: SPACE2D_SCREEN, the shape of the
// window, as many units across as the window is wide and as many down as it is
// tall, both divided by r_uiScale. It is never 640x480 except by coincidence,
// and on 21:9 it is not close.
//
// The DESIGN BOX is what a document is written against, and it is 480 UNITS
// TALL - the same 480 the rest of this engine's 2D has always been, which is
// why every number already in every document keeps meaning what it meant. The
// context's density-independent ratio maps those units onto the space, so a
// screen written once is the same size in the same place on every monitor, and
// r_uiScale magnifies it without a document knowing there is such a thing -
// because r_uiScale changes the space, and the ratio follows.
//
// The box's WIDTH is not written down here. It is sixteen ninths of the height,
// in the style sheet, in vh - see div#stage in df3.rcss. Putting it here as
// well would be the same number in two places.
//
// What the two together buy is the thing the old arrangement could not do: the
// BACKDROP is the space and the CONTENT is the box. A document's body reaches
// the edge of the monitor while its rows stay in a 16:9 rectangle in the
// middle. The old way fitted the whole interface, backdrop included, into a 4:3
// picture with black bars beside it - which on a wide screen is a quarter of
// the monitor spent on nothing, backdrop included.
#define RML_DESIGN_H	( (float)SCREEN_HEIGHT )

static float					rml_spaceW;
static float					rml_spaceH;

// The cursor, in the same space the document is laid out in.
//
// Kept here rather than taken from the menu system's, because the menu's
// belongs to the menu: it moves when the menu is up and stops when it is not,
// and the panel is meant to be usable in the middle of a map with no menu
// anywhere.
//
// Started at zero rather than at a middle worked out here: the space is not
// known until the renderer is up, and CL_RmlSpace centres it the first time it
// is asked.
static float					rml_cursorX;
static float					rml_cursorY;

// How long a screen takes to arrive and to leave, in milliseconds.
//
// ONE number, set from here on the document rather than written in the style
// sheet, and that is deliberate. The client has to know the duration anyway -
// it decides when the faded-out document is destroyed - and a duration written
// in both places is a pair that disagrees the first time one of them moves:
// short in the client and the screen is cut off mid-fade, long and a frame is
// spent on a document at zero opacity.
//
// A cvar rather than a constant for the same reason r_speeds is: the effect is
// a few frames long and a check that has to catch it mid-flight cannot be
// written against a fixed hundred and twenty milliseconds on a machine whose
// frame time is unknown. The bench turns it up.
static cvar_t					*cl_rmlFade;

static int CL_RmlFadeMs( void )
{
	if ( !cl_rmlFade || cl_rmlFade->integer < 0 ) {
		return 0;
	}

	return ( cl_rmlFade->integer > 5000 ) ? 5000 : cl_rmlFade->integer;
}

// Written by the two files beside this one. Declared here rather than in a
// header because nothing outside this trio has any business holding either.
Rml::RenderInterface *CL_RmlRenderInterface( void );
Rml::FontEngineInterface *CL_RmlFontEngine( void );
Rml::FileInterface *CL_RmlFileInterface( void );

static void CL_RmlClick_f( void );
static void CL_RmlDrag_f( void );
static void CL_RmlKey_f( void );

/*
=================
CL_RmlSpace

Read the size of the space the interface is drawn in, and follow it.

Called once a frame before anything is laid out, because all three things that
change it happen without asking us: the window is resized, the renderer is
restarted, and r_uiScale is turned. The context has to be told, or a document
keeps the layout it had at the old size and the cursor keeps hitting elements
that have moved - which is the shape the old code could not have, because it was
pinned to 640x480 and therefore never wrong and never right either.

The dp ratio is set again with the dimensions rather than once at creation, for
the same reason: it is derived from the height, and the height moves.

False means there is nothing to draw into yet. That is the state before the
first frame and after a renderer is torn down, and it is not an error.
=================
*/
static qboolean CL_RmlSpace( void )
{
	float w = 0.0f, h = 0.0f;

	if ( !re.Get2DSpace ) {
		return qfalse;
	}

	re.Get2DSpace( &w, &h );

	if ( w < 1.0f || h < 1.0f ) {
		return qfalse;
	}

	if ( w == rml_spaceW && h == rml_spaceH ) {
		return qtrue;
	}

	// The pointer, kept where it was in PROPORTION rather than in units. A
	// cursor left at unit 800 when the space narrows to 640 is off the screen,
	// and one clamped to the edge has silently moved somewhere the person did
	// not put it. Centred the first time, when there is no old space to be a
	// fraction of.
	if ( rml_spaceW > 0.0f && rml_spaceH > 0.0f ) {
		rml_cursorX *= w / rml_spaceW;
		rml_cursorY *= h / rml_spaceH;
	} else {
		rml_cursorX = w * 0.5f;
		rml_cursorY = h * 0.5f;
	}

	rml_spaceW = w;
	rml_spaceH = h;

	if ( rml_context ) {
		rml_context->SetDimensions( Rml::Vector2i( (int)w, (int)h ) );
		rml_context->SetDensityIndependentPixelRatio( h / RML_DESIGN_H );
	}

	// SAID OUT LOUD, every time it changes, and the width is the whole point of
	// saying it: a context 640 wide would mean the interface is being laid out
	// in a 4:3 picture again, and the difference between that and this is
	// invisible in a screenshot of a menu that happens to be narrow.
	//
	// It is also what a bench check reads instead of assuming 640 - which is
	// what it did, and what made a full-width console panel look like a drawer
	// that had overshot the screen.
	Com_Printf( "RmlUi: context %ix%i, window %ix%i\n",
		(int)w, (int)h, cls.glconfig.vidWidth, cls.glconfig.vidHeight );

	return qtrue;
}

// The custom elements, registered after Rml::Initialise. Declared here and
// defined beside the elements themselves, further down.
static void CL_RmlRegisterElements( void );
static void CL_RmlRect_f( void );
static void CL_RmlPoint_f( void );
static void CL_RmlText_f( void );
static void CL_RmlStyle_f( void );

// Defined next to the last of the documents it forgets; see there.
static void CL_RmlForgetLaterDocuments( void );

void CL_RmlInit( void )
{
	if ( rml_active )
		return;

	cl_rmlTest = Cvar_Get( "cl_rmlTest", "0", CVAR_TEMP,
		"draw a built-in RmlUi document over the frame; for the bench" );
	// ON BY DEFAULT NOW, AND ARCHIVED, because there is no longer a second
	// display for it to choose between: cgame draws none. What it means has
	// changed with that - it used to say "here rather than in cgame" and now
	// says "draw it at all", which is the job cg_drawHUD used to do for the
	// half of itself that was the display. A person who wants a clean frame
	// for a screenshot sets it to 0 and gets one.
	cl_hud = Cvar_Get( "cl_hud", "1", CVAR_ARCHIVE,
		"draw the head-up display" );

	// AND THE TRACE HAS A LEVER, WHICH IT DID NOT WHEN IT ARRIVED.
	//
	// cgame's version was behind cg_hudTrace from the day it was written; the
	// client's copy was not, and printed a line on every change in every
	// build. Nobody noticed because it only prints when a number moves and the
	// bench wanted the lines - which is exactly how a debug print ships.
	cl_hudTrace = Cvar_Get( "cl_hudTrace", "0", CVAR_TEMP,
		"print one line whenever the head-up display's numbers change" );
	cl_inspector = Cvar_Get( "cl_inspector", "0", CVAR_TEMP,
		"renderer inspector panel: 0 off, 1 shown, 2 shown and taking the mouse" );

	cl_rmlMenu = Cvar_Get( "cl_rmlMenu", "", CVAR_TEMP,
		"an RML document to draw instead of the old menu, by path" );
	// cl_rmlEscape was here: the switch that decided which of the two
	// interfaces escape opened. It defaulted to off, because the old one was
	// what shipped, and every screen moved across was compared by turning it on
	// and looking at both. There is one interface now, so there is nothing to
	// choose between and the switch would be a way to turn the menu OFF - which
	// is not a setting anybody wants.
	cl_rmlFade = Cvar_Get( "cl_rmlFade", "120", CVAR_ARCHIVE,
		"milliseconds a menu screen takes to fade in and out; 0 for none" );

	Cmd_AddCommand( "inspector_click", CL_RmlClick_f );
	Cmd_AddCommand( "inspector_key", CL_RmlKey_f );
	Cmd_AddCommand( "inspector_drag", CL_RmlDrag_f );
	Cmd_AddCommand( "inspector_rect", CL_RmlRect_f );
	Cmd_AddCommand( "inspector_point", CL_RmlPoint_f );
	Cmd_AddCommand( "inspector_text", CL_RmlText_f );
	Cmd_AddCommand( "inspector_style", CL_RmlStyle_f );

	Rml::SetSystemInterface( &rml_system );
	Rml::SetFileInterface( CL_RmlFileInterface() );
	Rml::SetRenderInterface( CL_RmlRenderInterface() );
	Rml::SetFontEngineInterface( CL_RmlFontEngine() );

	if ( !Rml::Initialise() )
	{
		Com_Printf( S_COLOR_RED "RmlUi: Initialise() failed\n" );
		return;
	}

	CL_RmlRegisterElements();

	rml_active = qtrue;

	// The version, from the library rather than from a constant here. A number
	// written down in two places is a number that disagrees with itself the
	// first time one of them moves.
	Com_Printf( "RmlUi: %s initialised, drawing through the engine's own fonts\n",
		Rml::GetVersion().c_str() );
}

void CL_RmlShutdown( void )
{
	if ( !rml_active )
		return;

	Cmd_RemoveCommand( "inspector_click" );
	Cmd_RemoveCommand( "inspector_key" );
	Cmd_RemoveCommand( "inspector_drag" );
	Cmd_RemoveCommand( "inspector_rect" );
	Cmd_RemoveCommand( "inspector_point" );
	Cmd_RemoveCommand( "inspector_text" );
	Cmd_RemoveCommand( "inspector_style" );

	rml_active = qfalse;
	if ( rml_context ) {
		Rml::RemoveContext( rml_context->GetName() );
		rml_context = nullptr;
	}
	rml_inspector = nullptr;
	rml_test_doc = nullptr;
	rml_test_shown = qfalse;
	rml_console = nullptr;
	rml_console_tried = qfalse;
	rml_connect = nullptr;
	rml_connect_tried = qfalse;
	rml_menu = nullptr;
	rml_menu_closing = nullptr;
	rml_menu_name[0] = '\0';
	rml_menu_failed[0] = '\0';
	rml_menu_dirty = 0;
	rml_menu_focusAfter[0] = '\0';
	rml_rows.clear();
	rml_menu_row = -1;
	CL_RmlForgetLaterDocuments();
	Rml::Shutdown();

	// The interface outlives Shutdown deliberately: it is a file static, and
	// RmlUi keeps the pointer it was given until something replaces it. An
	// interface owned by whatever is being torn down is the shape that cost
	// three crashes on the Hunk_Clear window.
	Com_Printf( "RmlUi: shut down\n" );
}

qboolean CL_RmlActive( void )
{
	return rml_active;
}

/*
=================
CL_RmlFrame

One context, drawn at the virtual screen's size.

The document is built from a string rather than read from a file, and it is
here rather than in base/ because what it proves is the PATH: that a context
updates, that the font engine lays a line of text out, that the render
interface's meshes reach the frame. An asset would prove the same thing plus
the file system, and would also be the thing somebody deleted.
=================
*/

// Two boxes and a line of text. The colours are chosen to be findable rather
// than pretty: nothing else on the bench frame is either of them.
static const char *rml_test_document =
	"<rml><head><style>"
	"body { font-family: franklin_medium; font-size: 24px; color: #33ccff; }"
	"div#a { position: absolute; left: 40px; top: 40px; width: 120px; height: 60px;"
	" background-color: #ff00ff; }"
	"div#b { position: absolute; left: 40px; top: 120px; width: 200px; height: 40px;"
	" background-color: #00ff66; }"
	"</style></head><body>"
	"<div id=\"a\"></div><div id=\"b\">DF3</div>"
	"</body></rml>";

// The inspector panel, and now the settings screen, are the same list of
// settings drawn two ways. The list is in cl_options.cpp; what is here is the
// drawing, the clicking and the reading back.
//
// The panel keeps RAW VALUES and the screen shows NAMES, which is not an
// inconsistency: "shadow filter 4" is what somebody debugging a shadow map
// wants to see, and "shadows on" is what somebody changing a setting wants.
// One table, two presentations, and the difference is one call.

static void CL_RmlEscape( const char *in, Rml::String &out )
{
	df3::rml_escape_append( in, out );
}

static Rml::String CL_RmlEsc( const char *in )
{
	return df3::rml_escape( in );
}

static void CL_RmlSetText( Rml::ElementDocument *doc, const char *id, const char *text )
{
	Rml::Element *element = doc->GetElementById( id );

	if ( element ) {
		element->SetInnerRML( CL_RmlEsc( text ) );
	}
}

// What a row does, whether it was clicked or Enter was pressed on it.
//
// One function for both, because "what this row means" is a property of the row
// and not of how it was reached. Two copies of this list is how a screen ends up
// doing one thing to the mouse and another to the keyboard.
static qboolean CL_RmlActivate( const char *id );
static void CL_RmlFocusById( const char *id );
static void CL_RmlFlushDirty( void );

static void CL_RmlCollectRow( Rml::Element *element )
{
	if ( !element ) {
		return;
	}

	const Rml::String id = element->GetId();

	if ( !id.empty() && element->IsClassSet( "opt" ) ) {
		rml_rows.push_back( id );
	}

	for ( int i = 0; i < element->GetNumChildren(); i++ ) {
		CL_RmlCollectRow( element->GetChild( i ) );
	}
}

static void CL_RmlCollectRows( Rml::ElementDocument *doc )
{
	rml_rows.clear();
	rml_menu_row = -1;

	CL_RmlCollectRow( doc );
}

// Forward, remembering where from.
//
// A stack rather than one previous screen: menus nest - settings has controls
// under it, and load has a confirmation - and one slot would send escape from
// three levels down to the top in one step, silently.
/*
=================
CL_RmlDocumentFor

The document for THIS game, falling back to the one both games share.

    rml/outcast/main.rml     if the file is there and this is Outcast
    rml/main.rml             otherwise

One binary runs two games whose menus do not look alike, and there are only two
ways to arrange that: branch inside every document, or let the file name carry
the answer. The file name is better for the reason the whole RmlUi move is
better - what a screen looks like stops being code - and it is better for a
second reason that matters more here: a screen the two games SHARE stays one
file. Most of them will.

Falls back rather than requiring both. A per-game copy exists where the two
games disagree and nowhere else, so adding one is adding a file and removing one
is removing a file.

The prefix is a game name and not "jk2"/"jka", because com_game already spells it
"outcast" and "academy" and a second spelling of the same fact is a second thing
to get wrong.
=================
*/
static const char *CL_RmlDocumentFor( const char *document )
{
	// FMT-10: per-game RML documents live in data/<id>/rml/<name>.rml and
	// shadow platform defaults in assets/rml/<name>.rml by VFS layer order.
	// No game-name branching is needed here.
	return document;
}


/*
=================
CL_RmlPruneDoors

Take out the rows that lead nowhere.

A row whose id is "goto_<name>" opens rml/<name>.rml, and whether that file
exists depends on the game: the pause screen is one document shared by both, and
a screen only one of them has would be a door in the other's wall. Clicking it
does nothing at all - the setting is written, no document loads, and the menu
sits there - which is the least explicable way for a menu to be wrong.

Done by REMOVING the row rather than by branching in the document, for the same
reason the per-game file names exist: what a screen offers should follow from
what is on the disk. Add the file and the row appears; there is nothing to keep
in step.

Runs once when a document opens, so a row costs one file lookup on a screen
change and nothing per frame.
=================
*/
static void CL_RmlPruneDoors( Rml::Element *element )
{
	if ( !element ) {
		return;
	}

	// Children first and BACKWARDS, because removing one moves the rest. The
	// forwards version skipped every second dead row, which on a screen with
	// two of them in a row looks like the rule half working.
	for ( int i = (int)element->GetNumChildren() - 1; i >= 0; i-- ) {
		CL_RmlPruneDoors( element->GetChild( i ) );
	}

	const Rml::String id = element->GetId();

	if ( id == "goto_games" ) {
		df3DiscoveredGame_t probe[2];
		if ( Com_ListDiscoveredGames( probe, 2 ) > 1 ) {
			return;
		}
		Rml::Element *parent = element->GetParentNode();
		if ( parent ) {
			parent->RemoveChild( element );
		}
		return;
	}

	if ( id.compare( 0, 5, "goto_" ) != 0 ) {
		return;
	}

	const Rml::String want = "rml/" + id.substr( 5 ) + ".rml";

	// Both places, in the order the loader tries them.
	if ( FS_ReadFile( CL_RmlDocumentFor( want.c_str() ), nullptr ) > 0 ) {
		return;
	}

	Com_Printf( "RmlUi: %s leads to %s, which is not there - the row is "
		"taken out\n", id.c_str(), want.c_str() );

	Rml::Element *parent = element->GetParentNode();

	if ( parent ) {
		parent->RemoveChild( element );
	}
}

static void CL_RmlGoto( const char *document )
{
	if ( rml_menu_depth < MAX_MENU_DEPTH ) {
		Q_strncpyz( rml_menu_back[rml_menu_depth], cl_rmlMenu->string,
			sizeof( rml_menu_back[0] ) );
		rml_menu_depth++;
	} else {
		// Full. The screen still opens - refusing to navigate because a
		// history is full would be a worse answer than forgetting the oldest
		// step - but it says so, because a back button that stops going all
		// the way back is otherwise a mystery.
		Com_Printf( "RmlUi: menu history is %i deep, dropping the oldest step\n",
			MAX_MENU_DEPTH );

		memmove( rml_menu_back[0], rml_menu_back[1],
			sizeof( rml_menu_back[0] ) * ( MAX_MENU_DEPTH - 1 ) );
		Q_strncpyz( rml_menu_back[MAX_MENU_DEPTH - 1], cl_rmlMenu->string,
			sizeof( rml_menu_back[0] ) );
	}

	rml_menu_navigating = qtrue;
	Cvar_Set( "cl_rmlMenu", document );
}

// Back one, or out.
//
// Out is the empty string, which is the same thing the console would set: the
// interface has exactly one way to say "no screen", and a second one would be a
// second thing to keep in step.
static void CL_RmlBack( void )
{
	const char *to = "";

	if ( rml_menu_depth > 0 ) {
		rml_menu_depth--;
		to = rml_menu_back[rml_menu_depth];
	}

	rml_menu_navigating = qtrue;
	Cvar_Set( "cl_rmlMenu", to );
}

// One click, on whatever was under the pointer.
//
// The listener is on the DOCUMENT rather than one per row: clicks bubble, the
// element that was hit carries its own id, and a listener per row would be
// fourteen objects whose lifetime has to match fourteen elements. One instance
// serves every document for the same reason - it holds nothing.
static const uiOption_t *CL_RmlOptionFor( const char *cvar );

class Df3OptionListener : public Rml::EventListener
{
public:
	void ProcessEvent( Rml::Event &event ) override
	{
		Rml::Element *element = event.GetTargetElement();

		if ( event.GetId() == Rml::EventId::Change ) {
			while ( element ) {
				const Rml::String id = element->GetId();
				if ( !strncmp( id.c_str(), "sel_", 4 ) ) {
					auto *sel = dynamic_cast<Rml::ElementFormControlSelect *>( element );
					const uiOption_t *opt = CL_RmlOptionFor( id.c_str() + 4 );
					if ( sel && opt && !UI_OptionLocked( opt ) ) {
						const int idx = sel->GetSelection();
						if ( idx >= 0 && idx != UI_OptionValueIndex( opt ) ) {
							UI_OptionSetIndex( opt, idx );
						}
					}
					return;
				}
				element = element->GetParentNode();
			}
			return;
		}

		Rml::String	deepest;

		// UP UNTIL SOMETHING ANSWERS, not up until something has an id.
		//
		// The walk used to stop at the first element with an id, on the
		// reasoning that the row is the thing with the id. It is - and so are
		// the spans inside it, because they need ids for the client to write
		// values into them. So a click that landed on the number, or on the
		// key a controls row shows, hit an id nothing was bound to and stopped
		// there. It did nothing at all, silently, on the element a person was
		// most likely to be aiming at.
		//
		// Twice in one day, on two different screens, which is what turned it
		// from a case to add into a rule to change: an id inside a row is a
		// handle for the client, not a claim on the click.
		while ( element ) {
			const Rml::String id = element->GetId();

			if ( !id.empty() ) {
				if ( deepest.empty() ) {
					deepest = id;
				}

				// ONE FOCUS, shared by the pointer and the keyboard.
				//
				// Clicking a row used to leave the keyboard where it was, so
				// the next arrow press started somewhere the person was not
				// looking. Two cursors on one screen is the defect; which of
				// them moved last is not a distinction anybody makes.
				//
				// Rows only, and this does nothing for an id that is not one -
				// focusing a span inside a row would take the focus off the row
				// it belongs to.
				CL_RmlFocusById( id.c_str() );

				rml_inEvent = qtrue;
				const qboolean handled = CL_RmlActivate( id.c_str() );
				rml_inEvent = qfalse;
				if ( handled ) {
					return;
				}
			}

			element = element->GetParentNode();
		}

		// SAID WHEN NOTHING ANSWERS, and that silence was worth a session on
		// its own: a click nothing is bound to looks identical to a click that
		// missed, to a listener that is not attached, and to a setting that
		// refused to move.
		if ( !deepest.empty() ) {
			Com_Printf( "RmlUi: nothing is bound to \"%s\"\n", deepest.c_str() );
		}
	}
};

static Df3OptionListener rml_listener;

/*
=================
A model inside a document.

RmlUi draws rectangles and text; a lightsaber hilt turning in a menu is neither,
and it is the one thing in this whole migration that the library cannot be asked
to do. So it is an element of our own: RmlUi lays it out like any other box and
calls OnRender when it is that box's turn, and what happens then is a scene.

TWO KINDS OF MODEL, because the screens that are left need the second one. A
path ending in .glm is a Ghoul2 model - a skeleton, a mesh bound to it, and a
skin file that says which material each surface wears - and every remaining
screen (the character, the sabre) is one of those. Anything else is a plain
model with a handle.

The difference costs more than a branch. A Ghoul2 model HAS NO BOUNDS: the
renderer cannot answer how big it is, because how big it is depends on the pose
it is in. The old interface solved that by having the menu file state them and
falling back to a man-sized box; so does this, and the box is the same one.

OnRender runs after the element's own background and border and BEFORE its
children, which is the right order here - a name or a number written over the
model belongs on top of it.

The viewport is in WINDOW pixels, not in the 640x480 the document is laid out
in, and the fitted frame's offset has to be added. Getting that wrong does not
look like a bug in this element: on a wide screen the model simply appears
somewhere else, and the natural suspicion is the layout.
=================
*/
class Df3ModelElement : public Rml::Element
{
public:
	Df3ModelElement( const Rml::String &tag ) : Rml::Element( tag ) {}

	// The renderer is still there when this runs. RmlUi's contexts are removed
	// in CL_RmlRendererLost before CL_ShutdownRef, and Rml::Shutdown happens in
	// CL_RmlShutdown before it too - so a Ghoul2 instance released here is
	// released into a renderer that still owns it. That ordering is the whole
	// reason this destructor is allowed to exist.
	~Df3ModelElement() override
	{
		Release();
	}

	/*
	=================
	TURNED BY DRAGGING, and the model is turned rather than the camera.

	The angle is kept HERE rather than written back into the attribute. An
	attribute is what the document said, and a document that got rewritten
	every frame a mouse moved would be a document nobody could read to find
	out what the screen was set up to show. So the attribute stays the
	starting angle and this is how far the person has turned it from there.

	Around the upright axis only. A preview turned about a horizontal one goes
	over on its side, and the camera here stands back by a distance worked out
	from the bounds of a model that is standing up - so a model laid flat
	reaches past its own element. Turning a character round to look at its
	back is the thing people actually want, and it is the free one.

	The drag events arrive only if the RCSS says "drag: drag" on the element;
	without it RmlUi treats a press inside as a click and nothing else. That is
	a property of the document, so a screen that does not want its preview
	turned simply does not say it.
	=================
	*/
	void ProcessDefaultAction( Rml::Event &event ) override
	{
		Rml::Element::ProcessDefaultAction( event );

		if ( event == Rml::EventId::Dragstart ) {
			dragX = event.GetParameter< float >( "mouse_x", 0.0f );
			dragFrom = turned;
			return;
		}

		if ( event != Rml::EventId::Drag ) {
			return;
		}

		const float x = event.GetParameter< float >( "mouse_x", 0.0f );

		// A DEGREE PER PIXEL of the document, which is not an arbitrary
		// constant: the document is 640 wide, so dragging across the whole of
		// it turns the model most of the way round and dragging across a
		// preview a fifth that wide still turns it far enough to see the side.
		// A rate tied to the element's own width would turn a small preview
		// faster than a large one for the same hand movement.
		turned = dragFrom + ( x - dragX );

		// Kept in one turn so the number stays readable to anything that
		// prints it, and because a value that grows without bound is a value
		// that eventually loses precision where it matters.
		while ( turned >= 360.0f ) {
			turned -= 360.0f;
		}

		while ( turned < 0.0f ) {
			turned += 360.0f;
		}
	}

	void OnRender() override
	{
		Rml::String name = GetAttribute<Rml::String>( "model", "" );
		const Rml::String skinName = GetAttribute<Rml::String>( "skin", "" );

		// THE HILT, and it can be the whole model or a thing in a hand.
		//
		// A screen that shows a sabre on its own says saber= and nothing else,
		// and the hilt becomes the model. A screen that shows a person holding
		// one says both, and the hilt is a SECOND skeleton bolted to the first
		// - which is the arrangement the whole character screen wants: one
		// preview, and every choice on the screen visible in it.
		const Rml::String saberName = GetAttribute<Rml::String>( "saber", "" );
		const Rml::String bladeName = GetAttribute<Rml::String>( "blade", "" );
		const Rml::String animName = GetAttribute<Rml::String>( "anim", "" );

		if ( name.empty() && !saberName.empty() ) {
			name = CL_SaberModel( saberName.c_str() );
		}

		if ( name.empty() ) {
			return;
		}

		// REBUILT WHEN EITHER STRING CHANGES, not once. A screen that offers a
		// choice of model or of skin changes the attribute and expects the next
		// frame to show it, and a cached instance keyed on nothing would show
		// the first thing the document ever said.
		if ( model != name || skin != skinName || saber != saberName ) {
			Release();

			model = name;
			skin = skinName;
			saber = saberName;
			anim.clear();	// a new skeleton has no animation on it yet

			if ( IsGhoul2( name ) ) {
				re.G2API_InitGhoul2Model( ghoul2, name.c_str(), 0, 0, 0, 0, 0 );
				g2valid = re.G2API_HaveWeGhoul2Models( ghoul2 );

				if ( g2valid && !skin.empty() ) {
					skinHandle = re.RegisterSkin( skin.c_str() );

					// The skin goes on the INSTANCE as well as on the entity
					// below, and only the entity's is proven here: removing
					// this call changes nothing the lane can see, removing the
					// entity's turns every model back to the material baked
					// into it. The two do different jobs - this one switches
					// surfaces on and off, the entity's chooses materials - and
					// the fixture's model has ONE surface that is always on, so
					// there is nothing here for a skin to hide. Kept because the
					// old interface makes both calls and real player skins do
					// hide surfaces; recorded as a blind spot rather than left
					// looking checked.
					re.G2API_SetSkin( &ghoul2[0], 0, skinHandle );
				}

				// A SECOND SKELETON IN THE FIRST ONE'S HAND.
				//
				// Only when the hilt is not already the model: saber= with no
				// model= made the hilt the model above, and bolting it to
				// itself is not a thing. Otherwise the hilt is loaded as its
				// own instance and attached to the character's *r_hand bolt,
				// which is how the old interface did it and the only way a
				// blade can be drawn from a moving hand at all - a bolt is a
				// position relative to whatever carries it.
				//
				// The hilt's own skin is set from the .sab rather than from the
				// document, because it is a property of the hilt: a screen that
				// had to name it would be a screen that could name the wrong
				// one.
				if ( g2valid && !saber.empty()
						&& Q_stricmp( name.c_str(),
							CL_SaberModel( saber.c_str() ) ) == 0 ) {
					// The hilt IS the model. Instance zero, nothing to attach.
					saberModel = 0;
				} else if ( g2valid && !saber.empty() ) {
					const char *hilt = CL_SaberModel( saber.c_str() );

					if ( hilt[0] ) {
						saberModel = re.G2API_InitGhoul2Model( ghoul2, hilt,
							0, 0, 0, 0, 0 );

						if ( saberModel > 0 ) {
							const char *hiltSkin = CL_SaberSkin( saber.c_str() );

							if ( hiltSkin[0] ) {
								re.G2API_SetSkin( &ghoul2[saberModel], 0,
									re.RegisterSkin( hiltSkin ) );
							}

							// WHERE IT HANGS, and the document says.
							//
							// "*r_hand" is a SURFACE on the shipped player
							// models, and a bolt named with a leading star is
							// looked for among surfaces first and among bones
							// second. A model built without that surface - any
							// model that is not one of theirs - has to name a
							// bone instead, so the name is an attribute with
							// the shipped one as its default rather than a
							// constant that quietly means "their models only".
							const Rml::String boltName =
								GetAttribute<Rml::String>( "bolt", "*r_hand" );
							const int bolt = re.G2API_AddBolt( &ghoul2[0],
								boltName.c_str() );

							if ( bolt < 0 ) {
								Com_Printf( S_COLOR_YELLOW "RmlUi: %s has no "
									"bolt called %s, so the hilt is not in its "
									"hand\n", name.c_str(), boltName.c_str() );
							} else {
								re.G2API_AttachG2Model( &ghoul2[saberModel],
									&ghoul2[0], bolt, 0 );
							}
						} else {
							// SAID, because a hilt that does not load leaves a
							// character standing empty-handed and that looks
							// exactly like a screen that was never asked to
							// show one.
							Com_Printf( S_COLOR_YELLOW "RmlUi: the hilt %s "
								"(%s) did not load\n", saber.c_str(), hilt );
							saberModel = -1;
						}
					}
				}
			} else {
				handle = re.RegisterModel( name.c_str() );
			}
		}

		if ( !handle && !g2valid ) {
			return;
		}

		const Rml::Vector2f pos = GetAbsoluteOffset( Rml::BoxArea::Border );
		const Rml::Vector2f size = GetBox().GetSize( Rml::BoxArea::Border );

		if ( size.x < 1.0f || size.y < 1.0f ) {
			return;
		}

		// The element's box, in window pixels.
		//
		// This used to work out a 4:3 rectangle centred in the window and place
		// the model inside it, because that is where the interface was drawn.
		// The interface is drawn in the window now - SPACE2D_SCREEN - so the
		// mapping is a scale and no offset, and the two numbers it scales by
		// come from the renderer rather than from a copy of its arithmetic.
		//
		// A refdef is in real pixels whatever space the 2D around it is in,
		// which is why this conversion exists at all.
		const float vidW = (float)cls.glconfig.vidWidth;
		const float vidH = (float)cls.glconfig.vidHeight;

		if ( rml_spaceW < 1.0f || rml_spaceH < 1.0f ) {
			return;
		}

		const float sx = vidW / rml_spaceW;
		const float sy = vidH / rml_spaceH;

		refdef_t refdef;

		memset( &refdef, 0, sizeof( refdef ) );
		refdef.rdflags = RDF_NOWORLDMODEL;
		AxisClear( refdef.viewaxis );

		refdef.x = (int)( pos.x * sx );
		refdef.y = (int)( pos.y * sy );
		refdef.width = (int)( size.x * sx );
		refdef.height = (int)( size.y * sy );
		refdef.fov_x = 45;
		refdef.fov_y = 45;
		refdef.time = DF3_UsToMs( cls.realtime );

		// A MAN-SIZED BOX when nobody can be asked.
		//
		// The renderer knows how big a plain model is because it is one shape.
		// A Ghoul2 model is a skeleton and its size is a property of the pose,
		// so there is nothing to ask - the old interface took the numbers from
		// the menu file and fell back to a man when the file said nothing, and
		// this does the same with a "bounds" attribute. The camera distance is
		// worked out from them, so a model whose box is wrong is not misplaced,
		// it is the wrong SIZE: a wristwatch drawn as a man is a speck in the
		// top of its own element, which is exactly what the fixture's flat quad
		// looked like before this attribute existed.
		vec3_t mins, maxs;

		if ( g2valid ) {
			VectorSet( mins, -16.0f, -16.0f, -24.0f );
			VectorSet( maxs, 16.0f, 16.0f, 32.0f );

			const Rml::String box = GetAttribute<Rml::String>( "bounds", "" );

			if ( !box.empty() ) {
				float b[6];

				if ( sscanf( box.c_str(), "%f %f %f %f %f %f",
						&b[0], &b[1], &b[2], &b[3], &b[4], &b[5] ) == 6 ) {
					VectorSet( mins, b[0], b[1], b[2] );
					VectorSet( maxs, b[3], b[4], b[5] );
				}
			}
		} else {
			re.ModelBounds( handle, mins, maxs );
		}

		refEntity_t ent;

		memset( &ent, 0, sizeof( ent ) );

		if ( g2valid ) {
			ent.ghoul2 = &ghoul2;
			// UI-58: ghoul2[0].mSkin (and ghoul2[saberModel].mSkin when present)
			// already holds the per-instance renderer skin handle from G2API_SetSkin.
			// Leaving ent.customSkin at 0 avoids bleeding the character's skin onto
			// an attached saber hilt that has no custom skin of its own.

			// A radius the renderer cannot work out for itself, for the same
			// reason as the bounds. Zero means culled.
			ent.radius = 1000.0f;
		} else {
			ent.hModel = handle;
		}

		// The same two flags the old interface used, and no light in the scene.
		// A view with RDF_NOWORLDMODEL has no light grid to sample, so the
		// renderer falls back to fixed constants for the entity - and an
		// entity lit from a point of its own instead is lit by nothing at all.
		// Measured: the first version of this drew a model that was there,
		// registered, and black on a nearly black background.
		ent.renderfx = RF_LIGHTING_ORIGIN | RF_NOSHADOW;

		// THE TINT, and it is not a colour of the whole model.
		//
		// It reaches the renderer as the entity's colour and paints only the
		// stages whose material says "rgbGen lightingDiffuseEntity". In the
		// shipped player materials those are the robes, vests and trousers for
		// five of the six playable species, and the face, head and tentacles
		// for the Twi'lek - so one choice is a colour of clothes for a human
		// and a colour of skin for a Twi'lek, and nothing in the data says
		// which. Measured off the shipped players.shader; written down here
		// because the screen shows it and cannot explain it.
		//
		// White when the document says nothing, which is what "no tint" means
		// in the shipped data too: the first entry of most PlayerChoice.txt
		// files is plain white.
		ent.shaderRGBA[0] = ent.shaderRGBA[1] = ent.shaderRGBA[2] = 255;
		ent.shaderRGBA[3] = 255;

		{
			const Rml::String tint = GetAttribute<Rml::String>( "tint", "" );

			if ( !tint.empty() ) {
				int r = 255, g = 255, b = 255;

				if ( sscanf( tint.c_str(), "%i %i %i", &r, &g, &b ) == 3 ) {
					ent.shaderRGBA[0] = (byte)Com_Clampi( 0, 255, r );
					ent.shaderRGBA[1] = (byte)Com_Clampi( 0, 255, g );
					ent.shaderRGBA[2] = (byte)Com_Clampi( 0, 255, b );
				}
			}
		}

		// Far enough back that the model nearly fills the box, which is the
		// same arithmetic the old interface used: half the longest dimension
		// divided by the tangent of half the field of view.
		float len = 0.5f * ( maxs[2] - mins[2] );

		if ( maxs[0] - mins[0] > maxs[2] - mins[2] ) {
			len = 0.5f * ( maxs[0] - mins[0] );
		}

		ent.origin[0] = len / 0.268f;
		ent.origin[1] = 0.5f * ( mins[1] + maxs[1] );
		ent.origin[2] = -0.5f * ( mins[2] + maxs[2] );

		// The angle is the document's, and it is not decoration: a model whose
		// faces point away from the camera is drawn, culled and invisible, and
		// there is nothing in the frame to say which of those happened. That
		// cost most of a session - every measurement said the draw was
		// submitted with the right shader, the right viewport and the right
		// projection, because it was.
		// A QUARTER TURN BETWEEN THE TWO KINDS, and it is measured rather than
		// reasoned. A plain model faces the viewer at half a turn: it is
		// authored looking down its own -X and this view looks down +X. The
		// same model as a skeleton needs 270, and the fixture says so in
		// pixels - the identical quad drew 41850 of them at 270 and 774 at 180,
		// which is the same quad edge-on. Somewhere under G2_ConstructGhoulSkeleton
		// a Ghoul2 model is turned a quarter of a circle before the entity's own
		// axis is applied.
		//
		// The DEFAULT differs and the attribute does not: a document that says
		// nothing gets a model facing it, and a document that says a number
		// still means an ordinary yaw. Hiding the quarter turn inside the
		// attribute would make every number in every screen mean something
		// different from what it says.
		// THE ANIMATION THE DOCUMENT ASKED FOR.
		//
		// Set when it CHANGES rather than every frame: G2API_SetBoneAnim
		// restarts the animation and blends into it, so calling it sixty times
		// a second is a character permanently a hundred and fifty milliseconds
		// into one pose. A screen that steps through moves changes the
		// attribute, and this notices.
		//
		// A NAME, NOT A NUMBER, because the number is a position in a table
		// that differs between the two games and a frame range that differs
		// between skeletons - see CL_AnimForName. A move whose name the
		// skeleton does not have is not an error: a mod's character has its own
		// animation.cfg, and a preview standing still is the honest picture of
		// a move it cannot do.
		if ( g2valid && animName != anim ) {
			anim = animName;

			if ( !anim.empty() ) {
				clAnimation_t	found;
				const char		*gla = re.G2API_GetGLAName( &ghoul2[0] );

				if ( CL_AnimForName( gla, anim.c_str(), &found ) ) {
					// FREEZE ON THE LAST FRAME OF A MOVE THAT ENDS, and loop
					// one that does not. The old screen called this a special
					// hack for the moves menu; it is the only sensible thing a
					// still preview can do with a jump.
					const int flags = ( found.loopFrames == -1 )
						? ( BONE_ANIM_OVERRIDE_FREEZE | BONE_ANIM_BLEND )
						: ( BONE_ANIM_OVERRIDE_LOOP | BONE_ANIM_BLEND );

					re.G2API_SetBoneAnim( &ghoul2[0], "model_root",
						found.firstFrame, found.firstFrame + found.numFrames,
						flags, 50.0f / (float)found.frameLerp,
						cls.realtime, -1, DF3_MsToUs( 150 ) );

					// SAID, and the frame range is the reason.
					//
					// "The preview is standing still" has three causes that
					// look alike from outside: the name was never resolved, it
					// was resolved to a range this skeleton fills with one
					// frame, or it plays and ends on a pose that looks like a
					// stand. Only the first is a fault, and only the range
					// tells the three apart. It is printed when the animation
					// CHANGES, which is a person clicking a row.
					Com_Printf( "model: %s does %s, frames %i..%i\n",
						model.c_str(), anim.c_str(),
						found.firstFrame,
						found.firstFrame + found.numFrames );
				} else {
					Com_Printf( "model: %s has no animation called %s\n",
						model.c_str(), anim.c_str() );
				}
			}
		}

		// Unified .dfo models (characters and props alike) face +X in model
		// space; yaw=180 turns them to face the camera looking down +X.
		const float yaw = (float)Q_atof( GetAttribute<Rml::String>( "yaw", "180" ).c_str() )
			+ turned;
		vec3_t angles = { 0.0f, yaw, 0.0f };

		AnglesToAxis( angles, ent.axis );
		VectorCopy( ent.origin, ent.oldorigin );
		VectorCopy( refdef.vieworg, ent.lightingOrigin );

		re.ClearScene();

		// A LIGHT FOR THE SKELETON AND NONE FOR THE PLAIN MODEL, which reads
		// like an inconsistency and is a measurement. RF_LIGHTING_ORIGIN with
		// no light in a world-less view leaves the renderer's fixed constants,
		// which is what makes the hilt visible; the same treatment on a
		// character is what the old interface never did, and it lights one from
		// the view the way that interface does.
		// PBR-14: R_SetupEntityLighting already provides ambient (~0.35) +
		// directed (~0.59) for RDF_NOWORLDMODEL. Keep the camera fill light
		// moderate (0.50 instead of 1.0) so total lighting stays <= 1.0 instead
		// of blowing out menu characters at 1.58+.
		if ( g2valid ) {
			re.AddLightToScene( refdef.vieworg, 500.0f, 0.50f, 0.50f, 0.50f );
		}

		re.AddRefEntityToScene( &ent );

		// AND THE BLADES, after the thing that carries them and before the
		// scene is rendered.
		//
		// The angles and origin handed over are the ENTITY's, unchanged: a bolt
		// is a position relative to whatever is carrying it, so the blade of a
		// hilt in a hand follows the hand only if the hand's own placement goes
		// in. Passing the view's origin here instead draws a blade at the
		// camera, which is a lit bar across the whole element and reads as a
		// rendering fault rather than as a wrong argument.
		if ( g2valid && !saber.empty() && saberModel >= 0 ) {
			CL_SaberDrawBlades( ghoul2, saberModel, saber.c_str(),
				CL_SaberColor( bladeName.c_str() ), angles, ent.origin, 1.0f );
		}

		re.RenderScene( &refdef );

		// The interface's own 2D space, because the scene just replaced it and
		// everything drawn after this element is a rectangle again. SCREEN and
		// not FRAME - it has to be the space the rest of the document is in, and
		// putting the frame back here is how the rows after a <model> ended up
		// laid out against a different width than the rows before it.
		re.Set2DSpace( 1, 0.0f );
	}

private:
	static qboolean IsGhoul2( const Rml::String &name )
	{
		const size_t len = name.size();

		return ( len > 4 && !Q_stricmp( name.c_str() + len - 4, ".glm" ) )
			? qtrue : qfalse;
	}

	void Release( void )
	{
		if ( g2valid ) {
			re.G2API_CleanGhoul2Models( ghoul2 );
			g2valid = qfalse;
		}

		handle = 0;
		skinHandle = 0;
		saberModel = -1;
		model.clear();
		skin.clear();
		saber.clear();
	}

	// How far a person has turned it, and where they started. NOT cleared by
	// Release: changing the skin on a model somebody has turned round should
	// not spin it back to the front.
	float			turned = 0.0f;
	float			dragFrom = 0.0f;
	float			dragX = 0.0f;

	Rml::String		model;
	Rml::String		skin;
	Rml::String		saber;
	Rml::String		anim;

	// Which instance in the vector the hilt is, or -1 for no hilt. Zero is a
	// real answer - a screen showing a sabre alone - so "none" cannot be zero.
	int				saberModel = -1;
	qhandle_t		handle = 0;
	qhandle_t		skinHandle = 0;
	qboolean		g2valid = qfalse;
	CGhoul2Info_v	ghoul2;
};

// The instancer outlives Rml::Shutdown deliberately: RmlUi keeps the pointer it
// was given, and an instancer owned by something that dies on a map load is the
// shape that already cost this project three crashes.
static Rml::ElementInstancerGeneric<Df3ModelElement> rml_model_instancer;

static void CL_RmlRegisterElements( void )
{
	Rml::Factory::RegisterElementInstancer( "model", &rml_model_instancer );
}

// One row, activated.
//
// The ids are a small vocabulary and every screen speaks it: "back" leaves,
// "goto_<name>" opens rml/<name>.rml, "map_<name>" starts a map, "quit" leaves
// the game, "opt_<cvar>" cycles a setting, and the two debug-view arrows step a
// range. A screen that wants none of these still
// gets keyboard navigation, because navigation is about rows and not about what
// the rows do.
static void CL_RmlSetDatapadPage( int page );

// The controls screen's waiting row, and the two functions that move it. See
// CL_RmlBuildBinds; they are defined below and used by the activation above.
static int	rml_bindWait = -1;

// Whether the pause is OURS. See the note in CL_RmlFrame.
static qboolean	rml_paused;
static void CL_RmlBindWaiting( Rml::ElementDocument *doc, int row, qboolean waiting );
static void CL_RmlFocusRow( int row );

// The setting a row id names, or NULL. "opt_<cvar>" is the row and the same
// name with sw_, less_ or more_ in front of it is a part of it.
static const uiOption_t *CL_RmlOptionFor( const char *cvar )
{
	// BOTH LISTS, because a row id says nothing about which screen it came from
	// and the two do not overlap - see the note on uiOptionSet_t. Settings
	// first, so a name that somehow appeared in both would resolve to the one a
	// player can reach.
	for ( int set = 0; set < UI_SET_COUNT; set++ ) {
		for ( int i = 0; i < UI_OptionCount( (uiOptionSet_t)set ); i++ ) {
			const uiOption_t *opt = UI_OptionAt( (uiOptionSet_t)set, i );

			if ( !strcmp( cvar, opt->cvar ) ) {
				return opt;
			}
		}
	}

	return nullptr;
}

/*
=================
CL_RmlStepRow

Left or right on the focused row.

A TOGGLE FLIPS EITHER WAY and does not clamp, which is not an exception so much
as the same rule: clamping exists so that a control can show how far it goes,
and a switch with two positions has nothing to show. Everything else stops at
the ends.

The debug view is a range and steps by one in the direction given, which is what
its two arrows do when they are clicked - so the keyboard and the pointer agree
about it without either knowing what the other does.
=================
*/
static void CL_RmlStepRow( const char *id, int direction )
{
	if ( !strncmp( id, "opt_", 4 ) ) {
		const uiOption_t *opt = CL_RmlOptionFor( id + 4 );

		if ( !opt || UI_OptionLocked( opt ) ) {
			return;
		}

		if ( UI_OptionControl( opt ) == UI_CONTROL_RANGE ) {
			const int view = Cvar_VariableIntegerValue( "r_debugView" );

			Cvar_Set( "r_debugView", va( "%i", ( view + ( ( direction > 0 ) ? 1 : 22 ) ) % 23 ) );
			return;
		}

		if ( UI_OptionControl( opt ) == UI_CONTROL_TOGGLE ) {
			UI_OptionCycle( opt );
			return;
		}

		UI_OptionStep( opt, direction );
	}
}

/*
=================
The character screen.

Four lists and a man. The lists are what is on the disk - see cl_players.h - and
the man is the same <model> element every other screen uses, told which file and
which skin by the same four cvars the lists write.

WHY THE CVARS AND NOT A STRUCTURE. Everything about a character is already a
cvar and has to stay one: g_char_model and its three skins are
CVAR_ARCHIVE|CVAR_SAVEGAME, so a saved game carries them and the gamecode reads
them when it builds the player. A screen holding the answer somewhere else would
be a second place for it to live, and the two would disagree the first time
anything else set one.

WRITTEN AS SOON AS A ROW IS PICKED, with no OK button. The old interface had
one, and behind it a pair of functions that copied ui_char_* to g_char_* and
back. Two sets of the same four names, kept in step by remembering to call
them - and one of the two is what the model in the corner was drawn from, so
the screen could show a character the game would not give you. One set, written
at the moment a person picks.
=================
*/
static const char *rml_charCvars[UI_PART_COUNT] = {
	"g_char_skin_head",
	"g_char_skin_torso",
	"g_char_skin_legs"
};

static const char *rml_charHosts[UI_PART_COUNT] = {
	"heads",
	"torsos",
	"legs"
};

// The species the cvar names, or the first one there is.
//
// A fresh install names "jedi_tf" and a person who has never opened this screen
// has that in their config; an install without that model - a mod, a demo, our
// own fixture - would show four empty lists and a black corner. Falling back to
// what IS there means the screen always shows a character, and picking any row
// writes a name that exists.
static int CL_RmlCharacterSpecies( void )
{
	const int index = UI_SpeciesIndex( Cvar_VariableString( "g_char_model" ) );

	if ( index >= 0 ) {
		return index;
	}

	return ( UI_SpeciesCount() > 0 ) ? 0 : -1;
}

static int CL_RmlCharacterSkin( int species, uiPlayerPart_t part )
{
	const char *name = Cvar_VariableString( rml_charCvars[part] );

	for ( int i = 0; i < UI_SpeciesSkinCount( species, part ); i++ ) {
		if ( !Q_stricmp( UI_SpeciesSkin( species, part, i ), name ) ) {
			return i;
		}
	}

	return ( UI_SpeciesSkinCount( species, part ) > 0 ) ? 0 : -1;
}

static void CL_RmlFillColumn( Rml::ElementDocument *doc, const char *host,
	const char *prefix, int count, int chosen,
	const char *( *nameOf )( int index, int part ),
	const char *( *iconOf )( int index, int part ), int part )
{
	Rml::Element *element = doc->GetElementById( host );

	if ( !element ) {
		return;
	}

	// A COPY OF THE PREFIX, because va() hands out one of four rotating buffers
	// and this loop spends three of them on every row. The caller built the
	// prefix with va() too, so by the second row the string it points at is the
	// row number of the first. It cost a screen whose second row had no id -
	// and a first row that worked, which is the worst way for this to fail.
	char rowPrefix[64];

	Q_strncpyz( rowPrefix, prefix, sizeof( rowPrefix ) );

	// The heading stays and the rows are rebuilt under it, so the document
	// keeps saying what the column is for even while the client owns its
	// contents.
	Rml::String html = Rml::String( "<div class=\"heading\">" ) +
		( element->GetFirstChild() ? element->GetFirstChild()->GetInnerRML() : "" ) +
		"</div>";

	for ( int i = 0; i < count; i++ ) {
		// THE PICTURE FIRST AND THE NAME AFTER IT. A skin's name is a file
		// name - head_a1, head_b2 - which tells a person nothing about the face
		// they are choosing, and the vanilla screen is a grid of pictures for
		// that reason. The name stays beside it because a picture cannot be
		// searched for and cannot be read out to somebody.
		//
		// Every skin offered HAS an icon: a skin without one is not on the list
		// at all - see cl_players.cpp - so this is not a fallback, it is the
		// row's own picture.
		const char *icon = iconOf ? iconOf( i, part ) : "";

		html += Rml::String( "<div class=\"opt" ) + ( i == chosen ? " on" : "" ) +
			"\" id=\"" + rowPrefix + va( "%i", i ) + "\">";

		// A SQUARE OF THE COLOUR ITSELF, where the row IS a colour.
		//
		// The shipped data names a picture for each one, and the picture is a
		// swatch: a square of that colour with the game's border drawn round
		// it. Drawing the colour instead is the same information without a
		// file - and without the two ways it can be missing, since a swatch
		// that failed to load leaves a row that says a word and shows nothing.
		//
		// It goes in the STYLE and not in a class, because the set of colours
		// is whatever the file says and a style sheet cannot have a rule per
		// value.
		if ( icon && icon[0] == '#' ) {
			html += Rml::String( "<div class=\"swatch\" style=\"background-color: " )
				+ icon + ";\"/>";
			icon = "";
		}

		// A LEADING SLASH, and it is the whole reason this works.
		//
		// Everything a document names is resolved against the DOCUMENT'S OWN
		// directory, which is the right rule for the style sheet beside it and
		// the wrong one for a model's icon two directories away: asked for as
		// "models/players/x/icon.tga" from rml/character.rml, it is looked for
		// at "rml/models/players/x/icon.tga" and quietly does not load. The
		// slash is how a document says "from the top", and RmlUi hands it
		// through untouched.
		//
		// The file system then takes the path with the slash still on it and
		// finds the file anyway - it builds paths by joining strings, and a
		// doubled separator is nothing to either platform. Measured, because
		// the obvious next move is to strip it somewhere and that would be code
		// nothing needs.
		if ( icon[0] ) {
			html += Rml::String( "<img src=\"/" ) + CL_RmlEsc( icon ) + "\"/>";
		}

		// The name has an id of its own, so that something can ask what a row
		// SAYS. A row is a picture and a word now, and asking the row itself
		// gets the markup of both.
		html += Rml::String( "<span class=\"name\" id=\"" ) + CL_RmlEsc( rowPrefix ) +
			va( "%i", i ) + "_name\">" + CL_RmlEsc( nameOf( i, part ) ) + "</span></div>";
	}

	element->SetInnerRML( html );
}

static const char *CL_RmlSpeciesName( int index, int part )
{
	(void)part;

	return UI_SpeciesName( index );
}

static int rml_charSpecies = -1;

static const char *CL_RmlSkinName( int index, int part )
{
	return UI_SpeciesSkin( rml_charSpecies, (uiPlayerPart_t)part, index );
}

static const char *CL_RmlSkinIcon( int index, int part )
{
	return UI_SpeciesSkinIcon( rml_charSpecies, (uiPlayerPart_t)part, index );
}

/*
=================
The rows of the character screen, and what each column is a list OF.

Five things a person chooses about who they are, and the shipped data does not
lay them out that way - so this is where the data is turned into the screen.

  species   a directory under models/players. Sex and race together, because
            that is what a directory is: jedi_hm is a human male. Splitting
            them would mean a table in here saying which is which, for every
            model anybody ever adds.
  head      a head_ skin. Also picks the hands, which is a property of the
            shipped files rather than a decision here.
  outfit    a torso_ skin and the lower_ skin of the same letter, offered as
            ONE choice. See UI_BuildSets: the pairing is a rule this client
            applies, and torsos with no trousers are not offered.
  tint      a colour from PlayerChoice.txt, shown as the colour itself.
  hilt      a .sab, and its blade colour beside it.

NAMED "Style 1", "Style 2", not head_a1. A skin's name is a file name and tells
a person nothing about the face they are choosing; the vanilla screen answers
that with a grid of pictures and this one answers it with a number, which is
readable, sayable and the same in every language.
=================
*/
// Defined further down beside the rest of the string handling.
static const char *CL_RmlText( const char *key );

// An element's attribute, or a default. RmlUi's own is a template on the
// element; this reads better at the call sites below.
static Rml::String GetAttributeOr( Rml::Element *element, const char *name,
	const char *fallback )
{
	return element->GetAttribute< Rml::String >( name, fallback );
}

static const char *CL_RmlStyleName( int index, int part )
{
	(void)part;

	return va( "Style %i", index + 1 );
}

static const char *CL_RmlOutfitName( int index, int part )
{
	(void)part;

	return va( "Style %i", index + 1 );
}

static const char *CL_RmlTintSwatch( int index, int part )
{
	(void)part;

	int rgb[3];

	UI_SpeciesTintColor( rml_charSpecies, index, rgb );

	return va( "#%02x%02x%02x", rgb[0], rgb[1], rgb[2] );
}

static const char *CL_RmlNoName( int index, int part )
{
	(void)index;
	(void)part;

	return "";
}

static const char *CL_RmlHiltName( int index, int part )
{
	(void)part;

	const char *saber = CL_SaberName( index );
	const char *proper = CL_SaberProperName( saber );

	// The file names a STRING KEY, with the game's at-sign on the front. The
	// sign is not part of the key - a screen that printed it would show
	// "@MENUS_SINGLE_1", which the string reader does deliberately and which
	// looks right enough to ship.
	if ( proper[0] == '@' ) {
		return CL_RmlText( proper + 1 );
	}

	return proper[0] ? proper : saber;
}

// The six blade colours as squares. No word beside them: a colour is what it
// looks like, and "purple" in six languages is six strings for something a
// person can see.
static const char *CL_RmlBladeSwatch( int index, int part )
{
	(void)part;

	static const char *swatches[] = {
		"#ff3333", "#ff8811", "#ffff33", "#33ff33", "#3366ff", "#e633ff"
	};

	if ( index < 0 || (size_t)index >= ARRAY_LEN( swatches ) ) {
		return "#3366ff";
	}

	return swatches[index];
}

static int CL_RmlCharacterOutfit( int species )
{
	const char *torso = Cvar_VariableString( rml_charCvars[UI_PART_TORSO] );

	for ( int i = 0; i < UI_SpeciesSetCount( species ); i++ ) {
		if ( !Q_stricmp( UI_SpeciesSetSkin( species, i, UI_PART_TORSO ), torso ) ) {
			return i;
		}
	}

	return ( UI_SpeciesSetCount( species ) > 0 ) ? 0 : -1;
}

static int CL_RmlCharacterTint( int species )
{
	const int want[3] = {
		Cvar_VariableIntegerValue( "g_char_color_red" ),
		Cvar_VariableIntegerValue( "g_char_color_green" ),
		Cvar_VariableIntegerValue( "g_char_color_blue" )
	};

	for ( int i = 0; i < UI_SpeciesTintCount( species ); i++ ) {
		int rgb[3];

		UI_SpeciesTintColor( species, i, rgb );

		if ( rgb[0] == want[0] && rgb[1] == want[1] && rgb[2] == want[2] ) {
			return i;
		}
	}

	// NOT the first one. A colour the file does not offer is a colour somebody
	// typed in the console or brought from another install, and answering
	// "you have the first one" would be a screen that lies about the man it is
	// showing.
	return -1;
}

// The Force screen, whose rows are answered in the activation function above
// its own definition. Three is the retail ceiling for every power.
#define UI_FORCE_MAX_LEVEL	3
static void CL_RmlBuildForce( Rml::ElementDocument *doc );

// And the moves screen, for the same reason: its rows are answered above its
// own definition. Its two numbers are the screen's cursor and not a setting -
// see the note by the builder.
static void CL_RmlBuildMoves( Rml::ElementDocument *doc );
static int	rml_moveGroup;
static int	rml_move;

// WHICH POWER THIS VISIT'S POINT WENT ON, or minus one for none yet.
//
// Kept here and not read back out of ui_forcepower_inc, although that cvar is
// written whenever this changes. The cvar's default is nought, and nought is
// also the number of the first power - so a screen that read it would open
// believing the point had already been spent on Heal. The old screen had the
// same two: uiInfo.forcePowerUpdated is the live answer and the cvar is what
// the SAVE carries. Two names for one idea is worth avoiding in general and is
// right here, because they mean different things: one is "this visit" and the
// other is "the last visit ever made".
static int	rml_force_spent = -1;

/*
=================
CL_RmlBuildCharacter

Three documents, one builder.

The full screen from the main menu has all six columns. The pause screen has
the half a new game did not fix - clothes, colour, blade - and Outcast's has
only the blade, because that is the whole of what that game lets a person
change. Each column fills only if the document names a host for it, so what a
screen offers is a property of the screen.

One builder rather than one per screen, because three would be the same code
with different lines deleted, and the day one of them learned something the
others would not.
=================
*/
static void CL_RmlBuildCharacter( Rml::ElementDocument *doc )
{
	// ANY of the hosts. A document with none of them is not one of these
	// screens and is left alone.
	if ( !doc->GetElementById( "species" ) && !doc->GetElementById( "outfits" )
			&& !doc->GetElementById( "blades" ) ) {
		return;
	}

	rml_charSpecies = CL_RmlCharacterSpecies();

	// The species column has no picture of its own: what a species looks like
	// is its skins, and the columns beside it are those. Naming one of them
	// here - the first head, say - would be a decision about which part of a
	// character stands for it, made in the client, for every mod.
	CL_RmlFillColumn( doc, "species", "char_model_", UI_SpeciesCount(),
		rml_charSpecies, CL_RmlSpeciesName, nullptr, 0 );

	CL_RmlFillColumn( doc, "heads", "char_head_",
		UI_SpeciesSkinCount( rml_charSpecies, UI_PART_HEAD ),
		CL_RmlCharacterSkin( rml_charSpecies, UI_PART_HEAD ),
		CL_RmlStyleName, nullptr, UI_PART_HEAD );

	CL_RmlFillColumn( doc, "outfits", "char_outfit_",
		UI_SpeciesSetCount( rml_charSpecies ),
		CL_RmlCharacterOutfit( rml_charSpecies ),
		CL_RmlOutfitName, nullptr, 0 );

	CL_RmlFillColumn( doc, "tints", "char_tint_",
		UI_SpeciesTintCount( rml_charSpecies ),
		CL_RmlCharacterTint( rml_charSpecies ),
		CL_RmlNoName, CL_RmlTintSwatch, 0 );

	CL_RmlFillColumn( doc, "hilts", "char_hilt_", CL_SaberCount(),
		CL_SaberIndex( Cvar_VariableString( "g_saber" ) ),
		CL_RmlHiltName, nullptr, 0 );

	CL_RmlFillColumn( doc, "blades", "blade_", (int)SABER_PURPLE + 1,
		(int)CL_SaberColor( Cvar_VariableString( "g_saber_color" ) ),
		CL_RmlNoName, CL_RmlBladeSwatch, 0 );

	Rml::Element *preview = doc->GetElementById( "preview" );

	if ( !preview ) {
		return;
	}

	// THE COLOUR AND THE BLADE ALWAYS, because every one of these screens has
	// them and neither depends on a species having been found.
	preview->SetAttribute( "blade", Cvar_VariableString( "g_saber_color" ) );

	preview->SetAttribute( "tint", va( "%i %i %i",
		Cvar_VariableIntegerValue( "g_char_color_red" ),
		Cvar_VariableIntegerValue( "g_char_color_green" ),
		Cvar_VariableIntegerValue( "g_char_color_blue" ) ) );

	// AND THE MAN HIMSELF, unless the document has already said who he is.
	//
	// Outcast's screen names its own model and hilt in the file, because in
	// that game they are not choices - Kyle is who you are. It says so with
	// fixed="1", and without that the client would write the Academy settings
	// over the document's answer on the first frame.
	if ( GetAttributeOr( preview, "fixed", "" ) == "1" || rml_charSpecies < 0 ) {
		return;
	}

	const char *species = UI_SpeciesName( rml_charSpecies );

	// The three parts in one name, separated by bars. RE_RegisterSkin reads
	// that form and builds a skin out of three files, which is the only way to
	// wear a head from one and a torso from another - and it is how the old
	// interface asked for it too.
	Rml::String skin = Rml::String( "models/players/" ) + species + "/";

	for ( int part = 0; part < UI_PART_COUNT; part++ ) {
		skin += Rml::String( "|" ) +
			UI_SpeciesSkin( rml_charSpecies, (uiPlayerPart_t)part,
				CL_RmlCharacterSkin( rml_charSpecies, (uiPlayerPart_t)part ) );
	}

	preview->SetAttribute( "model",
		Rml::String( "models/players/" ) + species + "/model.glm" );
	preview->SetAttribute( "skin", skin );

	// One preview is the whole point: a person in one box and a hilt in another
	// asks somebody to imagine the combination the screen could simply show.
	preview->SetAttribute( "saber", Cvar_VariableString( "g_saber" ) );
}

static void CL_RmlBuildForce( Rml::ElementDocument *doc );
static void CL_RmlBuildMoves( Rml::ElementDocument *doc );
static void CL_RmlBuildDatapad( Rml::ElementDocument *doc );
static void CL_RmlBuildBinds( Rml::ElementDocument *doc );
static void CL_RmlBindWaiting( Rml::ElementDocument *doc, int row, qboolean waiting );

static void CL_RmlScheduleRebuild( unsigned flag, const char *focusId = nullptr )
{
	rml_menu_dirty |= flag;
	if ( focusId && focusId[0] ) {
		Q_strncpyz( rml_menu_focusAfter, focusId, sizeof( rml_menu_focusAfter ) );
	}
	if ( !rml_inEvent ) {
		CL_RmlFlushDirty();
	}
}

static void CL_RmlFlushDirty( void )
{
	if ( !rml_menu_dirty ) {
		return;
	}
	const unsigned dirty = rml_menu_dirty;
	rml_menu_dirty = 0;

	char focusId[MAX_QPATH];
	Q_strncpyz( focusId, rml_menu_focusAfter, sizeof( focusId ) );
	rml_menu_focusAfter[0] = '\0';

	if ( !rml_menu ) {
		return;
	}

	if ( dirty & RML_DIRTY_CHARACTER ) {
		CL_RmlBuildCharacter( rml_menu );
	}
	if ( dirty & RML_DIRTY_FORCE ) {
		CL_RmlBuildForce( rml_menu );
	}
	if ( dirty & RML_DIRTY_MOVES ) {
		CL_RmlBuildMoves( rml_menu );
	}
	if ( dirty & RML_DIRTY_DATAPAD ) {
		Rml::Element *host = rml_menu->GetElementById( "datapad" );
		if ( host ) {
			host->RemoveAttribute( "page" );
		}
		CL_RmlBuildDatapad( rml_menu );
	}
	if ( dirty & RML_DIRTY_BINDS ) {
		CL_RmlBuildBinds( rml_menu );
		if ( rml_bindWait >= 0 ) {
			CL_RmlBindWaiting( rml_menu, rml_bindWait, qtrue );
		}
	}

	CL_RmlCollectRows( rml_menu );
	if ( focusId[0] ) {
		CL_RmlFocusById( focusId );
	}
}

static qboolean CL_RmlActivate( const char *id )
{
	// A BLADE COLOUR, written as the word the cvar holds.
	//
	// Straight to the cvar the game watches, so the blade in the player's hand
	// out in the world turns at the same moment as the one in the preview. A
	// screen that wrote somewhere of its own and applied it on the way out
	// would be a screen where you cannot see what you are choosing.
	if ( !strncmp( id, "blade_", 6 ) ) {
		const int which = atoi( id + 6 );

		if ( which >= 0 && which <= (int)SABER_PURPLE ) {
			Cvar_Set( "g_saber_color", CL_SaberColorName( (saber_colors_t)which ) );

			// Said by the CLIENT, and that is not a duplicate of the game
			// module's line. The game says "the blade turned" when it repaints
			// a blade in somebody's hand out in the world, which only happens
			// while a game is running; this screen is reachable from the front
			// menu, where there is no game and nothing to repaint. Two
			// different claims, so two different sentences.
			Com_Printf( "character: blade is %s\n",
				CL_SaberColorName( (saber_colors_t)which ) );

			// Rebuilt at once, because what changed is on the screen: the
			// chosen row moves and the blade in the preview turns colour in
			// the same frame the row is clicked.
			//
			// ONE builder for all three screens that have a blade on them -
			// the full character screen, the pause one and Outcast's - because
			// each column fills only if the document names a host for it.
			// Three builders would be the same code with lines deleted.
			CL_RmlScheduleRebuild( RML_DIRTY_CHARACTER, id );
		}

		return qtrue;
	}

	if ( !strncmp( id, "game_", 5 ) && id[5] ) {
		// Defer game switch out of RmlUi's click event stack (avoids UAF on RemoveContext).
		Cbuf_ExecuteText( EXEC_INSERT, va( "game %s\n", id + 5 ) );
		return qtrue;
	}

	if ( !strcmp( id, "back" ) ) {
		CL_RmlBack();
		return qtrue;
	}

	if ( !strcmp( id, "apply" ) ) {
		if ( UI_OptionNeedsRestart() ) {
			UI_OptionClearRestart();
			Cbuf_ExecuteText( EXEC_INSERT, "vid_restart\n" );
		} else {
			Com_Printf( "settings: no changes need vid_restart\n" );
		}
		return qtrue;
	}

	// A FORCE POWER, RAISED BY ONE - and only one per visit, which is the
	// retail rule this screen is a port of. See CL_RmlBuildForce.
	if ( !strncmp( id, "force_", 6 ) && isdigit( (unsigned char)id[6] ) ) {
		const int	power = atoi( id + 6 );
		loadout_t	loadout;

		if ( power < 0 || power >= NUM_FORCE_POWERS ) {
			return qtrue;
		}

		if ( !CL_LoadoutGet( &loadout ) ) {
			Com_Printf( "force: no game is running\n" );
			return qtrue;
		}

		// Three refusals, and each says which one it is. A row that does
		// nothing and a row that does nothing FOR A REASON look the same on
		// screen, and the reason is the whole of what this screen is about.
		if ( rml_force_spent >= 0 ) {
			Com_Printf( "force: the point is already spent\n" );
			return qtrue;
		}

		if ( loadout.powerLevel[power] >= UI_FORCE_MAX_LEVEL ) {
			Com_Printf( "force: power %i is already at %i\n", power,
				UI_FORCE_MAX_LEVEL );
			return qtrue;
		}

		loadout.powerLevel[power]++;

		// KNOWN AND LEVEL ARE TWO THINGS. A power at level one that the player
		// does not know is what every reader of the bit checks first, and it is
		// the state the old screen could leave behind.
		loadout.powersKnown |= ( 1 << power );

		CL_LoadoutSet( &loadout );

		rml_force_spent = power;
		Cvar_Set( "ui_forcepower_inc", va( "%i", power ) );

		// Read back rather than reported from what was sent: the game has the
		// last word, and a screen that printed its intention would say the same
		// thing whether or not anything arrived.
		if ( CL_LoadoutGet( &loadout ) ) {
			Com_Printf( "force: power %i is level %i\n", power,
				loadout.powerLevel[power] );
		}

		CL_RmlScheduleRebuild( RML_DIRTY_FORCE, id );
		return qtrue;
	}

	// AND GIVEN BACK. The point is one point until the screen is left, so
	// changing your mind is part of the screen rather than a second screen.
	if ( !strcmp( id, "force_undo" ) ) {
		const int	power = rml_force_spent;
		loadout_t	loadout;

		if ( power < 0 || power >= NUM_FORCE_POWERS ) {
			return qtrue;
		}

		if ( !CL_LoadoutGet( &loadout ) ) {
			return qtrue;
		}

		if ( loadout.powerLevel[power] > 0 ) {
			loadout.powerLevel[power]--;
		}

		if ( loadout.powerLevel[power] == 0 ) {
			loadout.powersKnown &= ~( 1 << power );
		}

		CL_LoadoutSet( &loadout );

		rml_force_spent = -1;
		Cvar_Set( "ui_forcepower_inc", "-1" );

		Com_Printf( "force: power %i given back, level %i\n", power,
			loadout.powerLevel[power] );

		CL_RmlScheduleRebuild( RML_DIRTY_FORCE, id );
		return qtrue;
	}

	// A MOVE GROUP, or a move inside it. Both rebuild the screen, because both
	// change what the preview is doing.
	if ( !strncmp( id, "movegroup_", 10 ) ) {
		const int group = atoi( id + 10 );

		if ( group >= 0 && group < CL_MoveGroupCount() ) {
			rml_moveGroup = group;

			// Back to the first move, because move three of the group you just
			// left is not move three of this one.
			rml_move = 0;

			CL_RmlScheduleRebuild( RML_DIRTY_MOVES, id );
		}
		return qtrue;
	}

	if ( !strncmp( id, "move_", 5 ) && isdigit( (unsigned char)id[5] ) ) {
		const int move = atoi( id + 5 );

		if ( move >= 0 && move < CL_MoveCount( rml_moveGroup ) ) {
			rml_move = move;

			CL_RmlScheduleRebuild( RML_DIRTY_MOVES, id );

			// AND ITS SOUND (UI-52): the jump, the roll or one of the sabre's
			// six, as the old screen played them - on the click, not on the
			// rebuild, so a group change is silent the way it always was.
			// Said in the log, because the bench runs with no sound device and
			// the line is what it can check.
			const char *sound = CL_MoveSound( rml_moveGroup, move );
			if ( sound[0] ) {
				Com_Printf( "moves: sound %s\n", sound );
				S_StartLocalSound( S_RegisterSound( sound ), CHAN_LOCAL );
			}
		}
		return qtrue;
	}

	if ( !strncmp( id, "goto_", 5 ) ) {
		// The id names the document, so a screen reaches another screen without
		// anything here knowing the two exist. Adding a screen is then adding a
		// file and a row in another file, which is the whole point of the
		// documents being assets.
		CL_RmlGoto( va( "rml/%s.rml", id + 5 ) );
		return qtrue;
	}

	// A DATAPAD TAB. The id names the page, so adding one is a row in the
	// document and a name in the builder - not a case in this function per
	// screen, which is what the old menu system's scripts were.
	if ( !strncmp( id, "datapad_", 8 ) ) {
		static const char *pages[] = { "objectives", "weapons", "force", "inventory" };

		for ( size_t i = 0; i < ARRAY_LEN( pages ); i++ ) {
			if ( !strcmp( id + 8, pages[i] ) ) {
				CL_RmlSetDatapadPage( (int)i );
				return qtrue;
			}
		}
	}

	// A CHARACTER, in two shapes: which model, and which skin for one part.
	//
	// Picking a model does not keep the skins: they are names of files inside
	// that model's directory, and the next model has its own. Cleared rather
	// than carried, and the rebuild below picks the first of each - which is
	// what "the cvar names nothing that exists" already means everywhere else
	// on this screen.
	if ( !strncmp( id, "char_model_", 11 ) ) {
		const char *name = UI_SpeciesName( atoi( id + 11 ) );

		if ( name[0] ) {
			Cvar_Set( "g_char_model", name );
			Com_Printf( "character: model is %s\n", name );

			for ( int part = 0; part < UI_PART_COUNT; part++ ) {
				Cvar_Set( rml_charCvars[part], "" );
			}

			CL_RmlScheduleRebuild( RML_DIRTY_CHARACTER, id );
		}

		return qtrue;
	}

	// A HEAD, which is a skin of the head part under a readable name.
	if ( !strncmp( id, "char_head_", 10 ) ) {
		const char *name = UI_SpeciesSkin( rml_charSpecies, UI_PART_HEAD,
			atoi( id + 10 ) );

		if ( name[0] ) {
			Cvar_Set( rml_charCvars[UI_PART_HEAD], name );
			Com_Printf( "character: head is %s\n", name );

			CL_RmlScheduleRebuild( RML_DIRTY_CHARACTER, id );
		}

		return qtrue;
	}

	// AN OUTFIT, which is TWO skins written by one row.
	//
	// That is the whole of the merge: the shipped files offer a torso and a
	// pair of trousers as separate lists of different lengths, and a person
	// choosing from both ends up in half a costume. One row, two cvars.
	if ( !strncmp( id, "char_outfit_", 12 ) ) {
		const int set = atoi( id + 12 );
		const char *torso = UI_SpeciesSetSkin( rml_charSpecies, set, UI_PART_TORSO );
		const char *legs = UI_SpeciesSetSkin( rml_charSpecies, set, UI_PART_LEGS );

		if ( torso[0] && legs[0] ) {
			Cvar_Set( rml_charCvars[UI_PART_TORSO], torso );
			Cvar_Set( rml_charCvars[UI_PART_LEGS], legs );
			Com_Printf( "character: outfit is %s and %s\n", torso, legs );

			CL_RmlScheduleRebuild( RML_DIRTY_CHARACTER, id );
		}

		return qtrue;
	}

	// A COLOUR, written as three numbers because that is what it is.
	if ( !strncmp( id, "char_tint_", 10 ) ) {
		const int tint = atoi( id + 10 );

		if ( tint >= 0 && tint < UI_SpeciesTintCount( rml_charSpecies ) ) {
			int rgb[3];

			UI_SpeciesTintColor( rml_charSpecies, tint, rgb );

			Cvar_Set( "g_char_color_red", va( "%i", rgb[0] ) );
			Cvar_Set( "g_char_color_green", va( "%i", rgb[1] ) );
			Cvar_Set( "g_char_color_blue", va( "%i", rgb[2] ) );

			Com_Printf( "character: colour is %i %i %i\n",
				rgb[0], rgb[1], rgb[2] );

			CL_RmlScheduleRebuild( RML_DIRTY_CHARACTER, id );
		}

		return qtrue;
	}

	// A HILT, and the preview picks it up in the same frame - which is the
	// reason the sabre is on this screen at all rather than on one of its own.
	if ( !strncmp( id, "char_hilt_", 10 ) ) {
		const char *name = CL_SaberName( atoi( id + 10 ) );

		if ( name[0] ) {
			Cvar_Set( "g_saber", name );
			Com_Printf( "character: hilt is %s\n", name );

			CL_RmlScheduleRebuild( RML_DIRTY_CHARACTER, id );
		}

		return qtrue;
	}

	if ( !strncmp( id, "char_skin_", 10 ) ) {
		const int part = atoi( id + 10 );
		const char *underscore = strchr( id + 10, '_' );

		if ( underscore && part >= 0 && part < UI_PART_COUNT ) {
			const char *name = UI_SpeciesSkin( rml_charSpecies,
				(uiPlayerPart_t)part, atoi( underscore + 1 ) );

			if ( name[0] ) {
				static const char *parts[UI_PART_COUNT] = { "head", "torso", "legs" };

				Cvar_Set( rml_charCvars[part], name );

				// Said out loud, like the key bindings. What a row WROTE and
				// what the picture beside it shows are two different claims,
				// and a screen that is only half wired satisfies one of them.
				Com_Printf( "character: %s is %s\n", parts[part], name );

				CL_RmlScheduleRebuild( RML_DIRTY_CHARACTER, id );
			}
		}

		return qtrue;
	}

	if ( !strcmp( id, "dv_prev" ) || !strcmp( id, "dv_next" ) ) {
		const int view = Cvar_VariableIntegerValue( "r_debugView" );
		const int step = ( id[3] == 'p' ) ? 22 : 1;

		Cvar_Set( "r_debugView", va( "%i", ( view + step ) % 23 ) );
		return qtrue;
	}

	// INSERT rather than append, for all three of the commands below.
	//
	// Appending puts a menu action behind whatever is already queued, and what
	// is queued is not the menu's business - on the bench it is a config file
	// full of waits, so a save clicked in the middle of one ran after the run
	// had ended and wrote nothing. A person clicking Save means now, not after
	// the rest of somebody else's buffer.
	// QUIT ASKS FIRST, and "quit_now" is the answer.
	//
	// Leaving to the desktop is the one row in the interface that cannot be
	// undone and that can cost an hour of play, and the row sits two lines below
	// Load game on the pause screen. The retail menus asked; ours went straight
	// out.
	//
	// The confirmation is a document like any other, so the row here opens it
	// rather than describing it. If the file is not on the disk the row still
	// does what it says - a missing dialog must not turn Quit into a dead
	// button - and says why, once, because a menu that quietly changes its mind
	// about asking is worse than either behaviour.
	if ( !strcmp( id, "quit" ) ) {
		const char *ask = CL_RmlDocumentFor( "rml/quit.rml" );

		if ( FS_ReadFile( ask, nullptr ) > 0 ) {
			CL_RmlGoto( "rml/quit.rml" );
		} else {
			Com_Printf( "RmlUi: rml/quit.rml is not there, so Quit does not "
				"ask\n" );
			Cbuf_ExecuteText( EXEC_INSERT, "quit\n" );
		}
		return qtrue;
	}

	if ( !strcmp( id, "quit_now" ) ) {
		Cbuf_ExecuteText( EXEC_INSERT, "quit\n" );
		return qtrue;
	}

	// A MAP NAMED BY THE DOCUMENT, which is how a campaign starts.
	//
	// The old menu's "startgame" script held the answer in the engine -
	//
	//     Com_IsOutcast() ? "map kejim_post\n" : "map yavin1\n"
	//
	// - which is a fact about the two games' campaigns compiled into the client.
	// It belongs in the screen that offers to start one, and now that a screen
	// can be per-game there is somewhere for it to live.
	//
	// A map name and not an arbitrary command. These documents are ours, so the
	// difference is not about trust; it is that "map_kejim_post" says what the
	// row does when you read the file, and a general "run this" would not.
	if ( !strncmp( id, "map_", 4 ) ) {
		const char *mapName = id + 4;
		char fallback[MAX_QPATH];
		if ( FS_ReadFile( va( "level/%s.dfw", mapName ), nullptr ) <= 0 &&
			 FS_ReadFile( va( "maps/%s.bsp", mapName ), nullptr ) <= 0 ) {
			Com_sprintf( fallback, sizeof( fallback ), "%sb", mapName );
			if ( FS_ReadFile( va( "level/%s.dfw", fallback ), nullptr ) > 0 ) {
				mapName = fallback;
			}
		}

		rml_menu_depth = 0;
		rml_menu_navigating = qtrue;
		Cvar_Set( "cl_rmlMenu", "" );

		Cbuf_ExecuteText( EXEC_INSERT, va( "map %s\n", mapName ) );
		return qtrue;
	}

	if ( !strcmp( id, "disconnect" ) ) {
		// Out of the map and back to the first screen. The menu goes first for
		// the same reason it does on a load: what is behind it is about to be
		// torn down.
		rml_menu_depth = 0;
		rml_menu_navigating = qtrue;
		Cvar_Set( "cl_rmlMenu", "" );

		Cbuf_ExecuteText( EXEC_INSERT, "disconnect\n" );
		return qtrue;
	}

	if ( !strncmp( id, "save_", 5 ) ) {
		char name[MAX_QPATH];

		if ( !strcmp( id + 5, "new" ) ) {
			// The first free numbered slot. Numbered rather than named because
			// naming needs somewhere to type, and a screen that cannot save at
			// all until text entry exists is worse than one that saves into a
			// slot with a date on it - the engine writes the date itself when
			// the description is empty.
			int slot;

			for ( slot = 1; slot < 100; slot++ ) {
				Com_sprintf( name, sizeof( name ), "df3%02i", slot );

				if ( !FS_FileExists( va( "saves/%s.sav", name ) ) ) {
					break;
				}
			}

			if ( slot >= 100 ) {
				Com_Printf( "RmlUi: ninety-nine save slots are in use\n" );
				return qtrue;
			}
		} else {
			Q_strncpyz( name, id + 5, sizeof( name ) );
		}

		rml_menu_depth = 0;
		rml_menu_navigating = qtrue;
		Cvar_Set( "cl_rmlMenu", "" );

		Com_Printf( "RmlUi: saving to %s\n", name );
		Cbuf_ExecuteText( EXEC_INSERT, va( "save %s\n", name ) );
		return qtrue;
	}

	if ( !strncmp( id, "load_", 5 ) ) {
		// The screen goes away first. Loading tears the world down and builds
		// it again, and a menu still standing over that is a menu drawing with
		// handles from the world that just went.
		rml_menu_depth = 0;
		rml_menu_navigating = qtrue;
		Cvar_Set( "cl_rmlMenu", "" );

		Cbuf_ExecuteText( EXEC_INSERT, va( "load %s\n", id + 5 ) );
		return qtrue;
	}

	if ( !strncmp( id, "tab_", 4 ) ) {
		const int tab = atoi( id + 4 );

		if ( tab >= 0 && tab < UI_GroupCount( UI_SET_DEBUG ) ) {
			rml_console_tab = tab;
			rml_console_tabDirty = qtrue;
		}
		return qtrue;
	}

	// A BINDING ROW, which does not change anything when it is activated: it
	// starts waiting, and the next key press is the answer.
	if ( !strncmp( id, "bind_", 5 ) ) {
		const int row = atoi( id + 5 );

		if ( row >= 0 && row < UI_BindCount() ) {
			rml_bindWait = row;
			CL_RmlScheduleRebuild( RML_DIRTY_BINDS, id );

			Com_Printf( "bind: waiting for a key for %s\n",
				UI_BindAt( row )->command );
		}

		return qtrue;
	}

	// A ROW, AN ARROW, OR A SWITCH, and the three are one lookup.
	//
	// "opt_<cvar>" is the row, "less_<cvar>" and "more_<cvar>" are its arrows,
	// "sw_<cvar>" is a toggle's switch. What each does depends on what kind of
	// control the setting has, which is derived rather than declared.
	{
		const char	*cvar = nullptr;
		int			direction = 0;

		if ( !strncmp( id, "sel_", 4 ) ) {
			// Native <select> handles its own dropdown and dispatches "change".
			return qtrue;
		} else if ( !strncmp( id, "opt_", 4 ) ) {
			cvar = id + 4;
		} else if ( !strncmp( id, "sw_", 3 ) ) {
			cvar = id + 3;
		} else if ( !strncmp( id, "less_", 5 ) ) {
			cvar = id + 5;
			direction = -1;
		} else if ( !strncmp( id, "more_", 5 ) ) {
			cvar = id + 5;
			direction = 1;
		}

		if ( cvar ) {
			const uiOption_t *opt = CL_RmlOptionFor( cvar );

			if ( opt ) {
				// A LOCKED ROW IS ANSWERED AND NOT IGNORED. Cvar_Set would
				// refuse a cheat cvar silently and the switch would flip back
				// on its own, which reads as a broken menu rather than as a
				// closed door - so the door is named.
				if ( UI_OptionLocked( opt ) ) {
					Com_Printf( S_COLOR_YELLOW "%s needs cheats: type "
						"devMode 1\n", opt->cvar );	// the switch's real name
					return qtrue;
				}

				if ( direction != 0 ) {
					UI_OptionStep( opt, direction );
					return qtrue;
				}

				// The row itself, or a switch. A TOGGLE FLIPS - with two values
				// there is no extent for a wrap to hide, and a switch that
				// stopped at "off" could never be turned back on by clicking
				// it. Everything else steps FORWARD AND STOPS, which is the
				// same rule its right-hand arrow follows: a row at its last
				// value does nothing, and the dead arrow beside it says why.
				if ( UI_OptionControl( opt ) == UI_CONTROL_TOGGLE ) {
					UI_OptionCycle( opt );
				} else {
					UI_OptionStep( opt, 1 );
				}
				return qtrue;
			}
		}
	}

	return qfalse;
}

// The rows, from the table, into whichever element the document set aside.
//
// Two shapes, and the difference is one argument. The panel is a dozen lines
// read at a glance and headings would make it longer without making it
// clearer; the screen is read one setting at a time and the headings are what
// stop it being a wall. Neither is the table's business, which is why the table
// carries the group name and says nothing about whether it is shown.
static void CL_RmlBuildOptions( Rml::ElementDocument *doc, const char *hostId,
	uiOptionSet_t set, qboolean withGroups, int onlyGroup )
{
	Rml::Element *host = doc->GetElementById( hostId );

	if ( !host ) {
		return;
	}

	Rml::String	html;
	const char	*group = nullptr;

	for ( int i = 0; i < UI_OptionCount( set ); i++ ) {
		const uiOption_t *opt = UI_OptionAt( set, i );

		// One tab's worth, when a tab has been asked for. -1 is every row,
		// which is what the settings screen wants and what the panel wanted
		// before it had tabs.
		if ( onlyGroup >= 0 && UI_GroupOf( set, opt ) != onlyGroup ) {
			continue;
		}

		// LOCKED SAYS WHY IT CANNOT MOVE. Most of the debug list is CVAR_CHEAT
		// and Cvar_Set refuses those while sv_cheats is nought, so without the
		// class the panel would be a column of switches that flip back the
		// instant they are pressed. A style sheet can grey it; the click
		// listener refuses it; and the footnote says what to type.
		const Rml::String lock = UI_OptionLocked( opt ) ? " locked" : "";

		if ( withGroups && opt->group &&
				( !group || strcmp( group, opt->group ) != 0 ) ) {
			group = opt->group;
			html += Rml::String( "<div class=\"group\">" ) +
				CL_RmlEsc( UI_GroupLabel( group ) ) + "</div>";
		}

		// WHICH CONTROL, from the values rather than from a column. See the
		// note in cl_options.h: a setting that gains a third value becomes a
		// stepper without anybody remembering to say so.
		const uiControl_t control = UI_OptionControl( opt );
		const Rml::String name = Rml::String( "<span class=\"name\">" ) +
			CL_RmlEsc( UI_OptionLabel( opt ) ) + ( opt->latched ? "*" : "" ) + "</span>";

		if ( control == UI_CONTROL_RANGE ) {
			// The debug view is a range of twenty-three, so it gets a pair of
			// steppers and no list.
			// Given an id like the others, so the keyboard can land on it.
			// Enter does nothing here - there is no list to advance - and a
			// row the keyboard skips silently is worse than a row it reaches
			// and leaves alone: the first reads as a broken keyboard.
			html += Rml::String( "<div class=\"opt range" ) + lock + "\" id=\"opt_" + opt->cvar +
				"\">" + name + "<span class=\"step\" id=\"dv_prev\">&lt;</span>"
				"<span class=\"value\" id=\"val_" + opt->cvar + "\"> 0 </span>"
				"<span class=\"step\" id=\"dv_next\">&gt;</span></div>";
			continue;
		}

		if ( control == UI_CONTROL_TOGGLE ) {
			// A SWITCH, not the word "on". The state is readable without
			// reading, which is the whole argument for the shape - and the
			// value's name is still there beside it, because a switch alone
			// says on and off and some settings mean something else by them.
			//
			// The knob is a child of the track and moves by a class, so what
			// "on" looks like is style rather than markup.
			html += Rml::String( "<div class=\"opt toggle" ) + lock + "\" id=\"opt_" + opt->cvar +
				"\">" + name +
				"<span class=\"track\" id=\"sw_" + opt->cvar + "\">"
				"<span class=\"knob\"></span></span>"
				"<span class=\"value\" id=\"val_" + opt->cvar + "\">?</span></div>";
			continue;
		}

		if ( control == UI_CONTROL_LIST ) {
			const int count = UI_OptionValueCount( opt );
			const int cur = UI_OptionValueIndex( opt );

			html += Rml::String( "<div class=\"opt list" ) + lock + "\" id=\"opt_" + opt->cvar +
				"\">" + name + "<select class=\"list\" id=\"sel_" + opt->cvar + "\">";
			for ( int j = 0; j < count; j++ ) {
				char word[64];
				if ( !UI_OptionValueAt( opt, j, word, sizeof( word ) ) ) {
					continue;
				}
				const char *lbl = UI_OptionValueLabelAt( opt, j );
				html += Rml::String( "<option value=\"" ) + CL_RmlEsc( word ) + "\"" +
					( j == cur ? " selected" : "" ) + ">" + CL_RmlEsc( lbl ) + "</option>";
			}
			html += "</select></div>";
			continue;
		}

		// A STEPPER, and both arrows carry the cvar so a click knows which row
		// and which direction without the listener walking the tree.
		html += Rml::String( "<div class=\"opt stepper" ) + lock + "\" id=\"opt_" + opt->cvar + "\">" +
			name +
			"<span class=\"step\" id=\"less_" + opt->cvar + "\">&lt;</span>"
			"<span class=\"value\" id=\"val_" + opt->cvar + "\">?</span>"
			"<span class=\"step\" id=\"more_" + opt->cvar + "\">&gt;</span></div>";
	}

	host->SetInnerRML( html );
}

// The values, every frame.
//
// Rebuilt rather than bound. RmlUi has a data binding system and a dozen
// numbers do not need it; what they do need is to be right, and a binding that
// silently stops updating looks exactly like a value that stopped changing.
static void CL_RmlUpdateOptions( Rml::ElementDocument *doc, uiOptionSet_t set,
	qboolean named )
{
	for ( int i = 0; i < UI_OptionCount( set ); i++ ) {
		const uiOption_t	*opt = UI_OptionAt( set, i );
		const char			*id = va( "val_%s", opt->cvar );
		const uiControl_t	control = UI_OptionControl( opt );

		if ( control == UI_CONTROL_RANGE ) {
			CL_RmlSetText( doc, id,
				va( " %s ", Cvar_VariableString( opt->cvar ) ) );
			continue;
		}

		if ( control == UI_CONTROL_LIST ) {
			Rml::Element *el = doc->GetElementById( va( "sel_%s", opt->cvar ) );
			auto *sel = dynamic_cast<Rml::ElementFormControlSelect *>( el );
			if ( sel ) {
				const int index = UI_OptionValueIndex( opt );
				if ( index >= 0 && sel->GetSelection() != index ) {
					sel->SetSelection( index );
				}
			}
			continue;
		}

		CL_RmlSetText( doc, id, named
			? UI_OptionValueLabel( opt )
			: Cvar_VariableString( opt->cvar ) );

		// THE SHAPE OF THE CONTROL FOLLOWS THE VALUE, and it is set here rather
		// than when the row is built because the value moves and the row does
		// not get rebuilt: a switch drawn once at "off" would stay off-looking
		// for as long as the screen is up.
		if ( control == UI_CONTROL_TOGGLE ) {
			Rml::Element *track = doc->GetElementById( va( "sw_%s", opt->cvar ) );

			if ( track ) {
				track->SetClass( "on", Cvar_VariableIntegerValue( opt->cvar ) != 0 );
			}
			continue;
		}

		// AND A DEAD ARROW WHERE THE LIST STOPS. This is the visible half of
		// clamping: without it a stepper at its last value looks like a control
		// that has stopped responding, which is precisely the complaint a
		// wrapping control produces from the other direction.
		{
			const int index = UI_OptionValueIndex( opt );
			const int count = UI_OptionValueCount( opt );

			Rml::Element *less = doc->GetElementById( va( "less_%s", opt->cvar ) );
			Rml::Element *more = doc->GetElementById( va( "more_%s", opt->cvar ) );

			if ( less ) {
				less->SetClass( "dead", index == 0 );
			}
			if ( more ) {
				more->SetClass( "dead", count > 0 && index == count - 1 );
			}
		}
	}

	Rml::Element *apply = doc->GetElementById( "apply" );
	if ( apply ) {
		apply->SetClass( "dead", !UI_OptionNeedsRestart() );
	}
}

static void CL_RmlLocaliseTree( Rml::Element *el );
static const char *CL_RmlText( const char *key );

/*
=================
CL_RmlConnect

The screen between pressing New game and the level being there.

WHAT IT SHOWS THAT THE OLD ONE DID NOT: the words. UI_UpdateConnectionString and
UI_UpdateConnectionMessageString have been called from four places in this client
for as long as it has existed, and what they wrote was read by nothing -
UI_DrawConnect painted a background and stopped. So the game has always known
which retry it is on, and always known what a server said when it refused, and
neither has ever reached a person.

Returns whether it drew. False means the caller does what it did before, which
is what makes this removable one screen at a time.
=================
*/
qboolean CL_RmlConnect( void )
{
	if ( !rml_active || !CL_RmlSpace() ) {
		return qfalse;
	}

	if ( !rml_context ) {
		return qfalse;
	}

	if ( !rml_connect ) {
		if ( rml_connect_tried ) {
			return qfalse;
		}

		rml_connect_tried = qtrue;
		rml_connect = rml_context->LoadDocument(
			CL_RmlDocumentFor( "rml/connect.rml" ) );

		if ( !rml_connect ) {
			Com_Printf( S_COLOR_YELLOW "RmlUi: rml/connect.rml did not load, so "
				"the connection screen is drawn the old way\n" );
			return qfalse;
		}
		CL_RmlLocaliseTree( rml_connect );

		rml_connect->Show();
		Com_Printf( "RmlUi: showing rml/connect.rml\n" );
	}

	CL_RmlSetText( rml_connect, "connect_progress", CL_ConnectProgress() );
	CL_RmlSetText( rml_connect, "connect_message", CL_ConnectMessage() );

	re.Set2DSpace( 1, 0.0f );
	rml_context->Update();
	rml_context->Render();
	re.Set2DSpace( 0, 0.0f );

	return qtrue;
}

/*
=================
CL_RmlConnectDone

The screen goes when the connection does.
=================
*/
void CL_RmlConnectDone( void )
{
	if ( rml_connect ) {
		rml_connect->Close();
		rml_connect = nullptr;
	}

	rml_connect_tried = qfalse;
}

/*
=================
CL_RmlBuildBinds

The controls screen: what a key does, and how to change it.

Rows like every other screen - same class, same id shape - so the keyboard, the
pointer and the bench treat them as rows without knowing what a binding is.
What makes this screen different from the settings list is not the markup: it is
that activating a row does not change anything. It starts WAITING, and the next
key press is the answer.

WHY WAITING IS A MODE AND NOT A DIALOGUE. Every other way of asking "which key"
needs a list of keys to choose from, and the list is the keyboard - a hundred
and fifty entries, most of which nobody has. Pressing the key is the shortest
path and the only one that works for a key this table has never heard of.
=================
*/
/*
=================
CL_RmlBuildFailure

Why the mission failed, in the player's own language.

The reason is a string-package KEY and it arrives in a cvar: the game module
picks one of sixteen - the player died, Jan died, too many allies died - and
writes "@SP_INGAME_MISSIONFAILED_JAN" into ui_missionfailed_text. Which is an
odd channel for it and the right one to keep: the cvar is what the old screen
read, so a game module that has not been rebuilt still says why.
=================
*/
static const char *CL_RmlText( const char *key );

/*
=================
CL_RmlBuildError

What went wrong, on the screen you land on afterwards.

An error drops the player to the front menu and leaves the reason in
com_errorMessage. The old interface popped a dialog over the menu to say it; the
new one has said nothing at all, so every dropped map, missing file and refused
model since the front menu moved has looked like the game deciding to go back to
the menu on its own.

CLEARED WHEN SHOWN, because it is a message and not a state. Left set, it comes
back every time the menu is opened for the rest of the session - which is what
"you have already been told this" looks like from the other side.

ESCAPED, because it is not our text. The message is a printf from anywhere in
the engine and it can hold anything, and inner RML is markup: a message with a
less-than in it would be parsed as a tag and take the rest of the screen with
it. Two characters is all it takes to be safe here.
=================
*/
static void CL_RmlBuildError( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "error" );

	if ( !host ) {
		return;
	}

	const char *message = Cvar_VariableString( "com_errorMessage" );

	if ( !message[0] ) {
		return;
	}

	host->SetInnerRML( CL_RmlEsc( message ) );

	// PRINTED BEFORE THE CVAR IS CLEARED, and that order is the whole of a
	// use-after-free this had until the sanitizer said so.
	//
	// Cvar_VariableString hands back a pointer INTO the cvar - its own string,
	// not a copy - and Cvar_Set frees that string before storing the new one.
	// So clearing the message first and printing it afterwards reads a hundred
	// and sixteen bytes that were handed back to the allocator two calls ago.
	//
	// It fired on every run of this bench and had never been seen: the error
	// screen is drawn whenever a map fails to load, which this fixture does on
	// purpose, and freed memory that nothing has reused yet still holds the
	// text. It printed the right message every time.
	Com_Printf( "RmlUi: the menu is showing an error: %s\n", message );

	Cvar_Set( "com_errorMessage", "" );
}

static void CL_RmlBuildFailure( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "reason" );

	if ( !host ) {
		return;
	}

	const char *key = Cvar_VariableString( "ui_missionfailed_text" );

	// Nothing said is not nothing shown. A screen that came up over a dead
	// player and explained nothing is worse than one that says the least it
	// knows, which is that the mission failed.
	if ( !key[0] ) {
		key = "@SP_INGAME_MISSIONFAILED_UNKNOWN";
	}

	// THE AT-SIGN IS THE GAME'S WAY OF SAYING "this is a key", and it is not
	// part of the key. Left on, every lookup misses and every failed mission
	// explains itself as "@SP_INGAME_MISSIONFAILED_PLAYER" - which the string
	// reader does deliberately, so the screen would have LOOKED right enough to
	// ship.
	host->SetInnerRML( CL_RmlEsc( CL_RmlText( ( key[0] == '@' ) ? key + 1 : key ) ) );
}

static void CL_RmlBuildBinds( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "binds" );

	if ( !host ) {
		return;
	}

	Rml::String	html;
	const char	*group = nullptr;

	for ( int i = 0; i < UI_BindCount(); i++ ) {
		const uiBind_t *bind = UI_BindAt( i );

		if ( bind->group && ( !group || strcmp( group, bind->group ) != 0 ) ) {
			group = bind->group;
			html += Rml::String( "<div class=\"group\">" ) +
				CL_RmlEsc( UI_GroupLabel( group ) ) + "</div>";
		}

		char keys[128];

		UI_BindKeys( bind, keys, sizeof( keys ) );

		// AN EMPTY BINDING IS SAID, not left blank. A row with nothing after it
		// reads as a row that failed to draw, and this screen is mostly rows
		// with nothing after them on a fresh install.
		html += Rml::String( "<div class=\"opt\" id=\"bind_" ) + va( "%i", i ) + "\">"
			"<span class=\"name\">" + CL_RmlEsc( UI_BindLabel( bind ) ) + "</span>"
			"<span class=\"value\" id=\"key_" + va( "%i", i ) + "\">" +
			( keys[0] ? CL_RmlEsc( keys ) : Rml::String( "-" ) ) + "</span></div>";
	}

	host->SetInnerRML( html );
}

/*
=================
CL_RmlBindWaiting

The row that is waiting, marked so the screen can say so.

Set here rather than written into the row when it is built, because the row is
not rebuilt when the waiting starts - and rebuilding it would take the focus off
the row a person just pressed Enter on.
=================
*/
static void CL_RmlBindWaiting( Rml::ElementDocument *doc, int row, qboolean waiting )
{
	if ( !doc || row < 0 ) {
		return;
	}

	Rml::Element *value = doc->GetElementById( va( "key_%i", row ) );

	if ( !value ) {
		return;
	}

	if ( waiting ) {
		value->SetInnerRML( "press a key" );
		value->SetClass( "waiting", true );
		return;
	}

	const uiBind_t	*bind = UI_BindAt( row );
	char			keys[128];

	UI_BindKeys( bind, keys, sizeof( keys ) );

	value->SetInnerRML( keys[0] ? CL_RmlEsc( keys ) : Rml::String( "-" ) );
	value->SetClass( "waiting", false );
}

/*
=================
CL_RmlBindKey

A key press while a row is waiting.

Returns whether it was consumed, which is every key: a screen that is waiting
for a key and lets one through would bind nothing and fire whatever that key
already does, on the screen the person is looking at.

Escape cancels and binds nothing - it is how somebody leaves, and a controls
screen that can eat its own way out is one you edit a config file to escape.
Backspace and delete take the binding away, which is the other thing a person
wants from this screen and the one no list of keys can offer.
=================
*/
static qboolean CL_RmlBindKey( int key )
{
	const int row = rml_bindWait;

	if ( row < 0 ) {
		return qfalse;
	}

	rml_bindWait = -1;

	const uiBind_t *bind = UI_BindAt( row );

	if ( bind ) {
		if ( key == A_BACKSPACE || key == A_DELETE ) {
			UI_BindClear( bind );
		} else if ( key != A_ESCAPE ) {
			UI_BindSet( bind, key );
		} else {
			Com_Printf( "bind: cancelled\n" );
		}
	}

	// The whole screen, because taking a key from one command changes the row
	// that used to have it as well as the row that now does. Preserve focus
	// across CL_RmlCollectRows (which resets rml_menu_row to -1) (UI-98).
	if ( rml_menu ) {
		const int prevRow = rml_menu_row;
		CL_RmlBuildBinds( rml_menu );
		CL_RmlCollectRows( rml_menu );
		CL_RmlFocusById( va( "bind_%i", row ) );
		if ( rml_menu_row < 0 && prevRow >= 0 ) {
			CL_RmlFocusRow( prevRow );
		}
	}

	return qtrue;
}

/*
=================
CL_RmlBuildForce

The Force powers and what they are at, for the screen that spends a point.

PORTED AS IT WAS, deliberately. The retail rule is one point per visit: raise a
power and every other row stops being a button until the point is taken back
again. It is a strange rule - it is a menu that does one thing and then refuses
to do anything else - but it is the rule the campaign was balanced against and
the one the tier screens hand a point to. Making the screen reachable at any
time with a pool of saved points is UI-63, and it is a change to the GAME rather
than to this file.

WHERE THE NUMBERS COME FROM: src/engine/api/loadout.h, which exists precisely so that
this screen does not do what the old one did - reach into svs.clients[0] and
increment the player's power level from the other side of the interface.

WHICH POWERS: whatever the document lists. A row is force_<n> where n is the
engine's own force power number, so Outcast's document leaves out the five
Academy added and neither side needs to know that the other did. The client
fills in the level and the state; it does not decide the contents.

THE SPENT POINT is remembered in ui_forcepower_inc, which is where the old
screen kept it and which the save carries - see CL_CreateGameCvars. Minus one is
"nothing spent yet", which is what FP_UPDATED_NONE meant.
=================
*/
static void CL_RmlBuildForce( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "force" );

	if ( !host ) {
		return;
	}

	loadout_t loadout;

	if ( !CL_LoadoutGet( &loadout ) ) {
		// Said on the screen rather than left blank. This screen is reachable
		// from the front end, where there is no player at all, and a list of
		// powers all at nought would be a lie about a character who does not
		// exist yet.
		host->SetInnerRML( "<div id=\"noforce\">there is no game running</div>" );
		return;
	}

	const int spent = rml_force_spent;

	for ( int power = 0; power < NUM_FORCE_POWERS; power++ ) {
		Rml::Element *row = doc->GetElementById( va( "force_%i", power ) );

		if ( !row ) {
			continue;
		}

		const int level = loadout.powerLevel[power];

		CL_RmlSetText( doc, va( "force_%i_level", power ),
			va( "%i", level ) );

		// THREE CLASSES AND THEY ARE THREE DIFFERENT REASONS a row is not a
		// button, which is why they are not one class called "off":
		//
		//   maxed - this power is already at three
		//   spent - the point went somewhere else this visit
		//   taken - the point went HERE, and this row is the one that can undo
		//
		// A style sheet that wants to draw all three the same can; one that
		// wants to say why can too, and the person reading the screen is
		// entitled to know which of the three it is.
		row->SetClass( "maxed", level >= UI_FORCE_MAX_LEVEL );
		row->SetClass( "spent", spent >= 0 && spent != power );
		row->SetClass( "taken", spent == power );
	}

	// The row that gives it back, present only when there is something to give.
	Rml::Element *undo = doc->GetElementById( "force_undo" );

	if ( undo ) {
		undo->SetClass( "empty", spent < 0 );
	}
}

/*
=================
CL_RmlBuildMissions

The tier hub: which Academy missions this tier offers and which are done.

WHERE THE LIST COMES FROM: THE DISK, by the same rule the GAME already uses to
decide a map is a tier mission. g_target.cpp records a completed level in
tiers_complete only when

    mapname[0] == 't' && mapname[2] == '_' && mapname[1] is 1, 2 or 3

so "t<N>_*" is not a convention this screen invented - it is the campaign's own
definition, written down in the game module, and reading maps/t<N>_*.bsp asks
the same question of the same install.

WHY NOT THE RETAIL MENUS. The mission list lives in ui/tier1.txt and the maps
are hard-coded inside itemDefs in the .menu files - the format this whole change
exists to delete. Keeping a parser for it alive in order to remove it is the one
answer that cannot be right.

WHAT THE DISK CANNOT SAY, and therefore what a small file of ours carries:
which story map follows a tier, how many of its missions unlock that, and a
readable name for each. Absent, the screen still works - it lists what is
installed under the map's own name and offers no follow-on - which is also the
correct behaviour for a mod that added missions and did not describe them.

WHICH TIER: tier_storyinfo, with the ranges the old screen used. They have gaps
- 1 to 4, 7 to 9, 12 to 14 - and the gaps are the story missions between tiers,
so a number inside one is "you are between tiers" rather than an error. When it
is outside all three, the highest tier named in tiers_complete is used, and
failing that the first: a save from before this screen existed still opens on
something.
=================
*/
/*
=================
The campaign file, which carries only what the disk cannot say.

    ext_data/df3_tiers.txt

    tier 1 { next hoth2  required 4 }
    mission t1_sour { title "Corellia" }

THREE FACTS AND NO MORE. Which story map follows a tier, how many of the tier's
missions unlock it, and a readable name for a map. Everything else the screen
needs - which missions exist, which are finished - is already answerable from
the install and from the save, and a second copy of an answer is a second thing
that can be wrong.

ABSENT IS A VALID ANSWER. Without the file the hub lists what is installed under
the maps' own names and offers no way onward, which is exactly right for a mod
that added missions and did not describe them.

Read once and kept. It is four lines of a file; re-reading it per screen would
be a disk touch per keypress on a screen that has a list in it.

The parsing itself is in src/core/campaign.cpp, with no engine in it, so
that tests/campaign_test.cpp can hand it a file that stops in the middle of a
block. Everything this screen asks of the campaign is a decision about strings,
and every one of them has a way of being wrong that looks like a working screen.
=================
*/
static qboolean			rml_campaign_logged;

static const df3Campaign_t *CL_RmlCampaign( void )
{
	const df3Campaign_t *campaign = &DF3_GameDesc()->campaign;

	if ( !rml_campaign_logged ) {
		rml_campaign_logged = qtrue;
		if ( campaign->tierCount > 0 || campaign->nameCount > 0 ) {
			Com_Printf( "missions: campaign file read, %i tier(s), %i name(s)\n",
				campaign->tierCount, campaign->nameCount );
		} else {
			Com_Printf( "missions: no campaign section in game.dfscript, so the hub shows "
				"map names and no way onward\n" );
		}
	}

	return campaign;
}

static int CL_RmlCurrentTier( void )
{
	const df3Campaign_t *campaign = CL_RmlCampaign();
	int tier = DF3_CampaignTierFromStory(
		campaign, Cvar_VariableIntegerValue( "tier_storyinfo" ) );

	if ( !tier ) {
		char done[2048];

		Cvar_VariableStringBuffer( "tiers_complete", done, sizeof( done ) );
		tier = DF3_CampaignHighestTier( campaign, done );
	}

	return tier ? tier : 1;
}

// How many of a tier's missions open the way onward. "The file did not say" has
// to be UNREACHABLE rather than "always": a hub that offered the next story map
// before a single mission was played would let a player walk past the tier
// without noticing it existed.
static int CL_RmlTierRequired( int tier )
{
	const df3Campaign_t *campaign = CL_RmlCampaign();

	if ( tier <= 0 || tier >= DF3_CAMPAIGN_TIERS ||
			campaign->required[tier] <= 0 ) {
		return 0x7fffffff;
	}

	return campaign->required[tier];
}

static void CL_RmlBuildGames( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "games" );
	if ( !host ) {
		return;
	}

	df3DiscoveredGame_t games[16];
	const int count = Com_ListDiscoveredGames( games, 16 );
	Rml::String html;

	if ( count <= 0 ) {
		html = Rml::String( "<div id=\"nogames\">" ) +
			CL_RmlEsc( CL_RmlText( "ENGINE_UI_NO_GAMES" ) ) + "</div>";
	} else {
		for ( int i = 0; i < count; i++ ) {
			const bool active = Com_GameChosen() && Q_stricmp( Com_GameId(), games[i].id ) == 0;
			html += Rml::String( "<div class=\"opt" ) + ( active ? " active" : "" ) +
				"\" id=\"game_" + CL_RmlEsc( games[i].id ) + "\">" +
				CL_RmlEsc( games[i].title ) + "</div>";
		}
	}

	host->SetInnerRML( html );

	if ( !Com_GameChosen() ) {
		Rml::Element *back = doc->GetElementById( "back" );
		if ( back && back->GetParentNode() ) {
			back->GetParentNode()->RemoveChild( back );
		}
	}

	Com_Printf( "games: %i game(s) listed\n", count );
}

static void CL_RmlBuildMissions( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "missions" );

	if ( !host ) {
		return;
	}

	const int	tier = CL_RmlCurrentTier();
	char		completed[2048];
	char		list[8192];

	Cvar_VariableStringBuffer( "tiers_complete", completed, sizeof( completed ) );

	int count = FS_GetFileList( "level", ".dfw", list, sizeof( list ) );
	if ( count <= 0 ) {
		count = FS_GetFileList( "maps", ".bsp", list, sizeof( list ) );
	}

	Rml::String	html;
	const char	*name = list;
	int			shown = 0, done = 0;

	for ( int i = 0; i < count; i++ ) {
		const int len = (int)strlen( name );
		char base[MAX_QPATH];

		if ( df3::rml_strip_ext_fits( name, 4, base, sizeof( base ) ) ) {
			if ( DF3_CampaignTierOf( CL_RmlCampaign(), base ) == tier ) {
				const qboolean finished = DF3_TierDone( completed, base ) ? qtrue : qfalse;

				html += Rml::String( "<div class=\"opt" ) +
					( finished ? " done" : "" ) + "\" id=\"map_" + CL_RmlEsc( base ) + "\">"
					"<span class=\"name\">" +
					CL_RmlEsc( CL_RmlText( DF3_CampaignName( CL_RmlCampaign(), base ) ) ) +
					"</span>"
					"<span class=\"value\">" +
					( finished ? "done" : "" ) + "</span></div>";
				shown++;

				if ( finished ) {
					done++;
				}
			}
		}

		name += len + 1;
	}

	if ( !shown ) {
		// Said outright. An empty tier and a tier whose maps are not installed
		// look the same on screen, and one of them is a broken install.
		html = "<div id=\"nomissions\">no missions for this tier are installed</div>";
	}

	host->SetInnerRML( html );

	CL_RmlSetText( doc, "tier_name", va( "Tier %i", tier ) );
	CL_RmlSetText( doc, "tier_progress", va( "%i of %i finished", done, shown ) );

	// The way on, where the campaign file says there is one and enough of the
	// tier is behind you.
	Rml::Element *onward = doc->GetElementById( "tier_next" );

	if ( onward ) {
		const char	*next = CL_RmlCampaign()->next[
			( tier > 0 && tier < DF3_CAMPAIGN_TIERS ) ? tier : 0];
		const int	needed = CL_RmlTierRequired( tier );
		const qboolean	open = ( next[0] && done >= needed ) ? qtrue : qfalse;

		onward->SetClass( "empty", !open );

		if ( open ) {
			onward->SetId( va( "map_%s", next ) );

			// AND NAMED, but only where the file gave it a name.
			//
			// DF3_CampaignName answers with the map's own name when nobody
			// described it, and "hoth2" is a worse label on this row than the
			// sentence the document already has - it is the one row on the
			// screen that is not a mission, and a raw map name there reads as a
			// mission nobody titled. So the row keeps the document's words
			// unless the campaign file had something better to say.
			const char *title = DF3_CampaignName( CL_RmlCampaign(), next );

			if ( strcmp( title, next ) != 0 ) {
				onward->SetInnerRML( CL_RmlEsc( CL_RmlText( title ) ) );
			}
		}
	}

	Com_Printf( "missions: tier %i, %i mission(s), %i finished\n",
		tier, shown, done );
}

/*
=================
CL_RmlBuildMoves

What the player can do, and a character doing it.

PORTED AS IT WAS. Six groups - acrobatics and one per sabre style - and up to
sixteen moves in each, with the animation played on a preview. The table is in
src/client/cl_moves.cpp, moved from the old interface without a change, so that
rearranging the screen later is a separate change from moving it.

TWO LISTS AND ONE PREVIEW, which is the shape the character screen already uses:
the group is a row, the move is a row, and the preview is an element that reads
attributes. The client sets the attributes; it does not know what a sabre style
is and does not need to.

The state is two numbers and they live here rather than in cvars. A screen's
cursor is not something a save should carry, and the old screen kept the same
two in its own struct.
=================
*/
static void CL_RmlBuildMoves( Rml::ElementDocument *doc )
{
	Rml::Element *groups = doc->GetElementById( "movegroups" );

	if ( !groups ) {
		return;
	}

	// The groups.
	Rml::String html;

	for ( int i = 0; i < CL_MoveGroupCount(); i++ ) {
		html += Rml::String( "<div class=\"opt" ) +
			( i == rml_moveGroup ? " current" : "" ) +
			"\" id=\"movegroup_" + std::to_string( i ) + "\">" +
			CL_RmlEsc( CL_RmlText( CL_MoveGroupTitle( i ) ) ) + "</div>";
	}

	groups->SetInnerRML( html );

	// And the moves in the one that is current.
	Rml::Element *host = doc->GetElementById( "moves" );

	if ( host ) {
		const int count = CL_MoveCount( rml_moveGroup );

		html.clear();

		for ( int i = 0; i < count; i++ ) {
			html += Rml::String( "<div class=\"opt" ) +
				( i == rml_move ? " current" : "" ) +
				"\" id=\"move_" + std::to_string( i ) + "\">" +
				CL_RmlEsc( CL_RmlText( CL_MoveTitle( rml_moveGroup, i ) ) ) + "</div>";
		}

		if ( !count ) {
			// A group with nothing in it. Said, because an empty list and a
			// list that failed to build look the same.
			html = "<div id=\"nomoves\">no moves in this group</div>";
		}

		host->SetInnerRML( html );
	}

	CL_RmlSetText( doc, "move_desc",
		CL_RmlText( CL_MoveDesc( rml_moveGroup, rml_move ) ) );

	// THE PREVIEW, told what to wear and what to do.
	//
	// The character is the player's own - the same four settings the character
	// screen writes - because the whole point of the screen is seeing YOUR
	// character do it. The animation is the move's, or the group's stance when
	// there is no move.
	Rml::Element *preview = doc->GetElementById( "preview" );

	if ( preview ) {
		const char *model = Cvar_VariableString( "g_char_model" );

		preview->SetAttribute( "model",
			va( "models/players/%s/model.glm", model ) );
		preview->SetAttribute( "skin",
			va( "models/players/%s/|%s|%s|%s", model,
				Cvar_VariableString( "g_char_skin_head" ),
				Cvar_VariableString( "g_char_skin_torso" ),
				Cvar_VariableString( "g_char_skin_legs" ) ) );

		const char *anim = CL_MoveAnim( rml_moveGroup, rml_move );

		preview->SetAttribute( "anim",
			anim[0] ? anim : CL_MoveGroupAnim( rml_moveGroup ) );
	}

	Com_Printf( "moves: group %i \"%s\", %i move(s), showing %i\n",
		rml_moveGroup, CL_MoveGroupTitle( rml_moveGroup ),
		CL_MoveCount( rml_moveGroup ), rml_move );
}

/*
=================
CL_RmlBuildSaves

The list of saved games, from the directory rather than from a table.

The first list on any of these screens whose contents the engine does not know
until it looks. What makes it different from the settings list is not the
markup - it is a row per file, with the same class and the same id shape as
every other row, so the keyboard, the pointer and the bench all treat it as
rows without knowing what a save is.

"current" is skipped: it is the engine's working file, not a game anybody saved.
A file whose comment will not read is skipped too, and that is the reason this
asks for the comment at all rather than listing names - a truncated or
half-written save is a file that exists and cannot be loaded, and a menu that
offers it is a menu that fails when it is used.
=================
*/
static void CL_RmlBuildSaves( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "saves" );

	if ( !host ) {
		return;
	}

	// What a row on THIS screen means, from the document. The same list of
	// files is a list of games to load on one screen and a list of slots to
	// write over on another, and the difference is one word in the markup
	// rather than a second copy of this function.
	const Rml::String action = host->GetAttribute<Rml::String>( "action", "load" );

	char	list[8192];
	char	comment[iSG_COMMENT_SIZE];
	char	mapName[iSG_MAPCMD_SIZE];

	const int count = FS_GetFileList( "saves", ".sav", list, sizeof( list ) );

	const char *name = list;

	Rml::String	html;
	int			shown = 0;

	for ( int i = 0; i < count; i++ ) {
		const int len = (int)strlen( name );
		char base[MAX_QPATH];

		if ( df3::rml_strip_ext_fits( name, 4, base, sizeof( base ) ) ) {
			if ( Q_stricmp( base, "current" ) != 0 &&
					SG_GetSaveGameComment( base, comment, mapName ) != 0 ) {
				html += Rml::String( "<div class=\"opt\" id=\"" ) +
					CL_RmlEsc( action.c_str() ) + "_" + CL_RmlEsc( base ) + "\">"
					"<span class=\"name\">" + CL_RmlEsc( comment ) + "</span>"
					"<span class=\"value\">" + CL_RmlEsc( mapName ) + "</span></div>";
				shown++;
			}
		}

		name += len + 1;
	}

	if ( !shown ) {
		// Said outright, because an empty list and a list that failed to build
		// look exactly alike on screen.
		html = "<div id=\"nosaves\">no saved games</div>";
	}

	host->SetInnerRML( html );
}

/*
=================
CL_RmlBuildDatapad

The datapad, laid out from what the client game answered rather than drawn by it.

Four pages and a status line, and every one of them is rows - the same class and
the same id shape as a settings row or a saved game, so the keyboard, the pointer
and the bench treat them as rows without knowing what an objective is.

WHICH PAGE is a property of the DOCUMENT, not of a flag here: the host element
says which list it wants, so a screen that shows all four at once and a screen
that shows one at a time are the same code. cl_datapadPage is only what the tabs
set when there is one host.

The state is asked for ONCE per build. It is a snapshot of a moment, which is
what a screen is, and the alternative - asking per row - would let the answer
change halfway down the list.
=================
*/
static int	rml_datapadPage;

static void CL_RmlBuildDatapad( Rml::ElementDocument *doc );
static void CL_RmlBuildCharacter( Rml::ElementDocument *doc );

/*
=================
CL_RmlSetDatapadPage

A tab, which rebuilds the list and nothing else.

The document is NOT reloaded. Reloading it is the obvious way to change what a
screen shows and it throws away the focus, the scroll position and the pointer's
idea of what it is over - which on a screen whose whole purpose is reading a long
list of objectives is the wrong four things to lose.
=================
*/
static void CL_RmlSetDatapadPage( int page )
{
	if ( page == rml_datapadPage ) {
		return;
	}

	rml_datapadPage = page;

	if ( rml_menu ) {
		CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD );
	}
}

static const char *CL_RmlText( const char *key )
{
	if ( !key || !key[0] ) {
		return "";
	}

	// Loud miss (logged once) + key shown on screen when absent (FMT-11).
	return SE_GetStringOrKey( key );
}

static void CL_RmlLocaliseTree( Rml::Element *el )
{
	if ( !el ) {
		return;
	}
	const Rml::String key = el->GetAttribute<Rml::String>( "data-l10n", "" );
	if ( !key.empty() ) {
		el->SetInnerRML( CL_RmlEsc( CL_RmlText( key.c_str() ) ) );
		return;
	}
	const int numChildren = el->GetNumChildren();
	for ( int i = 0; i < numChildren; i++ ) {
		CL_RmlLocaliseTree( el->GetChild( i ) );
	}
}

static Rml::String CL_RmlEntryRows( const char *prefix, const datapadEntry_t *entries,
	int count, qboolean showLevel )
{
	Rml::String html;

	for ( int i = 0; i < count; i++ ) {
		const datapadEntry_t *e = &entries[i];

		html += Rml::String( "<div class=\"opt" ) + ( e->enabled ? "" : " disabled" ) +
			"\" id=\"" + prefix + "_" + va( "%i", e->index ) + "\">";

		if ( e->icon[0] ) {
			html += Rml::String( "<div class=\"icon\" style=\"decorator: image(" ) +
				CL_RmlEsc( e->icon ) + ");\"></div>";
		}

		html += Rml::String( "<span class=\"name\">" ) + CL_RmlEsc( CL_RmlText( e->key ) ) + "</span>";

		if ( showLevel ) {
			html += Rml::String( "<span class=\"value\">" ) + va( "%i", e->level ) + "</span>";
		} else if ( e->ammo >= 0 ) {
			html += Rml::String( "<span class=\"value\">" ) + va( "%i", e->ammo ) + "</span>";
		} else if ( e->level > 1 ) {
			html += Rml::String( "<span class=\"value\">" ) + va( "%i", e->level ) + "</span>";
		}

		if ( e->keyLevel[0] ) {
			html += Rml::String( "<div class=\"desc\">" ) + CL_RmlEsc( CL_RmlText( e->keyLevel ) ) + "</div>";
		}

		html += "</div>";
	}

	return html;
}

static void CL_RmlBuildDatapad( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "datapad" );

	if ( !host ) {
		return;
	}

	// One call, and it is the whole of what the client game has to say. See
	// src/engine/api/datapad.h. The five drawing entry points it replaces are still
	// exported by the game module and nothing calls them any more; their
	// ordinals are held rather than removed, for the same reason cg_public.h's
	// retired traps are.
	static datapadState_t state;

	memset( &state, 0, sizeof( state ) );
	VM_Call( CG_GET_DATAPAD_STATE, (intptr_t)&state );

	if ( state.version != DATAPAD_VERSION ) {
		// Said rather than drawn empty. A mod built against an older contract
		// is a real thing to run into, and a blank datapad would look like a
		// player who owns nothing.
		host->SetInnerRML( Rml::String( "<div id=\"nodatapad\">this game module "
			"answers datapad version " ) + va( "%i", state.version ) +
			", and this engine asks for " + va( "%i", DATAPAD_VERSION ) + "</div>" );
		return;
	}

	const Rml::String page = host->GetAttribute<Rml::String>( "page",
		( rml_datapadPage == 1 ) ? "weapons" :
		( rml_datapadPage == 2 ) ? "force" :
		( rml_datapadPage == 3 ) ? "inventory" : "objectives" );

	Rml::String html;

	if ( page == "weapons" ) {
		html = CL_RmlEntryRows( "weapon", state.weapons, state.weaponCount, qfalse );
	} else if ( page == "force" ) {
		html = CL_RmlEntryRows( "force", state.force_powers, state.forceCount, qtrue );
	} else if ( page == "inventory" ) {
		html = CL_RmlEntryRows( "item", state.inventory, state.inventoryCount, qfalse );
	} else {
		for ( int i = 0; i < state.objectiveCount; i++ ) {
			const char *mark =
				( state.objectives[i].status == DATAPAD_OBJ_SUCCEEDED ) ? "done" :
				( state.objectives[i].status == DATAPAD_OBJ_FAILED ) ? "failed" : "open";

			html += Rml::String( "<div class=\"opt " ) + mark + "\" id=\"objective_" +
				va( "%i", i ) + "\"><span class=\"name\">" +
				CL_RmlEsc( state.objectives[i].text ) + "</span></div>";
		}

		// SAID, not dropped. A screen quietly missing the objective the player
		// is looking for is worse than one that admits it cannot show it.
		if ( state.objectivesDropped ) {
			html += Rml::String( "<div id=\"objectives_dropped\">" ) +
				va( "%i", state.objectivesDropped ) + " more not shown</div>";
		}
	}

	if ( html.empty() ) {
		html = "<div id=\"nodatapad\">nothing here</div>";
	}

	host->SetInnerRML( html );

	// The status line, where a document asks for one. Separate from the list
	// because it is true on every page.
	Rml::Element *status = doc->GetElementById( "datapad_status" );

	if ( status ) {
		status->SetInnerRML( Rml::String(
			"<span class=\"name\">health</span><span class=\"value\">" ) +
			va( "%i/%i", state.health, state.maxHealth ) + "</span>"
			"<span class=\"name\">armour</span><span class=\"value\">" +
			va( "%i", state.armor ) + "</span>"
			"<span class=\"name\">force</span><span class=\"value\">" +
			va( "%i/%i", state.force, state.maxForce ) + "</span>" );
	}

	Com_Printf( "RmlUi: datapad %s, %i objective(s), %i weapon(s), %i power(s), %i item(s)\n",
		page.c_str(), state.objectiveCount, state.weaponCount,
		state.forceCount, state.inventoryCount );
}

/*
=================
CL_RmlColoured

One console row - "^1red ^7white" - as spans a style sheet can colour.

The colours themselves are NOT here. They are eight rules in console.rml, so
that somebody who cannot read the console on a bright monitor edits a stylesheet
rather than rebuilding the engine.
=================
*/
static void CL_RmlColoured( const char *line, Rml::String &out )
{
	int		colour = 7;
	qboolean open = qfalse;
	char	run[MAX_STRING_CHARS];
	int		len = 0;

	for ( ;; )
	{
		const qboolean end = ( *line == '\0' ) ? qtrue : qfalse;
		const qboolean code = ( !end && line[0] == Q_COLOR_ESCAPE && line[1] )
			? qtrue : qfalse;

		if ( end || code )
		{
			if ( len > 0 )
			{
				run[len] = '\0';

				if ( !open )
				{
					out += Rml::String( "<span class=\"c" )
						+ Rml::String( 1, (char)( '0' + ( colour & 7 ) ) )
						+ "\">";
					open = qtrue;
				}

				CL_RmlEscape( run, out );
				len = 0;
			}

			if ( open )
			{
				out += "</span>";
				open = qfalse;
			}

			if ( end )
			{
				break;
			}

			colour = ColorIndex( line[1] );
			line += 2;
			continue;
		}

		if ( len < (int)sizeof( run ) - 1 )
		{
			run[len++] = *line;
		}
		line++;
	}

	// An empty row still has to be a row. Without this an empty line collapses
	// and the scrollback closes up behind it, so a message that was printed
	// with a blank line either side of it - which is how the engine separates
	// its reports - reads as part of whatever came before.
	if ( out.empty() )
	{
		out += "&nbsp;";
	}
}

/*
=================
WHICH DOCUMENT IS ON TOP, said once instead of falling out of load order.

RmlUi draws documents in the order they were loaded unless something says
otherwise, and for most of this project's life that was the right order by
accident: the menu was rarely up while a diagnostic panel was, so whichever
loaded last was the one being looked at.

It stopped being an accident when the front menu became the only interface and
started standing up by itself the moment nothing else is on screen. The menu is
built after the inspector and after the test document, so it loaded last and
covered both - the inspector reported itself in the top left, which is where an
element right-aligned in a document nobody can see reports itself, and the test
document reported no pixels at all.

So the order is a number now, and it is the order of INTEREST rather than of
loading: the screen a person navigates, the diagnostics over it, and the console
over everything, because the console is what is read when the rest has failed.
=================
*/
#define RML_Z_MENU		"0"
#define RML_Z_TEST		"50"
#define RML_Z_INSPECTOR	"100"
#define RML_Z_CONSOLE	"200"

// UNDER EVERYTHING, and negative rather than small: the menu sits at zero, and
// a display that is part of the world has to be beneath a screen that is over
// it. The pause menu covering the head-up display is the correct picture.
#define RML_Z_HUD		"-100"
// ABOVE the head-up display and below everything else. The overlay is a
// momentary thing the player has asked for; it may cover a corner of the
// display while it is up, and it must not cover the menu or the console.
#define RML_Z_SELECT	"-90"
// ABOVE the HUD and selector, BELOW pause menus and console (UI-08).
#define RML_Z_SUBTITLES	"-80"

/*
=================
CL_RmlConsole

The console, drawn as a document. See the note beside rml_console.

Rebuilt every frame while it is open, and that is affordable for the reason the
whole thing is affordable: it is thirty rows of text on a panel a person is
looking at instead of playing. What it buys is that there is no second copy of
the scrollback to keep in step with the first, and the first is the one condump
writes and the resize reflows.
=================
*/
/*
=================
CL_RmlBuildTabs

The tab strip, from the same table the rows come from.

Which tab is current is marked with a class rather than with a style written
here, for the reason every other decision in these documents went the same way:
what a current tab LOOKS like is a stylesheet edit, and a colour set from C++ is
a colour nobody can change without a compiler.
=================
*/
static void CL_RmlBuildTabs( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "tabs" );

	if ( !host ) {
		return;
	}

	Rml::String html;

	for ( int i = 0; i < UI_GroupCount( UI_SET_DEBUG ); i++ ) {
		const char *group = UI_GroupAt( UI_SET_DEBUG, i );

		if ( !group ) {
			continue;
		}

		html += Rml::String( "<div class=\"tab" ) +
			( i == rml_console_tab ? " current" : "" ) +
			"\" id=\"tab_" + va( "%i", i ) + "\">" + CL_RmlEsc( UI_GroupLabel( group ) ) +
			"</div>";
	}

	host->SetInnerRML( html );
}

static void CL_RmlConsole( void )
{
	if ( !rml_context )
	{
		return;
	}

	if ( !rml_console )
	{
		if ( rml_console_tried )
		{
			return;
		}

		rml_console_tried = qtrue;
		rml_console = rml_context->LoadDocument( "rml/console.rml" );

		if ( !rml_console )
		{
			// Not an error and not silence either. The old console is drawing
			// this very message, which is the whole reason it is still here.
			Com_Printf( S_COLOR_YELLOW "RmlUi: rml/console.rml did not load, so the "
				"console is drawn the old way\n" );
			return;
		}
		CL_RmlLocaliseTree( rml_console );

		CL_RmlBuildTabs( rml_console );
		CL_RmlBuildOptions( rml_console, "options", UI_SET_DEBUG, qfalse, rml_console_tab );
		rml_console->AddEventListener( "click", &rml_listener );
		rml_console->SetProperty( "z-index", RML_Z_CONSOLE );
		rml_console->Show();
	}

	// THE SLIDE, and both halves of it ride on one number.
	//
	// con_height and the animation belong to the console, so nothing here keeps
	// a second idea of how far open it is - it asks. The console drops from the
	// top and the panel comes in from the right, together, because they are one
	// thing opened with one key and two animations that agreed most of the time
	// would be worse than either.
	// TWO NUMBERS, and they are not the same one. The height of the console is
	// a fraction of the SCREEN - it slides to con_height, a half by default -
	// while the drawer wants shut to be 0 and open to be 1. Using the first for
	// both left the drawer stopped halfway with its right-hand half outside the
	// screen; see the note on Con_OpenFraction.
	const float height = Con_DisplayFrac();
	const float open = Con_OpenFraction();

	// SIXTEEN REAL PIXELS, whatever the monitor is.
	//
	// A size written in a style sheet is a size in the units the document is
	// laid out in, and the same number is a different number of pixels on every
	// screen. Twelve of them read as twelve on the bench, which draws at
	// 1280x720, and as forty-eight on a 2560-wide monitor - which is what a
	// person saw and reasonably called four times too big.
	//
	// So the number is worked out here rather than written there, and it is
	// worked out from the SPACE rather than from a 4:3 frame: this used to
	// derive the ratio from a fitted rectangle four units wide for every three
	// of height, and there is no such rectangle any more. The space covers the
	// window, so one unit is vidHeight / spaceH real pixels on both axes.
	//
	// It is set on the body and inherited, so a rule that wants to be bigger or
	// smaller says so in ems in the style sheet and stays right on every screen.
	const float unitsPerPixel = ( cls.glconfig.vidHeight > 0 && rml_spaceH > 0.0f )
		? ( rml_spaceH / (float)cls.glconfig.vidHeight ) : 1.0f;

	rml_console->SetProperty( "font-size",
		va( "%.2fpx", (float)CON_RML_TEXT_PIXELS * unitsPerPixel ) );

	// And the drawer, for the same reason and by the same arithmetic. Left as a
	// number of frame units it would be a fixed FRACTION of the screen - thirty
	// per cent of it - and thirty per cent of a wide monitor holding
	// sixteen-pixel text is mostly empty drawer.
	const float panelWidth = (float)CON_RML_PANEL_PIXELS * unitsPerPixel;

	Rml::Element *box = rml_console->GetElementById( "console" );

	if ( box )
	{
		box->SetProperty( "height", va( "%.2f%%", height * 100.0f ) );

		// And its right edge follows the drawer, so a line of text never runs
		// underneath the panel while the panel is still on its way in - and
		// runs the whole width when there is no drawer, which is the point of
		// turning developer mode off.
		box->SetProperty( "right", va( "%.2fpx", panelWidth * open ) );
	}

	// NOTHING GATES THE DRAWER HERE, and the two versions this went through are
	// worth one line: it first drew the rows greyed while cheats were off, then
	// slid the panel off the edge with the rows still in it - which the lane
	// caught by asking for one of them and getting a rectangle back. Both were
	// half measures. Con_ToggleConsole_f will not OPEN the console outside
	// developer mode now, so there is no state in which this panel exists and
	// its switches do not work.
	Rml::Element *panel = rml_console->GetElementById( "panel" );

	if ( panel )
	{
		panel->SetProperty( "width", va( "%.2fpx", panelWidth ) );
		panel->SetProperty( "right", va( "%.2fpx", -panelWidth * ( 1.0f - open ) ) );
	}

	Rml::Element *scrollback = rml_console->GetElementById( "scrollback" );

	if ( scrollback )
	{
		Rml::String	html;
		char		line[MAX_STRING_CHARS];

		// Newest last, so the text reads downwards and the input line is
		// directly under the last thing printed. The buffer is walked from the
		// bottom because that is how it scrolls; the order is reversed here.
		Rml::String rows[CON_RML_ROWS];
		int count = 0;

		for ( int i = 0; i < CON_RML_ROWS; i++ )
		{
			if ( !Con_RowFromBottom( i, line, sizeof( line ) ) )
			{
				break;
			}

			CL_RmlColoured( line, rows[count++] );
		}

		if ( Con_IsBackscrolled() )
		{
			html += "<p><span class=\"c3\">^^^ scrolled back ^^^</span></p>";
		}

		while ( count > 0 )
		{
			html += "<p>";
			html += rows[--count];
			html += "</p>";
		}

		scrollback->SetInnerRML( html );
	}

	Rml::Element *input = rml_console->GetElementById( "input" );

	if ( input )
	{
		Rml::String html = "<span id=\"prompt\">] </span>";

		CL_RmlEscape( g_consoleField.buffer, html );

		// The cursor is a character rather than a caret, because the field this
		// draws is the engine's own and it has no notion of a caret - it has a
		// byte offset. Drawing it at the end is what the old console did while
		// the offset was elsewhere, and that was wrong in the same way; here it
		// is at least honest about being a block on the end.
		html += "<span id=\"cursor\">_</span>";

		input->SetInnerRML( html );
	}

	if ( rml_console_tabDirty ) {
		rml_console_tabDirty = qfalse;
		CL_RmlBuildTabs( rml_console );
		CL_RmlBuildOptions( rml_console, "options", UI_SET_DEBUG, qfalse, rml_console_tab );
	}

	CL_RmlSetText( rml_console, "fps",
		va( "%i", (int)( 1000000.0 / (double)( cls.frametime > 0 ? cls.frametime : 1 ) ) ) );

	CL_RmlUpdateOptions( rml_console, UI_SET_DEBUG, qfalse );
}

static void CL_RmlInspector( void )
{
	if ( !rml_context ) {
		return;
	}

	if ( !rml_inspector ) {
		rml_inspector = rml_context->LoadDocument( "rml/inspector.rml" );

		if ( !rml_inspector ) {
			Com_Printf( S_COLOR_RED "RmlUi: rml/inspector.rml did not load\n" );
			Cvar_Set( "cl_inspector", "0" );
			return;
		}
		CL_RmlLocaliseTree( rml_inspector );

		CL_RmlBuildOptions( rml_inspector, "options", UI_SET_DEBUG, qfalse, -1 );
		rml_inspector->AddEventListener( "click", &rml_listener );
		rml_inspector->SetProperty( "z-index", RML_Z_INSPECTOR );
		rml_inspector->Show();
		Com_Printf( "RmlUi: inspector shown, %i debug switch(es)\n", UI_OptionCount( UI_SET_DEBUG ) );
	}

	CL_RmlSetText( rml_inspector, "fps",
		va( "%i", (int)( 1000000.0 / (double)( cls.frametime > 0 ? cls.frametime : 1 ) ) ) );

	// Raw values: this is the panel somebody reads while debugging, and
	// "shadow filter 4" says more there than "shadow filter 4x" would.
	CL_RmlUpdateOptions( rml_inspector, UI_SET_DEBUG, qfalse );
}

/*
=================
CL_RmlClick_f

A click at a place, from the console.

This exists for the bench, and it is honest about what it does and does not
cover: everything from the context's hit test down - which element was under the
point, which listener fires, which cvar moves - and nothing above it, because it
calls the context itself.

THE SEAM IT NAMES IS NOW CROSSED BY inspector_point, above, which aims at an
element and hands the delta to IN_PushMouseDelta - into SDL's own queue, back out
of SDL_PollEvent, through Sys_QueEvent, CL_MouseEvent, CL_MouseOwner and
CL_RmlMouseMove. That is the route a person has, and UI-60 lived on it for five
days because nothing here took it.

Both are kept and both are used. This one is cheap and says nothing about
routing; that one is the whole path and costs a frame of waiting, because
SDL_PushEvent queues the event and IN_ProcessEvents drains it at the top of the
next frame. A lane that clicks fifty rows wants this; a lane that asks whether a
person could click at all wants that.
=================
*/
static void CL_RmlClick_f( void )
{
	// Whichever document is up. The inspector first, because it is on top of
	// the screen when both are, and a click at a point would reach it first
	// too - a lookup order that disagreed with the drawing order would be a
	// command that clicks something other than what the pointer would.
	// Whichever document is up, in the order they are drawn. The console is
	// last on screen and therefore first here: a lookup order that disagreed
	// with the drawing order would be a command that clicks something other
	// than what the pointer would.
	Rml::ElementDocument *doc = rml_console ? rml_console
		: ( rml_inspector ? rml_inspector : rml_menu );

	if ( !rml_context || !doc ) {
		Com_Printf( "no document is up\n" );
		return;
	}

	int x, y;

	if ( Cmd_Argc() == 2 ) {
		// By element, which is what the bench uses. Asking the document where a
		// row IS beats writing the number down: a row moves when a setting is
		// added above it, and a lane that clicks a coordinate would then click
		// its neighbour and pass - the wrong setting changing is still a
		// setting changing.
		Rml::Element *element = doc->GetElementById( Cmd_Argv( 1 ) );

		// The other document, if the first one does not have it. Both can be
		// up at once and the ids do not collide, so "which document" is not a
		// question the caller should have to answer.
		if ( !element && doc == rml_inspector && rml_menu ) {
			element = rml_menu->GetElementById( Cmd_Argv( 1 ) );
		}

		if ( !element ) {
			Com_Printf( "inspector_click: no element \"%s\"\n", Cmd_Argv( 1 ) );
			return;
		}

		// Border box for BOTH, or the two halves describe different
		// rectangles. GetAbsoluteOffset defaults to the CONTENT box while the
		// size below is the border box, so a row with four units of horizontal
		// padding reported a rectangle four units to the right of the one it
		// paints - invisible until a check made from those numbers is asked to
		// hold for every pixel, and then it is 112 pixels along the left edge.
		const Rml::Vector2f pos = element->GetAbsoluteOffset( Rml::BoxArea::Border );
		const Rml::Vector2f size = element->GetBox().GetSize( Rml::BoxArea::Border );

		x = (int)( pos.x + size.x * 0.5f );
		y = (int)( pos.y + size.y * 0.5f );

		// Where the document thinks the element is, in the 640x480 the
		// document is laid out in. Printed because a row in the wrong place is
		// the commonest way a screen is wrong, and reading it off a screenshot
		// means converting through the fitted rectangle by hand - which is how
		// an afternoon went once, on arithmetic that turned out to be the
		// wrong arithmetic rather than the wrong layout.
		Com_Printf( "inspector_click: %s at %i,%i %ix%i\n", Cmd_Argv( 1 ),
			(int)pos.x, (int)pos.y, (int)size.x, (int)size.y );
	}
	else if ( Cmd_Argc() == 3 ) {
		x = atoi( Cmd_Argv( 1 ) );
		y = atoi( Cmd_Argv( 2 ) );
	}
	else {
		Com_Printf( "usage: inspector_click <x> <y> | <element id>\n" );
		return;
	}

	rml_context->ProcessMouseMove( x, y, 0 );

	// WHAT IS ACTUALLY UNDER THE POINT, named before the click rather than
	// deduced from what happened after it.
	//
	// A click that lands on the wrong document is silent in every other way:
	// the coordinates are right, the row is where the log says it is, and
	// nothing moves. Asking the context which element it would hit turns that
	// into one line - and the answer is a DOCUMENT as well as an element,
	// because two of them can overlap and which is in front is not something a
	// caller can see.
	{
		Rml::Element *hover = rml_context->GetHoverElement();
		Rml::ElementDocument *owner = hover ? hover->GetOwnerDocument() : nullptr;

		Com_Printf( "inspector_click: %i %i, over <%s id=\"%s\"> in %s\n", x, y,
			hover ? hover->GetTagName().c_str() : "nothing",
			hover ? hover->GetId().c_str() : "",
			owner ? owner->GetTitle().c_str() : "no document" );
	}

	rml_context->ProcessMouseButtonDown( 0, 0 );
	rml_context->ProcessMouseButtonUp( 0, 0 );
	CL_RmlFlushDirty();
}

/*
=================
CL_RmlDrag_f

Press inside an element, move, let go.

A drag is not a click with a bigger number on it: RmlUi decides an element is
being dragged on the FIRST MOVE after the press, and only if the element's
"drag" property says it may be. So the three steps have to be three calls with
a move between them, and one move is not enough either - the first move past
the press is what starts the drag, and the ones after it are what carry it.

Written as a command rather than as three inspector_click calls because the
press and the release have to bracket the moves, and inspector_click does both
in one go on purpose - a lane that could leave a button held down would leave it
held down.
=================
*/
static void CL_RmlDrag_f( void )
{
	Rml::ElementDocument *doc = rml_console ? rml_console
		: ( rml_inspector ? rml_inspector : rml_menu );

	if ( !rml_context || !doc ) {
		Com_Printf( "no document is up\n" );
		return;
	}

	if ( Cmd_Argc() != 3 ) {
		Com_Printf( "usage: inspector_drag <element id> <pixels>\n" );
		return;
	}

	Rml::Element *element = doc->GetElementById( Cmd_Argv( 1 ) );

	if ( !element && doc == rml_inspector && rml_menu ) {
		element = rml_menu->GetElementById( Cmd_Argv( 1 ) );
	}

	if ( !element ) {
		Com_Printf( "inspector_drag: no element \"%s\"\n", Cmd_Argv( 1 ) );
		return;
	}

	const Rml::Vector2f pos = element->GetAbsoluteOffset( Rml::BoxArea::Border );
	const Rml::Vector2f size = element->GetBox().GetSize( Rml::BoxArea::Border );

	const int x = (int)( pos.x + size.x * 0.5f );
	const int y = (int)( pos.y + size.y * 0.5f );
	const int by = atoi( Cmd_Argv( 2 ) );

	rml_context->ProcessMouseMove( x, y, 0 );
	rml_context->ProcessMouseButtonDown( 0, 0 );

	// FOUR STEPS, and the count is not taste. One move starts the drag and
	// carries nothing; the rest carry it. A lane that moved once would press,
	// begin a drag and release it at the place it began, which is a drag of
	// zero pixels and looks exactly like a feature that does nothing.
	for ( int step = 1; step <= 4; step++ ) {
		rml_context->ProcessMouseMove( x + ( by * step ) / 4, y, 0 );
	}

	rml_context->ProcessMouseButtonUp( 0, 0 );
	CL_RmlFlushDirty();

	Com_Printf( "inspector_drag: %s from %i,%i by %i\n", Cmd_Argv( 1 ), x, y, by );
}

/*
=================
CL_RmlRect_f

Where an element is, without touching it.

inspector_click prints this too, but clicking to find out where something is
changes the thing you were measuring - the centre of a list is a row, and the
listener walks up from whatever was hit. This is the read-only half, and it
exists so a lane can write "the box is where the document says it is" instead of
a fraction somebody worked out once. A screen that gets redesigned then moves its
own checks with it.
=================
*/
/*
=================
CL_RmlPoint_f

    inspector_point <element id> [click]

THE POINTER WALKED ONTO AN ELEMENT THE WAY A PERSON WALKS IT THERE.

inspector_click, three commands below, calls the context's ProcessMouseMove and
ProcessMouseButtonDown directly. That covers everything from the hit test down
and nothing above it: not CL_MouseOwner, not CL_RmlWantsMouse, not the pointer
this engine draws. A whole class of defect is therefore invisible to it, and one
lived in the tree for five days - the pointer was handed to a document only on
the screen that has a settings list, so every other screen had no cursor at all.
It was reported from a real build. BEN-49.

This is the other one. It works out where the element is, works out the delta
from where the pointer is now, and hands that to IN_PushMouseDelta, which puts a
motion event into SDL's own queue. It comes back out of SDL_PollEvent inside
IN_ProcessEvents and goes through the translation, Sys_QueEvent, CL_MouseEvent,
CL_MouseOwner and CL_RmlMouseMove exactly as a person's mouse does.

AIMING IS NOT THE PART THAT WAS CHEATING. Knowing where a row is on screen is
what a person does with their eyes; delivering the event past the routing is
what inspector_click does and what this exists not to do. So the element lookup
here is the same lookup inspector_rect makes, and the only difference from a
real mouse is which muscle moved it.

The event does not arrive in this frame. SDL_PushEvent queues it and
IN_ProcessEvents drains the queue at the top of the next one, so a check on the
result belongs after a wait, and mouseowner prints where the pointer ended up.
=================
*/
// The input layer's way in. Declared here rather than by including the system
// header, which is not the client's to include; common.cpp names Sys_ and CIN_
// functions the same way for the same reason.
extern void IN_PushMouseDelta( int dx, int dy, qboolean click );

static void CL_RmlPoint_f( void )
{
	Rml::ElementDocument *doc = rml_console ? rml_console
		: ( rml_menu ? rml_menu : rml_inspector );

	if ( !rml_context || !doc ) {
		Com_Printf( "no document is up\n" );
		return;
	}

	if ( Cmd_Argc() < 2 ) {
		Com_Printf( "usage: inspector_point <element id|centre> [click]\n" );
		return;
	}

	// "centre" IS NOT AN ELEMENT, and it is here because a lane has to hand the
	// pointer back.
	//
	// Where it hands it back TO cannot be a number written in a config: the
	// document's space is the window's shape, so the middle of it is 426,240 on
	// this bench and something else on any other. Leaving the pointer parked on
	// a row instead is not an option either - a hovered row is drawn
	// differently, and every frame comparison after it in the same lane then
	// measures the hover. That is exactly what the first version of this did:
	// two checks about escape returning to the menu went red with 38 thousand
	// pixels of difference, all of them one highlighted row.
	if ( !Q_stricmp( Cmd_Argv( 1 ), "centre" ) ) {
		const int targetX = (int)( rml_spaceW * 0.5f );
		const int targetY = (int)( rml_spaceH * 0.5f );

		Com_Printf( "inspector_point: centre %i,%i, pointer %i,%i, moving %i %i\n",
			targetX, targetY, (int)rml_cursorX, (int)rml_cursorY,
			targetX - (int)rml_cursorX, targetY - (int)rml_cursorY );

		IN_PushMouseDelta( targetX - (int)rml_cursorX,
			targetY - (int)rml_cursorY, qfalse );
		return;
	}

	Rml::Element *element = doc->GetElementById( Cmd_Argv( 1 ) );

	if ( !element && doc == rml_menu && rml_inspector ) {
		element = rml_inspector->GetElementById( Cmd_Argv( 1 ) );
	}

	if ( !element ) {
		Com_Printf( "inspector_point: no element \"%s\"\n", Cmd_Argv( 1 ) );
		return;
	}

	{
		// Border box for both halves, for the reason written beside
		// inspector_rect: the offset defaults to the content box and the size
		// below is the border box, and mixing them puts the centre a padding
		// off the element it names.
		const Rml::Vector2f pos = element->GetAbsoluteOffset( Rml::BoxArea::Border );
		const Rml::Vector2f size = element->GetBox().GetSize( Rml::BoxArea::Border );

		const int targetX = (int)( pos.x + size.x * 0.5f );
		const int targetY = (int)( pos.y + size.y * 0.5f );

		const qboolean click = ( Cmd_Argc() > 2
			&& !Q_stricmp( Cmd_Argv( 2 ), "click" ) ) ? qtrue : qfalse;

		Com_Printf( "inspector_point: %s centre %i,%i, pointer %i,%i, moving %i %i%s\n",
			Cmd_Argv( 1 ), targetX, targetY,
			(int)rml_cursorX, (int)rml_cursorY,
			targetX - (int)rml_cursorX, targetY - (int)rml_cursorY,
			click ? " and clicking" : "" );

		IN_PushMouseDelta( targetX - (int)rml_cursorX,
			targetY - (int)rml_cursorY, click );
	}
}

static void CL_RmlRect_f( void )
{
	Rml::ElementDocument *doc = rml_console ? rml_console
		: ( rml_menu ? rml_menu : rml_inspector );

	if ( !rml_context || !doc ) {
		Com_Printf( "no document is up\n" );
		return;
	}

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "usage: inspector_rect <element id>\n" );
		return;
	}

	Rml::Element *element = doc->GetElementById( Cmd_Argv( 1 ) );

	if ( !element && doc == rml_menu && rml_inspector ) {
		element = rml_inspector->GetElementById( Cmd_Argv( 1 ) );
	}

	if ( !element ) {
		Com_Printf( "inspector_rect: no element \"%s\"\n", Cmd_Argv( 1 ) );
		return;
	}

	// Border box for BOTH, or the two halves describe different rectangles.
	// GetAbsoluteOffset defaults to the CONTENT box while the size below is
	// the border box, so a row with four units of horizontal padding reported
	// a rectangle four units to the right of the one it paints - which is
	// invisible until a check made from those numbers is asked to hold for
	// every pixel, and then it is 112 pixels along the left edge.
	const Rml::Vector2f pos = element->GetAbsoluteOffset( Rml::BoxArea::Border );
	const Rml::Vector2f size = element->GetBox().GetSize( Rml::BoxArea::Border );

	Com_Printf( "inspector_rect: %s at %i,%i %ix%i\n", Cmd_Argv( 1 ),
		(int)pos.x, (int)pos.y, (int)size.x, (int)size.y );
}

/*
=================
CL_RmlStyle_f

    inspector_style <element id> <property>

What a property RESOLVES to, this frame, after everything that touches it.

Written for the fade and useful beyond it. An animation is a property being
moved by RmlUi rather than by anything the client can be asked about, so the
only honest way to find out whether one is running is to read the value while it
runs - and the value is not in the document, in the style sheet or in any
variable here.

It is also the check for a silent zero. A style sheet may declare an animation
that the library never plays and nothing says so; the frame looks like a frame.
This turns that into a number.
=================
*/
static void CL_RmlStyle_f( void )
{
	Rml::ElementDocument *doc = rml_menu ? rml_menu
		: ( rml_menu_closing ? rml_menu_closing
			: ( rml_console ? rml_console : rml_inspector ) );

	if ( !rml_context || !doc ) {
		Com_Printf( "no document is up\n" );
		return;
	}

	if ( Cmd_Argc() != 3 ) {
		Com_Printf( "usage: inspector_style <element id> <property>\n" );
		return;
	}

	// "body" names the document itself, which has no id of its own and is the
	// element every question about a screen as a whole is about.
	Rml::Element *element = !strcmp( Cmd_Argv( 1 ), "body" )
		? (Rml::Element *)doc : doc->GetElementById( Cmd_Argv( 1 ) );

	if ( !element ) {
		Com_Printf( "inspector_style: no element \"%s\"\n", Cmd_Argv( 1 ) );
		return;
	}

	const Rml::Property *prop = element->GetProperty( Cmd_Argv( 2 ) );

	if ( !prop ) {
		Com_Printf( "inspector_style: %s has no %s\n", Cmd_Argv( 1 ), Cmd_Argv( 2 ) );
		return;
	}

	Com_Printf( "inspector_style: %s %s is %s\n", Cmd_Argv( 1 ), Cmd_Argv( 2 ),
		prop->ToString().c_str() );
}

/*
=================
CL_RmlText_f

    inspector_text <element id>

What an element says, and whether it fits.

TWO QUESTIONS THAT ARE ONE MEASUREMENT. A screen that reads its labels from the
string table and a screen that has them compiled in look identical while the
language is English, so the text has to be read back to say which is which. And
the moment the labels come from a file, they can be longer than the box they
were laid out for - German runs about half again the length of English and
Russian further - so the same call reports the width the box gives and the width
the content wants.

Content wider than the client area is text that has nowhere to go: depending on
the overflow property it is clipped, it spills, or it pushes its neighbours. All
three are wrong, and none of them can be seen in a screenshot of an English
build.
=================
*/
static void CL_RmlText_f( void )
{
	Rml::ElementDocument *doc = rml_console ? rml_console
		: ( rml_menu ? rml_menu : rml_inspector );

	if ( !rml_context || !doc ) {
		Com_Printf( "no document is up\n" );
		return;
	}

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "usage: inspector_text <element id>\n" );
		return;
	}

	Rml::Element *element = doc->GetElementById( Cmd_Argv( 1 ) );

	if ( !element && doc == rml_menu && rml_inspector ) {
		element = rml_inspector->GetElementById( Cmd_Argv( 1 ) );
	}

	if ( !element ) {
		Com_Printf( "inspector_text: no element \"%s\"\n", Cmd_Argv( 1 ) );
		return;
	}

	const Rml::String	rml = element->GetInnerRML();
	const int			client = (int)element->GetClientWidth();
	const int			content = (int)element->GetScrollWidth();

	Com_Printf( "inspector_text: %s says \"%s\" in %i, wants %i\n",
		Cmd_Argv( 1 ), rml.c_str(), client, content );
}

/*
=================
CL_RmlKey_f

A key press, from the console, for the bench.

The same seam as inspector_click and drawn in the same place: everything from
the key handler down is covered - which row moves, what Enter does to it, what
escape closes - and the platform half is not, because nothing here has a
keyboard. A lane that drove the real key path would have to reach through SDL
and the window manager under Xvfb, and a lane that pretended to cross that seam
would be worse than one that names it.
=================
*/
static void CL_RmlKey_f( void )
{
	static const struct { const char *name; int key; } keys[] = {
		{ "escape",		A_ESCAPE },
		{ "up",			A_CURSOR_UP },
		{ "down",		A_CURSOR_DOWN },
		{ "left",		A_CURSOR_LEFT },
		{ "right",		A_CURSOR_RIGHT },
		{ "enter",		A_ENTER },
		// Three that no screen navigates with, and that is why they are here:
		// the controls screen binds whatever is pressed, so a lane needs a key
		// that means nothing to the screen it is standing on.
		{ "space",		A_SPACE },
		{ "f5",			A_F5 },
		{ "backspace",	A_BACKSPACE },
		{ "mouse1",		A_MOUSE1 },
		{ "mouse2",		A_MOUSE2 },
	};

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "usage: inspector_key escape | up | down | left | right | enter | space | f5 | backspace | mouse1 | mouse2\n" );
		return;
	}

	for ( size_t i = 0; i < ARRAY_LEN( keys ); i++ ) {
		if ( Q_stricmp( Cmd_Argv( 1 ), keys[i].name ) != 0 ) {
			continue;
		}

		// Through the client's own key entry point rather than straight into
		// the handler below it. That is the difference between covering "what
		// this file does with escape" and covering "what escape does", and the
		// second is the question: escape with no screen up has to reach the
		// routing in cl_keys.cpp and open one.
		//
		// Down and up both, because a screen that only ever sees half a press
		// is a screen the bench has not actually exercised.
		CL_KeyEvent( keys[i].key, qtrue, Sys_Microseconds() );
		CL_KeyEvent( keys[i].key, qfalse, Sys_Microseconds() );

		Com_Printf( "inspector_key: %s\n", keys[i].name );
		return;
	}

	Com_Printf( "inspector_key: no key called \"%s\"\n", Cmd_Argv( 1 ) );
}

/*
=================
CL_RmlOpenMenu

Escape, from a screen that is not up yet.

Returns false when the new interface is not the one that should answer - not
built in, not switched on, or already showing something, in which case
CL_RmlKeyEvent has the key and this is not reached at all.
=================
*/
qboolean CL_RmlOpenMenu( qboolean inGame )
{
	if ( !rml_active ) {
		return qfalse;
	}

	// NOT DURING A CUTSCENE, which is the rule the old interface had and this
	// one did not until it was given it.
	//
	// SG_GameAllowedToSaveHere( qtrue ) asks only the camera question - it is
	// the game module's own answer to "is the player watching rather than
	// playing" - and a menu over a scene the game is directing is a menu that
	// stops the scene it is over. Escape during a cutscene means skip it, and
	// it still does: this returns false and cl_keys does what it did before.
	if ( cls.state != CA_DISCONNECTED && !SG_GameAllowedToSaveHere( qtrue ) ) {
		return qfalse;
	}

	// If a screen is already mid-fade to another screen, do not wipe the Back
	// history stack (UI-98).
	if ( rml_menu_closing && cl_rmlMenu && cl_rmlMenu->string[0] ) {
		return qtrue;
	}

	// Straight to the cvar rather than through CL_RmlGoto: this is the first
	// screen, so there is nothing behind it, and a history entry naming the
	// empty string would make the first escape take two presses.
	rml_menu_failed[0] = '\0';
	rml_menu_depth = 0;
	rml_menu_navigating = qtrue;
	const char *firstDoc = inGame ? "rml/ingame.rml"
		: ( Com_GameChosen() ? "rml/main.rml" : "rml/games.rml" );
	Cvar_Set( "cl_rmlMenu", firstDoc );

	return qtrue;
}

void CL_RmlClearFailedMenu( void )
{
	rml_menu_failed[0] = '\0';
}

/*
=================
CL_RmlSetActiveMenu

The engine asking for a screen BY NAME, answered by a document where there is
one.

This is the seam the old interface is removed through. Everything in the engine
that wants a screen calls UI_SetActiveMenu with one of three names - "mainMenu",
"ingame", "datapad" - and each name that has a document here stops reaching
code/ui at all. A name with no document yet falls through, which is what makes
this removable one screen at a time instead of in one jump.

    false   not handled: the caller must do what it did before
    true    handled: a document is up, or one already was

ALREADY UP COUNTS AS HANDLED, and that is not a detail. cl_scrn calls this every
frame while disconnected - "force menu up" - so answering by setting the cvar
each time would put the main menu back over whatever the player had navigated
to, once per frame, and the settings screen would be unreachable from the front
menu while looking perfectly fine from the console.
=================
*/
qboolean CL_RmlSetActiveMenu( const char *name )
{
	const char *document = nullptr;

	if ( !rml_active || !name ) {
		return qfalse;
	}

	// A TABLE, because the list stopped being three.
	//
	// The engine asks for a screen by one of these names from four places, and
	// the last two arrived through a KEY BINDING rather than through the menu:
	// "uimenu ingamesavemenu" is what the save key does, and has been since
	// 2002. A name with no document here used to fall through to the old
	// interface, which is what let the screens move one at a time; now it is
	// simply a name nothing answers to, and the caller says so.
	static const struct { const char *name; const char *document; } screens[] = {
		{ "mainMenu",			"rml/main.rml" },
		{ "ingame",				"rml/ingame.rml" },
		{ "datapad",			"rml/datapad.rml" },
		{ "ingamesavemenu",		"rml/save.rml" },
		{ "ingameloadmenu",		"rml/load.rml" },
		{ "controls",			"rml/controls.rml" },

		// The one the GAME asks for rather than the player. Every other name
		// here arrives from a key or a row; this one arrives because the player
		// died, from cgame, through CG_UI_SETACTIVE_MENU.
		{ "missionfailed_menu",	"rml/missionfailed.rml" },

		// THE TIER HUB, and it arrives the same way: from the GAME. A
		// target_level_change whose map name starts with a plus sends
		// "uimenu <the rest>", which is how the campaign gets back to a menu
		// between missions. Retail had one document per tier because its format
		// could not build a list; ours works out which tier it is, so all four
		// spellings land on the same screen.
		{ "ingameMissionSelect",	"rml/missions.rml" },
		{ "ingameMissionSelect1",	"rml/missions.rml" },
		{ "ingameMissionSelect2",	"rml/missions.rml" },
		{ "ingameMissionSelect3",	"rml/missions.rml" },
	};

	for ( size_t i = 0; i < ARRAY_LEN( screens ); i++ ) {
		if ( !Q_stricmp( name, screens[i].name ) ) {
			document = screens[i].document;
			break;
		}
	}

	if ( !document ) {
		return qfalse;
	}

	if ( !Q_stricmp( name, "mainMenu" ) && !Com_GameChosen() ) {
		document = "rml/games.rml";
	}

	// ALREADY THE ONE ASKED FOR. Nothing to do, and saying so is what stops the
	// every-frame caller from reloading the document sixty times a second.
	if ( !strcmp( cl_rmlMenu->string, document ) ) {
		return qtrue;
	}

	// A DIFFERENT SCREEN IS UP, and what happens next depends on who asked.
	//
	// cl_scrn calls this every frame while the client is disconnected - "force
	// menu up" - so answering that by setting the cvar would put the front
	// screen back over whatever the player had navigated to, sixty times a
	// second: the settings screen would be unreachable from the menu and
	// perfectly reachable from the console, and nobody could write that report.
	//
	// Every other name is an explicit request. "uimenu ingamesavemenu" is a key
	// somebody pressed, and pressing it while the pause menu is up is exactly
	// when it is pressed - refusing there would make the save key work only
	// from inside the game, which is the opposite of what it is for.
	if ( !Q_stricmp( name, "mainMenu" ) ) {
		if ( cl_rmlMenu->string[0] ) {
			return qtrue;
		}
		// UI-95: if mainMenu already failed to load, do not loop every frame
		// from CL_Frame / SCR_DrawScreenField until explicitly retried.
		if ( rml_menu_failed[0] && !strcmp( rml_menu_failed, document ) ) {
			return qfalse;
		}
	}

	rml_menu_depth = 0;
	rml_menu_navigating = qtrue;
	Cvar_Set( "cl_rmlMenu", document );

	return qtrue;
}

/*
=================
CL_RmlRendererLost

Drop the context, cached textures, and font handles, because every handle
belongs to a renderer that is being torn down (CL_FlushMemory or vid_restart).

Not a shutdown: RmlUi itself stays up with its interfaces, while the context,
documents, compiled meshes, TextureDatabase entries, and Df3RmlFontEngine faces
are cleared so the next frame re-registers fresh shader and font handles against
the rebuilt renderer tables (FND-89 / FND-90).
=================
*/
void CL_RmlRendererLost( void )
{
	if ( !rml_active ) {
		return;
	}

	if ( rml_context ) {
		Rml::RemoveContext( rml_context->GetName() );
	}

	Rml::ReleaseTextures();
	Rml::ReleaseFontResources();

	rml_context = nullptr;
	rml_inspector = nullptr;
	rml_test_doc = nullptr;
	rml_console = nullptr;
	rml_console_tried = qfalse;
	rml_menu = nullptr;
	rml_menu_closing = nullptr;
	rml_menu_name[0] = '\0';
	rml_menu_failed[0] = '\0';
	rml_menu_options = qfalse;
	rml_menu_dirty = 0;
	rml_menu_focusAfter[0] = '\0';
	rml_rows.clear();
	rml_menu_row = -1;
	rml_menu_depth = 0;
	rml_test_shown = qfalse;
	rml_connect = nullptr;
	rml_connect_tried = qfalse;
	CL_RmlForgetLaterDocuments();

	// The pause is not ours any more either. Left set, a renderer restart with a
	// screen up would leave the game paused and nothing on screen to unpause it.
	if ( rml_paused ) {
		rml_paused = qfalse;
		Cvar_Set( "cl_paused", "0" );
	}

	// And the space, so the next context is built from a fresh measurement
	// rather than from the one the old device reported.
	rml_spaceW = 0.0f;
	rml_spaceH = 0.0f;
	UI_OptionClearRestart();
}

/*
=================
CL_RmlWantsMouse
=================
*/
qboolean CL_ConsoleWantsMouse( void )
{
	return CL_RmlWantsMouse();
}

qboolean CL_RmlConsoleShown( void )
{
	return ( rml_console != nullptr ) ? qtrue : qfalse;
}

qboolean CL_RmlWantsMouse( void )
{
	if ( !rml_active || !rml_context ) {
		return qfalse;
	}

	// A screen standing in for the menu takes the mouse whenever it is up. The
	// inspector does not: it is a panel read while something else is being
	// looked at, and one that grabbed the pointer the moment it appeared would
	// make the game unplayable while it was up. cl_inspector 2 is the opt-in.
	//
	// WHENEVER IT IS UP, and until now the code said something narrower than the
	// sentence above it: the test was "a screen is up AND it has a settings list
	// on it". That was written the day the settings screen was the only screen
	// there was, and it aged into a defect the moment there was a second one.
	// The list is hosted by an element called "groups", which the main menu, the
	// save list, the datapad, the character screen, the force screen and every
	// other screen do not have - so on all of them the pointer stayed with the
	// game: no cursor drawn, no hover, no click, and the motion turning the view
	// behind a menu nobody could use.
	//
	// Nothing on the bench could see it. Every lane clicks through
	// inspector_click, which drives the RmlUi context directly and asks nobody
	// whose pointer it is, so the one path a player has - motion into
	// CL_MouseEvent, routed by this function - was covered on exactly one screen
	// out of a dozen. Reported from a real build as "no mouse and no cursor in
	// the new menu"; the lane that would have caught it asks mouseowner with the
	// front screen up.
	// Keep mouse ownership across the 120 ms screen-to-screen fade so the
	// cursor does not vanish or leak into the camera mid-transition (UI-98).
	if ( rml_menu || ( rml_menu_closing && cl_rmlMenu && cl_rmlMenu->string[0] ) ) {
		return qtrue;
	}

	// An open console takes the mouse, and that is not a new decision so much as
	// the old one made honest. The settings live on the console panel now, they
	// are clicked, and a panel with clickable rows and no pointer is a panel
	// whose rows look like readouts. The console already takes the keyboard;
	// taking the pointer with it is what a person expects and what stops
	// cl_inspector 2 from having to exist.
	if ( rml_console ) {
		return qtrue;
	}

	return ( rml_inspector && cl_inspector && cl_inspector->integer >= 2 )
		? qtrue : qfalse;
}

qboolean CL_RmlCursorPos( float *x, float *y )
{
	if ( !rml_context ) {
		return qfalse;
	}

	*x = rml_cursorX;
	*y = rml_cursorY;
	return qtrue;
}

void CL_RmlMouseMove( int dx, int dy )
{
	if ( !CL_RmlWantsMouse() ) {
		return;
	}

	rml_cursorX += (float)dx;
	rml_cursorY += (float)dy;

	rml_cursorX = Com_Clamp( 0.0f, (float)rml_spaceW, rml_cursorX );
	rml_cursorY = Com_Clamp( 0.0f, (float)rml_spaceH, rml_cursorY );

	rml_context->ProcessMouseMove( (int)rml_cursorX, (int)rml_cursorY, 0 );
}

/*
=================
CL_RmlIsFullscreen

Does the screen that is up cover the whole window?

The one thing this answer is used for is whether the WORLD is drawn behind it,
and a menu that covers the window makes rendering the level underneath a scene
nobody sees. The old interface has answered this for twenty years and there was
no equivalent here, which is why an opaque pause menu still cost a full frame of
the level behind it.

THE DOCUMENT SAYS, and that is the whole design: fullscreen="1" on the body. It
is a property of a screen - the main menu covers everything, the console is a
drawer over the game, the inspector is a panel read while something else is
being looked at - and a list of screen names kept in the client would be a
second place to change every time a document is added.

Only the menu is asked. The console and the inspector are never full screen by
construction; the connection screen has no world behind it to skip.
=================
*/
qboolean CL_RmlIsFullscreen( void )
{
	if ( !rml_active || !rml_menu ) {
		return qfalse;
	}

	if ( !rml_menu->GetAttribute<int>( "fullscreen", 0 ) ) {
		return qfalse;
	}

	// AND ONLY WHEN IT HAS FINISHED ARRIVING.
	//
	// A screen fades in, and for those hundred and twenty milliseconds it is
	// not covering anything - it is a translucent sheet over the game. Skipping
	// the world under it would make the fade a cut to black with a menu
	// appearing on it, which is the opposite of what the fade is for.
	//
	// The one that is LEAVING does not count either, and needs no test here:
	// the client moves it out of rml_menu the moment it starts to go, precisely
	// so that every question asked about rml_menu answers about the screen a
	// person is using.
	const Rml::Property *opacity = rml_menu->GetProperty( "opacity" );

	if ( opacity && opacity->Get<float>() < 0.99f ) {
		return qfalse;
	}

	return qtrue;
}

/*
=================
CL_RmlWantsKeys

Whether a screen standing in for the menu should get the keyboard.

Deliberately NOT true for the inspector. That panel is read while something else
is being looked at, and one that swallowed the escape key would be a debug panel
nobody could put away - the same argument that keeps it off the mouse until
cl_inspector 2 asks.
=================
*/
qboolean CL_RmlWantsKeys( void )
{
	return ( rml_active && rml_context
		&& ( rml_menu || ( rml_menu_closing && cl_rmlMenu && cl_rmlMenu->string[0] ) ) )
		? qtrue : qfalse;
}

qboolean CL_RmlIsBinding( void )
{
	return ( rml_active && rml_context && rml_menu && rml_bindWait >= 0 )
		? qtrue : qfalse;
}

static void CL_RmlFocusRow( int row )
{
	if ( !rml_menu || row < 0 || row >= (int)rml_rows.size() ) {
		return;
	}

	Rml::Element *element = rml_menu->GetElementById( rml_rows[row].c_str() );

	if ( !element ) {
		return;
	}

	element->Focus();

	// And bring it into view, because a list can be taller than the box it is
	// in. Focus alone moves an invisible thing: the row would be current, the
	// arrow keys would keep working, and the screen would not move at all.
	element->ScrollIntoView( false );

	rml_menu_row = row;
}

// The row an id names, focused, or nothing when the id is not a row.
static void CL_RmlFocusById( const char *id )
{
	for ( int i = 0; i < (int)rml_rows.size(); i++ ) {
		if ( rml_rows[i] == id ) {
			CL_RmlFocusRow( i );
			return;
		}
	}
}

static int CL_RmlNextRow( int from, int step )
{
	const int count = (int)rml_rows.size();
	if ( count <= 0 ) {
		return -1;
	}

	return ( ( from + step ) % count + count ) % count;
}

/*
=================
CL_RmlKeyEvent

Escape, the arrows and Enter. Everything else falls through to whoever else
wants it.

The keys are handled here rather than passed to RmlUi as key events on purpose,
for now: what a screen of settings does with an arrow is move between ROWS, and
RmlUi's own tab navigation moves between focusable ELEMENTS in document order -
which on this screen would also stop on the two arrows of the debug view. The
day a screen has text fields in it, that stops being the right trade and the
keys go through the context instead.
=================
*/
qboolean CL_RmlKeyEvent( int key, qboolean down )
{
	if ( !CL_RmlWantsKeys() ) {
		return qfalse;
	}

	// A ROW THAT IS WAITING TAKES EVERY KEY, and it takes the release as well
	// as the press. Letting the release through would fire whatever the key was
	// just bound to, on the screen the person is still standing on: bind space
	// to jump and jump once, immediately, in the menu.
	if ( rml_bindWait >= 0 ) {
		if ( down ) {
			CL_RmlBindKey( key );
		}

		return qtrue;
	}

	if ( !down ) {
		return qfalse;
	}

	// During the 120 ms transition fade (rml_menu == NULL, next screen pending),
	// still honor Escape via CL_RmlBack() without falling through to
	// CL_RmlOpenMenu (which would reset the Back stack) (UI-98).
	if ( !rml_menu ) {
		if ( key == A_ESCAPE ) {
			CL_RmlBack();
			return qtrue;
		}
		return qfalse;
	}

	switch ( key )
	{
	case A_ESCAPE:
		// Back one screen, and out from the first. It is the cvar that moves
		// rather than the document: the cvar is what the rest of the engine
		// reads to know whether the old menu should draw, and closing the
		// document behind its back would leave two answers to that question.
		CL_RmlBack();
		return qtrue;

	case A_CURSOR_UP:
		CL_RmlFocusRow( CL_RmlNextRow( rml_menu_row < 0 ? 0 : rml_menu_row, -1 ) );
		return qtrue;

	case A_CURSOR_DOWN:
		CL_RmlFocusRow( CL_RmlNextRow( rml_menu_row < 0 ? -1 : rml_menu_row, 1 ) );
		return qtrue;

	case A_CURSOR_LEFT:
	case A_CURSOR_RIGHT:
		if ( rml_menu_row >= 0 && rml_menu_row < (int)rml_rows.size() ) {
			CL_RmlStepRow( rml_rows[rml_menu_row].c_str(), ( key == A_CURSOR_RIGHT ) ? 1 : -1 );
		}
		return qtrue;

	case A_ENTER:
	case A_KP_ENTER:
		if ( rml_menu_row >= 0 && rml_menu_row < (int)rml_rows.size() ) {
			CL_RmlActivate( rml_rows[rml_menu_row].c_str() );
		}
		return qtrue;
	}

	return qfalse;
}

void CL_RmlMouseButton( int button, qboolean down )
{
	if ( !CL_RmlWantsMouse() ) {
		return;
	}

	if ( down ) {
		rml_context->ProcessMouseButtonDown( button, 0 );
	} else {
		rml_context->ProcessMouseButtonUp( button, 0 );
	}
	CL_RmlFlushDirty();
}

// The pointer, drawn by us.
//
// RmlUi asks the system interface to set a platform cursor, which is a thing
// this engine does not have - it is full screen with the pointer captured. So
// the panel draws its own.
//
// AND IT IS AN ARROW NOW, which it was not: it was a white rectangle, eight by
// twelve, with a note beside it saying an arrow would be an asset. It is an
// asset, and the pipeline that makes them arrived afterwards - so the note
// outlived the reason for it, and what a person saw when the console came down
// was a white block sliding about the screen.
//
// Out of the shape sheet, which is a distance field: one sprite of one atlas,
// crisp at any size, tinted by the material rather than by having been drawn
// that way. The rectangle comes from cl_icons.h, which the same tool writes in
// the same run as the style sheet RmlUi reads - the packer decides where a
// sprite lands, and two hand-kept copies of that number are two copies that
// drift.
//
// The HOTSPOT is the top left corner, because that is where the arrow's point
// is drawn in the SVG. A pointer whose tip is not where the click lands is the
// commonest way a cursor is wrong, and it is invisible until somebody tries to
// hit something small.
#define RML_CURSOR_W	20.0f
#define RML_CURSOR_H	20.0f

static const df3IconSprite_t *CL_RmlIconSprite( const char *name )
{
	size_t i;

	for ( i = 0; i < ARRAY_LEN( df3_icon_sprites ); i++ ) {
		if ( !strcmp( df3_icon_sprites[i].name, name ) ) {
			return &df3_icon_sprites[i];
		}
	}

	return nullptr;
}

static void CL_RmlDrawCursor( void )
{
	qhandle_t			cursorShader = 0;
	const df3IconSprite_t *sprite;

	if ( !CL_RmlWantsMouse() ) {
		return;
	}

	sprite = CL_RmlIconSprite( "cursor" );

	// REGISTERED EVERY FRAME, not once, and the cache this replaces was a real
	// defect rather than a missed optimisation.
	//
	// A shader handle is an index into a table the renderer rebuilds on every
	// map load. Held across one, it points at whatever now occupies that slot -
	// and the cursor was drawn with it: a solid dark square, 30 by 30, where an
	// arrow should be. Measured on the bench, in a lane whose console shot
	// happens to come after a map load: 32 flat against a panel of 255, where
	// the same code in another lane gave a perfectly good arrow, because there
	// the handle had not gone stale yet.
	//
	// vid_restart has a hook for exactly this and a map load does not, which is
	// what made the cache look safe. Registering by name is a hash lookup on a
	// shader that is already there, once a frame, only while a pointer is on
	// screen. That is not worth a class of stale-handle bug.
	if ( sprite ) {
		cursorShader = re.RegisterShaderNoMip( sprite->material );
	}

	// The white block is still here, and it is the fallback rather than a
	// leftover: an install with no icons under base/ has no sheet to draw from,
	// and a pointer that is not drawn at all is worse than a plain one.
	if ( !sprite || !cursorShader ) {
		re.SetColor( nullptr );
		re.DrawStretchPic( rml_cursorX, rml_cursorY, 8, 12, 0, 0, 1, 1, cls.whiteShader );
		return;
	}

	// TWICE, dark first, and that is not decoration.
	//
	// The sheet is drawn rgbGen vertex, so the colour is whatever the caller
	// sets - and a white arrow on the settings screen is a white arrow on a
	// white panel. The old rectangle had the same problem and it was invisible
	// for the same reason; drawing a nicer shape in the same colour would have
	// fixed the shape and not the complaint.
	//
	// The dark one is drawn BIGGER and centred on the same point, not offset.
	//
	// Offset was the first try and it shows on two sides only: the white arrow
	// covers everything but the rim it was shifted away from, so on a white
	// panel a person sees two disconnected marks rather than a pointer. Grown by
	// a pixel on every side it is a halo, and the shape reads against whatever
	// is behind it.
	//
	// A distance field could give a real outline for nothing - it already knows
	// how far every texel is from the edge - and that wants a keyword and a
	// uniform, which is a bigger change than a pointer is worth today.
	{
		const float dark[4]  = { 0.0f, 0.0f, 0.0f, 0.85f };
		const float light[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

		re.SetColor( dark );
		re.DrawStretchPic( rml_cursorX - 1.0f, rml_cursorY - 1.0f,
			RML_CURSOR_W + 2.0f, RML_CURSOR_H + 2.0f,
			sprite->s1, sprite->t1, sprite->s2, sprite->t2, cursorShader );

		re.SetColor( light );
		re.DrawStretchPic( rml_cursorX, rml_cursorY, RML_CURSOR_W, RML_CURSOR_H,
			sprite->s1, sprite->t1, sprite->s2, sprite->t2, cursorShader );

		re.SetColor( nullptr );
	}
}

// The document named by cl_rmlMenu, loaded when the name changes and hidden when
// it empties. One at a time: this is a screen standing in for the old one, and
// two screens standing in for one screen is not a thing to make possible by
// accident.
static void CL_RmlAssembleMenu( Rml::ElementDocument *doc, qboolean resetForceSpent )
{
	CL_RmlLocaliseTree( doc );
	rml_menu_failed[0] = '\0';

	// EVERY screen listens, whether or not it has settings on it.
	//
	// This used to be done by the function that builds the settings rows, which
	// meant a screen without settings had no listener and its rows did nothing
	// at all - measured on the first main menu: the click landed on the right
	// element, at the right place, and nothing happened. Clicking is a property
	// of being a screen, not of having a list on it.
	doc->AddEventListener( "click", &rml_listener );
	doc->AddEventListener( "change", &rml_listener );

	// A screen that declares a host for the settings list gets one. This is
	// how the settings screen is filled and it is a property of the DOCUMENT
	// rather than of a flag here: a screen that wants the list says so by
	// having somewhere to put it, and a screen that does not is untouched.
	//
	// Named values here, unlike the inspector. The person reading this one is
	// changing a setting, not diagnosing one.
	// Before anything is built into the rows, because a row that is going to
	// be taken out should not be filled first.
	CL_RmlPruneDoors( doc );

	CL_RmlBuildSaves( doc );
	CL_RmlBuildDatapad( doc );
	CL_RmlBuildBinds( doc );
	CL_RmlBuildCharacter( doc );
	CL_RmlBuildFailure( doc );
	CL_RmlBuildError( doc );
	CL_RmlBuildGames( doc );

	// A VISIT STARTS HERE. The point is one point per opening of the screen,
	// so the memory of where it went is cleared when the screen opens and not
	// when the engine starts - otherwise walking out and back in would be a
	// screen that refuses to spend anything for the rest of the run.
	if ( resetForceSpent ) {
		rml_force_spent = -1;
	}
	CL_RmlBuildForce( doc );
	CL_RmlBuildMissions( doc );
	CL_RmlBuildMoves( doc );

	if ( doc->GetElementById( "groups" ) ) {
		CL_RmlBuildOptions( doc, "groups", UI_SET_SETTINGS, qtrue, -1 );
		rml_menu_options = qtrue;
	} else {
		rml_menu_options = qfalse;
	}

	CL_RmlCollectRows( doc );
}

static void CL_RmlMenu( void )
{
	const char *want = cl_rmlMenu->string;

	// A screen on its way out, and nothing else happens until it has gone.
	//
	// Closing a document destroys it, so a fade cannot be part of the close -
	// there would be nothing left to fade. RmlUi has an entry animation and no
	// exit one, which is the same asymmetry: it can animate a document that
	// exists. So the client holds the document, sets its opacity to zero, lets
	// the transition in df3.rcss carry it, and closes it here when the time is
	// up.
	//
	// Held in a variable of its own rather than in rml_menu, because every
	// question the rest of the client asks about rml_menu - does it want the
	// mouse, does it want keys, which row is focused - has to answer NO about a
	// screen that is leaving. It is on the way out; it should not still be
	// taking input.
	if ( rml_menu_closing ) {
		if ( cls.realtime - rml_menu_closing_at < (int64_t)CL_RmlFadeMs() * DF3_USEC_PER_MSEC ) {
			return;
		}

		// SAID, and with the elapsed time in it, because "the screen is still
		// there" is the whole claim and a screenshot cannot make it: the frame
		// after an instant close and the frame after a finished fade are the
		// same frame. The number is what a check reads.
		Com_Printf( "RmlUi: %s closed after %i ms\n", rml_menu_closing_name,
			DF3_UsToMs( cls.realtime - rml_menu_closing_at ) );

		rml_menu_closing->Close();
		rml_menu_closing = nullptr;
	}

	if ( !strcmp( want, rml_menu_name ) ) {
		return;
	}

	// The screen that is up goes first, and it takes a moment. Everything below
	// this - the history, the name, the load - happens on the pass AFTER the
	// fade has finished, so nothing here may be touched on the way past: in
	// particular rml_menu_navigating, which was set by whoever asked for the
	// new screen and would be cleared before it was read.
	if ( rml_menu ) {
		rml_menu->SetProperty( "opacity", "0" );

		rml_menu_closing = rml_menu;
		rml_menu_closing_at = cls.realtime;
		Q_strncpyz( rml_menu_closing_name, rml_menu_name,
			sizeof( rml_menu_closing_name ) );

		rml_menu = nullptr;
		rml_menu_options = qfalse;
		rml_menu_dirty = 0;
		rml_menu_focusAfter[0] = '\0';
		rml_rows.clear();
		rml_menu_row = -1;
		rml_bindWait = -1;

		// AND THE NAME GOES WITH IT, because the name says what is UP and from
		// this line nothing is.
		//
		// Left set, the check above - "the document asked for is the one
		// already here, do nothing" - answers YES for a screen that has just
		// been closed. So a request for the SAME document while it is fading
		// out is dropped, and the fade ends with nothing on screen and nothing
		// that will ever put anything there.
		//
		// That is not a corner. It is what leaving a game does: disconnecting
		// clears the setting, the client's own "force the menu up" sets it back
		// to the front screen on the very next frame - while the fade is still
		// running - and the front screen never returns. What the player sees is
		// the bare console, because a disconnected client with no interface
		// draws it full screen. Reported as "quitting to the menu drops you
		// into the old console".
		rml_menu_name[0] = '\0';

		return;
	}

	// Named from somewhere that is not the two functions above - the console,
	// a config, a lane - so there is nowhere to go back to.
	if ( !rml_menu_navigating ) {
		rml_menu_depth = 0;
	}

	rml_menu_navigating = qfalse;

	Q_strncpyz( rml_menu_name, want, sizeof( rml_menu_name ) );

	if ( !want[0] ) {
		return;
	}

	rml_menu = rml_context->LoadDocument( CL_RmlDocumentFor( want ) );

	if ( !rml_menu ) {
		Com_Printf( S_COLOR_RED "RmlUi: %s did not load\n", want );
		Q_strncpyz( rml_menu_failed, want, sizeof( rml_menu_failed ) );
		Cvar_Set( "cl_rmlMenu", "" );
		rml_menu_name[0] = '\0';
		return;
	}
	CL_RmlAssembleMenu( rml_menu, qtrue );

	// The fade, set on the document rather than declared in the style sheet.
	//
	// BEFORE Show, because an animation starts when the property is set and the
	// document has to be carrying it by the time it is first drawn. The
	// transition is the same duration and is what the close uses: the client
	// sets opacity to zero and comes back for the document when this many
	// milliseconds have passed.
	//
	// At zero there is no fade at all, and that is a setting rather than a
	// special case - somebody who wants the menu to snap says so, and a lane
	// that measures the screen rather than the arrival turns it off.
	{
		const int fade = CL_RmlFadeMs();

		if ( fade > 0 ) {
			rml_menu->SetProperty( "animation",
				va( "%.3fs cubic-out df3-fade-in", (float)fade * 0.001f ) );
			rml_menu->SetProperty( "transition",
				va( "opacity %.3fs cubic-in", (float)fade * 0.001f ) );
		} else {
			rml_menu->SetProperty( "animation", "none" );
			rml_menu->SetProperty( "transition", "none" );
		}
	}

	rml_menu->SetProperty( "z-index", RML_Z_MENU );
	rml_menu->Show();

	// The row count is in the line because it is the one number that says the
	// screen was assembled rather than merely loaded: a document whose list
	// never got filled shows, draws its frame and its title, and reports one
	// row where it should report fourteen.
	Com_Printf( "RmlUi: showing %s, %i row(s)%s\n", want, (int)rml_rows.size(),
		rml_menu_options ? va( ", %i setting(s)", UI_OptionCount( UI_SET_SETTINGS ) ) : "" );
}

/*
=================
The head-up display

Drawn here rather than in cgame, and the argument for that moved twice before
it settled. The short version: the client is what draws, and what it needs to
draw now arrives - the four numbers and the mode ride in the player state,
which the client already receives whole.

WHAT IT MUST NOT DO, and each of these is a defect avoided rather than a
preference:

  - it must not become rml_menu. The pause is keyed on rml_menu being set, so a
    display that registered itself as the menu would stop the game the moment
    it appeared;
  - it must not take the mouse or the keyboard. CL_RmlWantsMouse asks about the
    menu, the console and the inspector, and this document is none of them;
  - it must not be fullscreen. Only rml_menu is asked, but the attribute is
    left off the document too, so the intent is written where a reader looks.

The trace is the same line the display printed from cgame, deliberately: the
format is the contract across this move, and a check written against it does
not get rewritten in the middle of the change it is guarding.
=================
*/
static Rml::ElementDocument	*rml_hud;
static qboolean				rml_hud_tried;
static Rml::ElementDocument	*rml_select;
static qboolean				rml_select_tried;
static Rml::ElementDocument	*rml_subtitles;
static qboolean				rml_subtitles_tried;
static std::string			rml_sub_speaker;
static std::string			rml_sub_text;
static qboolean				rml_sub_inCamera = qfalse;
static qboolean				rml_sub_dirty = qfalse;

// EVERY DOCUMENT POINTER GOES WHEN ITS CONTEXT DOES, and these were the ones
// that did not. The display and the selector arrived after the list in
// CL_RmlRendererLost was written (0693d1d, 6 September), and the context they
// hang off is removed on every vid_restart: the next frame found rml_hud still
// set, called Close() on a document RmlUi had already freed, and the engine died
// in Context::UnloadDocument - under CG_Init, on the loading screen, where the
// display is not wanted and so is closed. smokevidrestart's segfault, on about
// half its runs.
static void CL_RmlForgetLaterDocuments( void )
{
	rml_hud = nullptr;
	rml_hud_tried = qfalse;
	rml_select = nullptr;
	rml_select_tried = qfalse;
	rml_subtitles = nullptr;
	rml_subtitles_tried = qfalse;
	rml_sub_dirty = qtrue;
}

typedef struct hudTrace_s
{
	const char	*mode;
	int		health;
	int		armor;
	int		ammo;
	int		force;
	int		value;
	int		veh;
	int		guns;
} hudTrace_t;

static hudTrace_t	s_hudTrace;
static hudTrace_t	s_hudTraceLast;
static qboolean		s_hudTraceSeen = qfalse;

// The mode's NAME - "foot", "atst" - and the document's class is that name with
// "mode-" in front of it. One name serves both because they say the same thing
// to two readers: the stylesheet decides what a mode looks like (see the note
// at the top of hud.rml) and the trace says which one was drawn.
//
// NULL for a mode with nothing to draw, which is a camera or a dead player.
static const char *CL_RmlHudModeName( int mode )
{
	switch ( mode ) {
	case HUDMODE_FOOT:		return "foot";
	case HUDMODE_EMPLACED:	return "emplaced";
	case HUDMODE_ATST:		return "atst";
	case HUDMODE_TURRET:	return "turret";
	case HUDMODE_VEHICLE:	return "vehicle";
	default:				return nullptr;
	}
}

// THE FIGHTING STYLE, in the three buckets the retail display used.
//
// Measured: both games bucket their styles identically, and Academy's two
// extra ones fall into the same three - Tavion reads as fast, Desann as
// strong, and the dual and staff styles are Academy's own fast and medium. So
// one function serves both, and the sabre row is a slot in the shared document
// rather than a second document. See DF3-HUD-Measured.md section 8.
//
// SS_NONE returns NULL and the row shows nothing: a sabre with no style chosen
// is a state, not a default. Academy's own version reports it as "strong",
// which is not a decision - its bucketing ends in a bare else that catches
// everything left over. Outcast's is a switch with no such arm and draws
// nothing. Nothing is the honest answer and it is the one kept.
//
// THE DUAL STYLE IS MEDIUM AND NOT FAST. Written the other way round first,
// from memory of "the two extra ones", and Academy's own code says otherwise:
// SS_DUAL sits beside SS_MEDIUM and SS_STAFF in the middle bucket. The buckets
// agree between the games exactly because this list is Academy's - Outcast has
// neither of the two styles and its three arms are a subset of these.
static const char *CL_RmlHudSaberStyle( int style )
{
	switch ( style ) {
	case SS_FAST:
	case SS_TAVION:		return "fast";
	case SS_MEDIUM:
	case SS_DUAL:
	case SS_STAFF:		return "medium";
	case SS_STRONG:
	case SS_DESANN:		return "strong";
	default:			return nullptr;
	}
}

static void CL_RmlHudNumber( Rml::ElementDocument *doc, const char *id, int value )
{
	CL_RmlSetText( doc, id, va( "%d", value ) );
}

static void CL_RmlHudTrace( void )
{
	if ( !cl_hudTrace || !cl_hudTrace->integer ) {
		// Nothing is remembered while it is off, so switching it on mid-run
		// prints the state that is there rather than staying quiet until
		// something happens to move. Copied from the cgame version, which had
		// the same note and the same reason: a trace that says nothing until
		// the world changes cannot be told apart from a trace that is broken.
		s_hudTraceSeen = qfalse;
		return;
	}

	if ( s_hudTraceSeen
		&& s_hudTrace.mode == s_hudTraceLast.mode
		&& s_hudTrace.health == s_hudTraceLast.health
		&& s_hudTrace.armor == s_hudTraceLast.armor
		&& s_hudTrace.ammo == s_hudTraceLast.ammo
		&& s_hudTrace.force == s_hudTraceLast.force
		&& s_hudTrace.value == s_hudTraceLast.value
		&& s_hudTrace.veh == s_hudTraceLast.veh
		&& s_hudTrace.guns == s_hudTraceLast.guns )
	{
		return;
	}

	s_hudTraceLast = s_hudTrace;
	s_hudTraceSeen = qtrue;

	Com_Printf( "DF3HUD mode=%s health=%d armor=%d ammo=%d force=%d value=%d "
		"veh=%d guns=%d\n",
		s_hudTrace.mode,
		s_hudTrace.health, s_hudTrace.armor, s_hudTrace.ammo, s_hudTrace.force,
		s_hudTrace.value, s_hudTrace.veh, s_hudTrace.guns );
}

/*
=================
CL_RmlSelect

THE SELECTION OVERLAY, drawn from the player state like everything else here.

WHY THE CLIENT DRAWS IT AT ALL. It used to be drawn by the cgame, which asked
the engine where to put it - cgi_UI_GetMenuInfo("weaponselecthud") - and that
answer came out of the retail HUD.MENU layout. That layout is not loaded, the
call returns false, and CG_DrawWeaponSelect has been returning early ever
since: the three overlays are not drawn by any path today. Moving them here is
what lets the retail layout service go (UI-90) rather than being propped up.

WHAT ARRIVES AND WHAT DOES NOT. stats[STAT_HUD_SELECT] carries the kind and the
item; stats[STAT_WEAPONS] carries which weapons are in the pack and has since
1999. What does not arrive is what any of them is CALLED - the names are game
tables, in two games that number their weapons differently - so this draws
numbers, exactly as the head-up display draws numbers, and the document says so
at the top.
=================
*/
static void CL_RmlSelect( void )
{
	const playerState_t	*ps = &cl.frame.ps;
	const int			packed = ps->stats[STAT_HUD_SELECT];
	const int			kind = HUD_UNPACK_HI( packed );
	const int			item = HUD_UNPACK_LO( packed );
	const char			*kindName;

	// LOAD ON DEMAND MEANS ON DEMAND, and the first version of this did not.
	//
	// The load sat above this test, so the document was read and shown on the
	// first frame of every map whether or not anything had been selected. It
	// showed nothing - #panel is hidden until a sel-* class is set - so no
	// lane could tell, and it cost a file read, a document and a place in the
	// shared glyph atlas on every map for the whole session.
	//
	// IT IS NOT WHY smokerml IS RED. That lane counts the pixels that are
	// exactly its own test page's text colour and gets 189 where it wants 200.
	// The atlas was the obvious suspect, because a document that is loaded is
	// a document whose font sizes go into the shared one and every other
	// document's text is rasterised around them. It was measured and it is
	// wrong: with this early return in place, and the document therefore never
	// loaded in that lane, the count is 189 to the pixel with the same centre
	// and the same spans. The cause was the string: the bar of two hundred was
	// measured on "JKX", and since 04.09 the page says "DF3", three thinner
	// letters (found 23.09; the bar is 120 now, see smoke_headless.sh). This
	// return earns its place on its own.
	if ( !rml_select && !packed ) {
		return;
	}

	if ( !rml_select && !rml_select_tried ) {
		const char *path = CL_RmlDocumentFor( "rml/select.rml" );

		rml_select_tried = qtrue;

		if ( FS_ReadFile( path, nullptr ) > 0 ) {
			rml_select = rml_context->LoadDocument( path );
		}

		if ( !rml_select ) {
			Com_Printf( S_COLOR_YELLOW "RmlUi: no selection overlay at %s\n", path );
			return;
		}
		CL_RmlLocaliseTree( rml_select );

		rml_select->SetProperty( "z-index", RML_Z_SELECT );
		rml_select->Show();
		Com_Printf( "RmlUi: showing %s\n", path );
	}

	if ( !rml_select ) {
		return;
	}

	// A TRACE, AND IT EXISTS BECAUSE THE LANE COULD NOT TELL TWO FAILURES APART.
	//
	// "The highlight is not in the frame" has two quite different causes: the
	// cgame never reported a cursor, so the slot is zero and there is nothing
	// to draw; or the cursor arrived and the document did not draw it. The lane
	// said the same sentence for both, which sent me looking at the renderer
	// when the answer was upstream of it.
	//
	// Printed on CHANGE rather than every frame, and printed under the same
	// cvar as the head-up display's trace, which is already set by the bench.
	{
		static int last = -1;

		if ( cl_hudTrace && cl_hudTrace->integer && packed != last ) {
			last = packed;
			Com_Printf( "DF3SEL kind=%d item=%d\n", kind, item );
		}
	}

	switch ( kind ) {
	case HUDSEL_WEAPON:		kindName = "weapon";	break;
	case HUDSEL_FORCE:		kindName = "force";		break;
	case HUDSEL_INVENTORY:	kindName = "inventory";	break;
	default:				kindName = nullptr;		break;
	}

	// Every class cleared and one set, for the reason the head-up display
	// gives: a class left behind would show two overlays at once, and no class
	// at all is the document's own way of showing nothing.
	rml_select->SetClass( "sel-weapon", kindName && !strcmp( kindName, "weapon" ) );
	rml_select->SetClass( "sel-force", kindName && !strcmp( kindName, "force" ) );
	rml_select->SetClass( "sel-inventory", kindName && !strcmp( kindName, "inventory" ) );

	if ( !kindName ) {
		return;
	}

	CL_RmlSetText( rml_select, "kind", kindName );
	CL_RmlHudNumber( rml_select, "item", item );

	// THE PACK, weapons only - see the note in the document. Rebuilt rather
	// than kept, because it changes when the player picks a weapon up and
	// there is no event here saying so; sixteen elements once a frame while an
	// overlay is up is not a cost worth a cache that can go stale.
	if ( kind == HUDSEL_WEAPON ) {
		Rml::Element *owned = rml_select->GetElementById( "owned" );

		if ( owned ) {
			const int mask = ps->stats[STAT_WEAPONS];
			Rml::String html;
			int i;

			for ( i = 1; i < 16; i++ ) {
				const qboolean has = (qboolean)( ( mask & ( 1 << i ) ) != 0 );

				if ( !has && i != item ) {
					continue;
				}

				html += Rml::CreateString( "<div class=\"slot%s%s\">%i</div>",
					has ? " has" : "", i == item ? " cur" : "", i );
			}

			owned->SetInnerRML( html );
		}
	}
}

static void CL_RmlHud( void )
{
	const playerState_t	*ps = &cl.frame.ps;
	const char			*modeName;

	if ( !rml_hud && !rml_hud_tried ) {
		const char *path = CL_RmlDocumentFor( "rml/hud.rml" );

		rml_hud_tried = qtrue;

		if ( FS_ReadFile( path, nullptr ) > 0 ) {
			rml_hud = rml_context->LoadDocument( path );
		}

		if ( !rml_hud ) {
			// Said once and not once a frame. An installation without the
			// document gets no display and a line saying so, which is the same
			// bargain the console makes.
			Com_Printf( S_COLOR_YELLOW "RmlUi: no head-up display at %s\n", path );
			return;
		}
		CL_RmlLocaliseTree( rml_hud );

		rml_hud->SetProperty( "z-index", RML_Z_HUD );
		rml_hud->Show();
		Com_Printf( "RmlUi: showing %s\n", path );
	}

	if ( !rml_hud ) {
		return;
	}

	modeName = CL_RmlHudModeName( ps->stats[STAT_HUD_MODE] );

	// Hide the entire HUD document on HUDMODE_NONE (cutscene, camera, dead
	// player) so right-hand blocks (saber style / force / ammo) do not remain
	// visible on screen.
	if ( !modeName ) {
		if ( rml_hud->IsVisible() ) {
			rml_hud->Hide();
		}
	} else if ( !rml_hud->IsVisible() ) {
		rml_hud->Show();
	}

	// EVERY MODE CLASS IS CLEARED AND ONE IS SET, rather than setting the one
	// that is wanted. A class left behind from the previous mode would show two
	// arrangements at once, and the document deliberately shows nothing when no
	// class is set - so a mode with no class (a camera, a dead player) reads as
	// an empty display, which is the truth.
	{
		int i;

		for ( i = 0; i < HUDMODE_NUM_MODES; i++ ) {
			const char *name = CL_RmlHudModeName( i );

			if ( name ) {
				rml_hud->SetClass( va( "mode-%s", name ), name == modeName );
			}
		}
	}

	// A SABRE IN HAND IS ASKED OF THE GAME, not worked out here. The corner
	// that holds a round count holds a fighting style instead, and which
	// weapon number is a sabre differs between the two games - so the client,
	// which is one binary for both, has no business comparing against one.
	rml_hud->SetClass( "saber", ps->stats[STAT_HUD_AMMO] == HUD_AMMO_SABER );

	{
		const char *style = CL_RmlHudSaberStyle( ps->saberAnimLevel );

		CL_RmlSetText( rml_hud, "hud-saber", style ? style : "--" );
	}

	CL_RmlHudNumber( rml_hud, "hud-health", ps->stats[STAT_HEALTH] );
	CL_RmlHudNumber( rml_hud, "hud-armor", ps->stats[STAT_ARMOR] );
	// NEGATIVE AMMUNITION IS NOT A QUANTITY EITHER. Both negative answers put
	// nothing in this slot: with a sabre the document hides the row entirely
	// and shows the style beside it, and with no weapon there is nothing to
	// count. Writing the raw number would have put "-1 AMMO" on the screen.
	if ( ps->stats[STAT_HUD_AMMO] < 0 ) {
		CL_RmlSetText( rml_hud, "hud-ammo", "--" );
	} else {
		CL_RmlHudNumber( rml_hud, "hud-ammo", ps->stats[STAT_HUD_AMMO] );
	}
	CL_RmlHudNumber( rml_hud, "hud-force", ps->forcePower );

	{
		Rml::Element *row = rml_hud->GetElementById( "row-health" );

		if ( row ) {
			const int max = ps->stats[STAT_MAX_HEALTH];

			// The threshold is here and its appearance is in the document.
			// The retail display decided both inside CG_DrawHealth.
			row->SetClass( "low", max > 0 && ps->stats[STAT_HEALTH] * 4 < max );
		}
	}

	// THE NUMBER BELONGING TO WHATEVER THE PLAYER IS INSIDE, into whichever of
	// the four elements this mode owns.
	//
	// ONE STAT AND FOUR ELEMENTS rather than four stats: only one of the four
	// is ever on screen, because the document shows one mode at a time, so
	// four slots would be three zeroes and a number every frame. The element
	// is chosen by the mode that is already decided rather than by asking the
	// state again.
	{
		static const struct { int mode; const char *id; } slots[] = {
			{ HUDMODE_EMPLACED,	"hud-emplaced" },
			{ HUDMODE_ATST,		"hud-atst" },
			{ HUDMODE_TURRET,	"hud-turret" },
			{ HUDMODE_VEHICLE,	"hud-vehicle" },
		};

		size_t i;

		for ( i = 0; i < ARRAY_LEN( slots ); i++ ) {
			if ( slots[i].mode != ps->stats[STAT_HUD_MODE] ) {
				continue;
			}

			// MINUS ONE IS NOT A NUMBER TO PRINT. The game says -1 when it
			// could not work the value out - a chair with no owner, an ATST
			// with no activator, a maximum left at zero in the map - and the
			// display has to say the same thing rather than show "-1", which
			// reads as a quantity.
			if ( ps->stats[STAT_HUD_VALUE] < 0 ) {
				CL_RmlSetText( rml_hud, slots[i].id, "--" );
			} else {
				CL_RmlHudNumber( rml_hud, slots[i].id, ps->stats[STAT_HUD_VALUE] );
			}
		}
	}

	// THE RIDER'S FOUR, out of two packed words. Only shown in one mode, so
	// they are filled only in it - and "--" rather than a number wherever the
	// game said it did not know, which is a vehicle with one gun, or none.
	if ( ps->stats[STAT_HUD_MODE] == HUDMODE_VEHICLE ) {
		const int veh  = ps->stats[STAT_HUD_VEHICLE];
		const int guns = ps->stats[STAT_HUD_VEHICLE_AMMO];

		if ( veh < 0 ) {
			CL_RmlSetText( rml_hud, "hud-speed", "--" );
			CL_RmlSetText( rml_hud, "hud-turbo", "--" );
		} else {
			CL_RmlHudNumber( rml_hud, "hud-speed", HUD_UNPACK_LO( veh ) );
			CL_RmlHudNumber( rml_hud, "hud-turbo", HUD_UNPACK_HI( veh ) );
		}

		if ( guns < 0 ) {
			CL_RmlSetText( rml_hud, "hud-vguns", "--" );
		} else {
			CL_RmlSetText( rml_hud, "hud-vguns", va( "%d%% / %d%%",
				HUD_UNPACK_LO( guns ), HUD_UNPACK_HI( guns ) ) );
		}
	}

	// WHAT WAS DRAWN, not what was available, and the difference is the whole
	// reason the trace exists. A number the document has no element for is a
	// number nobody saw, so it is reported as -1 exactly as cgame reported it.
	s_hudTrace.mode		= modeName ? modeName : "none";
	s_hudTrace.health	= rml_hud->GetElementById( "hud-health" ) ? ps->stats[STAT_HEALTH] : -1;
	s_hudTrace.armor	= rml_hud->GetElementById( "hud-armor" ) ? ps->stats[STAT_ARMOR] : -1;
	s_hudTrace.ammo		= ps->stats[STAT_HUD_AMMO];
	s_hudTrace.force	= ps->forcePowersKnown ? ps->forcePower : -1;
	// AND value IS THE STAT ITSELF, deliberately, where the three above ask
	// whether the document had an element. There is nothing to ask: on foot
	// there IS no element for it and the game answers -1, so the two agree by
	// construction. Reporting the stat means a game that leaves a stale value
	// under a mode that has no element shows up in the line - which is the
	// fault this field exists to catch, and it would be hidden by an element
	// test that returned -1 for exactly that case.
	s_hudTrace.value	= ps->stats[STAT_HUD_VALUE];
	s_hudTrace.veh		= ps->stats[STAT_HUD_VEHICLE];
	s_hudTrace.guns		= ps->stats[STAT_HUD_VEHICLE_AMMO];

	CL_RmlHudTrace();
}

static int rml_lastLangGen = -1;

static void CL_RmlCheckLanguageReload( void )
{
	const int gen = SE_LanguageGeneration();
	if ( gen == rml_lastLangGen ) {
		return;
	}
	rml_lastLangGen = gen;
	CL_RmlLocaliseTree( rml_connect );
	CL_RmlLocaliseTree( rml_console );
	CL_RmlLocaliseTree( rml_inspector );
	CL_RmlLocaliseTree( rml_menu );
	CL_RmlLocaliseTree( rml_select );
	CL_RmlLocaliseTree( rml_hud );
}

qboolean CL_RmlSetSubtitle( const char *speaker, const char *text, qboolean inCamera )
{
	if ( !rml_active ) {
		return qfalse;
	}
	if ( rml_subtitles_tried && !rml_subtitles ) {
		return qfalse;
	}
	rml_sub_speaker = speaker ? speaker : "";
	rml_sub_text = text ? text : "";
	rml_sub_inCamera = inCamera ? qtrue : qfalse;
	rml_sub_dirty = qtrue;
	return qtrue;
}

static void CL_RmlSubtitles( void )
{
	if ( !rml_subtitles && !rml_subtitles_tried ) {
		const char *path = CL_RmlDocumentFor( "rml/subtitles.rml" );
		rml_subtitles_tried = qtrue;
		if ( path && path[0] ) {
			rml_subtitles = rml_context->LoadDocument( path );
		}
		if ( !rml_subtitles ) {
			return;
		}
		rml_subtitles->SetProperty( "z-index", RML_Z_SUBTITLES );
		rml_sub_dirty = qtrue;
	}

	if ( !rml_subtitles ) {
		return;
	}

	if ( rml_sub_dirty ) {
		rml_sub_dirty = qfalse;
		rml_subtitles->SetClass( "in-camera", rml_sub_inCamera != qfalse );
		if ( Rml::Element *sp = rml_subtitles->GetElementById( "sub-speaker" ) ) {
			sp->SetClass( "hidden", rml_sub_speaker.empty() );
			if ( rml_sub_speaker.empty() ) {
				sp->SetInnerRML( "" );
			} else {
				sp->SetInnerRML( CL_RmlEsc( rml_sub_speaker.c_str() ) + ": " );
			}
		}
		CL_RmlSetText( rml_subtitles, "sub-text", rml_sub_text.c_str() );
	}

	if ( rml_sub_text.empty() ) {
		if ( rml_subtitles->IsVisible() ) {
			rml_subtitles->Hide();
		}
	} else if ( !rml_subtitles->IsVisible() ) {
		rml_subtitles->Show();
	}
}

void CL_RmlFrame( void )
{
	CL_RmlCheckLanguageReload();
	const qboolean wantTest = ( cl_rmlTest && cl_rmlTest->integer ) ? qtrue : qfalse;
	const qboolean wantInspector = ( cl_inspector && cl_inspector->integer ) ? qtrue : qfalse;
	// rml_menu_closing is in here for a reason that is easy to lose: on the way
	// to NO screen at all, cl_rmlMenu is empty and rml_menu is already NULL, so
	// without it this function would return before CL_RmlMenu ever ran again -
	// and the document fading out would be left on screen at zero opacity,
	// forever, never closed.
	const qboolean wantMenu = ( cl_rmlMenu &&
		( cl_rmlMenu->string[0] || rml_menu || rml_menu_closing ) ) ? qtrue : qfalse;

	// The console, which is not behind a cvar and should not be: it is opened
	// with the key it has always been opened with, and whether it is drawn as a
	// document depends on one thing only - whether the document is there. An
	// install missing base/rml gets the old console and a line saying so.
	const qboolean wantConsole = ( Con_DisplayFrac() > 0.0f ) ? qtrue : qfalse;

	// THE FIFTH WANT. Only while there is a game to draw over and a snapshot to
	// read: cl.frame.ps is what the display shows, and an invalid frame is one
	// whose numbers mean nothing yet.
	const qboolean wantHud = ( cl_hud && cl_hud->integer &&
		cls.state == CA_ACTIVE && cl.frame.valid ) ? qtrue : qfalse;
	const qboolean wantSubtitles = ( cls.state == CA_ACTIVE && !rml_sub_text.empty() ) ? qtrue : qfalse;

	// THE CONSOLE GOING AWAY IS NOTICED HERE, ABOVE THE EARLY RETURN, and that
	// placement is the whole of a defect that made the game unplayable.
	//
	// The teardown used to be at the bottom, beside the code that shows it. But
	// the state it has to run in - the console shut and nothing else wanting
	// RmlUi - is exactly the state the return below fires on, so it never ran.
	// rml_console stayed non-NULL for the rest of the session, CL_RmlWantsMouse
	// went on answering yes, and CL_MouseEvent went on handing every mouse
	// movement to a document that was not on screen. Open the console once and
	// the view never turned again.
	//
	// The lesson is not about consoles. Cleanup put next to the thing it cleans
	// up reads well and runs in the wrong place: it belongs where the condition
	// it depends on is still true.
	if ( !wantConsole && rml_console ) {
		rml_console->Close();
		rml_console = nullptr;
			rml_console_tried = qfalse;
	}

	// And the display, for exactly the reason written above it: leaving the map
	// is the state the return below fires on, so a teardown at the bottom would
	// never run and the display would still be there over the main menu.
	if ( !wantHud && rml_hud ) {
		rml_hud->Close();
		rml_hud = nullptr;
		rml_hud_tried = qfalse;
		s_hudTraceSeen = qfalse;
	}
	if ( !wantHud && rml_select ) {
		rml_select->Close();
		rml_select = nullptr;
		rml_select_tried = qfalse;
	}
	if ( cls.state != CA_ACTIVE ) {
		if ( !rml_sub_text.empty() || !rml_sub_speaker.empty() ) {
			rml_sub_speaker.clear();
			rml_sub_text.clear();
			rml_sub_dirty = qtrue;
		}
		if ( rml_subtitles ) {
			rml_subtitles->Close();
			rml_subtitles = nullptr;
			rml_subtitles_tried = qfalse;
		}
	} else if ( !wantSubtitles && rml_subtitles && rml_subtitles->IsVisible() ) {
		rml_subtitles->Hide();
	}
	if ( !wantInspector && rml_inspector ) {
		rml_inspector->Close();
		rml_inspector = nullptr;
	}
	if ( !wantTest && rml_test_doc ) {
		rml_test_doc->Close();
		rml_test_doc = nullptr;
		rml_test_shown = qfalse;
	}

	CL_RmlFlushDirty();

	if ( !rml_active ||
		( !wantTest && !wantInspector && !wantMenu && !wantConsole && !wantHud && !wantSubtitles ) ) {
		return;
	}

	if ( !CL_RmlSpace() ) {
		return;					// no renderer yet, so no space to lay out in
	}

	if ( !rml_context ) {
		rml_context = Rml::CreateContext( "df3",
			Rml::Vector2i( (int)rml_spaceW, (int)rml_spaceH ) );

		if ( !rml_context ) {
			Com_Printf( S_COLOR_RED "RmlUi: CreateContext failed\n" );
			Cvar_Set( "cl_rmlTest", "0" );
			return;
		}

		// dp, not px, and this is the line that makes a document portable.
		//
		// Every length in every document is written in dp against a design box
		// 1280x720 tall; the ratio below turns those into the units of whatever
		// space the window happens to give us. A screen written once is then the
		// same size in the same place on a 4:3 monitor and on a 21:9 one, and
		// r_uiScale magnifies it without a document knowing there is such a
		// thing - because r_uiScale changes the SPACE, and the ratio follows.
		rml_context->SetDensityIndependentPixelRatio( rml_spaceH / RML_DESIGN_H );

		// The font the fixture and the game both have. Loaded by family name;
		// our font engine takes the bare name and finds the files itself.
		Rml::LoadFontFace( "franklin_medium" );
	}

	if ( wantTest && !rml_test_shown ) {
		Rml::ElementDocument *doc = rml_context->LoadDocumentFromMemory( rml_test_document );

		if ( !doc ) {
			Com_Printf( S_COLOR_RED "RmlUi: the test document did not parse\n" );
			Cvar_Set( "cl_rmlTest", "0" );
			return;
		}

		doc->SetProperty( "z-index", RML_Z_TEST );
		doc->Show();
		rml_test_doc = doc;
		rml_test_shown = qtrue;
		Com_Printf( "RmlUi: test document shown\n" );
	}

	// BEFORE the menu and the console rather than after, so that a document
	// loaded later sits above it. The z-index says the same thing and says it
	// more strongly; the order is belt as well as braces, and it costs nothing.
	if ( wantHud ) {
		CL_RmlHud();
		// Beside the display and governed by the same switch: the overlay is
		// part of it, and a player who has turned the display off has not
		// asked to keep one corner of it.
		CL_RmlSelect();
	}

	if ( wantSubtitles ) {
		CL_RmlSubtitles();
	}

	if ( wantInspector ) {
		CL_RmlInspector();
	}

	if ( wantMenu ) {
		CL_RmlMenu();

		if ( rml_menu && rml_menu_options ) {
			CL_RmlUpdateOptions( rml_menu, UI_SET_SETTINGS, qtrue );
		}
	}

	// LAST, so it is on top of everything else RmlUi has. A document loaded
	// later sits above one loaded earlier, and the console is what is read when
	// the rest has failed - the same rule that puts Con_DrawConsole after
	// _UI_Refresh in cl_scrn.cpp.
	//
	// Closed rather than hidden when the console is put away, and the flag
	// reset with it, so an install that gains base/rml between one opening and
	// the next gets the panel without a restart.
	if ( wantConsole ) {
		CL_RmlConsole();
	}

	// AND THE GAME STOPS WHILE A SCREEN IS UP.
	//
	// The old interface has done this since 2002 - UI_SetActiveMenu sets
	// cl_paused for "ingame" and for "datapad" - and the new one never did. So
	// opening the pause menu did not pause: enemies kept moving, and a person
	// reading their objectives could be killed while reading them.
	//
	// It got worse rather than better when a screen learned to say it covers
	// the window, because then the world was not drawn either. Running,
	// invisible, behind an opaque menu is the worst of the three states.
	//
	// ONLY WHAT WE SET, we clear. A cinematic pauses, a load pauses, and a menu
	// that cleared cl_paused on its way out because it happened to be up would
	// be unpausing something it never paused.
	{
		const qboolean want = ( ( rml_menu || rml_menu_closing ) &&
			cls.state == CA_ACTIVE ) ? qtrue : qfalse;

		if ( want != rml_paused ) {
			rml_paused = want;
			Cvar_Set( "cl_paused", want ? "1" : "0" );

			Com_Printf( "RmlUi: the game is %s\n", want ? "paused" : "running" );
		}
	}

	// THE WINDOW, not a picture inside it.
	//
	// SPACE2D_SCREEN reaches the edge of the monitor; SPACE2D_FRAME is a 4:3
	// rectangle centred in it with black beside. This drew in the second one
	// until today, which meant a document's body - its backdrop - stopped a
	// hundred and sixty pixels short of the edge on an ordinary widescreen and
	// nearly four hundred on 21:9. The content stays in a 16:9 box; see the
	// note on RML_DESIGN_H and the shell in df3.rcss.
	re.Set2DSpace( 1, 0.0f );

	rml_context->Update();

	rml_context->Render();

	// After the document, so it is on top of it.
	CL_RmlDrawCursor();

	// And back, because everything else the client draws expects the frame.
	// The space is reset at the top of each frame, but the head-up display is
	// drawn AFTER this one within the same frame.
	re.Set2DSpace( 0, 0.0f );
}

static Rml::ElementDocument *CL_RmlLoadCandidateDoc( const char *vfsPath )
{
	if ( !rml_context || !vfsPath || !vfsPath[0] ) {
		return nullptr;
	}

	Rml::Factory::ClearStyleSheetCache();
	Rml::Factory::ClearTemplateCache();

	rml_system.countingParseErrors = true;
	rml_system.parseErrorCount = 0;
	Rml::ElementDocument *candidate = rml_context->LoadDocument( vfsPath );
	rml_system.countingParseErrors = false;

	// RmlUi's XMLParser returns a non-null document even on broken markup,
	// reporting syntax issues via LT_ERROR. Reject any errored or empty doc
	// before closing the live document so last-known-good stays on screen.
	if ( !candidate || rml_system.parseErrorCount > 0 || candidate->GetNumChildren() == 0 ) {
		if ( candidate ) {
			candidate->Close();
			rml_context->Update();
		}
		Com_Printf( S_COLOR_YELLOW "HotReload: refusing malformed RmlUi '%s' (%d error(s)) - keeping last-known-good\n",
			vfsPath, rml_system.parseErrorCount );
		return nullptr;
	}

	return candidate;
}

qboolean CL_RmlHotReloadStyle( const char *vfsPath )
{
	if ( !rml_active || !rml_context || rml_inEvent ) {
		return qfalse;
	}

	Rml::Factory::ClearStyleSheetCache();
	Rml::Factory::ClearTemplateCache();

	// Reload style sheets on all open file-backed documents (skip in-memory
	// rml_test_doc and fading-out rml_menu_closing).
	Rml::ElementDocument *docs[] = {
		rml_hud,
		rml_select,
		rml_subtitles,
		rml_menu,
		rml_inspector,
		rml_console,
		rml_connect,
	};

	int reloaded = 0;
	for ( Rml::ElementDocument *doc : docs ) {
		if ( doc ) {
			doc->ReloadStyleSheet();
			++reloaded;
		}
	}

	if ( reloaded > 0 ) {
		rml_context->Update();
		Com_Printf( "HotReload: reloaded RmlUi stylesheet '%s' (%d document%s)\n",
			( vfsPath && vfsPath[0] ) ? vfsPath : "*.rcss",
			reloaded, reloaded == 1 ? "" : "s" );
		return qtrue;
	}
	return qfalse;
}

qboolean CL_RmlHotReloadDocument( const char *vfsPath )
{
	if ( !rml_active || !rml_context || !vfsPath || !vfsPath[0] || rml_inEvent ) {
		return qfalse;
	}

	// Clear negative-load guards so previously missing or broken files can load.
	if ( rml_menu_failed[0] && !Q_stricmp( rml_menu_failed, vfsPath ) ) {
		rml_menu_failed[0] = '\0';
	}
	if ( !Q_stricmp( vfsPath, "rml/console.rml" ) ) {
		rml_console_tried = qfalse;
	}
	if ( !Q_stricmp( vfsPath, "rml/connect.rml" ) ) {
		rml_connect_tried = qfalse;
	}
	if ( !Q_stricmp( vfsPath, "rml/hud.rml" ) ) {
		rml_hud_tried = qfalse;
	}
	if ( !Q_stricmp( vfsPath, "rml/select.rml" ) ) {
		rml_select_tried = qfalse;
	}
	if ( !Q_stricmp( vfsPath, "rml/subtitles.rml" ) ) {
		rml_subtitles_tried = qfalse;
	}

	int reloaded = 0;

	if ( rml_menu && !Q_stricmp( rml_menu->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		const int prevRow = rml_menu_row;
		rml_menu->Close();
		rml_menu = next;
		CL_RmlAssembleMenu( rml_menu, qfalse );
		if ( prevRow >= 0 && !rml_rows.empty() ) {
			const int clamped = ( prevRow < (int)rml_rows.size() ) ? prevRow : ( (int)rml_rows.size() - 1 );
			CL_RmlFocusRow( clamped );
		}
		rml_menu->SetProperty( "animation", "none" );
		rml_menu->SetProperty( "transition", "none" );
		rml_menu->SetProperty( "z-index", RML_Z_MENU );
		rml_menu->Show();
		++reloaded;
	}

	if ( rml_console && !Q_stricmp( rml_console->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_console->Close();
		rml_console = next;
		CL_RmlLocaliseTree( rml_console );
		CL_RmlBuildTabs( rml_console );
		CL_RmlBuildOptions( rml_console, "options", UI_SET_DEBUG, qfalse, rml_console_tab );
		rml_console->AddEventListener( "click", &rml_listener );
		rml_console->SetProperty( "z-index", RML_Z_CONSOLE );
		rml_console->Show();
		++reloaded;
	}

	if ( rml_inspector && !Q_stricmp( rml_inspector->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_inspector->Close();
		rml_inspector = next;
		CL_RmlLocaliseTree( rml_inspector );
		CL_RmlBuildOptions( rml_inspector, "options", UI_SET_DEBUG, qfalse, -1 );
		rml_inspector->AddEventListener( "click", &rml_listener );
		rml_inspector->SetProperty( "z-index", RML_Z_INSPECTOR );
		rml_inspector->Show();
		++reloaded;
	}

	if ( rml_hud && !Q_stricmp( rml_hud->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_hud->Close();
		rml_hud = next;
		CL_RmlLocaliseTree( rml_hud );
		rml_hud->SetProperty( "z-index", RML_Z_HUD );
		rml_hud->Show();
		++reloaded;
	}

	if ( rml_select && !Q_stricmp( rml_select->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_select->Close();
		rml_select = next;
		CL_RmlLocaliseTree( rml_select );
		rml_select->SetProperty( "z-index", RML_Z_SELECT );
		rml_select->Show();
		++reloaded;
	}

	if ( rml_subtitles && !Q_stricmp( rml_subtitles->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_subtitles->Close();
		rml_subtitles = next;
		rml_subtitles->SetProperty( "z-index", RML_Z_SUBTITLES );
		rml_sub_dirty = qtrue;
		if ( !rml_sub_text.empty() ) {
			rml_subtitles->Show();
		}
		++reloaded;
	}

	if ( rml_connect && !Q_stricmp( rml_connect->GetSourceURL().c_str(), vfsPath ) ) {
		Rml::ElementDocument *next = CL_RmlLoadCandidateDoc( vfsPath );
		if ( !next ) {
			return qfalse;
		}
		rml_connect->Close();
		rml_connect = next;
		CL_RmlLocaliseTree( rml_connect );
		rml_connect->Show();
		++reloaded;
	}

	if ( reloaded > 0 ) {
		rml_context->Update();
		Com_Printf( "HotReload: reloaded RmlUi document '%s'\n", vfsPath );
		return qtrue;
	}
	return qfalse;
}

void CL_RmlReleaseTextures( void )
{
	if ( !rml_active || !rml_context ) {
		return;
	}
	// Release RmlUi's texture database only (NOT ReleaseFontResources, which
	// would drop loaded font faces) so sprite/icon dimensions re-query from the renderer.
	Rml::ReleaseTextures();
}

#else // DF3_RMLUI

void CL_RmlFrame( void ) {}
qboolean CL_RmlWantsMouse( void ) { return qfalse; }
qboolean CL_RmlIsFullscreen( void ) { return qfalse; }
qboolean CL_RmlConsoleShown( void ) { return qfalse; }
qboolean CL_ConsoleWantsMouse( void ) { return qfalse; }
qboolean CL_RmlWantsKeys( void ) { return qfalse; }
qboolean CL_RmlIsBinding( void ) { return qfalse; }
qboolean CL_RmlOpenMenu( qboolean ) { return qfalse; }
qboolean CL_RmlSetActiveMenu( const char * ) { return qfalse; }
void CL_RmlClearFailedMenu( void ) {}
qboolean CL_RmlKeyEvent( int, qboolean ) { return qfalse; }
void CL_RmlMouseMove( int, int ) {}
qboolean CL_RmlCursorPos( float *, float * ) { return qfalse; }
void CL_RmlMouseButton( int, qboolean ) {}
void CL_RmlRendererLost( void ) {}
qboolean CL_RmlHotReloadStyle( const char * ) { return qfalse; }
qboolean CL_RmlHotReloadDocument( const char * ) { return qfalse; }
void CL_RmlReleaseTextures( void ) {}
qboolean CL_RmlConnect( void ) { return qfalse; }
void CL_RmlConnectDone( void ) {}
qboolean CL_RmlSetSubtitle( const char *, const char *, qboolean ) { return qfalse; }

// Says so, rather than saying nothing.
//
// The bench looks for a line beginning "RmlUi: " to know the interface library
// is there. Without this line a build with BuildRmlUi off is a build where that
// check fails for a reason nobody would guess from the message, and the check
// would have to know about the build option - which is a check that tests the
// build system instead of the engine.
void CL_RmlInit( void ) { Com_Printf( "RmlUi: not built in\n" ); }
void CL_RmlShutdown( void ) {}
qboolean CL_RmlActive( void ) { return qfalse; }

#endif // DF3_RMLUI
