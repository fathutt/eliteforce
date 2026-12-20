/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Non-lethal Academy hub sparring arena (JA hub: Jedi trainer duel & remotes).

#pragma once

#include "sim/g_local.h"

void     G_Sparring_Reset( void );
qboolean G_Sparring_IsActive( void );
qboolean G_Sparring_IsOpponent( const gentity_t *ent );
qboolean G_Sparring_ShouldBlockDismember( const gentity_t *targ );
qboolean G_Sparring_InterceptLethal( gentity_t *targ, int take );
void     G_Sparring_OnOpponentDefeated( gentity_t *ent );
void     G_Sparring_Stop( void );

void     SP_target_sparring( gentity_t *self );
void     target_sparring_use( gentity_t *self, gentity_t *other, gentity_t *activator );
