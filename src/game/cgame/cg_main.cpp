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
#include "core/render_types.h"
#include "physics/debris_pool.h"
#include "physics/physics_world.h"
#include "physics/sv_physics_bridge.h"
#include "src/core/ef_campaign_config.h"
#include "src/game/cgame/cg_anim.h"
#include "src/game/cgame/cg_camera.h"
#include "src/game/cgame/cg_diegetic.h"
#include "src/game/cgame/cg_dmg_cascade.h"
#include "src/game/cgame/cg_firstperson_body.h"
#include "src/game/cgame/cg_fx_host.h"
#include "src/game/cgame/cg_fx_policy.h"
#include "src/game/cgame/cg_ragdoll.h"
#include "src/game/cgame/cg_sound_route.h"
#include "src/server/hz_anim_runtime.h"
#include "src/server/hz_asset_bridge.h"
#include "src/server/hz_server.h"
#include "src/server/hz_diag.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{

// EF2 entityType_t values (from src/game/ef2/game/bg_public.h).
constexpr int kHzEtBeam = 6;
constexpr int kHzEtMultiBeam = 7;

// ANIM-04: Hybrid Full Body Awareness & 1st-person hand interaction state.
vmCvar_t gCvarFirstPersonBody{};
vmCvar_t gCvarFirstPersonInteractAnim{};
bool gFpCvarsRegistered = false;
hz_fba::FirstPersonBodyController gFpBodyCtrl{};
hz_fba::FirstPersonInteractController gFpInteractCtrl{};
hz_fba::FirstPersonBodyPose gFrameFpBodyPose{};
hz_fba::FirstPersonInteractPose gFrameFpInteractPose{};
std::vector<float> gFpBodySkinScratch;
std::vector<float> gFpLeftArmSkinScratch;
constexpr int kHzEtSprite = 8;
constexpr int kHzEtPortal = 9;
constexpr int kHzEtDecal = 16;
constexpr int kHzEfEffectCustom = 1 << 7; // EF_EFFECT_CUSTOM (src/game/ef2/game/bg_public.h)
constexpr int kHzRfDontDraw = 1 << 7;     // RF_DONTDRAW: hide mesh, still run client FX/sounds
constexpr int kHzRfSkyOrigin = 1 << 13;   // RF_SKYORIGIN (src/game/ef2/game/q_shared.h)
constexpr int kHzRfForceAlpha = 1 << 29;
constexpr int kHzRfForceAlphaEffects = 1 << 30;
constexpr int kHzEntNone = hz_sv::kEntityNumNone;
constexpr int kHzTagMask = 0x3FF;       // TAG_MASK = (1<<10)-1 (bg_public.h)
constexpr int kHzAnimMask = 0x1FF;      // bits 0..8; bit 9=TOGGLEBIT, 10=BLEND, 12=SERVER_EXIT (bg_public.h)
constexpr int kHzAnimToggleBit = 1 << 9;
constexpr int kHzContentsSlime = 1 << 4; // CONTENTS_SLIME (ef2 surfaceflags.h)
constexpr int kHzContentsWater = 1 << 5; // CONTENTS_WATER (ef2 surfaceflags.h)

using SyscallFn = intptr_t (QDECL *)( const intptr_t *args );
SyscallFn gSyscall = nullptr;

