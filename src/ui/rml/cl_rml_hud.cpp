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
#include "client/vmachine.h"
#include "engine/api/hud.h"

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
static int			s_selTraceLastKind = -1;
static int			s_selTraceLastItem = -1;

static qboolean CL_RmlHudGet( hudState_t *out )
{
	if ( !out ) {
		return qfalse;
	}
	memset( out, 0, sizeof( *out ) );
	out->mode = HUDMODE_NONE;
	out->ammo = HUD_AMMO_NONE;
	out->modeValue = -1;
	out->vehSpeed = -1;
	out->vehTurbo = -1;
	out->vehAmmo0 = -1;
	out->vehAmmo1 = -1;
	if ( !cls.cgameStarted ) {
		return qfalse;
	}
	VM_Call( CG_GET_HUD_STATE, (intptr_t)out );
	if ( out->version != HUD_STATE_VERSION ) {
		return qfalse;
	}
	return qtrue;
}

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
		s_selTraceLastKind = -1;
		s_selTraceLastItem = -1;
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
	hudState_t	hud;
	if ( !CL_RmlHudGet( &hud ) ) {
		return;
	}
	const int	kind = hud.selectKind;
	const int	item = hud.selectItem;
	const char	*kindName;

	// LOAD ON DEMAND MEANS ON DEMAND, and the first version of this did not.
	if ( !rml_select && kind == HUDSEL_NONE ) {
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
	if ( cl_hudTrace && cl_hudTrace->integer
		&& ( kind != s_selTraceLastKind || item != s_selTraceLastItem ) )
	{
		s_selTraceLastKind = kind;
		s_selTraceLastItem = item;
		Com_Printf( "DF3SEL kind=%d item=%d\n", kind, item );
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

	// THE PACK, weapons only - see the note in the document.
	if ( kind == HUDSEL_WEAPON ) {
		Rml::Element *owned = rml_select->GetElementById( "owned" );

		if ( owned ) {
			const int mask = hud.weaponsMask;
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
	hudState_t	hud;
	const char	*modeName;

	if ( !CL_RmlHudGet( &hud ) ) {
		return;
	}

	if ( !rml_hud && !rml_hud_tried ) {
		const char *path = CL_RmlDocumentFor( "rml/hud.rml" );

		rml_hud_tried = qtrue;

		if ( FS_ReadFile( path, nullptr ) > 0 ) {
			rml_hud = rml_context->LoadDocument( path );
		}

		if ( !rml_hud ) {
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

	modeName = CL_RmlHudModeName( hud.mode );

	if ( !modeName ) {
		if ( rml_hud->IsVisible() ) {
			rml_hud->Hide();
		}
	} else if ( !rml_hud->IsVisible() ) {
		rml_hud->Show();
	}

	{
		int i;

		for ( i = 0; i < HUDMODE_NUM_MODES; i++ ) {
			const char *name = CL_RmlHudModeName( i );

			if ( name ) {
				rml_hud->SetClass( va( "mode-%s", name ), name == modeName );
			}
		}
	}

	rml_hud->SetClass( "saber", hud.ammo == HUD_AMMO_SABER );

	{
		const char *style = CL_RmlHudSaberStyle( hud.saberStyle );

		CL_RmlSetText( rml_hud, "hud-saber", style ? style : "--" );
	}

	CL_RmlHudNumber( rml_hud, "hud-health", hud.health );
	CL_RmlHudNumber( rml_hud, "hud-armor", hud.armor );
	if ( hud.ammo < 0 ) {
		CL_RmlSetText( rml_hud, "hud-ammo", "--" );
	} else {
		CL_RmlHudNumber( rml_hud, "hud-ammo", hud.ammo );
	}
	CL_RmlHudNumber( rml_hud, "hud-force", hud.forcePower );

	{
		Rml::Element *row = rml_hud->GetElementById( "row-health" );

		if ( row ) {
			const int max = hud.maxHealth;

			row->SetClass( "low", max > 0 && hud.health * 4 < max );
		}
	}

	{
		static const struct { int mode; const char *id; } slots[] = {
			{ HUDMODE_EMPLACED,	"hud-emplaced" },
			{ HUDMODE_ATST,		"hud-atst" },
			{ HUDMODE_TURRET,	"hud-turret" },
			{ HUDMODE_VEHICLE,	"hud-vehicle" },
		};

		size_t i;

		for ( i = 0; i < ARRAY_LEN( slots ); i++ ) {
			if ( slots[i].mode != hud.mode ) {
				continue;
			}

			if ( hud.modeValue < 0 ) {
				CL_RmlSetText( rml_hud, slots[i].id, "--" );
			} else {
				CL_RmlHudNumber( rml_hud, slots[i].id, hud.modeValue );
			}
		}
	}

	if ( hud.mode == HUDMODE_VEHICLE ) {
		if ( hud.vehSpeed < 0 && hud.vehTurbo < 0 ) {
			CL_RmlSetText( rml_hud, "hud-speed", "--" );
			CL_RmlSetText( rml_hud, "hud-turbo", "--" );
		} else {
			CL_RmlHudNumber( rml_hud, "hud-speed", hud.vehSpeed < 0 ? 0 : hud.vehSpeed );
			CL_RmlHudNumber( rml_hud, "hud-turbo", hud.vehTurbo < 0 ? 0 : hud.vehTurbo );
		}

		if ( hud.vehAmmo0 < 0 && hud.vehAmmo1 < 0 ) {
			CL_RmlSetText( rml_hud, "hud-vguns", "--" );
		} else {
			CL_RmlSetText( rml_hud, "hud-vguns", va( "%d%% / %d%%",
				hud.vehAmmo0 < 0 ? 0 : hud.vehAmmo0,
				hud.vehAmmo1 < 0 ? 0 : hud.vehAmmo1 ) );
		}
	}

	s_hudTrace.mode		= modeName ? modeName : "none";
	s_hudTrace.health	= rml_hud->GetElementById( "hud-health" ) ? hud.health : -1;
	s_hudTrace.armor	= rml_hud->GetElementById( "hud-armor" ) ? hud.armor : -1;
	s_hudTrace.ammo		= hud.ammo;
	s_hudTrace.force	= hud.forceKnown ? hud.forcePower : -1;
	s_hudTrace.value	= hud.modeValue;
	s_hudTrace.veh		= ( hud.vehSpeed < 0 && hud.vehTurbo < 0 ) ? -1
		: ( ( ( ( hud.vehTurbo < 0 ? 0 : hud.vehTurbo ) & 0xff ) << 8 )
			| ( ( hud.vehSpeed < 0 ? 0 : hud.vehSpeed ) & 0xff ) );
	s_hudTrace.guns		= ( hud.vehAmmo0 < 0 && hud.vehAmmo1 < 0 ) ? -1
		: ( ( ( ( hud.vehAmmo1 < 0 ? 0 : hud.vehAmmo1 ) & 0xff ) << 8 )
			| ( ( hud.vehAmmo0 < 0 ? 0 : hud.vehAmmo0 ) & 0xff ) );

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
