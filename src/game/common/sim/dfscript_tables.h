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

#include <string>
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

} // namespace df3::tables
