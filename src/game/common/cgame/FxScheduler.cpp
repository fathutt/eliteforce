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

#include "core/dfo_g2_types.h"

#if !defined(__Q_SHARED_H)
	#include "core/q_shared.h"
#endif

#include "cgame/cg_media.h"

#include "core/safe/string.h"
#include <cmath>
#include "core/saved_game_helper.h"
#include "core/saved_game_cstring.h"
#include "dffx/dffx_parser.h"

CFxScheduler	theFxScheduler;

//this is just because I don't want to have to add an mPortalEffect field to every actual effect.
bool gEffectsInPortal = false;

// Which effect the primitives being created belong to - read by FX_AddPrimitive
// and counted by fx_census (RG-26). Nought while nothing is being played.
int gFxCurrentId = 0;

extern vmCvar_t	fx_oneFrameTrails;

struct CFxCurrentId
{
	explicit CFxCurrentId( int id ) : mWas( gFxCurrentId ) { gFxCurrentId = id; }
	~CFxCurrentId() { gFxCurrentId = mWas; }
	int mWas;
};

// A scheduled effect is created later than it was played, and as what it was
// when it was played: one frame or not.
struct CFxOneFrameAs
{
	explicit CFxOneFrameAs( bool on ) : mWas( theFxScheduler.mOneFrame ) { theFxScheduler.mOneFrame = on; }
	~CFxOneFrameAs() { theFxScheduler.mOneFrame = mWas; }
	bool mWas;
};

// FX-18: dynamic looped-effect save staging (replaces fixed MAX_LOOPED_FX=32).
std::vector<sstring_t> g_vstrEffectsNeededPerSlot;
std::vector<SLoopedEffect> gLoopedEffects;

void FX_ResetSchedulerState( void )
{
	gEffectsInPortal = false;
	gFxCurrentId = 0;
	g_vstrEffectsNeededPerSlot.clear();
	gLoopedEffects.clear();
}
void CFxScheduler::FX_CopeWithAnyLoadedSaveGames(void)
{
	if ( !g_vstrEffectsNeededPerSlot.empty() || !gLoopedEffects.empty() )
	{
		mLoopedEffects = gLoopedEffects;
		const size_t count = std::min( mLoopedEffects.size(), g_vstrEffectsNeededPerSlot.size() );
		mLoopedEffects.resize( count );

		for ( size_t iFX = 0; iFX < count; iFX++ )
		{
			const char *psFX_Filename = g_vstrEffectsNeededPerSlot[iFX].c_str();
			if ( psFX_Filename[0] )
			{
				mLoopedEffects[iFX].mId = RegisterEffect( psFX_Filename );
				if ( mLoopedEffects[iFX].mLoopStopTime )
				{
					mLoopedEffects[iFX].mLoopStopTime -= mLoopedEffects[iFX].mNextTime;
				}
				mLoopedEffects[iFX].mNextTime = 0;
			}
			else
			{
				mLoopedEffects[iFX].mId = 0;
			}
		}

		g_vstrEffectsNeededPerSlot.clear();
		gLoopedEffects.clear();
	}
}

void FX_CopeWithAnyLoadedSaveGames(void)
{
	theFxScheduler.FX_CopeWithAnyLoadedSaveGames();
}

// for loadsave...
//
void FX_Read( void )
{
	theFxScheduler.LoadSave_Read();
}

// for loadsave...
//
void FX_Write( void )
{
	theFxScheduler.LoadSave_Write();
}

void CFxScheduler::LoadSave_Read()
{
	Clean();	// need to get rid of old pre-cache handles, or it thinks it has some older effects when it doesn't
	g_vstrEffectsNeededPerSlot.clear();
	gLoopedEffects.clear();

	df3::SavedGameHelper saved_game(
		::gi.saved_game);

	uint32_t count = 0;
	saved_game.read_chunk<uint32_t>(
		INT_ID('F', 'X', 'L', 'C'),
		count);

	if ( count > 65536u )
	{
		Com_Error( ERR_DROP, "CFxScheduler::LoadSave_Read: invalid looped FX count %u", count );
	}

	gLoopedEffects.resize( count );
	g_vstrEffectsNeededPerSlot.reserve( count );

	for ( uint32_t iFX = 0; iFX < count; iFX++ )
	{
		saved_game.read_chunk(
			INT_ID('F', 'X', 'L', 'E'),
			gLoopedEffects[iFX]);

		char sFX_Filename[MAX_QPATH];
		saved_game.read_chunk(
			INT_ID('F', 'X', 'F', 'N'),
			sFX_Filename);
		df3::sg_ensure_cstring(saved_game, sFX_Filename, static_cast<int>(sizeof(sFX_Filename)));
		g_vstrEffectsNeededPerSlot.push_back( sFX_Filename );
	}
}

void CFxScheduler::LoadSave_Write()
{
	df3::SavedGameHelper saved_game(
		::gi.saved_game);

	// Count active looped effects (FX-18: dynamic count, no fixed 32-slot array).
	uint32_t count = 0;
	for ( const SLoopedEffect &le : mLoopedEffects )
	{
		if ( le.mId )
		{
			++count;
		}
	}

	saved_game.write_chunk<uint32_t>(
		INT_ID('F', 'X', 'L', 'C'),
		count);

	for ( const SLoopedEffect &le : mLoopedEffects )
	{
		if ( !le.mId )
		{
			continue;
		}

		saved_game.write_chunk(
			INT_ID('F', 'X', 'L', 'E'),
			le);

		char sFX_Filename[MAX_QPATH];
		memset( sFX_Filename, 0, sizeof( sFX_Filename ) );
		for ( TEffectID::iterator it = mEffectIDs.begin(); it != mEffectIDs.end(); ++it )
		{
			if ( (*it).second == le.mId )
			{
				Q_strncpyz( sFX_Filename, (*it).first.c_str(), sizeof( sFX_Filename ) );
				break;
			}
		}

		saved_game.write_chunk(
			INT_ID('F', 'X', 'F', 'N'),
			sFX_Filename);
	}
}


//-----------------------------------------------------------
void CMediaHandles::operator=(const CMediaHandles &that )
{
	mMediaList.clear();

	for ( size_t i = 0; i < that.mMediaList.size(); i++ )
	{
		mMediaList.push_back( that.mMediaList[i] );
	}
}

//------------------------------------------------------
CFxScheduler::CFxScheduler()
{
	mEffectTemplates.emplace_back(); // slot 0 reserved as invalid ID
}

int CFxScheduler::ScheduleLoopedEffect( int id, int boltInfo, bool isPortal, int64_t iLoopTime, bool isRelative )
{
	assert( id );
	assert( boltInfo != -1 );

	size_t idx = mLoopedEffects.size();
	for ( size_t i = 0; i < mLoopedEffects.size(); i++ )	//see if it's already playing so we can just update it
	{
		if ( mLoopedEffects[i].mId == id &&
			 mLoopedEffects[i].mBoltInfo == boltInfo &&
			 mLoopedEffects[i].mPortalEffect == isPortal )
		{
			idx = i;
			break;
		}
	}

	if ( idx == mLoopedEffects.size() )	//didn't find it existing, so find a free spot
	{
		for ( size_t i = 0; i < mLoopedEffects.size(); i++ )
		{
			if ( !mLoopedEffects[i].mId )
			{
				idx = i;
				break;
			}
		}
	}

	if ( idx == mLoopedEffects.size() )
	{
		mLoopedEffects.emplace_back();
		memset( &mLoopedEffects.back(), 0, sizeof( SLoopedEffect ) );
	}

	mLoopedEffects[idx].mId = id;
	mLoopedEffects[idx].mBoltInfo = boltInfo;
	mLoopedEffects[idx].mPortalEffect = isPortal;
	mLoopedEffects[idx].mIsRelative = isRelative;
	mLoopedEffects[idx].mNextTime = theFxHelper.mTime + mEffectTemplates[id].mRepeatDelay;
	mLoopedEffects[idx].mLoopStopTime = (iLoopTime == 1 || iLoopTime == DF3_MsToUs( 1 )) ? 0 : theFxHelper.mTime + iLoopTime;
	return static_cast<int>( idx );
}

void CFxScheduler::StopEffect( const char *file, const int boltInfo, bool isPortal )
{
	char	sfile[MAX_QPATH];

	// Get an extenstion stripped version of the file
	COM_StripExtension( file, sfile, sizeof(sfile) );
	const int id = mEffectIDs[sfile];
#ifndef FINAL_BUILD
	if ( id == 0 )
	{
		theFxHelper.Print( "CFxScheduler::StopEffect- unregistered/non-existent effect: %s\n", sfile );
		return;
	}
#endif

	for ( size_t i = 0; i < mLoopedEffects.size(); i++ )
	{
		if ( mLoopedEffects[i].mId == id &&
			 mLoopedEffects[i].mBoltInfo == boltInfo &&
			 mLoopedEffects[i].mPortalEffect == isPortal )
		{
			memset( &mLoopedEffects[i], 0, sizeof( mLoopedEffects[i] ) );
			return;
		}
	}
#ifdef _DEBUG_FX
	theFxHelper.Print( "CFxScheduler::StopEffect- (%s) is not looping!\n", file);
#endif
}

void CFxScheduler::AddLoopedEffects()
{
	for ( size_t i = 0; i < mLoopedEffects.size(); i++ )
	{
		if ( mLoopedEffects[i].mId && mLoopedEffects[i].mNextTime < theFxHelper.mTime )
		{
			const int entNum = ( mLoopedEffects[i].mBoltInfo >> ENTITY_SHIFT ) & ENTITY_AND;
			if ( cg_entities[entNum].gent && cg_entities[entNum].gent->inuse )
			{// only play the looped effect when the ent is still inUse....
				//very important to send a zero looptime so as not to recursively add me
				PlayEffect( mLoopedEffects[i].mId, cg_entities[entNum].lerpOrigin, 0, mLoopedEffects[i].mBoltInfo, -1, mLoopedEffects[i].mPortalEffect, 0, mLoopedEffects[i].mIsRelative );
				mLoopedEffects[i].mNextTime = theFxHelper.mTime + mEffectTemplates[mLoopedEffects[i].mId].mRepeatDelay;
			}
			else
			{
				theFxHelper.Print( "CFxScheduler::AddLoopedEffects- entity was removed without stopping any looping fx it owned." );
				memset( &mLoopedEffects[i], 0, sizeof( mLoopedEffects[i] ) );
				continue;
			}
			if ( mLoopedEffects[i].mLoopStopTime && mLoopedEffects[i].mLoopStopTime < theFxHelper.mTime )	//time's up
			{//kill this entry
				memset( &mLoopedEffects[i], 0, sizeof( mLoopedEffects[i] ) );
			}
		}
	}
}

