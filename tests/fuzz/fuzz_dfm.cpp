/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// libFuzzer harness for DF3 material format (.dfm, @version 2 / @kind dfm)
// (AUD-08).

#include "src/asset/dfm.h"
#include "src/core/dfm_load.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (!data && size > 0)
	{
		return 0;
	}

	const std::string_view text(data ? reinterpret_cast<const char*>(data) : "", size);

	// 1. Self-contained parse.
	{
		df3::dfm::MaterialDef mat;
		std::vector<std::string> warnings;
		std::string err;
		(void)df3::dfm::Parse(text, "fuzz.dfm", mat, warnings, err);
	}

	// 2. Load with a tiny in-memory ReadFn so @include + @extend %base are covered.
	{
		static constexpr const char* kBaseDfm =
			"@version 2\n"
			"@kind dfm\n"
			"%base_metal {\n"
			"  roughness: 0.35\n"
			"  normal_scale: (1, 1, 0)\n"
			"}\n";
		const dfscript::ReadFn read = [](const std::string& path, std::string& out, std::string& readErr) -> bool {
			if (path == "base.dfm" || path == "shared/base.dfm")
			{
				out = kBaseDfm;
				return true;
			}
			readErr = "not found";
			return false;
		};
		df3::dfm::MaterialDef mat;
		std::vector<std::string> warnings;
		std::string err;
		(void)df3::dfm::Load(text, "fuzz.dfm", read, mat, warnings, err);
	}

	// 3. Path normalization helpers on short inputs.
	if (size > 0 && size <= 512)
	{
		(void)df3::dfm::MaterialPath(text);
		(void)df3::dfm::SingularDataPath(text);
		(void)df3::dfm::NormalizeStem(text);
	}

	return 0;
}
