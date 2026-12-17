/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-15: Native .dfscript effect parser for dffx (zero .efx / CGenericParser2).
// Parses @version 1 / @kind data effect definitions into dffx::EffectDesc.

#ifndef DFFX_PARSER_H
#define DFFX_PARSER_H

#include "dffx/dffx_registry.h"

#include <functional>
#include <string>
#include <string_view>

namespace dffx {

struct ParseCallbacks {
	std::function<MaterialHandle( std::string_view )> registerMaterial;
	std::function<ModelHandle( std::string_view )>    registerModel;
	std::function<SoundHandle( std::string_view )>    registerSound;
	std::function<EffectId( std::string_view )>       registerEffect;
};

// Parse a .dfscript effect document into outEffect.
// On failure returns false and writes a `path:line: reason` diagnostic to outError.
bool ParseEffectDfscript(
	std::string_view text,
	std::string_view path,
	const ParseCallbacks &cb,
	EffectDesc &outEffect,
	std::string &outError );

} // namespace dffx

#endif // DFFX_PARSER_H
