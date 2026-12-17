---
id: "MIG-08"
title: "Перенести RF_DISINTEGRATE в фрагментный шейдер и убрать SetRefractProp"
status: completed
effort: s
tags: ["mig", "миграция"]
phase: "m06-fx-atmo"
completed_at: 2026-12-17
---

## Задача
Перенести расчёт dissolve (RF_DISINTEGRATE1/2) из CPU-цикла tr_shade_calc.cpp:1318 в фрагментный шейдер, убрать cgi_R_SetRefractProp и хак customShader=2 через API MIG-15 (рефракция Cloak уже в рендерере)
- **§:** ф6
- **Источник:** роадмап §5.5
- **Источник кода:** НЕ ИСТОЧНИК, А АРХИТЕКТУРА 08.09: девять строк MIG-01/03/04/06/07/08/09/10/11 — это НЕ девять задач, а ОДНО решение (API эффектов и сущностей в рендерере) плюс девять механических переносов. Искать источник под каждую бессмысленно; форма ответа известна — RenderingServer у Godot (MIT) и модель view/encoder у bgfx (BSD-2). Сначала API, потом переносы становятся однотипными
- **Файл:** src/render/vulkan/tr_shade_calc.cpp, src/render/vulkan/tr_sp_exports.cpp

## Заметки
- Убирает выбор размера render-target из геймкода
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/cg_players.cpp:4726-4732 "ent->renderfx |= (RF_DISINTEGRATE2); ... ent->renderfx |= (RF_DISINTEGRATE1);" и :4782 "ent->customShader = cgs.media.cloakedShader;"; управление искажением тоже из геймкода — games/ja/cgame/cg_syscalls.cpp:283 "void cgi_R_SetRefractProp(float alpha, float stretch, qboolean prepost, qboolean negate)". Отдельного entity-effect API в code/rd-common/tr_public.h нет.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Живо: RF_DISINTEGRATE1/2, cloakedShader и cgi_R_SetRefractProp по-прежнему управляются из cgame, entity-effect API в tr_public.h нет.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): рефракционный проход уже в рендерере; урезано до S.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): снят блокер MIG-15 (флаг/параметр dissolve на refEntity_t + удалить SetRefractProp).
- 17.12: moved RF_DISINTEGRATE1/2 dissolve from CPU tr_shade_calc.cpp and vertex color.glsl into gen_frag.tmpl via disintegrateMode + frag_local_pos; deleted cgi_R_SetRefractProp, tr_distortion*, and customShader=2 cloak hack (REF_API_VERSION 21); added tr_dissolve.h + dissolve_test.
