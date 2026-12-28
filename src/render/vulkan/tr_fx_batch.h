/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-17 / VOL-12 / VOL-07: Pure C++20 GPU instance layout (80 B std430) and
// draw-batch sorter for Vulkan instanced FX billboards, ribbons, fire, and
// precipitation. Zero Vulkan dependencies (unit-tested in tests/fx_batch_test.cpp).

#ifndef DF3_RENDER_VULKAN_TR_FX_BATCH_H
#define DF3_RENDER_VULKAN_TR_FX_BATCH_H

#include <algorithm>
#include <cstdint>
#include <vector>

namespace df3::fx {

inline constexpr uint32_t kMaxFxGpuInstances = 32768u;

enum class FxMode : uint8_t {
	Billboard      = 0,
	OrientedQuad   = 1,
	RibbonLine     = 2,
	VelocityStreak = 3,
	EnergyBeam     = 4 // RND-01: Star Trek HDR core + plasma halo + pulse beam
};

// FX-19: Optional shader flags packed in upper bits of fxParams[0] (bits 3..4)
// so GpuFxInstance remains strictly 80 bytes (zero SSBO layout break).
inline constexpr uint32_t kFxModeMask      = 7u;
inline constexpr uint32_t kFxFlagBlackbody = 8u;  // bit 3: blackbody fire cooling ramp
inline constexpr uint32_t kFxFlagInnerGlow = 16u; // bit 4: warm core scatter inside smoke

inline float PackFxModeAndFlags( FxMode mode, uint32_t flags ) noexcept {
	return static_cast<float>( ( static_cast<uint32_t>( mode ) & kFxModeMask ) | ( flags & ~kFxModeMask ) );
}

inline void UnpackFxModeAndFlags( float packed, FxMode &outMode, uint32_t &outFlags ) noexcept {
	const uint32_t raw = ( packed > 0.0f ) ? static_cast<uint32_t>( packed + 0.5f ) : 0u;
	outMode  = static_cast<FxMode>( raw & kFxModeMask );
	outFlags = raw & ~kFxModeMask;
}

enum class FxBlend : uint8_t {
	Alpha         = 0, // SRC_ALPHA / ONE_MINUS_SRC_ALPHA
	Additive      = 1, // ONE / ONE
	Premul        = 2, // ONE / ONE_MINUS_SRC_ALPHA
	AlphaAdditive = 3  // SRC_ALPHA / ONE
};

// Exact 80-byte std430 SSBO record shared between CPU batcher and fx_particle.vert/.frag.
struct alignas( 16 ) GpuFxInstance {
	float posRadius[4];   // xyz = world pos (or ribbon start), w = radius / widthStart
	float axisOrEnd[4];   // billboard/quad: xyz=normal, w=rotRad; ribbon/line/streak: xyz=end, w=widthEnd
	float color[4];       // linear/HDR rgba (rgb > 1.0 allowed for CoD:AW bloom)
	float fxParams[4];    // x=mode, y=softDist (0=cvar default, <0=off), z=stScale, w=seed/time
	float fireParams[4];  // VOL-12: x=cols + rows*256, y=frame, z=erosion, w=uvDistortion
};

static_assert( sizeof( GpuFxInstance ) == 80, "GpuFxInstance must be 80 bytes (5 vec4s, std430)" );

// VOL-12: Pure sprite HDR fire / flipbook parameter encoding shared with fx_particle.frag.
inline float PackFlipbookGrid( uint16_t cols, uint16_t rows ) noexcept {
	const uint32_t c = ( cols > 0u ) ? ( cols > 255u ? 255u : static_cast<uint32_t>( cols ) ) : 1u;
	const uint32_t r = ( rows > 0u ) ? ( rows > 255u ? 255u : static_cast<uint32_t>( rows ) ) : 1u;
	return static_cast<float>( c + r * 256u );
}

inline void UnpackFlipbookGrid( float packed, uint16_t &cols, uint16_t &rows ) noexcept {
	const uint32_t v = ( packed > 0.0f ) ? static_cast<uint32_t>( packed + 0.5f ) : 0u;
	const uint32_t c = v % 256u;
	const uint32_t r = v / 256u;
	cols = static_cast<uint16_t>( c > 0u ? c : 1u );
	rows = static_cast<uint16_t>( r > 0u ? r : 1u );
}

inline float EvalFlipbookFrame( float elapsedSec, float lifeSec, uint16_t cols, uint16_t rows, float fps ) noexcept {
	const uint32_t total = static_cast<uint32_t>( cols > 0u ? cols : 1u ) *
						   static_cast<uint32_t>( rows > 0u ? rows : 1u );
	if ( total <= 1u ) {
		return 0.0f;
	}
	const float t = ( elapsedSec > 0.0f ) ? elapsedSec : 0.0f;
	if ( fps > 0.0f ) {
		return t * fps;
	}
	if ( lifeSec > 0.0f ) {
		const float frac = std::clamp( t / lifeSec, 0.0f, 1.0f );
		return frac * static_cast<float>( total - 1u );
	}
	return 0.0f;
}

inline float EvalErosionThreshold( float lifeFrac, float erosionStart, float erosionEnd ) noexcept {
	const float t = std::clamp( lifeFrac, 0.0f, 1.0f );
	return std::clamp( erosionStart + ( erosionEnd - erosionStart ) * t, 0.0f, 1.0f );
}

inline void FillFireParams(
	float elapsedSec,
	float lifeSec,
	uint16_t cols,
	uint16_t rows,
	float fps,
	float erosionStart,
	float erosionEnd,
	float distortion,
	float outFireParams[4] ) noexcept
{
	const float lifeFrac = ( lifeSec > 0.0f ) ? std::clamp( elapsedSec / lifeSec, 0.0f, 1.0f ) : 0.0f;
	outFireParams[0] = ( cols > 1u || rows > 1u ) ? PackFlipbookGrid( cols, rows ) : 0.0f;
	outFireParams[1] = EvalFlipbookFrame( elapsedSec, lifeSec, cols, rows, fps );
	outFireParams[2] = EvalErosionThreshold( lifeFrac, erosionStart, erosionEnd );
	outFireParams[3] = ( distortion > 0.0f ) ? distortion : 0.0f;
}

// RND-01: Pack Star Trek EnergyBeam shader parameters into GpuFxInstance::fireParams.
inline void FillEnergyBeamParams(
	float stScale,
	float coreBoost,
	float pulseSpeed,
	float chaos,
	float outBeamParams[4] ) noexcept
{
	outBeamParams[0] = ( stScale > 0.001f ) ? stScale : 1.0f;
	outBeamParams[1] = ( coreBoost > 0.01f ) ? coreBoost : 2.0f;
	outBeamParams[2] = pulseSpeed;
	outBeamParams[3] = std::clamp( chaos, 0.0f, 2.0f );
}

struct FxBatchKey {
	int32_t shaderHandle = 0;
	uint8_t blend = static_cast<uint8_t>( FxBlend::Alpha );
	uint8_t depthHack = 0;
	uint8_t portal = 0;

