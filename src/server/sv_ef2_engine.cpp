/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Direct engine server integration over ef2_sv::Ef2Server (FGAME-02).
// Connects DF3's Com_Frame / LocalLink / console commands directly to
// Star Trek: Elite Force II's 64-bit single-player fgame library.

#include "core/q_shared.h"
#include "core/qcommon.h"
#include "core/local_link.h"
#include "core/df_paths.h"
#include "core/dfscript.h"
#include "core/game_desc.h"
#include "core/level_state.h"
#include "render/common/tr_public.h"
#include "src/server/ef2_server.h"
#include "src/server/ef2_diag.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

extern void CL_MapLoading( void );
extern void CL_Disconnect( void );
extern void S_SetMusicLevelName( const char *mapname );
extern refexport_t re;

cvar_t *sv_mapname = nullptr;

namespace
{

namespace fs = std::filesystem;

cvar_t *sv_fps = nullptr;
cvar_t *sv_serverid = nullptr;
cvar_t *sv_killserver = nullptr;
cvar_t *sv_mapChecksum = nullptr;
cvar_t *sv_spawntarget = nullptr;
cvar_t *sv_cheats = nullptr;
cvar_t *ef_diag = nullptr;

ef2_sv::Ef2Server gEf2Server;
bool gSvInitialized = false;
bool gClientConnected = false;
bool gGamestateSent = false;
int gServerId = 0;
int gServerCmdSeq = 0;
int gLastClientCmdNum = 0;
int gSnapshotMsgNum = 0;
int64_t gAccumUsec = 0;

// Latest player input sampled from LocalLink UserMove packets.
signed char gFwdMove = 0;
signed char gRightMove = 0;
signed char gUpMove = 0;
int gButtons = 0;
int gPulseButtons = 0;
float gViewPitchDeg = 0.0f;
float gViewYawDeg = 0.0f;

// Translate standard DF3 / Elite Force client commands to native EF2 fgame commands.
bool DispatchEf2PlayerCommand( const std::string &rawLine )
{
	// Split first token (lowercase) and optional argument.
	size_t i = 0;
	while ( i < rawLine.size() && std::isspace( (unsigned char)rawLine[i] ) ) ++i;
	size_t s = i;
	while ( i < rawLine.size() && !std::isspace( (unsigned char)rawLine[i] ) ) ++i;
	if ( s == i )
		return false;
	std::string verb = rawLine.substr( s, i - s );
	for ( char &c : verb )
		c = (char)std::tolower( (unsigned char)c );
	while ( i < rawLine.size() && std::isspace( (unsigned char)rawLine[i] ) ) ++i;
	const std::string arg = rawLine.substr( i );

	if ( verb == "weapnext" )
		return gEf2Server.ConsoleCommand( "invnext" );
	if ( verb == "weapprev" )
		return gEf2Server.ConsoleCommand( "invprev" );
	if ( verb == "tricorder" )
		return gEf2Server.ConsoleCommand( "use Tricorder" );
	if ( verb == "reload" )
	{
		gPulseButtons |= ( 1 << 2 ); // BUTTON_RELOAD
		return true;
	}
	if ( verb == "holster" )
	{
		gPulseButtons |= ( 1 << 4 ); // BUTTON_HOLSTERWEAPON
		return true;
	}
	if ( verb == "weapon" || verb == "warpinv" )
	{
		const int slot = std::atoi( arg.c_str() );
		static const char *const kSlotWeapons[11] = {
			"AttrexianRifle",    // 0
			"Phaser",            // 1
			"Tricorder",         // 2
			"CompressionRifle",  // 3
			"I-Mod",             // 4
			"FieldAssaultRifle", // 5
			"SniperRifle",       // 6
			"TetryonGatlingGun", // 7
			"PhotonBurst",       // 8
			"RomulanRadGun",     // 9
			"GrenadeLauncher"    // 10
		};
		if ( slot >= 0 && slot <= 10 )
		{
			if ( slot == 1 )
			{
				if ( gEf2Server.ConsoleCommand( "use Phaser-STX" ) )
					return true;
			}
			return gEf2Server.ConsoleCommand( std::string( "use " ) + kSlotWeapons[slot] );
		}
		return false;
	}
	return gEf2Server.ConsoleCommand( rawLine );
}

std::string gSaveComment;

std::string ResolveEf2DataDir()
{
	char dataRoot[1024] = {};
	const char *explicitData = Cvar_VariableString( "fs_datapath" );
	const char *envData = std::getenv( "DF3_DATA" );
	const char *basePath = Cvar_VariableString( "fs_basepath" );
	if ( !DF3_DataRootFor( explicitData, envData, basePath, dataRoot, sizeof( dataRoot ) ) )
		Q_strncpyz( dataRoot, "data", sizeof( dataRoot ) );

	const char *gameId = Cvar_VariableString( "com_game" );
	if ( !gameId || !*gameId )
		gameId = "ef2";

	std::error_code ec;
	fs::path candidate = fs::path( dataRoot ) / gameId;
	if ( fs::is_directory( candidate, ec ) )
		return candidate.string();

	// Fallback: check fs_datapath directly if caller pointed straight at data/ef2.
	if ( explicitData && *explicitData && fs::is_directory( fs::path( explicitData ), ec ) )
		return std::string( explicitData );

	return candidate.string();
}

std::string ResolveEf2SaveDir()
{
	const char *homePath = Cvar_VariableString( "fs_homepath" );
	if ( homePath && *homePath )
		return ( fs::path( homePath ) / "saves" ).string();
	return ( fs::path( ResolveEf2DataDir() ) / "saves" ).string();
}

void SendGamestateToClient()
{
	const auto st = gEf2Server.GetStats();

	df3SvToClMsg_t msg;
	msg.kind = df3SvToClKind::Gamestate;
	msg.gamestate.serverCommandSequence = gServerCmdSeq;

	char sysInfo[MAX_INFO_STRING] = {};
	Info_SetValueForKey( sysInfo, "sv_serverid", va( "%i", gServerId ) );
	Info_SetValueForKey( sysInfo, "devMode", va( "%i", Cvar_VariableIntegerValue( "devMode" ) ) );
	msg.gamestate.levelState.systemInfo = sysInfo;

	char srvInfo[MAX_INFO_STRING] = {};
	Info_SetValueForKey( srvInfo, "mapname", st.mapName.c_str() );
	Info_SetValueForKey( srvInfo, "sv_maxclients", "1" );
	msg.gamestate.levelState.serverInfo = srvInfo;

	LocalLink_SendToClient( std::move( msg ) );
	gGamestateSent = true;
}

void SendSnapshotToClient()
{
	const auto st = gEf2Server.GetStats();
	ef2_sv::PlayerSnapshot ps;
	gEf2Server.GetPlayerSnapshot( ps );

	df3SvToClMsg_t msg;
	msg.kind = df3SvToClKind::Snapshot;
	msg.snapshot.reliableAcknowledge = gLastClientCmdNum;
	msg.snapshot.serverTime = (int64_t)st.levelTimeMs * 1000LL;
	msg.snapshot.messageNum = ++gSnapshotMsgNum;
	msg.snapshot.cmdNum = gLastClientCmdNum;
	msg.snapshot.snapFlags = 0;
	std::memset( msg.snapshot.areamask, 0xFF, sizeof( msg.snapshot.areamask ) );

	if ( ps.valid )
	{
		VectorCopy( ps.origin, msg.snapshot.ps.origin );
		VectorCopy( ps.velocity, msg.snapshot.ps.velocity );
		VectorCopy( ps.viewangles, msg.snapshot.ps.viewangles );
		msg.snapshot.ps.viewheight = (int)ps.viewheight;
		msg.snapshot.ps.stats[0] = ps.health;
		msg.snapshot.ps.stats[2] = ps.armor;
	}

	LocalLink_SendToClient( std::move( msg ) );
}

// GEO-02: Resolve standalone retail part names to their stitched world via campaign.dfscript
// on normal campaign map transitions (devmap keeps the exact requested map for debugging).
void ResolveStitchedCampaignMap( const std::string &dataDir, std::string &mapClean, std::string &spawnSpot )
{
	std::string low = mapClean;
	for ( char &c : low )
		c = ( c == '\\' ) ? '/' : (char)std::tolower( (unsigned char)c );
	if ( low.rfind( "maps/", 0 ) == 0 ) low.erase( 0, 5 );
	if ( low.size() > 4 && ( low.substr( low.size() - 4 ) == ".bsp" || low.substr( low.size() - 4 ) == ".dfw" ) )
		low.erase( low.size() - 4 );

	const fs::path campPath = fs::path( dataDir ) / "campaign.dfscript";
	FILE *f = std::fopen( campPath.string().c_str(), "rb" );
	if ( !f )
		return;
	std::fseek( f, 0, SEEK_END );
	const long sz = std::ftell( f );
	std::fseek( f, 0, SEEK_SET );
	if ( sz <= 0 || sz > 256 * 1024 )
	{
		std::fclose( f );
		return;
	}
	std::string text( (size_t)sz, '\0' );
	if ( std::fread( text.data(), 1, (size_t)sz, f ) != (size_t)sz )
	{
		std::fclose( f );
		return;
	}
	std::fclose( f );

	dfscript::File doc;
	std::string err;
	if ( !dfscript::Parse( text.data(), text.size(), campPath.string(), doc, err ) )
		return;
	const dfscript::Node *camp = nullptr;
	for ( const auto &sec : doc.sections )
	{
		if ( sec.bBlock && sec.name == "campaign" )
		{
			camp = &sec;
			break;
		}
	}
	const dfscript::Node *eps = camp ? camp->Kid( "episodes" ) : nullptr;
	if ( !eps || !eps->bBlock )
		return;

	std::error_code ec;
	for ( const auto &ep : eps->kids )
	{
		if ( !ep.bBlock )
			continue;
		const dfscript::Node *mapNode = ep.Kid( "map" );
		const dfscript::Node *partsNode = ep.Kid( "parts" );
		if ( !mapNode || mapNode->items.empty() || !partsNode || partsNode->items.empty() )
			continue;
		const std::string &targetWorld = mapNode->items[0].text;
		if ( !fs::is_regular_file( fs::path( dataDir ) / "level" / ( targetWorld + ".dfw" ), ec ) )
			continue;
		for ( size_t idx = 0; idx < partsNode->items.size(); ++idx )
		{
			std::string tokLow = partsNode->items[idx].text;
			for ( char &c : tokLow )
				c = ( c == '\\' ) ? '/' : (char)std::tolower( (unsigned char)c );
			if ( tokLow == low )
			{
				mapClean = targetWorld;
				if ( spawnSpot.empty() && idx > 0 )
					spawnSpot = "s" + std::to_string( idx ) + "_spawn";
				return;
			}
		}
	}
}

bool SpawnEf2Map( const char *rawMap, bool enableCheats )
{
	if ( !rawMap || !*rawMap )
	{
		Com_Printf( "Usage: map <mapname>\n" );
		return false;
	}
	if ( std::strchr( rawMap, '\\' ) )
	{
		Com_Printf( "Can't have mapnames with a \\\n" );
		return false;
	}

	const std::string dataDir = ResolveEf2DataDir();
	const std::string saveDir = ResolveEf2SaveDir();
	// Support EF2 trigger_changelevel syntax: "mapname$spawnspot".
	std::string mapClean = rawMap;
	std::string spawnSpot;
	if ( const size_t dollar = mapClean.find( '$' ); dollar != std::string::npos )
	{
		spawnSpot = mapClean.substr( dollar + 1 );
		mapClean.resize( dollar );
	}
	if ( !enableCheats )
	{
		// GEO-03: Season 1 finale (Endgame: The Borg Sphere) hands off cleanly to Season 2 (Starfleet Academy).
		if ( Q_stricmp( Cvar_VariableString( "com_game" ), "ef1" ) == 0 &&
			 ( Q_stricmp( mapClean.c_str(), "m2l0-sfa" ) == 0 || Q_stricmp( mapClean.c_str(), "s02e01_sfa" ) == 0 ) )
		{
			Com_Printf( "Season 1 finale complete -- switching to Season 2 (USS Enterprise-E)...\n" );
			Cbuf_ExecuteText( EXEC_INSERT, "game ef2\nmap s02e01_sfa\n" );
			return true;
		}
		ResolveStitchedCampaignMap( dataDir, mapClean, spawnSpot );
	}
	const fs::path dfwPath = fs::path( dataDir ) / "level" / ( mapClean + ".dfw" );
	std::error_code ec;
	if ( !fs::is_regular_file( dfwPath, ec ) )
	{
		Com_Printf( "Can't find map level/%s.dfw in %s\n", mapClean.c_str(), dataDir.c_str() );
		return false;
	}

	Cvar_SetValue( "cl_paused", 0 );
	Cvar_Set( "timescale", "1" );
	Cvar_Set( "devMode", enableCheats ? "1" : "0" );
	Cvar_Set( "spawntarget", spawnSpot.c_str() );

	if ( re.RegisterMedia_LevelLoadBegin )
		re.RegisterMedia_LevelLoadBegin( mapClean.c_str(), eForceReload_NOTHING, qtrue );

	// Clean up client/hunk state before loading next EF2 level (reuse initialized
	// fgame across map transitions via ge->Cleanup instead of Shutdown+Init).
	ef2_sv::SetActiveServer( nullptr );
	LocalLink_Clear();

	Com_Printf( "------ EF2 Server Initialization ------\n" );
	Com_Printf( "Map: %s (data: %s)\n", mapClean.c_str(), dataDir.c_str() );

	CL_MapLoading();
	Hunk_Clear();

	if ( re.SVModelInit )
		re.SVModelInit();
	S_SetMusicLevelName( mapClean.c_str() );

	gEf2Server.SetLogCallback( []( int level, const std::string &line ) {
		if ( level <= 1 )
			Com_Printf( "%s", line.c_str() );
		else if ( Cvar_VariableIntegerValue( "developer" ) )
			Com_DPrintf( "%s", line.c_str() );
	} );

	std::string err;
	if ( gEf2Server.IsInitialized() && gEf2Server.DataDir() != dataDir )
		gEf2Server.Shutdown();
	if ( !gEf2Server.IsInitialized() )
	{
		if ( !gEf2Server.Init( dataDir, saveDir, err ) )
		{
			Com_Printf( S_COLOR_RED "Ef2Server::Init failed: %s\n", err.c_str() );
			Cvar_Set( "sv_running", "0" );
			return false;
		}
	}
	if ( enableCheats )
		gEf2Server.SetCvar( "cheats", "1" );
	gEf2Server.SetCvar( "spawntarget", spawnSpot );

	ef2_diag::SetEnabled( ef_diag && ef_diag->integer != 0 );
	const std::string loadArg = spawnSpot.empty() ? mapClean : ( mapClean + "$" + spawnSpot );
	if ( !gEf2Server.LoadMap( loadArg, err ) )
	{
		Com_Printf( S_COLOR_RED "Ef2Server::LoadMap(%s) failed: %s\n", mapClean.c_str(), err.c_str() );
		gEf2Server.Shutdown();
		Cvar_Set( "sv_running", "0" );
		return false;
	}

	ef2_sv::SetActiveServer( &gEf2Server );
	const bool wasConnected = gClientConnected;
	gSvInitialized = true;
	gClientConnected = wasConnected;
	gGamestateSent = false;
	gServerCmdSeq = 0;
	gLastClientCmdNum = 0;
	gSnapshotMsgNum = 0;
	gAccumUsec = 0;
	gFwdMove = 0;
	gRightMove = 0;
	gUpMove = 0;
	gButtons = 0;

	gServerId = (int)( com_frameTime / 1000LL );
	if ( gServerId == 0 )
		gServerId = 1;
	Cvar_Set( "sv_running", "1" );
	Cvar_Set( "mapname", mapClean.c_str() );
	Cvar_Set( "sv_serverid", va( "%i", gServerId ) );
	Cvar_Set( "nextmap", va( "map %s", mapClean.c_str() ) );

	// Settle 2 ticks so initial Morpheus script spawns complete before first render.
	for ( int i = 0; i < 2; ++i )
		gEf2Server.RunFrame( 50, 0, 0, 0, 0.0f, 0.0f, 0 );

	// If the local client stayed in CA_CONNECTED across CL_MapLoading(), push the
	// new map's gamestate and initial snapshot immediately so cgame reloads the world.
	if ( gClientConnected )
	{
		SendGamestateToClient();
		SendSnapshotToClient();
	}

	const auto st = gEf2Server.GetStats();
	Com_Printf( "EF2 map '%s' live: activeEnts=%d models=%d\n",
				mapClean.c_str(), st.activeEntities, st.registeredModels );
	return true;
}

void SV_Map_f()
{
	SpawnEf2Map( Cmd_Argv( 1 ), false );
}

void SV_DevMap_f()
{
	SpawnEf2Map( Cmd_Argv( 1 ), true );
}

void SV_KillServer_f()
{
	SV_Shutdown( "Server was killed.\n" );
}

void SV_Status_f()
{
	if ( !gEf2Server.IsMapLoaded() )
	{
		Com_Printf( "EF2 server is not running.\n" );
		return;
	}
	const auto st = gEf2Server.GetStats();
	Com_Printf( "map: %s  time: %dms  frames: %d  ents: %d/%d  models: %d  traces: %d  nav: %d/%d\n",
				st.mapName.c_str(), st.levelTimeMs, st.frameCount,
				st.activeEntities, st.numEntities, st.registeredModels,
				st.traceCount, st.navHits, st.navQueries );
}

void SV_Save_f()
{
	if ( !gEf2Server.IsMapLoaded() )
	{
		Com_Printf( "Cannot save: no EF2 map running.\n" );
		return;
	}
	const char *slot = ( Cmd_Argc() > 1 && Cmd_Argv( 1 )[0] ) ? Cmd_Argv( 1 ) : "quick";
	std::string err;
	if ( gEf2Server.WriteLevelSave( std::string( "saves/" ) + slot + ".sav", err ) )
	{
		const fs::path metaPath = fs::path( ResolveEf2SaveDir() ) / "saves" / ( std::string( slot ) + ".map" );
		if ( FILE *mf = std::fopen( metaPath.string().c_str(), "wb" ) )
		{
			const std::string mn = gEf2Server.GetStats().mapName;
			std::fwrite( mn.data(), 1, mn.size(), mf );
			std::fclose( mf );
		}
		Com_Printf( "Saved EF2 game to saves/%s.sav (map=%s)\n", slot, gEf2Server.GetStats().mapName.c_str() );
	}
	else
		Com_Printf( S_COLOR_RED "Save failed: %s\n", err.c_str() );
}

void SV_EfDiagDump_f()
{
	ef2_diag::SetEnabled( ef_diag && ef_diag->integer != 0 );
	const std::string json = ef2_diag::FormatJson();
	std::fwrite( "EF_DIAG_JSON: ", 1, 14, stdout );
	std::fwrite( json.data(), 1, json.size(), stdout );
	std::fputc( '\n', stdout );
	std::fflush( stdout );
}

void SV_Load_f()
{
	const char *slot = ( Cmd_Argc() > 1 && Cmd_Argv( 1 )[0] ) ? Cmd_Argv( 1 ) : "quick";
	const fs::path metaPath = fs::path( ResolveEf2SaveDir() ) / "saves" / ( std::string( slot ) + ".map" );
	std::string savedMap;
	if ( FILE *mf = std::fopen( metaPath.string().c_str(), "rb" ) )
	{
		char buf[128] = {};
		const size_t n = std::fread( buf, 1, sizeof( buf ) - 1, mf );
		std::fclose( mf );
		savedMap.assign( buf, n );
		while ( !savedMap.empty() && ( savedMap.back() == '\r' || savedMap.back() == '\n' ) )
			savedMap.pop_back();
	}
	if ( !savedMap.empty() && ( !gEf2Server.IsMapLoaded() || gEf2Server.GetStats().mapName != savedMap ) )
	{
		if ( !SpawnEf2Map( savedMap.c_str(), false ) )
			return;
	}
	if ( !gEf2Server.IsMapLoaded() )
	{
		Com_Printf( "Cannot load: load a map first or use map <name>.\n" );
		return;
	}
	std::string err;
	if ( gEf2Server.ReadLevelSave( std::string( "saves/" ) + slot + ".sav", err ) )
		Com_Printf( "Loaded EF2 game from saves/%s.sav\n", slot );
	else
		Com_Printf( S_COLOR_RED "Load failed: %s\n", err.c_str() );
}

} // namespace

