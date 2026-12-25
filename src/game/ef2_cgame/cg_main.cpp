/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Native single-player client game module for Star Trek: Elite Force II
// (FGAME-02 foundation for M4 CGAME-01). Renders live ef2_sv::Ef2Server
// worlds (.dfw), bmodels (*N), and .dfo character/prop models through DF3's
// Vulkan 1.3 renderer and dispatches EF2 audio events to OpenAL Soft.

#include "core/q_shared.h"
#include "engine/api/cg_public.h"
#include "engine/api/datapad.h"
#include "engine/api/hud.h"
#include "engine/api/loadout.h"
#include "render/common/tr_types.h"
#include "client/vmachine.h"
#include "src/server/ef2_server.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{

using SyscallFn = intptr_t (QDECL *)( const intptr_t *args );
SyscallFn gSyscall = nullptr;

intptr_t Trap( intptr_t cmd, intptr_t a1 = 0, intptr_t a2 = 0, intptr_t a3 = 0,
			   intptr_t a4 = 0, intptr_t a5 = 0, intptr_t a6 = 0, intptr_t a7 = 0 )
{
	if ( !gSyscall )
		return 0;
	const intptr_t args[8] = { cmd, a1, a2, a3, a4, a5, a6, a7 };
	return gSyscall( args );
}

intptr_t FloatAsInt( float f )
{
	int32_t i = 0;
	std::memcpy( &i, &f, sizeof( i ) );
	return (intptr_t)i;
}

glconfig_t gGlConfig{};
std::string gLoadedMap;
std::unordered_map<std::string, qhandle_t> gModelCache;
std::unordered_map<std::string, sfxHandle_t> gSoundCache;
std::vector<ef2_sv::EntitySnapshot> gEntScratch;
std::vector<ef2_sv::SoundEvent> gSoundScratch;
vec3_t gLastCamPos = { 0.0f, 0.0f, 0.0f };
vec3_t gLastCamAng = { 0.0f, 0.0f, 0.0f };

std::string NormalizeModelPath( const std::string &raw )
{
	if ( raw.empty() )
		return {};
	if ( raw[0] == '*' )
		return raw;

	std::string s = raw;
	for ( char &c : s )
		c = ( c == '\\' ) ? '/' : (char)std::tolower( (unsigned char)c );
	if ( s.rfind( "models/", 0 ) == 0 )
		s.erase( 0, 7 );
	else if ( s.rfind( "model/", 0 ) == 0 )
		s.erase( 0, 6 );

	const auto stripExt = [&]( const char *ext ) {
		const size_t n = std::strlen( ext );
		if ( s.size() > n && s.compare( s.size() - n, n, ext ) == 0 )
			s.resize( s.size() - n );
	};
	stripExt( ".tik" );
	stripExt( ".dfo" );
	stripExt( ".dfscript" );
	stripExt( ".tan" );
	stripExt( ".skb" );
	stripExt( ".skm" );
	return "model/" + s + ".dfo";
}

qhandle_t ResolveModelHandle( const std::string &path )
{
	if ( path.empty() )
		return 0;
	const std::string key = NormalizeModelPath( path );
	auto it = gModelCache.find( key );
	if ( it != gModelCache.end() )
		return it->second;
	const qhandle_t h = (qhandle_t)Trap( CG_R_REGISTERMODEL, (intptr_t)key.c_str() );
	gModelCache.emplace( key, h );
	return h;
}

sfxHandle_t ResolveSoundHandle( const std::string &path )
{
	if ( path.empty() )
		return 0;
	auto it = gSoundCache.find( path );
	if ( it != gSoundCache.end() )
		return it->second;
	const sfxHandle_t h = (sfxHandle_t)Trap( CG_S_REGISTERSOUND, (intptr_t)path.c_str() );
	gSoundCache.emplace( path, h );
	return h;
}

