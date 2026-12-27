/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef DF3_TOOLS_MIGRATE_EF1_ENTITY_MAP_H
#define DF3_TOOLS_MIGRATE_EF1_ENTITY_MAP_H

// EF1 (Voyager: Elite Force) -> EF2 entity and model mapper (EF1-02).
// Rewrites IBSP v46 entity lumps at migration time so EF1 maps run natively
// on EF2 fgame with reused EF2 Starfleet/Borg/Klingon/Alien assets + EF1 .st AI.

#include <cstdint>
#include <string>
#include <vector>

namespace df3migrate
{

struct Ef1EntityMapResult
{
	std::string mappedEntities;
	std::string worldSpawnScript;
	std::string worldMusic;
	std::string ef1StartTarget;
	std::vector<std::string> referencedScripts;
	uint32_t totalEntities = 0;
	uint32_t mappedNpcs = 0;
	uint32_t mappedTriggers = 0;
	uint32_t mappedDoors = 0;
};

// Translate an EF1 BSP entity lump into EF2-native entities.
Ef1EntityMapResult MapEf1EntitiesToEf2(const std::string& rawEntities, const std::string& mapName);

// Map an EF1 NPC classname (e.g. "npc_borg", "npc_species8472") to an EF2
// .tik model path (reusing EF2 assets) and optional EF1 custom AI state file.
bool MapEf1NpcClass(const std::string& ef1Class, std::string& outEf2TikModel, std::string& outAiStateFile);

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_EF1_ENTITY_MAP_H
