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

////////////////////////////////////////////////////////////////////////////////////////
// RAVEN SOFTWARE - STAR WARS: JK II
//  (c) 2002 Activision
//
// World Effects
//
//
////////////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////////////////
// Includes
////////////////////////////////////////////////////////////////////////////////////////

#include "tr_local.h"
#include "tr_WorldEffects.h"
#include "tr_dfw.h"
#include "tr_weather_roof.h"
#include "vk_fx.h"

#include "core/ravl/CVec.h"
#include "core/ratl/vector_vs.h"
#include "core/ratl/bits_vs.h"
#include <vector>

////////////////////////////////////////////////////////////////////////////////////////
// Defines
////////////////////////////////////////////////////////////////////////////////////////
#define GLS_ALPHA				(GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA)
#define	MAX_WIND_ZONES			10
#define MAX_WEATHER_ZONES		10
#define	MAX_PUFF_SYSTEMS		2
#define	MAX_PARTICLE_CLOUDS		5

#define POINTCACHE_CELL_SIZE	96.0f


////////////////////////////////////////////////////////////////////////////////////////
// Globals
////////////////////////////////////////////////////////////////////////////////////////
float		mMillisecondsElapsed = 0;
float		mSecondsElapsed = 0;
bool		mFrozen = false;

CVec3		mGlobalWindVelocity;
CVec3		mGlobalWindDirection;
float		mGlobalWindSpeed;
int			mParticlesRendered;



////////////////////////////////////////////////////////////////////////////////////////
// Handy Functions
////////////////////////////////////////////////////////////////////////////////////////
// Returns a float min <= x < max (exclusive; will get max - 0.00001; but never max)
//
// THE ENGINE'S OWN GENERATOR, NOT THE C LIBRARY'S. Weather draws thousands of
// these a frame - every snowflake's position, every gust - and rand() is
// process-wide, shared with the game module, where the same generator decides
// which way an NPC dodges. Snow was moving the AI's dice. DET-01.
inline float WE_flrand(float min, float max) {
	return Q_flrand( min, max );
}

////////////////////////////////////////////////////////////////////////////////////////
// Externs & Fwd Decl.
////////////////////////////////////////////////////////////////////////////////////////
inline void VectorFloor(vec3_t in)
{
	in[0] = floorf(in[0]);
	in[1] = floorf(in[1]);
	in[2] = floorf(in[2]);
}

inline void VectorCeil(vec3_t in)
{
	in[0] = ceilf(in[0]);
	in[1] = ceilf(in[1]);
	in[2] = ceilf(in[2]);
}

inline float	FloatRand(void)
{
	return Q_flrand( 0.0f, 1.0f );
}

inline	void	SnapFloatToGrid(float& f, int GridSize)
{
	f = (int)(f);

	bool	fNeg		= (f<0);
	if (fNeg)
	{
		f *= -1;		// Temporarly make it positive
	}

	int		Offset		= ((int)(f) % (int)(GridSize));
	int		OffsetAbs	= abs(Offset);
	if (OffsetAbs>(GridSize/2))
	{
		Offset = (GridSize - OffsetAbs) * -1;
	}

	f -= Offset;

	if (fNeg)
	{
		f *= -1;		// Put It Back To Negative
	}

	f = (int)(f);

	assert(((int)(f)%(int)(GridSize)) == 0);
}

inline	void	SnapVectorToGrid(CVec3& Vec, int GridSize)
{
	SnapFloatToGrid(Vec[0], GridSize);
	SnapFloatToGrid(Vec[1], GridSize);
	SnapFloatToGrid(Vec[2], GridSize);
}





////////////////////////////////////////////////////////////////////////////////////////
// Range Structures
////////////////////////////////////////////////////////////////////////////////////////
struct	SVecRange
{
	CVec3	mMins;
	CVec3	mMaxs;

	inline void	Clear()
	{
		mMins.Clear();
		mMaxs.Clear();
	}

	inline void Pick(CVec3& V)
	{
		V[0] = WE_flrand(mMins[0], mMaxs[0]);
		V[1] = WE_flrand(mMins[1], mMaxs[1]);
		V[2] = WE_flrand(mMins[2], mMaxs[2]);
	}
	inline void Wrap(CVec3& V, SVecRange &spawnRange)
	{
		if (V[0]<mMins[0])
		{
			const float d = mMins[0]-V[0];
			V[0] = mMaxs[0]-fmod(d, mMaxs[0]-mMins[0]);
		}
		if (V[0]>mMaxs[0])
		{
			const float d = V[0]-mMaxs[0];
			V[0] = mMins[0]+fmod(d, mMaxs[0]-mMins[0]);
		}

		if (V[1]<mMins[1])
		{
			const float d = mMins[1]-V[1];
			V[1] = mMaxs[1]-fmod(d, mMaxs[1]-mMins[1]);
		}
		if (V[1]>mMaxs[1])
		{
			const float d = V[1]-mMaxs[1];
			V[1] = mMins[1]+fmod(d, mMaxs[1]-mMins[1]);
		}

		if (V[2]<mMins[2])
		{
			const float d = mMins[2]-V[2];
			V[2] = mMaxs[2]-fmod(d, mMaxs[2]-mMins[2]);
		}
		if (V[2]>mMaxs[2])
		{
			const float d = V[2]-mMaxs[2];
			V[2] = mMins[2]+fmod(d, mMaxs[2]-mMins[2]);
		}
	}

	inline bool In(const CVec3& V)
	{
		return (V>mMins && V<mMaxs);
	}
};

struct	SFloatRange
{
	float	mMin;
	float	mMax;

	inline void	Clear()
	{
		mMin = 0;
		mMax = 0;
	}
	inline void Pick(float& V)
	{
		V = WE_flrand(mMin, mMax);
	}
	inline bool In(const float& V)
	{
		return (V>mMin && V<mMax);
	}
};

struct	SIntRange
{
	int	mMin;
	int	mMax;

