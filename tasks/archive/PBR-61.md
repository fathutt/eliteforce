---
id: "PBR-61"
title: "Убрать лесенку запечённых теней"
status: completed
effort: s
tags: ["pbr"]
phase: "4 Рендер"
completed_at: 2026-12-15
---

## Задача
Убрать лесенку запечённых теней: 4-tap B-spline lightmap и мягкий радиус point lights в df3bake
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 15.12: «и обрати внимание на тени, они почему-то все еще запекаются в лесенкой в некоторых местах»
- **Файл:** assets/shaders/glsl/gen_frag.tmpl; tools/bake/bake_solver.cpp
- **Источник кода:** ours

## Заметки
- 15.12 (Coruscant Vertical Slice Wave 1): 1) 4-tap Cubic B-Spline (bicubic) фильтрация lightmap в gen_frag.tmpl вместо 1-tap bilinear (ноль звона на швах чартов, убирает диагональную лесенку на всех картах); 2) сферический радиус (мягкая полутень) у point/spot ламп + jittered sub-texel + A-Trous денойз строго по indirect GI в bake_solver.cpp.
- 15.12: 4-tap Cubic B-Spline (bicubic) фильтрация lightmap в gen_frag.tmpl + сферический радиус (sourceRadius=10u, 8 лучей) у point/spot ламп + A-Trous денойз строго по indirect GI в bake_solver.cpp. Red-first тест TestPointLightSoftPenumbra (44 checks), gate policy+release+tests+smokereference+smoke+smokejo PASS, commit 883c0baf.
