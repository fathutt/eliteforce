/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/migrate/game_def.h"

#include <ctype.h>
#include <stdlib.h>

#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace df3migrate
{
namespace
{

struct RawBlock
{
	std::string name;
	std::vector<std::pair<std::string, std::string>> pairs;
};

std::string LowerAscii( const std::string& s )
{
	std::string out;
	out.reserve( s.size() );
	for ( char c : s ) {
		out += (char)tolower( (unsigned char)c );
	}
	return out;
}

// Normalise a block identifier to valid dfscript snake_case name.
std::string SanitiseId( const std::string& raw, const std::string& fallback )
{
	std::string out;
	out.reserve( raw.size() );
	for ( char c : raw ) {
		const unsigned char uc = (unsigned char)c;
		if ( ( uc >= 'a' && uc <= 'z' ) || ( uc >= '0' && uc <= '9' ) || uc == '_' || uc == '-' ) {
			out += (char)uc;
		} else if ( uc >= 'A' && uc <= 'Z' ) {
			out += (char)tolower( uc );
		} else if ( uc == ' ' || uc == '/' || uc == '\\' || uc == '.' ) {
			if ( !out.empty() && out.back() != '_' ) {
				out += '_';
			}
		}
	}
	while ( !out.empty() && out.back() == '_' ) {
		out.pop_back();
	}
	return out.empty() ? fallback : out;
}

// Sanitise a scalar value for dfscript (no {, }, (, ), #, ;, newlines).
std::string CleanValue( const std::string& raw )
{
	std::string out;
	out.reserve( raw.size() );
	bool prevSpace = false;
	for ( char c : raw ) {
		if ( c == '\r' || c == '\n' || c == '\t' || c == ' ' ) {
			if ( !out.empty() ) {
				prevSpace = true;
			}
			continue;
		}
		if ( c == '{' || c == '}' || c == '(' || c == ')' || c == '#' || c == ';' || c == ',' ) {
			continue;
		}
		if ( prevSpace ) {
			out += ' ';
			prevSpace = false;
		}
		out += c;
	}
	return out;
}

// Parse 3 whitespace-separated numbers into dfscript vector "(a, b, c)".
bool FormatVec3( const std::string& raw, std::string& out )
{
	std::istringstream iss( raw );
	std::string a, b, c;
	if ( !( iss >> a >> b >> c ) ) {
		return false;
	}
	out = "(" + a + ", " + b + ", " + c + ")";
	return true;
}

bool ToBoolYesNo( const std::string& raw, std::string& out )
{
	const std::string l = LowerAscii( CleanValue( raw ) );
	if ( l == "1" || l == "true" || l == "yes" ) {
		out = "yes";
		return true;
	}
	if ( l == "0" || l == "false" || l == "no" ) {
		out = "no";
		return true;
	}
	return false;
}

bool LooksInt( const std::string& s )
{
	if ( s.empty() ) {
		return false;
	}
	char* end = nullptr;
	(void)strtoll( s.c_str(), &end, 10 );
	return end && *end == '\0';
}

bool LooksFloat( const std::string& s )
{
	if ( s.empty() ) {
		return false;
	}
	char* end = nullptr;
	(void)strtod( s.c_str(), &end );
	return end && *end == '\0';
}

// Strip // and /* */ comments while preserving quoted strings and line breaks.
std::string StripCComments( const std::string& in )
{
	std::string out;
	out.reserve( in.size() );
	const size_t n = in.size();
	bool inQuote = false;
	for ( size_t i = 0; i < n; ) {
		if ( !inQuote && i + 1 < n && in[i] == '/' && in[i + 1] == '/' ) {
			i += 2;
			while ( i < n && in[i] != '\n' ) {
				i++;
			}
			continue;
		}
		if ( !inQuote && i + 1 < n && in[i] == '/' && in[i + 1] == '*' ) {
			i += 2;
			while ( i + 1 < n && !( in[i] == '*' && in[i + 1] == '/' ) ) {
				if ( in[i] == '\n' ) {
					out += '\n';
				}
				i++;
			}
			i = ( i + 2 <= n ) ? i + 2 : n;
			continue;
		}
		if ( in[i] == '"' ) {
			inQuote = !inQuote;
		}
		out += in[i++];
	}
	return out;
}

// Parse Q3 brace-delimited blocks: either `name { k v ... }` or unnamed `{ k v ... }`.
bool ParseBraceBlocks( const std::string& input, std::vector<RawBlock>& blocks, std::string& err )
{
	blocks.clear();
	const std::string clean = StripCComments( input );
	const size_t n = clean.size();
	size_t i = 0;

	auto skipWs = [&]() {
		while ( i < n && ( clean[i] == ' ' || clean[i] == '\t' || clean[i] == '\r' || clean[i] == '\n' ) ) {
			i++;
		}
	};

	auto readTokenOnLine = [&]( std::string& tok ) -> bool {
		while ( i < n && ( clean[i] == ' ' || clean[i] == '\t' || clean[i] == '\r' ) ) {
			i++;
		}
		if ( i >= n || clean[i] == '\n' ) {
			return false;
		}
		tok.clear();
		if ( clean[i] == '"' ) {
			i++;
			while ( i < n && clean[i] != '"' && clean[i] != '\n' ) {
				tok += clean[i++];
			}
			if ( i < n && clean[i] == '"' ) {
				i++;
			}
			return true;
		}
		if ( clean[i] == '{' || clean[i] == '}' ) {
			tok += clean[i++];
			return true;
		}
		while ( i < n && clean[i] != ' ' && clean[i] != '\t' && clean[i] != '\r' && clean[i] != '\n' &&
				clean[i] != '{' && clean[i] != '}' ) {
			tok += clean[i++];
		}
		return !tok.empty();
	};

	auto readRestOfLine = [&]() -> std::string {
		while ( i < n && ( clean[i] == ' ' || clean[i] == '\t' || clean[i] == '\r' ) ) {
			i++;
		}
		std::string val;
		while ( i < n && clean[i] != '\n' && clean[i] != '}' ) {
			if ( clean[i] == '"' ) {
				i++;
				while ( i < n && clean[i] != '"' && clean[i] != '\n' ) {
					val += clean[i++];
				}
				if ( i < n && clean[i] == '"' ) {
					i++;
				}
			} else {
				val += clean[i++];
			}
		}
		while ( !val.empty() && ( val.back() == ' ' || val.back() == '\t' || val.back() == '\r' ) ) {
			val.pop_back();
		}
		return val;
	};

	while ( true ) {
		skipWs();
		if ( i >= n ) {
			break;
		}
		RawBlock blk;
		if ( clean[i] != '{' ) {
			std::string head;
			if ( !readTokenOnLine( head ) ) {
				break;
			}
			blk.name = head;
			skipWs();
		}
		if ( i >= n || clean[i] != '{' ) {
			// Skip stray top-level directive tokens (e.g. WEAPONS_DATA_BEGIN / WEAPONS_DATA_END).
			continue;
		}
		i++; // consume '{'
		int depth = 1;
		while ( i < n && depth > 0 ) {
			skipWs();
			if ( i >= n ) {
				err = "unclosed `{` block `" + blk.name + "`";
				return false;
			}
			if ( clean[i] == '}' ) {
				i++;
				depth--;
				break;
			}
			if ( clean[i] == '{' ) {
				i++;
				depth++;
				continue;
			}
			std::string key;
			if ( !readTokenOnLine( key ) ) {
				if ( i < n && clean[i] == '\n' ) {
					i++;
				}
				continue;
			}
			if ( key == "}" ) {
				depth--;
				break;
			}
			const std::string val = readRestOfLine();
			if ( depth == 1 && !val.empty() ) {
				blk.pairs.emplace_back( LowerAscii( key ), val );
			}
		}
		if ( depth != 0 ) {
			err = "unclosed `{` block `" + blk.name + "`";
			return false;
		}
		if ( !blk.pairs.empty() ) {
			blocks.push_back( std::move( blk ) );
		}
	}
	return true;
}

// Helper to emit a block with deduplicated keys in deterministic insertion order.
struct BlockWriter
{
	std::vector<std::pair<std::string, std::string>> entries;
	std::map<std::string, size_t> index;

	void Set( const std::string& key, const std::string& val )
	{
		if ( val.empty() ) {
			return;
		}
		auto it = index.find( key );
		if ( it != index.end() ) {
			entries[it->second].second = val;
		} else {
			index[key] = entries.size();
			entries.emplace_back( key, val );
		}
	}

	bool Has( const std::string& key ) const
	{
		return index.find( key ) != index.end();
	}

	void Emit( std::string& out, const std::string& name ) const
	{
		out += "\t" + name + " {\n";
		for ( const auto& kv : entries ) {
			out += "\t\t" + kv.first + ": " + kv.second + "\n";
		}
		out += "\t}\n";
	}
};

std::string UniqueName( std::set<std::string>& used, const std::string& base )
{
	if ( used.insert( base ).second ) {
		return base;
	}
	for ( int k = 2;; ++k ) {
		std::string cand = base + "_" + std::to_string( k );
		if ( used.insert( cand ).second ) {
			return cand;
		}
	}
}

} // namespace

static std::string MapAmmoTypeToken( const std::string& raw )
{
	static const char* const kAmmoNames[] = {
		"ammo_none",
		"ammo_force",
		"ammo_blaster",
		"ammo_powercell",
		"ammo_metal_bolts",
		"ammo_rockets",
		"ammo_emplaced",
		"ammo_thermal",
		"ammo_tripmine",
		"ammo_detpack",
	};
	if ( LooksInt( raw ) ) {
		const int idx = std::atoi( raw.c_str() );
		if ( idx >= 0 && idx < static_cast<int>( sizeof( kAmmoNames ) / sizeof( kAmmoNames[0] ) ) ) {
			return kAmmoNames[idx];
		}
	}
	return LowerAscii( raw );
}

bool ConvertWeaponsDatToDfscript( const std::string& input, std::string& out, std::string& err )
{
	std::vector<RawBlock> blocks;
	if ( !ParseBraceBlocks( input, blocks, err ) ) {
		return false;
	}
	std::string weaponsBody;
	std::string ammoBody;
	std::set<std::string> usedWeapons;
	std::set<std::string> usedAmmo;
	int wIdx = 0;
	int aIdx = 0;
	for ( const RawBlock& blk : blocks ) {
		BlockWriter w;
		std::string blockId = blk.name;
		bool isAmmoBlock = false;
		std::string ammoSlot;
		std::string ammoMax;
		std::string ammoIcon;
		for ( const auto& kv : blk.pairs ) {
			const std::string& k = kv.first;
			const std::string v = CleanValue( kv.second );
			if ( k == "weapontype" ) {
				w.Set( "slot", LowerAscii( v ) );
				if ( blockId.empty() ) {
					blockId = v;
				}
			} else if ( k == "weaponclass" ) {
				const std::string lv = LowerAscii( v );
				if ( lv.rfind( "wp_", 0 ) == 0 ) {
					w.Set( "slot", lv );
					if ( blockId.empty() ) {
						blockId = v;
					}
				} else {
					w.Set( "classname", v );
				}
			} else if ( k == "classname" ) {
				w.Set( "classname", v );
			} else if ( k == "weaponmodel" ) {
				w.Set( "model", v );
			} else if ( k == "weaponicon" ) {
				w.Set( "icon", v );
			} else if ( k == "ammotype" || k == "ammoindex" ) {
				w.Set( "ammo", MapAmmoTypeToken( v ) );
			} else if ( k == "ammo" ) {
				const std::string lv = LowerAscii( v );
				if ( !w.Has( "slot" ) && lv.rfind( "ammo_", 0 ) == 0 ) {
					isAmmoBlock = true;
					ammoSlot = lv;
					if ( blockId.empty() ) {
						blockId = lv;
					}
				} else {
					w.Set( "ammo", MapAmmoTypeToken( v ) );
				}
			} else if ( ( k == "ammolowcount" || k == "ammolowcnt" || k == "ammolow" ) && LooksInt( v ) ) {
				w.Set( "ammo_low", v );
			} else if ( k == "ammomax" && LooksInt( v ) ) {
				if ( isAmmoBlock ) {
					ammoMax = v;
				} else {
					w.Set( "ammo_max", v );
				}
			} else if ( k == "ammoicon" ) {
				if ( isAmmoBlock ) {
					ammoIcon = v;
				} else {
					w.Set( "ammo_icon", v );
				}
			} else if ( k == "energypershot" && LooksInt( v ) ) {
				w.Set( "energy_per_shot", v );
			} else if ( k == "firetime" && LooksInt( v ) ) {
				w.Set( "fire_time", v );
			} else if ( k == "range" && LooksInt( v ) ) {
				w.Set( "range", v );
			} else if ( k == "damage" && LooksInt( v ) ) {
				w.Set( "damage", v );
			} else if ( k == "splashdamage" && LooksInt( v ) ) {
				w.Set( "splash_damage", v );
			} else if ( k == "splashradius" && ( LooksInt( v ) || LooksFloat( v ) ) ) {
				w.Set( "splash_radius", v );
			} else if ( k == "altenergypershot" && LooksInt( v ) ) {
				w.Set( "alt_energy_per_shot", v );
			} else if ( k == "altfiretime" && LooksInt( v ) ) {
				w.Set( "alt_fire_time", v );
			} else if ( k == "altrange" && LooksInt( v ) ) {
				w.Set( "alt_range", v );
			} else if ( k == "altdamage" && LooksInt( v ) ) {
				w.Set( "alt_damage", v );
			} else if ( k == "altsplashdamage" && LooksInt( v ) ) {
				w.Set( "alt_splash_damage", v );
			} else if ( k == "altsplashradius" && ( LooksInt( v ) || LooksFloat( v ) ) ) {
				w.Set( "alt_splash_radius", v );
			} else if ( k == "barrelcount" && LooksInt( v ) ) {
				w.Set( "barrels", v );
			} else if ( k == "selectsound" || k == "selectsnd" ) {
				w.Set( "select_sound", v );
			} else if ( k == "firingsound" || k == "firingsnd" || k == "firesound" ) {
				w.Set( "fire_sound", v );
			} else if ( k == "altfiringsound" || k == "altfiringsnd" || k == "altfiresound" ) {
				w.Set( "alt_fire_sound", v );
			} else if ( k == "stopsound" || k == "stopsnd" ) {
				w.Set( "stop_sound", v );
			} else if ( k == "chargesound" || k == "chargesnd" ) {
				w.Set( "charge_sound", v );
			} else if ( k == "altchargesound" || k == "altchargesnd" ) {
				w.Set( "alt_charge_sound", v );
			} else if ( k == "missilemodel" || k == "missilename" ) {
				w.Set( "missile_model", v );
			} else if ( k == "altmissilemodel" || k == "altmissilename" ) {
				w.Set( "alt_missile_model", v );
			} else if ( k == "missilesound" ) {
				w.Set( "missile_sound", v );
			} else if ( k == "altmissilesound" ) {
				w.Set( "alt_missile_sound", v );
			} else if ( k == "missilehitsound" ) {
				w.Set( "missile_hit_sound", v );
			} else if ( k == "altmissilehitsound" ) {
				w.Set( "alt_missile_hit_sound", v );
			} else if ( k == "missilelight" && LooksInt( v ) ) {
				w.Set( "missile_light", v );
			} else if ( k == "altmissilelight" && LooksInt( v ) ) {
				w.Set( "alt_missile_light", v );
			} else if ( k == "missilelightcolor" ) {
				std::string vec;
				if ( FormatVec3( kv.second, vec ) ) {
					w.Set( "missile_light_color", vec );
				}
			} else if ( k == "altmissilelightcolor" ) {
				std::string vec;
				if ( FormatVec3( kv.second, vec ) ) {
					w.Set( "alt_missile_light_color", vec );
				}
			} else if ( k == "muzzleeffect" ) {
				w.Set( "muzzle_effect", v );
			} else if ( k == "altmuzzleeffect" ) {
				w.Set( "alt_muzzle_effect", v );
			} else if ( k == "missilefuncname" || k == "funcname" ) {
				w.Set( "func", v );
			} else if ( k == "altmissilefuncname" || k == "altfuncname" ) {
				w.Set( "alt_func", v );
			}
		}
		if ( isAmmoBlock && !w.Has( "slot" ) ) {
			BlockWriter aw;
			aw.Set( "slot", ammoSlot );
			aw.Set( "max", ammoMax.empty() ? "0" : ammoMax );
			if ( !ammoIcon.empty() ) {
				aw.Set( "icon", ammoIcon );
			}
			const std::string name = UniqueName( usedAmmo, SanitiseId( ammoSlot, "ammo_" + std::to_string( ++aIdx ) ) );
			aw.Emit( ammoBody, name );
			continue;
		}
		if ( !w.Has( "slot" ) ) {
			continue;
		}
		if ( !w.Has( "ammo" ) ) {
			w.Set( "ammo", "ammo_none" );
		}
		if ( !w.Has( "fire_time" ) ) {
			w.Set( "fire_time", "0" );
		}
		if ( !w.Has( "damage" ) ) {
			w.Set( "damage", "0" );
		}
		const std::string name = UniqueName( usedWeapons, SanitiseId( blockId, "weapon_" + std::to_string( ++wIdx ) ) );
		w.Emit( weaponsBody, name );
	}
	out = "@version 1\n@kind data\n\nweapons {\n" + weaponsBody + "}\n";
	if ( !ammoBody.empty() ) {
		out += "\nammo {\n" + ammoBody + "}\n";
	}
	return true;
}

bool ConvertItemsDatToDfscript( const std::string& input, std::string& out, std::string& err )
{
	std::vector<RawBlock> blocks;
	if ( !ParseBraceBlocks( input, blocks, err ) ) {
		return false;
	}
	out = "@version 1\n@kind data\n\nitems {\n";
	std::set<std::string> used;
	int idx = 0;
	for ( const RawBlock& blk : blocks ) {
		BlockWriter w;
		std::string blockId = blk.name;
		for ( const auto& kv : blk.pairs ) {
			const std::string& k = kv.first;
			const std::string v = CleanValue( kv.second );
			if ( k == "itemname" ) {
				w.Set( "slot", LowerAscii( v ) );
				if ( blockId.empty() ) {
					blockId = v;
				}
			} else if ( k == "classname" ) {
				w.Set( "classname", v );
			} else if ( k == "type" ) {
				w.Set( "kind", LowerAscii( v ) );
			} else if ( k == "tag" ) {
				w.Set( "tag", LowerAscii( v ) );
			} else if ( k == "count" && LooksInt( v ) ) {
				w.Set( "count", v );
			} else if ( k == "min" ) {
				std::string vec;
				if ( FormatVec3( kv.second, vec ) ) {
					w.Set( "min", vec );
				}
			} else if ( k == "max" ) {
				std::string vec;
				if ( FormatVec3( kv.second, vec ) ) {
					w.Set( "max", vec );
				}
			} else if ( k == "icon" ) {
				w.Set( "icon", v );
			} else if ( k == "pickupsound" ) {
				w.Set( "pickup_sound", v );
			} else if ( k == "worldmodel" ) {
				w.Set( "world_model", v );
			}
		}
		if ( !w.Has( "classname" ) || !w.Has( "kind" ) || !w.Has( "tag" ) ) {
			continue;
		}
		const std::string name = UniqueName( used, SanitiseId( blockId, "item_" + std::to_string( ++idx ) ) );
		w.Emit( out, name );
	}
	out += "}\n";
	return true;
}

bool ConvertSabersToDfscript( const std::string& input, std::string& out, std::string& err )
{
	std::vector<RawBlock> blocks;
	if ( !ParseBraceBlocks( input, blocks, err ) ) {
		return false;
	}
	out = "@version 1\n@kind data\n\nsabers {\n";
	std::set<std::string> used;
	int idx = 0;
	for ( const RawBlock& blk : blocks ) {
		BlockWriter w;
		for ( const auto& kv : blk.pairs ) {
			const std::string& k = kv.first;
			const std::string v = CleanValue( kv.second );
			if ( k == "name" ) {
				w.Set( "name", v );
			} else if ( k == "sabertype" ) {
				w.Set( "type", LowerAscii( v ) );
			} else if ( k == "sabermodel" ) {
				w.Set( "model", v );
			} else if ( k == "customskin" ) {
				w.Set( "custom_skin", v );
			} else if ( k == "soundon" ) {
				w.Set( "sound_on", v );
			} else if ( k == "soundloop" ) {
				w.Set( "sound_loop", v );
			} else if ( k == "soundoff" ) {
				w.Set( "sound_off", v );
			} else if ( k == "numblades" && LooksInt( v ) ) {
				w.Set( "blades", v );
			} else if ( k == "saberlength" && LooksFloat( v ) ) {
				w.Set( "blade_length", v );
			} else if ( k.size() == 12 && k.rfind( "saberlength", 0 ) == 0 && k[11] >= '2' && k[11] <= '8' && LooksFloat( v ) ) {
				w.Set( std::string( "blade_length_" ) + k[11], v );
			} else if ( k == "saberradius" && LooksFloat( v ) ) {
				w.Set( "blade_radius", v );
			} else if ( k.size() == 12 && k.rfind( "saberradius", 0 ) == 0 && k[11] >= '2' && k[11] <= '8' && LooksFloat( v ) ) {
				w.Set( std::string( "blade_radius_" ) + k[11], v );
			} else if ( k == "sabercolor" ) {
				w.Set( "blade_color", LowerAscii( v ) );
			} else if ( k.size() == 11 && k.rfind( "sabercolor", 0 ) == 0 && k[10] >= '2' && k[10] <= '8' ) {
				w.Set( std::string( "blade_color_" ) + k[10], LowerAscii( v ) );
			} else if ( k == "noblade" ) {
				std::string b;
				if ( ToBoolYesNo( kv.second, b ) ) w.Set( "no_blade", b );
			} else if ( k.size() == 8 && k.rfind( "noblade", 0 ) == 0 && k[7] >= '2' && k[7] <= '8' ) {
				std::string b;
				if ( ToBoolYesNo( kv.second, b ) ) w.Set( std::string( "no_blade_" ) + k[7], b );
			} else if ( k == "saberstyle" || k == "saberstylelearned" ) {
				w.Set( "styles_allowed", LowerAscii( v ) );
			} else if ( k == "saberstyleforbidden" ) {
				w.Set( "styles_forbidden", LowerAscii( v ) );
			} else if ( k == "singlebladestyle" ) {
				w.Set( "single_blade_style", LowerAscii( v ) );
			} else if ( k == "singlebladethrowable" ) {
				std::string b;
				if ( ToBoolYesNo( kv.second, b ) ) w.Set( "single_blade_throwable", b );
			} else if ( k == "brokensaber1" ) {
				w.Set( "broken_saber_1", v );
			} else if ( k == "brokensaber2" ) {
				w.Set( "broken_saber_2", v );
			} else if ( k == "maxchain" && LooksInt( v ) ) {
				w.Set( "max_chain", v );
			} else if ( k == "lockbonus" && LooksInt( v ) ) {
				w.Set( "lock_bonus", v );
			} else if ( k == "parrybonus" && LooksInt( v ) ) {
				w.Set( "parry_bonus", v );
			} else if ( k == "breakparrybonus" && LooksInt( v ) ) {
				w.Set( "break_parry_bonus", v );
			} else if ( k == "disarmbonus" && LooksInt( v ) ) {
				w.Set( "disarm_bonus", v );
			} else if ( k == "damagescale" && LooksFloat( v ) ) {
				w.Set( "damage_scale", v );
			} else if ( k == "knockbackscale" && LooksFloat( v ) ) {
				w.Set( "knockback_scale", v );
			} else if ( k == "throwable" ) {
				std::string b;
				if ( ToBoolYesNo( kv.second, b ) ) w.Set( "throwable", b );
			} else if ( k == "twohanded" ) {
				std::string b;
				if ( ToBoolYesNo( kv.second, b ) ) w.Set( "two_handed", b );
			} else if ( k == "disarmable" ) {
				std::string b;
				if ( ToBoolYesNo( kv.second, b ) ) w.Set( "disarmable", b );
			} else if ( k == "lockable" ) {
				std::string b;
				if ( ToBoolYesNo( kv.second, b ) ) w.Set( "lockable", b );
			} else if ( k == "blocking" ) {
				std::string b;
				if ( ToBoolYesNo( kv.second, b ) ) w.Set( "blocking", b );
			} else if ( k == "notinmp" ) {
				std::string b;
				if ( ToBoolYesNo( kv.second, b ) ) w.Set( "not_in_mp", b );
			}
		}
		if ( !w.Has( "model" ) && !w.Has( "type" ) ) {
			continue;
		}
		if ( !w.Has( "model" ) ) {
			w.Set( "model", "none" );
		}
		if ( !w.Has( "blades" ) ) {
			w.Set( "blades", "1" );
		}
		const std::string name = UniqueName( used, SanitiseId( blk.name, "saber_" + std::to_string( ++idx ) ) );
		w.Emit( out, name );
	}
	out += "}\n";
	return true;
}

bool ConvertVehiclesToDfscript( const std::string& input, std::string& out, std::string& err )
{
	std::vector<RawBlock> blocks;
	if ( !ParseBraceBlocks( input, blocks, err ) ) {
		return false;
	}
	out = "@version 1\n@kind data\n\nvehicles {\n";
	std::set<std::string> used;
	int idx = 0;
	for ( const RawBlock& blk : blocks ) {
		BlockWriter w;
		std::string blockId = blk.name;
		for ( const auto& kv : blk.pairs ) {
			const std::string& k = kv.first;
			const std::string v = CleanValue( kv.second );
			if ( k == "name" ) {
				w.Set( "name", v );
				if ( blockId.empty() ) {
					blockId = v;
				}
			} else if ( k == "type" ) {
				w.Set( "type", LowerAscii( v ) );
			} else if ( k == "model" ) {
				w.Set( "model", v );
			} else if ( k == "skin" ) {
				w.Set( "skin", v );
			} else if ( k == "npc" ) {
				w.Set( "npc", v );
			} else if ( k == "speedmax" && LooksFloat( v ) ) {
				w.Set( "speed_max", v );
			} else if ( k == "speedmin" && LooksFloat( v ) ) {
				w.Set( "speed_min", v );
			} else if ( k == "acceleration" && LooksFloat( v ) ) {
				w.Set( "acceleration", v );
			} else if ( k == "decelidle" && LooksFloat( v ) ) {
				w.Set( "deceleration", v );
			} else if ( k == "strafeperc" && LooksFloat( v ) ) {
				w.Set( "strafe_perc", v );
			} else if ( k == "turningspeed" && LooksFloat( v ) ) {
				w.Set( "turning_speed", v );
			} else if ( k == "hoverheight" && LooksFloat( v ) ) {
				w.Set( "hover_height", v );
			} else if ( k == "hoverstrength" && LooksFloat( v ) ) {
				w.Set( "hover_strength", v );
			} else if ( k == "mass" && LooksInt( v ) ) {
				w.Set( "mass", v );
			} else if ( ( k == "armor" || k == "health" ) && LooksInt( v ) ) {
				w.Set( "health", v );
			} else if ( k == "shields" && LooksInt( v ) ) {
				w.Set( "shields", v );
			} else if ( k == "width" && LooksInt( v ) ) {
				w.Set( "width", v );
			} else if ( k == "height" && LooksInt( v ) ) {
				w.Set( "height", v );
			} else if ( k == "camerarange" && LooksFloat( v ) ) {
				w.Set( "camera_range", v );
			} else if ( k == "camerapitch" && LooksFloat( v ) ) {
				w.Set( "camera_pitch", v );
			} else if ( k == "weap1" ) {
				w.Set( "weapon_1", LowerAscii( v ) );
			} else if ( k == "weap2" ) {
				w.Set( "weapon_2", LowerAscii( v ) );
			} else if ( k == "soundon" ) {
				w.Set( "sound_on", v );
			} else if ( k == "soundoff" ) {
				w.Set( "sound_off", v );
			} else if ( k == "soundloop" ) {
				w.Set( "sound_loop", v );
			}
		}
		if ( !w.Has( "type" ) || !w.Has( "model" ) ) {
			continue;
		}
		if ( !w.Has( "speed_max" ) ) {
			w.Set( "speed_max", "0" );
		}
		const std::string name = UniqueName( used, SanitiseId( blockId, "vehicle_" + std::to_string( ++idx ) ) );
		w.Emit( out, name );
	}
	out += "}\n";
	return true;
}

bool ConvertVehicleWeaponsToDfscript( const std::string& input, std::string& out, std::string& err )
{
	std::vector<RawBlock> blocks;
	if ( !ParseBraceBlocks( input, blocks, err ) ) {
		return false;
	}
	out = "@version 1\n@kind data\n\nvehicle_weapons {\n";
	std::set<std::string> used;
	int idx = 0;
	for ( const RawBlock& blk : blocks ) {
		BlockWriter w;
		std::string blockId = blk.name;
		for ( const auto& kv : blk.pairs ) {
			const std::string& k = kv.first;
			const std::string v = CleanValue( kv.second );
			if ( k == "name" ) {
				w.Set( "name", v );
				if ( blockId.empty() ) {
					blockId = v;
				}
			} else if ( k == "projectile" ) {
				std::string b;
				if ( ToBoolYesNo( kv.second, b ) ) {
					w.Set( "is_projectile", b );
				}
			} else if ( k == "hasgravity" ) {
				std::string b;
				if ( ToBoolYesNo( kv.second, b ) ) {
					w.Set( "has_gravity", b );
				}
			} else if ( k == "damage" && LooksInt( v ) ) {
				w.Set( "damage", v );
			} else if ( k == "splashdamage" && LooksInt( v ) ) {
				w.Set( "splash_damage", v );
			} else if ( k == "splashradius" && LooksInt( v ) ) {
				w.Set( "splash_radius", v );
			} else if ( k == "speed" && LooksFloat( v ) ) {
				w.Set( "speed", v );
			} else if ( k == "ammopershot" && LooksInt( v ) ) {
				w.Set( "ammo_per_shot", v );
			} else if ( k == "delay" && LooksInt( v ) ) {
				w.Set( "delay", v );
			} else if ( k == "muzzlefx" ) {
				w.Set( "muzzle_fx", v );
			} else if ( k == "shotfx" ) {
				w.Set( "shot_fx", v );
			} else if ( k == "impactfx" ) {
				w.Set( "impact_fx", v );
			}
		}
		if ( !w.Has( "name" ) ) {
			w.Set( "name", blockId );
		}
		if ( !w.Has( "damage" ) ) {
			w.Set( "damage", "0" );
		}
		if ( !w.Has( "speed" ) ) {
			w.Set( "speed", "0" );
		}
		const std::string name = UniqueName( used, SanitiseId( blockId, "vwp_" + std::to_string( ++idx ) ) );
		w.Emit( out, name );
	}
	out += "}\n";
	return true;
}

bool ConvertActorsToDfscript( const std::string& input, std::string& out, std::string& err )
{
	std::vector<RawBlock> blocks;
	if ( !ParseBraceBlocks( input, blocks, err ) ) {
		return false;
	}
	out = "@version 1\n@kind data\n\ntemplates {\n";
	std::set<std::string> used;
	int idx = 0;
	for ( const RawBlock& blk : blocks ) {
		BlockWriter w;
		for ( const auto& kv : blk.pairs ) {
			const std::string& k = kv.first;
			const std::string v = CleanValue( kv.second );
			if ( k == "class" ) {
				w.Set( "class", LowerAscii( v ) );
			} else if ( k == "playermodel" ) {
				w.Set( "model", v );
			} else if ( k == "customrgba" || k == "skin" ) {
				if ( k == "skin" ) {
					w.Set( "skin", v );
				}
			} else if ( k == "weapon" ) {
				w.Set( "weapon", LowerAscii( v ) );
			} else if ( k == "saber" ) {
				w.Set( "saber", v );
			} else if ( k == "saber2" ) {
				w.Set( "saber_2", v );
			} else if ( k == "sabercolor" ) {
				w.Set( "saber_color", LowerAscii( v ) );
			} else if ( k == "saberstyle" ) {
				w.Set( "saber_style", LowerAscii( v ) );
			} else if ( k == "playerteam" ) {
				w.Set( "player_team", LowerAscii( v ) );
			} else if ( k == "enemyteam" ) {
				w.Set( "enemy_team", LowerAscii( v ) );
			} else if ( k == "health" && LooksInt( v ) ) {
				w.Set( "health", v );
			} else if ( k == "armor" && LooksInt( v ) ) {
				w.Set( "armor", v );
			} else if ( k == "scale" && LooksInt( v ) ) {
				w.Set( "scale", v );
			} else if ( k == "width" && LooksInt( v ) ) {
				w.Set( "width", v );
			} else if ( k == "height" && LooksInt( v ) ) {
				w.Set( "height", v );
			} else if ( k == "speed" && LooksFloat( v ) ) {
				w.Set( "speed", v );
			} else if ( k == "walkspeed" && LooksFloat( v ) ) {
				w.Set( "walk_speed", v );
			} else if ( k == "runspeed" && LooksFloat( v ) ) {
				w.Set( "run_speed", v );
			} else if ( k == "yawspeed" && LooksFloat( v ) ) {
				w.Set( "yaw_speed", v );
			} else if ( k == "reactions" && LooksInt( v ) ) {
				w.Set( "reactions", v );
			} else if ( k == "aim" && LooksInt( v ) ) {
				w.Set( "aim", v );
			} else if ( k == "aggression" && LooksInt( v ) ) {
				w.Set( "aggression", v );
			} else if ( k == "evasion" && LooksInt( v ) ) {
				w.Set( "evasion", v );
			} else if ( k == "intelligence" && LooksInt( v ) ) {
				w.Set( "intelligence", v );
			} else if ( k == "vigilance" && LooksInt( v ) ) {
				w.Set( "vigilance", v );
			} else if ( k == "visrange" && LooksInt( v ) ) {
				w.Set( "visrange", v );
			} else if ( k == "earshot" && LooksInt( v ) ) {
				w.Set( "earshot", v );
			} else if ( k == "rank" ) {
				w.Set( "rank", LowerAscii( v ) );
			} else if ( k == "soundset" ) {
				w.Set( "sound_set", v );
			}
		}
		if ( !w.Has( "class" ) || !w.Has( "model" ) ) {
			continue;
		}
		if ( !w.Has( "health" ) ) {
			w.Set( "health", "100" );
		}
		const std::string name = UniqueName( used, SanitiseId( blk.name, "actor_" + std::to_string( ++idx ) ) );
		w.Emit( out, name );
	}
	out += "}\n";
	return true;
}

} // namespace df3migrate
