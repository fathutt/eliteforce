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
    ef2_sv::AnimRuntime_Init();
}

void CG_Anim_Shutdown()
{
    ef2_sv::AnimRuntime_Shutdown();
}

void CG_Anim_BeginFrame(float dtSec, int64_t timeUs)
{
    ef2_sv::AnimRuntime_BeginFrame(dtSec, timeUs);
}

void CG_Anim_TriggerHitFlinch(int stateKey, float intensity, float dirSign)
{
    ef2_sv::AnimRuntime_TriggerHitFlinch(stateKey, intensity, dirSign);
}

void CG_Anim_TriggerViewmodelRecoil(float strength, bool altFire)
{
    ef2_sv::AnimRuntime_TriggerViewmodelRecoil(strength, altFire);
}

bool CG_Anim_GetFootProbeXY(const ef2_sv::Ef2Server& sv,
                            int stateKey,
                            int modelIndex,
                            float outModelXY[2][2])
{
    return ef2_sv::AnimRuntime_GetFootProbeXY(sv, stateKey, modelIndex, outModelXY);
}

bool CG_Anim_EvaluateEntity(const ef2_sv::Ef2Server& sv,
                            const ef2_sv::AnimEvalInput& in,
                            ef2_sv::AnimEvalOutput& out)
{
    return ef2_sv::AnimRuntime_EvaluateEntity(sv, in, out);
}
