/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// AST-39: Pure C++20 VRAM budget policy and LRU/MRU KTX2/BC7 mip-streaming
// planner (zero Vulkan/engine dependencies; unit-tested in vk_vram_budget_test).

#pragma once

#include "asset/ktx2.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace df3::vram {

enum class StreamActionKind : uint8_t {
	Demote  = 0, // Evict high-res mips (increase residentMip) to free VRAM
	Promote = 1, // Reload high-res mips (decrease residentMip) when recently used
};

struct VramBudgetConfig {
	uint64_t effectiveBudgetBytes   = 512ull * 1024ull * 1024ull;
	float    highWatermarkRatio     = 0.90f; // Start LRU demotion above 90%
	float    lowWatermarkRatio      = 0.80f; // Demote down to 80%
	float    promoteWatermarkRatio  = 0.75f; // Allow MRU promotion below 75%
	uint32_t minResidentDim         = 128;   // Minimum resident width/height floor (px)
	uint32_t evictGraceFrames       = 60;    // Prefer textures unused for >= N frames
	uint32_t promoteWindowFrames    = 4;     // Promote demoted textures used within N frames
	uint32_t maxEvictionsPerFrame   = 4;
	uint32_t maxPromotionsPerFrame  = 2;
	uint64_t maxUploadBytesPerFrame = 8ull * 1024ull * 1024ull;
};

struct StreamableTextureDesc {
	uint32_t id            = 0;
	uint32_t width         = 0; // Full mip-0 width
	uint32_t height        = 0; // Full mip-0 height
	uint32_t vkFormat      = 0;
	uint8_t  totalMips     = 1;
	uint8_t  baseMip       = 0; // Best allowed mip (after r_picmip / maxTextureSize)
	uint8_t  residentMip   = 0; // Currently uploaded first mip (>= baseMip)
	int      lastUsedFrame = 0;
	bool     pinned        = false; // Non-evictable (UI, lightmap, cubemap, generated)
};

struct StreamAction {
	uint32_t         id                 = 0;
	uint8_t          targetMip          = 0;
	StreamActionKind kind               = StreamActionKind::Demote;
	int64_t          expectedDeltaBytes = 0; // Negative for demotion, positive for promotion
};

struct VramStreamingStats {
	uint64_t evictions               = 0;
	uint64_t promotions              = 0;
	uint64_t bytesFreed              = 0;
	uint64_t bytesUploaded           = 0;
	uint32_t streamableCount         = 0;
	uint32_t demotedCount            = 0;
	uint64_t streamableResidentBytes = 0;
	uint64_t streamableFullBytes     = 0;
	int      lastTickFrame           = 0;
};

// Compute dimension at a given mip level (clamped to >= 1).
inline uint32_t ComputeMipDim( uint32_t baseDim, uint8_t mip ) {
	if ( baseDim == 0 ) {
		return 1;
	}
	if ( mip >= 31 ) {
		return 1;
	}
	const uint32_t d = baseDim >> mip;
	return d > 0 ? d : 1u;
}

// Compute exact byte size of a single 2D mip slice for KTX2 block-compressed
// formats (BC3/BC4/BC5/BC6H/BC7) or common uncompressed Vulkan formats.
inline uint64_t ComputeSingleMipBytes( uint32_t vkFormat, uint32_t w, uint32_t h ) {
	const uint32_t cw = w > 0 ? w : 1u;
	const uint32_t ch = h > 0 ? h : 1u;

	uint64_t blockBytes = 0;
	switch ( vkFormat ) {
	case df3::ktx2::kVkFormatBc4UnormBlock:
	case df3::ktx2::kVkFormatBc4SnormBlock:
		blockBytes = 8;
		break;
	case 137: // VK_FORMAT_BC3_UNORM_BLOCK
	case 138: // VK_FORMAT_BC3_SRGB_BLOCK
	case df3::ktx2::kVkFormatBc5UnormBlock:
	case df3::ktx2::kVkFormatBc5SnormBlock:
	case df3::ktx2::kVkFormatBc6hUfloatBlock:
	case df3::ktx2::kVkFormatBc6hSfloatBlock:
	case df3::ktx2::kVkFormatBc7UnormBlock:
	case df3::ktx2::kVkFormatBc7SrgbBlock:
		blockBytes = 16;
		break;
	default:
		break;
	}
	if ( blockBytes != 0 ) {
		const uint64_t bx = ( static_cast<uint64_t>( cw ) + 3ull ) / 4ull;
		const uint64_t by = ( static_cast<uint64_t>( ch ) + 3ull ) / 4ull;
		return bx * by * blockBytes;
	}

	// Uncompressed VkFormats:
	// 16-bit packed = 2 B/px, R8G8B8 = 3 B/px, RGBA16F = 8 B/px, default RGBA8 = 4 B/px.
	uint64_t bpp = 4;
	switch ( vkFormat ) {
	case 4:  // VK_FORMAT_R4G4B4A4_UNORM_PACK16
	case 5:  // VK_FORMAT_B4G4R4A4_UNORM_PACK16
	case 7:  // VK_FORMAT_A1R5G5B5_UNORM_PACK16
		bpp = 2;
		break;
	case 23: // VK_FORMAT_R8G8B8_UNORM
	case 29: // VK_FORMAT_R8G8B8_SRGB
		bpp = 3;
		break;
	case df3::ktx2::kVkFormatR16G16B16A16Sfloat:
		bpp = 8;
		break;
	default:
		bpp = 4;
		break;
	}
	return static_cast<uint64_t>( cw ) * static_cast<uint64_t>( ch ) * bpp;
}

