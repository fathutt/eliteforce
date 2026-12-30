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
#include "rml_episodes.h"
#include "rml_turbolift.h"
#include "rml_hud_logic.h"
#include "rml_text.h"
#include "client/vmachine.h"
#include "engine/api/hud.h"

#ifdef DF3_RMLUI

Rml::ElementDocument	*rml_hud;
qboolean				rml_hud_tried;
Rml::ElementDocument	*rml_zoom;
qboolean				rml_zoom_tried;
Rml::ElementDocument	*rml_select;
qboolean				rml_select_tried;
Rml::ElementDocument	*rml_subtitles;
qboolean				rml_subtitles_tried;
static std::string			rml_sub_speaker;
std::string			rml_sub_text;
static qboolean				rml_sub_inCamera = qfalse;
qboolean				rml_sub_dirty = qfalse;
static std::string			s_lastEpisodeKey;
static int					s_epCardUntilMs = 0;
static int					s_prevHealth = -1;
static int					s_prevArmor = -1;
static int					s_visorHitUntilMs = 0;
static float				s_lastVisorRightDp = -1.0f;
static float				s_lastVisorTopDp = -999.0f;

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
	rml_zoom = nullptr;
	rml_zoom_tried = qfalse;
	rml_select = nullptr;
	rml_select_tried = qfalse;
	rml_subtitles = nullptr;
	rml_subtitles_tried = qfalse;
	rml_sub_dirty = qtrue;
	s_lastEpisodeKey.clear();
	s_epCardUntilMs = 0;
	s_prevHealth = -1;
	s_prevArmor = -1;
	s_visorHitUntilMs = 0;
	s_lastVisorRightDp = -1.0f;
	s_lastVisorTopDp = -999.0f;
}

typedef struct hudTrace_s
{
	const char	*mode;
	int		health;
	int		armor;
	int		ammo;
	int		value;
	int		bacta;
	int		battery;
	int		heat;
	int		o2;
} hudTrace_t;

static hudTrace_t	s_hudTrace;
static hudTrace_t	s_hudTraceLast;
static qboolean		s_hudTraceSeen = qfalse;
static int			s_selTraceLastKind = -1;
static int			s_selTraceLastItem = -1;
static int			s_zoomTraceLastMode = -1;
static int			s_zoomTraceLastTurret = -1;
static int			s_zoomTraceLastTricorder = -1;

static qboolean CL_RmlHudGet( hudState_t *out )
{
	if ( !out ) {
		return qfalse;
	}
	memset( out, 0, sizeof( *out ) );
	out->mode = HUDMODE_NONE;
	out->ammo = HUD_AMMO_NONE;
	out->reserveAmmo = -1;
	out->altAmmo = -1;
	out->modeValue = -1;
	out->o2Pct = 100;
	out->coolWinStartPct = 42;
	out->coolWinEndPct = 66;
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
		s_lastVisorRightDp = -1.0f;
		s_lastVisorTopDp = -999.0f;
	}
	if ( !wantHud && rml_zoom ) {
		rml_zoom->Close();
		rml_zoom = nullptr;
		rml_zoom_tried = qfalse;
		s_zoomTraceLastMode = -1;
		s_zoomTraceLastTurret = -1;
		s_zoomTraceLastTricorder = -1;
	}
	if ( !wantHud && rml_select ) {
		rml_select->Close();
		rml_select = nullptr;
		rml_select_tried = qfalse;
		s_selTraceLastKind = -1;
		s_selTraceLastItem = -1;
	}
	CL_RmlWheelResetOnLeave( wantHud );
	if ( cls.state != CA_ACTIVE && cls.state != CA_CINEMATIC ) {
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
		&& s_hudTrace.value == s_hudTraceLast.value
		&& s_hudTrace.bacta == s_hudTraceLast.bacta
		&& s_hudTrace.battery == s_hudTraceLast.battery
		&& s_hudTrace.heat == s_hudTraceLast.heat
		&& s_hudTrace.o2 == s_hudTraceLast.o2 )
	{
		return;
	}

	s_hudTraceLast = s_hudTrace;
	s_hudTraceSeen = qtrue;

	Com_Printf( "DF3HUD mode=%s health=%d armor=%d ammo=%d value=%d "
		"bacta=%d battery=%d heat=%d o2=%d\n",
		s_hudTrace.mode,
		s_hudTrace.health, s_hudTrace.armor, s_hudTrace.ammo,
		s_hudTrace.value, s_hudTrace.bacta, s_hudTrace.battery,
		s_hudTrace.heat, s_hudTrace.o2 );
}

