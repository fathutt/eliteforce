/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

This file is part of the DF3 Engine source code.

DF3 Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation -- version 2 only, not
"or any later version".

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#pragma once

#include <cctype>
#include <cstdint>
#include <cstring>

// Shared canonical EFX reverberation preset schema (DF3 SND-11 / DF2 FMT-63).
// Engine-agnostic: no OpenAL or game headers required. Mapped to OpenAL
// EFXEAXREVERBPROPERTIES inside al_sound.cpp (standard OpenAL EFX 1.0).

namespace df3::al
{

enum class ReverbPreset : uint8_t
{
	None = 0,   // Dry bypass (menus, empty space, s_reverb 0)
	Room,       // Small/medium interior room, cockpit, cabin
	Corridor,   // Narrow stone/metal hallway, elevator, access duct
	Hall,       // Large stone/temple chamber
	Hangar,     // Vast docking bay, hangar, reactor core, cathedral
	Cave,       // Natural cave, cavern, rocky tunnel, ice cavern
	Sewer,      // Narrow pipe, drainage sewer, vertical shaft
	Canyon,     // Canyon, ravine, rocky mountain gorge
	Forest,     // Jungle, forest, dense foliage exterior
	Outdoor,    // Open plain, city roof, street, desert, snowfield
	Underwater, // Submerged listener (inwater override)
	Metal,      // Ship/base industrial metal interior

