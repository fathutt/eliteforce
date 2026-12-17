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

#include "../server/exe_headers.h"

#include "client.h"
#include "core/game_desc.h"
#include "ui/rml/cl_rml.h"
#include "client_ui.h"
#include "core/stringed_ingame.h"

#include "vmachine.h"

//prototypes
extern int SG_GetSaveGameComment(const char *psPathlessBaseName, char *sComment, char *sMapName);
extern qboolean SG_GameAllowedToSaveHere(qboolean inCamera);
extern void SG_StoreSaveGameComment(const char *sComment);


// WHAT THE OLD INTERFACE NEEDED FROM THE ENGINE, and what is left of it.
void Key_KeynumToStringBuf( int keynum, char *buf, int buflen )
{
	const char *psKeyName = Key_KeynumToString( keynum/*, qtrue */);

	// see if there's a more friendly (or localised) name...
	//
	const char *psKeyNameFriendly = SE_GetString( va("KEYNAMES_KEYNAME_%s",psKeyName) );

	Q_strncpyz( buf, (psKeyNameFriendly && psKeyNameFriendly[0]) ? psKeyNameFriendly : psKeyName, buflen );
}

/*
====================
Key_GetBindingBuf
====================
*/
void Key_GetBindingBuf( int keynum, char *buf, int buflen ) {
	const char	*value;

	value = Key_GetBinding( keynum );
	if ( value ) {
		Q_strncpyz( buf, value, buflen );
	}
	else {
		*buf = 0;
	}
}

/*
====================
FloatAsInt
====================
*/
/*
====================
CL_ShutdownUI
====================
*/
void CL_ShutdownUI( void ) {
	cls.uiStarted = qfalse;
}

// THE CVARS THE OLD INTERFACE CREATED, AND WHY THEY ARE NOT ITS BUSINESS.
void CL_InitGameCvars( void )
{
	Cvar_Register( nullptr, "cg_drawCrosshair", "1", CVAR_ARCHIVE );
	Cvar_Register( nullptr, "cg_marks", "1", CVAR_ARCHIVE );
	Cvar_Register( nullptr, "cg_fov", "80", CVAR_ARCHIVE );
	Cvar_Register( nullptr, "cg_fovAspectAdjust", "1", CVAR_ARCHIVE );
	Cvar_Register( nullptr, "g_saberRealisticCombat", "0", CVAR_ARCHIVE );
	Cvar_Register( nullptr, "s_language", "english", CVAR_ARCHIVE | CVAR_NORESTART );
	Cvar_Register( nullptr, "g_subtitles", "0", CVAR_ARCHIVE );
	Cvar_Register( nullptr, "g_spskill", "0", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART );
	// UI-55: unified act-end Force point pool & awarded-act ledger for both JO and JA.
	Cvar_Register( nullptr, "ui_force_points", "0", CVAR_CHEAT | CVAR_SAVEGAME | CVAR_NORESTART );
	Cvar_Register( nullptr, "ui_force_acts",   "",  CVAR_ROM | CVAR_SAVEGAME | CVAR_NORESTART );
	// UI-64: lightsaber hilt customization available in both games.
	Cvar_Register( nullptr, "g_saber",         "single_1", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART );

	const df3GameDesc_t *desc = DF3_GameDesc();
	if ( !Com_GameChosen() || !desc || !desc->loaded || !desc->customCharacter ) {
		return;
	}

	Cvar_Register( nullptr, "g_char_model",        "jedi_hf",  CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( nullptr, "g_char_skin_head",    "head_a1",  CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( nullptr, "g_char_skin_torso",   "torso_a1", CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( nullptr, "g_char_skin_legs",    "lower_a1", CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( nullptr, "g_char_color_red",    "255",      CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( nullptr, "g_char_color_green",  "255",      CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( nullptr, "g_char_color_blue",   "255",      CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( nullptr, "g_saber_type",        "single",   CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( nullptr, "g_saber2",            "",         CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( nullptr, "g_saber_color",       "yellow",   CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( nullptr, "g_saber2_color",      "yellow",   CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );

	Cvar_Register( nullptr, "tier_storyinfo",            "0", CVAR_ROM|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( nullptr, "tiers_complete",            "",  CVAR_ROM|CVAR_SAVEGAME|CVAR_NORESTART );

	// 0 = none, 1 = arms and hands, 2 = legs, 3 = waist and head
	Cvar_Register( nullptr, "g_dismemberment", "3", CVAR_ARCHIVE );
	Cvar_Register( nullptr, "cg_gunAutoFirst", "1", CVAR_ARCHIVE );
	Cvar_Register( nullptr, "cg_crosshairIdentifyTarget", "1", CVAR_ARCHIVE );
	Cvar_Register( nullptr, "d_slowmodeath", "3", CVAR_ARCHIVE );

	Cvar_Register( nullptr, "cg_runpitch", "0.002", CVAR_ARCHIVE );
	Cvar_Register( nullptr, "cg_runroll",  "0.005", CVAR_ARCHIVE );
	Cvar_Register( nullptr, "cg_bobup",    "0.005", CVAR_ARCHIVE );
	Cvar_Register( nullptr, "cg_bobpitch", "0.002", CVAR_ARCHIVE );
	Cvar_Register( nullptr, "cg_bobroll",  "0.002", CVAR_ARCHIVE );

	Cvar_Register( nullptr, "ui_disableWeaponSway", "0", CVAR_ARCHIVE );
}

// CL_InitUI
void CL_InitUI( void ) {
	CL_InitGameCvars();
}


void CL_GenericMenu_f(void)
{
	const char *arg = Cmd_Argv( 1 );

	if (cls.uiStarted) {
		// THE SUB-MENU NAME IS THE SCREEN. "uimenu ingamesavemenu" is what a
		// save key does - the binding has said so since 2002 - so the name that
		// matters here is the argument and not the word "ingame" in front of
		// it.
		if ( arg && arg[0] ) {
			CL_RmlClearFailedMenu();
			if ( CL_RmlSetActiveMenu( arg ) ) {
				return;
			}
		}

		// A NAME NOBODY HAS A DOCUMENT FOR, said rather than swallowed. The old
		// interface would have opened its pause menu here and any name it did
		// not know was silently the pause menu; a person who typed a name that
		// does not exist got a screen and no idea why it was the wrong one.
		Com_Printf( "uimenu: there is no screen called %s\n",
			( arg && arg[0] ) ? arg : "(nothing)" );
	}
}


void CL_EndScreenDissolve_f(void)
{
	re.InitDissolve(qtrue);	// dissolve from cinematic to underlying ingame
}

void CL_DataPad_f(void)
{
	if (cls.uiStarted && cls.cgameStarted && (cls.state == CA_ACTIVE) ) {
		CL_RmlSetActiveMenu( "datapad" );
	}
}

// CL_UISystemCalls used to be here: a hundred and thirty-eight lines
// switching on a uiImport_t and calling the engine function each case named.
