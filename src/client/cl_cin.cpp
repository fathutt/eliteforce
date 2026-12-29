/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2005 - 2015, ioquake3 contributors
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
#include "core/cinematic_skip.h"

/*****************************************************************************
 * name:		cl_cin.c
 *
 * desc:		video and cinematic playback
 *
 * $Archive: /MissionPack/src/client/cl_cin.c $
 * $Author: Ttimo $
 * $Revision: 82 $
 * $Modtime: 4/13/01 4:48p $
 * $Date: 4/13/01 4:48p $
 *
 * cl_glconfig.hwtype trtypes 3dfx/ragepro need 256x256
 *
 *****************************************************************************/

#include "client.h"
#include "client/vmachine.h"
#include "engine/api/hud.h"
#include "../core/game_desc.h"
#include "ui/rml/cl_rml.h"
#include <algorithm>
#include <deque>
#include <string>
#include "client_ui.h"	// CHC
#include "audio/snd_local.h"
#include "core/stringed_ingame.h"
#include "asset/video_source.h"
#include "asset/video_source_webm.h"
#include "asset/cin_timeline.h"
#include "asset/space_cin.h"
#include "../core/preload_cache.h"

#define MAX_VIDEO_HANDLES	16

extern void S_CIN_StopSound(sfxHandle_t sfxHandle);

typedef struct {
	char				fileName[MAX_OSPATH];
	int					xpos, ypos, width, height;
	qboolean			looping, holdAtEnd, holdAtStart, dirty, alterGameState, silent, shader;
	e_status			status;
	int64_t				startTime;
	int64_t				lastTime;
	int					playonwalls;
	byte*				buf;
	long				drawX, drawY;
	sfxHandle_t			hSFX;	// 0 = none
	qboolean			decoupledAudio;	// CIN-16: OpenAL stem streams own audio & master clock
	df3::cin::TimelineRunner *timeline;	// CIN-16: timed sound & UI-08 subtitle cues
	df3::video::IFrameSource *source;	// CIN-06/07 WebM/VP9 frame source
	df3::cin::SpaceScene *spaceScene;	// CIN-02: real-time 3D engine space cutscene
	qhandle_t			spaceSkyModel;
	std::vector<qhandle_t> *spaceShotSkyModels;
	std::vector<qhandle_t> *spaceActorModels;
	qhandle_t			spaceBeamShader;
	int64_t				spaceTimeMs;
	int64_t				prevSpaceTimeMs;
	qboolean			spaceVoicePrimed;
	std::string			*spaceCreditSig;
	std::string			*spaceSubText;
	char				spaceNextScene[MAX_QPATH];
	char				spaceScriptPath[MAX_QPATH];
	qhandle_t			spaceSparkShader;
} cin_cache;

static cin_cache		cinTable[MAX_VIDEO_HANDLES];
static int				CL_handle = -1;
static int64_t			CL_iPlaybackStartTime;	// so I can stop users quitting playback <1 second after it starts (usec)
static std::deque<std::string> sOpeningMovieQueue;
static bool sPlayingFromOpeningQueue = false;

// CIN-03: Live Space Cutscene Director state (pause/seek/rate/shot/freecam/dumpkey).
struct SpaceDirectorState {
	bool  paused       = false;
	float rate         = 1.0f;
	bool  freecam      = false;
	float freecamPos[3] = { 0.0f, 0.0f, 0.0f };
	float freecamAxis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	float freecamFov   = 56.0f;
	df3::cin::SpaceCameraEval lastCam{};
	int64_t lastTimeMs = 0;
};
static SpaceDirectorState sSpaceDir;

static int CIN_FindActiveSpaceHandle( void ) {
	if ( CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES && cinTable[CL_handle].spaceScene ) {
		return CL_handle;
	}
	for ( int i = 0; i < MAX_VIDEO_HANDLES; ++i ) {
		if ( cinTable[i].spaceScene && cinTable[i].status != FMV_EOF ) {
			return i;
		}
	}
	return -1;
}

void CL_QueueOpeningMovies( const char *const *movies, int count )
{
	sOpeningMovieQueue.clear();
	if ( !movies || count <= 0 ) {
		return;
	}
	int firstValid = -1;
	for ( int i = 0; i < count; ++i ) {
		if ( !movies[i] || !movies[i][0] ) {
			continue;
		}
		if ( firstValid < 0 ) {
			firstValid = i;
		} else {
			sOpeningMovieQueue.emplace_back( movies[i] );
		}
	}
	if ( firstValid >= 0 ) {
		sPlayingFromOpeningQueue = true;
		Cbuf_AddText( va( "cinematic %s\n", movies[firstValid] ) );
	}
}

// Video audio streams through OpenAL (SND-12 / CIN-16).


void CIN_CloseAllVideos(void) {
	int		i;

	for ( i = 0 ; i < MAX_VIDEO_HANDLES ; i++ ) {
		if (cinTable[i].fileName[0] != 0 ) {
			CIN_StopCinematic(i);
		}
	}
}


static int CIN_HandleForVideo(void) {
	int		i;

	for ( i = 0 ; i < MAX_VIDEO_HANDLES ; i++ ) {
		if ( cinTable[i].fileName[0] == 0 ) {
			return i;
		}
	}
	Com_Error( ERR_DROP, "CIN_HandleForVideo: none free" );
}




// THE CLOCK A CINEMATIC PLAYS BY - DET-03.
static int64_t CIN_Now( void )
{
	return cls.realtime;
}

/******************************************************************************
*
* Function:
*
* Description:
*
******************************************************************************/

static void CIN_TeardownTimelineAndStems( cin_cache &c )
{
	if ( c.decoupledAudio ) {
		S_CinAudioStop();
		c.decoupledAudio = qfalse;
	}
	if ( c.timeline ) {
		if ( c.timeline->HasActiveSubtitle() ) {
			CL_RmlSetSubtitle( "", "", qfalse );
		}
		delete c.timeline;
		c.timeline = nullptr;
	}
}

static bool CIN_LoadTimelineFile( const char *videoPath, const df3MovieDesc_t *movie, df3::cin::Timeline &out )
{
	char candidate[MAX_OSPATH];
	if ( movie && movie->timeline[0] ) {
		Q_strncpyz( candidate, movie->timeline, sizeof( candidate ) );
	} else if ( videoPath && videoPath[0] ) {
		COM_StripExtension( videoPath, candidate, sizeof( candidate ) );
		Q_strcat( candidate, sizeof( candidate ), ".dfscript" );
	} else {
		return false;
	}

	void *rawBuf = nullptr;
	const int len = FS_ReadFile( candidate, &rawBuf );
	if ( len <= 0 || !rawBuf ) {
		return false;
	}

	std::string text( static_cast<const char *>( rawBuf ), static_cast<size_t>( len ) );
	FS_FreeFile( rawBuf );

	std::string err;
	if ( !df3::cin::ParseTimeline( text.c_str(), candidate, out, err ) ) {
		Com_Printf( S_COLOR_YELLOW "CIN-16: bad timeline %s: %s\n", candidate, err.c_str() );
		return false;
	}
	Com_DPrintf( "CIN-16: loaded timeline %s (%zu cue(s))\n", candidate, out.cues.size() );
	return true;
}

static int64_t CIN_ComputeMovieTimeUs( cin_cache &c, int64_t nowUs )
{
	if ( c.decoupledAudio ) {
		const int64_t audioUs = S_CinAudioGetTimeUs();
		if ( audioUs >= 0 ) {
			// Audio is master clock: anchor startTime continuously so if audio
			// finishes before video, wall clock continues without a discontinuity.
			c.startTime = nowUs - audioUs;
			return audioUs;
		}
	}
	return ( nowUs >= c.startTime ) ? ( nowUs - c.startTime ) : 0;
}

static void CIN_AdvanceTimeline( cin_cache &c, int64_t movieTimeUs )
{
	if ( !c.timeline || !c.timeline->HasTimeline() ) {
		return;
	}
	c.timeline->Advance(
		movieTimeUs,
		[&]( const df3::cin::Cue &cue ) {
			if ( c.silent || cue.sound.empty() ) {
				return;
			}
			const int chan = ( cue.channel == df3::cin::CueChannel::Voice )
				? static_cast<int>( CHAN_VOICE_GLOBAL )
				: static_cast<int>( CHAN_AUTO );
			const sfxHandle_t sfx = S_RegisterSound( cue.sound.c_str() );
			if ( sfx ) {
				S_StartLocalSound( sfx, chan );
			}
		},
		[&]( const std::string &speaker, const std::string &text ) {
			if ( text.empty() ) {
				CL_RmlSetSubtitle( "", "", qfalse );
				return;
			}
			if ( Cvar_VariableIntegerValue( "g_subtitles" ) == 0 ) {
				return;
			}
			const char *resolvedText = SE_GetStringOrKey( text.c_str() );
			const char *resolvedSpeaker = speaker.empty() ? "" : SE_GetStringOrKey( speaker.c_str() );
			CL_RmlSetSubtitle( resolvedSpeaker, resolvedText, qtrue );
		} );
}

/*
==================
CIN_StopCinematic
==================
*/

static void CIN_SourceAudioCallback( const int16_t *samples, int numFrames,
	int sampleRate, int channels, void *user )
{
	const cin_cache *cin = static_cast<const cin_cache *>( user );
	if ( cin && cin->silent ) {
		return;
	}
	if ( samples && numFrames > 0 && sampleRate > 0 && channels > 0 ) {
		const float vol = s_volume ? s_volume->value : 1.0f;
		S_RawSamples( numFrames, sampleRate, 2, channels, (const byte *)samples, vol, qfalse );
	}
}

// Resolve video paths to .webm (DF-Shared-AV-Spec). Extensionless names and
// legacy explicit .roq references both normalize to .webm.
static void CIN_ResolveVideoPath( const char *arg, char *out, size_t outSize )
{
	if ( strstr( arg, "/" ) == nullptr && strstr( arg, "\\" ) == nullptr ) {
		Com_sprintf( out, (int)outSize, "video/%s", arg );
	} else {
		Com_sprintf( out, (int)outSize, "%s", arg );
	}

	const char *ext = COM_GetExtension( out );
	if ( !ext || !ext[0] ) {
		COM_DefaultExtension( out, (int)outSize, ".webm" );
		return;
	}
	if ( Q_stricmp( ext, "roq" ) == 0 || Q_stricmp( ext, "bik" ) == 0 ) {
		COM_StripExtension( out, out, (int)outSize );
		COM_DefaultExtension( out, (int)outSize, ".webm" );
	}
}