//-----------------------------------------------------------
void SEffectTemplate::operator=(const SEffectTemplate &that)
{
	mCopy = true;

	Q_strncpyz( mEffectName, that.mEffectName, sizeof(mEffectName) );

	mPrimitiveCount = that.mPrimitiveCount;
	mRepeatDelay = that.mRepeatDelay;
	mPrimitives.resize( static_cast<size_t>( mPrimitiveCount ) );

	for ( int i = 0; i < mPrimitiveCount; i++ )
	{
		mPrimitives[i] = new CPrimitiveTemplate;
		*(mPrimitives[i]) = *(that.mPrimitives[i]);
		// Mark use as a copy so that we know that we should be chucked when used up
		mPrimitives[i]->mCopy = true;
	}
}

//------------------------------------------------------
// Clean
//	Free up any memory we've allocated so we aren't leaking memory
//
// Input:
//	Whether to clean everything or just stop the playing (active) effects
//
// Return:
//	None
//
//------------------------------------------------------
void CFxScheduler::Clean(bool bRemoveTemplates /*= true*/, int idToPreserve /*= 0*/)
{
	int								i, j;
	TScheduledEffect::iterator		itr, next;

	// Ditch any scheduled effects
	itr = mFxSchedule.begin();

	while ( itr != mFxSchedule.end() )
	{
		next = itr;
		++next;

		mScheduledEffectsPool.Free (*itr);
		mFxSchedule.erase(itr);

		itr = next;
	}

	if (bRemoveTemplates)
	{
		mLoopedEffects.clear();
		// Ditch any effect templates
		const int totalTemplates = static_cast<int>( mEffectTemplates.size() );
		for ( i = 1; i < totalTemplates; i++ )
		{
			if ( i == idToPreserve)
			{
				continue;
			}

			if ( mEffectTemplates[i].mInUse )
			{
				// Ditch the primitives
				for (j = 0; j < mEffectTemplates[i].mPrimitiveCount; j++)
				{
					delete mEffectTemplates[i].mPrimitives[j];
				}
			}

			mEffectTemplates[i].Reset();
		}

		if (idToPreserve == 0)
		{
			mEffectIDs.clear();
		}
		else
		{
			// Clear the effect names, but first get the name of the effect to preserve,
			// and restore it after clearing.
			fxString_t str;
			TEffectID::iterator iter;

			for (iter = mEffectIDs.begin(); iter != mEffectIDs.end(); ++iter)
			{
				if ((*iter).second == idToPreserve)
				{
					str = (*iter).first;
					break;
				}
			}

			mEffectIDs.clear();

			mEffectIDs[str] = idToPreserve;
		}
	}
}

//------------------------------------------------------
// RegisterEffect
//	Attempt to open the specified effect file, if
//	file read succeeds, parse the file.
//
// Input:
//	path or filename to open
//
// Return:
//	int handle to the effect
//------------------------------------------------------
int CFxScheduler::RegisterEffect( const char *path, bool bHasCorrectPath /*= false*/ )
{
	// Dealing with file names:
	// File names can come from two places - the editor, in which case we should use the given
	// path as is, and the effect file, in which case we should add the correct path and extension.
	// In either case we create a stripped file name to use for naming effects.
	//

	// FIXME: this could maybe be a cstring_view, if mEffectIDs were to use a transparent comparator, but those were only added in C++14, which we don't support yet (sigh)
	char filenameNoExt[MAX_QPATH];

	// Get an extension stripped version of the file
	if (bHasCorrectPath)
	{
		// FIXME: this is basically COM_SkipPath, except it also accepts '\\' instead of '/'
		const char *last = path, *p = path;
		while (*p != '\0')
		{
			if ((*p == '/') || (*p == '\\'))
			{
				last = p + 1;
			}
			p++;
		}

		COM_StripExtension( last, filenameNoExt, sizeof( filenameNoExt ) );
	}
	else
	{
		COM_StripExtension( path, filenameNoExt, sizeof( filenameNoExt ) );
	}

	// see if the specified file is already registered.  If it is, just return the id of that file
	TEffectID::iterator itr;

	itr = mEffectIDs.find( filenameNoExt );

	if ( itr != mEffectIDs.end() )
	{
		return (*itr).second;
	}

	// FX-15: try native .dfscript effect definition first (parsed by dffx::ParseEffectDfscript).
	{
		char dfscriptPath[MAX_QPATH];
		Com_sprintf( dfscriptPath, sizeof( dfscriptPath ), "effect/%s.dfscript", filenameNoExt );
		const int dfHandle = ParseEffectDfscriptFile( filenameNoExt, dfscriptPath );
		if ( dfHandle > 0 )
		{
			return dfHandle;
		}
	}

	char			correctFilenameBuffer[MAX_QPATH];
	const char		*pfile;
	if (bHasCorrectPath)
	{
		pfile = path;
	}
	else
	{
		// Add on our extension and prepend the file with the default path
		Com_sprintf( correctFilenameBuffer, sizeof( correctFilenameBuffer ), "%s/%s.efx", FX_FILE_PATH, filenameNoExt );
		pfile = correctFilenameBuffer;
	}

	// Let the generic parser process the whole file.
	// Try DF3 singular data/ layout (effect/) before legacy retail (effects/) (FMT-10 / PIL-03).
	CGenericParser2	parser;
	bool parsed = false;
	if ( !Q_stricmpn( pfile, "effects/", 8 ) )
	{
		char singularPath[MAX_QPATH];
		Com_sprintf( singularPath, sizeof( singularPath ), "effect/%s", pfile + 8 );
		parsed = parser.Parse( singularPath );
	}
	if ( !parsed )
	{
		parsed = parser.Parse( pfile );
	}
	if( !parsed )
	{
		if( !parser.ValidFile() )
		{
			theFxHelper.Print( "RegisterEffect: INVALID file: %s\n", pfile );
		}
		return false;
	}
	// Lets convert the effect file into something that we can work with
	return ParseEffect( filenameNoExt, parser.GetBaseParseGroup() );
}


static EPrimType MapDffxPrimType( dffx::PrimType t )
{
	switch ( t )
	{
	case dffx::PrimType::Particle:         return Particle;
	case dffx::PrimType::Line:             return Line;
	case dffx::PrimType::Tail:             return Tail;
	case dffx::PrimType::Sound:            return Sound;
	case dffx::PrimType::Cylinder:         return Cylinder;
	case dffx::PrimType::Electricity:      return Electricity;
	case dffx::PrimType::Emitter:          return Emitter;
	case dffx::PrimType::Decal:            return Decal;
	case dffx::PrimType::OrientedParticle: return OrientedParticle;
	case dffx::PrimType::FxRunner:         return FxRunner;
	case dffx::PrimType::Light:            return Light;
	case dffx::PrimType::CameraShake:      return CameraShake;
	case dffx::PrimType::ScreenFlash:      return ScreenFlash;
	default:                               return None;
	}
}

