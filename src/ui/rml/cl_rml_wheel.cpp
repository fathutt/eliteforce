/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// RmlUi radial weapon wheel (UI-19, Shared-Weapon-Wheel.md).

#include "cl_rml_local.h"
#include "rml_weapon_wheel.h"
#include "client/vmachine.h"
#include "engine/api/datapad.h"
#include "engine/api/hud.h"

#ifdef DF3_RMLUI

Rml::ElementDocument	*rml_wheel = nullptr;
qboolean				rml_wheel_tried = qfalse;

static df3WheelState_t	s_wheel = {};
static df3WheelMode_t	s_wheelMode = df3WheelMode_t::Weapons;
static df3WheelSlot_t	s_wheelSlots[DF3_WHEEL_MAX_SLOTS];
static char				s_wheelWeaponNames[DF3_WHEEL_MAX_SLOTS][DATAPAD_KEY_LEN];
static char				s_wheelTacticalSub[DF3_WHEEL_MAX_SLOTS][32];
static int				s_wheelSlotCount = 0;
static int				s_wheelActiveWeaponId = 0;
static int				s_wheelLastMask = -1;
static int				s_wheelLastHovered = -2;
static int				s_wheelLastCurrent = -1;
static int				s_wheelLastMode = -1;
static unsigned int		s_wheelLastAmmoHash = 0u;
static Rml::ElementDocument *s_wheelLastDoc = nullptr;

// Design-space scale: 330dp backdrop diameter <-> 462px reference radius.
static constexpr float kWheelCenterDp = 170.0f;
static constexpr float kWheelScale    = 165.0f / DF3_WHEEL_BACKDROP_RADIUS;

// Extracts a concise display label from a weapon key or EF2 weapon name (no game
// enum dependency in platform UI code -- ARC-03 / check_layering.py).
static void CL_RmlWheelShortLabel( const char *key, int weaponIndex, char *out, size_t outSize )
{
	if ( !out || outSize == 0 ) {
		return;
	}
	if ( !key || !key[0] ) {
		Com_sprintf( out, (int)outSize, "W%d", weaponIndex );
		return;
	}

	const char *txt = SE_GetString( key );
	if ( !txt || !txt[0] ) {
		txt = SE_GetString( va( "Weapon-%s", key ) );
	}
	const bool fromLoc = ( txt && txt[0] );
	const char *src = fromLoc ? txt : key;

	size_t dst = 0;
	for ( size_t i = 0; src[i] && dst + 1 < outSize && dst < 20; ++i ) {
		const char c = src[i];
		if ( c == '\n' || c == '\r' || c == '.' || c == ':' ) {
			break;
		}
		if ( !fromLoc && i > 0
			&& ( c >= 'A' && c <= 'Z' )
			&& ( src[i - 1] >= 'a' && src[i - 1] <= 'z' )
			&& dst + 2 < outSize && dst + 1 < 20 )
		{
			out[dst++] = ' ';
		}
		out[dst++] = c;
	}
	while ( dst > 0 && out[dst - 1] == ' ' ) {
		--dst;
	}
	out[dst] = '\0';
	if ( !out[0] ) {
		Com_sprintf( out, (int)outSize, "W%d", weaponIndex );
	}
}

static void CL_RmlWheelRefreshSlots( void )
{
	s_wheelSlotCount = 0;
	s_wheelActiveWeaponId = 0;
	if ( !cls.cgameStarted ) {
		return;
	}

	datapadState_t dp;
	memset( &dp, 0, sizeof( dp ) );
	dp.version = DATAPAD_VERSION;
	VM_Call( CG_GET_DATAPAD_STATE, (intptr_t)&dp );

	int curWeapon = 0;
	for ( int i = 0; i < dp.weaponCount && i < DATAPAD_MAX_WEAPONS; ++i ) {
		if ( dp.weapons[i].level != 0 ) {
			curWeapon = dp.weapons[i].index;
			break;
		}
	}
	if ( curWeapon <= 0 && cl.frame.valid ) {
		curWeapon = cl.frame.ps.weapon;
	}
	s_wheelActiveWeaponId = curWeapon;

	for ( int i = 0; i < dp.weaponCount && s_wheelSlotCount < DF3_WHEEL_MAX_SLOTS; ++i ) {
		const datapadEntry_t &w = dp.weapons[i];
		const int idx = s_wheelSlotCount++;
		df3WheelSlot_t &slot = s_wheelSlots[idx];
		memset( &slot, 0, sizeof( slot ) );
		slot.weaponId = w.index;
		slot.primaryAmmo = ( w.ammo >= 0 ) ? w.ammo : -1;
		slot.secondaryAmmo = -1;
		slot.enabled = ( w.enabled != qfalse );
		slot.current = ( w.level != 0 ) || ( curWeapon > 0 && w.index == curWeapon );
		Q_strncpyz( s_wheelWeaponNames[idx], w.key, sizeof( s_wheelWeaponNames[idx] ) );
		CL_RmlWheelShortLabel( w.key, w.index, slot.label, sizeof( slot.label ) );
		if ( w.icon[0] ) {
			Q_strncpyz( slot.icon, w.icon, sizeof( slot.icon ) );
		}
	}
}

