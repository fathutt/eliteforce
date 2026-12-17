---
id: "FMT-17"
title: "Перевести items.dat и weapons.dat на прямой .dfscript"
status: completed
effort: m
tags: ["fmt", "форматы"]
phase: "m02-world-maps"
completed_at: 2026-12-17
---

## Задача
Перевести загрузчики g_itemLoad.cpp и g_weaponLoad.cpp на прямой разбор .dfscript без CGenericParser2 и транспиляции (dms.dat и snd_music.cpp переведены в SND-13 / dfmusic)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/game/common/sim/g_itemLoad.cpp; src/game/common/sim/g_weaponLoad.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): срез 1/3 разбиения FMT-16.
- 13.12 (СЛОВО ВЛАДЕЛЬЦА 13.12): замена dms.dat / snd_music.cpp перенесена в SND-13 (общая библиотека dfmusic / Audio-iMUSE на @kind music .dfscript), чтобы не переделывать музыку дважды.
- 17.12: Загрузчики g_itemLoad.cpp и g_weaponLoad.cpp переведены на прямой разбор items.dfscript и weapons.dfscript (weapons + ammo секции) через df3::tables::ParseItemsDfscript / ParseWeaponsDfscript (src/game/common/sim/dfscript_tables.h) без COM_ParseExt и CGenericParser2; исправлены ключи и добавлена секция ammo в ConvertWeaponsDatToDfscript, game_desc.cpp и DF3-Game-Description-Keys.md; сконвертированы data/{ja,jo}/{items,weapons}.dfscript (бэкап в temp/df3/backup/pre-fmt17-2026-12-17), обновлены make_item_tables.py и smoke-фикстуры; тесты item_weapon_load_test (RED->GREEN).