// Compute exact byte size of mip levels [firstMip .. totalMips - 1] (capped to 16 levels).
inline uint64_t ComputeMipChainBytes( uint32_t vkFormat,
                                      uint32_t baseWidth,
                                      uint32_t baseHeight,
                                      uint8_t firstMip,
                                      uint8_t totalMips ) {
	if ( totalMips == 0 || firstMip >= totalMips ) {
		return 0;
	}
	uint32_t count = static_cast<uint32_t>( totalMips - firstMip );
	if ( count > 16u ) {
		count = 16u;
	}
	uint64_t total = 0;
	for ( uint32_t i = 0; i < count; ++i ) {
		const uint8_t m = static_cast<uint8_t>( firstMip + i );
		total += ComputeSingleMipBytes( vkFormat,
		                                ComputeMipDim( baseWidth, m ),
		                                ComputeMipDim( baseHeight, m ) );
	}
	return total;
}

// Compute the highest (coarsest) mip level allowed under minResidentDim while
// staying within [baseMip, totalMips - 1]. Never drops both dimensions below
// minResidentDim unless baseMip itself is already smaller.
inline uint8_t ComputeMaxEvictMip( uint32_t baseWidth,
                                   uint32_t baseHeight,
                                   uint8_t baseMip,
                                   uint8_t totalMips,
                                   uint32_t minResidentDim ) {
	if ( totalMips <= 1 || baseMip + 1 >= totalMips ) {
		return baseMip;
	}
	const uint32_t floorDim = std::clamp<uint32_t>( minResidentDim, 16u, 1024u );
	uint8_t mip = baseMip;
	while ( mip + 1 < totalMips ) {
		const uint8_t nextMip = static_cast<uint8_t>( mip + 1 );
		const uint32_t nw = ComputeMipDim( baseWidth, nextMip );
		const uint32_t nh = ComputeMipDim( baseHeight, nextMip );
		if ( std::max( nw, nh ) < floorDim ) {
			break;
		}
		mip = nextMip;
	}
	return mip;
}

// Derive effective VRAM budget from VMA device-local heap budget and optional
// cvar override (r_vramBudgetMB). When overrideMB > 0, uses that exact MiB
// limit (clamped to >= 32 MiB); otherwise uses 80% of VMA heap budget (with a
// 256 MiB safety floor if VMA reports 0).
inline uint64_t ComputeEffectiveBudgetBytes( uint64_t vmaDeviceLocalBudgetBytes, int overrideMB ) {
	constexpr uint64_t kMiB = 1024ull * 1024ull;
	if ( overrideMB > 0 ) {
		const uint64_t clampedMB = std::clamp<uint64_t>( static_cast<uint64_t>( overrideMB ), 32ull, 65536ull );
		return clampedMB * kMiB;
	}
	if ( vmaDeviceLocalBudgetBytes == 0 ) {
		return 512ull * kMiB;
	}
	const uint64_t autoBudget = ( vmaDeviceLocalBudgetBytes * 80ull ) / 100ull;
	return std::max<uint64_t>( autoBudget, 256ull * kMiB );
}

