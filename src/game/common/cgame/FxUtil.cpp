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

#include "dffx/dffx_pool.h"

#include <algorithm>
#include <cstddef>
#include <deque>
#include <new>
#include <vector>

vec3_t	WHITE = {1.0f, 1.0f, 1.0f};

// FX-16: Pre-allocated slab pool (8,192 initial, growable to 16,384) replacing
// fixed effectList[MAX_EFFECTS=1200] and per-primitive heap `new`/`delete`.
static constexpr size_t kFxSlotStorageBytes = std::max( {
	sizeof( CParticle ),
	sizeof( CLine ),
	sizeof( CElectricity ),
	sizeof( CTail ),
	sizeof( CCylinder ),
	sizeof( CEmitter ),
	sizeof( CLight ),
	sizeof( COrientedParticle ),
	sizeof( CPoly ),
	sizeof( CBezier ),
	sizeof( CFlash )
} );

struct SEffectList
{
	alignas( std::max_align_t ) unsigned char mStorage[kFxSlotStorageBytes];
	CEffect		*mEffect = nullptr;
	int64_t		mKillTime = 0;
	bool		mPortal = false;
	bool		mOwnedByPool = false;
	int			mFxId = 0;		// which effect, for fx_census (0: not known)
	uint32_t	mLivePos = UINT32_MAX;
};

#define PI		3.14159f

static std::deque<SEffectList>	gFxSlots;
static std::vector<uint32_t>	gFxFreeSlots;
static std::vector<uint32_t>	gFxLiveSlots;
static uint32_t					gFxLastAllocSlot = UINT32_MAX;
SFxHelper		theFxHelper;

int				activeFx = 0;
int				mMax = 0;
int64_t		mMaxTime = 0;
int				drawnFx;
int				mParticles;
int				mOParticles;
int				mLines;
int				mTails;
bool			gFxDrawingPortal = false;
qboolean		fxInitialized = qfalse;

static void FX_EnsurePoolCapacity( uint32_t minSlots )
{
	if ( gFxSlots.size() >= minSlots )
	{
		return;
	}
	const uint32_t oldSize = static_cast<uint32_t>( gFxSlots.size() );
	gFxSlots.resize( minSlots );
	gFxFreeSlots.reserve( minSlots );
	gFxLiveSlots.reserve( minSlots );
	for ( uint32_t i = minSlots; i > oldSize; --i )
	{
		gFxFreeSlots.push_back( i - 1 );
	}
}

static void FX_FreeSlot( uint32_t slotIdx, bool runDie )
{
	if ( slotIdx >= gFxSlots.size() )
	{
		return;
	}
	SEffectList &slot = gFxSlots[slotIdx];
	CEffect *effect = slot.mEffect;
	if ( !effect )
	{
		return;
	}

	// Detach from live list first so re-entrant Die() spawns never collide.
	const bool ownedByPool = slot.mOwnedByPool;
	slot.mEffect = nullptr;
	slot.mOwnedByPool = false;
	if ( slot.mLivePos != UINT32_MAX && slot.mLivePos < gFxLiveSlots.size() )
	{
		const uint32_t pos = slot.mLivePos;
		const uint32_t lastSlot = gFxLiveSlots.back();
		gFxLiveSlots[pos] = lastSlot;
		gFxSlots[lastSlot].mLivePos = pos;
		gFxLiveSlots.pop_back();
		slot.mLivePos = UINT32_MAX;
	}
	if ( activeFx > 0 )
	{
		activeFx--;
	}

	if ( runDie )
	{
		effect->Die();
	}
	if ( ownedByPool )
	{
		effect->~CEffect();
	}
	else
	{
		delete effect;
	}
	gFxFreeSlots.push_back( slotIdx );
}

static uint32_t FX_AcquireSlot()
{
	if ( gFxSlots.empty() )
	{
		FX_EnsurePoolCapacity( dffx::kDefaultParticleCapacity );
	}
	if ( gFxFreeSlots.empty() )
	{
		if ( gFxSlots.size() < dffx::kMaxParticleCapacity )
		{
			const uint32_t nextCap = std::min<uint32_t>(
				dffx::kMaxParticleCapacity,
				static_cast<uint32_t>( gFxSlots.size() ) * 2u );
			FX_EnsurePoolCapacity( nextCap );
		}
		else if ( !gFxLiveSlots.empty() )
		{
			// Saturated at 16k ceiling: evict oldest live primitive cleanly.
			FX_FreeSlot( gFxLiveSlots[0], true );
		}
	}
	const uint32_t idx = gFxFreeSlots.back();
	gFxFreeSlots.pop_back();
	return idx;
}

template <typename T>
static T *FX_AllocEffect()
{
	static_assert( sizeof( T ) <= kFxSlotStorageBytes, "FX primitive exceeds slot storage" );
	const uint32_t idx = FX_AcquireSlot();
	SEffectList &slot = gFxSlots[idx];
	T *obj = ::new ( static_cast<void *>( slot.mStorage ) ) T();
	slot.mEffect = obj;
	slot.mOwnedByPool = true;
	slot.mLivePos = UINT32_MAX;
	gFxLastAllocSlot = idx;
	return obj;
}

//-------------------------
// FX_Free
//
// Frees all FX
//-------------------------
bool FX_Free( void )
{
	while ( !gFxLiveSlots.empty() )
	{
		FX_FreeSlot( gFxLiveSlots.back(), false );
	}
	for ( uint32_t i = 0; i < static_cast<uint32_t>( gFxSlots.size() ); ++i )
	{
		if ( gFxSlots[i].mEffect )
		{
			FX_FreeSlot( i, false );
		}
	}

	gFxLastAllocSlot = UINT32_MAX;
	activeFx = 0;

	theFxScheduler.Clean();
	return true;
}

void FX_ResetUtilState( void )
{
	if ( fxInitialized )
	{
		FX_Free();
	}
	else
	{
		gFxSlots.clear();
		gFxFreeSlots.clear();
		gFxLiveSlots.clear();
		theFxScheduler.Clean();
	}
	gFxLastAllocSlot = UINT32_MAX;
	activeFx = 0;
	mMax = 0;
	mMaxTime = 0;
	drawnFx = 0;
	mParticles = 0;
	mOParticles = 0;
	mLines = 0;
	mTails = 0;
	fxInitialized = qfalse;
}

