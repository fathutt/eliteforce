---
id: "FIX-64"
title: "Изгой: после ретейловой kejim_post смена карты на df3_room2"
status: completed
effort: m
tags: ["fix", "память"]
completed_at: 2026-09-24
---

## Задача
Изгой: после ретейловой kejim_post смена карты на df3_room2 — double free при инициализации второй карты (SIGABRT, в одном прогоне зависание). Найти владельца памяти ASan-прогоном и починить; доказательство — тот же переход под ASan чистый
- **Источник:** находка 24.09 при RG-21 (мутационные прогоны на /opt/retail)
- **Файл:** src/game/jo/game, src/server/sv_init.cpp
- **Пачка/находка:** находка 24.09

## Заметки
- 24.09, ЗАВЕДЕНА ПО СЛОВУ ВЛАДЕЛЬЦА («да» на вопрос, заводить ли строку). ЧТО ВИДНО: smoke_headless.sh с DF3_SMOKE_GAME=jo DF3_SMOKE_CDPATH=/opt/retail/jo/GameData DF3_SMOKE_MAP=kejim_post грузит kejim_post (442 inline-модели, NPC не спавнятся — «Couldn't spawn NPC» ×8, ретейловых NPC-файлов нет), затем по сценарию полосы +map df3_room2: «------- Game Initialization -------», «0 teams with 0 entities», и «free(): double free detected in tcache 2», второй раз — при ShutdownGame, затем DOUBLE SIGNAL FAULT (signal 6). В мутационном прогоне, где cgame упал на kejim_post, — «double free or corruption (out)» после R_Init второй карты и зависание до внешнего таймаута. A/B НА de9a24a5 (до RG-21): ТО ЖЕ — не от f4a60082. У Академии нет: yavin1 → df3_room2 и t1_surprise → df3_room2 проходят. Подозрения (не проверены): освобождение чего-то, что ретейловая карта Изгоя выделила в игровом модуле (ICARUS/NPC-таблицы/навигация — сразу после «Navigation Data Cleared» при ShutdownGame), дважды через два пути выгрузки. ПЕРВЫЙ ШАГ: ASan-сборка (в /root/df3work есть asan_build.log — сборка уже делалась) и тот же переход; стек второго free назовёт владельца.
- 24.09, СДЕЛАНО по слову владельца («FIX-64 чини, даю добро»), ee866121. ПРИЧИНА: CNavigator::Free (Изгой, g_navigator.cpp, код Raven без изменений с импорта) удалял узлы и оставлял указатели в m_nodes. Навигатор — глобальная переменная игрового модуля, а модуль на Linux не выгружается при смене карты (см. FIX-65), поэтому следующая карта видела узлы прошлой: CalculatePaths ходил по освобождённым (ASan: heap-use-after-free в CNode::InitRanks, освобождено NAV_Shutdown, выделено SP_waypoint на kejim_post), следующий ShutdownGame удалял их второй раз — это и был «double free detected in tcache 2». Карта со своими путевыми точками лишь дописывала к устаревшему списку, фикстуры без точек его не показывали. ПРАВКА: Free чистит m_nodes и m_edgeLookupMap (у Академии навигатор граф чистит и так). ПОПУТНО 7ddb5177: UBSan останавливал первый автосейв Изгоя раньше (g_savegame.cpp:513, F_NULL через void ** в невыровненный int m_iIcarusID) — запись через memcpy (sg_store, как у Академии), те же восемь байт. ПРОВЕРКА: kejim_post → df3_room2 чистый под ASan/UBSan и на release (до правки — SIGABRT); smokejo, smokejonav, smokejosave, smokejoreplay, smokesan, policy, tests зелёные.
