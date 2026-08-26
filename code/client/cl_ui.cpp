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
#include "cl_rml.h"
#include "client_ui.h"
#include "qcommon/stringed_ingame.h"

#include "vmachine.h"

//prototypes
extern qboolean SG_GetSaveImage( const char *psPathlessBaseName, void *pvAddress );
extern int SG_GetSaveGameComment(const char *psPathlessBaseName, char *sComment, char *sMapName);
extern qboolean SG_GameAllowedToSaveHere(qboolean inCamera);
extern void SG_StoreSaveGameComment(const char *sComment);
extern byte *SCR_GetScreenshot(qboolean *qValid);						// uncommented --eez


/*
====================
Helper functions for User Interface
====================
*/

/*
====================
GetClientState
====================
*/
static connstate_t GetClientState( void ) {
	return cls.state;
}

/*
====================
CL_GetGlConfig
====================
*/
static void UI_GetGlconfig( glconfig_t *config ) {
	*config = cls.glconfig;
}

/*
====================
GetClipboardData
====================
*/
static void GetClipboardData( char *buf, int buflen ) {
	char	*cbd, *c;

	c = cbd = Sys_GetClipboardData();
	if ( !cbd ) {
		*buf = 0;
		return;
	}

	// The clipboard is UTF-8 and so is the buffer it goes into; this used to
	// convert each character to one byte of Windows-1251 on the way, which is
	// how pasting anything outside that page produced a row of question marks.
	int i = 0;
	const int end = buflen - 1;
	while ( *c && i < end )
	{
		char encoded[5];
		const uint32_t utf32 = ConvertUTF8ToUTF32( c, &c );
		const int encodedLen = Q_UTF8Encode( encoded, utf32 );

		if ( i + encodedLen > end ) {
			break;
		}
		Com_Memcpy( buf + i, encoded, encodedLen );
		i += encodedLen;
	}
	buf[i] = '\0';

	Z_Free( cbd );
}

/*
====================
Key_KeynumToStringBuf
====================
*/
// only ever called by binding-display code, therefore returns non-technical "friendly" names
//	in any language that don't necessarily match those in the config file...
//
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
static int FloatAsInt( float f )
{
	byteAlias_t fi;
	fi.f = f;
	return fi.i;
}

static void UI_Cvar_Create( const char *var_name, const char *var_value, int flags ) {
	Cvar_Register( NULL, var_name, var_value, flags );
}

static int GetConfigString(int index, char *buf, int size)
{
	int		offset;

	if (index < 0 || index >= MAX_CONFIGSTRINGS)
		return qfalse;

	offset = cl.gameState.stringOffsets[index];
	if (!offset)
		return qfalse;

	Q_strncpyz( buf, cl.gameState.stringData+offset, size);

	return qtrue;
}

/*
====================
CL_ShutdownUI
====================
*/
void UI_Shutdown( void );
void CL_ShutdownUI( void ) {
	UI_Shutdown();
	Key_SetCatcher( Key_GetCatcher( ) & ~KEYCATCH_UI );
	cls.uiStarted = qfalse;
}

void CL_DrawDatapad(int HUDType)
{
	switch(HUDType)
	{
	case DP_HUD:
		VM_Call( CG_DRAW_DATAPAD_HUD );
		break;
	case DP_OBJECTIVES:
		VM_Call( CG_DRAW_DATAPAD_OBJECTIVES );
		break;
	case DP_WEAPONS:
		VM_Call( CG_DRAW_DATAPAD_WEAPONS );
		break;
	case DP_INVENTORY:
		VM_Call( CG_DRAW_DATAPAD_INVENTORY );
		break;
	case DP_FORCEPOWERS:
		VM_Call( CG_DRAW_DATAPAD_FORCEPOWERS );
		break;
	default:
		break;
	}


}

void UI_Init( int apiVersion, uiimport_t *uiimport, qboolean inGameLoad );

/*
=================
The three string calls the interface makes.

They used to go to a second string system that only Outcast had. The system is
gone; these are what is left of its shape, kept because the shape crosses the
engine-to-interface contract and that contract is not what is being changed
here.

SP_Register does nothing and answers yes. Registering a package meant loading
its file on demand, and StringEd loads every package of the chosen language up
front - so by the time anything can ask, the strings are already there. An
answer of no would have meant "that package does not exist", which nothing could
have told the truth about anyway: the old one returned false for a file it could
not find and true for one it had loaded before, and callers ignored both.
=================
*/
static qboolean UI_SP_Register( const char *Package, unsigned char Registration )
{
	return qtrue;
}

