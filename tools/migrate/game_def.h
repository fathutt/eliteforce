/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_MIGRATE_GAME_DEF_H
#define DF3_TOOLS_MIGRATE_GAME_DEF_H

// Converters from retail JK2/JKA ext_data text formats (.dat, .sab, .veh,
// .vwp, .npc / NPCs.cfg) into strict .dfscript sections matching
// docs/DF3/DF3-Game-Description-Keys.md (FMT-14 / AST-02).
// Note: .efx is intentionally excluded per owner decision 06.12.

#include <string>

namespace df3migrate
{

bool ConvertWeaponsDatToDfscript( const std::string& input, std::string& out, std::string& err );
bool ConvertItemsDatToDfscript( const std::string& input, std::string& out, std::string& err );
bool ConvertSabersToDfscript( const std::string& input, std::string& out, std::string& err );
bool ConvertVehiclesToDfscript( const std::string& input, std::string& out, std::string& err );
bool ConvertVehicleWeaponsToDfscript( const std::string& input, std::string& out, std::string& err );
bool ConvertActorsToDfscript( const std::string& input, std::string& out, std::string& err );

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_GAME_DEF_H
