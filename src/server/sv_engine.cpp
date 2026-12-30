/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Direct engine server integration over hz_sv::HazardServer (FGAME-02).
// Connects DF3's Com_Frame / LocalLink / console commands directly to
// Star Trek: Elite Force II's 64-bit single-player fgame library.

#include "core/q_shared.h"
#include "core/qcommon.h"
#include "core/cm_public.h"
#include "core/local_link.h"
#include "core/df_paths.h"
#include "core/ef_campaign_config.h"
#include "core/game_desc.h"
#include "core/level_state.h"
#include "physics/sv_physics_bridge.h"
#include "audio/snd_public.h"
#include "src/server/hz_server.h"
#include "src/server/hz_diag.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

extern void CL_MapLoading( void );
extern void CL_Disconnect( void );
extern void CL_LevelLoadBegin( const char *mapName );
extern void CL_SVModelInit( void );
extern void S_SetMusicLevelName( const char *mapname );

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

hz_sv::HazardServer gHazardServer;
df3::CampaignConfig gActiveCampaignConfig;
bool gSvInitialized = false;
bool gClientConnected = false;
bool gGamestateSent = false;
int gServerId = 0;
int gServerCmdSeq = 0;
int gLastClientCmdNum = 0;
int gSnapshotMsgNum = 0;
int gServerTimeMs = 0;
std::string gActiveMapName;
int64_t gAccumUsec = 0;
int64_t gLastSnapTimeUs = 0;

// Latest player input sampled from LocalLink UserMove packets.
signed char gFwdMove = 0;
signed char gRightMove = 0;
signed char gUpMove = 0;
signed char gLatchedUpMove = 0;
int gButtons = 0;
int gLatchedButtons = 0;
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
		return gHazardServer.ConsoleCommand( "invnext" );
	if ( verb == "weapprev" )
		return gHazardServer.ConsoleCommand( "invprev" );
	if ( verb == "squad_formup" )
		return gHazardServer.ConsoleCommand( "squad_stance 0" );
	if ( verb == "squad_search" )
		return gHazardServer.ConsoleCommand( "squad_stance 1" );
	if ( verb == "squad_secure" )
		return gHazardServer.ConsoleCommand( "squad_stance 2" );
	if ( verb == "squad_recall" )
		return gHazardServer.ConsoleCommand( "squad_stance 3" );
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
	if ( verb == "tricorder" )
	{
		if ( gActiveCampaignConfig.weaponSlots.size() > 2 )
		{
			for ( const std::string &w : gActiveCampaignConfig.weaponSlots[2] )
			{
				if ( gHazardServer.ConsoleCommand( "use " + w ) )
					return true;
			}
		}
		return gHazardServer.ConsoleCommand( "use Tricorder" );
	}
	if ( verb == "weapon" || verb == "warpinv" )
	{
		if ( !arg.empty() && !std::isdigit( (unsigned char)arg[0] ) )
			return gHazardServer.ConsoleCommand( "use " + arg );
		const int slot = std::atoi( arg.c_str() );
		if ( slot >= 0 && (size_t)slot < gActiveCampaignConfig.weaponSlots.size() )
		{
			for ( const std::string &w : gActiveCampaignConfig.weaponSlots[(size_t)slot] )
			{
				if ( gHazardServer.ConsoleCommand( "use " + w ) )
					return true;
			}
			return false;
		}
		return gHazardServer.ConsoleCommand( rawLine );
	}
	return gHazardServer.ConsoleCommand( rawLine );
}

std::string gSaveComment;

bool ReadMapBytesViaFs( const char *relPath, std::vector<uint8_t> &outBytes )
{
	outBytes.clear();
	if ( !relPath || !*relPath )
		return false;
	void *buf = nullptr;
	const long len = FS_ReadFile( relPath, &buf );
	if ( len < 0 )
	{
		if ( buf )
			FS_FreeFile( buf );
		return false;
	}
	if ( len > 0 && buf )
	{
		const auto *p = static_cast<const uint8_t *>( buf );
		outBytes.assign( p, p + (size_t)len );
	}
	if ( buf )
		FS_FreeFile( buf );
	return !outBytes.empty();
}

