---
id: "VOL-32"
title: "Отвязать погоду от BSP/ретейл-текстур и заменить битый SSBO-readback vk_flares"
status: pending
effort: m
tags: ["vol"]
phase: "4 Рендер"
---

## Задача
Отвязать погоду от BSP/ретейл-текстур и заменить битый SSBO-readback vk_flares
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12: аудит костылей ретейла (проход 2) — «берем оба шага»
- **Файл:** src/render/vulkan/{tr_WorldEffects,vk_flares}.cpp, assets/shaders/glsl/dot.{vert,frag}
- **Источник кода:** ours

## Заметки
- 07.12 (аудит проход 2): tr_WorldEffects.cpp (2141 стр.) хардкодит rain.jpg/snowflake1.bmp/alpha_smoke2b.tga и сканирует BSP через CM_PointContents/tr.world->bmodels[0]; vk_flares.cpp (526 стр.) читает VK_BUFFER_MEMORY_HOST_WRITE с CPU без барьера/per-frame слотов с гонкой dot.vert->dot.frag и сбросом дескрипторов на каждый флер.
