/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-15: Standalone retail .efx -> .dfscript converter (lives in tools/migrate,
// never in runtime dffx).

#ifndef DF3MIGRATE_EFX_CONVERT_H
#define DF3MIGRATE_EFX_CONVERT_H

#include <string>
#include <string_view>

namespace df3migrate {

// Convert legacy retail .efx source text into canonical @version 1 / @kind data
// .dfscript effect text, validated through dfscript::Parse on output.
bool ConvertEfxToDfscript(
	std::string_view efxText,
	std::string_view sourceName,
	std::string &outDfscript,
	std::string &outError );

} // namespace df3migrate

#endif // DF3MIGRATE_EFX_CONVERT_H
