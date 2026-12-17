---
id: "MIG-11"
title: "Перевести разбитие стекла CG_DoGlass на пул PHY-12 и инстансинг FX-17"
status: completed
effort: s
tags: ["mig", "миграция"]
phase: "m07-physics-play"
completed_at: 2026-12-17
---

## Задача
Перевести «Breaking Glass Technology» (CG_DoGlass в cg_effects.cpp:681-1030) с FX_AddPoly/CPoly на пул обломков PHY-12 и instanced-рендер FX-17
- **§:** ф6
- **Источник:** роадмап §5.5
- **Источник кода:** НЕ ИСТОЧНИК, А АРХИТЕКТУРА 08.09: девять строк MIG-01/03/04/06/07/08/09/10/11 — это НЕ девять задач, а ОДНО решение (API эффектов и сущностей в рендерере) плюс девять механических переносов. Искать источник под каждую бессмысленно; форма ответа известна — RenderingServer у Godot (MIT) и модель view/encoder у bgfx (BSD-2). Сначала API, потом переносы становятся однотипными
- **Файл:** src/game/common/cgame/cg_effects.cpp

## Заметки
- После GPU-частиц
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/cg_effects.cpp:657 "// Breaking Glass Technology" и :695 "CPoly *pol = FX_AddPoly(p, uv, 4, ... FX_APPLY_PHYSICS | FX_ALPHA_NONLINEAR | FX_USE_ALPHA );" — стекло и обломки всё ещё CPU-полигоны поверх CPoly; GPU-частиц нет (единственный compute в code/rd-vulkan/shaders/glsl — normalmap.comp).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Живо: «Breaking Glass Technology» в cg_effects.cpp — CPU-полигоны через FX_AddPoly/CPoly; блокер GPU-01 открыт. Цель понятна по разделу MIG и блокеру.
- 08.12: GPU-01 снята; блокер переведён на FX-17 (instancing) и PHY-12 (клиентские Jolt-обломки).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «5. ...отдельная S...»): CG_Chunks покрыт PHY-12; в MIG-11 оставлено только стекло CG_DoGlass (S).
- 17.12 (СЛОВО ВЛАДЕЛЬЦА): полностью заменить эффект разбивания стекла 2003 года на современный визуал (физические 3D-осколки, материалы/блики, пыль/частицы) — старые плоские полигоны не оставлять.
- 17.12: Полностью удалена устаревшая 2003-шная «Breaking Glass Technology» (CG_DoGlassQuad, FX_AddPoly/CPoly, offX/offZ, test_crackle) из cg_effects.cpp. CG_DoGlass переведён на 3D-призмы стекла в клиентском Jolt-пуле PHY-12 (CG_PhysicsDebris_SpawnGlassShatter) с объёмной толщиной, задержкой трещины, 3D-вращением, отскоками по dfw::ColMesh, динамическими Fresnel/specular-бликами и GPU-инстансированной пылью/вспышками FX-17 (cgi_R_AddFxInstances).