//-------------------------
// FX_Stop
//
// Frees all active FX but leaves the templates
//-------------------------
void FX_Stop( void )
{
	while ( !gFxLiveSlots.empty() )
	{
		FX_FreeSlot( gFxLiveSlots.back(), false );
	}
	for ( uint32_t i = 0; i < static_cast<uint32_t>( gFxSlots.size() ); ++i )
	{
		if ( gFxSlots[i].mEffect )
		{
			FX_FreeSlot( i, false );
		}
	}

	gFxLastAllocSlot = UINT32_MAX;
	activeFx = 0;

	theFxScheduler.Clean(false);
}

//-------------------------
// FX_Init
//
// Preps system for use
//-------------------------
int	FX_Init( void )
{
	if ( fxInitialized == qfalse )
	{
		fxInitialized = qtrue;
		FX_EnsurePoolCapacity( dffx::kDefaultParticleCapacity );
	}

	FX_Free();

	mMax = 0;
	mMaxTime = 0;

	theFxHelper.Init();

	// A loaded save left the looped-effect array full of ids that belonged to
	// the PREVIOUS registration pass; this is where they are re-registered,
	// because by now the templates exist again.
	//
	extern void FX_CopeWithAnyLoadedSaveGames();
	FX_CopeWithAnyLoadedSaveGames();

	return true;
}


//-------------------------
// FX_ActiveFx
//
// Returns whether these are any active or scheduled effects
//-------------------------
bool FX_ActiveFx(void)
{
	return ((activeFx > 0) || (theFxScheduler.NumScheduledFx() > 0));
}


//-------------------------
// FX_Add
//
// Adds all fx to the view
//-------------------------
void FX_Add( bool portal )
{
	gFxDrawingPortal = portal;
	drawnFx = 0;
	mParticles = 0;
	mOParticles = 0;
	mLines = 0;
	mTails = 0;

	// Iterate compact live list (O(active) instead of scanning empty slots).
	// Snapshot size / index carefully so swap-remove and re-entrant spawns stay safe.
	size_t pos = 0;
	while ( pos < gFxLiveSlots.size() )
	{
		const uint32_t slotIdx = gFxLiveSlots[pos];
		SEffectList &ef = gFxSlots[slotIdx];
		if ( !ef.mEffect )
		{
			++pos;
			continue;
		}
		if ( portal != ef.mPortal )
		{
			++pos;
			continue;	//this one does not render in this scene
		}

		if ( theFxHelper.mTime > ef.mKillTime )
		{
			// Clean up old effects, calling any death effects as needed
			// this flag just has to be cleared otherwise death effects might not happen correctly
			ef.mEffect->ClearFlags( FX_KILL_ON_IMPACT );
			FX_FreeSlot( slotIdx, true );
			continue; // swap-remove placed another slot at `pos`
		}

		if ( ef.mEffect->Update() == false )
		{
			// We've been marked for death
			FX_FreeSlot( slotIdx, true );
			continue;
		}
		++pos;
	}

	if ( fx_debug.integer == 2 && !portal )
	{
		// A frame that is much longer or much shorter than usual makes every
		// other number in this report a lie, so level 2 shows the frame time
		// and nothing else.
		if ( theFxHelper.mFrameTime > DF3_MsToUs( 100 ) || theFxHelper.mFrameTime < DF3_MsToUs( 5 ) )
		{
			theFxHelper.Print( "theFxHelper.mFrameTime = %i\n", DF3_UsToMs( theFxHelper.mFrameTime ) );
		}
	}

	if ( fx_debug.integer == 1 && !portal )
	{
		if ( theFxHelper.mTime > mMaxTime )
		{
			// decay pretty harshly when we do it
			mMax *= 0.9f;
			mMaxTime = theFxHelper.mTime + DF3_MsToUs( 200 ); // decay 5 times a second if we haven't set a new max
		}
		if ( activeFx > mMax )
		{
			// but we can never be less that the current activeFx count
			mMax = activeFx;
			mMaxTime = theFxHelper.mTime + DF3_MsToUs( 4000 ); // since we just increased the max, hold it for at least 4 seconds
		}

		// Particles
		if ( mParticles > 500 )
		{
			theFxHelper.Print( ">Particles  ^1%4i  ", mParticles );
		}
		else if ( mParticles > 250 )
		{
			theFxHelper.Print( ">Particles  ^3%4i  ", mParticles );
		}
		else
		{
			theFxHelper.Print( ">Particles  %4i  ", mParticles );
		}

		// Lines
		if ( mLines > 500 )
		{
			theFxHelper.Print( ">Lines ^1%4i\n", mLines );
		}
		else if ( mLines > 250 )
		{
			theFxHelper.Print( ">Lines ^3%4i\n", mLines );
		}
		else
		{
			theFxHelper.Print( ">Lines %4i\n", mLines );
		}

		// OParticles
		if ( mOParticles > 500 )
		{
			theFxHelper.Print( ">OParticles ^1%4i  ", mOParticles );
		}
		else if ( mOParticles > 250 )
		{
			theFxHelper.Print( ">OParticles ^3%4i  ", mOParticles );
		}
		else
		{
			theFxHelper.Print( ">OParticles %4i  ", mOParticles );
		}

		// Tails
		if ( mTails > 400 )
		{
			theFxHelper.Print( ">Tails ^1%4i\n", mTails );
		}
		else if ( mTails > 200 )
		{
			theFxHelper.Print( ">Tails ^3%4i\n", mTails );
		}
		else
		{
			theFxHelper.Print( ">Tails %4i\n", mTails );
		}

		// Active
		if ( activeFx > 600 )
		{
			theFxHelper.Print( ">Active     ^1%4i  ", activeFx );
		}
		else if ( activeFx > 400 )
		{
			theFxHelper.Print( ">Active     ^3%4i  ", activeFx );
		}
		else
		{
			theFxHelper.Print( ">Active     %4i  ", activeFx );
		}

		// Drawn
		if ( drawnFx > 600 )
		{
			theFxHelper.Print( ">Drawn ^1%4i  ", drawnFx );
		}
		else if ( drawnFx > 400 )
		{
			theFxHelper.Print( ">Drawn ^3%4i  ", drawnFx );
		}
		else
		{
			theFxHelper.Print( ">Drawn %4i  ", drawnFx );
		}

		// Max
		if ( mMax > 600 )
		{
			theFxHelper.Print( ">Max ^1%4i  ", mMax );
		}
		else if ( mMax > 400 )
		{
			theFxHelper.Print( ">Max ^3%4i  ", mMax );
		}
		else
		{
			theFxHelper.Print( ">Max %4i  ", mMax );
		}

		// Scheduled
		if ( theFxScheduler.NumScheduledFx() > 100 )
		{
			theFxHelper.Print( ">Scheduled ^1%4i\n", theFxScheduler.NumScheduledFx() );
		}
		else if ( theFxScheduler.NumScheduledFx() > 50 )
		{
			theFxHelper.Print( ">Scheduled ^3%4i\n", theFxScheduler.NumScheduledFx() );
		}
		else
		{
			theFxHelper.Print( ">Scheduled %4i\n", theFxScheduler.NumScheduledFx() );
		}
	}
}


