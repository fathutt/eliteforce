/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Runtime per-game cgame asset registrations for unified df3game (ARC-83).

#pragma once

#include "sim/game_defs.h"

static inline void CG_RegisterGameHealSounds( void )
{
	if ( G_IsOutcastGame() )
	{
		for ( int i = 1; i < 5; i++ )
		{
			cgi_S_RegisterSound( va( "sound/weapons/force/heal%d.mp3", i ) );
		}
		return;
	}
	for ( int i = 1; i < 5; i++ )
	{
		cgi_S_RegisterSound( va( "sound/weapons/force/heal%d_m.mp3", i ) );
		cgi_S_RegisterSound( va( "sound/weapons/force/heal%d_f.mp3", i ) );
	}
}

static inline void CG_RegisterGameSaberExtras( void )
{
	if ( G_IsOutcastGame() )
	{
		theFxScheduler.RegisterEffect( "blood_sparks" );
		theFxScheduler.RegisterEffect( "blaster/smoke_bolton" );
		cgs.effects.forceInvincibility = theFxScheduler.RegisterEffect( "force/invin" );

		cgi_S_RegisterSound( "sound/weapons/saber/saberon.wav" );
		cgi_S_RegisterSound( "sound/weapons/saber/enemy_saber_on.wav" );
		cgi_S_RegisterSound( "sound/weapons/saber/saberoff.wav" );
		cgi_S_RegisterSound( "sound/weapons/saber/enemy_saber_off.wav" );
		for ( int i = 1; i < 6; i++ )
		{
			cgi_S_RegisterSound( va( "sound/weapons/saber/saberhum%d.wav", i ) );
		}

		CG_RegisterGameHealSounds();

		// FRC-05: register sounds & overlays for Protect, Absorb, and Force Sight in Outcast.
		cgi_S_RegisterSound( "sound/weapons/force/absorb.mp3" );
		cgi_S_RegisterSound( "sound/weapons/force/absorbhit.mp3" );
		cgi_S_RegisterSound( "sound/weapons/force/absorbloop.mp3" );
		cgi_S_RegisterSound( "sound/weapons/force/protect.mp3" );
		cgi_S_RegisterSound( "sound/weapons/force/protecthit.mp3" );
		cgi_S_RegisterSound( "sound/weapons/force/protectloop.mp3" );
		cgi_S_RegisterSound( "sound/weapons/force/see.mp3" );
		cgi_S_RegisterSound( "sound/weapons/force/seeloop.mp3" );
		cgs.media.forceShell = cgi_R_RegisterShader( "powerups/forceshell" );
		cgs.media.sightShell = cgi_R_RegisterShader( "powerups/sightshell" );
		cgi_R_RegisterShader( "gfx/2d/jedisight" );
		return;
	}

	theFxScheduler.RegisterEffect( "sparks/blood_sparks2" );
	cgs.effects.forceDrain		= theFxScheduler.RegisterEffect( "mp/drain" );
	cgs.effects.forceDrainWide	= theFxScheduler.RegisterEffect( "mp/drainwide" );

	cgi_S_RegisterSound( "sound/movers/objects/saber_slam" );
	CG_RegisterGameHealSounds();

	cgi_S_RegisterSound( "sound/weapons/force/absorb.mp3" );
	cgi_S_RegisterSound( "sound/weapons/force/absorbhit.mp3" );
	cgi_S_RegisterSound( "sound/weapons/force/absorbloop.mp3" );
	cgi_S_RegisterSound( "sound/weapons/force/protect.mp3" );
	cgi_S_RegisterSound( "sound/weapons/force/protecthit.mp3" );
	cgi_S_RegisterSound( "sound/weapons/force/protectloop.mp3" );
	cgi_S_RegisterSound( "sound/weapons/force/rage.mp3" );
	cgi_S_RegisterSound( "sound/weapons/force/ragehit.mp3" );
	cgi_S_RegisterSound( "sound/weapons/force/rageloop.mp3" );
	cgi_S_RegisterSound( "sound/weapons/force/see.mp3" );
	cgi_S_RegisterSound( "sound/weapons/force/seeloop.mp3" );
	cgi_S_RegisterSound( "sound/weapons/force/drain.mp3" );
	cgi_S_RegisterSound( "sound/weapons/force/drained.mp3" );

	cgs.media.playerShieldDamage	= cgi_R_RegisterShader( "gfx/misc/personalshield" );
	cgs.media.forceShell			= cgi_R_RegisterShader( "gfx/misc/forceprotect" );
	cgs.media.sightShell			= cgi_R_RegisterShader( "powerups/sightshell" );
	cgi_R_RegisterShader( "gfx/2d/jsense" );
	cgs.media.swordTrailShader		= cgi_R_RegisterShader( "gfx/effects/sabers/swordTrail" );
	cgs.media.drainShader			= cgi_R_RegisterShader( "gfx/misc/redLine" );

	theFxScheduler.RegisterEffect( "force/rage2" );
	theFxScheduler.RegisterEffect( "force/heal2" );
	theFxScheduler.RegisterEffect( "force/drain_hand" );

	theFxScheduler.RegisterEffect( "env/impact_dustonly" );
	cgi_S_RegisterSound( "sound/weapons/melee/punch1.mp3" );
	cgi_S_RegisterSound( "sound/weapons/melee/punch2.mp3" );
	cgi_S_RegisterSound( "sound/weapons/melee/punch3.mp3" );
	cgi_S_RegisterSound( "sound/weapons/melee/punch4.mp3" );

	theFxScheduler.RegisterEffect( "melee/kick_impact" );
	cgi_R_RegisterShader( "gfx/misc/dr1" );
}

