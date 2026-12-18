/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "text_def.h"

#include <ctype.h>
#include <stdint.h>

namespace df3text
{

namespace
{

std::string LowerAscii( const std::string& s )
{
	std::string out;
	out.reserve( s.size() );
	for ( unsigned char c : s ) {
		out += (char)tolower( c );
	}
	return out;
}

std::string WarningLine( const std::string& source, int lineNo, const char* why )
{
	return source + ":" + std::to_string( lineNo ) + ": " + why + " -- line skipped";
}

// Parse one line of .def: `REFERENCE "text"` with optional `# comment`.
// Returns 1 on entry, 0 on blank/comment line, -1 on syntax error (warning appended).
int ParseLine( const std::string& line,
			   int lineNo,
			   const std::string& source,
			   std::string& ref,
			   std::string& text,
			   std::vector<std::string>& warnings )
{
	size_t i = 0;
	const size_t n = line.size();
	while ( i < n && ( line[i] == ' ' || line[i] == '\t' ) ) {
		i++;
	}
	if ( i == n || line[i] == '#' ) {
		return 0;
	}

	const size_t k0 = i;
	while ( i < n && (unsigned char)line[i] > ' ' && line[i] != '"' && line[i] != '#' ) {
		i++;
	}
	ref.assign( line, k0, i - k0 );

	if ( i < n && (unsigned char)line[i] < ' ' && line[i] != '\t' ) {
		warnings.push_back( WarningLine( source, lineNo, "a control byte in the reference" ) );
		return -1;
	}

	while ( i < n && ( line[i] == ' ' || line[i] == '\t' ) ) {
		i++;
	}
	if ( ref.empty() || i == n || line[i] != '"' ) {
		warnings.push_back( WarningLine( source, lineNo, "expected REFERENCE \"text\"" ) );
		return -1;
	}

	text.clear();
	for ( i++;; i++ ) {
		if ( i >= n ) {
			warnings.push_back( WarningLine( source, lineNo, "unterminated string literal" ) );
			return -1;
		}
		if ( line[i] == '"' ) {
			break;
		}
		if ( line[i] != '\\' ) {
			text += line[i];
			continue;
		}
		const char e = ( ++i < n ) ? line[i] : '\0';
		if ( e == 'n' ) {
			text += '\n';
		} else if ( e == 't' ) {
			text += '\t';
		} else if ( e == '"' || e == '\\' ) {
			text += e;
		} else {
			warnings.push_back( WarningLine( source, lineNo, "unsupported escape (only \\n \\t \\\" \\\\ allowed)" ) );
			return -1;
		}
	}

	for ( i++; i < n && ( line[i] == ' ' || line[i] == '\t' ); i++ ) {
	}
	if ( i < n && line[i] != '#' ) {
		warnings.push_back( WarningLine( source, lineNo, "unexpected trailing tokens after string" ) );
		return -1;
	}
	return 1;
}

} // namespace

bool IsValidUtf8( const std::string& s )
{
	const size_t n = s.size();
	for ( size_t i = 0; i < n; ) {
		const unsigned char c = (unsigned char)s[i];
		uint32_t cp = 0;
		size_t len = 0;
		if ( c < 0x80 ) {
			if ( c == 0 ) {
				return false;
			}
			cp = c;
			len = 1;
		} else if ( ( c & 0xE0 ) == 0xC0 ) {
			cp = c & 0x1F;
			len = 2;
		} else if ( ( c & 0xF0 ) == 0xE0 ) {
			cp = c & 0x0F;
			len = 3;
		} else if ( ( c & 0xF8 ) == 0xF0 ) {
			cp = c & 0x07;
			len = 4;
		} else {
			return false;
		}

		if ( i + len > n ) {
			return false;
		}
		for ( size_t k = 1; k < len; k++ ) {
			const unsigned char cc = (unsigned char)s[i + k];
			if ( ( cc & 0xC0 ) != 0x80 ) {
				return false;
			}
			cp = ( cp << 6 ) | ( cc & 0x3F );
		}
		static const uint32_t kMin[5] = {0, 0, 0x80, 0x800, 0x10000};
		if ( cp < kMin[len] || cp > 0x10FFFF || ( cp >= 0xD800 && cp <= 0xDFFF ) ) {
			return false;
		}
		i += len;
	}
	return true;
}

bool HasPairedQuotes( const std::string& s )
{
	size_t count = 0;
	for ( char c : s ) {
		if ( c == '"' ) {
			++count;
		}
	}
	return ( count % 2 ) == 0;
}

std::string UpperAscii( const std::string& s )
{
	std::string out;
	out.reserve( s.size() );
	for ( unsigned char c : s ) {
		out += (char)toupper( c );
	}
	return out;
}

std::string LangCodeFor( const std::string& seLanguage )
{
	const std::string low = LowerAscii( seLanguage );
	if ( low.empty() || low == "english" || low == "en" ) {
		return "en";
	}
	if ( low == "russian" || low == "ru" ) {
		return "ru";
	}
	if ( low == "german" || low == "de" ) {
		return "de";
	}
	if ( low == "french" || low == "fr" ) {
		return "fr";
	}
	if ( low == "italian" || low == "it" ) {
		return "it";
	}
	if ( low == "spanish" || low == "es" ) {
		return "es";
	}
	if ( low == "japanese" || low == "ja" ) {
		return "ja";
	}
	if ( low == "korean" || low == "ko" ) {
		return "ko";
	}
	if ( low == "taiwanese" || low == "chinese" || low == "zh" ) {
		return "zh";
	}
	if ( low == "british" || low == "en_gb" ) {
		return "en_gb";
	}
	if ( low == "polish" || low == "pl" ) {
		return "pl";
	}
	if ( low == "thai" || low == "th" ) {
		return "th";
	}
	return low;
}

std::string EscapeDefText( const std::string& utf8 )
{
	std::string out;
	out.reserve( utf8.size() + 8 );
	for ( char c : utf8 ) {
		if ( c == '\n' ) {
			out += "\\n";
		} else if ( c == '\t' ) {
			out += "\\t";
		} else if ( c == '"' ) {
			out += "\\\"";
		} else if ( c == '\\' ) {
			out += "\\\\";
		} else if ( c == '\r' ) {
			continue;
		} else {
			out += c;
		}
	}
	return out;
}

int ParseDef( const std::string& packName,
			  const char* data,
			  size_t len,
			  const std::string& sourceName,
			  std::vector<DefEntry>& outEntries,
			  std::vector<std::string>& outWarnings )
{
	if ( packName.empty() ) {
		outWarnings.push_back( sourceName + ":0: missing package name" );
		return 0;
	}
	if ( !data && len > 0 ) {
		outWarnings.push_back( sourceName + ":0: null text buffer" );
		return 0;
	}

	const std::string src = sourceName.empty() ? packName : sourceName;
	const std::string pkg = UpperAscii( packName );

	size_t pos = 0;
	// Strip UTF-8 BOM if present at start of file.
	if ( len >= 3 && (unsigned char)data[0] == 0xEF &&
		 (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF ) {
		pos = 3;
	}

	std::set<std::string> seen;
	int accepted = 0;
	int lineNo = 0;

	while ( pos < len ) {
		size_t end = pos;
		while ( end < len && data[end] != '\n' ) {
			end++;
		}
		std::string line( data + pos, end - pos );
		pos = ( end < len ) ? ( end + 1 ) : len;
		lineNo++;

		if ( !line.empty() && line.back() == '\r' ) {
			line.pop_back();
		}

		std::string ref;
		std::string text;
		const int rc = ParseLine( line, lineNo, src, ref, text, outWarnings );
		if ( rc <= 0 ) {
			continue;
		}
		if ( !IsValidUtf8( text ) ) {
			outWarnings.push_back( WarningLine( src, lineNo, "text is not valid UTF-8" ) );
			continue;
		}

		const std::string fullKey = pkg + "_" + UpperAscii( ref );
		if ( !seen.insert( fullKey ).second ) {
			outWarnings.push_back( WarningLine( src, lineNo, "duplicate reference in this file" ) );
			continue;
		}

		outEntries.push_back( DefEntry{fullKey, std::move( text )} );
		accepted++;
	}

	return accepted;
}

void Table::Clear()
{
	m_entries.clear();
	m_order.clear();
}

void Table::Set( const std::string& key, const std::string& text, const std::string& source )
{
	const std::string k = UpperAscii( key );
	auto it = m_entries.find( k );
	if ( it == m_entries.end() ) {
		m_entries[k] = Record{text, source, std::string()};
	} else {
		if ( !it->second.source.empty() && it->second.source != source ) {
			it->second.over = it->second.source;
		}
		it->second.text = text;
		it->second.source = source;
	}
}

int Table::LoadDef( const std::string& packName,
					const char* data,
					size_t len,
					const std::string& sourceName,
					std::vector<std::string>& outWarnings )
{
	std::vector<DefEntry> parsed;
	const int count = ParseDef( packName, data, len, sourceName, parsed, outWarnings );
	const std::string pkg = UpperAscii( packName );
	std::vector<std::string>& order = m_order[pkg];

	for ( const DefEntry& e : parsed ) {
		if ( m_entries.find( e.key ) == m_entries.end() ) {
			order.push_back( e.key );
		}
		Set( e.key, e.text, sourceName );
	}
	return count;
}

bool Table::Has( const std::string& key ) const
{
	return m_entries.find( UpperAscii( key ) ) != m_entries.end();
}

const std::string* Table::Find( const std::string& key ) const
{
	auto it = m_entries.find( UpperAscii( key ) );
	return ( it == m_entries.end() ) ? nullptr : &it->second.text;
}

std::string Table::SourceOf( const std::string& key ) const
{
	auto it = m_entries.find( UpperAscii( key ) );
	if ( it == m_entries.end() ) {
		return std::string();
	}
	if ( !it->second.over.empty() ) {
		return it->second.source + " (over " + it->second.over + ")";
	}
	return it->second.source;
}

int Table::PackageCount( const std::string& packName ) const
{
	auto it = m_order.find( UpperAscii( packName ) );
	return ( it == m_order.end() ) ? 0 : (int)it->second.size();
}

const std::string* Table::PackageKey( const std::string& packName, int index ) const
{
	auto it = m_order.find( UpperAscii( packName ) );
	if ( it == m_order.end() || index < 0 || index >= (int)it->second.size() ) {
		return nullptr;
	}
	return &it->second[(size_t)index];
}

} // namespace df3text
