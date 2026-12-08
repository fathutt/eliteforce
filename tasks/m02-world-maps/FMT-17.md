---
id: "FMT-17"
title: "Перевести items.dat, weapons.dat и dms.dat на прямой .dfscript"
status: pending
effort: m
tags: ["fmt", "форматы"]
phase: "m02-world-maps"
---

## Задача
Перевести загрузчики g_itemLoad.cpp, g_weaponLoad.cpp и snd_music.cpp (dms.dat) на прямой разбор .dfscript без CGenericParser2 и транспиляции
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/game/common/sim/g_itemLoad.cpp, src/game/common/sim/g_weaponLoad.cpp, src/audio/snd_music.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): срез 1/3 разбиения FMT-16.
