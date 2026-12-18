---
id: "ARC-97"
title: "Свернуть df3game в статическую библиотеку и объединить три мира Jolt"
status: completed
effort: l
tags: ["arc", "архитектура"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Свернуть df3game в статическую библиотеку и объединить три мира Jolt (клиент/сервер/гейм) в единый PhysicsWorld: убрать dlopen/LoadLibrary, тройное дублирование коллизий уровня и ручную синхронизацию тел
- **Источник:** Аудиты #1-#4 от 18.12.2026 (DF3-Deep-Audit-2026-12-18.md)
- **Файл:** CMakeLists.txt; src/game/; src/physics/; src/server/sv_game.cpp; src/client/cl_cgame.cpp
- **Источник кода:** ours

## Заметки
- 18.12 (Аудит #3 P1): SP-only движок без модов не нуждается в отдельном .so/.dll модуле df3game; слияние упростит отладку, снизит RAM и уберёт 3x Jolt world overhead.
- 18.12: df3game свёрнут в статическую библиотеку в df3.x86_64 (убраны dlopen/Sys_LoadGameDll, дубликаты q_shared/dfw/campaign/dfo/dfnav/dfscript и ODR-расхождение CGhoul2Info_v::InfoArray); DebrisPool, PropWorld и RagdollSystem объединены на едином PhysicsWorld (src/server/sv_physics.{h,cpp}) с одной загрузкой .dfw и одним шагом в кадр; добавлен physics_unified_test (147/147 ctest, 15-полосный CI-гейт зелёный).
