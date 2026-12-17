/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "saber_catalog.h"
#include "dfscript.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace df3::saber {

namespace {

bool EqualsNoCase( const char* a, const char* b )
{
	if ( !a || !b ) return false;
	while ( *a && *b ) {
		if ( std::tolower( static_cast<unsigned char>( *a ) ) !=
		     std::tolower( static_cast<unsigned char>( *b ) ) ) {
			return false;
		}
		++a;
		++b;
	}
	return *a == '\0' && *b == '\0';
}

bool ReadText( const dfscript::Node& node, std::string& out, std::string& err )
{
	if ( node.bBlock || node.items.empty() ) {
		err = node.Where() + ": `" + node.name + "` expects a value";
		return false;
	}
	if ( node.items.size() == 1 && !node.items[0].bVector ) {
		out = node.items[0].text;
		return true;
	}
	// Multi-item list (e.g. styles_allowed: fast, medium, strong) joined by spaces.
	out.clear();
	for ( size_t i = 0; i < node.items.size(); ++i ) {
		if ( i > 0 ) out.push_back( ' ' );
		out += node.items[i].text;
	}
	return true;
}

bool ReadFloat( const dfscript::Node& node, float& out, std::string& err )
{
	double d = 0.0;
	if ( !dfscript::Float( node, d, err ) ) return false;
	out = static_cast<float>( d );
	return true;
}

} // namespace

void Catalog::Clear()
{
	m_sabers.clear();
	m_totalBytes = 0;
}

int Catalog::IndexOf( const char* id ) const
{
	if ( !id || !id[0] ) return -1;
	for ( size_t i = 0; i < m_sabers.size(); ++i ) {
		if ( EqualsNoCase( m_sabers[i].id.c_str(), id ) ) {
			return static_cast<int>( i );
		}
	}
	return -1;
}

const SaberDef* Catalog::Find( const char* id ) const
{
	const int idx = IndexOf( id );
	return ( idx >= 0 ) ? &m_sabers[static_cast<size_t>( idx )] : nullptr;
}

