---
id: "REF-03"
title: "Волна R3: прямые GPU VBO/IBO для RmlUi CompileGeometry"
status: completed
effort: l
tags: ["ref", "рендер-/-ui-/-навигация"]
phase: "m08-light-release"
completed_at: 2026-12-28
---

## Задача
Волна R3: прямые GPU VBO/IBO для RmlUi CompileGeometry (убрать 3x CPU-копию и лимит 1000 вершин tess), современный буфер строк консоли, снос PoT-ресемплинга и 16-бит текстур в vk_image, прямой типизированный дескриптор .dfm без Q3-парсера, полное покрытие .dfnav и снос 64x64 PathManager (navigate.cpp, -13 с загрузки)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 28.12: «1. выкидываем»; «2. делаем отдельную тяжелую волну по настоящей сшивке. единый масштаб берем. возвращаем, геймплей трогаем, запрет сними. во втрой игре враги тоже не шевелятся). агрессивно переводим все катсцены на наш режиссер - все равно будем переделывать их все. эффекты точно заменяем»; «hud ставить только в правую часть экрана и подавать, как данные с визора + хроматические аберрации»

## Заметки
- 28.12: расширено 5 живыми багами аудита: единая коллизия мира CM_LoadMap для рендера (tr_light + tr_WorldEffects), фикс путей saves/saves/ и .map в sv_ef2_engine.cpp, приоритет ввода консоли над RmlUi-меню + MWHEEL, фикс ps.fov 160->170 + vk_sampler_policy.h + развязка hologramParams, чистый check_layering.py в snd_dma.cpp.
- 28.12: GPU VBO/IBO для RmlUi CompileGeometry, современный UTF-8 буфер консоли + dirty-flag DOM, снос PoT/16-бит в vk_image + NPOT-safe R_MipMap, прямой типизированный .dfm в tr_shader.cpp, полное покрытие .dfnav и снос 64x64 PathManager + 5 живых багов (CM_LoadMap, saves/saves/, ввод консоли, ps.fov/vk_sampler_policy/hologramParams, check_layering в snd_dma.cpp), commit a4afe08f
