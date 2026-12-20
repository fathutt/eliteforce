---
id: "SAV-23"
title: "Ротация квиксейвов quick -> quick_1..quick_3 с сохранением 100% совместимости"
status: completed
tags: ["sav", "сейв"]
completed_at: 2026-12-20
---

## Задача
Ротация квиксейвов quick -> quick_1..quick_3 с сохранением 100% совместимости load quick (F9) и smokesave
- **Источник:** Штурм 20.12.2026 (агентский комбайн + DoF/квиксейвы)
- **Файл:** src/core/quicksave_rotation.h; src/server/sv_savegame.cpp; tests/quicksave_rotation_test.cpp
- **Источник кода:** ours

## Заметки
- 20.12: Реализована ротация квиксейвов quick -> quick_1..quick_N (cvar sv_quicksaveSlots, default 3) через чистый планер src/core/quicksave_rotation.h и SG_RotateQuicksaves перед атомарным rename current -> quick. 100% обратная совместимость load quick (F9), smokesave/smokejosave зелёные, покрыто quicksave_rotation_test.