// The contract says unsigned short and the string system says int, because the
// id packs a package number and an entry index and sixteen bits is what the old
// format had room for. Widened at the call rather than in the contract: the
// contract is not what is being changed here.
static const char *UI_SP_GetStringText( unsigned short ID )
{
	return SE_GetStringByID( (int)ID );
}

static const char *UI_SP_GetStringTextString( const char *Reference )
{
	return SE_GetString( Reference );
}

// THE CVARS THE OLD INTERFACE CREATED, AND WHY THEY ARE NOT ITS BUSINESS.
//
// UI_Init made twenty-eight of these at start-up and nothing about them is
// about drawing. Half are gameplay settings that cgame reads
// (cg_shadows, cg_marks, the bob and pitch pair, g_dismemberment), and the
// other half are SAVE STATE: everything marked CVAR_SAVEGAME is written into
// every save and read back out of it, so a save made by this build cannot be
// loaded by a build where the name does not exist. That is the whole reason
// this block moves rather than dies with the screens: deleting code/ui with
// these still in it would silently break every existing save.
//
// CVAR_ROM on the tier and objective counters is deliberate and is not ours:
// the game writes them through Cvar_Set, which ignores ROM, and nothing else
// may. Kept exactly as it was.
//
// Created BEFORE the interface starts, because that is when they were created
// before and because _UI_Init reads some of them on its way up. Cvar_Register
// on a name that already exists keeps the value and adds the flags, so the
// order costs nothing while both exist.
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
====================
*/
void CL_InitUI( void ) {
	uiimport_t	uii;

	CL_CreateGameCvars();


	memset( &uii, 0, sizeof( uii ) );

	uii.Printf = Com_Printf;
	uii.Error = Com_Error;

	uii.Cvar_Set				= Cvar_Set;
	uii.Cvar_VariableValue		= Cvar_VariableValue;
	uii.Cvar_VariableStringBuffer = Cvar_VariableStringBuffer;
	uii.Cvar_SetValue			= Cvar_SetValue;
	uii.Cvar_Reset				= Cvar_Reset;
	uii.Cvar_Create				= UI_Cvar_Create;
	uii.Cvar_InfoStringBuffer	= Cvar_InfoStringBuffer;

	uii.Draw_DataPad			= CL_DrawDatapad;

	uii.Argc					= Cmd_Argc;
	uii.Argv					= Cmd_ArgvBuffer;
	uii.Cmd_TokenizeString		= Cmd_TokenizeString;

	uii.Cmd_ExecuteText			= Cbuf_ExecuteText;

	uii.FS_FOpenFile			= FS_FOpenFileByMode;
	uii.FS_Read					= FS_Read;
	uii.FS_Write				= FS_Write;
	uii.FS_FCloseFile			= FS_FCloseFile;
	uii.FS_GetFileList			= FS_GetFileList;
	uii.FS_ReadFile				= FS_ReadFile;
	uii.FS_FreeFile				= FS_FreeFile;

	uii.R_RegisterModel			= re.RegisterModel;
	uii.R_RegisterSkin			= re.RegisterSkin;
	uii.R_RegisterShader		= re.RegisterShader;
	uii.R_RegisterShaderNoMip	= re.RegisterShaderNoMip;
	uii.R_RegisterFont			= re.RegisterFont;
	uii.R_Font_StrLenPixels		= re.Font_StrLenPixels;
	uii.R_Font_HeightPixels		= re.Font_HeightPixels;
	uii.R_Font_DrawString		= re.Font_DrawString;
	uii.R_Font_StrLenChars		= re.Font_StrLenChars;
	uii.Language_IsAsian		= re.Language_IsAsian;
	uii.Language_UsesSpaces		= re.Language_UsesSpaces;
	uii.AnyLanguage_ReadCharFromString = re.AnyLanguage_ReadCharFromString;

	uii.SG_GetSaveImage			= SG_GetSaveImage;
	uii.SG_GetSaveGameComment	= SG_GetSaveGameComment;
	uii.SG_StoreSaveGameComment = SG_StoreSaveGameComment;
	uii.SG_GameAllowedToSaveHere= SG_GameAllowedToSaveHere;

	//uii.SCR_GetScreenshot		= SCR_GetScreenshot;

	// Filled in both games. The field was declared unconditionally and assigned
	// under the define, which is a null pointer waiting for its first caller
	// rather than a saving.
	uii.DrawStretchRaw			= re.DrawStretchRaw;
	uii.R_ClearScene			= re.ClearScene;
	uii.R_AddRefEntityToScene	= re.AddRefEntityToScene;
	uii.R_AddPolyToScene		=  re.AddPolyToScene;
	uii.R_AddLightToScene		= re.AddLightToScene;
	uii.R_RenderScene			= re.RenderScene;

	uii.R_ModelBounds			= re.ModelBounds;

	uii.R_SetColor				= re.SetColor;
	uii.R_DrawStretchPic		= re.DrawStretchPic;
	uii.UpdateScreen			= SCR_UpdateScreen;

	uii.PrecacheScreenshot		= SCR_PrecacheScreenshot;

	uii.R_LerpTag				= re.LerpTag;

	uii.S_StartLocalLoopingSound= S_StartLocalLoopingSound;
	uii.S_StartLocalSound		= S_StartLocalSound;
	uii.S_RegisterSound			= S_RegisterSound;

	uii.Key_KeynumToStringBuf	= Key_KeynumToStringBuf;
	uii.Key_GetBindingBuf		= Key_GetBindingBuf;
	uii.Key_SetBinding			= Key_SetBinding;
	uii.Key_IsDown				= Key_IsDown;
	uii.Key_GetOverstrikeMode	= Key_GetOverstrikeMode;
	uii.Key_SetOverstrikeMode	= Key_SetOverstrikeMode;
	uii.Key_ClearStates			= Key_ClearStates;
	uii.Key_GetCatcher			= Key_GetCatcher;
	uii.Key_SetCatcher			= Key_SetCatcher;
	uii.SP_Register				= UI_SP_Register;
	uii.SP_GetStringText		= UI_SP_GetStringText;
	uii.SP_GetStringTextString  = UI_SP_GetStringTextString;

	uii.GetClipboardData		= GetClipboardData;

	uii.GetClientState			= GetClientState;

	uii.GetGlconfig				= UI_GetGlconfig;

	uii.GetConfigString			= (void (*)(int, char *, int))GetConfigString;

	uii.Milliseconds			= Sys_Milliseconds2;

	UI_Init(UI_API_VERSION, &uii, (qboolean)(cls.state > CA_DISCONNECTED && cls.state <= CA_ACTIVE));

//	uie->UI_Init( UI_API_VERSION, &uii );

}