std::string ResolveEf2DataDir()
{
	char dataRoot[1024] = {};
	const char *explicitData = Cvar_VariableString( "fs_datapath" );
	const char *envData = std::getenv( "DF3_DATA" );
	const char *basePath = Cvar_VariableString( "fs_basepath" );
	if ( !DF3_DataRootFor( explicitData, envData, basePath, dataRoot, sizeof( dataRoot ) ) )
		Q_strncpyz( dataRoot, "data", sizeof( dataRoot ) );

	const char *gameId = Com_GameId();
	if ( !gameId || !*gameId )
		gameId = Cvar_VariableString( "com_game" );
	if ( ( !gameId || !*gameId ) && DF3_GameDesc() )
		gameId = DF3_GameDesc()->dir;

	std::error_code ec;
	if ( gameId && *gameId )
	{
		fs::path candidate = fs::path( dataRoot ) / gameId;
		if ( fs::is_directory( candidate, ec ) )
			return candidate.string();
	}

	// Fallback: check fs_datapath directly if caller pointed straight at a game directory.
	if ( explicitData && *explicitData && fs::is_directory( fs::path( explicitData ), ec ) )
		return std::string( explicitData );

	return ( gameId && *gameId ) ? ( fs::path( dataRoot ) / gameId ).string() : std::string( dataRoot );
}

std::string ResolveEf2SaveDir()
{
	const char *homePath = Cvar_VariableString( "fs_homepath" );
	if ( homePath && *homePath )
		return ( fs::path( homePath ) / "saves" ).string();
	return ( fs::path( ResolveEf2DataDir() ) / "saves" ).string();
}

bool IsValidSaveSlotName( const char *slot )
{
	if ( !slot || !*slot )
		return false;
	if ( std::strcmp( slot, "." ) == 0 || std::strcmp( slot, ".." ) == 0 || std::strstr( slot, ".." ) != nullptr )
		return false;
	for ( const char *p = slot; *p; ++p )
	{
		if ( *p == '/' || *p == '\\' || *p == ':' || (unsigned char)*p < 0x20 )
			return false;
	}
	return true;
}

fs::path ResolveExistingSavePath( const char *name, const char *ext )
{
	if ( !IsValidSaveSlotName( name ) )
		return {};
	std::error_code ec;
	const fs::path base = fs::path( ResolveEf2SaveDir() );
	const fs::path flat = base / ( std::string( name ) + ext );
	if ( fs::is_regular_file( flat, ec ) )
		return flat;
	// Legacy fallback for saves previously written under <homepath>/saves/saves/.
	const fs::path nested = base / "saves" / ( std::string( name ) + ext );
	if ( fs::is_regular_file( nested, ec ) )
		return nested;
	return {};
}

void SendGamestateToClient()
{
	const std::string mapName = !gActiveMapName.empty() ? gActiveMapName : gHazardServer.GetStats().mapName;

	df3SvToClMsg_t msg;
	msg.kind = df3SvToClKind::Gamestate;
	msg.gamestate = std::make_unique<df3LocalGamestate_t>();
	msg.gamestate->serverCommandSequence = gServerCmdSeq;

	char sysInfo[MAX_INFO_STRING] = {};
	Info_SetValueForKey( sysInfo, "sv_serverid", va( "%i", gServerId ) );
	Info_SetValueForKey( sysInfo, "devMode", va( "%i", Cvar_VariableIntegerValue( "devMode" ) ) );
	msg.gamestate->levelState.systemInfo = sysInfo;

	char srvInfo[MAX_INFO_STRING] = {};
	Info_SetValueForKey( srvInfo, "mapname", mapName.c_str() );
	Info_SetValueForKey( srvInfo, "sv_maxclients", "1" );
	msg.gamestate->levelState.serverInfo = srvInfo;

	gLastSnapTimeUs = 0;
	LocalLink_SendToClient( std::move( msg ) );
	gGamestateSent = true;
}

void SendSnapshotToClient()
{
	hz_sv::PlayerSnapshot ps;
	gHazardServer.GetPlayerSnapshot( ps );

	df3SvToClMsg_t msg;
	msg.kind = df3SvToClKind::Snapshot;
	msg.snapshot.reliableAcknowledge = gLastClientCmdNum;
	// ARCH-04: use tracked server time directly to avoid per-tick O(N) entity scan in GetStats().
	int64_t snapTimeUs = (int64_t)gServerTimeMs * 1000LL;
	if ( snapTimeUs < gLastSnapTimeUs )
		snapTimeUs = gLastSnapTimeUs;
	gLastSnapTimeUs = snapTimeUs;
	msg.snapshot.serverTime = snapTimeUs;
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
		msg.snapshot.ps.weapon = ( ps.activeWeaponIndex >= 0 ) ? ( ps.activeWeaponIndex + 1 ) : 0;
	}
	S_SetHelmetFilter( ps.valid && ( ps.inVacuum || ps.helmetSealed ) );

	LocalLink_SendToClient( std::move( msg ) );
}

