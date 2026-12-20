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

// cg_effects.c -- these functions generate localentities

// ARC-60. One copy for both games. The include names its directory, which is
// what makes it findable from either game's build without an #ifdef (CI-27,
// CI-33): each game's cgame directory is an include root and carries its own
// common_headers.h. Outcast's names cg_local.h, g_local.h, g_functions.h and
// b_local.h directly; Academy's reaches the same four through its cg_headers.h.
#include "cgame/common_headers.h"

#include "cgame/cg_media.h"
#include "cgame/cg_physics_debris.h"

#if !defined(FX_SCHEDULER_H_INC)
	#include "cgame/FxScheduler.h"
#endif

/*
====================
CG_MakeExplosion
====================
*/
/*
localEntity_t *CG_MakeExplosion( vec3_t origin, vec3_t dir,
								qhandle_t hModel, int numFrames, qhandle_t shader,
								int msec, qboolean isSprite, float scale, int flags )
{
	float			ang = 0;
	localEntity_t	*ex;
	int				offset;
	vec3_t			tmpVec, newOrigin;

	if ( msec <= 0 ) {
		CG_Error( "CG_MakeExplosion: msec = %i", msec );
	}

	// skew the time a bit so they aren't all in sync
	offset = Q_irand( 0, 32767 ) & 63;

	ex = CG_AllocLocalEntity();
	if ( isSprite ) {
		ex->leType = LE_SPRITE_EXPLOSION;
		ex->refEntity.rotation = Q_irand( 0, 32767 ) % 360;
		ex->radius = scale;
		VectorScale( dir, 16, tmpVec );
		VectorAdd( tmpVec, origin, newOrigin );
	} else {
		ex->leType = LE_EXPLOSION;
		VectorCopy( origin, newOrigin );

		// set axis with random rotate when necessary
		if ( !dir )
		{
			AxisClear( ex->refEntity.axis );
		}
		else
		{
			if ( !(flags & LEF_NO_RANDOM_ROTATE) )
				ang = Q_irand( 0, 32767 ) % 360;
			VectorCopy( dir, ex->refEntity.axis[0] );
			RotateAroundDirection( ex->refEntity.axis, ang );
		}
	}

	ex->startTime = cg.time - offset;
	ex->endTime = ex->startTime + msec;

	// bias the time so all shader effects start correctly
	ex->refEntity.shaderTime = ex->startTime / 1000.0f;

	ex->refEntity.hModel = hModel;
	ex->refEntity.customShader = shader;
	ex->lifeRate = (float)numFrames / msec;
	ex->leFlags = flags;

	//Scale the explosion
	if (scale != 1) {
		ex->refEntity.nonNormalizedAxes = qtrue;

		VectorScale( ex->refEntity.axis[0], scale, ex->refEntity.axis[0] );
		VectorScale( ex->refEntity.axis[1], scale, ex->refEntity.axis[1] );
		VectorScale( ex->refEntity.axis[2], scale, ex->refEntity.axis[2] );
	}
	// set origin
	VectorCopy ( newOrigin, ex->refEntity.origin);
	VectorCopy ( newOrigin, ex->refEntity.oldorigin );

	ex->color[0] = ex->color[1] = ex->color[2] = 1.0;

	return ex;
}
*/
// When calling this version, just pass in a zero for the flags
//localEntity_t *CG_MakeExplosion( vec3_t origin, vec3_t dir,
//								qhandle_t hModel, int numFrames, qhandle_t shader,
//								int msec, qboolean isSprite, float scale ) {
//	return CG_MakeExplosion( origin, dir, hModel, numFrames, shader, msec, isSprite, scale, 0 );
//}

/*
====================
CG_AddTempLight
====================
*/
localEntity_t *CG_AddTempLight( vec3_t origin, float scale, vec3_t color, int64_t duration )
{
	localEntity_t	*ex;

	if ( duration <= 0 ) {
		CG_Error( "CG_AddTempLight: duration = %i", DF3_UsToMs( duration ) );
	}

	ex = CG_AllocLocalEntity();

	ex->leType = LE_LIGHT;

	ex->startTime = cg.time;
	ex->endTime = ex->startTime + duration;

	// set origin
	VectorCopy ( origin, ex->refEntity.origin);
	VectorCopy ( origin, ex->refEntity.oldorigin );

	VectorCopy( color, ex->lightColor );
	ex->light = scale;

	return ex;
}

