/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Unit tests for ART-01 boomer-shooter Vulkan sampler filter & anisotropy policy.

#include "render/vulkan/vk_sampler_policy.h"

#include <cstdio>

namespace
{

int gChecks = 0;
int gFailures = 0;

#define CHECK(cond)                                                               \
	do {                                                                          \
		++gChecks;                                                                \
		if (!(cond)) {                                                            \
			std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
			++gFailures;                                                          \
		}                                                                         \
	} while (0)

} // namespace

int main()
{
	using namespace df3::vk_policy;

	// Default ART-01 retro albedo/ORM/emissive: nearest mag/min/mip WITH 16x anisotropy.
	const auto albedo = ResolveImageSampler(true, false, false, kFilterNearest, kFilterNearestMipmapNearest);
	CHECK(albedo.magFilter == kFilterNearest);
	CHECK(albedo.minFilter == kFilterNearestMipmapNearest);
	CHECK(!albedo.noAnisotropy);
	CHECK(AllowAnisotropyForSampler(albedo.noAnisotropy, albedo.minFilter, 16.0f));

	// Normal maps stay on smooth trilinear + 16x anisotropy even when r_textureMode is nearest.
	const auto normal = ResolveImageSampler(true, true, false, kFilterNearest, kFilterNearestMipmapNearest);
	CHECK(normal.magFilter == kFilterLinear);
	CHECK(normal.minFilter == kFilterLinearMipmapLinear);
	CHECK(!normal.noAnisotropy);
	CHECK(AllowAnisotropyForSampler(normal.noAnisotropy, normal.minFilter, 16.0f));

	// Prefiltered IBL cubemaps stay trilinear without anisotropy.
	const auto cube = ResolveImageSampler(true, false, true, kFilterNearest, kFilterNearestMipmapNearest);
	CHECK(cube.magFilter == kFilterLinear);
	CHECK(cube.minFilter == kFilterLinearMipmapLinear);
	CHECK(cube.noAnisotropy);
	CHECK(!AllowAnisotropyForSampler(cube.noAnisotropy, cube.minFilter, 16.0f));

	// Non-mipmapped lightmaps, UI, and fonts stay linear without anisotropy.
	const auto ui = ResolveImageSampler(false, false, false, kFilterNearest, kFilterNearestMipmapNearest);
	CHECK(ui.magFilter == kFilterLinear);
	CHECK(ui.minFilter == kFilterLinear);
	CHECK(ui.noAnisotropy);
	CHECK(!AllowAnisotropyForSampler(ui.noAnisotropy, ui.minFilter, 16.0f));

	// Anisotropy disabled when hardware/cvar is 1x or non-mip GL_NEAREST.
	CHECK(!AllowAnisotropyForSampler(false, kFilterNearestMipmapNearest, 1.0f));
	CHECK(!AllowAnisotropyForSampler(false, kFilterNearest, 16.0f));
	CHECK(!AllowAnisotropyForSampler(false, kFilterLinear, 16.0f));

	if (gFailures)
	{
		std::fprintf(stderr, "vk_sampler_policy_test: %d of %d checks failed\n", gFailures, gChecks);
		return 1;
	}
	std::printf("vk_sampler_policy_test: %d checks passed\n", gChecks);
	return 0;
}
