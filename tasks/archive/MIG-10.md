---
id: "MIG-10"
title: "Screen shake -> camera modifier"
status: cancelled
effort: m
tags: ["mig", "миграция"]
phase: "4 Рендер"
cancelled_at: 2026-12-08
---

## Задача
Screen shake -> camera modifier
- **§:** ф6
- **Источник:** роадмап §5.5
- **Источник кода:** НЕ ИСТОЧНИК, А АРХИТЕКТУРА 08.09: девять строк MIG-01/03/04/06/07/08/09/10/11 — это НЕ девять задач, а ОДНО решение (API эффектов и сущностей в рендерере) плюс девять механических переносов. Искать источник под каждую бессмысленно; форма ответа известна — RenderingServer у Godot (MIT) и модель view/encoder у bgfx (BSD-2). Сначала API, потом переносы становятся однотипными
- **Эпик: разбор:** тряска камеры

## Заметки
- Нужен для motion blur: скорость камеры
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/cg_camera.cpp:1315 "CGCam_UpdateShake( cg.refdef.vieworg, cg.refdefViewAngles );" и :1457 "void CGCam_UpdateShake( vec3_t origin, vec3_t angles )" — тряска правит vieworg/углы прямо в cgame; grep по motionblur/motion_blur в code/rd-vulkan пуст, скорости камеры рендерер не получает.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Живо: CGCam_UpdateShake правит vieworg прямо в cgame, скорость камеры рендерер не получает; нужна FX-04 (motion blur) и CAM-01.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): влита в CAM-03 (слой тряски камеры для катсцен и геймплея cg_view.cpp:1781).