static bool CIN_HasSpaceScene( const char *arg )
{
	if ( !arg || !arg[0] ) {
		return false;
	}
	char stem[MAX_QPATH];
	const char *base = arg;
	if ( const char *sl = strrchr( base, '/' ) ) base = sl + 1;
	if ( const char *bs = strrchr( base, '\\' ) ) base = bs + 1;
	Q_strncpyz( stem, base, sizeof( stem ) );
	COM_StripExtension( stem, stem, sizeof( stem ) );
	if ( !stem[0] ) {
		return false;
	}
	for ( char *p = stem; *p; ++p ) {
		*p = (char)tolower( (unsigned char)*p );
	}
	char cinPath[MAX_QPATH];
	Com_sprintf( cinPath, sizeof( cinPath ), "cinematics/%s.dfscript", stem );
	return FS_ReadFile( cinPath, nullptr ) > 0;
}

static bool CIN_TryLoadSpaceScene( const char *arg, df3::cin::SpaceScene &outScene, char *outPath = nullptr, size_t outPathSize = 0 )
{
	if ( !arg || !arg[0] ) {
		return false;
	}
	char stem[MAX_QPATH];
	const char *base = arg;
	if ( const char *sl = strrchr( base, '/' ) ) base = sl + 1;
	if ( const char *bs = strrchr( base, '\\' ) ) base = bs + 1;
	Q_strncpyz( stem, base, sizeof( stem ) );
	COM_StripExtension( stem, stem, sizeof( stem ) );
	if ( !stem[0] ) {
		return false;
	}
	for ( char *p = stem; *p; ++p ) {
		*p = (char)tolower( (unsigned char)*p );
	}

	char cinPath[MAX_QPATH];
	Com_sprintf( cinPath, sizeof( cinPath ), "cinematics/%s.dfscript", stem );
	void *buf = nullptr;
	const long len = FS_ReadFile( cinPath, &buf );
	if ( len <= 0 || !buf ) {
		return false;
	}
	std::string text( static_cast<const char *>( buf ), static_cast<size_t>( len ) );
	FS_FreeFile( buf );

	std::string err;
	if ( !df3::cin::ParseSpaceScene( text.c_str(), cinPath, outScene, err ) ) {
		Com_Printf( S_COLOR_YELLOW "CIN-01: failed to parse %s: %s\n", cinPath, err.c_str() );
		return false;
	}
	if ( outPath && outPathSize > 0 ) {
		Q_strncpyz( outPath, cinPath, (int)outPathSize );
	}
	return true;
}

static void CIN_ReloadSpaceAssets( cin_cache &c )
{
	if ( !c.spaceScene ) {
		return;
	}
	c.spaceSkyModel = c.spaceScene->skydome.empty() ? 0 : re.RegisterModel( c.spaceScene->skydome.c_str() );
	if ( c.spaceShotSkyModels ) {
		delete c.spaceShotSkyModels;
		c.spaceShotSkyModels = nullptr;
	}
	if ( !c.spaceScene->shots.empty() ) {
		c.spaceShotSkyModels = new std::vector<qhandle_t>();
		c.spaceShotSkyModels->reserve( c.spaceScene->shots.size() );
		for ( const auto &sh : c.spaceScene->shots ) {
			c.spaceShotSkyModels->push_back( sh.skydome.empty() ? 0 : re.RegisterModel( sh.skydome.c_str() ) );
		}
	}
	if ( c.spaceActorModels ) {
		delete c.spaceActorModels;
		c.spaceActorModels = nullptr;
	}
	c.spaceActorModels = new std::vector<qhandle_t>();
	c.spaceActorModels->reserve( c.spaceScene->actors.size() );
	for ( const auto &a : c.spaceScene->actors ) {
		c.spaceActorModels->push_back( re.RegisterModel( a.model.c_str() ) );
	}
}

static float CIN_ModelBoundingRadius( qhandle_t hModel )
{
	vec3_t mins = { -50.0f, -50.0f, -50.0f };
	vec3_t maxs = { 50.0f, 50.0f, 50.0f };
	if ( hModel ) {
		re.ModelBounds( hModel, mins, maxs );
	}
	float r = 1.0f;
	for ( int i = 0; i < 3; ++i ) {
		const float ext = 0.5f * ( maxs[i] - mins[i] );
		if ( ext > r ) r = ext;
	}
	return r;
}

