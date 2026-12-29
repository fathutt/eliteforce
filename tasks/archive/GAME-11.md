---
id: "GAME-11"
title: "Шаг 11 модернизации fgame: декомпозиция (часть B), RAII и чистка SP-классов"
status: completed
effort: xl
tags: ["game", "fgame"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Шаг 11 модернизации fgame: разбиение оставшихся файлов >2500 LOC (behaviors_general, behavior.h, trigger, globalcmd, camera, scriptmaster, misc, listener, helper_node, CinematicArmature, scriptslave, vehicle, bg_pmove) до 0 файлов >2500 LOC, аудит неиспользуемых SP-классов, перевод владеющих указателей на std::unique_ptr и SafePtr<T>
- **Файл:** src/game/fgame/game/, src/game/fgame/CMakeLists.txt

## Заметки
- 29.12: decomposed all >2500 LOC files in src/game/fgame (max 2470 LOC, 0 files >2500 LOC), purged unused SP/playerheuristics/FAKK2 behavior classes, converted owning/cross-tick raw pointers to std::unique_ptr and SafePtr<T>; all tests and EF1/EF2 sweeps PASS.
