/*
===========================================================================
Copyright (C) 2013 - 2018, OpenJK contributors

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

#include "core/q_shared.h"

// The sound device: the ring the mixer paints, and the last hop from it to the
// speakers - OpenAL Soft since SND-01's first step (al_sound.cpp). This was
// src/platform/sdl/sdl_sound.h while SDL3 carried the sound.

// initializes cycling through a DMA buffer and returns information on it
qboolean SNDDMA_Init(int sampleFrequencyInKHz);

// gets the current DMA position
int		SNDDMA_GetDMAPos(void);

// shutdown the DMA xfer.
void	SNDDMA_Shutdown(void);

void	SNDDMA_BeginPainting (void);

void	SNDDMA_Submit(void);

// pauses the device while the window has no focus, and resumes it
void	SNDDMA_Activate( qboolean activate );
