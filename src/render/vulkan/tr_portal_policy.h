/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef DF3_RENDER_VULKAN_TR_PORTAL_POLICY_H
#define DF3_RENDER_VULKAN_TR_PORTAL_POLICY_H

#include <cmath>

// Pure portal culling and orientation helpers shared by tr_main.cpp / tr_dfw.cpp
// and unit-tested without Vulkan dependencies (FIX-05).

namespace df3::portal
{

// Only cull portals by distance when a positive fade/portalRange is configured;
// portal-only shaders without alphaGen portal leave portalRange == 0 (infinite).
inline bool ShouldCullPortalByRange(float shortestDistSq, float portalRange)
{
    return portalRange > 0.0f && shortestDistSq > (portalRange * portalRange);
}

// Orthonormal portal surface basis aligned to world +Z for vertical/tilted portals
// so EF2 portal_camera views (default roll 0) stay right-side-up on +Y viewscreens.
inline void BuildPortalSurfaceBasis(const float normal[3], float outAxis1[3], float outAxis2[3])
{
    if (std::fabs(normal[2]) < 0.99f)
    {
        // cross(worldUp(0,0,1), normal) = (-normal.y, normal.x, 0)
        outAxis1[0] = -normal[1];
        outAxis1[1] = normal[0];
        outAxis1[2] = 0.0f;
        const float len = std::sqrt(outAxis1[0] * outAxis1[0] + outAxis1[1] * outAxis1[1]);
        if (len > 1e-6f)
        {
            outAxis1[0] /= len;
            outAxis1[1] /= len;
        }
    }
    else
    {
        // Floor/ceiling portal: project world +X onto the portal plane.
        const float dot = normal[0];
        outAxis1[0] = 1.0f - dot * normal[0];
        outAxis1[1] = -dot * normal[1];
        outAxis1[2] = -dot * normal[2];
        const float len = std::sqrt(outAxis1[0] * outAxis1[0] + outAxis1[1] * outAxis1[1] + outAxis1[2] * outAxis1[2]);
        if (len > 1e-6f)
        {
            outAxis1[0] /= len;
            outAxis1[1] /= len;
            outAxis1[2] /= len;
        }
    }
    outAxis2[0] = normal[1] * outAxis1[2] - normal[2] * outAxis1[1];
    outAxis2[1] = normal[2] * outAxis1[0] - normal[0] * outAxis1[2];
    outAxis2[2] = normal[0] * outAxis1[1] - normal[1] * outAxis1[0];
}

// Align winding-derived plane normal/dist with the cluster's front-facing vertex normal.
inline void AlignPortalPlaneToNormal(float planeNormal[3], float& planeDist, const float vertNormal[3])
{
    const float d = planeNormal[0] * vertNormal[0] + planeNormal[1] * vertNormal[1] + planeNormal[2] * vertNormal[2];
    if (d < 0.0f)
    {
        planeNormal[0] = -planeNormal[0];
        planeNormal[1] = -planeNormal[1];
        planeNormal[2] = -planeNormal[2];
        planeDist = -planeDist;
    }
}

} // namespace df3::portal

#endif // DF3_RENDER_VULKAN_TR_PORTAL_POLICY_H
