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

//g_target_ja.cpp - Academy's half of target_level_change. ARC-93.

#include "cgame/cg_local.h"
#include "../cgame/cg_media.h"	//access to cgs
#include "game/g_local.h"
#include "game/g_target.h"

// Academy hands the level's outcome to a menu, so everything it needs is read
// from the entity at spawn time and passed on as cvars.
void G_LevelChangeSpawn( gentity_t *self )
{
	char *s;
	if (G_SpawnString( "tier_storyinfo", "", &s ))
	{
		if (*s == '+')
		{
			self->noise_index = G_SoundIndex(va("sound/chars/tiervictory/%s.mp3",level.mapname) );
			self->count = gi.Cvar_VariableIntegerValue("tier_storyinfo")+1;
								G_SoundIndex(va("sound/chars/storyinfo/%d.mp3",self->count));	//cache for menu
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
		{	//[luke, kyle, or prot]
			gi.cvar_set("storyhead", s);	//pass this on to the menu
		}
		else
		{	//show head based on mapname
			gi.cvar_set("storyhead", level.mapname);	//pass this on to the menu
		}
	}
	if (G_SpawnString( "saber_menu", "", &s ))
	{
		gi.cvar_set("saber_menu", s);	//pass this on to the menu
	}

	if (G_SpawnString( "weapon_menu", "1", &s ))
	{
		gi.cvar_set("weapon_menu", s);	//pass this on to the menu
	}
	else
	{
		gi.cvar_set("weapon_menu", "0");	//pass this on to the menu
	}
}

void G_LevelChangeInfo( gentity_t *self )
{
	if (self->count>=0)
	{
		gi.cvar_set("tier_storyinfo", va("%i",self->count));
		if (level.mapname[0] == 't' && level.mapname[2] == '_'
			&& ( level.mapname[1] == '1' || level.mapname[1] == '2' || level.mapname[1] == '3' )
			)
		{
			char s[2048];
			gi.Cvar_VariableStringBuffer("tiers_complete", s, sizeof(s));	//get the current list
			if (*s)
			{
				gi.cvar_set("tiers_complete", va("%s %s", s, level.mapname));	//strcat this level into the existing list
			}
			else
			{
				gi.cvar_set("tiers_complete", level.mapname);	//set this level into the list
			}
		}
		if (self->noise_index)
		{
			cgi_S_StopSounds();
			cgi_S_StartSound( NULL, 0, CHAN_VOICE, cgs.sound_precache[ self->noise_index ] );
		}
	}

	set_mission_stats_cvars();
}