static void CL_RmlWheelRefreshTacticalSlots( void )
{
	s_wheelSlotCount = 0;
	s_wheelActiveWeaponId = 0;

	hudState_t hud;
	memset( &hud, 0, sizeof( hud ) );
	hud.mode = HUDMODE_NONE;
	bool hasHud = false;
	if ( cls.cgameStarted ) {
		VM_Call( CG_GET_HUD_STATE, (intptr_t)&hud );
		hasHud = ( hud.version == HUD_STATE_VERSION );
	}

	const int count = DF3_TacticalWedgeCount();
	for ( int i = 0; i < count && s_wheelSlotCount < DF3_WHEEL_MAX_SLOTS; ++i ) {
		const df3TacticalWedge_t *w = DF3_TacticalWedgeAt( i );
		if ( !w ) {
			continue;
		}
		const int idx = s_wheelSlotCount++;
		df3WheelSlot_t &slot = s_wheelSlots[idx];
		memset( &slot, 0, sizeof( slot ) );
		slot.weaponId = i;
		slot.primaryAmmo = -1;
		slot.secondaryAmmo = -1;
		slot.enabled = true;
		slot.current = false;
		Q_strncpyz( slot.label, w->shortLabel, sizeof( slot.label ) );
		Q_strncpyz( s_wheelWeaponNames[idx], w->command, sizeof( s_wheelWeaponNames[idx] ) );
		Q_strncpyz( s_wheelTacticalSub[idx], w->tag, sizeof( s_wheelTacticalSub[idx] ) );

		if ( hasHud ) {
			if ( i == 3 && hud.holoDecoyRemainingSec > 0.1f ) {
				slot.current = true;
				Com_sprintf( s_wheelTacticalSub[idx], sizeof( s_wheelTacticalSub[idx] ),
					"ACTIVE %ds", (int)std::ceil( hud.holoDecoyRemainingSec ) );
			} else if ( i == 4 && ( hud.tacticalFlags & ( 1 << 1 ) ) != 0 ) {
				slot.current = true;
				Q_strncpyz( s_wheelTacticalSub[idx], "ACTIVE", sizeof( s_wheelTacticalSub[idx] ) );
			} else if ( i == 5 && ( hud.tacticalFlags & ( 1 << 2 ) ) != 0 ) {
				slot.current = true;
				Q_strncpyz( s_wheelTacticalSub[idx], "DEPLOYED", sizeof( s_wheelTacticalSub[idx] ) );
			}
		}
	}
}

static bool CL_RmlWheelCanOpen( void )
{
	// Open condition checked ONCE on press (Shared-Weapon-Wheel.md).
	bool canOpen = ( rml_active != qfalse )
		&& ( cls.state == CA_ACTIVE )
		&& ( cl.frame.valid != qfalse )
		&& ( !rml_menu )
		&& ( !Con_IsOpen() );

	if ( canOpen && cls.cgameStarted ) {
		hudState_t hud;
		memset( &hud, 0, sizeof( hud ) );
		hud.mode = HUDMODE_NONE;
		VM_Call( CG_GET_HUD_STATE, (intptr_t)&hud );
		if ( hud.version == HUD_STATE_VERSION && hud.mode == HUDMODE_NONE ) {
			canOpen = false;
		}
	}
	return canOpen;
}

qboolean CL_RmlWheelActive( void )
{
	return s_wheel.active ? qtrue : qfalse;
}

void CL_RmlWheelMouseMove( int dx, int dy )
{
	if ( !s_wheel.active ) {
		return;
	}
	DF3_WheelAddMouseDelta( s_wheel, (float)dx, (float)dy );
}

