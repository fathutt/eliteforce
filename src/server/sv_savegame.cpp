/*
===========================================================================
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

// Filename:-	sv_savegame.cpp
#include <memory>
#include "../server/exe_headers.h"

#define JPEG_IMAGE_QUALITY 95

//#define USE_LAST_SAVE_FROM_THIS_MAP	// enable this if you want to use the last explicity-loaded savegame from this map
				 						//	when respawning after dying, else it'll just load "auto" regardless
										//	(EF1 behaviour). I should maybe time/date check them though?

#include "server.h"
#include "../core/stringed_ingame.h"
#include "core/statindex.h"

#include <map>

#include "core/saved_game.h"
#include "core/saved_game_helper.h"
#include "core/saved_game_cstring.h"
#include "core/saved_game_migration.h"
#include "core/quicksave_rotation.h"
#include "ui/rml/cl_rml.h"


static char	saveGameComment[iSG_COMMENT_SIZE];

//#define SG_PROFILE	// enable for debug save stats if you want

int giSaveGameVersion;	// filled in when a savegame file is opened

SavedGameJustLoaded_e eSavedGameJustLoaded = eNO;

char sLastSaveFileLoaded[MAX_QPATH]={0};

// The larger of the two, which is Outcast's. This sizes a buffer the map
// command is copied into and a chunk written to the file; taking the larger one
// cannot truncate the smaller game's command, and the chunk length is written
// beside the data rather than assumed.
// iSG_MAPCMD_SIZE is in q_shared.h beside iSG_COMMENT_SIZE, because it is part
// of this function's contract with its callers rather than a private constant.

static char *SG_GetSaveGameMapName(const char *psPathlessBaseName);


#ifdef SG_PROFILE

class CChid
{
private:
	int		m_iCount;
	int		m_iSize;
public:
	CChid()
	{
		m_iCount = 0;
		m_iSize = 0;
	}
	void Add(int iLength)
	{
		m_iCount++;
		m_iSize += iLength;
	}
	int GetCount()
	{
		return m_iCount;
	}
	int GetSize()
	{
		return m_iSize;
	}
};

typedef map<unsigned int, CChid> CChidInfo_t;
CChidInfo_t	save_info;
#endif

static const char *SG_Localize(const char *key, const char *fallback)
{
	const char *s = SE_GetString(key);
	if ( s && s[0] ) {
		return s;
	}
	return fallback;
}

static const char *GetString_FailedToOpenSaveGame(const char *psFilename, qboolean bOpen)
{
	static char sTemp[256];

	Q_strncpyz(sTemp,S_COLOR_RED);

	const char *psFmt = nullptr;
	if ( bOpen ) {
		psFmt = SE_GetString( "MENUS_FAILED_TO_OPEN_SAVEGAME" );
		if ( !psFmt || !psFmt[0] ) {
			psFmt = SE_GetString( "MENUS3_FAILED_TO_OPEN_SAVEGAME" );
		}
		if ( !psFmt || !psFmt[0] ) {
			psFmt = "Failed to open savegame \"%s\"";
		}
	} else {
		psFmt = SG_Localize( "MENUS3_FAILED_TO_CREATE_SAVEGAME", "Failed to save game \"%s\"" );
	}
	// sizeof(sTemp) MINUS WHAT IS ALREADY IN IT.
	Q_strncpyz(sTemp + strlen(sTemp), va( psFmt, psFilename),
	           (int)(sizeof(sTemp) - strlen(sTemp)));
	Q_strcat(sTemp,"\n");
	return sTemp;
}

void SG_WipeSavegame(
	const char* psPathlessBaseName)
{
	df3::SavedGame::remove(
		psPathlessBaseName);
}

// called from the ERR_DROP stuff just in case the error occured during loading of a saved game, because if
//	we didn't do this then we'd run out of quake file handles after the 8th load fail...
//
void SG_Shutdown()
{
	df3::SavedGame& saved_game = df3::SavedGame::get_instance();

	saved_game.close();

	eSavedGameJustLoaded = eNO;
	// important to do this if we ERR_DROP during loading, else next map you load after
	// a bad save-file you'll arrive at dead :-)

	// and this bit stops people messing up the laoder by repeatedly stabbing at the load key during loads...
	//
	extern qboolean gbAlreadyDoingLoad;
	gbAlreadyDoingLoad = qfalse;
	qbLoadTransition = qfalse;
	giSaveGameVersion = 0;
}

int SG_Version( void )
{
	return giSaveGameVersion;
}

void SV_WipeGame_f(void)
{
	if (Cmd_Argc() != 2)
	{
		Com_Printf (S_COLOR_RED "USAGE: wipe <name>\n");
		return;
	}
	if (!Q_stricmp (Cmd_Argv(1), "auto") )
	{
		Com_Printf (S_COLOR_RED "Can't wipe 'auto'\n");
		return;
	}
	SG_WipeSavegame(Cmd_Argv(1));
//	Com_Printf("%s has been wiped\n", Cmd_Argv(1));	// "wurde geloescht" in German, but we've only got one string
//	Com_Printf("Ok\n"); // no localization of this
}

/*
// Store given string in saveGameComment for later use when game is
// actually saved
*/
void SG_StoreSaveGameComment(const char *sComment)
{
	Com_Memset(saveGameComment, 0, sizeof(saveGameComment));
	Q_strncpyz(saveGameComment, sComment ? sComment : "", sizeof(saveGameComment));
}