int CFxScheduler::ParseEffectDfscriptFile( const char *nameNoExt, const char *path )
{
	fileHandle_t fh = 0;
	const int len = theFxHelper.OpenFile( path, &fh, FS_READ );
	if ( len <= 0 || !fh )
	{
		if ( fh )
		{
			theFxHelper.CloseFile( fh );
		}
		return 0;
	}

	std::string text( static_cast<size_t>( len ), '\0' );
	theFxHelper.ReadFile( text.data(), len, fh );
	theFxHelper.CloseFile( fh );

	int handle = 0;
	SEffectTemplate *effect = GetNewEffectTemplate( &handle, nameNoExt );
	if ( !handle || !effect )
	{
		return 0;
	}

	dffx::ParseCallbacks cb;
	cb.registerMaterial = []( std::string_view sv ) -> dffx::MaterialHandle {
		return theFxHelper.RegisterShader( gsl::cstring_span( sv.data(), sv.data() + sv.size() ) );
	};
	cb.registerModel = []( std::string_view sv ) -> dffx::ModelHandle {
		return theFxHelper.RegisterModel( gsl::cstring_span( sv.data(), sv.data() + sv.size() ) );
	};
	cb.registerSound = []( std::string_view sv ) -> dffx::SoundHandle {
		return theFxHelper.RegisterSound( gsl::cstring_span( sv.data(), sv.data() + sv.size() ) );
	};
	cb.registerEffect = [this]( std::string_view sv ) -> dffx::EffectId {
		std::string s( sv );
		return RegisterEffect( s.c_str() );
	};

	dffx::EffectDesc parsed;
	std::string err;
	if ( !dffx::ParseEffectDfscript( text, path, cb, parsed, err ) )
	{
		theFxHelper.Print( "FX-15: failed to parse %s: %s\n", path, err.c_str() );
		mEffectTemplates[handle].Reset();
		mEffectIDs.erase( nameNoExt );
		return 0;
	}

	mEffectTemplates[handle].mRepeatDelay = parsed.repeatDelayUs;

	for ( const dffx::PrimitiveDesc &src : parsed.primitives )
	{
		CPrimitiveTemplate *prim = new CPrimitiveTemplate;
		Q_strncpyz( prim->mName, src.name.c_str(), sizeof( prim->mName ) );
		prim->mType = MapDffxPrimType( src.type );
		prim->mFlags = static_cast<int>( src.flags );
		prim->mSpawnFlags = static_cast<int>( src.spawnFlags );
		prim->mLifeNamed = src.lifeNamed;
		prim->mSpawnCount.SetRange( static_cast<float>( src.spawnCount.minVal ), static_cast<float>( src.spawnCount.maxVal ) );
		prim->mSpawnDelay.SetRange( static_cast<float>( src.spawnDelayUs.minVal / 1000 ), static_cast<float>( src.spawnDelayUs.maxVal / 1000 ) );
		prim->mLife.SetRange( static_cast<float>( src.lifeUs.minVal / 1000 ), static_cast<float>( src.lifeUs.maxVal / 1000 ) );
		prim->mCullRange = static_cast<int>( src.cullRangeSq );

		prim->mOrigin1X.SetRange( src.origin1.minVal.x, src.origin1.maxVal.x );
		prim->mOrigin1Y.SetRange( src.origin1.minVal.y, src.origin1.maxVal.y );
		prim->mOrigin1Z.SetRange( src.origin1.minVal.z, src.origin1.maxVal.z );
		prim->mOrigin2X.SetRange( src.origin2.minVal.x, src.origin2.maxVal.x );
		prim->mOrigin2Y.SetRange( src.origin2.minVal.y, src.origin2.maxVal.y );
		prim->mOrigin2Z.SetRange( src.origin2.minVal.z, src.origin2.maxVal.z );

		prim->mVelX.SetRange( src.velocity.minVal.x, src.velocity.maxVal.x );
		prim->mVelY.SetRange( src.velocity.minVal.y, src.velocity.maxVal.y );
		prim->mVelZ.SetRange( src.velocity.minVal.z, src.velocity.maxVal.z );
		prim->mAccelX.SetRange( src.accel.minVal.x, src.accel.maxVal.x );
		prim->mAccelY.SetRange( src.accel.minVal.y, src.accel.maxVal.y );
		prim->mAccelZ.SetRange( src.accel.minVal.z, src.accel.maxVal.z );

		prim->mGravity.SetRange( src.gravity.minVal, src.gravity.maxVal );
		prim->mElasticity.SetRange( src.bounce, src.bounce );
		prim->mDensity.SetRange( src.density, src.density );
		prim->mVariance.SetRange( src.variance, src.variance );
		prim->mRotation.SetRange( src.rotation.minVal, src.rotation.maxVal );
		prim->mRotationDelta.SetRange( src.rotationDelta.minVal, src.rotationDelta.maxVal );

		prim->mSizeStart.SetRange( src.sizeStart.minVal, src.sizeStart.maxVal );
		prim->mSizeEnd.SetRange( src.sizeEnd.minVal, src.sizeEnd.maxVal );
		prim->mSizeParm.SetRange( src.sizeParm, src.sizeParm );
		prim->mSize2Start.SetRange( src.size2Start.minVal, src.size2Start.maxVal );
		prim->mSize2End.SetRange( src.size2End.minVal, src.size2End.maxVal );
		prim->mSize2Parm.SetRange( src.size2Parm, src.size2Parm );
		prim->mLengthStart.SetRange( src.lengthStart.minVal, src.lengthStart.maxVal );
		prim->mLengthEnd.SetRange( src.lengthEnd.minVal, src.lengthEnd.maxVal );
		prim->mLengthParm.SetRange( src.lengthParm, src.lengthParm );
		prim->mAlphaStart.SetRange( src.alphaStart.minVal, src.alphaStart.maxVal );
		prim->mAlphaEnd.SetRange( src.alphaEnd.minVal, src.alphaEnd.maxVal );
		prim->mAlphaParm.SetRange( src.alphaParm, src.alphaParm );

		prim->mRedStart.SetRange( src.rgbStart.minVal.x, src.rgbStart.maxVal.x );
		prim->mGreenStart.SetRange( src.rgbStart.minVal.y, src.rgbStart.maxVal.y );
		prim->mBlueStart.SetRange( src.rgbStart.minVal.z, src.rgbStart.maxVal.z );
		prim->mRedEnd.SetRange( src.rgbEnd.minVal.x, src.rgbEnd.maxVal.x );
		prim->mGreenEnd.SetRange( src.rgbEnd.minVal.y, src.rgbEnd.maxVal.y );
		prim->mBlueEnd.SetRange( src.rgbEnd.minVal.z, src.rgbEnd.maxVal.z );
		prim->mRGBParm.SetRange( src.rgbParm, src.rgbParm );

		prim->mFlipbookCols = src.flipbookCols;
		prim->mFlipbookRows = src.flipbookRows;
		prim->mFlipbookFps = src.flipbookFps;
		prim->mErosionStart = src.erosionStart;
		prim->mErosionEnd = src.erosionEnd;
		prim->mDistortion = src.distortion;
		prim->mEmissive = src.emissive;
		prim->mSoftDistance = src.softDistance;

		for ( int32_t h : src.materials.handles ) prim->mMediaHandles.AddHandle( h );
		for ( int32_t h : src.models.handles )    prim->mMediaHandles.AddHandle( h );
		for ( int32_t h : src.sounds.handles )    prim->mMediaHandles.AddHandle( h );
		for ( int32_t h : src.impactFx.handles )  prim->mImpactFxHandles.AddHandle( h );
		for ( int32_t h : src.deathFx.handles )   prim->mDeathFxHandles.AddHandle( h );
		for ( int32_t h : src.emitFx.handles )    prim->mEmitterFxHandles.AddHandle( h );
		for ( int32_t h : src.playFx.handles )    prim->mPlayFxHandles.AddHandle( h );

		AddPrimitiveToEffect( &mEffectTemplates[handle], prim );
	}

	return handle;
}

//------------------------------------------------------
// ParseEffect
//	Starts at ground zero, using each group header to
//	determine which kind of effect we are working with.
//	Then we call the appropriate function to parse the
//	specified effect group.
//
// Input:
//	base group, essentially the whole files contents
//
// Return:
//	int handle of the effect
//------------------------------------------------------

int CFxScheduler::ParseEffect( const char *file, const CGPGroup& base )
{
	int handle;
	SEffectTemplate* effect = GetNewEffectTemplate( &handle, file );

	if ( !handle || !effect )
	{
		// failure
		return 0;
	}

	for( auto& property : base.GetProperties() )
	{
		if( Q::stricmp( property.GetName(), CSTRING_VIEW( "repeatDelay" ) ) == Q::Ordering::EQ )
		{
			effect->mRepeatDelay = DF3_MsToUs( Q::svtoi( property.GetTopValue() ) );
		}
	}

	for( const auto& primitiveGroup : base.GetSubGroups() )
	{
		static std::map< gsl::cstring_span, EPrimType, Q::CStringViewILess > primitiveTypes{
			{ CSTRING_VIEW( "particle" ), Particle },
			{ CSTRING_VIEW( "line" ), Line },
			{ CSTRING_VIEW( "tail" ), Tail },
			{ CSTRING_VIEW( "sound" ), Sound },
			{ CSTRING_VIEW( "cylinder" ), Cylinder },
			{ CSTRING_VIEW( "electricity" ), Electricity },
			{ CSTRING_VIEW( "emitter" ), Emitter },
			{ CSTRING_VIEW( "decal" ), Decal },
			{ CSTRING_VIEW( "orientedparticle" ), OrientedParticle },
			{ CSTRING_VIEW( "fxrunner" ), FxRunner },
			{ CSTRING_VIEW( "light" ), Light },
			{ CSTRING_VIEW( "cameraShake" ), CameraShake },
			{ CSTRING_VIEW( "flash" ), ScreenFlash }
		};
		auto pos = primitiveTypes.find( primitiveGroup.GetName() );
		if( pos != primitiveTypes.end() )
		{
			CPrimitiveTemplate *prim = new CPrimitiveTemplate;

			prim->mType = pos->second;
			prim->ParsePrimitive( primitiveGroup );

			// Add our primitive template to the effect list (re-index by handle after recursive ParsePrimitive)
			AddPrimitiveToEffect( &mEffectTemplates[handle], prim );
		}
	}

	return handle;
}


//------------------------------------------------------
// AddPrimitiveToEffect
//	Takes a primitive and attaches it to the effect.
//
// Input:
//	Effect template that we tack the primitive on to
//	Primitive to add to the effect template
//
// Return:
//	None
//------------------------------------------------------
void CFxScheduler::AddPrimitiveToEffect( SEffectTemplate *fx, CPrimitiveTemplate *prim )
{
	fx->mPrimitives.push_back( prim );
	fx->mPrimitiveCount = static_cast<int>( fx->mPrimitives.size() );
}

//------------------------------------------------------
// GetNewEffectTemplate
//	Finds an unused effect template and returns it to the
//	caller.
//
// Input:
//	pointer to an id that will be filled in,
//	file name-- should be NULL when requesting a copy
//
// Return:
//	the id of the added effect template
//------------------------------------------------------
SEffectTemplate *CFxScheduler::GetNewEffectTemplate( int *id, const char *file )
{
	if ( mEffectTemplates.empty() )
	{
		mEffectTemplates.emplace_back(); // slot 0 reserved as invalid ID
	}

	int chosen = 0;
	// wanted zero to be a bogus effect ID, so we just skip it.
	for ( int i = 1; i < static_cast<int>( mEffectTemplates.size() ); i++ )
	{
		if ( !mEffectTemplates[i].mInUse )
		{
			chosen = i;
			break;
		}
	}

	if ( chosen == 0 )
	{
		chosen = static_cast<int>( mEffectTemplates.size() );
		mEffectTemplates.emplace_back();
	}

	SEffectTemplate *effect = &mEffectTemplates[chosen];
	effect->Reset();
	*id = chosen;

	// If we are a copy, we really won't have a name that we care about saving for later
	if ( file )
	{
		mEffectIDs[file] = chosen;
		Q_strncpyz( effect->mEffectName, file, sizeof(effect->mEffectName) );
	}

	effect->mInUse = true;
	effect->mRepeatDelay = DF3_MsToUs( 300 );
	return effect;
}

//------------------------------------------------------
// GetEffectCopy
//	Returns a copy of the desired effect so that it can
//	easily be modified run-time.
//
// Input:
//	file-- the name of the effect file that you want a copy of
//	newHandle-- will actually be the returned handle to the new effect
//				you have to hold onto this if you intend to call it again
//
// Return:
//	the pointer to the copy
//------------------------------------------------------
SEffectTemplate *CFxScheduler::GetEffectCopy( const char *file, int *newHandle )
{
	return ( GetEffectCopy( mEffectIDs[file], newHandle ) );
}

