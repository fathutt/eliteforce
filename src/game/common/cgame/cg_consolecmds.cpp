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

// cg_consolecmds.c -- text commands typed in at the local console, or
// executed by a key binding

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. Enforced by tools/ci/check_game_shared.py.
#include "cgame/cg_local.h"
#include "sim/g_battery_charge.h"
#include "cgame/cg_media.h"	//just for cgs....
#include "cgame/FxScheduler.h"
#include "cgame/FxUtil.h"
#include "cgame/cg_commands.h"
#include "cgame/cg_camera.h"
#include "core/frame_inspector.h"
#include "script/game_script.h"

extern qboolean	player_locked;
extern void CMD_CGCam_Disable( void );
void CG_NextInventory_f( void );
void CG_PrevInventory_f( void );
void CG_NextForcePower_f( void );
void CG_PrevForcePower_f( void );

/*
=============
CG_Viewpos_f

Debugging command to print the current position
=============
*/
static void CG_Viewpos_f (void) {
	CG_Printf ("%s (%i %i %i) : %i\n", cgs.mapname, (int)cg.refdef.vieworg[0],
		(int)cg.refdef.vieworg[1], (int)cg.refdef.vieworg[2],
		(int)cg.refdefViewAngles[YAW]);
}

static int s_writeCamNum = 0;

void CG_ResetConsoleCmdsState( void )
{
	s_writeCamNum = 0;
}

void CG_WriteCam_f (void)
{
	char	text[1024];
	const char	*targetname;

	s_writeCamNum++;

	targetname = CG_Argv(1);

	if( !targetname || !targetname[0] )
	{
		targetname = "nameme!";
	}

	CG_Printf( "Camera #%d ('%s') written to: ", s_writeCamNum, targetname );
	Com_sprintf( text, sizeof(text), "//entity %d\n{\n\"classname\"	\"ref_tag\"\n\"targetname\"	\"%s\"\n\"origin\" \"%i %i %i\"\n\"angles\" \"%i %i %i\"\n\"fov\" \"%i\"\n}\n", s_writeCamNum, targetname, (int)cg.refdef.vieworg[0], (int)cg.refdef.vieworg[1], (int)cg.refdef.vieworg[2], (int)cg.refdefViewAngles[0], (int)cg.refdefViewAngles[1], (int)cg.refdefViewAngles[2], cg_fov.integer );
	gi.WriteCam( text );
}

void Lock_Disable ( void )
{
	player_locked = qfalse;
}

extern float cg_zoomFov;	//from cg_view.cpp

static void CG_RestoreSaberAfterBinoculars( void )
{
	if ( cg.weaponSelect == WP_NONE && cg.snap && ( cg.snap->ps.stats[STAT_WEAPONS] & ( 1 << WP_SABER ) ) )
	{
		cg.weaponSelect = WP_SABER;
	}
}

static bool CG_CanActivateVisor( void )
{
	if ( in_camera || !cg.snap )
	{
		return false;
	}
	if ( ( cg.snap->ps.saber[0].Active() && cg.snap->ps.saberInFlight ) || cg.snap->ps.stats[STAT_HEALTH] <= 0 )
	{
		return false;
	}
	if ( cg.snap->ps.viewEntity || ( cg_entities[cg.snap->ps.clientNum].currentState.eFlags & EF_LOCKED_TO_WEAPON ) )
	{
		return false;
	}
	const bool alreadyUsingOptics = ( cg.zoomMode == 1 || cg.zoomMode == 3 || cg.zoomMode == 4 );
	if ( !alreadyUsingOptics && !DF3_BatteryCanActivate( cg.snap->ps.batteryCharge ) )
	{
		return false;
	}
	return cg.snap->ps.batteryCharge > 0;
}

static void CG_ApplyVisorFov( void )
{
	if ( cg.overrides.active & CG_OVERRIDE_FOV )
	{
		cg_zoomFov = cg.overrides.fov;
	}
	else
	{
		cg_zoomFov = cg_fov.value; // visors (NVG / Thermal) do not zoom FOV
	}
}