qboolean SV_TryLoadTransition( const char *mapname )
{
	char *psFilename = va( "hub/%s", mapname );

	Com_Printf (S_COLOR_CYAN "Restoring game \"%s\"...\n", psFilename);

	if ( !SG_ReadSavegame( psFilename ) )
	{//couldn't load a savegame
		return qfalse;
	}
	Com_Printf (S_COLOR_CYAN "%s.\n", SG_Localize("MENUS_DONE", "Done"));

	return qtrue;
}

qboolean gbAlreadyDoingLoad = qfalse;
void SV_LoadGame_f(void)
{
	if (gbAlreadyDoingLoad)
	{
		Com_DPrintf ("( Already loading, ignoring extra 'load' commands... )\n");
		return;
	}

//	// check server is running
//	//
//	if ( !com_sv_running->integer )
//	{
//		Com_Printf( "Server is not running\n" );
//		return;
//	}

	if (Cmd_Argc() != 2)
	{
		Com_Printf ("USAGE: load <filename>\n");
		return;
	}

	const char *psFilename = Cmd_Argv(1);
	if (strstr (psFilename, "..") || strstr (psFilename, "/") || strstr (psFilename, "\\") )
	{
		Com_Printf (S_COLOR_RED "Bad loadgame name.\n");
		return;
	}

	if (!Q_stricmp (psFilename, "current"))
	{
		Com_Printf (S_COLOR_RED "Can't load from \"current\"\n");
		return;
	}

	// special case, if doing a respawn then check that the available auto-save (if any) is from the same map
	//	as we're currently on (if in a map at all), if so, load that "auto", else re-load the last-loaded file...
	//
	if (!Q_stricmp(psFilename, "*respawn"))
	{
		psFilename = "auto";	// default to standard respawn behaviour

		// see if there's a last-loaded file to even check against as regards loading...
		//
		if ( sLastSaveFileLoaded[0] )
		{
			const char *psServerInfo = SV_GetLevelStateStr( df3StateSlot::ServerInfo );
			const char *psMapName    = Info_ValueForKey( psServerInfo, "mapname" );

			char *psMapNameOfAutoSave = SG_GetSaveGameMapName("auto");

			if ( !Q_stricmp(psMapName,"_brig") )
			{//if you're in the brig and there is no autosave, load the last loaded savegame
				if ( !psMapNameOfAutoSave )
				{
					psFilename = sLastSaveFileLoaded;
				}
			}
			else
			{
#ifdef USE_LAST_SAVE_FROM_THIS_MAP
				// if the map name within the name of the last save file we explicitly loaded is the same
				//	as the current map, then use that...
				//
				char *psMapNameOfLastSaveFileLoaded = SG_GetSaveGameMapName(sLastSaveFileLoaded);

				if (!Q_stricmp(psMapName,psMapNameOfLastSaveFileLoaded)))
				{
					psFilename = sLastSaveFileLoaded;
				}
				else
#endif
				if (!(psMapName && psMapNameOfAutoSave && !Q_stricmp(psMapName,psMapNameOfAutoSave)))
				{
					// either there's no auto file, or it's from a different map to the one we've just died on...
					//
					psFilename = sLastSaveFileLoaded;
				}
			}
		}
		//default will continue to load auto
	}
	{
		const char *psLoadFmt = SE_GetString("MENUS_LOADING_MAPNAME");
		if ( psLoadFmt && psLoadFmt[0] ) {
			Com_Printf (S_COLOR_CYAN "%s\n", va(psLoadFmt, psFilename));
		} else {
			Com_Printf (S_COLOR_CYAN "Loading game \"%s\"...\n", psFilename);
		}
	}

	gbAlreadyDoingLoad = qtrue;
	if (!SG_ReadSavegame(psFilename)) {
		gbAlreadyDoingLoad = qfalse; //	do NOT do this here now, need to wait until client spawn, unless the load failed.
	} else
	{
		Com_Printf (S_COLOR_CYAN "%s.\n", SG_Localize("MENUS_DONE", "Done"));
	}
}

