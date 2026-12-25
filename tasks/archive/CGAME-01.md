---
id: "CGAME-01"
title: "M4: восстановить/реализовать cgame EF2"
status: completed
effort: xl
tags: ["cgame", "клиент"]
phase: "m04-cgame-ui-slice"
completed_at: 2026-12-25
---

## Задача
M4: восстановить/реализовать cgame EF2 (оружие от 1-го лица, анимации/теги/морфы, камера, трикодер viewmodes) и подключить dffx эффекты
- **Источник:** SCOPE.md / PORT_NOTES.md (СЛОВО ВЛАДЕЛЬЦА 25.12)

## Заметки
- 25.12: Реализован нативный cgame EF2 (src/game/ef2_cgame/cg_main.cpp) + прямой GPU-скиннинг и морфы в rd-vulkan (refEntity_t::dfoSkinMatrices/dfoMorphWeights -> tr_dfo.cpp FramePoseEntry) + ModelDef::EvaluatePoseAndSkin + WorldCollision::WriteAreaMask + иерархия аттачментов к тегам + 1st-person viewmodel с bob + ET_BEAM/ET_SPRITE/dlights + 3D skyportal (RF_SKYORIGIN -> RDF_SKYBOXPORTAL) + трикодер viewmodes + ps.blend + letterbox + извлечение всех 6 945 аудиофайлов EF2 в df3migrate ef2-runtime. Проверено: ef2_server_test + dfo_model_def_test + живой Vulkan 1.4 скриншот m1l1a-borg_sphere (borg_live_v6.png, OpenAL 4 played, 0 Vulkan leaks).