	inline void	Clear()
	{
		mMin = 0;
		mMax = 0;
	}
	inline void Pick(int& V)
	{
		V = Q_irand(mMin, mMax);
	}
	inline bool In(const int& V)
	{
		return (V>mMin && V<mMax);
	}
};





////////////////////////////////////////////////////////////////////////////////////////
// The Particle Class
////////////////////////////////////////////////////////////////////////////////////////
class	CWeatherParticle
{
public:
	enum
	{
		FLAG_RENDER = 0,

		FLAG_FADEIN,
		FLAG_FADEOUT,
		FLAG_RESPAWN,

		FLAG_MAX
	};
	using TFlags = ratl::bits_vs<FLAG_MAX>;

	float	mAlpha;
	TFlags	mFlags;
	CVec3	mPosition;
	CVec3	mVelocity;
	float	mMass;			// A higher number will more greatly resist force and result in greater gravity
};





////////////////////////////////////////////////////////////////////////////////////////
// The Wind
////////////////////////////////////////////////////////////////////////////////////////
class	CWindZone
{
public:
	bool		mGlobal;
	SVecRange	mRBounds;
	SVecRange	mRVelocity;
	SIntRange	mRDuration;
	SIntRange	mRDeadTime;
	float		mMaxDeltaVelocityPerUpdate;
	float		mChanceOfDeadTime;

	CVec3		mCurrentVelocity;
	CVec3		mTargetVelocity;
	int			mTargetVelocityTimeRemaining;


public:
	////////////////////////////////////////////////////////////////////////////////////
	// Initialize - Will setup default values for all data
	////////////////////////////////////////////////////////////////////////////////////
	void		Initialize()
	{
		mRBounds.Clear();
		mGlobal						= true;

		mRVelocity.mMins			= -1500.0f;
		mRVelocity.mMins[2]			= -10.0f;
		mRVelocity.mMaxs			= 1500.0f;
		mRVelocity.mMaxs[2]			= 10.0f;

		mMaxDeltaVelocityPerUpdate	= 10.0f;

		mRDuration.mMin				= 1000;
		mRDuration.mMax				= 2000;

		mChanceOfDeadTime			= 0.3f;
		mRDeadTime.mMin				= 1000;
		mRDeadTime.mMax				= 3000;

		mCurrentVelocity.Clear();
		mTargetVelocity.Clear();
		mTargetVelocityTimeRemaining = 0;
	}

	////////////////////////////////////////////////////////////////////////////////////
	// Update - Changes wind when current target velocity expires
	////////////////////////////////////////////////////////////////////////////////////
	void		Update()
	{
		if (mTargetVelocityTimeRemaining==0)
		{
			if (FloatRand()<mChanceOfDeadTime)
			{
				mRDeadTime.Pick(mTargetVelocityTimeRemaining);
				mTargetVelocity.Clear();
			}
			else
			{
				mRDuration.Pick(mTargetVelocityTimeRemaining);
				mRVelocity.Pick(mTargetVelocity);
			}
		}
		else if (mTargetVelocityTimeRemaining!=-1)
		{
			mTargetVelocityTimeRemaining--;

			CVec3	DeltaVelocity(mTargetVelocity - mCurrentVelocity);
			float	DeltaVelocityLen = VectorNormalize(DeltaVelocity.v);
			if (DeltaVelocityLen > mMaxDeltaVelocityPerUpdate)
			{
				DeltaVelocityLen = mMaxDeltaVelocityPerUpdate;
			}
			DeltaVelocity *= (DeltaVelocityLen);
			mCurrentVelocity += DeltaVelocity;
		}
	}
};
ratl::vector_vs<CWindZone, MAX_WIND_ZONES>		mWindZones;
// The subset with bounds: wind that applies at a place rather than
// everywhere. Pointers into mWindZones, which is fixed storage, so they
// stay put. Single-player's weather is asked about a point and answers per
// zone; this is the list that makes that answer possible.
ratl::vector_vs<CWindZone*, MAX_WIND_ZONES>		mLocalWindZones;

// Wind where the caller is standing, not wind in general.
//
// Multiplayer only ever asks about the world, so the transplanted versions of
// these took no point and answered from the global zones alone. Single-player's
// gamecode passes a position to every one of them - through gi.WE_GetWindVector
// and its neighbours - and single-player maps put wind in boxes: a canyon that
// howls while the ridge above it is still. Ignoring the point made every such
// map answer with the global average everywhere.
bool R_GetWindVector(vec3_t windVector, vec3_t atpoint)
{
	VectorCopy(mGlobalWindDirection.v, windVector);
	if (atpoint && mLocalWindZones.size())
	{
		for (int curLocalWindZone=0; curLocalWindZone<mLocalWindZones.size(); curLocalWindZone++)
		{
			if (mLocalWindZones[curLocalWindZone]->mRBounds.In(atpoint))
			{
				VectorAdd(windVector, mLocalWindZones[curLocalWindZone]->mCurrentVelocity.v, windVector);
			}
		}
		VectorNormalize(windVector);
	}
	return true;
}

bool R_GetWindSpeed(float &windSpeed, vec3_t atpoint)
{
	windSpeed = mGlobalWindSpeed;
	if (atpoint && mLocalWindZones.size())
	{
		for (int curLocalWindZone=0; curLocalWindZone<mLocalWindZones.size(); curLocalWindZone++)
		{
			if (mLocalWindZones[curLocalWindZone]->mRBounds.In(atpoint))
			{
				windSpeed += VectorLength(mLocalWindZones[curLocalWindZone]->mCurrentVelocity.v);
			}
		}
	}
	return true;
}

bool R_GetWindGusting(vec3_t atpoint)
{
	float windSpeed;
	R_GetWindSpeed(windSpeed, atpoint);
	return (windSpeed>1000.0f);
}



