---
id: "MDL-14"
title: "Сделать GPU vertex skinning и VBO-кэш для .dfo вместо CPU-скиннинга RB_SurfaceDfo"
status: pending
effort: m
tags: ["mdl", "рендер"]
phase: "m05-render-core"
---

## Задача
Перевести RB_SurfaceDfo с однопоточного CPU-скиннинга в tess.xyz на GPU vertex skinning (матрицы костей в UBO/SSBO + статический VBO/IBO кэш геометрии .dfo, задействовать/переписать skinning.glsl и убрать мёртвый #ifdef USE_VBO_GHOUL2) под будущие более детальные ремастерные модели
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)
- **Файл:** src/render/vulkan/tr_dfo.cpp; assets/shaders/glsl/common/skinning.glsl
- **Источник кода:** ours

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач): «заводим»): находка ревью JOB-02 после MDL-05 — RB_SurfaceDfo сейчас делает 100% CPU-скиннинг на каждый draw; на ремастерных персонажах это узкое место в 10-50x тяжелее расчёта костей.
