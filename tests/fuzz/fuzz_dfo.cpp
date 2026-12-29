/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// libFuzzer harness for DF3 object/model/clip format (.dfo 2.0 + DF3 profile)
// (AUD-08).

#include "src/asset/dfo.h"
#include "src/asset/dfo_anim.h"
#include "src/asset/dfo_df3.h"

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

	uint32_t compilerVer = 0;
	uint64_t sourceHash = 0;
	(void)dfo_df3::ReadInfo(data, size, compilerVer, sourceHash);

	// 1. Generic .dfo 2.0 container path (any profile).
	{
		DfoAsset base;
		std::string err;
		if (df2Dfo_Read(data, size, base, err))
		{
			float mins[3] = {}, maxs[3] = {};
			df2Dfo_Bounds(base, mins, maxs);
		}
	}

	// 2. Full DF3 profile + extension validation + skeleton/clip decoding.
	{
		DfoAsset dfo;
		dfo_df3::Extension ext;
		std::vector<std::string> warnings;
		std::string err;
		if (dfo_df3::Read(data, size, dfo, ext, warnings, err, "fuzz.dfo"))
		{
			dfo_anim::Skeleton skel;
			std::string animErr;
			if (dfo_anim::Skeleton::FromDfo(dfo, ext, skel, animErr))
			{
				std::vector<dfo_anim::BonePose> local;
				dfo_anim::FillRestPose(skel, local);
				std::vector<dfo_anim::Mat3x4> world;
				dfo_anim::ComputeWorldMatrices(skel, local, world);
				std::vector<dfo_anim::Mat3x4> skin;
				dfo_anim::ComputeSkinMatrices(skel, world, skin);

				dfo_anim::Clip clip;
				if (dfo_anim::Clip::FromDfo(dfo, ext, clip, animErr))
				{
					const dfo_anim::ClipBinding binding = dfo_anim::ClipBinding::Bind(clip, skel);
					dfo_anim::SampleClip(clip, binding, skel, 0.25f, local, clip.IsLooping());
				}
			}
		}
	}

	return 0;
}