//------------------------------------------------------
// GetEffectCopy
//	Returns a copy of the desired effect so that it can
//	easily be modified run-time.
//
// Input:
//	fxHandle-- the handle to the effect that you want a copy of
//	newHandle-- will actually be the returned handle to the new effect
//				you have to hold onto this if you intend to call it again
//
// Return:
//	the pointer to the copy
//------------------------------------------------------
SEffectTemplate *CFxScheduler::GetEffectCopy( int fxHandle, int *newHandle )
{
	if ( fxHandle < 1 || fxHandle >= static_cast<int>( mEffectTemplates.size() ) || !mEffectTemplates[fxHandle].mInUse )
	{
		// Didn't even request a valid effect to copy!!!
		theFxHelper.Print( "FxScheduler: Bad effect file copy request\n" );

		*newHandle = 0;
		return 0;
	}

	// never get a copy when time is frozen
	if ( fx_freeze.integer )
	{
		return 0;
	}

	// Copies shouldn't have names, otherwise they could trash our stl map used for getting ID from name
	SEffectTemplate *copy = GetNewEffectTemplate( newHandle, NULL );

	if ( copy && *newHandle )
	{
		// do the effect copy and mark us as what we are
		*copy = mEffectTemplates[fxHandle];
		copy->mCopy = true;

		// the user had better hold onto this handle if they ever hope to call this effect.
		return copy;
	}

	// No space left to return an effect
	*newHandle = 0;
	return 0;
}

//------------------------------------------------------
// GetPrimitiveCopy
//	Helper function that returns a copy of the desired primitive
//
// Input:
//	fxHandle - the pointer to the effect copy you want to override
//	componentName - name of the component to find
//
// Return:
//	the pointer to the desired primitive
//------------------------------------------------------
CPrimitiveTemplate *CFxScheduler::GetPrimitiveCopy( SEffectTemplate *effectCopy, const char *componentName )
{
	if ( !effectCopy || !effectCopy->mInUse )
	{
		return NULL;
	}

	for ( int i = 0; i < effectCopy->mPrimitiveCount; i++ )
	{
		if ( !Q_stricmp( effectCopy->mPrimitives[i]->mName, componentName ))
		{
			// we found a match, so return it
			return effectCopy->mPrimitives[i];
		}
	}

	// bah, no good.
	return NULL;
}

//------------------------------------------------------
static void ReportPlayEffectError(int id)
{
#ifdef _DEBUG
		theFxHelper.Print( "CFxScheduler::PlayEffect called with invalid effect ID: %i\n", id );
#endif
}


//------------------------------------------------------
// PlayEffect
//	Handles scheduling an effect so all the components
//	happen at the specified time.  Applies a default up
//	axis.
//
// Input:
//	Effect file id and the origin
//
// Return:
//	none
//------------------------------------------------------
void CFxScheduler::PlayEffect( int id, vec3_t origin, bool isPortal )
{
	vec3_t	axis[3];

	VectorSet( axis[0], 0, 0, 1 );
	VectorSet( axis[1], 1, 0, 0 );
	VectorSet( axis[2], 0, 1, 0 );

	PlayEffect( id, origin, axis, -1, -1, isPortal );
}

//------------------------------------------------------
// PlayEffect
//	Handles scheduling an effect so all the components
//	happen at the specified time.  Takes a fwd vector
//	and builds a right and up vector
//
// Input:
//	Effect file id, the origin, and a fwd vector
//
// Return:
//	none
//------------------------------------------------------
void CFxScheduler::PlayEffect( int id, vec3_t origin, vec3_t forward, bool isPortal )
{
	vec3_t	axis[3];

	// Take the forward vector and create two arbitrary but perpendicular vectors
	VectorCopy( forward, axis[0] );
	MakeNormalVectors( forward, axis[1], axis[2] );

	PlayEffect( id, origin, axis, -1, -1, isPortal );
}

//------------------------------------------------------
// PlayEffect
//	Handles scheduling an effect so all the components
//	happen at the specified time.  Uses the specified axis
//
// Input:
//	Effect file name, the origin, and axis.
//	Optional boltInfo (defaults to -1)
//  Optional entity number to be used by a cheap entity origin bolt (defaults to -1)
//
// Return:
//	none
//------------------------------------------------------
void CFxScheduler::PlayEffect( const char *file, vec3_t origin, vec3_t axis[3], const int boltInfo, const int entNum, bool isPortal, int64_t iLoopTime, bool isRelative )
{
	char	sfile[MAX_QPATH];

	// Get an extenstion stripped version of the file
	COM_StripExtension( file, sfile, sizeof(sfile) );

	// This is a horribly dumb thing to have to do, but QuakeIII might not have calc'd the lerpOrigin
	//	for the entity we may be trying to bolt onto.  We like having the correct origin, so we are
	//	forced to call this function....
	if ( entNum > -1 )
	{
		CG_CalcEntityLerpPositions( &cg_entities[entNum] );
	}

#ifndef FINAL_BUILD
	if ( mEffectIDs[sfile] == 0 )
	{
		theFxHelper.Print( "CFxScheduler::PlayEffect unregistered/non-existent effect: %s\n", sfile );
	}
#endif

	PlayEffect( mEffectIDs[sfile], origin, axis, boltInfo, entNum, isPortal, iLoopTime, isRelative );
}

//------------------------------------------------------
// PlayEffect
//	Handles scheduling an effect so all the components
//	happen at the specified time.  Uses the specified axis
//
// Input:
//	Effect file name, the origin, and axis.
//	Optional boltInfo (defaults to -1)
//  Optional entity number to be used by a cheap entity origin bolt (defaults to -1)
//
// Return:
//	none
//------------------------------------------------------
void CFxScheduler::PlayEffect( const char *file, int clientID, bool isPortal )
{
	char	sfile[MAX_QPATH];
	int		id;

	// Get an extenstion stripped version of the file
	COM_StripExtension( file, sfile, sizeof(sfile) );
	id = mEffectIDs[sfile];

#ifndef FINAL_BUILD
	if ( id == 0 )
	{
		theFxHelper.Print( "CFxScheduler::PlayEffect unregistered/non-existent effect: %s\n", file );
	}
#endif

	SEffectTemplate			*fx;
	CPrimitiveTemplate		*prim;
	int						i = 0;
	int						count = 0, delay = 0;
	float					factor = 0.0f;

	if ( id < 1 || id >= static_cast<int>( mEffectTemplates.size() ) || !mEffectTemplates[id].mInUse )
	{
		// Now you've done it!
		ReportPlayEffectError(id);
		return;
	}

	// Don't bother scheduling the effect if the system is currently frozen

	// Get the effect.
	fx = &mEffectTemplates[id];

	// Loop through the primitives and schedule each bit
	for ( i = 0; i < fx->mPrimitiveCount; i++ )
	{
		prim = fx->mPrimitives[i];

		count = prim->mSpawnCount.GetRoundedVal();

		if ( prim->mCopy )
		{
			// If we are a copy, we need to store a "how many references count" so that we
			//	can keep the primitive template around for the correct amount of time.
			prim->mRefCount = count;
		}

		if ( prim->mSpawnFlags & FX_EVEN_DISTRIBUTION )
		{
			factor = abs(prim->mSpawnDelay.GetMax() - prim->mSpawnDelay.GetMin()) / (float)count;
		}

		// Schedule the random number of bits
		for ( int t = 0; t < count; t++ )
		{
			if ( prim->mSpawnFlags & FX_EVEN_DISTRIBUTION )
			{
				delay = t * factor;
			}
			else
			{
				delay = prim->mSpawnDelay.GetVal();
			}

			// if the delay is so small, we may as well just create this bit right now
			//
			// ...unless this is the sky's pass. An effect made HERE is made
			// outside the portal pass, so it would be drawn in the world; the
			// portal ones have to go on the schedule and be picked up by the
			// pass that gates on mPortalEffect.
			if ( delay < 1 && !isPortal )
			{
				CreateEffect( prim, clientID, DF3_MsToUs( -delay ) );
			}
			else
			{
				SScheduledEffect		*sfx = mScheduledEffectsPool.Alloc();

				if ( sfx == NULL )
				{
					Com_Error (ERR_DROP, "ERROR: Failed to allocate EFX from memory pool.");
					return;
				}

				sfx->mStartTime = theFxHelper.mTime + DF3_MsToUs( delay );
				sfx->mpTemplate = prim;
				sfx->mClientID = clientID;
				sfx->mPortalEffect = isPortal;

				mFxSchedule.push_front( sfx );
			}
		}
	}

	// We track effect templates and primitive templates separately.
	if ( fx->mCopy )
	{
		// We don't use dynamic memory allocation, so just mark us as dead
		fx->mInUse = false;
	}
}

