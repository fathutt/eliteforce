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
#include "src/asset/dfls.h"
#include "src/asset/dfo_anim.h"
#include "src/asset/dfo_model_def.h"
#include "src/core/dfscript.h"
#include "src/server/ef2_server.h"
#include "src/server/ef2_diag.h"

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
constexpr int kEf2EfEffectCustom = 1 << 7; // EF_EFFECT_CUSTOM (src/game/ef2/game/bg_public.h)
constexpr int kEf2RfDontDraw = 1 << 7;     // RF_DONTDRAW: hide mesh, still run client FX/sounds
constexpr int kEf2RfSkyOrigin = 1 << 13;   // RF_SKYORIGIN (src/game/ef2/game/q_shared.h)
constexpr int kEf2RfForceAlpha = 1 << 29;
constexpr int kEf2RfForceAlphaEffects = 1 << 30;
constexpr int kEf2EntNone = ef2_sv::kEntityNumNone;
constexpr int kEf2TagMask = 0x3FF;       // TAG_MASK = (1<<10)-1 (bg_public.h)
constexpr int kEf2AnimMask = 0x1FF;      // bits 0..8; bit 9=TOGGLEBIT, 10=BLEND, 12=SERVER_EXIT (bg_public.h)
constexpr int kEf2AnimToggleBit = 1 << 9;
constexpr int kEf2FrameExplicit = 1 << 13;
constexpr int kEf2FrameMask = 0x1FFF;    // ~FRAME_EXPLICIT (bg_public.h)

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
std::unordered_map<std::string, qhandle_t> gShaderCache;
std::unordered_map<std::string, sfxHandle_t> gSoundCache;
std::vector<ef2_sv::EntitySnapshot> gEntScratch;
std::vector<ef2_sv::SoundEvent> gSoundScratch;
std::vector<ef2_sv::ObjectiveSnapshot> gObjScratch;
vec3_t gLastCamPos = { 0.0f, 0.0f, 0.0f };
vec3_t gLastCamAng = { 0.0f, 0.0f, 0.0f };
vec3_t gFrameViewOrg = { 0.0f, 0.0f, 0.0f };
vec3_t gFrameViewAxis[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
int64_t gPrevFrameTimeUs = 0;
uint32_t gFxRng = 0x9E3779B9u;

float FxRand01()
{
	gFxRng ^= gFxRng << 13;
	gFxRng ^= gFxRng >> 17;
	gFxRng ^= gFxRng << 5;
	return (float)( gFxRng & 0x00FFFFFFu ) / 16777216.0f;
}

float FxCRand() { return FxRand01() * 2.0f - 1.0f; }

// Active per-entity .dfls (or procedural fallback) facial lip-sync playback.
struct ActiveLipsync
{
	df3::dfls::Track track;
	int64_t startTimeUs = 0;
	float fallbackDurationSec = 0.0f;
};
std::unordered_map<int, ActiveLipsync> gActiveLipsync;
int64_t gCurFrameTimeUs = 0;

// Lightweight client FX pools driven by TIKI init_client & animation client commands.
struct ClientBeamFx
{
	vec3_t start = { 0, 0, 0 };
	vec3_t end = { 0, 0, 0 };
	qhandle_t shader = 0;
	float scale = 2.0f;
	float color[3] = { 1.0f, 0.85f, 0.55f };
	float alpha = 1.0f;
	int numSegments = 1;
	float minOffset = 0.0f;
	float maxOffset = 0.0f;
	bool fade = true;
	int64_t startUs = 0;
	int64_t lifeUs = 120000;
};

struct ClientSpriteFx
{
	vec3_t origin = { 0, 0, 0 };
	vec3_t velocity = { 0, 0, 0 };
	vec3_t accel = { 0, 0, 0 };
	vec3_t angles = { 0, 0, 0 };
	vec3_t avelocity = { 0, 0, 0 };
	qhandle_t shader = 0;
	qhandle_t model = 0;
	float radius = 8.0f;
	float scaleRate = 0.0f;
	float modelScale = 1.0f;
	float modelScaleRate = 0.0f;
	float drag = 0.0f;
	float color[3] = { 1.0f, 1.0f, 1.0f };
	float alpha = 1.0f;
	bool fade = true;
	int64_t startUs = 0;
	int64_t lifeUs = 250000;
};

struct ClientLightFx
{
	vec3_t origin = { 0, 0, 0 };
	float color[3] = { 1.0f, 0.9f, 0.7f };
	float radius = 256.0f;
	int64_t startUs = 0;
	int64_t lifeUs = 80000;
};

struct ClientEmitterDef
{
	std::string name;
	std::string tagName;
	std::string endTagName;
	bool isBeam = false;
	bool enabled = true;
	std::string shaderOrModel;
	std::vector<std::string> extraModels;
	float scale = 1.0f;
	float scaleRate = 0.0f;
	float life = 0.25f;
	float spawnRate = 20.0f;
	float beamLength = 1500.0f;
	float color[3] = { 1.0f, 1.0f, 1.0f };
	float colorMax[3] = { 1.0f, 1.0f, 1.0f };
	bool hasColorRange = false;
	float alpha = 1.0f;
	float speed = 0.0f;
	float randomChance = 1.0f;
	float inwardSphere = 0.0f;
	float drag = 0.0f;
	int numSegments = 1;
	float minOffset = 0.0f;
	float maxOffset = 0.0f;
	float offsetBase[3] = { 0.0f, 0.0f, 0.0f };
	float offsetSpread[3] = { 0.0f, 0.0f, 0.0f };
	float randVel[3] = { 0.0f, 0.0f, 0.0f };
	float accel[3] = { 0.0f, 0.0f, 0.0f };
	float avelocity[3] = { 0.0f, 0.0f, 0.0f };
	bool fade = true;
	float spawnAccum = 0.0f;
};

struct ClientEntState
{
	int modelIndex = -1;
	int lastAnim = -1;
	int lastFrame = -1;
	int lastTorsoAnim = -1;
	int lastTorsoFrame = -1;
	float animTimeSec = 0.0f;
	float torsoTimeSec = 0.0f;
	int64_t lastSeenFrameUs = 0;
	std::string loopSoundPath;
	std::vector<ClientEmitterDef> emitters;
};

std::vector<ClientBeamFx> gActiveBeams;
std::vector<ClientSpriteFx> gActiveSprites;
std::vector<ClientLightFx> gActiveLights;
std::unordered_map<int, ClientEntState> gClientEntStates;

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

std::string SoundPathToEf2Lipsync( const std::string &soundPath )
{
	std::string low = LowerAscii( soundPath );
	const size_t pos = low.find( "dialog/" );
	if ( pos == std::string::npos )
		return {};
	std::string rel = low.substr( pos );
	const size_t dot = rel.find_last_of( '.' );
	if ( dot != std::string::npos )
		rel.resize( dot );
	return "lipsync/" + rel + ".dfls";
}

void StartEntityLipsync( ef2_sv::Ef2Server &sv, int entityNum, const std::string &soundPath, int64_t nowUs )
{
	if ( entityNum < 0 || soundPath.empty() )
		return;
	const std::string lsPath = SoundPathToEf2Lipsync( soundPath );
	if ( !lsPath.empty() )
	{
		std::vector<uint8_t> bytes;
		if ( sv.ReadVfsFile( lsPath, bytes ) && !bytes.empty() )
		{
			df3::dfls::Track trk;
			std::string err;
			if ( df3::dfls::Decode( bytes.data(), bytes.size(), trk, err ) && !trk.cues.empty() )
			{
				if ( ef2_diag::Enabled() ) ef2_diag::Get().lipsyncDfls++;
				gActiveLipsync[entityNum] = ActiveLipsync{ std::move( trk ), nowUs, 0.0f };
				return;
			}
		}
	}
	// Fallback procedural viseme timing when no precomputed .dfls exists (e.g. EF1 dialog).
	if ( ef2_diag::Enabled() ) ef2_diag::Get().lipsyncProcedural++;
	const float dur = std::clamp( sv.MeasureSoundLength( soundPath ), 0.4f, 15.0f );
	gActiveLipsync[entityNum] = ActiveLipsync{ df3::dfls::Track{}, nowUs, dur };
}

void ApplyLipsyncToMorphs( const dfo_model::ModelDef &md, int entityNum,
						   std::vector<float> &weights, bool &anyNonZero )
{
	auto it = gActiveLipsync.find( entityNum );
	if ( it == gActiveLipsync.end() )
		return;
	const float elapsedSec = (float)( gCurFrameTimeUs - it->second.startTimeUs ) * 1e-6f;
	const bool hasTrack = !it->second.track.cues.empty();
	const float durSec = hasTrack ? ( (float)it->second.track.durationMs * 0.001f ) : it->second.fallbackDurationSec;
	if ( elapsedSec < 0.0f || ( durSec > 0.0f && elapsedSec > durSec + 0.1f ) )
	{
		gActiveLipsync.erase( it );
		return;
	}
	const df3::dfls::Sample sample = hasTrack
		? df3::dfls::SampleViseme( it->second.track, elapsedSec )
		: df3::dfls::FallbackFromRung( 2 + ( (int)( elapsedSec * 9.0f ) % 3 ), entityNum, (int)( elapsedSec * 1000.0f ) );
	if ( sample.viseme == df3::dfls::Viseme::X && sample.openness <= 0.01f )
		return;

	auto morphNameFor = []( df3::dfls::Viseme v ) -> const char * {
		switch ( v )
		{
		case df3::dfls::Viseme::A: return "MORPH_M-B-P";
		case df3::dfls::Viseme::B: return "MORPH_C-T";
		case df3::dfls::Viseme::C: return "MORPH_E";
		case df3::dfls::Viseme::D: return "MORPH_A-I";
		case df3::dfls::Viseme::E: return "MORPH_O";
		case df3::dfls::Viseme::F: return "MORPH_F-V";
		case df3::dfls::Viseme::G: return "MORPH_L-Th";
		case df3::dfls::Viseme::H: return "MORPH_Q-W";
		default: return nullptr;
		}
	};

	auto applyViseme = [&]( df3::dfls::Viseme v, float w ) {
		const char *targetName = morphNameFor( v );
		if ( !targetName || w <= 0.01f )
			return;
		int idx = md.MorphNumForName( targetName );
		if ( idx < 0 && v == df3::dfls::Viseme::B )
			idx = md.MorphNumForName( "MORPH_E" );
		if ( idx < 0 && v == df3::dfls::Viseme::H )
			idx = md.MorphNumForName( "MORPH_U" );
		if ( idx < 0 )
			idx = md.MorphNumForName( "MORPH_O" );
		if ( idx >= 0 && idx < (int)weights.size() )
		{
			weights[(size_t)idx] = std::max( weights[(size_t)idx], std::clamp( w, 0.0f, 1.0f ) );
			anyNonZero = true;
		}
	};

	applyViseme( sample.viseme, sample.weight );
	if ( sample.prevViseme != sample.viseme && sample.prevViseme != df3::dfls::Viseme::X )
		applyViseme( sample.prevViseme, 1.0f - sample.weight );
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

void UpdateEf2Music( ef2_sv::Ef2Server &sv, const ef2_sv::PlayerSnapshot &ps )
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
			dfscript::File doc;
			std::string dfErr;
			if ( dfscript::Parse( reinterpret_cast<const char *>( buf.data() ), buf.size(),
								  stem + ".dfscript", doc, dfErr ) &&
				 doc.kind == dfscript::Kind::Data )
			{
				for ( const dfscript::Node &sec : doc.sections )
				{
					if ( !sec.bBlock || sec.name != "music" ) continue;
					if ( const dfscript::Node *p = sec.Kid( "path" ) )
						if ( !p->items.empty() ) gSoundtrack.baseDir = LowerAscii( p->items[0].text );
					if ( const dfscript::Node *tr = sec.Kid( "tracks" ) )
					{
						for ( const dfscript::Node &k : tr->kids )
						{
							if ( k.bBlock )
							{
								if ( const dfscript::Node *fn = k.Kid( "file" ) )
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
	std::string low = LowerAscii( soundPath );
	const size_t slash = low.find_last_of( '/' );
	std::string base = ( slash != std::string::npos ) ? low.substr( slash + 1 ) : low;
	const size_t us = base.find( '_' );
	if ( us == std::string::npos || us == 0 )
		return {};
	std::string prefix = base.substr( 0, us );
	static const struct { const char *key; const char *label; } kSpeakers[] = {
		{ "munro", "Munro" },       { "tuvok", "Tuvok" },       { "chell", "Chell" },
		{ "chang", "Chang" },       { "telsia", "Telsia" },     { "picard", "Picard" },
		{ "jurot", "Jurot" },       { "korban", "Korban" },     { "franklin", "Franklin" },
		{ "gonzales", "Gonzales" }, { "kleeya", "Kleeya" },     { "dallas", "Dallas" },
		{ "sydney", "Sydney" },     { "barclay", "Barclay" },   { "stemmons", "Stemmons" },
		{ "krindo", "Krindo" },     { "omag", "Omag" },         { "computer", "Computer" },
		{ "comp", "Computer" },     { "borg", "Borg" },         { "crew", "Crewman" },
	};
	for ( const auto &sp : kSpeakers )
	{
		if ( prefix == sp.key )
			return sp.label;
	}
	if ( !prefix.empty() && std::isalpha( (unsigned char)prefix[0] ) )
	{
		prefix[0] = (char)std::toupper( (unsigned char)prefix[0] );
		return prefix;
	}
	return {};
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

std::string ResolveObjectiveText( const ef2_sv::ObjectiveSnapshot &o )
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

void LoadEf2Localization( ef2_sv::Ef2Server &sv, const std::string &mapName )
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
		dfscript::File doc;
		std::string dfErr;
		if ( dfscript::Parse( reinterpret_cast<const char *>( buf.data() ), buf.size(),
							  "global/objectiveslist.dfscript", doc, dfErr ) &&
			 doc.kind == dfscript::Kind::Data )
		{
			for ( const dfscript::Node &sec : doc.sections )
			{
				if ( !sec.bBlock || sec.name != "objectives" ) continue;
				for ( const dfscript::Node &kv : sec.kids )
				{
					if ( !kv.bBlock && !kv.items.empty() )
						gObjDescriptions[LowerAscii( kv.name )] = kv.items[0].text;
				}
			}
		}
	}
	else if ( sv.ReadVfsFile( "global/objectiveslist.txt", buf ) )
	{
		ParseObjectivesListBuffer( buf );
	}
	static const char *const kLocPacks[] = {
		"globalstrings", "borg", "ent", "ent-attack", "dallas",
		"attrexian_station", "attrexian_colony", "drull_ruins1",
		"drull_ruins2", "drull_ruins3", "k7_starbase",
		"romulan_installation", "starfleet_academy", "training", "secret",
	};
	for ( const char *pack : kLocPacks )
	{
		buf.clear();
		if ( sv.ReadVfsFile( std::string( "text/en/" ) + pack + ".def", buf ) )
			ParseDefTable( buf, false );
		else if ( sv.ReadVfsFile( std::string( "loc/eng/stringresource/" ) + pack + ".loc", buf ) )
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
	if ( ef2_diag::Enabled() ) ef2_diag::Get().subtitlesShown++;
	const int64_t durMs = std::clamp<int64_t>( (int64_t)it->second.size() * 65LL + 1500LL, 2500LL, 9000LL );
	gSubtitleExpireUs = serverTimeUs + durMs * 1000LL;
	gSubtitleActive = true;
}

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
	dfo_model::BoneOverride boneOverrides[ef2_sv::EntitySnapshot::kMaxBoneControllers];
	int numBoneOverrides = 0;
	std::vector<dfo_anim::Mat3x4> worldBones;
	bool valid = false;
};
std::unordered_map<int, ResolvedEntXform> gResolvedParents;
bool gLastFarplaneFog = false;
float gLastFarplaneDist = 0.0f;
float gLastFarplaneColor[3] = { -1.0f, -1.0f, -1.0f };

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
	int legsFrame = e.frame & kEf2FrameMask;
	int torsoFrame = e.torsoFrame & kEf2FrameMask;
	const int stateKey = ( e.parent == 0 && modelIdx == e.viewmodelIndex && modelIdx != e.modelIndex ) ? -1 : e.number;
	if ( auto it = gClientEntStates.find( stateKey ); it != gClientEntStates.end() && it->second.modelIndex == modelIdx )
	{
		if ( ( e.frame & kEf2FrameExplicit ) == 0 && it->second.lastFrame >= 0 )
			legsFrame = it->second.lastFrame;
		if ( ( e.torsoFrame & kEf2FrameExplicit ) == 0 && it->second.lastTorsoFrame >= 0 )
			torsoFrame = it->second.lastTorsoFrame;
	}
	const bool hasTorso = torsoAnim > 0 && torsoAnim < md->NumAnims();

	sv.EnsureModelAnimLoaded( modelIdx, legsAnim );
	if ( hasTorso )
		sv.EnsureModelAnimLoaded( modelIdx, torsoAnim );

	if ( !md->skeleton.nodes.empty() )
	{
		if ( ef2_diag::Enabled() )
		{
			ef2_diag::RecordSkelEntityFrame( e.number, md->name, legsAnim, legsFrame );
			if ( legsAnim < 0 || legsAnim >= md->NumAnims() )
				ef2_diag::Get().animOutOfRange++;
		}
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
		if ( md->EvaluatePoseAndSkin( legsAnim, legsFrame, outWorldBones, &skinMats,
									  numOver > 0 ? overrides : nullptr, numOver,
									  true, hasTorso, torsoAnim, torsoFrame ) &&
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

	// Evaluate EF2 morph controllers + live .dfls facial lip-sync visemes.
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
		ApplyLipsyncToMorphs( *md, e.number, weights, anyNonZero );
		if ( anyNonZero )
		{
			gFrameMorphArena.push_back( std::move( weights ) );
			outRe.dfoMorphWeights = gFrameMorphArena.back().data();
			outRe.numDfoMorphs = numMorphs;
		}
	}
}

void SubmitBeamQuad( const vec3_t start, const vec3_t end, float halfWidth, qhandle_t hShader,
					 byte r, byte g, byte b, byte a )
{
	if ( hShader <= 0 || a <= 1 )
		return;
	vec3_t delta;
	VectorSubtract( end, start, delta );
	if ( VectorLengthSquared( delta ) < 0.25f )
		return;

	vec3_t v1, v2, up;
	VectorSubtract( start, gFrameViewOrg, v1 );
	VectorSubtract( end, gFrameViewOrg, v2 );
	CrossProduct( v1, v2, up );
	if ( VectorNormalize( up ) < 1e-4f )
	{
		VectorCopy( gFrameViewAxis[2], up );
		if ( VectorNormalize( up ) < 1e-4f )
		{
			up[0] = 0.0f; up[1] = 0.0f; up[2] = 1.0f;
		}
	}

	const float w = std::clamp( halfWidth, 0.5f, 32.0f );
	polyVert_t verts[4];
	VectorMA( start,  w, up, verts[0].xyz ); verts[0].st[0] = 0.0f; verts[0].st[1] = 0.0f;
	VectorMA( start, -w, up, verts[1].xyz ); verts[1].st[0] = 0.0f; verts[1].st[1] = 1.0f;
	VectorMA( end,   -w, up, verts[2].xyz ); verts[2].st[0] = 1.0f; verts[2].st[1] = 1.0f;
	VectorMA( end,    w, up, verts[3].xyz ); verts[3].st[0] = 1.0f; verts[3].st[1] = 0.0f;
	for ( int i = 0; i < 4; ++i )
	{
		verts[i].modulate[0] = r;
		verts[i].modulate[1] = g;
		verts[i].modulate[2] = b;
		verts[i].modulate[3] = a;
	}
	Trap( CG_R_ADDPOLYTOSCENE, (intptr_t)hShader, (intptr_t)4, (intptr_t)verts );
}

void SubmitBeamSegmented( const vec3_t start, const vec3_t end, float halfWidth, qhandle_t hShader,
						  byte r, byte g, byte b, byte a, int numSegments, float minOff, float maxOff )
{
	if ( numSegments <= 1 || maxOff <= 0.01f )
	{
		SubmitBeamQuad( start, end, halfWidth, hShader, r, g, b, a );
		return;
	}
	const int segs = std::clamp( numSegments, 2, 16 );
	vec3_t prev;
	VectorCopy( start, prev );
	const float span = std::max( minOff, maxOff );
	for ( int s = 1; s <= segs; ++s )
	{
		const float t = (float)s / (float)segs;
		vec3_t pt;
		for ( int k = 0; k < 3; ++k )
			pt[k] = start[k] + ( end[k] - start[k] ) * t;
		if ( s < segs )
		{
			const float env = std::sin( t * 3.14159265f );
			for ( int k = 0; k < 3; ++k )
				pt[k] += FxCRand() * span * env;
		}
		SubmitBeamQuad( prev, pt, halfWidth, hShader, r, g, b, a );
		VectorCopy( pt, prev );
	}
}

void SubmitBeamEntity( const ef2_sv::EntitySnapshot &e )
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

void SubmitEntityWithCustomShader( ef2_sv::Ef2Server &sv,
								   const ef2_sv::EntitySnapshot &e,
								   refEntity_t &ent )
{
	const bool hasCustom = ( ( e.eFlags & kEf2EfEffectCustom ) != 0 ) && !e.customShaderPath.empty();
	const bool forceAlphaFx = ( e.renderfx & kEf2RfForceAlphaEffects ) != 0;
	const bool forceAlphaModel = ( e.renderfx & kEf2RfForceAlpha ) != 0;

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
				if ( const dfo_model::ModelDef *md = sv.Models().GetModel( e.modelIndex ) )
				{
					const int nSurf = std::min( (int)md->surfaces.size(), 64 );
					for ( int s = 0; s < nSurf; ++s )
					{
						if ( md->surfaces[(size_t)s].flags & dfo_model::kSurfNoCustomShader )
							fx.dfoHiddenSurfaceMask |= ( 1ULL << s );
					}
				}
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

void SubmitEntityLoopSound( const ef2_sv::EntitySnapshot &e, const vec3_t origin )
{
	if ( e.loopSoundPath.empty() )
		return;
	const sfxHandle_t sfx = ResolveSoundHandle( e.loopSoundPath );
	if ( sfx <= 0 )
		return;
	vec3_t org = { origin[0], origin[1], origin[2] };
	vec3_t vel = { 0.0f, 0.0f, 0.0f };
	Trap( CG_S_ADDLOOPINGSOUND, (intptr_t)e.number, (intptr_t)org, (intptr_t)vel, (intptr_t)sfx );
}

// ---------------------------------------------------------------------------
// EF2 TIKI client command interpreter & lightweight client VFX (weapons, muzzle flashes, beams, sparks)

bool IsParenTok( const std::string &s )
{
	return s == "(" || s == ")" || s == "%28" || s == "%29";
}

float ParseFloatTok( const std::vector<std::string> &args, size_t &idx, float defVal )
{
	if ( idx >= args.size() )
		return defVal;
	const std::string low = LowerAscii( args[idx] );
	if ( low == "random" && idx + 1 < args.size() )
	{
		++idx;
		const float r = std::strtof( args[idx++].c_str(), nullptr );
		return FxRand01() * r;
	}
	if ( low == "crandom" && idx + 1 < args.size() )
	{
		++idx;
		const float r = std::strtof( args[idx++].c_str(), nullptr );
		return FxCRand() * r;
	}
	if ( ( low == "range" || low == "randomrange" ) && idx + 2 < args.size() )
	{
		++idx;
		const float a = std::strtof( args[idx++].c_str(), nullptr );
		const float b = std::strtof( args[idx++].c_str(), nullptr );
		return a + FxRand01() * ( b - a );
	}
	if ( low == "crandomrange" && idx + 2 < args.size() )
	{
		++idx;
		const float a = std::strtof( args[idx++].c_str(), nullptr );
		const float b = std::strtof( args[idx++].c_str(), nullptr );
		const float mag = a + FxRand01() * ( b - a );
		return ( FxRand01() < 0.5f ) ? -mag : mag;
	}
	if ( low == "grandom" && idx + 2 < args.size() )
	{
		++idx;
		const float mean = std::strtof( args[idx++].c_str(), nullptr );
		const float spread = std::strtof( args[idx++].c_str(), nullptr );
		const float g = ( FxCRand() + FxCRand() ) * 0.5f;
		return mean + g * spread;
	}
	return std::strtof( args[idx++].c_str(), nullptr );
}

void ParseDistTok( const std::vector<std::string> &args, size_t &idx, float &outBase, float &outSpread )
{
	outBase = 0.0f;
	outSpread = 0.0f;
	if ( idx >= args.size() )
		return;
	const std::string low = LowerAscii( args[idx] );
	if ( low == "crandom" && idx + 1 < args.size() )
	{
		++idx;
		outSpread = std::fabs( std::strtof( args[idx++].c_str(), nullptr ) );
	}
	else if ( low == "random" && idx + 1 < args.size() )
	{
		++idx;
		const float r = std::strtof( args[idx++].c_str(), nullptr );
		outBase = 0.5f * r;
		outSpread = 0.5f * std::fabs( r );
	}
	else if ( low == "grandom" && idx + 2 < args.size() )
	{
		++idx;
		outBase = std::strtof( args[idx++].c_str(), nullptr );
		// EF2 grandom(mean, sigma) reaches ~2 sigma outside the character torso silhouette.
		outSpread = std::fabs( std::strtof( args[idx++].c_str(), nullptr ) ) * 2.0f;
	}
	else if ( ( low == "range" || low == "randomrange" ) && idx + 2 < args.size() )
	{
		++idx;
		const float a = std::strtof( args[idx++].c_str(), nullptr );
		const float b = std::strtof( args[idx++].c_str(), nullptr );
		outBase = 0.5f * ( a + b );
		outSpread = 0.5f * std::fabs( b - a );
	}
	else if ( low == "crandomrange" && idx + 2 < args.size() )
	{
		++idx;
		const float a = std::strtof( args[idx++].c_str(), nullptr );
		const float b = std::strtof( args[idx++].c_str(), nullptr );
		outSpread = std::max( std::fabs( a ), std::fabs( b ) );
	}
	else
	{
		outBase = std::strtof( args[idx++].c_str(), nullptr );
	}
}

struct ParsedTikiFx
{
	std::string shaderOrModel;
	std::vector<std::string> extraModels;
	float scale = 1.0f;
	float scaleRate = 0.0f;
	float life = 0.25f;
	float spawnRate = 20.0f;
	float beamLength = 1500.0f;
	float spread[2] = { 0.0f, 0.0f };
	float color[3] = { 1.0f, 1.0f, 1.0f };
	float colorMax[3] = { 1.0f, 1.0f, 1.0f };
	float alpha = 1.0f;
	float velocity = 0.0f;
	float randomChance = 1.0f;
	float bounceFactor = 0.0f;
	float inwardSphere = 0.0f;
	float drag = 0.0f;
	int numSegments = 1;
	float minOffset = 0.0f;
	float maxOffset = 0.0f;
	float dlightColor[3] = { 1.0f, 1.0f, 1.0f };
	float dlightRadius = 0.0f;
	float offsetBase[3] = { 0.0f, 0.0f, 0.0f };
	float offsetSpread[3] = { 0.0f, 0.0f, 0.0f };
	float randVel[3] = { 0.0f, 0.0f, 0.0f };
	float accel[3] = { 0.0f, 0.0f, 0.0f };
	float avelocity[3] = { 0.0f, 0.0f, 0.0f };
	int count = 1;
	bool startOff = false;
	bool fade = false;
	bool hasColor = false;
	bool hasColorRange = false;
	bool hasSpawnRate = false;
	bool hasDlight = false;
};

ParsedTikiFx ParseTikiFxBlock( const std::vector<std::string> &args, size_t startIdx )
{
	ParsedTikiFx p;
	size_t i = startIdx;
	while ( i < args.size() )
	{
		if ( IsParenTok( args[i] ) )
		{
			++i;
			continue;
		}
		const std::string key = LowerAscii( args[i++] );
		if ( key == "beamshader" || key == "model" )
		{
			if ( i < args.size() && !IsParenTok( args[i] ) )
			{
				p.shaderOrModel = args[i++];
				// TIKI model blocks can list multiple sprite/model variants (e.g. firewisp-01.spr firewisp-02.spr).
				while ( key == "model" && i < args.size() && !IsParenTok( args[i] ) )
				{
					const std::string cand = LowerAscii( args[i] );
					if ( cand.find( ".spr" ) != std::string::npos ||
						 cand.find( ".tik" ) != std::string::npos ||
						 cand.find( ".dfo" ) != std::string::npos ||
						 cand.find( '/' ) != std::string::npos )
					{
						p.extraModels.push_back( args[i++] );
					}
					else
					{
						break;
					}
				}
			}
		}
		else if ( key == "scale" )
		{
			p.scale = std::max( 0.02f, ParseFloatTok( args, i, p.scale ) );
		}
		else if ( key == "scalerate" )
		{
			p.scaleRate = ParseFloatTok( args, i, 0.0f );
		}
		else if ( key == "life" )
		{
			p.life = std::clamp( ParseFloatTok( args, i, p.life ), 0.04f, 6.0f );
		}
		else if ( key == "spawnrate" )
		{
			p.spawnRate = std::clamp( ParseFloatTok( args, i, p.spawnRate ), 1.0f, 120.0f );
			p.hasSpawnRate = true;
		}
		else if ( key == "tbc_spawnrate" )
		{
			const float rate = ParseFloatTok( args, i, 20.0f );
			ParseFloatTok( args, i, 0.0f );
			ParseFloatTok( args, i, 0.0f );
			ParseFloatTok( args, i, 0.0f );
			if ( !p.hasSpawnRate || rate > p.spawnRate )
			{
				p.spawnRate = std::clamp( rate, 1.0f, 120.0f );
				p.hasSpawnRate = true;
			}
		}
		else if ( key == "beamlength" || key == "tracelength" )
		{
			p.beamLength = std::clamp( ParseFloatTok( args, i, p.beamLength ), 16.0f, 8000.0f );
		}
		else if ( key == "spread" )
		{
			p.spread[0] = ParseFloatTok( args, i, 0.0f );
			p.spread[1] = ParseFloatTok( args, i, 0.0f );
		}
		else if ( key == "count" )
		{
			p.count = std::clamp( (int)ParseFloatTok( args, i, 1.0f ), 1, 24 );
		}
		else if ( key == "alpha" )
		{
			p.alpha = std::clamp( ParseFloatTok( args, i, 1.0f ), 0.0f, 1.0f );
		}
		else if ( key == "color" )
		{
			p.color[0] = std::clamp( ParseFloatTok( args, i, 1.0f ), 0.0f, 1.0f );
			p.color[1] = std::clamp( ParseFloatTok( args, i, 1.0f ), 0.0f, 1.0f );
			p.color[2] = std::clamp( ParseFloatTok( args, i, 1.0f ), 0.0f, 1.0f );
			p.hasColor = true;
		}
		else if ( key == "velocity" )
		{
			p.velocity = ParseFloatTok( args, i, 0.0f );
		}
		else if ( key == "offset" || key == "offsetalongaxis" )
		{
			for ( int a = 0; a < 3; ++a )
				ParseDistTok( args, i, p.offsetBase[a], p.offsetSpread[a] );
		}
		else if ( key == "randvel" || key == "randvelaxis" )
		{
			for ( int a = 0; a < 3; ++a )
			{
				float b = 0.0f, sp = 0.0f;
				ParseDistTok( args, i, b, sp );
				p.randVel[a] = std::max( std::fabs( b ), sp );
			}
		}
		else if ( key == "accel" )
		{
			p.accel[0] = ParseFloatTok( args, i, 0.0f );
			p.accel[1] = ParseFloatTok( args, i, 0.0f );
			p.accel[2] = ParseFloatTok( args, i, 0.0f );
		}
		else if ( key == "avelocity" )
		{
			p.avelocity[0] = ParseFloatTok( args, i, 0.0f );
			p.avelocity[1] = ParseFloatTok( args, i, 0.0f );
			p.avelocity[2] = ParseFloatTok( args, i, 0.0f );
		}
		else if ( key == "angles" || key == "direction" )
		{
			ParseFloatTok( args, i, 0.0f );
			ParseFloatTok( args, i, 0.0f );
			ParseFloatTok( args, i, 0.0f );
		}
		else if ( key == "dofade" )
		{
			p.fade = true;
			ParseFloatTok( args, i, 0.0f );
			ParseFloatTok( args, i, 0.0f );
			ParseFloatTok( args, i, 0.0f );
		}
		else if ( key == "startoff" )
		{
			p.startOff = true;
		}
		else if ( key == "fade" )
		{
			p.fade = true;
		}
		else if ( key == "colorrange" )
		{
			p.color[0] = std::clamp( ParseFloatTok( args, i, 1.0f ), 0.0f, 1.0f );
			p.color[1] = std::clamp( ParseFloatTok( args, i, 1.0f ), 0.0f, 1.0f );
			p.color[2] = std::clamp( ParseFloatTok( args, i, 1.0f ), 0.0f, 1.0f );
			p.colorMax[0] = std::clamp( ParseFloatTok( args, i, p.color[0] ), 0.0f, 1.0f );
			p.colorMax[1] = std::clamp( ParseFloatTok( args, i, p.color[1] ), 0.0f, 1.0f );
			p.colorMax[2] = std::clamp( ParseFloatTok( args, i, p.color[2] ), 0.0f, 1.0f );
			p.hasColor = true;
			p.hasColorRange = true;
		}
		else if ( key == "randomchance" )
		{
			p.randomChance = std::clamp( ParseFloatTok( args, i, 1.0f ), 0.0f, 1.0f );
		}
		else if ( key == "bouncefactor" )
		{
			p.bounceFactor = std::clamp( ParseFloatTok( args, i, 0.0f ), 0.0f, 1.0f );
		}
		else if ( key == "numsegments" )
		{
			p.numSegments = std::clamp( (int)ParseFloatTok( args, i, 1.0f ), 1, 16 );
		}
		else if ( key == "minoffset" )
		{
			p.minOffset = std::fabs( ParseFloatTok( args, i, 0.0f ) );
		}
		else if ( key == "maxoffset" )
		{
			p.maxOffset = std::fabs( ParseFloatTok( args, i, 0.0f ) );
		}
		else if ( key == "dlight" )
		{
			p.dlightColor[0] = std::clamp( ParseFloatTok( args, i, 1.0f ), 0.0f, 1.0f );
			p.dlightColor[1] = std::clamp( ParseFloatTok( args, i, 1.0f ), 0.0f, 1.0f );
			p.dlightColor[2] = std::clamp( ParseFloatTok( args, i, 1.0f ), 0.0f, 1.0f );
			p.dlightRadius = std::clamp( ParseFloatTok( args, i, 128.0f ), 16.0f, 768.0f );
			p.hasDlight = true;
		}
		else if ( key == "inwardsphere" )
		{
			p.inwardSphere = std::fabs( ParseFloatTok( args, i, 32.0f ) );
		}
		else if ( key == "drag" )
		{
			p.drag = std::clamp( ParseFloatTok( args, i, 0.0f ), 0.0f, 20.0f );
		}
		else if ( key == "wavy" )
		{
			const float amp = std::fabs( ParseFloatTok( args, i, 2.0f ) );
			if ( p.numSegments < 4 ) p.numSegments = 6;
			p.maxOffset = std::max( p.maxOffset, amp * 3.0f );
		}
		else if ( key == "setspinrate" )
		{
			p.avelocity[0] = ParseFloatTok( args, i, 0.0f );
			p.avelocity[1] = ParseFloatTok( args, i, 0.0f );
			p.avelocity[2] = ParseFloatTok( args, i, 0.0f );
		}
		else if ( key == "tbc_direction" )
		{
			float b = 0.0f, sp = 0.0f;
			for ( int a = 0; a < 3; ++a ) ParseDistTok( args, i, b, sp );
			ParseFloatTok( args, i, 0.0f );
			ParseFloatTok( args, i, 0.0f );
		}
		else if ( key == "scaledelay" || key == "fadedelay" || key == "scalemax" || key == "scalemin" )
		{
			ParseFloatTok( args, i, 0.0f );
		}
		else if ( key == "particlespin" )
		{
			p.avelocity[2] = ParseFloatTok( args, i, 0.0f );
		}
		else if ( key == "anim" )
		{
			if ( i < args.size() && !IsParenTok( args[i] ) ) ++i;
		}
		else if ( key == "align" || key == "canendearly" || key == "alwayscreate" ||
				  key == "hardlink" || key == "uselasttraceend" || key == "uselasttrace" ||
				  key == "corona" || key == "lensflare" || key == "viewlensflare" ||
				  key == "scaleupdown" || key == "beam_offset_endpoints" ||
				  key == "fullbeamwave" || key == "beampersist" || key == "sun" ||
				  key == "oneframeonly" || key == "sniper" ||
				  key == "fadein" || key == "fadeout" ||
				  key == "collision" || key == "parallel" || key == "alwaysdraw" ||
				  key == "parentangles" || key == "useangles" )
		{
			// Known TIKI VFX modifier flags (consume optional numeric argument for fadein/fadeout).
			if ( ( key == "fadein" || key == "fadeout" ) && i < args.size() && !IsParenTok( args[i] ) &&
				 ( std::isdigit( (unsigned char)args[i][0] ) || args[i][0] == '.' || args[i][0] == '-' ) )
			{
				ParseFloatTok( args, i, 0.0f );
			}
		}
		else if ( ef2_diag::Enabled() && !key.empty() && std::isalpha( (unsigned char)key[0] ) &&
				  key != "randomrange" && key != "crandomrange" && key != "grandom" &&
				  key != "random" && key != "crandom" && key != "range" )
		{
			ef2_diag::Bump( ef2_diag::Get().fxKeywordDropped, key );
		}
	}
	return p;
}

void ResolveTagWorldPose( const dfo_model::ModelDef *md,
						  int anim, int frame, int torsoAnim, int torsoFrame,
						  const vec3_t entOrg, const vec3_t entAxis[3], float entScale,
						  const std::string &tagName,
						  vec3_t outOrg, vec3_t outDir )
{
	VectorCopy( entOrg, outOrg );
	VectorCopy( entAxis[0], outDir );
	if ( !md || tagName.empty() )
		return;
	const int tagIdx = md->TagNumForName( tagName );
	if ( tagIdx < 0 )
	{
		ef2_diag::RecordTagMiss( md->name, tagName.c_str() );
		return;
	}
	const auto tagOr = md->EvaluateTagOrientation(
		anim & kEf2AnimMask, frame & kEf2FrameMask, tagIdx, entScale, nullptr, 0,
		-1, 0, 0.0f, true,
		( torsoAnim & kEf2AnimMask ) > 0, torsoAnim & kEf2AnimMask, torsoFrame & kEf2FrameMask );
	TransformByAxis( tagOr.origin, entOrg, entAxis, 1.0f, outOrg );
	vec3_t tagAxis[3], worldAxis[3];
	for ( int r = 0; r < 3; ++r )
		for ( int c = 0; c < 3; ++c )
			tagAxis[r][c] = tagOr.axis[r][c];
	MulAxis3x3( tagAxis, entAxis, worldAxis );
	VectorCopy( worldAxis[0], outDir );
}

void TraceWorldBeamEnd( ef2_sv::Ef2Server &sv, const vec3_t traceStart, const vec3_t dir, float maxLen,
						int skipEntNum, vec3_t outEnd )
{
	vec3_t ndir;
	VectorCopy( dir, ndir );
	if ( VectorNormalize( ndir ) < 1e-4f )
	{
		ndir[0] = 1.0f; ndir[1] = 0.0f; ndir[2] = 0.0f;
	}
	VectorMA( traceStart, maxLen, ndir, outEnd );
	const float zero[3] = { 0.0f, 0.0f, 0.0f };
	ef2_sv::TraceHit hit;
	sv.World().TraceSubModel( traceStart, zero, zero, outEnd, 0, 1 | ( 1 << 19 ), nullptr, nullptr, hit );
	float bestFrac = hit.fraction;

	// Also clip against closed doors (bmodels) and NPCs/actors so beams stop on targets.
	const float rayDelta[3] = { outEnd[0] - traceStart[0], outEnd[1] - traceStart[1], outEnd[2] - traceStart[2] };
	for ( const auto &e : gEntScratch )
	{
		if ( e.hidden || e.number == skipEntNum || ( e.renderfx & ( kEf2RfSkyOrigin | kEf2RfDontDraw ) ) )
			continue;
		if ( e.bmodel && e.modelPath.size() >= 2 && e.modelPath[0] == '*' )
		{
			const int subIdx = std::atoi( e.modelPath.c_str() + 1 );
			if ( subIdx > 0 )
			{
				ef2_sv::TraceHit bh;
				bh.fraction = bestFrac;
				sv.World().TraceSubModel( traceStart, zero, zero, outEnd, subIdx, 1 | ( 1 << 19 ), e.origin, e.angles, bh );
				if ( bh.fraction < bestFrac )
					bestFrac = bh.fraction;
			}
		}
		else if ( !e.bmodel && e.parent == kEf2EntNone && e.modelIndex > 0 && e.number > 0 )
		{
			if ( const dfo_model::ModelDef *md = sv.Models().GetModel( e.modelIndex ) )
			{
				const float sc = ( e.scale > 0.0f ) ? e.scale : 1.0f;
				float tMin = 0.0f, tMax = bestFrac;
				bool missed = false;
				for ( int a = 0; a < 3; ++a )
				{
					const float bMin = e.origin[a] + md->boundsMin[a] * sc;
					const float bMax = e.origin[a] + md->boundsMax[a] * sc;
					if ( std::fabs( rayDelta[a] ) < 1e-6f )
					{
						if ( traceStart[a] < bMin || traceStart[a] > bMax ) { missed = true; break; }
					}
					else
					{
						const float inv = 1.0f / rayDelta[a];
						float t0 = ( bMin - traceStart[a] ) * inv;
						float t1 = ( bMax - traceStart[a] ) * inv;
						if ( t0 > t1 ) std::swap( t0, t1 );
						tMin = std::max( tMin, t0 );
						tMax = std::min( tMax, t1 );
						if ( tMin > tMax ) { missed = true; break; }
					}
				}
				if ( !missed && tMin > 0.001f && tMin < bestFrac )
					bestFrac = tMin;
			}
		}
	}

	if ( bestFrac < 1.0f )
	{
		for ( int a = 0; a < 3; ++a )
			outEnd[a] = traceStart[a] + bestFrac * rayDelta[a];
	}
}

void SpawnClientBeam( ef2_sv::Ef2Server &sv,
					  const vec3_t muzzleOrg, const vec3_t dir,
					  bool isViewmodel, int skipEntNum, const ParsedTikiFx &p, int64_t nowUs )
{
	if ( gActiveBeams.size() >= 256 )
		return;
	if ( p.randomChance < 1.0f && FxRand01() > p.randomChance )
		return;
	vec3_t endPt;
	if ( isViewmodel )
		TraceWorldBeamEnd( sv, gFrameViewOrg, gFrameViewAxis[0], p.beamLength, 0, endPt );
	else
		TraceWorldBeamEnd( sv, muzzleOrg, dir, p.beamLength, skipEntNum, endPt );

	ClientBeamFx b;
	VectorCopy( muzzleOrg, b.start );
	VectorCopy( endPt, b.end );
	b.shader = ResolveShaderHandle( p.shaderOrModel.empty() ? "phaserbeam01" : p.shaderOrModel );
	if ( b.shader <= 0 )
	{
		if ( ef2_diag::Enabled() && !p.shaderOrModel.empty() )
			ef2_diag::Bump( ef2_diag::Get().fxMissingShaders, p.shaderOrModel );
		b.shader = gWhiteShader;
	}
	if ( ef2_diag::Enabled() ) ef2_diag::Get().fxBeamsSpawned++;
	b.scale = std::clamp( p.scale, 0.35f, 12.0f );
	const float ct = p.hasColorRange ? FxRand01() : 0.0f;
	for ( int c = 0; c < 3; ++c )
		b.color[c] = p.hasColorRange ? ( p.color[c] + ( p.colorMax[c] - p.color[c] ) * ct ) : p.color[c];
	b.alpha = p.alpha;
	b.numSegments = p.numSegments;
	b.minOffset = p.minOffset;
	b.maxOffset = p.maxOffset;
	b.fade = p.fade || p.life <= 0.35f;
	b.startUs = nowUs;
	b.lifeUs = (int64_t)( std::max( 0.06f, p.life ) * 1e6f );
	gActiveBeams.push_back( b );
	if ( p.hasDlight && gActiveLights.size() < 64 )
	{
		ClientLightFx dl;
		VectorCopy( muzzleOrg, dl.origin );
		for ( int c = 0; c < 3; ++c ) dl.color[c] = p.dlightColor[c];
		dl.radius = p.dlightRadius;
		dl.startUs = nowUs;
		dl.lifeUs = b.lifeUs;
		gActiveLights.push_back( dl );
		if ( ef2_diag::Enabled() ) ef2_diag::Get().fxLightsSpawned++;
	}
}

void SpawnClientSprites( const vec3_t org, const vec3_t dir, const ParsedTikiFx &p, int64_t nowUs )
{
	if ( p.shaderOrModel.empty() || gActiveSprites.size() >= 512 )
		return;
	if ( p.randomChance < 1.0f && FxRand01() > p.randomChance )
		return;
	const std::string &chosenAsset = ( !p.extraModels.empty() && FxRand01() >= ( 1.0f / (float)( p.extraModels.size() + 1 ) ) )
		? p.extraModels[(size_t)( FxRand01() * (float)p.extraModels.size() ) % p.extraModels.size()]
		: p.shaderOrModel;
	const std::string low = LowerAscii( chosenAsset );
	const bool isModel = low.size() > 4 && ( low.compare( low.size() - 4, 4, ".tik" ) == 0 ||
											 low.compare( low.size() - 4, 4, ".dfo" ) == 0 );
	const qhandle_t hMod = isModel ? ResolveModelHandle( chosenAsset ) : 0;
	const qhandle_t hSpr = isModel ? 0 : ResolveShaderHandle( chosenAsset );
	if ( hMod <= 0 && hSpr <= 0 )
	{
		if ( ef2_diag::Enabled() )
		{
			if ( isModel ) ef2_diag::Bump( ef2_diag::Get().fxMissingModels, chosenAsset );
			else ef2_diag::Bump( ef2_diag::Get().fxMissingShaders, chosenAsset );
		}
		return;
	}
	if ( ef2_diag::Enabled() )
	{
		if ( isModel ) ef2_diag::Get().fxModelParticlesSpawned += std::min( p.count, 12 );
		else ef2_diag::Get().fxSpritesSpawned += std::min( p.count, 12 );
	}

	const int count = std::min( p.count, 12 );
	for ( int c = 0; c < count && gActiveSprites.size() < 512; ++c )
	{
		ClientSpriteFx sp;
		if ( p.inwardSphere > 0.1f )
		{
			vec3_t sd = { FxCRand(), FxCRand(), FxCRand() };
			if ( VectorNormalize( sd ) < 1e-3f ) { sd[0] = 1.0f; sd[1] = 0.0f; sd[2] = 0.0f; }
			const float spd = ( p.velocity > 1.0f ) ? p.velocity : ( p.inwardSphere / std::max( 0.1f, p.life ) );
			for ( int a = 0; a < 3; ++a )
			{
				sp.origin[a] = org[a] + sd[a] * p.inwardSphere;
				sp.velocity[a] = -sd[a] * spd;
			}
		}
		else
		{
			for ( int a = 0; a < 3; ++a )
				sp.origin[a] = org[a] + p.offsetBase[a] + FxCRand() * p.offsetSpread[a];
			sp.velocity[0] = dir[0] * p.velocity + FxCRand() * std::fabs( p.randVel[0] );
			sp.velocity[1] = dir[1] * p.velocity + FxCRand() * std::fabs( p.randVel[1] );
			sp.velocity[2] = dir[2] * p.velocity + FxCRand() * std::fabs( p.randVel[2] );
		}
		sp.drag = p.drag;
		sp.accel[0] = p.accel[0];
		sp.accel[1] = p.accel[1];
		sp.accel[2] = p.accel[2];
		sp.avelocity[0] = p.avelocity[0];
		sp.avelocity[1] = p.avelocity[1];
		sp.avelocity[2] = p.avelocity[2];
		sp.shader = hSpr;
		sp.model = hMod;
		sp.radius = std::clamp( p.scale * 24.0f, 1.5f, 96.0f );
		sp.scaleRate = p.scaleRate * 24.0f;
		sp.modelScale = std::clamp( p.scale, 0.05f, 12.0f );
		sp.modelScaleRate = p.scaleRate;
		const float ct = p.hasColorRange ? FxRand01() : 0.0f;
		for ( int k = 0; k < 3; ++k )
			sp.color[k] = p.hasColorRange ? ( p.color[k] + ( p.colorMax[k] - p.color[k] ) * ct ) : p.color[k];
		sp.alpha = p.alpha;
		sp.fade = p.fade || true;
		sp.startUs = nowUs;
		sp.lifeUs = (int64_t)( std::max( 0.05f, p.life ) * 1e6f );
		gActiveSprites.push_back( sp );
	}
	if ( p.hasDlight && gActiveLights.size() < 64 )
	{
		ClientLightFx dl;
		VectorCopy( org, dl.origin );
		for ( int k = 0; k < 3; ++k ) dl.color[k] = p.dlightColor[k];
		dl.radius = p.dlightRadius;
		dl.startUs = nowUs;
		dl.lifeUs = (int64_t)( std::max( 0.06f, p.life ) * 1e6f );
		gActiveLights.push_back( dl );
		if ( ef2_diag::Enabled() ) ef2_diag::Get().fxLightsSpawned++;
	}
}

void InitEntityClientState( const dfo_model::ModelDef *md, ClientEntState &st )
{
	st.emitters.clear();
	st.loopSoundPath.clear();
	if ( !md )
		return;
	std::vector<const dfo_model::Command *> initCmds;
	md->CollectInitCommands( true, initCmds );
	auto pushEmitter = [&]( const std::string &tag, const std::string &endTag, const std::string &name, bool isBeam, const ParsedTikiFx &p ) {
		ClientEmitterDef em;
		em.tagName = tag;
		em.endTagName = endTag;
		em.name = LowerAscii( name );
		em.isBeam = isBeam;
		em.enabled = !p.startOff;
		em.shaderOrModel = p.shaderOrModel;
		em.extraModels = p.extraModels;
		em.scale = p.scale;
		em.scaleRate = p.scaleRate;
		em.life = p.life;
		em.spawnRate = p.spawnRate;
		em.beamLength = p.beamLength;
		for ( int a = 0; a < 3; ++a )
		{
			em.color[a] = p.color[a];
			em.colorMax[a] = p.colorMax[a];
			em.offsetBase[a] = p.offsetBase[a];
			em.offsetSpread[a] = p.offsetSpread[a];
			em.randVel[a] = p.randVel[a];
			em.accel[a] = p.accel[a];
			em.avelocity[a] = p.avelocity[a];
		}
		em.hasColorRange = p.hasColorRange;
		em.alpha = p.alpha;
		em.speed = p.velocity;
		em.randomChance = p.randomChance;
		em.inwardSphere = p.inwardSphere;
		em.drag = p.drag;
		em.numSegments = p.numSegments;
		em.minOffset = p.minOffset;
		em.maxOffset = p.maxOffset;
		em.fade = p.fade;
		st.emitters.push_back( std::move( em ) );
		if ( ef2_diag::Enabled() ) ef2_diag::Get().fxEmittersCreated++;
	};
	for ( const dfo_model::Command *cmd : initCmds )
	{
		if ( !cmd || cmd->args.size() < 2 )
			continue;
		const std::string verb = LowerAscii( cmd->args[0] );
		if ( verb == "tagbeamemitter" && cmd->args.size() >= 3 )
		{
			// Two-tag form: tagbeamemitter <startTag> <name> <endTag> ( ... )
			std::string endTag;
			size_t blockStart = 3;
			if ( cmd->args.size() >= 4 && LowerAscii( cmd->args[3] ).rfind( "tag_", 0 ) == 0 )
			{
				endTag = cmd->args[3];
				blockStart = 4;
			}
			pushEmitter( cmd->args[1], endTag, cmd->args[2], true, ParseTikiFxBlock( cmd->args, blockStart ) );
		}
		else if ( verb == "originbeamemitter" && cmd->args.size() >= 2 )
			pushEmitter( "", "", cmd->args[1], true, ParseTikiFxBlock( cmd->args, 2 ) );
		else if ( verb == "tagemitter" && cmd->args.size() >= 3 )
			pushEmitter( cmd->args[1], "", cmd->args[2], false, ParseTikiFxBlock( cmd->args, 3 ) );
		else if ( verb == "originemitter" && cmd->args.size() >= 2 )
			pushEmitter( "", "", cmd->args[1], false, ParseTikiFxBlock( cmd->args, 2 ) );
		else if ( ef2_diag::Enabled() && verb != "cache" && verb != "aliascache" && verb != "sound" &&
				  verb != "loopsound" && verb != "stoploopsound" )
			ef2_diag::Bump( ef2_diag::Get().fxInitDropped, verb );
	}
}

void ExecClientCmdList( ef2_sv::Ef2Server &sv,
						const dfo_model::ModelDef *md,
						ClientEntState &st,
						int entNum,
						bool isViewmodel,
						int anim, int frame, int torsoAnim, int torsoFrame,
						const vec3_t entOrg, const vec3_t entAxis[3], float entScale,
						const std::vector<const dfo_model::Command *> &cmds,
						int64_t nowUs )
{
	for ( const dfo_model::Command *cmd : cmds )
	{
		if ( !cmd || cmd->args.empty() )
			continue;
		const std::string verb = LowerAscii( cmd->args[0] );

		if ( verb == "sound" && cmd->args.size() >= 2 )
		{
			std::string snd = cmd->args[1];
			if ( snd.find( '/' ) == std::string::npos && snd.find( '\\' ) == std::string::npos )
			{
				const char *aliased = md ? md->aliases.FindRandom( snd ) : nullptr;
				if ( !aliased )
					aliased = sv.Models().GlobalAliases().FindRandom( snd );
				if ( aliased && *aliased )
					snd = aliased;
			}
			const sfxHandle_t sfx = ResolveSoundHandle( snd );
			if ( sfx > 0 )
			{
				if ( isViewmodel )
				{
					Trap( CG_S_STARTLOCALSOUND, (intptr_t)sfx, (intptr_t)CHAN_WEAPON );
				}
				else
				{
					vec3_t org = { entOrg[0], entOrg[1], entOrg[2] };
					Trap( CG_S_STARTSOUND, (intptr_t)org, (intptr_t)entNum, (intptr_t)CHAN_AUTO, (intptr_t)sfx );
				}
			}
		}
		else if ( verb == "loopsound" && cmd->args.size() >= 2 )
		{
			st.loopSoundPath = cmd->args[1];
		}
		else if ( verb == "stoploopsound" )
		{
			st.loopSoundPath.clear();
		}
		else if ( verb == "emitteron" && cmd->args.size() >= 2 )
		{
			const std::string target = LowerAscii( cmd->args[1] );
			for ( auto &em : st.emitters )
				if ( em.name == target )
					em.enabled = true;
		}
		else if ( verb == "emitteroff" && cmd->args.size() >= 2 )
		{
			const std::string target = LowerAscii( cmd->args[1] );
			for ( auto &em : st.emitters )
				if ( em.name == target )
					em.enabled = false;
		}
		else if ( verb == "tagbeamspawn" && cmd->args.size() >= 2 )
		{
			vec3_t org, dir;
			ResolveTagWorldPose( md, anim, frame, torsoAnim, torsoFrame, entOrg, entAxis, entScale, cmd->args[1], org, dir );
			const ParsedTikiFx p = ParseTikiFxBlock( cmd->args, 2 );
			SpawnClientBeam( sv, org, dir, isViewmodel, entNum, p, nowUs );
		}
		else if ( verb == "originbeamspawn" )
		{
			const ParsedTikiFx p = ParseTikiFxBlock( cmd->args, 1 );
			SpawnClientBeam( sv, entOrg, entAxis[0], isViewmodel, entNum, p, nowUs );
		}
		else if ( verb == "tagspawn" && cmd->args.size() >= 2 )
		{
			vec3_t org, dir;
			ResolveTagWorldPose( md, anim, frame, torsoAnim, torsoFrame, entOrg, entAxis, entScale, cmd->args[1], org, dir );
			const ParsedTikiFx p = ParseTikiFxBlock( cmd->args, 2 );
			SpawnClientSprites( org, dir, p, nowUs );
		}
		else if ( verb == "originspawn" )
		{
			const ParsedTikiFx p = ParseTikiFxBlock( cmd->args, 1 );
			SpawnClientSprites( entOrg, entAxis[0], p, nowUs );
		}
		else if ( verb == "tagtraceimpactspawn" && cmd->args.size() >= 2 )
		{
			vec3_t org, dir, hitPt;
			ResolveTagWorldPose( md, anim, frame, torsoAnim, torsoFrame, entOrg, entAxis, entScale, cmd->args[1], org, dir );
			const ParsedTikiFx p = ParseTikiFxBlock( cmd->args, 2 );
			vec3_t traceDir;
			VectorCopy( isViewmodel ? gFrameViewAxis[0] : dir, traceDir );
			if ( p.spread[0] > 0.0f || p.spread[1] > 0.0f )
			{
				const float sx = FxCRand() * ( p.spread[0] * 0.001f );
				const float sy = FxCRand() * ( p.spread[1] * 0.001f );
				VectorMA( traceDir, sx, gFrameViewAxis[1], traceDir );
				VectorMA( traceDir, sy, gFrameViewAxis[2], traceDir );
				VectorNormalize( traceDir );
			}
			if ( isViewmodel )
				TraceWorldBeamEnd( sv, gFrameViewOrg, traceDir, p.beamLength, 0, hitPt );
			else
				TraceWorldBeamEnd( sv, org, traceDir, p.beamLength, entNum, hitPt );
			SpawnClientSprites( hitPt, traceDir, p, nowUs );
		}
		else if ( verb == "tagdlight" && cmd->args.size() >= 6 )
		{
			if ( gActiveLights.size() < 64 )
			{
				vec3_t org, dir;
				ResolveTagWorldPose( md, anim, frame, torsoAnim, torsoFrame, entOrg, entAxis, entScale, cmd->args[1], org, dir );
				ClientLightFx l;
				VectorCopy( org, l.origin );
				l.color[0] = std::clamp( std::strtof( cmd->args[2].c_str(), nullptr ), 0.0f, 1.0f );
				l.color[1] = std::clamp( std::strtof( cmd->args[3].c_str(), nullptr ), 0.0f, 1.0f );
				l.color[2] = std::clamp( std::strtof( cmd->args[4].c_str(), nullptr ), 0.0f, 1.0f );
				l.radius = std::clamp( std::strtof( cmd->args[5].c_str(), nullptr ), 32.0f, 768.0f );
				const float lifeSec = ( cmd->args.size() >= 7 ) ? std::clamp( std::strtof( cmd->args[6].c_str(), nullptr ), 0.04f, 2.0f ) : 0.08f;
				l.startUs = nowUs;
				l.lifeUs = (int64_t)( lifeSec * 1e6f );
				gActiveLights.push_back( l );
				if ( ef2_diag::Enabled() ) ef2_diag::Get().fxLightsSpawned++;
			}
		}
		else if ( verb == "footstepsound" || verb == "footstep" )
		{
			const char *aliased = md ? md->aliases.FindRandom( "snd_step_metal" ) : nullptr;
			if ( !aliased ) aliased = sv.Models().GlobalAliases().FindRandom( "snd_step_metal" );
			if ( aliased && *aliased )
			{
				const sfxHandle_t sfx = ResolveSoundHandle( aliased );
				if ( sfx > 0 )
				{
					vec3_t org = { entOrg[0], entOrg[1], entOrg[2] };
					Trap( CG_S_STARTSOUND, (intptr_t)org, (intptr_t)entNum, (intptr_t)CHAN_AUTO, (intptr_t)sfx );
				}
			}
		}
		else if ( verb == "swipeon" || verb == "swipeoff" )
		{
			// Melee trail toggle (handled safely without dropping).
		}
		else if ( ef2_diag::Enabled() && verb != "cache" && verb != "aliascache" )
		{
			ef2_diag::Bump( ef2_diag::Get().fxAnimDropped, verb );
		}
	}
}

void StepEntityClientFx( ef2_sv::Ef2Server &sv,
						 int stateKey,
						 int entNum,
						 bool isViewmodel,
						 int modelIndex,
						 int rawAnim, int frame,
						 int rawTorsoAnim, int torsoFrame,
						 const vec3_t entOrg, const vec3_t entAxis[3], float entScale,
						 float dtSec, int64_t nowUs )
{
	if ( modelIndex <= 0 )
		return;
	const dfo_model::ModelDef *md = sv.Models().GetModel( modelIndex );
	if ( !md )
		return;

	ClientEntState &st = gClientEntStates[stateKey];
	st.lastSeenFrameUs = nowUs;
	if ( st.modelIndex != modelIndex )
	{
		st.modelIndex = modelIndex;
		st.lastAnim = -1;
		st.lastFrame = -1;
		st.lastTorsoAnim = -1;
		st.lastTorsoFrame = -1;
		st.animTimeSec = 0.0f;
		st.torsoTimeSec = 0.0f;
		InitEntityClientState( md, st );
	}

	std::vector<const dfo_model::Command *> cmds;
	auto runAnimTrack = [&]( int curRawAnim, int rawFrame, int &prevAnimKey, int &prevFrame, float &animTimeSec ) -> int {
		const int curAnim = curRawAnim & kEf2AnimMask;
		const int curAnimKey = curRawAnim & ( kEf2AnimMask | kEf2AnimToggleBit );
		const int prevAnim = prevAnimKey & kEf2AnimMask;
		if ( curAnim < 0 || curAnim >= md->NumAnims() )
			return 0;
		sv.EnsureModelAnimLoaded( modelIndex, curAnim );
		const int numFrames = std::max( 1, md->AnimNumFrames( curAnim ) );
		const float frameTime = std::max( 0.01f, md->FrameTime( curAnim, 0 ) );
		const bool explicitFrame = ( rawFrame & kEf2FrameExplicit ) != 0;

		if ( curAnimKey != prevAnimKey )
		{
			if ( prevAnimKey >= 0 && prevAnim >= 0 && prevAnim < md->NumAnims() )
			{
				md->CollectFrameCommands( prevAnim, dfo_model::kFrameExit, true, cmds );
				ExecClientCmdList( sv, md, st, entNum, isViewmodel, prevAnim, prevFrame, rawTorsoAnim, torsoFrame, entOrg, entAxis, entScale, cmds, nowUs );
			}
			animTimeSec = 0.0f;
			const int curFrame = explicitFrame ? std::clamp( rawFrame & kEf2FrameMask, 0, numFrames - 1 ) : 0;
			md->CollectFrameCommands( curAnim, dfo_model::kFrameEntry, true, cmds );
			ExecClientCmdList( sv, md, st, entNum, isViewmodel, curAnim, curFrame, rawTorsoAnim, torsoFrame, entOrg, entAxis, entScale, cmds, nowUs );
			md->CollectFrameCommands( curAnim, curFrame, true, cmds );
			ExecClientCmdList( sv, md, st, entNum, isViewmodel, curAnim, curFrame, rawTorsoAnim, torsoFrame, entOrg, entAxis, entScale, cmds, nowUs );
			prevAnimKey = curAnimKey;
			prevFrame = curFrame;
			return curFrame;
		}
		int curFrame = 0;
		if ( explicitFrame )
		{
			curFrame = std::clamp( rawFrame & kEf2FrameMask, 0, numFrames - 1 );
		}
		else
		{
			animTimeSec += dtSec;
			curFrame = (int)( animTimeSec / frameTime ) % numFrames;
		}
		if ( curFrame != prevFrame )
		{
			const int stepStart = ( curFrame > prevFrame && ( curFrame - prevFrame ) <= 4 ) ? ( prevFrame + 1 ) : curFrame;
			for ( int f = stepStart; f <= curFrame; ++f )
			{
				md->CollectFrameCommands( curAnim, f, true, cmds );
				ExecClientCmdList( sv, md, st, entNum, isViewmodel, curAnim, f, rawTorsoAnim, torsoFrame, entOrg, entAxis, entScale, cmds, nowUs );
			}
			prevFrame = curFrame;
		}
		else
		{
			// Single-frame looping fire animations (e.g. Phaser fire) carry "every" client commands.
			md->CollectFrameCommands( curAnim, dfo_model::kFrameEvery, true, cmds );
			if ( !cmds.empty() )
				ExecClientCmdList( sv, md, st, entNum, isViewmodel, curAnim, curFrame, rawTorsoAnim, torsoFrame, entOrg, entAxis, entScale, cmds, nowUs );
		}
		return curFrame;
	};

	const int resolvedFrame = runAnimTrack( rawAnim, frame, st.lastAnim, st.lastFrame, st.animTimeSec );
	const int resolvedTorsoFrame = ( ( rawTorsoAnim & kEf2AnimMask ) > 0 )
		? runAnimTrack( rawTorsoAnim, torsoFrame, st.lastTorsoAnim, st.lastTorsoFrame, st.torsoTimeSec )
		: 0;

	if ( !st.loopSoundPath.empty() )
	{
		const sfxHandle_t sfx = ResolveSoundHandle( st.loopSoundPath );
		if ( sfx > 0 )
		{
			vec3_t org = { entOrg[0], entOrg[1], entOrg[2] };
			vec3_t vel = { 0, 0, 0 };
			Trap( CG_S_ADDLOOPINGSOUND, (intptr_t)entNum, (intptr_t)org, (intptr_t)vel, (intptr_t)sfx );
		}
	}

	// Render active continuous emitters (phaser beams, weapon charge-ups, projectile trails).
	for ( auto &em : st.emitters )
	{
		if ( !em.enabled )
			continue;
		vec3_t org, dir;
		ResolveTagWorldPose( md, rawAnim, resolvedFrame, rawTorsoAnim, resolvedTorsoFrame, entOrg, entAxis, entScale, em.tagName, org, dir );
		if ( em.isBeam )
		{
			vec3_t endPt;
			if ( !em.endTagName.empty() )
			{
				vec3_t dummyDir;
				ResolveTagWorldPose( md, rawAnim, resolvedFrame, rawTorsoAnim, resolvedTorsoFrame,
									 entOrg, entAxis, entScale, em.endTagName, endPt, dummyDir );
			}
			else if ( isViewmodel )
				TraceWorldBeamEnd( sv, gFrameViewOrg, gFrameViewAxis[0], em.beamLength, 0, endPt );
			else
				TraceWorldBeamEnd( sv, org, dir, em.beamLength, entNum, endPt );
			const qhandle_t hSh = ResolveShaderHandle( em.shaderOrModel.empty() ? "phaserbeam01" : em.shaderOrModel );
			if ( hSh > 0 )
			{
				const float ct = em.hasColorRange ? FxRand01() : 0.0f;
				const float cr = em.hasColorRange ? ( em.color[0] + ( em.colorMax[0] - em.color[0] ) * ct ) : em.color[0];
				const float cg = em.hasColorRange ? ( em.color[1] + ( em.colorMax[1] - em.color[1] ) * ct ) : em.color[1];
				const float cb = em.hasColorRange ? ( em.color[2] + ( em.colorMax[2] - em.color[2] ) * ct ) : em.color[2];
				const byte r = (byte)std::clamp( (int)( cr * 255.0f ), 0, 255 );
				const byte g = (byte)std::clamp( (int)( cg * 255.0f ), 0, 255 );
				const byte b = (byte)std::clamp( (int)( cb * 255.0f ), 0, 255 );
				const byte a = (byte)std::clamp( (int)( em.alpha * 255.0f ), 0, 255 );
				SubmitBeamSegmented( org, endPt, std::clamp( em.scale * 0.5f, 0.75f, 4.5f ), hSh, r, g, b, a,
									 em.numSegments, em.minOffset, em.maxOffset );
			}
		}
		else if ( dtSec > 0.0f && em.spawnRate > 0.0f )
		{
			em.spawnAccum += dtSec * em.spawnRate;
			const int toSpawn = std::min( (int)em.spawnAccum, 6 );
			if ( toSpawn > 0 )
			{
				em.spawnAccum -= (float)toSpawn;
				ParsedTikiFx p;
				p.shaderOrModel = em.shaderOrModel;
				p.extraModels = em.extraModels;
				p.scale = em.scale;
				p.scaleRate = em.scaleRate;
				p.life = em.life;
				for ( int a = 0; a < 3; ++a )
				{
					p.color[a] = em.color[a];
					p.colorMax[a] = em.colorMax[a];
				}
				p.hasColorRange = em.hasColorRange;
				p.randomChance = em.randomChance;
				p.inwardSphere = em.inwardSphere;
				p.drag = em.drag;
				p.alpha = em.alpha;
				p.velocity = em.speed;
				for ( int a = 0; a < 3; ++a )
				{
					p.offsetBase[a] = em.offsetBase[a];
					p.offsetSpread[a] = em.offsetSpread[a];
					p.randVel[a] = ( em.randVel[a] > 0.0f ) ? em.randVel[a] : 8.0f;
					p.accel[a] = em.accel[a];
					p.avelocity[a] = em.avelocity[a];
				}
				p.count = toSpawn;
				p.fade = em.fade;
				SpawnClientSprites( org, dir, p, nowUs );
			}
		}
	}
}

void RenderActiveClientFx( float dtSec, int64_t nowUs )
{
	// Prune stale entity client states.
	for ( auto it = gClientEntStates.begin(); it != gClientEntStates.end(); )
	{
		if ( nowUs - it->second.lastSeenFrameUs > 2000000LL )
			it = gClientEntStates.erase( it );
		else
			++it;
	}

	// Render timed beam FX (compression rifle, I-Mod, phaser bursts, tetryon).
	for ( size_t i = 0; i < gActiveBeams.size(); )
	{
		const auto &b = gActiveBeams[i];
		const int64_t age = nowUs - b.startUs;
		if ( age < 0 || age >= b.lifeUs )
		{
			gActiveBeams[i] = gActiveBeams.back();
			gActiveBeams.pop_back();
			continue;
		}
		const float frac = 1.0f - (float)age / (float)std::max<int64_t>( 1, b.lifeUs );
		const float alpha = b.fade ? ( b.alpha * frac ) : b.alpha;
		const byte r = (byte)std::clamp( (int)( b.color[0] * alpha * 255.0f ), 0, 255 );
		const byte g = (byte)std::clamp( (int)( b.color[1] * alpha * 255.0f ), 0, 255 );
		const byte bl = (byte)std::clamp( (int)( b.color[2] * alpha * 255.0f ), 0, 255 );
		const byte a = (byte)std::clamp( (int)( alpha * 255.0f ), 0, 255 );
		SubmitBeamSegmented( b.start, b.end, std::clamp( b.scale * 0.5f, 0.75f, 5.0f ), b.shader, r, g, bl, a,
							 b.numSegments, b.minOffset, b.maxOffset );
		++i;
	}

	// Render timed sprite/model particle FX (muzzle flashes, sparks, transporter sparkles, impacts).
	for ( size_t i = 0; i < gActiveSprites.size(); )
	{
		auto &sp = gActiveSprites[i];
		const int64_t age = nowUs - sp.startUs;
		if ( age < 0 || age >= sp.lifeUs )
		{
			gActiveSprites[i] = gActiveSprites.back();
			gActiveSprites.pop_back();
			continue;
		}
		if ( dtSec > 0.0f )
		{
			const float damp = ( sp.drag > 0.0f ) ? std::max( 0.0f, 1.0f - sp.drag * dtSec ) : 1.0f;
			for ( int a = 0; a < 3; ++a )
			{
				sp.velocity[a] = ( sp.velocity[a] + sp.accel[a] * dtSec ) * damp;
				sp.origin[a] += sp.velocity[a] * dtSec;
				sp.angles[a] += sp.avelocity[a] * dtSec;
			}
			sp.radius = std::max( 0.5f, sp.radius + sp.scaleRate * dtSec );
			sp.modelScale = std::max( 0.05f, sp.modelScale + sp.modelScaleRate * dtSec );
		}
		const float frac = 1.0f - (float)age / (float)std::max<int64_t>( 1, sp.lifeUs );
		const float alpha = sp.fade ? ( sp.alpha * frac ) : sp.alpha;
		refEntity_t re{};
		if ( sp.model > 0 )
		{
			re.reType = RT_MODEL;
			re.hModel = sp.model;
			VectorCopy( sp.origin, re.origin );
			VectorCopy( sp.origin, re.oldorigin );
			AnglesToAxis( sp.angles, re.axis );
			if ( std::fabs( sp.modelScale - 1.0f ) > 1e-3f )
			{
				VectorScale( re.axis[0], sp.modelScale, re.axis[0] );
				VectorScale( re.axis[1], sp.modelScale, re.axis[1] );
				VectorScale( re.axis[2], sp.modelScale, re.axis[2] );
				re.nonNormalizedAxes = qtrue;
			}
			if ( alpha < 0.99f )
				re.renderfx |= RF_ALPHA_FADE;
			re.renderfx |= RF_NOSHADOW;
		}
		else
		{
			re.reType = RT_SPRITE;
			re.customShader = sp.shader;
			VectorCopy( sp.origin, re.origin );
			re.radius = sp.radius;
		}
		re.shaderRGBA[0] = (byte)std::clamp( (int)( sp.color[0] * alpha * 255.0f ), 0, 255 );
		re.shaderRGBA[1] = (byte)std::clamp( (int)( sp.color[1] * alpha * 255.0f ), 0, 255 );
		re.shaderRGBA[2] = (byte)std::clamp( (int)( sp.color[2] * alpha * 255.0f ), 0, 255 );
		re.shaderRGBA[3] = (byte)std::clamp( (int)( alpha * 255.0f ), 0, 255 );
		Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&re );
		++i;
	}

	// Render timed dynamic muzzle lights.
	for ( size_t i = 0; i < gActiveLights.size(); )
	{
		const auto &l = gActiveLights[i];
		const int64_t age = nowUs - l.startUs;
		if ( age < 0 || age >= l.lifeUs )
		{
			gActiveLights[i] = gActiveLights.back();
			gActiveLights.pop_back();
			continue;
		}
		const float frac = 1.0f - (float)age / (float)std::max<int64_t>( 1, l.lifeUs );
		vec3_t org = { l.origin[0], l.origin[1], l.origin[2] };
		Trap( CG_R_ADDLIGHTTOSCENE, (intptr_t)org, FloatAsInt( l.radius * frac ),
			  FloatAsInt( l.color[0] ), FloatAsInt( l.color[1] ), FloatAsInt( l.color[2] ) );
		++i;
	}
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

void Ef2Cg_Init()
{
	gModelCache.clear();
	gShaderCache.clear();
	gSoundCache.clear();
	gActiveBeams.clear();
	gActiveSprites.clear();
	gActiveLights.clear();
	gClientEntStates.clear();
	gPrevFrameTimeUs = 0;
	Trap( CG_GETGLCONFIG, (intptr_t)&gGlConfig );
	gWhiteShader = (qhandle_t)Trap( CG_R_REGISTERSHADER, (intptr_t)"white" );

	std::string mapName;
	if ( ef2_sv::Ef2Server *sv = ef2_sv::ActiveServer(); sv && sv->IsMapLoaded() )
		mapName = sv->GetStats().mapName;

	if ( !mapName.empty() )
	{
		gLoadedMap = mapName;
		if ( ef2_sv::Ef2Server *sv = ef2_sv::ActiveServer(); sv && sv->IsMapLoaded() )
			LoadEf2Localization( *sv, mapName );
		const std::string worldPath = "level/" + mapName + ".dfw";
		Trap( CG_R_LOADWORLDMAP, (intptr_t)worldPath.c_str() );
	}
	gLastDialogPath.clear();
	gLastObjHint.clear();
	gSubtitleExpireUs = 0;
	gObjToastExpireUs = 0;
	gSubtitleActive = false;
	gActiveLipsync.clear();
	gSoundtrack = Ef2Soundtrack{};
	gPlayingMusicTrack.clear();
	gLastMusicMood = -1;
	gLastFarplaneFog = false;
	gLastFarplaneDist = 0.0f;
	gLastFarplaneColor[0] = gLastFarplaneColor[1] = gLastFarplaneColor[2] = -1.0f;
}

void Ef2Cg_Shutdown()
{
	gModelCache.clear();
	gShaderCache.clear();
	gSoundCache.clear();
	gActiveBeams.clear();
	gActiveSprites.clear();
	gActiveLights.clear();
	gClientEntStates.clear();
	gPrevFrameTimeUs = 0;
	gFrameSkinArena.clear();
	gFrameMorphArena.clear();
	gResolvedParents.clear();
	gDialogText.clear();
	gLocStrings.clear();
	gObjDescriptions.clear();
	gActiveLipsync.clear();
	gSoundtrack = Ef2Soundtrack{};
	gPlayingMusicTrack.clear();
	gLastMusicMood = -1;
	gLastFarplaneFog = false;
	gLastFarplaneDist = 0.0f;
	gLastFarplaneColor[0] = gLastFarplaneColor[1] = gLastFarplaneColor[2] = -1.0f;
	gLoadedMap.clear();
	gLastDialogPath.clear();
	gLastObjHint.clear();
	gSubtitleActive = false;
	gWhiteShader = 0;
}

void Ef2Cg_DrawActiveFrame( int64_t serverTimeUs )
{
	const float dtSec = ( gPrevFrameTimeUs > 0 && serverTimeUs > gPrevFrameTimeUs )
		? std::clamp( (float)( serverTimeUs - gPrevFrameTimeUs ) * 1e-6f, 0.0f, 0.1f )
		: 0.016f;
	gPrevFrameTimeUs = serverTimeUs;
	gCurFrameTimeUs = serverTimeUs;
	Trap( CG_GETGLCONFIG, (intptr_t)&gGlConfig );
	Trap( CG_R_CLEARSCENE );
	Trap( CG_S_CLEARLOOPINGSOUNDS, 1 );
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

	// Apply EF2 world farplane fog (CS_FOGINFO) dynamically via renderer globalFog slot.
	if ( ps.valid )
	{
		const bool fogChanged = ( ps.farplaneFog != gLastFarplaneFog ) ||
			( ps.farplaneFog && ( std::fabs( ps.farplaneDist - gLastFarplaneDist ) > 1.0f ||
								  std::fabs( ps.farplaneColor[0] - gLastFarplaneColor[0] ) > 0.005f ||
								  std::fabs( ps.farplaneColor[1] - gLastFarplaneColor[1] ) > 0.005f ||
								  std::fabs( ps.farplaneColor[2] - gLastFarplaneColor[2] ) > 0.005f ) );
		if ( fogChanged )
		{
			gLastFarplaneFog = ps.farplaneFog;
			gLastFarplaneDist = ps.farplaneDist;
			gLastFarplaneColor[0] = ps.farplaneColor[0];
			gLastFarplaneColor[1] = ps.farplaneColor[1];
			gLastFarplaneColor[2] = ps.farplaneColor[2];
			if ( ps.farplaneFog && ps.farplaneDist > 16.0f )
			{
				char cmd[128];
				std::snprintf( cmd, sizeof( cmd ), "fog %.4f %.4f %.4f %.0f\n",
							   ps.farplaneColor[0], ps.farplaneColor[1], ps.farplaneColor[2], ps.farplaneDist );
				Trap( CG_SENDCONSOLECOMMAND, (intptr_t)cmd );
			}
			else
			{
				Trap( CG_SENDCONSOLECOMMAND, (intptr_t)"fog off\n" );
			}
		}
	}

	// Keep client mouse sensitivity live (and zoom-scaled) so CL_MouseMove never multiplies by 0.
	const float sensScale = std::clamp( fovX / 80.0f, 0.15f, 1.5f );
	Trap( CG_SETUSERCMDVALUE, 0, FloatAsInt( sensScale ), 0, 0 );

	VectorCopy( viewOrg, gLastCamPos );
	VectorCopy( viewAng, gLastCamAng );
	if ( ef2_diag::Enabled() )
	{
		const bool diagCut = ps.valid && ( ps.cinematic || ps.useCamera || ps.letterbox > 0.01f );
		const float zeroBlend[4] = { 0, 0, 0, 0 };
		ef2_diag::RecordCutsceneFrame( diagCut, viewOrg, ps.valid ? ps.blend : zeroBlend );
	}
	VectorCopy( viewOrg, rd.vieworg );
	AnglesToAxis( viewAng, rd.viewaxis );
	VectorCopy( rd.vieworg, gFrameViewOrg );
	AxisCopy( rd.viewaxis, gFrameViewAxis );

	// Hor+ FOV anchored to EF2's 4:3 horizontal baseline so ultrawide (21:9, 32:9)
	// expands horizontally instead of zooming vertically into tunnel vision.
	const float aspect = (float)rd.width / (float)std::max( 1, rd.height );
	constexpr float kPiOver180 = 3.1415926535f / 180.0f;
	constexpr float kBaseAspect = 4.0f / 3.0f;
	const float baseRadX = fovX * kPiOver180;
	const float radY = 2.0f * std::atan( std::tan( baseRadX * 0.5f ) / kBaseAspect );
	const float radX = 2.0f * std::atan( std::tan( radY * 0.5f ) * aspect );
	rd.fov_x = std::clamp( radX / kPiOver180, 20.0f, 150.0f );
	rd.fov_y = std::clamp( radY / kPiOver180, 15.0f, 120.0f );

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
	// does not consume the main scene's entity list. Include 3D skybox entities
	// (e.g. sky_stardome-black.tik, exterior starships) AND their attached children
	// (e.g. fx/fx-sun.tik on tag_sun) anchored around skyOrigin.
	std::unordered_map<int, ResolvedEntXform> skyParents;
	if ( hasSkyPortal )
	{
		std::vector<const ef2_sv::EntitySnapshot *> skyChildren;
		for ( const auto &e : gEntScratch )
		{
			if ( e.hidden || ( e.renderfx & kEf2RfSkyOrigin ) )
				continue;
			if ( e.parent != kEf2EntNone && e.parent >= 0 && e.parent != e.number )
			{
				skyChildren.push_back( &e );
				continue;
			}
			const float dSkySq = DistanceSquared( e.origin, skyOrigin );
			const float dCamSq = DistanceSquared( e.origin, rd.vieworg );
			const std::string lowM = LowerAscii( e.modelPath );
			const bool isSkyModel = ( lowM.find( "stardome" ) != std::string::npos ) ||
									( lowM.find( "sky/" ) != std::string::npos );
			const bool inSkyPvs = ( dSkySq < 4096.0f * 4096.0f && dSkySq < dCamSq ) &&
								  sv->World().BoxInPVS( skyOrigin, e.absmin, e.absmax );
			if ( !isSkyModel && !inSkyPvs )
				continue;

			ResolvedEntXform sx;
			VectorCopy( e.origin, sx.origin );
			AnglesToAxis( e.angles, sx.axis );
			sx.scale = ( e.scale > 0.0f ) ? e.scale : 1.0f;
			sx.modelIndex = e.modelIndex;
			sx.anim = e.anim;
			sx.frame = e.frame;
			sx.torsoAnim = e.torsoAnim;
			sx.torsoFrame = e.torsoFrame;
			sx.valid = true;
			skyParents.emplace( e.number, std::move( sx ) );

			if ( ( e.renderfx & kEf2RfDontDraw ) || e.modelPath.empty() )
				continue;
			const qhandle_t hModel = ResolveModelHandle( e.modelPath );
			if ( hModel <= 0 )
				continue;
			refEntity_t se{};
			se.reType = RT_MODEL;
			se.hModel = hModel;
			VectorCopy( e.origin, se.origin );
			VectorCopy( e.origin, se.oldorigin );
			AnglesToAxis( e.angles, se.axis );
			if ( e.scale > 0.0f && std::fabs( e.scale - 1.0f ) > 1e-4f )
			{
				VectorScale( se.axis[0], e.scale, se.axis[0] );
				VectorScale( se.axis[1], e.scale, se.axis[1] );
				VectorScale( se.axis[2], e.scale, se.axis[2] );
				se.nonNormalizedAxes = qtrue;
			}
			se.skinNum = e.skinNum;
			se.renderfx = RF_NOSHADOW | RF_LIGHTING_ORIGIN;
			VectorCopy( skyOrigin, se.lightingOrigin );
			se.shaderRGBA[0] = se.shaderRGBA[1] = se.shaderRGBA[2] = 255;
			se.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
			Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&se );
		}
		for ( const ef2_sv::EntitySnapshot *ep : skyChildren )
		{
			const auto &e = *ep;
			if ( ( e.renderfx & kEf2RfDontDraw ) || e.modelPath.empty() )
				continue;
			auto pit = skyParents.find( e.parent );
			if ( pit == skyParents.end() || !pit->second.valid )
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
						nullptr, 0, -1, 0, 0.0f, true, false, 0, 0 );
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
			refEntity_t ce{};
			ce.reType = RT_MODEL;
			ce.hModel = hModel;
			VectorCopy( attachOrg, ce.origin );
			VectorCopy( attachOrg, ce.oldorigin );
			AxisCopy( attachAxis, ce.axis );
			if ( e.scale > 0.0f && std::fabs( e.scale - 1.0f ) > 1e-4f )
			{
				VectorScale( ce.axis[0], e.scale, ce.axis[0] );
				VectorScale( ce.axis[1], e.scale, ce.axis[1] );
				VectorScale( ce.axis[2], e.scale, ce.axis[2] );
				ce.nonNormalizedAxes = qtrue;
			}
			ce.skinNum = e.skinNum;
			ce.renderfx = RF_NOSHADOW | RF_LIGHTING_ORIGIN;
			VectorCopy( skyOrigin, ce.lightingOrigin );
			ce.shaderRGBA[0] = ce.shaderRGBA[1] = ce.shaderRGBA[2] = 255;
			ce.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
			Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&ce );
		}
		refdef_t skyRd = rd;
		// RDF_DRAWSKYBOX must be set on the portal pass so tr_shade.cpp draws
		// non-sky geometry inside the 3D skybox (stardome, exterior ships, etc.).
		skyRd.rdflags = rd.rdflags | RDF_SKYBOXPORTAL | RDF_DRAWSKYBOX;
		VectorCopy( skyOrigin, skyRd.vieworg );
		Trap( CG_R_RENDERSCENE, (intptr_t)&skyRd );
		Trap( CG_R_CLEARSCENE );
		rd.rdflags &= ~( RDF_SKYBOXPORTAL | RDF_DRAWSKYBOX );
	}

	// Pass 1: Root entities (world bmodels, characters, props, beams, sprites, lights).
	std::vector<const ef2_sv::EntitySnapshot *> attachedChildren;
	for ( const auto &e : gEntScratch )
	{
		if ( e.hidden || ( e.renderfx & kEf2RfSkyOrigin ) )
			continue;
		if ( !skyParents.empty() &&
			 ( skyParents.find( e.number ) != skyParents.end() ||
			   skyParents.find( e.parent ) != skyParents.end() ) )
			continue;

		if ( e.eType == kEf2EtBeam || e.eType == kEf2EtMultiBeam )
		{
			const float bMin[3] = { std::min( e.origin[0], e.origin2[0] ),
									std::min( e.origin[1], e.origin2[1] ),
									std::min( e.origin[2], e.origin2[2] ) };
			const float bMax[3] = { std::max( e.origin[0], e.origin2[0] ),
									std::max( e.origin[1], e.origin2[1] ),
									std::max( e.origin[2], e.origin2[2] ) };
			if ( !sv->World().BoxInPVS( rd.vieworg, bMin, bMax ) )
				continue;
			SubmitEntityDLight( e );
			SubmitBeamEntity( e );
			continue;
		}

		if ( e.parent != kEf2EntNone && e.parent >= 0 && e.parent != e.number )
		{
			attachedChildren.push_back( &e );
			continue;
		}

		// PVS-cull entities in non-visible rooms so bmodels/doors/props from sealed
		// rooms never bleed through skybox windows (e.g. ef1/borg1 intro, Voyager windows).
		if ( e.number != 0 && !sv->World().BoxInPVS( rd.vieworg, e.absmin, e.absmax ) )
			continue;

		SubmitEntityDLight( e );

		if ( e.eType == kEf2EtSprite )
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
		if ( e.eType == kEf2EtDecal )
			continue;

		ResolvedEntXform xform;
		VectorCopy( e.origin, xform.origin );
		AnglesToAxis( e.angles, xform.axis );
		xform.scale = ( e.scale > 0.0f ) ? e.scale : 1.0f;
		xform.modelIndex = e.modelIndex;
		xform.anim = e.anim;
		xform.frame = e.frame;
		xform.torsoAnim = e.torsoAnim;
		xform.torsoFrame = e.torsoFrame;
		xform.numBoneOverrides = 0;
		for ( int bi = 0; bi < ef2_sv::EntitySnapshot::kMaxBoneControllers; ++bi )
		{
			if ( e.boneTag[bi] >= 0 )
			{
				auto &ov = xform.boneOverrides[xform.numBoneOverrides++];
				ov.boneIndex = e.boneTag[bi];
				for ( int k = 0; k < 4; ++k )
					ov.quat[k] = e.boneQuat[bi][k];
			}
		}
		xform.valid = true;

		const bool skipPlayerBody = ( e.number == 0 && ps.valid && !ps.useCamera );
		refEntity_t ent{};
		ent.reType = RT_MODEL;
		if ( !e.bmodel && e.modelIndex > 0 )
			EvaluateEntityPose( *sv, e, e.modelIndex, ent, &xform.worldBones );

		gResolvedParents.emplace( e.number, std::move( xform ) );

		const bool dontDraw = ( e.renderfx & kEf2RfDontDraw ) != 0;
		if ( !dontDraw && !skipPlayerBody && !e.modelPath.empty() )
		{
			const qhandle_t hModel = ResolveModelHandle( e.modelPath );
			if ( hModel > 0 )
			{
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
				ent.dfoHiddenSurfaceMask = e.hiddenSurfaceMask;
				ent.shaderRGBA[0] = 255;
				ent.shaderRGBA[1] = 255;
				ent.shaderRGBA[2] = 255;
				ent.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
				if ( ( ps.viewModeMask & ~1u ) != 0 && ( e.affectingViewModes & ( ps.viewModeMask & ~1u ) ) != 0 )
				{
					ent.renderfx |= RF_FORCE_SIGHT;
					ent.forceSightColor = 1;
				}
				SubmitEntityWithCustomShader( *sv, e, ent );
			}
		}
		SubmitEntityLoopSound( e, e.origin );
		if ( !e.bmodel && e.modelIndex > 0 )
		{
			vec3_t normAxis[3];
			AnglesToAxis( e.angles, normAxis );
			StepEntityClientFx( *sv, e.number, e.number, false, e.modelIndex,
								e.anim, e.frame, e.torsoAnim, e.torsoFrame,
								e.origin, normAxis, ( e.scale > 0.0f ) ? e.scale : 1.0f, dtSec, serverTimeUs );
		}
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
				vm.dfoHiddenSurfaceMask = e.hiddenSurfaceMask;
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
				SubmitEntityWithCustomShader( *sv, e, vm );
				SubmitEntityLoopSound( e, vm.origin );
				StepEntityClientFx( *sv, -1, 0, true, e.viewmodelIndex,
									e.anim, e.frame, e.torsoAnim, e.torsoFrame,
									vm.origin, vm.axis, 1.0f, dtSec, serverTimeUs );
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
					parent.numBoneOverrides > 0 ? parent.boneOverrides : nullptr, parent.numBoneOverrides,
					-1, 0, 0.0f, true,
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

		const bool dontDrawChild = ( e.renderfx & kEf2RfDontDraw ) != 0;
		if ( !dontDrawChild )
		{
			const qhandle_t hModel = ResolveModelHandle( e.modelPath );
			if ( hModel > 0 )
			{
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
				child.dfoHiddenSurfaceMask = e.hiddenSurfaceMask;
				child.shaderRGBA[0] = child.shaderRGBA[1] = child.shaderRGBA[2] = 255;
				child.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
				SubmitEntityWithCustomShader( *sv, e, child );
			}
		}
		SubmitEntityLoopSound( e, attachOrg );
		if ( !e.bmodel && e.modelIndex > 0 )
		{
			StepEntityClientFx( *sv, e.number, e.number, false, e.modelIndex,
								e.anim, e.frame, e.torsoAnim, e.torsoFrame,
								attachOrg, attachAxis, ( e.scale > 0.0f ) ? e.scale : 1.0f, dtSec, serverTimeUs );
		}
	}

	RenderActiveClientFx( dtSec, serverTimeUs );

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
				gActiveLipsync.erase( sev.entityNum );
			continue;
		}
		const std::string lowSnd = LowerAscii( sev.soundPath );
		const bool isDialogPath = ( lowSnd.find( "dialog/" ) != std::string::npos ) ||
								  ( lowSnd.find( "voice/" ) != std::string::npos ) ||
								  ( lowSnd.find( "vox_" ) != std::string::npos );
		if ( isDialogPath )
		{
			MaybeDispatchSubtitle( sev.soundPath, ps.cinematic || ps.useCamera, serverTimeUs );
			if ( sev.entityNum >= 0 )
				StartEntityLipsync( *sv, sev.entityNum, sev.soundPath, serverTimeUs );
		}
		const sfxHandle_t sfx = ResolveSoundHandle( sev.soundPath );
		if ( sfx <= 0 )
		{
			ef2_diag::RecordMissingSound( sev.soundPath );
			continue;
		}
		if ( ef2_diag::Enabled() ) ef2_diag::Get().soundsPlayed++;
		// Translate EF2 fgame channel enum into DF3 OpenAL channels; keep level-wide /
		// intercom / cutscene dialog on CHAN_VOICE_GLOBAL so voices never attenuate out.
		const bool isVoiceChan = ( sev.channel == 3 || sev.channel == 6 || sev.channel == 7 || isDialogPath );
		const bool isLocalChan = ( sev.channel == 1 || sev.channel == 9 || sev.channel == 10 || sev.channel == 13 );
		const bool isWideVoice = isVoiceChan && ( !sev.hasOrigin || sev.channel == 6 || sev.channel == 7 ||
												  sev.minDist >= 9000.0f || sev.minDist <= 0.0f || inCutscene );
		if ( isWideVoice )
		{
			Trap( CG_S_STARTLOCALSOUND, (intptr_t)sfx, (intptr_t)CHAN_VOICE_GLOBAL );
		}
		else if ( sev.hasOrigin && !isLocalChan )
		{
			const int df3Chan = isVoiceChan ? CHAN_VOICE : CHAN_AUTO;
			vec3_t org = { sev.origin[0], sev.origin[1], sev.origin[2] };
			Trap( CG_S_STARTSOUND, (intptr_t)org, (intptr_t)sev.entityNum, (intptr_t)df3Chan, (intptr_t)sfx );
		}
		else
		{
			const int df3Chan = isVoiceChan ? CHAN_VOICE_GLOBAL : CHAN_LOCAL_SOUND;
			Trap( CG_S_STARTLOCALSOUND, (intptr_t)sfx, (intptr_t)df3Chan );
		}
	}

	if ( ps.valid && !ps.dialogSoundPath.empty() && ps.dialogSoundPath != gLastDialogPath )
	{
		gLastDialogPath = ps.dialogSoundPath;
		MaybeDispatchSubtitle( ps.dialogSoundPath, ps.cinematic || ps.useCamera, serverTimeUs );
		if ( ps.dialogEntNum >= 0 )
			StartEntityLipsync( *sv, ps.dialogEntNum, ps.dialogSoundPath, serverTimeUs );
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
	hud->reserveAmmo = -1;
	hud->altAmmo = -1;

	ef2_sv::Ef2Server *sv = ef2_sv::ActiveServer();
	ef2_sv::PlayerSnapshot ps;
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
		hud->forceSight = ( ( ps.viewModeMask & ~1u ) != 0 ) ? 1 : 0;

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
		if ( ps.bossHealth > 0 )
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
	}
}

void Ef2Cg_FillDatapadState( datapadState_t *dp )
{
	if ( !dp )
		return;
	std::memset( dp, 0, sizeof( *dp ) );
	dp->version = DATAPAD_VERSION;

	ef2_sv::Ef2Server *sv = ef2_sv::ActiveServer();
	if ( !sv || !sv->IsMapLoaded() )
		return;

	ef2_sv::PlayerSnapshot ps;
	if ( sv->GetPlayerSnapshot( ps ) && ps.valid )
	{
		dp->health = ps.health;
		dp->maxHealth = 100;
		dp->armor = ps.armor;
	}

	std::vector<ef2_sv::ObjectiveSnapshot> objs;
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
		Ef2Cg_FillDatapadState( reinterpret_cast<datapadState_t *>( arg0 ) );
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
