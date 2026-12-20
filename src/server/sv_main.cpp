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

#include "server.h"
#include "core/cin_storyboard.h"
#include "core/journal_tape.h"
#include "core/local_link.h"
#include "platform/sys/sys_util.h"

serverStatic_t	svs;				// persistant server info
server_t		sv;					// local server
game_export_t	*ge;

cvar_t	*sv_fps;				// time rate for running non-clients
cvar_t	*sv_timeout;			// seconds without any message
cvar_t	*sv_zombietime;			// seconds to sink messages after disconnect
cvar_t	*sv_reconnectlimit;		// minimum seconds between connect messages
cvar_t	*sv_showloss;			// report when usercmds are lost
cvar_t	*sv_killserver;			// menu system can set to 1 to shut server down
cvar_t	*sv_mapname;
cvar_t	*sv_spawntarget;
cvar_t	*sv_mapChecksum;
cvar_t	*sv_serverid;
cvar_t	*sv_testsave;			// Run the savegame enumeration every game frame

// CIN-18: Dev-only cinematic transport & storyboard state (non-serialized).
namespace {

struct CinTransportRuntime {
	bool paused = false;
	int64_t pendingStepUs = 0;
	bool seekActive = false;
	int64_t seekTargetTimeUs = 0;
	int64_t originTimeUs = 0;
};

CinTransportRuntime s_cinTransport;
df3::CinStoryboardState s_cinStoryboard;

bool SV_CinRequireDevMode( const char *cmdName ) {
	if ( !com_sv_running || !com_sv_running->integer || sv.state != SS_GAME ) {
		Com_Printf( "%s requires an active game.\n", cmdName );
		return false;
	}
	if ( Cvar_VariableIntegerValue( "devMode" ) == 0 ) {
		Com_Printf( "%s requires devMode 1.\n", cmdName );
		return false;
	}
	return true;
}

int64_t SV_CinCurrentOriginUs( void ) {
	const int startMs = Cvar_VariableIntegerValue( "sv_cinStartMs" );
	if ( startMs > 0 ) {
		const int64_t startUs = static_cast<int64_t>( startMs ) * DF3_USEC_PER_MSEC;
		if ( startUs <= sv.time ) {
			return startUs;
		}
	}
	return s_cinTransport.originTimeUs;
}

void SV_CinSyncPausedCvar( void ) {
	Cvar_Get( "sv_cinPaused", "0", CVAR_TEMP, "1 when dev cinematic transport is paused" );
	Cvar_Set( "sv_cinPaused", s_cinTransport.paused ? "1" : "0" );
}

void SV_CinStartSeekToMs( int64_t targetMs, bool allowBackwardRestart ) {
	int64_t originUs = SV_CinCurrentOriginUs();
	const int64_t curElapsedMs = ( sv.time >= originUs ) ? DF3_UsToMs( sv.time - originUs ) : 0;

	if ( allowBackwardRestart && targetMs < curElapsedMs ) {
		Cmd_ExecuteString( "restart_cinematic" );
		originUs = sv.time;
		s_cinTransport.originTimeUs = originUs;
	} else {
		s_cinTransport.originTimeUs = originUs;
	}

	s_cinTransport.seekTargetTimeUs = originUs + targetMs * DF3_USEC_PER_MSEC;
	s_cinTransport.seekActive = true;
	s_cinTransport.pendingStepUs = 0;
	s_cinTransport.paused = true;
	SV_CinSyncPausedCvar();
}

} // namespace

void SV_CinTransportReset( void ) {
	s_cinTransport = CinTransportRuntime{};
	s_cinStoryboard.Reset();
	SV_CinSyncPausedCvar();
}