static void CIN_DrawSpaceScene( const cin_cache &c )
{
	if ( !c.spaceScene ) {
		return;
	}
	const df3::cin::SpaceScene &sc = *c.spaceScene;

	// 1. Evaluate all actors first so cameras, hardpoints, weapons & shield flares share exact transforms.
	const size_t actorCount = c.spaceActorModels
		? std::min( sc.actors.size(), c.spaceActorModels->size() )
		: sc.actors.size();
	std::vector<df3::cin::SpaceActorEval> actorEvals( sc.actors.size() );
	std::vector<float> actorScales( sc.actors.size(), 1.0f );
	struct ActorFrame {
		float axis[3][3];
	};
	std::vector<ActorFrame> actorFrames( sc.actors.size() );
	for ( size_t i = 0; i < sc.actors.size(); ++i ) {
		df3::cin::EvaluateSpaceActor( sc.actors[i], c.spaceTimeMs, actorEvals[i] );
		vec3_t ang = { actorEvals[i].angles[0], actorEvals[i].angles[1], actorEvals[i].angles[2] };
		AnglesToAxis( ang, actorFrames[i].axis );
		if ( c.spaceActorModels && i < actorCount && ( *c.spaceActorModels )[i] ) {
			const qhandle_t hm = ( *c.spaceActorModels )[i];
			actorScales[i] = ( actorEvals[i].scale > 0.0f )
				? actorEvals[i].scale
				: ( actorEvals[i].targetRadius / CIN_ModelBoundingRadius( hm ) );
		}
	}

	// 2. Evaluate camera (with actor tracking/attach/flyby/DoF or director freecam override).
	df3::cin::SpaceCameraEval cam;
	if ( sSpaceDir.freecam ) {
		VectorCopy( sSpaceDir.freecamPos, cam.pos );
		for ( int i = 0; i < 3; ++i ) {
			VectorCopy( sSpaceDir.freecamAxis[i], cam.axis[i] );
		}
		cam.fov = sSpaceDir.freecamFov;
	} else {
		df3::cin::EvaluateSpaceCameraWithActors( sc, c.spaceTimeMs, actorEvals, cam );
	}
	sSpaceDir.lastCam = cam;
	sSpaceDir.lastTimeMs = c.spaceTimeMs;

	re.ClearScene();

	refdef_t fd;
	Com_Memset( &fd, 0, sizeof( fd ) );
	fd.rdflags = RDF_NOWORLDMODEL | ( cam.hardCut ? RDF_CAMERA_CUT : 0 );
	fd.x = 0;
	fd.y = 0;
	fd.width = cls.glconfig.vidWidth;
	fd.height = cls.glconfig.vidHeight;
	constexpr float kTargetAspect = 16.0f / 9.0f;
	const float dispAspect = ( fd.height > 0 ) ? ( (float)fd.width / (float)fd.height ) : kTargetAspect;
	if ( dispAspect > kTargetAspect + 0.01f && fd.height > 0 ) {
		const int targetW = std::clamp( (int)std::lround( (float)fd.height * kTargetAspect ), 1, fd.width );
		fd.x = ( fd.width - targetW ) / 2;
		fd.width = targetW;
	}
	fd.fov_x = cam.fov;
	const float aspect = ( fd.height > 0 ) ? ( (float)fd.width / (float)fd.height ) : kTargetAspect;
	const float tanHalfX = tanf( fd.fov_x * ( (float)M_PI / 360.0f ) );
	fd.fov_y = atanf( tanHalfX / aspect ) * ( 360.0f / (float)M_PI );
	fd.time = (int)c.spaceTimeMs;
	VectorCopy( cam.pos, fd.vieworg );
	for ( int i = 0; i < 3; ++i ) {
		VectorCopy( cam.axis[i], fd.viewaxis[i] );
	}
	if ( cam.dofEnable ) {
		fd.dofEnable     = qtrue;
		fd.dofFocusDist  = cam.dofFocusDist;
		fd.dofFocusRange = 45.0f;
		fd.dofAperture   = cam.dofAperture;
		fd.dofMaxBlur    = 6.5f;
	}

	// CIN-03: 3-point space lighting rig (key starlight + planetary bounce + nebula rim).
	const df3::cin::SpaceLightRig lightRig = df3::cin::EvaluateActiveSpaceLightRig( sc, c.spaceTimeMs );
	if ( lightRig.enabled ) {
		fd.spaceLightEnable = qtrue;
		VectorCopy( lightRig.keyDir, fd.spaceKeyDir );
		VectorCopy( lightRig.keyColor, fd.spaceKeyColor );
		VectorCopy( lightRig.fillColor, fd.spaceFillColor );
		VectorCopy( lightRig.rimColor, fd.spaceRimColor );
	}

	// Helper: resolve named .dfo tag or local hull offset on an actor into world coordinates.
	auto resolveHardpoint = [&]( const std::string &actorId, const std::string &tagName,
								 const float localOff[3], const float fallback[3], float outWorld[3] ) -> int {
		const int idx = df3::cin::FindSpaceActorIndex( sc, actorId );
		if ( idx < 0 || static_cast<size_t>( idx ) >= actorEvals.size() || !actorEvals[static_cast<size_t>( idx )].visible ) {
			VectorCopy( fallback, outWorld );
			return -1;
		}
		const size_t ui = static_cast<size_t>( idx );
		float lp[3] = { localOff[0], localOff[1], localOff[2] };
		if ( !tagName.empty() && c.spaceActorModels && ui < actorCount && ( *c.spaceActorModels )[ui] && re.LerpTag ) {
			orientation_t tag{};
			re.LerpTag( &tag, ( *c.spaceActorModels )[ui], 0, 0, 0.0f, tagName.c_str() );
			const float tagLenSq = tag.origin[0] * tag.origin[0] + tag.origin[1] * tag.origin[1] + tag.origin[2] * tag.origin[2];
			if ( tagLenSq > 1e-4f ) {
				lp[0] = tag.origin[0] * actorScales[ui] + localOff[0];
				lp[1] = tag.origin[1] * actorScales[ui] + localOff[1];
				lp[2] = tag.origin[2] * actorScales[ui] + localOff[2];
			}
		}
		const auto &ax = actorFrames[ui].axis;
		for ( int k = 0; k < 3; ++k ) {
			outWorld[k] = actorEvals[ui].pos[k]
				+ ax[0][k] * lp[0]
				+ ax[1][k] * lp[1]
				+ ax[2][k] * lp[2];
		}
		return idx;
	};

	// Pre-collect localized shield hits (explicit shield_hit_N + auto-triggered torpedo impacts).
	std::vector<df3::cin::SpaceShieldHitEval> activeShieldHits( sc.actors.size() );
	for ( const auto &sh : sc.shieldHits ) {
		const int idx = df3::cin::FindSpaceActorIndex( sc, sh.actor );
		if ( idx < 0 || static_cast<size_t>( idx ) >= activeShieldHits.size() ) continue;
		df3::cin::SpaceShieldHitEval sev;
		df3::cin::EvaluateSpaceShieldHit( sh, c.spaceTimeMs, sev );
		if ( sev.active && sev.intensity > activeShieldHits[static_cast<size_t>( idx )].intensity ) {
			activeShieldHits[static_cast<size_t>( idx )] = sev;
		}
	}

	// Render skydome centered on camera so stars/nebula surround the viewport.
	qhandle_t activeSkyModel = c.spaceSkyModel;
	float activeSkyRadius = sc.skyRadius;
	if ( const df3::cin::SpaceShot *shot = df3::cin::EvaluateSpaceShot( sc, c.spaceTimeMs ) ) {
		const size_t shotIdx = static_cast<size_t>( shot - sc.shots.data() );
		if ( c.spaceShotSkyModels && shotIdx < c.spaceShotSkyModels->size() && ( *c.spaceShotSkyModels )[shotIdx] ) {
			activeSkyModel = ( *c.spaceShotSkyModels )[shotIdx];
		}
		if ( shot->skyRadius > 0.0f ) {
			activeSkyRadius = shot->skyRadius;
		}
	}
	if ( activeSkyModel ) {
		refEntity_t sky;
		Com_Memset( &sky, 0, sizeof( sky ) );
		sky.reType = RT_MODEL;
		sky.hModel = activeSkyModel;
		VectorCopy( cam.pos, sky.origin );
		AxisClear( sky.axis );
		const float skyScale = activeSkyRadius / CIN_ModelBoundingRadius( activeSkyModel );
		VectorScale( sky.axis[0], skyScale, sky.axis[0] );
		VectorScale( sky.axis[1], skyScale, sky.axis[1] );
		VectorScale( sky.axis[2], skyScale, sky.axis[2] );
		sky.nonNormalizedAxes = qtrue;
		sky.renderfx = RF_LIGHTING_ORIGIN | RF_NOSHADOW;
		VectorCopy( cam.pos, sky.lightingOrigin );
		sky.shaderRGBA[0] = sky.shaderRGBA[1] = sky.shaderRGBA[2] = sky.shaderRGBA[3] = 255;
		re.AddRefEntityToScene( &sky );
	}

	// Evaluate torpedoes early so impacting torpedoes drive localized shield flares on target actors.
	struct ResolvedTorpedo {
		const df3::cin::SpaceTorpedo *def;
		df3::cin::SpaceTorpedoEval eval;
		float fromWorld[3];
		float toWorld[3];
	};
	std::vector<ResolvedTorpedo> activeTorps;
	for ( const auto &torp : sc.torpedoes ) {
		float fromW[3], toW[3];
		const float zeroOff[3] = { 0.0f, 0.0f, 0.0f };
		resolveHardpoint( torp.fromActor, torp.fromTag, zeroOff, torp.from, fromW );
		const int tgtIdx = resolveHardpoint( torp.toActor, torp.toTag, zeroOff, torp.to, toW );
		df3::cin::SpaceTorpedoEval tev;
		df3::cin::EvaluateSpaceTorpedo( torp, fromW, toW, c.spaceTimeMs, tev );
		if ( !tev.flying && !tev.impacting ) continue;

		if ( tev.impacting && torp.triggerShieldHit && tgtIdx >= 0 && static_cast<size_t>( tgtIdx ) < activeShieldHits.size() ) {
			const size_t ui = static_cast<size_t>( tgtIdx );
			// Convert incoming impact direction into target actor's local frame.
			vec3_t inDir = { fromW[0] - toW[0], fromW[1] - toW[1], fromW[2] - toW[2] };
			VectorNormalize( inDir );
			df3::cin::SpaceShieldHit synth{};
			synth.actor = torp.toActor;
			synth.atMs = torp.endMs;
			synth.durationMs = std::max<int64_t>( torp.impactDurationMs, 650 );
			for ( int k = 0; k < 3; ++k ) {
				synth.hitLocal[k] = DotProduct( inDir, actorFrames[ui].axis[k] );
				synth.color[k] = torp.shieldColor[k];
			}
			synth.spread = 0.62f;
			df3::cin::SpaceShieldHitEval sev;
			df3::cin::EvaluateSpaceShieldHit( synth, c.spaceTimeMs, sev );
			if ( sev.active && sev.intensity > activeShieldHits[ui].intensity ) {
				activeShieldHits[ui] = sev;
			}
		}
		ResolvedTorpedo rt{};
		rt.def = &torp;
		rt.eval = tev;
		VectorCopy( fromW, rt.fromWorld );
		VectorCopy( toW, rt.toWorld );
		activeTorps.push_back( rt );
	}

	// Render animated 3D ships/stations with localized shield impact flares & spline thrusters.
	if ( c.spaceActorModels ) {
		for ( size_t i = 0; i < actorCount; ++i ) {
			const qhandle_t hModel = ( *c.spaceActorModels )[i];
			if ( !hModel || !actorEvals[i].visible ) continue;
			const auto &ev = actorEvals[i];

			refEntity_t ent;
			Com_Memset( &ent, 0, sizeof( ent ) );
			ent.reType = RT_MODEL;
			ent.hModel = hModel;
			VectorCopy( ev.pos, ent.origin );
			const float scale = actorScales[i];
			VectorScale( actorFrames[i].axis[0], scale, ent.axis[0] );
			VectorScale( actorFrames[i].axis[1], scale, ent.axis[1] );
			VectorScale( actorFrames[i].axis[2], scale, ent.axis[2] );
			ent.nonNormalizedAxes = qtrue;
			ent.renderfx = RF_LIGHTING_ORIGIN | RF_NOSHADOW;
			VectorCopy( ev.pos, ent.lightingOrigin );
			ent.shaderRGBA[0] = ent.shaderRGBA[1] = ent.shaderRGBA[2] = ent.shaderRGBA[3] = 255;

			if ( activeShieldHits[i].active && activeShieldHits[i].intensity > 0.01f ) {
				const auto &sh = activeShieldHits[i];
				ent.overlayMode = DF3_OVERLAY_SHIELD_HIT;
				ent.overlayIntensity = (byte)std::clamp( (int)( sh.intensity * 255.0f ), 1, 255 );
				ent.overlayRGBA[0] = (byte)std::clamp( (int)( sh.color[0] * 255.0f ), 0, 255 );
				ent.overlayRGBA[1] = (byte)std::clamp( (int)( sh.color[1] * 255.0f ), 0, 255 );
				ent.overlayRGBA[2] = (byte)std::clamp( (int)( sh.color[2] * 255.0f ), 0, 255 );
				ent.overlayRGBA[3] = 255;
				VectorCopy( sh.hitDirLocal, ent.overlayHitDir );
				ent.overlayHitSpread = sh.spread;
				ent.shaderTime = sh.phase;
			}
			re.AddRefEntityToScene( &ent );

			// CIN-03: Couple spline throttle to aft procedural 3D ion thruster plume.
			if ( sc.actors[i].thrusters ) {
				refEntity_t thr;
				Com_Memset( &thr, 0, sizeof( thr ) );
				thr.reType = RT_THRUSTER;
				const float shipRad = std::max( 16.0f, ev.targetRadius );
				VectorMA( ev.pos, -shipRad * 0.72f, actorFrames[i].axis[0], thr.origin );
				VectorNegate( actorFrames[i].axis[0], thr.axis[0] );
				VectorCopy( actorFrames[i].axis[1], thr.axis[1] );
				VectorCopy( actorFrames[i].axis[2], thr.axis[2] );
				thr.radius = shipRad * 0.14f;
				thr.oldorigin[0] = thr.radius * 1.15f;
				thr.oldorigin[1] = thr.radius * 0.75f;
				thr.oldorigin[2] = 0.25f;
				thr.saberLength = shipRad * ( 0.48f + 0.35f * ev.throttle );
				thr.skinNum = sc.actors[i].thrusterStyle;
				thr.shaderTexCoord[0] = std::clamp( ev.throttle, 0.2f, 1.8f );
				thr.shaderTexCoord[1] = 1.0f;
				thr.shaderTime = static_cast<float>( i + 1 ) * 1.37f;
				re.AddRefEntityToScene( &thr );
			}
		}
	}

	// Dynamic starlight, engine glow, and weapon/explosion flashes.
	for ( const auto &l : sc.lights ) {
		if ( c.spaceTimeMs < l.startMs || c.spaceTimeMs > l.endMs ) continue;
		const float span = (float)std::max<int64_t>( 1, l.endMs - l.startMs );
		const float t = (float)( c.spaceTimeMs - l.startMs ) / span;
		vec3_t pos = {
			l.pos0[0] + ( l.pos1[0] - l.pos0[0] ) * t,
			l.pos0[1] + ( l.pos1[1] - l.pos0[1] ) * t,
			l.pos0[2] + ( l.pos1[2] - l.pos0[2] ) * t
		};
		float intensity = l.intensity;
		if ( l.pulseHz > 0.0f ) {
			intensity *= 0.65f + 0.35f * sinf( (float)c.spaceTimeMs * 0.001f * l.pulseHz * 6.2831853f );
		}
		re.AddLightToScene( pos, intensity, l.color[0], l.color[1], l.color[2] );
	}

	// CIN-03: Sweeping GPU-instanced EnergyBeam weapons (phasers, disruptors, tractor/cutting beams).
	for ( const auto &b : sc.beams ) {
		if ( c.spaceTimeMs < b.startMs || c.spaceTimeMs > b.endMs ) continue;
		const float span = (float)std::max<int64_t>( 1, b.endMs - b.startMs );
		const float u = std::clamp( (float)( c.spaceTimeMs - b.startMs ) / span, 0.0f, 1.0f );

		float toOff[3] = { b.toOffset[0], b.toOffset[1], b.toOffset[2] };
		if ( b.hasSweep ) {
			for ( int k = 0; k < 3; ++k ) {
				toOff[k] = b.toOffset[k] + ( b.toOffset1[k] - b.toOffset[k] ) * u;
			}
		}
		float fromW[3], toW[3];
		resolveHardpoint( b.fromActor, b.fromTag, b.fromOffset, b.from, fromW );
		resolveHardpoint( b.toActor, b.toTag, toOff, b.to, toW );

		const float pulse = 0.88f + 0.12f * sinf( (float)c.spaceTimeMs * 0.022f );
		if ( re.AddFxInstances && c.spaceBeamShader ) {
			refFxInstance_t inst{};
			inst.posRadius[0] = fromW[0];
			inst.posRadius[1] = fromW[1];
			inst.posRadius[2] = fromW[2];
			inst.posRadius[3] = std::max( 1.2f, b.radius * pulse );
			inst.axisOrEnd[0] = toW[0];
			inst.axisOrEnd[1] = toW[1];
			inst.axisOrEnd[2] = toW[2];
			inst.axisOrEnd[3] = static_cast<float>( RFX_MODE_ENERGY_BEAM );
			inst.color[0]     = std::clamp( b.color[0], 0.0f, 1.0f );
			inst.color[1]     = std::clamp( b.color[1], 0.0f, 1.0f );
			inst.color[2]     = std::clamp( b.color[2], 0.0f, 1.0f );
			inst.color[3]     = 0.96f;
			inst.fxParams[0]  = ( b.style == 2 ) ? 4.2f : 6.8f;  // scroll rate
			inst.fxParams[1]  = ( b.style == 1 ) ? 10.5f : 6.0f; // pulse freq
			inst.fxParams[2]  = 1.40f;                           // HDR core boost
			inst.fxParams[3]  = ( b.style == 2 ) ? 0.35f : 0.04f; // electrical arc chaos
			re.AddFxInstances( c.spaceBeamShader, &inst, 1, RFX_FLAG_BLEND_ADDITIVE );
		}

		// Sliding impact + midpoint dlight so beam illuminates ship hulls dynamically.
		vec3_t hitLight = {
			fromW[0] * 0.25f + toW[0] * 0.75f,
			fromW[1] * 0.25f + toW[1] * 0.75f,
			fromW[2] * 0.25f + toW[2] * 0.75f
		};
		re.AddLightToScene( hitLight, 380.0f * pulse, b.color[0], b.color[1], b.color[2] );
	}

	// CIN-03: Curved homing photon/quantum torpedoes + impact plasma burst.
	for ( const auto &rt : activeTorps ) {
		const auto &torp = *rt.def;
		const auto &tev = rt.eval;
		if ( tev.flying ) {
			if ( re.AddFxInstances && c.spaceBeamShader ) {
				refFxInstance_t tail{};
				tail.posRadius[0] = tev.prevPos[0];
				tail.posRadius[1] = tev.prevPos[1];
				tail.posRadius[2] = tev.prevPos[2];
				tail.posRadius[3] = std::max( 1.5f, torp.radius * 0.75f );
				tail.axisOrEnd[0] = tev.pos[0];
				tail.axisOrEnd[1] = tev.pos[1];
				tail.axisOrEnd[2] = tev.pos[2];
				tail.axisOrEnd[3] = static_cast<float>( RFX_MODE_ENERGY_BEAM );
				tail.color[0] = torp.color[0];
				tail.color[1] = torp.color[1];
				tail.color[2] = torp.color[2];
				tail.color[3] = 0.92f;
				tail.fxParams[0] = 8.0f;
				tail.fxParams[1] = 12.0f;
				tail.fxParams[2] = 1.65f;
				tail.fxParams[3] = 0.0f;
				re.AddFxInstances( c.spaceBeamShader, &tail, 1, RFX_FLAG_BLEND_ADDITIVE );
			}
			refEntity_t core{};
			core.reType = RT_SPRITE;
			core.customShader = c.spaceSparkShader ? c.spaceSparkShader : c.spaceBeamShader;
			VectorCopy( tev.pos, core.origin );
			core.radius = torp.radius * 1.45f;
			core.shaderRGBA[0] = (byte)std::clamp( (int)( ( torp.color[0] * 0.65f + 0.35f ) * 255.0f ), 0, 255 );
			core.shaderRGBA[1] = (byte)std::clamp( (int)( ( torp.color[1] * 0.65f + 0.35f ) * 255.0f ), 0, 255 );
			core.shaderRGBA[2] = (byte)std::clamp( (int)( ( torp.color[2] * 0.65f + 0.35f ) * 255.0f ), 0, 255 );
			core.shaderRGBA[3] = 255;
			re.AddRefEntityToScene( &core );
			re.AddLightToScene( tev.pos, 260.0f, torp.color[0], torp.color[1], torp.color[2] );
		} else if ( tev.impacting ) {
			const float inv = 1.0f - tev.impactFrac;
			const float flashRad = torp.impactRadius * ( 0.35f + 1.15f * tev.impactFrac );
			refEntity_t flash{};
			flash.reType = RT_SPRITE;
			flash.customShader = c.spaceSparkShader ? c.spaceSparkShader : c.spaceBeamShader;
			VectorCopy( tev.pos, flash.origin );
			flash.radius = flashRad;
			flash.shaderRGBA[0] = (byte)std::clamp( (int)( torp.color[0] * 255.0f ), 0, 255 );
			flash.shaderRGBA[1] = (byte)std::clamp( (int)( torp.color[1] * 255.0f ), 0, 255 );
			flash.shaderRGBA[2] = (byte)std::clamp( (int)( torp.color[2] * 255.0f ), 0, 255 );
			flash.shaderRGBA[3] = (byte)std::clamp( (int)( inv * inv * 255.0f ), 0, 255 );
			re.AddRefEntityToScene( &flash );
			re.AddLightToScene( tev.pos, 480.0f * inv, torp.color[0], torp.color[1], torp.color[2] );
		}
	}

	re.RenderScene( &fd );

	if ( dispAspect > kTargetAspect + 0.01f ) {
		const float fullW = (float)SCREEN_HEIGHT * dispAspect;
		const float x0 = 320.0f - fullW * 0.5f;
		const float targetVirtW = (float)SCREEN_HEIGHT * kTargetAspect;
		const float leftEdge = 320.0f - targetVirtW * 0.5f;
		const float rightEdge = 320.0f + targetVirtW * 0.5f;
		const float leftW = leftEdge - x0;
		const float rightW = ( x0 + fullW ) - rightEdge;
		const vec4_t black = { 0.0f, 0.0f, 0.0f, 1.0f };
		if ( leftW > 0.5f )
			SCR_FillRect( x0, 0.0f, leftW, (float)SCREEN_HEIGHT, black );
		if ( rightW > 0.5f )
			SCR_FillRect( rightEdge, 0.0f, rightW, (float)SCREEN_HEIGHT, black );
	}
}

