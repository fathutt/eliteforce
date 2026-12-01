---
id: "MIG-07"
title: "Force Sight / LA Goggles -> проходы"
status: pending
effort: l
tags: ["mig", "миграция"]
phase: "4 Рендер"
dependencies: ["MIG-15"]
---

## Задача
Force Sight / LA Goggles -> проходы
- **§:** ф6
- **Блокер:** MIG-15
- **Источник:** роадмап §5.5
- **Источник кода:** НЕ ИСТОЧНИК, А АРХИТЕКТУРА 08.09: девять строк MIG-01/03/04/06/07/08/09/10/11 — это НЕ девять задач, а ОДНО решение (API эффектов и сущностей в рендерере) плюс девять механических переносов. Искать источник под каждую бессмысленно; форма ответа известна — RenderingServer у Godot (MIT) и модель view/encoder у bgfx (BSD-2). Сначала API, потом переносы становятся однотипными

## Заметки
- Outline через stencil вместо второго прохода геометрии
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/cg_players.cpp:4571-4576 "void CG_AddForceSightShell( refEntity_t *ent, centity_t *cent ) { ent->customShader = cgs.media.forceShell; ... ent->renderfx |= (RF_MORELIGHT|RF_NODEPTH);" с повторным cgi_R_AddRefEntityToScene (там же :4586) — второй проход геометрии; grep по stencil+outline/shell в code/rd-vulkan пуст. LA-гoggles всё так же через cgi_R_LAGoggles (cg_draw.cpp:4424).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Живо: CG_AddForceSightShell — второй проход геометрии с RF_NODEPTH, LA Goggles через cgi_R_LAGoggles; stencil-обводки в рендерере нет.