//-------------------------
// FX_AddPrimitive
//
// Note - in the editor, this function may change *pEffect to NULL, indicating that
// all effects are being stopped.
//-------------------------
extern bool gEffectsInPortal;	//from FxScheduler.cpp so i don't have to pass it in on EVERY FX_ADD*
extern int gFxCurrentId;	// FxScheduler.cpp

void FX_AddPrimitive( CEffect *pEffect, int64_t killTime )
{
	uint32_t slotIdx = UINT32_MAX;
	if ( gFxLastAllocSlot < gFxSlots.size() && gFxSlots[gFxLastAllocSlot].mEffect == pEffect )
	{
		slotIdx = gFxLastAllocSlot;
		gFxLastAllocSlot = UINT32_MAX;
	}
	else
	{
		slotIdx = FX_AcquireSlot();
		gFxSlots[slotIdx].mEffect = pEffect;
		gFxSlots[slotIdx].mOwnedByPool = false;
	}

	SEffectList &item = gFxSlots[slotIdx];
	item.mKillTime = theFxHelper.mTime + killTime;
	item.mPortal = gEffectsInPortal;	//global set in AddScheduledEffects
	item.mFxId = gFxCurrentId;
	item.mLivePos = static_cast<uint32_t>( gFxLiveSlots.size() );
	gFxLiveSlots.push_back( slotIdx );

	activeFx++;

	// Stash these in the primitive so it has easy access to the vals
	pEffect->SetTimeStart( theFxHelper.mTime );
	pEffect->SetTimeEnd( theFxHelper.mTime + killTime );
}


//-------------------------
//  FX_AddParticle