void SV_CinPause_f( void ) {
	if ( !SV_CinRequireDevMode( "cin_pause" ) ) {
		return;
	}
	if ( Cmd_Argc() >= 2 ) {
		s_cinTransport.paused = ( atoi( Cmd_Argv( 1 ) ) != 0 );
	} else {
		s_cinTransport.paused = !s_cinTransport.paused;
	}
	if ( !s_cinTransport.paused ) {
		s_cinTransport.seekActive = false;
		s_cinTransport.pendingStepUs = 0;
		s_cinStoryboard.Reset();
	}
	SV_CinSyncPausedCvar();
	const int64_t originUs = SV_CinCurrentOriginUs();
	const int64_t elapsedMs = ( sv.time >= originUs ) ? DF3_UsToMs( sv.time - originUs ) : 0;
	Com_Printf( "cin_pause: %s (elapsed=%lldms)\n",
		s_cinTransport.paused ? "paused" : "running",
		static_cast<long long>( elapsedMs ) );
}

void SV_CinStep_f( void ) {
	if ( !SV_CinRequireDevMode( "cin_step" ) ) {
		return;
	}
	int stepMs = 20;
	if ( Cmd_Argc() >= 2 ) {
		stepMs = atoi( Cmd_Argv( 1 ) );
	}
	if ( stepMs < 1 ) {
		stepMs = 1;
	} else if ( stepMs > 60000 ) {
		stepMs = 60000;
	}
	s_cinTransport.paused = true;
	s_cinTransport.seekActive = false;
	s_cinTransport.pendingStepUs += static_cast<int64_t>( stepMs ) * DF3_USEC_PER_MSEC;
	SV_CinSyncPausedCvar();
	Com_Printf( "cin_step: queued %dms\n", stepMs );
}

void SV_CinSeek_f( void ) {
	if ( !SV_CinRequireDevMode( "cin_seek" ) ) {
		return;
	}
	if ( Cmd_Argc() < 2 ) {
		Com_Printf( "Usage: cin_seek <ms>\n" );
		return;
	}
	int64_t targetMs = static_cast<int64_t>( std::strtoll( Cmd_Argv( 1 ), nullptr, 10 ) );
	if ( targetMs < 0 ) {
		targetMs = 0;
	} else if ( targetMs > df3::kMaxStoryboardTimestampMs ) {
		targetMs = df3::kMaxStoryboardTimestampMs;
	}
	s_cinStoryboard.Reset();
	SV_CinStartSeekToMs( targetMs, true );
	Com_Printf( "cin_seek: seeking to %lldms\n", static_cast<long long>( targetMs ) );
}

void SV_CinStoryboard_f( void ) {
	if ( !SV_CinRequireDevMode( "cin_storyboard" ) ) {
		return;
	}
	if ( Cmd_Argc() < 3 ) {
		Com_Printf( "Usage: cin_storyboard <prefix> <t1,t2,...>\n" );
		return;
	}
	std::string cleanPrefix;
	if ( !df3::SanitizeStoryboardPrefix( Cmd_Argv( 1 ), cleanPrefix ) ) {
		Com_Printf( S_COLOR_RED "cin_storyboard: invalid prefix '%s' (alnum/_/- only)\n", Cmd_Argv( 1 ) );
		return;
	}
	std::string timeSpec;
	for ( int i = 2; i < Cmd_Argc(); ++i ) {
		if ( !timeSpec.empty() ) {
			timeSpec.push_back( ',' );
		}
		timeSpec += Cmd_Argv( i );
	}
	std::vector<int64_t> timesMs;
	if ( !df3::ParseStoryboardTimestampsMs( timeSpec, timesMs ) ) {
		Com_Printf( S_COLOR_RED "cin_storyboard: invalid timestamp list '%s'\n", timeSpec.c_str() );
		return;
	}

	Cmd_ExecuteString( "restart_cinematic" );
	s_cinTransport.originTimeUs = sv.time;
	const char *scriptName = Cvar_VariableString( "sv_cinScript" );
	s_cinStoryboard.Start( cleanPrefix, scriptName ? scriptName : "", std::move( timesMs ) );
	SV_CinStartSeekToMs( s_cinStoryboard.CurrentTargetMs(), false );
	Com_Printf( "cin_storyboard: capturing %zu shots with prefix '%s'\n",
		s_cinStoryboard.targetsMs.size(), cleanPrefix.c_str() );
}
cvar_t	*sv_compress_saved_games;	// compress the saved games on the way out (only affect saver, loader can read both)

