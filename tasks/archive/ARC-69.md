---
id: "ARC-69"
title: "FxScheduler.h, FxScheduler.cpp и FxUtil.cpp сведены в games/shared"
status: completed
effort: m
tags: ["arc", "архитектура"]
---

## Задача
FxScheduler.h, FxScheduler.cpp и FxUtil.cpp сведены в games/shared
- **Источник:** ARC-60
- **Файл:** games/shared/cgame/
- **Пачка/находка:** 29090b4

## Заметки
- СДЕЛАНО 15.09, коммиты 81a22a1, b2011f5, 9ba31fe, 29090b4. FxScheduler.h: 50 строк -> 0; FxScheduler.cpp: 319 -> 0; FxUtil.cpp: 119 -> 0. Академия отдала: короткое замыкание GetVal(percent), ранний выход по activeFx в FX_Add, второй уровень fx_debug, невозвращение рекурсией из FX_GetValidEffect, boltNum = -1, entNum > -1, путь ghoul2-декалей. Изгой отдал: ширины полей int, проверку gent на null, все пояснительные комментарии, отсутствие сброса doesBoltExist.