static void CIN_AdvanceSpaceSceneCues( cin_cache &c )
{
	if ( !c.spaceScene ) {
		return;
	}
	const df3::cin::SpaceScene &sc = *c.spaceScene;

	if ( !c.silent && !sc.voiceCues.empty() ) {
		std::vector<const df3::cin::SpaceVoiceCue *> fired;
		const int64_t prevMs = c.spaceVoicePrimed ? c.prevSpaceTimeMs : 0;
		df3::cin::CollectTriggeredVoiceCues( sc, prevMs, c.spaceTimeMs, fired );
		for ( const df3::cin::SpaceVoiceCue *cue : fired ) {
			const sfxHandle_t sfx = S_RegisterSound( cue->audio.c_str() );
			if ( sfx ) {
				S_StartLocalSound( sfx, CHAN_VOICE_GLOBAL );
			}
		}
	}
	c.spaceVoicePrimed = qtrue;
	c.prevSpaceTimeMs = c.spaceTimeMs;

	// Timed voice subtitles or shot captions.
	if ( !c.spaceSubText ) {
		c.spaceSubText = new std::string();
	}
	std::string nextSpeaker;
	std::string nextSub;
	if ( Cvar_VariableIntegerValue( "g_subtitles" ) != 0 ) {
		if ( const df3::cin::SpaceVoiceCue *sub = df3::cin::EvaluateActiveSubtitleCue( sc, c.spaceTimeMs ) ) {
			nextSpeaker = sub->speaker;
			nextSub = sub->text;
		} else if ( const df3::cin::SpaceShot *shot = df3::cin::EvaluateSpaceShot( sc, c.spaceTimeMs ) ) {
			if ( !shot->caption.empty() ) {
				nextSub = shot->caption;
			}
		}
	}
	const std::string subKey = nextSpeaker + "|" + nextSub;
	if ( subKey != *c.spaceSubText ) {
		*c.spaceSubText = subKey;
		if ( nextSub.empty() ) {
			CL_RmlSetSubtitle( "", "", qfalse );
		} else {
			const char *resolvedText = SE_GetStringOrKey( nextSub.c_str() );
			const char *resolvedSpk = nextSpeaker.empty() ? "" : SE_GetStringOrKey( nextSpeaker.c_str() );
			CL_RmlSetSubtitle( resolvedSpk, resolvedText, qtrue );
		}
	}

	// Timed vector credit cards (driven into RmlUi credits.rml overlay with smooth opacity).
	if ( !sc.credits.empty() ) {
		if ( !c.spaceCreditSig ) {
			c.spaceCreditSig = new std::string();
		}
		std::vector<df3::cin::SpaceCreditEval> evalCredits;
		df3::cin::EvaluateSpaceCredits( sc, c.spaceTimeMs, evalCredits );
		if ( evalCredits.empty() || !evalCredits.front().card ) {
			if ( !c.spaceCreditSig->empty() ) {
				c.spaceCreditSig->clear();
				CL_RmlCrawlStop();
			}
		} else {
			const df3::cin::SpaceCreditCard *card = evalCredits.front().card;
			*c.spaceCreditSig = card->title;
			CL_RmlSetCreditsCard( card->role.c_str(), card->title.c_str(),
				card->subtitle.c_str(), card->style.c_str(),
				card->align.c_str(), evalCredits.front().opacity );
		}
	}
}

static void CIN_ShutdownSource( int handle )
{
	if ( handle < 0 || handle >= MAX_VIDEO_HANDLES ) {
		return;
	}
	cin_cache &c = cinTable[handle];
	const bool hadSpaceScene = ( c.spaceScene != nullptr );
	char chainedNext[MAX_QPATH];
	Q_strncpyz( chainedNext, c.spaceNextScene, sizeof( chainedNext ) );
	c.spaceNextScene[0] = 0;

	delete c.source;
	c.source = nullptr;
	delete c.spaceScene;
	c.spaceScene = nullptr;
	delete c.spaceShotSkyModels;
	c.spaceShotSkyModels = nullptr;
	delete c.spaceActorModels;
	c.spaceActorModels = nullptr;
	delete c.spaceCreditSig;
	c.spaceCreditSig = nullptr;
	delete c.spaceSubText;
	c.spaceSubText = nullptr;
	c.spaceSkyModel = 0;
	c.spaceBeamShader = 0;
	c.spaceVoicePrimed = qfalse;
	c.prevSpaceTimeMs = 0;
	c.buf = nullptr;
	if ( hadSpaceScene ) {
		CL_RmlCrawlStop();
		CL_RmlSetSubtitle( "", "", qfalse );
	}
	if ( c.hSFX ) {
		S_CIN_StopSound( c.hSFX );
		c.hSFX = 0;
	}
	CIN_TeardownTimelineAndStems( c );
	c.status = FMV_EOF;
	if ( c.alterGameState ) {
		cls.state = CA_DISCONNECTED;
		Cvar_Set( "cl_rmlMenu", "" );
		if ( sPlayingFromOpeningQueue && !sOpeningMovieQueue.empty() ) {
			std::string next = std::move( sOpeningMovieQueue.front() );
			sOpeningMovieQueue.pop_front();
			Cbuf_ExecuteText( EXEC_INSERT, va( "cinematic %s\n", next.c_str() ) );
		} else if ( chainedNext[0] ) {
			sPlayingFromOpeningQueue = false;
			sOpeningMovieQueue.clear();
			Cbuf_ExecuteText( EXEC_INSERT, va( "cinematic %s\n", chainedNext ) );
		} else {
			sPlayingFromOpeningQueue = false;
			sOpeningMovieQueue.clear();
			const char *s = Cvar_VariableString( "nextmap" );
			if ( s[0] ) {
				Cbuf_ExecuteText( EXEC_INSERT, va( "%s\n", s ) );
				Cvar_Set( "nextmap", "" );
			}
		}
		CL_handle = -1;
	}
	c.fileName[0] = 0;
}