qboolean SG_GameAllowedToSaveHere(qboolean inCamera);


//JLF notes
//	save game will be in charge of creating a new directory
void SV_SaveGame_f(void)
{
	// check server is running
	//
	if ( !com_sv_running->integer )
	{
		Com_Printf( S_COLOR_RED "Server is not running\n" );
		return;
	}

	if (sv.state != SS_GAME)
	{
		Com_Printf (S_COLOR_RED "You must be in a game to save.\n");
		return;
	}

	// check args...
	//
	if ( Cmd_Argc() != 2 )
	{
		Com_Printf( "USAGE: save <filename>\n" );
		return;
	}


	// Check player entity health directly (independent of snapshot history).
	gentity_t *svent = SV_GentityNum(0);
	if (!svent || !svent->client || svent->client->stats[STAT_HEALTH] <= 0)
	{
		Com_Printf (S_COLOR_RED "\n%s\n",
			SG_Localize("SP_INGAME_CANT_SAVE_DEAD", "Can't savegame while dead!"));
		return;
	}

	const char *psFilename = Cmd_Argv(1);
	char filename[MAX_QPATH] = {0};

	Q_strncpyz(filename, psFilename, sizeof(filename));

	if (!Q_stricmp (filename, "current"))
	{
		Com_Printf (S_COLOR_RED "Can't save to 'current'\n");
		return;
	}

	if (strstr (filename, "..") || strstr (filename, "/") || strstr (filename, "\\") )
	{
		Com_Printf (S_COLOR_RED "Bad savegame name.\n");
		return;
	}

	if (!SG_GameAllowedToSaveHere(qfalse))	//full check
		return;	// this prevents people saving via quick-save now during cinematics.

	if ( !Q_stricmp (filename, "quik*") || !Q_stricmp (filename, "auto*") )
	{
		if ( filename[4]=='*' )
			filename[4]=0;	//remove the *
		SG_StoreSaveGameComment("");	// clear previous comment/description, which will force time/date comment.
	}
	else if ( !Q_stricmp (filename, "auto") )
	{
		SG_StoreSaveGameComment("");	// clear previous comment/description, which will force time/date comment.
	}

	Com_Printf (S_COLOR_CYAN "%s \"%s\"...\n",
		SG_Localize("CON_TEXT_SAVING_GAME", "Saving game"), filename);

	if (SG_WriteSavegame(filename, qfalse))
	{
		Com_Printf (S_COLOR_CYAN "%s.\n", SG_Localize("MENUS_DONE", "Done"));
	}
	else
	{
		Com_Printf ("%s", GetString_FailedToOpenSaveGame(filename, qfalse));
	}
}



//---------------
static void WriteGame(qboolean autosave)
{
	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance());

	saved_game.write_chunk<int32_t>(
		INT_ID('G', 'A', 'M', 'E'),
		autosave);

	if (autosave)
	{
		// ARC-87: Ask the game module to serialize inter-level player state
		// into the opaque transition blob and store it in one PLTR chunk.
		if ( ge && ge->CapturePlayerTransition )
		{
			ge->CapturePlayerTransition();
		}

		int blobSize = 0;
		const void *blobData = SV_GetPlayerTransitionBlobPtr( &blobSize );
		saved_game.reset_buffer();
		if ( blobData && blobSize > 0 )
		{
			saved_game.write<uint8_t>( static_cast<const uint8_t *>( blobData ), blobSize );
		}
		saved_game.write_chunk(
			INT_ID('P', 'L', 'T', 'R'));
	}
}

static qboolean ReadGame (void)
{
	qboolean qbAutoSave = qfalse;

	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance());

	saved_game.read_chunk<int32_t>(
		INT_ID('G', 'A', 'M', 'E'),
		qbAutoSave);

	if (qbAutoSave)
	{
		saved_game.read_chunk(
			INT_ID('P', 'L', 'T', 'R'));
		SV_SetPlayerTransitionBlob(
			saved_game.get_buffer_data(),
			saved_game.get_buffer_size());
	}

	return qbAutoSave;
}

//---------------


// write all CVAR_SAVEGAME cvars
// these will be things like model, name, ...
//
extern  cvar_t	*cvar_vars;	// I know this is really unpleasant, but I need access for scanning/writing latched cvars during save games

