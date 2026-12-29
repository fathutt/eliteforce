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

////////////////////////////////////////////////////////////////////////////////////////
// Includes
////////////////////////////////////////////////////////////////////////////////////////

#include "tr_local.h"
#include "tr_WorldEffects.h"
#include "tr_air_particles.h"
#include "tr_dfl_decode.h"
#include "tr_dfw.h"
#include "tr_weather_roof.h"
#include "vk_fx.h"
#include "core/vec3.h"

#include <array>
#include <cstddef>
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

Vec3		mGlobalWindVelocity{};
Vec3		mGlobalWindDirection{};
float		mGlobalWindSpeed;
int			mParticlesRendered;

namespace
{
inline Vec3 WEVec3( float s )
{
	return Vec3{ s, s, s };
}

inline Vec3 WEVec3( const float *v )
{
	return Vec3{ v[0], v[1], v[2] };
}
} // namespace



////////////////////////////////////////////////////////////////////////////////////////
// Handy Functions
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


////////////////////////////////////////////////////////////////////////////////////////
// Range Structures
////////////////////////////////////////////////////////////////////////////////////////
struct	SVecRange
{
	Vec3	mMins{};
	Vec3	mMaxs{};

	inline void	Clear()
	{
		mMins = Vec3{ 0.0f, 0.0f, 0.0f };
		mMaxs = Vec3{ 0.0f, 0.0f, 0.0f };
	}

	inline void Pick(Vec3& V)
	{
		V[0] = WE_flrand(mMins[0], mMaxs[0]);
		V[1] = WE_flrand(mMins[1], mMaxs[1]);
		V[2] = WE_flrand(mMins[2], mMaxs[2]);
	}