void CG_ToggleBinoculars( void )
{
	if ( in_camera || !cg.snap )
	{
		return;
	}

	// ITM-02 / ITM-03: unified device cycles Off(0) -> Binoculars(1) -> Night Vision(3) -> Thermal(4) -> Off(0).
	if ( cg.zoomMode == 0 || cg.zoomMode == 2 )
	{
		if ( !CG_CanActivateVisor() )
		{
			return;
		}
		cg.zoomMode = 1;
		cg.zoomLocked = qfalse;
		if ( cg.weaponSelect == WP_SABER )
		{
			cg.weaponSelect = WP_NONE;
		}
		cg_zoomFov = 40.0f;
		cgi_S_StartSound( nullptr, cg.snap->ps.clientNum, CHAN_AUTO, cgs.media.zoomStart );
	}
	else if ( cg.zoomMode == 1 )
	{
		if ( !CG_CanActivateVisor() )
		{
			cg.zoomMode = 0;
			cg.zoomTime = cg.time;
			CG_RestoreSaberAfterBinoculars();
			cgi_S_StartSound( nullptr, cg.snap->ps.clientNum, CHAN_AUTO, cgs.media.zoomEnd );
			return;
		}
		cg.zoomMode = 3;
		cg.zoomLocked = qfalse;
		CG_RestoreSaberAfterBinoculars();
		CG_ApplyVisorFov();
		cgi_S_StartSound( nullptr, cg.snap->ps.clientNum, CHAN_AUTO, cgs.media.zoomStart );
	}
	else if ( cg.zoomMode == 3 )
	{
		if ( !CG_CanActivateVisor() )
		{
			cg.zoomMode = 0;
			cg.zoomTime = cg.time;
			cgi_S_StartSound( nullptr, cg.snap->ps.clientNum, CHAN_AUTO, cgs.media.zoomEnd );
			return;
		}
		cg.zoomMode = 4;
		cg.zoomLocked = qfalse;
		CG_ApplyVisorFov();
		cgi_S_StartSound( nullptr, cg.snap->ps.clientNum, CHAN_AUTO, cgs.media.zoomStart );
	}
	else
	{
		cg.zoomMode = 0;
		cg.zoomTime = cg.time;
		CG_RestoreSaberAfterBinoculars();
		cgi_S_StartSound( nullptr, cg.snap->ps.clientNum, CHAN_AUTO, cgs.media.zoomEnd );
	}
}

void CG_ToggleLAGoggles( void )
{
	if ( in_camera || !cg.snap )
	{
		return;
	}

	if ( cg.zoomMode != 3 )
	{
		if ( !CG_CanActivateVisor() )
		{
			return;
		}
		if ( cg.zoomMode == 1 )
		{
			CG_RestoreSaberAfterBinoculars();
		}
		cg.zoomMode = 3;
		cg.zoomLocked = qfalse;
		CG_ApplyVisorFov();
		cgi_S_StartSound( nullptr, cg.snap->ps.clientNum, CHAN_AUTO, cgs.media.zoomStart );
	}
	else
	{
		cg.zoomMode = 0;
		cg.zoomTime = cg.time;
		cgi_S_StartSound( nullptr, cg.snap->ps.clientNum, CHAN_AUTO, cgs.media.zoomEnd );
	}
}

void CG_ToggleThermalVisor( void )
{
	if ( in_camera || !cg.snap )
	{
		return;
	}

	if ( cg.zoomMode != 4 )
	{
		if ( !CG_CanActivateVisor() )
		{
			return;
		}
		if ( cg.zoomMode == 1 )
		{
			CG_RestoreSaberAfterBinoculars();
		}
		cg.zoomMode = 4;
		cg.zoomLocked = qfalse;
		CG_ApplyVisorFov();
		cgi_S_StartSound( nullptr, cg.snap->ps.clientNum, CHAN_AUTO, cgs.media.zoomStart );
	}
	else
	{
		cg.zoomMode = 0;
		cg.zoomTime = cg.time;
		cgi_S_StartSound( nullptr, cg.snap->ps.clientNum, CHAN_AUTO, cgs.media.zoomEnd );
	}
}

/*
=================
loadhud IS GONE.

This command reloaded the head-up display's .menu files, which this module used
to parse. When the parsing moved to the engine the command moved with it, into
cl_hudlayout.cpp. Nothing reads a layout file now - rml/hud.rml and
rml/select.rml carry their own geometry - so there is nothing left for the
command to reload, and the reader it lived in has gone. "vid_restart" reloads
the documents.
=================
*/

/*
=================
fx_census [name]

How many effect primitives are alive right now, by the effect they came from -
a statement about the world rather than about a frame (RG-26). With a name,
every registered effect whose name contains it, nought included; without, every
effect that has any. The lane that fires one repeater bolt at two frame rates
reads this.
=================
*/
void FX_Census_f( void )
{
	const int	maxId = theFxScheduler.MaxEffectId() + 1;
	std::vector<int> counts( static_cast<size_t>( maxId ), 0 );
	const int	total = FX_Census( counts.data(), maxId );
	const char	*only = ( cgi_Argc() > 1 ) ? CG_Argv( 1 ) : nullptr;
	int			matched = 0;

	for ( int id = 1; id < maxId; id++ )
	{
		const char *name = theFxScheduler.EffectName( id );

		if ( !name[0] || ( only ? !Q_stristr( name, only ) : counts[id] == 0 ) )
		{
			continue;
		}
		CG_Printf( "fx_census: %s %d\n", name, counts[id] );
		matched++;
	}

	if ( only && !matched )
	{
		CG_Printf( "fx_census: %s is not a registered effect\n", only );
	}
	CG_Printf( "fx_census: total %d, %d of no known effect\n", total, counts[0] );
}

