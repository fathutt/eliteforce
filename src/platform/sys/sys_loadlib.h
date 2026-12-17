/*
===========================================================================
Copyright (C) 2005 - 2015, ioquake3 contributors
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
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

#include <SDL3/SDL.h>
#include <SDL3/SDL_loadso.h>
#define Sys_LoadLibrary(f) (void *)SDL_LoadObject(f)
#define Sys_UnloadLibrary(h) SDL_UnloadObject((SDL_SharedObject *)(h))
#define Sys_LoadFunction(h,fn) (void *)SDL_LoadFunction((SDL_SharedObject *)(h),fn)
#define Sys_LibraryError() SDL_GetError()

void * QDECL Sys_LoadDll(const char *name, qboolean useSystemLib);