// GEO-02: Resolve standalone retail part names to their stitched world via campaign.dfscript
// on normal campaign map transitions (devmap keeps the exact requested map for debugging).
void ResolveStitchedCampaignMap( const df3::CampaignConfig &cfg, const std::string &dataDir,
								 std::string &mapClean, std::string &spawnSpot )
{
	const std::string low = df3::NormalizeCampaignMapName( mapClean.c_str() );
	if ( low.empty() )
		return;

	std::error_code ec;
	for ( const df3::CampaignEpisode &ep : cfg.episodes )
	{
		if ( ep.startMap.empty() || ep.parts.empty() )
			continue;
		const std::string relWorld = "level/" + ep.startMap + ".dfw";
		if ( !fs::is_regular_file( fs::path( dataDir ) / relWorld, ec ) &&
			 FS_ReadFile( relWorld.c_str(), nullptr ) < 0 )
		{
			continue;
		}
		for ( size_t idx = 0; idx < ep.parts.size(); ++idx )
		{
			if ( df3::NormalizeCampaignMapName( ep.parts[idx].c_str() ) == low )
			{
				mapClean = ep.startMap;
				if ( spawnSpot.empty() && idx > 0 )
					spawnSpot = "s" + std::to_string( idx ) + "_spawn";
				return;
			}
		}
	}
}

hz_sv::HostEnv MakeEngineHostEnv( const df3::CampaignConfig &cfg )
{
	hz_sv::HostEnv env;
	env.defaultViewheight = ( cfg.playerViewheight >= 64.0f ) ? cfg.playerViewheight : 85.0f;
	env.cinematicSkipFallback = cfg.cinematicSkipFallback;
	if ( const df3GameDesc_t *gd = DF3_GameDesc(); gd && gd->defaultName[0] )
		env.defaultPlayerName = gd->defaultName;
	else
		env.defaultPlayerName = cfg.defaultPlayerName;
	env.defaultPlayerModel = cfg.defaultPlayerModel;

	env.vfs.exists = []( const char *relPath ) -> bool {
		if ( !relPath || !*relPath )
			return false;
		return FS_ReadFile( relPath, nullptr ) >= 0;
	};
	env.vfs.readFile = []( const char *relPath, std::vector<uint8_t> &out ) -> bool {
		out.clear();
		if ( !relPath || !*relPath )
			return false;
		void *buf = nullptr;
		const long len = FS_ReadFile( relPath, &buf );
		if ( len < 0 )
			return false;
		if ( len > 0 && buf )
		{
			const auto *p = static_cast<const uint8_t *>( buf );
			out.assign( p, p + (size_t)len );
		}
		if ( buf )
			FS_FreeFile( buf );
		return true;
	};
	env.vfs.listFiles = []( const char *dir, const char *ext ) -> std::vector<std::string> {
		std::vector<std::string> res;
		if ( !dir )
			return res;
		int count = 0;
		char **files = FS_ListFiles( dir, ext, &count );
		if ( files && count > 0 )
		{
			res.reserve( (size_t)count );
			for ( int i = 0; i < count; ++i )
			{
				if ( files[i] )
					res.emplace_back( files[i] );
			}
		}
		if ( files )
			FS_FreeFileList( files );
		return res;
	};
	env.cvar.get = []( const char *name, std::string &outVal ) -> bool {
		if ( !name || !*name || Cvar_Flags( name ) == (int)CVAR_NONEXISTENT )
			return false;
		char buf[MAX_STRING_CHARS] = {};
		Cvar_VariableStringBuffer( name, buf, sizeof( buf ) );
		outVal = buf;
		return true;
	};
	env.cvar.ensure = []( const char *name, const char *val, int /*flags*/ ) {
		if ( name && *name )
			Cvar_Get( name, val ? val : "", 0 );
	};
	env.cvar.set = []( const char *name, const char *val ) {
		if ( name && *name )
			Cvar_Set( name, val ? val : "" );
	};
	return env;
}