// ---------------------------------------------------------------------------
// Engine-facing server entry points (declared in src/core/qcommon.h)

void SV_Init( void )
{
	Cvar_Get( "protocol", va( "%i", PROTOCOL_VERSION ), CVAR_ROM );
	sv_mapname = Cvar_Get( "mapname", "nomap", CVAR_ROM );
	Cvar_Get( "devMode", "0", 0 );
	sv_serverid = Cvar_Get( "sv_serverid", "0", CVAR_ROM );
	sv_fps = Cvar_Get( "sv_fps", "20", CVAR_TEMP );
	Cvar_CheckRange( sv_fps, 1, 1000, qtrue );
	Cvar_Get( "nextmap", "", CVAR_TEMP );
	sv_spawntarget = Cvar_Get( "spawntarget", "", 0 );
	sv_killserver = Cvar_Get( "sv_killserver", "0", 0 );
	sv_mapChecksum = Cvar_Get( "sv_mapChecksum", "", CVAR_ROM );
	sv_cheats = Cvar_Get( "sv_cheats", "0", 0 );
	ef_diag = Cvar_Get( "ef_diag", "0", 0 );

	Cmd_AddCommand( "ef_diag_dump", SV_EfDiagDump_f );

	Cmd_AddCommand( "map", SV_Map_f );
	Cmd_AddCommand( "spmap", SV_Map_f );
	Cmd_AddCommand( "gamemap", SV_Map_f );
	Cmd_AddCommand( "changelevel", SV_Map_f );
	Cmd_AddCommand( "devmap", SV_DevMap_f );
	Cmd_AddCommand( "spdevmap", SV_DevMap_f );
	Cmd_AddCommand( "maptransition", SV_Map_f );
	Cmd_AddCommand( "killserver", SV_KillServer_f );
	Cmd_AddCommand( "status", SV_Status_f );
	Cmd_AddCommand( "save", SV_Save_f );
	Cmd_AddCommand( "load", SV_Load_f );
}

