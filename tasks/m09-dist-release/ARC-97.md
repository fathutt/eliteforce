---
id: "ARC-97"
title: "Свернуть df3game в статическую библиотеку и объединить три мира Jolt"
status: pending
effort: l
tags: ["arc", "архитектура"]
phase: "m09-dist-release"
---

## Задача
Свернуть df3game в статическую библиотеку и объединить три мира Jolt (клиент/сервер/гейм) в единый PhysicsWorld: убрать dlopen/LoadLibrary, тройное дублирование коллизий уровня и ручную синхронизацию тел
- **Источник:** Аудиты #1-#4 от 18.12.2026 (DF3-Deep-Audit-2026-12-18.md)
- **Файл:** CMakeLists.txt; src/game/; src/physics/; src/server/sv_game.cpp; src/client/cl_cgame.cpp
- **Источник кода:** ours

## Заметки
- 18.12 (Аудит #3 P1): SP-only движок без модов не нуждается в отдельном .so/.dll модуле df3game; слияние упростит отладку, снизит RAM и уберёт 3x Jolt world overhead.
