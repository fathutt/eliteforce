/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

// FMT-17: Pure C++20 direct .dfscript parsers for items.dfscript and
// weapons.dfscript (weapons + ammo sections). Zero COM_ParseExt or
// CGenericParser2 dependencies; unit-tested directly in item_weapon_load_test.

#include "core/dfscript.h"

#include <cctype>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace df3::tables {

struct ItemRecord {
	std::string slot;         // ITM_* name (from `slot` or block name)
	std::string classname;
	std::string kind;         // IT_*
	std::string tag;          // WP_* / AMMO_* / INV_*
	std::string worldModel;
	std::string icon;
	std::string pickupSound;
	bool hasCount = false;
	int count = 0;
	bool hasMin = false;
	float mins[3] = { -16.0f, -16.0f, -2.0f };
	bool hasMax = false;
	float maxs[3] = { 16.0f, 16.0f, 16.0f };
};

struct WeaponRecord {
	std::string slot;         // WP_* (from `slot` or block name)
	std::string classname;
	std::string model;
	std::string icon;
	std::string ammo;         // AMMO_* or integer string
	std::string selectSound;
	std::string fireSound;
	std::string altFireSound;
	std::string stopSound;
	std::string chargeSound;
	std::string altChargeSound;
	std::string missileModel;
	std::string altMissileModel;
	std::string missileSound;
	std::string altMissileSound;
	std::string missileHitSound;
	std::string altMissileHitSound;
	std::string muzzleEffect;
	std::string altMuzzleEffect;
	std::string func;
	std::string altFunc;

	bool hasAmmoLow = false;        int ammoLow = 0;
	bool hasEnergyPerShot = false;  int energyPerShot = 0;
	bool hasFireTime = false;       int fireTime = 0;
	bool hasRange = false;          int range = 0;
	bool hasAltEnergyPerShot = false; int altEnergyPerShot = 0;
	bool hasAltFireTime = false;    int altFireTime = 0;
	bool hasAltRange = false;       int altRange = 0;
	bool hasBarrels = false;        int barrels = 0;
	bool hasMissileLight = false;   float missileLight = 0.0f;
	bool hasAltMissileLight = false; float altMissileLight = 0.0f;
	bool hasMissileLightColor = false; float missileLightColor[3] = { 0, 0, 0 };
	bool hasAltMissileLightColor = false; float altMissileLightColor[3] = { 0, 0, 0 };

	bool hasDamage = false;          int damage = 0;
	bool hasAltDamage = false;       int altDamage = 0;
	bool hasSplashDamage = false;    int splashDamage = 0;
	bool hasSplashRadius = false;    float splashRadius = 0.0f;
	bool hasAltSplashDamage = false; int altSplashDamage = 0;
	bool hasAltSplashRadius = false; float altSplashRadius = 0.0f;
};

struct AmmoRecord {
	std::string slot; // AMMO_* (from `slot` or block name)
	std::string icon;
	bool hasMax = false;
	int max = 0;
};

inline bool ReadFloat( const dfscript::Node& node, float& out, std::string& err )
{
	double d = 0.0;
	if ( !dfscript::Float( node, d, err ) ) {
		return false;
	}
	out = static_cast<float>( d );
	return true;
}

inline bool ReadVec3( const dfscript::Node& node, float out[3], std::string& err )
{
	double d[3] = { 0.0, 0.0, 0.0 };
	if ( !dfscript::Vector3( node, d, err ) ) {
		return false;
	}
	out[0] = static_cast<float>( d[0] );
	out[1] = static_cast<float>( d[1] );
	out[2] = static_cast<float>( d[2] );
	return true;
}

inline bool ReadScalarText( const dfscript::Node& node, std::string& out, std::string& err )
{
	if ( node.bBlock || node.items.size() != 1 || node.items[0].bVector ) {
		err = node.Where() + ": `" + node.name + "` expects a single string/word value";
		return false;
	}
	out = node.items[0].text;
	return true;
}

