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

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// ACADEMY'S TEXT, by the owner's decision of 15 September. Two things come with
// it that Outcast's copy did not have, and both were measured before they were
// taken:
//
//   WP_FireTurboLaserMissile. Shared w_local.h has DECLARED it for both games
//   since ARC-56; only Academy defined it, so in Outcast the declaration stood
//   with no body behind it. It now links in both. Every name it uses resolves in
//   both games - WP_TIE_FIGHTER and ATST_MAIN_VEL from shared weapons.h,
//   MOD_EMPLACED from each game's own bg_public.h, CreateMissile, DAMAGE_DEATH_
//   KNOCKBACK and thinkF_G_FreeEntity from both - and Outcast calls it from
//   nowhere: its one caller is Academy's g_turret.cpp. Outcast gains a function
//   nothing reaches, which is a linker fact, not a behaviour.
//
//   The missile-owner switch in WP_EmplacedFire, and the E-Web alt_fire flag.
//   The owner's decision covers exactly this. In Outcast the mounted player is
//   the only reachable firer, and mounting sets EF_LOCKED_TO_WEAPON
//   (src/game/jo/game/g_weapon.cpp), so the else branch runs and the missile's
//   owner is ent->owner - the old line, unchanged. The two other Outcast call
//   sites, WP_TIE_FIGHTER and WP_RAPID_FIRE_CONC, are dispatch cases that no
//   code in src/game/jo can reach: neither weapon is assigned anywhere in the game
//   library. They are assignable from DATA - g_weaponLoad.cpp parses both names
//   out of ext_data/weapons.dat and Q3_Interface.cpp exposes both to ICARUS - so
//   "unreachable" here means unreachable by code, not by a script.
//
//   The alt_fire flag is set only when the gun's use function is useF_eweb_use.
//   That enumerator is in Outcast's g_functions.h, and no Outcast entity is ever
//   given it: the E-Web is Academy's. Dead in Outcast, which is what shared
//   FX_Emplaced.cpp already relies on.
//
// Outcast's precompiled-header include, g_headers.h, is gone; Academy has no
// equivalent of it.
#include "sim/g_local.h"
#include "sim/b_local.h"
#include "sim/g_functions.h"
#include "sim/wp_saber.h"
#include "sim/w_local.h"

//---------------------------------------------------------
void WP_FireTurboLaserMissile( gentity_t *ent, vec3_t start, vec3_t dir )
//---------------------------------------------------------
{
	int velocity	= ent->mass; //FIXME: externalize
	gentity_t *missile;

	missile = CreateMissile( start, dir, velocity, 10000, ent, qfalse );

	//use a custom shot effect
	//missile->s.otherEntityNum2 = G_EffectIndex( "turret/turb_shot" );
	//use a custom impact effect
	//missile->s.emplacedOwner = G_EffectIndex( "turret/turb_impact" );

	missile->classname = "turbo_proj";
	missile->s.weapon = WP_TIE_FIGHTER;

	missile->damage = ent->damage;		//FIXME: externalize
	missile->splashDamage = ent->splashDamage;	//FIXME: externalize
	missile->splashRadius = ent->splashRadius;	//FIXME: externalize
	missile->dflags = DAMAGE_DEATH_KNOCKBACK;
	missile->methodOfDeath = MOD_EMPLACED; //MOD_TURBLAST; //count as a heavy weap
	missile->splashMethodOfDeath = MOD_EMPLACED; //MOD_TURBLAST;// ?SPLASH;
	missile->clipmask = MASK_SHOT;

	// we don't want it to bounce forever
	missile->bounceCount = 8;

	//set veh as cgame side owner for purpose of fx overrides
	//missile->s.owner = ent->s.number;

	//don't let them last forever
	missile->e_ThinkFunc = thinkF_G_FreeEntity;
	missile->nextthink = level.time + DF3_MsToUs( 10000 );//at 20000 speed, that should be more than enough
}

// Emplaced Gun
//---------------------------------------------------------
void WP_EmplacedFire( gentity_t *ent )
//---------------------------------------------------------
{
	float damage = weaponData[WP_EMPLACED_GUN].damage * ( ent->NPC ? 0.1f : 1.0f );
	float vel = EMPLACED_VEL * ( ent->NPC ? 0.4f : 1.0f );

	gentity_t	*missile = CreateMissile( muzzle, forwardVec, vel, 10000, ent );

	missile->classname = "emplaced_proj";
	missile->s.weapon = WP_EMPLACED_GUN;

	missile->damage = damage;
	missile->dflags = DAMAGE_DEATH_KNOCKBACK | DAMAGE_HEAVY_WEAP_CLASS;
	missile->methodOfDeath = MOD_EMPLACED;
	missile->clipmask = MASK_SHOT | CONTENTS_LIGHTSABER;

	// do some weird switchery on who the real owner is, we do this so the projectiles don't hit the gun object
	if ( ent && ent->client && !(ent->client->ps.eFlags&EF_LOCKED_TO_WEAPON) )
	{
		missile->owner = ent;
	}
	else
	{
		missile->owner = ent->owner;
	}

	if ( missile->owner->e_UseFunc == useF_eweb_use )
	{
		missile->alt_fire = qtrue;
	}

	VectorSet( missile->maxs, EMPLACED_SIZE, EMPLACED_SIZE, EMPLACED_SIZE );
	VectorScale( missile->maxs, -1, missile->mins );

	// alternate muzzles
	ent->fxID = !ent->fxID;
}