////////////////////////////////////////////////////////////////////////////////////////
// Outside Roof-Depth Query (VOL-07 / VOL-08: replaces legacy BSP CM_PointContents grid)
////////////////////////////////////////////////////////////////////////////////////////
class COutside
{
public:
	bool			mOutsideShake;
	float			mOutsidePain;

	// Where the map's own global fog colour is kept while a script has
	// temporarily replaced it.
	CVec3			mFogColor;
	int				mFogColorInt;
	bool			mFogColorTempActive;

private:
	bool						mCacheInit;
	df3::weather::RoofDepthSampler	mRoofSampler;
	ratl::vector_vs<SVecRange, MAX_WEATHER_ZONES>	mWeatherZones;

public:
	void Reset()
	{
		mOutsideShake = false;
		mOutsidePain = 0.0f;
		mFogColor.Clear();
		mFogColorInt = 0;
		mFogColorTempActive = false;
		mCacheInit = false;
		mRoofSampler.Clear();
		mWeatherZones.clear();
	}

	COutside()
	{
		Reset();
	}
	~COutside()
	{
		Reset();
	}

	bool Initialized() const
	{
		return mCacheInit;
	}

	const df3::weather::RoofDepthSampler &RoofSampler() const
	{
		return mRoofSampler;
	}

	void AddWeatherZone(vec3_t mins, vec3_t maxs)
	{
		if (!mWeatherZones.full())
		{
			SVecRange &wz = mWeatherZones.push_back();
			wz.mMins = mins;
			wz.mMaxs = maxs;
		}
	}

	void Cache()
	{
		if (!tr.world || mCacheInit)
		{
			return;
		}
		mRoofSampler.SetFromDfw(R_DfwGetRoofDepth(tr.world));
		mCacheInit = true;
	}

	inline bool PointOutside(const CVec3& pos)
	{
		if (!mCacheInit && tr.world)
		{
			Cache();
		}
		if (mRoofSampler.IsUnderRoof(pos[0], pos[1], pos[2]))
		{
			return false;
		}
		if (mWeatherZones.size() > 0)
		{
			for (int zone = 0; zone < mWeatherZones.size(); ++zone)
			{
				if (mWeatherZones[zone].In(pos))
				{
					return true;
				}
			}
			return false;
		}
		return true;
	}
};
COutside			mOutside;


void RE_AddWeatherZone(vec3_t mins, vec3_t maxs)
{
	mOutside.AddWeatherZone(mins, maxs);
}

bool R_IsOutside(vec3_t pos)
{
	return mOutside.PointOutside(pos);
}

// Shaking where the caller is, not where the camera is. The camera answer was
// multiplayer's shape and it is wrong for the single-player callers, which ask
// about an entity - an NPC in a storm shakes because the storm is on the NPC.
bool R_IsShaking(vec3_t pos)
{
	return (mOutside.mOutsideShake && mOutside.PointOutside(pos));
}

float R_IsOutsideCausingPain(vec3_t pos)
{
	return (mOutside.mOutsidePain && mOutside.PointOutside(pos));
}


////////////////////////////////////////////////////////////////////////////////////////
// Particle Cloud (VOL-07: 1-draw Vulkan instancing via FX-17 SSBO + roof depth map)
////////////////////////////////////////////////////////////////////////////////////////
class	CWeatherParticleCloud
{
private:
	image_t*	mImage;
	int			mParticleCountRender;
	bool		mSimInitialized;
	df3::weather::WeatherCloudSim			mSim;
	std::vector<df3::fx::GpuFxInstance>		mInstances;

public:
	bool		mOrientWithVelocity;
	float		mSpawnPlaneSize;
	float		mSpawnPlaneDistance;
	SVecRange	mSpawnRange;

	float		mGravity;
	CVec4		mColor;
	int			mVertexCount;

	float		mWidth;
	float		mHeight;

	int			mBlendMode;			// 0 = ALPHA, 1 = ADDITIVE
	int			mFilterMode;

	float		mFade;

	SFloatRange	mRotation;
	float		mRotationDelta;
	float		mRotationDeltaTarget;
	float		mRotationCurrent;
	SIntRange	mRotationChangeTimer;
	int			mRotationChangeNext;

	SFloatRange	mMass;
	float		mFrictionInverse;

	int			mParticleCount;
	bool		mWaterParticles;

public:
	void	Initialize(int count, const char* texturePath, int VertexCount=4)
	{
		Reset();
		assert(mParticleCount==0);
		assert(mImage==nullptr);

		mImage = R_FindImageFile(texturePath, IMGFLAG_NONE, 0);
		if (!mImage)
		{
			CL_RefPrintf( PRINT_WARNING, "weather: no texture %s, using the default image\n", texturePath );
			mImage = tr.defaultImage;
		}

		mParticleCount = (count > 0) ? count : 0;
		mVertexCount = VertexCount;
		mSimInitialized = false;
	}

	void		Reset()
	{
		mImage				= nullptr;
		mParticleCount		= 0;
		mParticleCountRender = 0;
		mSimInitialized		= false;
		mSim.Clear();
		mInstances.clear();

		mOrientWithVelocity = false;
		mWaterParticles		= false;

		mSpawnPlaneDistance	= 500;
		mSpawnPlaneSize		= 500;
		mSpawnRange.mMins	= -(mSpawnPlaneDistance*1.25f);
		mSpawnRange.mMaxs	=  (mSpawnPlaneDistance*1.25f);

		mGravity			= 300.0f;
		mColor				= 1.0f;
		mVertexCount		= 4;
		mWidth				= 1.0f;
		mHeight				= 1.0f;
		mBlendMode			= 0;
		mFilterMode			= 0;
		mFade				= 10.0f;

		mRotation.Clear();
		mRotationDelta		= 0.0f;
		mRotationDeltaTarget= 0.0f;
		mRotationCurrent	= 0.0f;
		mRotationChangeNext	= -1;
		mRotation.mMin		= -0.7f;
		mRotation.mMax		=  0.7f;
		mRotationChangeTimer.mMin = 500;
		mRotationChangeTimer.mMax = 2000;

		mMass.mMin			= 5.0f;
		mMass.mMax			= 10.0f;
		mFrictionInverse	= 0.7f;
	}