void SV_Shutdown( const char *finalmsg )
{
	if ( !gSvInitialized && ( !com_sv_running || !com_sv_running->integer ) )
		return;

	if ( gClientConnected && !com_errorEntered )
	{
		if ( finalmsg && *finalmsg )
		{
			df3SvToClMsg_t pmsg;
			pmsg.kind = df3SvToClKind::Print;
			pmsg.text = finalmsg;
			LocalLink_SendToClient( std::move( pmsg ) );
		}
		df3SvToClMsg_t dmsg;
		dmsg.kind = df3SvToClKind::Disconnect;
		LocalLink_SendToClient( std::move( dmsg ) );
	}

	ef2_sv::SetActiveServer( nullptr );
	gEf2Server.UnloadMap();
	gSvInitialized = false;
	gClientConnected = false;
	gGamestateSent = false;
	Cvar_Set( "sv_running", "0" );
}

void SV_ProcessLocalMessage( const df3ClToSvMsg_t &msg )
{
	if ( !gEf2Server.IsMapLoaded() )
		return;

	switch ( msg.kind )
	{
	case df3ClToSvKind::Connect:
	{
		gClientConnected = true;
		df3SvToClMsg_t resp;
		resp.kind = df3SvToClKind::ConnectResponse;
		LocalLink_SendToClient( std::move( resp ) );
		SendGamestateToClient();
		SendSnapshotToClient();
		return;
	}

	case df3ClToSvKind::ClientCommand:
	{
		const std::string &cmd = msg.clientCommand.text;
		if ( cmd == "disconnect" )
		{
			SV_Shutdown( "Client disconnected.\n" );
			return;
		}
		if ( !cmd.empty() )
			DispatchEf2PlayerCommand( cmd );
		return;
	}

	case df3ClToSvKind::UserMove:
	{
		const auto &um = msg.userMove;
		gLastClientCmdNum = um.cmdNum;
		if ( um.cmdCount > 0 )
		{
			const usercmd_t &cmd = um.cmds[um.cmdCount - 1];
			gFwdMove = cmd.forwardmove;
			gRightMove = cmd.rightmove;
			gUpMove = cmd.upmove;
			// Translate DF3 usercmd button bits to EF2 fgame BUTTON_* bit positions.
			// In EF2 player.cpp FIRE_MODE1 (primary) is BUTTON_ATTACKLEFT (1<<1) and
			// FIRE_MODE2 (alternate) is BUTTON_ATTACKRIGHT (1<<0).
			int ef2Buttons = 0;
			if ( cmd.buttons & BUTTON_ATTACK )      ef2Buttons |= ( 1 << 1 ); // BUTTON_ATTACKLEFT (primary)
			if ( cmd.buttons & BUTTON_ALT_ATTACK )  ef2Buttons |= ( 1 << 0 ); // BUTTON_ATTACKRIGHT (alt)
			if ( cmd.buttons & BUTTON_USE_FORCE )   ef2Buttons |= ( 1 << 2 ); // BUTTON_RELOAD
			if ( cmd.buttons & BUTTON_SPRINT )      ef2Buttons |= ( 1 << 3 ); // BUTTON_RUN
			if ( cmd.buttons & BUTTON_FORCEGRIP )   ef2Buttons |= ( 1 << 4 ); // BUTTON_HOLSTERWEAPON
			if ( cmd.buttons & BUTTON_USE )         ef2Buttons |= ( 1 << 5 ); // BUTTON_USE
			gButtons = ef2Buttons;
			gViewPitchDeg = SHORT2ANGLE( cmd.angles[PITCH] );
			gViewYawDeg = SHORT2ANGLE( cmd.angles[YAW] );
		}
		if ( !gGamestateSent )
			SendGamestateToClient();
		return;
	}
	}
}

