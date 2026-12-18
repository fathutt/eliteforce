/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/migrate/text_def.h"
#include "src/core/text_def.h"

#include <ctype.h>
#include <stdint.h>

#include <set>
#include <string>
#include <vector>

namespace df3migrate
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

std::string UpperAscii( const std::string& s )
{
	std::string out;
	out.reserve( s.size() );
	for ( unsigned char c : s ) {
		out += (char)toupper( c );
	}
	return out;
}

void AppendUtf8( std::string& out, uint32_t cp )
{
	if ( cp < 0x80 ) {
		out += (char)cp;
	} else if ( cp < 0x800 ) {
		out += (char)( 0xC0 | ( cp >> 6 ) );
		out += (char)( 0x80 | ( cp & 0x3F ) );
	} else if ( cp < 0x10000 ) {
		out += (char)( 0xE0 | ( cp >> 12 ) );
		out += (char)( 0x80 | ( ( cp >> 6 ) & 0x3F ) );
		out += (char)( 0x80 | ( cp & 0x3F ) );
	} else {
		out += (char)( 0xF0 | ( cp >> 18 ) );
		out += (char)( 0x80 | ( ( cp >> 12 ) & 0x3F ) );
		out += (char)( 0x80 | ( ( cp >> 6 ) & 0x3F ) );
		out += (char)( 0x80 | ( cp & 0x3F ) );
	}
}

// Windows-1252 code points for 0x80..0x9F (0xA0..0xFF map 1:1 to Unicode).
const uint16_t kCp1252High[32] = {
	0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
	0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
	0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
	0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
};

// Decode literal `\n` / `\t` / `\"` / `\\` inside retail string files into raw characters.
std::string UnescapeRetail( const std::string& s )
{
	std::string out;
	out.reserve( s.size() );
	for ( size_t i = 0; i < s.size(); i++ ) {
		if ( s[i] == '\\' && i + 1 < s.size() ) {
			const char nx = s[i + 1];
			if ( nx == 'n' ) {
				out += '\n';
				i++;
				continue;
			}
			if ( nx == 't' ) {
				out += '\t';
				i++;
				continue;
			}
			if ( nx == '"' || nx == '\\' ) {
				out += nx;
				i++;
				continue;
			}
		}
		out += s[i];
	}
	return out;
}

// Strip `//` comments outside double quotes.
std::string StripLineComment( const std::string& line )
{
	bool inQuotes = false;
	for ( size_t i = 0; i < line.size(); i++ ) {
		if ( line[i] == '"' && ( i == 0 || line[i - 1] != '\\' ) ) {
			inQuotes = !inQuotes;
		} else if ( !inQuotes && line[i] == '/' && i + 1 < line.size() && line[i + 1] == '/' ) {
			return line.substr( 0, i );
		}
	}
	return line;
}

// Extract the text inside the first `"..."` pair on a line; if no quotes, return trimmed rest.
bool ExtractQuotedOrWord( const std::string& rest, std::string& out, bool& wasQuoted )
{
	size_t i = 0;
	while ( i < rest.size() && ( rest[i] == ' ' || rest[i] == '\t' ) ) {
		i++;
	}
	if ( i >= rest.size() ) {
		out.clear();
		wasQuoted = false;
		return false;
	}
	if ( rest[i] == '"' ) {
		wasQuoted = true;
		// Retail .sp/.str files occasionally embed unescaped double quotes inside
		// a single-line string literal (e.g. LANG_ENGLISH "say "troubling."").
		// Match to the last unescaped '"' on the trimmed line instead of truncating
		// at the first internal quote (FMT-21).
		size_t end = rest.size();
		while ( end > i + 1 && ( rest[end - 1] == ' ' || rest[end - 1] == '\t' || rest[end - 1] == '\r' ) ) {
			end--;
		}
		size_t closing = std::string::npos;
		for ( size_t k = end; k > i + 1; k-- ) {
			if ( rest[k - 1] == '"' ) {
				size_t bs = 0;
				for ( size_t b = k - 1; b > i && rest[b - 1] == '\\'; b-- ) {
					bs++;
				}
				if ( ( bs % 2 ) == 0 ) {
					closing = k - 1;
					break;
				}
			}
		}
		if ( closing == std::string::npos ) {
			closing = end;
		}
		out.assign( rest, i + 1, closing - ( i + 1 ) );
		return true;
	}
	wasQuoted = false;
	size_t j = rest.size();
	while ( j > i && ( rest[j - 1] == ' ' || rest[j - 1] == '\t' || rest[j - 1] == '\r' ) ) {
		j--;
	}
	out = rest.substr( i, j - i );
	return !out.empty();
}

std::string SanitiseRef( const std::string& ref )
{
	std::string out;
	out.reserve( ref.size() );
	for ( unsigned char c : ref ) {
		if ( c > ' ' && c != '"' && c != '#' ) {
			out += (char)toupper( c );
		}
	}
	return out;
}

} // namespace

std::string RetailBytesToUtf8( const std::string& raw )
{
	// Remove stray NUL bytes first if any.
	std::string clean;
	clean.reserve( raw.size() );
	for ( char c : raw ) {
		if ( c != '\0' ) {
			clean += c;
		}
	}
	if ( df3text::IsValidUtf8( clean ) ) {
		return clean;
	}

	std::string out;
	out.reserve( clean.size() + 16 );
	for ( unsigned char c : clean ) {
		if ( c < 0x80 ) {
			out += (char)c;
		} else if ( c < 0xA0 ) {
			AppendUtf8( out, kCp1252High[c - 0x80] );
		} else {
			AppendUtf8( out, (uint32_t)c );
		}
	}
	return out;
}

