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

static const char *GetString_FailedToOpenSaveGame(const char *psFilename, qboolean bOpen)
{
	static char sTemp[256];

	Q_strncpyz(sTemp,S_COLOR_RED);

	const char *psReference = bOpen
		? ( Com_IsOutcast() ? "MENUS3_FAILED_TO_OPEN_SAVEGAME" : "MENUS_FAILED_TO_OPEN_SAVEGAME" )
		: "MENUS3_FAILED_TO_CREATE_SAVEGAME";
	// sizeof(sTemp) MINUS WHAT IS ALREADY IN IT. Q_strncpyz copies n-1 bytes
	// and then writes a nul at dest[n-1], so bounding a write that starts at
	// strlen(sTemp) by the whole buffer runs two bytes past the end of it -
	// and it does that on every call, whatever the string says, because the
	// copy underneath pads with nuls out to n-1. Measured under
	// AddressSanitizer with an EMPTY string: "WRITE of size 255 ... 0 bytes
	// after global variable 'sTemp' ... of size 256". Q_strcat four lines
	// down has always done the subtraction; this line never did.
	//
	// Not Q_strcat, which would be shorter: it REFUSES an append that does
	// not fit and leaves the message at "^1". Truncating an error message
	// is better than losing it, and truncating is what this line does.
	Q_strncpyz(sTemp + strlen(sTemp), va( SE_GetString(psReference), psFilename),
	           sizeof(sTemp) - strlen(sTemp));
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
	memmove(saveGameComment,sComment,iSG_COMMENT_SIZE);
}

