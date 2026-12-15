---
id: "SKY-12"
title: "Сворачивать tr.skyCubeImage в глобальный IBL fallback при загрузке карты"
status: completed
effort: s
tags: ["sky", "рендер"]
phase: "m06-fx-atmo"
completed_at: 2026-12-15
---

## Задача
При загрузке .dfw карты без локальных проб (например, yavin1b.dfw) один раз сворачивать tr.skyCubeImage через vk_generate_cubemaps (irradiance + prefilter) в глобальный IBL fallback вместо tr.emptyCubemap (солнце статично, рантайм-пересборка не нужна)
- **Источник:** SKY-PROC 08.09
- **Источник кода:** ПРОВЕРЕНО: наша цепочка IBL уже есть; пересборка — наша работа поверх SKY-08
- **Файл:** src/render/vulkan/vk_cubemap.cpp; src/render/vulkan/tr_bsp.cpp

## Заметки
- Цепочка есть (brdflut, irradiancecube, prefilterenvmap, vk_cubemap.cpp). Без этого процедурное небо не освещает сцену и половина смысла теряется.
- СВЕРКА 13.09 по дереву 0c8fbe0: ЖИВА. Цепочка IBL есть и статична: brdflut.frag, irradiancecube.frag, prefilterenvmap.frag, vk_cubemap.cpp; пересборки при смене солнца нет, потому что процедурного неба нет вовсе (SKY-08).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Цепочка IBL есть и статична, процедурного неба нет (сверка 13.09); без пересборки процедурное небо не освещает сцену. Проверить, остаётся ли смена солнца в рантайме после снятия SKY-14 (пресеты неба) — если нет, достаточно сборки при загрузке.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): сжато до S и перецелено (солнце статично по SKY-08, SKY-14 снят; чиним реальный пробел глобального IBL на .dfw без проб).
- 15.12: свёртка tr.skyCubeImage в глобальный IBL fallback (vk_convolve_sky_ibl) при загрузке карты, r_cubeMapping=1 по умолчанию, lightmap-модуляция world specular IBL в pbr.glsl, ускорение irradiancecube.frag 180x64->64x24, gate PASS, commit 61f5ae87.
