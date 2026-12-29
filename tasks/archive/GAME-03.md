---
id: "GAME-03"
title: "Шаг 3 модернизации fgame: декомпозиция god-объектов"
status: completed
effort: xl
tags: ["game", "игровая-логика-(fgame)"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Шаг 3 модернизации fgame: декомпозиция god-объектов (actor.cpp 8k LOC, player.cpp 6.8k LOC, behavior.cpp 4.5k LOC), ревизия Event/SafePtr и точечный C++20-рефакторинг горячих путей симуляции без переписывания 20k LOC Morpheus VM
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «расскажи подробнее про 255k LOC игровой логики и сюжетный SDK 2003 года. я за то, чтобы их разобрать и привести в порядок»; «ок - сделаем так для начала»

## Заметки
- 29.12: Декомпозированы все 3 god-объекта fgame (46.2k LOC -> 11 модульных TU: actor{,_conditionals,_dialog,_ai}.cpp, player{,_conditionals,_systems}.cpp, behavior{,_flight,_combat,_special}.cpp); SafePtr в class.h переведён на zero-copy const-ref сравнения operator==/!= + const Pointer() + move-семантику (red-to-green fgame_safeptr_test); починен баг приоритета Quat::operator!= в vector.h и баг inline virtual Actor::Archive; 52 небезопасных sprintf/strcpy заменены на snprintf/Q_strncpyz. Проверено: fgame_safeptr_test PASS, живой hz_server_test (EF2+EF1+Archiver) PASS, 159/159 ctest PASS, 6/6 CI gates.
