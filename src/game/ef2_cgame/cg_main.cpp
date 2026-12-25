/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Native single-player client game module for Star Trek: Elite Force II (CGAME-01).
// Features:
//   - Live .dfw world rendering with real BSP area-portal visibility masks
//   - GPU-skinned skeletal .dfo animation (legs + torso + bone controllers) & morphs
//   - Entity tag attachment hierarchy (weapons/props attached to character hands/tags)
//   - First-person viewmodel rendering (RF_DEPTHHACK | RF_FIRST_PERSON + walk bob)
//   - Beams (ET_BEAM / ET_MULTIBEAM), sprites (ET_SPRITE), dynamic lights, decals
//   - Tricorder viewmodes (RDF_ForceSightOn / RF_FORCE_SIGHT + screen tint)
//   - Screen blends (ps.blend fade/damage), cinematic letterbox bars, OpenAL SFX/dialog

#include "core/q_shared.h"
#include "engine/api/cg_public.h"
#include "engine/api/datapad.h"
#include "engine/api/hud.h"
#include "engine/api/loadout.h"
#include "render/common/tr_types.h"
#include "client/vmachine.h"
#include "src/asset/dfo_anim.h"
#include "src/asset/dfo_model_def.h"
#include "src/server/ef2_server.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{

// EF2 entityType_t values (from src/game/ef2/game/bg_public.h).
constexpr int kEf2EtBeam = 6;
constexpr int kEf2EtMultiBeam = 7;
constexpr int kEf2EtSprite = 8;
constexpr int kEf2EtDecal = 16;
constexpr int kEf2RfSkyOrigin = 1 << 13; // RF_SKYORIGIN (src/game/ef2/game/q_shared.h)
constexpr int kEf2EntNone = 1023;
constexpr int kEf2TagMask = 0xFF;
constexpr int kEf2AnimMask = 0x7FF; // EF2 packs ANIM_TOGGLEBIT in upper bits

using SyscallFn = intptr_t (QDECL *)( const intptr_t *args );
SyscallFn gSyscall = nullptr;

intptr_t Trap( intptr_t cmd, intptr_t a1 = 0, intptr_t a2 = 0, intptr_t a3 = 0,
			   intptr_t a4 = 0, intptr_t a5 = 0, intptr_t a6 = 0, intptr_t a7 = 0,
			   intptr_t a8 = 0, intptr_t a9 = 0 )
{
	if ( !gSyscall )
		return 0;
	const intptr_t args[10] = { cmd, a1, a2, a3, a4, a5, a6, a7, a8, a9 };
	return gSyscall( args );
}

intptr_t FloatAsInt( float f )
{
	int32_t i = 0;
	std::memcpy( &i, &f, sizeof( i ) );
	return (intptr_t)i;
}

glconfig_t gGlConfig{};
qhandle_t gWhiteShader = 0;
std::string gLoadedMap;
std::unordered_map<std::string, qhandle_t> gModelCache;
std::unordered_map<std::string, sfxHandle_t> gSoundCache;
std::vector<ef2_sv::EntitySnapshot> gEntScratch;
std::vector<ef2_sv::SoundEvent> gSoundScratch;
vec3_t gLastCamPos = { 0.0f, 0.0f, 0.0f };
vec3_t gLastCamAng = { 0.0f, 0.0f, 0.0f };

// Per-frame evaluated pose buffers (deque preserves element pointers until RenderScene).
std::deque<std::vector<float>> gFrameSkinArena;
std::deque<std::vector<float>> gFrameMorphArena;

struct ResolvedEntXform
{
	vec3_t origin = { 0.0f, 0.0f, 0.0f };
	vec3_t axis[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	float scale = 1.0f;
	int modelIndex = 0;
	int anim = 0;
	int frame = 0;
	int torsoAnim = 0;
	int torsoFrame = 0;
	std::vector<dfo_anim::Mat3x4> worldBones;
	bool valid = false;
};
std::unordered_map<int, ResolvedEntXform> gResolvedParents;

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
	std::string low = path;
	for ( char &c : low )
		c = ( c == '\\' ) ? '/' : (char)std::tolower( (unsigned char)c );
	auto it = gSoundCache.find( low );
	if ( it != gSoundCache.end() )
		return it->second;
	const sfxHandle_t h = (sfxHandle_t)Trap( CG_S_REGISTERSOUND, (intptr_t)low.c_str() );
	gSoundCache.emplace( low, h );
	return h;
}