inline bool ParseItemsDfscript( const char* text, size_t len, const std::string& sourceName,
                                std::vector<ItemRecord>& out, std::string& err )
{
	out.clear();
	dfscript::File file;
	if ( !dfscript::Parse( text, len, sourceName, file, err ) ) {
		return false;
	}
	if ( file.kind != dfscript::Kind::Data ) {
		err = sourceName + ": expected `@kind data`";
		return false;
	}
	const dfscript::Node* pItems = nullptr;
	for ( const dfscript::Node& sec : file.sections ) {
		if ( sec.name == "items" ) {
			pItems = &sec;
			break;
		}
	}
	if ( !pItems ) {
		err = sourceName + ": missing `items` section";
		return false;
	}

	for ( const dfscript::Node& obj : pItems->kids ) {
		if ( !obj.bBlock ) {
			err = obj.Where() + ": expected item block";
			return false;
		}
		if ( obj.IsBase() ) {
			continue;
		}
		ItemRecord rec;
		rec.slot = obj.name;
		for ( const dfscript::Node& kv : obj.kids ) {
			const std::string& k = kv.name;
			if ( k == "slot" ) {
				if ( !ReadScalarText( kv, rec.slot, err ) ) return false;
			} else if ( k == "classname" ) {
				if ( !ReadScalarText( kv, rec.classname, err ) ) return false;
			} else if ( k == "kind" ) {
				if ( !ReadScalarText( kv, rec.kind, err ) ) return false;
			} else if ( k == "tag" ) {
				if ( !ReadScalarText( kv, rec.tag, err ) ) return false;
			} else if ( k == "world_model" ) {
				if ( !ReadScalarText( kv, rec.worldModel, err ) ) return false;
			} else if ( k == "icon" ) {
				if ( !ReadScalarText( kv, rec.icon, err ) ) return false;
			} else if ( k == "pickup_sound" ) {
				if ( !ReadScalarText( kv, rec.pickupSound, err ) ) return false;
			} else if ( k == "count" ) {
				if ( !dfscript::Int( kv, rec.count, err ) ) return false;
				rec.hasCount = true;
			} else if ( k == "min" ) {
				if ( !ReadVec3( kv, rec.mins, err ) ) return false;
				rec.hasMin = true;
			} else if ( k == "max" ) {
				if ( !ReadVec3( kv, rec.maxs, err ) ) return false;
				rec.hasMax = true;
			}
		}
		out.push_back( std::move( rec ) );
	}
	return true;
}