e_status CIN_StopCinematic( int handle )
{
	if ( handle < 0 || handle >= MAX_VIDEO_HANDLES || cinTable[handle].status == FMV_EOF ) {
		return FMV_EOF;
	}

	Com_DPrintf( "trFMV::stop(), closing %s\n", cinTable[handle].fileName );

	if ( cinTable[handle].alterGameState && cls.state != CA_CINEMATIC ) {
		return cinTable[handle].status;
	}
	cinTable[handle].spaceNextScene[0] = 0;
	CIN_ShutdownSource( handle );
	return FMV_EOF;
}

/*
==================
CIN_RunCinematic

Fetch and decompress the pending frame
==================
*/
e_status CIN_RunCinematic( int handle )
{
	if ( handle < 0 || handle >= MAX_VIDEO_HANDLES || cinTable[handle].status == FMV_EOF ) {
		return FMV_EOF;
	}

	cin_cache &c = cinTable[handle];
	if ( !c.source && !c.spaceScene ) {
		return FMV_EOF;
	}
	if ( c.playonwalls < -1 ) {
		return c.status;
	}
	if ( c.alterGameState && cls.state != CA_CINEMATIC ) {
		return c.status;
	}
	if ( c.status == FMV_IDLE ) {
		return c.status;
	}

	const int64_t thisTime = CIN_Now();
	const int64_t dtUs = std::clamp<int64_t>( thisTime - c.lastTime, 0, 100LL * DF3_USEC_PER_MSEC );
	if ( c.shader && std::llabs( thisTime - c.lastTime ) > 100LL * DF3_USEC_PER_MSEC ) {
		c.startTime += thisTime - c.lastTime;
	}
	c.lastTime = thisTime;

	const int64_t movieTimeUs = CIN_ComputeMovieTimeUs( c, thisTime );
	if ( c.spaceScene ) {
		if ( sSpaceDir.paused ) {
			// Freeze director playback clock while still rendering current frame live.
			c.startTime += dtUs;
		} else if ( std::fabs( sSpaceDir.rate - 1.0f ) > 1e-3f ) {
			const int64_t scaledMs = static_cast<int64_t>( std::llround( (double)dtUs * (double)sSpaceDir.rate / (double)DF3_USEC_PER_MSEC ) );
			c.spaceTimeMs = std::clamp<int64_t>( c.spaceTimeMs + scaledMs, 0, c.spaceScene->durationMs );
			c.startTime = thisTime - c.spaceTimeMs * DF3_USEC_PER_MSEC;
		} else {
			c.spaceTimeMs = movieTimeUs / DF3_USEC_PER_MSEC;
		}
		CIN_AdvanceTimeline( c, c.spaceTimeMs * DF3_USEC_PER_MSEC );
		CIN_AdvanceSpaceSceneCues( c );
		if ( !sSpaceDir.paused && c.spaceTimeMs >= c.spaceScene->durationMs ) {
			if ( c.holdAtEnd ) {
				c.spaceTimeMs = c.spaceScene->durationMs;
				c.status = FMV_IDLE;
			} else if ( c.looping ) {
				c.startTime = thisTime;
				c.spaceTimeMs = 0;
				c.prevSpaceTimeMs = 0;
				c.spaceVoicePrimed = qfalse;
				c.status = FMV_PLAY;
			} else {
				CIN_ShutdownSource( handle );
				return FMV_EOF;
			}
		}
		return c.status;
	}
	bool updated = false;
	const df3::video::StepResult st = c.source->Step(
		movieTimeUs,
		( c.silent || c.decoupledAudio ) ? nullptr : CIN_SourceAudioCallback,
		&c,
		&updated );

	CIN_AdvanceTimeline( c, movieTimeUs );

	if ( updated ) {
		df3::video::Frame frame = {};
		if ( c.source->GetCurrentFrame( &frame ) && frame.rgba ) {
			c.buf = const_cast<byte *>( frame.rgba );
			c.drawX = (long)frame.width;
			c.drawY = (long)frame.height;
			c.dirty = qtrue;
		}
		if ( c.holdAtStart && c.buf != nullptr ) {
			c.status = FMV_IDLE;
			return c.status;
		}
	}

	if ( st == df3::video::StepResult::End ) {
		if ( c.holdAtEnd ) {
			c.status = FMV_IDLE;
		} else if ( c.looping && c.source->Reset() ) {
			c.startTime = thisTime;
			if ( c.timeline ) {
				if ( c.timeline->HasActiveSubtitle() ) {
					CL_RmlSetSubtitle( "", "", qfalse );
				}
				c.timeline->Reset();
			}
			c.status = FMV_PLAY;
		} else {
			CIN_ShutdownSource( handle );
			return FMV_EOF;
		}
	} else if ( st == df3::video::StepResult::Error ) {
		Com_Printf( S_COLOR_YELLOW "trFMV: frame source error on %s\n", c.fileName );
		CIN_ShutdownSource( handle );
		return FMV_EOF;
	}

	return c.status;
}

static int CIN_PlayCinematicEx( const char *arg, int x, int y, int w, int h,
	int systemBits, const char *psAudioFile, const df3MovieDesc_t *movieDesc )
{
	char name[MAX_OSPATH];
	CIN_ResolveVideoPath( arg, name, sizeof( name ) );

	if ( !( systemBits & CIN_system ) ) {
		for ( int i = 0; i < MAX_VIDEO_HANDLES; i++ ) {
			if ( !strcmp( cinTable[i].fileName, name ) ) {
				return i;
			}
		}
	}

	Com_DPrintf( "CIN_PlayCinematic( %s )\n", arg );

	const int handle = CIN_HandleForVideo();
	cin_cache &c = cinTable[handle];
	Com_Memset( &c, 0, sizeof( c ) );
	Q_strncpyz( c.fileName, name, sizeof( c.fileName ) );

	// CIN-02 / CIN-03: Prefer native real-time 3D engine space cutscene when cinematics/<name>.dfscript exists.
	df3::cin::SpaceScene parsedSpace;
	char parsedPath[MAX_QPATH] = {};
	if ( CIN_TryLoadSpaceScene( arg, parsedSpace, parsedPath, sizeof( parsedPath ) ) ) {
		c.spaceScene = new df3::cin::SpaceScene( std::move( parsedSpace ) );
		Q_strncpyz( c.spaceScriptPath, parsedPath, sizeof( c.spaceScriptPath ) );
		CIN_ReloadSpaceAssets( c );
		Q_strncpyz( c.spaceNextScene, c.spaceScene->nextScene.c_str(), sizeof( c.spaceNextScene ) );
		c.spaceBeamShader = re.RegisterShader( "altphaserbeam01" );
		if ( !c.spaceBeamShader ) c.spaceBeamShader = re.RegisterShader( "beam-ctf-wide-blue" );
		if ( !c.spaceBeamShader ) c.spaceBeamShader = re.RegisterShader( "phaserbeam01" );
		if ( !c.spaceBeamShader ) c.spaceBeamShader = re.RegisterShader( "white" );
		c.spaceSparkShader = re.RegisterShader( "flareshader" );
		if ( !c.spaceSparkShader ) c.spaceSparkShader = c.spaceBeamShader;
		sSpaceDir.paused = false;
		sSpaceDir.rate = 1.0f;
		sSpaceDir.freecam = false;
		c.buf = reinterpret_cast<byte *>( 1 ); // Sentinel: frame is rendered live in 3D, not RGBA buffer.
		c.drawX = cls.glconfig.vidWidth;
		c.drawY = cls.glconfig.vidHeight;
		c.dirty = qfalse;
		c.status = FMV_PLAY;
		CIN_SetExtents( handle, x, y, w, h );
		CIN_SetLooping( handle, (qboolean)( ( systemBits & CIN_loop ) != 0 ) );
		c.holdAtEnd = (qboolean)( ( systemBits & CIN_hold ) != 0 );
		c.holdAtStart = (qboolean)( ( systemBits & CIN_holdFirst ) != 0 );
		c.alterGameState = (qboolean)( ( systemBits & CIN_system ) != 0 );
		c.playonwalls = c.alterGameState ? 1 : cl_inGameVideo->integer;
		c.silent = (qboolean)( ( systemBits & CIN_silent ) != 0 );
		c.shader = (qboolean)( ( systemBits & CIN_shader ) != 0 );
		if ( c.alterGameState ) {
			Con_Close();
			CL_RmlSetSubtitle( "", "", qfalse );
			S_StopBackgroundTrack();
			if ( cls.uiStarted ) {
				CL_RmlCloseImmediate();
			}
			cls.state = CA_CINEMATIC;
		}
		c.startTime = CIN_Now();
		c.lastTime = c.startTime;
		c.spaceTimeMs = 0;
		c.prevSpaceTimeMs = 0;
		c.spaceVoicePrimed = qfalse;
		Con_Close();
		if ( !c.silent && !c.spaceScene->audio.empty() ) {
			S_RawReset();
			c.decoupledAudio = S_CinAudioStart( "", c.spaceScene->audio.c_str(), "" );
		}
		CIN_AdvanceSpaceSceneCues( c );
		Com_Printf( "CIN-02: playing real-time 3D scene '%s' (%lld ms, %zu ship(s), %zu credit(s), audio=%d)\n",
			c.spaceScene->id.c_str(), (long long)c.spaceScene->durationMs,
			c.spaceScene->actors.size(), c.spaceScene->credits.size(), (int)c.decoupledAudio );
		return handle;
	}

	fileHandle_t iFile = 0;
	const long totalSize = FS_FOpenFileRead( c.fileName, &iFile, qtrue );
	if ( totalSize <= 0 || !iFile ) {
		Com_Printf( S_COLOR_RED "ERROR: playCinematic: %s not found!\n", arg );
		if ( iFile ) {
			FS_FCloseFile( iFile );
		}
		c.fileName[0] = 0;
		c.status = FMV_EOF;
		return -1;
	}

	std::vector<uint8_t> bytes( static_cast<size_t>( totalSize ) );
	FS_Read( bytes.data(), static_cast<int>( totalSize ), iFile );
	FS_FCloseFile( iFile );

	std::string err;
	const df3::video::SourceOpener openers[1] = { df3::video::WebmSourceOpener() };
	std::unique_ptr<df3::video::IFrameSource> src =
		df3::video::OpenFromBytes( openers, 1, std::move( bytes ), err );
	if ( !src ) {
		Com_Printf( S_COLOR_RED "ERROR: playCinematic: %s: %s\n", name, err.c_str() );
		c.fileName[0] = 0;
		c.status = FMV_EOF;
		return -1;
	}

	const df3::video::Info &info = src->GetInfo();
	c.source = src.release();
	c.drawX = (long)info.width;
	c.drawY = (long)info.height;
	c.buf = nullptr;
	c.dirty = qtrue;
	c.status = FMV_PLAY;

	CIN_SetExtents( handle, x, y, w, h );
	CIN_SetLooping( handle, (qboolean)( ( systemBits & CIN_loop ) != 0 ) );
	c.holdAtEnd = (qboolean)( ( systemBits & CIN_hold ) != 0 );
	c.holdAtStart = (qboolean)( ( systemBits & CIN_holdFirst ) != 0 );
	c.alterGameState = (qboolean)( ( systemBits & CIN_system ) != 0 );
	c.playonwalls = c.alterGameState ? 1 : cl_inGameVideo->integer;
	c.silent = (qboolean)( ( systemBits & CIN_silent ) != 0 );
	c.shader = (qboolean)( ( systemBits & CIN_shader ) != 0 );
	c.decoupledAudio = qfalse;
	c.timeline = nullptr;

	// CIN-16: Load optional companion .dfscript timeline and resolve decoupled stems.
	df3::cin::Timeline parsedTimeline;
	const bool hasTimeline = CIN_LoadTimelineFile( name, movieDesc, parsedTimeline );
	std::string stemMusic = ( movieDesc && movieDesc->audioMusic[0] ) ? movieDesc->audioMusic : parsedTimeline.audio.music;
	std::string stemSfx   = ( movieDesc && movieDesc->audioSfx[0] )   ? movieDesc->audioSfx   : parsedTimeline.audio.sfx;
	std::string stemVoice = ( movieDesc && movieDesc->audioVoice[0] ) ? movieDesc->audioVoice : parsedTimeline.audio.voice;
	const bool hasDecoupledStems = !stemMusic.empty() || !stemSfx.empty() || !stemVoice.empty();

	const bool useDecoupledStems = hasDecoupledStems && !c.silent;
	if ( psAudioFile && !useDecoupledStems ) {
		c.hSFX = S_RegisterSound( psAudioFile );
	} else {
		c.hSFX = 0;
	}

	if ( c.alterGameState ) {
		Con_Close();
		CL_RmlSetSubtitle( "", "", qfalse );
		S_StopBackgroundTrack();
		if ( cls.uiStarted ) {
			CL_RmlCloseImmediate();
		}
		cls.state = CA_CINEMATIC;
	}

	c.startTime = CIN_Now();
	c.lastTime = c.startTime;

	Con_Close();
	if ( !c.silent ) {
		S_RawReset();
		if ( useDecoupledStems ) {
			c.decoupledAudio = S_CinAudioStart(
				stemMusic.c_str(), stemSfx.c_str(), stemVoice.c_str() );
		}
	}
	if ( hasTimeline && !parsedTimeline.cues.empty() ) {
		c.timeline = new df3::cin::TimelineRunner();
		c.timeline->Load( std::move( parsedTimeline ) );
	}
	if ( c.hSFX && !c.decoupledAudio ) {
		S_StartLocalSound( c.hSFX, CHAN_AUTO );
	}
	Com_DPrintf( "trFMV::play(), playing WebM %s (%ux%u, decoupled=%d)\n",
		name, info.width, info.height, (int)c.decoupledAudio );
	return handle;
}

