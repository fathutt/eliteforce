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
#include "asset/ef1_space_cin.h"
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
	df3::cin::SpaceScene *spaceScene;	// CIN-01: real-time 3D engine space cutscene
	qhandle_t			spaceSkyModel;
	std::vector<qhandle_t> *spaceActorModels;
	qhandle_t			spaceBeamShader;
	int64_t				spaceTimeMs;
} cin_cache;

static cin_cache		cinTable[MAX_VIDEO_HANDLES];
static int				CL_handle = -1;
static int64_t			CL_iPlaybackStartTime;	// so I can stop users quitting playback <1 second after it starts (usec)
static std::deque<std::string> sOpeningMovieQueue;
static bool sPlayingFromOpeningQueue = false;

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

static bool CIN_TryLoadSpaceScene( const char *arg, df3::cin::SpaceScene &outScene )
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
	return true;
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
	df3::cin::SpaceCameraEval cam;
	df3::cin::EvaluateSpaceCamera( sc, c.spaceTimeMs, cam );

	re.ClearScene();

	refdef_t fd;
	Com_Memset( &fd, 0, sizeof( fd ) );
	fd.rdflags = RDF_NOWORLDMODEL;
	fd.x = 0;
	fd.y = 0;
	fd.width = cls.glconfig.vidWidth;
	fd.height = cls.glconfig.vidHeight;
	// Frame real-time 3D space cinematics to centered 16:9 on ultrawide (>16:9) monitors
	// so 32:9 (5120x1440) displays get clean left/right pillarbox bars instead of vertical crop.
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

	// Render skydome centered on camera so stars/nebula surround the viewport.
	if ( c.spaceSkyModel ) {
		refEntity_t sky;
		Com_Memset( &sky, 0, sizeof( sky ) );
		sky.reType = RT_MODEL;
		sky.hModel = c.spaceSkyModel;
		VectorCopy( cam.pos, sky.origin );
		AxisClear( sky.axis );
		const float skyScale = sc.skyRadius / CIN_ModelBoundingRadius( c.spaceSkyModel );
		VectorScale( sky.axis[0], skyScale, sky.axis[0] );
		VectorScale( sky.axis[1], skyScale, sky.axis[1] );
		VectorScale( sky.axis[2], skyScale, sky.axis[2] );
		sky.nonNormalizedAxes = qtrue;
		sky.renderfx = RF_LIGHTING_ORIGIN | RF_NOSHADOW;
		VectorCopy( cam.pos, sky.lightingOrigin );
		sky.shaderRGBA[0] = sky.shaderRGBA[1] = sky.shaderRGBA[2] = sky.shaderRGBA[3] = 255;
		re.AddRefEntityToScene( &sky );
	}

	// Render animated 3D ships/stations scaled by targetRadius for consistent framing.
	if ( c.spaceActorModels ) {
		const size_t n = std::min( sc.actors.size(), c.spaceActorModels->size() );
		for ( size_t i = 0; i < n; ++i ) {
			const qhandle_t hModel = ( *c.spaceActorModels )[i];
			if ( !hModel ) continue;
			df3::cin::SpaceActorEval ev;
			df3::cin::EvaluateSpaceActor( sc.actors[i], c.spaceTimeMs, ev );
			if ( !ev.visible ) continue;

			refEntity_t ent;
			Com_Memset( &ent, 0, sizeof( ent ) );
			ent.reType = RT_MODEL;
			ent.hModel = hModel;
			VectorCopy( ev.pos, ent.origin );
			vec3_t ang = { ev.angles[0], ev.angles[1], ev.angles[2] };
			AnglesToAxis( ang, ent.axis );
			const float scale = ev.targetRadius / CIN_ModelBoundingRadius( hModel );
			VectorScale( ent.axis[0], scale, ent.axis[0] );
			VectorScale( ent.axis[1], scale, ent.axis[1] );
			VectorScale( ent.axis[2], scale, ent.axis[2] );
			ent.nonNormalizedAxes = qtrue;
			ent.renderfx = RF_LIGHTING_ORIGIN | RF_NOSHADOW;
			VectorCopy( ev.pos, ent.lightingOrigin );
			ent.shaderRGBA[0] = ent.shaderRGBA[1] = ent.shaderRGBA[2] = ent.shaderRGBA[3] = 255;
			re.AddRefEntityToScene( &ent );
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

	// Volumetric energy beams (phasers, Borg tractor/cutting beams, Forge dampening pulse):
	// layered additive halo + plasma sheath + bright core + traveling midpoint dlight.
	for ( const auto &b : sc.beams ) {
		if ( c.spaceTimeMs < b.startMs || c.spaceTimeMs > b.endMs ) continue;
		const float pulse = 0.82f + 0.18f * sinf( (float)c.spaceTimeMs * 0.018f );
		const float pulse2 = 0.75f + 0.25f * sinf( (float)c.spaceTimeMs * 0.031f + 1.2f );
		auto submitLayer = [&]( float radScale, float whiteBias, float alphaScale ) {
			refEntity_t beam;
			Com_Memset( &beam, 0, sizeof( beam ) );
			beam.reType = RT_LINE;
			VectorCopy( b.from, beam.origin );
			VectorCopy( b.to, beam.oldorigin );
			beam.radius = std::max( 0.75f, b.radius * radScale );
			beam.customShader = c.spaceBeamShader;
			const float r = b.color[0] + ( 1.0f - b.color[0] ) * whiteBias;
			const float g = b.color[1] + ( 1.0f - b.color[1] ) * whiteBias;
			const float bl = b.color[2] + ( 1.0f - b.color[2] ) * whiteBias;
			beam.shaderRGBA[0] = (byte)std::clamp( (int)( r * 255.0f ), 0, 255 );
			beam.shaderRGBA[1] = (byte)std::clamp( (int)( g * 255.0f ), 0, 255 );
			beam.shaderRGBA[2] = (byte)std::clamp( (int)( bl * 255.0f ), 0, 255 );
			beam.shaderRGBA[3] = (byte)std::clamp( (int)( alphaScale * 255.0f ), 0, 255 );
			re.AddRefEntityToScene( &beam );
		};
		submitLayer( 2.35f * pulse, 0.0f, 0.36f * pulse2 );
		submitLayer( 1.25f * pulse2, 0.25f, 0.72f * pulse );
		submitLayer( 0.45f, 0.78f, 0.96f );
		vec3_t mid = {
			0.5f * ( b.from[0] + b.to[0] ),
			0.5f * ( b.from[1] + b.to[1] ),
			0.5f * ( b.from[2] + b.to[2] )
		};
		re.AddLightToScene( mid, 420.0f * pulse, b.color[0], b.color[1], b.color[2] );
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

static void CIN_ShutdownSource( int handle )
{
	if ( handle < 0 || handle >= MAX_VIDEO_HANDLES ) {
		return;
	}
	cin_cache &c = cinTable[handle];
	delete c.source;
	c.source = nullptr;
	delete c.spaceScene;
	c.spaceScene = nullptr;
	delete c.spaceActorModels;
	c.spaceActorModels = nullptr;
	c.spaceSkyModel = 0;
	c.spaceBeamShader = 0;
	c.buf = nullptr;
	if ( c.hSFX ) {
		S_CIN_StopSound( c.hSFX );
		c.hSFX = 0;
	}
	CIN_TeardownTimelineAndStems( c );
	c.status = FMV_EOF;
	if ( c.alterGameState ) {
		cls.state = CA_DISCONNECTED;
		if ( sPlayingFromOpeningQueue && !sOpeningMovieQueue.empty() ) {
			std::string next = std::move( sOpeningMovieQueue.front() );
			sOpeningMovieQueue.pop_front();
			Cbuf_ExecuteText( EXEC_APPEND, va( "cinematic %s\n", next.c_str() ) );
		} else {
			sPlayingFromOpeningQueue = false;
			sOpeningMovieQueue.clear();
			const char *s = Cvar_VariableString( "nextmap" );
			if ( s[0] ) {
				Cbuf_ExecuteText( EXEC_APPEND, va( "%s\n", s ) );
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
	if ( c.shader && std::llabs( thisTime - c.lastTime ) > 100LL * DF3_USEC_PER_MSEC ) {
		c.startTime += thisTime - c.lastTime;
	}
	c.lastTime = thisTime;

	const int64_t movieTimeUs = CIN_ComputeMovieTimeUs( c, thisTime );
	if ( c.spaceScene ) {
		c.spaceTimeMs = movieTimeUs / DF3_USEC_PER_MSEC;
		CIN_AdvanceTimeline( c, movieTimeUs );
		if ( c.spaceTimeMs >= c.spaceScene->durationMs ) {
			if ( c.holdAtEnd ) {
				c.spaceTimeMs = c.spaceScene->durationMs;
				c.status = FMV_IDLE;
			} else if ( c.looping ) {
				c.startTime = thisTime;
				c.spaceTimeMs = 0;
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

	// CIN-01: Prefer native real-time 3D engine space cutscene when cinematics/<name>.dfscript exists.
	df3::cin::SpaceScene parsedSpace;
	if ( CIN_TryLoadSpaceScene( arg, parsedSpace ) ) {
		c.spaceScene = new df3::cin::SpaceScene( std::move( parsedSpace ) );
		c.spaceSkyModel = c.spaceScene->skydome.empty() ? 0 : re.RegisterModel( c.spaceScene->skydome.c_str() );
		c.spaceActorModels = new std::vector<qhandle_t>();
		c.spaceActorModels->reserve( c.spaceScene->actors.size() );
		for ( const auto &a : c.spaceScene->actors ) {
			c.spaceActorModels->push_back( re.RegisterModel( a.model.c_str() ) );
		}
		c.spaceBeamShader = re.RegisterShader( "altphaserbeam01" );
		if ( !c.spaceBeamShader ) c.spaceBeamShader = re.RegisterShader( "beam-ctf-wide-blue" );
		if ( !c.spaceBeamShader ) c.spaceBeamShader = re.RegisterShader( "phaserbeam01" );
		if ( !c.spaceBeamShader ) c.spaceBeamShader = re.RegisterShader( "white" );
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
		Con_Close();
		if ( !c.silent && !c.spaceScene->audio.empty() ) {
			S_RawReset();
			c.decoupledAudio = S_CinAudioStart( "", c.spaceScene->audio.c_str(), "" );
		}
		Com_Printf( "CIN-01: playing real-time 3D scene '%s' (%lld ms, %zu ship(s), audio=%d)\n",
			c.spaceScene->id.c_str(), (long long)c.spaceScene->durationMs,
			c.spaceScene->actors.size(), (int)c.decoupledAudio );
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

	// CIN-13: while skipping a cutscene, skip any scripted in-game video instead
	// of resetting skippingCinematic and stopping at the video boundary.
	if ( qbInGame && DF3_ShouldSkipQueuedVideo( Cvar_VariableIntegerValue( "skippingCinematic" ) != 0 ) )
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
	if ( argNum == 2 )
		Field_CompleteFilename( "video", "webm", qtrue, qfalse );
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

		if (CL_IsRunningInGameCinematic() && Status == FMV_IDLE && !cinTable[CL_handle].holdAtEnd && !cinTable[CL_handle].holdAtStart)
		{
			SCR_StopCinematic();	// change ROQ from FMV_IDLE to FMV_EOF, and clear some other vars
		}
	}
}

void SCR_StopCinematic( qboolean bAllowRefusal /* = qfalse */ )
{
	const qboolean wasInGame = CL_IsRunningInGameCinematic();

	if ( bAllowRefusal )
	{
		// Only apply the short playback refusal when hold-to-skip is disabled (0 ms);
		// holding for cl_cinematicSkipHold already prevents accidental taps.
		if ( cl_cinematicSkipHold && cl_cinematicSkipHold->integer <= 0
			&& ( CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES )
			&& cls.realtime < CL_iPlaybackStartTime + 1200LL * DF3_USEC_PER_MSEC )
		{
			return;
		}
	}

	if ( wasInGame )
	{
		Com_DPrintf("In-game Cinematic Stopped\n");
	}

	// CIN-13: player-initiated skip (bAllowRefusal) ends the entire video chain
	// (including standby/text-crawl follow-ups) and latches skippingCinematic=1 so
	// an immediately-following scripted camera cutscene is skipped too.
	if ( bAllowRefusal )
	{
		sPlayingFromOpeningQueue = false;
		sOpeningMovieQueue.clear();
		CL_RmlCrawlStop();
		if ( CL_handle >= 0 && CL_handle < MAX_VIDEO_HANDLES )
		{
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
		if ( wasInGame )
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


