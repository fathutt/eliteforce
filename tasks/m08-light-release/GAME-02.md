---
id: "GAME-02"
title: "Шаг 2 консолидации fgame: унификация дублированных q_shared/q_math/контейнеров"
status: pending
effort: l
tags: ["game", "игровая-логика-(fgame)"]
phase: "m08-light-release"
dependencies: ["GAME-01"]
---

## Задача
Шаг 2 консолидации fgame: унификация дублированных q_shared/q_math/контейнеров (str.h/container.h/vector.h) с ядром Hazard Engine, снятие DLL-границы hazard_game (прямой статический линк в hazard) и расчистка переходника hz_server.cpp
- **Блокер:** GAME-01
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «расскажи подробнее про 255k LOC игровой логики и сюжетный SDK 2003 года. я за то, чтобы их разобрать и привести в порядок»; «ок - сделаем так для начала»