bool SpawnEf2Map( const char *rawMap, bool enableCheats, bool isTransition = false )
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

	df3::CampaignConfig cfg;
	{
		std::string cfgErr;
		if ( !df3::LoadCampaignConfigFromDir( dataDir, cfg, cfgErr ) )
		{
			void *buf = nullptr;
			const long len = FS_ReadFile( "campaign.dfscript", &buf );
			if ( len > 0 && buf )
			{
				df3::LoadCampaignConfigFromBuffer( static_cast<const char *>( buf ), (size_t)len,
													"campaign.dfscript", cfg, cfgErr );
			}
			if ( buf )
				FS_FreeFile( buf );
		}
		if ( cfg.weaponSlots.empty() && !cfg.baseGame.empty() )
		{
			df3::CampaignConfig baseCfg;
			std::string baseErr;
			const fs::path baseDir = fs::path( dataDir ).parent_path() / cfg.baseGame;
			if ( df3::LoadCampaignConfigFromDir( baseDir.string(), baseCfg, baseErr ) &&
				 !baseCfg.weaponSlots.empty() )
			{
				cfg.weaponSlots = std::move( baseCfg.weaponSlots );
			}
		}
	}
	gActiveCampaignConfig = cfg;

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
		if ( !cfg.nextSeason.game.empty() && !cfg.nextSeason.map.empty() &&
			 cfg.MatchesNextSeasonTrigger( mapClean.c_str() ) )
		{
			Com_Printf( "Campaign finale complete -- switching to %s (%s)...\n",
						cfg.nextSeason.game.c_str(), cfg.nextSeason.map.c_str() );
			Cbuf_ExecuteText( EXEC_INSERT, va( "game %s\nmap %s\n",
							  cfg.nextSeason.game.c_str(), cfg.nextSeason.map.c_str() ) );
			return true;
		}
		ResolveStitchedCampaignMap( cfg, dataDir, mapClean, spawnSpot );
	}
	const std::string relDfw = "level/" + mapClean + ".dfw";
	const fs::path dfwPath = fs::path( dataDir ) / relDfw;
	std::error_code ec;
	if ( !fs::is_regular_file( dfwPath, ec ) && FS_ReadFile( relDfw.c_str(), nullptr ) < 0 )
	{
		Com_Printf( "Can't find map level/%s.dfw in %s\n", mapClean.c_str(), dataDir.c_str() );
		return false;
	}

	Cvar_SetValue( "cl_paused", 0 );
	Cvar_Set( "timescale", "1" );
	Cvar_Set( "devMode", enableCheats ? "1" : "0" );
	Cvar_Set( "spawntarget", spawnSpot.c_str() );

	CL_LevelLoadBegin( mapClean.c_str() );

	// Clean up client/hunk state before loading next EF2 level (reuse initialized
	// fgame across map transitions via ge->Cleanup instead of Shutdown+Init).
	hz_sv::SetActiveServer( nullptr );
	LocalLink_Clear();

	Com_Printf( "------ EF2 Server Initialization ------\n" );
	Com_Printf( "Map: %s (data: %s)\n", mapClean.c_str(), dataDir.c_str() );

	CL_MapLoading();
	Hunk_Clear();

	// Load DF3 engine collision world (skipGeometry=true) so renderer queries
	// (tr_light character sun visibility, tr_WorldEffects rain/snow, cl_rml_map PVS)
	// trace against live world geometry instead of an empty clip world (REF-03).
	int cmChecksum = 0;
	CM_LoadMap( mapClean.c_str(), qfalse, &cmChecksum, qfalse );

	DF3_Physics_SetReadMapBytesCallback( &ReadMapBytesViaFs );
	DF3_Physics_SetMap( mapClean.c_str(), true );

	CL_SVModelInit();
	S_SetMusicLevelName( mapClean.c_str() );

	gHazardServer.SetLogCallback( []( int level, const std::string &line ) {
		if ( level <= 1 )
			Com_Printf( "%s", line.c_str() );
		else if ( Cvar_VariableIntegerValue( "developer" ) )
			Com_DPrintf( "%s", line.c_str() );
	} );

	const fs::path persistantPath = fs::path( saveDir ) / "persistant.dat";
	bool wrotePersistant = false;
	if ( isTransition && gHazardServer.IsMapLoaded() )
	{
		wrotePersistant = gHazardServer.WritePersistant( "persistant.dat", false );
	}
	else if ( !isTransition )
	{
		// Fresh New Game / direct map launch: wipe cross-map persistence and reset fgame singletons.
		fs::remove( persistantPath, ec );
		if ( gHazardServer.IsInitialized() )
			gHazardServer.Shutdown();
	}

	std::string err;
	if ( gHazardServer.IsInitialized() && gHazardServer.DataDir() != dataDir )
		gHazardServer.Shutdown();
	if ( !gHazardServer.IsInitialized() )
	{
		gHazardServer.SetHostEnv( MakeEngineHostEnv( cfg ) );
		if ( !gHazardServer.Init( dataDir, saveDir, err ) )
		{
			Com_Printf( S_COLOR_RED "HazardServer::Init failed: %s\n", err.c_str() );
			Cvar_Set( "sv_running", "0" );
			return false;
		}
	}
	if ( enableCheats )
		gHazardServer.SetCvar( "cheats", "1" );
	gHazardServer.SetCvar( "spawntarget", spawnSpot );
	{
		// SCALE-01: Unified EF2 player viewheight (85) across both Season 1 and Season 2.
		const float vh = ( cfg.playerViewheight >= 64.0f ) ? cfg.playerViewheight : 85.0f;
		char vhBuf[32];
		std::snprintf( vhBuf, sizeof( vhBuf ), "%.0f", vh );
		gHazardServer.SetCvar( "sv_defaultviewheight", vhBuf );
	}

	hz_diag::SetEnabled( ef_diag && ef_diag->integer != 0 );
	const std::string loadArg = spawnSpot.empty() ? mapClean : ( mapClean + "$" + spawnSpot );
	if ( !gHazardServer.LoadMap( loadArg, err ) )
	{
		Com_Printf( S_COLOR_RED "HazardServer::LoadMap(%s) failed: %s\n", mapClean.c_str(), err.c_str() );
		gHazardServer.Shutdown();
		Cvar_Set( "sv_running", "0" );
		return false;
	}

	if ( isTransition && ( wrotePersistant || fs::is_regular_file( persistantPath, ec ) ) )
		gHazardServer.ReadPersistant( "persistant.dat", false );

	hz_sv::SetActiveServer( &gHazardServer );
	const bool wasConnected = gClientConnected;
	gSvInitialized = true;
	gClientConnected = wasConnected;
	gGamestateSent = false;
	gServerCmdSeq = 0;
	gLastClientCmdNum = 0;
	gSnapshotMsgNum = 0;
	gServerTimeMs = 0;
	gActiveMapName.clear();
	gAccumUsec = 0;
	gLastSnapTimeUs = 0;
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
		gHazardServer.RunFrame( 50, 0, 0, 0, 0.0f, 0.0f, 0 );

	const auto st = gHazardServer.GetStats();
	gServerTimeMs = st.levelTimeMs;
	gActiveMapName = st.mapName;

	// If the local client stayed in CA_CONNECTED across CL_MapLoading(), push the
	// new map's gamestate and initial snapshot immediately so cgame reloads the world.
	if ( gClientConnected )
	{
		SendGamestateToClient();
		SendSnapshotToClient();
	}

	Com_Printf( "EF2 map '%s' live: activeEnts=%d models=%d\n",
				mapClean.c_str(), st.activeEntities, st.registeredModels );
	return true;
}