qboolean SV_TryLoadTransition( const char *mapname )
{
	char *psFilename = va( "hub/%s", mapname );

	Com_Printf (S_COLOR_CYAN "Restoring game \"%s\"...\n", psFilename);

	if ( !SG_ReadSavegame( psFilename ) )
	{//couldn't load a savegame
		return qfalse;
	}
	Com_Printf (S_COLOR_CYAN "%s.\n", Com_IsOutcast() ? "Done" : SE_GetString("MENUS_DONE"));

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
			const char *psServerInfo = sv.configstrings[CS_SERVERINFO];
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
	if ( Com_IsOutcast() ) {
		Com_Printf (S_COLOR_CYAN "Loading game \"%s\"...\n", psFilename);
	} else {
		Com_Printf (S_COLOR_CYAN "%s\n",va(SE_GetString("MENUS_LOADING_MAPNAME"), psFilename));
	}

	gbAlreadyDoingLoad = qtrue;
	if (!SG_ReadSavegame(psFilename)) {
		gbAlreadyDoingLoad = qfalse; //	do NOT do this here now, need to wait until client spawn, unless the load failed.
	} else
	{
		Com_Printf (S_COLOR_CYAN "%s.\n", Com_IsOutcast() ? "Done" : SE_GetString("MENUS_DONE"));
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


	// The last snapshot written, not the next one to be written. outgoingSequence
	// names the slot SV_BuildClientSnapshot is about to fill, so reading it gives
	// whatever was there PACKET_BACKUP frames ago - and for the first PACKET_BACKUP
	// frames of a level that is the zeroed slot the client was allocated with.
	// Health zero reads as dead, so saving in the first moments of a level was
	// refused with "can't savegame while dead" on a player at full health. The
	// check below this one, which asks the entity directly, is the one that was
	// doing the real work.
	if (svs.clients[0].frames[(svs.clients[0].netchan.outgoingSequence - 1) & PACKET_MASK].ps.stats[STAT_HEALTH] <= 0)
	{
		Com_Printf (S_COLOR_RED "\n%s\n", Com_IsOutcast()
			? "Can't savegame while dead!" : SE_GetString("SP_INGAME_CANT_SAVE_DEAD"));
		return;
	}

	//this check catches deaths even the instant you die, like during a slo-mo death!
	gentity_t			*svent;
	svent = SV_GentityNum(0);
	if (svent->client->stats[STAT_HEALTH]<=0)
	{
		Com_Printf (S_COLOR_RED "\n%s\n", Com_IsOutcast()
			? "Can't savegame while dead!" : SE_GetString("SP_INGAME_CANT_SAVE_DEAD"));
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

	if ( Com_IsOutcast() )
	{
		if ( !Q_stricmp (filename, "quik*") || !Q_stricmp (filename, "auto*") )
		{
			SCR_PrecacheScreenshot();
			if ( filename[4]=='*' )
				filename[4]=0;	//remove the *
			SG_StoreSaveGameComment("");	// clear previous comment/description, which will force time/date comment.
		}
	}
	else if ( !Q_stricmp (filename, "auto") )
	{
		SG_StoreSaveGameComment("");	// clear previous comment/description, which will force time/date comment.
	}

	Com_Printf (S_COLOR_CYAN "%s \"%s\"...\n",
		Com_IsOutcast() ? "Saving game" : SE_GetString("CON_TEXT_SAVING_GAME"), filename);

	if (SG_WriteSavegame(filename, qfalse))
	{
		Com_Printf (S_COLOR_CYAN "%s.\n", Com_IsOutcast() ? "Done" : SE_GetString("MENUS_DONE"));
	}
	else
	{
		Com_Printf (S_COLOR_RED "%s.\n",
			Com_IsOutcast() ? "Failed" : SE_GetString("MENUS_FAILED_TO_OPEN_SAVEGAME"));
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
		// write out player ammo level, health, etc...
		//
		extern void SV_Player_EndOfLevelSave(void);
		SV_Player_EndOfLevelSave();	// this sets up the various cvars needed, so we can then write them to disk
		//
		char s[MAX_STRING_CHARS];

		// write health/armour etc...
		//
		memset(s,0,sizeof(s));
		Cvar_VariableStringBuffer( sCVARNAME_PLAYERSAVE, s, sizeof(s) );

		saved_game.write_chunk(
			INT_ID('C', 'V', 'S', 'V'),
			s);

		// write ammo...
		//
		memset(s,0,sizeof(s));
		Cvar_VariableStringBuffer( "playerammo", s, sizeof(s) );

		saved_game.write_chunk(
			INT_ID('A', 'M', 'M', 'O'),
			s);

		// write inventory...
		//
		memset(s,0,sizeof(s));
		Cvar_VariableStringBuffer( "playerinv", s, sizeof(s) );

		saved_game.write_chunk(
			INT_ID('I', 'V', 'T', 'Y'),
			s);

		// the new JK2 stuff - force powers, etc...
		//
		memset(s,0,sizeof(s));
		Cvar_VariableStringBuffer( "playerfplvl", s, sizeof(s) );

		saved_game.write_chunk(
			INT_ID('F', 'P', 'L', 'V'),
			s);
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
		char s[MAX_STRING_CHARS]={0};

		// read health/armour etc...
		//
		memset(s,0,sizeof(s));

		saved_game.read_chunk(
			INT_ID('C', 'V', 'S', 'V'),
			s);

		Cvar_Set( sCVARNAME_PLAYERSAVE, s );

		// read ammo...
		//
		memset(s,0,sizeof(s));

		saved_game.read_chunk(
			INT_ID('A', 'M', 'M', 'O'),
			s);

		Cvar_Set( "playerammo", s);

		// read inventory...
		//
		memset(s,0,sizeof(s));

		saved_game.read_chunk(
			INT_ID('I', 'V', 'T', 'Y'),
			s);

		Cvar_Set( "playerinv", s);

		// read force powers...
		//
		memset(s,0,sizeof(s));

		saved_game.read_chunk(
			INT_ID('F', 'P', 'L', 'V'),
			s);

		Cvar_Set( "playerfplvl", s );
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
		// Outcast saves the userinfo cvars as well; Academy does not, and its
		// files would gain entries the reader is not looking for.
		if (!(var->flags & ( Com_IsOutcast() ? (CVAR_SAVEGAME|CVAR_USERINFO) : CVAR_SAVEGAME )))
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
		// Outcast saves the userinfo cvars as well; Academy does not, and its
		// files would gain entries the reader is not looking for.
		if (!(var->flags & ( Com_IsOutcast() ? (CVAR_SAVEGAME|CVAR_USERINFO) : CVAR_SAVEGAME )))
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

	for (int i = 0; i < iCount; ++i)
	{
		saved_game.read_chunk(
			INT_ID('C', 'V', 'A', 'R'));

		psName = reinterpret_cast<const char*>(
			saved_game.get_buffer_data());


		saved_game.read_chunk(
			INT_ID('V', 'A', 'L', 'U'));

		psValue = reinterpret_cast<const char*>(
			saved_game.get_buffer_data());

		::Cvar_Set(psName.c_str(), psValue);
	}
}

void SG_WriteServerConfigStrings()
{
	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance());

	int iCount = 0;
	int i;	// not in FOR statement in case compiler goes weird by reg-optimising it then failing to get the address later

	// count how many non-blank server strings there are...
	//
	for ( i=0; i<MAX_CONFIGSTRINGS; i++)
	{
		if (i!=CS_SYSTEMINFO)
		{
			if (sv.configstrings[i] && strlen(sv.configstrings[i]))		// paranoia... <g>
			{
				iCount++;
			}
		}
	}

	saved_game.write_chunk<int32_t>(
		INT_ID('C', 'S', 'C', 'N'),
		iCount);

	// now write 'em...
	//
	for (i=0; i<MAX_CONFIGSTRINGS; i++)
	{
		if (i!=CS_SYSTEMINFO)
		{
			if (sv.configstrings[i]	&& strlen(sv.configstrings[i]))
			{
				saved_game.write_chunk<int32_t>(
					INT_ID('C', 'S', 'I', 'N'),
					i);

				saved_game.write_chunk(
					INT_ID('C', 'S', 'D', 'A'),
					::sv.configstrings[i],
					static_cast<int>(strlen(::sv.configstrings[i]) + 1));
			}
		}
	}
}

void SG_ReadServerConfigStrings( void )
{
	// trash the whole table...
	//
	for (int i=0; i<MAX_CONFIGSTRINGS; i++)
	{
		if (i!=CS_SYSTEMINFO)
		{
			if ( sv.configstrings[i] )
			{
				Z_Free( sv.configstrings[i] );
			}
			sv.configstrings[i] = CopyString("");
		}
	}

	// now read the replacement ones...
	//
	int iCount = 0;

	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance());

	saved_game.read_chunk<int32_t>(
		INT_ID('C', 'S', 'C', 'N'),
		iCount);

	Com_DPrintf( "Reading %d configstrings...\n",iCount);

	for (int i = 0; i<iCount; i++)
	{
		int iIndex = 0;
		const char *psName;

		saved_game.read_chunk<int32_t>(
			INT_ID('C', 'S', 'I', 'N'),
			iIndex);

		saved_game.read_chunk(
			INT_ID('C', 'S', 'D', 'A'));

		psName = reinterpret_cast<const char*>(
			saved_game.get_buffer_data());

		Com_DPrintf( "Cfg str %d = %s\n",iIndex, psName);

		//sv.configstrings[iIndex] = psName;
		SV_SetConfigstring(iIndex, psName);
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
	unsigned int timestamp = SG_UnixTimestamp (time (NULL));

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
//
// WHAT GAME WROTE THIS FILE, AND WHICH VERSION OF IT - SAV-13.
//
// Until this chunk existed there was nothing in a save that said either.  A
// retail Jedi Outcast save passed the only guard there was, because that guard
// is get_outcast_magic_value() and it still answers with RETAIL's own number;
// an Academy chunk has no magic at all, only a checksum of its own data, which
// a well-formed retail file satisfies.  So both engines would open somebody
// else's file and read it into structures that have moved - and upstream issue
// #709, "EvaluateFields(): variable-sized chunk 'GCLI' without handler!", is
// what that refusal looks like when nobody designed one.
//
// OUR OWN OLD SAVES ARE THE WORSE HALF OF THIS.  The layout changed twice on
// 7 September alone - the animation table stopped writing its unused tail, and
// level.clients stopped writing a heap address - and neither left a mark in the
// file.  A save from the morning build would have been read by the afternoon
// one in silence and wrongly, which is more dangerous than a foreign file
// because nothing about it looks foreign.
//
// So: our own magic, our own version, first chunk in the file, and a refusal
// that says which version it found and which it wanted.  AST-15 is what makes
// this cheap - we owe no compatibility to anybody, including to ourselves last
// week - and it is what makes it necessary, because a format nobody promises
// to keep is a format that WILL change again.
//
// BUMP DF3_SAVE_FORMAT_VERSION WHENEVER ANY sg_export CHANGES WHAT IT WRITES.
// tools/ci/check_saveformat.py enforces this now - it hashes every sg_export
// and sg_import body and every read_chunk and write_chunk line, and refuses a
// digest that moved under a version that did not. The note that used to stand
// here, saying nothing enforced it, was written before that check existed.
//
// Version 2, 14 September 2026: alertEvent_t gained onGround. Outcast had no
// such field; Academy did, and bringing the two games onto one alert record is
// ARC-03. A save written by version 1 is refused by name rather than misread.
//
// Version 3, the same day: Outcast's moveType moved off the NPC stat block and
// onto the client, where Academy has always kept it. Both structures are
// written to the save, so both layouts changed. ARC-42 - and the reason it was
// worth a second bump in one day is that fifteen pairs of files could not
// become one each while that field lived in two different places.
// Version 4, still the same day: the timer chunks changed shape. The pair of
// chunks Outcast wrote for every timer - TSLN with the length, TSNM with the
// bytes - became one, TMID, which is what Academy has always written, because
// the chunk format already records its own size and TSLN was the same fact
// written twice. The count stayed int32 rather than Academy's byte; the
// reasoning for both halves is at the top of src/game/common/game/G_Timer.cpp.
// ARC-50, and the owner left the choice to this side.
static const uint32_t DF3_SAVE_MAGIC = INT_ID('D', 'F', '3', 'S');
// Version 6, 15 September: Outcast's effect scheduler gained Academy's looped
// effects, so both games now write the FXLE and FXFN chunks - the array of
// SLoopedEffect and, beside it, the effect filename each slot needs in order to
// be re-registered after a load, because an effect's id is only good for the
// registration pass that handed it out. Academy wrote them already and Outcast
// did not, which meant the two games wrote different save layouts; they do not
// any more. Owner's decision of 15 September (ARC-60).
// Version 13, 15 September: Outcast's gentity_t carried ONE weapon model
// handle; Academy carries MAX_INHAND_WEAPONS of them, because a second sabre is
// a model in the off hand. ARC-86 needed the shared sabre loader to index that
// field, and a per-game branch around an index is exactly the kind of lock
// ARC-08 was spent removing, so Outcast's scalar became an array of two. The
// save grew four bytes per entity and Outcast never writes slot 1.
// Version 14, 15 September: Outcast's entityType_t gained ET_TERRAIN, which it
// will never use, so that ET_EVENTS - the BASE every free-standing event is
// written from, as ET_EVENTS + eventNum - is the same number in both games. It
// was 13 in Outcast and 14 in Academy. Every event in every Outcast save is one
// number out under the new build, which is precisely what this version exists
// to refuse. ARC-90.
// Version 15, 15 September: Outcast's entity_event_t gained the seven events
// Academy had and it did not, so that the two lists number the same. An event is
// stored as eType = ET_EVENTS + eventNum, so a name missing from the middle
// renumbers every event after it - the first gap was at position 22, which put
// 114 of Outcast's 136 events on different numbers. Same bargain as ET_TERRAIN
// one version earlier, seven times over. ARC-92.
// Version 16, 21 September: every entity carries voiceEndTime, the level.time
// its current voice line ends - the game's own answer to "is it talking", which
// used to be read off the mixer. A save now holds it so that a loaded scene is
// mid-sentence where the saved one was. DET-03.
static const uint32_t DF3_SAVE_FORMAT_VERSION = 16;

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

	if (version != DF3_SAVE_FORMAT_VERSION)
	{
		if (bComplain)
		{
			Com_Printf(S_COLOR_RED "%s is a DF3 saved game of format version "
				"%u, and this build reads version %u\n",
				psPathlessBaseName, version, DF3_SAVE_FORMAT_VERSION);
		}

		return false;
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

	bool is_succeed = true;

	// Read description
	//
	is_succeed = sgh.try_read_chunk(
		INT_ID('C', 'O', 'M', 'M'));

	if (is_succeed)
	{
		if (sComment)
		{
			if (sgh.get_buffer_size() == iSG_COMMENT_SIZE)
			{
				std::uninitialized_copy_n(
					static_cast<const char*>(sgh.get_buffer_data()),
					iSG_COMMENT_SIZE,
					sComment);
			}
			else
			{
				sComment[0] = '\0';
			}
		}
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

	if ( Com_IsOutcast() ) {
		// Read screenshot
		//

		if (is_succeed)
		{
			size_t iScreenShotLength;

			is_succeed = sgh.try_read_chunk<uint32_t>(
				INT_ID('S', 'H', 'L', 'N'),
				iScreenShotLength);
		}

		if (is_succeed)
		{
			is_succeed = sgh.try_read_chunk(
				INT_ID('S', 'H', 'O', 'T'));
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
			if (sMapName)
			{
				if (sgh.get_buffer_size() == iSG_MAPCMD_SIZE)
				{
					std::uninitialized_copy_n(
						static_cast<const char*>(sgh.get_buffer_data()),
						iSG_MAPCMD_SIZE,
						sMapName);
				}
				else
				{
					sMapName[0] = '\0';
				}
			}
		}
	}

	ret = tFileTime;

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
	char *psReturn = NULL;
	if (SG_GetSaveGameComment(psPathlessBaseName, NULL, sMapName))
	{
		psReturn = sMapName;
	}

	return psReturn;
}


// pass in qtrue to set as loading screen, else pass in pvDest to read it into there...
//
// Compiled in both games, and not because Jedi Academy uses it.
//
// The savegame screenshot is an Outcast feature: its menu shows a picture of
// the save you are about to load, Academy's does not. But SG_GetSaveImage is
// named by the UI import table, and a table whose shape depends on a define is
// what a single binary cannot have - so the entry exists in both and the
// function behind it exists in both. In Academy nothing calls it.
static bool SG_ReadScreenshot(
	bool set_as_loading_screen,
	void* screenshot_ptr)
{
	bool is_succeed = true;

	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance());

	// get JPG screenshot data length...
	//
	size_t screenshot_length = 0;

	is_succeed = saved_game.try_read_chunk<uint32_t>(
		INT_ID('S', 'H', 'L', 'N'),
		screenshot_length);

	//
	// alloc enough space plus extra 4K for sloppy JPG-decode reader to not do memory access violation...
	//
	byte* jpeg_data = nullptr;

	if (is_succeed)
	{
		jpeg_data = static_cast<byte*>(::Z_Malloc(
			static_cast<int>(screenshot_length + 4096),
			TAG_TEMP_WORKSPACE,
			qfalse));
	}

	//
	// now read the JPG data...
	//
	if (is_succeed)
	{
		is_succeed = saved_game.try_read_chunk(
			INT_ID('S', 'H', 'O', 'T'),
			jpeg_data,
			static_cast<int>(screenshot_length));
	}

	//
	// decompress JPG data...
	//
	byte* image = NULL;
	int width;
	int height;

	if (is_succeed)
	{
		::re.LoadJPGFromBuffer(
			jpeg_data,
			screenshot_length,
			&image,
			&width,
			&height);

		//
		// if the loaded image is the same size as the game is expecting, then copy it to supplied arg (if present)...
		//
		if (width == SG_SCR_WIDTH && height == SG_SCR_HEIGHT)
		{
			if (screenshot_ptr)
			{
				::memcpy(
					screenshot_ptr,
					image,
					SG_SCR_WIDTH * SG_SCR_HEIGHT * 4);
			}

			if (set_as_loading_screen)
			{
				::SCR_SetScreenshot(
					image,
					SG_SCR_WIDTH,
					SG_SCR_HEIGHT);
			}
		}
		else
		{
			is_succeed = false;
		}
	}

	if (jpeg_data)
	{
		::Z_Free(jpeg_data);
	}

	if (image)
	{
		// NOT Z_Free - LOAD-01. The decoder's output stopped being a zone block
		// when the decoders stopped touching the zone, which is what let them
		// move onto worker threads. Z_Free here reads a zone header off a
		// malloc block: the pointer is valid, the four bytes in front of it are
		// somebody else's, and the corruption surfaces in the next allocation.
		::re.FreeImagePixels(image);
	}

	return is_succeed;
}
// Gets the savegame screenshot
//
qboolean SG_GetSaveImage(
	const char* base_name,
	void* image_ptr)
{
	if (!base_name)
	{
		return qfalse;
	}

	df3::SavedGame& saved_game = df3::SavedGame::get_instance();

	if (!saved_game.open(base_name))
	{
		return qfalse;
	}

	df3::SavedGameHelper sgh(
		&saved_game);

	// The format marker first, as SG_GetSaveGameComment reads it: the chunks
	// are a sequence, and since the marker went in front of COMM (d90718e) this
	// reader asked for COMM first, found the marker, and every Outcast save
	// showed "this save has none" - smokejosave's red, which nothing else saw.
	bool is_succeed = SG_ReadFormatVersion(sgh, base_name, false);

	if (is_succeed)
	{
		is_succeed = sgh.try_read_chunk(
			INT_ID('C', 'O', 'M', 'M'));
	}

	if (is_succeed)
	{
		is_succeed = sgh.try_read_chunk(
			INT_ID('C', 'M', 'T', 'M'));
	}

	if (is_succeed)
	{
		is_succeed = SG_ReadScreenshot(
			false,
			image_ptr);
	}

	saved_game.close();

	return is_succeed ? qtrue : qfalse;
}


static void SG_WriteScreenshot(qboolean qbAutosave, const char *psMapName)
{
	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance());

	byte *pbRawScreenShot = NULL;
	byte *byBlank = NULL;
	byte *src, *dst;

	if( qbAutosave )
	{
		// try to read a levelshot (any valid TGA/JPG etc named the same as the map)...
		//
		int iWidth = SG_SCR_WIDTH;
		int iHeight= SG_SCR_HEIGHT;
		const size_t bySize = SG_SCR_WIDTH * SG_SCR_HEIGHT * 4;
		
		byBlank = new byte[bySize];
		pbRawScreenShot = SCR_TempRawImage_ReadFromFile(va("levelshots/%s.tga",psMapName), &iWidth, &iHeight, byBlank, qfalse);	// qfalse = vert flip

		// SaveJPGToBuffer expects a 3 component RGB image, so resample
		if (pbRawScreenShot)
		{
			for (int y = 0; y < iHeight; y++)
			{
				for (int x = 0; x < iWidth; x++)
				{
					src = pbRawScreenShot + 4 * (y * iWidth + x);
					dst = pbRawScreenShot + 3 * (y * iWidth + x);
					dst[0] = src[0];
					dst[1] = src[1];
					dst[2] = src[2];
				}
			}
		}
	}

	if (!pbRawScreenShot)
	{
		if (byBlank != NULL)
		{
			delete[] byBlank;
		}

		const size_t bySize = SG_SCR_WIDTH * SG_SCR_HEIGHT * 3;

		byBlank = new byte[bySize];
		pbRawScreenShot = SCR_GetScreenshot(0);
		
		// We can't just do the same resampling as with qbAutosave as we would alter the cached buffer
		// That might be used elsewhere and is expected to have RGBA data, like for drawing the level transition screenshot
		if (pbRawScreenShot)
		{
			for (int y = 0; y < SG_SCR_HEIGHT; y++)
			{
				for (int x = 0; x < SG_SCR_WIDTH; x++)
				{
					src = pbRawScreenShot + 4 * (y * SG_SCR_WIDTH + x);
					dst = byBlank + 3 * (y * SG_SCR_WIDTH + x);
					dst[0] = src[0];
					dst[1] = src[1];
					dst[2] = src[2];
				}
			}
			pbRawScreenShot = byBlank;
		}
	}

	size_t iJPGDataSize = 0;
	size_t bufSize = SG_SCR_WIDTH * SG_SCR_HEIGHT * 3;
	byte *pJPGData = (byte *)Z_Malloc( static_cast<int>(bufSize), TAG_TEMP_WORKSPACE, qfalse, 4 );

	iJPGDataSize = re.SaveJPGToBuffer(pJPGData, bufSize, JPEG_IMAGE_QUALITY, SG_SCR_WIDTH, SG_SCR_HEIGHT, pbRawScreenShot, 0, false );
	delete[] byBlank;

	saved_game.write_chunk<uint32_t>(
		INT_ID('S', 'H', 'L', 'N'),
		iJPGDataSize);

	saved_game.write_chunk(
		INT_ID('S', 'H', 'O', 'T'),
		pJPGData,
		static_cast<int>(iJPGDataSize));

	Z_Free(pJPGData);
	SCR_TempRawImage_CleanUp();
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
		if ( !sv_mapname || (sv_mapname->string != NULL && sv_mapname->string[0] == '_') )
		{
			return qfalse;	//		Com_Printf (S_COLOR_RED "Cannot save on holodeck or brig.\n");
		}

		// The last snapshot written, not the next one to be written. outgoingSequence
	// names the slot SV_BuildClientSnapshot is about to fill, so reading it gives
	// whatever was there PACKET_BACKUP frames ago - and for the first PACKET_BACKUP
	// frames of a level that is the zeroed slot the client was allocated with.
	// Health zero reads as dead, so saving in the first moments of a level was
	// refused with "can't savegame while dead" on a player at full health. The
	// check below this one, which asks the entity directly, is the one that was
	// doing the real work.
	if (svs.clients[0].frames[(svs.clients[0].netchan.outgoingSequence - 1) & PACKET_MASK].ps.stats[STAT_HEALTH] <= 0)
		{
			return qfalse;	//		Com_Printf (S_COLOR_RED "\nCan't savegame while dead!\n");
		}
	}
	if (!ge)
		return inCamera;	// only happens when called to test if inCamera

	return ge->GameAllowedToSaveHere();
}

qboolean SG_WriteSavegame(const char *psPathlessBaseName, qboolean qbAutosave)
{
	if (!qbAutosave && !SG_GameAllowedToSaveHere(qfalse))	//full check
		return qfalse;	// this prevents people saving via quick-save now during cinematics

	int iPrevTestSave = sv_testsave->integer;
	sv_testsave->integer = 0;

	// Write out server data...
	//
	const char *psServerInfo = sv.configstrings[CS_SERVERINFO];
	const char *psMapName    = Info_ValueForKey( psServerInfo, "mapname" );
//JLF
	if ( !strcmp( Com_IsOutcast() ? "quik" : "quick", psPathlessBaseName ) )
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
	if ( Com_IsOutcast() ) {
		SG_WriteScreenshot(qbAutosave, sMapCmd);
	}

	sgh.write_chunk(
		INT_ID('M', 'P', 'C', 'M'),
		sMapCmd);

	SG_WriteCvars();

	WriteGame (qbAutosave);

	// Write out all the level data...
	//
	if (!qbAutosave)
	{
		sgh.write_chunk<int32_t>(
			INT_ID('T', 'I', 'M', 'E'),
			::sv.time);

		sgh.write_chunk<int32_t>(
			INT_ID('T', 'I', 'M', 'R'),
			::sv.timeResidual);

		CM_WritePortalState();
		SG_WriteServerConfigStrings();
	}
	ge->WriteLevel(qbAutosave);	// always done now, but ent saver only does player if auto

	bool is_write_failed = saved_game.is_failed();

	saved_game.close();

	if (is_write_failed)
	{
		Com_Printf ("%s", GetString_FailedToOpenSaveGame("current",qfalse));//S_COLOR_RED "Failed to write savegame!\n");
		SG_WipeSavegame( "current" );
		sv_testsave->integer = iPrevTestSave;
		return qfalse;
	}

	df3::SavedGame::rename(
		"current",
		psPathlessBaseName);

	sv_testsave->integer = iPrevTestSave;
	return qtrue;
}

qboolean SG_ReadSavegame(
	const char* psPathlessBaseName)
{
	char sComment[iSG_COMMENT_SIZE];
	char sMapCmd[iSG_MAPCMD_SIZE];

	if ( Com_IsOutcast() ) {
		Cvar_Set(
			"cg_missionstatusscreen",
			"0");
	}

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

	// this check isn't really necessary, but it reminds me that these two strings may actually be the same physical one.
	//
	if (psPathlessBaseName != sLastSaveFileLoaded)
	{
		::Q_strncpyz(
			::sLastSaveFileLoaded,
			psPathlessBaseName,
			sizeof(sLastSaveFileLoaded));
	}

	if (!SG_ReadFormatVersion(sgh, psPathlessBaseName, true))
	{
		return qfalse;
	}

	// Read in all the server data...
	//
	sgh.read_chunk(
		INT_ID('C', 'O', 'M', 'M'),
		sComment);

	::Com_DPrintf(
		"Reading: %s\n",
		sComment);

	sgh.read_chunk(
		INT_ID('C', 'M', 'T', 'M'));

	if ( Com_IsOutcast() ) {
		::SG_ReadScreenshot(
			true,
			nullptr);
	}

	sgh.read_chunk(
		INT_ID('M', 'P', 'C', 'M'),
		sMapCmd);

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
		sgh.read_chunk<int32_t>(
			INT_ID('T', 'I', 'M', 'E'),
			::sv.time);

		sgh.read_chunk<int32_t>(
			INT_ID('T', 'I', 'M', 'R'),
			::sv.timeResidual);

		::CM_ReadPortalState();
		::SG_ReadServerConfigStrings();
	}

	// always done now, but ent reader only does player if auto
	::ge->ReadLevel(
		qbAutosave,
		qbLoadTransition);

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