/*
=================
CG_DevDumpFrame_f (ENG-22)

Exports a structured JSON frame snapshot (camera, DoF, exposure/EV,
renderer counters/VRAM, active cinematic, and 2D projected actor bboxes).
=================
*/
void CG_DevDumpFrame_f( void )
{
	if ( !gi.Cvar_VariableIntegerValue( "devMode" ) )
	{
		CG_Printf( "dev_dump_frame requires devMode 1.\n" );
		return;
	}

	std::string outPath = "screenshots/frame_dump.json";
	if ( cgi_Argc() >= 2 )
	{
		const char *arg = CG_Argv( 1 );
		if ( arg && arg[0] )
		{
			if ( strstr( arg, ".." ) || arg[0] == '/' || arg[0] == '\\' || strchr( arg, ':' ) )
			{
				CG_Printf( S_COLOR_RED "dev_dump_frame: invalid relative path '%s'\n", arg );
				return;
			}
			outPath = arg;
			for ( char &c : outPath )
			{
				if ( c == '\\' )
					c = '/';
			}
		}
	}

	df3::FrameDump dump;
	dump.mapName = cgs.mapname;
	dump.timeMs  = DF3_UsToMs( cg.time );

	dump.camera.origin[0] = cg.refdef.vieworg[0];
	dump.camera.origin[1] = cg.refdef.vieworg[1];
	dump.camera.origin[2] = cg.refdef.vieworg[2];

	vec3_t viewAngles = { 0.0f, 0.0f, 0.0f };
	if ( in_camera )
	{
		VectorCopy( client_camera.angles, viewAngles );
	}
	else
	{
		VectorCopy( cg.refdefViewAngles, viewAngles );
	}
	dump.camera.angles[0] = viewAngles[0];
	dump.camera.angles[1] = viewAngles[1];
	dump.camera.angles[2] = viewAngles[2];

	for ( int r = 0; r < 3; ++r )
	{
		for ( int c = 0; c < 3; ++c )
		{
			dump.camera.axis[r][c] = cg.refdef.viewaxis[r][c];
		}
	}
	// Fallback if viewaxis was not initialized yet (e.g. before first RenderScene).
	if ( VectorLengthSquared( cg.refdef.viewaxis[0] ) < 0.01f )
	{
		df3::ComputeBasisFromQuakeAngles( dump.camera.angles, dump.camera.axis );
	}

	dump.camera.fovX          = cg.refdef.fov_x > 0.1f ? cg.refdef.fov_x : 80.0f;
	dump.camera.fovY          = cg.refdef.fov_y > 0.1f ? cg.refdef.fov_y : 50.0f;
	dump.camera.viewWidth     = cg.refdef.width > 0 ? cg.refdef.width : cgs.glconfig.vidWidth;
	dump.camera.viewHeight    = cg.refdef.height > 0 ? cg.refdef.height : cgs.glconfig.vidHeight;
	dump.camera.inCinematic   = in_camera;
	dump.camera.dofEnable     = ( cg.refdef.dofEnable != qfalse );
	dump.camera.dofFocusDist  = cg.refdef.dofFocusDist;
	dump.camera.dofFocusRange = cg.refdef.dofFocusRange;
	dump.camera.dofAperture   = cg.refdef.dofAperture;
	dump.camera.dofMaxBlur    = cg.refdef.dofMaxBlur;

	df3FrameTelemetry_t rtel = {};
	cgi_R_GetFrameTelemetry( &rtel );
	dump.renderer.exposure        = rtel.exposure;
	dump.renderer.exposureEV      = df3::ComputeExposureEV( rtel.exposure );
	dump.renderer.exposureKnown   = ( rtel.exposureKnown != qfalse );
	dump.renderer.drawShaders     = rtel.drawShaders;
	dump.renderer.drawSurfaces    = rtel.drawSurfaces;
	dump.renderer.drawVertices    = rtel.drawVertices;
	dump.renderer.drawTriangles   = rtel.drawTriangles;
	dump.renderer.vramUsageBytes  = rtel.vramUsageBytes;
	dump.renderer.vramBudgetBytes = rtel.vramBudgetBytes;
	dump.renderer.debugViewMode   = rtel.debugViewMode;
	dump.renderer.debugViewName   = rtel.debugViewName[0] ? rtel.debugViewName : "off";
	dump.renderer.frameCount      = rtel.frameCount;
	dump.renderer.iblActive       = ( rtel.iblActive != qfalse );

	dump.cinematic.active = in_camera;
	df3::script::GetCinematicStatus( dump.cinematic.scriptName, dump.cinematic.elapsedMs );
	dump.cinematic.paused = ( gi.Cvar_VariableIntegerValue( "sv_cinPaused" ) != 0 );

	for ( int i = 0; i < MAX_GENTITIES; ++i )
	{
		const gentity_t &ent = g_entities[i];
		if ( !ent.inuse )
		{
			continue;
		}
		const bool isActor = ( i == 0 ) || ( ent.client != nullptr ) || ( ent.NPC != nullptr );
		const bool isNamedScriptEnt = ( ent.script_targetname && ent.script_targetname[0] &&
			( ent.s.modelindex != 0 || ent.ghoul2.size() > 0 ) );
		if ( !isActor && !isNamedScriptEnt )
		{
			continue;
		}

		df3::FrameActorBox box;
		box.entNum    = i;
		box.isPlayer  = ( i == 0 );
		box.health    = ent.health;
		box.classname = ent.classname ? ent.classname : "";
		if ( ent.script_targetname && ent.script_targetname[0] )
			box.name = ent.script_targetname;
		else if ( ent.targetname && ent.targetname[0] )
			box.name = ent.targetname;
		else if ( ent.NPC_type && ent.NPC_type[0] )
			box.name = ent.NPC_type;
		else
			box.name = ( i == 0 ) ? "player" : box.classname;

		const centity_t &cent = cg_entities[i];
		const vec3_t &org = !VectorCompare( vec3_origin, cent.lerpOrigin )
			? cent.lerpOrigin : ent.currentOrigin;
		box.origin[0] = org[0];
		box.origin[1] = org[1];
		box.origin[2] = org[2];
		box.distance  = Distance( cg.refdef.vieworg, org );

		float mins[3], maxs[3];
		if ( VectorCompare( ent.absmin, ent.absmax ) )
		{
			mins[0] = org[0] - 16.0f; mins[1] = org[1] - 16.0f; mins[2] = org[2] - 24.0f;
			maxs[0] = org[0] + 16.0f; maxs[1] = org[1] + 16.0f; maxs[2] = org[2] + 40.0f;
		}
		else
		{
			for ( int k = 0; k < 3; ++k )
			{
				const float delta = org[k] - ent.currentOrigin[k];
				mins[k] = ent.absmin[k] + delta;
				maxs[k] = ent.absmax[k] + delta;
			}
		}

		df3::ProjectAabbToScreen( dump.camera, mins, maxs, box );
		dump.actors.push_back( std::move( box ) );
	}

	const std::string json = df3::FormatFrameDumpJson( dump );
	fileHandle_t fh = 0;
	cgi_FS_FOpenFile( outPath.c_str(), &fh, FS_WRITE );
	if ( !fh )
	{
		CG_Printf( S_COLOR_RED "dev_dump_frame: failed to open '%s' for writing\n", outPath.c_str() );
		return;
	}
	cgi_FS_Write( json.data(), static_cast<int>( json.size() ), fh );
	cgi_FS_FCloseFile( fh );
	CG_Printf( "dev_dump_frame: wrote %s (%zu bytes, %zu actors)\n",
		outPath.c_str(), json.size(), dump.actors.size() );
}