void MulAxis3x3( const vec3_t a[3], const vec3_t b[3], vec3_t out[3] )
{
	for ( int r = 0; r < 3; ++r )
	{
		for ( int c = 0; c < 3; ++c )
		{
			out[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c];
		}
	}
}

void TransformByAxis( const vec3_t localPt, const vec3_t origin, const vec3_t axis[3], float scale, vec3_t out )
{
	for ( int c = 0; c < 3; ++c )
	{
		out[c] = origin[c] + ( localPt[0] * axis[0][c] + localPt[1] * axis[1][c] + localPt[2] * axis[2][c] ) * scale;
	}
}

void EvaluateEntityPose( ef2_sv::Ef2Server &sv,
						 const ef2_sv::EntitySnapshot &e,
						 int modelIdx,
						 refEntity_t &outRe,
						 std::vector<dfo_anim::Mat3x4> *outWorldBones )
{
	if ( modelIdx <= 0 )
		return;
	const dfo_model::ModelDef *md = sv.Models().GetModel( modelIdx );
	if ( !md )
		return;

	const int legsAnim = e.anim & kEf2AnimMask;
	const int torsoAnim = e.torsoAnim & kEf2AnimMask;
	const bool hasTorso = torsoAnim > 0 && torsoAnim < md->NumAnims();

	sv.EnsureModelAnimLoaded( modelIdx, legsAnim );
	if ( hasTorso )
		sv.EnsureModelAnimLoaded( modelIdx, torsoAnim );

	if ( !md->skeleton.nodes.empty() )
	{
		dfo_model::BoneOverride overrides[ef2_sv::EntitySnapshot::kMaxBoneControllers];
		int numOver = 0;
		for ( int i = 0; i < ef2_sv::EntitySnapshot::kMaxBoneControllers; ++i )
		{
			if ( e.boneTag[i] >= 0 )
			{
				overrides[numOver].boneIndex = e.boneTag[i];
				for ( int k = 0; k < 4; ++k )
					overrides[numOver].quat[k] = e.boneQuat[i][k];
				++numOver;
			}
		}

		std::vector<dfo_anim::Mat3x4> skinMats;
		if ( md->EvaluatePoseAndSkin( legsAnim, e.frame, outWorldBones, &skinMats,
									  numOver > 0 ? overrides : nullptr, numOver,
									  true, hasTorso, torsoAnim, e.torsoFrame ) &&
			 !skinMats.empty() )
		{
			gFrameSkinArena.emplace_back( skinMats.size() * 12u );
			std::vector<float> &buf = gFrameSkinArena.back();
			for ( size_t b = 0; b < skinMats.size(); ++b )
				std::memcpy( buf.data() + b * 12u, skinMats[b].m, sizeof( float ) * 12u );
			outRe.dfoSkinMatrices = buf.data();
			outRe.numDfoBones = (int)skinMats.size();
		}
	}

	// Evaluate EF2 morph controllers (facial expressions, damage morphs, TAN frames).
	const int numMorphs = md->NumMorphs();
	if ( numMorphs > 0 )
	{
		bool anyNonZero = false;
		std::vector<float> weights( (size_t)numMorphs, 0.0f );
		for ( int m = 0; m < ef2_sv::EntitySnapshot::kMaxMorphControllers; ++m )
		{
			const int idx = e.morphIndex[m];
			if ( idx >= 0 && idx < numMorphs && std::fabs( e.morphPercent[m] ) > 1e-4f )
			{
				weights[(size_t)idx] = std::clamp( e.morphPercent[m], 0.0f, 1.0f );
				anyNonZero = true;
			}
		}
		if ( anyNonZero )
		{
			gFrameMorphArena.push_back( std::move( weights ) );
			outRe.dfoMorphWeights = gFrameMorphArena.back().data();
			outRe.numDfoMorphs = numMorphs;
		}
	}
}

