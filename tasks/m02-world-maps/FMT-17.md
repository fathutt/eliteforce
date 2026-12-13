---
id: "FMT-17"
title: "Перевести items.dat и weapons.dat на прямой .dfscript"
status: pending
effort: m
tags: ["fmt", "форматы"]
phase: "m02-world-maps"
---

## Задача
Перевести загрузчики g_itemLoad.cpp и g_weaponLoad.cpp на прямой разбор .dfscript без CGenericParser2 и транспиляции (dms.dat и snd_music.cpp переведены в SND-13 / dfmusic)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/game/common/sim/g_itemLoad.cpp; src/game/common/sim/g_weaponLoad.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): срез 1/3 разбиения FMT-16.
- 13.12 (СЛОВО ВЛАДЕЛЬЦА 13.12): замена dms.dat / snd_music.cpp перенесена в SND-13 (общая библиотека dfmusic / Audio-iMUSE на @kind music .dfscript), чтобы не переделывать музыку дважды.
