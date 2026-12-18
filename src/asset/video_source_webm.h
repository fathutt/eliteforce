/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_VIDEO_SOURCE_WEBM_H
#define DF3_ASSET_VIDEO_SOURCE_WEBM_H

// IFrameSource implementation backed by WebM + VP9 (libvpx) + Vorbis (stb_vorbis) (CIN-07).

#include "video_source.h"

namespace df3::video
{

// Returns the SourceOpener entry for WebM/VP9/Vorbis (and AV1 hard refusal).
SourceOpener WebmSourceOpener();

// Convenience wrapper opening directly from in-memory bytes.
std::unique_ptr<IFrameSource> OpenWebmSource(std::vector<uint8_t> bytes, std::string& outErr);

} // namespace df3::video

#endif // DF3_ASSET_VIDEO_SOURCE_WEBM_H
