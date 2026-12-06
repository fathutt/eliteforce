/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_MIGRATE_TEXT_DEF_H
#define DF3_TOOLS_MIGRATE_TEXT_DEF_H

// Converters from retail JK2 (.sp) and JKA (.str) string packages into
// UTF-8 text/<lang>/<pack>.def (FMT-11, DF-Shared-Formats section 6).

#include <string>

namespace df3migrate
{

// Convert raw bytes (UTF-8 passthrough or Windows-1252) to valid UTF-8.
std::string RetailBytesToUtf8( const std::string& raw );

// Convert a JK2 .sp string package into a UTF-8 .def file for the given
// TEXT_LANGUAGE slot (1 = English, 2 = French, 3 = German, ...).
// outPackName receives the lowercased package reference from the file header.
bool ConvertSpToDef( const std::string& input,
					 int languageToken,
					 std::string& outPackName,
					 std::string& outDef,
					 std::string& err );

// Convert a JKA .str string package into a UTF-8 .def file for langName
// (e.g. "english", "german"). For non-English languages, entries marked "#same"
// are omitted so the English base layer supplies them.
bool ConvertStrToDef( const std::string& input,
					  const std::string& langName,
					  std::string& outDef,
					  std::string& err );

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_TEXT_DEF_H
