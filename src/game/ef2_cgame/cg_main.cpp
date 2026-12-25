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
std::vector<ef2_sv::ObjectiveSnapshot> gObjScratch;
vec3_t gLastCamPos = { 0.0f, 0.0f, 0.0f };
vec3_t gLastCamAng = { 0.0f, 0.0f, 0.0f };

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

// Active per-entity .dfls facial lip-sync playback (SLICE-01).
struct ActiveLipsync
{
	df3::dfls::Track track;
	int64_t startTimeUs = 0;
};
std::unordered_map<int, ActiveLipsync> gActiveLipsync;
int64_t gCurFrameTimeUs = 0;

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
	if ( lsPath.empty() )
		return;
	std::vector<uint8_t> bytes;
	if ( !sv.ReadVfsFile( lsPath, bytes ) || bytes.empty() )
		return;
	df3::dfls::Track trk;
	std::string err;
	if ( !df3::dfls::Decode( bytes.data(), bytes.size(), trk, err ) || trk.cues.empty() )
		return;
	gActiveLipsync[entityNum] = ActiveLipsync{ std::move( trk ), nowUs };
}

void ApplyLipsyncToMorphs( const dfo_model::ModelDef &md, int entityNum,
						   std::vector<float> &weights, bool &anyNonZero )
{
	auto it = gActiveLipsync.find( entityNum );
	if ( it == gActiveLipsync.end() )
		return;
	const float elapsedSec = (float)( gCurFrameTimeUs - it->second.startTimeUs ) * 1e-6f;
	const float durSec = (float)it->second.track.durationMs * 0.001f;
	if ( elapsedSec < 0.0f || ( durSec > 0.0f && elapsedSec > durSec + 0.1f ) )
	{
		gActiveLipsync.erase( it );
		return;
	}
	const df3::dfls::Sample sample = df3::dfls::SampleViseme( it->second.track, elapsedSec );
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
		std::vector<uint8_t> buf;
		if ( sv.ReadVfsFile( stLow, buf ) && !buf.empty() )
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

	const int mood = ( ps.musicMood > 0 ) ? ps.musicMood : ( ps.fallbackMusicMood > 0 ? ps.fallbackMusicMood : 1 );
	if ( mood == gLastMusicMood && !gPlayingMusicTrack.empty() )
		return;
	gLastMusicMood = mood;

	std::string file;
	auto it = gSoundtrack.moodTracks.find( MusicMoodName( mood ) );
	if ( it == gSoundtrack.moodTracks.end() )
		it = gSoundtrack.moodTracks.find( "normal" );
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

void LoadEf2Localization( ef2_sv::Ef2Server &sv, const std::string &mapName )
{
	gDialogText.clear();
	gLocStrings.clear();
	gObjDescriptions.clear();
	std::vector<uint8_t> buf;
	if ( !mapName.empty() )
	{
		if ( sv.ReadVfsFile( "loc/eng/dialog/" + mapName + ".dlg", buf ) )
			ParseDlgBuffer( buf );
	}
	buf.clear();
	if ( sv.ReadVfsFile( "global/objectiveslist.txt", buf ) )
		ParseObjectivesListBuffer( buf );
	static const char *const kLocFiles[] = {
		"loc/eng/stringresource/globalstrings.loc",
		"loc/eng/stringresource/borg.loc",
		"loc/eng/stringresource/ent.loc",
		"loc/eng/stringresource/ent-attack.loc",
		"loc/eng/stringresource/dallas.loc",
		"loc/eng/stringresource/attrexian_station.loc",
		"loc/eng/stringresource/attrexian_colony.loc",
		"loc/eng/stringresource/drull_ruins1.loc",
		"loc/eng/stringresource/drull_ruins2.loc",
		"loc/eng/stringresource/drull_ruins3.loc",
		"loc/eng/stringresource/k7_starbase.loc",
		"loc/eng/stringresource/romulan_installation.loc",
		"loc/eng/stringresource/starfleet_academy.loc",
		"loc/eng/stringresource/training.loc",
		"loc/eng/stringresource/secret.loc",
	};
	for ( const char *f : kLocFiles )
	{
		buf.clear();
		if ( sv.ReadVfsFile( f, buf ) )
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

void SubmitBeamEntity( const ef2_sv::EntitySnapshot &e )
{
	if ( e.alpha <= 0.01f )
		return;
	vec3_t delta;
	VectorSubtract( e.origin2, e.origin, delta );
	if ( VectorLengthSquared( delta ) < 0.25f )
		return;

	refEntity_t beam{};
	beam.reType = RT_BEAM;
	qhandle_t hShader = 0;
	if ( !e.modelPath.empty() )
		hShader = (qhandle_t)Trap( CG_R_REGISTERSHADER, (intptr_t)e.modelPath.c_str() );
	if ( hShader <= 0 )
		return;
	beam.customShader = hShader;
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
	beam.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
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

	// Cinematic letterbox black bars (STAT_LETTERBOX).
	if ( ps.letterbox > 0.01f )
	{
		const float barH = h * std::clamp( ps.letterbox, 0.0f, 0.45f ) * 0.5f;
		float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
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
	gSoundCache.clear();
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
	gCurFrameTimeUs = serverTimeUs;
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
	VectorCopy( viewOrg, rd.vieworg );
	AnglesToAxis( viewAng, rd.viewaxis );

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
			if ( e.alpha <= 0.01f || e.modelPath.empty() )
				continue;
			const qhandle_t hSpr = (qhandle_t)Trap( CG_R_REGISTERSHADER, (intptr_t)e.modelPath.c_str() );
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
		child.dfoHiddenSurfaceMask = e.hiddenSurfaceMask;
		child.shaderRGBA[0] = child.shaderRGBA[1] = child.shaderRGBA[2] = 255;
		child.shaderRGBA[3] = (byte)std::clamp( (int)( e.alpha * 255.0f ), 0, 255 );
		Trap( CG_R_ADDREFENTITYTOSCENE, (intptr_t)&child );
	}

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
		if ( sev.soundPath.find( "dialog/" ) != std::string::npos )
		{
			MaybeDispatchSubtitle( sev.soundPath, ps.cinematic || ps.useCamera, serverTimeUs );
			if ( sev.entityNum >= 0 )
				StartEntityLipsync( *sv, sev.entityNum, sev.soundPath, serverTimeUs );
		}
		const sfxHandle_t sfx = ResolveSoundHandle( sev.soundPath );
		if ( sfx <= 0 )
			continue;
		// Translate EF2 fgame channel enum into DF3 OpenAL channels (keep voice/dialog on CHAN_VOICE).
		const bool isVoiceChan = ( sev.channel == 3 || sev.channel == 6 || sev.channel == 7 ||
								   sev.soundPath.find( "dialog/" ) != std::string::npos ||
								   sev.soundPath.find( "voice/" ) != std::string::npos );
		const bool isLocalChan = ( sev.channel == 1 || sev.channel == 9 || sev.channel == 10 || sev.channel == 13 );
		const int df3Chan = isVoiceChan ? CHAN_VOICE : ( isLocalChan ? CHAN_LOCAL_SOUND : CHAN_AUTO );
		if ( sev.hasOrigin && !isLocalChan )
		{
			vec3_t org = { sev.origin[0], sev.origin[1], sev.origin[2] };
			Trap( CG_S_STARTSOUND, (intptr_t)org, (intptr_t)sev.entityNum, (intptr_t)df3Chan, (intptr_t)sfx );
		}
		else
		{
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
		if ( curCam != gSubtitleInCamera )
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