void SV_Map_f()
{
	const char *cmd = Cmd_Argv( 0 );
	const bool isTransition = cmd && (
		!Q_stricmp( cmd, "gamemap" ) ||
		!Q_stricmp( cmd, "changelevel" ) ||
		!Q_stricmp( cmd, "maptransition" ) );
	SpawnEf2Map( Cmd_Argv( 1 ), false, isTransition );
}

void SV_DevMap_f()
{
	SpawnEf2Map( Cmd_Argv( 1 ), true, false );
}

void SV_KillServer_f()
{
	SV_Shutdown( "Server was killed.\n" );
}

void SV_Status_f()
{
	if ( !gHazardServer.IsMapLoaded() )
	{
		Com_Printf( "EF2 server is not running.\n" );
		return;
	}
	const auto st = gHazardServer.GetStats();
	Com_Printf( "map: %s  time: %dms  frames: %d  ents: %d/%d  models: %d  traces: %d  nav: %d/%d\n",
				st.mapName.c_str(), st.levelTimeMs, st.frameCount,
				st.activeEntities, st.numEntities, st.registeredModels,
				st.traceCount, st.navHits, st.navQueries );
}

void SV_Save_f()
{
	if ( !gHazardServer.IsMapLoaded() )
	{
		Com_Printf( "Cannot save: no EF2 map running.\n" );
		return;
	}
	const char *slot = ( Cmd_Argc() > 1 && Cmd_Argv( 1 )[0] ) ? Cmd_Argv( 1 ) : "quick";
	if ( !IsValidSaveSlotName( slot ) )
	{
		Com_Printf( S_COLOR_RED "Save failed: invalid save slot name '%s'\n", slot );
		return;
	}
	std::string err;
	const std::string relSav = std::string( slot ) + ".sav";
	if ( gHazardServer.WriteLevelSave( relSav, err ) )
	{
		const fs::path metaPath = fs::path( ResolveEf2SaveDir() ) / ( std::string( slot ) + ".map" );
		std::error_code ec;
		if ( metaPath.has_parent_path() )
			fs::create_directories( metaPath.parent_path(), ec );
		const std::string mn = !gActiveMapName.empty() ? gActiveMapName : gHazardServer.GetStats().mapName;
		if ( FILE *mf = std::fopen( metaPath.string().c_str(), "wb" ) )
		{
			std::fwrite( mn.data(), 1, mn.size(), mf );
			std::fclose( mf );
		}
		Com_Printf( "Saved EF2 game to saves/%s.sav (map=%s)\n", slot, mn.c_str() );
	}
	else
		Com_Printf( S_COLOR_RED "Save failed: %s\n", err.c_str() );
}