	CWeatherParticleCloud()
	{
		mImage = nullptr;
		mParticleCount = 0;
		Reset();
	}

	~CWeatherParticleCloud()
	{
		Reset();
	}

	void EnsureSimInitialized()
	{
		if (mSimInitialized)
		{
			return;
		}
		df3::weather::WeatherCloudConfig cfg{};
		cfg.count = static_cast<uint32_t>(mParticleCount > 0 ? mParticleCount : 0);
		cfg.boxHalf[0] = std::max(64.0f, (mSpawnRange.mMaxs[0] - mSpawnRange.mMins[0]) * 0.5f);
		cfg.boxHalf[1] = std::max(64.0f, (mSpawnRange.mMaxs[1] - mSpawnRange.mMins[1]) * 0.5f);
		cfg.boxHalf[2] = std::max(64.0f, (mSpawnRange.mMaxs[2] - mSpawnRange.mMins[2]) * 0.5f);
		cfg.gravity = mGravity;
		cfg.width = mWidth;
		cfg.height = mHeight;
		cfg.color[0] = mColor[0];
		cfg.color[1] = mColor[1];
		cfg.color[2] = mColor[2];
		cfg.color[3] = mColor[3];
		cfg.fadeRate = mFade;
		cfg.frictionInv = mFrictionInverse;
		cfg.massMin = mMass.mMin;
		cfg.massMax = mMass.mMax;
		cfg.orientWithVelocity = mOrientWithVelocity;
		cfg.additive = (mBlendMode != 0);
		cfg.softDist = mOrientWithVelocity ? 4.0f : 16.0f;

		const uint32_t seed = (static_cast<uint32_t>(Q_irand(0, 32767)) << 15)
			| static_cast<uint32_t>(Q_irand(1, 32767));
		mSim.Init(cfg, seed);
		mSimInitialized = true;
	}

	void UpdateAndRender(
		const df3::weather::LocalWindZone *localZones,
		uint32_t localZoneCount,
		const df3::weather::RoofDepthSampler &roof )
	{
		EnsureSimInitialized();

		if (!mFrozen && mRotationChangeNext != -1)
		{
			if (mRotationChangeNext == 0)
			{
				mRotation.Pick(mRotationDeltaTarget);
				mRotationChangeTimer.Pick(mRotationChangeNext);
				if (mRotationChangeNext <= 0)
				{
					mRotationChangeNext = 1;
				}
			}
			mRotationChangeNext--;

			const float diff = mRotationDeltaTarget - mRotationDelta;
			if (fabsf(diff) > 0.01f)
			{
				mRotationDelta += diff;
			}
			mRotationCurrent += (mRotationDelta * mSecondsElapsed);
		}

		const uint32_t drawn = mSim.StepAndBuildInstances(
			mSecondsElapsed,
			backEnd.viewParms.ori.origin,
			backEnd.viewParms.ori.axis[0],
			mGlobalWindVelocity.v,
			localZones,
			localZoneCount,
			roof,
			mRotationCurrent,
			mFrozen,
			mInstances );

		mParticleCountRender = static_cast<int>(drawn);
		if (drawn > 0)
		{
			const df3::fx::FxBlend blend = (mBlendMode == 0)
				? df3::fx::FxBlend::Alpha
				: df3::fx::FxBlend::Additive;
			RB_DrawFxInstancesDirect(mImage, mInstances.data(), drawn, blend, qfalse);
			mParticlesRendered += mParticleCountRender;
		}
	}
};
ratl::vector_vs<CWeatherParticleCloud, MAX_PARTICLE_CLOUDS>	mParticleClouds;



////////////////////////////////////////////////////////////////////////////////////////
// Init World Effects - Will Iterate Over All Particle Clouds, Clear Them Out, And Erase
////////////////////////////////////////////////////////////////////////////////////////
// The clock used to be seeded into the C library's generator here, which is the
// same generator the game module draws from - so loading a map with weather in
// it reseeded the AI from the wall clock. The engine has its own stream and it
// is seeded once, in Com_Init, from com_randomSeed. DET-01.
void R_InitWorldEffects(void)
{
	for (int i=0; i<mParticleClouds.size(); i++)
	{
		mParticleClouds[i].Reset();
	}
	mParticleClouds.clear();
	mWindZones.clear();
	mLocalWindZones.clear();
	mOutside.Reset();
}

////////////////////////////////////////////////////////////////////////////////////////
// Init World Effects - Will Iterate Over All Particle Clouds, Clear Them Out, And Erase
////////////////////////////////////////////////////////////////////////////////////////
void R_ShutdownWorldEffects(void)
{
	R_InitWorldEffects();
}