bool Catalog::LoadFromText( const char* text, size_t len, const std::string& sourceName, std::string& err )
{
	dfscript::File file;
	if ( !dfscript::Parse( text, len, sourceName, file, err ) ) {
		return false;
	}
	if ( file.kind != dfscript::Kind::Data ) {
		err = sourceName + ": expected `@kind data`";
		return false;
	}

	m_totalBytes += len;

	for ( const dfscript::Node& sec : file.sections ) {
		if ( sec.name != "sabers" ) {
			continue;
		}
		for ( const dfscript::Node& obj : sec.kids ) {
			if ( !obj.bBlock ) {
				err = obj.Where() + ": expected saber block";
				return false;
			}
			if ( obj.IsBase() ) {
				continue;
			}
			// First-one-wins on duplicate saber IDs across files.
			if ( IndexOf( obj.name.c_str() ) >= 0 ) {
				continue;
			}

			SaberDef def;
			def.id = obj.name;

			for ( const dfscript::Node& kv : obj.kids ) {
				const std::string& k = kv.name;
				if ( k == "name" ) {
					if ( !ReadText( kv, def.name, err ) ) return false;
				} else if ( k == "type" ) {
					if ( !ReadText( kv, def.type, err ) ) return false;
				} else if ( k == "model" ) {
					if ( !ReadText( kv, def.model, err ) ) return false;
				} else if ( k == "custom_skin" ) {
					if ( !ReadText( kv, def.customSkin, err ) ) return false;
				} else if ( k == "sound_on" ) {
					if ( !ReadText( kv, def.soundOn, err ) ) return false;
				} else if ( k == "sound_loop" ) {
					if ( !ReadText( kv, def.soundLoop, err ) ) return false;
				} else if ( k == "sound_off" ) {
					if ( !ReadText( kv, def.soundOff, err ) ) return false;
				} else if ( k == "blades" ) {
					int n = 1;
					if ( !dfscript::Int( kv, n, err ) ) return false;
					def.numBlades = std::clamp( n, 1, kMaxBlades );
				} else if ( k == "blade_length" ) {
					float v = 40.0f;
					if ( !ReadFloat( kv, v, err ) ) return false;
					if ( v < 4.0f ) v = 4.0f;
					for ( int i = 0; i < kMaxBlades; ++i ) def.bladeLength[i] = v;
				} else if ( k.size() == 14 && k.rfind( "blade_length_", 0 ) == 0 && k[13] >= '2' && k[13] <= '8' ) {
					float v = 40.0f;
					if ( !ReadFloat( kv, v, err ) ) return false;
					if ( v < 4.0f ) v = 4.0f;
					def.bladeLength[k[13] - '1'] = v;
				} else if ( k == "blade_radius" ) {
					float v = 3.0f;
					if ( !ReadFloat( kv, v, err ) ) return false;
					if ( v < 0.25f ) v = 0.25f;
					for ( int i = 0; i < kMaxBlades; ++i ) def.bladeRadius[i] = v;
				} else if ( k.size() == 14 && k.rfind( "blade_radius_", 0 ) == 0 && k[13] >= '2' && k[13] <= '8' ) {
					float v = 3.0f;
					if ( !ReadFloat( kv, v, err ) ) return false;
					if ( v < 0.25f ) v = 0.25f;
					def.bladeRadius[k[13] - '1'] = v;
				} else if ( k == "blade_color" ) {
					std::string c;
					if ( !ReadText( kv, c, err ) ) return false;
					for ( int i = 0; i < kMaxBlades; ++i ) def.bladeColor[i] = c;
				} else if ( k.size() == 13 && k.rfind( "blade_color_", 0 ) == 0 && k[12] >= '2' && k[12] <= '8' ) {
					std::string c;
					if ( !ReadText( kv, c, err ) ) return false;
					def.bladeColor[k[12] - '1'] = c;
				} else if ( k == "no_blade" ) {
					bool nb = false;
					if ( !dfscript::Bool( kv, nb, err ) ) return false;
					def.bladeShown[0] = !nb;
				} else if ( k.size() == 10 && k.rfind( "no_blade_", 0 ) == 0 && k[9] >= '2' && k[9] <= '8' ) {
					bool nb = false;
					if ( !dfscript::Bool( kv, nb, err ) ) return false;
					def.bladeShown[k[9] - '1'] = !nb;
				} else if ( k == "styles_allowed" ) {
					if ( !ReadText( kv, def.stylesAllowed, err ) ) return false;
				} else if ( k == "styles_forbidden" ) {
					if ( !ReadText( kv, def.stylesForbidden, err ) ) return false;
				} else if ( k == "single_blade_style" ) {
					if ( !ReadText( kv, def.singleBladeStyle, err ) ) return false;
				} else if ( k == "single_blade_throwable" ) {
					if ( !dfscript::Bool( kv, def.singleBladeThrowable, err ) ) return false;
					def.hasSingleBladeThrowable = true;
				} else if ( k == "broken_saber_1" ) {
					if ( !ReadText( kv, def.brokenSaber1, err ) ) return false;
				} else if ( k == "broken_saber_2" ) {
					if ( !ReadText( kv, def.brokenSaber2, err ) ) return false;
				} else if ( k == "max_chain" ) {
					if ( !dfscript::Int( kv, def.maxChain, err ) ) return false;
				} else if ( k == "lock_bonus" ) {
					if ( !dfscript::Int( kv, def.lockBonus, err ) ) return false;
				} else if ( k == "parry_bonus" ) {
					if ( !dfscript::Int( kv, def.parryBonus, err ) ) return false;
				} else if ( k == "break_parry_bonus" ) {
					if ( !dfscript::Int( kv, def.breakParryBonus, err ) ) return false;
				} else if ( k == "disarm_bonus" ) {
					if ( !dfscript::Int( kv, def.disarmBonus, err ) ) return false;
				} else if ( k == "damage_scale" ) {
					if ( !ReadFloat( kv, def.damageScale, err ) ) return false;
				} else if ( k == "knockback_scale" ) {
					if ( !ReadFloat( kv, def.knockbackScale, err ) ) return false;
				} else if ( k == "throwable" ) {
					if ( !dfscript::Bool( kv, def.throwable, err ) ) return false;
					def.hasThrowable = true;
				} else if ( k == "two_handed" ) {
					if ( !dfscript::Bool( kv, def.twoHanded, err ) ) return false;
					def.hasTwoHanded = true;
				} else if ( k == "disarmable" ) {
					if ( !dfscript::Bool( kv, def.disarmable, err ) ) return false;
					def.hasDisarmable = true;
				} else if ( k == "lockable" ) {
					if ( !dfscript::Bool( kv, def.lockable, err ) ) return false;
					def.hasLockable = true;
				} else if ( k == "blocking" ) {
					if ( !dfscript::Bool( kv, def.blocking, err ) ) return false;
					def.hasBlocking = true;
				} else if ( k == "not_in_mp" ) {
					if ( !dfscript::Bool( kv, def.notInMp, err ) ) return false;
				}
			}

			m_sabers.push_back( std::move( def ) );
		}
	}

	return true;
}

