---
id: "FOG-01"
title: "Плоскость глобального тумана"
status: completed
effort: s
tags: ["fog", "туман"]
---

## Задача
Плоскость глобального тумана: hasSurface=true при нулевой surface
- **§:** 36
- **Блокер:** железо
- **Источник:** дефект
- **Файл:** code/rd-vulkan/tr_bsp.cpp, shaders/glsl/common/fog.glsl

## Заметки
- hw_fog делит на неё: 0/0. Нужен прогон с +set r_drawfog 2
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_bsp.cpp:2790-2792 — `if ( sideNum == -1 ) { //rww - we need to set this to qtrue for global fog as well` / `out->hasSurface = qtrue;`, при этом out->surface в этой ветке не заполняется; tr_backend.cpp:639 `fogData->hasPlane = fog->hasSurface;`; деление живо в shaders/glsl/common/fog.glsl:37 `float t = -(fog.plane.w + dot(viewOrigin, -fog.plane.xyz)) / dot(V, -fog.plane.xyz);` (то же в CalcVolumetricFog, fog.glsl:115). Отдельно: r_drawfog теперь по умолчанию "2" (tr_init.cpp:1315), т.е. `+set r_drawfog 2` для прогона больше не нужен, и vk.hw_fog=1 включается сам (vk_init.cpp:925).
- СДЕЛАНО 13.09, коммит a9622a1: hasSurface для глобального тумана теперь qfalse - плоскости у него и нет, поле surface в этой ветке оставалось нулевым. Оба читателя уже имели нужную ветку и не могли до неё дойти: RB_CalcFogTexCoords даёт eyeT=1 («non-surface fog always has eye inside»), common/fog.glsl проверяет fog.hasPlane==0. Деление в шейдере закрыто явным сторожем в обеих функциях (CalcFog и CalcVolumetricFog), а не полагается на то, что NaN выбросят двумя строками ниже. ПОВЕДЕНИЕ НЕ МЕНЯЕТСЯ, и это проверено по строкам: со старой нулевой плоскостью fogDepthVector=(0,0,0,0), t=0 на каждой вершине, eyeOutside=false, ветка «t<0» выбирает 31/32; по честной ветке вектор (0,0,0,1), t=1, eyeT=1, та же ветка выбирает те же 31/32. На GPU inFog был истиной по арифметике, стал истиной по флагу; NaN и 0.0 одинаково проваливают «t > 0.0».
