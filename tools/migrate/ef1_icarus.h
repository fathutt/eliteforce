/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef DF3_TOOLS_MIGRATE_EF1_ICARUS_H
#define DF3_TOOLS_MIGRATE_EF1_ICARUS_H

// Binary ICARUS v1.57 (.ibi) decoder and Morpheus (.scr) transpiler for
// Star Trek: Voyager - Elite Force (EF1-01).

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace df3migrate
{

struct IcarusMember
{
	int32_t type = 0;
	std::string strVal;
	float floatVal = 0.0f;
	float vecVal[3] = { 0.0f, 0.0f, 0.0f };
	int32_t intVal = 0;
};

struct IcarusBlock
{
	int32_t id = 0;
	uint8_t flags = 0;
	std::vector<IcarusMember> members;
};

struct IcarusScript
{
	float version = 0.0f;
	std::vector<IcarusBlock> blocks;
};

// Sanitize an EF1 script path (e.g. "borg1/rotate_splattamatron") into a valid
// Morpheus function identifier ("ef1_borg1_rotate_splattamatron").
std::string Ef1ScriptThreadName(const std::string& scriptPath);

// Decode a binary ICARUS v1.57 (.ibi) buffer into structured blocks.
bool DecodeEf1Ibi(const uint8_t* data, size_t size, IcarusScript& out, std::string& err);

// Transpile a decoded ICARUS script into a valid EF2 Morpheus .scr function body.
std::string TranspileIcarusToMorpheus(const std::string& scriptPath, const IcarusScript& script);

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_EF1_ICARUS_H