////////////////////////////////////////////////////////////////////////////////////////
// RB_RenderWorldEffects - If any particle clouds exist, this will update and render them
////////////////////////////////////////////////////////////////////////////////////////
void RB_RenderWorldEffects(void)
{
	// Nothing to draw means nothing was drawn, and the count has to say so. It
	// is read after the fact by "r_we stats", so a number left over from before
	// "r_we clear" reads as rain that would not stop - a defect worth having a
	// report for, not one worth inventing.
	if (!mParticleClouds.size())
	{
		mParticlesRendered = 0;
	}

	if (!tr.world ||
		(tr.refdef.rdflags & RDF_NOWORLDMODEL) ||
		(backEnd.refdef.rdflags & RDF_SKYBOXPORTAL) ||
		!mParticleClouds.size())
	{	//  no world rendering or no world or no particle clouds
		return;
	}

	float				tmp[16];

	Com_Memcpy(tmp, vk_world.modelview_transform, 64);
	Com_Memcpy(vk_world.modelview_transform, backEnd.viewParms.world.modelViewMatrix, 64);
	vk_update_mvp(nullptr);

	// Calculate Elapsed Time For Scale Purposes
	//-------------------------------------------
	mMillisecondsElapsed = backEnd.refdef.frametime;
	if (mMillisecondsElapsed<1)
	{
		mMillisecondsElapsed = 1.0f;
	}
	if (mMillisecondsElapsed>1000.0f)
	{
		mMillisecondsElapsed = 1000.0f;
	}
	mSecondsElapsed = (mMillisecondsElapsed / 1000.0f);


	// Make Sure Roof Depth Map Is Loaded
	//----------------------------------------
	if (!mOutside.Initialized())
	{
		mOutside.Cache();
	}

	// Update All Wind Zones (Global + Local)
	//----------------------------------------
	if (!mFrozen)
	{
		mGlobalWindVelocity.Clear();
		for (int wz=0; wz<mWindZones.size(); wz++)
		{
			mWindZones[wz].Update();
			if (mWindZones[wz].mGlobal)
			{
				mGlobalWindVelocity += mWindZones[wz].mCurrentVelocity;
			}
		}
		mGlobalWindDirection	= mGlobalWindVelocity;
		mGlobalWindSpeed		= VectorNormalize(mGlobalWindDirection.v);
	}

	df3::weather::LocalWindZone localZones[MAX_WIND_ZONES];
	uint32_t localZoneCount = 0;
	for (int lz = 0; lz < mLocalWindZones.size() && localZoneCount < MAX_WIND_ZONES; ++lz)
	{
		const CWindZone *z = mLocalWindZones[lz];
		if (!z)
		{
			continue;
		}
		df3::weather::LocalWindZone &dst = localZones[localZoneCount++];
		VectorCopy(z->mRBounds.mMins.v, dst.mins);
		VectorCopy(z->mRBounds.mMaxs.v, dst.maxs);
		VectorCopy(z->mCurrentVelocity.v, dst.velocity);
	}

	// Update & 1-Draw Instanced Render For All Particle Clouds
	//----------------------------------------------------------
	mParticlesRendered = 0;
	for (int i=0; i<mParticleClouds.size(); i++)
	{
		mParticleClouds[i].UpdateAndRender(localZones, localZoneCount, mOutside.RoofSampler());
	}

	Com_Memcpy(vk_world.modelview_transform, tmp, 64);
	vk_update_mvp(nullptr);
}


void R_WorldEffect_f(void)
{
	char temp[2048] = {0};
	Cmd_ArgsBuffer( temp, sizeof( temp ) );
	RE_WorldEffectCommand( temp );
}

/*
===============
WE_ParseVector
===============
*/
qboolean WE_ParseVector( const char **text, int count, float *v ) {
	char	*token;
	int		i;

	// FIXME: spaces are currently required after parens, should change parseext...
	token = COM_ParseExt( text, qfalse );
	if ( strcmp( token, "(" ) ) {
		CL_RefPrintf (PRINT_WARNING, "WARNING: missing parenthesis in weather effect\n" );
		return qfalse;
	}

	for ( i = 0 ; i < count ; i++ ) {
		token = COM_ParseExt( text, qfalse );
		if ( !token[0] ) {
			CL_RefPrintf (PRINT_WARNING, "WARNING: missing vector element in weather effect\n" );
			return qfalse;
		}
		v[i] = Q_atof( token );
	}

	token = COM_ParseExt( text, qfalse );
	if ( strcmp( token, ")" ) ) {
		CL_RefPrintf (PRINT_WARNING, "WARNING: missing parenthesis in weather effect\n" );
		return qfalse;
	}

	return qtrue;
}

