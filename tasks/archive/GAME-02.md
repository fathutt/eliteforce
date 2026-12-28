---
id: "GAME-02"
title: "Шаг 2 консолидации fgame: унификация дублированных q_shared/q_math/контейнеров"
status: completed
effort: l
tags: ["game", "игровая-логика-(fgame)"]
phase: "m08-light-release"
completed_at: 2026-12-28
---

## Задача
Шаг 2 консолидации fgame: унификация дублированных q_shared/q_math/контейнеров (str.h/container.h/vector.h) с ядром Hazard Engine, снятие DLL-границы hazard_game (прямой статический линк в hazard) и расчистка переходника hz_server.cpp
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «расскажи подробнее про 255k LOC игровой логики и сюжетный SDK 2003 года. я за то, чтобы их разобрать и привести в порядок»; «ок - сделаем так для начала»

## Заметки
- 28.12: Убраны 87 дублированных символов между fgame и ядром (q_math.c/q_mathsys.c/q_shared.c/g_main.cpp/dfscript.cpp, -1432 LOC), левосторонний Ritual AngleVectors вынесен в AngleVectorsLeft, ядро Q_rsqrt/AngleNormalize360 очищено от 16-бит квантования и NaN, hazard_game переведён с SHARED DLL на OBJECT-линк прямо в hazard/hazard.exe с сохранением всех CLASS_DECLARATION. Проверено: live hz_server_test (EF1+EF2), 157/157 ctest, все CI-ворота.
