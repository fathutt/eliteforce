/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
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

// Emplaced Weapon

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// THIS ONE IS ACADEMY'S TEXT, NOT A RECONCILIATION, and that needs justifying
// because Academy's copy is the longer of the two. It carries three things
// Outcast's did not: a TIE fighter shot, the E-Web variants of the emplaced
// effects, and FX_EmplacedHitPlayer. All three are gated on state that Outcast
// cannot produce, so compiled into Outcast this file plays exactly the effects
// the old one played - emplaced/shot, emplaced/shotNPC, emplaced/wall_impact,
// turret/shot - and nothing else. Measured, one gate at a time:
//
//   cent->currentState.weapon == WP_TIE_FIGHTER. The cent here is the MISSILE -
//   this is the projectile's think function, registered as "emplaced_func" in
//   the weapon table - and Outcast's WP_EmplacedFire writes s.weapon =
//   WP_EMPLACED_GUN onto every missile it makes. WP_TIE_FIGHTER exists in
//   Outcast's weapon enum and is reachable as a FIRING entity's weapon, but it
//   is assigned to no missile anywhere in src/game/jo. Academy assigns it to one
//   (g_turret.cpp) and to two bolts (g_breakable.cpp); Outcast to none.
//
//   cent->gent->alt_fire. Again the missile. Outcast's CreateMissile takes
//   altFire as a defaulted parameter and WP_EmplacedFire passes no argument, so
//   an emplaced missile's alt_fire is qfalse, always. Academy sets it in its own
//   WP_EmplacedFire, when the gun's use function is useF_eweb_use.
//
//   BEWARE THE OTHER alt_fire, which is the trap this nearly fell into. The GUN
//   entity's alt_fire means something else entirely in both games: it stores
//   whether the player's saber was lit when he mounted, so it can be restored
//   when he gets off (Outcast g_weapon.cpp, Academy g_emplaced.cpp). The gun is
//   cent->gent->owner, not cent->gent. Reading the field one link too early
//   would have made every shot an E-Web shot for any player who mounted with a
//   saber drawn - and Outcast has no eweb effects, so it would have been a
//   missing effect on every shot, which no lane checks.
//
// FX_EmplacedHitPlayer is new to Outcast in the sense that it now links, but it
// has no Outcast caller that can reach an E-Web, and with eweb qfalse it plays
// emplaced/wall_impact, which is what Outcast's CG_MissileHitPlayer played for
// this case before.
//
// The include is written with its directory because that is what makes one file
// serve two trees: ${JADir} and ${JODir} each come first on their own build's
// include path, so "cgame/cg_local.h" resolves into whichever game is being
// compiled. An unqualified "cg_local.h" would look beside THIS file, where
// there is none.
#include "cgame/cg_local.h"

#include "cgame/cg_media.h"
#include "cgame/FxScheduler.h"

/*
---------------------------
FX_EmplacedProjectileThink
---------------------------
*/

void FX_EmplacedProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon )
{
	vec3_t forward;

	if ( VectorNormalize2( cent->gent->s.pos.trDelta, forward ) == 0.0f )
	{
		if ( VectorNormalize2( cent->currentState.pos.trDelta, forward ) == 0.0f )
		{
			forward[2] = 1.0f;
		}
	}

	// hack the scale of the forward vector if we were just fired or bounced...this will shorten up the tail for a split second so tails don't clip so harshly
	int64_t dif = cg.time - cent->gent->s.pos.trTime;

	if ( dif < DF3_MsToUs( 75 ) )
	{
		if ( dif < 0 )
		{
			dif = 0;
		}

		float scale = DF3_UsRatio( dif, DF3_MsToUs( 75 ) ) * 0.95f + 0.05f;

		VectorScale( forward, scale, forward );
	}

	// If tie-fighter missle use green shot.
	if ( cent->currentState.weapon == WP_TIE_FIGHTER )
	{
		theFxScheduler.PlayEffect( "ships/imp_blastershot", cent->lerpOrigin, forward );
	}
	else
	{
		if ( cent->gent && cent->gent->owner && cent->gent->owner->activator && cent->gent->owner->activator->s.number > 0 )
		{
			// NPC's do short shot
			if ( cent->gent->alt_fire )
			{
				theFxScheduler.PlayEffect( "eweb/shotnpc", cent->lerpOrigin, forward );
			}
			else
			{
				theFxScheduler.PlayEffect( "emplaced/shotnpc", cent->lerpOrigin, forward );
			}
		}
		else
		{
			// players do long shot
			if ( cent->gent && cent->gent->alt_fire )
			{
				theFxScheduler.PlayEffect( "eweb/shotnpc", cent->lerpOrigin, forward );
			}
			else
			{
				theFxScheduler.PlayEffect( "emplaced/shot", cent->lerpOrigin, forward );
			}
		}
	}
}

/*
---------------------------
FX_EmplacedHitWall
---------------------------
*/

void FX_EmplacedHitWall( vec3_t origin, vec3_t normal, qboolean eweb )
{
	if ( eweb )
	{
		theFxScheduler.PlayEffect( "eweb/wall_impact", origin, normal );
	}
	else
	{
		theFxScheduler.PlayEffect( "emplaced/wall_impact", origin, normal );
	}
}

/*
---------------------------
FX_EmplacedHitPlayer
---------------------------
*/

void FX_EmplacedHitPlayer( vec3_t origin, vec3_t normal, qboolean eweb )
{
	if ( eweb )
	{
		theFxScheduler.PlayEffect( "eweb/flesh_impact", origin, normal );
	}
	else
	{
		theFxScheduler.PlayEffect( "emplaced/wall_impact", origin, normal );
	}
}
/*
---------------------------
FX_TurretProjectileThink
---------------------------
*/

void FX_TurretProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon )
{
	vec3_t forward;

	if ( VectorNormalize2( cent->gent->s.pos.trDelta, forward ) == 0.0f )
	{
		if ( VectorNormalize2( cent->currentState.pos.trDelta, forward ) == 0.0f )
		{
			forward[2] = 1.0f;
		}
	}

	// hack the scale of the forward vector if we were just fired or bounced...this will shorten up the tail for a split second so tails don't clip so harshly
	int64_t dif = cg.time - cent->gent->s.pos.trTime;

	if ( dif < DF3_MsToUs( 75 ) )
	{
		if ( dif < 0 )
		{
			dif = 0;
		}

		float scale = DF3_UsRatio( dif, DF3_MsToUs( 75 ) ) * 0.95f + 0.05f;

		VectorScale( forward, scale, forward );
	}

	theFxScheduler.PlayEffect( "turret/shot", cent->lerpOrigin, forward );
}
