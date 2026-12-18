---
id: "ARC-99"
title: "Вынести Силы из wp_saber.cpp в g_force.cpp (чисто механически) и убрать"
status: completed
effort: m
tags: ["arc", "архитектура"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Вынести Силы из wp_saber.cpp в g_force.cpp (чисто механически) и убрать последние 4 хардкода имён карт в game.dfscript
- **Источник:** Аудит легаси 18.12.2026
- **Файл:** src/game/common/sim/wp_saber.cpp; src/game/common/sim/g_force.cpp; src/game/common/cgame/cg_game_tables.h; src/game/common/sim/g_force_progression.h; src/game/common/sim/g_rpg.cpp; src/game/common/sim/g_target_game.cpp
- **Источник кода:** ours

## Заметки
- 18.12: Вынесены последние 4 хардкода имён карт (stripFallback/stripExtras, force_points/force_act, workbench_unlock_acts/midpoint_acts, tier_force_points) в games/{jo,ja}/game.dfscript + DF3-Game-Description-Keys.md; Силы механически вынесены из wp_saber.cpp (14474 -> 8033 LOC) в src/game/common/sim/g_force.cpp (6577 LOC) без смены логики.
