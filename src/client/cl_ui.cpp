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
#include "ui/rml/cl_rml.h"
#include "client_ui.h"
#include "core/stringed_ingame.h"

#include "vmachine.h"

//prototypes
extern qboolean SG_GetSaveImage( const char *psPathlessBaseName, void *pvAddress );
extern int SG_GetSaveGameComment(const char *psPathlessBaseName, char *sComment, char *sMapName);
extern qboolean SG_GameAllowedToSaveHere(qboolean inCamera);
extern void SG_StoreSaveGameComment(const char *sComment);
extern byte *SCR_GetScreenshot(qboolean *qValid);						// uncommented --eez


/*
====================
WHAT THE OLD INTERFACE NEEDED FROM THE ENGINE, and what is left of it.

Eleven small functions stood here - the client state, the GL config, the
clipboard, a config string, a float reinterpreted as an int - each one an
adapter written to fit a slot in uiimport_t, the struct of function pointers
the old interface reached the engine through. There is no second module to hand
the engine to any more, so they went with the struct.

What is left below is what is still CALLED: two key-name helpers the bindings
screen uses, and the cvars the game reads out of a save.
====================
*/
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
//
// UI_Init made twenty-eight of these at start-up and nothing about them was
// about drawing. Half are gameplay settings that cgame reads
// (cg_shadows, cg_marks, the bob and pitch pair, g_dismemberment), and the
// other half are SAVE STATE: everything marked CVAR_SAVEGAME is written into
// every save and read back out of it, so a save made by this build cannot be
// loaded by a build where the name does not exist. That is the whole reason
// this block moved rather than dying with the screens: deleting code/ui with
// these still in it would silently have broken every existing save.
//
// CVAR_ROM on the tier and objective counters is deliberate and is not ours:
// the game writes them through Cvar_Set, which ignores ROM, and nothing else
// may. Kept exactly as it was.
//
// Created at start-up, which is where UI_Init created them. Cvar_Register on a
// name that already exists keeps the value and adds the flags, so a config read
// before this runs is not overwritten by it.
static void CL_CreateGameCvars( void )
{
	Cvar_Register( NULL, "cg_drawCrosshair", "1", CVAR_ARCHIVE );
	Cvar_Register( NULL, "cg_marks", "1", CVAR_ARCHIVE );
	Cvar_Register( NULL, "s_language", "english", CVAR_ARCHIVE | CVAR_NORESTART );

	// Academy's own settings. Outcast creates none of them, and creating them
	// there would put a dozen names in its config that nothing reads.
	if ( Com_IsOutcast() ) {
		return;
	}

	Cvar_Register( NULL, "g_char_model",        "jedi_tf",  CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "g_char_skin_head",    "head_a1",  CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "g_char_skin_torso",   "torso_a1", CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "g_char_skin_legs",    "lower_a1", CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "g_char_color_red",    "255",      CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "g_char_color_green",  "255",      CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "g_char_color_blue",   "255",      CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "g_saber_type",        "single",   CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "g_saber",             "single_1", CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "g_saber2",            "",         CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "g_saber_color",       "yellow",   CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "g_saber2_color",      "yellow",   CVAR_ARCHIVE|CVAR_SAVEGAME|CVAR_NORESTART );

	Cvar_Register( NULL, "ui_forcepower_inc",         "0", CVAR_ROM|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "tier_storyinfo",            "0", CVAR_ROM|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "tiers_complete",            "",  CVAR_ROM|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "ui_prisonerobj_currtotal",  "0", CVAR_ROM|CVAR_SAVEGAME|CVAR_NORESTART );
	Cvar_Register( NULL, "ui_prisonerobj_mintotal",   "0", CVAR_ROM|CVAR_SAVEGAME|CVAR_NORESTART );

	// 0 = none, 1 = arms and hands, 2 = legs, 3 = waist and head
	Cvar_Register( NULL, "g_dismemberment", "3", CVAR_ARCHIVE );
	Cvar_Register( NULL, "cg_gunAutoFirst", "1", CVAR_ARCHIVE );
	Cvar_Register( NULL, "cg_crosshairIdentifyTarget", "1", CVAR_ARCHIVE );
	Cvar_Register( NULL, "g_subtitles", "0", CVAR_ARCHIVE );
	Cvar_Register( NULL, "d_slowmodeath", "3", CVAR_ARCHIVE );
	Cvar_Register( NULL, "cg_shadows", "1", CVAR_ARCHIVE );

	Cvar_Register( NULL, "cg_runpitch", "0.002", CVAR_ARCHIVE );
	Cvar_Register( NULL, "cg_runroll",  "0.005", CVAR_ARCHIVE );
	Cvar_Register( NULL, "cg_bobup",    "0.005", CVAR_ARCHIVE );
	Cvar_Register( NULL, "cg_bobpitch", "0.002", CVAR_ARCHIVE );
	Cvar_Register( NULL, "cg_bobroll",  "0.002", CVAR_ARCHIVE );

	Cvar_Register( NULL, "ui_disableWeaponSway", "0", CVAR_ARCHIVE );
}

/*
====================
CL_InitUI

WHAT IS LEFT OF STARTING AN INTERFACE.

A hundred lines stood here filling a uiimport_t - the struct of function
pointers the old interface reached the engine through - and then called UI_Init
with it. There is no second module to hand the engine to any more: the interface
is RmlUi, it is part of the client, and it calls what it needs by name.

The cvars stay. They were made by UI_Init, they are read by the game and written
into saves, and they have nothing to do with which interface exists - which is
why they were moved here before the interface went, rather than with it. See
CL_CreateGameCvars.
====================
*/
void CL_InitUI( void ) {
	CL_CreateGameCvars();
}


/*
====================
UI_GameCommand

A console command the INTERFACE claims, before the game gets it.

The old interface had a table of thirty and this asked it. RmlUi has none: the
commands that used to be in that table are either engine commands now or gone
with the screens that needed them, and a name nobody claims falls through to
where it always fell through.

Kept as a function rather than deleted at the call site, because Cmd_ExecuteString
asks this question in the middle of a chain of them and the chain is what the
order of the whole command system is written in.
====================
*/
qboolean UI_GameCommand( void ) {
	return qfalse;
}


void CL_GenericMenu_f(void)
{
	const char *arg = Cmd_Argv( 1 );

	if (cls.uiStarted) {
		// THE SUB-MENU NAME IS THE SCREEN. "uimenu ingamesavemenu" is what a
		// save key does - the binding has said so since 2002 - so the name that
		// matters here is the argument and not the word "ingame" in front of
		// it.
		if ( arg && arg[0] && CL_RmlSetActiveMenu( arg ) ) {
			return;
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

// CL_UISystemCalls used to be here: a hundred and thirty-eight lines switching
// on a uiImport_t and calling the engine function each case named. Nothing
// installed it and nothing called it - the interface was compiled into the
// engine and reached it through a struct of function pointers instead, and the
// switch was the multiplayer shape of the same thing, left behind.
//
// The struct went too, with the interface it belonged to. What the interface
// calls now, it calls by name.
