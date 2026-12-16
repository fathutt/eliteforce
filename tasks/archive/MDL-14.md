---
id: "MDL-14"
title: "Сделать GPU vertex skinning и VBO-кэш для .dfo вместо CPU-скиннинга RB_SurfaceDfo"
status: completed
effort: m
tags: ["mdl", "рендер"]
phase: "m05-render-core"
completed_at: 2026-12-16
---

## Задача
Перевести RB_SurfaceDfo с однопоточного CPU-скиннинга в tess.xyz на GPU vertex skinning (матрицы костей в UBO/SSBO + статический VBO/IBO кэш геометрии .dfo, задействовать/переписать skinning.glsl и убрать мёртвый #ifdef USE_VBO_GHOUL2) под будущие более детальные ремастерные модели
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)
- **Файл:** src/render/vulkan/tr_dfo.cpp; assets/shaders/glsl/common/skinning.glsl
- **Источник кода:** ours

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач): «заводим»): находка ревью JOB-02 после MDL-05 — RB_SurfaceDfo сейчас делает 100% CPU-скиннинг на каждый draw; на ремастерных персонажах это узкое место в 10-50x тяжелее расчёта костей.
- 16.12: RB_SurfaceDfo переведён на статический device-local VBO/IBO-кэш и GPU vertex skinning до 256 костей (VK_MAX_BONES 72->256, 64B USE_VBO_GHOUL2 и 56B USE_VBO_MDV, tr_dfo_vbo_pack.h + юнит-тест dfo_vbo_pack_test, кэш bone UBO на кадр, генерация VBO при vid_restart/hot-reload, NaN-safe нормали/тангенты, фикс USE_FOG_LINEAR, убран двойной overbrightBits в vk_compute_colors, обновлён эталон smokemenulight после 3bddc885). Проверено release+san и 16 полосами гейта.