/*
=============================================================================

EVENT MESSAGES

=============================================================================
*/

/*
===============
SV_ExpandNewlines

Converts newlines to "\n" so a line prints nicer
===============
*/
char	*SV_ExpandNewlines( char *in ) {
	static	char	string[1024];
	size_t		l;

	l = 0;
	while ( *in && l < sizeof(string) - 3 ) {
		if ( *in == '\n' ) {
			string[l++] = '\\';
			string[l++] = 'n';
		} else {
			string[l++] = *in;
		}
		in++;
	}
	string[l] = 0;

	return string;
}

/*
======================
SV_AddServerCommand

The given command will be transmitted to the client, and is guaranteed to
not have future snapshot_t executed before it is executed
======================
*/
void SV_AddServerCommand( client_t *client, const char *cmd ) {
	int		index;

	// if we would be losing an old command that hasn't been acknowledged,
	// we must drop the connection
	if ( client->reliableSequence - client->reliableAcknowledge > MAX_RELIABLE_COMMANDS ) {
		SV_DropClient( client, "Server command overflow" );
		return;
	}
	client->reliableSequence++;
	index = client->reliableSequence & ( MAX_RELIABLE_COMMANDS - 1 );
	if ( client->reliableCommands[ index ] ) {
		Z_Free( client->reliableCommands[ index ] );
	}
	client->reliableCommands[ index ] = CopyString( cmd );
}


/*
=================
SV_SendServerCommand

Sends a reliable command string to be interpreted by
the client game module: "cp", "print", "chat", etc
A NULL client will broadcast to all clients
=================
*/
void SV_SendServerCommand(client_t *svCl, const char *fmt, ...) {
	va_list		argptr;
	char		message[MAX_STRING_CHARS];
	client_t	*client;
	int			j;

	va_start (argptr,fmt);
	Q_vsnprintf( message, sizeof(message), fmt, argptr );
	va_end (argptr);

	if ( strlen( message ) > 1022 ) {
		return;
	}

	if ( svCl != nullptr ) {
		SV_AddServerCommand( svCl, message );
		return;
	}

	// send the data to all relevent clients
	for (j = 0, client = svs.clients; j < 1 ; j++, client++) {
		if ( client->state < CS_PRIMED ) {
			continue;
		}
		SV_AddServerCommand( client, message );
	}
}

void SV_ProcessLocalMessage( const df3ClToSvMsg_t &msg ) {
	if ( msg.kind == df3ClToSvKind::Connect ) {
		SV_DirectConnect( msg.userinfo.c_str() );
		return;
	}

	client_t *svCl = svs.clients;
	if ( !svCl || svCl->state == CS_FREE ) {
		df3SvToClMsg_t disc;
		disc.kind = df3SvToClKind::Disconnect;
		LocalLink_SendToClient( std::move( disc ) );
		return;
	}
	if ( svCl->state == CS_ZOMBIE ) {
		return;
	}

	svCl->lastPacketTime = sv.time;
	if ( msg.kind == df3ClToSvKind::ClientCommand ) {
		SV_HandleLocalClientCommand( svCl, msg.clientCommand.seq, msg.clientCommand.text.c_str() );
	} else if ( msg.kind == df3ClToSvKind::UserMove ) {
		SV_HandleLocalUserMove( svCl, msg.userMove );
	}
}

