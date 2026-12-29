---
id: "REF-06"
title: "Волна R2.2: полная двусторонняя изоляция слоёв (0 нарушений layering)"
status: completed
effort: l
tags: ["ref", "engine"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Волна R2.2: полная двусторонняя изоляция слоёв game <-> render и game <-> asset, разрыв цикла game <-> game_host — перенос tr_types.h в core/render_types.h и tr_public.h в client/render_api.h, вынос asset-мостов cgame/fgame в hz_server/physics/dffx при check_interface.py <= 352 и 0 записей в layering_baseline.txt
- **Файл:** src/core/, src/client/, src/platform/sdl/, src/render/, src/server/, src/game/, src/engine/api/, tools/ci/check_layering.py

## Заметки
- 29.12: REF-06 закрыт: tr_types.h -> core/render_types.h, tr_public.h -> client/render_api.h, cgameExport_t -> engine/api/cg_public.h (check_interface=333), hz_server/hz_world_col Pimpl, asset/dfscript/ragdoll-мосты в game_host (hz_asset_bridge/hz_fx_bridge/hz_anim_runtime), 0 нарушений check_layering (baseline=0), 156/156 ctest + hz_server_test + 7/7 CI.