static void RE_WorldEffectCommand_Actual(const char *command)
{
	const char	*token;//, *origCommand;

	token = COM_ParseExt(&command, qfalse);

	if ( !token )
	{
		return;
	}


	//Die - clean up the whole weather system -rww
	if (Q_stricmp(token, "die") == 0)
	{
		R_ShutdownWorldEffects();
		return;
	}

	// Stats - what the weather system did on the last frame it drew.
	//
	// Every other answer about this subsystem is a picture, and a picture
	// cannot tell "no particles" from "particles drawn with no texture" from
	// "particles behind the camera". These three numbers can, and they are the
	// only thing the renderer knows that the outside cannot be guessed from.
	else if (Q_stricmp(token, "stats") == 0)
	{
		int alive = 0;

		for (int p = 0; p < mParticleClouds.size(); p++)
		{
			alive += mParticleClouds[p].mParticleCount;
		}

		CL_RefPrintf( PRINT_ALL, "weather: %d cloud(s), %d particle(s) alive, "
			"%d drawn on the last frame, wind %.1f\n",
			(int)mParticleClouds.size(), alive, mParticlesRendered,
			mGlobalWindSpeed );
		return;
	}

	// Clear - Removes All Particle Clouds And Wind Zones
	//----------------------------------------------------
	else if (Q_stricmp(token, "clear") == 0)
	{
		for (int p=0; p<mParticleClouds.size(); p++)
		{
			mParticleClouds[p].Reset();
		}
		mParticleClouds.clear();
		mWindZones.clear();
		mLocalWindZones.clear();
		mParticlesRendered = 0;
	}

	// Freeze / UnFreeze - Stops All Particle Motion Updates
	//--------------------------------------------------------
	else if (Q_stricmp(token, "freeze") == 0)
	{
		mFrozen = !mFrozen;
	}

	// Add a zone
	//---------------
	else if (Q_stricmp(token, "zone") == 0)
	{
		vec3_t	mins;
		vec3_t	maxs;
		if (WE_ParseVector(&command, 3, mins) && WE_ParseVector(&command, 3, maxs))
		{
			mOutside.AddWeatherZone(mins, maxs);
		}
	}

	// Basic Wind
	//------------
	else if (Q_stricmp(token, "wind") == 0)
	{
		if (mWindZones.full())
		{
			return;
		}
		CWindZone& nWind = mWindZones.push_back();
		nWind.Initialize();
	}

	// Constant Wind
	//---------------
	else if (Q_stricmp(token, "constantwind") == 0)
	{
		if (mWindZones.full())
		{
			return;
		}
		CWindZone& nWind = mWindZones.push_back();
		nWind.Initialize();
		if (!WE_ParseVector(&command, 3, nWind.mCurrentVelocity.v))
		{
			nWind.mCurrentVelocity.Clear();
			nWind.mCurrentVelocity[1] = 800.0f;
		}
		nWind.mTargetVelocityTimeRemaining = -1;
	}

	// Gusting Wind
	//--------------
	else if (Q_stricmp(token, "gustingwind") == 0)
	{
		if (mWindZones.full())
		{
			return;
		}
		CWindZone& nWind = mWindZones.push_back();
		nWind.Initialize();
		nWind.mRVelocity.mMins				= -3000.0f;
		nWind.mRVelocity.mMins[2]			= -100.0f;
		nWind.mRVelocity.mMaxs				=  3000.0f;
		nWind.mRVelocity.mMaxs[2]			=  100.0f;

		nWind.mMaxDeltaVelocityPerUpdate	=  10.0f;

		nWind.mRDuration.mMin				=  1000;
		nWind.mRDuration.mMax				=  3000;

		nWind.mChanceOfDeadTime				=  0.5f;
		nWind.mRDeadTime.mMin				=  2000;
		nWind.mRDeadTime.mMax				=  4000;
	}

	// What the weather answers at a point
	//------------------------------------
	//
	// A diagnostic, and the only way to see a per-zone answer without a
	// debugger. Every one of these is a question the gamecode asks constantly
	// and nothing ever printed: "r_we windat 100 200 30" says what the wind,
	// the gusting and the outside test give at that spot, so a map with wind
	// zones can be checked by walking to a place and typing a coordinate rather
	// than by arguing about it.
	else if (Q_stricmp(token, "windat") == 0)
	{
		vec3_t	at = { 0.0f, 0.0f, 0.0f };
		vec3_t	dir;
		float	speed = 0.0f;
		int		i;

		for ( i = 0; i < 3; i++ )
		{
			const char *value = COM_ParseExt( &command, qfalse );
			if ( !value[0] )
				break;
			at[i] = Q_atof( value );
		}

		if ( i != 3 )
		{
			CL_RefPrintf( PRINT_ALL, "usage: r_we windat <x> <y> <z>\n" );
			return;
		}

		R_GetWindSpeed( speed, at );
		R_GetWindVector( dir, at );

		CL_RefPrintf( PRINT_ALL, "windat %.0f %.0f %.0f: speed %.1f dir %.2f %.2f %.2f "
			"gusting %d outside %d, %d local zone(s) of %d\n",
			at[0], at[1], at[2], speed, dir[0], dir[1], dir[2],
			(int)R_GetWindGusting( at ), (int)R_IsOutside( at ),
			mLocalWindZones.size(), mWindZones.size() );
	}

	// Local Wind Zone
	//-----------------
	//
	// This command did not exist here at all - the help text below listed it and
	// nothing implemented it - so a map could not create a wind zone with bounds
	// and every wind query answered globally. It is what makes the point that
	// R_GetWindVector and friends are given mean anything.
	else if (Q_stricmp(token, "windzone") == 0)
	{
		if (mWindZones.full())
		{
			return;
		}
		CWindZone& nWind = mWindZones.push_back();
		nWind.Initialize();

		nWind.mGlobal = false;

		// Read Mins
		if (!WE_ParseVector(&command, 3, nWind.mRBounds.mMins.v))
		{
			CL_RefPrintf( PRINT_WARNING, "windzone: could not read the mins vector\n" );
			mWindZones.pop_back();
			return;
		}

		// Read Maxs
		if (!WE_ParseVector(&command, 3, nWind.mRBounds.mMaxs.v))
		{
			CL_RefPrintf( PRINT_WARNING, "windzone: could not read the maxs vector\n" );
			mWindZones.pop_back();
			return;
		}

		// Read Velocity
		if (!WE_ParseVector(&command, 3, nWind.mCurrentVelocity.v))
		{
			nWind.mCurrentVelocity.Clear();
			nWind.mCurrentVelocity[1] = 800.0f;
		}
		nWind.mTargetVelocityTimeRemaining = -1;

		mLocalWindZones.push_back(&nWind);
	}

	// Create A Rain Storm
	//---------------------
	else if (Q_stricmp(token, "lightrain") == 0)
	{
		if (mParticleClouds.full())
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.push_back();
		nCloud.Initialize(2048, "gfx/world/rain.jpg", 3);
		nCloud.mHeight		= 80.0f;
		nCloud.mWidth		= 1.2f;
		nCloud.mGravity		= 2000.0f;
		nCloud.mFilterMode	= 1;
		nCloud.mBlendMode	= 1;
		nCloud.mFade		= 100.0f;
		nCloud.mColor		= 0.5f;
		nCloud.mOrientWithVelocity = true;
		nCloud.mWaterParticles = true;
	}

	// Create A Rain Storm
	//---------------------
	else if (Q_stricmp(token, "rain") == 0)
	{
		if (mParticleClouds.full())
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.push_back();
		nCloud.Initialize(4096, "gfx/world/rain.jpg", 3);
		nCloud.mHeight		= 80.0f;
		nCloud.mWidth		= 1.2f;
		nCloud.mGravity		= 2000.0f;
		nCloud.mFilterMode	= 1;
		nCloud.mBlendMode	= 1;
		nCloud.mFade		= 100.0f;
		nCloud.mColor		= 0.5f;
		nCloud.mOrientWithVelocity = true;
		nCloud.mWaterParticles = true;
	}

	// Create A Rain Storm
	//---------------------
	else if (Q_stricmp(token, "acidrain") == 0)
	{
		if (mParticleClouds.full())
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.push_back();
		nCloud.Initialize(4096, "gfx/world/rain.jpg", 3);
		nCloud.mHeight		= 80.0f;
		nCloud.mWidth		= 2.0f;
		nCloud.mGravity		= 2000.0f;
		nCloud.mFilterMode	= 1;
		nCloud.mBlendMode	= 1;
		nCloud.mFade		= 100.0f;

		nCloud.mColor[0]	= 0.34f;
		nCloud.mColor[1]	= 0.70f;
		nCloud.mColor[2]	= 0.34f;
		nCloud.mColor[3]	= 0.70f;

		nCloud.mOrientWithVelocity = true;
		nCloud.mWaterParticles = true;

		mOutside.mOutsidePain = 0.1f;
	}

	// Create A Rain Storm
	//---------------------
	else if (Q_stricmp(token, "heavyrain") == 0)
	{
		if (mParticleClouds.full())
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.push_back();
		nCloud.Initialize(8192, "gfx/world/rain.jpg", 3);
		nCloud.mHeight		= 80.0f;
		nCloud.mWidth		= 1.2f;
		nCloud.mGravity		= 2800.0f;
		nCloud.mFilterMode	= 1;
		nCloud.mBlendMode	= 1;
		nCloud.mFade		= 15.0f;
		nCloud.mColor		= 0.5f;
		nCloud.mOrientWithVelocity = true;
		nCloud.mWaterParticles = true;
	}

	// Create A Snow Storm
	//---------------------
	else if (Q_stricmp(token, "snow") == 0)
	{
		if (mParticleClouds.full())
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.push_back();
		nCloud.Initialize(4096, "gfx/effects/snowflake1.bmp");
		nCloud.mBlendMode			= 1;
		nCloud.mRotationChangeNext	= 0;
		nCloud.mColor		= 0.75f;
		nCloud.mWaterParticles = true;
	}

	// Create A Some stuff
	//---------------------
	else if (Q_stricmp(token, "spacedust") == 0)
	{
		int count;
		if (mParticleClouds.full())
		{
			return;
		}
		token = COM_ParseExt(&command, qfalse);
		count = atoi(token);

		CWeatherParticleCloud& nCloud = mParticleClouds.push_back();
		nCloud.Initialize(count, "gfx/effects/snowpuff1.tga");
		nCloud.mHeight		= 1.2f;
		nCloud.mWidth		= 1.2f;
		nCloud.mGravity		= 0.0f;
		nCloud.mBlendMode			= 1;
		nCloud.mRotationChangeNext	= 0;
		nCloud.mColor		= 0.75f;
		nCloud.mWaterParticles = true;
		nCloud.mMass.mMax	= 30.0f;
		nCloud.mMass.mMin	= 10.0f;
		nCloud.mSpawnRange.mMins[0]	= -1500.0f;
		nCloud.mSpawnRange.mMins[1]	= -1500.0f;
		nCloud.mSpawnRange.mMins[2]	= -1500.0f;
		nCloud.mSpawnRange.mMaxs[0]	= 1500.0f;
		nCloud.mSpawnRange.mMaxs[1]	= 1500.0f;
		nCloud.mSpawnRange.mMaxs[2]	= 1500.0f;
	}

	// Create A Sand Storm
	//---------------------
	else if (Q_stricmp(token, "sand") == 0)
	{
		if (mParticleClouds.full())
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.push_back();
		nCloud.Initialize(400, "gfx/effects/alpha_smoke2b.tga");

		nCloud.mGravity		= 0;
 		nCloud.mWidth		= 70;
		nCloud.mHeight		= 70;
		nCloud.mColor[0]	= 0.9f;
		nCloud.mColor[1]	= 0.6f;
		nCloud.mColor[2]	= 0.0f;
		nCloud.mColor[3]	= 0.5f;
		nCloud.mFade		= 5.0f;
		nCloud.mMass.mMax	= 30.0f;
		nCloud.mMass.mMin	= 10.0f;
		nCloud.mSpawnRange.mMins[2]	= -150;
		nCloud.mSpawnRange.mMaxs[2]	= 150;

		nCloud.mRotationChangeNext	= 0;
	}

	// Create Blowing Clouds Of Fog
	//------------------------------
	else if (Q_stricmp(token, "fog") == 0)
	{
		if (mParticleClouds.full())
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.push_back();
		nCloud.Initialize(60, "gfx/effects/alpha_smoke2b.tga");
		nCloud.mBlendMode	= 1;
		nCloud.mGravity		= 0;
 		nCloud.mWidth		= 70;
		nCloud.mHeight		= 70;
		nCloud.mColor		= 0.2f;
		nCloud.mFade		= 5.0f;
		nCloud.mMass.mMax	= 30.0f;
		nCloud.mMass.mMin	= 10.0f;
		nCloud.mSpawnRange.mMins[2]	= -150;
		nCloud.mSpawnRange.mMaxs[2]	= 150;

		nCloud.mRotationChangeNext	= 0;
	}

	// Create Heavy Rain Particle Cloud
	//-----------------------------------
	else if (Q_stricmp(token, "heavyrainfog") == 0)
	{
		if (mParticleClouds.full())
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.push_back();
 		nCloud.Initialize(70, "gfx/effects/alpha_smoke2b.tga");
		nCloud.mBlendMode	= 1;
		nCloud.mGravity		= 0;
 		nCloud.mWidth		= 100;
		nCloud.mHeight		= 100;
		nCloud.mColor		= 0.3f;
		nCloud.mFade		= 1.0f;
		nCloud.mMass.mMax	= 10.0f;
		nCloud.mMass.mMin	= 5.0f;

		nCloud.mSpawnRange.mMins	= -(nCloud.mSpawnPlaneDistance*1.25f);
		nCloud.mSpawnRange.mMaxs	=  (nCloud.mSpawnPlaneDistance*1.25f);
		nCloud.mSpawnRange.mMins[2]	= -150;
		nCloud.mSpawnRange.mMaxs[2]	=  150;

		nCloud.mRotationChangeNext	= 0;
	}

	// Create Blowing Clouds Of Fog
	//------------------------------
	else if (Q_stricmp(token, "light_fog") == 0)
	{
		if (mParticleClouds.full())
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.push_back();
		nCloud.Initialize(40, "gfx/effects/alpha_smoke2b.tga");
		nCloud.mBlendMode	= 1;
		nCloud.mGravity		= 0;
 		nCloud.mWidth		= 100;
		nCloud.mHeight		= 100;
		nCloud.mColor[0]	= 0.19f;
		nCloud.mColor[1]	= 0.6f;
		nCloud.mColor[2]	= 0.7f;
		nCloud.mColor[3]	= 0.12f;
		nCloud.mFade		= 0.10f;
		nCloud.mMass.mMax	= 30.0f;
		nCloud.mMass.mMin	= 10.0f;
		nCloud.mSpawnRange.mMins[2]	= -150;
		nCloud.mSpawnRange.mMaxs[2]	= 150;

		nCloud.mRotationChangeNext	= 0;
	}

	else if (Q_stricmp(token, "outsideshake") == 0)
	{
		mOutside.mOutsideShake = !mOutside.mOutsideShake;
	}
	else if (Q_stricmp(token, "outsidepain") == 0)
	{
		mOutside.mOutsidePain = !mOutside.mOutsidePain;
	}
	else
	{
		CL_RefPrintf( PRINT_ALL, "Weather Effect: Please enter a valid command.\n" );
		CL_RefPrintf( PRINT_ALL, "	die\n" );
		CL_RefPrintf( PRINT_ALL, "	clear\n" );
		CL_RefPrintf( PRINT_ALL, "	freeze\n" );
		CL_RefPrintf( PRINT_ALL, "	zone (mins) (maxs)\n" );
		CL_RefPrintf( PRINT_ALL, "	wind\n" );
		CL_RefPrintf( PRINT_ALL, "	constantwind (velocity)\n" );
		CL_RefPrintf( PRINT_ALL, "	gustingwind\n" );
		CL_RefPrintf( PRINT_ALL, "	windzone (mins) (maxs) (velocity)\n" );
		CL_RefPrintf( PRINT_ALL, "	windat <x> <y> <z>\n" );
		CL_RefPrintf( PRINT_ALL, "	lightrain\n" );
		CL_RefPrintf( PRINT_ALL, "	rain\n" );
		CL_RefPrintf( PRINT_ALL, "	acidrain\n" );
		CL_RefPrintf( PRINT_ALL, "	heavyrain\n" );
		CL_RefPrintf( PRINT_ALL, "	snow\n" );
		CL_RefPrintf( PRINT_ALL, "	spacedust\n" );
		CL_RefPrintf( PRINT_ALL, "	sand\n" );
		CL_RefPrintf( PRINT_ALL, "	fog\n" );
		CL_RefPrintf( PRINT_ALL, "	heavyrainfog\n" );
		CL_RefPrintf( PRINT_ALL, "	light_fog\n" );
		CL_RefPrintf( PRINT_ALL, "	outsideshake\n" );
		CL_RefPrintf( PRINT_ALL, "	outsidepain\n" );
	}
}

