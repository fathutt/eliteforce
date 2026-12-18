---
id: "ARC-99"
title: "Вынести Силы из wp_saber.cpp в g_force.cpp (чисто механически) и убрать"
status: pending
effort: m
tags: ["arc", "архитектура"]
phase: "m09-dist-release"
---

## Задача
Вынести Силы из wp_saber.cpp в g_force.cpp (чисто механически) и убрать последние 4 хардкода имён карт в game.dfscript
- **Источник:** Аудит легаси 18.12.2026
- **Файл:** src/game/common/sim/wp_saber.cpp; src/game/common/sim/g_force.cpp; src/game/common/cgame/cg_game_tables.h; src/game/common/sim/g_force_progression.h; src/game/common/sim/g_rpg.cpp; src/game/common/sim/g_target_game.cpp
- **Источник кода:** ours