// If a packet has not been received from a client for timeout->integer seconds, drop the conneciton.
// Server time is used instead of realtime to avoid dropping the local client while debugging.
// When a client is normally dropped, the client_t goes into a zombie state for a few seconds to make sure any final
//	reliable message gets resent if necessary
void SV_CheckTimeouts( void ) {
	client_t *svCl = svs.clients;

	int64_t droppoint = sv.time - DF3_USEC_PER_SEC * sv_timeout->integer;
	int64_t zombiepoint = sv.time - DF3_USEC_PER_SEC * sv_zombietime->integer;

	// message times may be wrong across a changelevel
	if ( svCl->lastPacketTime > sv.time )
		svCl->lastPacketTime = sv.time;

	if ( svCl->state == CS_ZOMBIE && svCl->lastPacketTime < zombiepoint ) {
		svCl->state = CS_FREE;	// can now be reused
		return;
	}

	if ( svCl->state >= CS_CONNECTED && svCl->lastPacketTime < droppoint ) {
		// wait several frames so a debugger session doesn't cause a timeout
		if ( ++svCl->timeoutCount > 5 ) {
			SV_DropClient( svCl, "timed out" );
			svCl->state = CS_FREE; // don't bother with zombie state
		}
	}
	else
		svCl->timeoutCount = 0;
}

/*
==================
SV_CheckPaused
==================
*/
qboolean SV_CheckPaused( void ) {
	if ( !cl_paused->integer ) {
		return qfalse;
	}

	Cvar_Set("sv_paused", "1");
	return qtrue;
}

/*
This wonderful hack is needed to avoid rendering frames until several camera related things
have wended their way through the network. The problem is basically that the server asks the
client where the camera is to decide what entities down to the client. However right after
certain transitions the client tends to give a wrong answer. CGCam_Disable is one such time/
When this happens we want to dump all rendered frame until these things have happened, in
order:

0) (This state will mean that we are awaiting state 1)
1) The server has run a frame and built a packet
2) The client has computed a camera position
3) The server has run a frame and built a packet
4) The client has recieved a packet (This state also means the game is running normally).

We will keep track of this here:

*/


/*
==================
SV_Frame

Player movement occurs as a result of packet events, which
happen before SV_Frame is called
==================
*/
static void SV_HashTrajectory( df3::Crc32 &crc, const trajectory_t &tr ) {
	crc.updateI32( (int32_t)tr.trType );
	crc.updateI64( tr.trTime );
	crc.updateI64( tr.trDuration );
	crc.updateVec3( tr.trBase );
	crc.updateVec3( tr.trDelta );
}

