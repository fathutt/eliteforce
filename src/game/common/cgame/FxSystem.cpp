/*
===========================================================================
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

#include "cgame/common_headers.h"

#if !defined(FX_SCHEDULER_H_INC)
	#include "cgame/FxScheduler.h"
#endif

#include "cgame/cg_media.h"	//for cgs.model_draw for G2

extern vmCvar_t	fx_debug;
extern vmCvar_t	fx_freeze;

extern void CG_ExplosionEffects( vec3_t origin, float intensity, int radius, int64_t time );

// Stuff for the FxHelper
//------------------------------------------------------
void SFxHelper::Init()
{
	mTime = 0;
	mBoltCacheFrame = 0;
	mBoltCache.Reset();
}

//------------------------------------------------------
void SFxHelper::Print( const char *msg, ... )
{
#ifndef FINAL_BUILD

	va_list		argptr;
	char		text[1024];

	va_start( argptr, msg );
	Q_vsnprintf (text, sizeof(text), msg, argptr);
	va_end( argptr );

	gi.Printf( text );

#endif
}

//------------------------------------------------------
void SFxHelper::AdjustTime( int64_t frameTime )
{
	mBoltCache.BeginFrame( ++mBoltCacheFrame );
	if ( fx_freeze.integer || ( frameTime <= 0 ))
	{
		// Allow no time progression when we are paused.
		mFrameTime = 0;
		mFloatFrameTime = 0.0f;
	}
	else
	{
		if ( !cg_paused.integer )
		{
			if ( frameTime > DF3_MsToUs( 300 ) ) // hack for returning from paused and time bursts
			{
				frameTime = DF3_MsToUs( 300 );
			}

			mFrameTime = frameTime;
			mFloatFrameTime = DF3_UsToSecF( mFrameTime );
			mTime += mFrameTime;
		}
	}
}

//------------------------------------------------------
int SFxHelper::OpenFile( const char *file, fileHandle_t *fh, int mode )
{
//	char path[256];

//	Com_sprintf( path, "%s/%s", FX_FILE_PATH, file );
	return cgi_FS_FOpenFile( file, fh, FS_READ );
}

//------------------------------------------------------
int SFxHelper::ReadFile( void *data, int len, fileHandle_t fh )
{
	return cgi_FS_Read( data, len, fh );
}

//------------------------------------------------------
void SFxHelper::CloseFile( fileHandle_t fh )
{
	cgi_FS_FCloseFile( fh );
}

//------------------------------------------------------
void SFxHelper::PlaySound( const vec3_t org, int entityNum, int entchannel, int sfxHandle )
{
	cgi_S_StartSound( org, entityNum, entchannel, sfxHandle );
}

//------------------------------------------------------
void SFxHelper::PlayLocalSound( int sfxHandle, int channelNum )
{
	cgi_S_StartLocalSound(sfxHandle, channelNum);
}

//------------------------------------------------------
void SFxHelper::Trace( trace_t *tr, vec3_t start, vec3_t min, vec3_t max,
						vec3_t end, int skipEntNum, int flags )
{
	CG_Trace( tr, start, min, max, end, skipEntNum, flags );
}

void SFxHelper::G2Trace( trace_t *tr, vec3_t start, vec3_t min, vec3_t max,
						vec3_t end, int skipEntNum, int flags )
{
	//CG_Trace( tr, start, min, max, end, skipEntNum, flags, G2_COLLIDE );
	gi.trace(tr, start, nullptr, nullptr, end, skipEntNum, flags, G2_COLLIDE, 0);
}

//------------------------------------------------------
void SFxHelper::AddFxToScene( refEntity_t *ent )
{
	cgi_R_AddRefEntityToScene( ent );
}

//------------------------------------------------------
int SFxHelper::RegisterShader( std::span< const char > shader )
{
	// TODO: it would be nice to change the ABI here to allow for passing of string views
	return cgi_R_RegisterShader( std::string( shader.begin(), shader.end() ).c_str() );
}

//------------------------------------------------------
int SFxHelper::RegisterSound( std::span< const char > sound )
{
	// TODO: it would be nice to change the ABI here to allow for passing of string views
	return cgi_S_RegisterSound( std::string( sound.begin(), sound.end() ).c_str() );
}

//------------------------------------------------------
int SFxHelper::RegisterModel( std::span< const char > model )
{
	return cgi_R_RegisterModel( std::string( model.begin(), model.end() ).c_str() );
}

//------------------------------------------------------
void SFxHelper::AddLightToScene( vec3_t org, float radius, float red, float green, float blue )
{
	cgi_R_AddLightToScene( org, radius, red, green, blue );
}

//------------------------------------------------------
void SFxHelper::AddPolyToScene( int shader, int count, polyVert_t *verts )
{
	cgi_R_AddPolyToScene( shader, count, verts );
}

//------------------------------------------------------
void SFxHelper::CameraShake( vec3_t origin, float intensity, int radius, int64_t time )
{
	CG_ExplosionEffects( origin, intensity, radius, time );
}

//------------------------------------------------------
int SFxHelper::GetOriginAxisFromBolt(const centity_t &cent, int modelNum, int boltNum, vec3_t /*out*/origin, vec3_t /*out*/axis[3])
{
	if ((cg.time-cent.snapShotTime) > DF3_MsToUs( 200 ))
	{ //you were added more than 200ms ago, so I say you are no longer valid/in our snapshot.
		return 0;
	}

	if ( !cent.gent )
	{
		return 0;
	}

	// FX-18 / GPU-03: cache bolt transform once per unique (entity, model, bolt) per frame.
	dffx::Vec3 cachedOrg{};
	dffx::Mat3 cachedAxis{};
	const bool ok = mBoltCache.ResolveWith(
		cent.currentState.number, modelNum, boltNum,
		[&]( int32_t, int32_t mdl, int32_t bolt, dffx::Vec3 &outOrg, dffx::Mat3 &outAxis ) -> bool {
			mdxaBone_t boltMatrix;
			vec3_t G2Angles = { cent.lerpAngles[0], cent.lerpAngles[1], cent.lerpAngles[2] };
			if ( cent.currentState.eType == ET_PLAYER )
			{//players use cent.renderAngles
				VectorCopy( cent.renderAngles, G2Angles );

				if ( cent.gent //has a game entity
					&& cent.gent->s.m_iVehicleNum != 0 //in a vehicle
					&& cent.gent->m_pVehicle //have a valid vehicle pointer
					&& cent.gent->m_pVehicle->m_pVehicleInfo->type != VH_FIGHTER //it's not a fighter
					&& cent.gent->m_pVehicle->m_pVehicleInfo->type != VH_SPEEDER //not a speeder
					)
				{
					G2Angles[PITCH] = 0;
					G2Angles[ROLL] = 0;
				}
			}

			const int doesBoltExist = gi.G2API_GetBoltMatrix( cent.gent->ghoul2, mdl,
				bolt, &boltMatrix, G2Angles,
				cent.lerpOrigin, cg.time, cgs.model_draw,
				cent.currentState.modelScale );
			if ( !doesBoltExist )
			{
				return false;
			}
			outOrg = { boltMatrix.matrix[0][3], boltMatrix.matrix[1][3], boltMatrix.matrix[2][3] };
			vec3_t tmpAxis[3];
			CG_BoltAxisFromMatrix( boltMatrix, tmpAxis );
			outAxis = dffx::Mat3::FromFloat3x3( tmpAxis );
			return true;
		},
		cachedOrg, cachedAxis );

	if ( !ok )
	{
		return 0;
	}
	cachedOrg.CopyTo( origin );
	cachedAxis.CopyTo( axis );
	return 1;
}