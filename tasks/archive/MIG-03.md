---
id: "MIG-03"
title: "Lightstyles и анимация dlight в рендерер"
status: cancelled
effort: m
tags: ["mig", "миграция"]
phase: "4 Рендер"
cancelled_at: 2026-12-08
---

## Задача
Lightstyles и анимация dlight в рендерер
- **§:** ф6
- **Источник:** роадмап §5.5
- **Источник кода:** НЕ ИСТОЧНИК, А АРХИТЕКТУРА 08.09: девять строк MIG-01/03/04/06/07/08/09/10/11 — это НЕ девять задач, а ОДНО решение (API эффектов и сущностей в рендерере) плюс девять механических переносов. Искать источник под каждую бессмысленно; форма ответа известна — RenderingServer у Godot (MIT) и модель view/encoder у bgfx (BSD-2). Сначала API, потом переносы становятся однотипными

## Заметки
- Убирает 64 вызова в кадр, код наполовину уже в рендерере
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/cg_lights.cpp:67-88 цикл "for (i=0,ls=cl_lightstyle ; i<MAX_LIGHT_STYLES ; i++, ls++) ... trap_R_SetLightStyle( i, ba->i );" (MAX_LIGHT_STYLES=64, q_shared.h:275), вызывается из cg_view.cpp:1996 "CG_RunLightStyles();"; половина логики уже в рендерере — code/rd-vulkan/tr_local.h:2697 "extern color4ub_t styleColors[MAX_LIGHT_STYLES];", tr_init.cpp:2173 RE_SetLightStyle.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Живо: CG_RunLightStyles шлёт 64 trap_R_SetLightStyle в кадр, половина логики уже в рендерере (styleColors, RE_SetLightStyle); противоречий с библией нет.
- 08.12: снято (СЛОВО ВЛАДЕЛЬЦА 08.12: «список ок, со всем согласен»). 64-слотовая таблица Q3 RE_SetLightStyle уходит вместе со старым светом.