void SV_EfDiagDump_f()
{
	hz_diag::SetEnabled( ef_diag && ef_diag->integer != 0 );
	const std::string json = hz_diag::FormatJson();
	std::fwrite( "EF_DIAG_JSON: ", 1, 14, stdout );
	std::fwrite( json.data(), 1, json.size(), stdout );
	std::fputc( '\n', stdout );
	std::fflush( stdout );
}

void SV_Load_f()
{
	const char *slot = ( Cmd_Argc() > 1 && Cmd_Argv( 1 )[0] ) ? Cmd_Argv( 1 ) : "quick";
	if ( !IsValidSaveSlotName( slot ) )
	{
		Com_Printf( S_COLOR_RED "Load failed: invalid save slot name '%s'\n", slot );
		return;
	}
	const fs::path metaPath = ResolveExistingSavePath( slot, ".map" );
	std::string savedMap;
	if ( !metaPath.empty() )
	{
		if ( FILE *mf = std::fopen( metaPath.string().c_str(), "rb" ) )
		{
			char buf[128] = {};
			const size_t n = std::fread( buf, 1, sizeof( buf ) - 1, mf );
			std::fclose( mf );
			savedMap.assign( buf, n );
			while ( !savedMap.empty() && ( savedMap.back() == '\r' || savedMap.back() == '\n' ) )
				savedMap.pop_back();
		}
	}
	if ( !savedMap.empty() && ( !gHazardServer.IsMapLoaded() ||
		 ( !gActiveMapName.empty() ? gActiveMapName : gHazardServer.GetStats().mapName ) != savedMap ) )
	{
		if ( !SpawnEf2Map( savedMap.c_str(), false, false ) )
			return;
	}
	if ( !gHazardServer.IsMapLoaded() )
	{
		Com_Printf( "Cannot load: load a map first or use map <name>.\n" );
		return;
	}
	std::string relSav = std::string( slot ) + ".sav";
	const fs::path resolvedSav = ResolveExistingSavePath( slot, ".sav" );
	const fs::path legacySav = fs::path( ResolveEf2SaveDir() ) / "saves" / relSav;
	if ( !resolvedSav.empty() && resolvedSav == legacySav )
		relSav = std::string( "saves/" ) + slot + ".sav";

	std::string err;
	if ( gHazardServer.ReadLevelSave( relSav, err ) )
	{
		// Re-sync tracked server time and client snapshot clock after ReadLevelSave
		// restores levelTimeMs so cl.frame.serverTime never jumps backwards.
		const auto st = gHazardServer.GetStats();
		gServerTimeMs = st.levelTimeMs;
		gActiveMapName = st.mapName;
		gAccumUsec = 0;
		gLastSnapTimeUs = 0;
		if ( gClientConnected )
		{
			LocalLink_Clear();
			++gServerId;
			if ( gServerId == 0 )
				gServerId = 1;
			Cvar_Set( "sv_serverid", va( "%i", gServerId ) );
			SendGamestateToClient();
			SendSnapshotToClient();
		}
		Com_Printf( "Loaded EF2 game from saves/%s.sav\n", slot );
	}
	else
		Com_Printf( S_COLOR_RED "Load failed: %s\n", err.c_str() );
}

} // namespace

