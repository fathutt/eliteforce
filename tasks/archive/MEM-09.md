---
id: "MEM-09"
title: "Удалить древний Raven STL src/core/{ratl,ravl,rufl} (~8.8k LOC), переведя"
status: completed
effort: m
tags: ["mem", "память"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Удалить древний Raven STL src/core/{ratl,ravl,rufl} (~8.8k LOC), переведя последние 10 файлов на стандартный C++20 STL и vec3_t
- **Источник:** Аудит легаси 18.12.2026
- **Файл:** src/core/ratl/; src/core/ravl/; src/core/rufl/
- **Источник кода:** ours

## Заметки
- 18.12: удалены src/core/{ratl,ravl,rufl} (20 файлов, ~8.8k LOC) и 6 RATL-тестов; все 10 call sites переведены на STL/Vec3 + DF3_AnimEventModelId в anim_model_dir.h; обновлены CMake и names_baseline.txt.