//------------------------------------------------------
// CreateEffect
//	Creates the specified fx taking into account the
//	multitude of different ways it could be spawned.
//
// Input:
//	template used to build the effect, desired effect origin,
//	desired orientation and how late the effect is so that
//	it can be moved to the correct spot
//
// Return:
//	none
//------------------------------------------------------
void CFxScheduler::CreateEffect( CPrimitiveTemplate *fx, int clientID, int64_t delay )
{
	vec3_t	sRGB, eRGB;
	vec3_t	vel, accel;
	vec3_t	org, org2;
	int		flags = 0;

	// Origin calculations -- completely ignores most things
	//-------------------------------------
	VectorSet( org,  fx->mOrigin1X.GetVal(), fx->mOrigin1Y.GetVal(), fx->mOrigin1Z.GetVal() );
	VectorSet( org2, fx->mOrigin2X.GetVal(), fx->mOrigin2Y.GetVal(), fx->mOrigin2Z.GetVal() );

	// handle RGB color
	if ( fx->mSpawnFlags & FX_RGB_COMPONENT_INTERP )
	{
		float perc = Q_flrand(0.0f, 1.0f);

		VectorSet( sRGB, fx->mRedStart.GetVal( perc ), fx->mGreenStart.GetVal( perc ), fx->mBlueStart.GetVal( perc ) );
		VectorSet( eRGB, fx->mRedEnd.GetVal( perc ), fx->mGreenEnd.GetVal( perc ), fx->mBlueEnd.GetVal( perc ) );
	}
	else
	{
		VectorSet( sRGB, fx->mRedStart.GetVal(), fx->mGreenStart.GetVal(), fx->mBlueStart.GetVal() );
		VectorSet( eRGB, fx->mRedEnd.GetVal(), fx->mGreenEnd.GetVal(), fx->mBlueEnd.GetVal() );
	}

	// NOTE: This completely disregards a few specialty flags.
	VectorSet( vel, fx->mVelX.GetVal( ), fx->mVelY.GetVal( ), fx->mVelZ.GetVal( ) );
	VectorSet( accel, fx->mAccelX.GetVal( ), fx->mAccelY.GetVal( ), fx->mAccelZ.GetVal( ) );

	// If depth hack ISN'T already on, then turn it on.  Otherwise, we treat a pre-existing depth_hack flag as NOT being depth_hack.
	//	This is done because muzzle flash fx files are shared amongst all shooters, but for the player we need to do depth hack in first person....
	if ( !( fx->mFlags & FX_DEPTH_HACK ) && !cg.renderingThirdPerson ) // hack!
	{
		flags = fx->mFlags | FX_RELATIVE | FX_DEPTH_HACK;
	}
	else
	{
		flags = (fx->mFlags | FX_RELATIVE) & ~FX_DEPTH_HACK;
	}

	// We only support particles for now
	//------------------------
	switch( fx->mType )
	{
	//---------
	case Particle:
	//---------

		if ( CParticle *p = FX_AddParticle( clientID, org, vel, accel, fx->mGravity.GetVal(),
					fx->mSizeStart.GetVal(), fx->mSizeEnd.GetVal(), fx->mSizeParm.GetVal(),
					fx->mAlphaStart.GetVal(), fx->mAlphaEnd.GetVal(), fx->mAlphaParm.GetVal(),
					sRGB, eRGB, fx->mRGBParm.GetVal(),
					fx->mRotation.GetVal(), fx->mRotationDelta.GetVal(),
					fx->mMin, fx->mMax, fx->mElasticity.GetVal(),
					fx->mDeathFxHandles.GetHandle(), fx->mImpactFxHandles.GetHandle(),
					DF3_MsFToUs( fx->mLife.GetVal() ), fx->mMediaHandles.GetHandle(), flags ) )
		{
			p->SetFireParams( fx->mFlipbookCols, fx->mFlipbookRows, fx->mFlipbookFps,
				fx->mErosionStart, fx->mErosionEnd, fx->mDistortion, fx->mEmissive, fx->mSoftDistance );
		}
		break;

	//---------
	case Line:
	//---------

		FX_AddLine( clientID, org, org2,
						fx->mSizeStart.GetVal(), fx->mSizeEnd.GetVal(), fx->mSizeParm.GetVal(),
						fx->mAlphaStart.GetVal(), fx->mAlphaEnd.GetVal(), fx->mAlphaParm.GetVal(),
						sRGB, eRGB, fx->mRGBParm.GetVal(),
						DF3_MsFToUs( fx->mLife.GetVal() ), fx->mMediaHandles.GetHandle(), fx->mImpactFxHandles.GetHandle(), flags );
		break;

	//---------
	case Tail:
	//---------

		FX_AddTail( clientID, org, vel, accel,
						fx->mSizeStart.GetVal(), fx->mSizeEnd.GetVal(), fx->mSizeParm.GetVal(),
						fx->mLengthStart.GetVal(), fx->mLengthEnd.GetVal(), fx->mLengthParm.GetVal(),
						fx->mAlphaStart.GetVal(), fx->mAlphaEnd.GetVal(), fx->mAlphaParm.GetVal(),
						sRGB, eRGB, fx->mRGBParm.GetVal(),
						fx->mMin, fx->mMax, fx->mElasticity.GetVal(),
						fx->mDeathFxHandles.GetHandle(), fx->mImpactFxHandles.GetHandle(),
						DF3_MsFToUs( fx->mLife.GetVal() ), fx->mMediaHandles.GetHandle(), flags );
		break;


	//---------
	case Sound:
	//---------

		if ( gEffectsInPortal )
		{
			// A bolted sound is positional, and a position inside the sky box
			// is not a position in the world - the sky is drawn at a fixed
			// place relative to the viewer whatever the viewer does, so the
			// sound would pan against a scene that never moves. Play it flat.
			theFxHelper.PlayLocalSound( fx->mMediaHandles.GetHandle(), CHAN_AUTO );
		}
		else
		{
			// bolted sounds actually play on the client....
			theFxHelper.PlaySound( NULL, clientID, CHAN_WEAPON, fx->mMediaHandles.GetHandle() );
		}
		break;

	//---------
	case Light:
	//---------

		// don't much care if the light stays bolted...so just add it.
		if ( clientID >= 0 && clientID < ENTITYNUM_WORLD )
		{
			// ..um, ok.....
			centity_t *cent = &cg_entities[clientID];

			if ( cent && cent->gent && cent->gent->client )
			{
				FX_AddLight( cent->gent->client->renderInfo.muzzlePoint, fx->mSizeStart.GetVal(), fx->mSizeEnd.GetVal(), fx->mSizeParm.GetVal(),
						sRGB, eRGB, fx->mRGBParm.GetVal(),
						DF3_MsFToUs( fx->mLife.GetVal() ), fx->mFlags );
			}
		}
		break;

	//---------
	case CameraShake:
	//---------

		if ( clientID >= 0 && clientID < ENTITYNUM_WORLD )
		{
			// ..um, ok.....
			centity_t *cent = &cg_entities[clientID];

			if ( cent && cent->gent && cent->gent->client )
			{
				theFxHelper.CameraShake( cent->gent->currentOrigin, fx->mElasticity.GetVal(), fx->mRadius.GetVal(), DF3_MsFToUs( fx->mLife.GetVal() ) );
			}
		}
		break;

	default:
		break;
	}

	// Track when we need to clean ourselves up if we are a copy
	if ( fx->mCopy )
	{
		fx->mRefCount--;

		if ( fx->mRefCount <= 0 )
		{
			delete fx;
		}
	}
}

//------------------------------------------------------
// PlayEffect
//	Handles scheduling an effect so all the components
//	happen at the specified time.  Uses the specified axis
//
// Input:
//	Effect id, the origin, and axis.
//	Optional boltInfo (defaults to -1)
//  Optional entity number to be used by a cheap entity origin bolt (defaults to -1)
//
// Return:
//	none
//------------------------------------------------------
void CFxScheduler::PlayEffect( int id, vec3_t origin, vec3_t axis[3], const int boltInfo, const int entNum, bool isPortal, int64_t iLoopTime, bool isRelative )
{
	SEffectTemplate			*fx;
	CPrimitiveTemplate		*prim;
	int						i = 0;
	int						count = 0, delay = 0;
	float					factor = 0.0f;
	bool					forceScheduling = false;

	if ( id < 1 || id >= static_cast<int>( mEffectTemplates.size() ) || !mEffectTemplates[id].mInUse )
	{
		// Now you've done it!
		ReportPlayEffectError(id);
		return;
	}

	// Don't bother scheduling the effect if the system is currently frozen
	if ( fx_freeze.integer )
	{
		return;
	}

	// boltNum STARTS AT -1, NOT 0, because 0 is a real bolt. The guard below
	// is "boltInfo > 0" and the encoder packs bolt, model and entity into one
	// int with the bolt at shift 0 (G2API_AttachEnt), so bolt 0 of model 0 on
	// entity 0 encodes as exactly 0 and reads here as "no bolt at all". With
	// this initialised to 0 that case stores mBoltNum = 0, which the reader
	// takes for a real bolt; with -1 it stores "not bolted" and the effect
	// plays at the origin. The guard itself is wrong in both games - see
	// FIX-49 - and this is not the place to change it.
	int	modelNum = 0, boltNum = -1;
	int	entityNum = entNum;

	if ( boltInfo > 0 )
	{
		// extract the wraith ID from the bolt info
		modelNum	= ( boltInfo >> MODEL_SHIFT )	& MODEL_AND;
		boltNum		= ( boltInfo >> BOLT_SHIFT )	& BOLT_AND;
		entityNum	= ( boltInfo >> ENTITY_SHIFT )	& ENTITY_AND;

		// We always force ghoul bolted objects to be scheduled so that they don't play right away.
		forceScheduling = true;

		if (iLoopTime)//0 = not looping, 1 for infinite, else duration
		{//store off the id to reschedule every frame
			ScheduleLoopedEffect(id, boltInfo, isPortal, iLoopTime, isRelative);
		}
	}

	// Get the effect.
	fx = &mEffectTemplates[id];
	const CFxCurrentId currentId( id );

	// Loop through the primitives and schedule each bit
	for ( i = 0; i < fx->mPrimitiveCount; i++ )
	{
		prim = fx->mPrimitives[i];

		if ( prim->mCullRange )
		{
			if ( DistanceSquared( origin, cg.refdef.vieworg ) > prim->mCullRange )  // cull range has already been squared
			{
				// is too far away, so don't add this primitive group
				continue;
			}
		}

		count = prim->mSpawnCount.GetRoundedVal();

		if ( prim->mCopy )
		{
			// If we are a copy, we need to store a "how many references count" so that we
			//	can keep the primitive template around for the correct amount of time.
			prim->mRefCount = count;
		}

		if ( prim->mSpawnFlags & FX_EVEN_DISTRIBUTION )
		{
			factor = abs(prim->mSpawnDelay.GetMax() - prim->mSpawnDelay.GetMin()) / (float)count;
		}

		// Schedule the random number of bits
		for ( int t = 0; t < count; t++ )
		{
			if ( prim->mSpawnFlags & FX_EVEN_DISTRIBUTION )
			{
				delay = t * factor;
			}
			else
			{
				delay = prim->mSpawnDelay.GetVal();
			}

			// if the delay is so small, we may as well just create this bit right now
			if ( delay < 1 && !forceScheduling && !isPortal )
			{
				if ( boltInfo == -1 && entNum != -1 )
				{
					// Find out where the entity currently is
					CreateEffect( prim, cg_entities[entNum].lerpOrigin, axis, DF3_MsToUs( -delay ) );
				}
				else
				{
					CreateEffect( prim, origin, axis, DF3_MsToUs( -delay ) );
				}
			}
			else
			{
				SScheduledEffect		*sfx = mScheduledEffectsPool.Alloc();

				if ( sfx == NULL )
				{
					Com_Error (ERR_DROP, "ERROR: Failed to allocate EFX from memory pool.");
					return;
				}

				sfx->mStartTime = theFxHelper.mTime + DF3_MsToUs( delay );
				sfx->mpTemplate = prim;
				sfx->mClientID = -1;
				sfx->mIsRelative = isRelative;
				sfx->mOneFrame = mOneFrame;
				sfx->mFxId = id;
				sfx->mEntNum = entityNum;	//ent if bolted, else -1 for none, or -2 for _Immersion client 0

				sfx->mPortalEffect = isPortal;

				if ( boltInfo == -1 )
				{
					if ( entNum == -1 )
					{
						// we aren't bolting, so make sure the spawn system knows this by putting -1's in these fields
						sfx->mBoltNum = -1;
						sfx->mModelNum = 0;

						if ( origin )
						{
							VectorCopy( origin, sfx->mOrigin );
						}
						else
						{
							VectorClear( sfx->mOrigin );
						}

						AxisCopy( axis, sfx->mAxis );
					}
					else
					{
						// we are doing bolting onto the origin of the entity, so use a cheaper method
						sfx->mBoltNum = -1;
						sfx->mModelNum = 0;

						AxisCopy( axis, sfx->mAxis );
					}
				}
				else
				{
					// we are bolting, so store the extra info
					sfx->mBoltNum = boltNum;
					sfx->mModelNum = modelNum;

					// Also, the ghoul bolt may not be around yet, so delay the creation one frame
					sfx->mStartTime += 1;
				}

				mFxSchedule.push_front( sfx );
			}
		}
	}

	// We track effect templates and primitive templates separately.
	if ( fx->mCopy )
	{
		// We don't use dynamic memory allocation, so just mark us as dead
		fx->mInUse = false;
	}
}