	bool operator==( const FxBatchKey &rhs ) const noexcept {
		return shaderHandle == rhs.shaderHandle &&
			   blend == rhs.blend &&
			   depthHack == rhs.depthHack &&
			   portal == rhs.portal;
	}

	bool operator<( const FxBatchKey &rhs ) const noexcept {
		if ( portal != rhs.portal ) return portal < rhs.portal;
		if ( blend != rhs.blend ) return blend < rhs.blend;
		if ( depthHack != rhs.depthHack ) return depthHack < rhs.depthHack;
		return shaderHandle < rhs.shaderHandle;
	}
};

struct FxDrawBatch {
	FxBatchKey key{};
	uint32_t firstOffset = 0; // offset into output flat GpuFxInstance vector
	uint32_t count = 0;
};

class FxBatcher {
public:
	FxBatcher() {
		items_.reserve( 2048 );
		order_.reserve( 2048 );
	}

	void Clear() noexcept {
		items_.clear();
	}

	uint32_t QueuedCount() const noexcept {
		return static_cast<uint32_t>( items_.size() );
	}

	uint32_t Add( const FxBatchKey &key, const GpuFxInstance *instances, uint32_t count ) {
		if ( !instances || count == 0 || items_.size() >= kMaxFxGpuInstances ) {
			return 0;
		}
		const uint32_t avail = kMaxFxGpuInstances - static_cast<uint32_t>( items_.size() );
		const uint32_t take = ( count <= avail ) ? count : avail;
		const size_t base = items_.size();
		items_.resize( base + take );
		for ( uint32_t i = 0; i < take; ++i ) {
			items_[base + i].key = key;
			items_[base + i].inst = instances[i];
		}
		return take;
	}

	// Groups all queued instances matching `portal` by (blend, depthHack, shaderHandle)
	// into contiguous flat SSBO runs so each unique material/blend renders in 1 instanced draw.
	uint32_t BuildBatches(
		bool portal,
		std::vector<GpuFxInstance> &outFlat,
		std::vector<FxDrawBatch> &outBatches )
	{
		outFlat.clear();
		outBatches.clear();
		order_.clear();

		const uint8_t wantPortal = portal ? 1u : 0u;
		for ( uint32_t i = 0; i < static_cast<uint32_t>( items_.size() ); ++i ) {
			if ( items_[i].key.portal == wantPortal ) {
				order_.push_back( i );
			}
		}
		if ( order_.empty() ) {
			return 0;
		}

		std::stable_sort( order_.begin(), order_.end(), [this]( uint32_t a, uint32_t b ) {
			return items_[a].key < items_[b].key;
		} );

		outFlat.reserve( order_.size() );
		uint32_t runStart = 0;
		for ( uint32_t i = 0; i < static_cast<uint32_t>( order_.size() ); ++i ) {
			const Queued &q = items_[order_[i]];
			outFlat.push_back( q.inst );
			if ( i == 0 || !( q.key == items_[order_[i - 1]].key ) ) {
				if ( i > 0 ) {
					outBatches.back().count = i - runStart;
				}
				FxDrawBatch b{};
				b.key = q.key;
				b.firstOffset = i;
				b.count = 0;
				outBatches.push_back( b );
				runStart = i;
			}
		}
		if ( !outBatches.empty() ) {
			outBatches.back().count = static_cast<uint32_t>( order_.size() ) - runStart;
		}

		return static_cast<uint32_t>( outFlat.size() );
	}

private:
	struct Queued {
		FxBatchKey key{};
		GpuFxInstance inst{};
	};

	std::vector<Queued> items_;
	std::vector<uint32_t> order_;
};

} // namespace df3::fx

#endif // DF3_RENDER_VULKAN_TR_FX_BATCH_H
