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

// Blaster Weapon

// Shared cgame: this file is compiled into BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// Academy's precompiled-header include, cg_headers.h, is gone; Outcast has no
// equivalent of it, and it is the mirror image of the g_headers.h line that
// kept so many of the game-library files apart.
//
// Two real disagreements, both taken from Academy by the owner's decision of
// 14 September:
//
//   the shot direction. Academy reads it from the entity's angles when
//   EF_USE_ANGLEDELTA is set and falls back to the velocity otherwise; Outcast
//   only ever had the velocity.
//
//   the burn mark on whoever was hit. Academy paints a scorch onto the ghoul2
//   skin, which is why FX_BlasterWeaponHitPlayer takes the entity as its first
//   argument here and did not in Outcast. Outcast had no cgame half for that
//   at all, so CG_AddGhoul2Mark, the cg_g2Marks cvar and the bdecal_burnmark1
//   handle were carried over with it - see cg_players.cpp. The engine half was
//   already shared: SSkinGoreData lives in q_shared.h and G2API_AddSkinGore is
//   exported to both games.
//
// Academy's own comment on the mark call, "temporary? just testing out the
// damage skin stuff -rww", is left exactly where it was rather than tidied
// away. It is twenty years old and it is still the best description of what
// that code is.
#include "cgame/cg_local.h"
#include "cgame/cg_media.h"
#include "cgame/FxScheduler.h"

/*
-------------------------
FX_BlasterProjectileThink
-------------------------
*/

void FX_BlasterProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon )
{
	vec3_t forward;

 	if (cent->currentState.eFlags & EF_USE_ANGLEDELTA)
	{
		AngleVectors(cent->currentState.angles, forward, nullptr, nullptr);
	}
	else
	{
		if ( VectorNormalize2( cent->gent->s.pos.trDelta, forward ) == 0.0f )
		{
			if ( VectorNormalize2( cent->currentState.pos.trDelta, forward ) == 0.0f )
			{
				forward[2] = 1.0f;
			}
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

	if ( cent->gent && cent->gent->owner && cent->gent->owner->s.number > 0 )
	{
		theFxScheduler.PlayEffect( "blaster/npcshot", cent->lerpOrigin, forward );
	}
	else
	{
		theFxScheduler.PlayEffect( cgs.effects.blasterShotEffect, cent->lerpOrigin, forward );
	}
}

/*
-------------------------
FX_BlasterAltFireThink
-------------------------
*/
void FX_BlasterAltFireThink( centity_t *cent, const struct weaponInfo_s *weapon )
{
	FX_BlasterProjectileThink( cent, weapon );
}

/*
-------------------------
FX_BlasterWeaponHitWall
-------------------------
*/
void FX_BlasterWeaponHitWall( vec3_t origin, vec3_t normal )
{
	theFxScheduler.PlayEffect( cgs.effects.blasterWallImpactEffect, origin, normal );
}

/*
-------------------------
FX_BlasterWeaponHitPlayer
-------------------------
*/
void FX_BlasterWeaponHitPlayer( gentity_t *hit, vec3_t origin, vec3_t normal, qboolean humanoid )
{
	//temporary? just testing out the damage skin stuff -rww
	if ( hit && hit->client && hit->ghoul2.size() )
	{
		CG_AddGhoul2Mark(cgs.media.bdecal_burnmark1, flrand(3.5, 4.0), origin, normal, hit->s.number,
			hit->client->ps.origin, hit->client->renderInfo.legsYaw, hit->ghoul2, hit->s.modelScale, DF3_MsToUs( Q_irand(10000, 13000) ));
	}

	theFxScheduler.PlayEffect( cgs.effects.blasterFleshImpactEffect, origin, normal );
}