//------------------------------------------------------
// PlayEffect
//	Handles scheduling an effect so all the components
//	happen at the specified time.  Applies a default up
//	axis.
//
// Input:
//	Effect file name and the origin
//
// Return:
//	none
//------------------------------------------------------
void CFxScheduler::PlayEffect( const char *file, vec3_t origin, bool isPortal )
{
	char	sfile[MAX_QPATH];

	// Get an extenstion stripped version of the file
	COM_StripExtension( file, sfile, sizeof(sfile) );

	PlayEffect( mEffectIDs[sfile], origin, isPortal );

#ifndef FINAL_BUILD
	if ( mEffectIDs[sfile] == 0 )
	{
		theFxHelper.Print( "CFxScheduler::PlayEffect unregistered/non-existent effect: %s\n", file );
	}
#endif
}

//------------------------------------------------------
// PlayEffect
//	Handles scheduling an effect so all the components
//	happen at the specified time.  Takes a forward vector
//	and uses this to complete the axis field.
//
// Input:
//	Effect file name, the origin, and a forward vector
//
// Return:
//	none
//------------------------------------------------------
void CFxScheduler::PlayEffect( const char *file, vec3_t origin, vec3_t forward, bool isPortal )
{
	char	sfile[MAX_QPATH];

	// Get an extenstion stripped version of the file
	COM_StripExtension( file, sfile, sizeof(sfile) );

	PlayEffect( mEffectIDs[sfile], origin, forward, isPortal );

#ifndef FINAL_BUILD
	if ( mEffectIDs[sfile] == 0 )
	{
		theFxHelper.Print( "CFxScheduler::PlayEffect unregistered/non-existent effect: %s\n", file );
	}
#endif
}

//------------------------------------------------------
// AddScheduledEffects
//	Handles determining if a scheduled effect should
//	be created or not.  If it should it handles converting
//	the template effect into a real one.
//
// Input:
//	boolean portal (true when adding effects to be drawn in the skyportal)
//
// Return:
//	none
//------------------------------------------------------
void CFxScheduler::AddScheduledEffects( bool portal )
{
	TScheduledEffect::iterator	itr, next;
	vec3_t						origin;
	vec3_t						axis[3];
	int							oldEntNum = -1, oldBoltIndex = -1, oldModelNum = -1;
	qboolean					doesBoltExist  = qfalse;

	if (portal)
	{
		gEffectsInPortal = true;
	}
	else
	{
		AddLoopedEffects();
	}

	for ( itr = mFxSchedule.begin(); itr != mFxSchedule.end(); /* do nothing */ )
	{
		SScheduledEffect *effect = *itr;
		const CFxCurrentId	currentId( effect->mFxId );
		const CFxOneFrameAs	oneFrame( effect->mOneFrame );

		if ( portal == effect->mPortalEffect && effect->mStartTime <= theFxHelper.mTime )
		{
			if ( effect->mClientID >= 0 )
			{
				CreateEffect( effect->mpTemplate, effect->mClientID,
								theFxHelper.mTime - effect->mStartTime );
			}
			else if (effect->mBoltNum == -1)
			{// ok, are we spawning a bolt on effect or a normal one?
				if ( effect->mEntNum != -1 )
				{
					// Find out where the entity currently is
					CreateEffect( effect->mpTemplate,
								cg_entities[effect->mEntNum].lerpOrigin, effect->mAxis,
								theFxHelper.mTime - effect->mStartTime );
				}
				else
				{
					CreateEffect( effect->mpTemplate,
								effect->mOrigin, effect->mAxis,
								theFxHelper.mTime - effect->mStartTime );
				}
			}
			else
			{
				// NO "doesBoltExist = qfalse" HERE, and that line was a defect.
				// The three old* variables cache the last bolt looked up, so
				// the block below runs only when the bolt CHANGES. Clearing the
				// answer first meant that the second and every later effect
				// sharing one bolt took the cached path, found the flag false
				// because it had just been cleared, and was silently dropped.
				// One .efx with two delayed primitives on the same bolt drew
				// one of them.
				// do we need to go and re-get the bolt matrix again? Since it takes time lets try and do it only once
				if ((effect->mModelNum != oldModelNum) || (effect->mEntNum != oldEntNum) || (effect->mBoltNum != oldBoltIndex))
				{
					const centity_t &cent = cg_entities[effect->mEntNum];
					if (cent.gent->ghoul2.IsValid())
					{
						if (effect->mModelNum>=0&&effect->mModelNum<cent.gent->ghoul2.size())
						{
							if (cent.gent->ghoul2[effect->mModelNum].mModelindex>=0)
							{
								doesBoltExist = (qboolean)(theFxHelper.GetOriginAxisFromBolt(cent, effect->mModelNum, effect->mBoltNum, origin, axis) != 0);
							}
						}
					}

					oldModelNum = effect->mModelNum;
					oldEntNum = effect->mEntNum;
					oldBoltIndex = effect->mBoltNum;
				}

				// only do this if we found the bolt
				if (doesBoltExist)
				{
					if ( effect->mIsRelative )
					{
						// VEC3_ORIGIN AND NOT THE BOLT'S POSITION, and getting
						// this wrong is the whole difference between an effect
						// that follows and one that flies away.
						//
						// CreateEffect adds the origin it is handed to the
						// offset it computes from the template, and for a
						// following effect that sum IS the offset - it is added
						// to the bolt again on every frame. Hand it the bolt's
						// world position and the effect moves a bolt's distance
						// away from the bolt every time it is drawn.
						CreateEffect( effect->mpTemplate,
										vec3_origin, axis,
										0, effect->mEntNum,
										effect->mModelNum, effect->mBoltNum );
					}
					else
					{
						CreateEffect( effect->mpTemplate,
										origin, axis,
										theFxHelper.mTime - effect->mStartTime );
					}
				}
			}

			mScheduledEffectsPool.Free( effect );
			itr = mFxSchedule.erase( itr );
		}
		else
		{
			++itr;
		}
	}

	// Add all active effects into the scene
	FX_Add( portal );

	gEffectsInPortal = false;
}

