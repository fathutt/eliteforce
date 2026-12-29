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

// Stitched worlds carry one RF_SKYORIGIN per map section; prefer an origin inside
// the camera's stitched section (handles 90k-wide exterior maps cleanly), then
// fall back to nearest Euclidean distance (FIX-06).
inline int SelectNearestSkyOriginIndex(const float viewOrg[3],
                                       const float (*origins)[3],
                                       size_t count,
                                       int viewSection = -1,
                                       const int* originSections = nullptr)
{
    if (!origins || count == 0)
        return -1;
    int bestSection = -1;
    float bestSectionDistSq = -1.0f;
    int bestAny = 0;
    float bestAnyDistSq = -1.0f;
    for (size_t i = 0; i < count; ++i) {
        const float dx = origins[i][0] - viewOrg[0];
        const float dy = origins[i][1] - viewOrg[1];
        const float dz = origins[i][2] - viewOrg[2];
        const float dSq = dx * dx + dy * dy + dz * dz;
        if (bestAnyDistSq < 0.0f || dSq < bestAnyDistSq) {
            bestAnyDistSq = dSq;
            bestAny = static_cast<int>(i);
        }
        if (viewSection >= 0 && originSections && originSections[i] == viewSection) {
            if (bestSectionDistSq < 0.0f || dSq < bestSectionDistSq) {
                bestSectionDistSq = dSq;
                bestSection = static_cast<int>(i);
            }
        }
    }
    return (bestSection >= 0) ? bestSection : bestAny;
}

// Include an entity in the 3D skybox portal pass ONLY if it belongs to the selected
// skyOrigin (never pulling sky/stardome domes from other stitched sections or
// swallowing main-world space battle entities closer to the camera, FIX-06).
inline bool ShouldIncludeInSkyboxPass(const float entOrigin[3],
                                      const float skyOrigin[3],
                                      const float viewOrg[3],
                                      std::string_view modelPath,
                                      bool inSkyPvs)
{
    const float dsx = entOrigin[0] - skyOrigin[0];
    const float dsy = entOrigin[1] - skyOrigin[1];
    const float dsz = entOrigin[2] - skyOrigin[2];
    const float dSkySq = dsx * dsx + dsy * dsy + dsz * dsz;

    const float dcx = entOrigin[0] - viewOrg[0];
    const float dcy = entOrigin[1] - viewOrg[1];
    const float dcz = entOrigin[2] - viewOrg[2];
    const float dCamSq = dcx * dcx + dcy * dcy + dcz * dcz;

    auto containsLower = [](std::string_view hay, std::string_view needle) -> bool {
        if (needle.empty() || hay.size() < needle.size())
            return false;
        for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
            bool ok = true;
            for (size_t j = 0; j < needle.size(); ++j) {
                const char a = static_cast<char>(std::tolower(static_cast<unsigned char>(hay[i + j])));
                if (a != needle[j]) {
                    ok = false;
                    break;
                }
            }
            if (ok)
                return true;
        }
        return false;
    };

    const bool isSkyModel = containsLower(modelPath, "stardome") || containsLower(modelPath, "sky/");
    // Sky dome models anchored directly on this skyOrigin (e.g. sky_brecha-rift 19u from sky0)
    // stay strictly local to their own skyOrigin and never bleed across stitched sections.
    if (isSkyModel) {
        if (dSkySq <= 1024.0f * 1024.0f)
            return true;
        return inSkyPvs && (dSkySq < 2560.0f * 2560.0f) && (dSkySq < dCamSq);
    }
    return inSkyPvs && (dSkySq < 2048.0f * 2048.0f) && (dSkySq < dCamSq);
}

// Compute camera-facing ribbon perpendicular vector for a beam segment [start, end].
// Handles collinear viewmodel fire rays (where start ~ viewOrg) without collapsing to zero (FIX-06).
inline void ComputeBeamBillboardUp(const float start[3],
                                   const float end[3],
                                   const float viewOrg[3],
                                   const float fallbackUp[3],
                                   float outUp[3])
{
    const float v1[3] = { start[0] - viewOrg[0], start[1] - viewOrg[1], start[2] - viewOrg[2] };
    const float v2[3] = { end[0] - viewOrg[0], end[1] - viewOrg[1], end[2] - viewOrg[2] };
    float up[3] = {
        v1[1] * v2[2] - v1[2] * v2[1],
        v1[2] * v2[0] - v1[0] * v2[2],
        v1[0] * v2[1] - v1[1] * v2[0]
    };
    float len = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    if (len < 1e-4f) {
        // Collinear ray (e.g. firing straight down view axis): cross beam dir with camera up.
        const float dir[3] = { end[0] - start[0], end[1] - start[1], end[2] - start[2] };
        up[0] = dir[1] * fallbackUp[2] - dir[2] * fallbackUp[1];
        up[1] = dir[2] * fallbackUp[0] - dir[0] * fallbackUp[2];
        up[2] = dir[0] * fallbackUp[1] - dir[1] * fallbackUp[0];
        len = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    }
    if (len < 1e-4f) {
        up[0] = fallbackUp[0]; up[1] = fallbackUp[1]; up[2] = fallbackUp[2];
        len = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    }
    if (len < 1e-4f) {
        outUp[0] = 0.0f; outUp[1] = 0.0f; outUp[2] = 1.0f;
        return;
    }
    outUp[0] = up[0] / len;
    outUp[1] = up[1] / len;
    outUp[2] = up[2] / len;
}