//-------------------------
//  FX_AddParticle
//-------------------------
CParticle *FX_AddParticle( int clientID, const vec3_t org, const vec3_t vel, const vec3_t accel, float gravity,
							float size1, float size2, double sizeParm,
							float alpha1, float alpha2, double alphaParm,
							const vec3_t rgb1, const vec3_t rgb2, double rgbParm,
							float rotation, float rotationDelta,
							const vec3_t min, const vec3_t max, float elasticity,
							int deathID, int impactID,
							int64_t killTime, qhandle_t shader, int flags, int modelNum, int boltNum )
{
	if ( theFxHelper.mFrameTime <= 0 )
	{ // disallow adding effects when the system is paused
		return nullptr;
	}

	CParticle *fx = FX_AllocEffect<CParticle>();

	if ( fx )
	{
		// THE GUARD, NOT THE UNCONDITIONAL RELATIVE SETUP. See FIX-50: this
		// factory spent part of 15 September putting EVERY particle's position
		// into mOrgOffset and zeroing mOrigin1, which only CParticle::Update's
		// FX_RELATIVE branch reads. A particle that is not following anything
		// therefore drew at the world origin.
		if ( flags & FX_RELATIVE && clientID >= 0 )
		{
			fx->SetOrigin1( nullptr );
			fx->SetOrgOffset( org );
		}
		else
		{
			fx->SetOrigin1( org );
		}

		// SetClient OUTSIDE the guard, unlike Academy and unlike the other five
		// factories. CEffect's constructor memsets only mRefEnt, so mClientID,
		// mModelNum and mBoltNum are uninitialised until something sets them -
		// and Update reads them whenever the FLAGS carry FX_RELATIVE, which is
		// a separate condition from clientID >= 0. No .efx can set that flag
		// (no parse key maps to it), but CreateEffect's muzzle path ORs it in
		// unconditionally, so a muzzle effect played with clientID < 0 would
		// read three uninitialised ints. One line, and the window closes.
		// All six clientID factories now do this - FIX-51 closed the other four.
		fx->SetClient( clientID, modelNum, boltNum );
		fx->SetVel( vel );
		fx->SetAccel( accel );
		fx->SetGravity( gravity );

		// RGB----------------
		fx->SetRGBStart( rgb1 );
		fx->SetRGBEnd( rgb2 );

		if (( flags & FX_RGB_PARM_MASK ) == FX_RGB_WAVE )
		{
			fx->SetRGBParm( rgbParm * PI * 0.001f );
		}
		else if ( flags & FX_RGB_PARM_MASK )
		{
			// rgbParm should be a value from 0-100..
			fx->SetRGBParm( rgbParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Alpha----------------
		fx->SetAlphaStart( alpha1 );
		fx->SetAlphaEnd( alpha2 );

		if (( flags & FX_ALPHA_PARM_MASK ) == FX_ALPHA_WAVE )
		{
			fx->SetAlphaParm( alphaParm * PI * 0.001f );
		}
		else if ( flags & FX_ALPHA_PARM_MASK )
		{
			fx->SetAlphaParm( alphaParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Size----------------
		fx->SetSizeStart( size1 );
		fx->SetSizeEnd( size2 );

		if (( flags & FX_SIZE_PARM_MASK ) == FX_SIZE_WAVE )
		{
			fx->SetSizeParm( sizeParm * PI * 0.001f );
		}
		else if ( flags & FX_SIZE_PARM_MASK )
		{
			fx->SetSizeParm( sizeParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		fx->SetFlags( flags );
		fx->SetShader( shader );
		fx->SetRotation( rotation );
		fx->SetRotationDelta( rotationDelta );
		// NO LONGER HARD ZEROES. These three were fixed because the only
		// caller was the entity-relative path, which never bounced anything;
		// a bolted effect comes from the same templates as a placed one and
		// its bounce, death and impact behaviour has to survive the trip.
		fx->SetElasticity( elasticity );
		fx->SetMin( min );
		fx->SetMax( max );
		fx->SetDeathFxID( deathID );
		fx->SetImpactFxID( impactID );

		FX_AddPrimitive( fx, killTime );
	}

	return fx;
}

//-------------------------
//  FX_AddLine
//-------------------------
// Academy's signature, taken whole on 14 September so that the callers can be
// one text in both games. The two parameters Outcast never had are clientID and
// impactFX_id, and they were not decoration: without the first this overload
// could not place a line RELATIVE TO A BOLT, so Outcast needed a second, almost
// identical function to do it, and without the second a line could not carry an
// impact effect at all.
//
// Nothing in Outcast changes by taking them. Every existing caller passes -1 and
// 0, which is exactly what the function did before: clientID of -1 fails the
// FX_RELATIVE test and falls into the absolute branch, and an impact id of 0 is
// the same nothing CLine starts with.
CLine *FX_AddLine( int clientID, vec3_t start, vec3_t end, float size1, float size2, double sizeParm,
									float alpha1, float alpha2, double alphaParm,
									vec3_t sRGB, vec3_t eRGB, double rgbParm,
									int64_t killTime, qhandle_t shader, int impactFX_id, int flags, int modelNum, int boltNum )
{
	if ( theFxHelper.mFrameTime <= 0 )
	{ // disallow adding new effects when the system is paused
		return nullptr;
	}

	CLine *fx = FX_AllocEffect<CLine>();

	if ( fx )
	{
		if ( flags & FX_RELATIVE && clientID >= 0 )
		{
			fx->SetOrigin1( nullptr );
			fx->SetOrgOffset( start ); //offset from bolt pos
			fx->SetVel( end );	//vel is the vector offset from bolt+orgOffset
		}
		else
		{
			fx->SetOrigin1( start );
			fx->SetOrigin2( end );
		}
		// SetClient OUTSIDE the guard - FIX-51, the same reasoning as in
		// FX_AddParticle and FX_AddTail (40b4be9). CEffect's constructor memsets
		// only mRefEnt, so mClientID, mModelNum and mBoltNum are uninitialised
		// until something writes them, and Update reads mClientID whenever the
		// FLAGS carry FX_RELATIVE - which is NOT the same condition as
		// clientID >= 0. CFxScheduler::CreateEffect's muzzle path ORs
		// FX_RELATIVE in unconditionally, so a clientID below zero arriving
		// there would leave three uninitialised ints for Update to read.
		//
		// NO CALLER HAS BEEN SHOWN TO PASS A NEGATIVE clientID down that path -
		// every two-argument PlayEffect in either tree hands it an entity or
		// client number - so this is not a repair for a defect anyone has seen.
		// It costs one line, it closes the window, and it makes all six
		// clientID factories say the same thing, which is what ARC-03 is for.
		fx->SetClient( clientID, modelNum, boltNum );

		// RGB----------------
		fx->SetRGBStart( sRGB );
		fx->SetRGBEnd( eRGB );

		if (( flags & FX_RGB_PARM_MASK ) == FX_RGB_WAVE )
		{
			fx->SetRGBParm( rgbParm * PI * 0.001f );
		}
		else if ( flags & FX_RGB_PARM_MASK )
		{
			// rgbParm should be a value from 0-100..
			fx->SetRGBParm( rgbParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Alpha----------------
		fx->SetAlphaStart( alpha1 );
		fx->SetAlphaEnd( alpha2 );

		if (( flags & FX_ALPHA_PARM_MASK ) == FX_ALPHA_WAVE )
		{
			fx->SetAlphaParm( alphaParm * PI * 0.001f );
		}
		else if ( flags & FX_ALPHA_PARM_MASK )
		{
			fx->SetAlphaParm( alphaParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Size----------------
		fx->SetSizeStart( size1 );
		fx->SetSizeEnd( size2 );

		if (( flags & FX_SIZE_PARM_MASK ) == FX_SIZE_WAVE )
		{
			fx->SetSizeParm( sizeParm * PI * 0.001f );
		}
		else if ( flags & FX_SIZE_PARM_MASK )
		{
			fx->SetSizeParm( sizeParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		fx->SetShader( shader );
		fx->SetFlags( flags );

		fx->SetSTScale( 1.0f, 1.0f );
		fx->SetImpactFxID( impactFX_id );

		FX_AddPrimitive( fx, killTime );
		// in the editor, fx may now be NULL
	}

	return fx;
}



//-------------------------
//  FX_AddElectricity
//-------------------------
CElectricity *FX_AddElectricity( int clientID, vec3_t start, vec3_t end, float size1, float size2, double sizeParm,
									float alpha1, float alpha2, double alphaParm,
									vec3_t sRGB, vec3_t eRGB, double rgbParm,
									float chaos, int64_t killTime, qhandle_t shader, int flags, int modelNum, int boltNum )
{
	if ( theFxHelper.mFrameTime <= 0 )
	{ // disallow adding new effects when the system is paused
		return nullptr;
	}

	CElectricity *fx = FX_AllocEffect<CElectricity>();

	if ( fx )
	{
		if ( flags & FX_RELATIVE && clientID >= 0 )
		{
			fx->SetOrigin1( nullptr );
			fx->SetOrgOffset( start );	// offset from the bolt point
			fx->SetVel( end );			// and end is a vector in the bolt's frame
		}
		else
		{
			fx->SetOrigin1( start );
			fx->SetOrigin2( end );
		}
		// SetClient OUTSIDE the guard - FIX-51, see the note in FX_AddLine.
		fx->SetClient( clientID, modelNum, boltNum );

		// RGB----------------
		fx->SetRGBStart( sRGB );
		fx->SetRGBEnd( eRGB );

		if (( flags & FX_RGB_PARM_MASK ) == FX_RGB_WAVE )
		{
			fx->SetRGBParm( rgbParm * PI * 0.001f );
		}
		else if ( flags & FX_RGB_PARM_MASK )
		{
			// rgbParm should be a value from 0-100..
			fx->SetRGBParm( rgbParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Alpha----------------
		fx->SetAlphaStart( alpha1 );
		fx->SetAlphaEnd( alpha2 );

		if (( flags & FX_ALPHA_PARM_MASK ) == FX_ALPHA_WAVE )
		{
			fx->SetAlphaParm( alphaParm * PI * 0.001f );
		}
		else if ( flags & FX_ALPHA_PARM_MASK )
		{
			fx->SetAlphaParm( alphaParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Size----------------
		fx->SetSizeStart( size1 );
		fx->SetSizeEnd( size2 );

		if (( flags & FX_SIZE_PARM_MASK ) == FX_SIZE_WAVE )
		{
			fx->SetSizeParm( sizeParm * PI * 0.001f );
		}
		else if ( flags & FX_SIZE_PARM_MASK )
		{
			fx->SetSizeParm( sizeParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		fx->SetShader( shader );
		fx->SetFlags( flags );
		fx->SetChaos( chaos );

		fx->SetSTScale( 1.0f, 1.0f );

		FX_AddPrimitive( fx, killTime );
		// in the editor, fx may now be NULL?
		if ( fx )
		{
			fx->Initialize();
		}
	}

	return fx;
}


//-------------------------
//  FX_AddTail

//-------------------------
//  FX_AddTail
//-------------------------
CTail *FX_AddTail( int clientID, vec3_t org, vec3_t vel, vec3_t accel,
							float size1, float size2, double sizeParm,
							float length1, float length2, double lengthParm,
							float alpha1, float alpha2, double alphaParm,
							vec3_t sRGB, vec3_t eRGB, double rgbParm,
							vec3_t min, vec3_t max, float elasticity,
							int deathID, int impactID,
							int64_t killTime, qhandle_t shader, int flags, int modelNum, int boltNum )
{
	if ( theFxHelper.mFrameTime <= 0 )
	{ // disallow adding effects when the system is paused
		return nullptr;
	}

	CTail *fx = FX_AllocEffect<CTail>();

	if ( fx )
	{
		// THE GUARD, NOT THE UNCONDITIONAL RELATIVE SETUP. See FIX-50: this
		// factory spent part of 15 September putting EVERY tail's position into
		// mOrgOffset and zeroing mOrigin1, which only the FX_RELATIVE branch
		// reads. A tail that is not following anything drew at the world origin.
		if ( flags & FX_RELATIVE && clientID >= 0 )
		{
			fx->SetOrigin1( nullptr );
			fx->SetOrgOffset( org );
		}
		else
		{
			fx->SetOrigin1( org );
		}

		// SetClient OUTSIDE the guard, unlike Academy and unlike the other five
		// factories. CEffect's constructor memsets only mRefEnt, so mClientID,
		// mModelNum and mBoltNum are uninitialised until something sets them -
		// and Update reads them whenever the FLAGS carry FX_RELATIVE, which is
		// a separate condition from clientID >= 0. No .efx can set that flag
		// (no parse key maps to it), but CreateEffect's muzzle path ORs it in
		// unconditionally, so a muzzle effect played with clientID < 0 would
		// read three uninitialised ints. One line, and the window closes.
		// All six clientID factories now do this - FIX-51 closed the other four.
		fx->SetClient( clientID, modelNum, boltNum );
		fx->SetVel( vel );
		fx->SetAccel( accel );

		// RGB----------------
		fx->SetRGBStart( sRGB );
		fx->SetRGBEnd( eRGB );

		if (( flags & FX_RGB_PARM_MASK ) == FX_RGB_WAVE )
		{
			fx->SetRGBParm( rgbParm * PI * 0.001f );
		}
		else if ( flags & FX_RGB_PARM_MASK )
		{
			// rgbParm should be a value from 0-100..
			fx->SetRGBParm( rgbParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Alpha----------------
		fx->SetAlphaStart( alpha1 );
		fx->SetAlphaEnd( alpha2 );

		if (( flags & FX_ALPHA_PARM_MASK ) == FX_ALPHA_WAVE )
		{
			fx->SetAlphaParm( alphaParm * PI * 0.001f );
		}
		else if ( flags & FX_ALPHA_PARM_MASK )
		{
			fx->SetAlphaParm( alphaParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Size----------------
		fx->SetSizeStart( size1 );
		fx->SetSizeEnd( size2 );

		if (( flags & FX_SIZE_PARM_MASK ) == FX_SIZE_WAVE )
		{
			fx->SetSizeParm( sizeParm * PI * 0.001f );
		}
		else if ( flags & FX_SIZE_PARM_MASK )
		{
			fx->SetSizeParm( sizeParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Length----------------
		fx->SetLengthStart( length1 );
		fx->SetLengthEnd( length2 );

		if (( flags & FX_LENGTH_PARM_MASK ) == FX_LENGTH_WAVE )
		{
			fx->SetLengthParm( lengthParm * PI * 0.001f );
		}
		else if ( flags & FX_LENGTH_PARM_MASK )
		{
			fx->SetLengthParm( lengthParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		fx->SetFlags( flags );
		fx->SetShader( shader );
		fx->SetElasticity( elasticity );
		fx->SetMin( min );
		fx->SetMax( max );
		fx->SetSTScale( 1.0f, 1.0f );
		fx->SetDeathFxID( deathID );
		fx->SetImpactFxID( impactID );

		FX_AddPrimitive( fx, killTime );
		// in the editor, fx may now be NULL
	}

	return fx;
}

//-------------------------
//  FX_AddCylinder
//-------------------------
CCylinder *FX_AddCylinder( int clientID, vec3_t start, vec3_t normal,
							float size1s, float size1e, double sizeParm,
							float size2s, float size2e, double size2Parm,
							float length1, float length2, double lengthParm,
							float alpha1, float alpha2, double alphaParm,
							vec3_t rgb1, vec3_t rgb2, double rgbParm,
							int64_t killTime, qhandle_t shader, int flags, int modelNum, int boltNum )
{
	if ( theFxHelper.mFrameTime <= 0 )
	{ // disallow adding new effects when the system is paused
		return nullptr;
	}

	CCylinder *fx = FX_AllocEffect<CCylinder>();

	if ( fx )
	{
		if ( flags & FX_RELATIVE && clientID >= 0 )
		{
			fx->SetOrigin1( nullptr );
			fx->SetOrgOffset( start );	// offset from the bolt point
			// The relative form never uses the normal: the bolt's own forward
			// is the axis. Academy leaves its SetNormal commented out here and
			// says so; the comment is kept rather than the dead call.
		}
		else
		{
			fx->SetOrigin1( start );
			fx->SetNormal( normal );
		}
		// SetClient OUTSIDE the guard - FIX-51, see the note in FX_AddLine.
		fx->SetClient( clientID, modelNum, boltNum );

		// RGB----------------
		fx->SetRGBStart( rgb1 );
		fx->SetRGBEnd( rgb2 );

		if (( flags & FX_RGB_PARM_MASK ) == FX_RGB_WAVE )
		{
			fx->SetRGBParm( rgbParm * PI * 0.001f );
		}
		else if ( flags & FX_RGB_PARM_MASK )
		{
			// rgbParm should be a value from 0-100..
			fx->SetRGBParm( rgbParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Size1----------------
		fx->SetSizeStart( size1s );
		fx->SetSizeEnd( size1e );

		if (( flags & FX_SIZE_PARM_MASK ) == FX_SIZE_WAVE )
		{
			fx->SetSizeParm( sizeParm * PI * 0.001f );
		}
		else if ( flags & FX_SIZE_PARM_MASK )
		{
			fx->SetSizeParm( sizeParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Size2----------------
		fx->SetSize2Start( size2s );
		fx->SetSize2End( size2e );

		if (( flags & FX_SIZE2_PARM_MASK ) == FX_SIZE2_WAVE )
		{
			fx->SetSize2Parm( size2Parm * PI * 0.001f );
		}
		else if ( flags & FX_SIZE2_PARM_MASK )
		{
			fx->SetSize2Parm( size2Parm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Length1---------------
		fx->SetLengthStart( length1 );
		fx->SetLengthEnd( length2 );

		if (( flags & FX_LENGTH_PARM_MASK ) == FX_LENGTH_WAVE )
		{
			fx->SetLengthParm( lengthParm * PI * 0.001f );
		}
		else if ( flags & FX_LENGTH_PARM_MASK )
		{
			fx->SetLengthParm( lengthParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Alpha----------------
		fx->SetAlphaStart( alpha1 );
		fx->SetAlphaEnd( alpha2 );

		if (( flags & FX_ALPHA_PARM_MASK ) == FX_ALPHA_WAVE )
		{
			fx->SetAlphaParm( alphaParm * PI * 0.001f );
		}
		else if ( flags & FX_ALPHA_PARM_MASK )
		{
			fx->SetAlphaParm( alphaParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		fx->SetShader( shader );
		fx->SetFlags( flags );

		FX_AddPrimitive( fx, killTime );
	}

	return fx;
}

//-------------------------
//  FX_AddEmitter
//-------------------------
CEmitter *FX_AddEmitter( vec3_t org, vec3_t vel, vec3_t accel,
								float size1, float size2, double sizeParm,
								float alpha1, float alpha2, double alphaParm,
								vec3_t rgb1, vec3_t rgb2, double rgbParm,
								vec3_t angs, vec3_t deltaAngs,
								vec3_t min, vec3_t max, float elasticity,
								int deathID, int impactID, int emitterID,
								float density, float variance,
								int64_t killTime, qhandle_t model, int flags = 0 )
{
	if ( theFxHelper.mFrameTime <= 0 )
	{ // disallow adding effects when the system is paused
		return nullptr;
	}

	CEmitter *fx = FX_AllocEffect<CEmitter>();

	if ( fx )
	{
		fx->SetOrigin1( org );
		fx->SetVel( vel );
		fx->SetAccel( accel );

		// RGB----------------
		fx->SetRGBStart( rgb1 );
		fx->SetRGBEnd( rgb2 );

		if (( flags & FX_RGB_PARM_MASK ) == FX_RGB_WAVE )
		{
			fx->SetRGBParm( rgbParm * PI * 0.001f );
		}
		else if ( flags & FX_RGB_PARM_MASK )
		{
			// rgbParm should be a value from 0-100..
			fx->SetRGBParm( rgbParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Size----------------
		fx->SetSizeStart( size1 );
		fx->SetSizeEnd( size2 );

		if (( flags & FX_SIZE_PARM_MASK ) == FX_SIZE_WAVE )
		{
			fx->SetSizeParm( sizeParm * PI * 0.001f );
		}
		else if ( flags & FX_SIZE_PARM_MASK )
		{
			fx->SetSizeParm( sizeParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Alpha----------------
		fx->SetAlphaStart( alpha1 );
		fx->SetAlphaEnd( alpha2 );

		if (( flags & FX_ALPHA_PARM_MASK ) == FX_ALPHA_WAVE )
		{
			fx->SetAlphaParm( alphaParm * PI * 0.001f );
		}
		else if ( flags & FX_ALPHA_PARM_MASK )
		{
			fx->SetAlphaParm( alphaParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		fx->SetAngles( angs );
		fx->SetAngleDelta( deltaAngs );
		fx->SetFlags( flags );
		fx->SetModel( model );
		fx->SetElasticity( elasticity );
		fx->SetMin( min );
		fx->SetMax( max );
		fx->SetDeathFxID( deathID );
		fx->SetImpactFxID( impactID );
		fx->SetEmitterFxID( emitterID );
		fx->SetDensity( density );
		fx->SetVariance( variance );
		fx->SetOldTime( theFxHelper.mTime );

		fx->SetLastOrg( org );
		fx->SetLastVel( vel );

		FX_AddPrimitive( fx, killTime );
		// in the editor, fx may now be NULL
	}

	return fx;
}

//-------------------------
//  FX_AddLight
//-------------------------
CLight *FX_AddLight( vec3_t org, float size1, float size2, double sizeParm,
							vec3_t rgb1, vec3_t rgb2, double rgbParm,
							int64_t killTime, int flags = 0 )
{
	if ( theFxHelper.mFrameTime <= 0 )
	{ // disallow adding effects when the system is paused
		return nullptr;
	}

	CLight *fx = FX_AllocEffect<CLight>();

	if ( fx )
	{
		fx->SetOrigin1( org );

		// RGB----------------
		fx->SetRGBStart( rgb1 );
		fx->SetRGBEnd( rgb2 );

		if (( flags & FX_RGB_PARM_MASK ) == FX_RGB_WAVE )
		{
			fx->SetRGBParm( rgbParm * PI * 0.001f );
		}
		else if ( flags & FX_RGB_PARM_MASK )
		{
			// rgbParm should be a value from 0-100..
			fx->SetRGBParm( rgbParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Size----------------
		fx->SetSizeStart( size1 );
		fx->SetSizeEnd( size2 );

		if (( flags & FX_SIZE_PARM_MASK ) == FX_SIZE_WAVE )
		{
			fx->SetSizeParm( sizeParm * PI * 0.001f );
		}
		else if ( flags & FX_SIZE_PARM_MASK )
		{
			fx->SetSizeParm( sizeParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		fx->SetFlags( flags );

		FX_AddPrimitive( fx, killTime );
		// in the editor, fx may now be NULL
	}

	return fx;

}


//-------------------------
//  FX_AddOrientedParticle
//-------------------------
COrientedParticle *FX_AddOrientedParticle( int clientID, vec3_t org, vec3_t norm, vec3_t vel, vec3_t accel,
						float size1, float size2, double sizeParm,
						float alpha1, float alpha2, double alphaParm,
						vec3_t rgb1, vec3_t rgb2, double rgbParm,
						float rotation, float rotationDelta,
						vec3_t min, vec3_t max, float bounce,
						int deathID, int impactID,
						int64_t killTime, qhandle_t shader, int flags, int modelNum, int boltNum )
{
	if ( theFxHelper.mFrameTime <= 0 )
	{ // disallow adding effects when the system is paused
		return nullptr;
	}

	COrientedParticle *fx = FX_AllocEffect<COrientedParticle>();

	if ( fx )
	{
		if ( flags & FX_RELATIVE && clientID >= 0 )
		{
			fx->SetOrigin1( nullptr );
			fx->SetOrgOffset( org );	// offset from the bolt point
			fx->SetNormalOffset( norm );
		}
		else
		{
			fx->SetOrigin1( org );
			fx->SetNormal( norm );
		}
		// SetClient OUTSIDE the guard - FIX-51, see the note in FX_AddLine.
		fx->SetClient( clientID, modelNum, boltNum );
		fx->SetVel( vel );
		fx->SetAccel( accel );

		// RGB----------------
		fx->SetRGBStart( rgb1 );
		fx->SetRGBEnd( rgb2 );

		if (( flags & FX_RGB_PARM_MASK ) == FX_RGB_WAVE )
		{
			fx->SetRGBParm( rgbParm * PI * 0.001f );
		}
		else if ( flags & FX_RGB_PARM_MASK )
		{
			// rgbParm should be a value from 0-100..
			fx->SetRGBParm( rgbParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Alpha----------------
		fx->SetAlphaStart( alpha1 );
		fx->SetAlphaEnd( alpha2 );

		if (( flags & FX_ALPHA_PARM_MASK ) == FX_ALPHA_WAVE )
		{
			fx->SetAlphaParm( alphaParm * PI * 0.001f );
		}
		else if ( flags & FX_ALPHA_PARM_MASK )
		{
			fx->SetAlphaParm( alphaParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Size----------------
		fx->SetSizeStart( size1 );
		fx->SetSizeEnd( size2 );

		if (( flags & FX_SIZE_PARM_MASK ) == FX_SIZE_WAVE )
		{
			fx->SetSizeParm( sizeParm * PI * 0.001f );
		}
		else if ( flags & FX_SIZE_PARM_MASK )
		{
			fx->SetSizeParm( sizeParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		fx->SetFlags( flags );
		fx->SetShader( shader );
		fx->SetRotation( rotation );
		fx->SetRotationDelta( rotationDelta );
		fx->SetElasticity( bounce );
		fx->SetMin( min );
		fx->SetMax( max );
		fx->SetDeathFxID( deathID );
		fx->SetImpactFxID( impactID );

		FX_AddPrimitive( fx, killTime );
		// in the editor, fx may now be NULL
	}

	return fx;
}


//-------------------------
//  FX_AddPoly
//-------------------------
CPoly *FX_AddPoly( vec3_t *verts, vec2_t *st, int numVerts,
							vec3_t vel, vec3_t accel,
							float alpha1, float alpha2, double alphaParm,
							vec3_t rgb1, vec3_t rgb2, double rgbParm,
							vec3_t rotationDelta, float bounce, int64_t motionDelay,
							int64_t killTime, qhandle_t shader, int flags )
{
	if ( theFxHelper.mFrameTime <= 0 || !verts )
	{ // disallow adding effects when the system is paused or the user doesn't pass in a vert array
		return nullptr;
	}

	CPoly *fx = FX_AllocEffect<CPoly>();

	if ( fx )
	{
		// Do a cheesy copy of the verts and texture coords into our own structure
		for ( int i = 0; i < numVerts; i++ )
		{
			VectorCopy( verts[i], fx->mOrg[i] );
			VectorCopy2( st[i], fx->mST[i] );
		}

		fx->SetVel( vel );
		fx->SetAccel( accel );

		// RGB----------------
		fx->SetRGBStart( rgb1 );
		fx->SetRGBEnd( rgb2 );

		if (( flags & FX_RGB_PARM_MASK ) == FX_RGB_WAVE )
		{
			fx->SetRGBParm( rgbParm * PI * 0.001f );
		}
		else if ( flags & FX_RGB_PARM_MASK )
		{
			// rgbParm should be a value from 0-100..
			fx->SetRGBParm( rgbParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Alpha----------------
		fx->SetAlphaStart( alpha1 );
		fx->SetAlphaEnd( alpha2 );

		if (( flags & FX_ALPHA_PARM_MASK ) == FX_ALPHA_WAVE )
		{
			fx->SetAlphaParm( alphaParm * PI * 0.001f );
		}
		else if ( flags & FX_ALPHA_PARM_MASK )
		{
			fx->SetAlphaParm( alphaParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		fx->SetFlags( flags );
		fx->SetShader( shader );
		fx->SetRot( rotationDelta );
		fx->SetElasticity( bounce );
		fx->SetMotionTimeStamp( motionDelay );
		fx->SetNumVerts( numVerts );

		// Now that we've set our data up, let's process it into a useful format
		fx->PolyInit();

		FX_AddPrimitive( fx, killTime );
		// in the editor, fx may now be NULL
	}

	return fx;
}


//-------------------------
//  FX_AddBezier
//-------------------------
CBezier *FX_AddBezier( const vec3_t start, const vec3_t end,
						const vec3_t control1, const vec3_t control1Vel,
						const vec3_t control2, const vec3_t control2Vel,
						float size1, float size2, double sizeParm,
						float alpha1, float alpha2, double alphaParm,
						const vec3_t sRGB, const vec3_t eRGB, const double rgbParm,
						int64_t killTime, qhandle_t shader, int flags )
{
	if ( theFxHelper.mFrameTime <= 0 )
	{ // disallow adding new effects when the system is paused
		return nullptr;
	}

	CBezier *fx = FX_AllocEffect<CBezier>();

	if ( fx )
	{
		fx->SetOrigin1( start );
		fx->SetOrigin2( end );

		fx->SetControlPoints( control1, control2 );
		fx->SetControlVel( control1Vel, control2Vel );

		// RGB----------------
		fx->SetRGBStart( sRGB );
		fx->SetRGBEnd( eRGB );

		if (( flags & FX_RGB_PARM_MASK ) == FX_RGB_WAVE )
		{
			fx->SetRGBParm( rgbParm * PI * 0.001f );
		}
		else if ( flags & FX_RGB_PARM_MASK )
		{
			// rgbParm should be a value from 0-100..
			fx->SetRGBParm( rgbParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Alpha----------------
		fx->SetAlphaStart( alpha1 );
		fx->SetAlphaEnd( alpha2 );

		if (( flags & FX_ALPHA_PARM_MASK ) == FX_ALPHA_WAVE )
		{
			fx->SetAlphaParm( alphaParm * PI * 0.001f );
		}
		else if ( flags & FX_ALPHA_PARM_MASK )
		{
			fx->SetAlphaParm( alphaParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Size----------------
		fx->SetSizeStart( size1 );
		fx->SetSizeEnd( size2 );

		if (( flags & FX_SIZE_PARM_MASK ) == FX_SIZE_WAVE )
		{
			fx->SetSizeParm( sizeParm * PI * 0.001f );
		}
		else if ( flags & FX_SIZE_PARM_MASK )
		{
			fx->SetSizeParm( sizeParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		fx->SetShader( shader );
		fx->SetFlags( flags );

		fx->SetSTScale( 1.0f, 1.0f );

		FX_AddPrimitive( fx, killTime );
	}

	return fx;
}

//-------------------------
//  FX_AddFlash
//-------------------------
CFlash *FX_AddFlash( vec3_t origin, vec3_t sRGB, vec3_t eRGB, double rgbParm,
						int64_t killTime, qhandle_t shader, int flags = 0 )
{
	if ( theFxHelper.mFrameTime <= 0 )
	{ // disallow adding new effects when the system is paused
		return nullptr;
	}

	CFlash *fx = FX_AllocEffect<CFlash>();

	if ( fx )
	{
		fx->SetOrigin1( origin );

		// RGB----------------
		fx->SetRGBStart( sRGB );
		fx->SetRGBEnd( eRGB );

		if (( flags & FX_RGB_PARM_MASK ) == FX_RGB_WAVE )
		{
			fx->SetRGBParm( rgbParm * PI * 0.001f );
		}
		else if ( flags & FX_RGB_PARM_MASK )
		{
			// rgbParm should be a value from 0-100..
			fx->SetRGBParm( rgbParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

/*		// Alpha----------------
		fx->SetAlphaStart( alpha1 );
		fx->SetAlphaEnd( alpha2 );

		if (( flags & FX_ALPHA_PARM_MASK ) == FX_ALPHA_WAVE )
		{
			fx->SetAlphaParm( alphaParm * PI * 0.001f );
		}
		else if ( flags & FX_ALPHA_PARM_MASK )
		{
			fx->SetAlphaParm( alphaParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}

		// Size----------------
		fx->SetSizeStart( size1 );
		fx->SetSizeEnd( size2 );

		if (( flags & FX_SIZE_PARM_MASK ) == FX_SIZE_WAVE )
		{
			fx->SetSizeParm( sizeParm * PI * 0.001f );
		}
		else if ( flags & FX_SIZE_PARM_MASK )
		{
			fx->SetSizeParm( sizeParm * 0.01 * (double)killTime + (double)theFxHelper.mTime );
		}
*/
		fx->SetShader( shader );
		fx->SetFlags( flags );

//		fx->SetSTScale( 1.0f, 1.0f );

		fx->Init();

		FX_AddPrimitive( fx, killTime );
	}

	return fx;
}

//-------------------------------------------------------
// Functions for limited backward compatibility with EF.
//	These calls can be used for simple programmatic
//	effects, temp effects or debug graphics.
// Note that this is not an all-inclusive list of
//	fx add functions from EF, nor are the calls guaranteed
//	to produce the exact same result.
//-------------------------------------------------------

//---------------------------------------------------
void FX_AddSprite( vec3_t origin, vec3_t vel, vec3_t accel,
							float scale, float dscale,
							float sAlpha, float eAlpha,
							float rotation, float bounce,
							int64_t life, qhandle_t shader, int flags )
{
	FX_AddParticle( -1, origin, vel, accel, 0, scale, scale, 0,
							sAlpha, eAlpha, FX_ALPHA_LINEAR,
							WHITE, WHITE, 0,
							rotation, 0,
							vec3_origin, vec3_origin, bounce,
							0, 0,
							life, shader, flags );
}

//---------------------------------------------------
void FX_AddSprite( vec3_t origin, vec3_t vel, vec3_t accel,
							float scale, float dscale,
							float sAlpha, float eAlpha,
							vec3_t sRGB, vec3_t eRGB,
							float rotation, float bounce,
							int64_t life, qhandle_t shader, int flags )
{
	FX_AddParticle( -1, origin, vel, accel, 0, scale, scale, 0,
							sAlpha, eAlpha, FX_ALPHA_LINEAR,
							sRGB, eRGB, 0,
							rotation, 0,
							vec3_origin, vec3_origin, bounce,
							0, 0,
							life, shader, flags );
}

//---------------------------------------------------
void FX_AddLine( vec3_t start, vec3_t end, float stScale,
							float width, float dwidth,
							float sAlpha, float eAlpha,
							int64_t life, qhandle_t shader, int flags )
{
	FX_AddLine( -1, start, end, width, width, 0,
							sAlpha, eAlpha, FX_ALPHA_LINEAR,
							WHITE, WHITE, 0,
							life, shader, 0, 0 );
}

//---------------------------------------------------
void FX_AddLine( vec3_t start, vec3_t end, float stScale,
							float width, float dwidth,
							float sAlpha, float eAlpha,
							vec3_t sRGB, vec3_t eRGB,
							int64_t life, qhandle_t shader, int flags )
{
	FX_AddLine( -1, start, end, width, width, 0,
							sAlpha, eAlpha, FX_ALPHA_LINEAR,
							sRGB, eRGB, 0,
							life, shader, 0, 0 );
}

//---------------------------------------------------
void FX_AddQuad( vec3_t origin, vec3_t normal,
							vec3_t vel, vec3_t accel,
							float sradius, float eradius,
							float salpha, float ealpha,
							vec3_t sRGB, vec3_t eRGB,
							float rotation, int64_t life, qhandle_t shader, int flags )
{
	FX_AddOrientedParticle( -1, origin, normal, vel, accel,
							sradius, eradius, 0.0f,
							salpha, ealpha, 0.0f,
							sRGB, eRGB, 0.0f,
							rotation, 0.0f,
							nullptr, nullptr, 0.0f, 0, 0, life,
							shader, 0 );
}

// fx_census: how many primitives are alive now, by the effect they came from
// (RG-26). counts[id] for each effect id below maxId; counts[0] for those whose
// effect is not known. Returns the total.
int FX_Census( int *counts, int maxId )
{
	int total = 0;

	for ( int i = 0; i < maxId; i++ )
	{
		counts[i] = 0;
	}
	for ( uint32_t slotIdx : gFxLiveSlots )
	{
		const SEffectList &ef = gFxSlots[slotIdx];
		if ( ef.mEffect == nullptr )
		{
			continue;
		}
		counts[( ef.mFxId > 0 && ef.mFxId < maxId ) ? ef.mFxId : 0]++;
		total++;
	}
	return total;
}