void SG_WriteCvars(void)
{
	cvar_t	*var;
	int		iCount = 0;

	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance());

	// count the cvars...
	//
	for (var = cvar_vars; var; var = var->next)
	{
		// The userinfo cvars as well, in both games since format 17: Outcast
		// always kept them, and one format keeps what either game needs.
		if (!(var->flags & CVAR_SAVEGAME))
		{
			continue;
		}
		iCount++;
	}

	// store count...
	//
	saved_game.write_chunk<int32_t>(
		INT_ID('C', 'V', 'C', 'N'),
		iCount);

	// write 'em...
	//
	for (var = cvar_vars; var; var = var->next)
	{
		// The same rule as the count above.
		if (!(var->flags & CVAR_SAVEGAME))
		{
			continue;
		}

		saved_game.write_chunk(
			INT_ID('C', 'V', 'A', 'R'),
			var->name,
			static_cast<int>(strlen(var->name) + 1));

		saved_game.write_chunk(
			INT_ID('V', 'A', 'L', 'U'),
			var->string,
			static_cast<int>(strlen(var->string) + 1));
	}
}

void SG_ReadCvars()
{
	int iCount = 0;
	std::string psName;
	const char* psValue;

	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance());

	saved_game.read_chunk<int32_t>(
		INT_ID('C', 'V', 'C', 'N'),
		iCount);

	constexpr int kMaxSavegameCvars = 1024;
	if (iCount < 0 || iCount > kMaxSavegameCvars)
	{
		Com_Error(ERR_DROP, "SG_ReadCvars: invalid cvar count %d (max %d)", iCount, kMaxSavegameCvars);
	}

	for (int i = 0; i < iCount; ++i)
	{
		saved_game.read_chunk(
			INT_ID('C', 'V', 'A', 'R'));

		psName = df3::sg_checked_cstring(saved_game, MAX_STRING_CHARS);


		saved_game.read_chunk(
			INT_ID('V', 'A', 'L', 'U'));

		psValue = df3::sg_checked_cstring(saved_game, BIG_INFO_STRING);

		::Cvar_SetSavegame(psName.c_str(), psValue);
	}
}

void SG_WriteLevelState()
{
	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance());

	int iCount = 0;
	for ( int s = 0; s < static_cast<int>( df3StateSlot::Count ); ++s )
	{
		const df3StateSlot slot = static_cast<df3StateSlot>( s );
		if ( slot == df3StateSlot::SystemInfo )
			continue;
		const int cap = DF3_LevelStateCapacity( slot );
		for ( int i = 0; i < cap; ++i )
		{
			if ( !sv_levelState.Get( slot, i ).empty() )
			{
				iCount++;
			}
		}
	}

	saved_game.write_chunk<int32_t>(
		INT_ID('L', 'S', 'C', 'N'),
		iCount);

	for ( int s = 0; s < static_cast<int>( df3StateSlot::Count ); ++s )
	{
		const df3StateSlot slot = static_cast<df3StateSlot>( s );
		if ( slot == df3StateSlot::SystemInfo )
			continue;
		const int cap = DF3_LevelStateCapacity( slot );
		for ( int i = 0; i < cap; ++i )
		{
			const std::string &val = sv_levelState.Get( slot, i );
			if ( !val.empty() )
			{
				saved_game.write_chunk<int32_t>(
					INT_ID('L', 'S', 'S', 'L'),
					s);
				saved_game.write_chunk<int32_t>(
					INT_ID('L', 'S', 'I', 'N'),
					i);
				saved_game.write_chunk(
					INT_ID('L', 'S', 'D', 'A'),
					val.c_str(),
					static_cast<int>( val.size() + 1 ));
			}
		}
	}
}

void SG_ReadLevelState( void )
{
	const std::string savedSysInfo = sv_levelState.systemInfo;
	sv_levelState.Clear();
	sv_levelState.systemInfo = savedSysInfo;

	int iCount = 0;
	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance());

	saved_game.read_chunk<int32_t>(
		INT_ID('L', 'S', 'C', 'N'),
		iCount);

	constexpr int kMaxTotalLevelStateEntries = 4096;
	if ( iCount < 0 || iCount > kMaxTotalLevelStateEntries )
	{
		Com_Error(ERR_DROP, "SG_ReadLevelState: invalid count %d", iCount);
	}

	Com_DPrintf( "Reading %d level state entries...\n", iCount );

	for ( int i = 0; i < iCount; i++ )
	{
		int rawSlot = 0;
		int iIndex = 0;

		saved_game.read_chunk<int32_t>(
			INT_ID('L', 'S', 'S', 'L'),
			rawSlot);
		saved_game.read_chunk<int32_t>(
			INT_ID('L', 'S', 'I', 'N'),
			iIndex);

		if ( !DF3_IsValidStateSlot( rawSlot ) )
		{
			Com_Error(ERR_DROP, "SG_ReadLevelState: invalid slot %d", rawSlot);
		}
		const df3StateSlot slot = static_cast<df3StateSlot>( rawSlot );
		if ( slot == df3StateSlot::SystemInfo )
		{
			Com_Error(ERR_DROP, "SG_ReadLevelState: SystemInfo is not allowed in saved game");
		}
		if ( iIndex < 0 || iIndex >= DF3_LevelStateCapacity( slot ) )
		{
			Com_Error(ERR_DROP, "SG_ReadLevelState: invalid index %d for slot %d", iIndex, rawSlot);
		}

		saved_game.read_chunk(
			INT_ID('L', 'S', 'D', 'A'));

		const char *psVal = df3::sg_checked_cstring(saved_game, BIG_INFO_STRING);
		SV_SetLevelState( slot, iIndex, psVal );
	}
}

