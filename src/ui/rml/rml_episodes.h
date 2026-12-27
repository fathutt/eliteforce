/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Data-driven Season / Episode catalog backed by campaign.dfscript (ARCH-01).

#pragma once

#include "core/ef_campaign_config.h"

#include <string>

inline std::string DF3_NormalizeEpisodeMapName(const char* rawMap)
{
	return df3::NormalizeCampaignMapName(rawMap);
}

inline const df3::CampaignEpisode* DF3_FindEpisodeForMap(const df3::CampaignConfig* cfg, const char* rawMap)
{
	return cfg ? cfg->FindEpisodeForMap(rawMap) : nullptr;
}

#ifdef DF3_RMLUI
const df3::CampaignConfig* CL_RmlCampaignConfig(void);
#endif