void Ef2Cg_Init()
{
	gModelCache.clear();
	gSoundCache.clear();
	Trap( CG_GETGLCONFIG, (intptr_t)&gGlConfig );

	std::string mapName;
	if ( ef2_sv::Ef2Server *sv = ef2_sv::ActiveServer(); sv && sv->IsMapLoaded() )
		mapName = sv->GetStats().mapName;

	if ( !mapName.empty() )
	{
		gLoadedMap = mapName;
		const std::string worldPath = "level/" + mapName + ".dfw";
		Trap( CG_R_LOADWORLDMAP, (intptr_t)worldPath.c_str() );
	}
}

void Ef2Cg_Shutdown()
{
	gModelCache.clear();
	gSoundCache.clear();
	gLoadedMap.clear();
}

void Ef2Cg_DrawActiveFrame( int64_t serverTimeUs )
{
	Trap( CG_GETGLCONFIG, (intptr_t)&gGlConfig );
	Trap( CG_R_CLEARSCENE );

	ef2_sv::Ef2Server *sv = ef2_sv::ActiveServer();
	if ( !sv || !sv->IsMapLoaded() )
		return;

	ef2_sv::PlayerSnapshot ps;
	sv->GetPlayerSnapshot( ps );

	refdef_t rd{};
	rd.x = 0;
	rd.y = 0;
	rd.width = gGlConfig.vidWidth > 0 ? gGlConfig.vidWidth : 1280;
	rd.height = gGlConfig.vidHeight > 0 ? gGlConfig.vidHeight : 720;
	rd.time = serverTimeUs;

	vec3_t viewOrg = { 0.0f, 0.0f, 64.0f };
	vec3_t viewAng = { 0.0f, 0.0f, 0.0f };
	float fovX = 80.0f;

	if ( ps.valid )
	{
		fovX = std::clamp( ps.fov, 20.0f, 130.0f );
		if ( ps.useCamera )
		{
			VectorCopy( ps.cameraOrigin, viewOrg );
			VectorCopy( ps.cameraAngles, viewAng );
		}
		else
		{
			VectorCopy( ps.origin, viewOrg );
			viewOrg[2] += ps.viewheight;
			VectorCopy( ps.viewangles, viewAng );
		}
	}

	VectorCopy( viewOrg, gLastCamPos );
	VectorCopy( viewAng, gLastCamAng );
	VectorCopy( viewOrg, rd.vieworg );
	AnglesToAxis( viewAng, rd.viewaxis );

	// Compute vertical FOV from horizontal FOV and viewport aspect ratio.
	const float aspect = (float)rd.width / (float)std::max( 1, rd.height );
	const float radX = fovX * ( 3.1415926535f / 180.0f );
	const float radY = 2.0f * std::atan( std::tan( radX * 0.5f ) / aspect );
	rd.fov_x = fovX;
	rd.fov_y = radY * ( 180.0f / 3.1415926535f );
	std::memset( rd.areamask, 0xFF, sizeof( rd.areamask ) );

	// Submit all visible EF2 entities (inline bmodels *N and .dfo models).
	sv->CollectActiveEntities( gEntScratch );
	for ( const auto &e : gEntScratch )
	{
		if ( e.hidden )
			continue;
		if ( e.number == 0 && ps.valid && !ps.useCamera )
			continue;
		if ( e.modelPath.empty() )
			continue;

		const qhandle_t hModel = ResolveModelHandle( e.modelPath );
		if ( hModel <= 0 )
			continue;

		refEntity_t ent{};
		ent.reType = RT_MODEL;
		ent.hModel = hModel;
		VectorCopy( e.origin, ent.origin );
		VectorCopy( e.origin, ent.oldorigin );
		AnglesToAxis( e.angles, ent.axis );
		if ( e.scale > 0.0f && std::fabs( e.scale - 1.0f ) > 1e-4f )
		{
			VectorScale( ent.axis[0], e.scale, ent.axis[0] );
			VectorScale( ent.axis[1], e.scale, ent.axis[1] );
			VectorScale( ent.axis[2], e.scale, ent.axis[2] );
			ent.nonNormalizedAxes = qtrue;
		}
		ent.frame = e.frame;
		ent.oldframe = e.frame;
		ent.shaderRGBA[0] = 255;
		ent.shaderRGBA[1] = 255;
		ent.shaderRGBA[2] = 255;
		ent.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
		Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&ent );
	}

	// Dispatch EF2 spatial/local sounds into OpenAL Soft.
	Trap( CG_S_RESPATIALIZE, 0, (intptr_t)rd.vieworg, (intptr_t)rd.viewaxis, 0 );
	sv->DrainSoundEvents( gSoundScratch );
	for ( const auto &sev : gSoundScratch )
	{
		const sfxHandle_t sfx = ResolveSoundHandle( sev.soundPath );
		if ( sfx <= 0 )
			continue;
		if ( sev.hasOrigin )
		{
			vec3_t org = { sev.origin[0], sev.origin[1], sev.origin[2] };
			Trap( CG_S_STARTSOUND, (intptr_t)org, (intptr_t)sev.entityNum, (intptr_t)sev.channel, (intptr_t)sfx );
		}
		else
		{
			Trap( CG_S_STARTLOCALSOUND, (intptr_t)sfx, (intptr_t)sev.channel );
		}
	}

	Trap( CG_R_RENDERSCENE, (intptr_t)&rd );
}