static unsigned int SG_UnixTimestamp ( const time_t& t )
{
	return static_cast<unsigned int>(t);
}

static void SG_WriteComment(qboolean qbAutosave, const char *psMapName)
{
	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance());

	// Zeroed: the whole buffer goes into the file, not only the string, and
	// what was after the string was this stack frame - addresses included.
	char	sComment[iSG_COMMENT_SIZE] = {};

	if ( qbAutosave || !*saveGameComment)
	{
		Com_sprintf( sComment, sizeof(sComment), "---> %s", psMapName );
	}
	else
	{
		Q_strncpyz(sComment,saveGameComment, sizeof(sComment));
	}

	saved_game.write_chunk(
		INT_ID('C', 'O', 'M', 'M'),
		sComment);

	// Add Date/Time/Map stamp
	unsigned int timestamp = SG_UnixTimestamp (time (nullptr));

	saved_game.write_chunk<uint32_t>(
		INT_ID('C', 'M', 'T', 'M'),
		timestamp);

	Com_DPrintf("Saving: current (%s)\n", sComment);
}

static time_t SG_GetTime ( unsigned int timestamp )
{
	return static_cast<time_t>(timestamp);
}

// Test to see if the given file name is in the save game directory
// then grab the comment if it's there
static const uint32_t DF3_SAVE_MAGIC = INT_ID('D', 'F', '3', 'S');
// SAV-22: Version 46 appends optional trailing extension chunks (FOWM automap
// fog-of-war) after DONE while remaining backwards-compatible with v45 saves.
static const uint32_t DF3_SAVE_FORMAT_MIN_COMPAT_VERSION = 45;
static const uint32_t DF3_SAVE_FORMAT_VERSION = 47;

// Returns true when the file in hand is one of ours and one we can read.  Says
// why when it is not, ONCE, naming both numbers - a loader that refuses without
// saying what it found is a loader people file bugs about.
static bool SG_ReadFormatVersion(
	df3::SavedGameHelper& sgh,
	const char* psPathlessBaseName,
	bool bComplain)
{
	uint32_t version = 0;

	if (!sgh.try_read_chunk<uint32_t>(DF3_SAVE_MAGIC, version))
	{
		if (bComplain)
		{
			Com_Printf(S_COLOR_RED "%s is not a DF3 saved game - it carries no "
				"format marker at all, so it was written by the retail game or "
				"by something else entirely\n", psPathlessBaseName);
		}

		return false;
	}

	const df3::save_migration::VersionCheck vc = df3::save_migration::CheckFormatVersion(
		version, DF3_SAVE_FORMAT_MIN_COMPAT_VERSION, DF3_SAVE_FORMAT_VERSION);
	if (vc != df3::save_migration::VersionCheck::Compatible)
	{
		if (bComplain)
		{
			Com_Printf(S_COLOR_RED "%s is a DF3 saved game of format version "
				"%u, and this build reads versions %u..%u\n",
				psPathlessBaseName, version,
				DF3_SAVE_FORMAT_MIN_COMPAT_VERSION, DF3_SAVE_FORMAT_VERSION);
		}

		return false;
	}

	giSaveGameVersion = static_cast<int>(version);
	if (bComplain && df3::save_migration::NeedsMinorMigration(
			version, DF3_SAVE_FORMAT_MIN_COMPAT_VERSION, DF3_SAVE_FORMAT_VERSION))
	{
		Com_DPrintf("SG: migrating saved game %s from format version %u to %u\n",
			psPathlessBaseName, version, DF3_SAVE_FORMAT_VERSION);
	}

	return true;
}