void CL_RmlWheelForget( void )
{
	rml_wheel = nullptr;
	rml_wheel_tried = qfalse;
	s_wheelActiveWeaponId = 0;
	s_wheelLastMask = -1;
	s_wheelLastHovered = -2;
	s_wheelLastCurrent = -1;
	s_wheelLastMode = -1;
	s_wheelLastAmmoHash = 0;
	s_wheelLastDoc = nullptr;
}

void CL_RmlWheelResetOnLeave( qboolean wantHud )
{
	if ( !wantHud ) {
		DF3_WheelReset( s_wheel );
		s_wheelMode = df3WheelMode_t::Weapons;
		s_wheelSlotCount = 0;
		s_wheelActiveWeaponId = 0;
		s_wheelLastMask = -1;
		s_wheelLastHovered = -2;
		s_wheelLastCurrent = -1;
		s_wheelLastMode = -1;
		s_wheelLastAmmoHash = 0;
		s_wheelLastDoc = nullptr;
		if ( rml_wheel ) {
			rml_wheel->Close();
			rml_wheel = nullptr;
			rml_wheel_tried = qfalse;
		}
	}
}

void CL_RmlWheelDown_f( void )
{
	if ( s_wheel.active ) {
		return;
	}

	if ( !DF3_WheelOpen( s_wheel, CL_RmlWheelCanOpen() ) ) {
		return;
	}

	s_wheelMode = df3WheelMode_t::Weapons;
	CL_RmlWheelRefreshSlots();
	s_wheelLastMask = -1;
	s_wheelLastHovered = -2;
	s_wheelLastMode = -1;
	if ( cl_hudTrace && cl_hudTrace->integer ) {
		Com_Printf( "DF3WHEEL open=1 mode=weapons slots=%d\n", s_wheelSlotCount );
	}
}

void CL_RmlWheelUp_f( void )
{
	if ( !s_wheel.active || s_wheelMode != df3WheelMode_t::Weapons ) {
		return;
	}

	CL_RmlWheelRefreshSlots();
	const int picked = DF3_WheelRelease( s_wheel, s_wheelSlots, s_wheelSlotCount );
	if ( rml_wheel && rml_wheel->IsVisible() ) {
		rml_wheel->Hide();
	}
	if ( cl_hudTrace && cl_hudTrace->integer ) {
		Com_Printf( "DF3WHEEL open=0 mode=weapons pick=%d\n", picked );
	}
	if ( picked > 0 ) {
		const char *weaponName = nullptr;
		for ( int i = 0; i < s_wheelSlotCount; ++i ) {
			if ( s_wheelSlots[i].weaponId == picked ) {
				if ( s_wheelWeaponNames[i][0] ) {
					weaponName = s_wheelWeaponNames[i];
				}
				break;
			}
		}
		if ( weaponName ) {
			if ( strchr( weaponName, ' ' ) != nullptr ) {
				Cbuf_AddText( va( "use \"%s\"\n", weaponName ) );
			} else {
				Cbuf_AddText( va( "use %s\n", weaponName ) );
			}
		} else {
			Cbuf_AddText( va( "weapon %d\n", picked ) );
		}
	}
}

static void CL_RmlWheelTacticalDown_f( void )
{
	if ( s_wheel.active ) {
		return;
	}

	if ( !DF3_WheelOpen( s_wheel, CL_RmlWheelCanOpen() ) ) {
		return;
	}

	s_wheelMode = df3WheelMode_t::Tactical;
	CL_RmlWheelRefreshTacticalSlots();
	s_wheelLastMask = -1;
	s_wheelLastHovered = -2;
	s_wheelLastMode = -1;
	if ( cl_hudTrace && cl_hudTrace->integer ) {
		Com_Printf( "DF3WHEEL open=1 mode=tactical slots=%d\n", s_wheelSlotCount );
	}
}

static void CL_RmlWheelTacticalUp_f( void )
{
	if ( !s_wheel.active || s_wheelMode != df3WheelMode_t::Tactical ) {
		return;
	}

	CL_RmlWheelRefreshTacticalSlots();
	const int picked = DF3_WheelRelease( s_wheel, s_wheelSlots, s_wheelSlotCount );
	if ( rml_wheel && rml_wheel->IsVisible() ) {
		rml_wheel->Hide();
	}
	if ( cl_hudTrace && cl_hudTrace->integer ) {
		Com_Printf( "DF3WHEEL open=0 mode=tactical pick=%d\n", picked );
	}
	if ( const df3TacticalWedge_t *w = DF3_TacticalWedgeAt( picked ) ) {
		Cbuf_AddText( va( "%s\n", w->command ) );
	}
}

