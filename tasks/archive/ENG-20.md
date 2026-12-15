---
id: "ENG-20"
title: "Расширение r_hotReload (.ktx2, .dfo), dev-команды"
status: completed
tags: ["eng"]
completed_at: 2026-12-15
---

## Задача
Расширение r_hotReload (.ktx2, .dfo), dev-команды reload_strings/dev_runscript/restart_cinematic, df3bake --ibl-only/--preset и таргетный rtx_build_r3.bat
- **Источник:** art-to-engine-pipeline.md (P0-2, P2) + СЛОВО ВЛАДЕЛЬЦА 15.12
- **Файл:** src/client/cl_hotreload.{h,cpp}, src/render/vulkan/{vk_image,tr_dfo}.cpp, src/game/common/script/game_script.cpp, tools/bake/main.cpp, temp/df3/rtx_build_r3.bat

## Заметки
- 15.12: Расширен r_hotReload (.ktx2 2D + in-place reload IBL-зондов R_DfwReloadIblProbeKtx2, in-place reload .dfo RE_ReloadModelByPath), добавлены dev-команды reload_strings, dev_runscript и restart_cinematic (devMode 1), df3bake --ibl-only и --preset draft|final, таргетный rtx_build_r3.bat. Полный гейт policy/release/tests(84/84)/smokenav/smoke/smokejo зелёный.
