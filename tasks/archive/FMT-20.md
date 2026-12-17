---
id: "FMT-20"
title: "Снять потолок MAX_QPATH=64 по движку и починить обрезание в cm_dfw.cpp"
status: completed
effort: m
tags: ["fmt", "данные"]
phase: "m02-world-maps"
completed_at: 2026-12-17
---

## Задача
Поднять или снять потолок MAX_QPATH=64 (314 вхождений по движку: core/server, game, render, client/audio), починить молчаливое обрезание в cm_dfw.cpp (CCMShader::shader[MAX_QPATH]) и обновить структуры сейва (DF3_SAVE_FORMAT_VERSION +1)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)
- **Файл:** src/core/q_shared.h; src/game/common/sim/cm_dfw.cpp; src/server/sv_savegame.cpp
- **Источник кода:** ours

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): выделено из FMT-15, чтобы 314-местный рефакторинг MAX_QPATH и бамп сейва не блокировали массовую миграцию карт AMG-05.
- 17.12: MAX_QPATH поднят с 64 до 256 в src/core/q_shared.h (убрано дублирующее значение 64 в src/core/qfiles.h); обновлены static_assert и %255s в src/game/ja/sim/g_client_ja.cpp; добавлена явная проверка переполнения пути в src/core/cm_dfw.cpp (CM_ResolveDfwPath); check_saveformat.py научен хешировать макросы MAX_QPATH и MAX_PARM_STRING_LENGTH (per-game-v6, проверен RED -> GREEN), DF3_SAVE_FORMAT_VERSION поднят 38 -> 39, saveformat_baseline.txt обновлён; добавлена проверка путей >80 символов в tests/strip_ext_test.cpp.
