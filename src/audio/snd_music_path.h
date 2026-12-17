/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

This file is part of the DF3 Engine source code.

DF3 Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#pragma once

// AST-37: Music extension resolution with .mp3 -> .ogg fallback.

#include <cctype>
#include <string>
#include <string_view>

namespace df3::audio {

inline bool HasExtensionCaseInsensitive( std::string_view path, std::string_view ext )
{
	if ( path.size() < ext.size() )
		return false;
	const std::string_view tail = path.substr( path.size() - ext.size() );
	for ( size_t i = 0; i < ext.size(); ++i ) {
		if ( std::tolower( static_cast<unsigned char>( tail[i] ) ) !=
		     std::tolower( static_cast<unsigned char>( ext[i] ) ) ) {
			return false;
		}
	}
	return true;
}

inline bool PathHasExplicitExtension( std::string_view path )
{
	const size_t slash = path.find_last_of( "/\\" );
	const size_t dot   = path.find_last_of( '.' );
	return dot != std::string_view::npos &&
	       ( slash == std::string_view::npos || dot > slash ) &&
	       dot + 1 < path.size();
}

// Resolve a music track path with .mp3 default and .ogg fallback:
// - Empty path stays empty.
// - Explicit non-.mp3 extension (.ogg, .wav, ...) is preserved verbatim.
// - Explicit .mp3: keep .mp3 if it exists, else switch to .ogg if that exists.
// - No extension: try .mp3 first, else .ogg if it exists, else return .mp3.
template <typename ExistsFn>
inline std::string ResolveMusicPath( std::string_view input, ExistsFn &&exists )
{
	if ( input.empty() )
		return {};

	if ( PathHasExplicitExtension( input ) ) {
		std::string result( input );
		if ( HasExtensionCaseInsensitive( result, ".mp3" ) && !exists( result.c_str() ) ) {
			std::string ogg = result.substr( 0, result.size() - 4 ) + ".ogg";
			if ( exists( ogg.c_str() ) )
				return ogg;
		}
		return result;
	}

	std::string mp3( input );
	mp3 += ".mp3";
	if ( exists( mp3.c_str() ) )
		return mp3;

	std::string ogg( input );
	ogg += ".ogg";
	if ( exists( ogg.c_str() ) )
		return ogg;

	return mp3;
}

// Build dynamic music path:
// - Death track: "music/<base>.{mp3,ogg}"
// - Level track: "music/<dir>/<base>.{mp3,ogg}"
template <typename ExistsFn>
inline std::string BuildDynamicMusicPath( std::string_view dirName,
                                          std::string_view fileNameBase,
                                          bool isDeath,
                                          ExistsFn &&exists )
{
	std::string stem = "music/";
	if ( !isDeath ) {
		stem.append( dirName );
		stem.push_back( '/' );
	}
	stem.append( fileNameBase );
	return ResolveMusicPath( stem, exists );
}

} // namespace df3::audio
