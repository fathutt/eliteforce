/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "game_desc.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <set>
#include <string>
#include <vector>

namespace
{
using Keys = std::vector<std::string>;

// ---------------------------------------------------------------------------
// Key tables checked 1:1 against docs/DF3/DF3-Game-Description-Keys.md by
// tools/ci/check_game_keys.py. Every `// KEYS(<block>)` block below is parsed
// by that script.

// KEYS(game)
const Keys kGameKeys = {
	"id",
	"dir",
	"title",
	"difficulty",
	"death_music",
	"default_map",
	"movies",
	"maps",
	"characters",
	"humanoid_skeletons",
	"script_cvars",
	"aliases",
	"opening_movies",
	"default_name",
	"default_snd",
	"custom_character",
	"legacy_block_button",
	"legacy_anim_table",
	"legacy_binds",
	"opaque_area_portals",
	"autosave_skip_prefix",
	"tier_force_points",
	"workbench_start_unlocked",
	"workbench_unlock_acts",
	"midpoint_acts",
};

// KEYS(maps.*)
const Keys kMapKeys = {
	"override_torso",
	"override_legs",
	"no_wind_anim",
	"strip_fallback",
	"strip_extras",
	"force_act",
	"force_points",
};

// KEYS(characters.*)
const Keys kCharacterKeys = {
	"label",
	"model",
	"snd",
	"head",
	"torso",
	"legs",
};

// KEYS(movies.*)
const Keys kMovieKeys = {
	"path",
	"hold",
	"hold_first",
	"audio",
	"foreign_audio",
	"foreign_silent",
	"audio_music",
	"audio_sfx",
	"audio_voice",
	"timeline",
	"crawl_intro",
	"crawl_logo",
	"crawl_title",
	"crawl_text",
};

// KEYS(campaign)
const Keys kCampaignKeys = {
	"tiers",
	"missions",
	"linear",
	"steps",
};

// KEYS(campaign.tier)
const Keys kCampaignTierKeys = {
	"index",
	"next",
	"required",
	"story_min",
	"story_max",
};

// KEYS(campaign.mission)
const Keys kCampaignMissionKeys = {
	"tier",
	"title",
};

// KEYS(campaign.step)
const Keys kCampaignStepKeys = {
	"map",
	"act",
	"optional",
	"spawn",
};

// KEYS(weapons.*)
const Keys kWeaponKeys = {
	"slot",
	"classname",
	"model",
	"icon",
	"ammo",
	"ammo_low",
	"ammo_max",
	"ammo_icon",
	"energy_per_shot",
	"fire_time",
	"range",
	"damage",
	"splash_damage",
	"splash_radius",
	"alt_energy_per_shot",
	"alt_fire_time",
	"alt_range",
	"alt_damage",
	"alt_splash_damage",
	"alt_splash_radius",
	"barrels",
	"select_sound",
	"fire_sound",
	"alt_fire_sound",
	"stop_sound",
	"charge_sound",
	"alt_charge_sound",
	"missile_model",
	"alt_missile_model",
	"missile_sound",
	"alt_missile_sound",
	"missile_hit_sound",
	"alt_missile_hit_sound",
	"missile_light",
	"alt_missile_light",
	"missile_light_color",
	"alt_missile_light_color",
	"muzzle_effect",
	"alt_muzzle_effect",
	"func",
	"alt_func",
	"hud_name",
	"flags",
};

// KEYS(ammo.*)
const Keys kAmmoKeys = {
	"slot",
	"max",
	"icon",
};

// KEYS(items.*)
const Keys kItemKeys = {
	"slot",
	"classname",
	"kind",
	"tag",
	"count",
	"min",
	"max",
	"icon",
	"pickup_sound",
	"world_model",
	"hud_name",
	"flags",
};

// KEYS(force.*)
const Keys kForceKeys = {
	"slot",
	"side",
	"cost",
	"rank_costs",
	"cooldown",
	"duration",
	"icon",
	"name",
	"description",
	"flags",
};

// KEYS(sabers.*)
const Keys kSaberKeys = {
	"name",
	"type",
	"model",
	"custom_skin",
	"sound_on",
	"sound_loop",
	"sound_off",
	"blades",
	"blade_length",
	"blade_length_2",
	"blade_length_3",
	"blade_length_4",
	"blade_length_5",
	"blade_length_6",
	"blade_length_7",
	"blade_length_8",
	"blade_radius",
	"blade_radius_2",
	"blade_radius_3",
	"blade_radius_4",
	"blade_radius_5",
	"blade_radius_6",
	"blade_radius_7",
	"blade_radius_8",
	"blade_color",
	"blade_color_2",
	"blade_color_3",
	"blade_color_4",
	"blade_color_5",
	"blade_color_6",
	"blade_color_7",
	"blade_color_8",
	"no_blade",
	"no_blade_2",
	"no_blade_3",
	"no_blade_4",
	"no_blade_5",
	"no_blade_6",
	"no_blade_7",
	"no_blade_8",
	"styles_allowed",
	"styles_forbidden",
	"single_blade_style",
	"single_blade_throwable",
	"broken_saber_1",
	"broken_saber_2",
	"max_chain",
	"lock_bonus",
	"parry_bonus",
	"break_parry_bonus",
	"disarm_bonus",
	"damage_scale",
	"knockback_scale",
	"throwable",
	"two_handed",
	"disarmable",
	"lockable",
	"blocking",
	"not_in_mp",
	"flags",
};

// KEYS(vehicles.*)
const Keys kVehicleKeys = {
	"name",
	"type",
	"model",
	"skin",
	"npc",
	"speed_max",
	"speed_min",
	"acceleration",
	"deceleration",
	"strafe_perc",
	"turning_speed",
	"hover_height",
	"hover_strength",
	"mass",
	"health",
	"shields",
	"width",
	"height",
	"camera_range",
	"camera_pitch",
	"weapon_1",
	"weapon_2",
	"sound_on",
	"sound_off",
	"sound_loop",
	"flags",
};

// KEYS(vehicle_weapons.*)
const Keys kVehicleWeaponKeys = {
	"name",
	"is_projectile",
	"has_gravity",
	"damage",
	"splash_damage",
	"splash_radius",
	"speed",
	"ammo_per_shot",
	"delay",
	"muzzle_fx",
	"shot_fx",
	"impact_fx",
	"flags",
};

// KEYS(templates.*)
const Keys kTemplateKeys = {
	"class",
	"model",
	"skin",
	"weapon",
	"saber",
	"saber_2",
	"saber_color",
	"saber_style",
	"player_team",
	"enemy_team",
	"health",
	"armor",
	"scale",
	"width",
	"height",
	"speed",
	"walk_speed",
	"run_speed",
	"yaw_speed",
	"reactions",
	"aim",
	"aggression",
	"evasion",
	"intelligence",
	"vigilance",
	"visrange",
	"earshot",
	"rank",
	"force_powers",
	"sound_set",
	"flags",
};

const Keys kTopSections = {
	"game",
	"campaign",
	"weapons",
	"ammo",
	"items",
	"force",
	"sabers",
	"vehicles",
	"vehicle_weapons",
	"templates",
};

void CopyStr( char* dst, size_t dstSize, const std::string& src )
{
	if ( !dst || dstSize == 0 ) {
		return;
	}
	snprintf( dst, dstSize, "%s", src.c_str() );
}

bool EqualsNoCase( const char* a, const char* b )
{
	if ( !a || !b ) {
		return false;
	}
	while ( *a && *b ) {
		if ( tolower( (unsigned char)*a ) != tolower( (unsigned char)*b ) ) {
			return false;
		}
		++a;
		++b;
	}
	return *a == '\0' && *b == '\0';
}

bool ReadTextValue( const dfscript::Node& node, std::string& out, std::string& err )
{
	if ( node.bBlock || node.items.size() != 1 || node.items[0].bVector ) {
		err = node.Where() + ": `" + node.name + "` takes one value";
		return false;
	}
	out = node.items[0].text;
	return true;
}

bool RequireKeys( const dfscript::Node& block, const std::vector<std::string>& required, std::string& err )
{
	for ( const std::string& req : required ) {
		if ( !block.Kid( req ) ) {
			err = block.Where() + ": `" + block.name + "` is missing required key `" + req + "`";
			return false;
		}
	}
	return true;
}

bool ValidateDifficultyNumbers( const dfscript::Node& obj,
								const std::vector<std::string>& intKeys,
								const std::vector<std::string>& floatKeys,
								const std::vector<std::string>& difficulties,
								int diffIdx,
								std::string& err )
{
	for ( const std::string& k : intKeys ) {
		if ( const dfscript::Node* p = obj.Kid( k ) ) {
			const dfscript::Node* picked = dfscript::Pick( *p, difficulties, diffIdx, err );
			if ( !picked ) {
				return false;
			}
			int val = 0;
			if ( !dfscript::Int( *picked, val, err ) ) {
				return false;
			}
		}
	}
	for ( const std::string& k : floatKeys ) {
		if ( const dfscript::Node* p = obj.Kid( k ) ) {
			const dfscript::Node* picked = dfscript::Pick( *p, difficulties, diffIdx, err );
			if ( !picked ) {
				return false;
			}
			double val = 0.0;
			if ( !dfscript::Float( *picked, val, err ) ) {
				return false;
			}
		}
	}
	return true;
}

bool ValidateBoolKeys( const dfscript::Node& obj, const std::vector<std::string>& boolKeys, std::string& err )
{
	for ( const std::string& k : boolKeys ) {
		if ( const dfscript::Node* p = obj.Kid( k ) ) {
			bool val = false;
			if ( !dfscript::Bool( *p, val, err ) ) {
				return false;
			}
		}
	}
	return true;
}

bool ValidateVector3Keys( const dfscript::Node& obj, const std::vector<std::string>& vecKeys, std::string& err )
{
	for ( const std::string& k : vecKeys ) {
		if ( const dfscript::Node* p = obj.Kid( k ) ) {
			double v[3];
			if ( !dfscript::Vector3( *p, v, err ) ) {
				return false;
			}
		}
	}
	return true;
}

bool ReadWordList( const dfscript::Node& node, std::vector<std::string>& out, std::string& err )
{
	if ( node.bBlock || node.items.empty() ) {
		err = node.Where() + ": `" + node.name + "` expects a word list";
		return false;
	}
	out.clear();
	for ( const dfscript::Item& it : node.items ) {
		if ( it.bVector || it.text.empty() ) {
			err = node.Where() + ": `" + node.name + "` entries must be plain words";
			return false;
		}
		out.push_back( it.text );
	}
	return true;
}

bool ParseMaps( const dfscript::Node& mapsNode, df3GameDesc_t& out, std::string& err )
{
	if ( !mapsNode.bBlock ) {
		err = mapsNode.Where() + ": `maps` must be a block";
		return false;
	}
	for ( const dfscript::Node& m : mapsNode.kids ) {
		if ( !m.bBlock ) {
			err = m.Where() + ": `" + m.name + "` inside `maps` must be a block";
			return false;
		}
		if ( m.IsBase() ) {
			continue;
		}
		if ( !dfscript::CheckKeys( m, kMapKeys, err ) ) {
			return false;
		}
		if ( out.mapCount >= DF3_GAME_MAX_MAPS ) {
			err = m.Where() + ": too many maps (max " + std::to_string( DF3_GAME_MAX_MAPS ) + ")";
			return false;
		}
		df3MapDesc_t& dst = out.maps[out.mapCount++];
		memset( &dst, 0, sizeof( dst ) );
		CopyStr( dst.name, sizeof( dst.name ), m.name );

		std::string s;
		if ( const dfscript::Node* p = m.Kid( "override_torso" ) ) {
			if ( !dfscript::Word( *p, s, err ) ) {
				return false;
			}
			CopyStr( dst.overrideTorso, sizeof( dst.overrideTorso ), s );
		}
		if ( const dfscript::Node* p = m.Kid( "override_legs" ) ) {
			if ( !dfscript::Word( *p, s, err ) ) {
				return false;
			}
			CopyStr( dst.overrideLegs, sizeof( dst.overrideLegs ), s );
		}
		if ( const dfscript::Node* p = m.Kid( "no_wind_anim" ) ) {
			if ( !dfscript::Bool( *p, dst.noWindAnim, err ) ) {
				return false;
			}
		}
		if ( const dfscript::Node* p = m.Kid( "strip_fallback" ) ) {
			if ( !dfscript::Word( *p, s, err ) ) {
				return false;
			}
			CopyStr( dst.stripFallback, sizeof( dst.stripFallback ), s );
		}
		if ( const dfscript::Node* p = m.Kid( "strip_extras" ) ) {
			std::vector<std::string> list;
			if ( !ReadWordList( *p, list, err ) ) {
				return false;
			}
			if ( (int)list.size() > DF3_GAME_MAX_STRIP_EXTRAS ) {
				err = p->Where() + ": too many strip_extras (max " +
					  std::to_string( DF3_GAME_MAX_STRIP_EXTRAS ) + ")";
				return false;
			}
			dst.stripExtraCount = (int)list.size();
			for ( int i = 0; i < dst.stripExtraCount; ++i ) {
				CopyStr( dst.stripExtras[i], sizeof( dst.stripExtras[0] ), list[(size_t)i] );
			}
		}
		if ( const dfscript::Node* p = m.Kid( "force_act" ) ) {
			if ( !dfscript::Word( *p, s, err ) ) {
				return false;
			}
			CopyStr( dst.forceAct, sizeof( dst.forceAct ), s );
		}
		if ( const dfscript::Node* p = m.Kid( "force_points" ) ) {
			if ( !dfscript::Int( *p, dst.forcePoints, err ) ) {
				return false;
			}
			if ( dst.forcePoints < 0 ) {
				err = p->Where() + ": `force_points` must be >= 0";
				return false;
			}
			if ( dst.forcePoints > 0 && dst.forceAct[0] == '\0' ) {
				CopyStr( dst.forceAct, sizeof( dst.forceAct ), m.name );
			}
		}
	}
	return true;
}

bool ParseMovies( const dfscript::Node& moviesNode, df3GameDesc_t& out, std::string& err )
{
	if ( !moviesNode.bBlock ) {
		err = moviesNode.Where() + ": `movies` must be a block";
		return false;
	}
	for ( const dfscript::Node& m : moviesNode.kids ) {
		if ( !m.bBlock ) {
			err = m.Where() + ": `" + m.name + "` inside `movies` must be a block";
			return false;
		}
		if ( m.IsBase() ) {
			continue;
		}
		if ( !dfscript::CheckKeys( m, kMovieKeys, err ) ) {
			return false;
		}
		if ( !RequireKeys( m, {"path"}, err ) ) {
			return false;
		}
		if ( out.movieCount >= DF3_GAME_MAX_MOVIES ) {
			err = m.Where() + ": too many movies (max " + std::to_string( DF3_GAME_MAX_MOVIES ) + ")";
			return false;
		}
		df3MovieDesc_t& dst = out.movies[out.movieCount++];
		memset( &dst, 0, sizeof( dst ) );
		CopyStr( dst.id, sizeof( dst.id ), m.name );

		std::string s;
		if ( !dfscript::Word( *m.Kid( "path" ), s, err ) ) {
			return false;
		}
		CopyStr( dst.path, sizeof( dst.path ), s );

		if ( const dfscript::Node* p = m.Kid( "hold" ) ) {
			if ( !dfscript::Bool( *p, dst.hold, err ) ) {
				return false;
			}
		}
		if ( const dfscript::Node* p = m.Kid( "hold_first" ) ) {
			if ( !dfscript::Bool( *p, dst.holdFirst, err ) ) {
				return false;
			}
		}
		if ( const dfscript::Node* p = m.Kid( "audio" ) ) {
			if ( !dfscript::Word( *p, s, err ) ) {
				return false;
			}
			CopyStr( dst.audio, sizeof( dst.audio ), s );
		}
		if ( const dfscript::Node* p = m.Kid( "foreign_audio" ) ) {
			if ( !dfscript::Word( *p, s, err ) ) {
				return false;
			}
			CopyStr( dst.foreignAudio, sizeof( dst.foreignAudio ), s );
		}
		if ( const dfscript::Node* p = m.Kid( "foreign_silent" ) ) {
			if ( !dfscript::Bool( *p, dst.foreignSilent, err ) ) {
				return false;
			}
		}
		if ( const dfscript::Node* p = m.Kid( "audio_music" ) ) {
			if ( !dfscript::Word( *p, s, err ) ) {
				return false;
			}
			CopyStr( dst.audioMusic, sizeof( dst.audioMusic ), s );
		}
		if ( const dfscript::Node* p = m.Kid( "audio_sfx" ) ) {
			if ( !dfscript::Word( *p, s, err ) ) {
				return false;
			}
			CopyStr( dst.audioSfx, sizeof( dst.audioSfx ), s );
		}
		if ( const dfscript::Node* p = m.Kid( "audio_voice" ) ) {
			if ( !dfscript::Word( *p, s, err ) ) {
				return false;
			}
			CopyStr( dst.audioVoice, sizeof( dst.audioVoice ), s );
		}
		if ( const dfscript::Node* p = m.Kid( "timeline" ) ) {
			if ( !dfscript::Word( *p, s, err ) ) {
				return false;
			}
			CopyStr( dst.timeline, sizeof( dst.timeline ), s );
		}
		if ( const dfscript::Node* p = m.Kid( "crawl_intro" ) ) {
			if ( !dfscript::Word( *p, s, err ) ) {
				return false;
			}
			CopyStr( dst.crawlIntro, sizeof( dst.crawlIntro ), s );
		}
		if ( const dfscript::Node* p = m.Kid( "crawl_logo" ) ) {
			if ( !dfscript::Word( *p, s, err ) ) {
				return false;
			}
			CopyStr( dst.crawlLogo, sizeof( dst.crawlLogo ), s );
		}
		if ( const dfscript::Node* p = m.Kid( "crawl_title" ) ) {
			if ( !dfscript::Word( *p, s, err ) ) {
				return false;
			}
			CopyStr( dst.crawlTitle, sizeof( dst.crawlTitle ), s );
		}
		if ( const dfscript::Node* p = m.Kid( "crawl_text" ) ) {
			if ( !dfscript::Word( *p, s, err ) ) {
				return false;
			}
			CopyStr( dst.crawlText, sizeof( dst.crawlText ), s );
		}
	}
	return true;
}

bool ParseCampaign( const dfscript::Node& campNode, df3Campaign_t& out, std::string& err )
{
	if ( !dfscript::CheckKeys( campNode, kCampaignKeys, err ) ) {
		return false;
	}
	memset( &out, 0, sizeof( out ) );

	if ( const dfscript::Node* pTiers = campNode.Kid( "tiers" ) ) {
		if ( !pTiers->bBlock ) {
			err = pTiers->Where() + ": `tiers` must be a block";
			return false;
		}
		for ( const dfscript::Node& t : pTiers->kids ) {
			if ( !t.bBlock ) {
				err = t.Where() + ": `" + t.name + "` inside `tiers` must be a block";
				return false;
			}
			if ( t.IsBase() ) {
				continue;
			}
			if ( !dfscript::CheckKeys( t, kCampaignTierKeys, err ) ) {
				return false;
			}
			if ( !RequireKeys( t, {"index", "next", "required"}, err ) ) {
				return false;
			}
			int idx = 0, req = 0, smin = 0, smax = 0;
			std::string nextMap;
			if ( !dfscript::Int( *t.Kid( "index" ), idx, err ) ||
				 !dfscript::Word( *t.Kid( "next" ), nextMap, err ) ||
				 !dfscript::Int( *t.Kid( "required" ), req, err ) ) {
				return false;
			}
			if ( idx <= 0 || idx >= DF3_CAMPAIGN_TIERS ) {
				err = t.Where() + ": tier `index` out of range 1.." + std::to_string( DF3_CAMPAIGN_TIERS - 1 );
				return false;
			}
			if ( req <= 0 ) {
				err = t.Where() + ": tier `required` must be > 0";
				return false;
			}
			if ( const dfscript::Node* p = t.Kid( "story_min" ) ) {
				if ( !dfscript::Int( *p, smin, err ) ) {
					return false;
				}
			}
			if ( const dfscript::Node* p = t.Kid( "story_max" ) ) {
				if ( !dfscript::Int( *p, smax, err ) ) {
					return false;
				}
			}
			if ( ( smin > 0 || smax > 0 ) && smax < smin ) {
				err = t.Where() + ": tier `story_max` must be >= `story_min`";
				return false;
			}
			CopyStr( out.next[idx], sizeof( out.next[0] ), nextMap );
			out.required[idx] = req;
			out.storyMin[idx] = smin;
			out.storyMax[idx] = smax;
			out.tierCount++;
		}
	}

	if ( const dfscript::Node* pMissions = campNode.Kid( "missions" ) ) {
		if ( !pMissions->bBlock ) {
			err = pMissions->Where() + ": `missions` must be a block";
			return false;
		}
		for ( const dfscript::Node& m : pMissions->kids ) {
			if ( !m.bBlock ) {
				err = m.Where() + ": `" + m.name + "` inside `missions` must be a block";
				return false;
			}
			if ( m.IsBase() ) {
				continue;
			}
			if ( !dfscript::CheckKeys( m, kCampaignMissionKeys, err ) ) {
				return false;
			}
			if ( !RequireKeys( m, {"tier", "title"}, err ) ) {
				return false;
			}
			int tier = 0;
			std::string title;
			if ( !dfscript::Int( *m.Kid( "tier" ), tier, err ) ||
				 !ReadTextValue( *m.Kid( "title" ), title, err ) ) {
				return false;
			}
			if ( tier <= 0 || tier >= DF3_CAMPAIGN_TIERS ) {
				err = m.Where() + ": mission `tier` out of range 1.." + std::to_string( DF3_CAMPAIGN_TIERS - 1 );
				return false;
			}
			if ( out.nameCount >= DF3_CAMPAIGN_MAX_NAMES ) {
				err = m.Where() + ": too many campaign missions (max " + std::to_string( DF3_CAMPAIGN_MAX_NAMES ) + ")";
				return false;
			}
			df3CampaignName_t& entry = out.names[out.nameCount++];
			CopyStr( entry.map, sizeof( entry.map ), m.name );
			CopyStr( entry.title, sizeof( entry.title ), title );
			entry.tier = tier;
		}
	}

	if ( const dfscript::Node* pLinear = campNode.Kid( "linear" ) ) {
		bool lin = false;
		if ( !dfscript::Bool( *pLinear, lin, err ) ) {
			return false;
		}
		out.linear = lin ? 1 : 0;
	}

	if ( const dfscript::Node* pSteps = campNode.Kid( "steps" ) ) {
		if ( !pSteps->bBlock ) {
			err = pSteps->Where() + ": `steps` must be a block";
			return false;
		}
		for ( const dfscript::Node& s : pSteps->kids ) {
			if ( !s.bBlock ) {
				err = s.Where() + ": `" + s.name + "` inside `steps` must be a block";
				return false;
			}
			if ( s.IsBase() ) {
				continue;
			}
			if ( !dfscript::CheckKeys( s, kCampaignStepKeys, err ) ) {
				return false;
			}
			if ( !RequireKeys( s, {"map", "act"}, err ) ) {
				return false;
			}
			std::string mapName;
			std::string spawnName;
			int act = 0;
			bool opt = false;
			if ( !dfscript::Word( *s.Kid( "map" ), mapName, err ) ||
				 !dfscript::Int( *s.Kid( "act" ), act, err ) ) {
				return false;
			}
			if ( act < 1 || act > 3 ) {
				err = s.Where() + ": step `act` out of range 1..3";
				return false;
			}
			if ( const dfscript::Node* pOpt = s.Kid( "optional" ) ) {
				if ( !dfscript::Bool( *pOpt, opt, err ) ) {
					return false;
				}
			}
			if ( const dfscript::Node* pSpawn = s.Kid( "spawn" ) ) {
				if ( !dfscript::Word( *pSpawn, spawnName, err ) ) {
					return false;
				}
			}
			if ( out.stepCount >= DF3_CAMPAIGN_MAX_STEPS ) {
				err = s.Where() + ": too many campaign steps (max " + std::to_string( DF3_CAMPAIGN_MAX_STEPS ) + ")";
				return false;
			}
			df3CampaignStep_t& step = out.steps[out.stepCount++];
			CopyStr( step.map, sizeof( step.map ), mapName );
			CopyStr( step.spawn, sizeof( step.spawn ), spawnName );
			step.act = act;
			step.optional = opt ? 1 : 0;
		}
	}

	return true;
}

df3GameDesc_t g_activeGameDesc = {};
} // namespace