int SG_GetSaveGameComment(
	const char* psPathlessBaseName,
	char* sComment,
	char* sMapName)
{
	int ret = 0;

	df3::SavedGame& saved_game = df3::SavedGame::get_instance();

	df3::SavedGameHelper sgh(
		&df3::SavedGame::get_instance());

	if (!saved_game.open(
		psPathlessBaseName))
	{
		return 0;
	}

	// The format marker comes first in the file, so it has to be read first
	// here as well - the chunks are a sequence, not a directory. A save this
	// build cannot read is not listed, which is the right answer for a menu:
	// an entry that cannot be loaded is worse than no entry.
	if (!SG_ReadFormatVersion(sgh, psPathlessBaseName, false))
	{
		saved_game.close();
		return 0;
	}

	if (sComment)
	{
		sComment[0] = '\0';
	}
	if (sMapName)
	{
		sMapName[0] = '\0';
	}

	bool is_succeed = true;

	// Read description
	//
	is_succeed = sgh.try_read_chunk(
		INT_ID('C', 'O', 'M', 'M'));

	if (is_succeed)
	{
		is_succeed = df3::sg_try_copy_cstring(
			sgh, sComment, iSG_COMMENT_SIZE, iSG_COMMENT_SIZE);
	}

	// Read timestamp
	//
	time_t tFileTime = ::SG_GetTime(0);

	if (is_succeed)
	{
		unsigned int fileTime = 0;

		is_succeed = sgh.try_read_chunk<uint32_t>(
			INT_ID('C', 'M', 'T', 'M'),
			fileTime);

		if (is_succeed)
		{
			tFileTime = ::SG_GetTime(
				fileTime);
		}
	}

	// Read mapname
	//
	if (is_succeed)
	{
		is_succeed = sgh.try_read_chunk(
			INT_ID('M', 'P', 'C', 'M'));

		if (is_succeed)
		{
			is_succeed = df3::sg_try_copy_cstring(
				sgh, sMapName, iSG_MAPCMD_SIZE, iSG_MAPCMD_SIZE);
		}
	}

	if (!is_succeed)
	{
		if (sComment)
		{
			sComment[0] = '\0';
		}
		if (sMapName)
		{
			sMapName[0] = '\0';
		}
		ret = 0;
	}
	else
	{
		ret = tFileTime;
	}

	saved_game.close();

	return ret;
}


// read the mapname field from the supplied savegame file
//
// returns NULL if not found
//
static char *SG_GetSaveGameMapName(const char *psPathlessBaseName)
{
	static char sMapName[iSG_MAPCMD_SIZE]={0};
	char *psReturn = nullptr;
	if (SG_GetSaveGameComment(psPathlessBaseName, nullptr, sMapName))
	{
		psReturn = sMapName;
	}

	return psReturn;
}


qboolean SG_GameAllowedToSaveHere(qboolean inCamera)
{
	if (!inCamera) {
		if ( !com_sv_running || !com_sv_running->integer )
		{
			return qfalse;	//		Com_Printf( S_COLOR_RED "Server is not running\n" );
		}

		if (CL_IsRunningInGameCinematic())
		{
			return qfalse;	//nope, not during a video
		}

		if (sv.state != SS_GAME)
		{
			return qfalse;	//		Com_Printf (S_COLOR_RED "You must be in a game to save.\n");
		}

		//No savegames from "_" maps
		if ( !sv_mapname || (sv_mapname->string != nullptr && sv_mapname->string[0] == '_') )
		{
			return qfalse;	//		Com_Printf (S_COLOR_RED "Cannot save on holodeck or brig.\n");
		}

		gentity_t *svent = SV_GentityNum(0);
		if (!svent || !svent->client || svent->client->stats[STAT_HEALTH] <= 0)
		{
			return qfalse;
		}
	}
	if (!ge)
		return inCamera;	// only happens when called to test if inCamera

	return ge->GameAllowedToSaveHere();
}

static void SG_RotateQuicksaves(const char *psPathlessBaseName)
{
	if (!psPathlessBaseName || !df3::IsQuicksaveName(psPathlessBaseName))
	{
		return;
	}

	static cvar_t *sv_quicksaveSlots = nullptr;
	if (!sv_quicksaveSlots)
	{
		sv_quicksaveSlots = Cvar_Get(
			"sv_quicksaveSlots",
			"3",
			CVAR_ARCHIVE,
			"number of rotating quicksave backups (quick_1..quick_N; 0 disables rotation)");
	}

	const int backups = df3::ClampQuicksaveBackups(sv_quicksaveSlots ? sv_quicksaveSlots->integer : df3::kDefaultQuicksaveBackups);
	if (backups <= 0)
	{
		return;
	}

	auto saveExists = [](const std::string &slot) -> bool {
		return FS_FileExists(va("saves/%s.sav", slot.c_str())) != qfalse;
	};

	const std::vector<df3::QuicksaveRotateOp> ops =
		df3::PlanQuicksaveRotation(psPathlessBaseName, backups, saveExists);

	for (const df3::QuicksaveRotateOp &op : ops)
	{
		if (saveExists(op.to))
		{
			df3::SavedGame::remove(op.to);
		}
		if (!df3::SavedGame::rename(op.from, op.to))
		{
			Com_Printf(S_COLOR_YELLOW "Quicksave rotation: failed to move '%s' -> '%s'\n",
				op.from.c_str(), op.to.c_str());
		}
	}
}

