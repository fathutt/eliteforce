/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Per-game weapon/item asset registrations for Jedi Academy (ARC-03).
// Included after cg_media.h and FxScheduler.h so each game precaches only
// the retail effects, sounds and shaders that exist in its own data.

#pragma once

static inline void CG_RegisterGameHealSounds( void )
{
	for ( int i = 1; i < 5; i++ )
	{
		cgi_S_RegisterSound( va( "sound/weapons/force/heal%d_m.mp3", i ) );
		cgi_S_RegisterSound( va( "sound/weapons/force/heal%d_f.mp3", i ) );
	}
}

static inline void CG_RegisterGameSaberExtras( void )
{
	theFxScheduler.RegisterEffect( "sparks/blood_sparks2" );
	cgs.effects.forceDrain		= theFxScheduler.RegisterEffect( "mp/drain" );
	cgs.effects.forceDrainWide	= theFxScheduler.RegisterEffect( "mp/drainwide" );

	cgi_S_RegisterSound( "sound/movers/objects/saber_slam" );
	CG_RegisterGameHealSounds();

	//new Jedi Academy force sounds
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

	//force graphics
	cgs.media.playerShieldDamage	= cgi_R_RegisterShader( "gfx/misc/personalshield" );
	cgs.media.forceShell			= cgi_R_RegisterShader( "gfx/misc/forceprotect" );
	cgs.media.sightShell			= cgi_R_RegisterShader( "powerups/sightshell" );
	cgi_R_RegisterShader( "gfx/2d/jsense" );
	cgs.media.swordTrailShader		= cgi_R_RegisterShader( "gfx/effects/sabers/swordTrail" );
	cgs.media.drainShader			= cgi_R_RegisterShader( "gfx/misc/redLine" );

	theFxScheduler.RegisterEffect( "force/rage2" );
	theFxScheduler.RegisterEffect( "force/heal2" );
	theFxScheduler.RegisterEffect( "force/drain_hand" );

	//for grip slamming into walls
	theFxScheduler.RegisterEffect( "env/impact_dustonly" );
	cgi_S_RegisterSound( "sound/weapons/melee/punch1.mp3" );
	cgi_S_RegisterSound( "sound/weapons/melee/punch2.mp3" );
	cgi_S_RegisterSound( "sound/weapons/melee/punch3.mp3" );
	cgi_S_RegisterSound( "sound/weapons/melee/punch4.mp3" );

	//For kicks with saber staff...
	theFxScheduler.RegisterEffect( "melee/kick_impact" );

	//Kothos beam
	cgi_R_RegisterShader( "gfx/misc/dr1" );
}

static inline void CG_RegisterGameEmplacedExtras( void )
{
	//E-Web, too, can't tell here which one you wanted, so...
	theFxScheduler.RegisterEffect( "eweb/shot" );
	theFxScheduler.RegisterEffect( "eweb/shotnpc" );
	theFxScheduler.RegisterEffect( "eweb/wall_impact" );
	theFxScheduler.RegisterEffect( "eweb/flesh_impact" );
}

static inline void CG_RegisterGameMeleeExtras( void )
{
	theFxScheduler.RegisterEffect( "melee/punch_impact" );
	theFxScheduler.RegisterEffect( "melee/kick_impact" );
}
