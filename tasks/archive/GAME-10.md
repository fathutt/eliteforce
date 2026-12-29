---
id: "GAME-10"
title: "Шаг 10 модернизации fgame: декомпозиция god-файлов (часть A, <=2500 LOC)"
status: completed
effort: l
tags: ["game", "fgame"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Шаг 10 модернизации fgame: чистая структурная декомпозиция ядра симуляции без изменения поведения — разбиение entity.cpp, actor*, player*, weapon*/weaputils.cpp и sentient.cpp на модули <= 2500 LOC
- **Файл:** src/game/fgame/game/, src/game/fgame/CMakeLists.txt

## Заметки
- 29.12: чистая структурная декомпозиция god-файлов ядра симуляции (entity, actor*, player*, weapon*/weaputils, sentient) в 29 модулей <=2500 LOC (max 2448 LOC) с сохранением GPLv2-only, CLASS_DECLARATION и EV_*; 0 warnings, 156/156 ctest, hz_server_test и 7/7 CI-гейтов зелёные