float gFrameTimeSec = 0.0f;
int gDeckAlertModeSmooth = 0;
float gDeckAlertIntensity = 0.0f;
bool gFrameTricorderScan = false;
float gTricorderScanBlend = 0.0f;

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
std::unordered_map<std::string, qhandle_t> gShaderCache;
std::unordered_map<std::string, sfxHandle_t> gSoundCache;
std::vector<hz_sv::EntitySnapshot> gEntScratch;
std::vector<hz_sv::SoundEvent> gSoundScratch;
std::vector<hz_sv::ObjectiveSnapshot> gObjScratch;
// Heap-allocated: snapshot_t embeds entityState_t[MAX_SNAPSHOT_ENTITIES] (~6.5 MB > 1 MB Win32 stack).
// Direct in-process HazardServer bridge (no 6.5 MB Q3 snapshot_t copy, REF-01).
vec3_t gLastCamPos = { 0.0f, 0.0f, 0.0f };
vec3_t gLastCamAng = { 0.0f, 0.0f, 0.0f };
vec3_t gFrameViewOrg = { 0.0f, 0.0f, 0.0f };
vec3_t gFrameViewAxis[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
int64_t gFrameTimeUs = 0;
int64_t gPrevFrameTimeUs = 0;
df3::cgame::FxSoundThrottle gFxSoundThrottle;
int gLastViewmodelAnimKey = -1;
int gLastServerCmdNum = 0;
hz_sv::PlayerSnapshot gFramePlayerSnap;
bool gHasDialogSpeakerPos = false;
vec3_t gDialogSpeakerPos = { 0.0f, 0.0f, 0.0f };
float gDialogSpeakerEyeOffset = 85.0f;

static float SpeakerEyeOffset( const hz_sv::EntitySnapshot &ent )
{
	const float sc = std::max( ent.scale, 0.5f );
	const bool isEf1Char = ( ent.modelPath.find( "ef1_char/" ) != std::string::npos );
	return ( isEf1Char ? 58.0f : 85.0f ) * sc;
}
std::vector<std::string> gLoadedAmbientSets;
std::array<float, 32> gLastDynamicLights{};
int gLastWeatherType = 0;
int gLastWeatherIntensity = 0;
float gLastWindIntensity = 0.0f;
vec3_t gLastWindDir = { 0.0f, 0.0f, 0.0f };
bool gAtmHasSmoothCamZ = false;
float gAtmSmoothCamZ = 0.0f;
struct EntOverlayTracker
{
	int lastAnimKey = -1;
	float hitRemainSec = 0.0f;
	uint8_t hitMode = 0;
	float prevOrigin[3] = { 0.0f, 0.0f, 0.0f };
	bool hasPrevOrigin = false;
	uint64_t prevHiddenMask = 0;
	bool hiddenMaskInitialized = false;
	uint32_t spawnGen = 0;
	int modelIndex = -1;
};
std::unordered_map<int, EntOverlayTracker> gEntOverlays;
df3::CampaignConfig gCampaignConfig;

cg_dmg::CgDmgCascade gDmgCascade;
df3::physics::DebrisPool gDmgDebrisPool;
std::vector<hz_sv::DmgPanelEventSnapshot> gDmgPanelScratch;
std::vector<hz_sv::HullBreachSnapshot> gHullBreachScratch;
bool gPrevZeroG = false;
bool gPrevMissionFailed = false;
bool gWasDialogueDirectorActive = false;
bool gPrevWeaponOverheated = false;
float gSteamVentTimer = 0.0f;
float gSteamVentAccum = 0.0f;
bool gPrevSyncPulse = false;
float gSyncPulseTimer = 0.0f;
vec3_t gSyncPulseOrigin = { 0.0f, 0.0f, 0.0f };
float gSyncPulseRadius = 1024.0f;
float gWarpPulseSec = 0.0f;
float gLastFovX = 80.0f;
float gLastFovY = 50.0f;

// UX-01: State-transition SFX trackers for tactical gadgets, slide, deck alert & thermal vent.
bool gTactSfxInit = false;
bool gPrevSlidingSfx = false;
float gPrevThermalCoreCd = 0.0f;
size_t gPrevThermalCoreCount = 0;
bool gPrevHoloDecoyActive = false;
bool gPrevTactTurretActive = false;
bool gPrevSupplyCrateActive = false;
int gPrevDeckAlertLevel = 0;
int gPrevOverheatStateSfx = 0;

void ResetTacticalSfxState()
{
	gTactSfxInit = false;
	gPrevSlidingSfx = false;
	gPrevThermalCoreCd = 0.0f;
	gPrevThermalCoreCount = 0;
	gPrevHoloDecoyActive = false;
	gPrevTactTurretActive = false;
	gPrevSupplyCrateActive = false;
	gPrevDeckAlertLevel = 0;
	gPrevOverheatStateSfx = 0;
}

int64_t gCurFrameTimeUs = 0;

// EF2 dialog subtitle table (lowercase sound path -> text), .loc string table,
// and global/objectiveslist.txt (objective name -> $$LocKey$$).
std::unordered_map<std::string, std::string> gDialogText;
std::unordered_map<std::string, std::string> gLocStrings;
std::unordered_map<std::string, std::string> gObjDescriptions;
std::string gLastDialogPath;
std::string gLastObjHint;
int64_t gSubtitleExpireUs = 0;
int64_t gObjToastExpireUs = 0;
bool gSubtitleActive = false;
bool gSubtitleInCamera = false;
std::string gActiveSubSpeaker;
std::string gActiveSubText;

// Active EF2 .mus soundtrack parser & OpenAL background track dispatch (SLICE-01).
struct Ef2Soundtrack
{
	std::string sourcePath;
	std::string baseDir;
	std::unordered_map<std::string, std::string> moodTracks;
};
Ef2Soundtrack gSoundtrack;
std::string gPlayingMusicTrack;
int gLastMusicMood = -1;

std::string LowerAscii( std::string s );
std::string TrimAscii( const std::string &s );

void ApplyLipsyncToMorphs( const hz_sv::HazardServer &sv, int modelIndex, int entityNum,
						   const hz_sv::AnimFacialMorphWeights &face,
						   std::vector<float> &weights, bool &anyNonZero )
{
	hz_sv::LipsyncSample sample{};
	hz_sv::Lipsync_Sample( entityNum, gCurFrameTimeUs, sample );
	const int prevVis = ( sample.prevViseme != sample.viseme ) ? sample.prevViseme : 0;
	const float prevW = ( prevVis > 0 ) ? std::clamp( 1.0f - sample.weight, 0.0f, 1.0f ) : 0.0f;
	hz_sv::AnimRuntime_ApplyFacialAndLipsyncMorphs(
		sv, modelIndex, face, sample.viseme, sample.weight, prevVis, prevW, weights, anyNonZero );
}

const char *MusicMoodName( int mood )
{
	static const char *const kMoods[] = {
		"none", "normal", "action", "suspense", "mystery",
		"success", "failure", "surprise", "special",
		"aux1", "aux2", "aux3", "aux4", "aux5", "aux6", "aux7"
	};
	if ( mood >= 0 && mood < (int)( sizeof( kMoods ) / sizeof( kMoods[0] ) ) )
		return kMoods[mood];
	return "normal";
}

void UpdateEf2Music( hz_sv::HazardServer &sv, const hz_sv::PlayerSnapshot &ps )
{
	if ( ps.soundtrack.empty() )
		return;
	const std::string stLow = LowerAscii( ps.soundtrack );
	if ( stLow != gSoundtrack.sourcePath )
	{
		gSoundtrack = Ef2Soundtrack{};
		gSoundtrack.sourcePath = stLow;
		gLastMusicMood = -1;

		std::string stem = stLow;
		if ( stem.rfind( "music/", 0 ) != 0 )
			stem = "music/" + stem;
		const size_t dot = stem.rfind( '.' );
		if ( dot != std::string::npos && ( stem.rfind( '/' ) == std::string::npos || dot > stem.rfind( '/' ) ) )
			stem.resize( dot );

		std::vector<uint8_t> buf;
		bool parsedDfscript = false;
		if ( sv.ReadVfsFile( stem + ".dfscript", buf ) && !buf.empty() )
		{
			hz_sv::DataTree doc;
			if ( hz_sv::ParseDataTree( reinterpret_cast<const char *>( buf.data() ), buf.size(),
										( stem + ".dfscript" ).c_str(), doc ) )
			{
				for ( const hz_sv::DataNode &sec : doc.sections )
				{
					if ( !sec.isBlock || sec.name != "music" ) continue;
					if ( const hz_sv::DataNode *p = sec.Kid( "path" ) )
						if ( !p->items.empty() ) gSoundtrack.baseDir = LowerAscii( p->items[0].text );
					if ( const hz_sv::DataNode *tr = sec.Kid( "tracks" ) )
					{
						for ( const hz_sv::DataNode &k : tr->kids )
						{
							if ( k.isBlock )
							{
								if ( const hz_sv::DataNode *fn = k.Kid( "file" ) )
									if ( !fn->items.empty() ) gSoundtrack.moodTracks[LowerAscii( k.name )] = LowerAscii( fn->items[0].text );
							}
							else if ( !k.items.empty() )
							{
								gSoundtrack.moodTracks[LowerAscii( k.name )] = LowerAscii( k.items[0].text );
							}
						}
					}
				}
				parsedDfscript = !gSoundtrack.moodTracks.empty();
			}
		}

		// Legacy .mus fallback only if native .dfscript is absent.
		if ( !parsedDfscript )
		{
			buf.clear();
			bool readOk = sv.ReadVfsFile( stLow, buf ) && !buf.empty();
			if ( !readOk )
				readOk = sv.ReadVfsFile( stem + ".mus", buf ) && !buf.empty();
			if ( readOk )
			{
				const std::string text( reinterpret_cast<const char *>( buf.data() ), buf.size() );
				size_t pos = 0;
				while ( pos < text.size() )
				{
					size_t nl = text.find( '\n', pos );
					if ( nl == std::string::npos ) nl = text.size();
					std::string line = text.substr( pos, nl - pos );
					pos = nl + 1;
					if ( const size_t cm = line.find( "//" ); cm != std::string::npos )
						line.resize( cm );
					line = TrimAscii( line );
					if ( line.empty() || line[0] == '!' )
						continue;
					const size_t sp = line.find_first_of( " \t" );
					if ( sp == std::string::npos )
						continue;
					const std::string key = LowerAscii( TrimAscii( line.substr( 0, sp ) ) );
					const std::string val = LowerAscii( TrimAscii( line.substr( sp + 1 ) ) );
					if ( key == "path" )
						gSoundtrack.baseDir = val;
					else if ( !key.empty() && !val.empty() )
						gSoundtrack.moodTracks[key] = val;
				}
			}
		}
	}

	const int mood = ( ps.musicMood > 0 ) ? ps.musicMood : ( ps.fallbackMusicMood > 0 ? ps.fallbackMusicMood : 1 );
	if ( mood == gLastMusicMood && !gPlayingMusicTrack.empty() )
		return;
	gLastMusicMood = mood;

	std::string file;
	auto it = gSoundtrack.moodTracks.find( MusicMoodName( mood ) );
	if ( it == gSoundtrack.moodTracks.end() )
		it = gSoundtrack.moodTracks.find( "normal" );
	if ( it == gSoundtrack.moodTracks.end() && !gSoundtrack.moodTracks.empty() )
		it = gSoundtrack.moodTracks.begin();
	if ( it != gSoundtrack.moodTracks.end() )
		file = it->second;
	if ( file.empty() )
		return;

	std::string fullPath = gSoundtrack.baseDir.empty() ? file : ( gSoundtrack.baseDir + "/" + file );
	if ( fullPath == gPlayingMusicTrack )
		return;
	gPlayingMusicTrack = fullPath;
	Trap( CG_S_STARTBACKGROUNDTRACK, (intptr_t)fullPath.c_str(), (intptr_t)fullPath.c_str(), 0 );
}

std::string LowerAscii( std::string s )
{
	for ( char &c : s )
		c = ( c == '\\' ) ? '/' : (char)std::tolower( (unsigned char)c );
	return s;
}

std::string TrimAscii( const std::string &s )
{
	size_t a = 0;
	while ( a < s.size() && ( s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n' ) )
		++a;
	size_t b = s.size();
	while ( b > a && ( s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n' ) )
		--b;
	return s.substr( a, b - a );
}

std::string InferSpeakerName( const std::string &soundPath )
{
	return gCampaignConfig.InferSpeakerName( soundPath );
}

void ParseDlgBuffer( const std::vector<uint8_t> &buf )
{
	const std::string text( reinterpret_cast<const char *>( buf.data() ), buf.size() );
	size_t pos = 0;
	while ( pos < text.size() )
	{
		size_t nl = text.find( '\n', pos );
		if ( nl == std::string::npos ) nl = text.size();
		std::string line = TrimAscii( text.substr( pos, nl - pos ) );
		pos = nl + 1;
		if ( line.empty() || line == "DIALOG" || line.rfind( "//", 0 ) == 0 )
			continue;
		// Format: "<weight>\t<sound_path> <subtitle text>"
		size_t sp = line.find_first_of( " \t" );
		if ( sp == std::string::npos ) continue;
		size_t pStart = line.find_first_not_of( " \t", sp );
		if ( pStart == std::string::npos ) continue;
		size_t pEnd = line.find_first_of( " \t", pStart );
		if ( pEnd == std::string::npos ) continue;
		std::string snd = LowerAscii( line.substr( pStart, pEnd - pStart ) );
		std::string sub = TrimAscii( line.substr( pEnd + 1 ) );
		if ( snd.empty() || sub.empty() )
			continue;
		gDialogText[snd] = sub;
		if ( snd.rfind( "localization/", 0 ) == 0 )
			gDialogText["loc/eng/" + snd.substr( 13 )] = sub;
		const size_t sl = snd.find_last_of( '/' );
		if ( sl != std::string::npos )
			gDialogText[snd.substr( sl + 1 )] = sub;
	}
}

void ParseLocBuffer( const std::vector<uint8_t> &buf )
{
	const std::string text( reinterpret_cast<const char *>( buf.data() ), buf.size() );
	size_t pos = 0;
	while ( pos < text.size() )
	{
		size_t nl = text.find( '\n', pos );
		if ( nl == std::string::npos ) nl = text.size();
		std::string line = TrimAscii( text.substr( pos, nl - pos ) );
		pos = nl + 1;
		if ( line.empty() || line.rfind( "//", 0 ) == 0 )
			continue;
		const size_t q1 = line.find( '"' );
		if ( q1 == std::string::npos ) continue;
		const size_t q2 = line.find( '"', q1 + 1 );
		if ( q2 == std::string::npos ) continue;
		std::string key = LowerAscii( TrimAscii( line.substr( 0, q1 ) ) );
		std::string val = line.substr( q1 + 1, q2 - q1 - 1 );
		if ( !key.empty() && !val.empty() )
			gLocStrings[key] = std::move( val );
	}
}

std::string ResolveLocString( const std::string &raw )
{
	std::string s = TrimAscii( raw );
	if ( s.size() >= 2 && s.front() == '"' && s.back() == '"' )
		s = TrimAscii( s.substr( 1, s.size() - 2 ) );
	if ( s.size() >= 4 && s[0] == '$' && s[1] == '$' && s[s.size() - 1] == '$' && s[s.size() - 2] == '$' )
		s = s.substr( 2, s.size() - 4 );
	auto it = gLocStrings.find( LowerAscii( s ) );
	if ( it != gLocStrings.end() )
		return it->second;
	return s;
}

void ParseObjectivesListBuffer( const std::vector<uint8_t> &buf )
{
	const std::string text( reinterpret_cast<const char *>( buf.data() ), buf.size() );
	std::string curName;
	size_t pos = 0;
	while ( pos < text.size() )
	{
		size_t nl = text.find( '\n', pos );
		if ( nl == std::string::npos ) nl = text.size();
		std::string line = TrimAscii( text.substr( pos, nl - pos ) );
		pos = nl + 1;
		if ( line.empty() || line.rfind( "//", 0 ) == 0 )
			continue;
		const size_t q1 = line.find( '"' );
		if ( q1 == std::string::npos ) continue;
		const size_t q2 = line.find( '"', q1 + 1 );
		if ( q2 == std::string::npos ) continue;
		const std::string key = LowerAscii( TrimAscii( line.substr( 0, q1 ) ) );
		const std::string val = line.substr( q1 + 1, q2 - q1 - 1 );
		if ( key == "name" )
			curName = LowerAscii( val );
		else if ( ( key == "desc" || key == "text" ) && !curName.empty() && !val.empty() )
			gObjDescriptions[curName] = val;
	}
}

std::string ResolveObjectiveText( const hz_sv::ObjectiveSnapshot &o )
{
	if ( !o.description.empty() )
		return ResolveLocString( o.description );
	auto it = gObjDescriptions.find( LowerAscii( o.name ) );
	if ( it != gObjDescriptions.end() )
		return ResolveLocString( it->second );
	return ResolveLocString( o.name );
}

void ParseDefTable( const std::vector<uint8_t> &buf, bool asDialog )
{
	const std::string text( reinterpret_cast<const char *>( buf.data() ), buf.size() );
	size_t pos = 0;
	while ( pos < text.size() )
	{
		size_t nl = text.find( '\n', pos );
		if ( nl == std::string::npos ) nl = text.size();
		std::string line = TrimAscii( text.substr( pos, nl - pos ) );
		pos = nl + 1;
		if ( line.empty() || line[0] == '#' || line.rfind( "//", 0 ) == 0 )
			continue;
		const size_t q1 = line.find( '"' );
		if ( q1 == std::string::npos ) continue;
		const size_t q2 = line.rfind( '"' );
		if ( q2 == std::string::npos || q2 <= q1 ) continue;
		const std::string key = LowerAscii( TrimAscii( line.substr( 0, q1 ) ) );
		std::string raw = line.substr( q1 + 1, q2 - q1 - 1 );
		std::string val;
		val.reserve( raw.size() );
		for ( size_t i = 0; i < raw.size(); ++i )
		{
			if ( raw[i] == '\\' && i + 1 < raw.size() )
			{
				const char nx = raw[++i];
				if ( nx == 'n' ) val.push_back( '\n' );
				else val.push_back( nx );
			}
			else
			{
				val.push_back( raw[i] );
			}
		}
		if ( key.empty() || val.empty() ) continue;
		if ( asDialog )
		{
			gDialogText[key] = val;
			if ( key.rfind( "localization/", 0 ) == 0 )
				gDialogText["loc/eng/" + key.substr( 13 )] = val;
			const size_t sl = key.find_last_of( '/' );
			if ( sl != std::string::npos )
				gDialogText[key.substr( sl + 1 )] = val;
		}
		else
		{
			gLocStrings[key] = std::move( val );
		}
	}
}

void LoadEf2Localization( hz_sv::HazardServer &sv, const std::string &mapName )
{
	gDialogText.clear();
	gLocStrings.clear();
	gObjDescriptions.clear();
	std::vector<uint8_t> buf;
	if ( !mapName.empty() )
	{
		if ( sv.ReadVfsFile( "text/en/dialog_" + mapName + ".def", buf ) )
			ParseDefTable( buf, true );
		else if ( sv.ReadVfsFile( "loc/eng/dialog/" + mapName + ".dlg", buf ) )
			ParseDlgBuffer( buf );
	}
	buf.clear();
	if ( sv.ReadVfsFile( "global/objectiveslist.dfscript", buf ) )
	{
		hz_sv::DataTree doc;
		if ( hz_sv::ParseDataTree( reinterpret_cast<const char *>( buf.data() ), buf.size(),
									"global/objectiveslist.dfscript", doc ) )
		{
			for ( const hz_sv::DataNode &sec : doc.sections )
			{
				if ( !sec.isBlock || sec.name != "objectives" ) continue;
				for ( const hz_sv::DataNode &kv : sec.kids )
				{
					if ( !kv.isBlock && !kv.items.empty() )
						gObjDescriptions[LowerAscii( kv.name )] = kv.items[0].text;
				}
			}
		}
	}
	else if ( sv.ReadVfsFile( "global/objectiveslist.txt", buf ) )
	{
		ParseObjectivesListBuffer( buf );
	}
	for ( const std::string &pack : gCampaignConfig.locPacks )
	{
		buf.clear();
		if ( sv.ReadVfsFile( "text/en/" + pack + ".def", buf ) )
			ParseDefTable( buf, false );
		else if ( sv.ReadVfsFile( "loc/eng/stringresource/" + pack + ".loc", buf ) )
			ParseLocBuffer( buf );
	}
}

void MaybeDispatchSubtitle( const std::string &soundPath, bool inCamera, int64_t serverTimeUs )
{
	if ( soundPath.empty() )
		return;
	const std::string key = LowerAscii( soundPath );
	auto it = gDialogText.find( key );
	if ( it == gDialogText.end() )
	{
		const size_t sl = key.find_last_of( '/' );
		if ( sl != std::string::npos )
			it = gDialogText.find( key.substr( sl + 1 ) );
	}
	if ( it == gDialogText.end() || it->second.empty() )
		return;
	const std::string speaker = InferSpeakerName( key );
	gActiveSubSpeaker = speaker;
	gActiveSubText = it->second;
	gSubtitleInCamera = inCamera;
	Trap( CG_RML_SETSUBTITLE, (intptr_t)speaker.c_str(), (intptr_t)it->second.c_str(), inCamera ? 1 : 0 );
	if ( hz_diag::Enabled() ) hz_diag::Get().subtitlesShown++;
	const int64_t durMs = std::clamp<int64_t>( (int64_t)it->second.size() * 65LL + 1500LL, 2500LL, 9000LL );
	gSubtitleExpireUs = serverTimeUs + durMs * 1000LL;
	gSubtitleActive = true;
}

// Per-frame evaluated pose buffers (deque preserves element pointers until RenderScene).
std::deque<std::vector<float>> gFrameSkinArena;
size_t gFrameSkinUsed = 0;
std::deque<std::vector<float>> gFrameMorphArena;
size_t gFrameMorphUsed = 0;
std::vector<std::array<float, 3>> gActivePortalCamOrgsScratch;
std::vector<const hz_sv::EntitySnapshot *> gActivePortalEntsScratch;
std::vector<const hz_sv::EntitySnapshot *> gSkyChildrenScratch;
std::vector<const hz_sv::EntitySnapshot *> gAttachedChildrenScratch;

struct ResolvedEntXform
{
	vec3_t origin = { 0.0f, 0.0f, 0.0f };
	// Unscaled orthonormal parent basis used for tag attachments (never double-scaled).
	vec3_t axis[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	// Scaled render basis (matches ent.axis) used for skinned scorch hit projection.
	vec3_t renderAxis[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	float scale = 1.0f;
	int modelIndex = 0;
	qhandle_t hModel = 0;
	const float *skinMatrices = nullptr;
	int numBones = 0;
	int skinNum = 0;
	uint64_t hiddenSurfaceMask = 0;
	std::string modelPath;
	int anim = 0;
	int frame = 0;
	int torsoAnim = 0;
	int torsoFrame = 0;
	hz_sv::BoneOverrideDesc boneOverrides[hz_sv::EntitySnapshot::kMaxBoneControllers];
	int numBoneOverrides = 0;
	std::vector<float> worldBones;
	int numWorldBones = 0;
	bool valid = false;
};
std::unordered_map<int, ResolvedEntXform> gResolvedParents;
std::unordered_map<int, ResolvedEntXform> gSkyParentsScratch;

// FIX-08: Sub-tick 60-144 FPS entity transform interpolation across 20 Hz server ticks
// (smooths walking NPCs, flying ships/shuttles, moving skyportal nebulae, doors, lifts).
struct EntityLerpState
{
	uint32_t spawnGen = 0;
	int modelIndex = -1;
	vec3_t prevOrg = { 0.0f, 0.0f, 0.0f };
	vec3_t currOrg = { 0.0f, 0.0f, 0.0f };
	vec3_t prevAng = { 0.0f, 0.0f, 0.0f };
	vec3_t currAng = { 0.0f, 0.0f, 0.0f };
	int prevFrame = 0;
	int currFrame = 0;
	float elapsedSec = 0.0f;
	float stepSec = 0.05f;
	uint64_t lastFrameSeq = 0;
	bool initialized = false;
};
std::unordered_map<int, EntityLerpState> gEntityLerpMap;
uint64_t gEntityLerpFrameSeq = 0;
std::vector<size_t> gCachedCookieLightIndices;
std::string gCachedCookieMap;
vec3_t gCachedCookieViewOrg = { 0.0f, 0.0f, 0.0f };
bool gHasCachedCookieOrigin = false;

static float WrapAngleDeltaDeg( float fromDeg, float toDeg )
{
	float d = std::fmod( toDeg - fromDeg, 360.0f );
	if ( d > 180.0f ) d -= 360.0f;
	if ( d < -180.0f ) d += 360.0f;
	return d;
}

static void EvaluateEntityLerpPose( const hz_sv::EntitySnapshot &e,
									float dtSec,
									vec3_t outOrg,
									vec3_t outAng,
									int &outFrame,
									int &outOldFrame,
									float &outBacklerp )
{
	EntityLerpState &st = gEntityLerpMap[e.number];
	const bool reset = !st.initialized || st.spawnGen != e.spawnGen || st.modelIndex != e.modelIndex ||
		( gEntityLerpFrameSeq > st.lastFrameSeq + 2u );
	st.lastFrameSeq = gEntityLerpFrameSeq;
	if ( reset )
	{
		st.initialized = true;
		st.spawnGen = e.spawnGen;
		st.modelIndex = e.modelIndex;
		VectorCopy( e.origin, st.prevOrg );
		VectorCopy( e.origin, st.currOrg );
		VectorCopy( e.angles, st.prevAng );
		VectorCopy( e.angles, st.currAng );
		st.prevFrame = e.frame;
		st.currFrame = e.frame;
		st.elapsedSec = 0.05f;
		st.stepSec = 0.05f;
		VectorCopy( e.origin, outOrg );
		VectorCopy( e.angles, outAng );
		outFrame = e.frame;
		outOldFrame = e.frame;
		outBacklerp = 0.0f;
		return;
	}

	const float dx = e.origin[0] - st.currOrg[0];
	const float dy = e.origin[1] - st.currOrg[1];
	const float dz = e.origin[2] - st.currOrg[2];
	const float distSq = dx * dx + dy * dy + dz * dz;
	const float angDiff = std::max( {
		std::fabs( WrapAngleDeltaDeg( st.currAng[0], e.angles[0] ) ),
		std::fabs( WrapAngleDeltaDeg( st.currAng[1], e.angles[1] ) ),
		std::fabs( WrapAngleDeltaDeg( st.currAng[2], e.angles[2] ) )
	} );
	const bool changed = ( distSq > 1e-4f ) || ( angDiff > 1e-3f ) || ( e.frame != st.currFrame );
	if ( changed )
	{
		// Snap on teleports (>192u in one tick) or sudden camera-cut jumps.
		if ( distSq > 192.0f * 192.0f )
		{
			VectorCopy( e.origin, st.prevOrg );
			VectorCopy( e.origin, st.currOrg );
			VectorCopy( e.angles, st.prevAng );
			VectorCopy( e.angles, st.currAng );
			st.prevFrame = e.frame;
			st.currFrame = e.frame;
			st.elapsedSec = 0.05f;
			st.stepSec = 0.05f;
		}
		else
		{
			const float fracNow = ( st.stepSec > 1e-4f ) ? std::clamp( st.elapsedSec / st.stepSec, 0.0f, 1.0f ) : 1.0f;
			for ( int a = 0; a < 3; ++a )
			{
				st.prevOrg[a] = st.prevOrg[a] + ( st.currOrg[a] - st.prevOrg[a] ) * fracNow;
				st.prevAng[a] = st.prevAng[a] + WrapAngleDeltaDeg( st.prevAng[a], st.currAng[a] ) * fracNow;
			}
			VectorCopy( e.origin, st.currOrg );
			VectorCopy( e.angles, st.currAng );
			st.prevFrame = st.currFrame;
			st.currFrame = e.frame;
			if ( st.elapsedSec >= 0.015f && st.elapsedSec <= 0.12f )
				st.stepSec = st.stepSec * 0.65f + st.elapsedSec * 0.35f;
			else
				st.stepSec = 0.05f;
			st.elapsedSec = 0.0f;
		}
	}

	if ( std::isfinite( dtSec ) && dtSec > 0.0f )
		st.elapsedSec = std::min( st.elapsedSec + dtSec, st.stepSec * 1.5f );

	const float frac = ( st.stepSec > 1e-4f ) ? std::clamp( st.elapsedSec / st.stepSec, 0.0f, 1.0f ) : 1.0f;
	for ( int a = 0; a < 3; ++a )
	{
		outOrg[a] = st.prevOrg[a] + ( st.currOrg[a] - st.prevOrg[a] ) * frac;
		outAng[a] = st.prevAng[a] + WrapAngleDeltaDeg( st.prevAng[a], st.currAng[a] ) * frac;
	}
	outFrame = st.currFrame;
	outOldFrame = st.prevFrame;
	outBacklerp = ( st.prevFrame != st.currFrame ) ? ( 1.0f - frac ) : 0.0f;
}
std::vector<hz_sv::HitMarkEvent> gHitMarkScratch;
uint32_t gScorchRng = 0x51A7F3C9u;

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

qhandle_t ResolveShaderHandle( const std::string &raw )
{
	if ( raw.empty() )
		return 0;
	std::string key = LowerAscii( raw );
	auto stripExt = [&]( const char *ext ) {
		const size_t n = std::strlen( ext );
		if ( key.size() > n && key.compare( key.size() - n, n, ext ) == 0 )
			key.resize( key.size() - n );
	};
	stripExt( ".spr" );
	stripExt( ".tga" );
	stripExt( ".png" );
	stripExt( ".dds" );
	auto it = gShaderCache.find( key );
	if ( it != gShaderCache.end() )
		return it->second;
	const qhandle_t h = (qhandle_t)Trap( CG_R_REGISTERSHADER, (intptr_t)key.c_str() );
	gShaderCache.emplace( key, h );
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

void DispatchAnimMarkers( hz_sv::HazardServer &sv,
						  int modelIndex,
						  const hz_sv::EntitySnapshot &e,
						  bool isViewmodel,
						  const vec3_t origin,
						  const vec3_t axis[3],
						  const std::vector<hz_sv::AnimFiredMarker> &markers )
{
	for ( const auto &mk : markers )
	{
		const std::string low = LowerAscii( mk.name );
		if ( low.empty() )
			continue;

		auto playSnd = [&]( const std::string &sndName ) {
			std::string resolved = sndName;
			if ( resolved.find( '/' ) == std::string::npos )
			{
				const char *aliased = hz_sv::ResolveModelSoundAlias( sv, modelIndex, resolved.c_str() );
				if ( aliased && *aliased )
					resolved = aliased;
			}
			const sfxHandle_t sfx = ResolveSoundHandle( resolved );
			if ( sfx <= 0 )
				return;
			if ( isViewmodel )
			{
				Trap( CG_S_STARTLOCALSOUND, (intptr_t)sfx, (intptr_t)CHAN_WEAPON );
			}
			else
			{
				vec3_t org = { origin[0], origin[1], origin[2] };
				Trap( CG_S_STARTSOUND, (intptr_t)org, (intptr_t)e.number, (intptr_t)CHAN_AUTO, (intptr_t)sfx );
			}
		};

		if ( low.rfind( "footstep", 0 ) == 0 || low.rfind( "step", 0 ) == 0 || low.rfind( "snd_step", 0 ) == 0 )
		{
			playSnd( low.rfind( "snd_", 0 ) == 0 ? low : "snd_step_metal" );
		}
		else if ( low.rfind( "sound ", 0 ) == 0 )
		{
			playSnd( TrimAscii( mk.name.substr( 6 ) ) );
		}
		else if ( low.rfind( "snd_", 0 ) == 0 )
		{
			playSnd( mk.name );
		}
		else if ( low.rfind( "fx ", 0 ) == 0 || low.rfind( "effect ", 0 ) == 0 )
		{
			const size_t sp = mk.name.find( ' ' );
			const std::string fxName = ( sp != std::string::npos ) ? TrimAscii( mk.name.substr( sp + 1 ) ) : std::string{};
			if ( !fxName.empty() )
			{
				const dffx::EffectId id = cg_fx::CG_Fx_LoadEffect( fxName );
				if ( id > 0 )
					cg_fx::CG_Fx_SpawnEffect( id, origin, axis, e.number, gCurFrameTimeUs );
			}
		}
		else if ( isViewmodel && ( low == "recoil" || low == "fire" ) )
		{
			CG_Anim_TriggerViewmodelRecoil( 1.0f, false );
			CG_Camera_TriggerWeaponKick( 1.0f );
		}
	}
}

void EvaluateEntityPose( hz_sv::HazardServer &sv,
						 const hz_sv::EntitySnapshot &e,
						 int modelIdx,
						 bool isViewmodel,
						 refEntity_t &outRe,
						 std::vector<float> *outWorldBones,
						 int *outNumWorldBones,
						 float dtSec = 0.0f,
						 const float *overrideOrg = nullptr,
						 const float *overrideAng = nullptr )
{
	if ( modelIdx <= 0 )
		return;
	const char *modelNameCStr = hz_sv::ModelName( sv, modelIdx );
	if ( !modelNameCStr || !*modelNameCStr )
		return;
	const int numAnims = hz_sv::ModelNumAnims( sv, modelIdx );
	const int boneCount = hz_sv::ModelBoneCount( sv, modelIdx );
	const float modelScale = hz_sv::ModelScale( sv, modelIdx );

	const int legsAnim = e.anim & kHzAnimMask;
	const int resolvedTorsoRaw = df3::anim::ResolveHzTorsoAnim( e.torsoAnim );
	const int torsoAnim = resolvedTorsoRaw & kHzAnimMask;
	const int stateKey = isViewmodel ? -1 : e.number;
	const bool hasTorso = ( resolvedTorsoRaw != 0 ) && torsoAnim > 0 && torsoAnim < numAnims;

	sv.EnsureModelAnimLoaded( modelIdx, legsAnim );
	if ( hasTorso )
		sv.EnsureModelAnimLoaded( modelIdx, torsoAnim );

	const float *useOrg = overrideOrg ? overrideOrg : e.origin;
	const float *useAng = overrideAng ? overrideAng : e.angles;

	hz_sv::AnimEvalInput animIn{};
	animIn.stateKey = stateKey;
	animIn.modelIndex = modelIdx;
	animIn.isViewmodel = isViewmodel;
	animIn.rawLegsAnim = e.anim;
	animIn.rawLegsFrame = e.frame;
	animIn.rawTorsoAnim = resolvedTorsoRaw;
	animIn.rawTorsoFrame = e.torsoFrame;
	animIn.playbackRate = ( e.animationRate > 0.0f && std::isfinite( e.animationRate ) ) ? e.animationRate : 1.0f;
	animIn.entityScale = ( e.scale > 0.0f && std::isfinite( e.scale ) ) ? e.scale : 1.0f;
	VectorCopy( useOrg, animIn.origin );
	vec3_t entAxis[3];
	AnglesToAxis( useAng, entAxis );
	std::memcpy( animIn.axis, entAxis, sizeof( animIn.axis ) );

	if ( !isViewmodel && e.number == 0 && gFramePlayerSnap.valid )
	{
		if ( gFrameFpBodyPose.active )
		{
			VectorCopy( gFrameFpBodyPose.origin, animIn.origin );
			std::memcpy( animIn.axis, gFrameFpBodyPose.axis, sizeof( animIn.axis ) );
		}
		animIn.aimPitchDeg = gFramePlayerSnap.viewangles[0];
		animIn.applyAimPitch = true;
		animIn.health = gFramePlayerSnap.health;
		animIn.dead = ( gFramePlayerSnap.health <= 0 );
		if ( gFrameFpInteractPose.active && !animIn.dead )
		{
			animIn.hasHandIk = true;
			animIn.handIkSide = 0; // left arm reaches toward console / interactable
			VectorCopy( gFrameFpInteractPose.handTargetWorld, animIn.handIkWorldPos );
			VectorCopy( gFrameFpInteractPose.handNormalWorld, animIn.handIkWorldNormal );
			animIn.lcarsTapRateHz = gFrameFpInteractPose.lcarsTapRateHz;
		}
	}
	else if ( !isViewmodel && e.number > 0 )
	{
		if ( const char *an = hz_sv::ModelAnimName( sv, modelIdx, legsAnim ) )
		{
			const std::string lowAn = LowerAscii( an );
			animIn.dead = ( lowAn.rfind( "death", 0 ) == 0 || lowAn == "dead" ||
							lowAn.rfind( "dead_ground", 0 ) == 0 );
			if ( !animIn.dead )
			{
				if ( lowAn.find( "pain" ) != std::string::npos || lowAn.find( "hurt" ) != std::string::npos )
				{
					animIn.facialEmotion = static_cast<int>( hz_sv::AnimFacialEmotion::Pain );
					animIn.facialEmotionWeight = 0.85f;
				}
				else if ( lowAn.find( "fire" ) != std::string::npos || lowAn.find( "attack" ) != std::string::npos ||
						  lowAn.find( "melee" ) != std::string::npos )
				{
					animIn.facialEmotion = static_cast<int>( hz_sv::AnimFacialEmotion::Angry );
					animIn.facialEmotionWeight = 0.60f;
				}
				else if ( lowAn.find( "aim" ) != std::string::npos || lowAn.find( "combat" ) != std::string::npos ||
						  lowAn.find( "rifle" ) != std::string::npos || lowAn.find( "phaser" ) != std::string::npos )
				{
					animIn.facialEmotion = static_cast<int>( hz_sv::AnimFacialEmotion::Focused );
					animIn.facialEmotionWeight = 0.55f;
				}
				else if ( lowAn.find( "surpris" ) != std::string::npos || lowAn.find( "alarm" ) != std::string::npos )
				{
					animIn.facialEmotion = static_cast<int>( hz_sv::AnimFacialEmotion::Surprised );
					animIn.facialEmotionWeight = 0.75f;
				}
			}
		}
		if ( !animIn.dead && e.emotionWeight > 0.01f )
		{
			animIn.facialEmotion = e.emotionTag;
			animIn.facialEmotionWeight = e.emotionWeight;
		}
		animIn.actingPose = e.actingPose;
		animIn.facialProfileFlags = e.facialProfileFlags;
		animIn.hasHandIk = e.hasHandIk;
		animIn.handIkSide = e.handIkSide;
		VectorCopy( e.handIkWorldPos, animIn.handIkWorldPos );
		VectorCopy( e.handIkWorldNormal, animIn.handIkWorldNormal );
		animIn.lcarsTapRateHz = e.lcarsTapRateHz;

		if ( !animIn.dead && e.hasGazeOverride )
		{
			animIn.hasLookAt = true;
			VectorCopy( e.gazeWorldPos, animIn.lookAtWorld );
		}
		else if ( !animIn.dead && gFramePlayerSnap.valid && e.parent == kHzEntNone )
		{
			if ( gFramePlayerSnap.dialogEntNum == e.number &&
				 df3::cgame::ShouldApplyDialogLookAt( useOrg, gFramePlayerSnap.origin, e.scale, gFramePlayerSnap.useCamera ) )
			{
				animIn.hasLookAt = true;
				animIn.lookAtWorld[0] = gFramePlayerSnap.origin[0];
				animIn.lookAtWorld[1] = gFramePlayerSnap.origin[1];
				animIn.lookAtWorld[2] = gFramePlayerSnap.origin[2] + gFramePlayerSnap.viewheight;
			}
			else if ( gHasDialogSpeakerPos && gFramePlayerSnap.dialogEntNum >= 0 &&
					  DistanceSquared( useOrg, gDialogSpeakerPos ) < 320.0f * 320.0f )
			{
				animIn.hasLookAt = true;
				animIn.lookAtWorld[0] = gDialogSpeakerPos[0];
				animIn.lookAtWorld[1] = gDialogSpeakerPos[1];
				animIn.lookAtWorld[2] = gDialogSpeakerPos[2] + gDialogSpeakerEyeOffset;
			}
			else if ( DistanceSquared( useOrg, gFramePlayerSnap.origin ) < 224.0f * 224.0f )
			{
				animIn.hasLookAt = true;
				animIn.lookAtWorld[0] = gFramePlayerSnap.origin[0];
				animIn.lookAtWorld[1] = gFramePlayerSnap.origin[1];
				animIn.lookAtWorld[2] = gFramePlayerSnap.origin[2] + gFramePlayerSnap.viewheight;
			}
		}
	}

	if ( !isViewmodel )
	{
		hz_sv::LipsyncSample ls{};
		if ( hz_sv::Lipsync_Sample( e.number, gCurFrameTimeUs, ls ) )
		{
			animIn.facialViseme = ls.viseme;
			animIn.facialVisemeWeight = ls.weight;
			animIn.facialVoiceEnergy = ls.openness;
			// CAM-03 + ACT-01: Active dialogue speakers without an explicit pose use
			// voice-driven BriefingGesture so cutscene conversations look directed & alive.
			if ( animIn.actingPose == 0 && !animIn.dead && e.number > 0 &&
				 gFramePlayerSnap.valid && gFramePlayerSnap.dialogEntNum == e.number &&
				 ls.openness > 0.08f )
			{
				animIn.actingPose = 6; // ActingPoseKind::BriefingGesture
			}
		}
	}

	// ANIM-03: Probe floor height & normal beneath each foot for living bipedal NPCs within 1400u.
	if ( !isViewmodel && !animIn.dead && e.number > 0 && e.parent == kHzEntNone && !e.bmodel &&
		 e.scale > 0.4f && e.scale < 2.0f && boneCount >= 6 && sv.World().IsLoaded() )
	{
		const float refDistSq = gFramePlayerSnap.valid
			? DistanceSquared( useOrg, gFramePlayerSnap.origin )
			: 0.0f;
		if ( refDistSq < 1400.0f * 1400.0f )
		{
			float probeXY[2][2];
			if ( CG_Anim_GetFootProbeXY( sv, stateKey, modelIdx, probeXY ) )
			{
				const float sc = std::clamp( e.scale * modelScale, 0.25f, 4.0f );
				const float invSc = 1.0f / sc;
				static constexpr float kZero[3] = { 0.0f, 0.0f, 0.0f };
				animIn.footIk.enabled = true;
				for ( int s = 0; s < 2; ++s )
				{
					const float lx = probeXY[s][0] * sc;
					const float ly = probeXY[s][1] * sc;
					const float wx = useOrg[0] + entAxis[0][0] * lx + entAxis[1][0] * ly;
					const float wy = useOrg[1] + entAxis[0][1] * lx + entAxis[1][1] * ly;
					const float rayStart[3] = { wx, wy, useOrg[2] + 24.0f * sc };
					const float rayEnd[3] = { wx, wy, useOrg[2] - 24.0f * sc };
					hz_sv::TraceHit hit{};
					sv.World().TraceSubModel( rayStart, kZero, kZero, rayEnd, 0, CONTENTS_SOLID, nullptr, nullptr, hit );
					if ( !hit.startsolid && !hit.allsolid && hit.fraction < 1.0f && hit.planeNormal[2] > 0.55f )
					{
						animIn.footIk.hasGround[s] = true;
						animIn.footIk.groundOffsetZ[s] = ( hit.endpos[2] - useOrg[2] ) * invSc;
						animIn.footIk.groundNormalModel[s][0] = DotProduct( hit.planeNormal, entAxis[0] );
						animIn.footIk.groundNormalModel[s][1] = DotProduct( hit.planeNormal, entAxis[1] );
						animIn.footIk.groundNormalModel[s][2] = DotProduct( hit.planeNormal, entAxis[2] );
					}
				}
			}
		}
	}

	hz_sv::BoneOverrideDesc overrides[hz_sv::EntitySnapshot::kMaxBoneControllers];
	int numOver = 0;
	for ( int i = 0; i < hz_sv::EntitySnapshot::kMaxBoneControllers; ++i )
	{
		if ( e.boneTag[i] >= 0 )
		{
			overrides[numOver].boneIndex = e.boneTag[i];
			for ( int k = 0; k < 4; ++k )
				overrides[numOver].quat[k] = e.boneQuat[i][k];
			for ( int k = 0; k < 3; ++k )
				overrides[numOver].anglesDeg[k] = e.boneAngles[i][k];
			overrides[numOver].hasAngles = e.boneHasAngles[i];
			++numOver;
		}
	}
	animIn.overrides = ( numOver > 0 ) ? overrides : nullptr;
	animIn.numOverrides = numOver;

	hz_sv::AnimEvalOutput animOut;
	const bool evaluated = CG_Anim_EvaluateEntity( sv, animIn, animOut );

	if ( boneCount > 0 && evaluated )
	{
		if ( hz_diag::Enabled() )
		{
			hz_diag::RecordSkelEntityFrame( e.number, modelNameCStr, legsAnim, animOut.resolvedLegsFrame );
			if ( legsAnim < 0 || legsAnim >= numAnims )
				hz_diag::Get().animOutOfRange++;
		}
		if ( outWorldBones )
			*outWorldBones = std::move( animOut.worldBones );
		if ( outNumWorldBones )
			*outNumWorldBones = animOut.numBones;

		if ( !animOut.skinMatrices.empty() )
		{
			if ( gFrameSkinUsed >= gFrameSkinArena.size() )
				gFrameSkinArena.emplace_back();
			std::vector<float> &buf = gFrameSkinArena[gFrameSkinUsed++];
			buf = std::move( animOut.skinMatrices );
			outRe.dfoSkinMatrices = buf.data();
			outRe.numDfoBones = animOut.numBones;
		}
		if ( dtSec > 0.0f )
		{
			DispatchAnimMarkers( sv, modelIdx, e, isViewmodel, useOrg, entAxis, animOut.firedMarkers );
			if ( animOut.lcarsTapFired && !isViewmodel && e.hasHandIk && gFramePlayerSnap.valid &&
				 DistanceSquared( e.handIkWorldPos, gFramePlayerSnap.origin ) < 320.0f * 320.0f )
			{
				const sfxHandle_t tapSfx = ResolveSoundHandle( "sound/ships/enterprise/ent_console_beep.wav" );
				if ( tapSfx > 0 )
				{
					vec3_t tapOrg = { e.handIkWorldPos[0], e.handIkWorldPos[1], e.handIkWorldPos[2] };
					Trap( CG_S_STARTSOUND, (intptr_t)tapOrg, (intptr_t)e.number, CHAN_AUTO, (intptr_t)tapSfx );
				}
			}
		}
	}

	// Evaluate EF2 morph controllers + live .dfls facial lip-sync visemes + procedural eye blink.
	const int numMorphs = hz_sv::ModelMorphCount( sv, modelIdx );
	if ( numMorphs > 0 )
	{
		bool anyNonZero = false;
		if ( gFrameMorphUsed >= gFrameMorphArena.size() )
			gFrameMorphArena.emplace_back();
		std::vector<float> &weights = gFrameMorphArena[gFrameMorphUsed];
		weights.assign( (size_t)numMorphs, 0.0f );
		for ( int m = 0; m < hz_sv::EntitySnapshot::kMaxMorphControllers; ++m )
		{
			const int idx = e.morphIndex[m];
			if ( idx >= 0 && idx < numMorphs && std::fabs( e.morphPercent[m] ) > 1e-4f )
			{
				weights[(size_t)idx] = std::clamp( e.morphPercent[m], 0.0f, 1.0f );
				anyNonZero = true;
			}
		}
		ApplyLipsyncToMorphs( sv, modelIdx, e.number, animOut.facialMorphs, weights, anyNonZero );
		if ( anyNonZero )
		{
			++gFrameMorphUsed;
			outRe.dfoMorphWeights = weights.data();
			outRe.numDfoMorphs = numMorphs;
		}
	}
}

int gFrameBeamLights = 0;

void SubmitBeamQuad( const vec3_t start, const vec3_t end, float halfWidth, qhandle_t hShader,
					 byte r, byte g, byte b, byte a )
{
	if ( hShader <= 0 || a <= 1 )
		return;
	vec3_t delta;
	VectorSubtract( end, start, delta );
	if ( VectorLengthSquared( delta ) < 0.25f )
		return;

	// RND-01: Route ET_BEAM / weapon beams through GPU-instanced EnergyBeam (1 instance,
	// two-sided HDR incandescent core + plasma halo + sliding dynamic light along beam).
	const float w = std::clamp( halfWidth, 0.75f, 32.0f );
	refFxInstance_t inst{};
	VectorCopy( start, inst.posRadius );
	inst.posRadius[3] = w;
	VectorCopy( end, inst.axisOrEnd );
	inst.axisOrEnd[3] = w;
	inst.color[0] = r * ( 1.0f / 255.0f );
	inst.color[1] = g * ( 1.0f / 255.0f );
	inst.color[2] = b * ( 1.0f / 255.0f );
	inst.color[3] = a * ( 1.0f / 255.0f );
	inst.fxParams[0] = static_cast<float>( RFX_MODE_ENERGY_BEAM );
	inst.fxParams[1] = -1.0f;
	inst.fxParams[2] = 1.0f;
	inst.fxParams[3] = static_cast<float>( gFrameTimeUs % 3600000000LL ) * 1e-6f;
	inst.fireParams[0] = 1.0f;
	inst.fireParams[1] = 1.35f;
	inst.fireParams[2] = 26.0f;
	inst.fireParams[3] = 0.0f;

	Trap( CG_R_ADDFXINSTANCES, (intptr_t)hShader, (intptr_t)&inst, 1, RFX_FLAG_BLEND_ADDITIVE );

	if ( gFrameBeamLights < df3::cgame::kMaxBeamLightsPerFrame )
	{
		const auto sl = df3::cgame::ComputeBeamSlideLight( start, end, gFrameViewOrg, w, inst.color, inst.color[3] );
		if ( sl.valid )
		{
			++gFrameBeamLights;
			vec3_t org = { sl.origin[0], sl.origin[1], sl.origin[2] };
			Trap( CG_R_ADDLIGHTTOSCENE, (intptr_t)org, FloatAsInt( sl.radius ),
				  FloatAsInt( sl.rgb[0] ), FloatAsInt( sl.rgb[1] ), FloatAsInt( sl.rgb[2] ) );
		}
	}
}

void SubmitBeamEntity( const hz_sv::EntitySnapshot &e )
{
	if ( e.alpha <= 0.01f )
		return;
	vec3_t delta;
	VectorSubtract( e.origin2, e.origin, delta );
	if ( VectorLengthSquared( delta ) < 0.25f )
		return;

	qhandle_t hShader = 0;
	if ( !e.beamShaderPath.empty() )
		hShader = ResolveShaderHandle( e.beamShaderPath );
	if ( hShader <= 0 && !e.modelPath.empty() )
		hShader = ResolveShaderHandle( e.modelPath );
	if ( hShader <= 0 )
		hShader = ResolveShaderHandle( "phaserbeam01" );
	if ( hShader <= 0 )
		hShader = gWhiteShader;
	if ( hShader <= 0 )
		return;
	byte r = 255, g = 190, b = 90;
	if ( e.constantLight != 0 )
	{
		r = (byte)( e.constantLight & 0xFFu );
		g = (byte)( ( e.constantLight >> 8 ) & 0xFFu );
		b = (byte)( ( e.constantLight >> 16 ) & 0xFFu );
	}
	const byte a = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
	SubmitBeamQuad( e.origin, e.origin2, std::clamp( e.scale * 0.75f, 1.0f, 8.0f ), hShader, r, g, b, a );
}

void SubmitEntityWithCustomShader( hz_sv::HazardServer &sv,
								   const hz_sv::EntitySnapshot &e,
								   refEntity_t &ent )
{
	const bool hasCustom = ( ( e.eFlags & kHzEfEffectCustom ) != 0 ) && !e.customShaderPath.empty();
	const bool forceAlphaFx = ( e.renderfx & kHzRfForceAlphaEffects ) != 0;
	const bool forceAlphaModel = ( e.renderfx & kHzRfForceAlpha ) != 0;

	if ( hasCustom && forceAlphaFx )
	{
		// TransportOut phase 1 / TransportIn phase 2: base model stays opaque while
		// the additive transporter shader fades in/out over it.
		ent.shaderRGBA[3] = 255;
		Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&ent );
	}
	else if ( forceAlphaModel && e.alpha < 0.995f )
	{
		// TransportOut phase 2 / TransportIn phase 1: fade base model smoothly.
		const byte a = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
		if ( a > 2 )
		{
			ent.renderfx |= RF_ALPHA_FADE;
			ent.shaderRGBA[3] = a;
			Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&ent );
		}
	}
	else
	{
		Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&ent );
	}

	if ( hasCustom )
	{
		const qhandle_t hCustom = ResolveShaderHandle( e.customShaderPath );
		if ( hCustom > 0 )
		{
			refEntity_t fx = ent;
			fx.customShader = hCustom;
			fx.shaderTime = e.shaderTime;
			if ( !e.bmodel && e.modelIndex > 0 )
			{
				fx.dfoHiddenSurfaceMask |= hz_sv::ModelNoCustomShaderMask( sv, e.modelIndex );
			}
			// Additive custom shaders (transport, transport-borg) modulate brightness via RGB.
			const byte a = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
			fx.shaderRGBA[0] = a;
			fx.shaderRGBA[1] = a;
			fx.shaderRGBA[2] = a;
			fx.shaderRGBA[3] = a;
			if ( a > 2 )
				Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&fx );
		}
	}
}

void SubmitEntityLoopSound( const hz_sv::EntitySnapshot &e, const vec3_t origin )
{
	if ( e.loopSoundPath.empty() )
		return;
	const float distSq = DistanceSquared( origin, gFrameViewOrg );
	if ( df3::cgame::ShouldCullLoopSound( std::sqrt( std::max( 0.0f, distSq ) ) ) )
		return;
	const sfxHandle_t sfx = ResolveSoundHandle( e.loopSoundPath );
	if ( sfx <= 0 )
		return;
	vec3_t org = { origin[0], origin[1], origin[2] };
	vec3_t vel = { 0.0f, 0.0f, 0.0f };
	Trap( CG_S_ADDLOOPINGSOUND, (intptr_t)e.number, (intptr_t)org, (intptr_t)vel, (intptr_t)sfx );
}

cg_fx::FxHostCallbacks BuildFxHostCallbacks()
{
	cg_fx::FxHostCallbacks cb;
	cb.registerShader = []( std::string_view name ) -> int32_t {
		return ResolveShaderHandle( std::string( name ) );
	};
	cb.registerModel = []( std::string_view name ) -> int32_t {
		return ResolveModelHandle( std::string( name ) );
	};
	cb.registerSound = []( std::string_view name ) -> int32_t {
		return ResolveSoundHandle( std::string( name ) );
	};
	cb.addRefEntity = []( const void *refEntity ) {
		Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)refEntity );
	};
	cb.addPoly = []( int32_t shader, int32_t numVerts, const void *verts ) {
		Trap( CG_R_ADDPOLYTOSCENE, (intptr_t)shader, (intptr_t)numVerts, (intptr_t)verts );
	};
	cb.addFxInstances = []( int32_t shader, const void *instances, int32_t count, int32_t flags ) {
		Trap( CG_R_ADDFXINSTANCES, (intptr_t)shader, (intptr_t)instances, (intptr_t)count, (intptr_t)flags );
	};
	cb.addLight = []( const float origin[3], float radius, float r, float g, float b ) {
		vec3_t org = { origin[0], origin[1], origin[2] };
		Trap( CG_R_ADDLIGHTTOSCENE, (intptr_t)org, FloatAsInt( radius ),
			  FloatAsInt( r ), FloatAsInt( g ), FloatAsInt( b ) );
	};
	cb.addDecal = []( const void *refDecal ) {
		Trap( CG_R_ADDDECAL, (intptr_t)refDecal );
	};
	cb.startSound = []( const float origin[3], int32_t entNum, int32_t channel, int32_t sfx ) {
		const float dx = origin[0] - gFrameViewOrg[0];
		const float dy = origin[1] - gFrameViewOrg[1];
		const float dz = origin[2] - gFrameViewOrg[2];
		df3::cgame::SoundRouteInput rIn{};
		rIn.channel = channel;
		rIn.hasOrigin = true;
		rIn.minDist = -1.0f;
		rIn.distToListener = std::sqrt( dx * dx + dy * dy + dz * dz );
		if ( df3::cgame::RouteEf2Sound( rIn ).route == df3::cgame::SoundRoute::Cull )
			return;
		if ( !gFxSoundThrottle.Allow( sfx, gFrameTimeUs ) )
			return;
		vec3_t org = { origin[0], origin[1], origin[2] };
		Trap( CG_S_STARTSOUND, (intptr_t)org, (intptr_t)entNum, (intptr_t)channel, (intptr_t)sfx );
	};
	cb.startLocalSound = []( int32_t sfx, int32_t channel ) {
		Trap( CG_S_STARTLOCALSOUND, (intptr_t)sfx, (intptr_t)channel );
	};
	cb.addLoopingSound = []( int32_t entNum, const float origin[3], const float vel[3], int32_t sfx ) {
		const float dx = origin[0] - gFrameViewOrg[0];
		const float dy = origin[1] - gFrameViewOrg[1];
		const float dz = origin[2] - gFrameViewOrg[2];
		if ( df3::cgame::ShouldCullLoopSound( std::sqrt( dx * dx + dy * dy + dz * dz ) ) )
			return;
		vec3_t org = { origin[0], origin[1], origin[2] };
		vec3_t v = { vel[0], vel[1], vel[2] };
		Trap( CG_S_ADDLOOPINGSOUND, (intptr_t)entNum, (intptr_t)org, (intptr_t)v, (intptr_t)sfx );
	};
	cb.cameraShake = []( const float origin[3], float intensity, int32_t radius, int64_t /*durationUs*/ ) {
		const float dx = origin[0] - gFrameViewOrg[0];
		const float dy = origin[1] - gFrameViewOrg[1];
		const float dz = origin[2] - gFrameViewOrg[2];
		const float dist = std::sqrt( dx * dx + dy * dy + dz * dz );
		const float r = ( radius > 0 ) ? (float)radius : 512.0f;
		if ( dist < r )
			CG_Camera_AddTrauma( std::clamp( intensity * ( 1.0f - dist / r ), 0.0f, 1.0f ) );
	};
	cb.raycast = []( const float origin[3], const float dir[3], float maxDist, cg_fx::PhysicsRayHit &outHit ) -> bool {
		df3::physics::PhysicsWorld *world = DF3_Physics_EnsureReady();
		if ( !world )
			return false;
		df3::physics::RaycastHit rhit;
		if ( !world->Raycast( origin, dir, maxDist, rhit,
							  df3::physics::LayerMaskBit( df3::physics::Layer::StaticWorld ) ) )
			return false;
		outHit.hit = rhit.hit;
		outHit.fraction = rhit.fraction;
		std::memcpy( outHit.position, rhit.position, sizeof( outHit.position ) );
		std::memcpy( outHit.normal, rhit.normal, sizeof( outHit.normal ) );
		return true;
	};
	return cb;
}

void SubmitEntityDLight( const hz_sv::EntitySnapshot &e )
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

void EmitSparkOrVaporInstances( const float origin[3], const float normal[3], int count, bool inVacuum, bool vaporPlume )
{
	const qhandle_t hSpr = ResolveShaderHandle( vaporPlume ? "steam" : "spark" );
	const qhandle_t sh = ( hSpr > 0 ) ? hSpr : gWhiteShader;
	if ( sh <= 0 || !origin )
		return;
	const int nCount = std::clamp( count, 1, 24 );
	const float nx = normal ? normal[0] : 0.0f;
	const float ny = normal ? normal[1] : 0.0f;
	const float nz = normal ? normal[2] : 1.0f;
	const int extraFlags = ( inVacuum || vaporPlume ) ? ( 16 << 3 ) : 0;

	for ( int i = 0; i < nCount; ++i )
	{
		const float seed = static_cast<float>( ( gFrameTimeUs + i * 7919LL ) % 10000LL ) * 0.0006283f;
		const float sx = std::cos( seed * 3.1f + (float)i );
		const float sy = std::sin( seed * 4.7f - (float)i );
		const float sz = std::sin( seed * 2.3f + (float)i * 1.3f );
		refFxInstance_t inst{};
		if ( vaporPlume )
		{
			inst.posRadius[0] = origin[0] + nx * ( 4.0f + (float)i * 3.0f ) + sx * 4.0f;
			inst.posRadius[1] = origin[1] + ny * ( 4.0f + (float)i * 3.0f ) + sy * 4.0f;
			inst.posRadius[2] = origin[2] + nz * ( 4.0f + (float)i * 3.0f ) + sz * 4.0f;
			inst.posRadius[3] = 8.0f + (float)( i % 4 ) * 3.5f;
			inst.color[0] = 0.72f;
			inst.color[1] = 0.88f;
			inst.color[2] = 1.00f;
			inst.color[3] = 0.36f;
			inst.fxParams[0] = static_cast<float>( RFX_MODE_BILLBOARD | extraFlags );
			inst.fxParams[1] = 10.0f;
			inst.fxParams[2] = 1.0f;
			inst.fxParams[3] = gFrameTimeSec;
			Trap( CG_R_ADDFXINSTANCES, (intptr_t)sh, (intptr_t)&inst, 1, RFX_FLAG_BLEND_ALPHA );
		}
		else
		{
			const float len = 14.0f + (float)( i % 5 ) * 5.0f;
			inst.posRadius[0] = origin[0];
			inst.posRadius[1] = origin[1];
			inst.posRadius[2] = origin[2];
			inst.posRadius[3] = 1.4f;
			inst.axisOrEnd[0] = origin[0] + ( nx * 0.7f + sx * 0.6f ) * len;
			inst.axisOrEnd[1] = origin[1] + ( ny * 0.7f + sy * 0.6f ) * len;
			inst.axisOrEnd[2] = origin[2] + ( nz * 0.7f + sz * 0.6f ) * len;
			inst.axisOrEnd[3] = 0.35f;
			inst.color[0] = inVacuum ? 0.65f : 1.55f;
			inst.color[1] = inVacuum ? 0.90f : 1.15f;
			inst.color[2] = inVacuum ? 1.45f : 0.45f;
			inst.color[3] = 0.95f;
			inst.fxParams[0] = static_cast<float>( RFX_MODE_VELOCITY_STREAK | extraFlags );
			inst.fxParams[1] = 6.0f;
			inst.fxParams[2] = 1.0f;
			inst.fxParams[3] = gFrameTimeSec;
			Trap( CG_R_ADDFXINSTANCES, (intptr_t)sh, (intptr_t)&inst, 1, RFX_FLAG_BLEND_ADDITIVE );
		}
	}
}

void InitDmgCascadeBridge()
{
	gDmgCascade.Reset();
	cg_dmg::DmgCascadeCallbacks cb;
	cb.extinguishScreenLight = []( const float origin[3], float radius, void * ) {
		if ( !origin )
			return;
		vec3_t org = { origin[0], origin[1], origin[2] };
		Trap( CG_R_EXTINGUISH_SCREEN_LIGHT, (intptr_t)org, FloatAsInt( radius ) );
	};
	cb.emitSparks = []( const float origin[3], const float normal[3], int count, bool inVacuum, void * ) {
		EmitSparkOrVaporInstances( origin, normal, count, inVacuum, false );
	};
	cb.emitGasJet = []( const float origin[3], const float normal[3], float intensity, void * ) {
		const int count = std::clamp( (int)std::lround( intensity * 4.0f ), 2, 12 );
		EmitSparkOrVaporInstances( origin, normal, count, true, true );
	};
	cb.addWorldDecal = []( const float origin[3], const float normal[3], float radius, bool coolingEmber, void * ) {
		const qhandle_t hBurn = ResolveShaderHandle( "blastmark2" );
		const qhandle_t hGlow = ResolveShaderHandle( "assaultmark-glow" );
		if ( hBurn > 0 )
		{
			refDecal_t d{};
			d.hShader = hBurn;
			VectorCopy( origin, d.origin );
			VectorCopy( normal, d.dir );
			d.radius = std::max( 2.0f, radius );
			d.rgba[0] = d.rgba[1] = d.rgba[2] = 1.0f;
			d.rgba[3] = 0.90f;
			d.alphaFade = qtrue;
			d.durationMs = -1;
			Trap( CG_R_ADDDECAL, (intptr_t)&d );
		}
		if ( coolingEmber && hGlow > 0 )
		{
			refDecal_t g{};
			g.hShader = hGlow;
			VectorCopy( origin, g.origin );
			VectorCopy( normal, g.dir );
			g.radius = std::max( 2.0f, radius * 0.8f );
			g.rgba[0] = 1.0f;
			g.rgba[1] = 0.55f;
			g.rgba[2] = 0.16f;
			g.rgba[3] = 1.0f;
			g.alphaFade = qfalse;
			g.durationMs = 2000;
			g.fadeMs = 1600;
			Trap( CG_R_ADDDECAL, (intptr_t)&g );
		}
	};
	cb.addGlassCrackDecal = []( const float origin[3], const float normal[3], float radius, void * ) {
		qhandle_t hCrack = ResolveShaderHandle( "textures/common/fracture_small" );
		if ( hCrack <= 0 )
			hCrack = ResolveShaderHandle( "textures/common/crack1" );
		if ( hCrack <= 0 )
			hCrack = ResolveShaderHandle( "disblastmark" );
		if ( hCrack <= 0 )
			hCrack = ResolveShaderHandle( "blastmark2" );
		if ( hCrack > 0 )
		{
			refDecal_t d{};
			d.hShader = hCrack;
			VectorCopy( origin, d.origin );
			VectorCopy( normal, d.dir );
			d.radius = std::max( 4.0f, radius );
			d.rgba[0] = 0.82f;
			d.rgba[1] = 0.94f;
			d.rgba[2] = 1.00f;
			d.rgba[3] = 0.95f;
			d.alphaFade = qtrue;
			d.durationMs = -1;
			Trap( CG_R_ADDDECAL, (intptr_t)&d );
		}
	};
	cb.addDfoScorch = []( int entityKey, const float hitPos[3], const float rayDir[3], float size, bool coolingEmber, void * ) {
		auto pit = gResolvedParents.find( entityKey - 1 );
		if ( pit == gResolvedParents.end() || !pit->second.valid || pit->second.hModel <= 0 )
			return;
		const ResolvedEntXform &vx = pit->second;
		const qhandle_t hBurn = ResolveShaderHandle( "blastmark2" );
		const qhandle_t hGlow = ResolveShaderHandle( "assaultmark-glow" );
		refDfoScorch_t sc{};
		sc.entityKey = entityKey;
		sc.hModel = vx.hModel;
		VectorCopy( vx.origin, sc.entOrigin );
		std::memcpy( sc.entAxis, vx.renderAxis, sizeof( sc.entAxis ) );
		VectorCopy( hitPos, sc.hitLocation );
		VectorCopy( rayDir, sc.rayDirection );
		sc.depth = 32.0f;
		sc.skinMatrices = vx.skinMatrices;
		sc.numBones = vx.numBones;
		if ( hBurn > 0 )
		{
			sc.shader = hBurn;
			sc.sizeU = sc.sizeV = std::max( 4.0f, size );
			sc.fadeRGB = qfalse;
			sc.tint[0] = sc.tint[1] = sc.tint[2] = 1.0f;
			sc.tint[3] = 0.92f;
			Trap( CG_R_ADDDFOSCORCH, (intptr_t)&sc );
		}
		if ( coolingEmber && hGlow > 0 )
		{
			sc.shader = hGlow;
			sc.sizeU = sc.sizeV = std::max( 3.0f, size * 0.8f );
			sc.lifeTimeMs = 2200;
			sc.fadeOutMs = 1800;
			sc.fadeRGB = qtrue;
			sc.tint[0] = 1.0f;
			sc.tint[1] = 0.52f;
			sc.tint[2] = 0.14f;
			sc.tint[3] = 1.0f;
			Trap( CG_R_ADDDFOSCORCH, (intptr_t)&sc );
		}
	};
	cb.addDfoHullCrater = []( int entityKey, const float hitPos[3], const float rayDir[3], float size, void * ) {
		auto pit = gResolvedParents.find( entityKey - 1 );
		if ( pit == gResolvedParents.end() || !pit->second.valid || pit->second.hModel <= 0 )
			return;
		const ResolvedEntXform &vx = pit->second;
		qhandle_t hCrater = ResolveShaderHandle( "hull_crater" );
		if ( hCrater <= 0 )
			hCrater = ResolveShaderHandle( "blastmark2" );
		const qhandle_t hGlow = ResolveShaderHandle( "assaultmark-glow" );
		refDfoScorch_t sc{};
		sc.entityKey = entityKey;
		sc.hModel = vx.hModel;
		VectorCopy( vx.origin, sc.entOrigin );
		std::memcpy( sc.entAxis, vx.renderAxis, sizeof( sc.entAxis ) );
		VectorCopy( hitPos, sc.hitLocation );
		VectorCopy( rayDir, sc.rayDirection );
		sc.depth = 36.0f;
		sc.skinMatrices = vx.skinMatrices;
		sc.numBones = vx.numBones;
		if ( hCrater > 0 )
		{
			sc.shader = hCrater;
			sc.sizeU = sc.sizeV = std::max( 6.0f, size );
			sc.fadeRGB = qfalse;
			sc.tint[0] = sc.tint[1] = sc.tint[2] = 1.0f;
			sc.tint[3] = 0.96f;
			Trap( CG_R_ADDDFOSCORCH, (intptr_t)&sc );
		}
		if ( hGlow > 0 )
		{
			sc.shader = hGlow;
			sc.sizeU = sc.sizeV = std::max( 4.0f, size * 0.72f );
			sc.lifeTimeMs = 2400;
			sc.fadeOutMs = 1900;
			sc.fadeRGB = qtrue;
			sc.tint[0] = 1.0f;
			sc.tint[1] = 0.50f;
			sc.tint[2] = 0.12f;
			sc.tint[3] = 1.0f;
			Trap( CG_R_ADDDFOSCORCH, (intptr_t)&sc );
		}
	};
	cb.screenShake = []( float intensity, int /*durationMs*/, void * ) {
		CG_Camera_AddTrauma( std::clamp( intensity, 0.0f, 1.0f ) );
	};
	cg_dmg::BindDebrisPoolCallbacks( cb, &gDmgDebrisPool );
	gDmgCascade.SetCallbacks( cb );
}

void RenderDmgDebrisPool( const vec3_t viewOrg, bool inVacuum )
{
	if ( !gDmgDebrisPool.IsInitialized() )
		return;
	if ( gDmgDebrisPool.ActivePieceCount() == 0 && gDmgDebrisPool.ActiveParticleCount() == 0 )
		return;

	const qhandle_t shAlpha = gWhiteShader;
	const qhandle_t hSpark = ResolveShaderHandle( "spark" );
	const qhandle_t shAdd = ( hSpark > 0 ) ? hSpark : gWhiteShader;
	if ( shAlpha <= 0 )
		return;

	constexpr float kMaxDrawDistSq = 3500.0f * 3500.0f;
	for ( const df3::physics::DebrisPiece &p : gDmgDebrisPool.Pieces() )
	{
		if ( !p.active || !p.bodySpawned || p.alpha <= 0.02f || p.scaleFade <= 0.05f )
			continue;
		const float dx = p.position[0] - viewOrg[0];
		const float dy = p.position[1] - viewOrg[1];
		const float dz = p.position[2] - viewOrg[2];
		if ( dx * dx + dy * dy + dz * dz > kMaxDrawDistSq )
			continue;

		const float qx = p.rotationXYZW[0], qy = p.rotationXYZW[1], qz = p.rotationXYZW[2], qw = p.rotationXYZW[3];
		const float nzX = 2.0f * ( qx * qz + qw * qy );
		const float nzY = 2.0f * ( qy * qz - qw * qx );
		const float nzZ = 1.0f - 2.0f * ( qx * qx + qy * qy );
		const float rxX = 1.0f - 2.0f * ( qy * qy + qz * qz );
		const float rxY = 2.0f * ( qx * qy + qw * qz );

		refFxInstance_t inst{};
		inst.posRadius[0] = p.position[0];
		inst.posRadius[1] = p.position[1];
		inst.posRadius[2] = p.position[2];
		inst.posRadius[3] = std::max( 1.2f, std::max( p.scale[0], p.scale[1] ) * p.scaleFade );
		inst.axisOrEnd[0] = nzX;
		inst.axisOrEnd[1] = nzY;
		inst.axisOrEnd[2] = nzZ;
		inst.axisOrEnd[3] = std::atan2( rxY, rxX );
		const bool isGlass = ( p.kind == df3::physics::DebrisKind::GlassShard );
		inst.color[0] = ( isGlass ? 0.72f : 0.36f ) * p.tintRGBA[0] + p.heat * 1.1f;
		inst.color[1] = ( isGlass ? 0.90f : 0.40f ) * p.tintRGBA[1] + p.heat * 0.4f;
		inst.color[2] = ( isGlass ? 1.00f : 0.45f ) * p.tintRGBA[2] + p.heat * 0.1f;
		inst.color[3] = std::clamp( p.alpha, 0.0f, 1.0f );
		inst.fxParams[0] = static_cast<float>( RFX_MODE_ORIENTED_QUAD );
		inst.fxParams[1] = -1.0f;
		inst.fxParams[2] = 1.0f;
		inst.fxParams[3] = p.ageSec;
		Trap( CG_R_ADDFXINSTANCES, (intptr_t)shAlpha, (intptr_t)&inst, 1, RFX_FLAG_BLEND_ALPHA );
	}

	for ( const df3::physics::DebrisParticle &pt : gDmgDebrisPool.Particles() )
	{
		if ( pt.lifetimeSec <= 1e-4f || pt.ageSec >= pt.lifetimeSec )
			continue;
		if ( inVacuum && pt.kind == df3::physics::ParticleKind::Smoke )
			continue;
		const float t = std::clamp( pt.ageSec / pt.lifetimeSec, 0.0f, 1.0f );
		const float fade = std::clamp( pt.color[3] * ( 1.0f - t ), 0.0f, 1.0f );
		if ( fade <= 0.01f )
			continue;

		refFxInstance_t inst{};
		inst.posRadius[0] = pt.position[0];
		inst.posRadius[1] = pt.position[1];
		inst.posRadius[2] = pt.position[2];
		inst.posRadius[3] = std::max( 0.5f, pt.radius + ( pt.endRadius - pt.radius ) * t );
		inst.fxParams[2] = 1.0f;
		inst.fxParams[3] = pt.ageSec;

		if ( pt.kind == df3::physics::ParticleKind::Spark )
		{
			const float spd = std::sqrt( pt.velocity[0] * pt.velocity[0] + pt.velocity[1] * pt.velocity[1] + pt.velocity[2] * pt.velocity[2] );
			const float inv = ( spd > 1e-3f ) ? ( std::clamp( spd * 0.03f, 3.0f, 28.0f ) / spd ) : 0.0f;
			inst.axisOrEnd[0] = pt.position[0] - pt.velocity[0] * inv;
			inst.axisOrEnd[1] = pt.position[1] - pt.velocity[1] * inv;
			inst.axisOrEnd[2] = pt.position[2] - pt.velocity[2] * inv;
			inst.axisOrEnd[3] = inst.posRadius[3] * 0.35f;
			inst.color[0] = pt.color[0] * 1.4f;
			inst.color[1] = pt.color[1] * 1.3f;
			inst.color[2] = pt.color[2] * 1.2f;
			inst.color[3] = fade;
			inst.fxParams[0] = static_cast<float>( RFX_MODE_VELOCITY_STREAK | ( inVacuum ? ( 16 << 3 ) : 0 ) );
			inst.fxParams[1] = 8.0f;
			Trap( CG_R_ADDFXINSTANCES, (intptr_t)shAdd, (intptr_t)&inst, 1, RFX_FLAG_BLEND_ADDITIVE );
		}
		else
		{
			inst.color[0] = pt.color[0];
			inst.color[1] = pt.color[1];
			inst.color[2] = pt.color[2];
			inst.color[3] = fade;
			inst.fxParams[0] = static_cast<float>( RFX_MODE_BILLBOARD | ( 16 << 3 ) );
			inst.fxParams[1] = 8.0f;
			Trap( CG_R_ADDFXINSTANCES, (intptr_t)shAlpha, (intptr_t)&inst, 1, RFX_FLAG_BLEND_ALPHA );
		}
	}
}

void EmitWeaponSteamVent( const vec3_t origin, const vec3_t dir, bool inVacuum )
{
	vec3_t ventPos;
	VectorMA( origin, 10.0f, dir, ventPos );
	EmitSparkOrVaporInstances( ventPos, dir, inVacuum ? 5 : 8, true, true );
}

void RenderBorgSyncRing( const vec3_t origin, float curRadius, float alpha )
{
	const qhandle_t hBeam = ResolveShaderHandle( "phaserbeam01" );
	const qhandle_t sh = ( hBeam > 0 ) ? hBeam : gWhiteShader;
	if ( sh <= 0 || curRadius < 4.0f || alpha <= 0.01f )
		return;

	constexpr int kSegs = 20;
	const byte aByte = (byte)std::clamp( (int)( alpha * 235.0f ), 0, 255 );
	for ( int i = 0; i < kSegs; ++i )
	{
		const float a0 = ( 6.2831853f * i ) / kSegs;
		const float a1 = ( 6.2831853f * ( i + 1 ) ) / kSegs;
		vec3_t p0 = { origin[0] + std::cos( a0 ) * curRadius, origin[1] + std::sin( a0 ) * curRadius, origin[2] + 36.0f };
		vec3_t p1 = { origin[0] + std::cos( a1 ) * curRadius, origin[1] + std::sin( a1 ) * curRadius, origin[2] + 36.0f };
		SubmitBeamQuad( p0, p1, 4.5f, sh, 40, 255, 110, aByte );
	}
	vec3_t org = { origin[0], origin[1], origin[2] + 36.0f };
	Trap( CG_R_ADDLIGHTTOSCENE, (intptr_t)org, FloatAsInt( std::min( curRadius * 0.45f, 360.0f ) ),
		  FloatAsInt( 0.15f * alpha ), FloatAsInt( 1.25f * alpha ), FloatAsInt( 0.35f * alpha ) );
}

void RenderPatternEnhancerFilaments( const std::vector<hz_sv::EntitySnapshot> &ents )
{
	std::array<vec3_t, 8> pts{};
	int count = 0;
	for ( const auto &e : ents )
	{
		if ( e.hidden || e.modelPath.empty() )
			continue;
		const std::string lowM = LowerAscii( e.modelPath );
		if ( lowM.find( "enhancer" ) != std::string::npos || lowM.find( "tripod" ) != std::string::npos )
		{
			pts[count][0] = e.origin[0];
			pts[count][1] = e.origin[1];
			pts[count][2] = e.origin[2] + 28.0f;
			if ( ++count >= 8 )
				break;
		}
	}
	if ( count < 2 )
		return;
	const qhandle_t hBeam = ResolveShaderHandle( "phaserbeam01" );
	const qhandle_t sh = ( hBeam > 0 ) ? hBeam : gWhiteShader;
	if ( sh <= 0 )
		return;
	constexpr float kMaxLinkDistSq = 768.0f * 768.0f;
	for ( int i = 0; i < count; ++i )
	{
		for ( int j = i + 1; j < count; ++j )
		{
			if ( DistanceSquared( pts[i], pts[j] ) <= kMaxLinkDistSq )
			{
				SubmitBeamQuad( pts[i], pts[j], 1.6f, sh, 64, 210, 255, 175 );
			}
		}
	}
}

void PlayLocalSfxWithFallback( const char *primary, const char *fallback, int channel )
{
	sfxHandle_t sfx = ( primary && *primary ) ? ResolveSoundHandle( primary ) : 0;
	if ( sfx <= 0 && fallback && *fallback )
		sfx = ResolveSoundHandle( fallback );
	if ( sfx > 0 )
		Trap( CG_S_STARTLOCALSOUND, (intptr_t)sfx, (intptr_t)channel );
}

void StepTacticalFeedbackSfx( const hz_sv::PlayerSnapshot &ps, bool isSliding )
{
	if ( !ps.valid )
		return;
	if ( !gTactSfxInit )
	{
		gTactSfxInit = true;
		gPrevSlidingSfx = isSliding;
		gPrevThermalCoreCd = ps.thermalCoreCooldownSec;
		gPrevThermalCoreCount = ps.thermalCores.size();
		gPrevHoloDecoyActive = ps.holoDecoyActive;
		gPrevTactTurretActive = ps.tacticalTurretActive;
		gPrevSupplyCrateActive = ps.supplyCrateActive;
		gPrevDeckAlertLevel = ps.deckAlertLevel;
		gPrevOverheatStateSfx = ps.weaponOverheatState;
		return;
	}

	if ( isSliding && !gPrevSlidingSfx )
		PlayLocalSfxWithFallback( "sound/weapons/whooshshort.wav", "sound/misc/land.wav", CHAN_AUTO );

	if ( ps.thermalCores.size() > gPrevThermalCoreCount ||
		 ps.thermalCoreCooldownSec > gPrevThermalCoreCd + 1.0f )
	{
		PlayLocalSfxWithFallback( "sound/weapons/whooshlong.wav", "sound/weapons/phaser/phaser_alt.wav", CHAN_WEAPON );
	}

	if ( ps.holoDecoyActive && !gPrevHoloDecoyActive )
		PlayLocalSfxWithFallback( "sound/environment/computer/holo_change.wav", "sound/environment/computer/lcars_yes.wav", CHAN_LOCAL_SOUND );

	if ( ps.tacticalTurretActive && !gPrevTactTurretActive )
		PlayLocalSfxWithFallback( "sound/environment/transporter/transport_fast.wav", "sound/environment/transporter/transport1.wav", CHAN_LOCAL_SOUND );

	if ( ps.supplyCrateActive && !gPrevSupplyCrateActive )
		PlayLocalSfxWithFallback( "sound/environment/transporter/transport1.wav", "sound/environment/transporter/transport_fast.wav", CHAN_LOCAL_SOUND );

	if ( ps.deckAlertLevel != gPrevDeckAlertLevel )
	{
		if ( ps.deckAlertLevel == 2 )
			PlayLocalSfxWithFallback( "sound/ships/enterprise/ent_redalert.wav", "sound/environment/computer/alarm1.wav", CHAN_LOCAL_SOUND );
		else if ( ps.deckAlertLevel == 1 || ps.deckAlertLevel == 4 )
			PlayLocalSfxWithFallback( "sound/environment/computer/astrometric_alert.wav", "sound/environment/computer/alarm1.wav", CHAN_LOCAL_SOUND );
		else if ( ps.deckAlertLevel == 3 )
			PlayLocalSfxWithFallback( "sound/ships/enterprise/ent_forcefield_down.wav", "sound/environment/computer/view_off.wav", CHAN_LOCAL_SOUND );
		else if ( gPrevDeckAlertLevel > 0 )
			PlayLocalSfxWithFallback( "sound/environment/computer/lcars_yes.wav", "sound/environment/computer/lcars_beep1.wav", CHAN_LOCAL_SOUND );
	}

	if ( ps.weaponOverheatState != gPrevOverheatStateSfx )
	{
		if ( ps.weaponOverheatState == 2 )
			PlayLocalSfxWithFallback( "sound/environment/computer/lcars_error.wav", "sound/weapons/noammo.wav", CHAN_WEAPON );
		else if ( ps.weaponOverheatState == 0 && gPrevOverheatStateSfx == 1 )
			PlayLocalSfxWithFallback( "sound/environment/steam/steam_release.wav", "sound/weapons/energy_reloadstop.wav", CHAN_WEAPON );
		else if ( ps.weaponOverheatState == 1 && gPrevOverheatStateSfx == 0 )
			PlayLocalSfxWithFallback( "sound/environment/steam/steam_burst.wav", "sound/misc/mp_warn1.wav", CHAN_WEAPON );
	}

	gPrevSlidingSfx = isSliding;
	gPrevThermalCoreCd = ps.thermalCoreCooldownSec;
	gPrevThermalCoreCount = ps.thermalCores.size();
	gPrevHoloDecoyActive = ps.holoDecoyActive;
	gPrevTactTurretActive = ps.tacticalTurretActive;
	gPrevSupplyCrateActive = ps.supplyCrateActive;
	gPrevDeckAlertLevel = ps.deckAlertLevel;
	gPrevOverheatStateSfx = ps.weaponOverheatState;
}

void RenderTacticalWorldGadgets( const hz_sv::PlayerSnapshot &ps )
{
	if ( !ps.valid )
		return;

	const qhandle_t hBeam = ResolveShaderHandle( "phaserbeam01" );
	const qhandle_t beamSh = ( hBeam > 0 ) ? hBeam : gWhiteShader;
	const qhandle_t hSpark = ResolveShaderHandle( "spark" );
	const qhandle_t orbSh = ( hSpark > 0 ) ? hSpark : gWhiteShader;

	// TACT-01: Render active Holo-Decoy with the player's animated skeletal pose and cyan emitter glow.
	if ( ps.holoDecoyActive )
	{
		if ( auto pit = gResolvedParents.find( 0 ); pit != gResolvedParents.end() && pit->second.hModel > 0 )
		{
			refEntity_t holo{};
			holo.reType = RT_MODEL;
			holo.hModel = pit->second.hModel;
			holo.dfoSkinMatrices = pit->second.skinMatrices;
			holo.numDfoBones = pit->second.numBones;
			holo.skinNum = pit->second.skinNum;
			holo.dfoHiddenSurfaceMask = pit->second.hiddenSurfaceMask;
			VectorCopy( ps.holoDecoyPos, holo.origin );
			VectorCopy( ps.holoDecoyPos, holo.oldorigin );
			vec3_t hAng = { 0.0f, ps.holoDecoyYaw, 0.0f };
			AnglesToAxis( hAng, holo.axis );
			holo.renderfx = RF_HOLOGRAM | RF_NOSHADOW;
			holo.overlayMode = DF3_OVERLAY_HOLO_GRID;
			holo.overlayIntensity = 210;
			holo.overlayRGBA[0] = 72;
			holo.overlayRGBA[1] = 218;
			holo.overlayRGBA[2] = 255;
			holo.overlayRGBA[3] = 220;
			holo.shaderRGBA[0] = 96;
			holo.shaderRGBA[1] = 224;
			holo.shaderRGBA[2] = 255;
			holo.shaderRGBA[3] = 175;
			holo.shaderTime = gFrameTimeSec;
			Trap( CG_R_ADDREFENTITYTOSCENE, reinterpret_cast<intptr_t>( &holo ) );

			vec3_t holoLight = { ps.holoDecoyPos[0], ps.holoDecoyPos[1], ps.holoDecoyPos[2] + 36.0f };
			Trap( CG_R_ADDLIGHTTOSCENE, (intptr_t)holoLight, FloatAsInt( 145.0f ),
				  FloatAsInt( 0.16f ), FloatAsInt( 0.72f ), FloatAsInt( 1.05f ) );
		}
	}

	// COMB-01: Render ejected Thermal Cores in 3D flight as pulsing orange-red energy orbs + flicker light.
	for ( const auto &core : ps.thermalCores )
	{
		const float urgency = 1.0f - std::clamp( core.fuseSec / 1.8f, 0.0f, 1.0f );
		const float pulseFreq = 9.0f + urgency * 14.0f;
		const float pulse = 0.5f + 0.5f * std::sin( gFrameTimeSec * pulseFreq );

		if ( orbSh > 0 )
		{
			refFxInstance_t fx[2]{};
			// Outer fiery orange-red corona.
			fx[0].posRadius[0] = core.pos[0];
			fx[0].posRadius[1] = core.pos[1];
			fx[0].posRadius[2] = core.pos[2];
			fx[0].posRadius[3] = 16.0f + 7.0f * pulse;
			fx[0].color[0] = 1.45f;
			fx[0].color[1] = 0.36f + 0.18f * pulse;
			fx[0].color[2] = 0.06f;
			fx[0].color[3] = 0.78f;
			fx[0].fxParams[0] = static_cast<float>( RFX_MODE_BILLBOARD );
			fx[0].fxParams[1] = 4.0f;
			fx[0].fxParams[2] = 1.0f;
			fx[0].fxParams[3] = gFrameTimeSec;

			// Inner hot white-gold thermal core.
			fx[1].posRadius[0] = core.pos[0];
			fx[1].posRadius[1] = core.pos[1];
			fx[1].posRadius[2] = core.pos[2];
			fx[1].posRadius[3] = 7.5f + 3.0f * pulse;
			fx[1].color[0] = 1.60f;
			fx[1].color[1] = 1.05f + 0.35f * pulse;
			fx[1].color[2] = 0.35f + 0.25f * urgency;
			fx[1].color[3] = 0.98f;
			fx[1].fxParams[0] = static_cast<float>( RFX_MODE_BILLBOARD );
			fx[1].fxParams[1] = 4.0f;
			fx[1].fxParams[2] = 1.0f;
			fx[1].fxParams[3] = gFrameTimeSec;

			Trap( CG_R_ADDFXINSTANCES, (intptr_t)orbSh, (intptr_t)fx, 2, RFX_FLAG_BLEND_ADDITIVE );
		}

		vec3_t coreOrg = { core.pos[0], core.pos[1], core.pos[2] };
		const float flickerRad = 180.0f + 35.0f * pulse;
		Trap( CG_R_ADDLIGHTTOSCENE, (intptr_t)coreOrg, FloatAsInt( flickerRad ),
			  FloatAsInt( 1.25f + 0.30f * pulse ), FloatAsInt( 0.42f + 0.16f * pulse ), FloatAsInt( 0.08f ) );
	}

	// TACT-01: Render beamed Tactical Auto-Turret as holographic Starfleet emitter/turret + cyan ring/light.
	if ( ps.tacticalTurretActive )
	{
		qhandle_t hTur = ResolveModelHandle( "model/enviro/worldmodel-ent-turret.dfo" );
		if ( hTur <= 0 )
			hTur = ResolveModelHandle( "model/enviro/enviro-model-ent-turret.dfo" );
		if ( hTur > 0 )
		{
			refEntity_t tur{};
			tur.reType = RT_MODEL;
			tur.hModel = hTur;
			VectorCopy( ps.tacticalTurretPos, tur.origin );
			VectorCopy( ps.tacticalTurretPos, tur.oldorigin );
			vec3_t tAng = { 0.0f, ps.tacticalTurretYaw, 0.0f };
			AnglesToAxis( tAng, tur.axis );
			tur.renderfx = RF_HOLOGRAM | RF_NOSHADOW;
			tur.overlayMode = DF3_OVERLAY_HOLO_GRID;
			tur.overlayIntensity = 205;
			tur.overlayRGBA[0] = 48;
			tur.overlayRGBA[1] = 224;
			tur.overlayRGBA[2] = 255;
			tur.overlayRGBA[3] = 225;
			tur.shaderRGBA[0] = 128;
			tur.shaderRGBA[1] = 232;
			tur.shaderRGBA[2] = 255;
			tur.shaderRGBA[3] = 215;
			tur.shaderTime = gFrameTimeSec;
			Trap( CG_R_ADDREFENTITYTOSCENE, reinterpret_cast<intptr_t>( &tur ) );
		}

		const float rot = gFrameTimeSec * 1.8f;
		if ( beamSh > 0 )
		{
			constexpr int kRingSegs = 12;
			constexpr float kRingR = 22.0f;
			for ( int i = 0; i < kRingSegs; ++i )
			{
				const float a0 = rot + ( 6.2831853f * i ) / kRingSegs;
				const float a1 = rot + ( 6.2831853f * ( i + 1 ) ) / kRingSegs;
				vec3_t p0 = { ps.tacticalTurretPos[0] + std::cos( a0 ) * kRingR,
							  ps.tacticalTurretPos[1] + std::sin( a0 ) * kRingR,
							  ps.tacticalTurretPos[2] + 6.0f };
				vec3_t p1 = { ps.tacticalTurretPos[0] + std::cos( a1 ) * kRingR,
							  ps.tacticalTurretPos[1] + std::sin( a1 ) * kRingR,
							  ps.tacticalTurretPos[2] + 6.0f };
				SubmitBeamQuad( p0, p1, 1.8f, beamSh, 56, 224, 255, 200 );
			}
			// Vertical emitter spine so turret reads clearly even at a distance.
			vec3_t b0 = { ps.tacticalTurretPos[0], ps.tacticalTurretPos[1], ps.tacticalTurretPos[2] + 4.0f };
			vec3_t b1 = { ps.tacticalTurretPos[0], ps.tacticalTurretPos[1], ps.tacticalTurretPos[2] + 34.0f };
			SubmitBeamQuad( b0, b1, 2.2f, beamSh, 64, 228, 255, 185 );
		}
		if ( orbSh > 0 )
		{
			refFxInstance_t orb{};
			orb.posRadius[0] = ps.tacticalTurretPos[0];
			orb.posRadius[1] = ps.tacticalTurretPos[1];
			orb.posRadius[2] = ps.tacticalTurretPos[2] + 32.0f;
			orb.posRadius[3] = 11.0f + 2.5f * std::sin( gFrameTimeSec * 6.5f );
			orb.color[0] = 0.22f;
			orb.color[1] = 0.92f;
			orb.color[2] = 1.35f;
			orb.color[3] = 0.88f;
			orb.fxParams[0] = static_cast<float>( RFX_MODE_BILLBOARD );
			orb.fxParams[1] = 4.0f;
			orb.fxParams[2] = 1.0f;
			orb.fxParams[3] = gFrameTimeSec;
			Trap( CG_R_ADDFXINSTANCES, (intptr_t)orbSh, (intptr_t)&orb, 1, RFX_FLAG_BLEND_ADDITIVE );
		}

		vec3_t turLight = { ps.tacticalTurretPos[0], ps.tacticalTurretPos[1], ps.tacticalTurretPos[2] + 32.0f };
		Trap( CG_R_ADDLIGHTTOSCENE, (intptr_t)turLight, FloatAsInt( 185.0f ),
			  FloatAsInt( 0.16f ), FloatAsInt( 0.82f ), FloatAsInt( 1.18f ) );
	}

	// TACT-01: Render beamed Starfleet Supply Crate + vertical transporter shimmer column.
	if ( ps.supplyCrateActive )
	{
		qhandle_t hCrate = ResolveModelHandle( "model/enviro/crate-k7-32x32.dfo" );
		if ( hCrate <= 0 )
			hCrate = ResolveModelHandle( "model/enviro/forever_crate.dfo" );
		if ( hCrate > 0 )
		{
			refEntity_t crate{};
			crate.reType = RT_MODEL;
			crate.hModel = hCrate;
			VectorCopy( ps.supplyCratePos, crate.origin );
			VectorCopy( ps.supplyCratePos, crate.oldorigin );
			vec3_t cAng = { 0.0f, 0.0f, 0.0f };
			AnglesToAxis( cAng, crate.axis );
			crate.renderfx = RF_NOSHADOW;
			crate.overlayMode = DF3_OVERLAY_HOLO_GRID;
			crate.overlayIntensity = 155;
			crate.overlayRGBA[0] = 96;
			crate.overlayRGBA[1] = 224;
			crate.overlayRGBA[2] = 255;
			crate.overlayRGBA[3] = 215;
			crate.shaderRGBA[0] = 235;
			crate.shaderRGBA[1] = 245;
			crate.shaderRGBA[2] = 255;
			crate.shaderRGBA[3] = 245;
			crate.shaderTime = gFrameTimeSec;
			Trap( CG_R_ADDREFENTITYTOSCENE, reinterpret_cast<intptr_t>( &crate ) );
		}

		if ( beamSh > 0 )
		{
			constexpr int kStrands = 6;
			constexpr float kColR = 19.0f;
			for ( int i = 0; i < kStrands; ++i )
			{
				const float a = gFrameTimeSec * 1.4f + ( 6.2831853f * i ) / kStrands;
				const float shim = 0.60f + 0.40f * std::sin( gFrameTimeSec * 7.0f + (float)i * 1.3f );
				const byte alphaByte = (byte)std::clamp( (int)( 155.0f * shim ), 40, 210 );
				vec3_t p0 = { ps.supplyCratePos[0] + std::cos( a ) * kColR,
							  ps.supplyCratePos[1] + std::sin( a ) * kColR,
							  ps.supplyCratePos[2] };
				vec3_t p1 = { p0[0], p0[1], ps.supplyCratePos[2] + 64.0f };
				SubmitBeamQuad( p0, p1, 1.5f, beamSh, 96, 224, 255, alphaByte );
			}
		}
		if ( orbSh > 0 )
		{
			refFxInstance_t glow{};
			glow.posRadius[0] = ps.supplyCratePos[0];
			glow.posRadius[1] = ps.supplyCratePos[1];
			glow.posRadius[2] = ps.supplyCratePos[2] + 28.0f;
			glow.posRadius[3] = 16.0f + 3.0f * std::sin( gFrameTimeSec * 5.0f );
			glow.color[0] = 0.42f;
			glow.color[1] = 0.92f;
			glow.color[2] = 1.25f;
			glow.color[3] = 0.55f;
			glow.fxParams[0] = static_cast<float>( RFX_MODE_BILLBOARD );
			glow.fxParams[1] = 6.0f;
			glow.fxParams[2] = 1.0f;
			glow.fxParams[3] = gFrameTimeSec;
			Trap( CG_R_ADDFXINSTANCES, (intptr_t)orbSh, (intptr_t)&glow, 1, RFX_FLAG_BLEND_ADDITIVE );
		}

		vec3_t crateLight = { ps.supplyCratePos[0], ps.supplyCratePos[1], ps.supplyCratePos[2] + 24.0f };
		Trap( CG_R_ADDLIGHTTOSCENE, (intptr_t)crateLight, FloatAsInt( 165.0f ),
			  FloatAsInt( 0.35f ), FloatAsInt( 0.85f ), FloatAsInt( 1.15f ) );
	}
}

void SubmitHubAmbientShuttle( const vec3_t skyOrigin, float timeSec )
{
	const std::string lowMap = LowerAscii( gLoadedMap );
	const bool isHub = ( lowMap.find( "enterprise" ) != std::string::npos ||
						 lowMap.find( "voyager" ) != std::string::npos );
	if ( !isHub )
		return;

	qhandle_t hShuttle = ResolveModelHandle( "model/vehicle/e-shuttle-low.dfo" );
	if ( hShuttle <= 0 )
		hShuttle = ResolveModelHandle( "model/mapobjects/cargo/shuttle.dfo" );
	if ( hShuttle <= 0 )
		return;

	// Orbital flyby every 22s crossing outside hub bridge/lounge windows.
	const float cycle = std::fmod( std::max( timeSec, 0.0f ), 22.0f );
	if ( cycle > 14.0f )
		return;
	const float t = cycle / 14.0f;
	const float ang = -0.95f + t * 1.90f;
	const float orbitR = 540.0f;
	vec3_t pos = {
		skyOrigin[0] + std::cos( ang ) * orbitR,
		skyOrigin[1] + std::sin( ang ) * orbitR,
		skyOrigin[2] + 42.0f + std::sin( t * 3.14159f ) * 28.0f
	};
	vec3_t dir = { -std::sin( ang ), std::cos( ang ), 0.0f };
	vec3_t shuttleAng = { 0.0f, ang * ( 180.0f / 3.14159265f ) + 90.0f, -12.0f };

	refEntity_t sh{};
	sh.reType = RT_MODEL;
	sh.hModel = hShuttle;
	VectorCopy( pos, sh.origin );
	VectorCopy( pos, sh.oldorigin );
	AnglesToAxis( shuttleAng, sh.axis );
	VectorScale( sh.axis[0], 0.35f, sh.axis[0] );
	VectorScale( sh.axis[1], 0.35f, sh.axis[1] );
	VectorScale( sh.axis[2], 0.35f, sh.axis[2] );
	sh.nonNormalizedAxes = qtrue;
	sh.renderfx = RF_NOSHADOW | RF_LIGHTING_ORIGIN | RF_SPACE_LIGHT;
	VectorCopy( skyOrigin, sh.lightingOrigin );
	sh.shaderRGBA[0] = sh.shaderRGBA[1] = sh.shaderRGBA[2] = sh.shaderRGBA[3] = 255;
	Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&sh );

	const qhandle_t hBeam = ResolveShaderHandle( "phaserbeam01" );
	if ( hBeam > 0 )
	{
		vec3_t trailEnd;
		VectorMA( pos, -42.0f, dir, trailEnd );
		SubmitBeamQuad( pos, trailEnd, 2.2f, hBeam, 110, 195, 255, 190 );
	}
}

void Draw2DOverlays( const hz_sv::PlayerSnapshot &ps )
{
	if ( !gWhiteShader )
		return;
	// CG_R_DRAWSTRETCHPIC uses 640x480 virtual coordinates; scale X span from actual aspect
	// so 16:9, 21:9, and 32:9 (5120x1440) fills/letterboxes reach the full screen edges.
	const float aspect = ( gGlConfig.vidWidth > 0 && gGlConfig.vidHeight > 0 )
		? ( (float)gGlConfig.vidWidth / (float)gGlConfig.vidHeight )
		: ( 16.0f / 9.0f );
	const float virtW = std::max( 640.0f, 480.0f * aspect );
	const float pad = ( virtW - 640.0f ) * 0.5f + 64.0f;
	const float x0 = -pad;
	const float w = 640.0f + pad * 2.0f;
	const float h = 480.0f;

	// Screen blend (ps.blend fade in/out, damage flash, underwater/teleporter tint).
	if ( ps.blend[3] > 0.005f )
	{
		float rgba[4] = { ps.blend[0], ps.blend[1], ps.blend[2], std::clamp( ps.blend[3], 0.0f, 1.0f ) };
		Trap( CG_R_SETCOLOR, (intptr_t)rgba );
		Trap( CG_R_DRAWSTRETCHPIC, FloatAsInt( x0 ), FloatAsInt( 0.0f ),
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
		Trap( CG_R_DRAWSTRETCHPIC, FloatAsInt( x0 ), FloatAsInt( 0.0f ),
			  FloatAsInt( w ), FloatAsInt( h ),
			  FloatAsInt( 0.0f ), FloatAsInt( 0.0f ), FloatAsInt( 1.0f ), FloatAsInt( 1.0f ),
			  (intptr_t)gWhiteShader );
		Trap( CG_R_SETCOLOR, 0 );
	}

	// Cutscene framing black bars: on ultrawide (>16:9, e.g. 21:9 / 32:9), pillarbox
	// the LEFT and RIGHT sides to frame a centered 16:9 target window with NO top/bottom
	// squeeze. On narrow (<16:9, e.g. 4:3) displays, keep subtle top/bottom letterboxing.
	constexpr float kCutsceneTargetAspect = 16.0f / 9.0f;
	const bool inCutscene = ( ps.letterbox > 0.01f ) || ps.cinematic || ps.useCamera;
	if ( inCutscene )
	{
		float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
		if ( aspect > kCutsceneTargetAspect + 0.01f )
		{
			const float targetVirtW = 480.0f * kCutsceneTargetAspect; // 853.333 in 640x480 frame space
			const float leftEdge = 320.0f - targetVirtW * 0.5f;
			const float rightEdge = 320.0f + targetVirtW * 0.5f;
			const float leftW = leftEdge - x0;
			const float rightW = ( x0 + w ) - rightEdge;
			Trap( CG_R_SETCOLOR, (intptr_t)black );
			if ( leftW > 0.5f )
			{
				Trap( CG_R_DRAWSTRETCHPIC, FloatAsInt( x0 ), FloatAsInt( 0.0f ),
					  FloatAsInt( leftW ), FloatAsInt( h ),
					  FloatAsInt( 0.0f ), FloatAsInt( 0.0f ), FloatAsInt( 1.0f ), FloatAsInt( 1.0f ),
					  (intptr_t)gWhiteShader );
			}
			if ( rightW > 0.5f )
			{
				Trap( CG_R_DRAWSTRETCHPIC, FloatAsInt( rightEdge ), FloatAsInt( 0.0f ),
					  FloatAsInt( rightW ), FloatAsInt( h ),
					  FloatAsInt( 0.0f ), FloatAsInt( 0.0f ), FloatAsInt( 1.0f ), FloatAsInt( 1.0f ),
					  (intptr_t)gWhiteShader );
			}
			Trap( CG_R_SETCOLOR, 0 );
		}
		else if ( aspect < kCutsceneTargetAspect - 0.05f && ps.letterbox > 0.01f )
		{
			const float barH = h * std::clamp( ps.letterbox, 0.0f, 0.45f ) * 0.5f;
			Trap( CG_R_SETCOLOR, (intptr_t)black );
			Trap( CG_R_DRAWSTRETCHPIC, FloatAsInt( x0 ), FloatAsInt( 0.0f ),
				  FloatAsInt( w ), FloatAsInt( barH ),
				  FloatAsInt( 0.0f ), FloatAsInt( 0.0f ), FloatAsInt( 1.0f ), FloatAsInt( 1.0f ),
				  (intptr_t)gWhiteShader );
			Trap( CG_R_DRAWSTRETCHPIC, FloatAsInt( x0 ), FloatAsInt( h - barH ),
				  FloatAsInt( w ), FloatAsInt( barH ),
				  FloatAsInt( 0.0f ), FloatAsInt( 0.0f ), FloatAsInt( 1.0f ), FloatAsInt( 1.0f ),
				  (intptr_t)gWhiteShader );
			Trap( CG_R_SETCOLOR, 0 );
		}
	}
}

void InitAmbientSetsFromVfs( hz_sv::HazardServer *sv )
{
	gLoadedAmbientSets.clear();
	if ( !sv )
		return;
	std::vector<uint8_t> sndTxt;
	if ( !sv->ReadVfsFile( "sound/sound.txt", sndTxt ) || sndTxt.empty() )
		return;

	Trap( CG_AS_ADDENTRY, (intptr_t)"#clear" );
	const std::string text( reinterpret_cast<const char *>( sndTxt.data() ), sndTxt.size() );
	size_t pos = 0;
	while ( pos < text.size() )
	{
		size_t nl = text.find( '\n', pos );
		if ( nl == std::string::npos )
			nl = text.size();
		const std::string line = TrimAscii( text.substr( pos, nl - pos ) );
		pos = nl + 1;
		if ( line.empty() || line[0] == ';' || line.rfind( "//", 0 ) == 0 )
			continue;
		const size_t sp = line.find_first_of( " \t" );
		if ( sp == std::string::npos )
			continue;
		const std::string kw = LowerAscii( line.substr( 0, sp ) );
		if ( kw == "generalset" || kw == "localset" || kw == "bmodelset" )
		{
			const std::string name = TrimAscii( line.substr( sp + 1 ) );
			if ( !name.empty() )
			{
				Trap( CG_AS_ADDENTRY, (intptr_t)name.c_str() );
				gLoadedAmbientSets.push_back( LowerAscii( name ) );
			}
		}
	}
	Trap( CG_AS_PARSESETS );
}

void UpdateAmbientReverb( hz_sv::HazardServer *sv, const hz_sv::PlayerSnapshot &ps, vec3_t viewOrg )
{
	if ( gLoadedAmbientSets.empty() )
		return;

	auto hasSet = [&]( const char *name ) -> bool {
		return std::find( gLoadedAmbientSets.begin(), gLoadedAmbientSets.end(), name ) != gLoadedAmbientSets.end();
	};

	const char *chosen = nullptr;
	if ( ps.valid )
	{
		// ef2_cgame never calls CG_CM_LOADMAP; query HazardServer's loaded .dfw WorldCollision directly.
		const int contents = ( sv && sv->IsMapLoaded() ) ? sv->PointContents( viewOrg ) : 0;
		if ( ( contents & ( kHzContentsWater | kHzContentsSlime ) ) != 0 && hasSet( "underwater" ) )
			chosen = "underwater";
		else if ( ps.reverbType > 0 && !ps.reverbZone.empty() )
		{
			const std::string rz = LowerAscii( ps.reverbZone );
			if ( rz != "generic" && rz != "none" && rz != "off" )
			{
				if ( hasSet( rz.c_str() ) )
					chosen = ps.reverbZone.c_str();
				else if ( rz.find( "underwater" ) != std::string::npos && hasSet( "underwater" ) )
					chosen = "underwater";
				else if ( rz.find( "sewer" ) != std::string::npos && hasSet( "sewer" ) )
					chosen = "sewer";
				else if ( ( rz.find( "cave" ) != std::string::npos || rz.find( "psychotic" ) != std::string::npos ) &&
						  hasSet( "cave" ) )
					chosen = "cave";
				else if ( ( rz.find( "hangar" ) != std::string::npos || rz.find( "arena" ) != std::string::npos ) &&
						  hasSet( "hangar" ) )
					chosen = "hangar";
				else if ( ( rz.find( "hallway" ) != std::string::npos || rz.find( "corridor" ) != std::string::npos ) &&
						  hasSet( "corridor" ) )
					chosen = "corridor";
				else if ( ( rz.find( "hall" ) != std::string::npos || rz.find( "auditorium" ) != std::string::npos ) &&
						  hasSet( "hall" ) )
					chosen = "hall";
				else if ( ( rz.find( "mountain" ) != std::string::npos || rz.find( "quarry" ) != std::string::npos ||
							rz.find( "canyon" ) != std::string::npos ) &&
						  hasSet( "canyon" ) )
					chosen = "canyon";
				else if ( rz.find( "forest" ) != std::string::npos && hasSet( "forest" ) )
					chosen = "forest";
				else if ( ( rz.find( "city" ) != std::string::npos || rz.find( "plain" ) != std::string::npos ||
							rz.find( "alley" ) != std::string::npos || rz.find( "parking" ) != std::string::npos ) &&
						  hasSet( "outdoor" ) )
					chosen = "outdoor";
				else if ( hasSet( "room" ) )
					chosen = "room";
			}
		}
		if ( !chosen && ps.weatherType > 0 )
			chosen = hasSet( "outdoor" ) ? "outdoor" : nullptr;
	}

	if ( !chosen )
	{
		if ( const df3::CampaignEpisode *ep = gCampaignConfig.FindEpisodeForMap( gLoadedMap.c_str() ) )
		{
			for ( const std::string &candidate : ep->ambientSets )
			{
				if ( hasSet( candidate.c_str() ) )
				{
					chosen = candidate.c_str();
					break;
				}
			}
		}
		if ( !chosen )
		{
			if ( hasSet( "corridor" ) )
				chosen = "corridor";
			else if ( hasSet( "room" ) )
				chosen = "room";
			else
				chosen = gLoadedAmbientSets[0].c_str();
		}
	}

	if ( chosen && *chosen )
		Trap( CG_S_UPDATEAMBIENTSET, (intptr_t)chosen, (intptr_t)viewOrg );
}

void PumpServerCommands()
{
	// Server stufftext/stuffcmd/ingamecinematic commands are executed directly by
	// sv_ef2_engine.cpp without allocating/zeroing a 6.5 MB snapshot_t per frame (REF-01).
}

void UpdateEf2AtmosphereAndLights( const hz_sv::PlayerSnapshot &ps )
{
	if ( !ps.valid )
		return;

	for ( size_t i = 0; i < ps.dynamicLights.size(); ++i )
	{
		const float val = std::isfinite( ps.dynamicLights[i] ) ? ps.dynamicLights[i] : 1.0f;
		if ( std::fabs( val - gLastDynamicLights[i] ) > 1e-3f )
		{
			gLastDynamicLights[i] = val;
			const byte v = (byte)std::clamp( (int)std::lround( val * 255.0f ), 0, 255 );
			const int packed = (int)v | ( (int)v << 8 ) | ( (int)v << 16 ) | ( 255 << 24 );
			Trap( CG_R_SET_LIGHT_STYLE, (intptr_t)i, (intptr_t)packed );
		}
	}

	if ( ps.weatherType != gLastWeatherType || ps.weatherIntensity != gLastWeatherIntensity )
	{
		if ( gLastWeatherType > 0 )
			Trap( CG_R_WORLD_EFFECT_COMMAND, (intptr_t)"clear" );
		gLastWeatherType = ps.weatherType;
		gLastWeatherIntensity = ps.weatherIntensity;
		if ( ps.weatherType == 1 || ps.weatherType == 2 )
		{
			const char *cmd = ( ps.weatherIntensity <= 2 ) ? "lightrain"
							: ( ps.weatherIntensity <= 5 ) ? "rain"
														   : "heavyrain";
			Trap( CG_R_WORLD_EFFECT_COMMAND, (intptr_t)cmd );
		}
		else if ( ps.weatherType == 3 )
		{
			Trap( CG_R_WORLD_EFFECT_COMMAND, (intptr_t)"snow" );
		}
	}

	if ( std::isfinite( ps.windIntensity ) && ps.windIntensity > 0.01f )
	{
		const bool windChanged = ( std::fabs( ps.windIntensity - gLastWindIntensity ) > 0.05f ) ||
								 ( std::fabs( ps.windDirection[0] - gLastWindDir[0] ) > 0.02f ) ||
								 ( std::fabs( ps.windDirection[1] - gLastWindDir[1] ) > 0.02f ) ||
								 ( std::fabs( ps.windDirection[2] - gLastWindDir[2] ) > 0.02f );
		if ( windChanged )
		{
			gLastWindIntensity = ps.windIntensity;
			VectorCopy( ps.windDirection, gLastWindDir );
			const float scale = ( ps.windIntensity < 20.0f ) ? ( ps.windIntensity * 250.0f ) : ps.windIntensity;
			char windCmd[128];
			std::snprintf( windCmd, sizeof( windCmd ), "constantwind ( %.2f %.2f %.2f )",
						   ps.windDirection[0] * scale, ps.windDirection[1] * scale, ps.windDirection[2] * scale );
			Trap( CG_R_WORLD_EFFECT_COMMAND, (intptr_t)windCmd );
		}
	}
}

int ParseCookieStyleId( const std::string &name )
{
	if ( name == "grate" || name == "grid" ) return 1;
	if ( name == "blinds" || name == "louvers" ) return 2;
	if ( name == "fan" || name == "turbine" ) return 3;
	if ( name == "caustics" || name == "water" ) return 4;
	if ( name == "imperial" || name == "slits" ) return 5;
	if ( name == "spot" || name == "flashlight" ) return 6;
	return 0;
}

void UpdateEpisodeAtmosphereAndCookies( const hz_sv::HazardServer *sv,
										const vec3_t viewOrg,
										float dtSec,
										bool hardCut,
										bool inCameraCutscene,
										refdef_t &rd )
{
	const df3::CampaignEpisode *ep = gCampaignConfig.FindEpisodeForMap( gLoadedMap.c_str() );
	// FIX-08: Keep episode atmosphere consistent across cutscenes and gameplay (e.g. Borg Sphere
	// m1l1a has a skyportal, so disabling heightFog during cutscenes caused a jarring visual pop).
	(void)inCameraCutscene;
	const bool wantFog = ep && ep->atmosphere.heightFogEnabled;

	if ( wantFog )
	{
		const auto &atm = ep->atmosphere;
		if ( !gAtmHasSmoothCamZ || hardCut || std::fabs( viewOrg[2] - gAtmSmoothCamZ ) > 128.0f )
		{
			gAtmSmoothCamZ = viewOrg[2];
			gAtmHasSmoothCamZ = true;
		}
		else if ( dtSec > 0.0f )
		{
			const float alpha = 1.0f - std::exp( -std::min( dtSec, 0.1f ) / 0.55f );
			gAtmSmoothCamZ += ( viewOrg[2] - gAtmSmoothCamZ ) * alpha;
		}
		rd.heightFogEnable = qtrue;
		rd.heightFogColor[0] = atm.heightFogColor[0];
		rd.heightFogColor[1] = atm.heightFogColor[1];
		rd.heightFogColor[2] = atm.heightFogColor[2];
		rd.heightFogDensity = atm.heightFogDensity;
		rd.heightFogFalloff = atm.heightFogFalloff;
		rd.heightFogPlaneZ = gAtmSmoothCamZ + atm.heightFogPlaneOffset;
		rd.heightFogStartDist = atm.heightFogStartDist;
		rd.heightFogMaxOpacity = atm.heightFogMaxOpacity;
	}
	else
	{
		rd.heightFogEnable = qfalse;
	}

	// ENV-01: publish per-episode 3D LUT, 3D air particles, and procedural starfield / warp streaks.
	if ( ep )
	{
		const auto &atm = ep->atmosphere;
		if ( !atm.lutName.empty() )
		{
			Q_strncpyz( rd.lutName, atm.lutName.c_str(), sizeof( rd.lutName ) );
			rd.lutIntensity = std::clamp( atm.lutIntensity, 0.0f, 1.0f );
		}
		if ( !atm.airParticlesPreset.empty() )
		{
			Q_strncpyz( rd.airParticlesPreset, atm.airParticlesPreset.c_str(), sizeof( rd.airParticlesPreset ) );
			rd.airParticlesDensity = std::clamp( atm.airParticlesDensity, 0.0f, 2.0f );
		}
		if ( !atm.skyOrbitalPreset.empty() )
		{
			rd.skyOrbitalOverride = qtrue;
			Q_strncpyz( rd.skyOrbitalPreset, atm.skyOrbitalPreset.c_str(), sizeof( rd.skyOrbitalPreset ) );
		}
		if ( atm.skyWarpSpeed > 0.001f )
		{
			rd.skyWarpSpeed = std::clamp( atm.skyWarpSpeed, 0.0f, 1.0f );
			VectorCopy( atm.skyWarpDir, rd.skyWarpDir );
		}
	}

	if ( !ep || ep->atmosphere.cookieType.empty() || !sv || !sv->World().IsLoaded() )
		return;

	const auto &atm = ep->atmosphere;
	const int baseCookie = ParseCookieStyleId( atm.cookieType );
	const int altCookie = ParseCookieStyleId( atm.cookieAltType );
	if ( baseCookie <= 0 && atm.cookieVolumetric <= 0.0f )
		return;

	const auto &lights = sv->World().Lights();
	if ( lights.empty() )
		return;

	// FIX-08: Cache picked cookie lights while camera stays within 32u to avoid per-frame
	// light sorting, PVS scans, and shadow-map slot thrashing.
	const float moveDx = viewOrg[0] - gCachedCookieViewOrg[0];
	const float moveDy = viewOrg[1] - gCachedCookieViewOrg[1];
	const float moveDz = viewOrg[2] - gCachedCookieViewOrg[2];
	const bool needRepick = !gHasCachedCookieOrigin || gCachedCookieMap != gLoadedMap || hardCut ||
		( moveDx * moveDx + moveDy * moveDy + moveDz * moveDz ) > ( 32.0f * 32.0f );
	if ( needRepick )
	{
		gCachedCookieLightIndices.clear();
		gCachedCookieMap = gLoadedMap;
		VectorCopy( viewOrg, gCachedCookieViewOrg );
		gHasCachedCookieOrigin = true;

		constexpr float kMaxRange = 950.0f;
		constexpr float kMaxRangeSq = kMaxRange * kMaxRange;
		constexpr float kMinSpacingSq = 180.0f * 180.0f;

		struct CandLight
		{
			size_t idx;
			float distSq;
		};
		std::vector<CandLight> cands;
		cands.reserve( 32 );
		for ( size_t i = 0; i < lights.size(); ++i )
		{
			const hz_sv::WorldLightDesc &l = lights[i];
			if ( l.intensity < 0.5f )
				continue;
			if ( l.position[2] < viewOrg[2] - 40.0f )
				continue;
			const float dx = l.position[0] - viewOrg[0];
			const float dy = l.position[1] - viewOrg[1];
			const float dz = l.position[2] - viewOrg[2];
			const float dSq = dx * dx + dy * dy + dz * dz;
			if ( dSq > kMaxRangeSq || dSq < 256.0f )
				continue;
			if ( !sv->World().InPVS( viewOrg, l.position ) )
				continue;
			cands.push_back( { i, dSq } );
		}
		if ( !cands.empty() )
		{
			std::sort( cands.begin(), cands.end(), []( const CandLight &a, const CandLight &b ) {
				return a.distSq < b.distSq;
			} );

			const int maxCount = std::clamp( atm.cookieMaxLights, 1, 8 );
			for ( const CandLight &c : cands )
			{
				const hz_sv::WorldLightDesc &l = lights[c.idx];
				bool tooClose = false;
				for ( size_t prev : gCachedCookieLightIndices )
				{
					const hz_sv::WorldLightDesc &p = lights[prev];
					const float dx = l.position[0] - p.position[0];
					const float dy = l.position[1] - p.position[1];
					const float dz = l.position[2] - p.position[2];
					if ( dx * dx + dy * dy + dz * dz < kMinSpacingSq )
					{
						tooClose = true;
						break;
					}
				}
				if ( tooClose )
					continue;
				gCachedCookieLightIndices.push_back( c.idx );
				if ( (int)gCachedCookieLightIndices.size() >= maxCount )
					break;
			}
		}
	}

	for ( size_t idx : gCachedCookieLightIndices )
	{
		if ( idx >= lights.size() )
			continue;
		const hz_sv::WorldLightDesc &l = lights[idx];
		refCookieLight_t cl{};
		VectorCopy( l.position, cl.origin );
		cl.dir[0] = 0.0f;
		cl.dir[1] = 0.0f;
		cl.dir[2] = -1.0f;
		// Keep dynamic cookie accent calibrated so baked lightmaps stay balanced while
		// gobo shadows, 3-layer character shadows, and volumetric shafts read crisply.
		constexpr float kCookieGain = 0.48f;
		const float lMax = std::max( { l.color[0], l.color[1], l.color[2], 0.001f } );
		for ( int c = 0; c < 3; ++c )
		{
			const float normL = std::clamp( l.color[c] / lMax, 0.0f, 1.0f );
			cl.color[c] = ( 0.35f * normL + 0.65f * atm.cookieColor[c] ) * kCookieGain;
		}
		cl.radius = std::clamp( atm.cookieRadius, 180.0f, 700.0f );
		cl.cookieType = ( altCookie > 0 && ( idx % 3u ) == 1u ) ? altCookie : baseCookie;
		cl.scale = atm.cookieScale;
		cl.coneDeg = atm.cookieConeDeg;
		cl.softness = 0.28f;
		cl.speed = atm.cookieSpeed;
		cl.phase = (float)( idx % 17u ) * 0.37f;
		cl.contrast = atm.cookieContrast;
		cl.volumetric = atm.cookieVolumetric;
		Trap( CG_R_ADDCOOKIELIGHTTOSCENE, (intptr_t)&cl );
	}
}

void HzCg_Init()
{
	gModelCache.clear();
	gShaderCache.clear();
	gSoundCache.clear();
	gPrevFrameTimeUs = 0;
	gLastViewmodelAnimKey = -1;
	gLastServerCmdNum = 0;
	gLastDynamicLights.fill( 1.0f );
	gLastWeatherType = 0;
	gLastWeatherIntensity = 0;
	gLastWindIntensity = 0.0f;
	VectorClear( gLastWindDir );
	gAtmHasSmoothCamZ = false;
	gAtmSmoothCamZ = 0.0f;
	gEntOverlays.clear();
	gEntityLerpMap.clear();
	gEntityLerpFrameSeq = 0;
	gCachedCookieLightIndices.clear();
	gCachedCookieMap.clear();
	gHasCachedCookieOrigin = false;
	Trap( CG_R_CLEARDFOSCORCH, 0 );
	Trap( CG_GETGLCONFIG, (intptr_t)&gGlConfig );
	gWhiteShader = (qhandle_t)Trap( CG_R_REGISTERSHADER, (intptr_t)"white" );
	cg_fx::CG_Fx_Init( BuildFxHostCallbacks(), gWhiteShader );
	InitDmgCascadeBridge();
	gDmgDebrisPool.Shutdown();
	gPrevZeroG = false;
	gPrevMissionFailed = false;
	gWasDialogueDirectorActive = false;
	gPrevWeaponOverheated = false;
	gSteamVentTimer = 0.0f;
	gSteamVentAccum = 0.0f;
	gPrevSyncPulse = false;
	gSyncPulseTimer = 0.0f;
	gWarpPulseSec = 0.0f;
	gFpBodyCtrl.Reset();
	gFpInteractCtrl.Reset();
	gFrameFpBodyPose = hz_fba::FirstPersonBodyPose{};
	gFrameFpInteractPose = hz_fba::FirstPersonInteractPose{};
	ResetTacticalSfxState();
	if ( !gFpCvarsRegistered && gSyscall )
	{
		Trap( CG_CVAR_REGISTER, reinterpret_cast<intptr_t>( &gCvarFirstPersonBody ),
			  reinterpret_cast<intptr_t>( "cg_firstPersonBody" ), reinterpret_cast<intptr_t>( "1" ),
			  CVAR_ARCHIVE,
			  reinterpret_cast<intptr_t>( "hybrid first-person full body awareness: visible torso/legs + full shadow (ANIM-04)" ) );
		Trap( CG_CVAR_REGISTER, reinterpret_cast<intptr_t>( &gCvarFirstPersonInteractAnim ),
			  reinterpret_cast<intptr_t>( "cg_firstPersonInteractAnim" ), reinterpret_cast<intptr_t>( "1" ),
			  CVAR_ARCHIVE,
			  reinterpret_cast<intptr_t>( "procedural first-person left-hand interaction gesture on +use (ANIM-04)" ) );
		gFpCvarsRegistered = true;
	}
	CG_Camera_Init( gSyscall );
	CG_Anim_Init();
	CG_Diegetic_Init( gSyscall, gWhiteShader );

	gCampaignConfig = df3::CampaignConfig{};
	std::string mapName;
	if ( hz_sv::HazardServer *sv = hz_sv::ActiveServer(); sv && sv->IsMapLoaded() )
	{
		std::vector<uint8_t> campBuf;
		std::string campErr;
		if ( sv->ReadVfsFile( "campaign.dfscript", campBuf ) )
		{
			df3::LoadCampaignConfigFromBuffer(
				reinterpret_cast<const char *>( campBuf.data() ), campBuf.size(),
				"campaign.dfscript", gCampaignConfig, campErr );
		}
		mapName = sv->GetStats().mapName;
		InitAmbientSetsFromVfs( sv );
	}

	if ( !mapName.empty() )
	{
		gLoadedMap = mapName;
		const std::string lowLoaded = LowerAscii( mapName );
		if ( lowLoaded.find( "uss_enterprise_e" ) != std::string::npos ||
			 lowLoaded.find( "uss_voyager" ) != std::string::npos ||
			 lowLoaded.find( "s02e05_enterprise_siege" ) != std::string::npos )
		{
			gWarpPulseSec = 2.5f;
		}
		if ( hz_sv::HazardServer *sv = hz_sv::ActiveServer(); sv && sv->IsMapLoaded() )
			LoadEf2Localization( *sv, mapName );
		const std::string worldPath = "level/" + mapName + ".dfw";
		Trap( CG_R_LOADWORLDMAP, (intptr_t)worldPath.c_str() );
	}
	CG_Ragdoll_Init( mapName.c_str() );
	gLastDialogPath.clear();
	gLastObjHint.clear();
	gSubtitleExpireUs = 0;
	gObjToastExpireUs = 0;
	gSubtitleActive = false;
	hz_sv::Lipsync_Clear();
	gSoundtrack = Ef2Soundtrack{};
	gPlayingMusicTrack.clear();
	gLastMusicMood = -1;
}

void HzCg_Shutdown()
{
	gDmgDebrisPool.Shutdown();
	gDmgCascade.Reset();
	gPrevMissionFailed = false;
	gWasDialogueDirectorActive = false;
	gSteamVentTimer = 0.0f;
	gSteamVentAccum = 0.0f;
	gPrevSyncPulse = false;
	gSyncPulseTimer = 0.0f;
	gWarpPulseSec = 0.0f;
	CG_Diegetic_Shutdown();
	cg_fx::CG_Fx_Shutdown();
	CG_Ragdoll_Shutdown();
	CG_Anim_Shutdown();
	CG_Camera_Reset();
	if ( gLastWeatherType > 0 )
		Trap( CG_R_WORLD_EFFECT_COMMAND, (intptr_t)"clear" );
	gLastWeatherType = 0;
	gLastWeatherIntensity = 0;
	gLastWindIntensity = 0.0f;
	VectorClear( gLastWindDir );
	gLastDynamicLights.fill( 1.0f );
	gLoadedAmbientSets.clear();
	gLastServerCmdNum = 0;
	gFramePlayerSnap = hz_sv::PlayerSnapshot{};
	gHasDialogSpeakerPos = false;
	gModelCache.clear();
	gShaderCache.clear();
	gSoundCache.clear();
	gPrevFrameTimeUs = 0;
	gLastViewmodelAnimKey = -1;
	gFrameSkinArena.clear();
	gFrameSkinUsed = 0;
	gFrameMorphArena.clear();
	gFrameMorphUsed = 0;
	gResolvedParents.clear();
	gSkyParentsScratch.clear();
	gSkyChildrenScratch.clear();
	gActivePortalCamOrgsScratch.clear();
	gActivePortalEntsScratch.clear();
	gAttachedChildrenScratch.clear();
	gDialogText.clear();
	gLocStrings.clear();
	gObjDescriptions.clear();
	hz_sv::Lipsync_Clear();
	gSoundtrack = Ef2Soundtrack{};
	gPlayingMusicTrack.clear();
	gLastMusicMood = -1;
	gLoadedMap.clear();
	gLastDialogPath.clear();
	gLastObjHint.clear();
	gSubtitleActive = false;
	gCampaignConfig = df3::CampaignConfig{};
	ResetTacticalSfxState();
	gWhiteShader = 0;
}

void HzCg_DrawActiveFrame( int64_t serverTimeUs )
{
	// Paused server holds serverTimeUs constant: step with dtSec = 0 so ragdolls,
	// animations, emitters, and timers freeze cleanly instead of running at 60 Hz.
	const bool pausedFrame = ( gPrevFrameTimeUs > 0 && serverTimeUs <= gPrevFrameTimeUs );
	const float dtSec = pausedFrame
		? 0.0f
		: ( gPrevFrameTimeUs > 0
			? std::clamp( (float)( serverTimeUs - gPrevFrameTimeUs ) * 1e-6f, 0.0f, 0.1f )
			: 0.016f );
	gPrevFrameTimeUs = serverTimeUs;
	gCurFrameTimeUs = serverTimeUs;
	Trap( CG_GETGLCONFIG, (intptr_t)&gGlConfig );
	Trap( CG_R_CLEARSCENE );
	Trap( CG_S_CLEARLOOPINGSOUNDS, 1 );
	gFrameSkinUsed = 0;
	gFrameMorphUsed = 0;
	gResolvedParents.clear();

	hz_sv::HazardServer *sv = hz_sv::ActiveServer();
	if ( !sv || !sv->IsMapLoaded() )
		return;

	hz_sv::PlayerSnapshot ps;
	sv->GetPlayerSnapshot( ps );
	gFramePlayerSnap = ps;

	const bool missionFailedNow = ps.valid && ps.missionFailed;
	if ( missionFailedNow && !gPrevMissionFailed )
	{
		const std::string reason = !ps.missionFailedReason.empty()
			? ResolveLocString( ps.missionFailedReason )
			: std::string( "MISSION FAILED" );
		Trap( CG_CVAR_SET, (intptr_t)"ui_missionfailed_text", (intptr_t)reason.c_str() );
		Trap( CG_SENDCONSOLECOMMAND, (intptr_t)"uimenu missionfailed_menu\n" );
	}
	gPrevMissionFailed = missionFailedNow;

	if ( !gDmgDebrisPool.IsInitialized() )
	{
		if ( df3::physics::PhysicsWorld *pw = DF3_Physics_EnsureReady() )
			gDmgDebrisPool.InitShared( *pw, 128, 512 );
	}
	const bool isZeroG = ps.valid && ( ps.zeroGMode != 0 || ps.inVacuum );
	if ( isZeroG != gPrevZeroG )
	{
		gPrevZeroG = isZeroG;
		cg_dmg::SyncDebrisPoolZeroG( &gDmgDebrisPool, isZeroG );
		if ( df3::physics::PhysicsWorld *pw = DF3_Physics_EnsureReady() )
			pw->SetGravity( 0.0f, 0.0f, isZeroG ? 0.0f : df3::physics::kDefaultGravityUnits );
	}
	if ( dtSec > 0.0f )
	{
		const uint32_t dmgActivePieces = gDmgDebrisPool.IsInitialized() ? gDmgDebrisPool.ActivePieceCount() : 0u;
		const bool hasDmgDebris = gDmgDebrisPool.IsInitialized() &&
			( dmgActivePieces > 0u || gDmgDebrisPool.ActiveParticleCount() > 0u );
		if ( hasDmgDebris )
			gDmgDebrisPool.PreStep( dtSec );
		const bool ragdollSteppedJolt = CG_Ragdoll_Step( dtSec );
		if ( hasDmgDebris )
		{
			if ( dmgActivePieces > 0u && !ragdollSteppedJolt )
				hz_sv::StepSharedPhysics( dtSec );
			gDmgDebrisPool.PostStep( dtSec, std::clamp( dtSec, 0.0f, 0.05f ), nullptr );
		}
	}
	else
	{
		CG_Ragdoll_Step( 0.0f );
	}

	CG_Anim_BeginFrame( dtSec, serverTimeUs );
	++gEntityLerpFrameSeq;
	PumpServerCommands();

	refdef_t rd{};
	rd.x = 0;
	rd.y = 0;
	rd.width = gGlConfig.vidWidth > 0 ? gGlConfig.vidWidth : 1280;
	rd.height = gGlConfig.vidHeight > 0 ? gGlConfig.vidHeight : 720;
	rd.time = (int)( serverTimeUs / 1000LL );

	// Frame cutscenes to a centered 16:9 target window on ultrawide (>16:9) monitors.
	constexpr float kCutsceneTargetAspect = 16.0f / 9.0f;
	const bool inCutscene = ps.valid && ( ps.letterbox > 0.01f || ps.cinematic || ps.useCamera );
	if ( inCutscene && rd.height > 0 )
	{
		const float dispAspect = (float)rd.width / (float)rd.height;
		if ( dispAspect > kCutsceneTargetAspect + 0.01f )
		{
			const int targetW = std::clamp( (int)std::lround( (float)rd.height * kCutsceneTargetAspect ), 1, rd.width );
			rd.x = ( rd.width - targetW ) / 2;
			rd.width = targetW;
		}
	}

	sv->CollectActiveEntities( gEntScratch );
	gHasDialogSpeakerPos = false;
	const hz_sv::EntitySnapshot *dialogSpeakerEnt = nullptr;
	if ( ps.valid && ps.dialogEntNum >= 0 )
	{
		for ( const auto &e : gEntScratch )
		{
			if ( e.number == ps.dialogEntNum )
			{
				VectorCopy( e.origin, gDialogSpeakerPos );
				gDialogSpeakerEyeOffset = SpeakerEyeOffset( e );
				gHasDialogSpeakerPos = true;
				dialogSpeakerEnt = &e;
				break;
			}
		}
	}

	CameraFrameOutput camOut{};
	CG_Camera_EvaluateFrame( ps, rd.width, rd.height, dtSec, serverTimeUs, camOut );

	auto worldWallTrace = []( const float start[3], const float end[3], float &outFrac, void *user ) -> bool {
		const auto *srv = static_cast<const hz_sv::HazardServer *>( user );
		if ( !srv || !srv->World().IsLoaded() )
			return false;
		static constexpr float kZero[3] = { 0.0f, 0.0f, 0.0f };
		hz_sv::TraceHit hit{};
		srv->World().TraceSubModel( start, kZero, kZero, end, 0, CONTENTS_SOLID, nullptr, nullptr, hit );
		outFrac = hit.fraction;
		return hit.fraction < 1.0f;
	};

	if ( !inCutscene )
		CG_Camera_ApplyThirdPerson( ps, worldWallTrace, sv, rd.width, rd.height, dtSec, camOut );

	// CAM-02 / CAM-03: Aggressive TNG feature-film dialogue director across both EF1 & EF2
	// cutscenes and briefings (overrides dated 4:3 interior .cam shots while preserving wide
	// space flybys & CIN-03 space battles, including Munro entity 0 lines).
	bool dialogueDirectorActive = false;
	if ( ps.valid && dialogSpeakerEnt && dialogSpeakerEnt->number >= 0 &&
		 CG_Camera_ShouldOverrideDialogueCam( ps, dialogSpeakerEnt->origin ) )
	{
		df3::camera::TngDialogueInput dIn{};
		dIn.speakerId = dialogSpeakerEnt->number;
		dIn.speakerEye[0] = dialogSpeakerEnt->origin[0];
		dIn.speakerEye[1] = dialogSpeakerEnt->origin[1];
		dIn.speakerEye[2] = dialogSpeakerEnt->origin[2] +
			( dialogSpeakerEnt->number == 0 ? ps.viewheight : SpeakerEyeOffset( *dialogSpeakerEnt ) );
		vec3_t spAxis[3];
		AnglesToAxis( dialogSpeakerEnt->number == 0 ? ps.viewangles : dialogSpeakerEnt->angles, spAxis );
		VectorCopy( spAxis[0], dIn.speakerFwd );

		// Pick best conversational listener: player if nearby (when an NPC speaks), else closest humanoid NPC.
		int bestListenerId = ( dialogSpeakerEnt->number == 0 ) ? -1 : 0;
		float bestListenerEye[3] = { ps.origin[0], ps.origin[1], ps.origin[2] + ps.viewheight };
		vec3_t liAxis[3];
		AnglesToAxis( ps.viewangles, liAxis );
		float bestListenerFwd[3] = { liAxis[0][0], liAxis[0][1], liAxis[0][2] };
		const float playerDistSq = DistanceSquared( dialogSpeakerEnt->origin, ps.origin );
		if ( dialogSpeakerEnt->number == 0 || playerDistSq > 280.0f * 280.0f )
		{
			const float maxListenDist = ( dialogSpeakerEnt->number == 0 ) ? 420.0f : 280.0f;
			float bestDistSq = maxListenDist * maxListenDist;
			for ( const auto &cand : gEntScratch )
			{
				if ( cand.hidden || cand.bmodel || cand.number <= 0 || cand.number == dialogSpeakerEnt->number ||
					 cand.parent != kHzEntNone || cand.scale < 0.5f || cand.scale > 1.8f )
					continue;
				const float d2 = DistanceSquared( dialogSpeakerEnt->origin, cand.origin );
				if ( d2 > 24.0f * 24.0f && d2 < bestDistSq )
				{
					bestDistSq = d2;
					bestListenerId = cand.number;
					bestListenerEye[0] = cand.origin[0];
					bestListenerEye[1] = cand.origin[1];
					bestListenerEye[2] = cand.origin[2] + SpeakerEyeOffset( cand );
					vec3_t ca[3];
					AnglesToAxis( cand.angles, ca );
					bestListenerFwd[0] = ca[0][0];
					bestListenerFwd[1] = ca[0][1];
					bestListenerFwd[2] = ca[0][2];
				}
			}
		}

		if ( bestListenerId >= 0 && bestListenerId != dialogSpeakerEnt->number )
		{
			dIn.listenerId = bestListenerId;
			VectorCopy( bestListenerEye, dIn.listenerEye );
			VectorCopy( bestListenerFwd, dIn.listenerFwd );
			dIn.speakerTalking = !ps.dialogSoundPath.empty();
			dIn.dtSec = dtSec;
			dIn.traceUser = sv;
			dIn.traceWall = worldWallTrace;
			dialogueDirectorActive = CG_Camera_ApplyDialogueDirector( dIn, rd.width, rd.height, camOut );
		}
	}
	if ( !dialogueDirectorActive )
	{
		CG_Camera_ResetDialogueDirector();
	}
	if ( dialogueDirectorActive != gWasDialogueDirectorActive )
	{
		// Signal hard cut on TNG director entry/exit so TAA & exposure history reset cleanly.
		camOut.hardCut = true;
		gWasDialogueDirectorActive = dialogueDirectorActive;
	}
	if ( ps.valid && ( ps.viewModeMask & ~1u ) != 0 )
		rd.rdflags |= RDF_ForceSightOn;
	if ( camOut.hardCut )
		rd.rdflags |= RDF_CAMERA_CUT;

	vec3_t viewOrg = { camOut.viewOrg[0], camOut.viewOrg[1], camOut.viewOrg[2] };
	vec3_t viewAng = { camOut.viewAng[0], camOut.viewAng[1], camOut.viewAng[2] };
	const float fovX = camOut.fovX;

	// Apply EF2 world farplane fog (CS_FOGINFO) directly via typed refdef_t fields (ARCH-03).
	if ( ps.valid && ps.farplaneFog && ps.farplaneDist > 16.0f )
	{
		rd.farplaneFogOverride = qtrue;
		rd.farplaneFogDist = ps.farplaneDist;
		rd.farplaneFogColor[0] = ps.farplaneColor[0];
		rd.farplaneFogColor[1] = ps.farplaneColor[1];
		rd.farplaneFogColor[2] = ps.farplaneColor[2];
	}
	UpdateEf2AtmosphereAndLights( ps );
	UpdateEpisodeAtmosphereAndCookies( sv, viewOrg, dtSec, camOut.hardCut, ps.valid && ps.useCamera, rd );
	UpdateAmbientReverb( sv, ps, viewOrg );

	VectorCopy( viewOrg, gLastCamPos );
	VectorCopy( viewAng, gLastCamAng );
	if ( hz_diag::Enabled() )
	{
		const bool diagCut = ps.valid && ( ps.cinematic || ps.useCamera || ps.letterbox > 0.01f );
		const float zeroBlend[4] = { 0, 0, 0, 0 };
		hz_diag::RecordCutsceneFrame( diagCut, viewOrg, ps.valid ? ps.blend : zeroBlend );
	}
	VectorCopy( viewOrg, rd.vieworg );
	if ( camOut.hasViewAxis )
		AxisCopy( camOut.viewAxis, rd.viewaxis );
	else
		AnglesToAxis( viewAng, rd.viewaxis );

	// ANIM-04: Step Hybrid Full Body Awareness & 1st-person left-hand interaction gesture.
	rd.viewContents = sv->PointLiquidContentsDf3( rd.vieworg );
	{
		int fbaEnabled = 1;
		int interactEnabled = 1;
		if ( gFpCvarsRegistered && gSyscall )
		{
			Trap( CG_CVAR_UPDATE, reinterpret_cast<intptr_t>( &gCvarFirstPersonBody ) );
			Trap( CG_CVAR_UPDATE, reinterpret_cast<intptr_t>( &gCvarFirstPersonInteractAnim ) );
			fbaEnabled = gCvarFirstPersonBody.integer;
			interactEnabled = gCvarFirstPersonInteractAnim.integer;
		}
		bool playerSwimming = ( rd.viewContents & ( kHzContentsWater | kHzContentsSlime ) ) != 0;
		bool playerOnLadder = false;
		if ( ps.valid )
		{
			if ( !playerSwimming )
			{
				vec3_t waistPos = { ps.origin[0], ps.origin[1], ps.origin[2] + ps.viewheight * 0.55f };
				const int waistContents = sv->PointLiquidContentsDf3( waistPos );
				if ( ( waistContents & ( kHzContentsWater | kHzContentsSlime ) ) != 0 )
					playerSwimming = true;
			}
			for ( const auto &pe : gEntScratch )
			{
				if ( pe.number != 0 || pe.modelIndex <= 0 )
					continue;
				auto checkAnimTokens = [&]( int rawAnim ) {
					const char *an = hz_sv::ModelAnimName( *sv, pe.modelIndex, rawAnim & kHzAnimMask );
					if ( !an || !*an )
						return;
					const std::string lowAn = LowerAscii( an );
					if ( lowAn.find( "swim" ) != std::string::npos || lowAn.find( "tread" ) != std::string::npos )
						playerSwimming = true;
					if ( lowAn.find( "ladder" ) != std::string::npos || lowAn.find( "climb" ) != std::string::npos )
						playerOnLadder = true;
				};
				checkAnimTokens( pe.anim );
				if ( pe.torsoAnim != 0 )
					checkAnimTokens( pe.torsoAnim );
				break;
			}
		}

		hz_fba::FirstPersonBodyInput fbaIn{};
		fbaIn.enabled = ( fbaEnabled != 0 ) && ps.valid;
		fbaIn.inCutscene = ps.valid && ( ps.useCamera || ps.cinematic || ps.letterbox > 0.01f );
		fbaIn.inThirdPerson = camOut.inThirdPerson;
		fbaIn.alive = ps.valid && ( ps.health > 0 );
		fbaIn.magLocked = ps.valid && ( ps.zeroGMode == 1 );
		fbaIn.sliding = camOut.isSliding;
		fbaIn.crouched = ps.valid && ( ( static_cast<uint32_t>( ps.pmFlags ) & 1u ) != 0 );
		fbaIn.swimming = playerSwimming;
		fbaIn.onLadder = playerOnLadder;
		fbaIn.slideFrac = camOut.slideFrac;
		if ( ps.valid )
		{
			VectorCopy( ps.origin, fbaIn.playerOrigin );
			VectorCopy( ps.velocity, fbaIn.velocity );
			fbaIn.viewPitchDeg = ps.hasLiveViewAngles ? ps.liveViewAngles[0] : ps.viewangles[0];
			fbaIn.viewYawDeg = ps.hasLiveViewAngles ? ps.liveViewAngles[1] : ps.viewangles[1];
			VectorCopy( ps.magNormal, fbaIn.magNormal );
		}
		VectorCopy( rd.viewaxis[0], fbaIn.viewForward );
		gFrameFpBodyPose = gFpBodyCtrl.Update( fbaIn, dtSec );

		const bool allowInteract = ( interactEnabled != 0 ) && ps.valid &&
			!fbaIn.inCutscene && !camOut.inThirdPerson && fbaIn.alive;
		if ( ps.valid )
		{
			gFpInteractCtrl.ObserveServerInteract(
				ps.lastInteractSeq, ps.lastInteractKind, ps.ctxMarkerValid, ps.ctxMarkerPos );
		}
		gFrameFpInteractPose = gFpInteractCtrl.Step( dtSec, allowInteract, rd.vieworg, rd.viewaxis );
		if ( gFrameFpInteractPose.active && gFrameFpInteractPose.cameraNodPitchDeg > 1e-4f )
		{
			const float rad = gFrameFpInteractPose.cameraNodPitchDeg * ( 3.14159265f / 180.0f );
			const float c = std::cos( rad );
			const float s = std::sin( rad );
			vec3_t nf, nu;
			for ( int k = 0; k < 3; ++k )
			{
				nf[k] = rd.viewaxis[0][k] * c - rd.viewaxis[2][k] * s;
				nu[k] = rd.viewaxis[0][k] * s + rd.viewaxis[2][k] * c;
			}
			VectorCopy( nf, rd.viewaxis[0] );
			VectorCopy( nu, rd.viewaxis[2] );
		}
	}

	if ( !pausedFrame )
		StepTacticalFeedbackSfx( ps, camOut.isSliding );

	VectorCopy( rd.vieworg, gFrameViewOrg );
	AxisCopy( rd.viewaxis, gFrameViewAxis );
	gFrameTimeUs = serverTimeUs;
	gFrameBeamLights = 0;
	rd.fov_x = camOut.fovX;
	rd.fov_y = camOut.fovY;
	if ( gWarpPulseSec > 0.0f )
	{
		gWarpPulseSec = std::max( 0.0f, gWarpPulseSec - dtSec );
		const float wp = std::clamp( gWarpPulseSec / 2.5f, 0.0f, 1.0f );
		rd.fov_x = std::clamp( rd.fov_x + wp * 10.0f, 45.0f, 125.0f );
		rd.rdflags |= RDF_HYPERSPACE;
		rd.skyWarpSpeed = std::max( rd.skyWarpSpeed, std::clamp( 0.45f + wp * 0.55f, 0.0f, 1.0f ) );
	}
	gLastFovX = rd.fov_x;
	gLastFovY = rd.fov_y;

	// 0 = all areas visible to BSP PVS + frustum culling (EF2 open archways span areas).
	std::memset( rd.areamask, 0, sizeof( rd.areamask ) );

	const float viewAspect = ( rd.height > 0 ) ? ( (float)rd.width / (float)rd.height ) : ( 16.0f / 9.0f );
	CG_Diegetic_BeginFrame( sv, ps, rd.vieworg, rd.viewaxis, rd.fov_x, rd.fov_y, viewAspect, dtSec );
	{
		const df3::diegetic::VisorState &vs = CG_Diegetic_GetVisorState();
		rd.visorHitChromatic = ( vs.visorAlpha > 0.01f && vs.rippleIntensity > 0.001f )
			? std::clamp( vs.rippleIntensity, 0.0f, 1.0f ) * 0.38f
			: 0.0f;
	}

	// RND-01: Detect active Starfleet deck alert from audible looping alarm emitters
	// and drive 3D Tricorder tactical scan wave when Tricorder or scan viewMode is active.
	{
		gFrameTimeSec = static_cast<float>( serverTimeUs ) * 1e-6f;
		int detectedAlert = 0;
		for ( const auto &e : gEntScratch )
		{
			if ( e.hidden || e.loopSoundPath.empty() )
				continue;
			const float d2 = DistanceSquared( e.origin, rd.vieworg );
			if ( d2 > 1400.0f * 1400.0f )
				continue;
			const std::string lowSnd = LowerAscii( e.loopSoundPath );
			if ( lowSnd.find( "redalert" ) != std::string::npos ||
				 lowSnd.find( "red_alert" ) != std::string::npos ||
				 lowSnd.find( "klaxon" ) != std::string::npos )
			{
				detectedAlert = 2;
				break;
			}
			if ( lowSnd.find( "yellowalert" ) != std::string::npos ||
				 lowSnd.find( "yellow_alert" ) != std::string::npos )
			{
				detectedAlert = std::max( detectedAlert, 1 );
			}
		}
		if ( ps.valid && ps.deckAlertLevel > 0 )
		{
			if ( ps.deckAlertLevel == 3 || ps.deckAlertLevel == 4 )
				detectedAlert = ps.deckAlertLevel;
			else if ( detectedAlert < ps.deckAlertLevel )
				detectedAlert = ps.deckAlertLevel;
		}
		if ( detectedAlert > 0 )
		{
			gDeckAlertModeSmooth = detectedAlert;
			gDeckAlertIntensity = std::min( 1.0f, gDeckAlertIntensity + dtSec * 2.5f );
		}
		else
		{
			gDeckAlertIntensity = std::max( 0.0f, gDeckAlertIntensity - dtSec * 1.5f );
			if ( gDeckAlertIntensity <= 0.001f )
				gDeckAlertModeSmooth = 0;
		}
		rd.deckAlertMode = gDeckAlertModeSmooth;
		rd.deckAlertIntensity = gDeckAlertIntensity;
		if ( ps.valid && ps.epsBlackout )
		{
			rd.deckAlertMode = 3;
			rd.deckAlertIntensity = 1.0f;
		}

		const bool inCutsceneLocal = !ps.valid || ps.cinematic || ps.useCamera || ( ps.letterbox > 0.01f );
		const std::string lowWep = ps.valid ? LowerAscii( ps.weaponName ) : std::string();
		gFrameTricorderScan = ps.valid && !inCutsceneLocal &&
			( lowWep.find( "tricorder" ) != std::string::npos || ( ( ps.viewModeMask & ~1u ) != 0u ) );
		gTricorderScanBlend = gFrameTricorderScan
			? std::min( 1.0f, gTricorderScanBlend + dtSec * 4.0f )
			: std::max( 0.0f, gTricorderScanBlend - dtSec * 4.5f );

		if ( gTricorderScanBlend > 0.01f )
		{
			constexpr float kScanPeriod = 2.6f;
			constexpr float kScanMaxRad = 740.0f;
			const float phase = std::fmod( std::max( gFrameTimeSec, 0.0f ), kScanPeriod ) / kScanPeriod;
			const auto smooth = []( float e0, float e1, float x ) -> float {
				const float t = std::clamp( ( x - e0 ) / ( e1 - e0 ), 0.0f, 1.0f );
				return t * t * ( 3.0f - 2.0f * t );
			};
			const float waveEnv = smooth( 0.0f, 0.08f, phase ) * ( 1.0f - smooth( 0.78f, 1.0f, phase ) );
			rd.tacticalScanEnable = qtrue;
			VectorCopy( rd.vieworg, rd.tacticalScanOrigin );
			rd.tacticalScanRadius = 18.0f + phase * kScanMaxRad;
			rd.tacticalScanIntensity = gTricorderScanBlend * waveEnv;
			rd.tacticalScanColor[0] = 0.14f;
			rd.tacticalScanColor[1] = 0.92f;
			rd.tacticalScanColor[2] = 1.15f;

			// Subtle handheld cyan tricorder fill light in front of camera.
			vec3_t triLightOrg;
			VectorMA( rd.vieworg, 22.0f, rd.viewaxis[0], triLightOrg );
			triLightOrg[2] -= 6.0f;
			Trap( CG_R_ADDLIGHTTOSCENE, (intptr_t)triLightOrg, FloatAsInt( 128.0f ),
				  FloatAsInt( 0.12f * gTricorderScanBlend ),
				  FloatAsInt( 0.52f * gTricorderScanBlend ),
				  FloatAsInt( 0.68f * gTricorderScanBlend ) );
		}
	}

	// Collect visible EF2 portal_surface camera origins first so both the 3D skybox
	// pass (e.g. Bridge viewscreen looking into space) and main-scene PVS checks agree.
	auto &activePortalCamOrgs = gActivePortalCamOrgsScratch;
	auto &activePortalEnts = gActivePortalEntsScratch;
	activePortalCamOrgs.clear();
	activePortalEnts.clear();
	for ( const auto &e : gEntScratch )
	{
		if ( e.hidden || e.eType != kHzEtPortal )
			continue;
		const float pMin[3] = { e.origin[0] - 64.0f, e.origin[1] - 64.0f, e.origin[2] - 64.0f };
		const float pMax[3] = { e.origin[0] + 64.0f, e.origin[1] + 64.0f, e.origin[2] + 64.0f };
		if ( !sv->World().BoxInPVS( rd.vieworg, pMin, pMax ) )
			continue;
		activePortalEnts.push_back( &e );
		activePortalCamOrgs.push_back( { e.origin2[0], e.origin2[1], e.origin2[2] } );
	}

	// Skip the 3D skybox portal pass indoors when no SURF_SKY / skyportal surface is
	// visible from either the main camera or any visible portal camera (FIX-06).
	bool viewNeedsSky = sv->World().HasVisibleSky( rd.vieworg );
	const float *skyQueryOrg = rd.vieworg;
	if ( !viewNeedsSky )
	{
		for ( const auto &pOrg : activePortalCamOrgs )
		{
			if ( sv->World().HasVisibleSky( pOrg.data() ) )
			{
				viewNeedsSky = true;
				skyQueryOrg = pOrg.data();
				break;
			}
		}
	}

	// Pick the RF_SKYORIGIN closest to the active sky-viewing camera (stitched worlds
	// have one skyOrigin per section; picking the first bled other sections' stardomes).
	bool hasSkyPortal = false;
	vec3_t skyOrigin = { 0.0f, 0.0f, 0.0f };
	if ( viewNeedsSky )
	{
		float skyOriginCandidates[32][3];
		int skyOriginSections[32];
		size_t skyOriginCount = 0;
		for ( const auto &e : gEntScratch )
		{
			if ( ( e.renderfx & kHzRfSkyOrigin ) && skyOriginCount < 32 )
			{
				VectorCopy( e.origin, skyOriginCandidates[skyOriginCount] );
				skyOriginSections[skyOriginCount] = sv->World().SectionIndexForPoint( e.origin );
				++skyOriginCount;
			}
		}
		const int viewSection = sv->World().SectionIndexForPoint( skyQueryOrg );
		const int bestSkyIdx = df3::cgame::SelectNearestSkyOriginIndex(
			skyQueryOrg, skyOriginCandidates, skyOriginCount, viewSection, skyOriginSections );
		if ( bestSkyIdx >= 0 )
		{
			hasSkyPortal = true;
			VectorCopy( skyOriginCandidates[bestSkyIdx], skyOrigin );
		}
	}

	// Render 3D skybox portal pass BEFORE main-world entities so RE_RenderScene
	// does not consume the main scene's entity list. Include ONLY skybox entities
	// belonging to the selected skyOrigin (and their attached children).
	auto &skyParents = gSkyParentsScratch;
	skyParents.clear();
	if ( hasSkyPortal )
	{
		auto &skyChildren = gSkyChildrenScratch;
		skyChildren.clear();
		for ( const auto &e : gEntScratch )
		{
			if ( e.hidden || ( e.renderfx & kHzRfSkyOrigin ) )
				continue;
			if ( e.parent != kHzEntNone && e.parent >= 0 && e.parent != e.number )
			{
				skyChildren.push_back( &e );
				continue;
			}
			const bool inSkyPvs = sv->World().BoxInPVS( skyOrigin, e.absmin, e.absmax );
			if ( !df3::cgame::ShouldIncludeInSkyboxPass( e.origin, skyOrigin, skyQueryOrg, e.modelPath, inSkyPvs ) )
				continue;

			vec3_t skyOrg, skyAng;
			int skyFrame = e.frame, skyOldFrame = e.frame;
			float skyBacklerp = 0.0f;
			EvaluateEntityLerpPose( e, dtSec, skyOrg, skyAng, skyFrame, skyOldFrame, skyBacklerp );

			ResolvedEntXform sx;
			VectorCopy( skyOrg, sx.origin );
			AnglesToAxis( skyAng, sx.axis );
			std::memcpy( sx.renderAxis, sx.axis, sizeof( sx.renderAxis ) );
			sx.scale = ( e.scale > 0.0f ) ? e.scale : 1.0f;
			sx.modelIndex = e.modelIndex;
			sx.anim = e.anim;
			sx.frame = e.frame;
			sx.torsoAnim = df3::anim::ResolveHzTorsoAnim( e.torsoAnim );
			sx.torsoFrame = e.torsoFrame;
			sx.valid = true;

			refEntity_t se{};
			se.reType = RT_MODEL;
			if ( !e.bmodel && e.modelIndex > 0 )
				EvaluateEntityPose( *sv, e, e.modelIndex, false, se, &sx.worldBones, &sx.numWorldBones, dtSec, skyOrg, skyAng );

			skyParents.emplace( e.number, std::move( sx ) );

			if ( ( e.renderfx & kHzRfDontDraw ) || e.modelPath.empty() )
				continue;
			const qhandle_t hModel = ResolveModelHandle( e.modelPath );
			if ( hModel <= 0 )
				continue;
			se.hModel = hModel;
			VectorCopy( skyOrg, se.origin );
			VectorCopy( skyOrg, se.oldorigin );
			AnglesToAxis( skyAng, se.axis );
			if ( e.scale > 0.0f && std::fabs( e.scale - 1.0f ) > 1e-4f )
			{
				VectorScale( se.axis[0], e.scale, se.axis[0] );
				VectorScale( se.axis[1], e.scale, se.axis[1] );
				VectorScale( se.axis[2], e.scale, se.axis[2] );
				se.nonNormalizedAxes = qtrue;
			}
			se.frame = skyFrame;
			se.oldframe = skyOldFrame;
			se.backlerp = skyBacklerp;
			se.skinNum = e.skinNum;
			se.renderfx = RF_NOSHADOW | RF_LIGHTING_ORIGIN;
			VectorCopy( skyOrigin, se.lightingOrigin );
			se.shaderRGBA[0] = se.shaderRGBA[1] = se.shaderRGBA[2] = 255;
			se.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
			SubmitEntityWithCustomShader( *sv, e, se );
		}
		for ( const hz_sv::EntitySnapshot *ep : skyChildren )
		{
			const auto &e = *ep;
			if ( ( e.renderfx & kHzRfDontDraw ) || e.modelPath.empty() )
				continue;
			auto pit = skyParents.find( e.parent );
			if ( pit == skyParents.end() || !pit->second.valid )
				continue;
			const ResolvedEntXform &parent = pit->second;
			vec3_t attachOrg = { parent.origin[0], parent.origin[1], parent.origin[2] };
			vec3_t attachAxis[3];
			std::memcpy( attachAxis, parent.axis, sizeof( attachAxis ) );
			const int tagIdx = e.tagNum & kHzTagMask;
			if ( parent.modelIndex > 0 && tagIdx >= 0 )
			{
				vec3_t tagOrg;
				vec3_t tagAxis[3];
				if ( hz_sv::EvaluateModelTagByIndex(
						 *sv, parent.modelIndex, parent.anim & kHzAnimMask, parent.frame,
						 tagIdx, parent.scale, nullptr, 0, false, 0, 0,
						 parent.worldBones.empty() ? nullptr : parent.worldBones.data(), parent.numWorldBones,
						 tagOrg, tagAxis ) )
				{
					vec3_t tagPos;
					for ( int k = 0; k < 3; ++k )
					{
						tagPos[k] = tagOrg[k] +
							( tagAxis[0][k] * e.attachOffset[0] +
							  tagAxis[1][k] * e.attachOffset[1] +
							  tagAxis[2][k] * e.attachOffset[2] ) * parent.scale;
					}
					TransformByAxis( tagPos, parent.origin, parent.axis, 1.0f, attachOrg );
					if ( e.attachUseAngles )
						MulAxis3x3( tagAxis, parent.axis, attachAxis );
				}
			}
			const qhandle_t hModel = ResolveModelHandle( e.modelPath );
			if ( hModel <= 0 )
				continue;
			refEntity_t ce{};
			ce.reType = RT_MODEL;
			ce.hModel = hModel;
			VectorCopy( attachOrg, ce.origin );
			VectorCopy( attachOrg, ce.oldorigin );
			AxisCopy( attachAxis, ce.axis );
			const float skyChildScale = df3::cgame::ComputeAttachedChildScale( parent.scale, e.scale );
			if ( std::fabs( skyChildScale - 1.0f ) > 1e-4f )
			{
				VectorScale( ce.axis[0], skyChildScale, ce.axis[0] );
				VectorScale( ce.axis[1], skyChildScale, ce.axis[1] );
				VectorScale( ce.axis[2], skyChildScale, ce.axis[2] );
				ce.nonNormalizedAxes = qtrue;
			}
			ce.skinNum = e.skinNum;
			ce.renderfx = RF_NOSHADOW | RF_LIGHTING_ORIGIN;
			VectorCopy( skyOrigin, ce.lightingOrigin );
			ce.shaderRGBA[0] = ce.shaderRGBA[1] = ce.shaderRGBA[2] = 255;
			ce.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
			SubmitEntityWithCustomShader( *sv, e, ce );
		}
		SubmitHubAmbientShuttle( skyOrigin, gFrameTimeSec );
		refdef_t skyRd = rd;
		// RDF_DRAWSKYBOX must be set on the portal pass so tr_shade.cpp draws
		// non-sky geometry inside the 3D skybox (stardome, exterior ships, etc.).
		skyRd.rdflags = rd.rdflags | RDF_SKYBOXPORTAL | RDF_DRAWSKYBOX;
		VectorCopy( skyOrigin, skyRd.vieworg );
		Trap( CG_R_RENDERSCENE, (intptr_t)&skyRd );
		Trap( CG_R_CLEARSCENE );
		rd.rdflags &= ~( RDF_SKYBOXPORTAL | RDF_DRAWSKYBOX );
	}

	// Submit RT_PORTALSURFACE markers for visible EF2 portal_surface entities (viewscreens, mirrors).
	for ( const hz_sv::EntitySnapshot *ep : activePortalEnts )
	{
		const auto &e = *ep;
		refEntity_t pe{};
		pe.reType = RT_PORTALSURFACE;
		VectorCopy( e.origin, pe.origin );
		VectorCopy( e.origin2, pe.oldorigin );
		AnglesToAxis( e.angles, pe.axis );
		const df3::cgame::PortalRefParams pp = df3::cgame::BuildPortalRefParams( e.skinNum, e.frame );
		pe.frame = pp.rotateSpeed;
		pe.oldframe = pp.rotateFlag;
		pe.skinNum = pp.rollDegrees;
		Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&pe );
	}

	auto boxVisibleFromAnyView = [&]( const float bMin[3], const float bMax[3] ) -> bool {
		if ( sv->World().BoxInPVS( rd.vieworg, bMin, bMax ) )
			return true;
		for ( const auto &pOrg : activePortalCamOrgs )
		{
			if ( sv->World().BoxInPVS( pOrg.data(), bMin, bMax ) )
				return true;
		}
		return false;
	};

	// Pass 1: Root entities (world bmodels, characters, props, beams, sprites, lights).
	auto &attachedChildren = gAttachedChildrenScratch;
	attachedChildren.clear();
	for ( const auto &e : gEntScratch )
	{
		if ( e.hidden || e.eType == kHzEtPortal || ( e.renderfx & kHzRfSkyOrigin ) )
			continue;
		if ( !skyParents.empty() &&
			 ( skyParents.find( e.number ) != skyParents.end() ||
			   skyParents.find( e.parent ) != skyParents.end() ) )
			continue;

		if ( e.eType == kHzEtBeam || e.eType == kHzEtMultiBeam )
		{
			const float bMin[3] = { std::min( e.origin[0], e.origin2[0] ),
									std::min( e.origin[1], e.origin2[1] ),
									std::min( e.origin[2], e.origin2[2] ) };
			const float bMax[3] = { std::max( e.origin[0], e.origin2[0] ),
									std::max( e.origin[1], e.origin2[1] ),
									std::max( e.origin[2], e.origin2[2] ) };
			if ( !boxVisibleFromAnyView( bMin, bMax ) )
				continue;
			SubmitEntityDLight( e );
			SubmitBeamEntity( e );
			continue;
		}

		if ( e.parent != kHzEntNone && e.parent >= 0 && e.parent != e.number )
		{
			attachedChildren.push_back( &e );
			continue;
		}

		// PVS-cull entities in non-visible rooms so bmodels/doors/props from sealed
		// rooms never bleed through skybox windows (while keeping portal-room actors).
		if ( e.number != 0 && !boxVisibleFromAnyView( e.absmin, e.absmax ) )
			continue;

		SubmitEntityDLight( e );

		if ( e.eType == kHzEtSprite )
		{
			if ( e.alpha <= 0.01f || e.modelPath.empty() )
				continue;
			const qhandle_t hSpr = ResolveShaderHandle( e.modelPath );
			if ( hSpr <= 0 )
				continue;
			refEntity_t sp{};
			sp.reType = RT_SPRITE;
			sp.customShader = hSpr;
			VectorCopy( e.origin, sp.origin );
			sp.radius = std::max( 2.0f, e.scale * 16.0f );
			sp.shaderRGBA[0] = sp.shaderRGBA[1] = sp.shaderRGBA[2] = 255;
			sp.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
			Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&sp );
			continue;
		}
		if ( e.eType == kHzEtDecal )
			continue;

		vec3_t lerpOrg, lerpAng;
		int lerpFrame = e.frame, lerpOldFrame = e.frame;
		float lerpBack = 0.0f;
		EvaluateEntityLerpPose( e, dtSec, lerpOrg, lerpAng, lerpFrame, lerpOldFrame, lerpBack );

		ResolvedEntXform xform;
		VectorCopy( lerpOrg, xform.origin );
		AnglesToAxis( lerpAng, xform.axis );
		std::memcpy( xform.renderAxis, xform.axis, sizeof( xform.renderAxis ) );
		xform.scale = ( e.scale > 0.0f ) ? e.scale : 1.0f;
		xform.modelIndex = e.modelIndex;
		xform.anim = e.anim;
		xform.frame = e.frame;
		xform.torsoAnim = df3::anim::ResolveHzTorsoAnim( e.torsoAnim );
		xform.torsoFrame = e.torsoFrame;
		xform.numBoneOverrides = 0;
		for ( int bi = 0; bi < hz_sv::EntitySnapshot::kMaxBoneControllers; ++bi )
		{
			if ( e.boneTag[bi] >= 0 )
			{
				auto &ov = xform.boneOverrides[xform.numBoneOverrides++];
				ov.boneIndex = e.boneTag[bi];
				for ( int k = 0; k < 4; ++k )
					ov.quat[k] = e.boneQuat[bi][k];
				for ( int k = 0; k < 3; ++k )
					ov.anglesDeg[k] = e.boneAngles[bi][k];
				ov.hasAngles = e.boneHasAngles[bi];
			}
		}
		xform.valid = true;

		const bool isFirstPersonPlayer = ( e.number == 0 && ps.valid && !ps.useCamera && !camOut.inThirdPerson );
		const bool renderHybridFpPlayer = isFirstPersonPlayer && ( gFrameFpBodyPose.active || gFrameFpInteractPose.active );
		const bool skipPlayerBody = isFirstPersonPlayer && !renderHybridFpPlayer;
		refEntity_t ent{};
		ent.reType = RT_MODEL;
		if ( !e.bmodel && e.modelIndex > 0 )
			EvaluateEntityPose( *sv, e, e.modelIndex, false, ent, &xform.worldBones, &xform.numWorldBones, dtSec, lerpOrg, lerpAng );

		const bool dontDraw = ( e.renderfx & kHzRfDontDraw ) != 0;
		bool appliedRagdollXform = false;
		if ( !dontDraw && !skipPlayerBody && !renderHybridFpPlayer && !e.bmodel && e.modelIndex > 0 )
		{
			CG_Ragdoll_ApplyOrSpawn(
				e.number, e,
				xform.worldBones.empty() ? nullptr : xform.worldBones.data(),
				xform.numWorldBones,
				ent, appliedRagdollXform );
		}

		// Cache player entity model & live skeletal pose even when 1st-person body is skipped
		// so Holo-Decoy always renders animated regardless of cg_firstPersonBody (UX-01).
		if ( e.number == 0 && !e.modelPath.empty() )
		{
			xform.hModel = ResolveModelHandle( e.modelPath );
			xform.skinMatrices = ent.dfoSkinMatrices;
			xform.numBones = ent.numDfoBones;
			xform.skinNum = e.skinNum;
			xform.hiddenSurfaceMask = e.hiddenSurfaceMask;
			xform.modelPath = e.modelPath;
		}

		gResolvedParents.emplace( e.number, std::move( xform ) );

		if ( !dontDraw && !skipPlayerBody && !e.modelPath.empty() )
		{
			const qhandle_t hModel = ResolveModelHandle( e.modelPath );
			if ( hModel > 0 )
			{
				ent.hModel = hModel;
				ent.dfoEntityKey = e.number + 1;
				if ( !appliedRagdollXform )
				{
					if ( renderHybridFpPlayer && gFrameFpBodyPose.active )
					{
						VectorCopy( gFrameFpBodyPose.origin, ent.origin );
						VectorCopy( gFrameFpBodyPose.origin, ent.oldorigin );
						std::memcpy( ent.axis, gFrameFpBodyPose.axis, sizeof( ent.axis ) );
					}
					else
					{
						VectorCopy( lerpOrg, ent.origin );
						VectorCopy( lerpOrg, ent.oldorigin );
						AnglesToAxis( lerpAng, ent.axis );
					}
					if ( e.scale > 0.0f && std::fabs( e.scale - 1.0f ) > 1e-4f )
					{
						VectorScale( ent.axis[0], e.scale, ent.axis[0] );
						VectorScale( ent.axis[1], e.scale, ent.axis[1] );
						VectorScale( ent.axis[2], e.scale, ent.axis[2] );
						ent.nonNormalizedAxes = qtrue;
					}
				}
				if ( auto pit = gResolvedParents.find( e.number ); pit != gResolvedParents.end() )
				{
					pit->second.hModel = hModel;
					pit->second.skinMatrices = ent.dfoSkinMatrices;
					pit->second.numBones = ent.numDfoBones;
					pit->second.skinNum = e.skinNum;
					pit->second.hiddenSurfaceMask = e.hiddenSurfaceMask;
					pit->second.modelPath = e.modelPath;
					if ( renderHybridFpPlayer && gFrameFpBodyPose.active )
					{
						// Keep shadow/mirror child attachments aligned with unshifted shadowEnt.
						VectorCopy( gFrameFpBodyPose.shadowOrigin, pit->second.origin );
						std::memcpy( pit->second.axis, gFrameFpBodyPose.shadowAxis, sizeof( pit->second.axis ) );
						std::memcpy( pit->second.renderAxis, gFrameFpBodyPose.shadowAxis, sizeof( pit->second.renderAxis ) );
					}
					else
					{
						VectorCopy( ent.origin, pit->second.origin );
						// Keep pit->second.axis unscaled orthonormal for child tag attachments;
						// store the scaled render basis separately for skinned scorch projection.
						std::memcpy( pit->second.renderAxis, ent.axis, sizeof( ent.axis ) );
						if ( appliedRagdollXform )
							std::memcpy( pit->second.axis, ent.axis, sizeof( ent.axis ) );
					}
				}
				ent.frame = lerpFrame;
				ent.oldframe = lerpOldFrame;
				ent.backlerp = lerpBack;
				ent.skinNum = e.skinNum;
				ent.dfoHiddenSurfaceMask = e.hiddenSurfaceMask | gDmgCascade.GetDetachedSurfaceMask( e.number + 1 );
				{
					auto &ovTrack = gEntOverlays[e.number];
					if ( !ovTrack.hiddenMaskInitialized || ovTrack.spawnGen != e.spawnGen || ovTrack.modelIndex != e.modelIndex )
					{
						// Latch initial hidden surface mask on first sight or entity slot reuse without debris burst.
						ovTrack.hiddenMaskInitialized = true;
						ovTrack.spawnGen = e.spawnGen;
						ovTrack.modelIndex = e.modelIndex;
						ovTrack.prevHiddenMask = e.hiddenSurfaceMask;
					}
					else if ( ovTrack.prevHiddenMask != e.hiddenSurfaceMask )
					{
						const uint64_t newlyHidden = e.hiddenSurfaceMask & ~ovTrack.prevHiddenMask;
						ovTrack.prevHiddenMask = e.hiddenSurfaceMask;
						if ( newlyHidden != 0 && dtSec > 0.0f && gDmgDebrisPool.IsInitialized() )
						{
							const float pieceVel[3] = { 65.0f, -45.0f, 75.0f };
							gDmgDebrisPool.SpawnHullSectionPiece( ent.origin, pieceVel, std::max( e.scale, 1.0f ) );
							EmitSparkOrVaporInstances( ent.origin, ent.axis[2], 14, ps.valid && ps.inVacuum, false );
						}
					}
				}
				ent.shaderRGBA[0] = 255;
				ent.shaderRGBA[1] = 255;
				ent.shaderRGBA[2] = 255;
				const float effAlpha = ( e.number == 0 && camOut.inThirdPerson ) ? ( e.alpha * camOut.playerAutoAlpha ) : e.alpha;
				ent.shaderRGBA[3] = (byte)std::clamp( (int)( effAlpha * 255.0f ), 0, 255 );
				if ( ( ps.viewModeMask & ~1u ) != 0 && ( e.affectingViewModes & ( ps.viewModeMask & ~1u ) ) != 0 )
				{
					ent.renderfx |= RF_FORCE_SIGHT;
					ent.forceSightColor = 1;
				}
				if ( ps.valid && ps.holoMalfunction && ( e.bmodel || ( ent.renderfx & RF_HOLOGRAM ) != 0 ) )
				{
					ent.overlayMode = DF3_OVERLAY_HOLO_GRID;
					ent.overlayIntensity = 225;
				}
				if ( !e.bmodel && !e.modelPath.empty() )
				{
					const std::string lowM = LowerAscii( e.modelPath );
					const bool isSpaceShip =
						( lowM.find( "vehicle/" ) != std::string::npos ||
						  lowM.find( "dallas" ) != std::string::npos ||
						  lowM.find( "borg-sphere" ) != std::string::npos ||
						  lowM.find( "attrexian_station" ) != std::string::npos ||
						  lowM.find( "station-ext" ) != std::string::npos ||
						  lowM.find( "capital-ship" ) != std::string::npos ) &&
						( lowM.find( "hovertruck" ) == std::string::npos ) &&
						( lowM.find( "cockpit" ) == std::string::npos ) &&
						( lowM.find( "interior" ) == std::string::npos );
					if ( isSpaceShip )
						ent.renderfx |= RF_SPACE_LIGHT;
				}
				if ( e.number > 0 && !e.bmodel && e.modelIndex > 0 )
				{
					auto &ov = gEntOverlays[e.number];
					float entSpeed = 0.0f;
					if ( ov.hasPrevOrigin && dtSec > 1e-4f )
					{
						const float ddx = ent.origin[0] - ov.prevOrigin[0];
						const float ddy = ent.origin[1] - ov.prevOrigin[1];
						const float ddz = ent.origin[2] - ov.prevOrigin[2];
						entSpeed = std::sqrt( ddx * ddx + ddy * ddy + ddz * ddz ) / dtSec;
					}
					VectorCopy( ent.origin, ov.prevOrigin );
					ov.hasPrevOrigin = true;

					if ( ov.hitRemainSec > 0.0f )
						ov.hitRemainSec = std::max( 0.0f, ov.hitRemainSec - dtSec );
					const int animKey = e.anim & ( kHzAnimMask | kHzAnimToggleBit );
					if ( animKey != ov.lastAnimKey )
					{
						ov.lastAnimKey = animKey;
						if ( const char *an = hz_sv::ModelAnimName( *sv, e.modelIndex, e.anim & kHzAnimMask ) )
						{
							const std::string lowAn = LowerAscii( an );
							const std::string lowM = LowerAscii( e.modelPath );
							// ENG-50/ENG-54: localized skinned scorches handle ordinary hits; keep
							// Shock overlay specifically for Borg energy adaptation crackle.
							if ( lowM.find( "borg" ) != std::string::npos &&
								 ( lowAn.rfind( "pain", 0 ) == 0 || lowAn.rfind( "flinch", 0 ) == 0 ||
								   lowAn.rfind( "hit", 0 ) == 0 || lowAn.rfind( "stun", 0 ) == 0 ) )
							{
								ov.hitRemainSec = 0.75f;
								ov.hitMode = (uint8_t)DF3_OVERLAY_SHOCK;
							}
						}
					}

					const bool cloakActive = ( e.cloakState == 2 );
					const bool cloakFlicker = ( e.cloakState == 1 );
					if ( cloakActive || ( cloakFlicker && std::sin( gFrameTimeSec * 24.0f ) > 0.0f ) )
					{
						ent.renderfx |= RF_DISTORTION;
						ent.overlayMode = DF3_OVERLAY_CLOAK;
						const int velInt = cloakFlicker
							? 210
							: std::clamp( 48 + (int)( entSpeed * 0.65f ), 48, 255 );
						ent.overlayIntensity = (byte)velInt;
						ent.shaderTime = gFrameTimeSec;
					}

					if ( e.tachyonTagged && ( ps.viewModeMask & ~1u ) != 0 )
					{
						ent.renderfx |= RF_FORCE_SIGHT;
						ent.forceSightColor = 1;
						ent.overlayMode = DF3_OVERLAY_TECH;
						ent.overlayIntensity = 200;
						ent.overlayRGBA[0] = 48;
						ent.overlayRGBA[1] = 232;
						ent.overlayRGBA[2] = 255;
						ent.overlayRGBA[3] = 255;
					}
					else if ( ov.hitRemainSec > 0.01f && ( ov.hitMode == DF3_OVERLAY_SHOCK || ov.hitMode == DF3_OVERLAY_SHIELD_HIT ) )
					{
						ent.overlayMode = ov.hitMode;
						ent.overlayIntensity = (byte)std::clamp(
							(int)( ( ov.hitRemainSec / 0.75f ) * 235.0f ), 0, 235 );
						ent.overlayRGBA[0] = 40;
						ent.overlayRGBA[1] = 255;
						ent.overlayRGBA[2] = 110;
						ent.overlayRGBA[3] = 255;
						if ( ov.hitMode == DF3_OVERLAY_SHIELD_HIT )
						{
							ent.overlayHitDir[0] = 1.0f;
							ent.overlayHitDir[1] = 0.0f;
							ent.overlayHitDir[2] = 0.0f;
							ent.overlayHitSpread = 0.65f;
							ent.shaderTime = 1.0f - ( ov.hitRemainSec / 0.75f );
						}
					}
					else if ( e.suitShieldActive && !cloakActive )
					{
						ent.overlayMode = DF3_OVERLAY_TECH;
						ent.overlayIntensity = 185;
						ent.overlayRGBA[0] = 56;
						ent.overlayRGBA[1] = 208;
						ent.overlayRGBA[2] = 255;
						ent.overlayRGBA[3] = 255;
					}
					else if ( ( ent.renderfx & RF_FORCE_SIGHT ) != 0 )
					{
						ent.overlayMode = DF3_OVERLAY_TECH;
						ent.overlayIntensity = 185;
						ent.overlayRGBA[0] = 255;
						ent.overlayRGBA[1] = 200;
						ent.overlayRGBA[2] = 64;
						ent.overlayRGBA[3] = 255;
					}
					else if ( gTricorderScanBlend > 0.05f )
					{
						const float d2 = DistanceSquared( ent.origin, rd.vieworg );
						if ( d2 <= 740.0f * 740.0f )
						{
							const std::string lowM = LowerAscii( e.modelPath );
							const bool isHostile = ( lowM.find( "borg" ) != std::string::npos ||
													 lowM.find( "exomorph" ) != std::string::npos ||
													 lowM.find( "romulan" ) != std::string::npos ||
													 lowM.find( "idryll" ) != std::string::npos ||
													 lowM.find( "attrexian_enemy" ) != std::string::npos ||
													 lowM.find( "scavenger" ) != std::string::npos ||
													 lowM.find( "klingon" ) != std::string::npos ||
													 lowM.find( "hirogen" ) != std::string::npos ||
													 lowM.find( "malon" ) != std::string::npos ||
													 lowM.find( "harvester" ) != std::string::npos );
							const bool isAlly = !isHostile && ( lowM.find( "hazardteam" ) != std::string::npos ||
																lowM.find( "starfleet" ) != std::string::npos ||
																lowM.find( "munro" ) != std::string::npos ||
																lowM.find( "picard" ) != std::string::npos ||
																lowM.find( "tuvok" ) != std::string::npos ||
																lowM.find( "telsia" ) != std::string::npos ||
																lowM.find( "chell" ) != std::string::npos ||
																lowM.find( "jurot" ) != std::string::npos ||
																lowM.find( "chang" ) != std::string::npos );
							ent.overlayMode = DF3_OVERLAY_TECH;
							ent.overlayIntensity = (byte)std::clamp( (int)( gTricorderScanBlend * 175.0f ), 0, 175 );
							if ( isHostile ) {
								ent.overlayRGBA[0] = 255; ent.overlayRGBA[1] = 84; ent.overlayRGBA[2] = 52; ent.overlayRGBA[3] = 255;
							} else if ( isAlly ) {
								ent.overlayRGBA[0] = 64; ent.overlayRGBA[1] = 240; ent.overlayRGBA[2] = 148; ent.overlayRGBA[3] = 255;
							} else {
								ent.overlayRGBA[0] = 60; ent.overlayRGBA[1] = 224; ent.overlayRGBA[2] = 255; ent.overlayRGBA[3] = 255;
							}
						}
					}
				}
				if ( renderHybridFpPlayer )
				{
					// ANIM-04 / UX-01: Full intact skeleton casts shadows and appears in mirrors/portals
					// at the true unshifted player origin/yaw (no 1st-person pullback or fake slide pitch).
					refEntity_t shadowEnt = ent;
					if ( gFrameFpBodyPose.active )
					{
						VectorCopy( gFrameFpBodyPose.shadowOrigin, shadowEnt.origin );
						VectorCopy( gFrameFpBodyPose.shadowOrigin, shadowEnt.oldorigin );
						std::memcpy( shadowEnt.axis, gFrameFpBodyPose.shadowAxis, sizeof( shadowEnt.axis ) );
					}
					else
					{
						VectorCopy( lerpOrg, shadowEnt.origin );
						VectorCopy( lerpOrg, shadowEnt.oldorigin );
						AnglesToAxis( lerpAng, shadowEnt.axis );
					}
					if ( e.scale > 0.0f && std::fabs( e.scale - 1.0f ) > 1e-4f )
					{
						VectorScale( shadowEnt.axis[0], e.scale, shadowEnt.axis[0] );
						VectorScale( shadowEnt.axis[1], e.scale, shadowEnt.axis[1] );
						VectorScale( shadowEnt.axis[2], e.scale, shadowEnt.axis[2] );
						shadowEnt.nonNormalizedAxes = qtrue;
					}
					else
					{
						shadowEnt.nonNormalizedAxes = qfalse;
					}
					shadowEnt.renderfx = ( ent.renderfx & ~( RF_FIRST_PERSON | RF_NOSHADOW ) ) | RF_THIRD_PERSON | RF_SHADOW_ONLY;
					SubmitEntityWithCustomShader( *sv, e, shadowEnt );

					// Visible first-person torso/legs (head/neck/arms zeroed so camera never clips collar/teeth).
					if ( gFrameFpBodyPose.active && ent.dfoSkinMatrices && ent.numDfoBones > 0 &&
						 CG_Anim_MaskSkinMatrices( *sv, e.modelIndex, hz_sv::AnimBoneSubset::FirstPersonBodyOnly,
												   ent.dfoSkinMatrices, ent.numDfoBones, gFpBodySkinScratch ) )
					{
						refEntity_t fpEnt = ent;
						fpEnt.dfoSkinMatrices = gFpBodySkinScratch.data();
						fpEnt.renderfx = ( ent.renderfx & ~( RF_THIRD_PERSON | RF_SHADOW_ONLY ) ) | RF_FIRST_PERSON | RF_NOSHADOW;
						SubmitEntityWithCustomShader( *sv, e, fpEnt );
					}

					// First-person left-arm interaction gesture (uses the player's actual uniform sleeve/glove).
					if ( gFrameFpInteractPose.active && ent.dfoSkinMatrices && ent.numDfoBones > 0 &&
						 CG_Anim_MaskSkinMatrices( *sv, e.modelIndex, hz_sv::AnimBoneSubset::FirstPersonLeftArmOnly,
												   ent.dfoSkinMatrices, ent.numDfoBones, gFpLeftArmSkinScratch ) )
					{
						refEntity_t armEnt = ent;
						armEnt.dfoSkinMatrices = gFpLeftArmSkinScratch.data();
						armEnt.renderfx = ( ent.renderfx & ~( RF_THIRD_PERSON | RF_SHADOW_ONLY ) ) |
										  RF_FIRST_PERSON | RF_DEPTHHACK | RF_NOSHADOW;
						SubmitEntityWithCustomShader( *sv, e, armEnt );
					}
				}
				else
				{
					SubmitEntityWithCustomShader( *sv, e, ent );
				}
			}
		}
		if ( df3::cgame::ShouldStepEntityFx( e.hidden, dontDraw, e.solid ) )
		{
			SubmitEntityLoopSound( e, lerpOrg );
			if ( !e.bmodel && e.modelIndex > 0 )
			{
				vec3_t normAxis[3];
				AnglesToAxis( lerpAng, normAxis );
				cg_fx::CG_Fx_StepEntity( *sv, e.number, e.number, false, e.modelIndex,
										  e.anim, e.frame, e.torsoAnim, e.torsoFrame,
										  lerpOrg, normAxis, ( e.scale > 0.0f ) ? e.scale : 1.0f,
										  &gEntScratch, rd.vieworg, rd.viewaxis, dtSec, serverTimeUs,
										  e.sendOnce, e.spawnGen );
			}
		}
	}

	// Pass 2: Attached child entities (NPC weapons/props + 1st-person player viewmodel).
	for ( const hz_sv::EntitySnapshot *ep : attachedChildren )
	{
		const auto &e = *ep;

		// First-person player weapon viewmodel (RF_DEPTHHACK | RF_FIRST_PERSON).
		if ( e.parent == 0 && ps.valid && !ps.useCamera && !camOut.inThirdPerson && !e.viewmodelPath.empty() )
		{
			const qhandle_t hVm = ResolveModelHandle( e.viewmodelPath );
			if ( hVm > 0 )
			{
				const int vmAnimKey = e.anim & ( kHzAnimMask | kHzAnimToggleBit );
				if ( vmAnimKey != gLastViewmodelAnimKey )
				{
					gLastViewmodelAnimKey = vmAnimKey;
					if ( const char *an = hz_sv::ModelAnimName( *sv, e.viewmodelIndex, e.anim & kHzAnimMask ) )
					{
						const std::string lowAn = LowerAscii( an );
						if ( lowAn.rfind( "fire", 0 ) == 0 || lowAn.rfind( "altfire", 0 ) == 0 ||
							 lowAn.rfind( "attack", 0 ) == 0 )
						{
							const bool isAltFire = ( lowAn.rfind( "altfire", 0 ) == 0 );
							CG_Camera_TriggerWeaponKick( 1.0f );
							CG_Anim_TriggerViewmodelRecoil( isAltFire ? 1.2f : 1.0f, isAltFire );
						}
					}
				}
				refEntity_t vm{};
				vm.reType = RT_MODEL;
				vm.hModel = hVm;
				vm.renderfx = RF_DEPTHHACK | RF_FIRST_PERSON;
				vm.dfoHiddenSurfaceMask = e.hiddenSurfaceMask;
				EvaluateEntityPose( *sv, e, e.viewmodelIndex, true, vm, nullptr, nullptr, dtSec );

				CG_Camera_ComputeViewmodelPose( ps, camOut, rd.viewaxis, dtSec, vm.origin, vm.axis );
				if ( gFrameFpInteractPose.active )
				{
					// Clear room on screen while the player's left hand reaches to tap/grab an interactable;
					// drop viewmodel further past 0.15 blend so 2H/dual weapons never show two left hands.
					float extraDropZ = 0.0f;
					if ( gFrameFpInteractPose.blend > 0.15f )
					{
						const float dropFrac = std::clamp( ( gFrameFpInteractPose.blend - 0.15f ) / 0.85f, 0.0f, 1.0f );
						extraDropZ = 14.0f * dropFrac;
					}
					for ( int k = 0; k < 3; ++k )
					{
						vm.origin[k] -= rd.viewaxis[1][k] * gFrameFpInteractPose.viewmodelDipRight;
						vm.origin[k] -= rd.viewaxis[2][k] * ( gFrameFpInteractPose.viewmodelDipDown + extraDropZ );
					}
					if ( std::fabs( gFrameFpInteractPose.viewmodelRollDeg ) > 0.05f )
					{
						const float rad = gFrameFpInteractPose.viewmodelRollDeg * ( 3.14159265f / 180.0f );
						const float c = std::cos( rad );
						const float s = std::sin( rad );
						vec3_t nl, nu;
						for ( int k = 0; k < 3; ++k )
						{
							nl[k] = vm.axis[1][k] * c + vm.axis[2][k] * s;
							nu[k] = -vm.axis[1][k] * s + vm.axis[2][k] * c;
						}
						VectorCopy( nl, vm.axis[1] );
						VectorCopy( nu, vm.axis[2] );
					}
				}
				VectorCopy( vm.origin, vm.oldorigin );
				vm.shaderRGBA[0] = vm.shaderRGBA[1] = vm.shaderRGBA[2] = vm.shaderRGBA[3] = 255;
				if ( ps.weaponHeat > 0.08f || ps.weaponOverheated )
				{
					const float heat = ps.weaponOverheated ? 1.0f : std::clamp( ps.weaponHeat, 0.0f, 1.0f );
					vm.overlayMode = DF3_OVERLAY_SCORCH;
					vm.overlayIntensity = (byte)std::clamp( (int)( heat * 255.0f ), 0, 255 );
					vm.overlayRGBA[0] = 255;
					vm.overlayRGBA[1] = (byte)std::clamp( (int)( 165.0f - heat * 75.0f ), 40, 255 );
					vm.overlayRGBA[2] = 36;
					vm.overlayRGBA[3] = 255;
					vm.shaderTime = gFrameTimeSec;
				}
				if ( ps.weaponOverheated && !gPrevWeaponOverheated )
				{
					gSteamVentTimer = 0.45f;
					gSteamVentAccum = 0.06f;
				}
				gPrevWeaponOverheated = ps.weaponOverheated;
				if ( gSteamVentTimer > 0.0f && dtSec > 0.0f )
				{
					gSteamVentTimer = std::max( 0.0f, gSteamVentTimer - dtSec );
					gSteamVentAccum += dtSec;
					if ( gSteamVentAccum >= 0.06f )
					{
						gSteamVentAccum = 0.0f;
						EmitWeaponSteamVent( vm.origin, vm.axis[0], ps.inVacuum );
					}
				}
				SubmitEntityWithCustomShader( *sv, e, vm );
				SubmitEntityLoopSound( e, vm.origin );
				CG_Diegetic_RenderWeaponBarrel( sv, ps, e.viewmodelIndex, e.anim, e.frame, vm.origin, vm.axis );
				CG_Diegetic_RenderTricorderHologram( sv, ps, gEntScratch, e.viewmodelIndex, e.anim, e.frame, vm.origin, vm.axis );
				if ( gTricorderScanBlend > 0.05f && !ps.epsConduits.empty() )
				{
					std::vector<df3::diegetic::EpsConduitVisual> vis;
					vis.reserve( ps.epsConduits.size() );
					for ( const auto &c : ps.epsConduits )
					{
						df3::diegetic::EpsConduitVisual v{};
						for ( int k = 0; k < 3; ++k ) { v.from[k] = c.from[k]; v.to[k] = c.to[k]; }
						v.powered = c.powered;
						v.kind = c.kind;
						vis.push_back( v );
					}
					CG_Diegetic_RenderEpsConduits( vis, true, gFrameTimeSec );
				}
				cg_fx::CG_Fx_StepEntity( *sv, -1, 0, true, e.viewmodelIndex,
										  e.anim, e.frame, e.torsoAnim, e.torsoFrame,
										  vm.origin, vm.axis, 1.0f,
										  &gEntScratch, rd.vieworg, rd.viewaxis, dtSec, serverTimeUs );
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

		const int tagIdx = e.tagNum & kHzTagMask;
		if ( parent.modelIndex > 0 && tagIdx >= 0 )
		{
			vec3_t tagOrg;
			vec3_t tagAxis[3];
			if ( hz_sv::EvaluateModelTagByIndex(
					 *sv, parent.modelIndex, parent.anim & kHzAnimMask, parent.frame,
					 tagIdx, parent.scale,
					 parent.numBoneOverrides > 0 ? parent.boneOverrides : nullptr, parent.numBoneOverrides,
					 parent.torsoAnim != 0 && ( parent.torsoAnim & kHzAnimMask ) > 0,
					 parent.torsoAnim & kHzAnimMask, parent.torsoFrame,
					 parent.worldBones.empty() ? nullptr : parent.worldBones.data(), parent.numWorldBones,
					 tagOrg, tagAxis ) )
			{
				// FIX-08: EF2 attachOffset is defined in tag-local coordinates (tagOr.axis),
				// e.g. hazardteam_monocle offset (-3.5, 0, 4) along Bip01 Head bone frame.
				vec3_t tagPos;
				for ( int k = 0; k < 3; ++k )
				{
					tagPos[k] = tagOrg[k] +
						( tagAxis[0][k] * e.attachOffset[0] +
						  tagAxis[1][k] * e.attachOffset[1] +
						  tagAxis[2][k] * e.attachOffset[2] ) * parent.scale;
				}
				TransformByAxis( tagPos, parent.origin, parent.axis, 1.0f, attachOrg );
				if ( e.attachUseAngles )
				{
					if ( std::fabs( e.attachAnglesOffset[0] ) > 1e-4f ||
						 std::fabs( e.attachAnglesOffset[1] ) > 1e-4f ||
						 std::fabs( e.attachAnglesOffset[2] ) > 1e-4f )
					{
						vec3_t offAxis[3], combined[3];
						AnglesToAxis( e.attachAnglesOffset, offAxis );
						MulAxis3x3( offAxis, tagAxis, combined );
						MulAxis3x3( combined, parent.axis, attachAxis );
					}
					else
					{
						MulAxis3x3( tagAxis, parent.axis, attachAxis );
					}
				}
			}
		}

		const bool dontDrawChild = ( e.renderfx & kHzRfDontDraw ) != 0;
		if ( !dontDrawChild )
		{
			const qhandle_t hModel = ResolveModelHandle( e.modelPath );
			if ( hModel > 0 )
			{
				refEntity_t child{};
				child.reType = RT_MODEL;
				child.hModel = hModel;
				EvaluateEntityPose( *sv, e, e.modelIndex, false, child, nullptr, nullptr, dtSec, attachOrg, nullptr );
				VectorCopy( attachOrg, child.origin );
				VectorCopy( attachOrg, child.oldorigin );
				AxisCopy( attachAxis, child.axis );
				const float effChildScale = df3::cgame::ComputeAttachedChildScale( parent.scale, e.scale );
				if ( std::fabs( effChildScale - 1.0f ) > 1e-4f )
				{
					VectorScale( child.axis[0], effChildScale, child.axis[0] );
					VectorScale( child.axis[1], effChildScale, child.axis[1] );
					VectorScale( child.axis[2], effChildScale, child.axis[2] );
					child.nonNormalizedAxes = qtrue;
				}
				child.skinNum = e.skinNum;
				child.dfoHiddenSurfaceMask = e.hiddenSurfaceMask;
				if ( e.parent == 0 && ps.valid && !ps.useCamera && !camOut.inThirdPerson )
				{
					// Hide head/hand attachments (e.g., monocle, world weapon) from 1st-person eyes,
					// while keeping them intact in mirrors and player shadows (ANIM-04).
					child.renderfx |= ( RF_THIRD_PERSON | RF_SHADOW_ONLY );
				}
				child.shaderRGBA[0] = child.shaderRGBA[1] = child.shaderRGBA[2] = 255;
				child.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
				SubmitEntityWithCustomShader( *sv, e, child );
			}
		}
		if ( df3::cgame::ShouldStepEntityFx( e.hidden, dontDrawChild, e.solid ) )
		{
			SubmitEntityLoopSound( e, attachOrg );
			if ( !e.bmodel && e.modelIndex > 0 )
			{
				cg_fx::CG_Fx_StepEntity( *sv, e.number, e.number, false, e.modelIndex,
										  e.anim, e.frame, e.torsoAnim, e.torsoFrame,
										  attachOrg, attachAxis, ( e.scale > 0.0f ) ? e.scale : 1.0f,
										  &gEntScratch, rd.vieworg, rd.viewaxis, dtSec, serverTimeUs,
										  e.sendOnce, e.spawnGen );
			}
		}
	}

	sv->DrainDmgPanelEvents( gDmgPanelScratch );
	RenderTacticalWorldGadgets( ps );
	for ( const auto &dpe : gDmgPanelScratch )
	{
		const float upN[3] = { 0.0f, 0.0f, 1.0f };
		gDmgCascade.TriggerPanelExplosion( dpe.origin, upN, dpe.radius, ps.valid && ps.inVacuum );
	}
	sv->GetHullBreaches( gHullBreachScratch );
	for ( const auto &hb : gHullBreachScratch )
	{
		float bNrm[3] = { rd.vieworg[0] - hb.origin[0], rd.vieworg[1] - hb.origin[1], rd.vieworg[2] - hb.origin[2] };
		const float bLen = std::sqrt( bNrm[0] * bNrm[0] + bNrm[1] * bNrm[1] + bNrm[2] * bNrm[2] );
		if ( bLen > 1e-3f )
		{
			bNrm[0] /= bLen; bNrm[1] /= bLen; bNrm[2] /= bLen;
		}
		else
		{
			bNrm[0] = 0.0f; bNrm[1] = 1.0f; bNrm[2] = 0.0f;
		}
		gDmgCascade.SyncHullBreachStage( hb.id, hb.stage, hb.origin, bNrm, 48.0f, rd.time );
		if ( hb.stage == 3 )
		{
			vec3_t ffOrg = { hb.origin[0], hb.origin[1], hb.origin[2] };
			Trap( CG_R_ADDLIGHTTOSCENE, (intptr_t)ffOrg, FloatAsInt( 140.0f ),
				  FloatAsInt( 0.14f ), FloatAsInt( 0.55f ), FloatAsInt( 1.05f ) );
		}
	}
	gDmgCascade.StepJets( rd.time );
	RenderDmgDebrisPool( rd.vieworg, ps.valid && ps.inVacuum );
	RenderPatternEnhancerFilaments( gEntScratch );

	const bool curSyncPulse = ps.valid && ps.collectiveSyncPulse;
	if ( curSyncPulse && !gPrevSyncPulse )
	{
		gSyncPulseTimer = 0.65f;
		VectorCopy( ps.collectiveSyncOrigin, gSyncPulseOrigin );
		gSyncPulseRadius = ( ps.collectiveSyncRadius > 32.0f ) ? ps.collectiveSyncRadius : 1024.0f;
	}
	gPrevSyncPulse = curSyncPulse;
	if ( gSyncPulseTimer > 0.0f )
	{
		const float frac = 1.0f - ( gSyncPulseTimer / 0.65f );
		const float ringR = 48.0f + frac * gSyncPulseRadius;
		const float ringA = std::clamp( gSyncPulseTimer / 0.65f, 0.0f, 1.0f );
		RenderBorgSyncRing( gSyncPulseOrigin, ringR, ringA );
		gSyncPulseTimer = std::max( 0.0f, gSyncPulseTimer - dtSec );
	}

	cg_fx::CG_Fx_RenderAndStep( sv, &gEntScratch, rd.vieworg, rd.viewaxis, fovX, dtSec, serverTimeUs, false );
	CG_Debris_Render(
		rd.vieworg,
		[]( const char *name ) -> int32_t {
			return ResolveShaderHandle( name ? std::string( name ) : std::string() );
		},
		[]( int32_t shader, const void *instances, int32_t count, int32_t flags ) {
			Trap( CG_R_ADDFXINSTANCES, (intptr_t)shader, (intptr_t)instances, (intptr_t)count, (intptr_t)flags );
		} );

	// Dispatch EF2 spatial/local sounds into OpenAL Soft, subtitles, and .dfls lip-sync.
	Trap( CG_S_RESPATIALIZE, 0, (intptr_t)rd.vieworg, (intptr_t)rd.viewaxis, 0 );
	sv->DrainSoundEvents( gSoundScratch );
	for ( const auto &sev : gSoundScratch )
	{
		if ( sev.stop )
		{
			const bool isVoiceChan = ( sev.channel == 3 || sev.channel == 6 || sev.channel == 7 );
			const int df3Chan = isVoiceChan ? CHAN_VOICE : CHAN_AUTO;
			Trap( CG_S_STOPENTITYSOUND, (intptr_t)sev.entityNum, (intptr_t)df3Chan );
			if ( isVoiceChan && sev.entityNum >= 0 )
				hz_sv::Lipsync_Stop( sev.entityNum );
			continue;
		}
		const std::string lowSnd = LowerAscii( sev.soundPath );
		const bool isDialogPath = ( lowSnd.find( "dialog/" ) != std::string::npos ) ||
								  ( lowSnd.find( "voice/" ) != std::string::npos ) ||
								  ( lowSnd.find( "vox_" ) != std::string::npos );
		df3::cgame::SoundRouteInput rIn{};
		rIn.channel = sev.channel;
		rIn.isDialogPath = isDialogPath;
		rIn.hasOrigin = sev.hasOrigin;
		rIn.minDist = sev.minDist;
		rIn.inCutscene = inCutscene;
		if ( sev.hasOrigin )
		{
			const vec3_t sevOrg = { sev.origin[0], sev.origin[1], sev.origin[2] };
			rIn.distToListener = std::sqrt( std::max( 0.0f, DistanceSquared( sevOrg, gFrameViewOrg ) ) );
		}
		const df3::cgame::SoundRouteResult rOut = df3::cgame::RouteEf2Sound( rIn );
		if ( rOut.route == df3::cgame::SoundRoute::Cull )
			continue;

		if ( rOut.allowSubtitleAndLipsync )
		{
			MaybeDispatchSubtitle( sev.soundPath, ps.cinematic || ps.useCamera, serverTimeUs );
			if ( sev.entityNum >= 0 )
				hz_sv::Lipsync_Start( *sv, sev.entityNum, sev.soundPath.c_str(), serverTimeUs );
		}
		const sfxHandle_t sfx = ResolveSoundHandle( sev.soundPath );
		if ( sfx <= 0 )
		{
			hz_diag::RecordMissingSound( sev.soundPath );
			continue;
		}
		if ( hz_diag::Enabled() ) hz_diag::Get().soundsPlayed++;
		const bool isVoiceChan = ( sev.channel == 3 || sev.channel == 6 || sev.channel == 7 || isDialogPath );
		if ( rOut.route == df3::cgame::SoundRoute::LocalGlobalVoice )
		{
			Trap( CG_S_STARTLOCALSOUND, (intptr_t)sfx, (intptr_t)CHAN_VOICE_GLOBAL );
		}
		else if ( rOut.route == df3::cgame::SoundRoute::Spatial3D )
		{
			const int df3Chan = isVoiceChan ? CHAN_VOICE : CHAN_AUTO;
			vec3_t org = { sev.origin[0], sev.origin[1], sev.origin[2] };
			Trap( CG_S_STARTSOUND, (intptr_t)org, (intptr_t)sev.entityNum, (intptr_t)df3Chan, (intptr_t)sfx );
		}
		else
		{
			Trap( CG_S_STARTLOCALSOUND, (intptr_t)sfx, (intptr_t)CHAN_LOCAL_SOUND );
		}
	}

	if ( ps.valid && !ps.dialogSoundPath.empty() && ps.dialogSoundPath != gLastDialogPath )
	{
		gLastDialogPath = ps.dialogSoundPath;
		MaybeDispatchSubtitle( ps.dialogSoundPath, ps.cinematic || ps.useCamera, serverTimeUs );
		if ( ps.dialogEntNum >= 0 )
			hz_sv::Lipsync_Start( *sv, ps.dialogEntNum, ps.dialogSoundPath.c_str(), serverTimeUs );
	}
	else if ( gSubtitleActive && serverTimeUs > gSubtitleExpireUs )
	{
		Trap( CG_RML_SETSUBTITLE, (intptr_t)"", (intptr_t)"", 0 );
		gSubtitleActive = false;
		gActiveSubSpeaker.clear();
		gActiveSubText.clear();
	}
	else if ( gSubtitleActive && ps.valid )
	{
		const bool curCam = ps.cinematic || ps.useCamera;
		if ( gSubtitleInCamera && !curCam )
		{
			// Clear lingering cutscene subtitle immediately when cutscene ends or is skipped.
			Trap( CG_RML_SETSUBTITLE, (intptr_t)"", (intptr_t)"", 0 );
			gSubtitleActive = false;
			gSubtitleInCamera = false;
			gActiveSubSpeaker.clear();
			gActiveSubText.clear();
		}
		else if ( curCam != gSubtitleInCamera )
		{
			gSubtitleInCamera = curCam;
			Trap( CG_RML_SETSUBTITLE, (intptr_t)gActiveSubSpeaker.c_str(),
				  (intptr_t)gActiveSubText.c_str(), curCam ? 1 : 0 );
		}
	}

	if ( ps.valid )
		UpdateEf2Music( *sv, ps );

	// Track newest visible incomplete objective for brief LCARS objective toast.
	sv->GetObjectives( gObjScratch );
	for ( const auto &o : gObjScratch )
	{
		if ( o.show && !o.complete && !o.failed )
		{
			const std::string resolved = ResolveObjectiveText( o );
			if ( !resolved.empty() && resolved != gLastObjHint )
			{
				gLastObjHint = resolved;
				gObjToastExpireUs = serverTimeUs + 6000000LL;
			}
			break;
		}
	}
	if ( !gLastObjHint.empty() && gObjToastExpireUs > 0 && serverTimeUs > gObjToastExpireUs )
		gObjToastExpireUs = 0;

	if ( ps.valid )
	{
		CG_Diegetic_RenderVisor( ps, rd.vieworg, rd.viewaxis, rd.fov_x, viewAspect );
		if ( CG_Diegetic_IsPaddOpen() )
		{
			CG_Diegetic_RenderPaddHand( rd.vieworg, rd.viewaxis, viewAspect );
		}
	}

	// ENG-54 / ENG-02: Project two-layer skinned weapon scorch + cooling ember marks
	// onto live EF2/EF1 skeletal characters & Jolt ragdolls from exact server hit rays.
	sv->DrainHitMarkEvents( gHitMarkScratch );
	if ( !gHitMarkScratch.empty() )
	{
		const qhandle_t hBurn = ResolveShaderHandle( "blastmark2" );
		const qhandle_t hGlow = ResolveShaderHandle( "assaultmark-glow" );
		for ( const auto &hm : gHitMarkScratch )
		{
			vec3_t rayDir = { hm.hitDir[0], hm.hitDir[1], hm.hitDir[2] };
			float rLen = VectorLength( rayDir );
			if ( rLen < 1e-4f )
			{
				VectorSubtract( hm.hitPos, rd.vieworg, rayDir );
				rLen = VectorLength( rayDir );
			}
			if ( rLen < 1e-4f )
				continue;
			VectorScale( rayDir, 1.0f / rLen, rayDir );
			const float dmgScale = std::clamp( 0.85f + hm.damage * 0.012f, 0.85f, 1.45f );

			auto pit = gResolvedParents.find( hm.entityNum );
			if ( pit == gResolvedParents.end() || !pit->second.valid || pit->second.hModel <= 0 )
			{
				const vec3_t negN = { -rayDir[0], -rayDir[1], -rayDir[2] };
				gDmgCascade.EmitBeamScorch( hm.hitPos, negN, 0, 10.0f * dmgScale, ps.valid && ps.inVacuum );
				continue;
			}
			const ResolvedEntXform &vx = pit->second;

			gScorchRng = gScorchRng * 1664525u + 1013904223u;
			const float theta = (float)( gScorchRng & 0xFFFFu ) * ( 6.2831853f / 65536.0f );

			const std::string lowM = LowerAscii( vx.modelPath );
			const bool borgHit = ( lowM.find( "borg" ) != std::string::npos );
			if ( borgHit && ps.valid && ps.shieldAdaptedWarn )
			{
				auto &ov = gEntOverlays[hm.entityNum];
				ov.hitRemainSec = 0.75f;
				ov.hitMode = (uint8_t)DF3_OVERLAY_SHIELD_HIT;
			}

			const bool isHeroShip = ( lowM.find( "enterprise" ) != std::string::npos ||
									  lowM.find( "voyager" ) != std::string::npos ||
									  lowM.find( "dallas" ) != std::string::npos ||
									  lowM.find( "borg-sphere" ) != std::string::npos ||
									  lowM.find( "capital-ship" ) != std::string::npos );
			if ( isHeroShip || hm.damage >= 40.0f )
			{
				const vec3_t negN = { -rayDir[0], -rayDir[1], -rayDir[2] };
				gDmgCascade.EmitHullCrater( hm.hitPos, negN, hm.entityNum + 1, 22.0f * dmgScale, rd.time );
			}

			refDfoScorch_t sc{};
			sc.entityKey = hm.entityNum + 1;
			sc.hModel = vx.hModel;
			VectorCopy( vx.origin, sc.entOrigin );
			std::memcpy( sc.entAxis, vx.renderAxis, sizeof( sc.entAxis ) );
			VectorCopy( hm.hitPos, sc.hitLocation );
			VectorCopy( rayDir, sc.rayDirection );
			sc.depth = 30.0f;
			sc.theta = theta;
			sc.skinMatrices = vx.skinMatrices;
			sc.numBones = vx.numBones;

			if ( hBurn > 0 )
			{
				sc.shader = hBurn;
				sc.sizeU = 10.5f * dmgScale;
				sc.sizeV = 10.5f * dmgScale;
				sc.lifeTimeMs = 0; // persistent until FIFO cap 48
				sc.fadeOutMs = 0;
				sc.fadeRGB = qfalse;
				sc.tint[0] = 1.0f;
				sc.tint[1] = 1.0f;
				sc.tint[2] = 1.0f;
				sc.tint[3] = 0.90f;
				Trap( CG_R_ADDDFOSCORCH, (intptr_t)&sc );
			}
			if ( hGlow > 0 )
			{
				sc.shader = hGlow;
				sc.sizeU = 8.0f * dmgScale;
				sc.sizeV = 8.0f * dmgScale;
				sc.lifeTimeMs = 1800;
				sc.fadeOutMs = 1500;
				sc.fadeRGB = qtrue;
				if ( borgHit )
				{
					sc.tint[0] = 0.28f;
					sc.tint[1] = 1.00f;
					sc.tint[2] = 0.44f;
					sc.tint[3] = 1.0f;
				}
				else
				{
					sc.tint[0] = 1.00f;
					sc.tint[1] = 0.60f;
					sc.tint[2] = 0.20f;
					sc.tint[3] = 1.0f;
				}
				Trap( CG_R_ADDDFOSCORCH, (intptr_t)&sc );
			}
		}
	}

	// ENG-37: Camera-relative 3-point PBR Cinema Hero Light Rig on cutscene dialog speaker.
	if ( inCutscene && dialogSpeakerEnt && dialogSpeakerEnt->number > 0 && dialogSpeakerEnt->scale <= 1.5f )
	{
		const float headEye[3] = {
			dialogSpeakerEnt->origin[0],
			dialogSpeakerEnt->origin[1],
			dialogSpeakerEnt->origin[2] + SpeakerEyeOffset( *dialogSpeakerEnt ),
		};
		const float dx = headEye[0] - rd.vieworg[0];
		const float dy = headEye[1] - rd.vieworg[1];
		const float dz = headEye[2] - rd.vieworg[2];
		if ( dx * dx + dy * dy + dz * dz <= 320.0f * 320.0f )
		{
			float hOrg[3][3], hCol[3][3], hRad[3];
			if ( CG_Camera_ComputeCutsceneHeroLights( headEye, rd.vieworg, 0.25f, 1.0f, hOrg, hCol, hRad ) )
			{
				for ( int li = 0; li < 3; ++li )
				{
					Trap( CG_R_ADDLIGHTTOSCENE, (intptr_t)hOrg[li], FloatAsInt( hRad[li] ),
						  FloatAsInt( hCol[li][0] ), FloatAsInt( hCol[li][1] ), FloatAsInt( hCol[li][2] ) );
				}
			}
		}
	}

	Trap( CG_R_RENDERSCENE, (intptr_t)&rd );

	if ( ps.valid )
		Draw2DOverlays( ps );
}

void HzCg_FillHudState( hudState_t *hud )
{
	if ( !hud )
		return;
	std::memset( hud, 0, sizeof( *hud ) );
	hud->version = HUD_STATE_VERSION;
	hud->mode = 1; // HUD_FOOT
	hud->ammo = HUD_AMMO_NONE;
	hud->reserveAmmo = -1;
	hud->altAmmo = -1;

	hz_sv::HazardServer *sv = hz_sv::ActiveServer();
	hz_sv::PlayerSnapshot ps;
	if ( sv && sv->GetPlayerSnapshot( ps ) && ps.valid )
	{
		hud->mode = ( ps.cinematic || ps.useCamera || ps.letterbox > 0.01f ) ? 0 : 1;
		hud->health = ps.health;
		hud->maxHealth = 100;
		hud->armor = ps.armor;
		hud->maxArmor = 100;

		if ( ps.maxShotsLeft > 0 || ps.shotsLeft > 0 )
		{
			hud->ammo = ps.shotsLeft;
			hud->ammoMax = ps.maxShotsLeft > 0 ? ps.maxShotsLeft : 100;
		}
		else if ( ps.ammo >= 0 )
		{
			hud->ammo = ps.ammo;
			hud->ammoMax = ps.maxAmmo > 0 ? ps.maxAmmo : 100;
		}
		if ( ps.maxAmmo > 0 || ps.ammo > 0 )
		{
			hud->reserveAmmo = ps.ammo;
			hud->reserveMax = ps.maxAmmo > 0 ? ps.maxAmmo : 100;
		}
		if ( ps.shotsRight > 0 )
			hud->altAmmo = ps.shotsRight;

		hud->viewModeMask = ps.viewModeMask;
		hud->weaponsMask = (int)ps.weaponsMask;
		hud->zoomMode = ps.zoomMode;
		hud->zoomFov = ( ps.zoomFov > 0.0f ) ? (int)std::lround( ps.zoomFov ) : 0;
		if ( ps.zoomMode == 2 )
		{
			if ( ps.maxShotsLeft > 0 )
				hud->zoomCharge = std::clamp( ( ps.shotsLeft * 100 ) / ps.maxShotsLeft, 0, 100 );
			else
				hud->zoomCharge = std::clamp( 100 - (int)std::lround( ps.weaponHeat * 100.0f ), 0, 100 );
		}
		if ( ps.zoomMode > 0 )
		{
			hud->batteryMax = 100;
			hud->batteryCharge = std::clamp( ps.armor > 0 ? ps.armor : 100, 0, 100 );
		}
		hud->useableHint = !ps.useableHint.empty()
			? ( ps.ctxMarkerKind > 0 ? ps.ctxMarkerKind : 8 )
			: 0;
		if ( !ps.useableHint.empty() )
		{
			const std::string resolvedHint = ResolveLocString( ps.useableHint );
			Q_strncpyz( hud->usePrompt, resolvedHint.c_str(), sizeof( hud->usePrompt ) );
		}
		hud->deckAlertLevel = ps.deckAlertLevel;
		hud->thermalCoreCooldownSec = ps.thermalCoreCooldownSec;
		hud->holoDecoyRemainingSec = ps.holoDecoyActive ? ps.holoDecoyRemainingSec : 0.0f;
		int tactFlags = 0;
		if ( ps.replicatorBuffRemainingSec > 0.01f )
			tactFlags |= ( 1 << 0 );
		if ( ps.tacticalTurretActive )
			tactFlags |= ( 1 << 1 );
		if ( ps.supplyCrateActive )
			tactFlags |= ( 1 << 2 );
		if ( ps.weaponHeat >= 0.65f && ps.thermalCoreCooldownSec <= 0.01f )
			tactFlags |= ( 1 << 3 );
		hud->tacticalFlags = tactFlags;

		hud->weaponHeatPct = std::clamp( (int)std::lround( ps.weaponHeat * 100.0f ), 0, 100 );
		hud->weaponOverheatState = ps.weaponOverheatState;
		hud->weaponVentPct = std::clamp( (int)std::lround( ps.weaponVentProgress * 100.0f ), 0, 100 );
		hud->coolWinStartPct = std::clamp( (int)std::lround( ps.coolWinMin * 100.0f ), 0, 100 );
		hud->coolWinEndPct = std::clamp( (int)std::lround( ps.coolWinMax * 100.0f ), 0, 100 );

		hud->zeroGMode = ps.zeroGMode;
		hud->inVacuum = ps.inVacuum ? 1 : 0;
		hud->o2Pct = std::clamp( (int)std::lround( ps.o2Pct ), 0, 100 );

		hud->weaponMode = ps.weaponMode;
		hud->weaponFreqBand = ps.weaponFreqBand;
		hud->shieldAdaptedWarn = ps.shieldAdaptedWarn ? 1 : 0;

		for ( int si = 0; si < HUD_SQUAD_MAX; ++si )
		{
			Q_strncpyz( hud->squad[si].name, ps.squadMembers[si].name, sizeof( hud->squad[si].name ) );
			hud->squad[si].role = ps.squadMembers[si].role;
			hud->squad[si].healthPct = ps.squadMembers[si].healthPct;
			hud->squad[si].shieldPct = ps.squadMembers[si].shieldPct;
			hud->squad[si].status = ps.squadMembers[si].status;
		}
		hud->squadStance = ps.squadStance;
		hud->downedBleedoutPct = ps.downedBleedoutPct;
		hud->ctxMarkerKind = ps.ctxMarkerKind;
		hud->ctxMarkerX = 0.5f;
		hud->ctxMarkerY = 0.5f;
		if ( ps.ctxMarkerValid && !ps.cinematic && !ps.useCamera )
		{
			vec3_t delta;
			VectorSubtract( ps.ctxMarkerPos, gFrameViewOrg, delta );
			const float fwd = DotProduct( delta, gFrameViewAxis[0] );
			if ( fwd > 1.0f )
			{
				const float left = DotProduct( delta, gFrameViewAxis[1] );
				const float up = DotProduct( delta, gFrameViewAxis[2] );
				const float tanX = std::tan( std::clamp( gLastFovX, 20.0f, 150.0f ) * 0.5f * ( 3.14159265f / 180.0f ) );
				const float tanY = std::tan( std::clamp( gLastFovY, 15.0f, 120.0f ) * 0.5f * ( 3.14159265f / 180.0f ) );
				const float sx = 0.5f - 0.5f * ( left / ( fwd * std::max( tanX, 0.01f ) ) );
				const float sy = 0.5f - 0.5f * ( up / ( fwd * std::max( tanY, 0.01f ) ) );
				if ( std::isfinite( sx ) && std::isfinite( sy ) )
				{
					hud->ctxMarkerValid = 1;
					hud->ctxMarkerX = std::clamp( sx, 0.04f, 0.96f );
					hud->ctxMarkerY = std::clamp( sy, 0.04f, 0.96f );
				}
			}
		}

		hud->tachyonTargetsVisible = ps.tachyonTargetsVisible;
		hud->enhancersPlaced = ps.enhancersPlaced;

		if ( !ps.weaponName.empty() )
		{
			const std::string raw = ResolveLocString( ps.weaponName );
			std::string pretty;
			pretty.reserve( raw.size() + 8 );
			for ( size_t i = 0; i < raw.size(); ++i )
			{
				const char c = raw[i];
				if ( i > 0 && std::isupper( (unsigned char)c ) && std::islower( (unsigned char)raw[i - 1] ) )
					pretty.push_back( ' ' );
				pretty.push_back( c );
			}
			Q_strncpyz( hud->weaponName, pretty.c_str(), sizeof( hud->weaponName ) );
		}
		if ( gObjToastExpireUs > 0 && !gLastObjHint.empty() )
		{
			Q_strncpyz( hud->objectiveHint, gLastObjHint.c_str(), sizeof( hud->objectiveHint ) );
		}
		const bool inCinematic = ps.useCamera || ( ps.letterbox > 0.05f );
		if ( ps.bossHealth > 0 && !inCinematic )
		{
			hud->bossActive = 1;
			hud->bossHealth = ps.bossHealth;
			hud->bossMaxHealth = 100;
			const std::string bn = ResolveLocString( ps.bossName );
			Q_strncpyz( hud->bossName, bn.c_str(), sizeof( hud->bossName ) );
		}
		int yaw = (int)std::fmod( ps.viewangles[1], 360.0f );
		if ( yaw < 0 ) yaw += 360;
		hud->viewYaw = yaw;

		const df3::diegetic::VisorState &vs = CG_Diegetic_GetVisorState();
		hud->visorLagX = vs.lagYawDeg;
		hud->visorLagY = vs.lagPitchDeg + vs.lagZ * 1.4f;
		hud->visorHitIntensity = vs.rippleIntensity;
	}
}

void HzCg_FillDatapadState( datapadState_t *dp )
{
	if ( !dp )
		return;
	std::memset( dp, 0, sizeof( *dp ) );
	dp->version = DATAPAD_VERSION;

	hz_sv::HazardServer *sv = hz_sv::ActiveServer();
	if ( !sv || !sv->IsMapLoaded() )
		return;

	hz_sv::PlayerSnapshot ps;
	if ( sv->GetPlayerSnapshot( ps ) && ps.valid )
	{
		dp->health = ps.health;
		dp->maxHealth = 100;
		dp->armor = ps.armor;

		dp->eps.totalBudgetMW = ps.epsBudgetMW;
		for ( int i = 0; i < 4; ++i )
			dp->eps.alloc[i] = ps.epsAlloc[i];
		dp->eps.blackoutActive = ps.epsBlackout ? 1 : 0;

		dp->prog.techData = ps.techData;
		dp->prog.bioData = ps.bioData;
		dp->prog.tactData = ps.tactData;
		dp->prog.unlockedModulesMask = ps.unlockedModulesMask;
		dp->prog.equippedModulesMask = ps.equippedModulesMask;
		dp->prog.perksMask = ps.perksMask;
		dp->prog.squadPerksMask = ps.squadPerksMask;

		dp->dialog.active = ps.dialogActive ? 1 : 0;
		Q_strncpyz( dp->dialog.speaker, ps.dialogSpeaker.c_str(), sizeof( dp->dialog.speaker ) );
		Q_strncpyz( dp->dialog.prompt, ps.dialogPrompt.c_str(), sizeof( dp->dialog.prompt ) );
		dp->dialog.choiceCount = std::clamp( ps.dialogChoiceCount, 0, 4 );
		for ( int i = 0; i < dp->dialog.choiceCount; ++i )
			Q_strncpyz( dp->dialog.choices[i], ps.dialogChoices[i].c_str(), sizeof( dp->dialog.choices[i] ) );

		const int wepLimit = std::min( (int)ps.ownedWeapons.size(), DATAPAD_MAX_WEAPONS );
		for ( int i = 0; i < wepLimit; ++i )
		{
			const auto &w = ps.ownedWeapons[(size_t)i];
			datapadEntry_t &dst = dp->weapons[dp->weaponCount++];
			dst.index = i + 1;
			dst.level = w.active ? 1 : 0;
			dst.ammo = w.ammo;
			dst.enabled = w.available ? qtrue : qfalse;
			Q_strncpyz( dst.icon, w.icon.c_str(), sizeof( dst.icon ) );
			Q_strncpyz( dst.key, w.name.c_str(), sizeof( dst.key ) );
		}

		const int invLimit = std::min( (int)ps.ownedInventory.size(), DATAPAD_MAX_INVENTORY );
		for ( int i = 0; i < invLimit; ++i )
		{
			const auto &it = ps.ownedInventory[(size_t)i];
			datapadEntry_t &dst = dp->inventory[dp->inventoryCount++];
			dst.index = i + 1;
			dst.level = it.count;
			dst.ammo = -1;
			dst.enabled = ( it.count > 0 ) ? qtrue : qfalse;
			Q_strncpyz( dst.icon, it.icon.c_str(), sizeof( dst.icon ) );
			Q_strncpyz( dst.key, it.name.c_str(), sizeof( dst.key ) );
		}
	}

	std::vector<hz_sv::ObjectiveSnapshot> objs;
	sv->GetObjectives( objs );
	for ( const auto &o : objs )
	{
		if ( !o.show && !o.complete && !o.failed )
			continue;
		if ( dp->objectiveCount >= DATAPAD_MAX_OBJECTIVES )
		{
			dp->objectivesDropped++;
			continue;
		}
		datapadObjective_t &dst = dp->objectives[dp->objectiveCount++];
		dst.status = o.failed ? DATAPAD_OBJ_FAILED
					 : ( o.complete ? DATAPAD_OBJ_SUCCEEDED : DATAPAD_OBJ_PENDING );
		const std::string text = ResolveObjectiveText( o );
		Q_strncpyz( dst.text, text.c_str(), sizeof( dst.text ) );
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
		HzCg_Init();
		return 0;

	case CG_SHUTDOWN:
		HzCg_Shutdown();
		return 0;

	case CG_CONSOLE_COMMAND:
		return 0;

	case CG_DRAW_ACTIVE_FRAME:
		HzCg_DrawActiveFrame( (int64_t)arg0 );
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
		HzCg_FillHudState( reinterpret_cast<hudState_t *>( arg0 ) );
		return 1;

	case CG_GET_DATAPAD_STATE:
		HzCg_FillDatapadState( reinterpret_cast<datapadState_t *>( arg0 ) );
		return 1;

	case CG_SET_DIEGETIC_PADD:
		CG_Diegetic_SetPaddOpen( arg0 != 0, arg1 != 0 );
		return 1;

	default:
		return 0;
	}
}