// ---------------------------------------------------------------------------
// Engine-facing server entry points (declared in src/core/qcommon.h)

void SV_Init( void )
{
	DF3_Physics_SetReadMapBytesCallback( &ReadMapBytesViaFs );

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
	{
		if ( gHazardServer.IsInitialized() )
			gHazardServer.Shutdown();
		return;
	}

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

	hz_sv::SetActiveServer( nullptr );
	S_SetHelmetFilter( false );
	gHazardServer.Shutdown();
	CM_ClearMap();
	gSvInitialized = false;
	gClientConnected = false;
	gGamestateSent = false;
	gServerTimeMs = 0;
	gActiveMapName.clear();
	gLastSnapTimeUs = 0;
	Cvar_Set( "sv_running", "0" );
}

void SV_ProcessLocalMessage( const df3ClToSvMsg_t &msg )
{
	if ( !gHazardServer.IsMapLoaded() )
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
			// Latch brief taps/jumps between 20 Hz ticks so 144-240 FPS frames never drop clicks (REF-01).
			gLatchedButtons |= ef2Buttons;
			if ( cmd.upmove > gLatchedUpMove )
				gLatchedUpMove = cmd.upmove;
			gViewPitchDeg = SHORT2ANGLE( cmd.angles[PITCH] );
			gViewYawDeg = SHORT2ANGLE( cmd.angles[YAW] );
			const int fps = ( sv_fps && sv_fps->integer > 0 ) ? sv_fps->integer : 20;
			const int64_t tickUsec = (int64_t)std::clamp( 1000 / fps, 5, 100 ) * 1000LL;
			const float alpha = ( tickUsec > 0 ) ? std::clamp( (float)gAccumUsec / (float)tickUsec, 0.0f, 1.0f ) : 1.0f;
			gHazardServer.SetSubTickState( alpha, true, gViewPitchDeg, gViewYawDeg );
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

	if ( !com_sv_running || !com_sv_running->integer || !gHazardServer.IsMapLoaded() )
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
		const int stepButtons = gButtons | gLatchedButtons | gPulseButtons;
		const signed char stepUp = ( gUpMove > 0 ) ? gUpMove : gLatchedUpMove;
		gLatchedButtons = 0;
		gLatchedUpMove = 0;
		gPulseButtons = 0;
		if ( !gHazardServer.RunFrame( tickMs, gFwdMove, gRightMove, stepButtons, gViewPitchDeg, gViewYawDeg, stepUp ) )
		{
			const auto st = gHazardServer.GetStats();
			Com_Printf( S_COLOR_RED "EF2 RunFrame error: %s\n", st.lastError.c_str() );
			SV_Shutdown( "EF2 simulation error.\n" );
			return;
		}
		gServerTimeMs += tickMs;
		stepped = true;
	}

	const float alpha = ( tickUsec > 0 ) ? std::clamp( (float)gAccumUsec / (float)tickUsec, 0.0f, 1.0f ) : 1.0f;
	gHazardServer.SetSubTickState( alpha, gClientConnected, gViewPitchDeg, gViewYawDeg );

	if ( stepped )
	{
		float reqTimeScale = 1.0f;
		if ( gHazardServer.ConsumeTimeScale( reqTimeScale ) )
			Cvar_SetValue( "timescale", reqTimeScale );
		std::vector<std::string> pendingConsole;
		gHazardServer.DrainConsoleCommands( pendingConsole );
		for ( const auto &c : pendingConsole )
		{
			std::string trimmed = c;
			while ( !trimmed.empty() && ( trimmed.back() == '\n' || trimmed.back() == '\r' || trimmed.back() == ' ' ) )
				trimmed.pop_back();
			if ( trimmed.empty() )
				continue;
			// Execute server-triggered cinematics immediately so they are never stranded behind .cfg wait/quit.
			if ( Q_stricmpn( trimmed.c_str(), "ingamecinematic", 15 ) == 0
				|| Q_stricmpn( trimmed.c_str(), "cinematic", 9 ) == 0 )
			{
				Cmd_ExecuteString( trimmed.c_str() );
			}
			else
			{
				Cbuf_AddText( trimmed.c_str() );
				Cbuf_AddText( "\n" );
			}
		}
		if ( gClientConnected )
		{
			// Handle stufftext/stuffcmd/ingamecinematic directly in-process (REF-01:
			// avoids per-frame 6.5 MB snapshot_t polling in ef2_cgame).
			std::vector<std::string> cmds;
			gHazardServer.DrainServerCommands( cmds );
			for ( const auto &c : cmds )
			{
				size_t p = 0;
				while ( p < c.size() && std::isspace( (unsigned char)c[p] ) ) ++p;
				size_t e = p;
				while ( e < c.size() && !std::isspace( (unsigned char)c[e] ) ) ++e;
				const std::string verb = c.substr( p, e - p );
				while ( e < c.size() && std::isspace( (unsigned char)c[e] ) ) ++e;
				if ( !Q_stricmp( verb.c_str(), "stufftext" ) || !Q_stricmp( verb.c_str(), "stuffcmd" ) )
				{
					std::string arg = c.substr( e );
					if ( arg.size() >= 2 && arg.front() == '"' && arg.back() == '"' )
						arg = arg.substr( 1, arg.size() - 2 );
					if ( !arg.empty() )
					{
						Cbuf_AddText( arg.c_str() );
						Cbuf_AddText( "\n" );
					}
					continue;
				}
				if ( !Q_stricmp( verb.c_str(), "ingamecinematic" ) )
				{
					Cmd_ExecuteString( c.c_str() + p );
					continue;
				}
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
	if ( !gHazardServer.IsMapLoaded() )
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
	if ( !gHazardServer.IsMapLoaded() )
		return qfalse;
	const std::string mn = !gActiveMapName.empty() ? gActiveMapName : gHazardServer.GetStats().mapName;
	if ( mapName && mapNameSize > 0 )
		Q_strncpyz( mapName, mn.c_str(), mapNameSize );
	if ( serverId )
		*serverId = gServerId;
	hz_sv::PlayerSnapshot ps;
	if ( gHazardServer.GetPlayerSnapshot( ps ) && ps.valid )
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
	if ( !IsValidSaveSlotName( name ) )
		return;
	std::error_code ec;
	const fs::path base = fs::path( ResolveEf2SaveDir() );
	fs::remove( base / ( std::string( name ) + ".sav" ), ec );
	fs::remove( base / ( std::string( name ) + ".sav.hzmeta" ), ec );
	fs::remove( base / ( std::string( name ) + ".map" ), ec );
	fs::remove( base / "saves" / ( std::string( name ) + ".sav" ), ec );
	fs::remove( base / "saves" / ( std::string( name ) + ".sav.hzmeta" ), ec );
	fs::remove( base / "saves" / ( std::string( name ) + ".map" ), ec );
}

qboolean SG_GameAllowedToSaveHere( qboolean inCamera )
{
	return gHazardServer.IsSaveAllowed( inCamera != qfalse ) ? qtrue : qfalse;
}

int SG_GetSaveGameComment( const char *psPathlessBaseName, char *sComment, char *sMapName )
{
	if ( !psPathlessBaseName || !*psPathlessBaseName )
		return 0;
	const fs::path p = ResolveExistingSavePath( psPathlessBaseName, ".sav" );
	if ( p.empty() )
		return 0;
	if ( sComment )
		Q_strncpyz( sComment, psPathlessBaseName, 64 );
	if ( sMapName )
	{
		std::string savedMap;
		const fs::path metaPath = ResolveExistingSavePath( psPathlessBaseName, ".map" );
		if ( !metaPath.empty() )
		{
			if ( FILE *mf = std::fopen( metaPath.string().c_str(), "rb" ) )
			{
				char buf[MAX_QPATH] = {};
				const size_t n = std::fread( buf, 1, sizeof( buf ) - 1, mf );
				std::fclose( mf );
				savedMap.assign( buf, n );
				while ( !savedMap.empty() && ( savedMap.back() == '\r' || savedMap.back() == '\n' ) )
					savedMap.pop_back();
			}
		}
		Q_strncpyz( sMapName, !savedMap.empty() ? savedMap.c_str() : ( sv_mapname ? sv_mapname->string : "" ), MAX_QPATH );
	}
	return 1;
}

void SG_StoreSaveGameComment( const char *sComment )
{
	gSaveComment = sComment ? sComment : "";
}

// Shared by cl_main.cpp hot-reload/map-load state tracking.
qboolean gbAlreadyDoingLoad = qfalse;