inline bool ParseWeaponsDfscript( const char* text, size_t len, const std::string& sourceName,
                                  std::vector<WeaponRecord>& outWeapons,
                                  std::vector<AmmoRecord>& outAmmo,
                                  std::string& err )
{
	outWeapons.clear();
	outAmmo.clear();
	dfscript::File file;
	if ( !dfscript::Parse( text, len, sourceName, file, err ) ) {
		return false;
	}
	if ( file.kind != dfscript::Kind::Data ) {
		err = sourceName + ": expected `@kind data`";
		return false;
	}

	const dfscript::Node* pWeapons = nullptr;
	const dfscript::Node* pAmmo = nullptr;
	for ( const dfscript::Node& sec : file.sections ) {
		if ( sec.name == "weapons" ) {
			pWeapons = &sec;
		} else if ( sec.name == "ammo" ) {
			pAmmo = &sec;
		}
	}
	if ( !pWeapons ) {
		err = sourceName + ": missing `weapons` section";
		return false;
	}

	for ( const dfscript::Node& obj : pWeapons->kids ) {
		if ( !obj.bBlock ) {
			err = obj.Where() + ": expected weapon block";
			return false;
		}
		if ( obj.IsBase() ) {
			continue;
		}
		WeaponRecord rec;
		rec.slot = obj.name;
		for ( const dfscript::Node& kv : obj.kids ) {
			const std::string& k = kv.name;
			if ( k == "slot" ) {
				if ( !ReadScalarText( kv, rec.slot, err ) ) return false;
			} else if ( k == "classname" ) {
				if ( !ReadScalarText( kv, rec.classname, err ) ) return false;
			} else if ( k == "model" ) {
				if ( !ReadScalarText( kv, rec.model, err ) ) return false;
			} else if ( k == "icon" ) {
				if ( !ReadScalarText( kv, rec.icon, err ) ) return false;
			} else if ( k == "ammo" ) {
				if ( !ReadScalarText( kv, rec.ammo, err ) ) return false;
			} else if ( k == "ammo_low" ) {
				if ( !dfscript::Int( kv, rec.ammoLow, err ) ) return false;
				rec.hasAmmoLow = true;
			} else if ( k == "energy_per_shot" ) {
				if ( !dfscript::Int( kv, rec.energyPerShot, err ) ) return false;
				rec.hasEnergyPerShot = true;
			} else if ( k == "fire_time" ) {
				if ( !dfscript::Int( kv, rec.fireTime, err ) ) return false;
				rec.hasFireTime = true;
			} else if ( k == "range" ) {
				if ( !dfscript::Int( kv, rec.range, err ) ) return false;
				rec.hasRange = true;
			} else if ( k == "alt_energy_per_shot" ) {
				if ( !dfscript::Int( kv, rec.altEnergyPerShot, err ) ) return false;
				rec.hasAltEnergyPerShot = true;
			} else if ( k == "alt_fire_time" ) {
				if ( !dfscript::Int( kv, rec.altFireTime, err ) ) return false;
				rec.hasAltFireTime = true;
			} else if ( k == "alt_range" ) {
				if ( !dfscript::Int( kv, rec.altRange, err ) ) return false;
				rec.hasAltRange = true;
			} else if ( k == "barrels" ) {
				if ( !dfscript::Int( kv, rec.barrels, err ) ) return false;
				rec.hasBarrels = true;
			} else if ( k == "select_sound" ) {
				if ( !ReadScalarText( kv, rec.selectSound, err ) ) return false;
			} else if ( k == "fire_sound" ) {
				if ( !ReadScalarText( kv, rec.fireSound, err ) ) return false;
			} else if ( k == "alt_fire_sound" ) {
				if ( !ReadScalarText( kv, rec.altFireSound, err ) ) return false;
			} else if ( k == "stop_sound" ) {
				if ( !ReadScalarText( kv, rec.stopSound, err ) ) return false;
			} else if ( k == "charge_sound" ) {
				if ( !ReadScalarText( kv, rec.chargeSound, err ) ) return false;
			} else if ( k == "alt_charge_sound" ) {
				if ( !ReadScalarText( kv, rec.altChargeSound, err ) ) return false;
			} else if ( k == "missile_model" ) {
				if ( !ReadScalarText( kv, rec.missileModel, err ) ) return false;
			} else if ( k == "alt_missile_model" ) {
				if ( !ReadScalarText( kv, rec.altMissileModel, err ) ) return false;
			} else if ( k == "missile_sound" ) {
				if ( !ReadScalarText( kv, rec.missileSound, err ) ) return false;
			} else if ( k == "alt_missile_sound" ) {
				if ( !ReadScalarText( kv, rec.altMissileSound, err ) ) return false;
			} else if ( k == "missile_hit_sound" ) {
				if ( !ReadScalarText( kv, rec.missileHitSound, err ) ) return false;
			} else if ( k == "alt_missile_hit_sound" ) {
				if ( !ReadScalarText( kv, rec.altMissileHitSound, err ) ) return false;
			} else if ( k == "missile_light" ) {
				if ( !ReadFloat( kv, rec.missileLight, err ) ) return false;
				rec.hasMissileLight = true;
			} else if ( k == "alt_missile_light" ) {
				if ( !ReadFloat( kv, rec.altMissileLight, err ) ) return false;
				rec.hasAltMissileLight = true;
			} else if ( k == "missile_light_color" ) {
				if ( !ReadVec3( kv, rec.missileLightColor, err ) ) return false;
				rec.hasMissileLightColor = true;
			} else if ( k == "alt_missile_light_color" ) {
				if ( !ReadVec3( kv, rec.altMissileLightColor, err ) ) return false;
				rec.hasAltMissileLightColor = true;
			} else if ( k == "muzzle_effect" ) {
				if ( !ReadScalarText( kv, rec.muzzleEffect, err ) ) return false;
			} else if ( k == "alt_muzzle_effect" ) {
				if ( !ReadScalarText( kv, rec.altMuzzleEffect, err ) ) return false;
			} else if ( k == "func" ) {
				if ( !ReadScalarText( kv, rec.func, err ) ) return false;
			} else if ( k == "alt_func" ) {
				if ( !ReadScalarText( kv, rec.altFunc, err ) ) return false;
			} else if ( k == "damage" ) {
				if ( !dfscript::Int( kv, rec.damage, err ) ) return false;
				rec.hasDamage = true;
			} else if ( k == "alt_damage" ) {
				if ( !dfscript::Int( kv, rec.altDamage, err ) ) return false;
				rec.hasAltDamage = true;
			} else if ( k == "splash_damage" ) {
				if ( !dfscript::Int( kv, rec.splashDamage, err ) ) return false;
				rec.hasSplashDamage = true;
			} else if ( k == "splash_radius" ) {
				if ( !ReadFloat( kv, rec.splashRadius, err ) ) return false;
				rec.hasSplashRadius = true;
			} else if ( k == "alt_splash_damage" ) {
				if ( !dfscript::Int( kv, rec.altSplashDamage, err ) ) return false;
				rec.hasAltSplashDamage = true;
			} else if ( k == "alt_splash_radius" ) {
				if ( !ReadFloat( kv, rec.altSplashRadius, err ) ) return false;
				rec.hasAltSplashRadius = true;
			}
		}
		outWeapons.push_back( std::move( rec ) );
	}

	if ( pAmmo ) {
		for ( const dfscript::Node& obj : pAmmo->kids ) {
			if ( !obj.bBlock ) {
				err = obj.Where() + ": expected ammo block";
				return false;
			}
			if ( obj.IsBase() ) {
				continue;
			}
			AmmoRecord rec;
			rec.slot = obj.name;
			for ( const dfscript::Node& kv : obj.kids ) {
				const std::string& k = kv.name;
				if ( k == "slot" ) {
					if ( !ReadScalarText( kv, rec.slot, err ) ) return false;
				} else if ( k == "icon" ) {
					if ( !ReadScalarText( kv, rec.icon, err ) ) return false;
				} else if ( k == "max" ) {
					if ( !dfscript::Int( kv, rec.max, err ) ) return false;
					rec.hasMax = true;
				}
			}
			outAmmo.push_back( std::move( rec ) );
		}
	}
	return true;
}

