/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

#include <cstddef>
#include <string>

// Lowers a single @version 1 / @kind data .dfscript file containing
// `sectionName` ("templates", "vehicles", or "vehicle_weapons") into the
// Q3 brace-block text expected by NPCParms / VehicleParms / VehWeaponParms.
// Returns false with a diagnostic in `err` on invalid .dfscript syntax or
// missing header/section.
bool DF3_DfscriptToQ3Parms(
	const char* text,
	size_t len,
	const char* sourceName,
	const char* sectionName,
	std::string& outQ3,
	std::string& err );
