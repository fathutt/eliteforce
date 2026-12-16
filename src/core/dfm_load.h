/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

#include "asset/dfm.h"
#include "core/dfscript.h"

#include <string>
#include <string_view>
#include <vector>

namespace df3::dfm
{

// Parses a .dfm (@version 2 / @kind dfm) file via the shared dfscript parser,
// resolves @include and @extend %base blocks, and populates a typed MaterialDef
// directly without lowering through legacy Q3 .shader text (MAT-05).
//
// `read` is only invoked when the file contains @include directives; callers
// without a filesystem may pass an empty ReadFn.
bool Load(
	std::string_view text,
	std::string_view path,
	const dfscript::ReadFn& read,
	MaterialDef& out,
	std::vector<std::string>& warnings,
	std::string& err);

// Convenience overload for self-contained .dfm files without @include.
inline bool Parse(
	std::string_view text,
	std::string_view path,
	MaterialDef& out,
	std::vector<std::string>& warnings,
	std::string& err)
{
	return Load(text, path, dfscript::ReadFn{}, out, warnings, err);
}

} // namespace df3::dfm
