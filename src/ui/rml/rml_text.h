/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_RML_TEXT_H
#define DF3_RML_TEXT_H

#include <cstddef>
#include <cstring>
#include <string>

namespace df3
{

// Appends plain text escaped for RmlUi markup (<, >, &, ", ').
inline void rml_escape_append( const char *in, std::string &out )
{
	if ( !in ) {
		return;
	}
	for ( ; *in; in++ ) {
		switch ( *in ) {
		case '<':  out += "&lt;";   break;
		case '>':  out += "&gt;";   break;
		case '&':  out += "&amp;";  break;
		case '"':  out += "&quot;"; break;
		case '\'': out += "&#39;";  break;
		default:   out += *in;      break;
		}
	}
}

inline std::string rml_escape( const char *in )
{
	std::string out;
	if ( in ) {
		out.reserve( std::strlen( in ) );
		rml_escape_append( in, out );
	}
	return out;
}

// Strips a fixed-length extension (extLen bytes, e.g. 4 for ".sav"/".bsp")
// from `name` into `base[baseCap]`.
// Returns false without writing past `baseCap` if `name` is shorter than or
// equal to `extLen`, or if the stripped stem does not fit in `baseCap` bytes
// including the trailing NUL.
inline bool rml_strip_ext_fits( const char *name, size_t extLen, char *base, size_t baseCap )
{
	if ( !base || baseCap == 0 ) {
		return false;
	}
	base[0] = '\0';
	if ( !name || extLen == 0 ) {
		return false;
	}
	const size_t len = std::strlen( name );
	if ( len <= extLen ) {
		return false;
	}
	const size_t stemLen = len - extLen;
	if ( stemLen >= baseCap ) {
		return false;
	}
	std::memcpy( base, name, stemLen );
	base[stemLen] = '\0';
	return true;
}

} // namespace df3

#endif // DF3_RML_TEXT_H
