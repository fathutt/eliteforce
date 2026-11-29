---
id: "FRC-06"
title: "forcePowerDarkLight переезжает в общее место и получает первого читателя"
status: completed
effort: s
tags: ["frc", "игра"]
---

## Задача
forcePowerDarkLight переезжает в общее место и получает первого читателя
- **Источник:** предложение пользователя 01.09
- **Файл:** src/core/force_side.h, src/game/ja/game/wp_saber.cpp, src/game/common/game/wp_saber.h

## Заметки
- НАЙДЕНО 01.09: таблица веток games/ja/game/wp_saber.cpp:173 полная и правильная (светлые HEAL/TELEPATHY/PROTECT/ABSORB, тёмные GRIP/LIGHTNING/RAGE/DRAIN, остальные восемь нули), и ЧИТАТЕЛЕЙ У НЕЁ НЕТ НИ ОДНОГО - ни в JA, ни в JO. Рядом, wp_saber.cpp:11872, закомментированная строка 'if (traceEnt->client->ps.forceSide == FORCE_DARKSIDE) // We no longer care if the victim is dark or light' - след вырезанной системы репутации, ровно как догадался пользователь. Работа: таблица в заголовок рядом с jkx_force_floor.h, назначение ПО ИНДЕКСУ enum, читатель JKX_ForceSideOf(forcePowers_t). Ни одного изменения поведения. МИНА, которую надо обезвредить заодно: порядок комментариев в таблице (FP_SABERATTACK, FP_SABERDEFEND, FP_SABERTHROW) НЕ СОВПАДАЕТ с порядком enum (FP_SABERTHROW, FP_SABER_DEFENSE, FP_SABER_OFFENSE), и сейчас это ничего не стоит только потому, что все три значения нули - любая правка, дающая одному из них не-ноль, попадёт не в ту Силу молча. ЧЕМ СУДИТЬ: тест на таблицу (каждая Сила ровно в одной колонке), одиннадцать static_assert, и мутация, переставляющая две строки, обязана краснеть. Дешевле всего и нужен всем остальным FRC. Разбор: claude/JKX-Force-Reputation.md
- СВЕРКА 13.09 по дереву 0c8fbe0: ЧАСТИЧНО: переезд СДЕЛАН, читателя НЕТ. Таблица живёт в общем месте — code/qcommon/df3_force_side.h:22 int forcePowerDarkLight[NUM_FORCE_POWERS], хвост games/ja/game/wp_saber.cpp:190. Но DF3_ForceSideOf вызывается ноль раз (определение df3_force_side.h:121, ни одного вызова в games/). Имена в строке устарели после 5c8cc91: не JKX_ForceSideOf и не jkx_force_floor.h.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Переезд таблицы сделан (761aec35, сейчас src/core/force_side.h), читателя нет (сверка 13.09: ForceSideOf зовётся 0 раз). Остаток «первый читатель» — это и есть работа FRC-07; колонка ФАЙЛ на старых путях. ПРАВКА: Состояние: сделано (переезд, 761aec35). «Первый читатель» перенести в приёмку FRC-07 (ForceSideOf зовётся при начислении репутации; тест «каждая Сила ровно в одной колонке» и мутация — там же). ФАЙЛ → src/core/force_side.h, src/game/ja/game/wp_saber.cpp, src/game/common/game/wp_saber.h.
- ФАЙЛ 24.09 по ревью 23.09: было «games/ja/game/wp_saber.cpp, games/ja/game/wp_saber.h, code/qcommon/»