static void CL_RmlSetMeter( Rml::ElementDocument *doc, const char *fillId, int pct, bool low )
{
	if ( !doc || !fillId ) {
		return;
	}
	if ( Rml::Element *el = doc->GetElementById( fillId ) ) {
		if ( pct < 0 ) {
			pct = 0;
		} else if ( pct > 100 ) {
			pct = 100;
		}
		el->SetProperty( "width", va( "%d%%", pct ) );
		el->SetClass( "low", low );
	}
}

// CL_RmlZoom (UI-22, UI-68)
void CL_RmlZoom( void )
{
	hudState_t hud;
	if ( !CL_RmlHudGet( &hud ) ) {
		return;
	}

	const bool inGameplay = ( hud.mode != HUDMODE_NONE )
		&& ( cls.state != CA_CINEMATIC )
		&& !CL_IsRunningInGameCinematic();
	const char *zoomName = inGameplay ? DF3_HudZoomModeName( hud.zoomMode ) : nullptr;
	const bool tricorderOn = inGameplay && ( ( hud.viewModeMask & ~1u ) != 0 );
	const bool anyOverlay = ( zoomName != nullptr ) || ( inGameplay && hud.turretOverlay != 0 ) || tricorderOn;

	if ( cl_hudTrace && cl_hudTrace->integer
		&& ( hud.zoomMode != s_zoomTraceLastMode
			|| hud.turretOverlay != s_zoomTraceLastTurret
			|| ( tricorderOn ? 1 : 0 ) != s_zoomTraceLastTricorder ) )
	{
		s_zoomTraceLastMode = hud.zoomMode;
		s_zoomTraceLastTurret = hud.turretOverlay;
		s_zoomTraceLastTricorder = tricorderOn ? 1 : 0;
		Com_Printf( "DF3ZOOM mode=%s turret=%d tricorder=%d\n",
			zoomName ? zoomName : "none",
			hud.turretOverlay ? 1 : 0,
			tricorderOn ? 1 : 0 );
	}

	if ( !rml_zoom && !anyOverlay ) {
		return;
	}

	if ( !rml_zoom && !rml_zoom_tried ) {
		const char *path = CL_RmlDocumentFor( "rml/zoom.rml" );
		rml_zoom_tried = qtrue;
		if ( FS_ReadFile( path, nullptr ) > 0 ) {
			rml_zoom = rml_context->LoadDocument( path );
		}
		if ( !rml_zoom ) {
			Com_Printf( S_COLOR_YELLOW "RmlUi: no zoom overlay at %s\n", path );
			return;
		}
		CL_RmlLocaliseTree( rml_zoom );
		rml_zoom->SetProperty( "z-index", RML_Z_ZOOM );
		Com_Printf( "RmlUi: showing %s\n", path );
	}

	if ( !rml_zoom ) {
		return;
	}

	if ( !anyOverlay ) {
		if ( rml_zoom->IsVisible() ) {
			rml_zoom->Hide();
		}
		return;
	}

	if ( !rml_zoom->IsVisible() ) {
		rml_zoom->Show();
	}

	rml_zoom->SetClass( "zoom-binoculars", hud.zoomMode == 1 );
	rml_zoom->SetClass( "zoom-disruptor", hud.zoomMode == 2 );
	rml_zoom->SetClass( "zoom-nvg", hud.zoomMode == 3 );
	rml_zoom->SetClass( "zoom-thermal", hud.zoomMode == 4 );
	rml_zoom->SetClass( "overlay-turret", hud.turretOverlay != 0 );
	rml_zoom->SetClass( "overlay-tricorder", tricorderOn );

	const int battPct = DF3_HudBatteryPercent( hud.batteryCharge, hud.batteryMax );
	const bool battLow = DF3_HudBatteryLow( hud.batteryCharge, hud.batteryMax );

	if ( tricorderOn ) {
		const char *scanLabel = "TRICORDER SCAN";
		if ( hud.viewModeMask & ( 1u << 1 ) ) {
			scanLabel = "STRUCTURAL INTEGRITY";
		} else if ( hud.viewModeMask & ( 1u << 2 ) ) {
			scanLabel = "TRIPWIRE DETECTION";
		} else if ( hud.viewModeMask & ( 1u << 3 ) ) {
			scanLabel = "NIGHT VISION";
		} else if ( hud.viewModeMask & ( 1u << 4 ) ) {
			scanLabel = "FORCEFIELD ANALYSIS";
		} else if ( hud.viewModeMask & ( 1u << 5 ) ) {
			scanLabel = "BIO-SCAN";
		} else if ( hud.viewModeMask & ( 1u << 6 ) ) {
			scanLabel = "ENERGY SIGNATURE";
		}
		CL_RmlSetText( rml_zoom, "zoom-tricorder-mode", scanLabel );
		const int yaw = DF3_HudNormalizeYaw( hud.viewYaw );
		CL_RmlSetText( rml_zoom, "zoom-tricorder-compass", va( "%s %03d", DF3_HudCompassCardinal( yaw ), yaw ) );
		char mapStatus[96];
		CL_RmlMapStatusText( mapStatus, sizeof( mapStatus ) );
		CL_RmlSetText( rml_zoom, "zoom-tricorder-map", mapStatus );
	}

	const int effectiveZoomFov = ( hud.zoomFov > 0 ) ? hud.zoomFov : 40;
	if ( hud.zoomMode == 1 ) {
		char magBuf[16];
		DF3_HudFormatMagnification( effectiveZoomFov, magBuf, sizeof( magBuf ) );
		CL_RmlSetText( rml_zoom, "zoom-mag", magBuf );
		const int yaw = DF3_HudNormalizeYaw( hud.viewYaw );
		CL_RmlSetText( rml_zoom, "zoom-compass", va( "%s %03d", DF3_HudCompassCardinal( yaw ), yaw ) );
		CL_RmlSetText( rml_zoom, "zoom-binoc-batt", va( "%d%%", battPct ) );
		CL_RmlSetMeter( rml_zoom, "zoom-binoc-fill", battPct, battLow );
	} else if ( hud.zoomMode == 2 ) {
		char magBuf[16];
		DF3_HudFormatMagnification( effectiveZoomFov, magBuf, sizeof( magBuf ) );
		CL_RmlSetText( rml_zoom, "zoom-disp-mag", magBuf );
		CL_RmlSetText( rml_zoom, "zoom-charge-pct", va( "%d%%", hud.zoomCharge ) );
		CL_RmlSetMeter( rml_zoom, "zoom-charge-fill", hud.zoomCharge, false );
	} else if ( hud.zoomMode == 3 ) {
		CL_RmlSetText( rml_zoom, "zoom-nvg-batt", va( "%d%%", battPct ) );
		CL_RmlSetMeter( rml_zoom, "zoom-nvg-fill", battPct, battLow );
	} else if ( hud.zoomMode == 4 ) {
		CL_RmlSetText( rml_zoom, "zoom-therm-batt", va( "%d%%", battPct ) );
		CL_RmlSetMeter( rml_zoom, "zoom-therm-fill", battPct, battLow );
	}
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
	case HUDSEL_INVENTORY:	kindName = "inventory";	break;
	default:				kindName = nullptr;		break;
	}

	// Every class cleared and one set, for the reason the head-up display
	// gives: a class left behind would show two overlays at once, and no class
	// at all is the document's own way of showing nothing.
	rml_select->SetClass( "sel-weapon", kindName && !strcmp( kindName, "weapon" ) );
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

	if ( cls.state == CA_CINEMATIC || CL_IsRunningInGameCinematic() ) {
		hud.mode = HUDMODE_NONE;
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

		rml_hud->SetClass( "mode-none", hud.mode == HUDMODE_NONE );
		for ( i = 0; i < HUDMODE_NUM_MODES; i++ ) {
			const char *name = CL_RmlHudModeName( i );

			if ( name ) {
				rml_hud->SetClass( va( "mode-%s", name ), name == modeName );
			}
		}
	}

	CL_RmlHudNumber( rml_hud, "hud-health", hud.health );
	CL_RmlHudNumber( rml_hud, "hud-armor", hud.armor );
	const int healthMax = hud.maxHealth > 0 ? hud.maxHealth : 100;
	const int armorMax = hud.maxArmor > 0 ? hud.maxArmor : 100;
	const int healthPct = DF3_HudBatteryPercent( hud.health, healthMax );
	const int armorPct = DF3_HudBatteryPercent( hud.armor, armorMax );
	const bool healthLow = ( healthMax > 0 && hud.health * 5 < healthMax );
	CL_RmlSetMeter( rml_hud, "hud-health-fill", healthPct, healthLow );
	CL_RmlSetMeter( rml_hud, "hud-armor-fill", armorPct, false );

	{
		const int nowMs = Sys_Milliseconds();
		if ( s_prevHealth >= 0 && ( hud.health < s_prevHealth || hud.armor < s_prevArmor ) ) {
			s_visorHitUntilMs = nowMs + 420;
		}
		s_prevHealth = hud.health;
		s_prevArmor = hud.armor;
		const float timedHit = ( nowMs < s_visorHitUntilMs )
			? std::clamp( (float)( s_visorHitUntilMs - nowMs ) / 420.0f, 0.0f, 1.0f )
			: 0.0f;
		const float hitIntensity = std::max( timedHit, std::clamp( hud.visorHitIntensity, 0.0f, 1.0f ) );
		rml_hud->SetClass( "visor-hit", hitIntensity > 0.08f );
		rml_hud->SetClass( "visor-low", healthLow );
		rml_hud->SetClass( "visor-tricorder", ( hud.viewModeMask & ~1u ) != 0 );

		// UI-04: Anchor right-side monocle visor inside the 16:9 safe-zone on ultrawide
		// displays and apply subtle head-turn/landing micro-parallax.
		if ( Rml::Element *visor = rml_hud->GetElementById( "monocle-visor" ) ) {
			const float baseRightDp = DF3_HudRightVisorSafeRightDp( rml_spaceW, rml_spaceH, 0.020f );
			const float shiftX = DF3_HudVisorParallaxDp( hud.visorLagX, 6.5f );
			const float shiftY = DF3_HudVisorParallaxDp( hud.visorLagY, 5.0f );
			const float targetRightDp = std::max( 4.0f, baseRightDp - shiftX );
			if ( std::fabs( targetRightDp - s_lastVisorRightDp ) > 0.15f ) {
				s_lastVisorRightDp = targetRightDp;
				visor->SetProperty( "right", va( "%.1fdp", targetRightDp ) );
			}
			if ( std::fabs( shiftY - s_lastVisorTopDp ) > 0.15f ) {
				s_lastVisorTopDp = shiftY;
				visor->SetProperty( "top", va( "%.1fdp", shiftY ) );
			}
		}
	}

	CL_RmlHudNumber( rml_hud, "hud-bacta", hud.bactaCount );
	const int battPct = DF3_HudBatteryPercent( hud.batteryCharge, hud.batteryMax );
	const bool battLow = DF3_HudBatteryLow( hud.batteryCharge, hud.batteryMax );
	CL_RmlSetText( rml_hud, "hud-battery", va( "%d%%", battPct ) );
	if ( Rml::Element *rowBatt = rml_hud->GetElementById( "row-battery" ) ) {
		rowBatt->SetClass( "low", battLow );
	}
	const bool showUseHint = ( hud.useableHint != 0 ) && ( hud.mode != HUDMODE_NONE );
	rml_hud->SetClass( "use-hint", showUseHint );
	if ( showUseHint ) {
		const char *hintLabel = DF3_HudContextMarkerLabel( hud.useableHint );
		if ( hintLabel ) {
			CL_RmlSetText( rml_hud, "hud-use",
				va( "[%s] %s", DF3_HudContextMarkerKey( hud.useableHint ), hintLabel ) );
		} else {
			CL_RmlSetText( rml_hud, "hud-use", CL_RmlText( "ENGINE_HUD_USE" ) );
		}
	}

	// EF2 LCARS weapon/ammo/reserve bars and mission objective toast (UI-01).
	CL_RmlSetText( rml_hud, "hud-weapon", hud.weaponName[0] ? hud.weaponName : "STARFLEET ISSUE" );
	const int ammoPct = ( hud.ammo >= 0 && hud.ammoMax > 0 )
		? DF3_HudBatteryPercent( hud.ammo, hud.ammoMax )
		: ( hud.ammo > 0 ? 100 : 0 );
	const bool ammoLow = ( hud.ammo >= 0 && hud.ammoMax > 0 && ammoPct <= 20 );
	CL_RmlSetMeter( rml_hud, "hud-ammo-fill", ammoPct, ammoLow );
	rml_hud->SetClass( "visor-low-ammo", ammoLow );
	if ( hud.reserveAmmo < 0 ) {
		CL_RmlSetText( rml_hud, "hud-reserve", "--" );
		CL_RmlSetMeter( rml_hud, "hud-reserve-fill", 0, false );
	} else {
		CL_RmlHudNumber( rml_hud, "hud-reserve", hud.reserveAmmo );
		const int resPct = ( hud.reserveMax > 0 )
			? DF3_HudBatteryPercent( hud.reserveAmmo, hud.reserveMax )
			: ( hud.reserveAmmo > 0 ? 100 : 0 );
		CL_RmlSetMeter( rml_hud, "hud-reserve-fill", resPct, hud.reserveMax > 0 && resPct <= 20 );
	}
	if ( hud.altAmmo >= 0 ) {
		CL_RmlHudNumber( rml_hud, "hud-alt-ammo", hud.altAmmo );
	} else {
		CL_RmlSetText( rml_hud, "hud-alt-ammo", "--" );
	}
	const bool hasObj = hud.objectiveHint[0] != '\0';
	rml_hud->SetClass( "obj-active", hasObj );
	if ( hasObj ) {
		CL_RmlSetText( rml_hud, "hud-obj-text", hud.objectiveHint );
	}

	// Serialized episode title card on entering a new episode or ship hub (UI-02).
	{
		const char *gameId = Com_GameId();
		const char *mapName = Cvar_VariableString( "mapname" );
		const df3::CampaignConfig *cfg = CL_RmlCampaignConfig();
		const df3::CampaignEpisode *ep = DF3_FindEpisodeForMap( cfg, mapName );
		const int nowMs = Sys_Milliseconds();
		if ( ep ) {
			const bool inGameplay = ( hud.mode != HUDMODE_NONE );
			const std::string epKey = std::string( gameId ? gameId : "" ) + ":" + ep->code;
			if ( epKey != s_lastEpisodeKey && inGameplay ) {
				s_lastEpisodeKey = epKey;
				s_epCardUntilMs = nowMs + 5000;
				CL_RmlSetText( rml_hud, "hud-ep-code", ep->cardLabel.c_str() );
				CL_RmlSetText( rml_hud, "hud-ep-title", ep->title.c_str() );
				CL_RmlSetText( rml_hud, "hud-ep-sub", ep->subtitle.c_str() );
				// Track story progress for ship hub mission dispatch.
				const int storyEp = DF3_StoryEpisodeNumber( cfg, mapName );
				if ( storyEp > 0 && cfg && !cfg->hubCvar.empty() ) {
					Cvar_Get( cfg->hubCvar.c_str(), "1", CVAR_ARCHIVE );
					const int curHubEp = Cvar_VariableIntegerValue( cfg->hubCvar.c_str() );
					if ( storyEp > curHubEp ) {
						Cvar_SetValue( cfg->hubCvar.c_str(), (float)storyEp );
					}
				}
			}
			rml_hud->SetClass( "ep-card-active", inGameplay && nowMs < s_epCardUntilMs );
		} else {
			rml_hud->SetClass( "ep-card-active", false );
		}
	}

	// Boss health bar (UI-94).
	rml_hud->SetClass( "boss-active", hud.bossActive != 0 );
	if ( hud.bossActive ) {
		CL_RmlSetText( rml_hud, "hud-boss-name", hud.bossName );
		const int bossPct = DF3_HudBatteryPercent( hud.bossHealth, hud.bossMaxHealth );
		CL_RmlSetMeter( rml_hud, "hud-boss-fill", bossPct, false );
		if ( Rml::Element *bossBox = rml_hud->GetElementById( "hud-boss" ) ) {
			bossBox->SetClass( "invulnerable", hud.bossInvulnerable != 0 );
		}
	}

	if ( hud.ammo < 0 ) {
		CL_RmlSetText( rml_hud, "hud-ammo", "--" );
	} else {
		CL_RmlHudNumber( rml_hud, "hud-ammo", hud.ammo );
	}

	// UI-04 Thermal / Phaser Mode / Shield Adaptation telemetry.
	{
		const bool overheated = ( hud.weaponOverheatState == 1 );
		const bool ventPenalty = ( hud.weaponOverheatState == 2 );
		const int barPct = ( overheated || ventPenalty )
			? DF3_HudClampPct( hud.weaponVentPct )
			: DF3_HudClampPct( hud.weaponHeatPct );
		rml_hud->SetClass( "weap-overheat", overheated );
		rml_hud->SetClass( "weap-vent-penalty", ventPenalty );
		rml_hud->SetClass( "weap-adapted", hud.shieldAdaptedWarn != 0 );
		CL_RmlSetMeter( rml_hud, "hud-thermal-fill", barPct, overheated || ventPenalty || hud.weaponHeatPct >= 75 );
		if ( Rml::Element *sweet = rml_hud->GetElementById( "hud-thermal-sweet" ) ) {
			int leftPct = 42, widthPct = 24;
			DF3_HudClampSweetSpot( hud.coolWinStartPct, hud.coolWinEndPct, leftPct, widthPct );
			sweet->SetProperty( "left", va( "%d%%", leftPct ) );
			sweet->SetProperty( "width", va( "%d%%", widthPct ) );
		}
		CL_RmlSetText( rml_hud, "hud-thermal-state",
			DF3_HudThermalStateLabel( hud.weaponOverheatState, hud.weaponHeatPct ) );
		CL_RmlSetText( rml_hud, "hud-weap-mode", DF3_HudWeaponModeLabel( hud.weaponMode ) );
		CL_RmlSetText( rml_hud, "hud-weap-freq", va( "FREQ %d", hud.weaponFreqBand ) );
	}

	// UI-04 Zero-G / Vacuum / O2 pills.
	{
		const bool showO2 = ( hud.inVacuum != 0 ) || ( hud.o2Pct < 100 );
		const char *zgLabel = DF3_HudZeroGModeLabel( hud.zeroGMode );
		rml_hud->SetClass( "env-vacuum", hud.inVacuum != 0 );
		rml_hud->SetClass( "env-o2", showO2 );
		rml_hud->SetClass( "env-zerog", zgLabel != nullptr );
		if ( showO2 ) {
			char o2Buf[24];
			DF3_HudFormatO2( hud.o2Pct, o2Buf, sizeof( o2Buf ) );
			CL_RmlSetText( rml_hud, "pill-o2", o2Buf );
			if ( Rml::Element *pO2 = rml_hud->GetElementById( "pill-o2" ) ) {
				pO2->SetClass( "low", hud.o2Pct <= 25 );
			}
		}
		if ( zgLabel ) {
			CL_RmlSetText( rml_hud, "pill-zerog", zgLabel );
		}
	}

	// UI-04 Tachyon & Enhancer counters.
	{
		const bool hasTachyon = hud.tachyonTargetsVisible > 0;
		const bool hasEnhancers = hud.enhancersPlaced > 0;
		rml_hud->SetClass( "has-tachyon", hasTachyon );
		rml_hud->SetClass( "has-enhancers", hasEnhancers );
		rml_hud->SetClass( "has-tactical-counters", hasTachyon || hasEnhancers );
		if ( hasTachyon ) {
			CL_RmlHudNumber( rml_hud, "hud-tachyon-count", hud.tachyonTargetsVisible );
		}
		if ( hasEnhancers ) {
			CL_RmlHudNumber( rml_hud, "hud-enhancer-count", hud.enhancersPlaced );
		}
	}

	// UI-04 Compact 3-member Hazard Team squad telemetry & downed bleedout prompt.
	{
		bool anyMember = false;
		for ( int i = 0; i < HUD_SQUAD_MAX; ++i ) {
			const hudSquadMember_t &m = hud.squad[i];
			const bool vis = ( m.name[0] != '\0' );
			if ( vis ) {
				anyMember = true;
			}
			if ( Rml::Element *row = rml_hud->GetElementById( va( "squad-row-%d", i ) ) ) {
				row->SetClass( "visible", vis );
				row->SetClass( "injured", vis && m.status == 1 );
				row->SetClass( "downed", vis && m.status == 2 );
				row->SetClass( "dead", vis && m.status == 3 );
				row->SetClass( "scripted", vis && m.status == 4 );
			}
			if ( vis ) {
				CL_RmlSetText( rml_hud, va( "sq-role-%d", i ), DF3_HudSquadRoleTag( m.role ) );
				CL_RmlSetText( rml_hud, va( "sq-name-%d", i ), m.name );
				CL_RmlSetText( rml_hud, va( "sq-hp-%d", i ),
					va( "%d/%d", DF3_HudClampPct( m.healthPct ), DF3_HudClampPct( m.shieldPct ) ) );
				CL_RmlSetText( rml_hud, va( "sq-stat-%d", i ), DF3_HudSquadStatusLabel( m.status ) );
			}
		}
		const bool downed = ( hud.downedBleedoutPct > 0 );
		rml_hud->SetClass( "squad-active", anyMember || downed );
		rml_hud->SetClass( "player-downed", downed );
		CL_RmlSetText( rml_hud, "hud-squad-stance", DF3_HudSquadStanceLabel( hud.squadStance ) );
		if ( downed ) {
			CL_RmlHudNumber( rml_hud, "hud-bleedout-pct", DF3_HudClampPct( hud.downedBleedoutPct ) );
		}
	}

	// UI-04 Contextual 3D diamond [F] tactical marker projection.
	{
		const char *ctxLabel = ( hud.ctxMarkerValid != 0 )
			? DF3_HudContextMarkerLabel( hud.ctxMarkerKind )
			: nullptr;
		const bool showMarker = ( ctxLabel != nullptr ) && ( hud.mode != HUDMODE_NONE );
		rml_hud->SetClass( "ctx-marker-active", showMarker );
		if ( showMarker ) {
			float leftPct = 50.0f, topPct = 50.0f;
			DF3_HudClampMarkerScreen( hud.ctxMarkerX, hud.ctxMarkerY, leftPct, topPct );
			if ( Rml::Element *mk = rml_hud->GetElementById( "hud-ctx-marker" ) ) {
				mk->SetProperty( "left", va( "%.1f%%", leftPct ) );
				mk->SetProperty( "top", va( "%.1f%%", topPct ) );
			}
			CL_RmlSetText( rml_hud, "hud-ctx-label",
				va( "[%s] %s", DF3_HudContextMarkerKey( hud.ctxMarkerKind ), ctxLabel ) );
		}
	}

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

	s_hudTrace.mode		= modeName ? modeName : "none";
	s_hudTrace.health	= rml_hud->GetElementById( "hud-health" ) ? hud.health : -1;
	s_hudTrace.armor	= rml_hud->GetElementById( "hud-armor" ) ? hud.armor : -1;
	s_hudTrace.ammo		= hud.ammo;
	s_hudTrace.value	= hud.modeValue;
	s_hudTrace.bacta	= hud.bactaCount;
	s_hudTrace.battery	= battPct;
	s_hudTrace.heat		= hud.weaponHeatPct;
	s_hudTrace.o2		= hud.o2Pct;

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
	std::string resolvedSpeaker = speaker ? speaker : "";
	if ( !resolvedSpeaker.empty() ) {
		if ( const df3::CampaignConfig *cfg = CL_RmlCampaignConfig() ) {
			if ( resolvedSpeaker.find( '/' ) != std::string::npos || resolvedSpeaker.find( '_' ) != std::string::npos ) {
				const std::string inferred = cfg->InferSpeakerName( resolvedSpeaker );
				if ( !inferred.empty() ) {
					resolvedSpeaker = inferred;
				}
			}
		}
	}
	rml_sub_speaker = std::move( resolvedSpeaker );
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