void SV_Frame( int64_t usec )
{
	if ( sv_killserver && sv_killserver->integer )
	{
		SV_Shutdown( "Server was killed.\n" );
		Cvar_Set( "sv_killserver", "0" );
		return;
	}

	if ( !com_sv_running || !com_sv_running->integer || !gEf2Server.IsMapLoaded() )
		return;

	if ( sv_paused && sv_paused->integer )
		return;

	const int fps = ( sv_fps && sv_fps->integer > 0 ) ? sv_fps->integer : 20;
	const int tickMs = std::clamp( 1000 / fps, 5, 100 );
	const int64_t tickUsec = (int64_t)tickMs * 1000LL;

	gAccumUsec += usec;
	// Clamp spiral-of-death on hitches to at most 4 ticks per engine frame.
	if ( gAccumUsec > tickUsec * 4 )
		gAccumUsec = tickUsec * 4;

	bool stepped = false;
	while ( gAccumUsec >= tickUsec )
	{
		gAccumUsec -= tickUsec;
		const int stepButtons = gButtons | gPulseButtons;
		gPulseButtons = 0;
		if ( !gEf2Server.RunFrame( tickMs, gFwdMove, gRightMove, stepButtons, gViewPitchDeg, gViewYawDeg, gUpMove ) )
		{
			const auto st = gEf2Server.GetStats();
			Com_Printf( S_COLOR_RED "EF2 RunFrame error: %s\n", st.lastError.c_str() );
			SV_Shutdown( "EF2 simulation error.\n" );
			return;
		}
		stepped = true;
	}

	if ( stepped )
	{
		float reqTimeScale = 1.0f;
		if ( gEf2Server.ConsumeTimeScale( reqTimeScale ) )
			Cvar_SetValue( "timescale", reqTimeScale );
		std::vector<std::string> pendingConsole;
		gEf2Server.DrainConsoleCommands( pendingConsole );
		for ( const auto &c : pendingConsole )
		{
			if ( !c.empty() )
			{
				Cbuf_AddText( c.c_str() );
				if ( c.back() != '\n' )
					Cbuf_AddText( "\n" );
			}
		}
		if ( gClientConnected )
		{
			std::vector<std::string> cmds;
			gEf2Server.DrainServerCommands( cmds );
			for ( const auto &c : cmds )
			{
				df3SvToClMsg_t smsg;
				smsg.kind = df3SvToClKind::ServerCommand;
				smsg.serverCommand.seq = ++gServerCmdSeq;
				smsg.serverCommand.text = c;
				LocalLink_SendToClient( std::move( smsg ) );
			}
			SendSnapshotToClient();
		}
	}
}

