/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#include "cgame/common_headers.h"

#include "cgame/cg_media.h"
#include "game/objectives.h"
#include "game/b_local.h"

#define	SCOREBOARD_WIDTH	(26*BIGCHAR_WIDTH)


/*
static void Scoreboard_Draw( void )
{
	vec4_t	newColor;
/*
		player = g_entities[0];
		if( player->client->ps.persistant[PERS_ACCURACY_SHOTS] ) {
			accuracy = player->client->ps.persistant[PERS_ACCURACY_HITS] * 100 / player->client->ps.persistant[PERS_ACCURACY_SHOTS];
		}
*/
/*	cg.LCARSTextTime = 0;	//	Turn off LCARS screen

	// Background
	newColor[0] = colorTable[CT_BLACK][0];
	newColor[1] = colorTable[CT_BLACK][1];
	newColor[2] = colorTable[CT_BLACK][2];
	newColor[3] = 0.5;
	cgi_R_SetColor(newColor);
	CG_DrawPic( 137, 73, 475, 300, cgs.media.whiteShader);	// Background
	CG_DrawPic( 120, 99,  18, 256, cgs.media.whiteShader);	// Background
	CG_DrawPic(  40, 94,  66, 266, cgs.media.whiteShader);	// Background

	// Right side box
	cgi_R_SetColor( colorTable[CT_DKBROWN1]);
	CG_DrawPic( 120, 354,  32, 32, cgs.media.status_corner_16_18);
	CG_DrawPic(  94, 356,  16, 32, cgs.media.status_corner_8_16_b);
	CG_DrawPic(  94, 73,  16, 32, cgs.media.status_corner_8_22);

	CG_DrawPic(135,73,  302, 22, cgs.media.whiteShader);	// Top

	CG_DrawPic(120, 100,  18, 12, cgs.media.whiteShader);	// Middle Top
	CG_DrawPic(120, 353,  18, 4,  cgs.media.whiteShader);	// Middle Bottom

	CG_DrawPic(130,357,  482, 18, cgs.media.whiteShader);	// Bottom

	// Left side box
	cgi_R_SetColor( colorTable[CT_DKBROWN1]);
	CG_DrawPic(40,73,  56, 22, cgs.media.whiteShader);	// Top

	CG_DrawPic(98,95,  8, 17, cgs.media.whiteShader);		// Middle Top
	CG_DrawPic(98,353, 8, 7, cgs.media.whiteShader);		// Middle Bottom

	CG_DrawPic(40,357, 58, 18, cgs.media.whiteShader);	// Bottom

	CG_DrawProportionalString( 356, 208, "%", UI_RIGHT | UI_SMALLFONT, colorTable[CT_LTPURPLE1] );
	CG_DrawProportionalString( 610, 72, ingame_text[IGT_MISSIONANALYSIS],UI_RIGHT| CG_BIGFONT, colorTable[CT_LTORANGE] );

	CG_PrintScreenGraphics(statsmenu_graphics,SMG_MAX);

}
*/



/*
=================
CG_MissionFailed
=================
*/
int statusTextIndex = -1;
void CG_MissionFailed(void)
{
	const char *text;

	if (!cg.missionFailedScreen)
	{
		cg.missionFailedScreen = qtrue;

		switch (statusTextIndex)
		{
			case -1:	//Our HERO DIED!!!
				// Unified key MISSIONFAILED_PLAYER (owner decision 02.12);
				// fall back to MISSIONFAILED_KYLE only when retail JO strings
				// provide KYLE and lack PLAYER (keeps PLAYER when no string
				// table is loaded, e.g. smokeuiloc).
				if ( cgi_SP_GetStringTextString( DF3_SP_PREFIX "MISSIONFAILED_PLAYER", NULL, 0 ) == 0
					&& cgi_SP_GetStringTextString( DF3_SP_PREFIX "MISSIONFAILED_KYLE", NULL, 0 ) > 0 )
				{
					text = "@" DF3_SP_PREFIX "MISSIONFAILED_KYLE";
				}
				else
				{
					text = "@" DF3_SP_PREFIX "MISSIONFAILED_PLAYER";
				}
				break;
			case MISSIONFAILED_JAN:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_JAN";
					break;
			case MISSIONFAILED_LUKE:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_LUKE";
					break;
			case MISSIONFAILED_LANDO:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_LANDO";
					break;
			case MISSIONFAILED_R5D2:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_R5D2";
					break;
			case MISSIONFAILED_WARDEN:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_WARDEN";
					break;
			case MISSIONFAILED_PRISONERS:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_PRISONERS";
					break;
			case MISSIONFAILED_EMPLACEDGUNS:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_EMPLACEDGUNS";
					break;
			case MISSIONFAILED_LADYLUCK:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_LADYLUCK";
					break;
			case MISSIONFAILED_KYLECAPTURE:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_KYLECAPTURE";
					break;
			case MISSIONFAILED_TOOMANYALLIESDIED:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_TOOMANYALLIESDIED";
					break;

			case MISSIONFAILED_CHEWIE:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_CHEWIE";
					break;

			case MISSIONFAILED_KYLE:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_KYLE";
					break;

			case MISSIONFAILED_ROSH:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_ROSH";
					break;

			case MISSIONFAILED_WEDGE:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_WEDGE";
					break;

			case MISSIONFAILED_TURNED:
				// Unified key MISSIONFAILED_TURNED (owner decision 02.12);
				// fall back to MISSIONFAILED_TOOMANYALLIESDIED while retail JO strings lack it.
				if ( cgi_SP_GetStringTextString( DF3_SP_PREFIX "MISSIONFAILED_TURNED", NULL, 0 ) > 0 )
				{
					text = "@" DF3_SP_PREFIX "MISSIONFAILED_TURNED";
				}
				else
				{
					text = "@" DF3_SP_PREFIX "MISSIONFAILED_TOOMANYALLIESDIED";
				}
				break;

			default:
				text = "@" DF3_SP_PREFIX "MISSIONFAILED_UNKNOWN";
					break;
		}

		gi.cvar_set("ui_missionfailed_text", text);
		cgi_UI_SetActive_Menu("missionfailed_menu");
	}
//	w = cgi_R_Font_StrLenPixels(text, cgs.media.qhFontMedium, 1.2f);
//		cgi_R_Font_DrawString(320 - w/2, y+30, text, colorTable[CT_HUD_RED], cgs.media.qhFontMedium, -1, 1.2f);

//		cgi_SP_GetStringTextString( DF3_SP_PREFIX "RELOADMISSION", text, sizeof(text) );
//	w = cgi_R_Font_StrLenPixels(text, cgs.media.qhFontSmall, 1.0f);
//		cgi_R_Font_DrawString(320 - w/2, 450, text, colorTable[CT_CYAN], cgs.media.qhFontSmall, -1, 1.0f);

}

/*
=================
CG_MissionCompletion
=================
*/

/*
=================
CG_DrawScoreboard

Draw the normal in-game scoreboard
return value is bool to NOT draw centerstring
=================
*/
qboolean CG_DrawScoreboard( void )
{
	// don't draw anything if the menu is up
	if ( cg_paused.integer )
	{
		return qfalse;
	}

	// Character is either dead, or a script has brought up the screen
	if (((cg.predicted_player_state.pm_type == PM_DEAD) && (cg.missionStatusDeadTime < level.time))
		|| (cg.missionStatusShow))
	{
		CG_MissionFailed();
		return qtrue;
	}

	return qfalse;
}

void ScoreBoardReset(void)
{
}

//================================================================================