bool DF3_GameDesc_LoadFromReader( const std::string& entryPath,
								  const dfscript::ReadFn& read,
								  df3GameDesc_t& out,
								  std::string& err,
								  int difficultyIdx )
{
	memset( &out, 0, sizeof( out ) );
	out.opaqueAreaPortals = true;

	dfscript::Doc doc;
	if ( !dfscript::Load( {entryPath}, read, doc, err ) ) {
		return false;
	}

	// Refuse unknown top-level sections.
	for ( const dfscript::Node& sec : doc.sections ) {
		bool known = false;
		for ( const std::string& allowed : kTopSections ) {
			if ( sec.name == allowed ) {
				known = true;
				break;
			}
		}
		if ( !known ) {
			err = sec.Where() + ": unknown top-level section `" + sec.name + "`";
			return false;
		}
	}

	// 1. Required `game` section.
	const dfscript::Node* pGame = doc.Section( "game" );
	if ( !pGame ) {
		err = entryPath + ": missing required `game` section";
		return false;
	}
	if ( !dfscript::CheckKeys( *pGame, kGameKeys, err ) ) {
		return false;
	}
	if ( !RequireKeys( *pGame, {"id", "dir", "title", "difficulty"}, err ) ) {
		return false;
	}

	if ( !dfscript::Int( *pGame->Kid( "id" ), out.id, err ) ) {
		return false;
	}
	if ( out.id < 0 ) {
		err = pGame->Kid( "id" )->Where() + ": `id` must be >= 0";
		return false;
	}

	std::string s;
	if ( !dfscript::Word( *pGame->Kid( "dir" ), s, err ) ) {
		return false;
	}
	CopyStr( out.dir, sizeof( out.dir ), s );

	if ( !ReadTextValue( *pGame->Kid( "title" ), s, err ) ) {
		return false;
	}
	CopyStr( out.title, sizeof( out.title ), s );

	std::vector<std::string> difficulties;
	if ( !dfscript::Difficulties( doc, difficulties, err ) ) {
		return false;
	}
	if ( (int)difficulties.size() != DF3_GAME_MAX_DIFFICULTIES ) {
		err = pGame->Kid( "difficulty" )->Where() +
			  ": DF3 expects exactly 3 difficulties (easy, normal, hard), got " +
			  std::to_string( difficulties.size() );
		return false;
	}
	out.difficultyCount = (int)difficulties.size();
	for ( int i = 0; i < out.difficultyCount; ++i ) {
		CopyStr( out.difficulties[i], sizeof( out.difficulties[0] ), difficulties[(size_t)i] );
	}

	if ( const dfscript::Node* p = pGame->Kid( "death_music" ) ) {
		if ( !dfscript::Word( *p, s, err ) ) {
			return false;
		}
		CopyStr( out.deathMusic, sizeof( out.deathMusic ), s );
	}
	if ( const dfscript::Node* p = pGame->Kid( "default_map" ) ) {
		if ( !dfscript::Word( *p, s, err ) ) {
			return false;
		}
		CopyStr( out.defaultMap, sizeof( out.defaultMap ), s );
	}
	if ( const dfscript::Node* p = pGame->Kid( "movies" ) ) {
		if ( !ParseMovies( *p, out, err ) ) {
			return false;
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "maps" ) ) {
		if ( !ParseMaps( *p, out, err ) ) {
			return false;
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "characters" ) ) {
		if ( !p->bBlock ) {
			err = p->Where() + ": `characters` must be a block";
			return false;
		}
		for ( const dfscript::Node& c : p->kids ) {
			if ( !c.bBlock ) {
				err = c.Where() + ": `" + c.name + "` inside `characters` must be a block";
				return false;
			}
			if ( c.IsBase() ) {
				continue;
			}
			if ( !dfscript::CheckKeys( c, kCharacterKeys, err ) ) {
				return false;
			}
			if ( !RequireKeys( c, {"label", "model", "snd"}, err ) ) {
				return false;
			}
			if ( out.characterCount >= DF3_GAME_MAX_CHARACTERS ) {
				err = c.Where() + ": too many characters (max " +
					  std::to_string( DF3_GAME_MAX_CHARACTERS ) + ")";
				return false;
			}
			df3CharacterDesc_t& dst = out.characters[out.characterCount++];
			memset( &dst, 0, sizeof( dst ) );
			CopyStr( dst.id, sizeof( dst.id ), c.name );
			if ( !ReadTextValue( *c.Kid( "label" ), s, err ) ) {
				return false;
			}
			CopyStr( dst.label, sizeof( dst.label ), s );
			if ( !dfscript::Word( *c.Kid( "model" ), s, err ) ) {
				return false;
			}
			CopyStr( dst.model, sizeof( dst.model ), s );
			if ( !dfscript::Word( *c.Kid( "snd" ), s, err ) ) {
				return false;
			}
			CopyStr( dst.snd, sizeof( dst.snd ), s );
			if ( const dfscript::Node* kh = c.Kid( "head" ) ) {
				if ( !dfscript::Word( *kh, s, err ) ) {
					return false;
				}
				CopyStr( dst.head, sizeof( dst.head ), s );
			}
			if ( const dfscript::Node* kt = c.Kid( "torso" ) ) {
				if ( !dfscript::Word( *kt, s, err ) ) {
					return false;
				}
				CopyStr( dst.torso, sizeof( dst.torso ), s );
			}
			if ( const dfscript::Node* kl = c.Kid( "legs" ) ) {
				if ( !dfscript::Word( *kl, s, err ) ) {
					return false;
				}
				CopyStr( dst.legs, sizeof( dst.legs ), s );
			}
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "humanoid_skeletons" ) ) {
		std::vector<std::string> list;
		if ( !ReadWordList( *p, list, err ) ) {
			return false;
		}
		if ( (int)list.size() > DF3_GAME_MAX_HUMANOID_SKELS ) {
			err = p->Where() + ": too many humanoid_skeletons (max " +
				  std::to_string( DF3_GAME_MAX_HUMANOID_SKELS ) + ")";
			return false;
		}
		out.humanoidSkeletonCount = (int)list.size();
		for ( int i = 0; i < out.humanoidSkeletonCount; ++i ) {
			CopyStr( out.humanoidSkeletons[i], sizeof( out.humanoidSkeletons[0] ), list[(size_t)i] );
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "script_cvars" ) ) {
		std::vector<std::string> list;
		if ( !ReadWordList( *p, list, err ) ) {
			return false;
		}
		if ( (int)list.size() > DF3_GAME_MAX_SCRIPT_CVARS ) {
			err = p->Where() + ": too many script_cvars (max " +
				  std::to_string( DF3_GAME_MAX_SCRIPT_CVARS ) + ")";
			return false;
		}
		out.scriptCvarCount = (int)list.size();
		for ( int i = 0; i < out.scriptCvarCount; ++i ) {
			CopyStr( out.scriptCvars[i], sizeof( out.scriptCvars[0] ), list[(size_t)i] );
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "aliases" ) ) {
		std::vector<std::string> list;
		if ( !ReadWordList( *p, list, err ) ) {
			return false;
		}
		if ( (int)list.size() > DF3_GAME_MAX_ALIASES ) {
			err = p->Where() + ": too many aliases (max " +
				  std::to_string( DF3_GAME_MAX_ALIASES ) + ")";
			return false;
		}
		out.aliasCount = (int)list.size();
		for ( int i = 0; i < out.aliasCount; ++i ) {
			CopyStr( out.aliases[i], sizeof( out.aliases[0] ), list[(size_t)i] );
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "opening_movies" ) ) {
		std::vector<std::string> list;
		if ( !ReadWordList( *p, list, err ) ) {
			return false;
		}
		if ( (int)list.size() > DF3_GAME_MAX_OPENING_MOVIES ) {
			err = p->Where() + ": too many opening_movies (max " +
				  std::to_string( DF3_GAME_MAX_OPENING_MOVIES ) + ")";
			return false;
		}
		out.openingMovieCount = (int)list.size();
		for ( int i = 0; i < out.openingMovieCount; ++i ) {
			CopyStr( out.openingMovies[i], sizeof( out.openingMovies[0] ), list[(size_t)i] );
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "default_name" ) ) {
		if ( !ReadTextValue( *p, s, err ) ) {
			return false;
		}
		CopyStr( out.defaultName, sizeof( out.defaultName ), s );
	}
	if ( const dfscript::Node* p = pGame->Kid( "default_snd" ) ) {
		if ( !dfscript::Word( *p, s, err ) ) {
			return false;
		}
		CopyStr( out.defaultSnd, sizeof( out.defaultSnd ), s );
	}
	if ( const dfscript::Node* p = pGame->Kid( "custom_character" ) ) {
		if ( !dfscript::Bool( *p, out.customCharacter, err ) ) {
			return false;
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "legacy_block_button" ) ) {
		if ( !dfscript::Bool( *p, out.legacyBlockButton, err ) ) {
			return false;
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "legacy_anim_table" ) ) {
		if ( !dfscript::Bool( *p, out.legacyAnimTable, err ) ) {
			return false;
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "legacy_binds" ) ) {
		if ( !dfscript::Bool( *p, out.legacyBinds, err ) ) {
			return false;
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "opaque_area_portals" ) ) {
		if ( !dfscript::Bool( *p, out.opaqueAreaPortals, err ) ) {
			return false;
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "autosave_skip_prefix" ) ) {
		if ( !dfscript::Word( *p, s, err ) ) {
			return false;
		}
		CopyStr( out.autosaveSkipPrefix, sizeof( out.autosaveSkipPrefix ), s );
	}
	if ( const dfscript::Node* p = pGame->Kid( "tier_force_points" ) ) {
		if ( !dfscript::Int( *p, out.tierForcePoints, err ) ) {
			return false;
		}
		if ( out.tierForcePoints < 0 ) {
			err = p->Where() + ": `tier_force_points` must be >= 0";
			return false;
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "workbench_start_unlocked" ) ) {
		if ( !dfscript::Bool( *p, out.workbenchStartUnlocked, err ) ) {
			return false;
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "workbench_unlock_acts" ) ) {
		std::vector<std::string> list;
		if ( !ReadWordList( *p, list, err ) ) {
			return false;
		}
		if ( (int)list.size() > DF3_GAME_MAX_UNLOCK_ACTS ) {
			err = p->Where() + ": too many workbench_unlock_acts (max " +
				  std::to_string( DF3_GAME_MAX_UNLOCK_ACTS ) + ")";
			return false;
		}
		out.workbenchUnlockActCount = (int)list.size();
		for ( int i = 0; i < out.workbenchUnlockActCount; ++i ) {
			CopyStr( out.workbenchUnlockActs[i], sizeof( out.workbenchUnlockActs[0] ), list[(size_t)i] );
		}
	}
	if ( const dfscript::Node* p = pGame->Kid( "midpoint_acts" ) ) {
		std::vector<std::string> list;
		if ( !ReadWordList( *p, list, err ) ) {
			return false;
		}
		if ( (int)list.size() > DF3_GAME_MAX_UNLOCK_ACTS ) {
			err = p->Where() + ": too many midpoint_acts (max " +
				  std::to_string( DF3_GAME_MAX_UNLOCK_ACTS ) + ")";
			return false;
		}
		out.midpointActCount = (int)list.size();
		for ( int i = 0; i < out.midpointActCount; ++i ) {
			CopyStr( out.midpointActs[i], sizeof( out.midpointActs[0] ), list[(size_t)i] );
		}
	}

	// 2. Optional `campaign` section.
	if ( const dfscript::Node* pCamp = doc.Section( "campaign" ) ) {
		if ( !ParseCampaign( *pCamp, out.campaign, err ) ) {
			return false;
		}
	}

	// 3. Optional `items` section (strict AST-02).
	std::set<std::string> itemNames;
	if ( const dfscript::Node* pItems = doc.Section( "items" ) ) {
		for ( const dfscript::Node& obj : pItems->kids ) {
			if ( !obj.bBlock ) {
				err = obj.Where() + ": `" + obj.name + "` in `items` must be a block";
				return false;
			}
			if ( !dfscript::CheckKeys( obj, kItemKeys, err ) ) {
				return false;
			}
			if ( obj.IsBase() ) {
				continue;
			}
			if ( !RequireKeys( obj, {"classname", "kind", "tag"}, err ) ) {
				return false;
			}
			if ( !ValidateDifficultyNumbers( obj, {"count"}, {}, difficulties, difficultyIdx, err ) ) {
				return false;
			}
			if ( !ValidateVector3Keys( obj, {"min", "max"}, err ) ) {
				return false;
			}
			itemNames.insert( obj.name );
			out.counts.items++;
		}
	}

	// 4. Optional `weapons` section (strict AST-02).
	if ( const dfscript::Node* pWeapons = doc.Section( "weapons" ) ) {
		for ( const dfscript::Node& obj : pWeapons->kids ) {
			if ( !obj.bBlock ) {
				err = obj.Where() + ": `" + obj.name + "` in `weapons` must be a block";
				return false;
			}
			if ( !dfscript::CheckKeys( obj, kWeaponKeys, err ) ) {
				return false;
			}
			if ( obj.IsBase() ) {
				continue;
			}
			if ( !RequireKeys( obj, {"slot", "ammo", "fire_time", "damage"}, err ) ) {
				return false;
			}
			if ( !ValidateDifficultyNumbers(
					 obj,
					 {"ammo_low", "ammo_max", "energy_per_shot", "fire_time", "range", "damage",
					  "splash_damage", "splash_radius", "alt_energy_per_shot", "alt_fire_time",
					  "alt_range", "alt_damage", "alt_splash_damage", "alt_splash_radius",
					  "barrels", "missile_light", "alt_missile_light"},
					 {}, difficulties, difficultyIdx, err ) ) {
				return false;
			}
			if ( !ValidateVector3Keys( obj, {"missile_light_color", "alt_missile_light_color"}, err ) ) {
				return false;
			}
			out.counts.weapons++;
		}
	}

	// 4b. Optional `ammo` section (FMT-17).
	if ( const dfscript::Node* pAmmo = doc.Section( "ammo" ) ) {
		for ( const dfscript::Node& obj : pAmmo->kids ) {
			if ( !obj.bBlock ) {
				err = obj.Where() + ": `" + obj.name + "` in `ammo` must be a block";
				return false;
			}
			if ( !dfscript::CheckKeys( obj, kAmmoKeys, err ) ) {
				return false;
			}
			if ( obj.IsBase() ) {
				continue;
			}
			if ( !RequireKeys( obj, {"slot", "max"}, err ) ) {
				return false;
			}
			if ( !ValidateDifficultyNumbers( obj, {"max"}, {}, difficulties, difficultyIdx, err ) ) {
				return false;
			}
		}
	}

	// 5. Optional `force` section (strict AST-02).
	if ( const dfscript::Node* pForce = doc.Section( "force" ) ) {
		for ( const dfscript::Node& obj : pForce->kids ) {
			if ( !obj.bBlock ) {
				err = obj.Where() + ": `" + obj.name + "` in `force` must be a block";
				return false;
			}
			if ( !dfscript::CheckKeys( obj, kForceKeys, err ) ) {
				return false;
			}
			if ( obj.IsBase() ) {
				continue;
			}
			if ( !RequireKeys( obj, {"slot", "side", "cost"}, err ) ) {
				return false;
			}
			std::string side;
			if ( !dfscript::Word( *obj.Kid( "side" ), side, err ) ) {
				return false;
			}
			if ( side != "neutral" && side != "light" && side != "dark" ) {
				err = obj.Kid( "side" )->Where() + ": `side` must be neutral, light, or dark";
				return false;
			}
			if ( !ValidateDifficultyNumbers( obj, {"cost", "cooldown", "duration"}, {},
											 difficulties, difficultyIdx, err ) ) {
				return false;
			}
			out.counts.force++;
		}
	}

	// 6. Optional `sabers` section (strict AST-02).
	if ( const dfscript::Node* pSabers = doc.Section( "sabers" ) ) {
		for ( const dfscript::Node& obj : pSabers->kids ) {
			if ( !obj.bBlock ) {
				err = obj.Where() + ": `" + obj.name + "` in `sabers` must be a block";
				return false;
			}
			if ( !dfscript::CheckKeys( obj, kSaberKeys, err ) ) {
				return false;
			}
			if ( obj.IsBase() ) {
				continue;
			}
			if ( !RequireKeys( obj, {"model", "blades"}, err ) ) {
				return false;
			}
			if ( !ValidateDifficultyNumbers( obj, {"blades"},
											 {"blade_length", "blade_radius", "damage_scale", "knockback_scale"},
											 difficulties, difficultyIdx, err ) ) {
				return false;
			}
			if ( !ValidateBoolKeys( obj, {"throwable", "two_handed", "disarmable"}, err ) ) {
				return false;
			}
			out.counts.sabers++;
		}
	}

	// 7. Optional `vehicle_weapons` section (strict AST-02).
	std::set<std::string> vehWeaponNames;
	if ( const dfscript::Node* pVW = doc.Section( "vehicle_weapons" ) ) {
		for ( const dfscript::Node& obj : pVW->kids ) {
			if ( !obj.bBlock ) {
				err = obj.Where() + ": `" + obj.name + "` in `vehicle_weapons` must be a block";
				return false;
			}
			if ( !dfscript::CheckKeys( obj, kVehicleWeaponKeys, err ) ) {
				return false;
			}
			if ( obj.IsBase() ) {
				continue;
			}
			if ( !RequireKeys( obj, {"name", "damage", "speed"}, err ) ) {
				return false;
			}
			if ( !ValidateDifficultyNumbers( obj, {"damage", "splash_damage", "splash_radius", "ammo_per_shot", "delay"},
											 {"speed"}, difficulties, difficultyIdx, err ) ) {
				return false;
			}
			if ( !ValidateBoolKeys( obj, {"is_projectile", "has_gravity"}, err ) ) {
				return false;
			}
			vehWeaponNames.insert( obj.name );
			out.counts.vehicleWeapons++;
		}
	}

	// 8. Optional `vehicles` section (strict AST-02).
	if ( const dfscript::Node* pVeh = doc.Section( "vehicles" ) ) {
		for ( const dfscript::Node& obj : pVeh->kids ) {
			if ( !obj.bBlock ) {
				err = obj.Where() + ": `" + obj.name + "` in `vehicles` must be a block";
				return false;
			}
			if ( !dfscript::CheckKeys( obj, kVehicleKeys, err ) ) {
				return false;
			}
			if ( obj.IsBase() ) {
				continue;
			}
			if ( !RequireKeys( obj, {"type", "model", "speed_max"}, err ) ) {
				return false;
			}
			if ( !ValidateDifficultyNumbers(
					 obj, {"health", "shields", "width", "height", "mass"},
					 {"speed_max", "speed_min", "acceleration", "deceleration", "strafe_perc",
					  "turning_speed", "hover_height", "hover_strength", "camera_range", "camera_pitch"},
					 difficulties, difficultyIdx, err ) ) {
				return false;
			}
			if ( !vehWeaponNames.empty() ) {
				for ( const char* wk : {"weapon_1", "weapon_2"} ) {
					if ( const dfscript::Node* pw = obj.Kid( wk ) ) {
						std::string wname;
						if ( !dfscript::Word( *pw, wname, err ) ) {
							return false;
						}
						if ( wname != "none" && !vehWeaponNames.count( wname ) ) {
							err = pw->Where() + ": `" + wk + "` references unknown vehicle_weapon `" + wname + "`";
							return false;
						}
					}
				}
			}
			out.counts.vehicles++;
		}
	}

	// 9. Optional `templates` section (actor/NPC templates, strict AST-02).
	if ( const dfscript::Node* pTpl = doc.Section( "templates" ) ) {
		for ( const dfscript::Node& obj : pTpl->kids ) {
			if ( !obj.bBlock ) {
				err = obj.Where() + ": `" + obj.name + "` in `templates` must be a block";
				return false;
			}
			if ( !dfscript::CheckKeys( obj, kTemplateKeys, err ) ) {
				return false;
			}
			if ( obj.IsBase() ) {
				continue;
			}
			if ( !RequireKeys( obj, {"class", "model", "health"}, err ) ) {
				return false;
			}
			if ( !ValidateDifficultyNumbers(
					 obj,
					 {"health", "armor", "scale", "width", "height", "reactions", "aim",
					  "aggression", "evasion", "intelligence", "vigilance", "visrange", "earshot"},
					 {"speed", "walk_speed", "run_speed", "yaw_speed"},
					 difficulties, difficultyIdx, err ) ) {
				return false;
			}
			out.counts.templates++;
		}
	}

	out.loaded = true;
	return true;
}

const df3GameDesc_t* DF3_GameDesc( void )
{
	return &g_activeGameDesc;
}

void DF3_GameDesc_SetActive( const df3GameDesc_t& desc )
{
	g_activeGameDesc = desc;
}

void DF3_GameDesc_Reset( void )
{
	memset( &g_activeGameDesc, 0, sizeof( g_activeGameDesc ) );
}

const df3MovieDesc_t* DF3_FindMovieDesc( const df3GameDesc_t* desc, const char* basePath )
{
	if ( !desc || !basePath || !basePath[0] ) {
		return nullptr;
	}
	for ( int i = 0; i < desc->movieCount; ++i ) {
		if ( EqualsNoCase( desc->movies[i].path, basePath ) ) {
			return &desc->movies[i];
		}
	}
	return nullptr;
}
