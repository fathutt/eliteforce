/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-18: Dynamic effect template library and looped-effect scheduler table.
// Removes legacy FX_MAX_EFFECTS=150, FX_MAX_EFFECT_COMPONENTS=24, and
// MAX_LOOPED_FX=32 ceilings with zero engine/cgame dependencies.

#ifndef DFFX_REGISTRY_H
#define DFFX_REGISTRY_H

#include "dffx/dffx_types.h"

#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace dffx {

struct MediaList {
	std::vector<int32_t> handles;

	void Add( int32_t h ) { handles.push_back( h ); }
	void Clear() noexcept { handles.clear(); }
	bool Empty() const noexcept { return handles.empty(); }
	size_t Size() const noexcept { return handles.size(); }

	int32_t Pick( Rng &rng ) const noexcept {
		if ( handles.empty() ) {
			return 0;
		}
		if ( handles.size() == 1 ) {
			return handles[0];
		}
		return handles[static_cast<size_t>( rng.NextInt( 0, static_cast<int32_t>( handles.size() ) - 1 ) )];
	}
};

struct PrimitiveDesc {
	std::string name;
	PrimType type = PrimType::None;

	uint32_t spawnFlags = 0;
	uint32_t flags = 0;
	bool lifeNamed = false;

	RangeInt spawnCount{ 1, 1 };
	RangeInt spawnDelayUs{ 0, 0 };
	RangeInt lifeUs{ 50000, 50000 }; // Academy / ARC-41 default: 50 ms
	float cullRangeSq = 0.0f;

	RangeVec3 origin1{};
	RangeVec3 origin2{};
	RangeVec3 velocity{};
	RangeVec3 accel{};
	RangeVec3 wind{};
	RangeVec3 angle{};
	RangeVec3 angleDelta{};
	Vec3 bboxMin{};
	Vec3 bboxMax{};
	RangeF gravity{ 0.0f, 0.0f };
	RangeF bounce{ 0.0f, 0.0f };    // also CameraShake intensity (mElasticity)
	RangeF radius{ 10.0f, 10.0f };  // orgOnSphere / orgOnCylinder / CameraShake radius
	RangeF height{ 10.0f, 10.0f };  // orgOnSphere / orgOnCylinder height
	RangeF density{ 10.0f, 10.0f };
	RangeF variance{ 1.0f, 1.0f };
	float chaos = 0.5f;
	RangeF rotation{ 0.0f, 0.0f };
	RangeF rotationDelta{ 0.0f, 0.0f };
	float stScale = 1.0f;

	// Curves
	RangeF sizeStart{ 1.0f, 1.0f };
	RangeF sizeEnd{ 1.0f, 1.0f };
	RangeF sizeParm{ 0.0f, 0.0f };
	uint32_t sizeFlags = 0;

	RangeF size2Start{ 1.0f, 1.0f };
	RangeF size2End{ 1.0f, 1.0f };
	RangeF size2Parm{ 0.0f, 0.0f };
	uint32_t size2Flags = 0;

	RangeF lengthStart{ 1.0f, 1.0f };
	RangeF lengthEnd{ 1.0f, 1.0f };
	RangeF lengthParm{ 0.0f, 0.0f };
	uint32_t lengthFlags = 0;

	RangeF alphaStart{ 1.0f, 1.0f };
	RangeF alphaEnd{ 1.0f, 1.0f };
	RangeF alphaParm{ 0.0f, 0.0f };
	uint32_t alphaFlags = 0;

	RangeVec3 rgbStart{ { 1.0f, 1.0f, 1.0f }, { 1.0f, 1.0f, 1.0f } };
	RangeVec3 rgbEnd{ { 1.0f, 1.0f, 1.0f }, { 1.0f, 1.0f, 1.0f } };
	RangeF rgbParm{ 0.0f, 0.0f };
	uint32_t rgbFlags = 0;