/*
-------------------------
CG_ExplosionEffects

Used to find the player and shake the camera if close enough
intensity ranges from 1 (minor tremble) to 16 (major quake)
-------------------------
*/

void CG_ExplosionEffects( vec3_t origin, float intensity, int radius, int64_t time )
{
	//FIXME: When exactly is the vieworg calculated in relation to the rest of the frame?s

	vec3_t	dir;
	float	dist, intensityScale;
	float	realIntensity;

	VectorSubtract( cg.refdef.vieworg, origin, dir );
	dist = VectorNormalize( dir );

	//Use the dir to add kick to the explosion

	if ( dist > radius )
		return;

	intensityScale = 1 - ( dist / (float) radius );
	realIntensity = intensity * intensityScale;

	CGCam_Shake( realIntensity, time );
}


/*
-------------------------
CG_SurfaceExplosion

Adds an explosion to a surface
-------------------------
*/

/*
#define NUM_SPARKS		12
#define NUM_PUFFS		1
#define NUM_EXPLOSIONS	4

void CG_SurfaceExplosion( vec3_t origin, vec3_t normal, float radius, float shake_speed, qboolean smoke )
{
	localEntity_t	*le;
	//FXTrail			*particle;
	vec3_t			direction, new_org;
	vec3_t			velocity		= { 0, 0, 0 };
	vec3_t			temp_org, temp_vel;
	float			scale, dscale;
	int				i, numSparks;

	//Sparks
	numSparks = 16 + (Q_flrand(0.0f, 1.0f) * 16.0f);

	for ( i = 0; i < numSparks; i++ )
	{
		scale = 0.25f + (Q_flrand(0.0f, 1.0f) * 2.0f);
		dscale = -scale*0.5;

		particle = FX_AddTrail( origin,
								NULL,
								NULL,
								32.0f,
								-64.0f,
								scale,
								-scale,
								1.0f,
								0.0f,
								0.25f,
								4000.0f,
								cgs.media.sparkShader,
								Q_irand( 0, 32767 ) & FXF_BOUNCE);
		if ( particle == NULL )
			return;

		FXE_Spray( normal, 500, 150, 1.0f, 768 + (Q_irand( 0, 32767 ) & 255), (FXPrimitive *) particle );
	}

	//Smoke
	//Move this out a little from the impact surface
	VectorMA( origin, 4, normal, new_org );
	VectorSet( velocity, 0.0f, 0.0f, 16.0f );

	for ( i = 0; i < 4; i++ )
	{
		VectorSet( temp_org, new_org[0] + (Q_flrand(-1.0f, 1.0f) * 16.0f), new_org[1] + (Q_flrand(-1.0f, 1.0f) * 16.0f), new_org[2] + (Q_flrand(0.0f, 1.0f) * 4.0f) );
		VectorSet( temp_vel, velocity[0] + (Q_flrand(-1.0f, 1.0f) * 8.0f), velocity[1] + (Q_flrand(-1.0f, 1.0f) * 8.0f), velocity[2] + (Q_flrand(-1.0f, 1.0f) * 8.0f) );

		FX_AddSprite(	temp_org,
						temp_vel,
						NULL,
						64.0f + (Q_flrand(0.0f, 1.0f) * 32.0f),
						16.0f,
						1.0f,
						0.0f,
						20.0f + (Q_flrand(-1.0f, 1.0f) * 90.0f),
						0.5f,
						1500.0f,
						cgs.media.smokeShader, FXF_USE_ALPHA_CHAN );
	}

	//Core of the explosion

	//Orient the explosions to face the camera
	VectorSubtract( cg.refdef.vieworg, origin, direction );
	VectorNormalize( direction );

	//Tag the last one with a light
	le = CG_MakeExplosion( origin, direction, cgs.media.explosionModel, 6, cgs.media.surfaceExplosionShader, 500, qfalse, radius * 0.02f + (Q_flrand(0.0f, 1.0f) * 0.3f) );
	le->light = 150;
	VectorSet( le->lightColor, 0.9f, 0.8f, 0.5f );

	for ( i = 0; i < NUM_EXPLOSIONS-1; i ++)
	{
		VectorSet( new_org, (origin[0] + (16 + (Q_flrand(-1.0f, 1.0f) * 8))*Q_flrand(-1.0f, 1.0f)), (origin[1] + (16 + (Q_flrand(-1.0f, 1.0f) * 8))*Q_flrand(-1.0f, 1.0f)), (origin[2] + (16 + (Q_flrand(-1.0f, 1.0f) * 8))*Q_flrand(-1.0f, 1.0f)) );
		le = CG_MakeExplosion( new_org, direction, cgs.media.explosionModel, 6, cgs.media.surfaceExplosionShader, 300 + (Q_irand( 0, 32767 ) & 99), qfalse, radius * 0.05f + (Q_flrand(-1.0f, 1.0f) *0.3f) );
	}

	//Shake the camera
	CG_ExplosionEffects( origin, shake_speed, 350, 750 );

	// The level designers wanted to be able to turn the smoke spawners off.  The rationale is that they
	//	want to blow up catwalks and such that fall down...when that happens, it shouldn't really leave a mark
	//	and a smoke spewer at the explosion point...
	if ( smoke )
	{
		VectorMA( origin, -8, normal, temp_org );
//		FX_AddSpawner( temp_org, normal, NULL, NULL, 100, Q_flrand(0.0f, 1.0f)*25.0f, 5000.0f, (void *) CG_SmokeSpawn );

		//Impact mark
		//FIXME: Replace mark
		//CG_ImpactMark( cgs.media.burnMarkShader, origin, normal, Q_flrand(0.0f, 1.0f)*360, 1,1,1,1, qfalse, 8, qfalse );
	}
}
*/
/*
-------------------------
CG_MiscModelExplosion

Adds an explosion to a misc model breakables
-------------------------
*/

