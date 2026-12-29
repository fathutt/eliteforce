/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef HZ_SERVER_FX_BRIDGE_H
#define HZ_SERVER_FX_BRIDGE_H

// Game-host bridge extracting dffx::EffectDesc from dfo_model::ModelDef
// init/anim commands so cgame never includes src/asset/dfo_model_def.h.

#include "dffx/dffx_host.h"
#include "dffx/dffx_registry.h"

namespace hz_sv
{

class HazardServer;

dffx::EffectId BuildModelInitEffect(const HazardServer& sv,
									int modelIndex,
									dffx::IHost& host,
									dffx::EffectLibrary& library);

dffx::EffectId BuildModelAnimEffect(const HazardServer& sv,
									int modelIndex,
									int animIdx,
									dffx::IHost& host,
									dffx::EffectLibrary& library);

} // namespace hz_sv

#endif // HZ_SERVER_FX_BRIDGE_H