// FMT-16: Direct .dfscript catalog for NPC templates (`templates`), vehicles
// (`vehicles`), and vehicle weapons (`vehicle_weapons`). Replaces the fixed-size
// Q3 text buffers (NPCParms / VehicleParms / VehWeaponParms) and the
// dfscript_parms.cpp transpiler.

struct TemplateProp {
	std::string key;
	std::string value;
};

struct TemplateEntry {
	std::string name;
	std::vector<TemplateProp> props;
};

inline std::string LowerAsciiKey( const std::string& s )
{
	std::string out;
	out.reserve( s.size() );
	for ( char c : s ) {
		out.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) ) );
	}
	return out;
}

inline std::string NormalizeTemplateKey( const std::string& rawKey, const char* sectionName )
{
	const std::string key = LowerAsciiKey( rawKey );
	if ( std::strcmp( sectionName, "templates" ) == 0 ) {
		if ( key == "model" ) return "playermodel";
		if ( key == "skin" ) return "customskin";
		if ( key == "sound_set" ) return "snd";
		if ( key.rfind( "fp_", 0 ) == 0 ) {
			return key; // Keep underscores for FPTable (FP_PUSH, FP_PULL, ...)
		}
	} else if ( std::strcmp( sectionName, "vehicles" ) == 0 ) {
		if ( key == "weapon_1" ) return "weap1";
		if ( key == "weapon_2" ) return "weap2";
		if ( key == "deceleration" ) return "decelidle";
		if ( key == "health" ) return "armor";
	} else if ( std::strcmp( sectionName, "vehicle_weapons" ) == 0 ) {
		if ( key == "is_projectile" ) return "projectile";
	}

	std::string out;
	out.reserve( key.size() );
	for ( char c : key ) {
		if ( c != '_' ) {
			out.push_back( c );
		}
	}
	return out;
}