qboolean SV_GameCommand( void )
{
	if ( !gEf2Server.IsMapLoaded() )
		return qfalse;
	const char *cmd = Cmd_Argv( 0 );
	if ( !cmd || !*cmd )
		return qfalse;
	std::string line = cmd;
	const char *args = Cmd_Args();
	if ( args && *args )
	{
		line += ' ';
		line += args;
	}
	return DispatchEf2PlayerCommand( line ) ? qtrue : qfalse;
}

qboolean SV_GetHotReloadViewpos( char *mapName, int mapNameSize, int *serverId, vec3_t origin, vec3_t angles )
{
	if ( !gEf2Server.IsMapLoaded() )
		return qfalse;
	const auto st = gEf2Server.GetStats();
	if ( mapName && mapNameSize > 0 )
		Q_strncpyz( mapName, st.mapName.c_str(), mapNameSize );
	if ( serverId )
		*serverId = gServerId;
	ef2_sv::PlayerSnapshot ps;
	if ( gEf2Server.GetPlayerSnapshot( ps ) && ps.valid )
	{
		if ( origin )
			VectorCopy( ps.origin, origin );
		if ( angles )
			VectorCopy( ps.viewangles, angles );
	}
	return qtrue;
}

// ---------------------------------------------------------------------------
// Minimal savegame metadata hooks expected by client / RmlUi screens

