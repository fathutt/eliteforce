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

// Bowcaster Weapon

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. Academy and Outcast held byte-identical versions of
// it - every function, not merely most of them - so keeping two was keeping a
// second chance to fix one and forget the other. See claude/DF3-ARC03-Rule.md.
//
// The include below is written with its directory because that is what makes
// one file serve two trees: ${JADir} and ${JODir} each come first on their own
// build's include path, so "cgame/cg_local.h" resolves into whichever game is
// being compiled. An unqualified "cg_local.h" would look beside THIS file,
// where there is none.
#include "cgame/cg_local.h"

#include "cgame/cg_media.h"
#include "cgame/FxScheduler.h"

/*
---------------------------
FX_BowcasterProjectileThink
---------------------------
*/

void FX_BowcasterProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon )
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

	theFxScheduler.PlayEffect( cgs.effects.bowcasterShotEffect, cent->lerpOrigin, forward );
}

/*
---------------------------
FX_BowcasterHitWall
---------------------------
*/

void FX_BowcasterHitWall( vec3_t origin, vec3_t normal )
{
	theFxScheduler.PlayEffect( cgs.effects.bowcasterImpactEffect, origin, normal );
}

/*
---------------------------
FX_BowcasterHitPlayer
---------------------------
*/

void FX_BowcasterHitPlayer( vec3_t origin, vec3_t normal, qboolean humanoid )
{
	theFxScheduler.PlayEffect( cgs.effects.bowcasterImpactEffect, origin, normal );
}