	inline bool In(const float *V) const
	{
		return (V[0] > mMins[0] && V[1] > mMins[1] && V[2] > mMins[2] &&
				V[0] < mMaxs[0] && V[1] < mMaxs[1] && V[2] < mMaxs[2]);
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

	Vec3		mCurrentVelocity{};
	Vec3		mTargetVelocity{};
	float		mTargetVelocityTimeRemaining;


public:
	////////////////////////////////////////////////////////////////////////////////////
	// Initialize - Will setup default values for all data
	////////////////////////////////////////////////////////////////////////////////////
	void		Initialize()
	{
		mRBounds.Clear();
		mGlobal						= true;

		mRVelocity.mMins			= WEVec3(-1500.0f);
		mRVelocity.mMins[2]			= -10.0f;
		mRVelocity.mMaxs			= WEVec3(1500.0f);
		mRVelocity.mMaxs[2]			= 10.0f;

		mMaxDeltaVelocityPerUpdate	= 10.0f;

		mRDuration.mMin				= 1000;
		mRDuration.mMax				= 2000;

		mChanceOfDeadTime			= 0.3f;
		mRDeadTime.mMin				= 1000;
		mRDeadTime.mMax				= 3000;

		mCurrentVelocity			= Vec3{ 0.0f, 0.0f, 0.0f };
		mTargetVelocity				= Vec3{ 0.0f, 0.0f, 0.0f };
		mTargetVelocityTimeRemaining = 0.0f;
	}

	////////////////////////////////////////////////////////////////////////////////////
	// Update - Changes wind when current target velocity expires (PRF-05: dt-scaled to 30 Hz ref)
	////////////////////////////////////////////////////////////////////////////////////
	void		Update( float dtSeconds )
	{
		if (mTargetVelocityTimeRemaining == 0.0f)
		{
			int picked = 0;
			if (FloatRand()<mChanceOfDeadTime)
			{
				mRDeadTime.Pick(picked);
				mTargetVelocity = Vec3{ 0.0f, 0.0f, 0.0f };
			}
			else
			{
				mRDuration.Pick(picked);
				mRVelocity.Pick(mTargetVelocity);
			}
			mTargetVelocityTimeRemaining = (float)picked;
		}
		else if (mTargetVelocityTimeRemaining != -1.0f)
		{
			const float step30Hz = std::clamp( dtSeconds * 30.0f, 0.0f, 4.0f );
			mTargetVelocityTimeRemaining = std::max( 0.0f, mTargetVelocityTimeRemaining - step30Hz );

			Vec3	DeltaVelocity = mTargetVelocity - mCurrentVelocity;
			float	DeltaVelocityLen = VectorNormalize(DeltaVelocity.data());
			const float maxDelta = mMaxDeltaVelocityPerUpdate * step30Hz;
			if (DeltaVelocityLen > maxDelta)
			{
				DeltaVelocityLen = maxDelta;
			}
			DeltaVelocity *= (DeltaVelocityLen);
			mCurrentVelocity += DeltaVelocity;
		}
	}
};
static std::vector<CWindZone>	mWindZones;
// The subset with bounds: indices into mWindZones, immune to vector reallocation.
static std::vector<size_t>		mLocalWindZones;

// Wind where the caller is standing, not wind in general.
bool R_GetWindVector(vec3_t windVector, vec3_t atpoint)
{
	VectorCopy(mGlobalWindDirection.data(), windVector);
	if (atpoint && !mLocalWindZones.empty())
	{
		for (size_t idx : mLocalWindZones)
		{
			if (idx < mWindZones.size() && mWindZones[idx].mRBounds.In(atpoint))
			{
				VectorAdd(windVector, mWindZones[idx].mCurrentVelocity.data(), windVector);
			}
		}
		VectorNormalize(windVector);
	}
	return true;
}

bool R_GetWindSpeed(float &windSpeed, vec3_t atpoint)
{
	windSpeed = mGlobalWindSpeed;
	if (atpoint && !mLocalWindZones.empty())
	{
		for (size_t idx : mLocalWindZones)
		{
			if (idx < mWindZones.size() && mWindZones[idx].mRBounds.In(atpoint))
			{
				windSpeed += VectorLength(mWindZones[idx].mCurrentVelocity.data());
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
	Vec3			mFogColor{};
	int				mFogColorInt;
	bool			mFogColorTempActive;

private:
	bool							mCacheInit;
	df3::weather::RoofDepthSampler	mRoofSampler;
	std::vector<SVecRange>			mWeatherZones;

public:
	void Reset()
	{
		mOutsideShake = false;
		mOutsidePain = 0.0f;
		mFogColor = Vec3{ 0.0f, 0.0f, 0.0f };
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
		if (mWeatherZones.size() < MAX_WEATHER_ZONES)
		{
			SVecRange &wz = mWeatherZones.emplace_back();
			wz.mMins = WEVec3(mins);
			wz.mMaxs = WEVec3(maxs);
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

	inline bool PointOutside(const float *pos)
	{
		if (!mCacheInit && tr.world)
		{
			Cache();
		}
		if (mRoofSampler.IsUnderRoof(pos[0], pos[1], pos[2]))
		{
			return false;
		}
		if (!mWeatherZones.empty())
		{
			for (const SVecRange &zone : mWeatherZones)
			{
				if (zone.In(pos))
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
	return mOutside.PointOutside(pos) ? mOutside.mOutsidePain : 0.0f;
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
	vec4_t		mColor;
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
	bool		mIsRain;

public:
	void	Initialize(int count, const char* texturePath, int VertexCount=4, bool useProceduralWeather=false)
	{
		Reset();
		assert(mParticleCount==0);
		assert(mImage==nullptr);

		if (useProceduralWeather)
		{
			mImage = tr.whiteImage;
		}
		else
		{
			mImage = R_FindImageFile(texturePath, IMGFLAG_NONE, 0);
			if (!mImage)
			{
				CL_RefPrintf( PRINT_WARNING, "weather: no texture %s, using the default image\n", texturePath );
				mImage = tr.defaultImage;
			}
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
		mIsRain				= false;

		mSpawnPlaneDistance	= 500;
		mSpawnPlaneSize		= 500;
		mSpawnRange.mMins	= WEVec3(-(mSpawnPlaneDistance*1.25f));
		mSpawnRange.mMaxs	= WEVec3( (mSpawnPlaneDistance*1.25f));

		mGravity			= 300.0f;
		Vector4Set(mColor, 1.0f, 1.0f, 1.0f, 1.0f);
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
		cfg.isRain = mIsRain;
		cfg.softDist = mOrientWithVelocity ? 4.0f : 16.0f;

		const uint32_t seed = (static_cast<uint32_t>(Q_irand(0, 32767)) << 15)
			| static_cast<uint32_t>(Q_irand(1, 32767));
		mSim.Init(cfg, seed);
		mSimInitialized = true;
	}

	void UpdateAndRender(
		const df3::weather::LocalWindZone *localZones,
		uint32_t localZoneCount,
		const df3::weather::RoofDepthSampler &roof,
		const df3::weather::RainEnvInput *rainEnv )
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
			mGlobalWindVelocity.data(),
			localZones,
			localZoneCount,
			roof,
			mRotationCurrent,
			mFrozen,
			mInstances,
			mIsRain ? rainEnv : nullptr );

		mParticleCountRender = static_cast<int>(drawn);
		if (drawn > 0)
		{
			const df3::fx::FxBlend blend = (mBlendMode == 0)
				? df3::fx::FxBlend::Alpha
				: df3::fx::FxBlend::Additive;
			image_t *img = (mIsRain && tr.whiteImage) ? tr.whiteImage : mImage;
			RB_DrawFxInstancesDirect(img, mInstances.data(), drawn, blend, qfalse);
			mParticlesRendered += mParticleCountRender;
		}
	}
};
static std::vector<CWeatherParticleCloud>	mParticleClouds;

// ENG-31: Amortized collision surface heightmap (ground vs water) around the camera
// so rain produces ground splashes, water splashes, and concentric water ripples
// without per-drop CM_BoxTrace cost.
static df3::weather::RainSurfaceGrid				s_rainSurfaceGrid;
static int											s_rainSurfaceCursor = 0;
static vec3_t										s_rainSurfaceCenter = { 0.0f, 0.0f, 0.0f };
static bool											s_rainSurfaceInitialized = false;
static std::vector<df3::fx::GpuFxInstance>			s_rainAlphaReactions;
static std::vector<df3::fx::GpuFxInstance>			s_rainAddReactions;
static std::vector<std::array<float, 3>>			s_rainWaterRipples;

static void R_UpdateRainSurfaceGrid( const vec3_t camPos )
{
	if ( CM_NumInlineModels() <= 0 )
	{
		return;
	}
	const float dx = camPos[0] - s_rainSurfaceCenter[0];
	const float dy = camPos[1] - s_rainSurfaceCenter[1];
	const bool recenter = !s_rainSurfaceInitialized || ( dx * dx + dy * dy ) > ( 128.0f * 128.0f );
	if ( recenter )
	{
		s_rainSurfaceGrid.Reset( camPos[0], camPos[1] );
		VectorCopy( camPos, s_rainSurfaceCenter );
		s_rainSurfaceCursor = 0;
		s_rainSurfaceInitialized = true;
	}

	constexpr int kDim = df3::weather::RainSurfaceGrid::kDim;
	constexpr int kTotal = kDim * kDim;
	const int budget = recenter ? 192 : 48;
	const int mask = CONTENTS_SOLID | CONTENTS_WATER | CONTENTS_SLIME | CONTENTS_LAVA;

	for ( int step = 0; step < budget; ++step )
	{
		const int cell = ( s_rainSurfaceCursor + step ) % kTotal;
		const int ix = cell % kDim;
		const int iy = cell / kDim;
		const float cx = s_rainSurfaceGrid.originX + ( static_cast<float>( ix ) + 0.5f ) * df3::weather::RainSurfaceGrid::kCellSize;
		const float cy = s_rainSurfaceGrid.originY + ( static_cast<float>( iy ) + 0.5f ) * df3::weather::RainSurfaceGrid::kCellSize;

		vec3_t start = { cx, cy, camPos[2] + 220.0f };
		vec3_t end   = { cx, cy, camPos[2] - 340.0f };
		trace_t trHit{};
		CM_BoxTrace( &trHit, start, end, vec3_origin, vec3_origin, 0, mask );

		// If the high trace started inside a ceiling/cliff, retry from just above eye height
		// so indoor test rooms (e.g. df3_room) or overhangs still detect the floor/water below.
		if ( trHit.startsolid )
		{
			start[2] = camPos[2] + 8.0f;
			CM_BoxTrace( &trHit, start, end, vec3_origin, vec3_origin, 0, mask );
		}

		if ( !trHit.startsolid && trHit.fraction < 1.0f )
		{
			int hitContents = trHit.contents;
			if ( ( hitContents & ( CONTENTS_WATER | CONTENTS_SLIME ) ) == 0 )
			{
				vec3_t probe = { cx, cy, trHit.endpos[2] - 2.0f };
				hitContents |= CM_PointContents( probe, 0 );
			}
			const bool isWater = ( ( hitContents & ( CONTENTS_WATER | CONTENTS_SLIME ) ) != 0 );
			s_rainSurfaceGrid.SetCell(
				ix, iy, trHit.endpos[2],
				isWater ? df3::weather::SurfaceKind::Water : df3::weather::SurfaceKind::Solid );
		}
		else
		{
			s_rainSurfaceGrid.SetCell( ix, iy, -1e9f, df3::weather::SurfaceKind::None );
		}
	}
	s_rainSurfaceCursor = ( s_rainSurfaceCursor + budget ) % kTotal;
}



////////////////////////////////////////////////////////////////////////////////////////
// Init World Effects - Will Iterate Over All Particle Clouds, Clear Them Out, And Erase
////////////////////////////////////////////////////////////////////////////////////////
// The clock used to be seeded into the C library's generator here, which is the
// same generator the game module draws from - so loading a map with weather in
// it reseeded the AI from the wall clock. The engine has its own stream and it
// is seeded once, in Com_Init, from com_randomSeed. DET-01.
void R_InitWorldEffects(void)
{
	for (auto &cloud : mParticleClouds)
	{
		cloud.Reset();
	}
	mParticleClouds.clear();
	mWindZones.clear();
	mLocalWindZones.clear();
	mOutside.Reset();
	s_rainSurfaceGrid.Reset( 0.0f, 0.0f );
	s_rainSurfaceCursor = 0;
	s_rainSurfaceInitialized = false;
	s_rainAlphaReactions.clear();
	s_rainAddReactions.clear();
	s_rainWaterRipples.clear();
}

extern cvar_t *r_ambientScale;
extern cvar_t *r_directedScale;

namespace {
std::vector<df3::fx::GpuFxInstance> s_airAlphaInstances;
std::vector<df3::fx::GpuFxInstance> s_airAddInstances;

void RB_RenderAirParticles( void )
{
	if ( !r_airParticles || r_airParticles->integer == 0 || !tr.whiteImage ) {
		return;
	}
	if ( backEnd.viewParms.portalView != PV_NONE ||
	     backEnd.depthPrepass ||
	     backEnd.refractionFill ||
	     vk.renderPassIndex == RENDER_PASS_SHADOW ) {
		return;
	}

	R_UpdatePostProcessStateForView();

	const float cvarDensity = r_airParticlesDensity ? Com_Clamp( 0.0f, 2.0f, r_airParticlesDensity->value ) : 1.0f;
	if ( cvarDensity <= 0.001f ) {
		return;
	}

	df3::air_particles::Preset presetA = df3::air_particles::Preset::None;
	df3::air_particles::Preset presetB = df3::air_particles::Preset::None;
	float blend = 0.0f;
	float effectiveDensity = cvarDensity;
	float tintColor[3] = { 1.0f, 1.0f, 1.0f };
	float tintWeight = 0.0f;

	const bool hasOverride = ( r_airParticlesPreset && r_airParticlesPreset->string[0] != '\0' );
	if ( hasOverride ) {
		presetA = df3::air_particles::ParsePresetName( r_airParticlesPreset->string );
		if ( presetA == df3::air_particles::Preset::None ) {
			return;
		}
	} else {
		const char *nameA = "";
		const char *nameB = "";
		float volDensity = 1.0f;
		R_GetPostProcessAirParticles( &nameA, &nameB, &blend, &volDensity, tintColor, &tintWeight );
		presetA = df3::air_particles::ParsePresetName( nameA ? nameA : "" );
		presetB = df3::air_particles::ParsePresetName( nameB ? nameB : "" );
		if ( presetA == df3::air_particles::Preset::None && presetB == df3::air_particles::Preset::None &&
		     backEnd.refdef.airParticlesPreset[0] != '\0' ) {
			presetA = df3::air_particles::ParsePresetName( backEnd.refdef.airParticlesPreset );
			volDensity = ( backEnd.refdef.airParticlesDensity > 0.0f ) ? backEnd.refdef.airParticlesDensity : 1.0f;
		}
		effectiveDensity = Com_Clamp( 0.0f, 2.0f, volDensity * cvarDensity );
		if ( ( presetA == df3::air_particles::Preset::None && presetB == df3::air_particles::Preset::None ) ||
		     effectiveDensity <= 0.001f ) {
			return;
		}
	}

	df3::air_particles::PointLight lights[16];
	int lightCount = 0;
	for ( int li = 0; li < backEnd.refdef.num_dlights && lightCount < 16; ++li ) {
		const dlight_t &dl = backEnd.refdef.dlights[li];
		if ( dl.radius <= 1.0f ) {
			continue;
		}
		df3::air_particles::PointLight &dst = lights[lightCount++];
		VectorCopy( dl.origin, dst.pos );
		dst.radius = dl.radius;
		dst.color[0] = dl.color[0];
		dst.color[1] = dl.color[1];
		dst.color[2] = dl.color[2];
	}

	df3::air_particles::EvalParams params{};
	VectorCopy( backEnd.viewParms.ori.origin, params.camPos );
	VectorCopy( backEnd.viewParms.ori.axis[0], params.camForward );
	params.timeSec = backEnd.refdef.floatTime;
	params.density = effectiveDensity;
	params.hasTintOverride = ( !hasOverride && tintWeight > 0.001f );
	params.tintOverride[0] = tintColor[0];
	params.tintOverride[1] = tintColor[1];
	params.tintOverride[2] = tintColor[2];
	params.tintWeight = tintWeight;
	params.windVel[0] = mGlobalWindVelocity[0];
	params.windVel[1] = mGlobalWindVelocity[1];
	params.windVel[2] = mGlobalWindVelocity[2];
	params.lights = lights;
	params.lightCount = lightCount;

	const world_t *world = tr.world;
	const bool hasHdrGrid = ( world && world->lightGridDataHdr && world->lightGridArray32 );
	const float hdrAmbientScale = ( world && world->dflBakerVersion >= 1u )
		? ( r_ambientScale->value * ( 1.0f / 0.6f ) )
		: r_ambientScale->value;
	const float dirScale = r_directedScale ? r_directedScale->value : 1.0f;

	auto sampleGrid = [&]( const float pos[3], float outRgb[3] ) {
		if ( hasHdrGrid ) {
			float amb[3], dir[3], ldir[3];
			df3::dfl_runtime::SampleHdrLightGrid(
				world->lightGridOrigin, world->lightGridInverseSize, world->lightGridBounds,
				world->lightGridDataHdr, static_cast<uint32_t>( world->numGridDataElements ),
				world->lightGridArray32, static_cast<uint32_t>( world->numGridArrayElements ),
				pos, styleColors, hdrAmbientScale, dirScale,
				amb, dir, ldir );
			outRgb[0] = ( amb[0] + dir[0] * 0.65f ) * ( 1.0f / 255.0f );
			outRgb[1] = ( amb[1] + dir[1] * 0.65f ) * ( 1.0f / 255.0f );
			outRgb[2] = ( amb[2] + dir[2] * 0.65f ) * ( 1.0f / 255.0f );
		} else if ( tr.sunLight[0] > 0.0f || tr.sunLight[1] > 0.0f || tr.sunLight[2] > 0.0f ) {
			outRgb[0] = tr.sunLight[0] * ( 0.35f / 255.0f );
			outRgb[1] = tr.sunLight[1] * ( 0.35f / 255.0f );
			outRgb[2] = tr.sunLight[2] * ( 0.35f / 255.0f );
		} else {
			outRgb[0] = outRgb[1] = outRgb[2] = 0.25f;
		}
	};

	s_airAlphaInstances.clear();
	s_airAddInstances.clear();
	if ( presetB == df3::air_particles::Preset::None || blend <= 0.001f ) {
		params.presetWeight = 1.0f;
		params.seedSalt = 0x1001u;
		df3::air_particles::EmitAirParticles( presetA, params, sampleGrid, s_airAlphaInstances, s_airAddInstances );
	} else {
		if ( presetA != df3::air_particles::Preset::None && blend < 0.999f ) {
			params.presetWeight = 1.0f - blend;
			params.seedSalt = 0x1001u;
			df3::air_particles::EmitAirParticles( presetA, params, sampleGrid, s_airAlphaInstances, s_airAddInstances );
		}
		if ( presetB != df3::air_particles::Preset::None && blend > 0.001f ) {
			params.presetWeight = blend;
			params.seedSalt = 0x7f4au;
			df3::air_particles::EmitAirParticles( presetB, params, sampleGrid, s_airAlphaInstances, s_airAddInstances );
		}
	}

	if ( !s_airAlphaInstances.empty() ) {
		RB_DrawFxInstancesDirect(
			tr.whiteImage,
			s_airAlphaInstances.data(),
			static_cast<uint32_t>( s_airAlphaInstances.size() ),
			df3::fx::FxBlend::Alpha,
			qfalse );
	}
	if ( !s_airAddInstances.empty() ) {
		RB_DrawFxInstancesDirect(
			tr.whiteImage,
			s_airAddInstances.data(),
			static_cast<uint32_t>( s_airAddInstances.size() ),
			df3::fx::FxBlend::Additive,
			qfalse );
	}
}
} // namespace

////////////////////////////////////////////////////////////////////////////////////////
// Init World Effects - Will Iterate Over All Particle Clouds, Clear Them Out, And Erase
////////////////////////////////////////////////////////////////////////////////////////
void R_ShutdownWorldEffects(void)
{
	s_airAlphaInstances.clear();
	s_airAddInstances.clear();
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
		(backEnd.refdef.rdflags & RDF_SKYBOXPORTAL))
	{	//  no world rendering or no world
		return;
	}

	const bool wantAirParticles = ( r_airParticles && r_airParticles->integer != 0 &&
		backEnd.viewParms.portalView == PV_NONE &&
		!backEnd.depthPrepass &&
		!backEnd.refractionFill &&
		vk.renderPassIndex != RENDER_PASS_SHADOW );

	if (!mParticleClouds.size() && !wantAirParticles)
	{
		return;
	}

	float				tmp[16];

	Com_Memcpy(tmp, vk_world.modelview_transform, 64);
	Com_Memcpy(vk_world.modelview_transform, backEnd.viewParms.world.modelViewMatrix, 64);
	vk_update_mvp(nullptr);

	if (!mParticleClouds.size())
	{
		RB_RenderAirParticles();
		Com_Memcpy(vk_world.modelview_transform, tmp, 64);
		vk_update_mvp(nullptr);
		return;
	}

	// Calculate Elapsed Time For Scale Purposes
	//-------------------------------------------
	mMillisecondsElapsed = backEnd.refdef.frametime;
	if (mMillisecondsElapsed<0.0f)
	{
		mMillisecondsElapsed = 0.0f;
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
		mGlobalWindVelocity = Vec3{ 0.0f, 0.0f, 0.0f };
		for (auto &wz : mWindZones)
		{
			wz.Update( mSecondsElapsed );
			if (wz.mGlobal)
			{
				mGlobalWindVelocity += wz.mCurrentVelocity;
			}
		}
		mGlobalWindDirection	= mGlobalWindVelocity;
		mGlobalWindSpeed		= VectorNormalize(mGlobalWindDirection.data());
	}

	df3::weather::LocalWindZone localZones[MAX_WIND_ZONES];
	uint32_t localZoneCount = 0;
	for (size_t idx : mLocalWindZones)
	{
		if (localZoneCount >= MAX_WIND_ZONES || idx >= mWindZones.size())
		{
			continue;
		}
		const CWindZone &z = mWindZones[idx];
		df3::weather::LocalWindZone &dst = localZones[localZoneCount++];
		VectorCopy(z.mRBounds.mMins.data(), dst.mins);
		VectorCopy(z.mRBounds.mMaxs.data(), dst.maxs);
		VectorCopy(z.mCurrentVelocity.data(), dst.velocity);
	}

	// ENG-31: Gather rain environment (ground/water surface cache,
	// nearby dynamic lights, and scene ambient tint) once per frame if any cloud is rain.
	bool hasRainCloud = false;
	for (const auto &cloud : mParticleClouds)
	{
		if (cloud.mIsRain)
		{
			hasRainCloud = true;
			break;
		}
	}

	df3::weather::RainEnvInput rainEnv{};
	df3::weather::RainLight activeLights[8];
	uint32_t activeLightCount = 0;

	if (hasRainCloud)
	{
		R_UpdateRainSurfaceGrid( backEnd.viewParms.ori.origin );

		for ( int li = 0; li < backEnd.refdef.num_dlights && activeLightCount < 8; ++li )
		{
			const dlight_t &dl = backEnd.refdef.dlights[li];
			if ( dl.radius <= 1.0f )
			{
				continue;
			}
			df3::weather::RainLight &dst = activeLights[activeLightCount++];
			VectorCopy( dl.origin, dst.pos );
			dst.radius = dl.radius;
			dst.color[0] = dl.color[0];
			dst.color[1] = dl.color[1];
			dst.color[2] = dl.color[2];
		}

		const bool hasSun = ( tr.sunLight[0] > 0.0f || tr.sunLight[1] > 0.0f || tr.sunLight[2] > 0.0f );
		if ( hasSun )
		{
			for ( int c = 0; c < 3; ++c )
			{
				const float sn = Com_Clamp( 0.0f, 1.0f, tr.sunLight[c] * ( 1.0f / 255.0f ) );
				rainEnv.ambientTint[c] = 0.30f + 0.52f * sn;
			}
		}
		else
		{
			rainEnv.ambientTint[0] = 0.44f;
			rainEnv.ambientTint[1] = 0.48f;
			rainEnv.ambientTint[2] = 0.54f;
		}

		s_rainAlphaReactions.clear();
		s_rainAddReactions.clear();
		s_rainWaterRipples.clear();

		rainEnv.surfaces = &s_rainSurfaceGrid;
		rainEnv.lights = activeLights;
		rainEnv.lightCount = activeLightCount;
		rainEnv.timeSec = backEnd.refdef.floatTime;
		rainEnv.outAlphaReactions = &s_rainAlphaReactions;
		rainEnv.outAddReactions = &s_rainAddReactions;
		rainEnv.outWaterRipples = &s_rainWaterRipples;
	}

	// Update & 1-Draw Instanced Render For All Particle Clouds
	//----------------------------------------------------------
	mParticlesRendered = 0;
	for (auto &cloud : mParticleClouds)
	{
		cloud.UpdateAndRender(localZones, localZoneCount, mOutside.RoofSampler(), hasRainCloud ? &rainEnv : nullptr);
	}

	if (hasRainCloud)
	{
		for (const auto &pt : s_rainWaterRipples)
		{
			vec3_t rp = { pt[0], pt[1], pt[2] };
			RE_AddWaterRipple( rp );
		}
		if (!s_rainAlphaReactions.empty() && tr.whiteImage)
		{
			RB_DrawFxInstancesDirect(
				tr.whiteImage,
				s_rainAlphaReactions.data(),
				static_cast<uint32_t>(s_rainAlphaReactions.size()),
				df3::fx::FxBlend::Alpha,
				qfalse );
		}
		if (!s_rainAddReactions.empty() && tr.whiteImage)
		{
			RB_DrawFxInstancesDirect(
				tr.whiteImage,
				s_rainAddReactions.data(),
				static_cast<uint32_t>(s_rainAddReactions.size()),
				df3::fx::FxBlend::Additive,
				qfalse );
		}
	}

	if (wantAirParticles)
	{
		RB_RenderAirParticles();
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

		for (const auto &cloud : mParticleClouds)
		{
			alive += cloud.mParticleCount;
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
		for (auto &cloud : mParticleClouds)
		{
			cloud.Reset();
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
		if (mWindZones.size() >= MAX_WIND_ZONES)
		{
			return;
		}
		CWindZone& nWind = mWindZones.emplace_back();
		nWind.Initialize();
	}

	// Constant Wind
	//---------------
	else if (Q_stricmp(token, "constantwind") == 0)
	{
		if (mWindZones.size() >= MAX_WIND_ZONES)
		{
			return;
		}
		CWindZone& nWind = mWindZones.emplace_back();
		nWind.Initialize();
		if (!WE_ParseVector(&command, 3, nWind.mCurrentVelocity.data()))
		{
			nWind.mCurrentVelocity = Vec3{ 0.0f, 800.0f, 0.0f };
		}
		nWind.mTargetVelocityTimeRemaining = -1;
	}

	// Gusting Wind
	//--------------
	else if (Q_stricmp(token, "gustingwind") == 0)
	{
		if (mWindZones.size() >= MAX_WIND_ZONES)
		{
			return;
		}
		CWindZone& nWind = mWindZones.emplace_back();
		nWind.Initialize();
		nWind.mRVelocity.mMins				= WEVec3(-3000.0f);
		nWind.mRVelocity.mMins[2]			= -100.0f;
		nWind.mRVelocity.mMaxs				= WEVec3( 3000.0f);
		nWind.mRVelocity.mMaxs[2]			=  100.0f;

		nWind.mMaxDeltaVelocityPerUpdate	=  10.0f;

		nWind.mRDuration.mMin				=  1000;
		nWind.mRDuration.mMax				=  3000;

		nWind.mChanceOfDeadTime				=  0.5f;
		nWind.mRDeadTime.mMin				=  2000;
		nWind.mRDeadTime.mMax				=  4000;
	}

	// What the weather answers at a point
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
			(int)mLocalWindZones.size(), (int)mWindZones.size() );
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
		if (mWindZones.size() >= MAX_WIND_ZONES)
		{
			return;
		}
		CWindZone& nWind = mWindZones.emplace_back();
		nWind.Initialize();

		nWind.mGlobal = false;

		// Read Mins
		if (!WE_ParseVector(&command, 3, nWind.mRBounds.mMins.data()))
		{
			CL_RefPrintf( PRINT_WARNING, "windzone: could not read the mins vector\n" );
			mWindZones.pop_back();
			return;
		}

		// Read Maxs
		if (!WE_ParseVector(&command, 3, nWind.mRBounds.mMaxs.data()))
		{
			CL_RefPrintf( PRINT_WARNING, "windzone: could not read the maxs vector\n" );
			mWindZones.pop_back();
			return;
		}

		// Read Velocity
		if (!WE_ParseVector(&command, 3, nWind.mCurrentVelocity.data()))
		{
			nWind.mCurrentVelocity = Vec3{ 0.0f, 800.0f, 0.0f };
		}
		nWind.mTargetVelocityTimeRemaining = -1;

		mLocalWindZones.push_back(mWindZones.size() - 1);
	}

	// Create A Rain Storm (ENG-31: slim translucent procedural rain + splashes/ripples)
	//---------------------
	else if (Q_stricmp(token, "lightrain") == 0)
	{
		if (mParticleClouds.size() >= MAX_PARTICLE_CLOUDS)
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.emplace_back();
		nCloud.Initialize(2048, "gfx/world/rain.jpg", 3, true);
		nCloud.mHeight		= 28.0f;
		nCloud.mWidth		= 0.36f;
		nCloud.mGravity		= 2100.0f;
		nCloud.mFilterMode	= 1;
		nCloud.mBlendMode	= 0;
		nCloud.mFade		= 80.0f;
		Vector4Set(nCloud.mColor, 0.72f, 0.80f, 0.90f, 0.34f);
		nCloud.mOrientWithVelocity = true;
		nCloud.mWaterParticles = true;
		nCloud.mIsRain = true;
	}

	// Create A Rain Storm
	//---------------------
	else if (Q_stricmp(token, "rain") == 0)
	{
		if (mParticleClouds.size() >= MAX_PARTICLE_CLOUDS)
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.emplace_back();
		nCloud.Initialize(4096, "gfx/world/rain.jpg", 3, true);
		nCloud.mHeight		= 36.0f;
		nCloud.mWidth		= 0.42f;
		nCloud.mGravity		= 2300.0f;
		nCloud.mFilterMode	= 1;
		nCloud.mBlendMode	= 0;
		nCloud.mFade		= 80.0f;
		Vector4Set(nCloud.mColor, 0.74f, 0.82f, 0.92f, 0.40f);
		nCloud.mOrientWithVelocity = true;
		nCloud.mWaterParticles = true;
		nCloud.mIsRain = true;
	}

	// Create A Rain Storm
	//---------------------
	else if (Q_stricmp(token, "acidrain") == 0)
	{
		if (mParticleClouds.size() >= MAX_PARTICLE_CLOUDS)
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.emplace_back();
		nCloud.Initialize(4096, "gfx/world/rain.jpg", 3, true);
		nCloud.mHeight		= 38.0f;
		nCloud.mWidth		= 0.50f;
		nCloud.mGravity		= 2300.0f;
		nCloud.mFilterMode	= 1;
		nCloud.mBlendMode	= 0;
		nCloud.mFade		= 80.0f;

		nCloud.mColor[0]	= 0.40f;
		nCloud.mColor[1]	= 0.82f;
		nCloud.mColor[2]	= 0.38f;
		nCloud.mColor[3]	= 0.48f;

		nCloud.mOrientWithVelocity = true;
		nCloud.mWaterParticles = true;
		nCloud.mIsRain = true;

		mOutside.mOutsidePain = 0.1f;
	}

	// Create A Rain Storm
	//---------------------
	else if (Q_stricmp(token, "heavyrain") == 0)
	{
		if (mParticleClouds.size() >= MAX_PARTICLE_CLOUDS)
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.emplace_back();
		nCloud.Initialize(7168, "gfx/world/rain.jpg", 3, true);
		nCloud.mHeight		= 44.0f;
		nCloud.mWidth		= 0.48f;
		nCloud.mGravity		= 2850.0f;
		nCloud.mFilterMode	= 1;
		nCloud.mBlendMode	= 0;
		nCloud.mFade		= 30.0f;
		Vector4Set(nCloud.mColor, 0.76f, 0.84f, 0.94f, 0.48f);
		nCloud.mOrientWithVelocity = true;
		nCloud.mWaterParticles = true;
		nCloud.mIsRain = true;
	}

	// Create A Snow Storm
	//---------------------
	else if (Q_stricmp(token, "snow") == 0)
	{
		if (mParticleClouds.size() >= MAX_PARTICLE_CLOUDS)
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.emplace_back();
		nCloud.Initialize(4096, "gfx/effects/snowflake1.bmp");
		nCloud.mBlendMode			= 1;
		nCloud.mRotationChangeNext	= 0;
		Vector4Set(nCloud.mColor, 0.75f, 0.75f, 0.75f, 0.75f);
		nCloud.mWaterParticles = true;
	}

	// Create A Some stuff
	//---------------------
	else if (Q_stricmp(token, "spacedust") == 0)
	{
		int count;
		if (mParticleClouds.size() >= MAX_PARTICLE_CLOUDS)
		{
			return;
		}
		token = COM_ParseExt(&command, qfalse);
		count = atoi(token);

		CWeatherParticleCloud& nCloud = mParticleClouds.emplace_back();
		nCloud.Initialize(count, "gfx/effects/snowpuff1.tga");
		nCloud.mHeight		= 1.2f;
		nCloud.mWidth		= 1.2f;
		nCloud.mGravity		= 0.0f;
		nCloud.mBlendMode			= 1;
		nCloud.mRotationChangeNext	= 0;
		Vector4Set(nCloud.mColor, 0.75f, 0.75f, 0.75f, 0.75f);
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
		if (mParticleClouds.size() >= MAX_PARTICLE_CLOUDS)
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.emplace_back();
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
		if (mParticleClouds.size() >= MAX_PARTICLE_CLOUDS)
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.emplace_back();
		nCloud.Initialize(60, "gfx/effects/alpha_smoke2b.tga");
		nCloud.mBlendMode	= 1;
		nCloud.mGravity		= 0;
 		nCloud.mWidth		= 70;
		nCloud.mHeight		= 70;
		Vector4Set(nCloud.mColor, 0.2f, 0.2f, 0.2f, 0.2f);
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
		if (mParticleClouds.size() >= MAX_PARTICLE_CLOUDS)
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.emplace_back();
 		nCloud.Initialize(70, "gfx/effects/alpha_smoke2b.tga");
		nCloud.mBlendMode	= 1;
		nCloud.mGravity		= 0;
 		nCloud.mWidth		= 100;
		nCloud.mHeight		= 100;
		Vector4Set(nCloud.mColor, 0.3f, 0.3f, 0.3f, 0.3f);
		nCloud.mFade		= 1.0f;
		nCloud.mMass.mMax	= 10.0f;
		nCloud.mMass.mMin	= 5.0f;

		nCloud.mSpawnRange.mMins	= WEVec3(-(nCloud.mSpawnPlaneDistance*1.25f));
		nCloud.mSpawnRange.mMaxs	= WEVec3( (nCloud.mSpawnPlaneDistance*1.25f));
		nCloud.mSpawnRange.mMins[2]	= -150;
		nCloud.mSpawnRange.mMaxs[2]	=  150;

		nCloud.mRotationChangeNext	= 0;
	}

	// Create Blowing Clouds Of Fog
	//------------------------------
	else if (Q_stricmp(token, "light_fog") == 0)
	{
		if (mParticleClouds.size() >= MAX_PARTICLE_CLOUDS)
		{
			return;
		}
		CWeatherParticleCloud& nCloud = mParticleClouds.emplace_back();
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
			mOutside.mFogColor = WEVec3(tr.world->fogs[tr.world->globalFog].parms.color);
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
