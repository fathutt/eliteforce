---
id: "FND-98"
title: "Починить 3 бага g_utils/g_spawn: nofreeentities.txt, G_NewString и обнуление vec/vec4"
status: completed
effort: s
tags: ["fnd", "игра"]
phase: "m03-fnd-ci"
completed_at: 2026-12-17
---

## Задача
Пачка фиксов src/game/common/sim/g_utils.cpp + g_spawn.cpp + ctest: (1) FND-98 — убрать краш fopen("c:/nofreeentities.txt") (бьёт по JA и JO после ARC-03) и печатать сводку в Com_Printf перед G_Error; (2) FND-101 — починить обработку обратной косой и завершающий NUL в G_NewString; (3) FND-106 — обнулить vec/vec4 на стеке перед sscanf в g_spawn.cpp:976
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/game/common/sim/g_utils.cpp; src/game/common/sim/g_spawn.cpp
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\game.md G-01; рабочий ключ G01). Тяжесть: падение. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 26.10: аудит OPS-05 §7 #37: fopen("c:/…") без проверки в G_Spawn — в ОБЕИХ играх (g_utils.cpp ja:824, jo:836); строка FND-98 описывала только Академию.
- 30.11 (REG-CLEAN): перепроверено — в JO (jo/game/g_utils.cpp:829-856) блок закомментирован /* ... */, баг только в JA:824-834.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): укрупнена пачка по g_utils/g_spawn — влиты FND-101 и FND-106.
- 17.12: Removed fopen('c:/nofreeentities.txt') crash in g_utils.cpp (prints classname summary via Com_Printf before G_Error), fixed G_NewString backslash/NUL handling and zero-initialized vec3/vec4 before sscanf in g_spawn.cpp via g_spawn_parse.h + g_spawn_timer_test.