int CIN_PlayCinematic( const char *arg, int x, int y, int w, int h, int systemBits, const char *psAudioFile /* = NULL */ )
{
	return CIN_PlayCinematicEx( arg, x, y, w, h, systemBits, psAudioFile, nullptr );
}

void CIN_SetExtents (int handle, int x, int y, int w, int h) {
	if (handle < 0 || handle>= MAX_VIDEO_HANDLES || cinTable[handle].status == FMV_EOF) return;
	cinTable[handle].xpos = x;
	cinTable[handle].ypos = y;
	cinTable[handle].width = w;
	cinTable[handle].height = h;
	cinTable[handle].dirty = qtrue;
}

void CIN_SetLooping(int handle, qboolean loop) {
	if (handle < 0 || handle>= MAX_VIDEO_HANDLES || cinTable[handle].status == FMV_EOF) return;
	cinTable[handle].looping = loop;
}

/*
==================
CIN_DrawCinematic

==================
*/
void CIN_DrawCinematic (int handle) {
	float	x, y, w, h;
	byte	*buf;

	if (handle < 0 || handle>= MAX_VIDEO_HANDLES || cinTable[handle].status == FMV_EOF) return;

	if ( cinTable[handle].spaceScene ) {
		CIN_DrawSpaceScene( cinTable[handle] );
		return;
	}

	if (!cinTable[handle].buf) {
		return;
	}

	x = cinTable[handle].xpos;
	y = cinTable[handle].ypos;
	w = cinTable[handle].width;
	h = cinTable[handle].height;
	buf = cinTable[handle].buf;

	re.DrawStretchRaw( x, y, w, h, cinTable[handle].drawX, cinTable[handle].drawY, buf, handle, cinTable[handle].dirty);
	cinTable[handle].dirty = qfalse;
}

// external vars so I can check if the game is setup enough that I can play the intro video...
//
extern qboolean	com_fullyInitialized;
extern qboolean s_soundStarted, s_soundMuted;
//
// ... and if the app isn't ready yet (which should only apply for the intro video), then I use these...
//
static char	 sPendingCinematic_Arg	[256]={0};
static char	 sPendingCinematic_s	[256]={0};
static qboolean gbPendingCinematic = qfalse;
//
// This stuff is for EF1-type ingame cinematics...
//
static qboolean qbPlayingInGameCinematic = qfalse;
static qboolean qbInGameCinematicOnStandBy = qfalse;
static char	 sInGameCinematicStandingBy[MAX_QPATH];
static char	 sTextCrawlFixedCinematic[MAX_QPATH];
static qboolean qbTextCrawlFixed = qfalse;
static int	 stopCinematicCallCount = 0;



static qboolean CIN_HardwareReadyToPlayVideos(void)
{
	const bool soundDisabled = ( Cvar_VariableIntegerValue( "s_initsound" ) == 0 );
	if ( com_fullyInitialized && cls.rendererStarted &&
		 ( soundDisabled || ( cls.soundStarted && cls.soundRegistered ) ) )
	{
		return qtrue;
	}

	return qfalse;
}


static void PlayCinematic(const char *arg, const char *s, qboolean qbInGame)
{
	qboolean bFailed = qfalse;

	// CIN-02 / CIN-13: while skipping a cutscene, skip any scripted pre-rendered
	// in-game video instead of stopping at the video boundary, without
	// swallowing SpaceScene title/credits sequences (e.g. opening_credits).
	char sCheckPath[1024];
	CIN_ResolveVideoPath( arg, sCheckPath, sizeof( sCheckPath ) );
	if ( qbInGame && !CIN_HasSpaceScene( sCheckPath )
		&& DF3_ShouldSkipQueuedVideo( Cvar_VariableIntegerValue( "skippingCinematic" ) != 0 ) )
	{
		qbInGameCinematicOnStandBy = qfalse;
		sInGameCinematicStandingBy[0] = 0;
		qbTextCrawlFixed = qfalse;
		sTextCrawlFixedCinematic[0] = 0;
		stopCinematicCallCount = 0;
		return;
	}

	if ( !qbInGame )
	{
		Cvar_Set( "timescale", "1" );
		Cvar_Set( "skippingCinematic", "0" );
	}

	if(qbInGameCinematicOnStandBy == qfalse)
	{
		qbTextCrawlFixed = qfalse;
	}
	else
	{
		qbInGameCinematicOnStandBy = qfalse;
	}

	int bits = qbInGame?0:CIN_system;

	Com_DPrintf("CL_PlayCinematic_f\n");

	char sTemp[1024];
	CIN_ResolveVideoPath( arg, sTemp, sizeof( sTemp ) );
	arg = &sTemp[0];

	extern qboolean S_FileExists( const char *psFilename );
	if ( CIN_HasSpaceScene( arg ) || S_FileExists( arg ) )
	{
		SCR_StopCinematic();
		// command-line hack to avoid problems when playing intro video before app is fully setup...
		//
		if (!CIN_HardwareReadyToPlayVideos())
		{
			Q_strncpyz(sPendingCinematic_Arg,arg, 256);
			Q_strncpyz(sPendingCinematic_s , (s&&s[0])?s:"", 256);
			gbPendingCinematic = qtrue;
			return;
		}

		qbPlayingInGameCinematic = qbInGame;

		// THE NAME WITHOUT ITS EXTENSION, because four decisions below hang on
		// WHICH film this is and none of them cares what it is stored in.
		char	sBaseName[ MAX_QPATH ];
		COM_StripExtension( arg, sBaseName, sizeof( sBaseName ) );

		const df3MovieDesc_t *movie = DF3_FindMovieDesc( DF3_GameDesc(), sBaseName );

		if ( ( s && s[0] == '1' ) || ( movie && movie->hold ) ) {
			bits |= CIN_hold;
		}
		if ( movie && movie->holdFirst ) {
			bits |= CIN_holdFirst;
		}
		if (s && s[0] == '2') {
			bits |= CIN_loop;
		}

		S_StopAllSounds ();


		////////////////////////////////////////////////////////////////////
		//
		// work out associated audio-overlay and RmlUi crawl parameters from
		// game.dfscript (ARC-89 / FMT-14 / UI-84).
		//
		extern cvar_t *s_language;
		qboolean	bIsForeign	= (qboolean)(s_language && Q_stricmp(s_language->string,"english") && Q_stricmp(s_language->string,""));
		const char *psAudioFile	= nullptr;
		qboolean	bHasCrawl	= qfalse;
		if ( movie )
		{
			if ( movie->audio[0] )
			{
				psAudioFile = movie->audio;
			}
			if ( movie->crawlIntro[0] || movie->crawlLogo[0] || movie->crawlTitle[0] || movie->crawlText[0] )
			{
				bHasCrawl = qtrue;
			}
			if ( bIsForeign && movie->foreignAudio[0] )
			{
				psAudioFile = movie->foreignAudio;
				if ( movie->foreignSilent )
				{
					bits |= CIN_silent;
				}
			}
		}
		//
		////////////////////////////////////////////////////////////////////

		CL_handle = CIN_PlayCinematicEx( arg, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, bits, psAudioFile, movie );
		if (CL_handle >= 0)
		{
			do
			{
				SCR_RunCinematic();
			}
			while (CL_handle >= 0 && cinTable[CL_handle].buf == nullptr && cinTable[CL_handle].status == FMV_PLAY);		// wait for first frame (load codebook and sound)

			if (qbInGame)
			{
				Cvar_SetValue( "cl_paused", 1);	// remove-menu call will have unpaused us, so we sometimes need to re-pause
			}
			else
			{
				// LOAD-08: warm the next level's core files while a transition cinematic plays.
				const std::string nextMap = df3::ParseNextMapCommand( Cvar_VariableString( "nextmap" ) );
				if ( !nextMap.empty() )
				{
					FS_PreloadMap( nextMap.c_str() );
				}
			}

			CL_iPlaybackStartTime = cls.realtime;	// special use to avoid accidentally skipping ingame videos via fast-firing

			if ( bHasCrawl && movie )
			{
				CL_RmlCrawlStart( movie->crawlIntro, movie->crawlLogo, movie->crawlTitle, movie->crawlText );
			}
		}
		else
		{
			// failed to open video...
			//
			bFailed = qtrue;
		}
	}
	else
	{
		// failed to open video...
		//
		bFailed = qtrue;
	}

	if (bFailed)
	{
		Com_Printf(S_COLOR_RED "PlayCinematic(): Failed to open \"%s\"\n",arg);
		//S_RestartMusic();	//restart the level music
		SCR_StopCinematic();	// I know this seems pointless, but it clears a bunch of vars as well
		// Advance or clear opening movie queue so a missing/corrupt entry never strands stale state.
		if ( sPlayingFromOpeningQueue )
		{
			if ( !sOpeningMovieQueue.empty() )
			{
				std::string next = std::move( sOpeningMovieQueue.front() );
				sOpeningMovieQueue.pop_front();
				Cbuf_ExecuteText( EXEC_APPEND, va( "cinematic %s\n", next.c_str() ) );
			}
			else
			{
				sPlayingFromOpeningQueue = false;
			}
		}
	}
	else
	{
		// this doesn't work for now...
		//
//		if (cls.state == CA_ACTIVE){
//			re.InitDissolve(qfalse);	// so we get a dissolve between previous screen image and cinematic
//		}
	}
}