	Count
};

inline const char *ReverbPresetName( ReverbPreset preset )
{
	switch ( preset )
	{
		case ReverbPreset::None:       return "none";
		case ReverbPreset::Room:       return "room";
		case ReverbPreset::Corridor:   return "corridor";
		case ReverbPreset::Hall:       return "hall";
		case ReverbPreset::Hangar:     return "hangar";
		case ReverbPreset::Cave:       return "cave";
		case ReverbPreset::Sewer:      return "sewer";
		case ReverbPreset::Canyon:     return "canyon";
		case ReverbPreset::Forest:     return "forest";
		case ReverbPreset::Outdoor:    return "outdoor";
		case ReverbPreset::Underwater: return "underwater";
		case ReverbPreset::Metal:      return "metal";
		default:                       return "none";
	}
}

namespace detail
{

inline bool EqualsIgnoreCase( const char *a, const char *b )
{
	if ( !a || !b )
		return false;
	while ( *a && *b )
	{
		if ( std::tolower( (unsigned char)*a ) != std::tolower( (unsigned char)*b ) )
			return false;
		a++;
		b++;
	}
	return *a == '\0' && *b == '\0';
}

inline bool ContainsIgnoreCase( const char *haystack, const char *needle )
{
	if ( !haystack || !needle || !*needle )
		return false;
	const size_t nlen = std::strlen( needle );
	for ( const char *p = haystack; *p; p++ )
	{
		size_t i = 0;
		while ( i < nlen && p[i]
			&& std::tolower( (unsigned char)p[i] ) == std::tolower( (unsigned char)needle[i] ) )
		{
			i++;
		}
		if ( i == nlen )
			return true;
	}
	return false;
}

} // namespace detail

inline bool ParseReverbPreset( const char *name, ReverbPreset *outPreset )
{
	if ( !name || !*name )
		return false;
	for ( uint8_t i = 0; i < (uint8_t)ReverbPreset::Count; i++ )
	{
		const ReverbPreset p = static_cast<ReverbPreset>( i );
		if ( detail::EqualsIgnoreCase( name, ReverbPresetName( p ) ) )
		{
			if ( outPreset )
				*outPreset = p;
			return true;
		}
	}
	return false;
}

// Generic acoustic keyword fallback for ambient zone names that do not carry
// an explicit `reverb <preset>` property (game-agnostic: English architectural
// terms only, safe across DF1/DF2/DF3).
inline ReverbPreset InferReverbPresetFromZoneName( const char *zoneName )
{
	if ( !zoneName || !*zoneName )
		return ReverbPreset::None;

	ReverbPreset exact = ReverbPreset::None;
	if ( ParseReverbPreset( zoneName, &exact ) )
		return exact;

	using detail::ContainsIgnoreCase;
	if ( ContainsIgnoreCase( zoneName, "underwater" ) || ContainsIgnoreCase( zoneName, "submerged" ) )
		return ReverbPreset::Underwater;
	if ( ContainsIgnoreCase( zoneName, "cave" ) || ContainsIgnoreCase( zoneName, "cavern" )
		|| ContainsIgnoreCase( zoneName, "tunnel" ) || ContainsIgnoreCase( zoneName, "ice" ) )
		return ReverbPreset::Cave;
	if ( ContainsIgnoreCase( zoneName, "sewer" ) || ContainsIgnoreCase( zoneName, "pipe" )
		|| ContainsIgnoreCase( zoneName, "duct" ) || ContainsIgnoreCase( zoneName, "shaft" ) )
		return ReverbPreset::Sewer;
	if ( ContainsIgnoreCase( zoneName, "hangar" ) || ContainsIgnoreCase( zoneName, "bay" )
		|| ContainsIgnoreCase( zoneName, "dock" ) || ContainsIgnoreCase( zoneName, "reactor" )
		|| ContainsIgnoreCase( zoneName, "core" ) || ContainsIgnoreCase( zoneName, "turbine" )
		|| ContainsIgnoreCase( zoneName, "terminal" ) || ContainsIgnoreCase( zoneName, "largeroom" )
		|| ContainsIgnoreCase( zoneName, "combustion" ) || ContainsIgnoreCase( zoneName, "carbonfreeze" )
		|| ContainsIgnoreCase( zoneName, "catwalk" ) || ContainsIgnoreCase( zoneName, "vertical" ) )
		return ReverbPreset::Hangar;
	if ( ContainsIgnoreCase( zoneName, "canyon" ) )
		return ReverbPreset::Canyon;
	if ( ContainsIgnoreCase( zoneName, "jungle" ) || ContainsIgnoreCase( zoneName, "forest" ) )
		return ReverbPreset::Forest;
	if ( ContainsIgnoreCase( zoneName, "corridor" ) || ContainsIgnoreCase( zoneName, "hallway" )
		|| ContainsIgnoreCase( zoneName, "access" ) || ContainsIgnoreCase( zoneName, "elevator" ) )
		return ReverbPreset::Corridor;
	if ( ContainsIgnoreCase( zoneName, "hall" ) || ContainsIgnoreCase( zoneName, "temple" )
		|| ContainsIgnoreCase( zoneName, "chamber" ) || ContainsIgnoreCase( zoneName, "cathedral" ) )
		return ReverbPreset::Hall;
	if ( ContainsIgnoreCase( zoneName, "exterior" ) || ContainsIgnoreCase( zoneName, "outdoor" )
		|| ContainsIgnoreCase( zoneName, "roof" ) || ContainsIgnoreCase( zoneName, "street" )
		|| ContainsIgnoreCase( zoneName, "desert" ) || ContainsIgnoreCase( zoneName, "wind" )
		|| ContainsIgnoreCase( zoneName, "rain" ) || ContainsIgnoreCase( zoneName, "_ext" ) )
		return ReverbPreset::Outdoor;
	if ( ContainsIgnoreCase( zoneName, "metal" ) || ContainsIgnoreCase( zoneName, "factory" )
		|| ContainsIgnoreCase( zoneName, "maintenance" ) || ContainsIgnoreCase( zoneName, "processing" )
		|| ContainsIgnoreCase( zoneName, "assembly" ) || ContainsIgnoreCase( zoneName, "circuits" )
		|| ContainsIgnoreCase( zoneName, "garage" ) || ContainsIgnoreCase( zoneName, "compacter" )
		|| ContainsIgnoreCase( zoneName, "grinder" ) || ContainsIgnoreCase( zoneName, "welding" )
		|| ContainsIgnoreCase( zoneName, "cube" ) || ContainsIgnoreCase( zoneName, "tram" ) )
		return ReverbPreset::Metal;
	if ( ContainsIgnoreCase( zoneName, "interior" ) || ContainsIgnoreCase( zoneName, "room" )
		|| ContainsIgnoreCase( zoneName, "cockpit" ) || ContainsIgnoreCase( zoneName, "bar" )
		|| ContainsIgnoreCase( zoneName, "hub" ) || ContainsIgnoreCase( zoneName, "inflight" ) )
		return ReverbPreset::Room;

	return ReverbPreset::None;
}

} // namespace df3::al
