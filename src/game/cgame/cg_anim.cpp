/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "src/game/cgame/cg_anim.h"

void CG_Anim_Init()
{
    hz_sv::AnimRuntime_Init();
}

void CG_Anim_Shutdown()
{
    hz_sv::AnimRuntime_Shutdown();
}

void CG_Anim_BeginFrame(float dtSec, int64_t timeUs)
{
    hz_sv::AnimRuntime_BeginFrame(dtSec, timeUs);
}

void CG_Anim_TriggerHitFlinch(int stateKey, float intensity, float dirSign)
{
    hz_sv::AnimRuntime_TriggerHitFlinch(stateKey, intensity, dirSign);
}

void CG_Anim_TriggerViewmodelRecoil(float strength, bool altFire)
{
    hz_sv::AnimRuntime_TriggerViewmodelRecoil(strength, altFire);
}

bool CG_Anim_GetFootProbeXY(const hz_sv::HazardServer& sv,
                            int stateKey,
                            int modelIndex,
                            float outModelXY[2][2])
{
    return hz_sv::AnimRuntime_GetFootProbeXY(sv, stateKey, modelIndex, outModelXY);
}

bool CG_Anim_EvaluateEntity(const hz_sv::HazardServer& sv,
                            const hz_sv::AnimEvalInput& in,
                            hz_sv::AnimEvalOutput& out)
{
    return hz_sv::AnimRuntime_EvaluateEntity(sv, in, out);
}

bool CG_Anim_MaskSkinMatrices(const hz_sv::HazardServer& sv,
                              int modelIndex,
                              hz_sv::AnimBoneSubset subset,
                              const float* fullSkinMatrices,
                              int numBones,
                              std::vector<float>& outMaskedSkin)
{
    return hz_sv::AnimRuntime_MaskSkinMatrices(sv, modelIndex, subset, fullSkinMatrices, numBones, outMaskedSkin);
}
