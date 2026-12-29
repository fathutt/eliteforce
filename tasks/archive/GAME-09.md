---
id: "GAME-09"
title: "Шаг 9 модернизации fgame: детерминизм PCG32, утечки static, dt-физика и C++20"
status: completed
effort: l
tags: ["game", "fgame"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Шаг 9 модернизации fgame: замена rand()/srand() на сериализуемый PCG32 в уровневом состоянии, снос кросс-уровневых static-переменных, перевод зашитых тиковых констант физики и затухания на level.frametime (dt), перевод оставшихся .c (bg_pmove.c и др.) на C++20, red-to-green fgame_determinism_test
- **Файл:** src/game/fgame/game/, src/game/fgame/CMakeLists.txt, tests/fgame_determinism_test.cpp

## Заметки
- 29.12: детерминируемый PCG32 PRNG в Level с архивацией и без CRT rand()/srand(), снос кросс-уровневых static (q_math, globalcmd, scriptmaster, navigate, player*), dt-физика/затухание на level.frametime/FRAMETIME, все .c в fgame переведены на C++20; 0 warnings, check_rng, fgame_determinism_test, hz_server_test и 156/156 ctest зелёные
