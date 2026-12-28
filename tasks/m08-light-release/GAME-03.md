---
id: "GAME-03"
title: "Шаг 3 модернизации fgame: декомпозиция god-объектов"
status: pending
effort: xl
tags: ["game", "игровая-логика-(fgame)"]
phase: "m08-light-release"
dependencies: ["GAME-02"]
---

## Задача
Шаг 3 модернизации fgame: декомпозиция god-объектов (actor.cpp 8k LOC, player.cpp 6.8k LOC, behavior.cpp 4.5k LOC), ревизия Event/SafePtr и точечный C++20-рефакторинг горячих путей симуляции без переписывания 20k LOC Morpheus VM
- **Блокер:** GAME-02
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «расскажи подробнее про 255k LOC игровой логики и сюжетный SDK 2003 года. я за то, чтобы их разобрать и привести в порядок»; «ок - сделаем так для начала»