qboolean SG_WriteSavegame(const char *psPathlessBaseName, qboolean qbAutosave)
{
	if (!qbAutosave && !SG_GameAllowedToSaveHere(qfalse))	//full check
		return qfalse;	// this prevents people saving via quick-save now during cinematics

	int iPrevTestSave = sv_testsave->integer;
	sv_testsave->integer = 0;

	// Write out server data...
	//
	const char *psServerInfo = SV_GetLevelStateStr( df3StateSlot::ServerInfo );
	const char *psMapName    = Info_ValueForKey( psServerInfo, "mapname" );
//JLF
	if ( !strcmp( "quick", psPathlessBaseName ) || !strcmp( "quik", psPathlessBaseName ) )
	{
		SG_StoreSaveGameComment(va("--> %s <--",psMapName));
	}

	df3::SavedGame& saved_game = df3::SavedGame::get_instance();

	if(!saved_game.create( "current" ))
	{
		Com_Printf ("%s", GetString_FailedToOpenSaveGame("current",qfalse));//S_COLOR_RED "Failed to create savegame\n");
		SG_WipeSavegame( "current" );
		sv_testsave->integer = iPrevTestSave;
		return qfalse;
	}
//END JLF

	df3::SavedGameHelper sgh(
		&saved_game);

	char   sMapCmd[iSG_MAPCMD_SIZE]={0};
	Q_strncpyz( sMapCmd,psMapName, sizeof(sMapCmd));	// need as array rather than ptr because const strlen needed for MPCM chunk

	// FIRST IN THE FILE, before anything a reader would have to understand to
	// get to it. See SG_ReadFormatVersion.
	sgh.write_chunk<uint32_t>(
		DF3_SAVE_MAGIC,
		DF3_SAVE_FORMAT_VERSION);

	SG_WriteComment(qbAutosave, sMapCmd);

	sgh.write_chunk(
		INT_ID('M', 'P', 'C', 'M'),
		sMapCmd);

	SG_WriteCvars();

	WriteGame (qbAutosave);

	// Write out all the level data...
	//
	if (!qbAutosave)
	{
		sgh.write_chunk<int64_t>(
			INT_ID('T', 'I', 'M', 'E'),
			::sv.time);

		sgh.write_chunk<int64_t>(
			INT_ID('T', 'I', 'M', 'R'),
			::sv.timeResidual);

		CM_WritePortalState();
		SG_WriteLevelState();
	}
	ge->WriteLevel(qbAutosave);	// always done now, but ent saver only does player if auto

	// SAV-22: trailing optional extension chunks (after DONE) for minor-version
	// forward/backward compatibility. Write MAP-04 automap fog-of-war on full saves.
	if (!qbAutosave)
	{
		int fogClusters = 0;
		std::vector<uint8_t> fogRaw(df3::save_migration::kMaxFowClusters / 8u, 0u);
		const int fogBytes = CL_RmlMapExportFog(
			sMapCmd, &fogClusters, fogRaw.data(), static_cast<int>(fogRaw.size()));
		std::vector<uint8_t> fogPayload;
		df3::save_migration::EncodeFogOfWar(
			fogClusters > 0 ? static_cast<uint32_t>(fogClusters) : 0u,
			fogBytes > 0 ? fogRaw.data() : nullptr,
			fogBytes > 0 ? static_cast<size_t>(fogBytes) : 0u,
			fogPayload);
		sgh.write_chunk(
			INT_ID('F', 'O', 'W', 'M'),
			fogPayload.data(),
			static_cast<int>(fogPayload.size()));
	}

	bool is_write_failed = saved_game.is_failed();

	saved_game.close();

	if (is_write_failed)
	{
		Com_Printf ("%s", GetString_FailedToOpenSaveGame("current",qfalse));//S_COLOR_RED "Failed to write savegame!\n");
		SG_WipeSavegame( "current" );
		sv_testsave->integer = iPrevTestSave;
		return qfalse;
	}

	if (!qbAutosave && df3::IsQuicksaveName(psPathlessBaseName))
	{
		SG_RotateQuicksaves(psPathlessBaseName);
	}

	if (!df3::SavedGame::rename(
		"current",
		psPathlessBaseName))
	{
		SG_WipeSavegame( "current" );
		sv_testsave->integer = iPrevTestSave;
		return qfalse;
	}

	sv_testsave->integer = iPrevTestSave;
	return qtrue;
}

