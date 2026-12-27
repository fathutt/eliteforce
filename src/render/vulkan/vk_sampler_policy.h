/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// P4-1 (ENG-32): Pure C++20 texture sampler policy (zero Vulkan device deps).
// Decides:
//   1) Which textures follow the global retro r_textureMode vs forced-smooth
//      filtering (normal maps, lightmaps, cubemaps/IBL, 3D lightgrid, non-mip UI).
//   2) How Vulkan mag/min/mipmap filters and hardware anisotropy combine so
//      retro NEAREST albedo keeps crisp close-up texels AND 16x anisotropy at
//      oblique floor/corridor angles without mush or sparkling.

#ifndef DF3_RENDER_VULKAN_VK_SAMPLER_POLICY_H
#define DF3_RENDER_VULKAN_VK_SAMPLER_POLICY_H

#include <cstdint>

namespace df3::vk_sampler {

enum class FilterMode : uint8_t {
	Nearest = 0,
	Linear  = 1
};

enum class MipmapMode : uint8_t {
	Nearest = 0,
	Linear  = 1
};

enum class GlFilter : uint8_t {
	Nearest = 0,
	Linear,
	NearestMipmapNearest,
	LinearMipmapNearest,
	NearestMipmapLinear,
	LinearMipmapLinear
};

struct ImageFilterClass {
	bool hasMipmaps = false;
	bool isNormalMap = false;
	bool isLightmap = false;
	bool isCubemap = false;
	bool is3DVolume = false;
};

struct ResolvedGlFilter {
	GlFilter magFilter = GlFilter::Linear;
	GlFilter minFilter = GlFilter::Linear;
	bool noAnisotropy = false;
};

struct ResolvedVkSampler {
	FilterMode magFilter = FilterMode::Linear;
	FilterMode minFilter = FilterMode::Linear;
	MipmapMode mipmapMode = MipmapMode::Linear;
	bool clampLodSingleMip = false;
	bool anisotropyEnable = false;
	float maxAnisotropy = 1.0f;
};

// P4-1: Split texture filtering policy.
// Normal maps, lightmaps, cubemaps/IBL, 3D volumes, and non-mip UI/LUT images
// always stay smooth; world/model albedo, ORM, and emissive maps follow the
// global r_textureMode (default: retro GL_NEAREST_MIPMAP_NEAREST).
inline ResolvedGlFilter ResolveImageGlFilter(
	const ImageFilterClass &img,
	GlFilter globalMag,
	GlFilter globalMin ) noexcept
{
	ResolvedGlFilter out{};
	if ( !img.hasMipmaps || img.is3DVolume ) {
		out.magFilter = GlFilter::Linear;
		out.minFilter = GlFilter::Linear;
		out.noAnisotropy = true;
		return out;
	}
	if ( img.isCubemap ) {
		out.magFilter = GlFilter::Linear;
		out.minFilter = GlFilter::LinearMipmapLinear;
		out.noAnisotropy = true;
		return out;
	}
	if ( img.isNormalMap || img.isLightmap ) {
		out.magFilter = GlFilter::Linear;
		out.minFilter = GlFilter::LinearMipmapLinear;
		out.noAnisotropy = false;
		return out;
	}
	out.magFilter = globalMag;
	out.minFilter = globalMin;
	out.noAnisotropy = false;
	return out;
}

inline ResolvedVkSampler ResolveVkSamplerParams(
	GlFilter glMag,
	GlFilter glMin,
	bool noAnisotropy,
	float deviceAnisotropy ) noexcept
{
	ResolvedVkSampler out{};
	out.magFilter = ( glMag == GlFilter::Nearest ) ? FilterMode::Nearest : FilterMode::Linear;
	switch ( glMin ) {
		case GlFilter::Nearest:
			out.minFilter = FilterMode::Nearest;
			out.mipmapMode = MipmapMode::Nearest;
			out.clampLodSingleMip = true;
			break;
		case GlFilter::Linear:
			out.minFilter = FilterMode::Linear;
			out.mipmapMode = MipmapMode::Nearest;
			out.clampLodSingleMip = true;
			break;
		case GlFilter::NearestMipmapNearest:
			out.minFilter = FilterMode::Nearest;
			out.mipmapMode = MipmapMode::Nearest;
			break;
		case GlFilter::LinearMipmapNearest:
			out.minFilter = FilterMode::Linear;
			out.mipmapMode = MipmapMode::Nearest;
			break;
		case GlFilter::NearestMipmapLinear:
			out.minFilter = FilterMode::Nearest;
			out.mipmapMode = MipmapMode::Linear;
			break;
		case GlFilter::LinearMipmapLinear:
		default:
			out.minFilter = FilterMode::Linear;
			out.mipmapMode = MipmapMode::Linear;
			break;
	}

	// Preserve hardware anisotropy on mipmapped textures including retro NEAREST
	// magnification and NEAREST mip steps. Drivers apply anisotropic footprint
	// filtering along minFilter, so promote minFilter to Linear while keeping
	// magFilter = Nearest (crisp close-up texels) and mipmapMode unchanged.
	if ( noAnisotropy || out.clampLodSingleMip || deviceAnisotropy <= 1.0f ) {
		out.anisotropyEnable = false;
		out.maxAnisotropy = 1.0f;
	} else {
		out.anisotropyEnable = true;
		out.maxAnisotropy = deviceAnisotropy;
		if ( out.minFilter == FilterMode::Nearest ) {
			out.minFilter = FilterMode::Linear;
		}
	}
	return out;
}

} // namespace df3::vk_sampler

#endif // DF3_RENDER_VULKAN_VK_SAMPLER_POLICY_H