void CG_MiscModelExplosion( vec3_t mins, vec3_t maxs, int size, material_t chunkType )
{
	vec3_t	mid;
	const char *effect = nullptr;

	VectorAdd( mins, maxs, mid );
	VectorScale( mid, 0.5f, mid );

	switch( chunkType )
	{
	case MAT_GLASS:
	case MAT_GLASS_METAL:
		effect = "chunks/glassbreak";
		break;
	case MAT_ELECTRICAL:
	case MAT_ELEC_METAL:
		effect = "chunks/sparkexplode";
		break;
	case MAT_METAL:
	case MAT_METAL2:
	case MAT_METAL3:
	case MAT_CRATE1:
	case MAT_CRATE2:
		effect = "chunks/metalexplode";
		break;
	case MAT_GRATE1:
		effect = "chunks/grateexplode";
		break;
	case MAT_ROPE:
		effect = "chunks/ropebreak";
		break;
	case MAT_WHITE_METAL:
	case MAT_DRK_STONE:
	case MAT_LT_STONE:
	case MAT_GREY_STONE:
		effect = ( size == 2 ) ? "chunks/rockbreaklg" : "chunks/rockbreakmed";
		break;
	default:
		break;
	}

	if ( !effect )
	{
		return;
	}

	// Retail chunk explosion .efx files have no Light primitive; add a transient
	// flash for explosive/electrical breakables so exploding crates/consoles light rooms.
	if ( chunkType == MAT_ELECTRICAL || chunkType == MAT_ELEC_METAL ||
		 chunkType == MAT_METAL || chunkType == MAT_METAL2 || chunkType == MAT_METAL3 ||
		 chunkType == MAT_CRATE1 || chunkType == MAT_CRATE2 || chunkType == MAT_GLASS_METAL )
	{
		vec3_t lightOrg;
		vec3_t startCol;
		vec3_t endCol = { 0.0f, 0.0f, 0.0f };
		VectorSet( lightOrg, mid[0], mid[1], mid[2] + 8.0f );
		if ( chunkType == MAT_ELECTRICAL || chunkType == MAT_ELEC_METAL )
		{
			VectorSet( startCol, 0.45f, 0.78f, 1.0f );
		}
		else
		{
			VectorSet( startCol, 1.0f, 0.58f, 0.20f );
		}
		FX_AddLight( lightOrg, 200.0f + 55.0f * (float)size, 0.0f, 0.0,
			startCol, endCol, 0.0, DF3_MsToUs( 220 ), FX_SIZE_LINEAR | FX_RGB_LINEAR );
	}

	// PHY-12: Replace legacy 2003 flat chunk sprites with 3D Jolt physical explosion debris,
	// sparks, and smoke (keep original rope/electrical accent effects).
	vec3_t upNormal = { 0.0f, 0.0f, 1.0f };
	vec3_t extents;
	VectorSubtract( maxs, mins, extents );
	const float radius = std::max( VectorLength( extents ) * 0.5f, 16.0f );
	const float intensity = 0.75f + 0.35f * static_cast<float>( std::max( size, 1 ) );
	const bool isHot = ( chunkType == MAT_ELECTRICAL || chunkType == MAT_ELEC_METAL ||
	                     chunkType == MAT_METAL || chunkType == MAT_METAL2 || chunkType == MAT_METAL3 ||
	                     chunkType == MAT_CRATE1 || chunkType == MAT_CRATE2 || chunkType == MAT_GLASS_METAL );
	const int pieceCount = std::clamp( 8 + size * 6, 8, 28 );
	if ( chunkType == MAT_ROPE )
	{
		theFxScheduler.RegisterEffect( effect );
		theFxScheduler.PlayEffect( effect, mid, upNormal );
	}
	else
	{
		CG_PhysicsDebris_SpawnExplosion( mid, upNormal, radius, intensity, chunkType, isHot, pieceCount );
		if ( chunkType == MAT_ELECTRICAL || chunkType == MAT_ELEC_METAL )
		{
			theFxScheduler.RegisterEffect( effect );
			theFxScheduler.PlayEffect( effect, mid, upNormal );
		}
	}
}