qboolean SG_ReadSavegame(
	const char* psPathlessBaseName)
{
	char sComment[iSG_COMMENT_SIZE];
	char sMapCmd[iSG_MAPCMD_SIZE];

	Cvar_Set(
		"cg_missionstatusscreen",
		"0");

	df3::SavedGame& saved_game = df3::SavedGame::get_instance();

	df3::SavedGameHelper sgh(
		&saved_game);

	const int iPrevTestSave = ::sv_testsave->integer;

	df3::ScopeGuard scope_guard(
		[&]()
	{
		::sv_testsave->integer = 0;
	},

		[&]()
	{
		saved_game.close();

		::sv_testsave->integer = iPrevTestSave;
	}
	);


	if (!saved_game.open(psPathlessBaseName))
	{
		//S_COLOR_RED "Failed to open savegame \"%s\"\n", psPathlessBaseName);
		// "%s": the string is assembled from a save game's own name.
		::Com_Printf(
			"%s",
			::GetString_FailedToOpenSaveGame(
				psPathlessBaseName,
				qtrue));

		return qfalse;
	}

	char loadedName[MAX_OSPATH];
	Q_strncpyz(loadedName, psPathlessBaseName ? psPathlessBaseName : "", sizeof(loadedName));

	if (!SG_ReadFormatVersion(sgh, loadedName, true))
	{
		return qfalse;
	}

	// Read in all the server data...
	//
	sgh.read_chunk(
		INT_ID('C', 'O', 'M', 'M'),
		sComment);
	df3::sg_ensure_cstring(sgh, sComment, static_cast<int>(sizeof(sComment)));

	::Com_DPrintf(
		"Reading: %s\n",
		sComment);

	sgh.read_chunk(
		INT_ID('C', 'M', 'T', 'M'));

	sgh.read_chunk(
		INT_ID('M', 'P', 'C', 'M'),
		sMapCmd);
	df3::sg_ensure_cstring(sgh, sMapCmd, static_cast<int>(sizeof(sMapCmd)));

	::SG_ReadCvars();

	// read game state
	const qboolean qbAutosave = ::ReadGame();

	::eSavedGameJustLoaded = (qbAutosave ? eAUTO : eFULL);

	// note that this also trashes the whole G_Alloc pool as well (of course)
	::SV_SpawnServer(
		sMapCmd,
		eForceReload_NOTHING,
		(::eSavedGameJustLoaded != eFULL ? qtrue : qfalse));

	// read in all the level data...
	//
	if (!qbAutosave)
	{
		sgh.read_chunk<int64_t>(
			INT_ID('T', 'I', 'M', 'E'),
			::sv.time);

		sgh.read_chunk<int64_t>(
			INT_ID('T', 'I', 'M', 'R'),
			::sv.timeResidual);

		::CM_ReadPortalState();
		::SG_ReadLevelState();
	}

	// always done now, but ent reader only does player if auto
	::ge->ReadLevel(
		qbAutosave,
		qbLoadTransition);

	// SAV-22: drain optional trailing extension chunks (e.g. FOWM in v46+).
	// Absent on v45 saves (clean EOF -> defaults); unknown future trailing chunks
	// are bounds-checked and skipped cleanly; truncated trailing bytes fail loudly.
	{
		uint32_t nextChunkId = 0;
		while (saved_game.peek_chunk_id(nextChunkId))
		{
			if (nextChunkId == INT_ID('F', 'O', 'W', 'M'))
			{
				if (!saved_game.read_chunk(INT_ID('F', 'O', 'W', 'M')))
				{
					saved_game.throw_error();
				}
				uint32_t numClusters = 0;
				std::vector<uint8_t> fogBits;
				if (df3::save_migration::DecodeFogOfWar(
						static_cast<const uint8_t*>(saved_game.get_buffer_data()),
						static_cast<size_t>(saved_game.get_buffer_size()),
						numClusters,
						fogBits))
				{
					if (numClusters > 0 && !fogBits.empty())
					{
						CL_RmlMapStagePendingFog(
							sMapCmd,
							static_cast<int>(numClusters),
							fogBits.data(),
							static_cast<int>(fogBits.size()));
					}
				}
				else
				{
					Com_Printf(S_COLOR_YELLOW "SG: ignoring malformed FOWM chunk in %s\n", loadedName);
				}
			}
			else
			{
				Com_DPrintf("SG: skipping unknown optional chunk 0x%08X in %s (save v%d)\n",
					nextChunkId, loadedName, giSaveGameVersion);
				if (!saved_game.skip_chunk())
				{
					saved_game.throw_error();
				}
			}
		}
		if (saved_game.is_failed())
		{
			saved_game.throw_error();
		}
	}

	// FND-28: record last loaded save only after ReadLevel succeeds.
	::Q_strncpyz(
		::sLastSaveFileLoaded,
		loadedName,
		sizeof(sLastSaveFileLoaded));

	return qtrue;
}

void SG_TestSave(void)
{
	if (sv_testsave->integer && sv.state == SS_GAME)
	{
		WriteGame(qfalse);
		ge->WriteLevel(qfalse);
	}
}
