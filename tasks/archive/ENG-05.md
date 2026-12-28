---
id: "ENG-05"
title: "Синк DF3 ENG-62..66 (8df5f0ba..f22c812a)"
status: completed
effort: m
tags: ["eng", "рендер-/-df3"]
phase: "m08-light-release"
completed_at: 2026-12-28
---

## Задача
Синк DF3 ENG-62..66 (8df5f0ba..f22c812a): Half-Res GTAO Bent Normals + Specular Occlusion (ENG-65), атмосферные частицы воздуха P5-10 (ENG-64), поддержка .dfm emissive и фикс $lightmap на моделях (ENG-63), фикс rim-fill (ENG-62), авто-двигатели .dfo и суперэллипсы сопел (ENG-58/66, без Star Wars имён)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «и кстати, подтяни апдейты от df3»

## Заметки
- 28.12: синк DF3 ENG-62..66 (8df5f0ba..f22c812a, GPLv2-only): Half-Res GTAO Bent Normals + Specular Occlusion (RGBA16F, r_aoDebug 2), атмосферные 3D-частицы воздуха P5-10 (tr_air_particles.h + post_process_volume), .dfm emissive/emissive_scale + $lightmap fallback на моделях, авто-двигатели .dfo с суперэллипсами и автоцветом, фикс rim-fill для skinned direct-pose персонажей; 157/157 ctest, CI PASS, живые Vulkan-кадры s01e09_borg_sphere, commit 6d1209e8.