void Ef2Cg_FillHudState( hudState_t *hud )
{
	if ( !hud )
		return;
	std::memset( hud, 0, sizeof( *hud ) );
	hud->version = HUD_STATE_VERSION;
	hud->mode = 1; // HUD_FOOT
	hud->ammo = HUD_AMMO_NONE;

	ef2_sv::Ef2Server *sv = ef2_sv::ActiveServer();
	ef2_sv::PlayerSnapshot ps;
	if ( sv && sv->GetPlayerSnapshot( ps ) && ps.valid )
	{
		hud->health = ps.health;
		hud->maxHealth = 100;
		hud->armor = ps.armor;
		int yaw = (int)std::fmod( ps.viewangles[1], 360.0f );
		if ( yaw < 0 ) yaw += 360;
		hud->viewYaw = yaw;
	}
}

} // namespace

extern "C" void QDECL dllEntry( intptr_t (QDECL *syscallptr)( const intptr_t *args ) )
{
	gSyscall = syscallptr;
}

extern "C" intptr_t QDECL vmMain( int command, intptr_t arg0, intptr_t arg1, intptr_t arg2,
								  intptr_t arg3, intptr_t arg4, intptr_t arg5, intptr_t arg6, intptr_t arg7 )
{
	(void)arg1; (void)arg2; (void)arg3; (void)arg4; (void)arg5; (void)arg6; (void)arg7;
	switch ( command )
	{
	case CG_INIT:
		Ef2Cg_Init();
		return 0;

	case CG_SHUTDOWN:
		Ef2Cg_Shutdown();
		return 0;

	case CG_CONSOLE_COMMAND:
		return 0;

	case CG_DRAW_ACTIVE_FRAME:
		Ef2Cg_DrawActiveFrame( (int64_t)arg0 );
		return 0;

	case CG_CROSSHAIR_PLAYER:
		return -1;

	case CG_CAMERA_POS:
		if ( arg0 )
			VectorCopy( gLastCamPos, reinterpret_cast<float *>( arg0 ) );
		return 0;

	case CG_CAMERA_ANG:
		if ( arg0 )
			VectorCopy( gLastCamAng, reinterpret_cast<float *>( arg0 ) );
		return 0;

	case CG_GET_HUD_STATE:
		Ef2Cg_FillHudState( reinterpret_cast<hudState_t *>( arg0 ) );
		return 1;

	case CG_GET_DATAPAD_STATE:
		if ( arg0 )
			std::memset( reinterpret_cast<void *>( arg0 ), 0, sizeof( datapadState_t ) );
		return 1;

	case CG_GET_LOADOUT:
		if ( arg0 )
			std::memset( reinterpret_cast<void *>( arg0 ), 0, sizeof( loadout_t ) );
		return 1;

	case CG_SET_LOADOUT:
		return 1;

	default:
		return 0;
	}
}