	// VOL-12 / FX-19: sprite HDR fire / flipbook / profile parameters.
	Profile minProfile = Profile::Unspecified;
	Profile maxProfile = Profile::Unspecified;
	uint16_t flipbookCols = 1;
	uint16_t flipbookRows = 1;
	float flipbookFps = 0.0f;
	float erosionStart = 0.0f;
	float erosionEnd = 0.0f;
	float distortion = 0.0f;
	float emissive = 1.0f;
	float softDistance = 0.0f;
	float blackbody = 0.0f;
	float innerGlowStart = 0.0f;
	float innerGlowEnd = 0.0f;

	// FX-19: Jolt 3D debris burst parameters for PrimType::Debris (DF3+ profile).
	DebrisMaterial debrisMaterial = DebrisMaterial::Rock;
	float debrisRadius = 48.0f;
	float debrisIntensity = 1.0f;
	bool debrisHotEmbers = true;

	// Media handles (unlimited per primitive)
	MediaList materials;
	MediaList models;
	MediaList sounds;
	MediaList impactFx;
	MediaList deathFx;
	MediaList emitFx;
	MediaList playFx;
};

struct EffectDesc {
	bool inUse = false;
	bool isCopy = false;
	std::string name;
	int64_t repeatDelayUs = 300000;
	Profile targetProfile = Profile::Unspecified;
	Profile appliedProfile = Profile::Unspecified;
	std::vector<PrimitiveDesc> primitives;
};

// Dynamic 1-based effect library (zero FX_MAX_EFFECTS=150 ceiling).
class EffectLibrary {
public:
	EffectLibrary();

	void Clear( EffectId preserveId = 0 );

	EffectId FindByName( std::string_view name ) const;
	EffectId Allocate( std::string_view name, EffectDesc **outDesc = nullptr );
	EffectId Clone( EffectId srcId, EffectDesc **outDesc = nullptr );

	EffectDesc *Get( EffectId id ) noexcept;
	const EffectDesc *Get( EffectId id ) const noexcept;
	std::string_view NameOf( EffectId id ) const noexcept;

	EffectId MaxId() const noexcept { return static_cast<EffectId>( effects_.size() ) - 1; }
	size_t ActiveCount() const noexcept;

private:
	static std::string NormalizeKey( std::string_view name );

	std::deque<EffectDesc> effects_; // slot 0 is reserved invalid ID; deque preserves element pointers on growth
	std::unordered_map<std::string, EffectId> byName_;
};

// Dynamic looped-effect table (zero MAX_LOOPED_FX=32 ceiling).
struct LoopedEffectEntry {
	EffectId id = 0;
	int32_t boltInfo = -1;
	int64_t nextTimeUs = 0;
	int64_t stopTimeUs = 0;
	bool portalEffect = false;
	bool isRelative = false;
	std::string effectName; // populated for persistence/re-registration
};

class LoopedEffectTable {
public:
	void Clear() noexcept { entries_.clear(); }
	size_t Count() const noexcept { return entries_.size(); }
	const std::vector<LoopedEffectEntry> &Entries() const noexcept { return entries_; }
	std::vector<LoopedEffectEntry> &Entries() noexcept { return entries_; }

	// Adds or refreshes a looped effect (never fails due to a fixed 32-slot cap).
	size_t Schedule(
		EffectId id,
		int32_t boltInfo,
		bool isPortal,
		int64_t nowUs,
		int64_t repeatDelayUs,
		int64_t loopDurationUs,
		bool isRelative );

	bool Stop( EffectId id, int32_t boltInfo, bool isPortal ) noexcept;

	// Binary persistence helpers for host savegames (versioned count + records).
	void Serialize( const EffectLibrary &lib, std::vector<uint8_t> &outBytes ) const;
	bool Deserialize( const uint8_t *data, size_t size, std::vector<LoopedEffectEntry> &outEntries ) const;

private:
	std::vector<LoopedEffectEntry> entries_;
};

} // namespace dffx

#endif // DFFX_REGISTRY_H
