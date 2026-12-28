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

#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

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
	// ENG-56: Distinguish UI/fonts/service textures (always smooth) from non-mipmapped
	// 3D VFX sprites (blaster bolts, sparks, explosions, decals) that follow retro NEAREST.
	bool isUiOrService = false;
	bool retroEffects = false;
};

// ENG-56: Classify whether an image name is UI/2D/font/service (must stay smooth LINEAR)
// vs a 3D world/VFX sprite texture that should inherit retro NEAREST magnification.
inline bool IsUiOrServiceTextureName( std::string_view rawName ) noexcept {
	if ( rawName.empty() ) {
		return true;
	}
	if ( rawName[0] == '*' ) {
		return true;
	}
	std::string lower;
	lower.reserve( rawName.size() );
	for ( char ch : rawName ) {
		lower.push_back( ch == '\\' ? '/' : static_cast<char>( std::tolower( static_cast<unsigned char>( ch ) ) ) );
	}
	auto startsWith = [&]( std::string_view prefix ) noexcept {
		return lower.size() >= prefix.size() && lower.compare( 0, prefix.size(), prefix ) == 0;
	};
	if ( startsWith( "fonts/" ) || startsWith( "rml/" ) || startsWith( "menu/" ) ||
	     startsWith( "menus/" ) || startsWith( "icons/" ) || startsWith( "ui/" ) ||
	     startsWith( "luts/" ) || startsWith( "gfx/2d/" ) || startsWith( "gfx/hud/" ) ||
	     startsWith( "gfx/menus/" ) || startsWith( "gfx/console/" ) ||
	     startsWith( "assets/fonts/" ) || startsWith( "assets/rml/" ) || startsWith( "assets/icons/" ) ) {
		return true;
	}
	if ( lower.find( "bluenoise" ) != std::string::npos ||
	     lower.find( "smaa" ) != std::string::npos ||
	     lower.find( "brdflut" ) != std::string::npos ||
	     lower.find( "cursor" ) != std::string::npos ) {
		return true;
	}
	return false;
}

// FIX-08: Classify rotating sky domes / space nebulae and soft VFX sprite cards
// that must use smooth linear filtering so nebulae never step and cards never box.
inline bool IsSmoothVfxOrSkyTextureName( std::string_view rawName ) noexcept {
	if ( rawName.empty() ) {
		return false;
	}
	std::string lower;
	lower.reserve( rawName.size() );
	for ( char ch : rawName ) {
		lower.push_back( ch == '\\' ? '/' : static_cast<char>( std::tolower( static_cast<unsigned char>( ch ) ) ) );
	}
	auto startsWith = [&]( std::string_view prefix ) noexcept {
		return lower.size() >= prefix.size() && lower.compare( 0, prefix.size(), prefix ) == 0;
	};
	return startsWith( "sprites/" ) || startsWith( "texture/sprites/" ) || startsWith( "textures/sprites/" ) ||
	       startsWith( "gfx/effects/" ) || startsWith( "fx/" ) || startsWith( "models/fx/" ) ||
	       startsWith( "model/fx/" ) || startsWith( "models/sky/" ) || startsWith( "model/sky/" ) ||
	       startsWith( "sky/" ) || startsWith( "texture/sky/" ) || startsWith( "textures/sky/" ) ||
	       startsWith( "texture/shaderfx/" ) || startsWith( "textures/shaderfx/" );
}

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
	if ( img.is3DVolume ) {
		out.magFilter = GlFilter::Linear;
		out.minFilter = GlFilter::Linear;
		out.noAnisotropy = true;
		return out;
	}
	if ( !img.hasMipmaps ) {
		// ENG-56: Non-mipmapped 3D VFX sprites follow retro NEAREST magnification when
		// retroEffects is active; UI/fonts and explicitly smooth-flagged sprites stay linear.
		if ( !img.isUiOrService && !img.isNormalMap && !img.isLightmap
			&& img.retroEffects && globalMag == GlFilter::Nearest ) {
			out.magFilter = GlFilter::Nearest;
			out.minFilter = GlFilter::Linear;
			out.noAnisotropy = true;
			return out;
		}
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
