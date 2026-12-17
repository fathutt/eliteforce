---
id: "MIG-01"
title: "Добавить fullscreen underwater post-pass (warp, поглощение, LiquidParams)"
status: completed
effort: m
tags: ["mig", "миграция"]
phase: "m06-fx-atmo"
completed_at: 2026-12-17
---

## Задача
Реализовать fullscreen underwater post-pass по refdef_t::viewContents, scene_depth_texture и LiquidParams из .dfm (UV-warp, Beer-Lambert поглощение по глубине, снятие CG_FillRect и FOV-синуса)
- **§:** ф6
- **Источник:** роадмап §5.1
- **Источник кода:** НЕ ИСТОЧНИК, А АРХИТЕКТУРА 08.09: девять строк MIG-01/03/04/06/07/08/09/10/11 — это НЕ девять задач, а ОДНО решение (API эффектов и сущностей в рендерере) плюс девять механических переносов. Искать источник под каждую бессмысленно; форма ответа известна — RenderingServer у Godot (MIT) и модель view/encoder у bgfx (BSD-2). Сначала API, потом переносы становятся однотипными
- **Файл:** src/render/vulkan/, src/game/common/cgame/cg_view.cpp, src/game/common/cgame/cg_draw.cpp

## Заметки
- Сейчас это ±1° синус на FOV плюс fullscreen FillRect. viewContents в refdef_t есть и рендерером не читается
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/cg_view.cpp:1277-1280 "phase = cg.time / 1000.0 * WAVE_FREQUENCY * M_PI * 2; v = WAVE_AMPLITUDE * sin( phase ); fov_x += v; fov_y -= v;" (cg_local.h:100 "#define WAVE_AMPLITUDE 1"); games/ja/cgame/cg_draw.cpp:4030 "CG_FillRect( 0, 0, CG_ScreenWidth(), SCREEN_HEIGHT, hcolor );" под CONTENTS_WATER; viewContents объявлен в code/rd-common/tr_types.h:190 и встречается только в cgame — рендерер его не читает.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: СВЕРКА 27.08 cd9d076 ЖИВА: warp ±1° на FOV и FillRect в cg_view/cg_draw, viewContents рендерер не читает; блокер FX-01 частично. Одна из девяти строк «одно решение API эффектов + переносы» — отдельной строки под сам API в реестре нет.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): база depth/Beer-Lambert/LiquidParams уже есть в VOL-05/VOL-23; урезано до M.
- 17.12: Реализован fullscreen underwater post-pass в vkPostProcessGraph (tr_underwater.h, underwater.frag, 128B push-constants, проброс viewContents через trRefdef_t, UV-warp + Beer-Lambert поглощение по scene_depth_texture и .dfm LiquidParams); удалены CG_FillRect и ±1° FOV-синус в cg_draw.cpp/cg_view.cpp.