qboolean CL_CheckPendingCinematic(void)
{
	if ( gbPendingCinematic && CIN_HardwareReadyToPlayVideos() )
	{
		gbPendingCinematic = qfalse;	// BEFORE next line, or we get recursion
		PlayCinematic(sPendingCinematic_Arg,sPendingCinematic_s[0]?sPendingCinematic_s:nullptr,qfalse);
		return qtrue;
	}
	return qfalse;
}

/*
==================
CL_CompleteCinematic
==================
*/
void CL_CompleteCinematic( char *args, int argNum ) {
	if ( argNum == 2 ) {
		Field_CompleteFilename( "video", "webm", qtrue, qfalse );
		Field_CompleteFilename( "cinematics", "dfscript", qtrue, qfalse );
	}
}

void CL_PlayCinematic_f(void)
{
	const char	*arg, *s;

	arg = Cmd_Argv( 1 );
	s = Cmd_Argv(2);
	PlayCinematic(arg,s,qfalse);
}

void CL_PlayInGameCinematic_f(void)
{
	const char *arg = Cmd_Argv( 1 );
	if (cls.state == CA_ACTIVE)
	{
		PlayCinematic(arg,nullptr,qtrue);
	}
	else if( !qbInGameCinematicOnStandBy )
	{
		Q_strncpyz(sInGameCinematicStandingBy, arg, MAX_QPATH);
		qbInGameCinematicOnStandBy = qtrue;
	}
	else
	{
		// hack in order to fix text crawl --eez
		Q_strncpyz(sTextCrawlFixedCinematic, arg, MAX_QPATH);
		qbTextCrawlFixed = qtrue;
	}
}


// Externally-called only, and only if cls.state == CA_CINEMATIC (or CL_IsRunningInGameCinematic() == true now)
//
qboolean CL_IsRunningSpaceCinematic( void )
{
	return ( CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES && cinTable[CL_handle].spaceScene != nullptr )
		? qtrue : qfalse;
}

void SCR_DrawCinematic (void)
{
	if (CL_InGameCinematicOnStandBy())
	{
		PlayCinematic(sInGameCinematicStandingBy,nullptr,qtrue);
	}
	else if( qbTextCrawlFixed && stopCinematicCallCount > 1)
	{
		PlayCinematic(sTextCrawlFixedCinematic, nullptr, qtrue);
	}

	if (CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES) {
		CIN_DrawCinematic(CL_handle);
	}

	// HOW FAR THROUGH THE HOLD, over the film.
	{
		const float hold = CL_CinematicHoldFraction();

		if ( hold > 0.0f ) {
			const float	barW = SCREEN_WIDTH * 0.18f;
			const float	barH = 6.0f;
			const float	barX = ( SCREEN_WIDTH - barW ) * 0.5f;
			const float	barY = SCREEN_HEIGHT - ( barH * 4.0f );
			const vec4_t back  = { 0.0f, 0.0f, 0.0f, 0.55f };
			const vec4_t front = { 1.0f, 1.0f, 1.0f, 0.85f };

			SCR_FillRect( barX - 1.0f, barY - 1.0f, barW + 2.0f, barH + 2.0f, back );
			SCR_FillRect( barX, barY, barW * ( hold > 1.0f ? 1.0f : hold ), barH, front );
		}
	}
}

// Which key is being held to end the film, and since when.
//
// One key at a time: the second one pressed replaces the first, which is what
// somebody rolling their hand across the keyboard means, and it is also the
// only reading that does not need a table. Real time rather than level time -
// there is no level.
static int		cinHoldKey  = -1;
static int64_t	cinHoldSince = 0;
static int		cinSkipClearTicks = 0;

void CL_CinematicHoldBegan( int key )
{
	cinHoldKey = key;
	cinHoldSince = cls.realtime;
}

void CL_CinematicHoldEnded( int key )
{
	if ( key == cinHoldKey )
	{
		cinHoldKey = -1;
		cinHoldSince = 0;
	}
}

void CL_CinematicHoldForget( void )
{
	cinHoldKey = -1;
	cinHoldSince = 0;
}

// How far through the hold the player is, 0 to 1, for whoever draws it.
// Zero when nothing is held, which is also what an indicator wants.
float CL_CinematicHoldFraction( void )
{
	int need;

	if ( cinHoldKey < 0 )
	{
		return 0.0f;
	}
	need = cl_cinematicSkipHold->integer;
	if ( need <= 0 )
	{
		return 1.0f;
	}
	return (float)( cls.realtime - cinHoldSince ) / (float)( static_cast<int64_t>( need ) * DF3_USEC_PER_MSEC );
}

void SCR_RunCinematic (void)
{
	CL_CheckPendingCinematic();

	// Held long enough? Then the film ends. Counted here rather than in the key
	// handler because a key going down is one event and a key being held is a
	// duration, and only something that runs every frame can measure one.
	if ( cinHoldKey >= 0 && CL_CinematicHoldFraction() >= 1.0f )
	{
		Com_Printf( "cinematic skip: a key was held for %i ms\n",
			DF3_UsToMs( cls.realtime - cinHoldSince ) );
		CL_CinematicHoldForget();
		SCR_StopCinematic( qtrue );
		return;
	}

	if (CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES) {
		e_status Status = CIN_RunCinematic(CL_handle);

		if (CL_IsRunningInGameCinematic()
			&& (Status == FMV_IDLE || Status == FMV_EOF)
			&& !cinTable[CL_handle].holdAtEnd
			&& !cinTable[CL_handle].holdAtStart)
		{
			SCR_StopCinematic();	// release ingamecinematic pause & state on completion or FMV_EOF
		}
	}

	// CIN-02 / CIN-13: always release skippingCinematic & timescale=100 once cutscene and video end.
	if ( cls.state == CA_ACTIVE || cls.state == CA_DISCONNECTED ) {
		bool inCamera = false;
		if ( cls.state == CA_ACTIVE && cls.cgameStarted ) {
			hudState_t hud{};
			hud.mode = HUDMODE_NONE;
			VM_Call( CG_GET_HUD_STATE, (intptr_t)&hud );
			if ( hud.version == HUD_STATE_VERSION ) {
				inCamera = ( hud.mode == HUDMODE_NONE );
			}
		}
		const bool videoActive = ( CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES )
			|| CL_IsRunningInGameCinematic()
			|| CL_InGameCinematicOnStandBy()
			|| ( cls.state == CA_CINEMATIC );
		const bool skipping = ( Cvar_VariableIntegerValue( "skippingCinematic" ) != 0 )
			|| ( Cvar_VariableValue( "timescale" ) > 1.5f );
		if ( DF3_CinematicSkipStep( inCamera, videoActive, skipping, cinSkipClearTicks ) ) {
			Cvar_Set( "skippingCinematic", "0" );
			Cvar_Set( "timescale", "1" );
		}
	}
}

void SCR_StopCinematic( qboolean bAllowRefusal /* = qfalse */ )
{
	const qboolean wasInGame = CL_IsRunningInGameCinematic();

	if ( wasInGame )
	{
		Com_DPrintf("In-game Cinematic Stopped\n");
	}

	// CIN-13: player-initiated skip (bAllowRefusal) ends the entire video chain
	// (including standby/text-crawl follow-ups) and latches skippingCinematic=1 so
	// an immediately-following scripted camera cutscene is skipped too.
	if ( bAllowRefusal )
	{
		const bool wasSpaceScene = ( CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES
			&& cinTable[CL_handle].spaceScene != nullptr );
		sPlayingFromOpeningQueue = false;
		sOpeningMovieQueue.clear();
		CL_RmlCrawlStop();
		if ( CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES )
		{
			cinTable[CL_handle].spaceNextScene[0] = 0;
			CIN_StopCinematic( CL_handle );
			S_StopAllSounds();
			CL_handle = -1;
			if ( wasInGame )
			{
				re.InitDissolve( qfalse );
			}
		}
		if ( cls.state == CA_CINEMATIC )
		{
			Com_DPrintf("Cinematic Stopped\n");
			cls.state = CA_DISCONNECTED;
		}
		qbTextCrawlFixed = qfalse;
		sTextCrawlFixedCinematic[0] = 0;
		stopCinematicCallCount = 0;
		qbPlayingInGameCinematic = qfalse;
		qbInGameCinematicOnStandBy = qfalse;
		sInGameCinematicStandingBy[0] = 0;
		Cvar_SetValue( "cl_paused", 0 );
		if ( wasInGame && !wasSpaceScene )
		{
			Cvar_Set( "skippingCinematic", "1" );
			Cvar_Set( "timescale", "100" );
		}
		if ( cls.state != CA_DISCONNECTED )
		{
			S_RestartMusic();
		}
		return;
	}

	CL_RmlCrawlStop();

	if (CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES &&
		stopCinematicCallCount != 1) {			// hello no, don't want this plz
		sPlayingFromOpeningQueue = false;
		sOpeningMovieQueue.clear();
		CIN_StopCinematic(CL_handle);
		S_StopAllSounds ();
		CL_handle = -1;
		if (wasInGame){
			re.InitDissolve(qfalse);	// dissolve from cinematic to underlying ingame
		}
	}

	if (cls.state == CA_CINEMATIC)
	{
		Com_DPrintf("Cinematic Stopped\n");
		cls.state =  CA_DISCONNECTED;
	}

	if(sInGameCinematicStandingBy[0] &&
		qbTextCrawlFixed)
	{
		// Hacky fix to help deal with broken text crawl..
		// If we are skipping past the one on standby, DO NOT SKIP THE OTHER ONES!
		stopCinematicCallCount++;
	}
	else if(stopCinematicCallCount == 1)
	{
		stopCinematicCallCount++;
	}
	else
	{
		// Skipping the last one in the list, go ahead and kill it.
		qbTextCrawlFixed = qfalse;
		sTextCrawlFixedCinematic[0] = 0;
		stopCinematicCallCount = 0;
	}

	if(stopCinematicCallCount != 2)
	{
		qbPlayingInGameCinematic = qfalse;
		qbInGameCinematicOnStandBy = qfalse;
		sInGameCinematicStandingBy[0]=0;
		Cvar_SetValue( "cl_paused", 0 );
	}
	if (cls.state != CA_DISCONNECTED)	// cut down on needless calls to music code
	{
		S_RestartMusic();	//restart the level music
	}
}