/*
-------------------------
CG_Chunks

Fun chunk spewer
-------------------------
*/

void CG_Chunks( int owner, vec3_t origin, const vec3_t normal, const vec3_t mins, const vec3_t maxs,
						float speed, int numChunks, material_t chunkType, int customChunk, float baseScale, int customSound )
{
	float			speedMod = 1.0f;

	if ( chunkType == MAT_NONE )
	{
		// Well, we should do nothing
		return;
	}

	if ( customSound )
	{
		if ( cgs.sound_precache[customSound] )
		{
			cgi_S_StartSound( nullptr, owner, CHAN_BODY, cgs.sound_precache[customSound] );
		}
	}
	switch( chunkType )
	{
	case MAT_GLASS:
		if ( !customSound )
		{
			cgi_S_StartSound( nullptr, owner, CHAN_BODY, cgs.media.glassChunkSound );
		}
		break;
	case MAT_GRATE1:
		if ( !customSound )
		{
			cgi_S_StartSound( nullptr, owner, CHAN_BODY, cgs.media.grateSound );
		}
		break;
	case MAT_ELECTRICAL:// (sparks)
		if ( !customSound )
		{
			cgi_S_StartSound( nullptr, owner, CHAN_BODY, cgi_S_RegisterSound (va("sound/ambience/spark%d.wav", Q_irand(1, 6))) );
		}
		return;
	case MAT_DRK_STONE:
	case MAT_LT_STONE:
	case MAT_GREY_STONE:
	case MAT_WHITE_METAL:
		if ( !customSound )
		{
			cgi_S_StartSound( nullptr, owner, CHAN_BODY, cgs.media.rockBreakSound );
		}
		speedMod = 0.65f;
		break;
	case MAT_GLASS_METAL:
		if ( !customSound )
		{
			cgi_S_StartSound( nullptr, owner, CHAN_BODY, cgs.media.glassChunkSound );
		}
		break;
	case MAT_CRATE1:
	case MAT_CRATE2:
		if ( !customSound )
		{
			cgi_S_StartSound( nullptr, owner, CHAN_BODY, cgs.media.crateBreakSound[Q_irand(0,1)] );
		}
		break;
	case MAT_METAL:
	case MAT_METAL2:
	case MAT_METAL3:
	case MAT_ELEC_METAL:
		if ( !customSound )
		{
			cgi_S_StartSound( nullptr, owner, CHAN_BODY, cgs.media.chunkSound );
		}
		speedMod = 0.85f;
		break;
	case MAT_ROPE:
		return;
	default:
		break;
	}

	if ( baseScale <= 0.0f )
	{
		baseScale = 1.0f;
	}

	// PHY-12: Spawn client-side JoltPhysics 3D tumbling debris (zero server/save impact).
	CG_PhysicsDebris_SpawnChunks(
		origin, normal, mins, maxs,
		speed * speedMod, numChunks, chunkType, customChunk, baseScale );
}

