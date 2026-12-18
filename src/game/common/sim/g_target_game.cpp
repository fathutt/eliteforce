/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.
===========================================================================
*/

// Unified target_level_change hooks for df3game (ARC-83).

#include "cgame/cg_local.h"
#include "sim/g_force_progression.h"
#include "cgame/cg_media.h"
#include "sim/g_local.h"
#include "sim/g_target.h"
#include "core/campaign.h"
#include "core/game_desc.h"
#include "sim/g_rpg.h"
#include "sim/game_defs.h"

void G_LevelChangeSpawn( gentity_t *self )
{
	if ( G_IsOutcastGame() )
	{
		(void)self;
		return;
	}
	char *s;
	if (G_SpawnString( "tier_storyinfo", "", &s ))
	{
		if (*s == '+')
		{
			self->noise_index = G_SoundIndex(va("sound/chars/tiervictory/%s.mp3",level.mapname) );
			self->count = gi.Cvar_VariableIntegerValue("tier_storyinfo")+1;
			G_SoundIndex(va("sound/chars/storyinfo/%d.mp3",self->count));
		}
		else
		{
			self->count = atoi(s);
			if( !(self->spawnflags & 2) )	//NO_STORYSOUND
			{
				self->noise_index = G_SoundIndex(va("sound/chars/storyinfo/%d.mp3",self->count) );
			}
		}

		if (G_SpawnString( "storyhead", "", &s ))
		{
			gi.cvar_set("storyhead", s);
		}
		else
		{
			gi.cvar_set("storyhead", level.mapname);
		}
	}
	if (G_SpawnString( "saber_menu", "", &s ))
	{
		gi.cvar_set("saber_menu", s);
	}

	if (G_SpawnString( "weapon_menu", "1", &s ))
	{
		gi.cvar_set("weapon_menu", s);
	}
	else
	{
		gi.cvar_set("weapon_menu", "0");
	}
}

static void G_AwardActForcePoints( const char *mapName )
{
	const df3ForceActAward_t award = DF3_ForceActForMap( mapName, G_IsOutcastGame() != qfalse );
	if ( !award.actId || award.points <= 0 )
	{
		return;
	}
	char awarded[2048];
	gi.Cvar_VariableStringBuffer( "ui_force_acts", awarded, sizeof( awarded ) );
	char updated[2048];
	if ( !DF3_AppendForceAct( awarded, award.actId, updated, sizeof( updated ) ) )
	{
		return;
	}
	gi.cvar_set( "ui_force_acts", updated );
	const int curPts = gi.Cvar_VariableIntegerValue( "ui_force_points" );
	const int nextPts = ( curPts > 0 ? curPts : 0 ) + award.points;
	gi.cvar_set( "ui_force_points", va( "%i", nextPts ) );
	gi.Printf( "force: act '%s' completed (+%i Force point%s, %i available)\n",
		award.actId, award.points, award.points == 1 ? "" : "s", nextPts );
	G_RpgOnActCompleted( award.actId );
}

void G_LevelChangeInfo( gentity_t *self )
{
	// UI-55: award act-end Force points in both JO and JA (deduped by act ID).
	G_AwardActForcePoints( level.mapname );

	if ( G_IsOutcastGame() )
	{
		if (self->spawnflags&2)	//HIDEINFO
		{
			gi.cvar_set("cg_missionstatusscreen", "0");
		}
		else
		{
			gi.cvar_set("cg_missionstatusscreen", "1");
		}
		return;
	}

	const df3GameDesc_t *gd = gi.GameDesc ? gi.GameDesc() : nullptr;
	const bool linearCampaign = ( gd && DF3_CampaignIsLinear( &gd->campaign ) );

	if ( linearCampaign && level.mapname[0] )
	{
		// AMG-11: record every completed map (deduped) so repeat hub visits
		// (e.g. Academy returns across acts) advance along the right act step.
		char s[2048];
		gi.Cvar_VariableStringBuffer( "tiers_complete", s, sizeof( s ) );
		if ( !DF3_TierDone( s, level.mapname ) )
		{
			if ( *s )
			{
				gi.cvar_set( "tiers_complete", va( "%s %s", s, level.mapname ) );
			}
			else
			{
				gi.cvar_set( "tiers_complete", level.mapname );
			}
		}
	}

	if (self->count>=0)
	{
		gi.cvar_set("tier_storyinfo", va("%i",self->count));
		if ( !linearCampaign && level.mapname[0] == 't' && level.mapname[2] == '_'
			&& ( level.mapname[1] == '1' || level.mapname[1] == '2' || level.mapname[1] == '3' )
			)
		{
			char s[2048];
			gi.Cvar_VariableStringBuffer("tiers_complete", s, sizeof(s));
			if (*s)
			{
				gi.cvar_set("tiers_complete", va("%s %s", s, level.mapname));
			}
			else
			{
				gi.cvar_set("tiers_complete", level.mapname);
			}
		}
		if ( !linearCampaign && self->noise_index )
		{
			cgi_S_StopSounds();
			cgi_S_StartSound( nullptr, 0, CHAN_VOICE, cgs.sound_precache[ self->noise_index ] );
		}
	}

	set_mission_stats_cvars();
}
