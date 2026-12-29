/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-18: Engine-agnostic backend host contract for dffx.
// Implemented thinly by DF1, DF2, and DF3; zero engine/cgame/Q3/Ghoul2 types.

#ifndef DFFX_HOST_H
#define DFFX_HOST_H

#include "dffx/dffx_types.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace dffx {

struct TraceResult {
	float fraction = 1.0f;
	Vec3 endPos{};
	Vec3 planeNormal{ 0.0f, 0.0f, 1.0f };
	int32_t entityNum = -1;
	bool startSolid = false;
	bool allSolid = false;
};

struct ViewState {
	Vec3 origin{};
	Mat3 axis{};
	float fovX = 90.0f;
	bool thirdPerson = false;
};

// Clean draw submission structs (no refEntity_t, no polyVert_t, no Q3 shaders).
struct BillboardDraw {
	Vec3 origin{};
	float radius = 1.0f;
	float rotationDeg = 0.0f;
	Color4f color{};
	MaterialHandle material = 0;
	uint32_t flags = 0;
	// Optional VOL-12 sprite HDR fire / flipbook parameters.
	uint16_t flipbookCols = 1;
	uint16_t flipbookRows = 1;
	float flipbookFrame = 0.0f;
	float erosion = 0.0f;
	float distortion = 0.0f;
	float softDistance = 0.0f;
	float blackbody = 0.0f;
	float innerGlow = 0.0f;
	bool portal = false;
};

struct OrientedQuadDraw {
	Vec3 origin{};
	Vec3 normal{ 0.0f, 0.0f, 1.0f };
	float radius = 1.0f;
	float rotationDeg = 0.0f;
	Color4f color{};
	MaterialHandle material = 0;
	uint32_t flags = 0;
	bool velocityStreak = false;
	bool portal = false;
};

struct LineDraw {
	Vec3 start{};
	Vec3 end{};
	float widthStart = 1.0f;
	float widthEnd = 1.0f;
	float stScale = 1.0f;
	Color4f color{};
	MaterialHandle material = 0;
	uint32_t flags = 0;
	bool velocityStreak = false;
	bool portal = false;
};

struct CylinderDraw {
	Vec3 origin{};
	Vec3 axis{ 0.0f, 0.0f, 1.0f };
	float radiusStart = 1.0f;
	float radiusEnd = 1.0f;
	float length = 1.0f;
	Color4f color{};
	MaterialHandle material = 0;
	uint32_t flags = 0;
	bool velocityStreak = false;
	bool portal = false;
};

struct ElectricityDraw {
	Vec3 start{};
	Vec3 end{};
	float width = 1.0f;
	float chaos = 0.5f;
	Color4f color{};
	MaterialHandle material = 0;
	uint32_t flags = 0;
	bool velocityStreak = false;
	bool portal = false;
};

struct RibbonQuadDraw {
	Vec3 verts[4];
	float uv[4][2];
	Color4f colors[4];
	MaterialHandle material = 0;
	bool portal = false;
};

struct ModelDraw {
	Vec3 origin{};
	Mat3 axis{};
	float scale = 1.0f;
	Color4f color{};
	ModelHandle model = 0;
	uint32_t flags = 0;
	bool portal = false;
};

struct LightDraw {
	Vec3 origin{};
	float radius = 0.0f;
	float r = 1.0f;
	float g = 1.0f;
	float b = 1.0f;
};

struct DecalDraw {
	Vec3 origin{};
	Vec3 normal{ 0.0f, 0.0f, 1.0f };
	float radius = 8.0f;
	float rotationDeg = 0.0f;
	Color4f color{};
	MaterialHandle material = 0;
	bool temporary = false;
};

class IHost {
public:
	virtual ~IHost() = default;

	// Resource loading & lookup
	virtual MaterialHandle RegisterMaterial( std::string_view name ) = 0;
	virtual ModelHandle RegisterModel( std::string_view name ) = 0;
	virtual SoundHandle RegisterSound( std::string_view name ) = 0;
	virtual bool ReadTextFile( std::string_view path, std::string &outText ) = 0;

	// World & skeleton socket queries (decoupled from Ghoul2/cgame globals)
	virtual bool ResolveSocket( int32_t entityId, int32_t modelSlot, int32_t socketId,
		Vec3 &outOrigin, Mat3 &outAxis ) = 0;
	virtual bool GetEntityOrigin( int32_t entityId, Vec3 &outOrigin ) = 0;
	virtual ViewState GetViewState() = 0;
	virtual void TraceWorld( const Vec3 &start, const Vec3 &mins, const Vec3 &maxs,
		const Vec3 &end, int32_t skipEntity, bool hitModels, TraceResult &out ) = 0;
	virtual uint32_t PointContents( const Vec3 &pos ) = 0;
	virtual void GetWindVector( const Vec3 &pos, Vec3 &outWind ) = 0;

	// Rendering, audio, and camera feedback
	virtual void SubmitBillboard( const BillboardDraw &draw ) = 0;
	virtual void SubmitOrientedQuad( const OrientedQuadDraw &draw ) = 0;
	virtual void SubmitLine( const LineDraw &draw ) = 0;
	virtual void SubmitCylinder( const CylinderDraw &draw ) = 0;
	virtual void SubmitElectricity( const ElectricityDraw &draw ) = 0;
	virtual void SubmitRibbonQuad( const RibbonQuadDraw &draw ) = 0;
	virtual void SubmitModel( const ModelDraw &draw ) = 0;
	virtual void SubmitLight( const LightDraw &draw ) = 0;
	virtual void SubmitDecal( const DecalDraw &draw ) = 0;
	virtual void PlaySound( const Vec3 &origin, int32_t entityId, int32_t channel,
		SoundHandle sound, bool lessAttenuation ) = 0;
	virtual void PlayLocalSound( SoundHandle sound, int32_t channel ) = 0;
	virtual void CameraShake( const Vec3 &origin, float intensity, int32_t radius, int64_t durationUs ) = 0;

	// Optional diagnostics
	virtual void Log( std::string_view /*message*/ ) {}
};

} // namespace dffx

#endif // DFFX_HOST_H
