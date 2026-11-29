---
id: "ARC-20"
title: "Переименовать cvar helpUsObi в devMode"
status: completed
effort: s
tags: ["arc", "архитектура"]
---

## Задача
Переименовать cvar helpUsObi в devMode — единое имя на три проекта
- **Источник:** запрос 06.09
- **Файл:** code/qcommon/cvar.cpp, code/server/sv_init.cpp, code/server/sv_ccmds.cpp, code/client/cl_console.cpp, code/client/cl_options.cpp, code/client/cl_parse.cpp, code/client/cl_rml.cpp, code/qcommon/qcommon.h, games/ja/game/g_main.cpp, games/jo/game/g_main.cpp, tools/verify/smoke_headless.sh, tools/verify/retail_shot.sh, tools/verify/retail_maps.sh, tools/verify/bad_bsp.sh, tools/audit/cvar_inventory.py
- **Пачка/находка:** замер 06.09 по дереву 55a0528a

## Заметки
- ЗАПРОС ПОЛЬЗОВАТЕЛЯ 06.09, дословно: 'давай сменим название у cvar helpmeobi на devMode - для консистентности с двумя другими проектами'. Имя в запросе написано на слух (helpmeobi), в дереве оно helpUsObi — это унаследованное от id имя cvar-а ЧИТОВ, а не отдельный отладочный переключатель: cvar.cpp:1386 кладёт его прямо в cvar_cheats, а sv_init.cpp:409 регистрирует второй раз как CVAR_SYSTEMINFO. То есть devMode будет означать 'читы разрешены', и это осмысленно, но названо здесь вслух, чтобы никто потом не искал отдельный devMode рядом с читами.
- ИЗМЕРЕНО, А НЕ ПРИКИНУТО: 24 вхождения в 15 файлах. Движок — code/qcommon/cvar.cpp (2), code/server/sv_init.cpp (1), code/server/sv_ccmds.cpp (2), code/client/cl_console.cpp (2), code/client/cl_options.cpp (2), code/client/cl_parse.cpp (1), code/client/cl_rml.cpp (1), code/qcommon/qcommon.h (1). Игры — games/ja/game/g_main.cpp (1), games/jo/game/g_main.cpp (1). Стенд и инструменты — tools/verify/smoke_headless.sh (6), tools/verify/retail_shot.sh (1), tools/verify/retail_maps.sh (1), tools/verify/bad_bsp.sh (1), tools/audit/cvar_inventory.py (1).
- ЧТО ДЕЛАЕТ ПРАВКУ НЕ ЧИСТО МЕХАНИЧЕСКОЙ. Регистраций ДВЕ, и они в разных подсистемах — одна строка, пропущенная из двух, даёт два разных cvar-а с одинаковым смыслом и никакой ошибки сборки. Cvar несёт CVAR_SYSTEMINFO, то есть уезжает клиенту в строке systeminfo; несовместимость с ретейлом и модами у проекта объявлена (CLAUDE.md), так что это допустимо, но переименование меняет содержимое systeminfo. И шесть вхождений в smoke_headless.sh — это командные строки полос: если переименовать движок и забыть стенд, читовые команды (setviewpos и прочие) молча перестанут исполняться, а полосы покраснеют не там, где причина.
- ПОРЯДОК: правка движка и игр, правка стенда и инструментов, затем ОБЕ полосы. Проверка есть и она бесплатная: полосы уже пользуются читами, так что забытое место краснеет само. Мутация — переименовать в движке и НЕ переименовать в smoke_headless.sh; полосы обязаны покраснеть.
- СВЕРКА 13.09 по дереву 0c8fbe0: СДЕЛАНО. cvar.cpp:1391 cvar_cheats = Cvar_Get("devMode", "0", CVAR_SYSTEMINFO); то же sv_init.cpp:409, games/ja/game/g_main.cpp:630, games/jo/game/g_main.cpp:566, tools/audit/cvar_inventory.py:135. helpUsObi остался только в трёх комментариях.
