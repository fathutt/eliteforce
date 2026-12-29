/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// FX-01: Native dffx::IHost implementation and runtime effect manager for
// ef2_cgame. Replaces the ad-hoc ParsedTikiFx interpreter in cg_main.cpp,
// loading native effect/*.dffx assets with graceful inline .dfscript fallback.

#ifndef CG_FX_HOST_H
#define CG_FX_HOST_H

#include "dffx/dffx_bolt_cache.h"
#include "dffx/dffx_host.h"
#include "dffx/dffx_pool.h"
#include "dffx/dffx_registry.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace hz_sv {
class HazardServer;
struct EntitySnapshot;
} // namespace hz_sv

namespace cg_fx {

struct PhysicsRayHit {
	bool hit = false;
	float fraction = 1.0f;
	float position[3] = { 0.0f, 0.0f, 0.0f };
	float normal[3] = { 0.0f, 0.0f, 1.0f };
};

// Engine/cgame trap bridges supplied by cg_main.cpp at CG_Fx_Init().
struct FxHostCallbacks {
	std::function<int32_t( std::string_view name )> registerShader;
	std::function<int32_t( std::string_view name )> registerModel;
	std::function<int32_t( std::string_view name )> registerSound;
	std::function<void( const void *refEntity )> addRefEntity;
	std::function<void( int32_t shader, int32_t numVerts, const void *verts )> addPoly;
	std::function<void( int32_t shader, const void *instances, int32_t count, int32_t flags )> addFxInstances;
	std::function<void( const float origin[3], float radius, float r, float g, float b )> addLight;
	std::function<void( const void *refDecal )> addDecal;
	std::function<void( const float origin[3], int32_t entNum, int32_t channel, int32_t sfx )> startSound;
	std::function<void( int32_t sfx, int32_t channel )> startLocalSound;
	std::function<void( int32_t entNum, const float origin[3], const float vel[3], int32_t sfx )> addLoopingSound;
	std::function<void( const float origin[3], float intensity, int32_t radius, int64_t durationUs )> cameraShake;
	// Optional JoltPhysics raycast hook (PhysicsWorld::Raycast via DF3_Physics_EnsureReady).
	std::function<bool( const float origin[3], const float dir[3], float maxDist, PhysicsRayHit &outHit )> raycast;
};

class HazardDffxHost final : public dffx::IHost {
public:
	void Configure( const FxHostCallbacks &cb, int32_t whiteShaderHandle );
	void SetServerContext( hz_sv::HazardServer *sv, const std::vector<hz_sv::EntitySnapshot> *ents );
	void SetViewState( const dffx::ViewState &vs, int64_t nowUs );
	void RegisterEntityPose( int32_t entityId, int32_t modelIndex, int32_t anim, int32_t frame,
		int32_t torsoAnim, int32_t torsoFrame, const float origin[3], const float axis[3][3], float scale );
	void PruneEntityPoses( int64_t nowUs, int64_t maxAgeUs );
	void ClearCaches();
	void BeginFrameSubmitBudget();
	float GetModelDefScale( int32_t modelHandle ) const;

	int32_t ResolveModelHandle( std::string_view rawPath );
	int32_t ResolveMaterialHandle( std::string_view rawName );
	int32_t ResolveSoundHandle( std::string_view rawPath );

	dffx::MaterialHandle RegisterMaterial( std::string_view name ) override;
	dffx::ModelHandle RegisterModel( std::string_view name ) override;
	dffx::SoundHandle RegisterSound( std::string_view name ) override;
	bool ReadTextFile( std::string_view path, std::string &outText ) override;

	bool ResolveSocket( int32_t entityId, int32_t modelSlot, int32_t socketId,
		dffx::Vec3 &outOrigin, dffx::Mat3 &outAxis ) override;
	bool GetEntityOrigin( int32_t entityId, dffx::Vec3 &outOrigin ) override;
	dffx::ViewState GetViewState() override;
	void TraceWorld( const dffx::Vec3 &start, const dffx::Vec3 &mins, const dffx::Vec3 &maxs,
		const dffx::Vec3 &end, int32_t skipEntity, bool hitModels, dffx::TraceResult &out ) override;
	uint32_t PointContents( const dffx::Vec3 &pos ) override;
	void GetWindVector( const dffx::Vec3 &pos, dffx::Vec3 &outWind ) override;

