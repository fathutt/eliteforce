/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// ART-01: Pure Vulkan sampler filter & anisotropy policy helper.
// Keeps albedo/ORM/emissive crisp under r_textureMode (default
// GL_NEAREST_MIPMAP_NEAREST + 16x anisotropy) while normal maps and
// prefiltered cubemaps stay on smooth trilinear filtering so PBR speculars
// remain shimmer-free.

#pragma once

namespace df3::vk_policy
{

// Must match GL_NEAREST..GL_LINEAR_MIPMAP_LINEAR enum values in tr_local.h (checked by static_assert in vk_image.cpp).
constexpr int kFilterNearest              = 105; // GL_NEAREST
constexpr int kFilterLinear               = 106; // GL_LINEAR
constexpr int kFilterNearestMipmapNearest = 107; // GL_NEAREST_MIPMAP_NEAREST
constexpr int kFilterLinearMipmapNearest  = 108; // GL_LINEAR_MIPMAP_NEAREST
constexpr int kFilterNearestMipmapLinear  = 109; // GL_NEAREST_MIPMAP_LINEAR
constexpr int kFilterLinearMipmapLinear   = 110; // GL_LINEAR_MIPMAP_LINEAR

struct SamplerChoice
{
	int magFilter = kFilterLinear;
	int minFilter = kFilterLinear;
	bool noAnisotropy = false;
};

inline SamplerChoice ResolveImageSampler(
	bool mipmap,
	bool smoothFilter,
	bool isCubemap,
	int globalMagFilter,
	int globalMinFilter)
{
	SamplerChoice out{};
	if (!mipmap)
	{
		out.magFilter = kFilterLinear;
		out.minFilter = kFilterLinear;
		out.noAnisotropy = true;
		return out;
	}
	if (smoothFilter || isCubemap)
	{
		out.magFilter = kFilterLinear;
		out.minFilter = kFilterLinearMipmapLinear;
		out.noAnisotropy = isCubemap;
		return out;
	}
	out.magFilter = globalMagFilter;
	out.minFilter = globalMinFilter;
	out.noAnisotropy = false;
	return out;
}

inline bool AllowAnisotropyForSampler(bool noAnisotropy, int minFilter, float maxAnisotropy)
{
	if (noAnisotropy || maxAnisotropy <= 1.0f)
		return false;
	// Disable anisotropy only on non-mipmapped modes (UI/lightmaps/blits).
	if (minFilter == kFilterNearest || minFilter == kFilterLinear)
		return false;
	return true;
}

} // namespace df3::vk_policy
