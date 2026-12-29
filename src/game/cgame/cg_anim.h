/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef DF3_EF2_CGAME_CG_ANIM_H
#define DF3_EF2_CGAME_CG_ANIM_H

// Thin POD animation facade for ef2_cgame (delegates asset-level pose,
// spring, facial, and IK evaluation to game_host hz_anim_runtime).

#include "src/server/hz_anim_runtime.h"

#include <cstdint>

namespace df3::anim
{

constexpr int kEf2AnimBlendBit = (1 << 10);

inline int ResolveEf2TorsoAnim(int rawEf2TorsoAnim)
{
    return (rawEf2TorsoAnim & kEf2AnimBlendBit) ? rawEf2TorsoAnim : 0;
}

} // namespace df3::anim

void CG_Anim_Init();
void CG_Anim_Shutdown();
void CG_Anim_BeginFrame(float dtSec, int64_t timeUs);
void CG_Anim_TriggerHitFlinch(int stateKey, float intensity = 1.0f, float dirSign = 1.0f);
void CG_Anim_TriggerViewmodelRecoil(float strength = 1.0f, bool altFire = false);
bool CG_Anim_GetFootProbeXY(const ef2_sv::Ef2Server& sv,
                            int stateKey,
                            int modelIndex,
                            float outModelXY[2][2]);
bool CG_Anim_EvaluateEntity(const ef2_sv::Ef2Server& sv,
                            const ef2_sv::AnimEvalInput& in,
                            ef2_sv::AnimEvalOutput& out);

#endif // DF3_EF2_CGAME_CG_ANIM_H
