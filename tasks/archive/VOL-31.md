---
id: "VOL-31"
title: "Сбор светящихся поверхностей карты в площадные источники по кластерам"
status: cancelled
effort: m
tags: ["vol", "рендер"]
phase: "4 Рендер"
cancelled_at: 2026-12-08
---

## Задача
Сбор светящихся поверхностей карты в площадные источники по кластерам
- **Источник:** Опись Q2RTX 08.09
- **Источник кода:** ПРОВЕРЕНО: Q2RTX bsp_mesh.c collect_light_polys / collect_cluster_lights, GPLv2+

## Заметки
- bsp_mesh.c: collect_light_polys, collect_cluster_lights, collect_sky_and_lava_light_polys, collect_frames_emissive_info. Сбор идёт на загрузке и трассировки не содержит. Вход в VOL-29.
- СВЕРКА 13.09 по дереву 0c8fbe0: ЖИВА. git grep 'collect_light_polys|areaLight' по code — 0 совпадений; единственное упоминание темы рядом — vk_bloom.cpp:244 «until emissive materials do. Written down rather than done.»
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Сверка 13.09: сбора эмиссивных поверхностей нет. Тот же вход нужен бейкеру: по DF3-Where-We-Are (15.09) эмиттеры лежат в шейдерах (q3map_surfacelight, tr_shader.cpp) — общий сборщик стоит делить с PBR-45.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): рантайм-потребитель VOL-29 снят, оффлайн-сбор surfacelight CDF уже реализован в PBR-45 (bake_solver.cpp:513).
