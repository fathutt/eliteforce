---
id: "FMT-20"
title: "Снять потолок MAX_QPATH=64 по движку и починить обрезание в cm_dfw.cpp"
status: pending
effort: m
tags: ["fmt", "данные"]
phase: "m02-world-maps"
---

## Задача
Поднять или снять потолок MAX_QPATH=64 (314 вхождений по движку: core/server, game, render, client/audio), починить молчаливое обрезание в cm_dfw.cpp (CCMShader::shader[MAX_QPATH]) и обновить структуры сейва (DF3_SAVE_FORMAT_VERSION +1)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)
- **Файл:** src/core/q_shared.h; src/game/common/sim/cm_dfw.cpp; src/server/sv_savegame.cpp
- **Источник кода:** ours

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): выделено из FMT-15, чтобы 314-местный рефакторинг MAX_QPATH и бамп сейва не блокировали массовую миграцию карт AMG-05.
