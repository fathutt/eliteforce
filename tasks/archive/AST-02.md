---
id: "AST-02"
title: "ext_data/weapons.dat и items.dat"
status: cancelled
effort: m
tags: ["ast", "ассеты"]
phase: "3 Данные"
cancelled_at: 2026-11-30
---

## Задача
ext_data/weapons.dat и items.dat — наши полные определения: поле, которого нет в файле, — громкий отказ загрузчика с именем поля (AST-15), а не подстановка умолчания в коде; полнота проверяется гейтом рядом с check_weapon_tables
- **§:** 10.3
- **Источник:** решение
- **Файл:** src/game/common/game/g_weaponLoad.cpp, src/game/ja/game/bg_misc.cpp
- **Источник кода:** ПЕРЕФОРМУЛИРОВАТЬ 08.09: «умолчания weapons.dat / items.dat» — задача про подстановку значений, которых нет в ретейловых данных. Своих данных это не касается: у нас нет умолчаний, есть наши определения оружия и предметов. Не снимать, но переписать формулировку

## Заметки
- Нужна ретейловая установка под рукой
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/game/g_weaponLoad.cpp:1478-1492 `// The loop below fills in six damage fields and nothing else, so this is not a table with defaults` ... `Com_Error(ERR_FATAL, "ext_data/weapons.dat is missing.\n"` games/ja/game/bg_misc.cpp:240 `gitem_t bg_itemlist[ITM_NUM_ITEMS+1];//need a null on the end` — список по-прежнему объявлен пустым и заполняется целиком из items.dat.
- 08.09 ПЕРЕОЦЕНКА — РАЗБЛОКИРОВАНО: weapons.dat / items.dat становятся нашими таблицами.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Сама строка (ИСТ.КОДА 08.09) требует переписать: умолчаний у нас нет, weapons.dat/items.dat — наши таблицы в ext_data (ext_data сохранён решением 21.09 в REPO-LAYOUT); «нужна ретейловая установка под рукой» — привязка к ретейлу как цели (RETAIL-FREE). ПРАВКА: Новая формулировка: «ext_data/weapons.dat и items.dat — наши полные определения: поле, которого нет в файле, — громкий отказ загрузчика с именем поля (AST-15), а не подстановка умолчания в коде; полнота проверяется гейтом рядом с check_weapon_tables». Пути: src/game/common/game/g_weaponLoad.cpp, src/game/ja/game/bg_misc.cpp.
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «Умолчания weapons.dat / items.dat»
- ФАЙЛ 24.09 по ревью 23.09: было «-»
- 30.11 (REG-CLEAN, MERGE -> FMT-14): строгость полей weapons/items перенесена в .dfscript (FMT-14). СЛОВО ВЛАДЕЛЬЦА 30.11: «1 да, 2 сносим в ui-20, 3 да и да, 4 да и да, 5 перецеливаем сразу, 6 да и да, 7 да, не принципиально, 8 да».