// RND-01: Sliding dynamic light emitted along an active energy beam so corridors,
// bulkheads, and volumetric Borg fog respond dynamically to phaser/disruptor fire.
constexpr int kMaxBeamLightsPerFrame = 8;

struct BeamSlideLight
{
    bool valid = false;
    float origin[3] = { 0.0f, 0.0f, 0.0f };
    float radius = 0.0f;
    float rgb[3] = { 0.0f, 0.0f, 0.0f };
};

inline BeamSlideLight ComputeBeamSlideLight(
    const float start[3],
    const float end[3],
    const float viewOrg[3],
    float halfWidth,
    const float color[3],
    float alpha)
{
    BeamSlideLight out{};
    if (alpha <= 0.05f)
        return out;
    const float dx = end[0] - start[0];
    const float dy = end[1] - start[1];
    const float dz = end[2] - start[2];
    const float lenSq = dx * dx + dy * dy + dz * dz;
    if (lenSq < 1.0f)
        return out;

    const float vx = viewOrg[0] - start[0];
    const float vy = viewOrg[1] - start[1];
    const float vz = viewOrg[2] - start[2];
    const float t = std::clamp((vx * dx + vy * dy + vz * dz) / lenSq, 0.15f, 0.85f);

    out.valid = true;
    out.origin[0] = start[0] + dx * t;
    out.origin[1] = start[1] + dy * t;
    out.origin[2] = start[2] + dz * t;
    const float a = std::clamp(alpha, 0.0f, 1.0f);
    const float w = std::clamp(halfWidth, 0.5f, 16.0f);
    out.radius = std::clamp(w * 22.0f + 48.0f, 64.0f, 180.0f) * std::clamp(a, 0.35f, 1.0f);
    const float gain = 0.55f * a;
    out.rgb[0] = std::clamp(color[0], 0.0f, 2.0f) * gain;
    out.rgb[1] = std::clamp(color[1], 0.0f, 2.0f) * gain;
    out.rgb[2] = std::clamp(color[2], 0.0f, 2.0f) * gain;
    return out;
}

// ENV-01: Classifies explosion/detonation FX and one-shot model names that should
// emit physical JoltPhysics 3D shrapnel and spark/smoke bursts via DebrisPool.
struct ExplosionDebrisSpec
{
    bool spawn = false;
    bool metal = true;
    bool hotEmbers = true;
    float radius = 48.0f;
    float intensity = 1.0f;
    int pieceCount = 12;
};

inline ExplosionDebrisSpec ClassifyExplosionDebris(std::string_view fxName)
{
    ExplosionDebrisSpec out{};
    if (fxName.empty())
        return out;

    auto containsLower = [&](std::string_view needle) -> bool {
        if (needle.empty() || fxName.size() < needle.size())
            return false;
        for (size_t i = 0; i + needle.size() <= fxName.size(); ++i) {
            bool ok = true;
            for (size_t j = 0; j < needle.size(); ++j) {
                const char a = static_cast<char>(std::tolower(static_cast<unsigned char>(fxName[i + j])));
                if (a != needle[j]) {
                    ok = false;
                    break;
                }
            }
            if (ok)
                return true;
        }
        return false;
    };

    if (containsLower("trail") || containsLower("muzzle") || containsLower("beam") ||
        containsLower("steam") || containsLower("blood") || containsLower("shield")) {
        return out;
    }

    const bool directBoom = containsLower("explo") || containsLower("detonat") ||
                            containsLower("blast") || containsLower("grenade") ||
                            containsLower("bomb") || containsLower("warhead") ||
                            containsLower("shatter") || containsLower("rubble") ||
                            containsLower("destruct");
    const bool ordnanceHit = (containsLower("torpedo") || containsLower("photon") || containsLower("quantum")) &&
                             (containsLower("hit") || containsLower("impact") || containsLower("boom") || containsLower("burst"));
    if (!directBoom && !ordnanceHit)
        return out;

    out.spawn = true;
    out.metal = !(containsLower("rock") || containsLower("stone") || containsLower("rubble") ||
                  containsLower("concrete") || containsLower("wall") || containsLower("dirt") ||
                  containsLower("earth") || containsLower("ground") || containsLower("wood"));
    out.hotEmbers = !containsLower("shatter");

    if (containsLower("large") || containsLower("big") || containsLower("huge") ||
        containsLower("heavy") || containsLower("mega") || containsLower("torpedo") ||
        containsLower("quantum") || containsLower("photon")) {
        out.radius = 72.0f;
        out.intensity = 1.35f;
        out.pieceCount = 18;
    } else if (containsLower("small") || containsLower("mini") || containsLower("minor")) {
        out.radius = 32.0f;
        out.intensity = 0.75f;
        out.pieceCount = 8;
    } else {
        out.radius = 48.0f;
        out.intensity = 1.0f;
        out.pieceCount = 12;
    }
    return out;
}

