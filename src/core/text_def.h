/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_CORE_TEXT_DEF_H
#define DF3_CORE_TEXT_DEF_H

// Parser and table helpers for text/<lang>/<pack>.def (FMT-11,
// DF-Shared-Formats.md section 6 "Texts and localisation").
//
// Pure C++20 with zero engine dependencies so it is unit-tested standalone
// and shared by the engine and df3migrate.

#include <stddef.h>

#include <map>
#include <set>
#include <string>
#include <vector>

namespace df3text
{

struct DefEntry
{
	std::string key;   // UPPER(pack) + "_" + UPPER(ref)
	std::string text;  // decoded UTF-8 string
};

// Strictly validate UTF-8 (rejects NUL, overlong encodings, UTF-16 surrogates,
// truncated sequences, and codepoints above U+10FFFF).
bool IsValidUtf8( const std::string& s );

// True when ASCII double-quote characters in decoded text appear in pairs (FMT-21).
bool HasPairedQuotes( const std::string& s );

// Map se_language names (e.g. "english", "russian", "german") to short
// text/<lang>/ directory codes ("en", "ru", "de", ...). Unknown names pass
// through lowercased so any custom text/<lang>/ directory works automatically.
std::string LangCodeFor( const std::string& seLanguage );

// Uppercase ASCII copy.
std::string UpperAscii( const std::string& s );

// Escape text for writing into a .def file (only \n, \t, \", \\).
std::string EscapeDefText( const std::string& utf8 );

// Parse one text/<lang>/<pack>.def buffer.
// Format:
//   - UTF-8, lines of: REFERENCE "text" [# optional comment]
//   - '#' starts a comment line; blank lines are ignored
//   - escapes: \n, \t, \", \\ only
//   - trailing line without '\n' is accepted
//   - duplicate references in the same file emit a warning and are skipped
// Returns the number of entries accepted.
int ParseDef( const std::string& packName,
			  const char* data,
			  size_t len,
			  const std::string& sourceName,
			  std::vector<DefEntry>& outEntries,
			  std::vector<std::string>& outWarnings );

// Layered in-memory string table (used by standalone tests and mirrors the
// engine's layered overlay + source tracking contract).
class Table
{
public:
	struct Record
	{
		std::string text;
		std::string source;
		std::string over;
	};

	void Clear();
	void Set( const std::string& key, const std::string& text, const std::string& source );
	int LoadDef( const std::string& packName,
				 const char* data,
				 size_t len,
				 const std::string& sourceName,
				 std::vector<std::string>& outWarnings );

	bool Has( const std::string& key ) const;
	const std::string* Find( const std::string& key ) const;
	std::string SourceOf( const std::string& key ) const;

	int PackageCount( const std::string& packName ) const;
	const std::string* PackageKey( const std::string& packName, int index ) const;

private:
	std::map<std::string, Record> m_entries;
	std::map<std::string, std::vector<std::string>> m_order;
};

} // namespace df3text

#endif // DF3_CORE_TEXT_DEF_H