void CG_TestLine( vec3_t start, vec3_t end, int64_t time, unsigned int color, int radius )
{
	localEntity_t	*le;
	refEntity_t		*re;

	le = CG_AllocLocalEntity();
	le->leType = LE_LINE;
	le->startTime = cg.time;
	le->endTime = cg.time + time;
	le->lifeRate = 1.0f / DF3_UsToMsF( le->endTime - le->startTime );

	re = &le->refEntity;
	VectorCopy( start, re->origin );
	VectorCopy( end, re->oldorigin);
	re->shaderTime = DF3_UsToSecF( cg.time );

	re->reType = RT_LINE;
	re->radius = 0.5*radius;
	re->customShader = cgs.media.whiteShader; //trap_R_RegisterShaderNoMip("textures/colombia/canvas_doublesided");

	re->shaderTexCoord[0] = re->shaderTexCoord[1] = 1.0f;

	if (color==0)
	{
		re->shaderRGBA[0] = re->shaderRGBA[1] = re->shaderRGBA[2] = re->shaderRGBA[3] = 0xff;
	}
	else
	{
		re->shaderRGBA[0] = color & 0xff;
		color >>= 8;
		re->shaderRGBA[1] = color & 0xff;
		color >>= 8;
		re->shaderRGBA[2] = color & 0xff;
//		color >>= 8;
//		re->shaderRGBA[3] = color & 0xff;
		re->shaderRGBA[3] = 0xff;
	}

	le->color[3] = 1.0;
}

//----------------------------
//
// Breaking Glass Technology
//
//----------------------------

// MIG-11: Modern 3D breaking glass backed by PHY-12 JoltPhysics shard prisms and FX-17 instancing.
void CG_ResetEffectsState( void )
{
	CG_PhysicsDebris_Reset();
}

void CG_DoGlass( vec3_t verts[4], vec3_t normal, vec3_t dmgPt, vec3_t dmgDir, float dmgRadius )
{
	cgi_S_StartSound( dmgPt, -1, CHAN_AUTO, cgi_S_RegisterSound( "sound/effects/glassbreak1.wav" ) );
	CG_PhysicsDebris_SpawnGlassShatter( verts, normal, dmgPt, dmgDir, dmgRadius );
}

/*
=================
CG_Seeker
=================
*/
/*void CG_Seeker( centity_t *cent )
{
	refEntity_t	re;

	vec3_t	seekerOrg, viewAng;
	float	angle, c;

	// must match cg_effects ( CG_Seeker ) & g_weapon ( SeekerAcquiresTarget ) & cg_weapons ( CG_FireSeeker )
	angle = cg.time * 0.004f;
	c = cos( angle );

	seekerOrg[0] = cent->lerpOrigin[0] + 18 * c;
	seekerOrg[1] = cent->lerpOrigin[1] + 18 * sin(angle);
	seekerOrg[2] = cent->lerpOrigin[2] + cg.predicted_player_state.viewheight + 8 + (3 * cos(cg.time * 0.001));

	memset( &re, 0, sizeof( re ) );

	re.reType = RT_MODEL;
	VectorCopy( seekerOrg, re.origin);
	re.hModel = cgi_R_RegisterModel( "models/items/remote.md3" );

	VectorCopy( cent->lerpAngles, viewAng ); // so the seeker faces the same direction the player is
	viewAng[PITCH] = -90; // but, we don't want the seeker facing up or down, always horizontal
	viewAng[YAW] += c * 15.f;

	AnglesToAxis( viewAng, re.axis );
	VectorScale( re.axis[0], 0.5f, re.axis[0] );
	VectorScale( re.axis[1], 0.5f, re.axis[1] );
	VectorScale( re.axis[2], 0.5f, re.axis[2] );
	re.nonNormalizedAxes = qtrue;

	cgi_R_AddRefEntityToScene( &re );
}
*/
//------------------------------------------------------------------------------------------
void CG_DrawTargetBeam( vec3_t start, vec3_t end, vec3_t norm, const char *beamFx, const char *impactFx )
{
	int				handle = 0;
	vec3_t			dir;
	SEffectTemplate	*temp;

	// overriding the effect, so give us a copy first
	temp = theFxScheduler.GetEffectCopy( beamFx, &handle );

	VectorSubtract( start, end, dir );
	VectorNormalize( dir );

	if ( temp )
	{
		// have a copy, so get the line element out of there
		CPrimitiveTemplate *prim = theFxScheduler.GetPrimitiveCopy( temp, "beam" );

		if ( prim )
		{
			// we have the primitive, so modify the endpoint
			prim->mOrigin2X.SetRange( end[0], end[0] );
			prim->mOrigin2Y.SetRange( end[1], end[1] );
			prim->mOrigin2Z.SetRange( end[2], end[2] );

			// have a copy, so get the line element out of there
			CPrimitiveTemplate *glowPrim = theFxScheduler.GetPrimitiveCopy( temp, "glow" );

			// glow is not required
			if ( glowPrim )
			{
				// we have the primitive, so modify the endpoint
				glowPrim->mOrigin2X.SetRange( end[0], end[0] );
				glowPrim->mOrigin2Y.SetRange( end[1], end[1] );
				glowPrim->mOrigin2Z.SetRange( end[2], end[2] );
			}

			// play the modified effect
			theFxScheduler.PlayEffect( handle, start, dir );
		}
	}

	if ( impactFx )
	{
		theFxScheduler.PlayEffect( impactFx, end, norm );
	}
}

