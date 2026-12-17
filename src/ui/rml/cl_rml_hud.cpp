/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// RmlUi in-game HUD, selection overlay and subtitles (UI-96).

#include "cl_rml_local.h"
#include "rml_text.h"
#include "client/cl_loadout.h"
#include "core/statindex.h"

static_assert( STAT_HUD_SELECT < MAX_STATS,
	"STAT_HUD_SELECT must fit inside playerState_t::stats[MAX_STATS]" );

#ifdef DF3_RMLUI

Rml::ElementDocument	*rml_hud;
qboolean				rml_hud_tried;
Rml::ElementDocument	*rml_select;
qboolean				rml_select_tried;
Rml::ElementDocument	*rml_subtitles;
qboolean				rml_subtitles_tried;
static std::string			rml_sub_speaker;
std::string			rml_sub_text;
static qboolean				rml_sub_inCamera = qfalse;
qboolean				rml_sub_dirty = qfalse;

// EVERY DOCUMENT POINTER GOES WHEN ITS CONTEXT DOES, and these were the ones
// that did not. The display and the selector arrived after the list in
// CL_RmlRendererLost was written (0693d1d, 6 September), and the context they
// hang off is removed on every vid_restart: the next frame found rml_hud still
// set, called Close() on a document RmlUi had already freed, and the engine died
// in Context::UnloadDocument - under CG_Init, on the loading screen, where the
// display is not wanted and so is closed. smokevidrestart's segfault, on about
// half its runs.
void CL_RmlForgetLaterDocuments( void )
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

void CL_RmlHudResetOnLeave( qboolean wantHud, qboolean wantSubtitles )
{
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
}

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

// CL_RmlSelect
void CL_RmlSelect( void )
{
	const playerState_t	*ps = &cl.frame.ps;
	const int			packed = ps->stats[STAT_HUD_SELECT];
	const int			kind = HUD_UNPACK_HI( packed );
	const int			item = HUD_UNPACK_LO( packed );
	const char			*kindName;

	// LOAD ON DEMAND MEANS ON DEMAND, and the first version of this did not.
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

void CL_RmlHud( void )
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

void CL_RmlSubtitles( void )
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

#endif // DF3_RMLUI
