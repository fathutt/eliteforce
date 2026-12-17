/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// libFuzzer harness for DF3 world format (.dfw v1/v2) (AUD-08).

#include "src/asset/dfw.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (!data && size > 0)
	{
		return 0;
	}

	dfw::World world;
	std::string err;
	std::vector<std::string> warnings;
	if (dfw::ReadBytes(data, size, world, err, &warnings))
	{
		(void)dfw::ComputeGeometryHash(world);
		(void)dfw::FormatEntitiesToText(world.entityList);

		if (!world.clusterBvh.empty() && !world.clusterOrder.empty())
		{
			const float qMins[3] = { -1024.0f, -1024.0f, -1024.0f };
			const float qMaxs[3] = { 1024.0f, 1024.0f, 1024.0f };
			std::vector<uint32_t> hits;
			dfw::QueryBvhBox(world.clusterBvh, world.clusterOrder, qMins, qMaxs, hits);
		}
	}

	// Also exercise legacy entity text parsing on short slices.
	if (data && size > 0 && size <= 8192)
	{
		std::vector<dfw::Entity> ents;
		(void)dfw::ParseLegacyEntitiesText(std::string(reinterpret_cast<const char*>(data), size), ents);
	}

	return 0;
}
