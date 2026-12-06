/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "sim/dfscript_parms.h"
#include "core/dfscript.h"

#include <cctype>
#include <cstring>
#include <string>

namespace
{

std::string MapKey( const std::string& key, const char* sectionName )
{
	if ( std::strcmp( sectionName, "templates" ) == 0 ) {
		if ( key == "model" ) {
			return "playerModel";
		}
	} else if ( std::strcmp( sectionName, "vehicles" ) == 0 ) {
		if ( key == "weapon_1" ) {
			return "weap1";
		}
		if ( key == "weapon_2" ) {
			return "weap2";
		}
		if ( key == "deceleration" ) {
			return "decelIdle";
		}
		if ( key == "health" ) {
			return "armor";
		}
	} else if ( std::strcmp( sectionName, "vehicle_weapons" ) == 0 ) {
		if ( key == "is_projectile" ) {
			return "projectile";
		}
	}

	// Q3 .npc/.veh/.vwp parsers match keys case-insensitively with no underscores.
	std::string out;
	out.reserve( key.size() );
	for ( char c : key ) {
		if ( c != '_' ) {
			out.push_back( c );
		}
	}
	return out;
}

std::string FormatValue( const std::string& raw )
{
	if ( raw == "yes" || raw == "true" ) {
		return "1";
	}
	if ( raw == "no" || raw == "false" ) {
		return "0";
	}
	bool needQuotes = raw.empty();
	for ( char c : raw ) {
		if ( c == ' ' || c == '\t' || c == '/' ) {
			needQuotes = true;
			break;
		}
	}
	if ( !needQuotes ) {
		return raw;
	}
	return "\"" + raw + "\"";
}

} // namespace

bool DF3_DfscriptToQ3Parms(
	const char* text,
	size_t len,
	const char* sourceName,
	const char* sectionName,
	std::string& outQ3,
	std::string& err )
{
	outQ3.clear();
	err.clear();

	dfscript::File file;
	if ( !dfscript::Parse( text, len, sourceName ? sourceName : "<dfscript>", file, err ) ) {
		return false;
	}
	if ( file.kind != dfscript::Kind::Data ) {
		err = "expected @kind data";
		return false;
	}

	const dfscript::Node* sec = nullptr;
	for ( const dfscript::Node& s : file.sections ) {
		if ( s.name == sectionName ) {
			sec = &s;
			break;
		}
	}
	if ( !sec ) {
		return true;
	}

	for ( const dfscript::Node& obj : sec->kids ) {
		if ( !obj.bBlock || obj.name.empty() ) {
			continue;
		}
		outQ3 += obj.name;
		outQ3 += "\n{\n";
		for ( const dfscript::Node& kv : obj.kids ) {
			if ( kv.bBlock || kv.name.empty() || kv.items.empty() ) {
				continue;
			}
			outQ3 += "\t";
			outQ3 += MapKey( kv.name, sectionName );
			outQ3 += "\t";
			outQ3 += FormatValue( kv.items[0].text );
			outQ3 += "\n";
		}
		outQ3 += "}\n";
	}
	return true;
}