bool ConvertSpToDef( const std::string& input,
					 int languageToken,
					 std::string& outPackName,
					 std::string& outDef,
					 std::string& err )
{
	if ( languageToken < 1 || languageToken > 9 ) {
		err = "invalid .sp language token";
		return false;
	}

	const std::string wanted = "TEXT_LANGUAGE" + std::to_string( languageToken );
	std::string packageRef;
	std::string entryRef;
	std::string entryText;
	bool hasEntryText = false;
	bool inEntry = false;

	std::set<std::string> seen;
	outDef.clear();
	outPackName.clear();

	size_t pos = 0;
	const size_t n = input.size();
	while ( pos < n ) {
		size_t end = pos;
		while ( end < n && input[end] != '\n' ) {
			end++;
		}
		std::string line( input.data() + pos, end - pos );
		pos = ( end < n ) ? ( end + 1 ) : n;
		if ( !line.empty() && line.back() == '\r' ) {
			line.pop_back();
		}
		line = StripLineComment( line );

		size_t i = 0;
		while ( i < line.size() && ( line[i] == ' ' || line[i] == '\t' ) ) {
			i++;
		}
		if ( i >= line.size() ) {
			continue;
		}

		size_t w0 = i;
		while ( i < line.size() && line[i] != ' ' && line[i] != '\t' ) {
			i++;
		}
		const std::string word = UpperAscii( line.substr( w0, i - w0 ) );
		const std::string rest = ( i < line.size() ) ? line.substr( i ) : std::string();

		if ( word == "{" ) {
			inEntry = true;
			entryRef.clear();
			entryText.clear();
			hasEntryText = false;
		} else if ( word == "}" ) {
			inEntry = false;
			const std::string ref = SanitiseRef( entryRef );
			if ( !ref.empty() && hasEntryText ) {
				if ( seen.insert( ref ).second ) {
					const std::string utf8 = RetailBytesToUtf8( UnescapeRetail( entryText ) );
					outDef += ref + " \"" + df3text::EscapeDefText( utf8 ) + "\"\n";
				}
			}
		} else if ( word == "REFERENCE" ) {
			std::string val;
			bool q = false;
			if ( ExtractQuotedOrWord( rest, val, q ) ) {
				if ( inEntry ) {
					entryRef = val;
				} else {
					packageRef = val;
				}
			}
		} else if ( inEntry && word == wanted ) {
			std::string val;
			bool q = false;
			if ( ExtractQuotedOrWord( rest, val, q ) ) {
				entryText = val;
				hasEntryText = true;
			}
		}
	}

	outPackName = LowerAscii( packageRef );
	return true;
}

bool ConvertStrToDef( const std::string& input,
					  const std::string& langName,
					  std::string& outDef,
					  std::string& err )
{
	(void)err;
	const std::string targetLang = UpperAscii( langName.empty() ? "english" : langName );
	const std::string targetKey = "LANG_" + targetLang;
	const bool isEnglish = ( targetLang == "ENGLISH" || targetLang == "EN" );

	std::string currentRef;
	std::string text;
	bool hasText = false;
	std::set<std::string> seen;
	outDef.clear();

	auto flushEntry = [&]() {
		const std::string ref = SanitiseRef( currentRef );
		if ( !ref.empty() && hasText ) {
			if ( seen.insert( ref ).second ) {
				const std::string utf8 = RetailBytesToUtf8( UnescapeRetail( text ) );
				outDef += ref + " \"" + df3text::EscapeDefText( utf8 ) + "\"\n";
			}
		}
		currentRef.clear();
		text.clear();
		hasText = false;
	};

	size_t pos = 0;
	const size_t n = input.size();
	while ( pos < n ) {
		size_t end = pos;
		while ( end < n && input[end] != '\n' ) {
			end++;
		}
		std::string line( input.data() + pos, end - pos );
		pos = ( end < n ) ? ( end + 1 ) : n;
		if ( !line.empty() && line.back() == '\r' ) {
			line.pop_back();
		}
		line = StripLineComment( line );

		size_t i = 0;
		while ( i < line.size() && ( line[i] == ' ' || line[i] == '\t' ) ) {
			i++;
		}
		if ( i >= line.size() ) {
			continue;
		}

		size_t w0 = i;
		while ( i < line.size() && line[i] != ' ' && line[i] != '\t' ) {
			i++;
		}
		const std::string word = UpperAscii( line.substr( w0, i - w0 ) );
		const std::string rest = ( i < line.size() ) ? line.substr( i ) : std::string();

		if ( word == "REFERENCE" ) {
			flushEntry();
			std::string val;
			bool q = false;
			if ( ExtractQuotedOrWord( rest, val, q ) ) {
				currentRef = val;
			}
		} else if ( word == "ENDMARKER" ) {
			flushEntry();
		} else if ( !currentRef.empty() && ( word == targetKey || ( isEnglish && word == "LANG_ENGLISH" ) ) ) {
			std::string val;
			bool q = false;
			if ( ExtractQuotedOrWord( rest, val, q ) ) {
				if ( !isEnglish && LowerAscii( val ) == "#same" ) {
					// Omit untranslated "#same" entries so English base supplies them.
					continue;
				}
				text = val;
				hasText = true;
			}
		}
	}

	flushEntry();
	return true;
}

} // namespace df3migrate
