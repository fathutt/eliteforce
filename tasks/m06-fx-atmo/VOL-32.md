---
id: "VOL-32"
title: "Снести битый SSBO-readback vk_flares и заменить GPU depth-billboard бликами"
status: pending
effort: s
tags: ["vol"]
phase: "m06-fx-atmo"
---

## Задача
Удалить vk_flares.cpp (несинхронизированный CPU readback vk.storage), dot.{vert,frag}, vk.storage и dot_pipeline; заменить на лёгкий GPU depth-sampled billboard для dfw::Flare без CPU readback (посмотреть реализацию бликов камеры в KOTOR); погодная часть переехала в VOL-07
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12: аудит костылей ретейла (проход 2) — «берем оба шага»
- **Файл:** src/render/vulkan/vk_flares.cpp; src/render/vulkan/vk_init.cpp; assets/shaders/glsl/
- **Источник кода:** ours

## Заметки
- 07.12 (аудит проход 2): tr_WorldEffects.cpp (2141 стр.) хардкодит rain.jpg/snowflake1.bmp/alpha_smoke2b.tga и сканирует BSP через CM_PointContents/tr.world->bmodels[0]; vk_flares.cpp (526 стр.) читает VK_BUFFER_MEMORY_HOST_WRITE с CPU без барьера/per-frame слотов с гонкой dot.vert->dot.frag и сбросом дескрипторов на каждый флер.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач): «оставить биллборд (и можно глянуть, как блики камеры сделаны в kotor)»): сжато до S, погода дедуплицирована в VOL-07, влита SPR-06; ориентир по бликам камеры — /mnt/f/kotor/work/kotor.
