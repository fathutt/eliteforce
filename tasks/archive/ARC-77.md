---
id: "ARC-77"
title: "animNumber_t переехал в games/shared/game/anim_numbers.h"
status: completed
effort: m
tags: ["arc", "архитектура"]
---

## Задача
animNumber_t переехал в games/shared/game/anim_numbers.h
- **Источник:** красная полоса a53
- **Файл:** games/shared/game/anim_numbers.h, games/{jo,ja}/game/anims.h, games/shared/cgame/animtable.cpp
- **Пачка/находка:** 9214bc3
- **Источник кода:** ПРОВЕРЕНО: нет. Своя правка.

## Заметки
- СДЕЛАНО 15.09, коммит 9214bc3, полоса a54 зелёная. КУПЛЕНО КРАСНОЙ ПОЛОСОЙ a53: "games/shared/cgame/animtable.cpp:53: fatal error: game/bg_public.h: No such file or directory". ПОЧЕМУ ЭТО НЕ НЕДОСМОТР СБОРКИ, А ПРАВИЛЬНЫЙ ОТКАЗ: движок компилирует animtable.cpp (он разбирает имена анимаций из animation.cfg персонажа до загрузки любого игрового модуля), и у движка на пути включений есть games/shared и НЕТ НИ ОДНОГО ИГРОВОГО ДЕРЕВА. Спросив "game/anims.h", движку пришлось бы выбирать между двумя файлами, которые всё ещё различаются, а правильного ответа на этот вопрос нет. Значит наружу должна уехать та часть, которая больше НЕ различается. ПЕРЕНЕСЕНО 2162 строки: animNumber_t, MAX_ANIMATIONS, MAX_TOTALANIMATIONS, SABER_ANIM_GROUP_SIZE и его static_assert. Побайтовая идентичность двух копий проверена ДО переноса, а не после. anims.h: Изгой 2300 -> 143 строки, Академия 2205 -> 48; различие пары осталось 101 строка, и это настоящее расхождение — animation_t (20 байт против 8), animFileSet_t, MAX_ANIM_FILES. ФОРМАТ СЕЙВА 9 -> 10, И НИ ОДИН БАЙТ СЕЙВА НЕ ИЗМЕНИЛСЯ. См. CI-36.