void SG_Shutdown() {}

void SG_WipeSavegame( const char *name )
{
	if ( !name || !*name )
		return;
	std::error_code ec;
	fs::remove( fs::path( ResolveEf2SaveDir() ) / ( std::string( name ) + ".sav" ), ec );
}

qboolean SG_GameAllowedToSaveHere( qboolean /*inCamera*/ )
{
	return gEf2Server.IsMapLoaded() ? qtrue : qfalse;
}

int SG_GetSaveGameComment( const char *psPathlessBaseName, char *sComment, char *sMapName )
{
	if ( !psPathlessBaseName || !*psPathlessBaseName )
		return 0;
	std::error_code ec;
	const fs::path p = fs::path( ResolveEf2SaveDir() ) / ( std::string( psPathlessBaseName ) + ".sav" );
	if ( !fs::is_regular_file( p, ec ) )
		return 0;
	if ( sComment )
		Q_strncpyz( sComment, psPathlessBaseName, 64 );
	if ( sMapName )
		Q_strncpyz( sMapName, sv_mapname ? sv_mapname->string : "", MAX_QPATH );
	return 1;
}

void SG_StoreSaveGameComment( const char *sComment )
{
	gSaveComment = sComment ? sComment : "";
}

// Legacy client/ragdoll hooks kept inert per SCOPE.md (no gameplay ragdoll physics).
namespace df3::physics { class PhysicsWorld; }
qboolean gbAlreadyDoingLoad = qfalse;
void DF3_Physics_SetMap( const char * /*mapName*/, bool /*forceReload*/ ) {}
df3::physics::PhysicsWorld *DF3_Physics_EnsureReady() { return nullptr; }
void DF3_Physics_Shutdown() {}
