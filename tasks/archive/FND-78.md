---
id: "FND-78"
title: "Починить 4 бага Vulkan-кадра: swapchain_inited, gammaGraph, vkpipelines.bin и MAX_DRAWSURFS"
status: completed
effort: s
tags: ["fnd", "vulkan"]
phase: "m03-fnd-ci"
completed_at: 2026-12-17
---

## Задача
Пачка фиксов Vulkan + ctest: (1) FND-78 — откатывать swapchain_images_inited[idx] при несабмиченном ресайзе геометрии; (2) FND-80 — проверять bool возврат s_gammaGraph.run (ERR_FATAL при отказе); (3) FND-81 — атомарно писать vkpipelines.bin.tmp + rename; (4) FND-82 — громкий предел MAX_DRAWSURFS без заворачивания индекса и guard firstDrawSurf < numDrawSurfs
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan/vk_frame.cpp; src/render/vulkan/vk_pipeline_cache.cpp; src/render/vulkan/tr_main.cpp
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\vulkan.md V-09; рабочий ключ V09). Тяжесть: неверное поведение. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): укрупнена пачка по Vulkan-кадру — влиты FND-80, FND-81, FND-82.
- 17.12: Rolled back swapchain_images_inited on unsubmitted geometry resize, checked vkScreenGraph::run returns with ERR_FATAL, wrote vkpipelines.bin atomically via .tmp+rename, and capped R_AddDrawSurf/R_RenderView at MAX_DRAWSURFS without wrapping (vk_frame_guards.h + vk_desc_pool_chain_test).
