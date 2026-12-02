/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Per-game weapon/item asset registrations for Jedi Outcast (ARC-03).
// Included after cg_media.h and FxScheduler.h so Outcast precaches its own
// retail effects and sounds without triggering missing-asset noise for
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
