/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef DF3_EF2_CGAME_CG_FX_POLICY_H
#define DF3_EF2_CGAME_CG_FX_POLICY_H

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <unordered_map>

// Pure policy helpers for FX scaling, hidden-entity suppression, SVF_SENDONCE
// one-shot tracking, refEntity budget capping, portal params, and EF2 music
// manifest detection (FIX-05).

namespace df3::cgame
{

constexpr int kMaxFxRefEntitiesPerFrame = 900;
constexpr int64_t kFxSoundThrottleUs = 45000LL;

// Effective world scale factor for particles/models emitted by an entity.
inline float ComputeFxScaleFactor(float entScale, float modelDefScale, float childModelScale = 1.0f)
{
    const float e = (entScale > 1e-4f) ? entScale : 1.0f;
    const float m = (modelDefScale > 1e-4f) ? modelDefScale : 1.0f;
    const float c = (childModelScale > 1e-4f) ? childModelScale : 1.0f;
    return e * m * c;
}

// Returns true when an entity should step client emitters and anim FX commands.
// Solid script_models hidden via .hide() keep SVF_NOCLIENT clear and only set RF_DONTDRAW;
// ghost FX models (fx-sparks, fx-explosion) set SOLID_NOT (0) via `ghost`.
inline bool ShouldStepEntityFx(bool hidden, bool dontDraw, int solid)
{
    if (hidden)
        return false;
    if (dontDraw && solid != 0)
        return false;
    return true;
}

// Per-frame FX refEntity cap leaving headroom under MAX_REFENTITIES (2047) for world models.
inline bool AllowFxRefEntity(int submittedFxThisFrame, int maxFxPerFrame = kMaxFxRefEntitiesPerFrame)
{
    return submittedFxThisFrame >= 0 && submittedFxThisFrame < maxFxPerFrame;
}

// Tracks one-shot SVF_SENDONCE entities by (stateKey, spawnGen) so an explosion fires
// exactly once per spawn, never repeats on extra render frames, and fires freshly if
// the server reuses the same entity slot later.
class SendOnceGuard
{
public:
    bool TryConsume(int stateKey, uint32_t spawnGen)
    {
        auto it = consumed_.find(stateKey);
        if (it != consumed_.end() && it->second == spawnGen)
            return false;
        consumed_[stateKey] = spawnGen;
        return true;
    }

    void Clear() { consumed_.clear(); }

private:
    std::unordered_map<int, uint32_t> consumed_;
};

// Rate-limits duplicate 3D FX sound handles played in the same burst window.
class FxSoundThrottle
{
public:
    bool Allow(int32_t sfxHandle, int64_t nowUs, int64_t minIntervalUs = kFxSoundThrottleUs)
    {
        auto it = lastPlayedUs_.find(sfxHandle);
        if (it != lastPlayedUs_.end() && nowUs >= it->second && (nowUs - it->second) < minIntervalUs)
            return false;
        lastPlayedUs_[sfxHandle] = nowUs;
        return true;
    }

    void Clear() { lastPlayedUs_.clear(); }

private:
    std::unordered_map<int32_t, int64_t> lastPlayedUs_;
};

struct PortalRefParams
{
    int rollDegrees = 0;
    int rotateSpeed = 0;
    int rotateFlag = 0;
};

// Converts EF2 portal_surface fields (skinNum = roll/360*256, frame = rotate speed)
// into Vulkan renderer RT_PORTALSURFACE refEntity fields.
inline PortalRefParams BuildPortalRefParams(int ef2SkinNum, int ef2Frame)
{
    PortalRefParams out{};
    out.rollDegrees = (ef2SkinNum != 0) ? static_cast<int>(std::lround(ef2SkinNum * (360.0f / 256.0f))) : 0;
    out.rotateSpeed = ef2Frame;
    out.rotateFlag = (ef2Frame != 0) ? 1 : 0;
    return out;
}

// Returns true when a music/*.dfscript uses EF2's `music { ... }` table rather than
// DF3's dynamic `cue { ... }` manifest, so dfmusic skips it without a false warning.
inline bool IsEf2SoundtrackManifest(std::string_view text)
{
    auto hasBlock = [&](std::string_view kw) -> bool {
        size_t pos = 0;
        while ((pos = text.find(kw, pos)) != std::string_view::npos) {
            const bool leftOk = (pos == 0) || !std::isalnum(static_cast<unsigned char>(text[pos - 1]));
            size_t j = pos + kw.size();
            while (j < text.size() && (text[j] == ' ' || text[j] == '\t' || text[j] == '\r' || text[j] == '\n'))
                ++j;
            if (leftOk && j < text.size() && text[j] == '{')
                return true;
            pos += kw.size();
        }
        return false;
    };
    return hasBlock("music") && !hasBlock("cue");
}

// Stitched worlds place multiple map sections 7000-25000u apart; only actors within the
// active player's section should drive the global boss health bar (FIX-05).
constexpr float kMaxBossHealthUpdateDistance = 6000.0f;

inline bool ShouldUpdateBossHealth(const float actorOrigin[3], const float playerOrigin[3],
                                   float maxDist = kMaxBossHealthUpdateDistance)
{
    const float dx = actorOrigin[0] - playerOrigin[0];
    const float dy = actorOrigin[1] - playerOrigin[1];
    const float dz = actorOrigin[2] - playerOrigin[2];
    return (dx * dx + dy * dy + dz * dz) <= (maxDist * maxDist);
}

// Attached child models inherit parent entity scale (e.g. drull-shuttle scale 0.05 -> attach).
inline float ComputeAttachedChildScale(float parentScale, float childScale)
{
    const float p = (parentScale > 1e-4f) ? parentScale : 1.0f;
    const float c = (childScale > 1e-4f) ? childScale : 1.0f;
    return p * c;
}

// Dialog look-at toward the player only makes sense for nearby gameplay NPCs, not
// scaled portal actors (scale=5 Krindo on viewscreen) or cutscene speakers.
inline bool ShouldApplyDialogLookAt(const float actorOrigin[3], const float playerOrigin[3],
                                    float actorScale, bool useCamera)
{
    if (useCamera)
        return false;
    const float sc = (actorScale > 1e-4f) ? actorScale : 1.0f;
    if (sc > 1.5f)
        return false;
    const float dx = actorOrigin[0] - playerOrigin[0];
    const float dy = actorOrigin[1] - playerOrigin[1];
    const float dz = actorOrigin[2] - playerOrigin[2];
    return (dx * dx + dy * dy + dz * dz) <= (512.0f * 512.0f);
}

} // namespace df3::cgame

#endif // DF3_EF2_CGAME_CG_FX_POLICY_H
