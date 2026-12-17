/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// libFuzzer harness for DF3 baked lighting format (.dfl v1.0) (AUD-08).

#include "src/asset/dfl.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (!data && size > 0)
	{
		return 0;
	}

	dfl::LightFile lf;
	std::string err;
	std::vector<std::string> warnings;
	if (dfl::ReadBytes(data, size, 0, lf, err, &warnings))
	{
		// Verify round-trip write on valid parsed files when reasonably sized.
		if (lf.pages.size() <= 4 && lf.grid.indices.size() <= 4096)
		{
			std::vector<uint8_t> roundTrip;
			std::string writeErr;
			(void)dfl::WriteBytes(lf, roundTrip, writeErr);
		}
	}

	// Also exercise geometryHash validation path.
	if (data && size >= 8)
	{
		uint64_t expectedHash = 0;
		std::memcpy(&expectedHash, data, 8);
		if (expectedHash != 0)
		{
			dfl::LightFile lf2;
			std::string err2;
			(void)dfl::ReadBytes(data, size, expectedHash, lf2, err2);
		}
	}

	return 0;
}
