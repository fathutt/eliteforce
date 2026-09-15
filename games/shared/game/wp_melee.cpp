/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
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

//wp_melee.cpp

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// ARC-98. 27 disagreeing lines of 73 against 82, and one of them was audible,
// so it went to the owner and came back "yours too" on 15 September.
//
// THE PUNCH GETS BOTH. Outcast played a SOUND on a hit and no effect; Academy
// plays the EFFECT melee/punch_impact and has the sound commented out - and
// plays the effect on a wall hit too, which Outcast does not do at all.
// Checked on disk before asking: punch_impact.efx and punch1..4.mp3 are both in
// base/, so neither game has to go without. So: the effect, on a body and on a
// wall, AND the sound uncommented. Sound without effect is 2002; effect without
// sound reads like a line Raven meant to put back.
//
// NPCAI_HEAVY_MELEE comes across with it - four times damage, knockback
// restored and dismemberment, for Academy's Rancor and Wampa. Outcast has
// neither and sets the flag nowhere, so nothing there changes; the bit is
// defined in its b_public.h at Academy's number so that this file compiles
// once. Same decision as EF_HELD_BY_SAND_CREATURE at ARC-97.
//
// G2_NOCOLLIDE rather than Academy's cast, as everywhere else.

#include "game/b_local.h"
#include "game/g_local.h"
#include "game/wp_saber.h"
#include "game/w_local.h"
#include "game/g_functions.h"

//	Temp melee attack damage routine
//---------------------------------------------------------
void WP_Melee( gentity_t *ent )
//---------------------------------------------------------
{
	gentity_t	*tr_ent;
	trace_t		tr;
	vec3_t		mins, maxs, end;
	int			damage = ent->s.number ? (g_spskill->integer*2)+1 : 3;
	float		range = ent->s.number ? 64 : 32;

	VectorMA( muzzle, range, forwardVec, end );

	VectorSet( maxs, 6, 6, 6 );
	VectorScale( maxs, -1, mins );

	gi.trace ( &tr, muzzle, mins, maxs, end, ent->s.number, MASK_SHOT, G2_NOCOLLIDE, 0 );

	if ( tr.entityNum >= ENTITYNUM_WORLD )
	{
		if ( tr.entityNum == ENTITYNUM_WORLD )
		{
			G_PlayEffect( G_EffectIndex( "melee/punch_impact" ), tr.endpos, forwardVec );
		}
		return;
	}

	tr_ent = &g_entities[tr.entityNum];

	if ( ent->client && !PM_DroidMelee( ent->client->NPC_class ) )
	{
		if ( ent->s.number || ent->alt_fire )
		{
			damage *= Q_irand( 2, 3 );
		}
		else
		{
			damage *= Q_irand( 1, 2 );
		}
	}

	if ( tr_ent && tr_ent->takedamage )
	{
		int dflags = DAMAGE_NO_KNOCKBACK;

		G_PlayEffect( G_EffectIndex( "melee/punch_impact" ), tr.endpos, forwardVec );
		G_Sound( tr_ent, G_SoundIndex( va("sound/weapons/melee/punch%d", Q_irand(1, 4)) ) );

		if ( ent->NPC && (ent->NPC->aiFlags&NPCAI_HEAVY_MELEE) )
		{ //4x damage for heavy melee class
			damage *= 4;
			dflags &= ~DAMAGE_NO_KNOCKBACK;
			dflags |= DAMAGE_DISMEMBER;
		}

		G_Damage( tr_ent, ent, ent, forwardVec, tr.endpos, damage, dflags, MOD_MELEE );
	}
}
