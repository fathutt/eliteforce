/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_MIGRATE_IBI_H
#define DF3_TOOLS_MIGRATE_IBI_H

// One-time converter from retail ICARUS binary scripts (.ibi v1.57) to
// DF3 .dfscript text, self-validated through dfscript_code + script_vm (ICA-12).

#include <cstddef>
#include <cstdint>
#include <string>

namespace df3migrate
{

// Convert raw .ibi bytes into valid UTF-8/ASCII .dfscript text, and validate
// the generated text through the real engine parser + VM compiler.
bool ConvertIbiToDfscript(const uint8_t* pData, size_t size, const std::string& scriptPath,
                          std::string& outText, std::string& err);

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_IBI_H