//------------------------------------------------------
// CreateEffect
//	Creates the specified fx taking into account the
//	multitude of different ways it could be spawned.
//
// Input:
//	template used to build the effect, desired effect origin,
//	desired orientation and how late the effect is so that
//	it can be moved to the correct spot
//
// Return:
//	none
//------------------------------------------------------
void CFxScheduler::CreateEffect( CPrimitiveTemplate *fx, const vec3_t origin, vec3_t axis[3], int64_t lateTime,
								int clientID, int modelNum, int boltNum )
{
	vec3_t	org, org2, temp,
				vel, accel,
				sRGB, eRGB,
				ang, angDelta,
				ax[3];
	trace_t	tr;
	int		emitterModel;

	// We may modify the axis, so make a work copy
	AxisCopy( axis, ax );

	// FOLLOWING A BOLT CHANGES WHAT EVERY NUMBER IN THE TEMPLATE MEANS.
	//
	// An ordinary effect is placed in the world: its origin, velocity and
	// acceleration are turned into world vectors here, once, and the primitive
	// draws itself wherever that put it. One that follows a bolt is placed
	// RELATIVE to the bolt, and the primitive re-reads the bolt every frame -
	// so the same three numbers have to stay in the bolt's own frame instead of
	// being resolved against the axis we were handed.
	//
	// That is five separate places below and not one, which is worth saying
	// because missing any of them gives an effect that is attached correctly
	// and moves wrongly: the origin, the second origin, the velocity, the
	// acceleration, and the flag itself.
	const bool	bolted = ( clientID >= 0 && modelNum >= 0 && boltNum >= 0 );
	int			flags = fx->mFlags;
	// One millisecond for a primitive whose .efx names no life, when this was
	// played for one frame (CFxScheduler::mOneFrame, RG-26).
	const int64_t	life = ( mOneFrame && !fx->mLifeNamed && fx_oneFrameTrails.integer )
		? DF3_MsToUs( 1 ) : DF3_MsFToUs( fx->mLife.GetVal() );

	if ( bolted )
	{
		flags |= FX_RELATIVE;
	}

	if( fx->mSpawnFlags & FX_RAND_ROT_AROUND_FWD )
	{
		RotatePointAroundVector( ax[1], ax[0], axis[1], Q_flrand(0.0f, 1.0f)*360.0f );
		CrossProduct( ax[0], ax[1], ax[2] );
	}

	// Origin calculations
	//-------------------------------------
	if ( fx->mSpawnFlags & FX_CHEAP_ORG_CALC || flags & FX_RELATIVE )
	{ // let's take the easy way out
		VectorSet( org, fx->mOrigin1X.GetVal(), fx->mOrigin1Y.GetVal(), fx->mOrigin1Z.GetVal() );
	}
	else
	{ // time for some extra work
		VectorScale( ax[0], fx->mOrigin1X.GetVal(), org );
		VectorMA( org, fx->mOrigin1Y.GetVal(), ax[1], org );
		VectorMA( org, fx->mOrigin1Z.GetVal(), ax[2], org );
	}

	// We always add our calculated offset to the passed in origin...
	VectorAdd( org, origin, org );

	// Now, we may need to calc a point on a sphere/ellipsoid/cylinder/disk and add that to it
	//----------------------------------------------------------------
	if ( fx->mSpawnFlags & FX_ORG_ON_SPHERE )
	{
		float x, y;
		float width, height;

		x = DEG2RAD( Q_flrand(0.0f, 1.0f) * 360.0f );
		y = DEG2RAD( Q_flrand(0.0f, 1.0f) * 180.0f );

		width = fx->mRadius.GetVal();
		height = fx->mHeight.GetVal();

		// calculate point on ellipse
		VectorSet( temp, sin(x) * width * sin(y), cos(x) * width * sin(y), cos(y) * height ); // sinx * siny, cosx * siny, cosy
		VectorAdd( org, temp, org );

		if ( fx->mSpawnFlags & FX_AXIS_FROM_SPHERE )
		{
			// well, we will now override the axis at the users request
			VectorNormalize2( temp, ax[0] );
			MakeNormalVectors( ax[0], ax[1], ax[2] );
		}
	}
	else if ( fx->mSpawnFlags & FX_ORG_ON_CYLINDER )
	{
		vec3_t	pt;

		// set up our point, then rotate around the current direction to.  Make unrotated cylinder centered around 0,0,0
		VectorScale( ax[1], fx->mRadius.GetVal(), pt );
		VectorMA( pt, Q_flrand(-1.0f, 1.0f) * 0.5f * fx->mHeight.GetVal(), ax[0], pt );
		RotatePointAroundVector( temp, ax[0], pt, Q_flrand(0.0f, 1.0f) * 360.0f );

		VectorAdd( org, temp, org );

		if ( fx->mSpawnFlags & FX_AXIS_FROM_SPHERE )
		{
			vec3_t up={0,0,1};

			// well, we will now override the axis at the users request
			VectorNormalize2( temp, ax[0] );

			if ( ax[0][2] == 1.0f )
			{
				// readjust up
				VectorSet( up, 0, 1, 0 );
			}

			CrossProduct( up, ax[0], ax[1] );
			CrossProduct( ax[0], ax[1], ax[2] );
		}
	}

	// There are only a few types that really use velocity and acceleration, so do extra work for those types
	//--------------------------------------------------------------------------------------------------------
	if ( fx->mType == Particle || fx->mType == OrientedParticle || fx->mType == Tail || fx->mType == Emitter )
	{
		// Velocity calculations
		//-------------------------------------
		if ( fx->mSpawnFlags & FX_VEL_IS_ABSOLUTE || flags & FX_RELATIVE )
		{
			VectorSet( vel, fx->mVelX.GetVal(), fx->mVelY.GetVal(), fx->mVelZ.GetVal() );
		}
		else
		{ // bah, do some extra work to coerce it
			VectorScale( ax[0], fx->mVelX.GetVal(), vel );
			VectorMA( vel, fx->mVelY.GetVal(), ax[1], vel );
			VectorMA( vel, fx->mVelZ.GetVal(), ax[2], vel );
		}

		// Acceleration calculations
		//-------------------------------------
		if ( fx->mSpawnFlags & FX_ACCEL_IS_ABSOLUTE || flags & FX_RELATIVE )
		{
			VectorSet( accel, fx->mAccelX.GetVal(), fx->mAccelY.GetVal(), fx->mAccelZ.GetVal() );
		}
		else
		{
			VectorScale( ax[0], fx->mAccelX.GetVal(), accel );
			VectorMA( accel, fx->mAccelY.GetVal(), ax[1], accel );
			VectorMA( accel, fx->mAccelZ.GetVal(), ax[2], accel );
		}

		// Gravity is completely decoupled from acceleration since it is __always__ absolute
		// NOTE: I only effect Z ( up/down in the Quake world )
		accel[2] += fx->mGravity.GetVal();

		// There may be a lag between when the effect should be created and when it actually gets created.
		//	Since we know what the discrepancy is, we can attempt to compensate...
		if ( lateTime > 0 )
		{
			// Calc the time differences
			float ftime = DF3_UsToSecF( lateTime );
			float time2 = ftime * ftime * 0.5f;

			VectorMA( vel, ftime, accel, vel );

			// Predict the new position
			for ( int i = 0 ; i < 3 ; i++ )
			{
				org[i] = org[i] + ftime * vel[i] + time2 * vel[i];
			}
		}
	} // end moving types

	// Line type primitives work with an origin2, so do the extra work for them
	//--------------------------------------------------------------------------
	if ( fx->mType == Line || fx->mType == Electricity )
	{
		// We may have to do a trace to find our endpoint
		if ( fx->mSpawnFlags & FX_ORG2_FROM_TRACE )
		{
			VectorMA( org, FX_MAX_TRACE_DIST, ax[0], temp );

			if ( fx->mSpawnFlags & FX_ORG2_IS_OFFSET )
			{ // add a random flair to the endpoint...note: org2 will have to be pretty large to affect this much
				// we also do this pre-trace as opposed to post trace since we may have to render an impact effect
				//	and we will want the normal at the exact endpos...
				if ( fx->mSpawnFlags & FX_CHEAP_ORG2_CALC || flags & FX_RELATIVE )
				{
					VectorSet( org2, fx->mOrigin2X.GetVal(), fx->mOrigin2Y.GetVal(), fx->mOrigin2Z.GetVal() );
					VectorAdd( org2, temp, temp );
				}
				else
				{ // I can only imagine a few cases where you might want to do this...
					VectorMA( temp, fx->mOrigin2X.GetVal(), ax[0], temp );
					VectorMA( temp, fx->mOrigin2Y.GetVal(), ax[1], temp );
					VectorMA( temp, fx->mOrigin2Z.GetVal(), ax[2], temp );
				}
			}

			theFxHelper.Trace( &tr, org, NULL, NULL, temp, -1, CONTENTS_SOLID | CONTENTS_SHOTCLIP );//MASK_SHOT );

			if ( tr.startsolid || tr.allsolid )
			{
				VectorCopy( org, org2 ); // this is not a very good solution
			}
			else
			{
				VectorCopy( tr.endpos, org2 );
			}

			if ( fx->mSpawnFlags & FX_TRACE_IMPACT_FX )
			{
				PlayEffect( fx->mImpactFxHandles.GetHandle(), org2, tr.plane.normal );
			}
		}
		else
		{
			if ( fx->mSpawnFlags & FX_CHEAP_ORG2_CALC || flags & FX_RELATIVE )
			{
				VectorSet( org2, fx->mOrigin2X.GetVal(), fx->mOrigin2Y.GetVal(), fx->mOrigin2Z.GetVal() );
			}
			else
			{
				VectorScale( ax[0], fx->mOrigin2X.GetVal(), org2 );
				VectorMA( org2, fx->mOrigin2Y.GetVal(), ax[1], org2 );
				VectorMA( org2, fx->mOrigin2Z.GetVal(), ax[2], org2 );

				VectorAdd( org2, origin, org2 );
			}

		}
	} // end special org2 types

	// handle RGB color, but only for types that will use it
	//---------------------------------------------------------------------------
	if ( fx->mType != Sound && fx->mType != FxRunner && fx->mType != CameraShake )
	{
		if ( fx->mSpawnFlags & FX_RGB_COMPONENT_INTERP )
		{
			float perc = Q_flrand(0.0f, 1.0f);

			VectorSet( sRGB, fx->mRedStart.GetVal( perc ), fx->mGreenStart.GetVal( perc ), fx->mBlueStart.GetVal( perc ) );
			VectorSet( eRGB, fx->mRedEnd.GetVal( perc ), fx->mGreenEnd.GetVal( perc ), fx->mBlueEnd.GetVal( perc ) );
		}
		else
		{
			VectorSet( sRGB, fx->mRedStart.GetVal(), fx->mGreenStart.GetVal(), fx->mBlueStart.GetVal() );
			VectorSet( eRGB, fx->mRedEnd.GetVal(), fx->mGreenEnd.GetVal(), fx->mBlueEnd.GetVal() );
		}
	}

	// Now create the appropriate effect entity
	//------------------------
	switch( fx->mType )
	{
	//---------
	case Particle:
	//---------

		if ( CParticle *p = FX_AddParticle( clientID, org, vel, accel, fx->mGravity.GetVal(),
						fx->mSizeStart.GetVal(), fx->mSizeEnd.GetVal(), fx->mSizeParm.GetVal(),
						fx->mAlphaStart.GetVal(), fx->mAlphaEnd.GetVal(), fx->mAlphaParm.GetVal(),
						sRGB, eRGB, fx->mRGBParm.GetVal(),
						fx->mRotation.GetVal(), fx->mRotationDelta.GetVal(),
						fx->mMin, fx->mMax, fx->mElasticity.GetVal(),
						fx->mDeathFxHandles.GetHandle(), fx->mImpactFxHandles.GetHandle(),
						life, fx->mMediaHandles.GetHandle(), flags, modelNum, boltNum ) )
		{
			p->SetFireParams( fx->mFlipbookCols, fx->mFlipbookRows, fx->mFlipbookFps,
				fx->mErosionStart, fx->mErosionEnd, fx->mDistortion, fx->mEmissive, fx->mSoftDistance );
		}
		break;

	//---------
	case Line:
	//---------

		FX_AddLine( clientID, org, org2,
						fx->mSizeStart.GetVal(), fx->mSizeEnd.GetVal(), fx->mSizeParm.GetVal(),
						fx->mAlphaStart.GetVal(), fx->mAlphaEnd.GetVal(), fx->mAlphaParm.GetVal(),
						sRGB, eRGB, fx->mRGBParm.GetVal(),
						life, fx->mMediaHandles.GetHandle(), fx->mImpactFxHandles.GetHandle(), flags, modelNum, boltNum );
		break;

	//---------
	case Tail:
	//---------

		FX_AddTail( clientID, org, vel, accel,
						fx->mSizeStart.GetVal(), fx->mSizeEnd.GetVal(), fx->mSizeParm.GetVal(),
						fx->mLengthStart.GetVal(), fx->mLengthEnd.GetVal(), fx->mLengthParm.GetVal(),
						fx->mAlphaStart.GetVal(), fx->mAlphaEnd.GetVal(), fx->mAlphaParm.GetVal(),
						sRGB, eRGB, fx->mRGBParm.GetVal(),
						fx->mMin, fx->mMax, fx->mElasticity.GetVal(),
						fx->mDeathFxHandles.GetHandle(), fx->mImpactFxHandles.GetHandle(),
						life, fx->mMediaHandles.GetHandle(), flags, modelNum, boltNum );
		break;

	//----------------
	case Electricity:
	//----------------

		FX_AddElectricity( clientID, org, org2,
						fx->mSizeStart.GetVal(), fx->mSizeEnd.GetVal(), fx->mSizeParm.GetVal(),
						fx->mAlphaStart.GetVal(), fx->mAlphaEnd.GetVal(), fx->mAlphaParm.GetVal(),
						sRGB, eRGB, fx->mRGBParm.GetVal(),
						fx->mElasticity.GetVal(), life, fx->mMediaHandles.GetHandle(), flags, modelNum, boltNum );
		break;

	//---------
	case Cylinder:
	//---------

		FX_AddCylinder( clientID, org, ax[0],
						fx->mSizeStart.GetVal(), fx->mSizeEnd.GetVal(), fx->mSizeParm.GetVal(),
						fx->mSize2Start.GetVal(), fx->mSize2End.GetVal(), fx->mSize2Parm.GetVal(),
						fx->mLengthStart.GetVal(), fx->mLengthEnd.GetVal(), fx->mLengthParm.GetVal(),
						fx->mAlphaStart.GetVal(), fx->mAlphaEnd.GetVal(), fx->mAlphaParm.GetVal(),
						sRGB, eRGB, fx->mRGBParm.GetVal(),
						life, fx->mMediaHandles.GetHandle(), flags, modelNum, boltNum );
		break;

	//---------
	case Emitter:
	//---------

		// for chunk angles, you don't really need much control over the end result...you just want variation..
		VectorSet( ang,
					fx->mAngle1.GetVal(),
					fx->mAngle2.GetVal(),
					fx->mAngle3.GetVal() );

		vectoangles( ax[0], temp );
		VectorAdd( ang, temp, ang );

		VectorSet( angDelta,
					fx->mAngle1Delta.GetVal(),
					fx->mAngle2Delta.GetVal(),
					fx->mAngle3Delta.GetVal() );

		emitterModel = fx->mMediaHandles.GetHandle();

		FX_AddEmitter( org, vel, accel,
						fx->mSizeStart.GetVal(), fx->mSizeEnd.GetVal(), fx->mSizeParm.GetVal(),
						fx->mAlphaStart.GetVal(), fx->mAlphaEnd.GetVal(), fx->mAlphaParm.GetVal(),
						sRGB, eRGB, fx->mRGBParm.GetVal(),
						ang, angDelta,
						fx->mMin, fx->mMax, fx->mElasticity.GetVal(),
						fx->mDeathFxHandles.GetHandle(), fx->mImpactFxHandles.GetHandle(),
						fx->mEmitterFxHandles.GetHandle(),
						fx->mDensity.GetVal(), fx->mVariance.GetVal(),
						life, emitterModel, flags );
		break;

	//---------
	case Decal:
	//---------

		// I'm calling this function ( at least for now ) because it handles projecting
		//	the decal mark onto the surfaces properly.  This is especially important for large marks.
		// The downside is that it's much less flexible....
		CG_ImpactMark( fx->mMediaHandles.GetHandle(), org, ax[0], fx->mRotation.GetVal(),
			sRGB[0], sRGB[1], sRGB[2], fx->mAlphaStart.GetVal(),
			qtrue, fx->mSizeStart.GetVal(), qfalse );

		if (fx->mFlags & FX_GHOUL2_DECALS)
		{
			trace_t	tr;
			vec3_t	end;

			VectorMA(org, 64, ax[0], end);

			theFxHelper.G2Trace(&tr, org, NULL, NULL, end, ENTITYNUM_NONE, MASK_PLAYERSOLID);

			if (tr.entityNum < ENTITYNUM_WORLD &&
				g_entities[tr.entityNum].ghoul2.size())
			{
				gentity_t *ent = &g_entities[tr.entityNum];

				if ( ent != NULL )
				{
					vec3_t entOrg, hitDir;
					float entYaw;
					float firstModel = 0;
					if ( !(ent->s.eFlags&EF_NODRAW) )
					{//not drawn, no marks
						if ( ent->client )
						{
							VectorCopy( ent->client->ps.origin, entOrg );
						}
						else
						{
							VectorCopy( ent->currentOrigin, entOrg );
						}
						if ( ent->client )
						{
							entYaw = ent->client->ps.viewangles[YAW];
						}
						else
						{
							entYaw = ent->currentAngles[YAW];
						}
						//if ( VectorCompare( tr.plane.normal, vec3_origin ) )
						{//hunh, no plane?  Use trace dir
							VectorCopy( ax[0], hitDir );
						}
						/*
						else
						{
							VectorCopy( tr.plane.normal, hitDir );
						}
						*/

						CG_AddGhoul2Mark(fx->mMediaHandles.GetHandle(), fx->mSizeStart.GetVal(), tr.endpos, tr.plane.normal,
							tr.entityNum, entOrg, entYaw,
							ent->ghoul2, ent->s.modelScale, DF3_MsToUs( Q_irand(40000, 60000) ), firstModel);
					}
				}
			}
		}
		break;

	//-------------------
	case OrientedParticle:
	//-------------------

		if ( COrientedParticle *op = FX_AddOrientedParticle( clientID, org, ax[0], vel, accel,
					fx->mSizeStart.GetVal(), fx->mSizeEnd.GetVal(), fx->mSizeParm.GetVal(),
					fx->mAlphaStart.GetVal(), fx->mAlphaEnd.GetVal(), fx->mAlphaParm.GetVal(),
					sRGB, eRGB, fx->mRGBParm.GetVal(),
					fx->mRotation.GetVal(), fx->mRotationDelta.GetVal(),
					fx->mMin, fx->mMax, fx->mElasticity.GetVal(),
					fx->mDeathFxHandles.GetHandle(), fx->mImpactFxHandles.GetHandle(),
					life, fx->mMediaHandles.GetHandle(), flags, modelNum, boltNum ) )
		{
			op->SetFireParams( fx->mFlipbookCols, fx->mFlipbookRows, fx->mFlipbookFps,
				fx->mErosionStart, fx->mErosionEnd, fx->mDistortion, fx->mEmissive, fx->mSoftDistance );
		}
		break;

	//---------
	case Sound:
	//---------
		if (gEffectsInPortal)
		{ //could orient this anyway for panning, but eh. It's going to appear to the player in the sky the same place no matter what, so just make it a local sound.
			theFxHelper.PlayLocalSound( fx->mMediaHandles.GetHandle(), CHAN_AUTO );
		}
		else if ( fx->mSpawnFlags & FX_SND_LESS_ATTENUATION )
		{
			theFxHelper.PlaySound( org, ENTITYNUM_NONE, CHAN_LESS_ATTEN, fx->mMediaHandles.GetHandle() );
		}
		else
		{
			theFxHelper.PlaySound( org, ENTITYNUM_NONE, CHAN_AUTO, fx->mMediaHandles.GetHandle() );
		}
		break;
	//---------
	case FxRunner:
	//---------

		PlayEffect( fx->mPlayFxHandles.GetHandle(), org, ax );
		break;

	//---------
	case Light:
	//---------
	{
		vec3_t lightOrg;
		VectorCopy( org, lightOrg );
		// Offset surface-impact lights slightly along the surface normal so r_shadowMap
		// (ZNEAR = 4u) does not self-shadow the flash into the wall or floor.
		if ( VectorLengthSquared( ax[0] ) > 0.01f )
		{
			VectorMA( org, 10.0f, ax[0], lightOrg );
		}
		FX_AddLight( lightOrg, fx->mSizeStart.GetVal(), fx->mSizeEnd.GetVal(), fx->mSizeParm.GetVal(),
						sRGB, eRGB, fx->mRGBParm.GetVal(),
						life, fx->mFlags );
		break;
	}

	//---------
	case CameraShake:
	//---------
		// It calculates how intense the shake should be based on how close you are to the origin you pass in here
		//	elasticity is actually the intensity...radius is the distance in which the shake will have some effect
		//	life is how long the effect lasts.
		theFxHelper.CameraShake( org, fx->mElasticity.GetVal(), fx->mRadius.GetVal(), life );
		break;

	//--------------
	case ScreenFlash:
	//--------------

		FX_AddFlash( org,
					sRGB, eRGB, fx->mRGBParm.GetVal(),
					life, fx->mMediaHandles.GetHandle(), fx->mFlags );
		break;

	default:
		break;
	}

	// Track when we need to clean ourselves up if we are a copy
	if ( fx->mCopy )
	{
		fx->mRefCount--;

		if ( fx->mRefCount <= 0 )
		{
			delete fx;
		}
	}
}