int ParseSaberColorId( const char* name )
{
	if ( !name || !name[0] ) return 4; // SABER_BLUE
	if ( EqualsNoCase( name, "red" ) )    return 0;
	if ( EqualsNoCase( name, "orange" ) ) return 1;
	if ( EqualsNoCase( name, "yellow" ) ) return 2;
	if ( EqualsNoCase( name, "green" ) )  return 3;
	if ( EqualsNoCase( name, "blue" ) )   return 4;
	if ( EqualsNoCase( name, "purple" ) ) return 5;
	return 4; // SABER_BLUE default
}

const char* SaberColorName( int color )
{
	switch ( color ) {
	case 0: return "red";
	case 1: return "orange";
	case 2: return "yellow";
	case 3: return "green";
	case 4: return "blue";
	case 5: return "purple";
	default: return "blue";
	}
}

int ParseSaberTypeId( const char* name )
{
	// Matches saberType_t enum in src/core/q_shared.h:
	// 0=SABER_NONE, 1=SABER_SINGLE, 2=SABER_STAFF, 3=SABER_DAGGER, 4=SABER_BROAD,
	// 5=SABER_PRONG, 6=SABER_ARC, 7=SABER_SAI, 8=SABER_CLAW, 9=SABER_LANCE,
	// 10=SABER_STAR, 11=SABER_TRIDENT, 12=SABER_SITH_SWORD
	if ( !name || !name[0] ) return 1;
	if ( EqualsNoCase( name, "saber_none" ) )       return 0;
	if ( EqualsNoCase( name, "saber_single" ) )     return 1;
	if ( EqualsNoCase( name, "saber_staff" ) )      return 2;
	if ( EqualsNoCase( name, "saber_dagger" ) )     return 3;
	if ( EqualsNoCase( name, "saber_broad" ) )      return 4;
	if ( EqualsNoCase( name, "saber_prong" ) )      return 5;
	if ( EqualsNoCase( name, "saber_arc" ) )        return 6;
	if ( EqualsNoCase( name, "saber_sai" ) )        return 7;
	if ( EqualsNoCase( name, "saber_claw" ) )       return 8;
	if ( EqualsNoCase( name, "saber_lance" ) )      return 9;
	if ( EqualsNoCase( name, "saber_star" ) )       return 10;
	if ( EqualsNoCase( name, "saber_trident" ) )    return 11;
	if ( EqualsNoCase( name, "saber_sith_sword" ) ) return 12;
	return 1;
}

} // namespace df3::saber
