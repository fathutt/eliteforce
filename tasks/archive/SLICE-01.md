---
id: "SLICE-01"
title: "M4: вертикальный срез — 1-я миссия Borg Sphere полностью проходима от старта до"
status: completed
effort: m
tags: ["slice", "срез"]
phase: "m04-cgame-ui-slice"
completed_at: 2026-12-25
---

## Задача
M4: вертикальный срез — 1-я миссия Borg Sphere полностью проходима от старта до финала с HUD, звуком, липсинком и сохранениями
- **Источник:** SCOPE.md / PORT_NOTES.md (СЛОВО ВЛАДЕЛЬЦА 25.12)

## Заметки
- 25.12: вертикальный срез 1-й миссии Borg Sphere (7 карт m1l1a..m1l3-borg_boss с .dfnav): тёмный космический clearcolor, живой .dfls липсинк на MORPH_*, музыка .mus в OpenAL (200 refills, 0 errors), save/load с .map-метаданными, бесшовные переходы changelevel/$spawnspot, фикс L_ShutdownEvents/CL_MapLoading; проверено в Vulkan (0 утечек) и --null-gpu (7/7 карт + save/load + killserver re-init)