static inline void CG_RegisterGameEmplacedExtras( void )
{
	if ( G_IsOutcastGame() )
	{
		return;
	}
	theFxScheduler.RegisterEffect( "eweb/shot" );
	theFxScheduler.RegisterEffect( "eweb/shotnpc" );
	theFxScheduler.RegisterEffect( "eweb/wall_impact" );
	theFxScheduler.RegisterEffect( "eweb/flesh_impact" );
}

static inline void CG_RegisterGameMeleeExtras( void )
{
	if ( G_IsOutcastGame() )
	{
		return;
	}
	theFxScheduler.RegisterEffect( "melee/punch_impact" );
	theFxScheduler.RegisterEffect( "melee/kick_impact" );
}

static inline void CG_RegisterGameSounds( void )
{
	char name[MAX_QPATH];

	if ( G_IsOutcastGame() )
	{
		for ( int i = 0; i < 4; i++ )
		{
			Com_sprintf( name, sizeof(name), "sound/player/footsteps/stone_step%i.wav", i+1 );
			cgs.media.footsteps[FOOTSTEP_NORMAL][i] = cgi_S_RegisterSound( name );

			Com_sprintf( name, sizeof(name), "sound/player/footsteps/metal_step%i.wav", i+1 );
			cgs.media.footsteps[FOOTSTEP_METAL][i] = cgi_S_RegisterSound( name );

			Com_sprintf( name, sizeof(name), "sound/player/footsteps/water_run%i.wav", i+1 );
			cgs.media.footsteps[FOOTSTEP_SPLASH][i] = cgi_S_RegisterSound( name );

			Com_sprintf( name, sizeof(name), "sound/player/footsteps/water_walk%i.wav", i+1 );
			cgs.media.footsteps[FOOTSTEP_WADE][i] = cgi_S_RegisterSound( name );

			Com_sprintf( name, sizeof(name), "sound/player/footsteps/water_wade_0%i.wav", i+1 );
			cgs.media.footsteps[FOOTSTEP_SWIM][i] = cgi_S_RegisterSound( name );

			Com_sprintf( name, sizeof(name), "sound/player/footsteps/boot%i.wav", i+1 );
			cgi_S_RegisterSound( name );
		}
		return;
	}

	theFxScheduler.RegisterEffect( "env/slide_dust" );
	cgs.media.noforceSound = cgi_S_RegisterSound( "sound/weapons/force/noforce" );

	if ( (gi.totalMapContents() & CONTENTS_LAVA) )
	{
		cgs.media.lavaInSound  = cgi_S_RegisterSound( "sound/player/inlava.wav" );
		cgs.media.lavaOutSound = cgi_S_RegisterSound( "sound/player/watr_out.wav" );
		cgs.media.lavaUnSound  = cgi_S_RegisterSound( "sound/player/muckexit.wav" );
	}

	for ( int i = 0; i < 4; i++ )
	{
		Com_sprintf( name, sizeof(name), "sound/player/footsteps/stone_step%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_STONEWALK][i] = cgi_S_RegisterSound( name );
		Com_sprintf( name, sizeof(name), "sound/player/footsteps/stone_run%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_STONERUN][i] = cgi_S_RegisterSound( name );

		Com_sprintf( name, sizeof(name), "sound/player/footsteps/metal_step%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_METALWALK][i] = cgi_S_RegisterSound( name );
		Com_sprintf( name, sizeof(name), "sound/player/footsteps/metal_run%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_METALRUN][i] = cgi_S_RegisterSound( name );

		Com_sprintf( name, sizeof(name), "sound/player/footsteps/pipe_step%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_PIPEWALK][i] = cgi_S_RegisterSound( name );
		Com_sprintf( name, sizeof(name), "sound/player/footsteps/pipe_run%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_PIPERUN][i] = cgi_S_RegisterSound( name );

		Com_sprintf( name, sizeof(name), "sound/player/footsteps/water_run%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_SPLASH][i] = cgi_S_RegisterSound( name );

		Com_sprintf( name, sizeof(name), "sound/player/footsteps/water_walk%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_WADE][i] = cgi_S_RegisterSound( name );

		Com_sprintf( name, sizeof(name), "sound/player/footsteps/water_wade_0%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_SWIM][i] = cgi_S_RegisterSound( name );

		Com_sprintf( name, sizeof(name), "sound/player/footsteps/snow_step%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_SNOWWALK][i] = cgi_S_RegisterSound( name );
		Com_sprintf( name, sizeof(name), "sound/player/footsteps/snow_run%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_SNOWRUN][i] = cgi_S_RegisterSound( name );

		Com_sprintf( name, sizeof(name), "sound/player/footsteps/sand_walk%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_SANDWALK][i] = cgi_S_RegisterSound( name );
		Com_sprintf( name, sizeof(name), "sound/player/footsteps/sand_run%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_SANDRUN][i] = cgi_S_RegisterSound( name );

		Com_sprintf( name, sizeof(name), "sound/player/footsteps/grass_step%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_GRASSWALK][i] = cgi_S_RegisterSound( name );
		Com_sprintf( name, sizeof(name), "sound/player/footsteps/grass_run%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_GRASSRUN][i] = cgi_S_RegisterSound( name );

		Com_sprintf( name, sizeof(name), "sound/player/footsteps/dirt_step%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_DIRTWALK][i] = cgi_S_RegisterSound( name );
		Com_sprintf( name, sizeof(name), "sound/player/footsteps/dirt_run%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_DIRTRUN][i] = cgi_S_RegisterSound( name );

		Com_sprintf( name, sizeof(name), "sound/player/footsteps/mud_walk%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_MUDWALK][i] = cgi_S_RegisterSound( name );
		Com_sprintf( name, sizeof(name), "sound/player/footsteps/mud_run%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_MUDRUN][i] = cgi_S_RegisterSound( name );

		Com_sprintf( name, sizeof(name), "sound/player/footsteps/gravel_walk%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_GRAVELWALK][i] = cgi_S_RegisterSound( name );
		Com_sprintf( name, sizeof(name), "sound/player/footsteps/gravel_run%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_GRAVELRUN][i] = cgi_S_RegisterSound( name );

		Com_sprintf( name, sizeof(name), "sound/player/footsteps/rug_step%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_RUGWALK][i] = cgi_S_RegisterSound( name );
		Com_sprintf( name, sizeof(name), "sound/player/footsteps/rug_run%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_RUGRUN][i] = cgi_S_RegisterSound( name );

		Com_sprintf( name, sizeof(name), "sound/player/footsteps/wood_walk%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_WOODWALK][i] = cgi_S_RegisterSound( name );
		Com_sprintf( name, sizeof(name), "sound/player/footsteps/wood_run%i.wav", i+1 );
		cgs.media.footsteps[FOOTSTEP_WOODRUN][i] = cgi_S_RegisterSound( name );
	}
}

static inline void CG_RegisterGameEffects( void )
{
	if ( G_IsOutcastGame() )
	{
		return;
	}
	cgs.effects.footstepMud = theFxScheduler.RegisterEffect( "materials/mud" );
	cgs.effects.footstepSand = theFxScheduler.RegisterEffect( "materials/sand" );
	cgs.effects.footstepSnow = theFxScheduler.RegisterEffect( "materials/snow" );
	cgs.effects.footstepGravel = theFxScheduler.RegisterEffect( "materials/gravel" );
	cgs.effects.landingMud = theFxScheduler.RegisterEffect( "materials/mud_large" );
	cgs.effects.landingSand = theFxScheduler.RegisterEffect( "materials/sand_large" );
	cgs.effects.landingDirt = theFxScheduler.RegisterEffect( "materials/dirt_large" );
	cgs.effects.landingSnow = theFxScheduler.RegisterEffect( "materials/snow_large" );
	cgs.effects.landingGravel = theFxScheduler.RegisterEffect( "materials/gravel_large" );
	if ( (gi.totalMapContents() & CONTENTS_WATER) )
	{
		theFxScheduler.RegisterEffect( "env/water_impact" );
		theFxScheduler.RegisterEffect( "misc/waterbreath" );
	}
	if ( (gi.totalMapContents() & CONTENTS_LAVA) )
	{
		theFxScheduler.RegisterEffect( "env/lava_splash" );
	}
	if ( (gi.totalMapContents() & CONTENTS_SLIME) )
	{
		theFxScheduler.RegisterEffect( "env/acid_splash" );
	}
	theFxScheduler.RegisterEffect( "misc/breath" );
}

static inline void CG_RegisterGameGraphics( void )
{
	if ( G_IsOutcastGame() )
	{
		return;
	}
	cgs.media.dataPadFrame	= cgi_R_RegisterShaderNoMip( "gfx/menus/datapad" );
	cgs.media.useableHint	= cgi_R_RegisterShader( "gfx/hud/useableHint" );
	cgs.media.fsrMarkShader	= cgi_R_RegisterShader( "footstep_r" );
	cgs.media.fslMarkShader	= cgi_R_RegisterShader( "footstep_l" );
	cgs.media.fshrMarkShader = cgi_R_RegisterShader( "footstep_heavy_r" );
	cgs.media.fshlMarkShader = cgi_R_RegisterShader( "footstep_heavy_l" );
}