void CL_RmlWheelFrame( void )
{
	if ( !s_wheel.active ) {
		if ( rml_wheel && rml_wheel->IsVisible() ) {
			rml_wheel->Hide();
		}
		return;
	}

	if ( !rml_wheel && !rml_wheel_tried ) {
		const char *path = CL_RmlDocumentFor( "rml/wheel.rml" );
		rml_wheel_tried = qtrue;
		if ( FS_ReadFile( path, nullptr ) > 0 ) {
			rml_wheel = rml_context->LoadDocument( path );
		}
		if ( !rml_wheel ) {
			Com_Printf( S_COLOR_YELLOW "RmlUi: no weapon wheel at %s\n", path );
			return;
		}
		CL_RmlLocaliseTree( rml_wheel );
		rml_wheel->SetProperty( "z-index", RML_Z_WHEEL );
	}

	if ( !rml_wheel ) {
		return;
	}

	if ( !rml_wheel->IsVisible() ) {
		rml_wheel->Show();
	}

	const bool isTactical = ( s_wheelMode == df3WheelMode_t::Tactical );
	rml_wheel->SetClass( "mode-tactical", isTactical );

	if ( isTactical ) {
		CL_RmlWheelRefreshTacticalSlots();
	} else {
		CL_RmlWheelRefreshSlots();
	}
	const int hovered = DF3_WheelHitTest( s_wheel.cursorX, s_wheel.cursorY, s_wheelSlotCount );
	s_wheel.hoveredIndex = hovered;

	// Update virtual cursor indicator inside the 340x340dp wheel box.
	if ( Rml::Element *cur = rml_wheel->GetElementById( "wheel-cursor" ) ) {
		const float px = kWheelCenterDp + s_wheel.cursorX * kWheelScale;
		const float py = kWheelCenterDp + s_wheel.cursorY * kWheelScale;
		cur->SetProperty( "left", va( "%.1fdp", px ) );
		cur->SetProperty( "top", va( "%.1fdp", py ) );
	}

	int mask = 0;
	unsigned int ammoHash = 0u;
	for ( int i = 0; i < s_wheelSlotCount; ++i ) {
		mask |= ( 1 << ( s_wheelSlots[i].weaponId & 31 ) );
		ammoHash = ammoHash * 31u + (unsigned int)( s_wheelSlots[i].primaryAmmo + 2 )
			+ ( s_wheelSlots[i].enabled ? 1u : 0u )
			+ ( s_wheelSlots[i].current ? 2u : 0u );
		if ( isTactical ) {
			for ( const char *p = s_wheelTacticalSub[i]; *p; ++p ) {
				ammoHash = ammoHash * 31u + (unsigned char)*p;
			}
		}
	}
	const int curWeapon = s_wheelActiveWeaponId;
	const int modeInt = (int)s_wheelMode;

	if ( rml_wheel != s_wheelLastDoc || modeInt != s_wheelLastMode
		|| mask != s_wheelLastMask || hovered != s_wheelLastHovered
		|| curWeapon != s_wheelLastCurrent || ammoHash != s_wheelLastAmmoHash )
	{
		s_wheelLastDoc = rml_wheel;
		s_wheelLastMode = modeInt;
		s_wheelLastMask = mask;
		s_wheelLastHovered = hovered;
		s_wheelLastCurrent = curWeapon;
		s_wheelLastAmmoHash = ammoHash;

		if ( hovered >= 0 && hovered < s_wheelSlotCount ) {
			if ( isTactical ) {
				const df3TacticalWedge_t *w = DF3_TacticalWedgeAt( hovered );
				CL_RmlSetText( rml_wheel, "wheel-label", w ? w->fullLabel : s_wheelSlots[hovered].label );
				CL_RmlSetText( rml_wheel, "wheel-sub", s_wheelTacticalSub[hovered] );
			} else {
				CL_RmlSetText( rml_wheel, "wheel-label", s_wheelSlots[hovered].label );
				char ammoBuf[32];
				DF3_WheelFormatAmmo( s_wheelSlots[hovered].primaryAmmo,
					s_wheelSlots[hovered].secondaryAmmo, ammoBuf, sizeof( ammoBuf ) );
				CL_RmlSetText( rml_wheel, "wheel-sub", ammoBuf );
			}
		} else {
			CL_RmlSetText( rml_wheel, "wheel-label",
				isTactical ? "TACTICAL" : CL_RmlText( "ENGINE_UI_WHEEL_TITLE" ) );
			CL_RmlSetText( rml_wheel, "wheel-sub", isTactical ? "HOLD V" : "" );
		}

		if ( Rml::Element *host = rml_wheel->GetElementById( "wheel-slots" ) ) {
			// Measure available weapon icons once and apply a single common
			// shrink-only scale across all slots (Shared-Weapon-Wheel section 4).
			int iconW[DF3_WHEEL_MAX_SLOTS] = {};
			int iconH[DF3_WHEEL_MAX_SLOTS] = {};
			if ( !isTactical ) {
				for ( int i = 0; i < s_wheelSlotCount; ++i ) {
					if ( s_wheelSlots[i].icon[0] ) {
						const qhandle_t sh = re.RegisterShaderNoMip( s_wheelSlots[i].icon );
						int w = 0, h = 0;
						if ( sh && re.GetShaderImageSize( sh, &w, &h ) && w > 0 && h > 0 ) {
							iconW[i] = w;
							iconH[i] = h;
						}
					}
				}
			}
			const float iconScale = DF3_WheelCommonIconScale( iconW, iconH, s_wheelSlotCount, 36.0f );

			Rml::String html;
			const float iconRadiusDp = DF3_WHEEL_ICON_RADIUS * kWheelScale;
			for ( int i = 0; i < s_wheelSlotCount; ++i ) {
				float ox = 0.0f, oy = 0.0f;
				DF3_WheelSlotOffset( i, s_wheelSlotCount, iconRadiusDp, ox, oy );
				const float sx = kWheelCenterDp + ox;
				const float sy = kWheelCenterDp + oy;

				char ammoBuf[32];
				if ( isTactical ) {
					Q_strncpyz( ammoBuf, s_wheelTacticalSub[i], sizeof( ammoBuf ) );
				} else {
					DF3_WheelFormatAmmo( s_wheelSlots[i].primaryAmmo,
						s_wheelSlots[i].secondaryAmmo, ammoBuf, sizeof( ammoBuf ) );
				}

				Rml::String iconHtml;
				if ( !isTactical && iconW[i] > 0 && iconH[i] > 0 ) {
					float drawW = (float)iconW[i] * iconScale;
					float drawH = (float)iconH[i] * iconScale;
					if ( drawH > 22.0f ) {
						const float clampScale = 22.0f / drawH;
						drawW *= clampScale;
						drawH *= clampScale;
					}
					iconHtml = Rml::CreateString(
						"<img class=\"wicon\" src=\"/%s\" style=\"width: %.1fdp; height: %.1fdp;\"/>",
						CL_RmlEsc( s_wheelSlots[i].icon ).c_str(), drawW, drawH );
				}

				html += Rml::CreateString(
					"<div class=\"wslot%s%s%s\" style=\"left: %.1fdp; top: %.1fdp;\">"
					"%s"
					"<div class=\"wname\">%s</div>"
					"<div class=\"wammo\">%s</div>"
					"</div>",
					( i == hovered ) ? " hovered" : "",
					s_wheelSlots[i].current ? " current" : "",
					s_wheelSlots[i].enabled ? "" : " disabled",
					sx, sy,
					iconHtml.c_str(),
					CL_RmlEsc( s_wheelSlots[i].label ).c_str(),
					CL_RmlEsc( ammoBuf ).c_str() );
			}
			host->SetInnerRML( html );
		}
	}
}

void CL_RmlWheelInit( void )
{
	Cmd_AddCommand( "+weaponwheel", CL_RmlWheelDown_f );
	Cmd_AddCommand( "-weaponwheel", CL_RmlWheelUp_f );
	Cmd_AddCommand( "+tactical_wheel", CL_RmlWheelTacticalDown_f );
	Cmd_AddCommand( "-tactical_wheel", CL_RmlWheelTacticalUp_f );
}

#else

qboolean CL_RmlWheelActive( void ) { return qfalse; }
void CL_RmlWheelMouseMove( int, int ) {}

#endif // DF3_RMLUI
