/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef DF3_EF2_CGAME_CG_SOUND_ROUTE_H
#define DF3_EF2_CGAME_CG_SOUND_ROUTE_H

// Pure sound/voice routing & stitched-world distance culling rules (FIX-02).

namespace df3::cgame
{

constexpr float kLevelWideMinDist = 5000.0f;
constexpr float kSpatialCullDist = 2400.0f;
constexpr float kCutsceneVoiceDist = 1400.0f;
constexpr float kLoopCullDist = 2200.0f;

enum class SoundRoute
{
    Cull,
    LocalGlobalVoice,
    LocalUi,
    Spatial3D,
};

struct SoundRouteInput
{
    int channel = 0;
    bool isDialogPath = false;
    bool hasOrigin = false;
    float minDist = -1.0f;
    float distToListener = 0.0f;
    bool inCutscene = false;
};

struct SoundRouteResult
{
    SoundRoute route = SoundRoute::Spatial3D;
    bool allowSubtitleAndLipsync = false;
};

inline SoundRouteResult RouteEf2Sound(const SoundRouteInput& in)
{
    const bool isVoiceChan = (in.channel == 3 || in.channel == 6 || in.channel == 7 || in.isDialogPath);
    const bool isLocalChan = (in.channel == 1 || in.channel == 9 || in.channel == 10 || in.channel == 13);
    // EF2 passes minDist == -1 (DEFAULT_MIN_DIST) for ordinary 3D entity sounds and
    // >= LEVEL_WIDE_MIN_DIST_CUTOFF (~5000-10000) for true comlinks / level-wide audio.
    const bool isLevelWide = !in.hasOrigin || isLocalChan || (in.minDist >= kLevelWideMinDist);

    SoundRouteResult res{};
    if (isLevelWide) {
        res.route = isVoiceChan ? SoundRoute::LocalGlobalVoice : SoundRoute::LocalUi;
        res.allowSubtitleAndLipsync = in.isDialogPath;
        return res;
    }

    // Spatial 3D entity sound: cull distant stitched sub-map sections so off-deck AI
    // combat shouts and gunfire never bleed into the active room or cutscene.
    if (in.distToListener > kSpatialCullDist) {
        res.route = SoundRoute::Cull;
        res.allowSubtitleAndLipsync = false;
        return res;
    }

    if (in.inCutscene && isVoiceChan) {
        if (in.distToListener <= kCutsceneVoiceDist) {
            res.route = SoundRoute::LocalGlobalVoice;
            res.allowSubtitleAndLipsync = in.isDialogPath;
        } else {
            res.route = SoundRoute::Cull;
            res.allowSubtitleAndLipsync = false;
        }
        return res;
    }

    res.route = SoundRoute::Spatial3D;
    res.allowSubtitleAndLipsync = in.isDialogPath && (in.distToListener <= kCutsceneVoiceDist);
    return res;
}

inline bool ShouldCullLoopSound(float distToListener)
{
    return distToListener > kLoopCullDist;
}

} // namespace df3::cgame

#endif // DF3_EF2_CGAME_CG_SOUND_ROUTE_H
