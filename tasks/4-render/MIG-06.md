---
id: "MIG-06"
title: "CBezier/CTrail/CPoly -> renderer reTypes"
status: pending
effort: l
tags: ["mig", "миграция"]
phase: "4 Рендер"
dependencies: ["MIG-15"]
---

## Задача
CBezier/CTrail/CPoly -> renderer reTypes
- **§:** ф6
- **Источник:** роадмап §5.5
- **Источник кода:** НЕ ИСТОЧНИК, А АРХИТЕКТУРА 08.09: девять строк MIG-01/03/04/06/07/08/09/10/11 — это НЕ девять задач, а ОДНО решение (API эффектов и сущностей в рендерере) плюс девять механических переносов. Искать источник под каждую бессмысленно; форма ответа известна — RenderingServer у Godot (MIT) и модель view/encoder у bgfx (BSD-2). Сначала API, потом переносы становятся однотипными
- **Блокер:** MIG-15

## Заметки
- Последние AddPolyToScene из FX. Образец есть - RB_SurfaceElectricity
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/FxPrimitives.cpp:1786,1819,1924 "theFxHelper.AddPolyToScene( ... )" и :2198 "cgi_R_AddPolyToScene( mRefEnt.customShader, 4, verts );" — CTrail/CBezier/CPoly (FxPrimitives.h:172,370,558) по-прежнему шлют полигоны; образец в рендерере на месте: code/rd-vulkan/tr_surface.cpp:1100 "static void RB_SurfaceElectricity()" под RT_ELECTRICITY (tr_surface.cpp:2083-2084).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Живо: CTrail/CBezier/CPoly шлют AddPolyToScene, образец RB_SurfaceElectricity/RT_ELECTRICITY на месте. FxPrimitives после ARC-60 сведён в src/game/common/cgame — предмет тот же.
