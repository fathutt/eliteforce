---
id: "MIG-07"
title: "Перевести Force Sight на stencil-обводку и LA Goggles на пост-тинт"
status: completed
effort: s
tags: ["mig", "миграция"]
phase: "m06-fx-atmo"
completed_at: 2026-12-17
---

## Задача
Реализовать stencil-обводку/X-ray для Force Sight (вместо второго AddRefEntityToScene) и пост-процесс тинт для LA Goggles поверх уже подключённого D32_SFLOAT_S8_UINT и RE_LAGoggles
- **§:** ф6
- **Источник:** роадмап §5.5
- **Источник кода:** НЕ ИСТОЧНИК, А АРХИТЕКТУРА 08.09: девять строк MIG-01/03/04/06/07/08/09/10/11 — это НЕ девять задач, а ОДНО решение (API эффектов и сущностей в рендерере) плюс девять механических переносов. Искать источник под каждую бессмысленно; форма ответа известна — RenderingServer у Godot (MIT) и модель view/encoder у bgfx (BSD-2). Сначала API, потом переносы становятся однотипными
- **Файл:** src/render/vulkan/, src/game/common/cgame/cg_players.cpp

## Заметки
- Outline через stencil вместо второго прохода геометрии
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/cg_players.cpp:4571-4576 "void CG_AddForceSightShell( refEntity_t *ent, centity_t *cent ) { ent->customShader = cgs.media.forceShell; ... ent->renderfx |= (RF_MORELIGHT|RF_NODEPTH);" с повторным cgi_R_AddRefEntityToScene (там же :4586) — второй проход геометрии; grep по stencil+outline/shell в code/rd-vulkan пуст. LA-гoggles всё так же через cgi_R_LAGoggles (cg_draw.cpp:4424).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Живо: CG_AddForceSightShell — второй проход геометрии с RF_NODEPTH, LA Goggles через cgi_R_LAGoggles; stencil-обводки в рендерере нет.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): переоценено с L до S по фактическому объёму кода (~60 LOC + готовый RE_LAGoggles).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): снят блокер MIG-15 (RE_LAGoggles уже в tr_public.h + 1 флаг RF_FORCE_SIGHT).
- 17.12: Force Sight переведён на однопроходный stencil outline/X-ray post-pass (r_stencilbits 8, RF_FORCE_SIGHT, forcesight.tmpl, vkPostProcessGraph), дублирующие CG_AddForceSightShell вызовы удалены; LA Goggles получили post-process amber grade в tonemap.frag.