// DET-10 / REPLAY-01: deterministic, pointer-free world fingerprint split by
// subsystem (player, entities, configstrings) so a replay desync names both
// the server tick and the world part that diverged.
static void SV_ComputeWorldCrc( unsigned int &outPlayer, unsigned int &outEntities, unsigned int &outConfig ) {
	df3::Crc32 playerCrc;
	if ( svs.clients && svs.clients[0].state >= CS_CONNECTED && svs.clients[0].gentity && svs.clients[0].gentity->client ) {
		const playerState_t *ps = svs.clients[0].gentity->client;
		playerCrc.updateU8( 1 );
		playerCrc.updateI64( ps->commandTime );
		playerCrc.updateI32( ps->pm_type );
		playerCrc.updateI32( ps->bobCycle );
		playerCrc.updateI32( ps->pm_flags );
		playerCrc.updateI64( ps->pm_time );
		playerCrc.updateVec3( ps->origin );
		playerCrc.updateVec3( ps->velocity );
		playerCrc.updateI64( ps->weaponTime );
		playerCrc.updateI64( ps->weaponChargeTime );
		playerCrc.updateI32( ps->gravity );
		playerCrc.updateI32( ps->leanofs );
		playerCrc.updateI32( ps->friction );
		playerCrc.updateI32( ps->speed );
		for ( int i = 0; i < 3; ++i ) playerCrc.updateI32( ps->delta_angles[i] );
		playerCrc.updateI32( ps->groundEntityNum );
		playerCrc.updateI32( ps->legsAnim );
		playerCrc.updateI64( ps->legsAnimTimer );
		playerCrc.updateI32( ps->torsoAnim );
		playerCrc.updateI64( ps->torsoAnimTimer );
		playerCrc.updateI32( ps->movementDir );
		playerCrc.updateI32( ps->eFlags );
		playerCrc.updateI32( ps->eventSequence );
		for ( int i = 0; i < MAX_PS_EVENTS; ++i ) {
			playerCrc.updateI32( ps->events[i] );
			playerCrc.updateI32( ps->eventParms[i] );
		}
		playerCrc.updateI32( ps->clientNum );
		playerCrc.updateI32( ps->weapon );
		playerCrc.updateI32( ps->weaponstate );
		playerCrc.updateI32( ps->batteryCharge );
		playerCrc.updateVec3( ps->viewangles );
		playerCrc.updateFloat( ps->legsYaw );
		playerCrc.updateI32( ps->viewheight );
		for ( int i = 0; i < MAX_STATS; ++i ) playerCrc.updateI32( ps->stats[i] );
		for ( int i = 0; i < MAX_PERSISTANT; ++i ) playerCrc.updateI32( ps->persistant[i] );
		for ( int i = 0; i < MAX_POWERUPS; ++i ) playerCrc.updateI64( ps->powerups[i] );
		for ( int i = 0; i < MAX_AMMO; ++i ) playerCrc.updateI32( ps->ammo[i] );
		for ( int i = 0; i < MAX_INVENTORY; ++i ) playerCrc.updateI32( ps->inventory[i] );
		playerCrc.updateI32( (int32_t)ps->saberInFlight );
		playerCrc.updateI32( ps->viewEntity );
		playerCrc.updateI32( ps->forcePowersActive );
		playerCrc.updateI32( (int32_t)ps->dualSabers );
		playerCrc.updateI32( ps->saber[0].numBlades );
		playerCrc.updateI32( (int32_t)ps->saber[0].blade[0].active );
		playerCrc.updateFloat( ps->saber[0].blade[0].length );
	} else {
		playerCrc.updateU8( 0 );
	}

	df3::Crc32 entCrc;
	const int numEnts = ( ge && ge->num_entities > 0 ) ? ge->num_entities : 0;
	entCrc.updateI32( numEnts );
	int activeCount = 0;
	for ( int i = 0; i < numEnts; ++i ) {
		const gentity_t *ent = SV_GentityNum( i );
		if ( !ent || !ent->inuse ) {
			continue;
		}
		activeCount++;
		entCrc.updateI32( i );
		entCrc.updateI32( (int32_t)ent->linked );
		entCrc.updateI32( ent->svFlags );
		entCrc.updateI32( (int32_t)ent->bmodel );
		entCrc.updateVec3( ent->mins );
		entCrc.updateVec3( ent->maxs );
		entCrc.updateI32( ent->contents );
		entCrc.updateVec3( ent->absmin );
		entCrc.updateVec3( ent->absmax );
		entCrc.updateVec3( ent->currentOrigin );
		entCrc.updateVec3( ent->currentAngles );
		entCrc.updateI32( ent->owner ? ent->owner->s.number : -1 );

		const entityState_t &s = ent->s;
		entCrc.updateI32( s.number );
		entCrc.updateI32( s.eType );
		entCrc.updateI32( s.eFlags );
		SV_HashTrajectory( entCrc, s.pos );
		SV_HashTrajectory( entCrc, s.apos );
		entCrc.updateI64( s.time );
		entCrc.updateI64( s.time2 );
		entCrc.updateVec3( s.origin );
		entCrc.updateVec3( s.origin2 );
		entCrc.updateVec3( s.angles );
		entCrc.updateVec3( s.angles2 );
		entCrc.updateI32( s.otherEntityNum );
		entCrc.updateI32( s.otherEntityNum2 );
		entCrc.updateI32( s.groundEntityNum );
		entCrc.updateI32( s.constantLight );
		entCrc.updateI32( s.loopSound );
		entCrc.updateI32( s.modelindex );
		entCrc.updateI32( s.modelindex2 );
		entCrc.updateI32( s.modelindex3 );
		entCrc.updateI32( s.clientNum );
		entCrc.updateI32( s.frame );
		entCrc.updateI32( s.solid );
		entCrc.updateI32( s.event );
		entCrc.updateI32( s.eventParm );
		entCrc.updateI32( s.powerups );
		entCrc.updateI32( s.weapon );
		entCrc.updateI32( s.legsAnim );
		entCrc.updateI64( s.legsAnimTimer );
		entCrc.updateI32( s.torsoAnim );
		entCrc.updateI64( s.torsoAnimTimer );
		entCrc.updateI32( s.scale );
		entCrc.updateI32( (int32_t)s.saberInFlight );
		entCrc.updateI32( (int32_t)s.saberActive );
	}
	entCrc.updateI32( activeCount );

	df3::Crc32 cfgCrc;
	cfgCrc.updateString( sv_mapname ? sv_mapname->string : "" );
	for ( int s = 0; s < static_cast<int>( df3StateSlot::Count ); ++s ) {
		const df3StateSlot slot = static_cast<df3StateSlot>( s );
		const int cap = DF3_LevelStateCapacity( slot );
		for ( int i = 0; i < cap; ++i ) {
			const std::string &val = sv_levelState.Get( slot, i );
			if ( !val.empty() ) {
				cfgCrc.updateI32( s );
				cfgCrc.updateI32( i );
				cfgCrc.updateString( val.c_str() );
			}
		}
	}

	outPlayer = playerCrc.finish();
	outEntities = entCrc.finish();
	outConfig = cfgCrc.finish();
}

