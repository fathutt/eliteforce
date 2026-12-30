/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// libFuzzer harness for DF3 .dfscript (@kind data / music / dfm / script)
// parser, @include/@extend resolver, and script code grammar (AUD-08).

#include "src/core/dfscript.h"
#include "tools/migrate/dfscript_code.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace
{

void ExerciseValues(const dfscript::Node& node)
{
	if (!node.bBlock)
	{
		int iv = 0;
		double fv = 0.0;
		bool bv = false;
		double v3[3] = {};
		std::string w;
		std::string err;
		(void)dfscript::Int(node, iv, err);
		(void)dfscript::Float(node, fv, err);
		(void)dfscript::Bool(node, bv, err);
		(void)dfscript::Vector3(node, v3, err);
		(void)dfscript::Word(node, w, err);
		return;
	}
	for (const auto& kid : node.kids)
	{
		ExerciseValues(kid);
	}
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (!data && size > 0)
	{
		return 0;
	}

	const char* text = data ? reinterpret_cast<const char*>(data) : "";

	// 1. Declarative .dfscript parser + @extend resolution + typed getters.
	{
		dfscript::File file;
		std::string err;
		if (dfscript::Parse(text, size, "fuzz.dfscript", file, err))
		{
			if (file.kind != dfscript::Kind::Script)
			{
				(void)dfscript::ResolveExtends(file.sections, err);
				for (const auto& sec : file.sections)
				{
					ExerciseValues(sec);
				}
			}
		}
	}

	// 2. Procedural @kind script parser.
	{
		dfscript::Script script;
		std::string err;
		(void)dfscript::ParseScript(text, size, "fuzz_code.dfscript", script, err);
	}

	// 3. Multi-file @include / @extend resolution (split input on first NUL byte if present).
	{
		const void* nul = (data && size > 0) ? std::memchr(data, 0, size) : nullptr;
		std::string mainFile;
		std::string incFile;
		if (nul)
		{
			const size_t cut = static_cast<const uint8_t*>(nul) - data;
			mainFile.assign(text, cut);
			incFile.assign(text + cut + 1, size - cut - 1);
		}
		else
		{
			mainFile.assign(text, size);
			incFile = "@version 1\n@kind data\nweapons { %base { damage: 10 } }\n";
		}

		const dfscript::ReadFn read = [&](const std::string& path, std::string& out, std::string& readErr) -> bool {
			if (path == "main.dfscript")
			{
				out = mainFile;
				return true;
			}
			if (path == "inc.dfscript" || path == "shared/inc.dfscript")
			{
				out = incFile;
				return true;
			}
			readErr = "not found";
			return false;
		};

		dfscript::Doc doc;
		std::string err;
		(void)dfscript::Load({ "main.dfscript" }, read, doc, err);

		dfscript::Script script;
		(void)dfscript::LoadScript("main.dfscript", read, script, err);
	}

	return 0;
}
