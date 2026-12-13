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

// Disruptor Weapon

// Shared cgame: this file is compiled into BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// Outcast's copy is the base and three things came across it. The precompiled
// -header include is gone - Academy reached this file through cg_headers.h,
// which Outcast has no equivalent of, the same shape as g_headers.h on the game
// side. FX_AddLine now carries Academy's two extra parameters, clientID and
// impactFX_id, which Outcast's overload was given in the commit before this
// one; every call here passes -1 and 0, which is what the old signature meant.
// And the banner over FX_DisruptorAltMiss said FX_DisruptorAltShot - a typo
// Academy had already fixed, not a rename: both functions exist and are called
// in both games.
//
// FX_KothosBeam is Academy's alone - the Kothos twins' beam, which Outcast has
// no level for. Outcast gets a function nothing calls, which costs one symbol
// and no instructions on any path, and is the same trade as the two extern
// lines in teams.h.
#include "cgame/cg_local.h"
#include "cgame/cg_media.h"
#include "cgame/FxScheduler.h"


/*
---------------------------
FX_DisruptorMainShot
---------------------------
*/
static vec3_t WHITE	={1.0f,1.0f,1.0f};

void FX_DisruptorMainShot( vec3_t start, vec3_t end )
{
	FX_AddLine( -1, start, end, 0.1f, 4.0f, 0.0f,
							1.0f, 0.0f, 0.0f,
							WHITE, WHITE, 0.0f,
							DF3_MsToUs( 120 ), cgi_R_RegisterShader( "gfx/effects/redLine" ),
							0, FX_SIZE_LINEAR | FX_ALPHA_LINEAR );
}


/*
---------------------------
FX_DisruptorAltShot
---------------------------
*/
void FX_DisruptorAltShot( vec3_t start, vec3_t end, qboolean fullCharge )
{
	FX_AddLine( -1, start, end, 0.1f, 10.0f, 0.0f,
							1.0f, 0.0f, 0.0f,
							WHITE, WHITE, 0.0f,
							DF3_MsToUs( 175 ), cgi_R_RegisterShader( "gfx/effects/redLine" ),
							0, FX_SIZE_LINEAR | FX_ALPHA_LINEAR );

	if ( fullCharge )
	{
		vec3_t	YELLER={0.8f,0.7f,0.0f};

		// add some beef
		FX_AddLine( -1, start, end, 0.1f, 7.0f, 0.0f,
							1.0f, 0.0f, 0.0f,
							YELLER, YELLER, 0.0f,
							DF3_MsToUs( 150 ), cgi_R_RegisterShader( "gfx/misc/whiteline2" ),
							0, FX_SIZE_LINEAR | FX_ALPHA_LINEAR );
	}
}


/*
---------------------------
FX_DisruptorAltMiss
---------------------------
*/

void FX_DisruptorAltMiss( vec3_t origin, vec3_t normal )
{
	vec3_t pos, c1, c2;

	VectorMA( origin, 4.0f, normal, c1 );
	VectorCopy( c1, c2 );
	c1[2] += 4;
	c2[2] += 12;

	VectorAdd( origin, normal, pos );
	pos[2] += 28;

	FX_AddBezier( origin, pos, c1, vec3_origin, c2, vec3_origin, 6.0f, 6.0f, 0.0f, 0.0f, 0.2f, 0.5f, WHITE, WHITE, 0.0f, DF3_MsToUs( 4000 ), cgi_R_RegisterShader( "gfx/effects/smokeTrail" ), FX_ALPHA_WAVE );

	theFxScheduler.PlayEffect( "disruptor/alt_miss", origin, normal );
}

/*
---------------------------
FX_KothosBeam
---------------------------
*/
// Academy's alone: the beam the Kothos twins draw between their hands and their
// target, played from cg_event.cpp on EV_KOTHOS_BEAM. Outcast has no such event
// and no such level, so here it is a function nothing calls - one symbol, no
// instructions on any path. Sharing the file is worth that.
void FX_KothosBeam( vec3_t start, vec3_t end )
{
	FX_AddLine( -1, start, end, 0.1f, 10.0f, 0.0f,
							1.0f, 0.0f, 0.0f,
							WHITE, WHITE, 0.0f,
							DF3_MsToUs( 175 ), cgi_R_RegisterShader( "gfx/misc/dr1" ),
							0, FX_SIZE_LINEAR | FX_ALPHA_LINEAR );

	vec3_t	YELLER={0.8f,0.7f,0.0f};

	// add some beef
	FX_AddLine( -1, start, end, 0.1f, 7.0f, 0.0f,
						1.0f, 0.0f, 0.0f,
						YELLER, YELLER, 0.0f,
						DF3_MsToUs( 150 ), cgi_R_RegisterShader( "gfx/misc/whiteline2" ),
						0, FX_SIZE_LINEAR | FX_ALPHA_LINEAR );
}