// A wrapper, because the function above leaves by twenty-odd different returns
// and each one used to leak the session it opened. One of four callers that
// never gave theirs back; five is all there are.
void RE_WorldEffectCommand(const char *command)
{
	if ( !command )
	{
		return;
	}

	COM_BeginParseSession ("RE_WorldEffectCommand");
	RE_WorldEffectCommand_Actual( command );
	COM_EndParseSession();
}



float R_GetChanceOfSaberFizz()
{
 	float	chance = 0.0f;
	int		numWater = 0;
	for (int i=0; i<mParticleClouds.size(); i++)
	{
		if (mParticleClouds[i].mWaterParticles)
		{
			chance += (mParticleClouds[i].mGravity/20000.0f);
			numWater ++;
		}
	}
	if (numWater)
	{
		return (chance / numWater);
	}
	return 0.0f;
}

bool R_IsRaining()
{
	return !mParticleClouds.empty();
}

bool R_IsPuffing()
{ //Eh? Don't want surfacesprites to know this?
	return false;
}

/*
=================
R_SetTempGlobalFogColor

Scripts recolour the map's global fog and then put it back. Putting it back is
the whole reason the previous colour is remembered here rather than by the
caller: the caller signals "restore" by asking for black, and by then it no
longer knows what black replaced.
=================
*/
bool R_SetTempGlobalFogColor( vec3_t color )
{
	if ( !tr.world || tr.world->globalFog == -1 )
	{
		return true;
	}

	if ( color[0] || color[1] || color[2] )
	{
		if ( !mOutside.mFogColorTempActive )
		{
			mOutside.mFogColor = tr.world->fogs[tr.world->globalFog].parms.color;
			mOutside.mFogColorInt = tr.world->fogs[tr.world->globalFog].colorInt;
			mOutside.mFogColorTempActive = true;
		}

		tr.world->fogs[tr.world->globalFog].parms.color[0] = color[0];
		tr.world->fogs[tr.world->globalFog].parms.color[1] = color[1];
		tr.world->fogs[tr.world->globalFog].parms.color[2] = color[2];
		tr.world->fogs[tr.world->globalFog].colorInt = ColorBytes4(
			color[0] * tr.identityLight,
			color[1] * tr.identityLight,
			color[2] * tr.identityLight,
			1.0f );
	}
	else if ( mOutside.mFogColorTempActive )
	{
		mOutside.mFogColorTempActive = false;

		tr.world->fogs[tr.world->globalFog].parms.color[0] = mOutside.mFogColor[0];
		tr.world->fogs[tr.world->globalFog].parms.color[1] = mOutside.mFogColor[1];
		tr.world->fogs[tr.world->globalFog].parms.color[2] = mOutside.mFogColor[2];
		tr.world->fogs[tr.world->globalFog].colorInt = mOutside.mFogColorInt;
	}

	return true;
}