void SubmitBeamEntity( const ef2_sv::EntitySnapshot &e )
{
	refEntity_t beam{};
	beam.reType = RT_BEAM;
	beam.customShader = gWhiteShader;
	VectorCopy( e.origin, beam.origin );
	VectorCopy( e.origin2, beam.oldorigin );
	beam.frame = std::max( 1, (int)( e.scale * 4.0f ) );
	if ( e.constantLight != 0 )
	{
		beam.shaderRGBA[0] = (byte)( e.constantLight & 0xFFu );
		beam.shaderRGBA[1] = (byte)( ( e.constantLight >> 8 ) & 0xFFu );
		beam.shaderRGBA[2] = (byte)( ( e.constantLight >> 16 ) & 0xFFu );
	}
	else
	{
		beam.shaderRGBA[0] = 255;
		beam.shaderRGBA[1] = 190;
		beam.shaderRGBA[2] = 90;
	}
	beam.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 32, 255 );
	Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&beam );
}

void SubmitEntityDLight( const ef2_sv::EntitySnapshot &e )
{
	if ( e.constantLight == 0 )
		return;
	const float r = (float)( e.constantLight & 0xFFu ) / 255.0f;
	const float g = (float)( ( e.constantLight >> 8 ) & 0xFFu ) / 255.0f;
	const float b = (float)( ( e.constantLight >> 16 ) & 0xFFu ) / 255.0f;
	const float intensity = (float)( ( e.constantLight >> 24 ) & 0xFFu ) * 4.0f;
	if ( intensity > 1.0f )
	{
		vec3_t org = { e.origin[0], e.origin[1], e.origin[2] };
		Trap( CG_R_ADDLIGHTTOSCENE, (intptr_t)org, FloatAsInt( intensity ),
			  FloatAsInt( r ), FloatAsInt( g ), FloatAsInt( b ) );
	}
}

void Draw2DOverlays( const ef2_sv::PlayerSnapshot &ps )
{
	if ( !gWhiteShader )
		return;
	const float w = (float)( gGlConfig.vidWidth > 0 ? gGlConfig.vidWidth : 1280 );
	const float h = (float)( gGlConfig.vidHeight > 0 ? gGlConfig.vidHeight : 720 );

	// Screen blend (ps.blend fade in/out, damage flash, underwater/teleporter tint).
	if ( ps.blend[3] > 0.005f )
	{
		float rgba[4] = { ps.blend[0], ps.blend[1], ps.blend[2], std::clamp( ps.blend[3], 0.0f, 1.0f ) };
		Trap( CG_R_SETCOLOR, (intptr_t)rgba );
		Trap( CG_R_DRAWSTRETCHPIC, FloatAsInt( 0.0f ), FloatAsInt( 0.0f ),
			  FloatAsInt( w ), FloatAsInt( h ),
			  FloatAsInt( 0.0f ), FloatAsInt( 0.0f ), FloatAsInt( 1.0f ), FloatAsInt( 1.0f ),
			  (intptr_t)gWhiteShader );
		Trap( CG_R_SETCOLOR, 0 );
	}

	// Tricorder viewmode subtle LCARS scan tint (bit 0 is normal vision).
	if ( ( ps.viewModeMask & ~1u ) != 0 )
	{
		float tint[4] = { 0.08f, 0.35f, 0.45f, 0.14f };
		Trap( CG_R_SETCOLOR, (intptr_t)tint );
		Trap( CG_R_DRAWSTRETCHPIC, FloatAsInt( 0.0f ), FloatAsInt( 0.0f ),
			  FloatAsInt( w ), FloatAsInt( h ),
			  FloatAsInt( 0.0f ), FloatAsInt( 0.0f ), FloatAsInt( 1.0f ), FloatAsInt( 1.0f ),
			  (intptr_t)gWhiteShader );
		Trap( CG_R_SETCOLOR, 0 );
	}

	// Cinematic letterbox black bars (STAT_LETTERBOX).
	if ( ps.letterbox > 0.01f )
	{
		const float barH = h * std::clamp( ps.letterbox, 0.0f, 0.45f ) * 0.5f;
		float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
		Trap( CG_R_SETCOLOR, (intptr_t)black );
		Trap( CG_R_DRAWSTRETCHPIC, FloatAsInt( 0.0f ), FloatAsInt( 0.0f ),
			  FloatAsInt( w ), FloatAsInt( barH ),
			  FloatAsInt( 0.0f ), FloatAsInt( 0.0f ), FloatAsInt( 1.0f ), FloatAsInt( 1.0f ),
			  (intptr_t)gWhiteShader );
		Trap( CG_R_DRAWSTRETCHPIC, FloatAsInt( 0.0f ), FloatAsInt( h - barH ),
			  FloatAsInt( w ), FloatAsInt( barH ),
			  FloatAsInt( 0.0f ), FloatAsInt( 0.0f ), FloatAsInt( 1.0f ), FloatAsInt( 1.0f ),
			  (intptr_t)gWhiteShader );
		Trap( CG_R_SETCOLOR, 0 );
	}
}

