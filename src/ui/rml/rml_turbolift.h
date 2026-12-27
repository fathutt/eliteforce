/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Data-driven Ship Hub Turbolift directory backed by campaign.dfscript (ARCH-01).

#pragma once

#include "rml_episodes.h"

inline int DF3_StoryEpisodeNumber(const df3::CampaignConfig* cfg, const char* mapName)
{
	return cfg ? cfg->StoryEpisodeNumber(mapName) : 0;
}

inline const df3::CampaignEpisode* DF3_NextCampaignEpisode(const df3::CampaignConfig* cfg, int hubEpisodeIndex)
{
	return cfg ? cfg->EpisodeByNumber(hubEpisodeIndex) : nullptr;
}

inline bool DF3_IsTurboliftAvailable(const df3::CampaignConfig* cfg, const char* mapName, int storyEpisode = 0)
{
	return cfg ? cfg->IsTurboliftAvailable(mapName, storyEpisode) : false;
}
