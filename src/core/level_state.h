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

#include <array>
#include <string>

#include "q_shared.h"

// Typed server->client level state (ARC-93).
// Replaces Quake 3 flat CS_* configstrings and fixed-size MAX_GAMESTATE_CHARS.

struct df3LevelState_t {
	std::string serverInfo;
	std::string systemInfo;
	std::string music;
	std::string message;
	std::string items;
	std::string ambientSet;
	std::string skyboxOrg;
	std::string dynamicMusicState;

	std::array<std::string, MAX_MODELS>           models;
	std::array<std::string, MAX_SOUNDS>           sounds;
	std::array<std::string, MAX_CLIENTS>          players;
	std::array<std::string, MAX_LIGHT_STYLES * 3> lightStyles;
	std::array<std::string, MAX_SUB_BSP>          bspModels;
	std::array<std::string, MAX_FX>               effects;
	std::array<std::string, MAX_CHARSKINS>        charSkins;
	std::array<std::string, MAX_WORLD_FX>         worldFx;

	void Clear( void );
	const std::string &Get( df3StateSlot slot, int index = 0 ) const;
	// Returns true when the value actually changed.
	bool Set( df3StateSlot slot, int index, const char *val );
};