inline std::string FormatTemplateValue( const dfscript::Node& kv, const std::string& normKey )
{
	if ( kv.items.empty() ) {
		return {};
	}
	if ( kv.items[0].bVector ) {
		std::string out;
		for ( size_t i = 0; i < kv.items[0].vec.size(); ++i ) {
			if ( i > 0 ) out.push_back( ' ' );
			out += kv.items[0].vec[i];
		}
		return out;
	}
	if ( kv.items.size() > 1 ) {
		const char* sep = ( normKey == "fullname" ) ? ", " : " ";
		std::string out;
		for ( size_t i = 0; i < kv.items.size(); ++i ) {
			if ( i > 0 ) out += sep;
			out += kv.items[i].text;
		}
		return out;
	}
	const std::string& raw = kv.items[0].text;
	if ( raw == "yes" || raw == "true" ) {
		return "1";
	}
	if ( raw == "no" || raw == "false" ) {
		return "0";
	}
	return raw;
}

class TemplateCatalog {
public:
	void Clear()
	{
		m_entries.clear();
		m_index.clear();
	}

	bool LoadFromDfscript( const char* text, size_t len, const std::string& sourceName,
	                       const char* sectionName, std::string& err )
	{
		err.clear();
		dfscript::File file;
		if ( !dfscript::Parse( text, len, sourceName, file, err ) ) {
			return false;
		}
		if ( file.kind != dfscript::Kind::Data ) {
			err = sourceName + ": expected `@kind data`";
			return false;
		}

		dfscript::Node* pSec = nullptr;
		for ( dfscript::Node& sec : file.sections ) {
			if ( sec.name == sectionName ) {
				pSec = &sec;
				break;
			}
		}
		if ( !pSec ) {
			return true;
		}

		if ( !dfscript::ResolveExtends( pSec->kids, err ) ) {
			return false;
		}

		for ( const dfscript::Node& obj : pSec->kids ) {
			if ( !obj.bBlock || obj.name.empty() || obj.IsBase() ) {
				continue;
			}
			const std::string keyName = LowerAsciiKey( obj.name );
			if ( m_index.find( keyName ) != m_index.end() ) {
				continue; // First definition wins, matching legacy scan order.
			}
			TemplateEntry entry;
			entry.name = obj.name;
			for ( const dfscript::Node& kv : obj.kids ) {
				if ( kv.bBlock || kv.name.empty() || kv.items.empty() ) {
					continue;
				}
				std::string normKey = NormalizeTemplateKey( kv.name, sectionName );
				std::string val = FormatTemplateValue( kv, normKey );
				entry.props.push_back( TemplateProp{ std::move( normKey ), std::move( val ) } );
			}
			m_index.emplace( keyName, m_entries.size() );
			m_entries.push_back( std::move( entry ) );
		}
		return true;
	}

	const TemplateEntry* Find( const char* name ) const
	{
		if ( !name || !name[0] ) {
			return nullptr;
		}
		const auto it = m_index.find( LowerAsciiKey( name ) );
		if ( it == m_index.end() ) {
			return nullptr;
		}
		return &m_entries[it->second];
	}

	size_t Size() const { return m_entries.size(); }

private:
	std::vector<TemplateEntry> m_entries;
	std::unordered_map<std::string, size_t> m_index;
};

// FND-100: Safe team ID clamping -- never propagate GetIDForString's -1 into
// a team_t enum or array subscript like jediSpeechDebounceTime[team].
inline bool IsValidTeamId( int teamId, int numTeams )
{
	return teamId >= 0 && teamId < numTeams;
}

inline int SanitizeTeamId( int teamId, int numTeams, int fallbackTeam = 0 )
{
	return IsValidTeamId( teamId, numTeams ) ? teamId : fallbackTeam;
}

} // namespace df3::tables