qboolean UI_GameCommand( void ) {
	if (!cls.uiStarted)
	{
		return qfalse;
	}
	return UI_ConsoleCommand();
}


void CL_GenericMenu_f(void)
{
	const char *arg = Cmd_Argv( 1 );

	if (cls.uiStarted) {
		// THE SUB-MENU NAME IS THE SCREEN, and it is what reaches the new
		// interface. "uimenu ingamesavemenu" is what a save key does - the
		// binding has said so since 2002 - so the name that matters here is the
		// argument and not the word "ingame" in front of it.
		if ( arg && arg[0] && CL_RmlSetActiveMenu( arg ) ) {
			return;
		}

		UI_SetActiveMenu("ingame",arg);
	}
}


void CL_EndScreenDissolve_f(void)
{
	re.InitDissolve(qtrue);	// dissolve from cinematic to underlying ingame
}

void CL_DataPad_f(void)
{
	if (cls.uiStarted && cls.cgameStarted && (cls.state == CA_ACTIVE) ) {
		// Through the new interface first, by the same name. The engine asks
		// for a screen and a document answers where there is one; where there
		// is not, the old menu system does what it always did. That is the seam
		// the old interface is removed through, one screen at a time.
		if ( CL_RmlSetActiveMenu( "datapad" ) ) {
			return;
		}

		UI_SetActiveMenu("datapad",NULL);
	}
}

/*
====================
CL_GetGlConfig
====================
*/
static void CL_GetGlconfig( glconfig_t *config )
{
	*config = cls.glconfig;
}
/*
int PC_ReadTokenHandle(int handle, pc_token_t *pc_token);
int PC_SourceFileAndLine(int handle, char *filename, int *line);
*/
// CL_UISystemCalls used to be here: a hundred and thirty-eight lines
// switching on a uiImport_t and calling the engine function each case named.
//
// Nothing installed it. Nothing called it. Single-player compiles the interface
// into the engine rather than loading it as a module, so the interface reaches
// the engine through uiimport_t - the struct of function pointers CL_InitUI
// fills in above - and has done for as long as this tree has existed. The
// switch was the multiplayer shape of the same thing, left behind, compiled
// into every build and reachable from nothing.
//
// Its enum went with it; see the note in ui_public.h.