// Plan bounded per-frame LRU demotions or MRU promotions with hysteresis.
// - Never demotes and promotes in the same tick.
// - Respects evictGraceFrames first; falls back to recent textures only when
//   still above highWatermark after exhausting cold candidates.
inline std::vector<StreamAction> PlanMipStreamingTick(
	int currentFrame,
	uint64_t trackedUsageBytes,
	const VramBudgetConfig &cfg,
	const std::vector<StreamableTextureDesc> &textures ) {

	std::vector<StreamAction> actions;
	if ( cfg.effectiveBudgetBytes == 0 || textures.empty() ) {
		return actions;
	}

	const uint64_t highMark = static_cast<uint64_t>(
		static_cast<double>( cfg.effectiveBudgetBytes ) * std::clamp( cfg.highWatermarkRatio, 0.50f, 0.99f ) );
	const uint64_t lowMark = static_cast<uint64_t>(
		static_cast<double>( cfg.effectiveBudgetBytes ) * std::clamp( cfg.lowWatermarkRatio, 0.30f, cfg.highWatermarkRatio ) );
	const uint64_t promoteMark = static_cast<uint64_t>(
		static_cast<double>( cfg.effectiveBudgetBytes ) * std::clamp( cfg.promoteWatermarkRatio, 0.20f, cfg.lowWatermarkRatio ) );

	// --- Phase 1: Over high watermark -> LRU demotion ---
	if ( trackedUsageBytes > highMark && cfg.maxEvictionsPerFrame > 0 ) {
		struct DemoteCandidate {
			uint32_t id;
			uint8_t  targetMip;
			uint64_t savingsBytes;
			int      ageFrames;
			bool     cold;
		};
		std::vector<DemoteCandidate> candidates;
		candidates.reserve( textures.size() );

		for ( const auto &t : textures ) {
			if ( t.pinned || t.totalMips <= 1 ) {
				continue;
			}
			const uint8_t maxEvictMip = ComputeMaxEvictMip(
				t.width, t.height, t.baseMip, t.totalMips, cfg.minResidentDim );
			if ( t.residentMip >= maxEvictMip ) {
				continue;
			}
			const uint64_t curBytes = ComputeMipChainBytes(
				t.vkFormat, t.width, t.height, t.residentMip, t.totalMips );
			const uint64_t dstBytes = ComputeMipChainBytes(
				t.vkFormat, t.width, t.height, maxEvictMip, t.totalMips );
			if ( curBytes <= dstBytes ) {
				continue;
			}
			const int age = ( currentFrame >= t.lastUsedFrame ) ? ( currentFrame - t.lastUsedFrame ) : 0;
			const bool isCold = ( static_cast<uint32_t>( age ) >= cfg.evictGraceFrames );
			candidates.push_back( { t.id, maxEvictMip, curBytes - dstBytes, age, isCold } );
		}

		// Sort cold textures first, then oldest LRU (largest age), then largest byte savings.
		std::sort( candidates.begin(), candidates.end(),
			[]( const DemoteCandidate &a, const DemoteCandidate &b ) {
				if ( a.cold != b.cold ) return a.cold > b.cold;
				if ( a.ageFrames != b.ageFrames ) return a.ageFrames > b.ageFrames;
				if ( a.savingsBytes != b.savingsBytes ) return a.savingsBytes > b.savingsBytes;
				return a.id < b.id;
			} );

		uint64_t projected = trackedUsageBytes;
		for ( const auto &c : candidates ) {
			if ( actions.size() >= cfg.maxEvictionsPerFrame ) {
				break;
			}
			if ( projected <= lowMark ) {
				break;
			}
			// Only touch warm/active textures if still strictly above highMark.
			if ( !c.cold && projected <= highMark ) {
				break;
			}
			actions.push_back( {
				c.id,
				c.targetMip,
				StreamActionKind::Demote,
				-static_cast<int64_t>( c.savingsBytes )
			} );
			projected = ( projected > c.savingsBytes ) ? ( projected - c.savingsBytes ) : 0;
		}
		return actions;
	}

	// --- Phase 2: Under promote watermark -> MRU promotion ---
	if ( trackedUsageBytes < promoteMark && cfg.maxPromotionsPerFrame > 0 ) {
		struct PromoteCandidate {
			uint32_t id;
			uint8_t  targetMip;
			uint64_t deltaBytes;
			uint64_t uploadBytes;
			int      ageFrames;
			uint8_t  mipGap;
		};
		std::vector<PromoteCandidate> candidates;

		for ( const auto &t : textures ) {
			if ( t.pinned || t.residentMip <= t.baseMip ) {
				continue;
			}
			const int age = ( currentFrame >= t.lastUsedFrame ) ? ( currentFrame - t.lastUsedFrame ) : 0;
			if ( static_cast<uint32_t>( age ) > cfg.promoteWindowFrames ) {
				continue;
			}
			const uint64_t curBytes = ComputeMipChainBytes(
				t.vkFormat, t.width, t.height, t.residentMip, t.totalMips );
			const uint64_t fullBytes = ComputeMipChainBytes(
				t.vkFormat, t.width, t.height, t.baseMip, t.totalMips );
			const uint64_t delta = ( fullBytes > curBytes ) ? ( fullBytes - curBytes ) : 0;
			candidates.push_back( {
				t.id,
				t.baseMip,
				delta,
				fullBytes,
				age,
				static_cast<uint8_t>( t.residentMip - t.baseMip )
			} );
		}

		// Sort most recently used first, then largest mip deficit.
		std::sort( candidates.begin(), candidates.end(),
			[]( const PromoteCandidate &a, const PromoteCandidate &b ) {
				if ( a.ageFrames != b.ageFrames ) return a.ageFrames < b.ageFrames;
				if ( a.mipGap != b.mipGap ) return a.mipGap > b.mipGap;
				return a.id < b.id;
			} );

		uint64_t projected = trackedUsageBytes;
		uint64_t uploadedThisTick = 0;
		for ( const auto &c : candidates ) {
			if ( actions.size() >= cfg.maxPromotionsPerFrame ) {
				break;
			}
			if ( projected + c.deltaBytes > lowMark ) {
				continue;
			}
			if ( cfg.maxUploadBytesPerFrame > 0 &&
			     !actions.empty() &&
			     uploadedThisTick + c.uploadBytes > cfg.maxUploadBytesPerFrame ) {
				continue;
			}
			actions.push_back( {
				c.id,
				c.targetMip,
				StreamActionKind::Promote,
				static_cast<int64_t>( c.deltaBytes )
			} );
			projected += c.deltaBytes;
			uploadedThisTick += c.uploadBytes;
		}
	}

	return actions;
}

} // namespace df3::vram