void Ef2Cg_Init()
{
	gModelCache.clear();
	gSoundCache.clear();
	Trap( CG_GETGLCONFIG, (intptr_t)&gGlConfig );
	gWhiteShader = (qhandle_t)Trap( CG_R_REGISTERSHADER, (intptr_t)"white" );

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
	gFrameSkinArena.clear();
	gFrameMorphArena.clear();
	gResolvedParents.clear();
	gLoadedMap.clear();
	gWhiteShader = 0;
}

void Ef2Cg_DrawActiveFrame( int64_t serverTimeUs )
{
	Trap( CG_GETGLCONFIG, (intptr_t)&gGlConfig );
	Trap( CG_R_CLEARSCENE );
	gFrameSkinArena.clear();
	gFrameMorphArena.clear();
	gResolvedParents.clear();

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
	rd.time = (int)( serverTimeUs / 1000LL );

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
		if ( ( ps.viewModeMask & ~1u ) != 0 )
			rd.rdflags |= RDF_ForceSightOn;
	}

	VectorCopy( viewOrg, gLastCamPos );
	VectorCopy( viewAng, gLastCamAng );
	VectorCopy( viewOrg, rd.vieworg );
	AnglesToAxis( viewAng, rd.viewaxis );

	const float aspect = (float)rd.width / (float)std::max( 1, rd.height );
	const float radX = fovX * ( 3.1415926535f / 180.0f );
	const float radY = 2.0f * std::atan( std::tan( radX * 0.5f ) / aspect );
	rd.fov_x = fovX;
	rd.fov_y = radY * ( 180.0f / 3.1415926535f );

	// 0 = all areas visible to BSP PVS + frustum culling (EF2 open archways span areas).
	std::memset( rd.areamask, 0, sizeof( rd.areamask ) );

	sv->CollectActiveEntities( gEntScratch );

	// Detect EF2 3D skybox portal origin entity ($sky with RF_SKYORIGIN; may carry SVF_NOCLIENT).
	bool hasSkyPortal = false;
	vec3_t skyOrigin = { 0.0f, 0.0f, 0.0f };
	for ( const auto &e : gEntScratch )
	{
		if ( e.renderfx & kEf2RfSkyOrigin )
		{
			hasSkyPortal = true;
			VectorCopy( e.origin, skyOrigin );
			break;
		}
	}

	// Render 3D skybox portal pass BEFORE main-world entities so RE_RenderScene
	// does not consume the main scene's entity list.
	if ( hasSkyPortal )
	{
		refdef_t skyRd = rd;
		skyRd.rdflags = ( rd.rdflags & ~RDF_DRAWSKYBOX ) | RDF_SKYBOXPORTAL;
		VectorCopy( skyOrigin, skyRd.vieworg );
		Trap( CG_R_RENDERSCENE, (intptr_t)&skyRd );
		Trap( CG_R_CLEARSCENE );
		rd.rdflags |= RDF_DRAWSKYBOX;
	}

	// Pass 1: Root entities (world bmodels, characters, props, beams, sprites, lights).
	std::vector<const ef2_sv::EntitySnapshot *> attachedChildren;
	for ( const auto &e : gEntScratch )
	{
		if ( e.hidden || ( e.renderfx & kEf2RfSkyOrigin ) )
			continue;

		SubmitEntityDLight( e );

		if ( e.eType == kEf2EtBeam || e.eType == kEf2EtMultiBeam )
		{
			SubmitBeamEntity( e );
			continue;
		}
		if ( e.eType == kEf2EtSprite )
		{
			refEntity_t sp{};
			sp.reType = RT_SPRITE;
			sp.customShader = gWhiteShader;
			VectorCopy( e.origin, sp.origin );
			sp.radius = std::max( 2.0f, e.scale * 16.0f );
			sp.shaderRGBA[0] = sp.shaderRGBA[1] = sp.shaderRGBA[2] = 255;
			sp.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
			Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&sp );
			continue;
		}
		if ( e.eType == kEf2EtDecal )
			continue;

		if ( e.parent != kEf2EntNone && e.parent >= 0 && e.parent != e.number )
		{
			attachedChildren.push_back( &e );
			continue;
		}

		ResolvedEntXform xform;
		VectorCopy( e.origin, xform.origin );
		AnglesToAxis( e.angles, xform.axis );
		xform.scale = ( e.scale > 0.0f ) ? e.scale : 1.0f;
		xform.modelIndex = e.modelIndex;
		xform.anim = e.anim;
		xform.frame = e.frame;
		xform.torsoAnim = e.torsoAnim;
		xform.torsoFrame = e.torsoFrame;
		xform.valid = true;

		const bool skipPlayerBody = ( e.number == 0 && ps.valid && !ps.useCamera );
		refEntity_t ent{};
		ent.reType = RT_MODEL;
		if ( !e.bmodel && e.modelIndex > 0 )
			EvaluateEntityPose( *sv, e, e.modelIndex, ent, &xform.worldBones );

		gResolvedParents.emplace( e.number, std::move( xform ) );

		if ( skipPlayerBody || e.modelPath.empty() )
			continue;

		const qhandle_t hModel = ResolveModelHandle( e.modelPath );
		if ( hModel <= 0 )
			continue;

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
		ent.skinNum = e.skinNum;
		ent.shaderRGBA[0] = 255;
		ent.shaderRGBA[1] = 255;
		ent.shaderRGBA[2] = 255;
		ent.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
		if ( ( ps.viewModeMask & ~1u ) != 0 && ( e.affectingViewModes & ( ps.viewModeMask & ~1u ) ) != 0 )
		{
			ent.renderfx |= RF_FORCE_SIGHT;
			ent.forceSightColor = 1;
		}
		Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&ent );
	}

	// Pass 2: Attached child entities (NPC weapons/props + 1st-person player viewmodel).
	for ( const ef2_sv::EntitySnapshot *ep : attachedChildren )
	{
		const auto &e = *ep;

		// First-person player weapon viewmodel (RF_DEPTHHACK | RF_FIRST_PERSON).
		if ( e.parent == 0 && ps.valid && !ps.useCamera && !e.viewmodelPath.empty() )
		{
			const qhandle_t hVm = ResolveModelHandle( e.viewmodelPath );
			if ( hVm > 0 )
			{
				refEntity_t vm{};
				vm.reType = RT_MODEL;
				vm.hModel = hVm;
				vm.renderfx = RF_DEPTHHACK | RF_FIRST_PERSON;
				EvaluateEntityPose( *sv, e, e.viewmodelIndex, vm, nullptr );

				const float speed = std::sqrt( ps.velocity[0] * ps.velocity[0] + ps.velocity[1] * ps.velocity[1] );
				const float tSec = (float)serverTimeUs * 1e-6f;
				const float bobAmp = std::min( speed / 280.0f, 1.0f );
				const float bobZ = std::sin( tSec * 10.0f ) * 0.45f * bobAmp;
				const float bobY = std::cos( tSec * 5.0f ) * 0.35f * bobAmp;

				VectorCopy( viewOrg, vm.origin );
				VectorMA( vm.origin, bobY, rd.viewaxis[1], vm.origin );
				VectorMA( vm.origin, bobZ, rd.viewaxis[2], vm.origin );
				VectorCopy( vm.origin, vm.oldorigin );
				AxisCopy( rd.viewaxis, vm.axis );
				vm.shaderRGBA[0] = vm.shaderRGBA[1] = vm.shaderRGBA[2] = vm.shaderRGBA[3] = 255;
				Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&vm );
			}
			continue;
		}

		if ( e.modelPath.empty() )
			continue;
		auto pit = gResolvedParents.find( e.parent );
		if ( pit == gResolvedParents.end() || !pit->second.valid )
			continue;
		const ResolvedEntXform &parent = pit->second;

		vec3_t attachOrg = { parent.origin[0], parent.origin[1], parent.origin[2] };
		vec3_t attachAxis[3];
		std::memcpy( attachAxis, parent.axis, sizeof( attachAxis ) );

		const int tagIdx = e.tagNum & kEf2TagMask;
		if ( parent.modelIndex > 0 && tagIdx >= 0 )
		{
			if ( const dfo_model::ModelDef *pmd = sv->Models().GetModel( parent.modelIndex ) )
			{
				const auto tagOr = pmd->EvaluateTagOrientation(
					parent.anim & kEf2AnimMask, parent.frame, tagIdx, parent.scale,
					nullptr, 0, -1, 0, 0.0f, true,
					( parent.torsoAnim & kEf2AnimMask ) > 0, parent.torsoAnim & kEf2AnimMask, parent.torsoFrame );
				vec3_t tagPos = { tagOr.origin[0] + e.attachOffset[0],
								  tagOr.origin[1] + e.attachOffset[1],
								  tagOr.origin[2] + e.attachOffset[2] };
				TransformByAxis( tagPos, parent.origin, parent.axis, 1.0f, attachOrg );
				if ( e.attachUseAngles )
				{
					vec3_t tagAxis[3];
					for ( int r = 0; r < 3; ++r )
						for ( int c = 0; c < 3; ++c )
							tagAxis[r][c] = tagOr.axis[r][c];
					MulAxis3x3( tagAxis, parent.axis, attachAxis );
				}
			}
		}

		const qhandle_t hModel = ResolveModelHandle( e.modelPath );
		if ( hModel <= 0 )
			continue;
		refEntity_t child{};
		child.reType = RT_MODEL;
		child.hModel = hModel;
		EvaluateEntityPose( *sv, e, e.modelIndex, child, nullptr );
		VectorCopy( attachOrg, child.origin );
		VectorCopy( attachOrg, child.oldorigin );
		AxisCopy( attachAxis, child.axis );
		if ( e.scale > 0.0f && std::fabs( e.scale - 1.0f ) > 1e-4f )
		{
			VectorScale( child.axis[0], e.scale, child.axis[0] );
			VectorScale( child.axis[1], e.scale, child.axis[1] );
			VectorScale( child.axis[2], e.scale, child.axis[2] );
			child.nonNormalizedAxes = qtrue;
		}
		child.skinNum = e.skinNum;
		child.shaderRGBA[0] = child.shaderRGBA[1] = child.shaderRGBA[2] = 255;
		child.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
		Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&child );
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

	if ( ps.valid )
		Draw2DOverlays( ps );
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
		hud->mode = ps.cinematic ? 0 : 1;
		hud->health = ps.health;
		hud->maxHealth = 100;
		hud->armor = ps.armor;
		hud->ammo = ( ps.ammo >= 0 ) ? ps.ammo : HUD_AMMO_NONE;
		hud->forceSight = ( ( ps.viewModeMask & ~1u ) != 0 ) ? 1 : 0;
		if ( ps.bossHealth > 0 )
		{
			hud->bossActive = 1;
			hud->bossHealth = ps.bossHealth;
			hud->bossMaxHealth = 100;
			Q_strncpyz( hud->bossName, ps.bossName.c_str(), sizeof( hud->bossName ) );
		}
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