void CG_PlayEffectBolted( const char *fxName, const int modelIndex, const int boltIndex, const int entNum, vec3_t origin, int64_t iLoopTime, const bool isRelative )
{
	vec3_t	axis[3];//FIXME: shouldn't this be initialized to something?  It isn't in the EV_PLAY_EFFECT call... irrelevant?
	int		boltInfo;

	//pack the data into boltInfo as if we were going to send it over the network
	gi.G2API_AttachEnt(&boltInfo,
						&g_entities[entNum].ghoul2[modelIndex],
						boltIndex,
						entNum,
						modelIndex);
	//send direcly to FX scheduler
	theFxScheduler.PlayEffect( fxName,
								origin,
								axis,
								boltInfo,
								-1,
								false,
								iLoopTime,
								isRelative );	//iLoopTime 0 = not looping, 1 for infinite, else duration
}

void CG_PlayEffectIDBolted( const int fxID, const int modelIndex, const int boltIndex, const int entNum, vec3_t origin, int64_t iLoopTime, const bool isRelative )
{
	const char *fxName = CG_LevelState( df3StateSlot::Effects, fxID );
	CG_PlayEffectBolted( fxName, modelIndex, boltIndex, entNum, origin, iLoopTime, isRelative );
}

void CG_PlayEffectOnEnt( const char *fxName, const int clientNum, vec3_t origin, const vec3_t fwd )
{
	vec3_t		temp, axis[3];

	// Assume angles, we'll do a cross product to finish up
	VectorCopy( fwd, axis[0] );
	MakeNormalVectors( fwd, axis[1], temp );
	CrossProduct( axis[0], axis[1], axis[2] );
	//call FX scheduler directly
	theFxScheduler.PlayEffect( fxName, origin, axis, -1, clientNum, false );
}

void CG_PlayEffectIDOnEnt( const int fxID, const int clientNum, vec3_t origin, const vec3_t fwd )
{
	const char *fxName = CG_LevelState( df3StateSlot::Effects, fxID );
	CG_PlayEffectOnEnt( fxName, clientNum, origin, fwd );
}

void CG_PlayEffect( const char *fxName, vec3_t origin, const vec3_t fwd )
{
	vec3_t	temp, axis[3];

	// Assume angles, we'll do a cross product to finish up
	VectorCopy( fwd, axis[0] );
	MakeNormalVectors( fwd, axis[1], temp );
	CrossProduct( axis[0], axis[1], axis[2] );
	//call FX scheduler directly
	theFxScheduler.PlayEffect( fxName, origin, axis, -1, -1, false );
}

void CG_PlayEffectID( const int fxID, vec3_t origin, const vec3_t fwd )
{
	const char *fxName = CG_LevelState( df3StateSlot::Effects, fxID );
	CG_PlayEffect( fxName, origin, fwd );
}