// FX-02: Pure GPU FX mode/flag packing matching tr_fx_batch.h and fx_particle.frag
// without adding a game -> render include edge (layering_baseline.txt = 0).
inline constexpr uint32_t kFxShaderFlagBlackbody = 8u;   // bit 3 (pre-shifted for modeRaw >> 3)
inline constexpr uint32_t kFxShaderFlagInnerGlow = 16u;  // bit 4 (pre-shifted for modeRaw >> 3)
inline constexpr uint32_t kFxShaderFlagColdVapor = 128u; // bit 7 (16 << 3 in fx_particle.frag)

struct BillboardShaderMode
{
    uint32_t modeAndFlags = 0u;
    float fireParamZ = 0.0f;
};

inline BillboardShaderMode BuildBillboardShaderMode(
    float blackbody,
    float innerGlow,
    float erosion,
    uint8_t vacMode,
    bool inVacuum)
{
    BillboardShaderMode out{};
    if (inVacuum && (vacMode == 2 || vacMode == 3)) {
        out.modeAndFlags = kFxShaderFlagColdVapor;
        out.fireParamZ = std::clamp(erosion, 0.0f, 1.0f);
        return out;
    }
    if (blackbody > 0.0f) {
        out.modeAndFlags = kFxShaderFlagBlackbody;
        out.fireParamZ = (erosion > 0.0f)
            ? std::clamp(erosion, 0.0f, 1.0f)
            : std::clamp(blackbody, 0.0f, 1.0f);
        return out;
    }
    if (innerGlow > 0.0f) {
        out.modeAndFlags = kFxShaderFlagInnerGlow;
        out.fireParamZ = std::max(0.0f, innerGlow);
        return out;
    }
    out.modeAndFlags = 0u;
    out.fireParamZ = std::clamp(erosion, 0.0f, 1.0f);
    return out;
}

struct LineShaderMode
{
    uint32_t modeAndFlags = 4u; // RFX_MODE_ENERGY_BEAM
    float widthStart = 1.0f;
    float widthEnd = 1.0f;
    bool emitSlideLight = true;
};

inline LineShaderMode BuildLineShaderMode(
    bool velocityStreak,
    float rawWidthStart,
    float rawWidthEnd,
    uint8_t vacMode,
    bool inVacuum)
{
    LineShaderMode out{};
    if (velocityStreak) {
        const uint32_t coldFlag = (inVacuum && vacMode == 3) ? kFxShaderFlagColdVapor : 0u;
        out.modeAndFlags = 3u | coldFlag; // RFX_MODE_VELOCITY_STREAK
        out.widthStart = std::clamp(rawWidthStart, 0.35f, 32.0f);
        out.widthEnd = std::clamp(rawWidthEnd > 0.0f ? rawWidthEnd : (out.widthStart * 0.25f), 0.15f, 32.0f);
        out.emitSlideLight = false;
        return out;
    }
    out.modeAndFlags = 4u; // RFX_MODE_ENERGY_BEAM
    out.widthStart = std::clamp(rawWidthStart, 0.5f, 32.0f);
    out.widthEnd = std::clamp(rawWidthEnd > 0.0f ? rawWidthEnd : rawWidthStart, 0.5f, 32.0f);
    out.emitSlideLight = true;
    return out;
}

} // namespace df3::cgame

#endif // DF3_EF2_CGAME_CG_FX_POLICY_H