int cmdcmp( const void *a, const void *b ) {
	return Q_stricmp( (const char *)a, ((consoleCommand_t*)b)->cmd );
}


static const size_t numCommands = ARRAY_LEN( DF3_CG_COMMANDS );

/*
=================
CG_ConsoleCommand

The string has been tokenized and can be retrieved with
Cmd_Argc() / Cmd_Argv()
=================
*/
qboolean CG_ConsoleCommand( void ) {
	const consoleCommand_t	*command = nullptr;

	command = (const consoleCommand_t *)Q_LinearSearch( CG_Argv( 0 ), (void *)DF3_CG_COMMANDS,
			numCommands, sizeof( DF3_CG_COMMANDS[0] ), cmdcmp );

	if ( !command )
		return qfalse;

	command->func();
	return qtrue;
}

static const size_t numgcmds = ARRAY_LEN( DF3_GAME_COMMANDS );

/*
=================
CG_InitConsoleCommands

Let the client system know about all of our commands
so it can perform tab completion
=================
*/
void CG_InitConsoleCommands( void ) {
	size_t i;

	for ( i = 0 ; i < numCommands ; i++ )
		cgi_AddCommand( DF3_CG_COMMANDS[i].cmd );

	//
	// the game server will interpret these commands, which will be automatically
	// forwarded to the server after they are not recognized locally
	//
	for( i = 0; i < numgcmds; i++ )
		cgi_AddCommand( DF3_GAME_COMMANDS[i] );
}
