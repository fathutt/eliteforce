/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

This file is part of DF3 Engine.

DF3 Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <https://www.gnu.org/licenses/>.
===========================================================================
*/

#pragma once

// Explicit per-level reset of module-scope globals and function-local statics
// (ARC-85). Called from InitGame() before any level assets or entities are
// loaded so a resident game library (sv_keepGameDll=1, or Linux glibc where
// STB_GNU_UNIQUE pins jagame against dlclose) starts every map from clean
// state without relying on OS library unloading.

void Game_ResetCommonLevelState( void );
void Game_ResetLevelState( void );
void CG_ResetLevelState( void );