void CIN_UploadCinematic(int handle) {
	if (handle >= 0 && handle < MAX_VIDEO_HANDLES) {
		if (!cinTable[handle].buf) {
			return;
		}
		if (cinTable[handle].playonwalls <= 0 && cinTable[handle].dirty) {
			if (cinTable[handle].playonwalls == 0) {
				cinTable[handle].playonwalls = -1;
			} else {
				if (cinTable[handle].playonwalls == -1) {
					cinTable[handle].playonwalls = -2;
				} else {
					cinTable[handle].dirty = qfalse;
				}
			}
		}

		re.UploadCinematic( cinTable[handle].drawX, cinTable[handle].drawY,
			cinTable[handle].buf, handle, cinTable[handle].dirty );
		cinTable[handle].dirty = qfalse;

		if (cl_inGameVideo->integer == 0 && cinTable[handle].playonwalls == 1) {
			cinTable[handle].playonwalls--;
		}
		else if (cl_inGameVideo->integer != 0 && cinTable[handle].playonwalls != 1) {
			cinTable[handle].playonwalls = 1;
		}
	}
}


qboolean CL_IsRunningInGameCinematic(void)
{
	return qbPlayingInGameCinematic;
}

qboolean CL_InGameCinematicOnStandBy(void)
{
	return qbInGameCinematicOnStandBy;
}

// CIN-03: Live Space Cutscene Director console commands & hot-reload support.
static void Cmd_CinPause_f( void ) {
	const int h = CIN_FindActiveSpaceHandle();
	if ( h < 0 ) {
		Com_Printf( "cin_pause: no active space cinematic\n" );
		return;
	}
	if ( Cmd_Argc() >= 2 ) {
		sSpaceDir.paused = ( atoi( Cmd_Argv( 1 ) ) != 0 );
	} else {
		sSpaceDir.paused = !sSpaceDir.paused;
	}
	Com_Printf( "CIN-03: space cinematic %s at %lld ms\n",
		sSpaceDir.paused ? "PAUSED" : "RESUMED", (long long)cinTable[h].spaceTimeMs );
}

static void Cmd_CinSeek_f( void ) {
	const int h = CIN_FindActiveSpaceHandle();
	if ( h < 0 || !cinTable[h].spaceScene ) {
		Com_Printf( "cin_seek: no active space cinematic\n" );
		return;
	}
	if ( Cmd_Argc() < 2 ) {
		Com_Printf( "usage: cin_seek <ms> (current=%lld / %lld ms)\n",
			(long long)cinTable[h].spaceTimeMs, (long long)cinTable[h].spaceScene->durationMs );
		return;
	}
	cin_cache &c = cinTable[h];
	const int64_t targetMs = std::clamp<int64_t>( std::atoll( Cmd_Argv( 1 ) ), 0, c.spaceScene->durationMs );
	c.spaceTimeMs = targetMs;
	c.prevSpaceTimeMs = targetMs;
	c.startTime = CIN_Now() - targetMs * DF3_USEC_PER_MSEC;
	c.status = FMV_PLAY;
	CIN_AdvanceSpaceSceneCues( c );
	Com_Printf( "CIN-03: seek -> %lld ms\n", (long long)targetMs );
}

static void Cmd_CinRate_f( void ) {
	if ( Cmd_Argc() < 2 ) {
		Com_Printf( "cin_rate is %.2f (usage: cin_rate <0.05..4.0>)\n", sSpaceDir.rate );
		return;
	}
	sSpaceDir.rate = std::clamp( (float)atof( Cmd_Argv( 1 ) ), 0.05f, 4.0f );
	Com_Printf( "CIN-03: playback rate = %.2fx\n", sSpaceDir.rate );
}

static void Cmd_CinShot_f( void ) {
	const int h = CIN_FindActiveSpaceHandle();
	if ( h < 0 || !cinTable[h].spaceScene ) {
		Com_Printf( "cin_shot: no active space cinematic\n" );
		return;
	}
	cin_cache &c = cinTable[h];
	const auto &shots = c.spaceScene->shots;
	if ( Cmd_Argc() < 2 ) {
		Com_Printf( "CIN-03: %zu shot(s) in '%s':\n", shots.size(), c.spaceScene->id.c_str() );
		for ( size_t i = 0; i < shots.size(); ++i ) {
			Com_Printf( "  [%zu] %s (%lld..%lld ms)\n", i, shots[i].id.c_str(),
				(long long)shots[i].startMs, (long long)shots[i].endMs );
		}
		return;
	}
	const char *arg = Cmd_Argv( 1 );
	int64_t seekMs = -1;
	for ( const auto &sh : shots ) {
		if ( !Q_stricmp( sh.id.c_str(), arg ) ) {
			seekMs = sh.startMs;
			break;
		}
	}
	if ( seekMs < 0 && arg[0] >= '0' && arg[0] <= '9' ) {
		const size_t idx = static_cast<size_t>( atoi( arg ) );
		if ( idx < shots.size() ) {
			seekMs = shots[idx].startMs;
		}
	}
	if ( seekMs < 0 ) {
		Com_Printf( "cin_shot: unknown shot '%s'\n", arg );
		return;
	}
	c.spaceTimeMs = seekMs;
	c.prevSpaceTimeMs = seekMs;
	c.startTime = CIN_Now() - seekMs * DF3_USEC_PER_MSEC;
	c.status = FMV_PLAY;
	CIN_AdvanceSpaceSceneCues( c );
	Com_Printf( "CIN-03: jumped to shot '%s' (%lld ms)\n", arg, (long long)seekMs );
}

static void Cmd_CinFreecam_f( void ) {
	const int h = CIN_FindActiveSpaceHandle();
	if ( h < 0 ) {
		Com_Printf( "cin_freecam: no active space cinematic\n" );
		return;
	}
	if ( Cmd_Argc() >= 7 ) {
		// cin_freecam x y z lookX lookY lookZ [fov]
		sSpaceDir.freecam = true;
		sSpaceDir.freecamPos[0] = (float)atof( Cmd_Argv( 1 ) );
		sSpaceDir.freecamPos[1] = (float)atof( Cmd_Argv( 2 ) );
		sSpaceDir.freecamPos[2] = (float)atof( Cmd_Argv( 3 ) );
		float look[3] = { (float)atof( Cmd_Argv( 4 ) ), (float)atof( Cmd_Argv( 5 ) ), (float)atof( Cmd_Argv( 6 ) ) };
		df3::cin::BuildLookAtAxis( sSpaceDir.freecamPos, look, sSpaceDir.freecamAxis );
		sSpaceDir.freecamFov = ( Cmd_Argc() >= 8 ) ? std::clamp( (float)atof( Cmd_Argv( 7 ) ), 20.0f, 110.0f ) : sSpaceDir.lastCam.fov;
	} else {
		sSpaceDir.freecam = ( Cmd_Argc() >= 2 ) ? ( atoi( Cmd_Argv( 1 ) ) != 0 ) : !sSpaceDir.freecam;
		if ( sSpaceDir.freecam ) {
			VectorCopy( sSpaceDir.lastCam.pos, sSpaceDir.freecamPos );
			for ( int i = 0; i < 3; ++i ) {
				VectorCopy( sSpaceDir.lastCam.axis[i], sSpaceDir.freecamAxis[i] );
			}
			sSpaceDir.freecamFov = sSpaceDir.lastCam.fov;
		}
	}
	Com_Printf( "CIN-03: freecam %s\n", sSpaceDir.freecam ? "ON" : "OFF" );
}

static void Cmd_CinDumpKey_f( void ) {
	const std::string snippet = df3::cin::FormatCameraKeySnippet(
		sSpaceDir.lastTimeMs, sSpaceDir.lastCam.pos, sSpaceDir.lastCam.axis, sSpaceDir.lastCam.fov );
	Com_Printf( "%s", snippet.c_str() );
}

qboolean CL_CinHotReloadSpaceScene( const char *vfsPath ) {
	const int h = CIN_FindActiveSpaceHandle();
	if ( h < 0 || !cinTable[h].spaceScene ) {
		return qfalse;
	}
	cin_cache &c = cinTable[h];
	if ( vfsPath && vfsPath[0] && c.spaceScriptPath[0] ) {
		if ( Q_stricmp( vfsPath, c.spaceScriptPath ) != 0 ) {
			return qfalse;
		}
	}
	df3::cin::SpaceScene reloaded;
	if ( !CIN_TryLoadSpaceScene( c.spaceScriptPath[0] ? c.spaceScriptPath : c.fileName, reloaded ) ) {
		Com_Printf( S_COLOR_YELLOW "CIN-03: hot-reload failed for '%s', keeping previous scene\n", c.spaceScriptPath );
		return qfalse;
	}
	*c.spaceScene = std::move( reloaded );
	CIN_ReloadSpaceAssets( c );
	c.spaceTimeMs = std::clamp<int64_t>( c.spaceTimeMs, 0, c.spaceScene->durationMs );
	Com_Printf( "CIN-03: hot-reloaded space scene '%s' at %lld ms (%zu actor(s), %zu beam(s), %zu torpedo(es))\n",
		c.spaceScene->id.c_str(), (long long)c.spaceTimeMs,
		c.spaceScene->actors.size(), c.spaceScene->beams.size(), c.spaceScene->torpedoes.size() );
	return qtrue;
}

static void Cmd_CinReload_f( void ) {
	if ( !CL_CinHotReloadSpaceScene( nullptr ) ) {
		Com_Printf( "cin_reload: no active space cinematic\n" );
	}
}

void CL_CinDirectorInitCommands( void ) {
	Cmd_AddCommand( "cin_pause", Cmd_CinPause_f );
	Cmd_AddCommand( "cin_seek", Cmd_CinSeek_f );
	Cmd_AddCommand( "cin_rate", Cmd_CinRate_f );
	Cmd_AddCommand( "cin_shot", Cmd_CinShot_f );
	Cmd_AddCommand( "cin_freecam", Cmd_CinFreecam_f );
	Cmd_AddCommand( "cin_dumpkey", Cmd_CinDumpKey_f );
	Cmd_AddCommand( "cin_reload", Cmd_CinReload_f );
}


