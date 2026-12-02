/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Per-game cgame asset registrations for Jedi Outcast (ARC-03).
// Included after cg_media.h and FxScheduler.h so Outcast precaches its own
// retail effects, sounds and shaders without missing-asset noise for
// Academy-only .efx files.

#pragma once

static inline void CG_RegisterGameHealSounds( void )
{
	for ( int i = 1; i < 5; i++ )
	{
		cgi_S_RegisterSound( va( "sound/weapons/force/heal%d.mp3", i ) );
	}
}

static inline void CG_RegisterGameSaberExtras( void )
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
}

static inline void CG_RegisterGameEmplacedExtras( void )
{
}

static inline void CG_RegisterGameMeleeExtras( void )
{
}

static inline void CG_RegisterGameSounds( void )
{
	char name[MAX_QPATH];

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
}

static inline void CG_RegisterGameEffects( void )
{
}

static inline void CG_RegisterGameGraphics( void )
{
}