	void SubmitBillboard( const dffx::BillboardDraw &draw ) override;
	void SubmitOrientedQuad( const dffx::OrientedQuadDraw &draw ) override;
	void SubmitLine( const dffx::LineDraw &draw ) override;
	void SubmitCylinder( const dffx::CylinderDraw &draw ) override;
	void SubmitElectricity( const dffx::ElectricityDraw &draw ) override;
	void SubmitRibbonQuad( const dffx::RibbonQuadDraw &draw ) override;
	void SubmitModel( const dffx::ModelDraw &draw ) override;
	void SubmitLight( const dffx::LightDraw &draw ) override;
	void SubmitDecal( const dffx::DecalDraw &draw ) override;
	void PlaySound( const dffx::Vec3 &origin, int32_t entityId, int32_t channel,
		dffx::SoundHandle sound, bool lessAttenuation ) override;
	void PlayLocalSound( dffx::SoundHandle sound, int32_t channel ) override;
	void AddLoopingSound( int32_t entityId, const float origin[3], dffx::SoundHandle sound );
	void CameraShake( const dffx::Vec3 &origin, float intensity, int32_t radius, int64_t durationUs ) override;

private:
	struct TrackedEntityPose {
		int32_t modelIndex = 0;
		int32_t anim = 0;
		int32_t frame = 0;
		int32_t torsoAnim = 0;
		int32_t torsoFrame = 0;
		float origin[3] = { 0.0f, 0.0f, 0.0f };
		float axis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
		float scale = 1.0f;
		int64_t lastSeenUs = 0;
	};

	FxHostCallbacks cb_{};
	int32_t whiteShader_ = 0;
	hz_sv::HazardServer *sv_ = nullptr;
	const std::vector<hz_sv::EntitySnapshot> *ents_ = nullptr;
	dffx::ViewState viewState_{};
	int64_t nowUs_ = 0;
	std::vector<std::pair<std::string, int32_t>> materialCache_;
	std::vector<std::pair<std::string, int32_t>> modelCache_;
	std::vector<std::pair<int32_t, float>> modelScaleCache_;
	std::vector<std::pair<std::string, int32_t>> soundCache_;
	std::vector<std::pair<int32_t, TrackedEntityPose>> entityPoses_;
	int submittedFxThisFrame_ = 0;
	int beamLightsThisFrame_ = 0;
};

void CG_Fx_Init( const FxHostCallbacks &cb, int32_t whiteShaderHandle );
void CG_Fx_Shutdown();
void CG_Fx_Clear();

dffx::EffectId CG_Fx_LoadEffect( std::string_view effectName );

void CG_Fx_StepEntity(
	hz_sv::HazardServer &sv,
	int stateKey,
	int entNum,
	bool isViewmodel,
	int modelIndex,
	int rawAnim, int frame,
	int rawTorsoAnim, int torsoFrame,
	const float entOrg[3],
	const float entAxis[3][3],
	float entScale,
	const std::vector<hz_sv::EntitySnapshot> *activeEnts,
	const float viewOrg[3],
	const float viewAxis[3][3],
	float dtSec,
	int64_t nowUs,
	bool sendOnce = false,
	uint32_t spawnGen = 0 );

void CG_Fx_SpawnEffect(
	dffx::EffectId id,
	const float origin[3],
	const float axis[3][3],
	int entNum,
	int64_t nowUs );

void CG_Fx_RenderAndStep(
	hz_sv::HazardServer *sv,
	const std::vector<hz_sv::EntitySnapshot> *activeEnts,
	const float viewOrg[3],
	const float viewAxis[3][3],
	float fovX,
	float dtSec,
	int64_t nowUs,
	bool portal = false );

uint32_t CG_Fx_ActiveCount();

// Exposes last stepped animation frame for EvaluateEntityPose without leaking internal state.
bool CG_Fx_GetEntityAnimFrames( int stateKey, int modelIndex, int &outLegsFrame, int &outTorsoFrame );

} // namespace cg_fx

#endif // CG_FX_HOST_H