void SV_Frame( int64_t usec ) {
	int64_t	frameUsec;
	int		startTime=0;

	// the menu kills the server with this cvar
	if ( sv_killserver->integer ) {
		SV_Shutdown ("Server was killed.\n");
		Cvar_Set( "sv_killserver", "0" );
		return;
	}

	if ( !com_sv_running->integer ) {
		return;
	}

 	extern void SE_CheckForLanguageUpdates(void);
	SE_CheckForLanguageUpdates();	// will fast-return else load different language if menu changed it

	// allow pause if only the local client is connected
	if ( SV_CheckPaused() ) {
		return;
	}

	// go ahead and let time slip if the server really hitched badly
	if ( usec > DF3_USEC_PER_SEC ) {
		Com_DPrintf( "SV_Frame: Truncating usec of %lld to 1000000\n", (long long)usec );
		usec = DF3_USEC_PER_SEC;
	}

	// if it isn't time for the next frame, do nothing
	{
		const int clampedFps = DF3_ClampSvFps( sv_fps->integer );
		if ( clampedFps != sv_fps->integer ) {
			Cvar_Set( "sv_fps", va( "%i", clampedFps ) );
		}
		int frameMsec = 1000 / clampedFps;
		if ( frameMsec < 1 ) {
			frameMsec = 1;
		}
		frameUsec = (int64_t)frameMsec * DF3_USEC_PER_MSEC;
	}

	// CIN-18: Dev-only cinematic transport (pause / step / seek / storyboard).
	const bool cinDevTransport = ( Cvar_VariableIntegerValue( "devMode" ) != 0 ) &&
		( s_cinTransport.paused || s_cinTransport.seekActive || s_cinStoryboard.active );

	if ( cinDevTransport ) {
		auto runOneSimTick = [&]() {
			sv.time += frameUsec;
			re.G2API_SetTime( sv.time, G2T_SV_TIME );
			ge->RunFrame( sv.time );
			sv.journalTick++;
		};

		if ( s_cinTransport.seekActive ) {
			constexpr int kMaxSeekStepsPerFrame = 250;
			int steps = 0;
			while ( sv.time < s_cinTransport.seekTargetTimeUs && steps < kMaxSeekStepsPerFrame ) {
				runOneSimTick();
				++steps;
			}
			if ( sv.time >= s_cinTransport.seekTargetTimeUs ) {
				s_cinTransport.seekActive = false;
				sv.timeResidual = 0;
			}
		} else if ( s_cinStoryboard.active ) {
			if ( !s_cinStoryboard.waitingRenderFrame ) {
				s_cinStoryboard.waitingRenderFrame = true;
			} else if ( s_cinStoryboard.HasNextTarget() ) {
				const df3::StoryboardShotRecord rec = s_cinStoryboard.MakeCurrentRecord();
				Cbuf_AddText( va( "screenshot_png %s\ndev_dump_frame screenshots/%s\n",
					rec.pngName.c_str(), rec.jsonName.c_str() ) );
				s_cinStoryboard.CommitCurrentShot();
				if ( s_cinStoryboard.HasNextTarget() ) {
					SV_CinStartSeekToMs( s_cinStoryboard.CurrentTargetMs(), false );
				} else {
					const std::string manifest = df3::FormatStoryboardManifestJson(
						s_cinStoryboard.prefix, s_cinStoryboard.scriptName, s_cinStoryboard.captured );
					const std::string manifestPath = "screenshots/" + s_cinStoryboard.prefix + "_manifest.json";
					FS_WriteFile( manifestPath.c_str(), manifest.data(), static_cast<int>( manifest.size() ) );
					Com_Printf( "cin_storyboard: captured %zu shots -> %s\n",
						s_cinStoryboard.captured.size(), manifestPath.c_str() );
					s_cinStoryboard.Reset();
				}
			}
			sv.timeResidual = 0;
		} else if ( s_cinTransport.paused ) {
			if ( s_cinTransport.pendingStepUs > 0 ) {
				int steps = 0;
				while ( s_cinTransport.pendingStepUs > 0 && steps < 25 ) {
					const int64_t take = ( s_cinTransport.pendingStepUs >= frameUsec )
						? frameUsec : s_cinTransport.pendingStepUs;
					s_cinTransport.pendingStepUs -= take;
					runOneSimTick();
					++steps;
				}
			}
			sv.timeResidual = 0;
		}

		SV_CheckTimeouts();
		SV_SendClientMessages();
		return;
	}

	sv.timeResidual += usec;
	if ( sv.timeResidual < frameUsec ) {
		return;
	}

	if ( com_speeds->integer ) {
		startTime = Sys_Milliseconds ();
	}

	// run the game simulation in chunks
	while ( sv.timeResidual >= frameUsec ) {
		sv.timeResidual -= frameUsec;
		sv.time += frameUsec;
		re.G2API_SetTime( sv.time, G2T_SV_TIME );

		// let everything in the world think and move
		ge->RunFrame( sv.time );

		sv.journalTick++;
		int hashStride = 0;
		if ( Com_JournalWorldHashActive( &hashStride )
			&& hashStride > 0
			&& ( sv.journalTick % static_cast<unsigned int>( hashStride ) ) == 0 ) {
			unsigned int crcPlayer = 0, crcEntities = 0, crcConfig = 0;
			SV_ComputeWorldCrc( crcPlayer, crcEntities, crcConfig );
			Com_JournalWorldHash( sv_mapname ? sv_mapname->string : "",
				sv.time, sv.journalTick, crcPlayer, crcEntities, crcConfig );
		}
	}

	if ( com_speeds->integer ) {
		time_game = Sys_Milliseconds () - startTime;
	}

	SG_TestSave();	// returns immediately if not active, used for fake-save-every-cycle to test (mainly) Icarus disk code

	// check timeouts
	SV_CheckTimeouts();

	// send messages back to the clients
	SV_SendClientMessages ();
}

qboolean SV_GetHotReloadViewpos( char *mapName, int mapNameSize, int *serverId, vec3_t origin, vec3_t angles ) {
	if ( sv.state != SS_GAME || !svs.clients ) {
		return qfalse;
	}
	client_t *cl0 = &svs.clients[0];
	if ( cl0->state != CS_ACTIVE || !cl0->gentity || !cl0->gentity->client ) {
		return qfalse;
	}
	if ( mapName && mapNameSize > 0 ) {
		Q_strncpyz( mapName, ( sv_mapname && sv_mapname->string ) ? sv_mapname->string : "", mapNameSize );
	}
	if ( serverId ) {
		*serverId = sv.serverId;
	}
	if ( origin ) {
		VectorCopy( cl0->gentity->client->origin, origin );
	}
	if ( angles ) {
		VectorCopy( cl0->gentity->client->viewangles, angles );
	}
	return qtrue;
}

//============================================================================

